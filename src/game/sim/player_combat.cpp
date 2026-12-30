//-----------------------------------------------------------------------------
//
//  $Logfile:: /Code/DLLs/game/player_combat.cpp                             $
// $Revision:: 40                                                             $
//   $Author:: Steven                                                         $
//     $Date:: 5/17/03 3:09p                                                  $
//
// Copyright (C) 1998 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Player combat system and combat utility functions
//

#include "_pch_cpp.h"
#include "player.h"
#include "weaputils.h"
#include "gameplaymanager.h"
#include "ammo.h"
#include "armor.h"
#include "doors.h"
#include "puzzleobject.h"
#include "trigger.h"
#include "teammateroster.h"
#include "squad_command.h"
#include "cloak_system.h"
#include "progression_system.h"
#include "ship_deck_graph.h"
#include "zerog_system.h"
#include "transporter_enhancer.h"
#include "weapon_overheat.h"
#include "phaser_modes.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace
{
struct SavedItemEntry
{
	std::string model;
	int amount = 1;
};

struct SavedAmmoEntry
{
	std::string name;
	int amount = 0;
	int maxAmount = 0;
};

struct SavedWeaponRuntime
{
	std::string name;
	hz_sim::WeaponThermalState thermal;
	int freqBand = 0;
	int phaserMode = 1;
};

struct PlayerReviveBackup
{
	bool valid = false;
	std::vector<SavedItemEntry> items;
	std::vector<SavedAmmoEntry> ammo;
	std::vector<SavedWeaponRuntime> weaponRuntime;
	std::string rightWeapon;
	std::string leftWeapon;
	std::string dualWeapon;
};

PlayerReviveBackup gReviveBackup;
bool gPassiveContextOwned = false;
float gShieldRegenAccum = 0.0f;

bool CanReviverStepSafely( const Actor& actor, const Vector& stepDir, float stepDist )
{
	const Vector probePos = actor.origin + stepDir * stepDist;
	const Vector startUp = actor.origin + Vector( 0.0f, 0.0f, 18.0f );
	const Vector probeUp = probePos + Vector( 0.0f, 0.0f, 18.0f );
	const trace_t wallTr = G_Trace( startUp, actor.mins, actor.maxs, probeUp, &actor,
									actor.edict->clipmask, false, "ReviverStepWall" );
	if ( wallTr.fraction < 0.85f || wallTr.startsolid || wallTr.allsolid )
	{
		return false;
	}
	const Vector probeDown = probePos - Vector( 0.0f, 0.0f, 48.0f );
	const trace_t floorTr = G_Trace( probeUp, actor.mins, actor.maxs, probeDown, &actor,
									 actor.edict->clipmask, false, "ReviverStepFloor" );
	return ( floorTr.fraction < 1.0f && !floorTr.startsolid && floorTr.plane.normal[2] >= 0.7f );
}

void ResolveContextFromPlayerLook(
	Player& pl,
	hz_sim::SquadContextKind& outKind,
	float outPos[3],
	int& outTargetEntNum,
	Actor*& outDownedAlly )
{
	trace_t tr;
	pl.GetViewTrace( tr, MASK_SHOT | MASK_USABLE, 2048.0f );
	outPos[0] = tr.endpos[0];
	outPos[1] = tr.endpos[1];
	outPos[2] = tr.endpos[2];

	outKind = hz_sim::SquadContextKind::HoldPosition;
	outTargetEntNum = -1;
	outDownedAlly = nullptr;

	if ( tr.ent && tr.ent->entity && tr.ent->entity != world )
	{
		Entity* hit = tr.ent->entity;
		outTargetEntNum = hit->entnum;
		if ( hit->isSubclassOf( Actor ) )
		{
			Actor* act = static_cast<Actor*>( hit );
			if ( act->actortype == IS_TEAMMATE && act->IsActorDowned() )
			{
				outKind = hz_sim::SquadContextKind::ReviveAlly;
				outDownedAlly = act;
			}
			else if ( act->actortype == IS_ENEMY || act->actortype == IS_MONSTER )
			{
				outKind = hz_sim::SquadContextKind::EngageTarget;
			}
		}
		else if ( hit->isSubclassOf( Door ) )
		{
			outKind = hz_sim::SquadContextKind::BreachDoor;
		}
		else if ( hit->isSubclassOf( PuzzleObject ) || hit->isSubclassOf( UseObject ) || hit->isSubclassOf( Trigger ) )
		{
			outKind = hz_sim::SquadContextKind::HackRepairConsole;
		}
	}

	if ( outKind == hz_sim::SquadContextKind::HoldPosition )
	{
		std::vector<hz_sim::BreachHazardSphere> hazards;
		hz_sim::ZeroGSystem::Get().GetActiveBreachHazards( hazards );
		for ( const hz_sim::BreachHazardSphere& h : hazards )
		{
			const float dx = outPos[0] - h.origin[0];
			const float dy = outPos[1] - h.origin[1];
			const float dz = outPos[2] - h.origin[2];
			const float r = h.radius + 96.0f;
			if ( dx * dx + dy * dy + dz * dz <= r * r )
			{
				outKind = hz_sim::SquadContextKind::SealBreach;
				outTargetEntNum = h.id;
				break;
			}
		}
	}
}
} // namespace

void Hz_ResetPlayerReviveBackup()
{
	gReviveBackup = PlayerReviveBackup{};
	gPassiveContextOwned = false;
	gShieldRegenAccum = 0.0f;
}

