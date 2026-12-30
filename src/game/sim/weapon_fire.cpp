/*
===========================================================================
Copyright (C) 1998-2003 by Ritual Entertainment, Inc.
All rights reserved. Derived from the Star Trek: Elite Force II 1.10 SDK.
Modifications Copyright (C) 2026 Hazard Engine contributors.
===========================================================================
*/

// GAME-10: Decomposed from weapon.cpp (Weapon firing, ammo consumption, reloading, spread and zoom)

#include "_pch_cpp.h"
#include "entity.h"
#include "item.h"
#include "weapon.h"
#include "scriptmaster.h"
#include "sentient.h"
#include "misc.h"
#include "specialfx.h"
#include "actor.h"
#include "beam.h"
#include "borg_adapt.h"
#include "weaputils.h"
#include "player.h"
#include "decals.h"
#include "gameplaymanager.h"
#include "combat_hit_pipeline.h"
#include "dmg_cascade.h"
#include "phaser_modes.h"
#include "progression_system.h"
#include "ship_deck_graph.h"
#include "surfaceflags.h"
#include "zerog_system.h"
#include "sim_local.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace
{

bool ContainsCaseInsensitiveSubstr( const char* haystack, const char* needle )
{
	if ( !haystack || !haystack[0] || !needle || !needle[0] )
	{
		return false;
	}
	std::string low;
	for ( const unsigned char* p = reinterpret_cast<const unsigned char*>( haystack ); *p; ++p )
	{
		low.push_back( static_cast<char>( std::tolower( *p ) ) );
	}
	return low.find( needle ) != std::string::npos;
}

float GetPlayerAlertWeaponMult( Entity* owner )
{
	if ( !owner || !owner->isSubclassOf( Player ) )
	{
		return 1.0f;
	}
	const float pOrg[3] = { owner->origin.x, owner->origin.y, owner->origin.z };
	const int sectorId = hz_sim::ShipDeckGraph::Get().FindSectorAtPoint( pOrg );
	return std::max( 0.5f, hz_sim::ShipDeckGraph::Get().GetSectorAlertEffects( sectorId ).weaponBonusMult );
}

void DamageDeckInteractiveNodesAtImpact( Weapon* weap,
										 Entity* owner,
										 const Vector& hitPos,
										 float radius,
										 float damage,
										 bool isWideOrStun )
{
	if ( !( damage > 0.0f ) || !( radius > 0.0f ) )
	{
		return;
	}
	const float pArr[3] = { hitPos.x, hitPos.y, hitPos.z };
	std::vector<hz_sim::DeckNodeDamageResult> nodeResults;
	if ( !hz_sim::ShipDeckGraph::Get().DamageInteractiveNodesNear(
			 pArr, radius, damage, isWideOrStun, level.time, nodeResults ) )
	{
		return;
	}
	for ( const hz_sim::DeckNodeDamageResult& nr : nodeResults )
	{
		if ( !nr.ruptured )
		{
			continue;
		}
		const Vector nodePos( nr.origin[0], nr.origin[1], nr.origin[2] );
		const float fxRadius = ( nr.effectRadius > 0.0f ) ? nr.effectRadius : 160.0f;
		if ( nr.kind == hz_sim::DeckInteractiveKind::CryoPipe )
		{
			if ( weap && hz_sim::IsThermalFedWeapon( *weap ) && owner &&
				 Vector( owner->origin - nodePos ).length() <= fxRadius + 64.0f )
			{
				auto& ts = weap->GetThermalStateMutable();
				ts.heat = 0.0f;
				ts.phase = hz_sim::ThermalPhase::Nominal;
				ts.ventProgress = 0.0f;
				ts.overloadLocked = false;
			}
			Entity* ent = findradius( NULL, nodePos, fxRadius );
			while ( ent )
			{
				if ( ent->isSubclassOf( Sentient ) )
				{
					ent->ProcessEvent( EV_Sentient_StopOnFire );
				}
				if ( ent->isSubclassOf( Actor ) && !ent->deadflag )
				{
					Actor* act = static_cast<Actor*>( ent );
					if ( act->actortype == IS_ENEMY )
					{
						act->velocity *= nr.enemySlowMult;
					}
				}
				ent = findradius( ent, nodePos, fxRadius );
			}
		}
		else if ( nr.kind == hz_sim::DeckInteractiveKind::PlasmaCoil )
		{
			const float stunSec = ( nr.effectDurationSec > 0.0f ) ? nr.effectDurationSec : 4.5f;
			Entity* ent = findradius( NULL, nodePos, fxRadius );
			while ( ent )
			{
				if ( ent->isSubclassOf( Actor ) && !ent->deadflag )
				{
					Actor* act = static_cast<Actor*>( ent );
					if ( act->actortype != IS_TEAMMATE &&
						 act->actortype != IS_FRIEND &&
						 act->actortype != IS_CIVILIAN )
					{
						if ( nr.stripsBorgAdaptation )
						{
							hz_sim::BorgAdaptationManager::Get().BreakDroneAdaptation( act->entnum, 12.0f, level.time );
						}
						if ( nr.stunsTargets )
						{
							hz_sim::ApplyPhaserStunEffect( act, owner, stunSec );
						}
					}
				}
				ent = findradius( ent, nodePos, fxRadius );
			}
		}
	}
}

void ResolveWorldWeaponImpact( Weapon* weap,
							   Entity* owner,
							   const trace_t& tr,
							   const Vector& dir,
							   float damage,
							   float knockback,
							   int mod,
							   bool isStun )
{
	if ( tr.fraction >= 1.0f || ( tr.surfaceFlags & ( SURF_NOIMPACT | SURF_SKY ) ) )
	{
		return;
	}
	DamageDeckInteractiveNodesAtImpact( weap, owner, Vector( tr.endpos ), 64.0f, damage, isStun );
	Entity* hitEnt = ( tr.ent && tr.ent->entity ) ? tr.ent->entity : nullptr;
	if ( hitEnt && hitEnt->isSubclassOf( Actor ) )
	{
		return;
	}

	bool isLcars = false;
	bool isGlass = false;
	if ( hitEnt && hitEnt != world )
	{
		const char* tn = hitEnt->targetname.c_str();
		const char* md = hitEnt->model.c_str();
		if ( hitEnt->inheritsFrom( "EpsTerminal" ) ||
			 hitEnt->inheritsFrom( "HolodeckTerminal" ) ||
			 hitEnt->inheritsFrom( "PuzzleObject" ) ||
			 hitEnt->inheritsFrom( "UseObject" ) ||
			 ContainsCaseInsensitiveSubstr( tn, "console" ) ||
			 ContainsCaseInsensitiveSubstr( tn, "lcars" ) ||
			 ContainsCaseInsensitiveSubstr( tn, "panel" ) ||
			 ContainsCaseInsensitiveSubstr( tn, "terminal" ) ||
			 ContainsCaseInsensitiveSubstr( md, "console" ) ||
			 ContainsCaseInsensitiveSubstr( md, "lcars" ) )
		{
			isLcars = true;
		}
		if ( hitEnt->inheritsFrom( "HullBreachWindow" ) ||
			 ContainsCaseInsensitiveSubstr( tn, "glass" ) ||
			 ContainsCaseInsensitiveSubstr( tn, "window" ) ||
			 ContainsCaseInsensitiveSubstr( md, "glass" ) ||
			 ( hitEnt->inheritsFrom( "ScriptSlave" ) && ( tr.contents & CONTENTS_TRANSLUCENT ) != 0 ) )
		{
			isGlass = true;
		}
	}

	hz_sim::DamageImpulse impulse{};
	impulse.attackerEntNum = owner ? owner->entnum : -1;
	impulse.targetEntNum = hitEnt ? hitEnt->entnum : ENTITYNUM_WORLD;
	impulse.origin[0] = tr.endpos[0];
	impulse.origin[1] = tr.endpos[1];
	impulse.origin[2] = tr.endpos[2];
	impulse.dir[0] = dir.x;
	impulse.dir[1] = dir.y;
	impulse.dir[2] = dir.z;
	impulse.normal[0] = tr.plane.normal[0];
	impulse.normal[1] = tr.plane.normal[1];
	impulse.normal[2] = tr.plane.normal[2];
	impulse.baseDamage = std::max( 0.0f, damage );
	impulse.knockback = std::max( 0.0f, knockback );
	impulse.surfaceFlags = tr.surfaceFlags;
	impulse.meansOfDeath = mod;
	impulse.material = hz_sim::CombatHitPipeline::ClassifySurfaceFlags(
		tr.surfaceFlags, isGlass, isLcars, false, false );
	impulse.channel = hz_sim::CombatHitPipeline::ClassifyDamageChannel(
		mod, isStun, false, mod == MOD_BULLET );
	impulse.inZeroG = hz_sim::ZeroGSystem::Get().IsPointInZeroG( impulse.origin );
	impulse.weaponClass = weap ? weap->getName().c_str() : "";

	const hz_sim::HitResolutionResult hitRes =
		hz_sim::CombatHitPipeline::Get().Resolve( impulse, level.inttime );

	// Rate-limit debris cascades on glass/rock/metal world impacts (console cascade already dispatched in Resolve).
	static int sLastWorldDebrisCascadeMs = -10000;
	if ( !hitRes.triggeredConsoleCascade && hitRes.spawnDebris && impulse.baseDamage >= 8.0f )
	{
		if ( level.inttime < sLastWorldDebrisCascadeMs || ( level.inttime - sLastWorldDebrisCascadeMs ) >= 750 )
		{
			sLastWorldDebrisCascadeMs = level.inttime;
			hz_sim::DmgCascadeManager::Get().TriggerImpactCascade( impulse.origin, impulse.dir, 1, level.inttime );
		}
	}
}

void TryTraceEnergyBeamRicochet( Weapon* weap,
								 Entity* owner,
								 const Vector& startPos,
								 const Vector& startDir,
								 float range,
								 float baseDamage,
								 float knockback,
								 int mod,
								 bool isStun,
								 const trace_t& firstTr )
{
	if ( firstTr.fraction >= 1.0f || ( firstTr.surfaceFlags & ( SURF_NOIMPACT | SURF_SKY ) ) )
	{
		return;
	}
	Vector curStart = startPos;
	Vector curDir = startDir;
	trace_t curTr = firstTr;
	float curDamage = baseDamage;
	float remainRange = std::max( 64.0f, range * ( 1.0f - firstTr.fraction ) );

	for ( int bounce = 0; bounce < hz_sim::kMaxBeamRicochetBounces; ++bounce )
	{
		Entity* hitEnt = ( curTr.ent && curTr.ent->entity ) ? curTr.ent->entity : nullptr;
		std::string matHint;
		if ( hitEnt && hitEnt != world )
		{
			matHint += hitEnt->targetname.c_str();
			matHint.push_back( ' ' );
			matHint += hitEnt->model.c_str();
			matHint.push_back( ' ' );
			matHint += hitEnt->getClassname();
		}
		const uint32_t ricFlags = ( ( curTr.surfaceFlags & SURF_RICOCHET ) != 0 ) ? hz_sim::kSurfForceField : 0u;
		const float sArr[3] = { curStart.x, curStart.y, curStart.z };
		const float dArr[3] = { curDir.x, curDir.y, curDir.z };
		const float pArr[3] = { curTr.endpos[0], curTr.endpos[1], curTr.endpos[2] };
		const float nArr[3] = { curTr.plane.normal[0], curTr.plane.normal[1], curTr.plane.normal[2] };

		hz_sim::BeamRicochetResult ric{};
		if ( !hz_sim::CombatHitPipeline::EvaluateBeamRicochet(
				 sArr, dArr, pArr, nArr, ricFlags, matHint.c_str(), bounce, curDamage, ric ) )
		{
			break;
		}

		const Vector nextPos( ric.nextOrigin[0], ric.nextOrigin[1], ric.nextOrigin[2] );
		const Vector nextDir( ric.nextDir[0], ric.nextDir[1], ric.nextDir[2] );
		const Vector nextEnd = nextPos + nextDir * std::max( 128.0f, remainRange );
		const trace_t nextTr = G_FullTrace( nextPos, vec_zero, vec_zero, nextEnd,
											hitEnt ? hitEnt : owner, MASK_SHOT, false, "BeamRicochet" );

		// Spawn visible transient ET_BEAM segment so reflected ricochet paths render in 3D.
		if ( FuncBeam* ricBeam = CreateBeam( NULL, "beamshader", nextPos, Vector( nextTr.endpos ), 1, 2.0f, 0.14f, 0.0f ) )
		{
			float r = isStun ? 0.25f : 1.0f;
			float g = isStun ? 0.85f : 0.55f;
			float b = isStun ? 1.0f : 0.15f;
			G_SetConstantLight( &ricBeam->edict->s.constantLight, &r, &g, &b, NULL );
		}

		if ( nextTr.fraction >= 1.0f || ( nextTr.surfaceFlags & ( SURF_NOIMPACT | SURF_SKY ) ) )
		{
			break;
		}

		Entity* bouncedEnt = ( nextTr.ent && nextTr.ent->entity ) ? nextTr.ent->entity : nullptr;
		if ( bouncedEnt && bouncedEnt != world && bouncedEnt->takedamage != DAMAGE_NO )
		{
			DamageDeckInteractiveNodesAtImpact( weap, owner, Vector( nextTr.endpos ), 64.0f, ric.nextDamage, isStun );
			if ( isStun )
			{
				hz_sim::SetStunDamageActive( true );
			}
			bouncedEnt->Damage( weap, owner, ric.nextDamage, Vector( nextTr.endpos ), nextDir,
								Vector( nextTr.plane.normal ), static_cast<int>( knockback ), 0,
								mod, nextTr.intersect.surface, nextTr.intersect.bone, weap );
			if ( isStun )
			{
				hz_sim::SetStunDamageActive( false );
			}
		}
		else
		{
			ResolveWorldWeaponImpact( weap, owner, nextTr, nextDir, ric.nextDamage, knockback, mod, isStun );
		}

		curStart = nextPos;
		curDir = nextDir;
		curTr = nextTr;
		curDamage = ric.nextDamage;
		remainRange = std::max( 64.0f, remainRange * ( 1.0f - nextTr.fraction ) );
	}
}

} // namespace

