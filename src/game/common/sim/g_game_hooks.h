/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3 (GPLv2-only).
===========================================================================
*/

// Runtime per-game hooks for the unified df3game library (ARC-83).

#ifndef __G_GAME_HOOKS_H__
#define __G_GAME_HOOKS_H__

#include "sim/g_local.h"
#include "sim/g_functions.h"
#include "sim/g_anims.h"
#include "sim/df3_script_iface.h"
#include "sim/objectives.h"
#include "sim/g_nav.h"
#include "sim/wp_saber.h"
#include "core/force_floor.h"
#include "core/force_side.h"

static inline void Game_IcarusInitEnt( gentity_t *e )
{
	if ( G_IsOutcastGame() )
	{
		Df3Game()->FreeEntity( e );
	}
	else
	{
		e->m_iIcarusID = df3::script::kInvalidVmId;
	}
}

extern cvar_t *g_saber;
extern cvar_t *g_forceManual;
extern cvar_t *g_char_model;
extern cvar_t *g_char_skin_head;
extern cvar_t *g_char_skin_torso;
extern cvar_t *g_char_skin_legs;
extern stringID_table_t BSETTable[];

extern void G_SetSabersFromCVars( gentity_t *ent );
extern qboolean G_CheckPlayerDarkSide( void );
extern qboolean G_ClientCommandGame( gentity_t *ent, const char *cmd );
extern void G_ReloadSaberData( gentity_t *ent );
extern void G_InitPlayerFromCvars( gentity_t *ent );
extern void G_ChangePlayerModel( gentity_t *ent, const char *newModel );
extern qboolean PM_LockedAnim( int anim );
extern void NPC_BSCivilian_Default( int bState );
extern void NPC_BehaviorSet_Default( int bState );
extern void SP_NPC_spawner( gentity_t *self );
extern void WP_InitForcePowers( gentity_t *ent );
extern void Jedi_ClearTimers( gentity_t *ent );
extern void G_CreateG2AttachedWeaponModel( gentity_t *ent, const char *weaponModel, int boltNum, int weaponNum );

static inline void Game_BreakableGravityPrecache( void )
{
	if ( G_IsOutcastGame() )
	{
		return;
	}
	G_EffectIndex( "melee/kick_impact" );
	G_EffectIndex( "melee/kick_impact_silent" );
	G_SoundIndex( "sound/movers/objects/objectHitHeavy.wav" );
}

static inline void Game_BreakableTieFighterNoSplash( gentity_t *ent )
{
	if ( !G_IsOutcastGame() )
	{
		return;
	}
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass2.wav" );
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass3.wav" );
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass4.wav" );
	G_SoundIndex( "sound/weapons/tie_fighter/tiepass5.wav" );
	ent->e_ThinkFunc = thinkF_TieFighterThink;
	ent->nextthink = level.time + FRAMETIME;
}

static inline void Game_RegisterDefaultItems( void )
{
	if ( G_IsOutcastGame() )
	{
		RegisterItem( FindItemForWeapon( WP_BLASTER_PISTOL ) );
		RegisterItem( FindItemForInventory( INV_ELECTROBINOCULARS ) );
		RegisterItem( FindItemForWeapon( WP_STUN_BATON ) );
	}
	else
	{
		RegisterItem( FindItemForInventory( INV_ELECTROBINOCULARS ) );
	}
}

static inline void Game_SetSabersFromCVars( gentity_t *ent )
{
	if ( G_IsOutcastGame() )
	{
		if ( ent && ent->client )
		{
			const char *hilt = ( g_saber && g_saber->string && g_saber->string[0] ) ? g_saber->string : "kyle";
			if ( !WP_SaberParseParms( hilt, &ent->client->ps.saber[0] ) )
			{
				WP_SaberParseParms( "kyle", &ent->client->ps.saber[0] );
			}
		}
	}
	else
	{
		G_SetSabersFromCVars( ent );
	}
}

static inline const char *Game_SaberCvarString( void )
{
	return ( g_saber && g_saber->string ) ? g_saber->string : "";
}

static inline void Game_OnSetObjectiveChanged( void )
{
	if ( !G_IsOutcastGame() )
	{
		G_CheckPlayerDarkSide();
	}
}

static inline void Game_SaveGamePostLoadNPCClient( gentity_t *pEnt )
{
	if ( !G_IsOutcastGame() )
	{
		G_ReloadSaberData( pEnt );
	}
}

static inline void Game_SaveGamePostLoadEntity( gentity_t *pEnt )
{
	// Detour poly refs are rebuilt from .dfnav on load; clear cached waypoint refs (FIX-61/NAV-01).
	pEnt->waypoint = WAYPOINT_NONE;
	pEnt->lastWaypoint = WAYPOINT_NONE;
}

static inline const char *Game_CharModelString( void )
{
	if ( G_IsOutcastGame() )
	{
		return "";
	}
	return ( g_char_model && g_char_model->string ) ? g_char_model->string : "";
}

static inline qboolean Game_NpcIsCutscenePlayerClass( class_t cls )
{
	return (qboolean)( G_IsOutcastGame() ? ( cls == CLASS_KYLE ) : ( cls == CLASS_PLAYER ) );
}

static inline qboolean Game_NpcIsCutscenePlayerName( const char *name )
{
	if ( !name )
	{
		return qfalse;
	}
	return (qboolean)( Q_stricmp( G_IsOutcastGame() ? "kyle" : "player", name ) == 0 );
}

