/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "phaser_modes.h"

#include <algorithm>
#include <cmath>
#include <vector>

#ifdef HAZARD_SIM_MODULE
#include "_pch_cpp.h"
#include "actor.h"
#include "archive.h"
#include "beam.h"
#include "borg_alcove.h"
#include "cloak_system.h"
#include "doors.h"
#include "player.h"
#include "progression_system.h"
#include "weapon.h"
#include "weapon_overheat.h"
#include "weaputils.h"
#endif

namespace hz_sim
{
namespace
{

struct StunnedActorEntry
{
	int entNum = -1;
	float untilTimeSec = 0.0f;
};

bool g_stunDamageActive = false;
std::vector<StunnedActorEntry> g_stunnedActors;

constexpr float kPi = 3.14159265358979323846f;

} // namespace

const char* PhaserModeName( PhaserMode mode )
{
	switch ( mode )
	{
	case PhaserMode::Stun:     return "Stun";
	case PhaserMode::Kill:     return "Kill";
	case PhaserMode::WideBeam: return "Wide-Beam";
	case PhaserMode::Overload: return "Overload";
	default:                   return "Kill";
	}
}

float PhaserModeHeatPerShot( PhaserMode mode )
{
	switch ( mode )
	{
	case PhaserMode::Stun:     return 0.04f;
	case PhaserMode::Kill:     return 0.09f;
	case PhaserMode::WideBeam: return 0.18f;
	case PhaserMode::Overload: return 1.00f;
	default:                   return 0.09f;
	}
}

float PhaserModeDamageMult( PhaserMode mode )
{
	switch ( mode )
	{
	case PhaserMode::Stun:     return 0.35f;
	case PhaserMode::Kill:     return 1.50f;
	case PhaserMode::WideBeam: return 0.75f;
	case PhaserMode::Overload: return 0.00f;
	default:                   return 1.00f;
	}
}

float PhaserModeConeDeg( PhaserMode mode, bool wideLensEquipped )
{
	if ( mode != PhaserMode::WideBeam )
	{
		return 0.0f;
	}
	return wideLensEquipped ? 35.0f * 1.45f : 35.0f;
}

float PhaserModeConeRange( PhaserMode mode, bool wideLensEquipped )
{
	if ( mode != PhaserMode::WideBeam )
	{
		return 0.0f;
	}
	return wideLensEquipped ? 320.0f * 1.25f : 320.0f;
}

PhaserMode CyclePhaserMode( PhaserMode current )
{
	const uint8_t next = static_cast<uint8_t>( ( static_cast<uint8_t>( current ) + 1u ) % 4u );
	return static_cast<PhaserMode>( next );
}

bool IsWithinWideBeamCone( const float origin[3],
						   const float forward[3],
						   const float target[3],
						   float maxRange,
						   float coneHalfAngleDeg )
{
	if ( !origin || !forward || !target || maxRange <= 0.0f )
	{
		return false;
	}
	const float dx = target[0] - origin[0];
	const float dy = target[1] - origin[1];
	const float dz = target[2] - origin[2];
	const float distSq = dx * dx + dy * dy + dz * dz;
	if ( distSq > maxRange * maxRange )
	{
		return false;
	}
	if ( distSq < 1e-4f )
	{
		return true;
	}
	const float fLen = std::sqrt( forward[0] * forward[0] + forward[1] * forward[1] + forward[2] * forward[2] );
	if ( fLen < 1e-6f )
	{
		return false;
	}
	const float dist = std::sqrt( distSq );
	const float dot = ( dx * forward[0] + dy * forward[1] + dz * forward[2] ) / ( dist * fLen );
	const float minCos = std::cos( coneHalfAngleDeg * ( kPi / 180.0f ) );
	return dot >= minCos;
}

void SetStunDamageActive( bool active )
{
	g_stunDamageActive = active;
}

bool IsStunDamageActive()
{
	return g_stunDamageActive;
}

void ResetStunnedActors()
{
	g_stunnedActors.clear();
	g_stunDamageActive = false;
}

void RegisterStunnedActor( int entNum, float untilTimeSec )
{
	if ( entNum < 0 )
	{
		return;
	}
	for ( StunnedActorEntry& entry : g_stunnedActors )
	{
		if ( entry.entNum == entNum )
		{
			entry.untilTimeSec = std::max( entry.untilTimeSec, untilTimeSec );
			return;
		}
	}
	g_stunnedActors.push_back( StunnedActorEntry{ entNum, untilTimeSec } );
}

void ClearStunnedActor( int entNum )
{
	g_stunnedActors.erase(
		std::remove_if( g_stunnedActors.begin(), g_stunnedActors.end(),
						[entNum]( const StunnedActorEntry& e ) { return e.entNum == entNum; } ),
		g_stunnedActors.end() );
}

bool IsActorStunned( int entNum, float nowTimeSec )
{
	for ( const StunnedActorEntry& entry : g_stunnedActors )
	{
		if ( entry.entNum == entNum )
		{
			return nowTimeSec < entry.untilTimeSec;
		}
	}
	return false;
}

int GetStunnedActorCount()
{
	return static_cast<int>( g_stunnedActors.size() );
}

void ArchiveStunnedActors( Archiver& arc )
{
#ifdef HAZARD_SIM_MODULE
	int count = static_cast<int>( g_stunnedActors.size() );
	arc.ArchiveInteger( &count );
	if ( arc.Loading() )
	{
		g_stunnedActors.clear();
		if ( count > 0 && count < 4096 )
		{
			g_stunnedActors.resize( static_cast<size_t>( count ) );
		}
		else
		{
			count = 0;
		}
	}
	for ( int i = 0; i < count; ++i )
	{
		arc.ArchiveInteger( &g_stunnedActors[static_cast<size_t>( i )].entNum );
		arc.ArchiveFloat( &g_stunnedActors[static_cast<size_t>( i )].untilTimeSec );
	}
#else
	(void)arc;
#endif
}

#ifdef HAZARD_SIM_MODULE

void ApplyPhaserStunEffect( Entity* target, Entity* attacker, float durationSec )
{
	(void)attacker;
	if ( !target || target->deadflag )
	{
		return;
	}
	if ( target->isSubclassOf( Actor ) )
	{
		Actor* act = static_cast<Actor*>( target );
		if ( act->actortype == IS_TEAMMATE || act->actortype == IS_FRIEND || act->actortype == IS_CIVILIAN )
		{
			return;
		}
		RegisterStunnedActor( target->entnum, level.time + durationSec );
		act->SetActorFlag( ACTOR_FLAG_STUNNED, true );
		act->stunned_end_time = level.time + durationSec;
		if ( act->health <= 1.0f )
		{
			act->health = 1.0f;
			act->deadflag = DEAD_NO;
		}
		return;
	}
	RegisterStunnedActor( target->entnum, level.time + durationSec );
}

void TriggerCascadeResonatorArc( Weapon* weapon,
								 Entity* owner,
								 Entity* primaryTarget,
								 const Vector& hitPos,
								 float baseDamage )
{
	if ( !owner || !owner->isSubclassOf( Player ) ||
		 !ProgressionSystem::Get().IsModuleEquipped( MODBIT_CASCADE_RESONATOR ) ||
		 baseDamage <= 0.0f )
	{
		return;
	}
	const float arcDamage = std::max( 4.0f, baseDamage * 0.35f );
	int arcs = 0;
	Entity* ent = findradius( NULL, hitPos, 140.0f );
	while ( ent && arcs < 2 )
	{
		if ( ent != owner && ent != primaryTarget && ent->takedamage && !ent->deadflag && ent->isSubclassOf( Actor ) )
		{
			Actor* act = static_cast<Actor*>( ent );
			if ( act->actortype == IS_ENEMY )
			{
				Vector dir = ent->centroid - hitPos;
				dir.normalize();
				ent->Damage( weapon, owner, arcDamage, ent->centroid, dir, -dir, 0, 0, MOD_ELECTRIC, -1, -1, weapon );
				++arcs;
			}
		}
		ent = findradius( ent, hitPos, 140.0f );
	}
}

void ExecutePhaserStunShot( Weapon* weapon,
							Entity* owner,
							const Vector& pos,
							const Vector& forward,
							const Vector& right,
							const Vector& up,
							float range,
							float baseDamage )
{
	const float stunDamage = std::max( 1.0f, baseDamage * PhaserModeDamageMult( PhaserMode::Stun ) );
	const Vector end = pos + forward * range;
	const trace_t tr = G_FullTrace( pos, vec_zero, vec_zero, end, owner, MASK_SHOT, false, "PhaserStun" );

	SetStunDamageActive( true );
	if ( tr.ent && tr.ent->entity && tr.ent->entity->takedamage )
	{
		Entity* victim = tr.ent->entity;
		if ( victim->health - stunDamage < 1.0f && victim->isSubclassOf( Actor ) )
		{
			ApplyPhaserStunEffect( victim, owner, 12.0f );
		}
		else
		{
			BulletAttack( pos, forward, right, up, range, stunDamage, 0.0f, 0,
						  MOD_PHASER, vec_zero, 1, owner, weapon );
			ApplyPhaserStunEffect( victim, owner, 12.0f );
		}
	}
	else
	{
		BulletAttack( pos, forward, right, up, range, stunDamage, 0.0f, 0,
					  MOD_PHASER, vec_zero, 1, owner, weapon );
	}
	SetStunDamageActive( false );
}

void ExecutePhaserKillCutter( Weapon* weapon,
							  Entity* owner,
							  const Vector& pos,
							  const Vector& forward,
							  const Vector& right,
							  const Vector& up,
							  float range,
							  float baseDamage )
{
	const bool isPlayer = ( owner && owner->isSubclassOf( Player ) );
	const bool cuttingCrystal = isPlayer && ProgressionSystem::Get().IsModuleEquipped( MODBIT_CUTTING_CRYSTAL );
	const float killDamage = std::max( 4.5f, baseDamage * PhaserModeDamageMult( PhaserMode::Kill ) ) *
							 ( cuttingCrystal ? 1.25f : 1.0f );
	const float cutterDamage = ( cuttingCrystal ? 2.0f : 1.0f ) * std::max( 12.0f, killDamage * 2.5f );

	const Vector end = pos + forward * range;
	const trace_t tr = G_FullTrace( pos, vec_zero, vec_zero, end, owner, MASK_SHOT, false, "PhaserKillCutter" );
	Entity* hitEnt = ( tr.ent && tr.ent->entity ) ? tr.ent->entity : nullptr;

	if ( hitEnt )
	{
		if ( hitEnt->isSubclassOf( BorgAlcove ) )
		{
			hitEnt->Damage( weapon, owner, cutterDamage, tr.endpos, forward, tr.plane.normal,
							0, 0, MOD_VAPORIZE, tr.intersect.surface, tr.intersect.bone, weapon );
			TriggerCascadeResonatorArc( weapon, owner, hitEnt, Vector( tr.endpos ), cutterDamage );
			return;
		}
		if ( BorgAlcoveRegistry::Get().ApplyDamage( hitEnt->entnum, cutterDamage ) )
		{
			hitEnt->Damage( weapon, owner, cutterDamage, tr.endpos, forward, tr.plane.normal,
							0, 0, MOD_VAPORIZE, tr.intersect.surface, tr.intersect.bone, weapon );
		}
	}

	BulletAttack( pos, forward, right, up, range, killDamage, 20.0f, 0,
				  MOD_PHASER, vec_zero, 1, owner, weapon );

	if ( hitEnt )
	{
		TriggerCascadeResonatorArc( weapon, owner, hitEnt, Vector( tr.endpos ), killDamage );
	}
}

void ExecutePhaserWideBeam( Weapon* weapon,
							Entity* owner,
							const Vector& pos,
							const Vector& forward,
							float baseDamage )
{
	const bool isPlayer = ( owner && owner->isSubclassOf( Player ) );
	const bool wideLens = isPlayer && ProgressionSystem::Get().IsModuleEquipped( MODBIT_WIDE_PHASER_LENS );
	const float range = PhaserModeConeRange( PhaserMode::WideBeam, wideLens );
	const float coneHalfDeg = PhaserModeConeDeg( PhaserMode::WideBeam, wideLens ) * 0.5f;
	const float decloakSec = wideLens ? 5.8f : 4.0f;
	const float sweepDmg = std::max( 14.0f, baseDamage * PhaserModeDamageMult( PhaserMode::WideBeam ) * 4.0f );

	const float orgArr[3] = { pos.x, pos.y, pos.z };
	const float fwdArr[3] = { forward.x, forward.y, forward.z };

	Entity* ent = findradius( NULL, pos, range );
	while ( ent )
	{
		if ( ent != owner && ent->takedamage && !ent->deadflag )
		{
			bool skipFriendly = false;
			if ( ent->isSubclassOf( Actor ) )
			{
				const Actor* act = static_cast<const Actor*>( ent );
				if ( act->actortype == IS_TEAMMATE || act->actortype == IS_FRIEND || act->actortype == IS_CIVILIAN )
				{
					skipFriendly = true;
				}
			}
			if ( !skipFriendly )
			{
				const float tgtArr[3] = { ent->centroid.x, ent->centroid.y, ent->centroid.z };
				if ( IsWithinWideBeamCone( orgArr, fwdArr, tgtArr, range, coneHalfDeg ) )
				{
					const trace_t los = G_Trace( pos, vec_zero, vec_zero, ent->centroid, owner, MASK_OPAQUE, false, "WideBeamLOS" );
					if ( los.fraction >= 0.99f || ( los.ent && los.ent->entity == ent ) )
					{
						Vector pushDir = ent->centroid - pos;
						pushDir.normalize();
						ent->Damage( weapon, owner, sweepDmg, ent->centroid, pushDir, -pushDir, 80, 0,
									 MOD_PHASER, -1, -1, weapon );

						if ( ent->isSubclassOf( Actor ) )
						{
							Actor* act = static_cast<Actor*>( ent );
							CloakSystemManager::Get().TriggerWideBeamDecloak( act->entnum, decloakSec );
							act->Push( pushDir * 220.0f );
						}
						else if ( !ent->isSubclassOf( BorgAlcove ) )
						{
							BorgAlcoveRegistry::Get().ApplyDamage( ent->entnum, sweepDmg * 0.5f );
						}
					}
				}
			}
		}
		ent = findradius( ent, pos, range );
	}
}

void ExecutePhaserOverload( Weapon* weapon,
							Entity* owner,
							const Vector& pos,
							const Vector& forward )
{
	if ( !weapon )
	{
		return;
	}
	TriggerOverloadThermal( weapon->GetThermalStateMutable() );

	const Vector targetEnd = pos + forward * 384.0f;
	const trace_t tr = G_FullTrace( pos, vec_zero, vec_zero, targetEnd, owner, MASK_SHOT, false, "PhaserOverload" );
	const Vector blastOrigin = Vector( tr.endpos ) - forward * 16.0f;

	Entity* ent = findradius( NULL, blastOrigin, 220.0f );
	while ( ent )
	{
		if ( ent != owner && ent->takedamage && !ent->deadflag )
		{
			bool skipFriendly = false;
			if ( ent->isSubclassOf( Actor ) )
			{
				const Actor* act = static_cast<const Actor*>( ent );
				if ( act->actortype == IS_TEAMMATE || act->actortype == IS_FRIEND || act->actortype == IS_CIVILIAN )
				{
					skipFriendly = true;
				}
			}
			if ( !skipFriendly )
			{
				const trace_t los = G_Trace( blastOrigin, vec_zero, vec_zero, ent->centroid, weapon, MASK_OPAQUE, false, "PhaserOverloadLOS" );
				if ( los.fraction >= 0.99f || ( los.ent && los.ent->entity == ent ) )
				{
					const float dist = Vector( ent->centroid - blastOrigin ).length();
					if ( dist <= 220.0f )
					{
						const float falloff = std::max( 0.25f, 1.0f - ( dist / 220.0f ) );
						const float dmg = 180.0f * falloff;
						Vector dir = ent->centroid - blastOrigin;
						dir.normalize();
						ent->Damage( weapon, owner, dmg, ent->centroid, dir, -dir, 260, 0,
									 MOD_EXPLOSION, -1, -1, weapon );
						if ( !ent->isSubclassOf( BorgAlcove ) )
						{
							BorgAlcoveRegistry::Get().ApplyDamage( ent->entnum, dmg );
						}
					}
				}
			}
		}
		ent = findradius( ent, blastOrigin, 220.0f );
	}

	weapon->BroadcastSound( SOUND_RADIUS, SOUNDTYPE_EXPLOSION );
}

#endif // HAZARD_SIM_MODULE

} // namespace hz_sim
