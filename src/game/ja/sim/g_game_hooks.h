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

#include "sim/g_local.h"
#include "sim/g_anims.h"
#include "sim/Q3_Interface.h"
#include "sim/objectives.h"
#include "sim/g_nav.h"
#include "sim/wp_saber.h"

static inline void Game_IcarusInitEnt( gentity_t *e )
{
	e->m_iIcarusID = df3::script::kInvalidVmId;
}

// Wave 2 hooks (g_breakable, g_weapon, g_items, g_spawn, g_cmds)
extern cvar_t *g_saber;
extern void G_SetSabersFromCVars( gentity_t *ent );
extern qboolean G_CheckPlayerDarkSide( void );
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

static inline void Game_OnSetObjectiveChanged( void )
{
	G_CheckPlayerDarkSide();
}

// Wave 3 hooks (g_savegame, g_main, g_client)
extern void G_ReloadSaberData( gentity_t *ent );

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
	// Detour poly refs are rebuilt from .dfnav on load; clear cached waypoint refs (FIX-61/NAV-01).
	pEnt->waypoint = WAYPOINT_NONE;
	pEnt->lastWaypoint = WAYPOINT_NONE;
}

// ARC-03c Wave 1 hooks (NPC_utils, NPC_senses, NPC_reactions, NPC_goal, NPC_spawn, NPC_stats, NPC)
extern cvar_t *g_char_model;
extern stringID_table_t BSETTable[];
extern void G_InitPlayerFromCvars( gentity_t *ent );
extern qboolean PM_LockedAnim( int anim );
extern void NPC_BSCivilian_Default( int bState );

static inline const char *Game_CharModelString( void )
{
	return ( g_char_model && g_char_model->string ) ? g_char_model->string : "";
}

static inline int Game_NpcPistolWeapon( void )
{
	return WP_BLASTER_PISTOL;
}

static inline qboolean Game_NpcIsCutscenePlayerClass( class_t cls )
{
	return (qboolean)( cls == CLASS_PLAYER );
}

static inline qboolean Game_NpcIsCutscenePlayerName( const char *name )
{
	return (qboolean)( name && Q_stricmp( "player", name ) == 0 );
}

static inline const char *Game_NpcRemoteType( void )
{
	return "remote_sp";
}

static inline const char *Game_NpcPickImpWorkerType( void )
{
	return "ImpWorker";
}

static inline const char *Game_NpcPickRebelType( void )
{
	return "Rebel";
}

static inline void Game_NpcPrecacheSaberModel( class_t npcClass )
{
	(void)npcClass;
}

static inline void Game_NpcInitRetailDefaults( gentity_t *ent )
{
	(void)ent;
}

static inline void Game_InitPlayerFromCvars( gentity_t *ent )
{
	G_InitPlayerFromCvars( ent );
}

static inline void Game_NpcHandleNavFlags( gentity_t *self )
{
	(void)self;
}

static inline void Game_PreloadHumanoidAnims( void )
{
	G_ParseAnimFileSet( "_humanoid" );
}

static inline void Game_NpcRunCivilianBehavior( int bState )
{
	NPC_BSCivilian_Default( bState );
}

// ARC-03c Wave 2 hooks (NPC_move, NPC_combat, NPC_behavior, AI_Utils/Seeker/Howler/Grenadier/Sniper/Stormtrooper)
static inline int Game_NpcCanonicalWeapon( int weapon )
{
	return weapon;
}

// ARC-03c Wave 3 hooks (AI_Jedi)
static inline qboolean Game_AllowJediKataAndKick( void ) { return qtrue; }

// ARC-03d/e/f hooks (g_active, Q3_Interface, bg_pmove, wp_saber)
extern cvar_t *g_char_skin_head;
extern cvar_t *g_char_skin_torso;
extern cvar_t *g_char_skin_legs;
extern void G_ChangePlayerModel( gentity_t *ent, const char *newModel );

static inline void Game_OnSetObjective( int objectiveID, qboolean isFailed )
{
	if ( objectiveID == LIGHTSIDE_OBJ && isFailed )
	{
		G_CheckPlayerDarkSide();
	}
}

