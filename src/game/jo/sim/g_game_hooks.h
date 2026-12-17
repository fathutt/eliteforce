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

#include "sim/g_local.h"
#include "sim/g_functions.h"
#include "sim/Q3_Interface.h"
#include "sim/g_nav.h"
#include "sim/wp_saber.h"
#include "core/force_floor.h"

static inline void Game_IcarusInitEnt( gentity_t *e )
{
	Df3Game()->FreeEntity( e );
}

// Wave 2 hooks (g_breakable, g_weapon, g_items, g_spawn, g_cmds)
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

static inline void Game_RegisterDefaultItems( void )
{
	RegisterItem( FindItemForWeapon( WP_BLASTER_PISTOL ) );
	RegisterItem( FindItemForInventory( INV_ELECTROBINOCULARS ) );
	RegisterItem( FindItemForWeapon( WP_STUN_BATON ) );
}

static inline void Game_SetSabersFromCVars( gentity_t *ent )
{
	if ( ent && ent->client )
	{
		WP_SaberParseParms( "kyle", &ent->client->ps.saber[0] );
	}
}

static inline const char *Game_SaberCvarString( void )
{
	return "";
}

static inline void Game_OnSetObjectiveChanged( void )
{
}

// Wave 3 hooks (g_savegame, g_main, g_client)
static inline void Game_SaveGameSanitizeClient( gclient_t &client )
{
	// Outcast relies on savefields_gClient saving/restoring ps.saber[0].model
	// directly (no G_ReloadSaberData yet); clear all other raw pointers.
	for ( int i = 0; i < MAX_SABERS; i++ )
	{
		client.ps.saber[i].fullName = NULL;
		if ( i != 0 )
		{
			client.ps.saber[i].model = NULL;
		}
		client.ps.saber[i].skin = NULL;
		client.ps.saber[i].brokenSaber1 = NULL;
		client.ps.saber[i].brokenSaber2 = NULL;
	}
}

static inline void Game_SaveGamePostLoadNPCClient( gentity_t *pEnt )
{
	(void)pEnt;
}

static inline void Game_SaveGamePostLoadEntity( gentity_t *pEnt )
{
	// Detour poly refs are rebuilt from .dfnav on load; clear cached waypoint refs (FIX-61/NAV-01).
	pEnt->waypoint = WAYPOINT_NONE;
	pEnt->lastWaypoint = WAYPOINT_NONE;
}

// ARC-03c Wave 1 hooks (NPC_utils, NPC_senses, NPC_reactions, NPC_goal, NPC_spawn, NPC_stats, NPC)
extern void SP_NPC_spawner( gentity_t *self );
extern void WP_InitForcePowers( gentity_t *ent );
extern void Jedi_ClearTimers( gentity_t *ent );
extern void G_CreateG2AttachedWeaponModel( gentity_t *ent, const char *weaponModel, int boltNum, int weaponNum );
extern void NPC_BehaviorSet_Default( int bState );

static inline const char *Game_CharModelString( void )
{
	return "";
}

static inline qboolean Game_NpcIsCutscenePlayerClass( class_t cls )
{
	return (qboolean)( cls == CLASS_KYLE );
}

static inline qboolean Game_NpcIsCutscenePlayerName( const char *name )
{
	return (qboolean)( name && Q_stricmp( "kyle", name ) == 0 );
}

// Owner decision 2026-12-02 (#5): keep JO ImpWorker2/3 and Rebel2 skin variety.
static inline const char *Game_NpcPickImpWorkerType( void )
{
	if ( !Q_irand( 0, 2 ) )
	{
		return "ImpWorker";
	}
	return Q_irand( 0, 1 ) ? "ImpWorker2" : "ImpWorker3";
}

static inline const char *Game_NpcPickRebelType( void )
{
	return Q_irand( 0, 1 ) ? "Rebel" : "Rebel2";
}

static inline void Game_InitPlayerFromCvars( gentity_t *ent )
{
	(void)ent;
}

static inline void Game_NpcHandleNavFlags( gentity_t *self )
{
	if ( self->NPC->consecutiveBlockedMoves > 20 )
	{
		self->NPC->consecutiveBlockedMoves = 0;
	}
}

static inline void Game_PreloadHumanoidAnims( void )
{
}

static inline void Game_NpcRunCivilianBehavior( int bState )
{
	NPC_BehaviorSet_Default( bState );
}

// ARC-03d/e/f hooks (g_active, Q3_Interface, bg_pmove, wp_saber)
extern cvar_t *g_forceManual;

static inline void Game_OnSetObjective( int objectiveID, qboolean isFailed )
{
	(void)objectiveID;
	(void)isFailed;
}

static inline int Game_ClampScriptForceLevel( int entID, int forceLevel, int currentLevel )
{
	return DF3_ForceFloorLevel( forceLevel,
		currentLevel,
		( g_forceManual != NULL ) ? g_forceManual->integer : 0,
		( entID == 0 ) ? 1 : 0 );
}

static inline qboolean Game_ScriptForcePowerUpdatesDatapad( void )
{
	return qtrue;
}

static inline void Game_ChangePlayerModel( gentity_t *ent, const char *newModel ) { (void)ent; (void)newModel; }
static inline void Game_SetWinterGear( gentity_t *ent, int entID, qboolean enable ) { (void)ent; (void)entID; (void)enable; }
static inline qboolean Game_GetObjectiveLightside( float *value ) { (void)value; return qfalse; }

// Player-only initial Force power defaults (NPC Force powers live in data/jo/template/npcs/*.dfscript).
static inline void Game_InitForcePowersDefaults( gentity_t *ent )
{
	if ( ent->s.number < MAX_CLIENTS )
	{
		ent->client->ps.forcePowersKnown = ( 1 << FP_HEAL )|( 1 << FP_LEVITATION )|( 1 << FP_SPEED )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_TELEPATHY )|( 1 << FP_GRIP )|( 1 << FP_LIGHTNING )|( 1 << FP_SABERTHROW )|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
		ent->client->ps.forcePowerLevel[FP_HEAL] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_1;
		ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_1;
		ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_LIGHTNING] = FORCE_LEVEL_1;
		ent->client->ps.forcePowerLevel[FP_TELEPATHY] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
		ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_3;
		ent->client->ps.forcePowerLevel[FP_GRIP] = FORCE_LEVEL_2;
	}
}

#endif // __G_GAME_HOOKS_H__