void Hz_ArchivePlayerReviveBackup( Archiver& arc )
{
	arc.ArchiveBool( &gReviveBackup.valid );
	str rw = gReviveBackup.rightWeapon.c_str();
	str lw = gReviveBackup.leftWeapon.c_str();
	str dw = gReviveBackup.dualWeapon.c_str();
	arc.ArchiveString( &rw );
	arc.ArchiveString( &lw );
	arc.ArchiveString( &dw );
	if ( arc.Loading() )
	{
		gReviveBackup.rightWeapon = rw.c_str();
		gReviveBackup.leftWeapon = lw.c_str();
		gReviveBackup.dualWeapon = dw.c_str();
	}

	int itemCount = static_cast<int>( gReviveBackup.items.size() );
	arc.ArchiveInteger( &itemCount );
	if ( arc.Loading() )
	{
		gReviveBackup.items.clear();
		if ( !arc.NoErrors() || itemCount < 0 || itemCount > 256 )
		{
			return;
		}
		gReviveBackup.items.resize( static_cast<size_t>( itemCount ) );
	}
	for ( int i = 0; i < itemCount; ++i )
	{
		str m = gReviveBackup.items[static_cast<size_t>( i )].model.c_str();
		arc.ArchiveString( &m );
		arc.ArchiveInteger( &gReviveBackup.items[static_cast<size_t>( i )].amount );
		if ( arc.Loading() )
		{
			gReviveBackup.items[static_cast<size_t>( i )].model = m.c_str();
		}
	}

	int ammoCount = static_cast<int>( gReviveBackup.ammo.size() );
	arc.ArchiveInteger( &ammoCount );
	if ( arc.Loading() )
	{
		gReviveBackup.ammo.clear();
		if ( !arc.NoErrors() || ammoCount < 0 || ammoCount > 128 )
		{
			return;
		}
		gReviveBackup.ammo.resize( static_cast<size_t>( ammoCount ) );
	}
	for ( int i = 0; i < ammoCount; ++i )
	{
		str n = gReviveBackup.ammo[static_cast<size_t>( i )].name.c_str();
		arc.ArchiveString( &n );
		arc.ArchiveInteger( &gReviveBackup.ammo[static_cast<size_t>( i )].amount );
		arc.ArchiveInteger( &gReviveBackup.ammo[static_cast<size_t>( i )].maxAmount );
		if ( arc.Loading() )
		{
			gReviveBackup.ammo[static_cast<size_t>( i )].name = n.c_str();
		}
	}

	int wrCount = static_cast<int>( gReviveBackup.weaponRuntime.size() );
	arc.ArchiveInteger( &wrCount );
	if ( arc.Loading() )
	{
		gReviveBackup.weaponRuntime.clear();
		if ( !arc.NoErrors() || wrCount < 0 || wrCount > 128 )
		{
			return;
		}
		gReviveBackup.weaponRuntime.resize( static_cast<size_t>( wrCount ) );
	}
	for ( int i = 0; i < wrCount; ++i )
	{
		SavedWeaponRuntime& wr = gReviveBackup.weaponRuntime[static_cast<size_t>( i )];
		str wn = wr.name.c_str();
		arc.ArchiveString( &wn );
		hz_sim::ArchiveThermalState( arc, wr.thermal );
		arc.ArchiveInteger( &wr.freqBand );
		arc.ArchiveInteger( &wr.phaserMode );
		if ( arc.Loading() )
		{
			wr.name = wn.c_str();
		}
	}
}

Entity * Player::FindClosestEntityInRadius( const float horizontalFOVDegrees, const float verticalFOVDegrees, const float maxDistance )
{
	Vector torsoForward;
	Vector torsoRight;
	Vector torsoUp;

	torsoAngles.AngleVectors( &torsoForward, &torsoRight, &torsoUp );

	const float horizontalFOVComponent = static_cast<float>( sin( DEG2RAD( horizontalFOVDegrees / 2.0f ) ) );
	const float verticalFOVComponent = static_cast<float>( sin( DEG2RAD( verticalFOVDegrees / 2.0f ) ) );

	Entity   *bestEntity=NULL;
	float    bestDistance = maxDistance;
	
	// Find closest enemy in radius
	Entity   *currentEntity = NULL;
	
	while( ( currentEntity = findradius( currentEntity, centroid, maxDistance ) ) != NULL )
	{
		bool validEntity = false;
		
		if ( currentEntity->flags & FL_AUTOAIM )
		{
			validEntity = true;
		}
		else if ( currentEntity->isSubclassOf( Actor ) && !currentEntity->deadflag )
		{
			Actor *actor = static_cast<Actor *>( currentEntity );
			
			if ( ( actor->actortype == IS_ENEMY ) && actor->CanTarget() && !( actor->bind_info && actor->bind_info->bindmaster ) && ( actor->edict->s.parent == ENTITYNUM_NONE ) )
				validEntity = true;
		}
		
		if ( validEntity )
		{
			// Check to see if the enemy is closest to us
			Vector delta( currentEntity->centroid - centroid );

			const float dist = delta.length();
			
			if ( dist < bestDistance )
            {
				delta.normalize();
				
				// It's close, now check to see if it's in our FOV.
				const float forwardDot = DotProduct( torsoForward, delta );
				const float horizontalDot = DotProduct( torsoRight, delta );
				const float verticalDot = DotProduct( torsoUp, delta );
				
				if ( 
					forwardDot > 0.0f &&
					fabs(horizontalDot) < horizontalFOVComponent &&
					( (fabs(verticalDot) < verticalFOVComponent) || ( dist < 96.0f ) )
					)
				{
					trace_t trace;
					// Do a trace to see if we can get to it
					trace = G_Trace( centroid,
						vec_zero,
						vec_zero,
						currentEntity->centroid,
						NULL,
						MASK_OPAQUE,
						false,
						"FindClosestEntityInRadius" );
					
					if ( trace.ent || ( trace.fraction == 1 ) )
					{
						// dir = delta;
						bestEntity  = currentEntity;
						bestDistance = dist;
					}
				}
            }
		}
	}
	return bestEntity;
}

