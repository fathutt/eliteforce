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

#endif // __G_GAME_HOOKS_H__