//======================
//Weapon::UseAmmo
//======================
void Weapon::UseAmmo( int amount, firemode_t mode )
{
	firemode_t clipToUse;

	if ( UnlimitedAmmo( mode ) )
		return;

	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );

	if ( !( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) ) )
		warning( "Weapon::UseAmmo", "Invalid mode %d\n", mode );

	if ( !HasAmmo( mode ) && hasNoAmmoMode( mode ) )
	{
		return;
	}

	const bool thermalPrimary = hz_sim::IsThermalFedWeapon( *this ) && ( mode == FIRE_MODE1 );

	// Determine which clip to use

	if ( usesameclip )
		clipToUse = FIRE_MODE1;
	else
		clipToUse = mode;

	// Remove ammo from the clip if it's available

	if ( ammo_clip_size[clipToUse] )
	{
		if ( thermalPrimary && ammo_in_clip[clipToUse] <= 0 )
		{
			return;
		}
		ammo_in_clip[clipToUse] -= amount;
		if (ammo_in_clip[clipToUse] < 0)
		{
			if ( !thermalPrimary )
			{
				warning("UseAmmo","Used more ammo than in clip.\n");
			}
			ammo_in_clip[clipToUse] = 0;
		}
		owner->AmmoAmountInClipChanged( ammo_type[mode], ammo_in_clip[clipToUse] );
	}
	else
	{
		assert( owner );
		if ( owner && owner->isClient() && !UnlimitedAmmo( mode ) )
		{
			if ( thermalPrimary && AmmoAvailable( mode ) <= 0 )
			{
				return;
			}
			// Remove ammo from the player's inventory
			owner->UseAmmo( ammo_type[mode], ammorequired[mode] );
		}
	}

	if ( burstmode[mode] ) 
	{
		burstcount--;
	}
}

void Weapon::GetActorMuzzlePosition( Vector *position, Vector *forward, Vector *right, Vector *up, const char* tagname )
{
	int tag_num;
	
	// Using tag_name for convience since it's referenced several times
	str tag_name;
	if ( !tagname )
		tag_name = "tag_barrel";
	else
		tag_name = tagname;
	
	tag_num = gi.Tag_NumForName( edict->s.modelindex, tag_name );
	
	if ( tag_num < 0 )
		gi.Error( ERR_FATAL, "Weapon::GetActorMuzzlePosition, invalid tag name." );
	
	//Test Stuff
	setOrigin();
	setAngles();
	
	//GetTag( tag_num, &pos, &forward, &right, &up );
	
	orientation_t  weap_or, barrel_or, orn;
	Vector         pos;
	vec3_t         mat[3]={{0,0,0},{0,0,0},{0,0,0}};
	vec3_t         orient[3];
	int            i, mi, tagnum;
	Sentient *owner;   
	owner = this->owner;
	
	// Get the owner's weapon orientation ( this is custom code and doesn't use the GetTag function
	// because we need to use the saved off fire_frame and fire_animation indexes from the owner	
	mi = owner->edict->s.modelindex;
	
	tagnum = gi.Tag_NumForName( mi, current_attachToTag.c_str() );
	
	
	// Get the orientation based on the frame and anim stored off in the owner.
	// This is to prevent weird timing with getting orientations on different frames of firing
	// animations and the orientations will not be consistent.
	
	AnglesToAxis( owner->angles, owner->orientation );

	orn	= gi.Tag_OrientationEx( mi,
								owner->CurrentAnim( legs ),
								owner->CurrentFrame( legs ),
								tagnum & TAG_MASK,
								owner->edict->s.scale,
								owner->edict->s.bone_tag,
								owner->edict->s.bone_quat,
								0,
								0,
								1.0f,
								( owner->edict->s.anim & ANIM_BLEND ) != 0,
								( owner->edict->s.torso_anim & ANIM_BLEND ) != 0,
								owner->CurrentAnim( torso ),
								owner->CurrentFrame( torso ),
								0,
								0,
								1.0f
								);

	// Transform the weapon's orientation through the owner's orientation
	// Player orientation is normally based on the player's view, but we need
	// it to be based on the model's orientation, so we calculate it here.
	AnglesToAxis( owner->angles, orient );
	VectorCopy( owner->origin, weap_or.origin );
	for ( i=0;  i<3; i++ )
	{
		VectorMA( weap_or.origin, orn.origin[i], orient[i], weap_or.origin );
	}
	
	MatrixMultiply( orn.axis, orient, weap_or.axis );
	
	if ( !this->GetRawTag( tag_name, &barrel_or ) )
	{
		pos = owner->centroid;
		AnglesToAxis( owner->angles, mat );
		return;
	}
	
	// Translate the barrel's orientation through the weapon's orientation
	VectorCopy( weap_or.origin, pos );
	
	for ( i = 0 ; i < 3 ; i++ )
	{
		VectorMA( pos, barrel_or.origin[i], weap_or.axis[i], pos );
	}
	
	MatrixMultiply( barrel_or.axis, weap_or.axis, mat );
	
	if ( position )
		*position = pos;
	
	if ( forward )
		*forward = mat[0];
	
	if ( right )
		*right = mat[1];
	
	if ( up )
		*up = mat[2];
}

