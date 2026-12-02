/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3 (GPLv2-only).
===========================================================================
*/

// Per-game runtime hooks for Jedi Academy (ARC-03b).
// Outcast provides the matching header at src/game/jo/game/g_game_hooks.h so
// unified sources in src/game/common/game/ stay free of #ifdefs.

#ifndef __G_GAME_HOOKS_H__
#define __G_GAME_HOOKS_H__

#include "game/g_local.h"
#include "game/Q3_Interface.h"
#include "game/g_nav.h"
#include "game/g_navigator.h"

extern int Pilot_ActivePilotCount( void );
extern void JET_FlyStart( gentity_t *actor );
extern void Vehicle_Remove( gentity_t *ent );
extern qboolean eweb_can_be_used( gentity_t *self, gentity_t *other, gentity_t *activator );

static inline void Game_IcarusInitEnt( gentity_t *e )
{
	e->m_iIcarusID = IIcarusInterface::ICARUS_INVALID;
}

static inline void Game_IcarusFreeEnt( gentity_t *ed )
{
	Df3Game()->FreeEntity( ed );
}

static inline void Game_NavClearWayEdges( gentity_t *ed )
{
	if ( ed->wayedge != 0 )
	{
		NAV::WayEdgesNowClear( ed );
	}
}

static inline void Game_NavOnSetOrigin( gentity_t *ent )
{
	if ( ent->client && ent->NPC )
	{
		ent->waypoint = WAYPOINT_NONE;
		ent->lastWaypoint = WAYPOINT_NONE;
		if ( NAV::HasPath( ent ) )
		{
			NAV::ClearPath( ent );
		}
	}
}

static inline qboolean Game_ShouldFreeEntityFields( void )
{
	return qtrue;
}

static inline void Game_VehicleRemove( gentity_t *ed )
{
	Vehicle_Remove( ed );
}

static inline qboolean Game_EwebCanBeUsed( gentity_t *target, gentity_t *ent )
{
	return eweb_can_be_used( target, ent, ent );
}

static inline int Game_PilotActiveCount( void )
{
	return Pilot_ActivePilotCount();
}

static inline void Game_JetFlyStart( gentity_t *actor )
{
	JET_FlyStart( actor );
}

#endif // __G_GAME_HOOKS_H__