bool IsValidHeadTarget( const Entity &entity)
{
	if ( entity.isSubclassOf( Actor ) && !entity.deadflag )
	{
		const Actor &actor = static_cast<const Actor &>( entity );
		if ( ( actor.actortype == IS_ENEMY ) && actor.CanTarget() && ! ( actor.bind_info && actor.bind_info->bindmaster ) && ( actor.edict->s.parent == ENTITYNUM_NONE ) )
		{
			return true;
		}
	}
	else if ( entity.isSubclassOf( Item ) )
	{
		const Item &item = static_cast<const Item &>( entity );
		
		if ( !item.GetOwner() && !item.has_been_looked_at && entity.look_at_me)
		{
			return true;
		}
	}
	return false;
}

Entity* Player::FindHeadTarget( const Vector &origin, const Vector &forward, const float fov, const float maxdist ) 
{
	const int maximumNumberOfCandidates = 10;
	int numberOfCandidates=0;
	float validTargetRadiusSquared = maxdist * maxdist;
	float fovdot = cos( DEG2RAD( fov * 0.5f) );

	Container<Entity *> possibleHeadTargets;
	finishableList.FreeObjectList();

	for( gentity_t *currentEdict = active_edicts.next; currentEdict != &active_edicts && numberOfCandidates < maximumNumberOfCandidates; currentEdict = currentEdict->next )
	{
		Entity &currentEntity = *currentEdict->entity;
		if ( IsValidHeadTarget( currentEntity ) )
		{
      		Vector delta = ( currentEntity.centroid ) - origin;
			float lengthOfDeltaSquared = delta.lengthSquared();
			if ( lengthOfDeltaSquared < validTargetRadiusSquared )
			{
				// Headwatch Stuff
				delta.normalize();
				float dot = DotProduct( forward, delta );
				if ( dot > fovdot )
				{
					int insertionPoint = 1;
					const float distanceSquaredToCurrentEntity = Vector::DistanceSquared( origin, currentEntity.centroid );
					for ( ; insertionPoint < possibleHeadTargets.NumObjects(); insertionPoint++ )
					{
						if ( distanceSquaredToCurrentEntity < Vector::DistanceSquared( origin, possibleHeadTargets.ObjectAt( insertionPoint )->centroid ) )
						{
							break;
						}
					}
					numberOfCandidates++;
					possibleHeadTargets.InsertObjectAt( insertionPoint, &currentEntity );
				}

				// Finishable List -- If there's a finishable guy within 5 feet,
				// add him to the finishable list.
				if ( lengthOfDeltaSquared < 6400.0f ) // 5 feet
				{
					if ( currentEntity.isSubclassOf(Actor) )
					{
						Actor *act = (Actor*)&currentEntity;
						if ( act->IsFinishable() )
							finishableList.AddObject(act);
					}
				}
			}
		}
	}

	Entity *closestValidEntity = NULL;

	for (int i = 1; i <= possibleHeadTargets.NumObjects(); i++ )
	{
		Entity *currentCandidate = possibleHeadTargets.ObjectAt( i );
		trace_t trace = G_Trace( origin, vec_zero, vec_zero, currentCandidate->centroid, NULL, MASK_OPAQUE, false, "FindHeadTarget" );
		if ( ( trace.ent && trace.entityNum == currentCandidate->entnum ) || ( trace.fraction == 1.0f ) )
		{
			closestValidEntity = currentCandidate;
			break;
		}
	}
	return closestValidEntity;
}

//====================
//ActivateNewWeapon
//====================
void Player::ActivateNewWeapon( Event * )
{
	// Change the weapon to the currently active weapon as specified by useWeapon
	ChangeWeapon( newActiveWeapon.weapon, newActiveWeapon.hand );
	
	// Clear out the newActiveWeapon
	ClearNewActiveWeapon();
	
	// Clear out the holstered weapons
	holsteredWeapons[WEAPON_LEFT]  = NULL;
	holsteredWeapons[WEAPON_RIGHT] = NULL;
	holsteredWeapons[WEAPON_DUAL]  = NULL;
	
	// let the player know that our weapons are not holstered
	WeaponsNotHolstered();
}

//====================
//DeactivateWeapon
//====================
void Player::DeactivateWeapon( Event *ev )
{
	// Deactivate the weapon
	weaponhand_t hand;
	str   side;
	
	side = ev->GetString( 1 );
	
	hand = WeaponHandNameToNum( side );
	
	if ( hand == WEAPON_ERROR )
		return;
	
	Sentient::DeactivateWeapon( hand );
	
	if ( !GetActiveWeapon( WEAPON_LEFT ) && !GetActiveWeapon( WEAPON_RIGHT ) && !GetActiveWeapon( WEAPON_DUAL ) )
	{
		// let the player know our weapons are holstered
		WeaponsHolstered();
	}
}

//====================
//PutawayWeapon
//====================
void Player::PutawayWeapon( Event *ev )
{
	Weapon * weapon;
	weaponhand_t hand;
	str   side;
	
	side = ev->GetString( 1 );
	
	hand = WeaponHandNameToNum( side );
	
	if ( hand == WEAPON_ERROR )
		return;
	
	weapon = GetActiveWeapon( hand );
	if ( !weapon ) return;
	
	if ( weapon->isSubclassOf( Weapon ) )
	{
		weapon->targetidleflag = false;
		CancelEventsOfType( EV_Weapon_TargetIdleThink );

		weapon->PutAway();

		if ( gi.Anim_NumForName( weapon->edict->s.modelindex, "putaway" ) != -1 )
			weapon->SetAnim( "putaway", EV_Weapon_DonePutaway );
		else
			weapon->PostEvent( EV_Weapon_DonePutaway, 0.0f );
	}
}

