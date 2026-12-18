/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// AI-07: Boss and special-character Jedi AI extracted from AI_Jedi.cpp
// (Tavion scepter/sith-sword, ShadowTrooper cloak, CultistDestroyer, Kyle grab,
// Rosh & Kothos Twins, and Jedi_InSpecialMove).

#ifndef DF3_AI_JEDI_BOSS_H
#define DF3_AI_JEDI_BOSS_H

#include "sim/b_local.h"

extern void NPC_CultistDestroyer_Precache( void );
extern void NPC_ShadowTrooper_Precache( void );
extern void NPC_Rosh_Dark_Precache( void );
extern qboolean Jedi_CultistDestroyer( gentity_t *self );

extern void NPC_TavionScepter_Precache( void );
extern void NPC_TavionSithSword_Precache( void );
extern void Tavion_ScepterDamage( void );
extern void Tavion_ScepterSlam( void );
extern void Tavion_StartScepterBeam( void );
extern void Tavion_StartScepterSlam( void );
extern void Tavion_SithSwordRecharge( void );

extern void Jedi_Cloak( gentity_t *self );
extern void Jedi_Decloak( gentity_t *self );
extern void Jedi_CheckCloak( void );

extern void Kyle_GrabEnemy( void );
extern void Kyle_TryGrab( void );
extern qboolean Kyle_CanDoGrab( void );

extern qboolean Rosh_BeingHealed( gentity_t *self );
extern qboolean Rosh_TwinPresent( gentity_t *self );
extern qboolean Rosh_TwinNearBy( gentity_t *self );
extern void Kothos_HealRosh( gentity_t *rosh );
extern void Kothos_PowerRosh( gentity_t *rosh );
extern qboolean Kothos_Retreat( gentity_t *self );
extern float Twins_DangerDist( gentity_t *self );

extern qboolean Jedi_InSpecialMove( void );

// Shared helper defined in AI_Jedi.cpp and called by Jedi_InSpecialMove.
extern void Jedi_TimersApply( void );
extern qboolean Jedi_InNoAIAnim( gentity_t *self );
extern void NPC_BSJedi_FollowLeader( void );

#endif // DF3_AI_JEDI_BOSS_H