//======================
//Weapon::GetMuzzlePosition
//======================
void Weapon::GetMuzzlePosition( Vector *position, Vector *forward, Vector *right, Vector *up )
{
	Vector endpoint, vorg;
	orientation_t barrel_or;
	Vector f, r, u, viewWeapOrg, pview, pos;
	Sentient *owner;
	Player *player;
	int      tagnum;
	
	owner = this->owner;
	assert( owner );
	
	if ( owner->isSubclassOf( Player ) )
		player = ( Player * )owner;
	else
	{
		warning("GetMuzzlePosition called from Weapon class for a non-player character.",NULL);
		return;
	}
	
	// Assign player based variables

	vorg = player->origin;
	// Offset by the view since the origin is at the feet
	vorg.z += player->client->ps.viewheight;

	pview = player->GetVAngles();
	
/*	
	vec3_t new_vieworg;
	vec3_t left;

	if( player->client->ps.leanDelta != 0)
	{
		pview[2] -= player->client->ps.leanDelta / 2.0f;

		AngleVectors( pview, NULL, left, NULL );
		VectorMA( vorg, player->client->ps.leanDelta, left, new_vieworg );
		VectorCopy( new_vieworg, vorg );
	}
*/	
	// Assign player based variables
	
	// Get our f, r, u vectors and set an endpoint
	AngleVectorsLeft( pview, f, r, u );
	
	// Create our point in worldspace.  Lots of hardcoded crap here.  
	// This will only work correctly with the default FOV (since we don't have access any real numbers)
	// We also don't have access to the znear value.
	trace_t viewTrace;
	player->GetViewTrace(viewTrace, MASK_SHOT);
	endpoint = viewTrace.endpos;
	Vector dir = endpoint - vorg;
	float len = dir.length();
	dir.normalize();
	endpoint = vorg + dir * (len + 5.0f);
	/*Vector p,s;
	p.x = (float)chx * (-4.0f / 320.0f);
	p.y = (float)chy * (-3.0f / 240.0f);
	s = 4.0f * f + p.x * r + p.y * u;
	s.normalize();
	endpoint = vorg + (s * 3000);*/
	
	// Now we get the origin of the weapon that the CLIENT knows (first person)
	viewWeapOrg = vorg;
	//setScale(0.5f); // Client scales the weapon to half-size
	//VectorMA( viewWeapOrg, -9.0f, r, viewWeapOrg );
	//VectorMA( viewWeapOrg, -7.5f, u, viewWeapOrg );
	
	// Weapon is about at viewWeapOrg position, neglecting viewbob/pullback
	
	// Do a trace to get our endpoint
	
	trace_t trace = G_FullTrace( vorg, vec_zero, vec_zero, endpoint, owner, MASK_SHOT, true, "Weapon::GetMuzzlePosition" );
	
	// Get the barrel tag from the viewmodel
	
	tagnum = gi.Tag_NumForName( edict->s.viewmodelindex, "tag_barrel" );
	
	if ( tagnum >= 0 )
	{
		barrel_or = gi.Tag_Orientation( edict->s.viewmodelindex, 0, 0, tagnum & TAG_MASK, 1.0f, edict->s.bone_tag, edict->s.bone_quat );
	}
	else
	{
		VectorClear( barrel_or.origin );
	}
	
	// Get the tag_barrel of the gun, otherwise use the owners centroid
	/* if ( !this->GetRawTag( "tag_barrel", &barrel_or ) )
	{
	warning( "Weapon::GetMuzzlePosition", "Could not find tag \"%s\"", current_attachToTag.c_str() );
	*position = owner->centroid;		
	} 
	else
	*position = barrel_or.origin; */
	
	// Translate the barrel's orientation through the weapon's orientation

	pos = viewWeapOrg;

	// Offset the fire position if the weapon tells us to

	if ( _fireOffset[ curmode ] != vec_zero )
	{
		float viewOrientation[3][3];

		AnglesToAxis( pview, viewOrientation );
		MatrixTransformVector( _fireOffset[ curmode ], viewOrientation, pos );
		pos += viewWeapOrg;
	}
	
	// For now lets shoot from the viewpoint not the weapon
	//VectorMA( pos, barrel_or.origin[0], f, pos );
	//VectorMA( pos, barrel_or.origin[1], r, pos );
	//VectorMA( pos, barrel_or.origin[2] - 1.0f, u, pos );
	
	// Final barrel position
	*position = pos;
	
	// Now set a NEW f,r,u vector based on changed needed to hit the center of the screen
	Vector f2 = trace.endpos - *position;
	AngleVectorsLeft( f2.toAngles(), f, r, u );
	
	if ( forward ) 
		*forward = f;
	if ( right )
		*right = r;
	if ( up )
		*up = u;
	
	//G_DebugLine( *position, trace.endpos, 1,0,0,1 );
}

