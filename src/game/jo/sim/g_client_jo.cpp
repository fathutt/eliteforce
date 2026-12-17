/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.
===========================================================================
*/

// Jedi Outcast per-game player identity (Kyle Katarn), default loadout,
// transition restore, howler bones/bolts, and legacy G_StandardHumanoid(const char*)
// overload for src/game/common/game/g_client.cpp (ARC-03b).

#include "g_headers.h"
#include "cgame/cg_local.h"
#include "sim/Q3_Interface.h"
#include "sim/g_local.h"
#include "sim/g_functions.h"
#include "sim/anims.h"
#include "sim/wp_saber.h"
#include "sim/b_local.h"

extern cvar_t *g_saber_color;

extern void G_SetG2PlayerModel( gentity_t * const ent, const char *modelName, const char *customSkin, const char *surfOff, const char *surfOn );
extern void G_CreateG2AttachedWeaponModel( gentity_t *ent, const char *weaponModel, int boltNum, int weaponNum );
extern void G_LoadAnimFileSet( gentity_t *ent, const char *modelName );
extern saber_colors_t TranslateSaberColor( const char *name );
extern void WP_InitForcePowers( gentity_t *ent );

void G_ClientPrecachePlayerDeathmatch( gentity_t *ent )
{
	(void)ent;
	RegisterItem( FindItemForWeapon( WP_SABER ) );
	G_SkinIndex( "models/players/kyle/model_fpls2.skin" );
}

void G_ClientInitPlayerStart( gentity_t *ent )
{
	// Outcast keeps previous health/armor/weapons across all campaign maps.
	ent->spawnflags |= 1; // KEEP_PREV
}

void G_ClientSetupHowlerBolts( gentity_t *ent )
{
	ent->headBolt = gi.G2API_AddBolt( &ent->ghoul2[ent->playerModel], "cranium" );
}

void G_ClientSetupHowlerBones( gentity_t *ent, const vec3_t angles )
{
	ent->thoracicBone = gi.G2API_GetBoneIndex( &ent->ghoul2[ent->playerModel], "thoracic", qtrue );
	if ( ent->thoracicBone >= 0 )
	{
		gi.G2API_SetBoneAnglesIndex( &ent->ghoul2[ent->playerModel], ent->thoracicBone, angles, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, NULL, 0, 0 );
	}
	ent->craniumBone = gi.G2API_GetBoneIndex( &ent->ghoul2[ent->playerModel], "cranium", qtrue );
	if ( ent->craniumBone >= 0 )
	{
		gi.G2API_SetBoneAnglesIndex( &ent->ghoul2[ent->playerModel], ent->craniumBone, angles, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, NULL, 0, 0 );
	}
}

static void G_SetSkinOutcast( gentity_t *ent, const char *modelName, const char *customSkin )
{
	char skinName[MAX_QPATH];
	if ( !customSkin )
	{
		Com_sprintf( skinName, sizeof( skinName ), "models/players/%s/model_default.skin", modelName );
	}
	else
	{
		Com_sprintf( skinName, sizeof( skinName ), "models/players/%s/model_%s.skin", modelName, customSkin );
	}
	int skin = gi.RE_RegisterSkin( skinName );
	if ( !skin && customSkin )
	{
		Com_sprintf( skinName, sizeof( skinName ), "models/players/%s/model_default.skin", modelName );
		skin = gi.RE_RegisterSkin( skinName );
	}
	if ( skin )
	{
		gi.G2API_SetSkin( &ent->ghoul2[ent->playerModel], G_SkinIndex( skinName ), skin );
	}
}