static inline int Game_ClampScriptForceLevel( int entID, int forceLevel, int currentLevel )
{
	(void)entID;
	(void)currentLevel;
	return forceLevel;
}

static inline qboolean Game_ScriptForcePowerUpdatesDatapad( void )
{
	return qfalse;
}

static inline void Game_ChangePlayerModel( gentity_t *ent, const char *newModel )
{
	G_ChangePlayerModel( ent, newModel );
}

static inline void Game_SetWinterGear( gentity_t *ent, int entID, qboolean enable )
{
	if ( entID == 0 || ( ent->NPC_type && Q_stricmp( ent->NPC_type, "player" ) == 0 ) )
	{
		char strSkin[MAX_QPATH];
		if ( enable )
		{
			Com_sprintf( strSkin, sizeof( strSkin ), "models/players/%s/|%s|%s|%s", g_char_model->string, g_char_skin_head->string, "torso_g1", "lower_e1" );
		}
		else if ( Q_stricmp( g_char_skin_head->string, "model_default" ) == 0
			&& Q_stricmp( g_char_skin_torso->string, "model_default" ) == 0
			&& Q_stricmp( g_char_skin_legs->string, "model_default" ) == 0 )
		{
			Com_sprintf( strSkin, sizeof( strSkin ), "models/players/%s/model_default.skin", g_char_model->string );
		}
		else
		{
			Com_sprintf( strSkin, sizeof( strSkin ), "models/players/%s/|%s|%s|%s", g_char_model->string, g_char_skin_head->string, g_char_skin_torso->string, g_char_skin_legs->string );
		}
		int iSkinID = gi.RE_RegisterSkin( strSkin );
		if ( iSkinID )
		{
			gi.G2API_SetSkin( &ent->ghoul2[ent->playerModel], G_SkinIndex( strSkin ), iSkinID );
		}
	}
}

static inline qboolean Game_GetObjectiveLightside( float *value )
{
	*value = level.clients[0].sess.mission_objectives[LIGHTSIDE_OBJ].status;
	return qtrue;
}

// ARC-03f Wave 1 hooks (ARC-12 pistol swap + NAV-01 steering for moved AI files)
static inline int Game_BryarDamageWeapon( const gentity_t *ent )
{
	(void)ent;
	return WP_BRYAR_PISTOL;
}

static inline int Game_BryarMissileWeapon( const gentity_t *ent )
{
	if ( ent->s.weapon == WP_BLASTER_PISTOL || ent->s.weapon == WP_JAWA )
	{
		return ent->s.weapon;
	}
	return WP_BRYAR_PISTOL;
}

// ARC-03f Wave 2 hooks (bg_pmove + wp_saber)
static inline qboolean Game_UsePmoveFootsteps( void )
{
	return qfalse;
}

static inline qboolean Game_HasForceHeal2Effect( void )
{
	return qtrue;
}

static inline void Game_InitDefaultSaber( gentity_t *ent )
{
	(void)ent;
}

static inline void Game_InitForcePowersDefaults( gentity_t *ent )
{
	if ( ent->s.number < MAX_CLIENTS )
	{
		if ( !g_cheats->integer )
		{
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_1;
		}
		else
		{
			ent->client->ps.forcePowersKnown = ( 1 << FP_HEAL )|( 1 << FP_LEVITATION )|( 1 << FP_SPEED )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_TELEPATHY )|( 1 << FP_GRIP )|( 1 << FP_LIGHTNING)|( 1 << FP_SABERTHROW)|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE )|( 1<< FP_RAGE )|( 1<< FP_DRAIN )|( 1<< FP_PROTECT )|( 1<< FP_ABSORB )|( 1<< FP_SEE );
			ent->client->ps.forcePowerLevel[FP_HEAL] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_LIGHTNING] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_TELEPATHY] = FORCE_LEVEL_2;
			ent->client->ps.forcePowerLevel[FP_RAGE] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_PROTECT] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_ABSORB] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_DRAIN] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SEE] = FORCE_LEVEL_1;
			ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_3;
			ent->client->ps.forcePowerLevel[FP_GRIP] = FORCE_LEVEL_2;
		}
	}
}

#endif // __G_GAME_HOOKS_H__
