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

// Wave 2 hooks (g_breakable, g_weapon, g_items, g_spawn, g_cmds)
extern cvar_t *g_debugMelee;
extern cvar_t *g_saber;
extern cvar_t *g_saberPickuppableDroppedSabers;
extern cvar_t *g_delayedShutdown;
extern void WP_FireTuskenRifle( gentity_t *ent );
extern void WP_Concussion( gentity_t *ent, qboolean alt_fire );
extern void WP_FireNoghriStick( gentity_t *ent );
extern void WP_SaberFallSound( gentity_t *owner, gentity_t *saber );
extern void G_SetSabersFromCVars( gentity_t *ent );
extern qboolean G_CheckPlayerDarkSide( void );
extern void pitch_roll_for_slope( gentity_t *forwhom, vec3_t pass_slope, vec3_t storeAngles, qboolean keepPitch );
extern qboolean G_ClientCommandGame( gentity_t *ent, const char *cmd );

static inline void Game_BreakableGravityPrecache( void )
{
	G_EffectIndex( "melee/kick_impact" );
	G_EffectIndex( "melee/kick_impact_silent" );
	G_SoundIndex( "sound/movers/objects/objectHitHeavy.wav" );
}

static inline void Game_BreakableTieFighterNoSplash( gentity_t *ent )
{
	(void)ent;
}

static inline qboolean Game_DebugMeleeEnabled( void )
{
	return (qboolean)( g_debugMelee && g_debugMelee->integer );
}

static inline void Game_FireTuskenRifle( gentity_t *ent )
{
	WP_FireTuskenRifle( ent );
}

static inline void Game_FireConcussion( gentity_t *ent, qboolean alt_fire )
{
	WP_Concussion( ent, alt_fire );
}

static inline void Game_FireNoghriStick( gentity_t *ent )
{
	WP_FireNoghriStick( ent );
}

static inline void Game_RegisterDefaultItems( void )
{
	RegisterItem( FindItemForInventory( INV_ELECTROBINOCULARS ) );
}

static inline void Game_SetSabersFromCVars( gentity_t *ent )
{
	G_SetSabersFromCVars( ent );
}

static inline const char *Game_SaberCvarString( void )
{
	return ( g_saber && g_saber->string ) ? g_saber->string : "";
}

static inline qboolean Game_SaberPickuppableDroppedSabers( void )
{
	return (qboolean)( g_saberPickuppableDroppedSabers && g_saberPickuppableDroppedSabers->integer );
}

static inline void Game_SaberFallSound( gentity_t *owner, gentity_t *saber )
{
	WP_SaberFallSound( owner, saber );
}

static inline void Game_PitchRollForSlope( gentity_t *forwhom, vec3_t pass_slope, vec3_t storeAngles, qboolean keepPitch )
{
	pitch_roll_for_slope( forwhom, pass_slope, storeAngles, keepPitch );
}

static inline qboolean Game_DelayedShutdownEnabled( void )
{
	return (qboolean)( g_delayedShutdown && g_delayedShutdown->integer );
}

static inline void Game_OnSetObjectiveChanged( void )
{
	G_CheckPlayerDarkSide();
}

// Wave 3 hooks (g_savegame, g_main, g_client)
extern void G_ReloadSaberData( gentity_t *ent );
extern qboolean G_ReleaseEntity( gentity_t *grabber );

static inline void Game_SaveGameSanitizeClient( gclient_t &client )
{
	for ( saberInfo_t &saber : client.ps.saber )
	{
		saber.fullName = NULL;
		saber.model = NULL;
		saber.skin = NULL;
		saber.brokenSaber1 = NULL;
		saber.brokenSaber2 = NULL;
	}
}

static inline void Game_SaveGamePostLoadNPCClient( gentity_t *pEnt )
{
	G_ReloadSaberData( pEnt );
}

static inline void Game_SaveGamePostLoadEntity( gentity_t *pEnt )
{
	// NPCs and other ents store waypoints that aren't valid after a load in JA.
	pEnt->waypoint = 0;
}

static inline void Game_ReleaseEntity( gentity_t *dragger )
{
	G_ReleaseEntity( dragger );
}

#endif // __G_GAME_HOOKS_H__
