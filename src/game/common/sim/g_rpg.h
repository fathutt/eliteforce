/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Runtime RPG-layer hooks for DF3 gamecode (FRC-10, FRC-11).

#pragma once

#include "core/rpg_rules.h"
#include "sim/g_local.h"

extern cvar_t *g_campaignCleared;

void            G_RpgResetLevelTimers( void );
df3RpgState_t  *G_RpgGetPlayerState( void );
void            G_RpgSyncPointsToCvar( const df3RpgState_t *rpg );
void            G_RpgSyncPointsFromCvar( df3RpgState_t *rpg );

qboolean        G_RpgIsPlayerInCombat( void );
void            G_RpgNoteCombatEvent( gentity_t *targ, gentity_t *attacker );
void            G_RpgNotePlayerAttack( void );
void            G_RpgNotePlayerBlock( const gentity_t *ent );
qboolean        G_RpgIsCounterWindow( const gentity_t *ent );
void            G_RpgOnSaberSwing( gentity_t *ent );

void            G_RpgAwardXp( uint32_t xpDelta, const char *reason );
void            G_RpgOnSecretFound( void );
void            G_RpgOnObjectiveSucceeded( void );
void            G_RpgOnEnemyKilled( gentity_t *victim );
void            G_RpgOnActCompleted( const char *actId );
void            G_RpgOnCampaignCleared( void );

qboolean        G_RpgIsSaberBranchUnlocked( void );
qboolean        G_RpgIsWorkbenchUnlocked( void );
qboolean        G_RpgIsNgPlusUnlocked( void );

void            G_RpgApplyPassiveBonuses( gentity_t *player );

// Node / Perk gameplay queries (player-only; return neutral defaults for NPCs).
qboolean        G_RpgHasNode( const gentity_t *ent, int nodeId );
qboolean        G_RpgHasPerk( const gentity_t *ent, int perkId );
qboolean        G_RpgPureBladeActive( void );
qboolean        G_RpgDarkReflectionActive( void );

int             G_RpgPlayerMaxArmor( const gentity_t *ent );
int             G_RpgFieldMedicHeal( const gentity_t *ent, int baseHeal );
qboolean        G_RpgTryLastStand( gentity_t *player );
float           G_RpgBlasterDamageScale( gentity_t *attacker );
float           G_RpgBlasterSpreadScale( const gentity_t *ent );
float           G_RpgBlasterFireTimeScale( const gentity_t *ent );
float           G_RpgSaberDamageScale( const gentity_t *attacker, qboolean isCounter );
float           G_RpgSoresuIncomingDamageScale( gentity_t *targ );
float           G_RpgKnockbackScale( const gentity_t *targ, const gentity_t *attacker );
float           G_RpgSpeedScale( const gentity_t *ent, qboolean swingingSaber );
float           G_RpgSaberAnimSpeedScale( const gentity_t *ent );
float           G_RpgGravityScale( const gentity_t *ent );
float           G_RpgStealthDetectScale( const gentity_t *ent );
qboolean        G_RpgIsForcePowerBlockedByPerk( const gentity_t *ent, int power );
qboolean        G_RpgAutoBlockEnabled( const gentity_t *ent );
qboolean        G_RpgPickuppableSabersEnabled( void );
int             G_RpgSaberLockRandomness( int baseVal );