//--------------------------------------------------------------
//
// Name:			useWeapon
// Class:			Player
//
// Description:		Find the weapon by name and use it in the specifed
//					hand.
//
// Parameters:		const char *weaponname -- name of the weapon to use
//					weaponhand_t hand -- Hand to use it in
//
// Returns:			None
//
//--------------------------------------------------------------
bool Player::useWeapon( const char *weaponname, weaponhand_t hand )
{
	Weapon *weapon;
	str name(weaponname);

	GameplayManager *gpm = GameplayManager::getTheGameplayManager();
	if ( gpm )
	{
		str objectName("CurrentPlayer.");
		objectName += name ;
		if ( gpm->hasProperty( objectName, "name" ) )
		{
			name = gpm->getStringValue( objectName, "name" );
		}
	}

	weapon = ( Weapon * )FindItem( name );

	// Check to see if player has the weapon
	if ( !weapon )
	{
		warning( "Player::useWeapon", "Player does not have weapon %s", weaponname );
		return false;
	}

	return useWeapon( weapon, hand );
}

bool Player::useWeapon( Weapon *weapon, weaponhand_t hand )
{
	Weapon * activeWeapon;
	
	if ( !weapon )
	{
		warning( "Player::useWeapon", "Null weapon used.\n" );
		return false;
	}
	
	// Check to see if we are already in the process of using a new weapon.
	//if ( newActiveWeapon.weapon )
	//{
	//	return false;
	//}
	
	// Check to see if weapon has ammo and if useNoAmmo is allowed
	if ( !weapon->HasAmmo( FIRE_MODE1 ) && !weapon->HasAmmo( FIRE_MODE2 ) && !weapon->GetUseNoAmmo() )
	{
		Sound( "snd_noammo" );
		return false;
	}
	
	// Check to see if the hand is allowed to have that weapon
	
	// WEAPON_ANY can be used in WEAPON_LEFT or WEAPON_RIGHT but not as a WEAPON_DUAL, so check for that first
	if ( ( hand == WEAPON_DUAL ) && ( weapon->GetHand() != hand ) )
    {
		warning( "Player::useWeapon", "Weapon %s is not allowed in %s", weapon->getName().c_str(), WeaponHandNumToName( hand ) );
		return false;
    }
	else if ( ( weapon->GetHand() != WEAPON_ANY ) && ( weapon->GetHand() != hand ) )
    {
		warning( "Player::useWeapon", "Weapon %s is not allowed in %s", weapon->getName().c_str(), WeaponHandNumToName( hand ) );
		return false;
    }
	
	// If the weapon we are wielding is a WEAPON_DUAL, then put away the left and right ones
	if ( weapon->GetHand() == WEAPON_DUAL )
	{
		activeWeapon = GetActiveWeapon( WEAPON_LEFT );
		if ( activeWeapon )
			activeWeapon->PutAway();
		activeWeapon = GetActiveWeapon( WEAPON_RIGHT );
		if ( activeWeapon )
			activeWeapon->PutAway();
	}
	
	// Check to see if a WEAPON_DUAL is being used and put it away if needed
	activeWeapon = GetActiveWeapon( WEAPON_DUAL );
	
	if ( activeWeapon && activeWeapon != weapon )
	{
		activeWeapon->PutAway();
		// we just want to put the dual handed weapon away
		if ( activeWeapon == weapon )
		{
			return false;
		}
	}
	
	// Now get the active weapon in the specified hand
	activeWeapon = GetActiveWeapon( hand );
	
	// Check to see if this weapon is already being used in this hand and just put it away and return
	if ( ( activeWeapon == weapon ) && ( !newActiveWeapon.weapon || newActiveWeapon.weapon == weapon ) )
	{
		// Set the putaway flag to true.  The state machine will then play the correct animation to put away the active weapon
		//activeWeapon->PutAway();
		return true;
	}
	
	// If activeWeapon is set, and it's not == weapon then put away this weapon
	/* 
	if ( activeWeapon )
	{
		// Set the putaway flag to true.  The state machine will then play the correct animation to put away the active weapon
		activeWeapon->PutAway();
	} 
	*/
	
	// Check to see if this weapon is being used in a different hand and put it away as well (if it's in a different hand)
	if ( IsActiveWeapon( weapon ) )
	{
		weapon->PutAway();
	}
	
	// Set the newActiveWeapon as the weapon specified, the state machine will play the appropriate animation and
	// trigger when to attach it to the player model.
	newActiveWeapon.weapon = weapon;
	newActiveWeapon.hand   = hand;
	return true;
}

//====================
//ActivateShield
//====================
void Player::ActivateShield( Event * )
{
	shield_active = true;
}

//====================
//DeactivateShield
//====================
void Player::DeactivateShield( Event * )
{
	shield_active = false;
}

//====================
//ShieldActive
//====================
qboolean Player::ShieldActive( void )
{
	return shield_active;
}

//====================
//LargeShieldActive
//====================
qboolean Player::LargeShieldActive( void )
{
	Weapon *weapon;
	qboolean large_shield_active=false;
	
	weapon = GetActiveWeapon( WEAPON_LEFT );
	if ( weapon && !str::icmp( weapon->item_name, "LargeShield" ) )
		large_shield_active = true;
	
	return shield_active && large_shield_active;
}

void Player::AcquireHeadTarget( void )
{
	vec3_t mat[3];
	Entity *new_head_target;
	Entity *ent;
	Item	 *item;
	
	// Find a good target
	
	if ( targetEnemy )
		head_target = targetEnemy;
	else
	{
		AnglesToAxis( headAngles, mat );
		
		// Make sure not to look at items too long
		
		if ( ( look_at_time <= level.time ) && head_target && head_target->isSubclassOf( Item ) )
		{
			item = (Item *)(Entity *)head_target;
			item->has_been_looked_at = true;
		}
		
		// Get the new head target
		new_head_target = FindHeadTarget( this->centroid, mat[0], 160.0f, 1000.0f );
		
		if ( !new_head_target )
		{
			head_target = NULL;
			return;
		}
		
		if ( new_head_target != head_target )
		{
			// If we were looking at an item and are not now, mark it as has been looked at
			
			if ( head_target && head_target->isSubclassOf( Item ) )
			{
				item = (Item *)(Entity *)head_target;
				item->has_been_looked_at = true;
			}
			
			// Set up new head target
			
			head_target = new_head_target;
			
			look_at_time = level.time + 5.0f;
			
			// Mark items near this one as looked at
			
			if ( head_target && head_target->isSubclassOf( Item ) )
			{
				ent = findradius( NULL, head_target->origin, 50.0f );
				
				while( ent )
				{
					if ( ent != head_target && ent->isSubclassOf( Item ) )
					{
						item = (Item *)ent;
						item->has_been_looked_at = true;
					}
					
					ent = findradius( ent, head_target->origin, 50.0f );
				}
			}
		}
	}
}