void Player_RestoreFromPrevLevel( gentity_t *ent )
{
	gclient_t *client = ent->client;
	int i;

	assert( client );
	if ( client )
	{
		char s[MAX_STRING_CHARS];
		const char *var;
		int saberActive;

		gi.Cvar_VariableStringBuffer( sCVARNAME_PLAYERSAVE, s, sizeof( s ) );

		if ( strlen( s ) )
		{
			long long saberLockTimeLL = 0;
			sscanf( s, "%i %i %i %i %i %i %i %f %f %f %i %i %i %i %i %lld",
				&client->ps.stats[STAT_HEALTH],
				&client->ps.stats[STAT_ARMOR],
				&client->ps.stats[STAT_WEAPONS],
				&client->ps.stats[STAT_ITEMS],
				&client->ps.weapon,
				&client->ps.weaponstate,
				&client->ps.batteryCharge,
				&client->ps.viewangles[0],
				&client->ps.viewangles[1],
				&client->ps.viewangles[2],
				&client->ps.forcePowersKnown,
				&client->ps.forcePower,
				&saberActive,
				&client->ps.saberAnimLevel,
				&client->ps.saberLockEnemy,
				&saberLockTimeLL );
			client->ps.saberLockTime = (int64_t)saberLockTimeLL;
			client->ps.SaberSetActive( saberActive ? qtrue : qfalse );
			ent->health = client->ps.stats[STAT_HEALTH];

			gi.Cvar_VariableStringBuffer( "playerammo", s, sizeof( s ) );
			i = 0;
			var = strtok( s, " " );
			while ( var != NULL )
			{
				client->ps.ammo[i++] = atoi( var );
				var = strtok( NULL, " " );
			}
			assert( i == AMMO_MAX );

			gi.Cvar_VariableStringBuffer( "playerinv", s, sizeof( s ) );
			i = 0;
			var = strtok( s, " " );
			while ( var != NULL )
			{
				client->ps.inventory[i++] = atoi( var );
				var = strtok( NULL, " " );
			}
			assert( i == INV_MAX );

			gi.Cvar_VariableStringBuffer( "playerfplvl", s, sizeof( s ) );
			i = 0;
			var = strtok( s, " " );
			while ( var != NULL )
			{
				client->ps.forcePowerLevel[i++] = atoi( var );
				var = strtok( NULL, " " );
			}
			assert( i == NUM_FORCE_POWERS );

			client->ps.forcePowerMax = FORCE_POWER_MAX;
			client->ps.forceGripEntityNum = ENTITYNUM_NONE;
		}
	}
}

void G_ClientSpawnFullSaveRestore( gentity_t *ent )
{
	if ( ent->client->NPC_class == CLASS_ATST )
	{
		G_LoadAnimFileSet( ent, "atst" );
		G_SetSkinOutcast( ent, "atst", NULL );
	}
	else
	{
		G_LoadAnimFileSet( ent, "kyle" );
		G_SetSkinOutcast( ent, "kyle", NULL );
	}
}

void G_ClientSpawnIdentityAndLoadout( gentity_t *ent, gentity_t *spawnPoint, SavedGameJustLoaded_e eSavedGameJustLoaded )
{
	(void)eSavedGameJustLoaded;
	gclient_t *client = ent->client;

	ent->classname = "player";
	client->squadname = ent->targetname = ent->script_targetname = ent->NPC_type = "kyle";
	if ( ent->client->NPC_class == CLASS_NONE )
	{
		ent->client->NPC_class = CLASS_KYLE;
	}

	client->ps.stats[STAT_WEAPONS] = ( 1 << WP_NONE );
	client->ps.stats[STAT_WEAPONS] |= ( 1 << WP_BLASTER_PISTOL );
	client->ps.inventory[INV_ELECTROBINOCULARS] = 1;

	if ( spawnPoint->spawnflags & 32 ) // STUN_BATON
	{
		client->ps.stats[STAT_WEAPONS] |= ( 1 << WP_STUN_BATON );
	}
	else
	{
		client->ps.stats[STAT_WEAPONS] |= ( 1 << WP_SABER );
	}

	for ( int i = 0; i < AMMO_THERMAL; i++ )
	{
		client->ps.ammo[i] = ammoData[i].max;
	}

	WP_SaberParseParms( "kyle", &client->ps.saber[0] );
	client->ps.saber[0].blade[0].color = TranslateSaberColor( g_saber_color->string );
	Com_Printf( "saber: blade colour %i from \"%s\"\n",
		(int)client->ps.saber[0].blade[0].color, g_saber_color->string );
	client->ps.SaberDeactivate();
	client->ps.SetSaberLength( 0 );
	WP_InitForcePowers( ent );

	client->ps.weapon = WP_BLASTER_PISTOL;
	client->ps.weaponstate = WEAPON_READY;
}

void G_ClientSpawnRestoreAndModel( gentity_t *ent, gentity_t *spawnPoint, SavedGameJustLoaded_e eSavedGameJustLoaded, qboolean qbLoadTransition )
{
	if ( eSavedGameJustLoaded == eAUTO ||
		(spawnPoint->spawnflags & 1) ||
		qbLoadTransition == qtrue )
	{
		Player_RestoreFromPrevLevel( ent );
	}

	if ( eSavedGameJustLoaded == eNO )
	{
		ent->weaponModel[0] = -1;
		G_SetG2PlayerModel( ent, "kyle", NULL, NULL, NULL );
	}
	else
	{
		G_ClientSpawnFullSaveRestore( ent );
	}
}

void G_ClientSpawnIcarus( gentity_t *ent )
{
	Df3Game()->FreeEntity( ent );
	Df3Game()->InitEntity( ent );
}

void G_ClientSpawnFinalize( gentity_t *ent )
{
	(void)ent;
}

void G_ClientDisconnectIcarus( gentity_t *ent )
{
	(void)ent;
}