//======================
//Weapon::Shoot
//======================
// This function is called from the weapon tiki file
// With a loopfire weapon, this function may be called 
// multiple times without having called "Fire", so we need
// to also call UseAmmo here for loopfire weapons
void Weapon::Shoot( Event *ev )
{
	Vector      pos, forward, right, up, delta;
	firemode_t  mode = FIRE_MODE1;
	firemode_t  realmode = FIRE_MODE1;
	firemode_t  regenMode;
	
	if ( ev->NumArgs() > 0 )
	{
		mode = WeaponModeNameToNum( ev->GetString( 1 ) );
		realmode = mode;
		if ( mode == FIRE_ERROR )
			return;
	}
	
	// Override the firemode if we're a switch weapon
	if ( switchmode ) 
		mode = curmode;
	else 
		curmode = mode;
	
	/* if ( next_fire_time[mode] > level.time )
		return; */
	
	// Set the fire timer if we have one
	if ( fire_timer[mode] > 0.0 )
		next_fire_time[mode] = fire_timer[mode] + level.time;

	const bool isThermal = hz_sim::IsThermalFedWeapon( *this );
	if ( isThermal && hz_sim::IsThermalLocked( thermalState_ ) )
	{
		ForceIdle();
		return;
	}
	
	// Set accuracy spread
	//bulletspread[mode].x = 50.0f * accuracy[mode][aimtype];
	//bulletspread[mode].y = 50.0f * accuracy[mode][aimtype];
	
	//if ( usesameclip )
	//	mode = FIRE_MODE1;
	
	// If we are in loopfire, we need to keep checking ammo and using it up
	if ( loopfire[mode] )
	{
		if ( HasAmmo( mode ) || hasNoAmmoMode( mode ) ||UnlimitedAmmo( mode ) )
		{
			// Use up the appropriate amount of ammo, it's already been checked that we have enough
			UseAmmo( ammorequired[mode], mode );
			/* if ( mode != realmode )
			{
				if ( burstmode[realmode] )
					burstcount -= ammorequired[realmode];
			} */
			if ( switchmode ) 
				mode = curmode;
		}
		else
		{
			if ( switchmode ) 
				mode = curmode;
			ForceIdle();
			return;
		}
	}
	
	mode = realmode;
	
	if ( ( usesameclip ) || ( ammo_clip_size[ mode ] == 0 ) )
		regenMode = FIRE_MODE1;
	else
		regenMode = mode;

	if ( ( _regenOnlyWhenIdle[ regenMode ] ) && ( _regenAmount[ regenMode ] > 0 ) )
	{
		_nextRegenTime[ regenMode ] = level.time + _regenTime[ regenMode ] + 0.5f;
	}
	
	Sentient *owner;   
	owner = this->owner;
	
	// If I am owned by a player, I need to get the muzzle position, otherwise, I just
	// care about my barrel tag
	if ( useActorAiming || !owner->isSubclassOf( Player ) )
	{
		/*			
		Actor *actorOwner;
		actorOwner = (Actor*)owner;

		Vector gunPos, gunForward, gunRight, gunUp;
		actorOwner->combatSubsystem->AimWeaponTag(actorOwner->enemyManager->GetCurrentEnemy() );
		actorOwner->combatSubsystem->GetGunPositionData( &gunPos, &gunForward, &gunRight, &gunUp );
		forward = gunForward;
		*/
		owner->shotsFiredThisVolley++;
		GetActorMuzzlePosition( &pos , &forward, &right, &up );
	}
	else if ( owner->isSubclassOf( Player ) )
	{
		Player *player = (Player *)owner;

		GetMuzzlePosition( &pos, &forward, &right, &up );
		if (g_aimviewangles->integer || ( player->client->ps.pm_type == PM_SECRET_MOVE_MODE ) ) // use viewangles to aim instead of player muzzle orientation thing
		{
			vec3_t fwd;
			AngleVectorsLeft(owner->client->ps.viewangles,fwd,NULL,NULL);
			forward = fwd;
		}
		// Apply spread
	
		if ( firetype[mode] != FT_BULLET )
		{
			applySpread( &forward, &right, &up );
		}
	}
	
	PostEvent( EV_Weapon_StartViewShake, level.frametime * 2 );

	const float effectiveBulletDmg = bulletdamage[mode] * GetPlayerAlertWeaponMult( owner );

	bool isThermalInVacuum = false;
	float thermalHeatMult = 1.0f;
	if ( isThermal )
	{
		const float vacPos[3] = {
			owner ? owner->centroid.x : origin.x,
			owner ? owner->centroid.y : origin.y,
			owner ? owner->centroid.z : origin.z,
		};
		isThermalInVacuum = hz_sim::ZeroGSystem::Get().IsPointInVacuum( vacPos );
		if ( owner && owner->isSubclassOf( Player ) )
		{
			float pVel[3] = { owner->velocity.x, owner->velocity.y, owner->velocity.z };
			const float aimDir[3] = { forward.x, forward.y, forward.z };
			if ( hz_sim::ZeroGSystem::Get().ApplyEvaWeaponRecoil( getName().c_str(), aimDir, pVel ) )
			{
				owner->velocity.x = pVel[0];
				owner->velocity.y = pVel[1];
				owner->velocity.z = pVel[2];
			}
		}
		if ( owner && owner->isSubclassOf( Player ) &&
			 hz_sim::ProgressionSystem::Get().IsModuleEquipped( hz_sim::MODBIT_CRYO_HEAT_SINK ) )
		{
			thermalHeatMult = 0.75f;
		}

		if ( hz_sim::IsPhaserWeaponName( getName().c_str() ) && mode == FIRE_MODE1 )
		{
			if ( phaserMode_ == hz_sim::PhaserMode::Overload )
			{
				hz_sim::ExecutePhaserOverload( this, owner, pos, forward );
				ForceIdle();
				return;
			}
			hz_sim::AddThermalHeat( thermalState_, hz_sim::PhaserModeHeatPerShot( phaserMode_ ),
									isThermalInVacuum, thermalHeatMult );
			if ( phaserMode_ == hz_sim::PhaserMode::WideBeam )
			{
				hz_sim::ExecutePhaserWideBeam( this, owner, pos, forward, effectiveBulletDmg );
				const trace_t wbTr = G_FullTrace( pos, vec_zero, vec_zero, pos + forward * 320.0f,
												  owner, MASK_SHOT, false, "PhaserWideNodeHit" );
				DamageDeckInteractiveNodesAtImpact( this, owner, Vector( wbTr.endpos ), 96.0f, effectiveBulletDmg, true );
			}
			else if ( phaserMode_ == hz_sim::PhaserMode::Stun )
			{
				hz_sim::ExecutePhaserStunShot( this, owner, pos, forward, right, up,
											   bulletrange[mode], effectiveBulletDmg );
				const trace_t phTr = G_FullTrace( pos, vec_zero, vec_zero, pos + forward * bulletrange[mode],
												  owner, MASK_SHOT, false, "PhaserWorldHit" );
				ResolveWorldWeaponImpact( this, owner, phTr, forward, effectiveBulletDmg, 0.0f, MOD_PHASER, true );
				TryTraceEnergyBeamRicochet( this, owner, pos, forward, bulletrange[mode],
											effectiveBulletDmg, 0.0f, MOD_PHASER, true, phTr );
			}
			else
			{
				hz_sim::ExecutePhaserKillCutter( this, owner, pos, forward, right, up,
												 bulletrange[mode], effectiveBulletDmg );
				const trace_t phTr = G_FullTrace( pos, vec_zero, vec_zero, pos + forward * bulletrange[mode],
												  owner, MASK_SHOT, false, "PhaserWorldHit" );
				ResolveWorldWeaponImpact( this, owner, phTr, forward, effectiveBulletDmg, 20.0f, MOD_PHASER, false );
				TryTraceEnergyBeamRicochet( this, owner, pos, forward, bulletrange[mode],
											effectiveBulletDmg, 20.0f, MOD_PHASER, false, phTr );
			}
			if ( hz_sim::IsThermalLocked( thermalState_ ) )
			{
				ForceIdle();
			}
			if ( !quiet && next_noise_time <= level.time )
			{
				BroadcastSound();
				next_noise_time = level.time + 1.0f;
			}
			return;
		}

		const bool isImod = ( Q_stricmp( getName().c_str(), "I-Mod" ) == 0 );
		const float perShotHeat = ( mode == FIRE_MODE1 ) ? ( isImod ? 0.09f : 0.07f )
														 : ( isImod ? 0.16f : 0.14f );
		hz_sim::AddThermalHeat( thermalState_, perShotHeat, isThermalInVacuum, thermalHeatMult );
	}
	
	Vector testForward;
	pos.AngleVectors( &testForward );
	
	if ( firetype[mode] == FT_PROJECTILE )
	{
		str projectileModelName;
		
		// Figure out the projectile name to shoot

		if ( _chargedModels[ mode ] )
		{
			int modelIndexToUse;

			// Build the projectile name - projectileModel + # + .tik

			projectileModelName = projectileModel[mode];

			modelIndexToUse = ( _chargedModels[ mode ] * charge_fraction ) + 1;

			if ( modelIndexToUse > _chargedModels[ mode ] )
				modelIndexToUse = _chargedModels[ mode ];

			projectileModelName.CapLength( projectileModelName.length() - 4 );
			projectileModelName += modelIndexToUse;
			projectileModelName += ".tik";
		}
		else
		{
			projectileModelName = projectileModel[mode];
		}

		ProjectileAttack( pos,
			forward,
			owner,
			projectileModelName,
			charge_fraction
			);
	}
	else if ( firetype[mode] == FT_BULLET )
	{
		Vector spread;
		float range;

		if ( owner->isSubclassOf( Player ) )
		{
			// Move the position to shoot from back a little ( 1 1/2 feet )
			
			//pos = pos - forward * 24.0f;

			spread = getSpread();
			//range = bulletrange[mode] + 24.0f;
			range = bulletrange[mode];
		}
		else
		{
			spread = bulletspread[ mode ];
			range = bulletrange[mode];
		}
		
		BulletAttack( pos,
			forward,
			right,
			up,
			range,
			effectiveBulletDmg,
			bulletknockback[mode],
			0,
			GetMeansOfDeath( mode ),
			spread,
			bulletcount[mode],
			owner,
			this
			);

		const trace_t hitTr = G_FullTrace( pos, vec_zero, vec_zero, pos + forward * range,
										   owner, MASK_SHOT, false, "BulletWorldHit" );
		ResolveWorldWeaponImpact( this, owner, hitTr, forward, effectiveBulletDmg,
								  bulletknockback[mode], GetMeansOfDeath( mode ), false );

		if ( isThermal )
		{
			TryTraceEnergyBeamRicochet( this, owner, pos, forward, range,
										effectiveBulletDmg, bulletknockback[mode],
										GetMeansOfDeath( mode ), false, hitTr );
			if ( hitTr.ent && hitTr.ent->entity )
			{
				if ( owner && owner->isSubclassOf( Player ) &&
					 Q_stricmp( getName().c_str(), "I-Mod" ) == 0 &&
					 hz_sim::ProgressionSystem::Get().IsModuleEquipped( hz_sim::MODBIT_PIERCING_IMOD ) )
				{
					const Vector pierceStart = Vector( hitTr.endpos ) + forward * 32.0f;
					const float remainRange = range - Vector( pierceStart - pos ).length();
					if ( remainRange > 32.0f )
					{
						BulletAttack( pierceStart, forward, right, up, remainRange,
									  effectiveBulletDmg * 0.85f, bulletknockback[mode], 0,
									  GetMeansOfDeath( mode ), spread, 1, owner, this );
					}
				}
				hz_sim::TriggerCascadeResonatorArc( this, owner, hitTr.ent->entity,
													 Vector( hitTr.endpos ), effectiveBulletDmg );
			}
		}
	}
	else if ( firetype[mode] == FT_EXPLOSION )
	{
		if ( owner && owner->isSubclassOf( Player ) )
		{
			Player *player = (Player *)owner;

			player->shotFired();
		}

		ExplosionAttack( pos, owner, projectileModel[mode], forward, owner );
		DamageDeckInteractiveNodesAtImpact( this, owner, pos, 160.0f, std::max( 25.0f, effectiveBulletDmg ), false );
	}
	else if ( firetype[mode] == FT_MELEE ) // this is a weapon that fires like a sword
	{
		Vector melee_pos, melee_end;
		Vector dir;
		float damage;
		meansOfDeath_t meansofdeath;
		float knockback;
		
		if ( owner->isSubclassOf( Player ) )
		{
			Vector forward;

			Player *player = (Player *)owner;
			melee_pos = player->origin + Vector( 0.0f, 0.0f, player->client->ps.viewheight );

			player->GetVAngles().AngleVectors( &forward );

			melee_end = melee_pos + forward * _meleeLength[ mode ];
		}
		else
		{
			melee_pos = owner->centroid;
			melee_end = owner->centroid + Vector( owner->orientation[0] ) * _meleeLength[ mode ];
		}
		
		damage = effectiveBulletDmg;
		knockback = bulletknockback[mode];
		
		meansofdeath = GetMeansOfDeath( mode );
		
		if ( owner->isSubclassOf( Player ) )
		{
			Player *player = (Player *)(Sentient *)owner;
			
			meansofdeath = player->changetMeansOfDeath( meansofdeath );
			damage = player->getDamageDone( damage, meansofdeath, true );
			
			knockback = (knockback + player->GetPlayerKnockback()) * player->GetKnockbackMultiplier();
		}
		
		Container<EntityPtr>victimlist;
		
		if ( MeleeAttack( melee_pos, melee_end, damage, owner, meansofdeath, _meleeWidth[ mode ], -_meleeHeight[ mode ], 
			 _meleeHeight[ mode ], knockback, true, &victimlist ) )
		{
			// Hit something

			Sound( "impact_flesh", CHAN_VOICE );
		}
		else
		{
			// Didn't hit anything that took damage

			// Try to hit the world since we didn't do any damage to anything
			trace_t trace = G_Trace( melee_pos, Vector( -8.0f, -8.0f, -8.0f ), Vector( 8.0f, 8.0f, 8.0f ), melee_end, owner, MASK_MELEE, false, "Weapon::Shoot" );
			DamageDeckInteractiveNodesAtImpact( this, owner, Vector( trace.endpos ), 64.0f, damage, false );
			
			Entity *victim = G_GetEntity( trace.entityNum );
			
			if ( victim && ( ( victim == world ) || ( victim->takedamage == DAMAGE_NO ) ) )
			{
				vec3_t  newangles;
				vectoangles( trace.plane.normal, newangles );
				WorldHitSpawn( mode, trace.endpos, newangles, 0.1f );
				
				str realname = this->GetRandomAlias( "impact_world" );
				if ( realname.length() > 1 )
					this->Sound( realname, CHAN_VOICE );
			}
		}
	}
	
	if ( !quiet )
	{
		if ( next_noise_time <= level.time )
		{
			BroadcastSound();
			next_noise_time = level.time + 1.0f;
		}
	}

	if ( isThermal && hz_sim::IsThermalLocked( thermalState_ ) )
	{
		ForceIdle();
	}
}