void Player::SetSquadStanceCmd( int stance )
{
	const int clamped = std::clamp( stance, 0, 3 );
	hz_sim::SquadCommandManager::Get().SetStance( static_cast<hz_sim::SquadStance>( clamped ) );
}

bool Player::ReviveNearestDownedAlly( void )
{
	for ( int i = 1; i <= ActiveList.NumObjects(); ++i )
	{
		Actor* act = ActiveList.ObjectAt( i );
		if ( !act || act->deadflag || !act->IsActorDowned() )
		{
			continue;
		}
		if ( ( act->origin - origin ).lengthSquared() <= 96.0f * 96.0f )
		{
			act->ReviveActorFromDowned();
			Sound( "snd_hypospray", CHAN_ITEM );
			return true;
		}
	}
	return false;
}

bool Player::ExecuteSquadContextTrace( void )
{
	hz_sim::SquadContextKind kind = hz_sim::SquadContextKind::HoldPosition;
	float hitPos[3]{};
	int targetEntNum = -1;
	Actor* downedAlly = nullptr;
	ResolveContextFromPlayerLook( *this, kind, hitPos, targetEntNum, downedAlly );

	if ( downedAlly && ( downedAlly->origin - origin ).lengthSquared() <= 96.0f * 96.0f )
	{
		downedAlly->ReviveActorFromDowned();
		Sound( "snd_hypospray", CHAN_ITEM );
	}

	auto& sq = hz_sim::SquadCommandManager::Get();
	gPassiveContextOwned = false;
	sq.SetContextTarget( kind, hitPos, targetEntNum );
	return sq.ExecuteContextAction();
}

void Player::ProcessTricorderScanProgression( void )
{
	const bool scannerActive = ( ( client && ( client->ps.pm_flags & PMF_SCANNER ) ) || getViewMode() != 0 );
	if ( !scannerActive )
	{
		return;
	}

	auto& prog = hz_sim::ProgressionSystem::Get();
	const float range = 512.0f * prog.GetTachyonRangeMultiplier();

	trace_t tr;
	GetViewTrace( tr, MASK_SHOT | MASK_USABLE, range );
	if ( tr.ent && tr.ent->entity && tr.ent->entity != world )
	{
		Entity* ent = tr.ent->entity;
		hz_sim::ResearchCategory cat = hz_sim::ResearchCategory::Tech;
		if ( ent->isSubclassOf( Actor ) )
		{
			Actor* act = static_cast<Actor*>( ent );
			if ( act->IsBorgActor() )
			{
				cat = hz_sim::ResearchCategory::Tech;
			}
			else if ( act->actortype == IS_ENEMY || act->actortype == IS_MONSTER )
			{
				cat = hz_sim::ResearchCategory::Tactical;
			}
			else
			{
				cat = hz_sim::ResearchCategory::Bio;
			}
		}
		const int spawnTimeMs = ent->edict
			? static_cast<int>( ent->edict->spawntime * 1000.0f + 0.5f )
			: 0;
		const uint64_t scanKey = hz_sim::ProgressionSystem::MakeEntityScanKey( ent->entnum, spawnTimeMs );
		prog.RecordTricorderScanKey( scanKey, cat, 1 );
	}

	auto& cloak = hz_sim::CloakSystemManager::Get();
	Entity* nearEnt = nullptr;
	while ( ( nearEnt = findradius( nearEnt, origin, range ) ) != nullptr )
	{
		if ( nearEnt == this || !nearEnt->isSubclassOf( Actor ) || nearEnt->deadflag )
		{
			continue;
		}
		if ( cloak.IsCloakCapable( nearEnt->entnum ) || cloak.GetState( nearEnt->entnum ) != hz_sim::CloakState::Revealed )
		{
			cloak.TriggerTachyonTag( nearEnt->entnum, 8.0f );
			cloak.SyncEntityFlags( nearEnt->entnum, nearEnt->edict->s.eFlags, nearEnt->edict->s.renderfx, nearEnt->edict->s.alpha );
		}
	}
}

bool Player::HandleDownedOnKilled( void )
{
	auto& sq = hz_sim::SquadCommandManager::Get();
	if ( !sq.CanEnterPlayerDowned() || !sq.EnterPlayerDowned() )
	{
		return false;
	}

	CancelEventsOfType( EV_Player_Dead );
	deadflag = DEAD_NO;
	health = 1.0f;
	takedamage = DAMAGE_NO;
	setMoveType( MOVETYPE_NONE );
	setContents( CONTENTS_BODY );
	edict->svflags &= ~SVF_DEADMONSTER;
	edict->clipmask = MASK_PLAYERSOLID;
	if ( client )
	{
		client->ps.pm_flags |= PMF_NO_MOVE;
	}
	ChangeMusic( "suspense", "normal", false );

	if ( gReviveBackup.valid && inventory.NumObjects() == 0 )
	{
		for ( const SavedItemEntry& entry : gReviveBackup.items )
		{
			if ( !entry.model.empty() )
			{
				giveItem( entry.model.c_str(), entry.amount, false );
			}
		}
		for ( const SavedAmmoEntry& a : gReviveBackup.ammo )
		{
			if ( !a.name.empty() )
			{
				GiveAmmo( a.name.c_str(), a.amount, false, a.maxAmount );
			}
		}
		if ( !gReviveBackup.dualWeapon.empty() )
		{
			useWeapon( gReviveBackup.dualWeapon.c_str(), WEAPON_DUAL );
		}
		else
		{
			if ( !gReviveBackup.rightWeapon.empty() )
			{
				useWeapon( gReviveBackup.rightWeapon.c_str(), WEAPON_RIGHT );
			}
			if ( !gReviveBackup.leftWeapon.empty() )
			{
				useWeapon( gReviveBackup.leftWeapon.c_str(), WEAPON_LEFT );
			}
		}
		for ( int i = 1; i <= inventory.NumObjects(); ++i )
		{
			Entity* ent = G_GetEntity( inventory.ObjectAt( i ) );
			if ( ent && ent->isSubclassOf( Weapon ) )
			{
				Weapon* w = static_cast<Weapon*>( ent );
				for ( const SavedWeaponRuntime& wr : gReviveBackup.weaponRuntime )
				{
					if ( !Q_stricmp( w->getName().c_str(), wr.name.c_str() ) )
					{
						w->GetThermalStateMutable() = wr.thermal;
						w->SetFreqBand( wr.freqBand );
						w->SetPhaserMode( static_cast<hz_sim::PhaserMode>( std::clamp( wr.phaserMode, 0, 3 ) ) );
						break;
					}
				}
			}
		}
	}
	return true;
}