// Owner decision 2026-12-02 (#5): keep JO ImpWorker2/3 and Rebel2 skin variety.
static inline const char *Game_NpcPickImpWorkerType( void )
{
	if ( !G_IsOutcastGame() )
	{
		return "ImpWorker";
	}
	if ( !Q_irand( 0, 2 ) )
	{
		return "ImpWorker";
	}
	return Q_irand( 0, 1 ) ? "ImpWorker2" : "ImpWorker3";
}

static inline const char *Game_NpcPickRebelType( void )
{
	if ( !G_IsOutcastGame() )
	{
		return "Rebel";
	}
	return Q_irand( 0, 1 ) ? "Rebel" : "Rebel2";
}

static inline void Game_InitPlayerFromCvars( gentity_t *ent )
{
	if ( !G_IsOutcastGame() )
	{
		G_InitPlayerFromCvars( ent );
	}
}

static inline void Game_NpcHandleNavFlags( gentity_t *self )
{
	if ( G_IsOutcastGame() && self->NPC->consecutiveBlockedMoves > 20 )
	{
		self->NPC->consecutiveBlockedMoves = 0;
	}
}

static inline void Game_PreloadHumanoidAnims( void )
{
	if ( !G_IsOutcastGame() )
	{
		G_ParseAnimFileSet( "_humanoid" );
	}
}

static inline void Game_NpcRunCivilianBehavior( int bState )
{
	if ( G_IsOutcastGame() )
	{
		NPC_BehaviorSet_Default( bState );
	}
	else
	{
		NPC_BSCivilian_Default( bState );
	}
}

static inline void Game_OnSetObjective( int objectiveID, qboolean isFailed )
{
	if ( !G_IsOutcastGame() && objectiveID == LIGHTSIDE_OBJ && isFailed )
	{
		G_CheckPlayerDarkSide();
	}
}

static inline qboolean Game_IsPlayerForcePowerAllowed( int forcePower )
{
	if ( forcePower < 0 || forcePower >= NUM_FORCE_POWERS )
	{
		return qfalse;
	}
	return DF3_IsPlayerForcePowerAllowed( (forcePowers_t)forcePower, G_IsOutcastGame() ? 1 : 0 ) ? qtrue : qfalse;
}

// FRC-09: strip dark Force powers from the player in Outcast (handles legacy saves,
// loadout writes, and map transitions without affecting NPC dark Force powers).
static inline void Game_SanitizePlayerForcePowers( playerState_t *ps )
{
	if ( !ps || !G_IsOutcastGame() )
	{
		return;
	}
	for ( int p = 0; p < NUM_FORCE_POWERS; ++p )
	{
		if ( !Game_IsPlayerForcePowerAllowed( p ) )
		{
			ps->forcePowersKnown &= ~( 1 << p );
			ps->forcePowersActive &= ~( 1 << p );
			ps->forcePowersForced &= ~( 1 << p );
			ps->forcePowerLevel[p] = FORCE_LEVEL_0;
		}
	}
}

static inline int Game_ClampScriptForceLevel( int entID, int forcePower, int forceLevel, int currentLevel )
{
	if ( entID == 0 && !Game_IsPlayerForcePowerAllowed( forcePower ) )
	{
		return FORCE_LEVEL_0;
	}
	// UI-55: scenario Force grants act as a floor in both JO and JA so player-spent
	// act points are never downgraded by start-of-map scripts.
	return DF3_ForceFloorLevel( forceLevel,
		currentLevel,
		1,
		( entID == 0 ) ? 1 : 0 );
}

static inline qboolean Game_ScriptForcePowerUpdatesDatapad( void )
{
	return G_IsOutcastGame();
}

static inline void Game_ChangePlayerModel( gentity_t *ent, const char *newModel )
{
	if ( !G_IsOutcastGame() )
	{
		G_ChangePlayerModel( ent, newModel );
	}
}

static inline void Game_SetWinterGear( gentity_t *ent, int entID, qboolean enable )
{
	if ( G_IsOutcastGame() )
	{
		return;
	}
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
	if ( G_IsOutcastGame() )
	{
		return qfalse;
	}
	*value = level.clients[0].sess.mission_objectives[LIGHTSIDE_OBJ].status;
	return qtrue;
}

static inline void Game_InitForcePowersDefaults( gentity_t *ent )
{
	if ( ent->s.number >= MAX_CLIENTS )
	{
		return;
	}
	if ( G_IsOutcastGame() )
	{
		// FRC-09: no dark Force powers (FP_GRIP/FP_LIGHTNING) for the player in Outcast.
		ent->client->ps.forcePowersKnown = ( 1 << FP_HEAL )|( 1 << FP_LEVITATION )|( 1 << FP_SPEED )|( 1 << FP_PUSH )|( 1 << FP_PULL )|( 1 << FP_TELEPATHY )|( 1 << FP_SABERTHROW )|( 1 << FP_SABER_DEFENSE )|( 1 << FP_SABER_OFFENSE );
		ent->client->ps.forcePowerLevel[FP_HEAL] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_LEVITATION] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_PUSH] = FORCE_LEVEL_1;
		ent->client->ps.forcePowerLevel[FP_PULL] = FORCE_LEVEL_1;
		ent->client->ps.forcePowerLevel[FP_SABERTHROW] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_SPEED] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_TELEPATHY] = FORCE_LEVEL_2;
		ent->client->ps.forcePowerLevel[FP_SABER_DEFENSE] = FORCE_LEVEL_3;
		ent->client->ps.forcePowerLevel[FP_SABER_OFFENSE] = FORCE_LEVEL_3;
		return;
	}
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

#endif // __G_GAME_HOOKS_H__