//======================
//Weapon::AmmoAvailable
//======================
int Weapon::AmmoAvailable( firemode_t mode )
{
	// Returns the amount of ammo the owner has that is available for use
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( !( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) ) )
	{
		warning( "Weapon::AmmoAvailable", "Invalid mode %d\n", mode );
		return 0;
	}
	
	// Make sure there is an owner before querying the amount of ammo
	if ( owner )
	{
		return owner->AmmoCount( ammo_type[mode] );
	}
	else
	{
		warning( "Weapon::AmmoAvailable", "Weapon does not have an owner.\n" );
		return 0;
	}
}

//======================
//Weapon::UnlimitedAmmo
//======================
qboolean Weapon::UnlimitedAmmo( firemode_t mode )
{
	if ( !owner )
	{
		return false;
	}
	
	if ( !ammorequired[mode] )
		return true;
	
	if ( !owner->isClient() || ( owner->flags & FL_GODMODE ) )
	{
		return true;
	}
	else if ( !stricmp( ammo_type[mode], "None" ) )
	{
		return true;
	}
	
	return false;
}

//======================
//Weapon::HasInvAmmo
//======================
// Checks to see if we have any ammo in general
qboolean Weapon::HasInvAmmo( firemode_t mode )
{
	if ( !ammorequired[mode] )
		return false;
	
	return ( AmmoAvailable( mode ) >= ammorequired[mode] );
}

//======================
//Weapon::HasAmmo
//======================
qboolean Weapon::HasAmmo( firemode_t mode, int numShots )
{
	firemode_t clipToUse;

	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( !( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) ) )
	{
		warning( "Weapon::HasAmmo", "Invalid mode %d\n", mode );
		return false;
	}
	
	if ( !owner )
	{
		return false;
	}
	
	if ( UnlimitedAmmo( mode ) )
	{
		return true;
	}

	if ( hz_sim::IsThermalFedWeapon( *this ) && mode == FIRE_MODE1 )
	{
		return true;
	}
	
	if ( burstmode[mode] && burstcount <= 0 ) 
	{
		return false;
	}

	if ( usesameclip )
	{
		clipToUse = FIRE_MODE1;
	}
	else
	{
		clipToUse = mode;
	}

	// If the weapon uses a clip, check for ammo in the right clip
	if ( ammo_clip_size[clipToUse] )
	{
		return HasAmmoInClip( mode, numShots );
	}
	else // Otherwise check if ammo is available in general
	{
		if ( !ammorequired[mode] )
			return false;
		
		return ( AmmoAvailable( mode ) >= ammorequired[mode] * numShots );
	}
}

//======================
//Weapon::HasAmmoInClip
//======================
qboolean Weapon::HasAmmoInClip( firemode_t mode, int numShots )
{
	firemode_t clipToUse;

	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( !( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) ) )
		warning( "Weapon::HasAmmoInClip", "Invalid mode %d\n", mode );

	if ( usesameclip )
	{
		clipToUse = FIRE_MODE1;
	}
	else
	{
		clipToUse = mode;
	}
	
	if ( ammo_clip_size[clipToUse] )
	{
		if ( ammo_in_clip[clipToUse] >= ammorequired[mode] * numShots )
		{
			return true;
		}
	}
	return false;
}

//======================
//Weapon::ReadyToFire
//======================
qboolean Weapon::ReadyToFire( firemode_t mode, qboolean playsound )
{
	// Make sure the weapon is in a good state

	if ( _canInterruptFiringState )
	{
		if ( weaponstate != WEAPON_READY && weaponstate != WEAPON_FIRING )
			return false;
	}
	else
	{
		if ( weaponstate != WEAPON_READY )
			return false;
	}

	if ( hz_sim::IsThermalFedWeapon( *this ) )
	{
		if ( hz_sim::IsThermalLocked( thermalState_ ) )
		{
			return false;
		}
		if ( mode == FIRE_MODE1 )
		{
			return true;
		}
	}

	// If the weapon doesn't take ammo, we're always ready.
	str ammotype = GetAmmoType( ( firemode_t )mode );
	if ( ammotype == "None" )
		return true;
	
	//if ( usesameclip )
	//	mode = FIRE_MODE1;
	
	if ( HasAmmo( mode ) )
	{
		return true;
	}
	
	if ( hasNoAmmoMode( mode ) )
	{
		return true;
	}
	
	if ( playsound && ( level.time > next_noammo_time ) && ( AmmoAvailable( mode ) < ammorequired[mode] ) )
	{
		Sound( "snd_noammo" );
		next_noammo_time = level.time + 0.25f;

		// If this is a bot, wipe out the rest of his useless ammo in the clip to prevent confusion

		if ( owner && owner->isSubclassOf( Player ) )
		{
			/* if ( player->edict->svflags & SVF_BOT )
			{
				ammo_in_clip[ mode ] = 0;
			}
			else */
			{
				// Auto switch to phaser

				if ( shouldAutoSwitch( mode ) )
				{
					autoSwitch();
				}

			}
		}
	}

	return false;
}

//======================
//Weapon::Charge
//======================
void Weapon::Charge( firemode_t )
{
}

//======================
//Weapon::ReleaseFire
//======================
void Weapon::ReleaseFire( firemode_t mode, float charge_time )
{
	// Calculate and store off the charge fraction to use when the weapon actually shoots
	
	// Clamp to max_charge_time
	if ( charge_time > max_charge_time[mode] )
		charge_fraction = 1.0f;
	else
		charge_fraction = charge_time / max_charge_time[mode];
	
	// Call regular fire function
	Fire( mode );
}

//======================
//Weapon::Fire
//======================
// This function is called from the state machine
// to tell the tiki which weapon animation to play
// The tiki file will most likely post the "shoot" event
// shortly after this function is called
void Weapon::Fire( firemode_t mode )
{
	Event *done_event=NULL;
	firemode_t realmode;
	Vector pos;
	//char anim[128];
	str fireAnimName;
	
	// Sanity check the mode
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( !( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) ) )
		warning( "Weapon::Fire", "Invalid mode %d\n", mode );
	
	realmode = mode;
	
	// Override the firemode if we're a switch weapon
	if ( switchmode )
		mode = curmode;
	else
		curmode = mode;
	
	if ( next_fire_time[mode] > level.time )
		return;

	if ( hz_sim::IsThermalFedWeapon( *this ) && hz_sim::IsThermalLocked( thermalState_ ) )
		return;

	turnThinkOn();
	
	// Set the fire timer if we have one
	if ( fire_timer[mode] > 0.0f )
		next_fire_time[mode] = fire_timer[mode] + level.time;
	
	// If we are in loopfire mode, then we don't pass a DoneFiring event
	if ( !loopfire[mode] )
	{
		// The DoneFiring event requires to know the firing mode so save that off in the event
		done_event = new Event( EV_Weapon_DoneFiring );
		done_event->AddInteger( mode );
	}
	
	/*
	if ( fullanimfire[mode] )
	{
		donefiring = false;
		done_event = new Event ( EV_Weapon_DoneFiring );
		done_event->AddInteger( mode );
	}
	*/
	
	// Set the state of the weapon to FIRING
	weaponstate = WEAPON_FIRING;
	
	if ( shootingSkin )
		ChangeSkin( shootingSkin, true );
	
	// Cancel any old done firing events
	CancelEventsOfType( EV_Weapon_DoneFiring );
	
	// Play the correct animation
	if ( !switchmode )
	{
		if ( mode == FIRE_MODE1 )
			fireAnimName = "fire";
		//animate->RandomAnimate( "fire", done_event );
		else if ( mode == FIRE_MODE2 )
			fireAnimName = "alternatefire";
		//animate->RandomAnimate( "alternatefire", done_event );
	}
	else
	{
		//sprintf(anim,"fire_mode%d",(int)mode+1);
		fireAnimName = "fire_mode";
		fireAnimName += (int)mode+1;
		//if ( animate->HasAnim( anim ) )
		//	animate->RandomAnimate( anim, done_event );
	}
	
	if ( world && world->isThingBroken( item_name.c_str() ) )
	{
		fireAnimName += "_broken";
		animate->RandomAnimate( fireAnimName.c_str(), done_event );
		return;
	}
	else if ( !HasAmmo( mode ) && hasNoAmmoMode( mode ) && !( hz_sim::IsThermalFedWeapon( *this ) && mode == FIRE_MODE1 ) )
	{
		fireAnimName += "_noammo";
	}
	else if ( _spreadTime[ mode ] && _spreadAnims[ mode ] )
	{
		float firingTime;
		int animNum;

		firingTime = level.time - startfiretime;

		animNum = 1 + ( firingTime / _spreadTime[ mode ] ) * ( _spreadAnims[ mode ] + 1 );

		if ( animNum > _spreadAnims[ mode ] )
			animNum = _spreadAnims[ mode ];

		fireAnimName += "_spread";
		fireAnimName += animNum;
	}
	
	animate->RandomAnimate( fireAnimName.c_str(), done_event );
	
	// Use up the appropriate amount of ammo, it's already been checked that we have enough
	//if ( usesameclip )
	//	mode = FIRE_MODE1;
	
	if ( !loopfire[mode] )
	{
		if ( ammorequired[mode] != ammorequired[realmode] )
			UseAmmo(ammorequired[realmode], mode);
		else
			UseAmmo( ammorequired[mode], mode );
		if ( mode != realmode )
		{
			if ( burstmode[realmode] )
				burstcount -= ammorequired[realmode];
		}
	}
}