void Player::UpdateSquadAndProgressionFrame( float dt )
{
	auto& sq = hz_sim::SquadCommandManager::Get();

	if ( deadflag == DEAD_DYING && !sq.IsPlayerDowned() )
	{
		if ( HandleDownedOnKilled() )
		{
			return;
		}
	}

	if ( sq.IsPlayerDowned() )
	{
		if ( client )
		{
			client->ps.pm_flags |= PMF_NO_MOVE;
		}
		health = 1.0f;

		bool inRange = false;
		const int revEnt = sq.GetReviverEntNum();
		if ( revEnt >= 0 && revEnt < MAX_GENTITIES )
		{
			gentity_t* ge = &g_entities[revEnt];
			if ( ge && ge->inuse && ge->entity && ge->entity->isSubclassOf( Actor ) && !ge->entity->deadflag )
			{
				Actor* revActor = static_cast<Actor*>( ge->entity );
				const Vector delta = origin - revActor->origin;
				const float dist = delta.length();
				inRange = ( dist <= 96.0f );
				if ( !inRange && !revActor->IsActorDowned() )
				{
					revActor->followTarget.specifiedFollowTarget = this;
					revActor->followTarget.minRangeIdle = 48.0f;
					revActor->followTarget.maxRangeIdle = 96.0f;
					if ( dist > 1.0f && revActor->velocity.lengthSquared() < 100.0f )
					{
						Vector stepDir = delta;
						stepDir.z = 0.0f;
						if ( stepDir.lengthSquared() > 1.0f )
						{
							stepDir.normalize();
							if ( CanReviverStepSafely( *revActor, stepDir, 36.0f ) )
							{
								revActor->velocity = stepDir * 220.0f;
							}
						}
					}
				}
			}
		}

		if ( sq.TickDownedAndRevive( dt, inRange ) )
		{
			health = std::min( max_health, std::max( health, static_cast<float>( hz_sim::kRevivePlayerHealth ) ) );
			takedamage = DAMAGE_AIM;
			deadflag = DEAD_NO;
			setMoveType( MOVETYPE_WALK );
			setContents( CONTENTS_BODY );
			edict->svflags &= ~SVF_DEADMONSTER;
			edict->clipmask = MASK_PLAYERSOLID;
			if ( client )
			{
				client->ps.pm_flags &= ~PMF_NO_MOVE;
			}
			_updateGameFrames = true;
			Event* armorEv = new Event( EV_Sentient_GiveArmor );
			armorEv->AddString( "BasicArmor" );
			armorEv->AddFloat( static_cast<float>( hz_sim::kRevivePlayerShields ) );
			ProcessEvent( armorEv );
			ChangeMusic( "normal", "normal", false );
			Sound( "snd_hypospray", CHAN_ITEM );
		}
		else if ( sq.DidPlayerBleedOut() )
		{
			sq.ClearPlayerDownedState();
			health = 0.0f;
			deadflag = DEAD_DEAD;
			G_MissionFailed( "PlayerKilled1" );
		}
		return;
	}

	if ( !deadflag && health > 0.0f )
	{
		gReviveBackup.items.clear();
		gReviveBackup.weaponRuntime.clear();
		for ( int i = 1; i <= inventory.NumObjects(); ++i )
		{
			Entity* ent = G_GetEntity( inventory.ObjectAt( i ) );
			if ( ent && ent->isSubclassOf( Item ) )
			{
				Item* it = static_cast<Item*>( ent );
				SavedItemEntry entry;
				entry.model = it->model.c_str();
				entry.amount = std::max( 1, static_cast<int>( it->getAmount() ) );
				gReviveBackup.items.push_back( std::move( entry ) );
				if ( ent->isSubclassOf( Weapon ) )
				{
					Weapon* w = static_cast<Weapon*>( ent );
					SavedWeaponRuntime wr;
					wr.name = w->getName().c_str();
					wr.thermal = w->GetThermalState();
					wr.freqBand = w->GetFreqBand();
					wr.phaserMode = static_cast<int>( w->GetPhaserMode() );
					gReviveBackup.weaponRuntime.push_back( std::move( wr ) );
				}
			}
		}
		gReviveBackup.ammo.clear();
		for ( int i = 1; i <= ammo_inventory.NumObjects(); ++i )
		{
			Ammo* a = ammo_inventory.ObjectAt( i );
			if ( a )
			{
				SavedAmmoEntry ae;
				ae.name = a->getName().c_str();
				ae.amount = a->getAmount();
				ae.maxAmount = a->getMaxAmount();
				gReviveBackup.ammo.push_back( std::move( ae ) );
			}
		}
		Weapon* dw = GetActiveWeapon( WEAPON_DUAL );
		Weapon* rw = GetActiveWeapon( WEAPON_RIGHT );
		Weapon* lw = GetActiveWeapon( WEAPON_LEFT );
		gReviveBackup.dualWeapon = dw ? dw->getName().c_str() : "";
		gReviveBackup.rightWeapon = rw ? rw->getName().c_str() : "";
		gReviveBackup.leftWeapon = lw ? lw->getName().c_str() : "";
		gReviveBackup.valid = true;

		const auto& prog = hz_sim::ProgressionSystem::Get();
		const float regenRate = prog.GetBioRegenRatePerSec();
		if ( regenRate > 0.0f && health < max_health && canRegenerate() )
		{
			AddHealth( regenRate * dt, max_health );
		}

		// INT-01: Wire sector DeckAlertEffects::shieldRegenMult into passive armor/shield recovery
		// and Replicator Earl Grey cooling buff into active thermal weapons.
		const float pOrg[3] = { origin.x, origin.y, origin.z };
		const auto& deck = hz_sim::ShipDeckGraph::Get();
		const int secId = deck.FindSectorAtPoint( pOrg );
		const hz_sim::DeckAlertEffects alertFx = deck.GetSectorAlertEffects( secId );

		const float lastHitTime = std::max(
			std::max( _lastDamagedTimeFront, _lastDamagedTimeBack ),
			std::max( _lastDamagedTimeLeft, _lastDamagedTimeRight ) );
		const bool outOfCombat = ( lastHitTime <= 0.0f ) || ( ( level.time - lastHitTime ) >= 3.0f );
		if ( currentBaseArmor && canRegenerate() && outOfCombat &&
			 GetArmorValue() < 100 && alertFx.shieldRegenMult > 0.0f && dt > 0.0f )
		{
			gShieldRegenAccum += 2.0f * alertFx.shieldRegenMult * dt;
			if ( gShieldRegenAccum >= 1.0f )
			{
				const int gain = static_cast<int>( gShieldRegenAccum );
				gShieldRegenAccum -= static_cast<float>( gain );
				SetArmorValue( std::min( 100, GetArmorValue() + gain ) );
			}
		}
		else
		{
			gShieldRegenAccum = 0.0f;
		}

		const float repCoolMult = deck.GetReplicatorCoolBuffMult( level.time );
		if ( repCoolMult > 1.0f && dt > 0.0f )
		{
			const float bonusFactor = repCoolMult - 1.0f;
			const bool inVac = hz_sim::ZeroGSystem::Get().IsPointInVacuum( pOrg );
			const float vacCoolMult = inVac ? 0.40f : 1.0f;
			const float perkCoolMult = std::max( 0.1f, prog.GetThermalCoolRateMultiplier() );
			Weapon* activeWeps[3] = { dw, rw, lw };
			for ( Weapon* w : activeWeps )
			{
				if ( !w || !hz_sim::IsThermalFedWeapon( *w ) )
				{
					continue;
				}
				hz_sim::WeaponThermalState& ts = w->GetThermalStateMutable();
				if ( ts.phase == hz_sim::ThermalPhase::Nominal && ts.graceTimer <= 0.0f && ts.heat > 0.0f )
				{
					ts.heat = std::max( 0.0f, ts.heat - dt * 0.28f * vacCoolMult * perkCoolMult * bonusFactor );
				}
				else if ( ts.phase == hz_sim::ThermalPhase::Overheated ||
						  ts.phase == hz_sim::ThermalPhase::VentPenalty )
				{
					const float dur = std::max( 0.5f, ts.ventDurationSec );
					ts.ventProgress = std::min( 1.0f, ts.ventProgress + ( dt / dur ) * bonusFactor );
					ts.heat = std::max( 0.0f, 1.0f - ts.ventProgress );
					if ( ts.ventProgress >= 1.0f )
					{
						ts.heat = 0.0f;
						ts.ventProgress = 0.0f;
						ts.ventDurationSec = 2.2f;
						ts.overloadLocked = false;
						ts.phase = hz_sim::ThermalPhase::Nominal;
					}
				}
			}
		}

		ProcessTricorderScanProgression();

		// Passively refresh HUD [F]/[V] contextual prompt target from player look trace
		// only when aiming at a real contextual target; never clobber explicit orders/tests.
		hz_sim::SquadContextKind passiveKind = hz_sim::SquadContextKind::HoldPosition;
		float passivePos[3]{};
		int passiveEntNum = -1;
		Actor* passiveAlly = nullptr;
		ResolveContextFromPlayerLook( *this, passiveKind, passivePos, passiveEntNum, passiveAlly );
		if ( passiveKind != hz_sim::SquadContextKind::HoldPosition )
		{
			sq.SetContextTarget( passiveKind, passivePos, passiveEntNum );
			gPassiveContextOwned = true;
		}
		else if ( gPassiveContextOwned )
		{
			sq.SetContextTarget( hz_sim::SquadContextKind::None, passivePos, -1 );
			gPassiveContextOwned = false;
		}
	}

	TeammateRoster::getInstance()->update();
}

