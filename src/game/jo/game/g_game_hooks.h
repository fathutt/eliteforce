/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3 (GPLv2-only).
===========================================================================
*/

// Per-game runtime hooks for Jedi Outcast (ARC-03b).
// Academy provides the matching header at src/game/ja/game/g_game_hooks.h so
// unified sources in src/game/common/game/ stay free of #ifdefs.

#ifndef __G_GAME_HOOKS_H__
#define __G_GAME_HOOKS_H__

#include "game/g_local.h"
#include "game/g_icarus.h"

static inline void Game_IcarusInitEnt( gentity_t *e )
{
	ICARUS_FreeEnt( e );
}

static inline void Game_IcarusFreeEnt( gentity_t *ed )
{
	ICARUS_FreeEnt( ed );
}

static inline void Game_NavClearWayEdges( gentity_t *ed )
{
	(void)ed;
}

static inline void Game_NavOnSetOrigin( gentity_t *ent )
{
	(void)ent;
}

// Temporary until ARC-03c unifies NPC_spawn.cpp: Outcast's NPC_spawn.cpp still
// copies raw spawner string pointers onto spawned NPCs, so freeing them here
// would UAF/double-free on the spawner.
static inline qboolean Game_ShouldFreeEntityFields( void )
{
	return qfalse;
}

static inline void Game_VehicleRemove( gentity_t *ed )
{
	(void)ed;
}

static inline qboolean Game_EwebCanBeUsed( gentity_t *target, gentity_t *ent )
{
	(void)target;
	(void)ent;
	return qfalse;
}

static inline int Game_PilotActiveCount( void )
{
	return 0;
}

static inline void Game_JetFlyStart( gentity_t *actor )
{
	(void)actor;
}

// Wave 2 hooks (g_breakable, g_weapon, g_items, g_spawn, g_cmds)
extern void pitch_roll_for_slope( gentity_t *forwhom, vec3_t pass_slope );
extern qboolean G_ClientCommandGame( gentity_t *ent, const char *cmd );

static inline void Game_BreakableGravityPrecache( void )
{
}

static inline void Game_BreakableTieFighterNoSplash( gentity_t *ent )
{
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass2.wav" );
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass3.wav" );
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass4.wav" );
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass5.wav" );
	ent->e_ThinkFunc = thinkF_TieFighterThink;
	ent->nextthink = level.time + FRAMETIME;
}

static inline qboolean Game_DebugMeleeEnabled( void )
{
	return qfalse;
}

static inline void Game_FireTuskenRifle( gentity_t *ent )
{
	(void)ent;
}

static inline void Game_FireConcussion( gentity_t *ent, qboolean alt_fire )
{
	(void)ent;
	(void)alt_fire;
}

static inline void Game_FireNoghriStick( gentity_t *ent )
{
	(void)ent;
}

static inline void Game_RegisterDefaultItems( void )
{
	RegisterItem( FindItemForWeapon( WP_BLASTER_PISTOL ) );
	RegisterItem( FindItemForInventory( INV_ELECTROBINOCULARS ) );
	RegisterItem( FindItemForWeapon( WP_STUN_BATON ) );
}

static inline void Game_SetSabersFromCVars( gentity_t *ent )
{
	(void)ent;
}

static inline const char *Game_SaberCvarString( void )
{
	return "";
}

static inline qboolean Game_SaberPickuppableDroppedSabers( void )
{
	return qfalse;
}

static inline void Game_SaberFallSound( gentity_t *owner, gentity_t *saber )
{
	(void)owner;
	(void)saber;
}

static inline void Game_PitchRollForSlope( gentity_t *forwhom, vec3_t pass_slope, vec3_t storeAngles, qboolean keepPitch )
{
	(void)storeAngles;
	(void)keepPitch;
	pitch_roll_for_slope( forwhom, pass_slope );
}

static inline qboolean Game_DelayedShutdownEnabled( void )
{
	return qfalse;
}

static inline void Game_OnSetObjectiveChanged( void )
{
}

#endif // __G_GAME_HOOKS_H__