//======================
//Weapon::ClientFireDone
//======================
void Weapon::ClientFireDone( void )
{
	// This is called when the client's firing animation is done
}

//======================
//Weapon::DoneFiring
//======================
void Weapon::DoneFiring( Event * )
{
	/*
	firemode_t mode = (firemode_t)ev->GetInteger( 1 );

  
	if ( fullanimfire[mode] )
	{
		donefiring = true;	
		return;
	}
	*/
	
	if ( shootingSkin )
		ChangeSkin( shootingSkin, false );
	
	// This is called when the weapon's firing animation is done 
	// If this weapon has a fire_stop animation, play it (tiki will force us back to idle)
	if ( animate->HasAnim("fire_stop") )
		animate->RandomAnimate("fire_stop");
	else
		ForceIdle();
	
	// Check to see if the auto_putaway flag is set, and the weapon is out of ammo.  If so, then putaway the
	// weapon.
	if (
		( !HasAmmo( FIRE_MODE1 )   || ( !stricmp( ammo_type[ FIRE_MODE1 ], "None" ) ) ) &&
		( !HasAmmo( FIRE_MODE2 ) || ( !stricmp( ammo_type[ FIRE_MODE2 ], "None" ) ) ) &&
		auto_putaway
		)
	{
		PutAway();
	}
}

//======================
//Weapon::DoneReloading
//======================
void Weapon::DoneReloading( Event *ev )
{
	int         amount;
	int         amount_used;
	firemode_t  mode;
	firemode_t  clipToUse;
	
	// Get the mode from the passed in event
	mode = (firemode_t)ev->GetInteger( 1 );
	
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );
	
	if ( !( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) ) )
		warning( "Weapon::DoneReloading", "Invalid mode %d\n", mode );
	
	// Determine which clip to use
	if ( usesameclip )
		clipToUse = FIRE_MODE1;
	else
		clipToUse = mode;
	
	// Calc the amount the clip should get
	amount = ammo_clip_size[clipToUse] - ammo_in_clip[clipToUse];
	
	assert( owner );
	if ( owner && owner->isClient() && !UnlimitedAmmo( mode ) )
	{
		// use up the ammo from the player
		amount_used = owner->UseAmmo( ammo_type[mode], amount );
		
		// Stick it in the clip
		if ( ammo_clip_size[clipToUse] )
			ammo_in_clip[clipToUse] = amount_used + ammo_in_clip[clipToUse];
		
		assert( ammo_in_clip[clipToUse] <= ammo_clip_size[clipToUse] );
		if ( ammo_in_clip[clipToUse] > ammo_clip_size[clipToUse] )
			ammo_in_clip[clipToUse] = ammo_clip_size[clipToUse];
		
		if ( burstmode[curmode] && ( ammo_in_clip[clipToUse] >= burstcountmax ) )
			burstcount = burstcountmax;
	}
	owner->AmmoAmountInClipChanged( ammo_type[mode], ammo_in_clip[clipToUse] );
	
	ForceIdle();
}

void Weapon::DoneReloadingBurst( Event *ev )
{
	//int         amount;
	//int         amount_used;
	firemode_t  mode;
	int		inBurstMode;
	firemode_t clipToUse; 

	// Get the mode from the passed in event
	mode = (firemode_t)ev->GetInteger( 1 );

	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );

	if ( !( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) ) )
		warning( "Weapon::DoneReloading", "Invalid mode %d\n", mode );

	// If we need to do a REAL reload (not a burst reload) we skip the test
	// altogether.
	firemode_t realmode = mode;
	//if ( usesameclip )
	//	mode = FIRE_MODE1;

	// Make sure we are actually in burst mode

	inBurstMode = false;

	if ( switchmode )
		inBurstMode = burstmode[curmode];
	else
		inBurstMode = burstmode[realmode];

	if ( !inBurstMode )
		return;

	// Add to the burst count

	int tmpamount = 0;
	Ammo *ammo;

	ammo = owner->FindAmmoByName( ammo_type[mode] );

	if ( ammo ) 
	{
		tmpamount = owner->AmmoCount( ammo_type[mode] );
		
		// Try the clip ammo if we have none in our main inventory

		if ( usesameclip )
			clipToUse = FIRE_MODE1;
		else
			clipToUse = mode;

		if ( tmpamount == 0 ) 
			tmpamount = ammo_in_clip[clipToUse];

		if ( tmpamount > burstcountmax )
			burstcount = burstcountmax;
		else 
			burstcount = tmpamount;
		
		// We're out of ammo

		if ( burstcount == 0 )
			burstcount = -1;

		ForceIdle();
		return;
	}
}

qboolean Weapon::CheckReload( void )
{
	return CheckReload( curmode );
}

//======================
//Weapon::CheckReload - Checks to see if we NEED to reload the weapon
//======================
qboolean Weapon::CheckReload( firemode_t mode )
{
	int inBurstMode;
	firemode_t clipToUse;

	// Check to see if the weapon needs to be reloaded
	assert( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) );

	if ( !( ( mode >= 0 ) && ( mode < MAX_FIREMODES ) ) )
	{
		warning( "Weapon::CheckReload", "Invalid mode %d\n", mode );
		return false;
	}

	if ( !_autoReload )
	{
		return false;
	}

	if ( UnlimitedAmmo( mode ) )
	{
		return false;
	}

	if ( putaway )
	{
		return false;
	}

	if ( weaponstate != WEAPON_READY )
		return false;

	if ( hz_sim::IsThermalFedWeapon( *this ) )
	{
		if ( hz_sim::IsThermalLocked( thermalState_ ) )
		{
			return false;
		}
		if ( mode == FIRE_MODE1 && AmmoAvailable( mode ) < ammorequired[mode] )
		{
			return false;
		}
	}
	
	// If we're a burst mode weapon, see if we need to "reload"

	inBurstMode = false;

	if ( switchmode )
		inBurstMode = burstmode[curmode];
	else
		inBurstMode = burstmode[mode];

	firemode_t oldmode = mode;

	if ( inBurstMode && ( weaponstate != WEAPON_RELOADING ) && ( burstcount <= 0 ) )
	{
		Event *doneReloadingEvent;
		doneReloadingEvent = new Event( EV_Weapon_DoneReloadingBurst );
		doneReloadingEvent->AddInteger( oldmode );

		if ( _burstModeDelay[ mode ] > 0.0f )
		{
			animate->RandomAnimate( "reload_burst" );
			PostEvent( doneReloadingEvent, _burstModeDelay[ mode ] );
		}
		else
		{
			animate->RandomAnimate( "reload_burst", doneReloadingEvent );
		}

		weaponstate = WEAPON_RELOADING;
		return true;
	}

	mode = oldmode;

	if ( usesameclip )
		clipToUse = FIRE_MODE1;
	else
		clipToUse = mode;

	if ( ammo_clip_size[clipToUse] && ( ammo_in_clip[clipToUse] < ammorequired[mode] ) && ( AmmoAvailable( mode ) >= ammorequired[mode] ) )
	{
		Event *ev1;

		ev1 = new Event( EV_Weapon_DoneReloading );
		ev1->AddInteger( mode );

		if ( animate->HasAnim( "reload_normal" ) )
		{
			weaponstate = WEAPON_RELOADING;
			animate->RandomAnimate( "reload_normal", ev1 );
		}
		else
		{
			ProcessEvent( ev1 );
		}
		return true;
	}

	// We're a regenerating weapon out of ammo
	/* if ( !AmmoAvailable(mode) && ( regenAmount > 0 ) )
	{
		Event *ev1;

		ev1 = new Event( EV_Weapon_DoneReloading );
		ev1->AddInteger( mode );

		if ( animate->HasAnim( "idle_special" ) )
		{
			weaponstate = WEAPON_RELOADING;
			animate->RandomAnimate( "idle_special", ev1 );
		}
		else
		{
			ProcessEvent( ev1 );
		}
		return true;
	} */

	return false;
}