bool Player::ExecuteKineticBash( void )
{
	if ( deadflag || health <= 0.0f )
	{
		return false;
	}

	auto& zg = hz_sim::ZeroGSystem::Get();
	const auto& pst = zg.GetPlayerState();
	const float posArr[3] = { origin.x, origin.y, origin.z };
	float eyeArr[3]{};
	float fwdArr[3]{};
	if ( pst.magLocked )
	{
		hz_sim::ZeroGSystem::ComputeMagEyePos( posArr, pst.magNormal, static_cast<float>( viewheight ), eyeArr );
		float leftArr[3]{}, upArr[3]{};
		const float angArr[3] = { v_angle.x, v_angle.y, v_angle.z };
		hz_sim::ZeroGSystem::ComputeMagBasis( pst.magNormal, angArr, fwdArr, leftArr, upArr );
	}
	else
	{
		eyeArr[0] = origin.x;
		eyeArr[1] = origin.y;
		eyeArr[2] = origin.z + static_cast<float>( viewheight );
		Vector fwd;
		v_angle.AngleVectors( &fwd );
		fwdArr[0] = fwd.x;
		fwdArr[1] = fwd.y;
		fwdArr[2] = fwd.z;
	}

	hz_sim::KineticBashResult res{};
	if ( !zg.TryKineticBash( eyeArr, fwdArr, level.time, res ) )
	{
		return false;
	}

	const Vector eyeVec( res.origin[0], res.origin[1], res.origin[2] );
	const Vector aimVec( res.dir[0], res.dir[1], res.dir[2] );
	const Vector liftUp = pst.inZeroG ? Vector( 0.0f, 0.0f, 0.0f ) : Vector( 0.0f, 0.0f, 0.22f );

	// Cone sweep + direct center trace for kinetic melee impact (bypasses Borg shields via MOD_MELEE).
	Entity* cur = nullptr;
	while ( ( cur = findradius( cur, eyeVec, res.range + 28.0f ) ) != nullptr )
	{
		if ( cur == this || cur == world || cur->deadflag || cur->takedamage == DAMAGE_NO )
		{
			continue;
		}
		if ( cur->isSubclassOf( Actor ) )
		{
			const Actor* act = static_cast<const Actor*>( cur );
			if ( act->actortype == IS_TEAMMATE )
			{
				continue;
			}
		}

		Vector toEnt = cur->centroid - eyeVec;
		const float dist = toEnt.length();
		if ( dist > res.range + 28.0f )
		{
			continue;
		}
		Vector dirToEnt = ( dist > 1e-3f ) ? ( toEnt * ( 1.0f / dist ) ) : aimVec;
		if ( DotProduct( aimVec, dirToEnt ) < 0.35f && dist > 36.0f )
		{
			continue;
		}

		const trace_t los = G_Trace( eyeVec, vec_zero, vec_zero, cur->centroid, this, MASK_SHOT, false, "KineticBash" );
		if ( los.fraction < 1.0f && ( !los.ent || los.ent->entity != cur ) )
		{
			continue;
		}

		Vector pushDir = dirToEnt + liftUp;
		pushDir.normalize();
		cur->velocity += pushDir * res.knockbackSpeed;
		cur->Damage( this, this, res.damage, cur->centroid, pushDir, -pushDir,
					 static_cast<int>( res.knockbackSpeed ), 0, MOD_MELEE );
	}
	return true;
}

