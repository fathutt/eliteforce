/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_PHASER_MODES_H
#define HZ_SIM_PHASER_MODES_H

#include <cstdint>

class Archiver;
class Entity;
class Vector;
class Weapon;

namespace hz_sim
{

enum class PhaserMode : uint8_t
{
	Stun = 0,
	Kill = 1,
	WideBeam = 2,
	Overload = 3,
};

const char* PhaserModeName( PhaserMode mode );
float PhaserModeHeatPerShot( PhaserMode mode );
float PhaserModeDamageMult( PhaserMode mode );
float PhaserModeConeDeg( PhaserMode mode, bool wideLensEquipped );
float PhaserModeConeRange( PhaserMode mode, bool wideLensEquipped );
PhaserMode CyclePhaserMode( PhaserMode current );

bool IsWithinWideBeamCone( const float origin[3],
						   const float forward[3],
						   const float target[3],
						   float maxRange,
						   float coneHalfAngleDeg );

void SetStunDamageActive( bool active );
bool IsStunDamageActive();

void ResetStunnedActors();
void RegisterStunnedActor( int entNum, float untilTimeSec );
void ClearStunnedActor( int entNum );
bool IsActorStunned( int entNum, float nowTimeSec );
int GetStunnedActorCount();
void ArchiveStunnedActors( Archiver& arc );

#ifdef HAZARD_SIM_MODULE
void ApplyPhaserStunEffect( Entity* target, Entity* attacker, float durationSec = 12.0f );
void ExecutePhaserStunShot( Weapon* weapon,
							Entity* owner,
							const Vector& pos,
							const Vector& forward,
							const Vector& right,
							const Vector& up,
							float range,
							float baseDamage );
void ExecutePhaserKillCutter( Weapon* weapon,
							  Entity* owner,
							  const Vector& pos,
							  const Vector& forward,
							  const Vector& right,
							  const Vector& up,
							  float range,
							  float baseDamage );
void ExecutePhaserWideBeam( Weapon* weapon,
							Entity* owner,
							const Vector& pos,
							const Vector& forward,
							float baseDamage );
void ExecutePhaserOverload( Weapon* weapon,
							Entity* owner,
							const Vector& pos,
							const Vector& forward );
void TriggerCascadeResonatorArc( Weapon* weapon,
								 Entity* owner,
								 Entity* primaryTarget,
								 const Vector& hitPos,
								 float baseDamage );
#endif

} // namespace hz_sim

#endif // HZ_SIM_PHASER_MODES_H