//======================
//Weapon::ForceReload - Reload the clip if it's not full already
//======================
qboolean Weapon::ForceReload( void )
{
	// Only primary mode can reload
	firemode_t mode = FIRE_MODE1;
	firemode_t clipToUse;

	if ( hz_sim::IsThermalFedWeapon( *this ) )
	{
		if ( thermalState_.phase == hz_sim::ThermalPhase::Overheated )
		{
			hz_sim::TryActiveCool( thermalState_ );
			return true;
		}
		if ( thermalState_.phase == hz_sim::ThermalPhase::VentPenalty )
		{
			return false;
		}
	}
	
	// Weapon has to be in the ready state

	if ( !canReload() )
		return false;
	
	// Make sure it's not put away
	if ( putaway )
		return false;
	
	// We can't reload regenerating weapons
	if ( _regenAmount[ FIRE_MODE1 ] > 0 )
		return false;
	
	if ( usesameclip )
		clipToUse = FIRE_MODE1;
	else
		clipToUse = mode;
	
	// If our clip is not full and we have ammo available...
	// HACK: targetidle is currently only used on the TOW weapon,
	// so instead of making an entirely new event JUST for this, we use it here.
	if ( ( ( ammo_clip_size[clipToUse] != ammo_in_clip[clipToUse] ) && AmmoAvailable( mode ) ) || targetidle)
	{
		Event *ev1;
		
		ev1 = new Event( EV_Weapon_DoneReloading );
		ev1->AddInteger( mode );
		
		if ( animate->HasAnim( "reload_normal" ) )
		{
			weaponstate = WEAPON_RELOADING;
			animate->RandomAnimate( "reload_normal", ev1 );
		}
		else
		{
			ProcessEvent( ev1 );
		}
		return true;
	}
	
	return false;
}

//======================
//Weapon::Idle
//======================
void Weapon::Idle( Event * )
{
	ForceIdle();
}

//======================
//Weapon::WeaponSound
//======================
void Weapon::WeaponSound( Event *ev )
{
	Event *e;
	
	// Broadcasting a sound can be time consuming.  Only do it once in a while on really fast guns.
	if ( nextweaponsoundtime > level.time )
	{
		if ( owner )
		{
			owner->BroadcastSound(SOUND_RADIUS, SOUNDTYPE_WEAPONFIRE);;
		}
		else
		{
			BroadcastSound(SOUND_RADIUS, SOUNDTYPE_WEAPONFIRE);;
		}
		return;
	}
	
	if ( owner )
	{
		e = new Event( ev );
		owner->ProcessEvent( e );
	}
	else
	{
		Item::BroadcastSound();
	}
	
	// give us some breathing room
	nextweaponsoundtime = level.time + 0.4f;
}

qboolean Weapon::HasFullClip( void )
{
	firemode_t mode = FIRE_MODE1;
	firemode_t clipToUse;
	
	if ( usesameclip )
		clipToUse = FIRE_MODE1;
	else
		clipToUse = mode;
	
	if ( ammo_in_clip[clipToUse] == ammo_clip_size[clipToUse] )
		return true;
	
	return false;
}

// Target Idle Weapon functions
void Weapon::TargetIdle( Event * )
{
	targetidle = true;
}

void Weapon::TargetIdleThink( Event * )
{
	CancelEventsOfType( EV_Weapon_TargetIdleThink );
	
	// HACK sortof: If the weapon is playing it's put away animation,
	// we don't do this event.  For some reason a CancelEventsOfType
	// call in the Putaway function failed to cancel this event.
	if  ( animate->GetName() == "putaway" )
		return;
	
	PostEvent( EV_Weapon_TargetIdleThink, TargetIdleTime );
	
	Sentient *owner;
	Player *player;
	owner = this->owner;
	assert( owner );
	
	if ( owner->isSubclassOf( Player ) )
	{
		player = ( Player * )owner;
		Vector pos, forward, right, up, endpoint, vorg;   
		GetMuzzlePosition( &pos, &forward, &right, &up );
		vorg = player->origin;
		vorg.z += player->viewheight;
		
		endpoint = vorg + (forward * 4000.0f);
		trace_t trace = G_Trace( pos, vec_zero, vec_zero, endpoint, player, MASK_SHOT, true, "Weapon::TargetIdleThink" );
		if ( trace.ent && ( trace.entityNum != ENTITYNUM_WORLD ) && trace.ent->entity->isSubclassOf( Sentient ))
		{
			if ( !trace.ent->entity->deadflag )
			{
				if ( !strstr(animate->GetName(), "idle_target") )
					animate->RandomAnimate( "idle_target" );
				targetidleflag = true;
			}
			return;
		}
		else 
		{
			if ( targetidleflag )
			{
				targetidleflag = false;
				ForceIdle();
			}
		}
			
	}
}
// ****************************

// Weapon Mode switching functions
void Weapon::SwitchMode( void )
{
	char anim[128];
	
	Event *ev1;
	ev1 = new Event( EV_Weapon_DoneSwitchToMiddle );
	
	snprintf( anim, sizeof( anim ), "switch_mode%d_neutral", (int)curmode + 1 );
	
	if ( animate->HasAnim( anim ) )
	{
		weaponstate = WEAPON_SWITCHINGMODE;
		animate->RandomAnimate( anim, ev1 );
	}
	else
	{
		ProcessEvent( ev1 );
	}
}

void Weapon::DoneSwitchToMiddle( Event * )
{
	int mode;
	char anim[128];
	
	Event *ev1;
	ev1 = new Event( EV_Weapon_DoneSwitching );
	
	if ( curmode == maxmode )
		mode = FIRE_MODE1;
	else
		mode = (int)curmode + 1;
	
	snprintf( anim, sizeof( anim ), "switch_mode%d", mode );
	
	if ( animate->HasAnim( anim ) )
	{
		weaponstate = WEAPON_SWITCHINGMODE;
		animate->RandomAnimate( anim, ev1 );
	}
	else
	{
		ProcessEvent( ev1 );
	}
}

void Weapon::DoneSwitching( Event * )
{
	if ( curmode == maxmode )
		curmode = FIRE_MODE1;
	else
		curmode = (firemode_t)((int)curmode + 1);
	
	weaponstate = WEAPON_READY;
	
	// Clear our fire timer
	INITIALIZE_WEAPONMODE_VAR(next_fire_time, 0.0);
	
	ForceIdle();
}

qboolean Weapon::IsDoneFiring()
{
	return donefiring;
}

//----------------------------------------------------------------
// Name:			StartFiring
// Class:			Weapon
//
// Description:		Sets the start time used for bullet spread (for repeating weapons, this should be set in a prefire state)
//
// Parameters:		Event *ev
//
// Returns:			none
//----------------------------------------------------------------
void Weapon::StartFiring( Event * )
{
	startfiretime = level.time;
}

void Weapon::FinishedFiring( Event *ev )
{
	int oldDoneFiring;

	oldDoneFiring = donefiring;

	donefiring = ev->GetInteger( 1 );

	if ( shootingSkin )
		ChangeSkin( shootingSkin, false );

	if ( donefiring && !oldDoneFiring )
	{
		CheckReload();
	}
}

void Weapon::Zoom( Event * )
{
	Player *player = NULL;
	
	if ( owner && owner->isSubclassOf( Player ) )
		player = (Player *)(Sentient *)owner;
	
	if ( !player )
		return;
	
	if ( zoomed )
	{
		endZoom();
	}
	else
	{
		zoomfov = startzoom;
		startzoomtime = level.time;
		zoomed = true;
		
		player->SetFov( zoomfov, true );
		player->client->ps.pm_flags |= PMF_ZOOM;

	}
}

void Weapon::endZoom( Event * )
{
	if ( zoomed )
		_lastZoomFov = zoomfov;
	else
		_lastZoomFov = sv_defaultFov->value;

	endZoom();
}

void Weapon::rezoom( Event * )
{
	Player *player = NULL;
	
	if ( owner && owner->isSubclassOf( Player ) )
		player = (Player *)(Sentient *)owner;
	
	if ( !player )
		return;

	if ( _lastZoomFov < sv_defaultFov->value )
	{
		zoomed = true;
		zoomfov = _lastZoomFov;
			
		player->SetFov( zoomfov, true );
		player->client->ps.pm_flags |= PMF_ZOOM;
	}
}

void Weapon::endZoom( void )
{
	Player *player = NULL;
	float defaultFov;
	
	if ( owner && owner->isSubclassOf( Player ) )
		player = (Player *)(Sentient *)owner;
	
	if ( !player )
		return;

	defaultFov = player->getDefaultFov();

	player->SetFov( defaultFov, true );
		
	//remove the player client zoom flag
	player->client->ps.pm_flags &= ~PMF_ZOOM;

	//gi.SendServerCommand(player->entnum, "stufftext \"ui_removehud zoomhud\"\n");
	player->removeHud( "zoomhud" );

	_zoomStage = ZOOM_NORMAL_FOV;
	zoomed = false;
}

void Weapon::IncrementZoom( Event* )
{
	
	if(!zoomed)
		return;
	
	Player *player = NULL;
	
	if ( owner && owner->isSubclassOf( Player ) )
		player = (Player *)(Sentient *)owner;
	
	float zoomPercentage = ((float)level.time - startzoomtime) / zoomtime;
	zoomfov = ((endzoom - startzoom) * zoomPercentage) + startzoom;
	if(zoomfov < endzoom)
		zoomfov = endzoom;
	
	player->SetFov( zoomfov, true );
}

void Weapon::changeZoomStage( float firstZoom, float secondZoom )
{
	Player* player = NULL;

	if ( owner && owner->isSubclassOf( Player ) )
		player = (Player *)(Sentient *)owner;

	if(player == NULL)
		return;

	// Move to next zoom stage

	switch( _zoomStage )
	{
		case ZOOM_NORMAL_FOV:
			_zoomStage = ZOOM_STAGE_1;
			player->SetFov( firstZoom, true );
			player->addHud( "zoomhud" );
			break;

		case ZOOM_STAGE_1:
			_zoomStage = ZOOM_STAGE_2;
			player->SetFov( secondZoom, true );
			player->addHud( "zoomhud" );
			break;

		case ZOOM_STAGE_2:
			_zoomStage = ZOOM_NORMAL_FOV;
			endZoom();
			return;

		default:
			break;
	}

	player->client->ps.pm_flags |= PMF_ZOOM;
}