bool Player::ExecuteShieldDischarge( void )
{
	if ( deadflag || health <= 0.0f )
	{
		return false;
	}

	auto& zg = hz_sim::ZeroGSystem::Get();
	const auto& pst = zg.GetPlayerState();
	const bool inOpenEva = ( pst.mode == hz_sim::ZeroGMode::EvaFreeFloat );

	Vector fwd;
	v_angle.AngleVectors( &fwd );
	const float posArr[3] = { origin.x, origin.y, origin.z };
	const float aimArr[3] = { fwd.x, fwd.y, fwd.z };
	float armorAmt = static_cast<float>( GetArmorValue() );

	hz_sim::ShieldDischargeResult res{};
	if ( !zg.TryShieldDischarge( posArr, aimArr, armorAmt, inOpenEva, level.time, res ) )
	{
		return false;
	}

	SetArmorValue( static_cast<int>( std::lround( armorAmt ) ) );
	if ( inOpenEva )
	{
		velocity.x += res.evaRecoilVel[0];
		velocity.y += res.evaRecoilVel[1];
		velocity.z += res.evaRecoilVel[2];
		if ( client )
		{
			velocity.copyTo( client->ps.velocity );
		}
	}

	const Vector liftUp = pst.inZeroG ? Vector( 0.0f, 0.0f, 0.0f ) : Vector( 0.0f, 0.0f, 0.25f );
	Entity* cur = nullptr;
	while ( ( cur = findradius( cur, origin, res.radius ) ) != nullptr )
	{
		if ( cur == this || cur == world || cur->deadflag || cur->takedamage == DAMAGE_NO )
		{
			continue;
		}
		if ( cur->isSubclassOf( Actor ) )
		{
			const Actor* act = static_cast<const Actor*>( cur );
			if ( act->actortype == IS_TEAMMATE )
			{
				continue;
			}
		}

		Vector delta = cur->centroid - centroid;
		const float dist = delta.length();
		if ( dist > res.radius )
		{
			continue;
		}
		const float falloff = std::clamp( 1.0f - ( dist / std::max( 1.0f, res.radius ) ) * 0.5f, 0.35f, 1.0f );
		Vector pushDir = ( dist > 1e-3f ) ? ( delta * ( 1.0f / dist ) ) : fwd;
		pushDir += liftUp;
		pushDir.normalize();

		const float impulse = res.knockbackSpeed * falloff;
		cur->velocity += pushDir * impulse;
		cur->Damage( this, this, res.damage * falloff, cur->centroid, pushDir, -pushDir,
					 static_cast<int>( impulse ), 0, MOD_IMPACT );
	}
	return true;
}

bool Player::ExecuteEvaDash( void )
{
	if ( deadflag || health <= 0.0f )
	{
		return false;
	}

	Vector fwd, left, up;
	v_angle.AngleVectors( &fwd, &left, &up );
	const Vector wish = fwd * static_cast<float>( last_ucmd.forwardmove ) -
						left * static_cast<float>( last_ucmd.rightmove ) +
						up * static_cast<float>( last_ucmd.upmove );
	const float wishArr[3] = { wish.x, wish.y, wish.z };
	const float fwdArr[3] = { fwd.x, fwd.y, fwd.z };
	float delta[3]{};
	if ( !hz_sim::ZeroGSystem::Get().TryEvaDash( wishArr, delta, level.time, fwdArr ) )
	{
		return false;
	}

	velocity.x += delta[0];
	velocity.y += delta[1];
	velocity.z += delta[2];
	if ( client )
	{
		velocity.copyTo( client->ps.velocity );
	}
	return true;
}