//----------------------------------------------------------------
// Name:			updateViewShake
// Class:			Weapon
//
// Description:		Updates the view shake angles
//
// Parameters:		none
//
// Returns:			none
//----------------------------------------------------------------
void Weapon::updateViewShake( void )
{
	if ( _viewShakeMagnitude[ curmode ] > 0.0f )
	{
		// Apply simple view shake

		viewShake[ PITCH ] = G_CRandom() * _viewShakeMagnitude[ curmode ];
		viewShake[ YAW ]   = G_CRandom() * _viewShakeMagnitude[ curmode ];
		viewShake[ ROLL ]  = G_CRandom() * _viewShakeMagnitude[ curmode ] * 1.5;
	}
	else if ( ( _viewMinShake[ curmode ] != vec_zero ) || ( _viewMaxShake[ curmode ] != vec_zero ) )
	{
		Vector minShake;
		Vector maxShake;

		// Apply advanced view shake

		minShake = _viewMinShake[ curmode ];
		maxShake = _viewMaxShake[ curmode ];

		if ( _viewShakeOverride[ curmode ] )
		{
			viewShake[ PITCH ] = G_Random() * ( maxShake[ PITCH ] - minShake[ PITCH ] ) + minShake[ PITCH ];
			viewShake[ YAW   ] = G_Random() * ( maxShake[ YAW   ] - minShake[ YAW   ] ) + minShake[ YAW   ];
			viewShake[ ROLL  ] = G_Random() * ( maxShake[ ROLL  ] - minShake[ ROLL  ] ) + minShake[ ROLL  ];
		}
		else
		{
			viewShake[ PITCH ] += G_Random() * ( maxShake[ PITCH ] - minShake[ PITCH ] ) + minShake[ PITCH ];
			viewShake[ YAW   ] += G_Random() * ( maxShake[ YAW   ] - minShake[ YAW   ] ) + minShake[ YAW   ];
			viewShake[ ROLL  ] += G_Random() * ( maxShake[ ROLL  ] - minShake[ ROLL  ] ) + minShake[ ROLL  ];
		}

		for ( int i = 0 ; i < 3 ; i++ )
		{
			if ( viewShake[ i ] > _maxViewShakeChange )
				viewShake[ i ] = _maxViewShakeChange;
			else if ( viewShake[ i ] < -_maxViewShakeChange )
				viewShake[ i ] = -_maxViewShakeChange;

		}
	}
}

void Weapon::startViewShake( Event * )
{
	startViewShake();
}
void Weapon::startViewShake( void )
{
	if ( ( _viewShakeMagnitude[ curmode ] > 0.0f ) || ( _viewMinShake[ curmode ] != vec_zero ) || ( _viewMaxShake[ curmode ] != vec_zero ) )
	{
		//CancelEventsOfType( EV_Weapon_ClearViewShake );

		updateViewShake();

		//if ( _viewShakeDuration[ curmode ] > FRAMETIME )
		{
			CancelEventsOfType( EV_Weapon_ReduceViewShake );
			PostEvent( EV_Weapon_ReduceViewShake, FRAMETIME );
			//PostEvent( EV_Weapon_ReduceViewShake, 0.25 );
		}

		//PostEvent( EV_Weapon_ClearViewShake, _viewShakeDuration[ curmode ] );
	}
}

void Weapon::reduceViewShake( Event * )
{
	int i;
	bool repost;

	// Reduce the viewShake

	viewShake *= powf( 0.75f, FRAMETIME / 0.05f );

	// Determine if we should do reduce the viewShake next frame

	repost = false;

	for ( i = 0 ; i < 3 ; i++ )
	{
		if ( ( viewShake[ i ] > 0.1f ) || ( viewShake[ i ] < -0.1f ) )
		{
			repost = true;
		}
	}

	if ( repost )
	{
		PostEvent( EV_Weapon_ReduceViewShake, FRAMETIME );
	}
	else
	{
		viewShake = vec_zero;
	}
}

//--------------------------------------------------------------
// Name:		AdvancedMeleeAttack
// Class:		Weapon
//
// Description:	Does some literal melee damage based on the weapon itself.
//				Weapon angles (except Z) are taken into account, and we
//				utilize the meleestart and meleeend events to apply damage
//				properly to enemies in a single swipe.  The melee trace goes
//				between the two WEAPON tags passed in.
//
// Parameters:	const char* tag1 -- The first tag to do the melee trace from
//				const char* tag2 -- The second tag to do the melee trace from
//
// Returns:		None
//--------------------------------------------------------------
void Weapon::AdvancedMeleeAttack(const char* tag1, const char* tag2, bool criticalHit)
{
	Vector startpoint, endpoint;
	Vector tagpos, tagpos2, vect;
	float damage, knockback;
	meansOfDeath_t meansofdeath;
	
	// New Melee Combat code
	GetActorMuzzlePosition(&tagpos, NULL, NULL, NULL, tag1); // Get the position of the first tag
	GetActorMuzzlePosition(&tagpos2, NULL, NULL, NULL, tag2); // Get the position of the second tag
	startpoint = tagpos2;
	vect = tagpos - tagpos2;
	vect.z = 0;
	vect.normalize();
	endpoint = startpoint + (vect*48);
	
	// Debug line
	//G_DebugLine(startpoint, endpoint, 0.5, 1.0, 0.5, 1.0);
	
	damage = bulletdamage[FIRE_MODE1] * GetPlayerAlertWeaponMult( owner );
	knockback = bulletknockback[FIRE_MODE1];
	
	meansofdeath = GetMeansOfDeath( FIRE_MODE1 );
	
	if ( owner->isSubclassOf( Player ) )
	{
		Player *player = (Player *)(Sentient *)owner;
		
		meansofdeath = player->changetMeansOfDeath( meansofdeath );
		
		damage = player->getDamageDone( damage, meansofdeath, true );
		
		knockback = (knockback + player->GetPlayerKnockback()) * player->GetKnockbackMultiplier();
	}
	
	Sentient *owner;
	Player *player;
	owner = this->owner;
	assert( owner );
	if ( owner->isSubclassOf( Player ) )
	{
		player = ( Player * )owner;
		if ( !player->in_melee_attack )
			meleeVictims.ClearObjectList();
	}
	
	if ( !MeleeAttack( startpoint, endpoint, damage, owner, meansofdeath, 15.0f, -45.0f, 45.0f, knockback, true, &meleeVictims, this, criticalHit ) )
	{
		// Try to hit the world since we didn't do any damage to anything
		trace_t trace = G_Trace( startpoint, Vector( -8.0f, -8.0f, -8.0f ), Vector( 8.0f, 8.0f, 8.0f ), endpoint, owner, MASK_MELEE, false, "Weapon::Shoot" );
		
		Entity *victim = G_GetEntity( trace.entityNum );
		
		if ( victim && ( ( victim == world ) || ( victim->takedamage == DAMAGE_NO ) ) )
		{
			vec3_t  newangles;
			vectoangles( trace.plane.normal, newangles );
			WorldHitSpawn( FIRE_MODE1, trace.endpos, newangles, 0.1f );
			str realname = this->GetRandomAlias( "impact_world" );
			if ( realname.length() > 1 )
				this->Sound( realname, CHAN_VOICE );
		}
	}
	
	if ( !quiet )
	{
		if ( next_noise_time <= level.time )
		{
			BroadcastSound();
			next_noise_time = level.time + 1.0f;
		}
	}
}

//----------------------------------------------------------------
// Name:			applySpread
// Class:			Weapon
//
// Description:		Applies the weapons spread to the angles
//
// Parameters:		const Vector &pos				- position of the muzzle
//					Vector *forward					- forward vector of the muzzle
//					Vector *right					- right vector of the muzzle
//					Vector *up						- up vector of the muzzle
//
// Returns:			none
//----------------------------------------------------------------

void Weapon::applySpread( Vector *forward, Vector *right, Vector *up )
{
	Vector spread;

	if (( !forward ) || (!up) || (!right))
		return;

	spread = getSpread();
	
	// figure the new projected impact point based upon computed spread
	*forward = ( *forward * bulletrange[curmode]) + 
		( *right * G_CRandom( spread.x ) ) +
		( *up * G_CRandom( spread.y ) );
	
	// after figuring spread location, re-normalize vectors
	forward->normalize();
	*right = Vector::Cross(*forward,*up);
	*up = Vector::Cross(*right,*forward);	
}

Vector Weapon::getSpread( void )
{
	Vector spread;
	
	// compute the spread if it's time-variant

	if ( endbulletspread[ curmode ].z )
	{
		float timemult = (level.time - startfiretime) / endbulletspread[curmode].z;

		if (timemult > 1) // cap it so we don't get silly spread
			timemult = 1;

		spread.x = timemult * (endbulletspread[curmode].x - bulletspread[curmode].x) + bulletspread[curmode].x;
		spread.y = timemult * (endbulletspread[curmode].y - bulletspread[curmode].y) + bulletspread[curmode].y;
	}
	else
	{
		spread.x = bulletspread[curmode].x;
		spread.y = bulletspread[curmode].y;
	}

	return spread;
}

void Weapon::toggleProjectileControl( void )
{
	if ( _controllingProjectile )
	{
		// No longer control projectile

		_controllingProjectile = false;

		// Turn off sound

		StopLoopSound();

		// Turn off emitter

		clearCustomEmitter( _controlEmitterName );
	}
	else
	{
		// Control projectile now

		_controllingProjectile = true;

		// Turn on sound

		LoopSound( _controlSoundName );

		if ( !_controllingProjectileHidden )
		{
			// Turn on emitter

			setCustomEmitter( _controlEmitterName );
		}
	}
}
