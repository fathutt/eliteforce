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

// Jedi Academy per-game player identity, cvar appearance, saber loadout,
// transition restore, and ICARUS client hooks for src/game/common/game/g_client.cpp (ARC-03b).

#include "icarus/IcarusInterface.h"
#include "cgame/cg_local.h"
#include "game/Q3_Interface.h"
#include "game/g_local.h"
#include "game/g_functions.h"
#include "game/anims.h"
#include "game/wp_saber.h"
#include "game/objectives.h"
#include "game/b_local.h"

extern cvar_t *g_char_model;
extern cvar_t *g_char_skin_head;
extern cvar_t *g_char_skin_torso;
extern cvar_t *g_char_skin_legs;
extern cvar_t *g_char_color_red;
extern cvar_t *g_char_color_green;
extern cvar_t *g_char_color_blue;
extern cvar_t *g_saber;
extern cvar_t *g_saber2;
extern cvar_t *g_saber_color;
extern cvar_t *g_saber2_color;
extern cvar_t *g_saberDarkSideSaberColor;

extern int G_SkinNumberFor( const char *skinName, int handle );
extern void G_SetG2PlayerModel( gentity_t * const ent, const char *modelName, const char *customSkin, const char *surfOff, const char *surfOn );
extern void G_CreateG2AttachedWeaponModel( gentity_t *ent, const char *weaponModel, int boltNum, int weaponNum );
extern void G_LoadAnimFileSet( gentity_t *ent, const char *modelName );
extern void Boba_Precache( void );
extern saber_colors_t TranslateSaberColor( const char *name );
extern void WP_RemoveSaber( gentity_t *ent, int saberNum );
extern void WP_InitForcePowers( gentity_t *ent );

void G_ClientPrecachePlayerDeathmatch( gentity_t *ent )
{
	if ( ent->spawnflags & 32 ) // STUN_BATON
	{
		RegisterItem( FindItemForWeapon( WP_STUN_BATON ) );
	}
	else
	{
		RegisterItem( FindItemForWeapon( WP_SABER ) );
		saberInfo_t saber;
		WP_SaberParseParms( g_saber->string, &saber );
		if ( saber.model ) G_ModelIndex( saber.model );
		if ( saber.brokenSaber1 ) G_ModelIndex( saber.brokenSaber1 );
		if ( saber.brokenSaber2 ) G_ModelIndex( saber.brokenSaber2 );
		if ( saber.skin ) G_SkinIndex( saber.skin );
		WP_SaberFreeStrings( saber );
	}
}

void G_ClientInitPlayerStart( gentity_t *ent )
{
	(void)ent;
}

void G_ClientSetupHowlerBolts( gentity_t *ent )
{
	ent->genericBolt1 = gi.G2API_AddBolt( &ent->ghoul2[ent->playerModel], "Tongue01" );
	ent->genericBolt2 = gi.G2API_AddBolt( &ent->ghoul2[ent->playerModel], "Tongue08" );
}

void G_ClientSetupHowlerBones( gentity_t *ent, const vec3_t angles )
{
	(void)ent;
	(void)angles;
}

static void Player_RestoreFromPrevLevel( gentity_t *ent, SavedGameJustLoaded_e eSavedGameJustLoaded )
{
	(void)eSavedGameJustLoaded;
	gclient_t *client = ent->client;
	int i;

	assert( client );
	if ( client )
	{
		char s[MAX_STRING_CHARS];
		char saber0Name[MAX_QPATH];
		char saber1Name[MAX_QPATH];
		const char *var;

		gi.Cvar_VariableStringBuffer( sCVARNAME_PLAYERSAVE, s, sizeof( s ) );

		if ( strlen( s ) )
		{
			int saber1BladeActive[8];
			int saber2BladeActive[8];
			unsigned int saber1BladeColor[8];
			unsigned int saber2BladeColor[8];

			static_assert( sizeof( saber0Name ) == 64, "the %63s below is this buffer's size minus one" );
			static_assert( sizeof( saber1Name ) == 64, "the %63s below is this buffer's size minus one" );

			sscanf( s, "%i %i %i %i %i %i %i %f %f %f %i %i %i %i %i %63s %i %i %i %i %i %i %i %i %u %u %u %u %u %u %u %u %63s %i %i %i %i %i %i %i %i %u %u %u %u %u %u %u %u %i %i %i %i",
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
				&client->ps.forcePowerMax,
				&client->ps.forcePowerRegenRate,
				&client->ps.forcePowerRegenAmount,
				saber0Name,
				&saber1BladeActive[0],
				&saber1BladeActive[1],
				&saber1BladeActive[2],
				&saber1BladeActive[3],
				&saber1BladeActive[4],
				&saber1BladeActive[5],
				&saber1BladeActive[6],
				&saber1BladeActive[7],
				&saber1BladeColor[0],
				&saber1BladeColor[1],
				&saber1BladeColor[2],
				&saber1BladeColor[3],
				&saber1BladeColor[4],
				&saber1BladeColor[5],
				&saber1BladeColor[6],
				&saber1BladeColor[7],
				saber1Name,
				&saber2BladeActive[0],
				&saber2BladeActive[1],
				&saber2BladeActive[2],
				&saber2BladeActive[3],
				&saber2BladeActive[4],
				&saber2BladeActive[5],
				&saber2BladeActive[6],
				&saber2BladeActive[7],
				&saber2BladeColor[0],
				&saber2BladeColor[1],
				&saber2BladeColor[2],
				&saber2BladeColor[3],
				&saber2BladeColor[4],
				&saber2BladeColor[5],
				&saber2BladeColor[6],
				&saber2BladeColor[7],
				&client->ps.saberStylesKnown,
				&client->ps.saberAnimLevel,
				&client->ps.saberLockEnemy,
				&client->ps.saberLockTime );

			for ( int j = 0; j < 8; j++ )
			{
				client->ps.saber[0].blade[j].active = saber1BladeActive[j] ? qtrue : qfalse;
				client->ps.saber[0].blade[j].color = (saber_colors_t)saber1BladeColor[j];
				client->ps.saber[1].blade[j].active = saber2BladeActive[j] ? qtrue : qfalse;
				client->ps.saber[1].blade[j].color = (saber_colors_t)saber2BladeColor[j];
			}

			ent->health = client->ps.stats[STAT_HEALTH];

			if ( ent->client->ps.saber[0].name && gi.bIsFromZone( ent->client->ps.saber[0].name, TAG_G_ALLOC ) )
			{
				gi.Free( ent->client->ps.saber[0].name );
			}
			ent->client->ps.saber[0].name = 0;

			if ( ent->client->ps.saber[1].name && gi.bIsFromZone( ent->client->ps.saber[1].name, TAG_G_ALLOC ) )
			{
				gi.Free( ent->client->ps.saber[1].name );
			}
			ent->client->ps.saber[1].name = 0;

			if ( saber0Name[0] && Q_stricmp( "(null)", saber0Name ) != 0 )
			{
				ent->client->ps.saber[0].name = G_NewString( saber0Name );
			}
			if ( saber1Name[0] && Q_stricmp( "(null)", saber1Name ) != 0 )
			{
				ent->client->ps.saber[1].name = G_NewString( saber1Name );
				ent->client->ps.dualSabers = qtrue;
			}
			else
			{
				ent->client->ps.dualSabers = qfalse;
			}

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

			client->ps.forceGripEntityNum = client->ps.forceDrainEntityNum = ENTITYNUM_NONE;
		}
	}
}

void G_SetSkin( gentity_t *ent )
{
	char skinName[MAX_QPATH];
	if ( Q_stricmp( "hoth2", level.mapname ) == 0
		|| Q_stricmp( "hoth3", level.mapname ) == 0 )
	{
		Com_sprintf( skinName, sizeof( skinName ), "models/players/%s/|%s|%s|%s", g_char_model->string, g_char_skin_head->string, "torso_g1", "lower_e1" );
	}
	else if ( Q_stricmp( g_char_skin_head->string, "model_default" ) == 0 && Q_stricmp( g_char_skin_torso->string, "model_default" ) == 0 && Q_stricmp( g_char_skin_legs->string, "model_default" ) == 0 )
	{
		Com_sprintf( skinName, sizeof( skinName ), "models/players/%s/model_default.skin", g_char_model->string );
	}
	else
	{
		Com_sprintf( skinName, sizeof( skinName ), "models/players/%s/|%s|%s|%s", g_char_model->string, g_char_skin_head->string, g_char_skin_torso->string, g_char_skin_legs->string );
	}

	int skin = gi.RE_RegisterSkin( skinName );
	if ( !skin )
	{
		Com_sprintf( skinName, sizeof( skinName ), "models/players/%s/model_default.skin", g_char_model->string );
		skin = gi.RE_RegisterSkin( skinName );
	}
	if ( !skin )
	{
		gi.Printf( S_COLOR_YELLOW "no skin for the player from the console: "
			"g_char_model \"%s\", head \"%s\", torso \"%s\", legs \"%s\"\n",
			g_char_model->string, g_char_skin_head->string,
			g_char_skin_torso->string, g_char_skin_legs->string );
	}
	if ( skin )
	{
		gi.G2API_SetSkin( &ent->ghoul2[ent->playerModel], G_SkinNumberFor( skinName, skin ), skin );
	}

	if ( g_char_color_red->integer
		|| g_char_color_green->integer
		|| g_char_color_blue->integer )
	{
		ent->client->renderInfo.customRGBA[0] = g_char_color_red->integer;
		ent->client->renderInfo.customRGBA[1] = g_char_color_green->integer;
		ent->client->renderInfo.customRGBA[2] = g_char_color_blue->integer;
		ent->client->renderInfo.customRGBA[3] = 255;
	}
}

void G_RemovePlayerModel( gentity_t *ent )
{
	if ( ent->playerModel >= 0 && ent->ghoul2.size() )
	{
		gi.G2API_RemoveGhoul2Model( ent->ghoul2, ent->playerModel );
		ent->playerModel = -1;
	}
}

void G_AddWeaponModels( gentity_t *ent )
{
	if ( !ent || !ent->client )
	{
		return;
	}
	if ( ent->weaponModel[0] == -1 )
	{
		if ( ent->client->ps.weapon == WP_SABER )
		{
			WP_SaberAddG2SaberModels( ent );
		}
		else if ( ent->client->ps.weapon != WP_NONE )
		{
			G_CreateG2AttachedWeaponModel( ent, weaponData[ent->client->ps.weapon].weaponMdl, ent->handRBolt, 0 );
		}
	}
}

void G_ChangePlayerModel( gentity_t *ent, const char *newModel );

void G_SetSabersFromCVars( gentity_t *ent )
{
	if ( g_saber->string
		&& g_saber->string[0]
		&& Q_stricmp( "none", g_saber->string )
		&& Q_stricmp( "NULL", g_saber->string ) )
	{
		WP_SaberParseParms( g_saber->string, &ent->client->ps.saber[0] );
		if ( ent->client->ps.saber[0].stylesLearned )
		{
			ent->client->ps.saberStylesKnown |= ent->client->ps.saber[0].stylesLearned;
		}
		if ( ent->client->ps.saber[0].singleBladeStyle )
		{
			ent->client->ps.saberStylesKnown |= ent->client->ps.saber[0].singleBladeStyle;
		}
	}

	if ( player
		&& player->client
		&& player->client->sess.mission_objectives[LIGHTSIDE_OBJ].status == 2
		&& g_saberDarkSideSaberColor->integer )
	{
		for ( int n = 0; n < MAX_BLADES; n++ )
		{
			ent->client->ps.saber[0].blade[n].color = SABER_RED;
		}
	}
	else if ( g_saber_color->string )
	{
		saber_colors_t color = TranslateSaberColor( g_saber_color->string );
		for ( int n = 0; n < MAX_BLADES; n++ )
		{
			ent->client->ps.saber[0].blade[n].color = color;
		}
	}
	if ( g_saber2->string
		&& g_saber2->string[0]
		&& Q_stricmp( "none", g_saber2->string )
		&& Q_stricmp( "NULL", g_saber2->string ) )
	{
		if ( !(ent->client->ps.saber[0].saberFlags & SFL_TWO_HANDED) )
		{
			WP_SaberParseParms( g_saber2->string, &ent->client->ps.saber[1] );
			if ( ent->client->ps.saber[1].stylesLearned )
			{
				ent->client->ps.saberStylesKnown |= ent->client->ps.saber[1].stylesLearned;
			}
			if ( ent->client->ps.saber[1].singleBladeStyle )
			{
				ent->client->ps.saberStylesKnown |= ent->client->ps.saber[1].singleBladeStyle;
			}
			if ( (ent->client->ps.saber[1].saberFlags & SFL_TWO_HANDED) )
			{
				WP_RemoveSaber( ent, 1 );
			}
			else
			{
				ent->client->ps.dualSabers = qtrue;
				if ( player
					&& player->client
					&& player->client->sess.mission_objectives[LIGHTSIDE_OBJ].status == 2
					&& g_saberDarkSideSaberColor->integer )
				{
					for ( int n = 0; n < MAX_BLADES; n++ )
					{
						ent->client->ps.saber[1].blade[n].color = SABER_RED;
					}
				}
				else if ( g_saber2_color->string )
				{
					saber_colors_t color = TranslateSaberColor( g_saber2_color->string );
					for ( int n = 0; n < MAX_BLADES; n++ )
					{
						ent->client->ps.saber[1].blade[n].color = color;
					}
				}
			}
		}
	}
}

void G_InitPlayerFromCvars( gentity_t *ent )
{
	if ( Q_stricmp( g_char_skin_head->string, "model_default" ) == 0 && Q_stricmp( g_char_skin_torso->string, "model_default" ) == 0 && Q_stricmp( g_char_skin_legs->string, "model_default" ) == 0 )
		G_ChangePlayerModel( ent, va( "%s|model_default", g_char_model->string ) );
	else
		G_ChangePlayerModel( ent, va( "%s|%s|%s|%s", g_char_model->string, g_char_skin_head->string, g_char_skin_torso->string, g_char_skin_legs->string ) );

	if ( ent->NPC_type && gi.bIsFromZone( ent->NPC_type, TAG_G_ALLOC ) )
	{
		gi.Free( ent->NPC_type );
	}
	ent->NPC_type = (char *)"player";
	if ( ent->client->clientInfo.customBasicSoundDir && gi.bIsFromZone( ent->client->clientInfo.customBasicSoundDir, TAG_G_ALLOC ) )
	{
		gi.Free( ent->client->clientInfo.customBasicSoundDir );
	}

	char snd[512];
	gi.Cvar_VariableStringBuffer( "snd", snd, sizeof( snd ) );
	ent->client->clientInfo.customBasicSoundDir = G_NewString( snd );

	G_RemoveWeaponModels( ent );
	G_SetSabersFromCVars( ent );
	G_AddWeaponModels( ent );
	NPC_SetAnim( ent, SETANIM_LEGS, ent->client->ps.legsAnim, SETANIM_FLAG_NORMAL | SETANIM_FLAG_RESTART );
	NPC_SetAnim( ent, SETANIM_TORSO, ent->client->ps.torsoAnim, SETANIM_FLAG_NORMAL | SETANIM_FLAG_RESTART );
	if ( !ent->s.number )
	{
		ClientUserinfoChanged( ent->s.number );
	}
	if ( g_char_color_red->integer
		|| g_char_color_green->integer
		|| g_char_color_blue->integer )
	{
		ent->client->renderInfo.customRGBA[0] = g_char_color_red->integer;
		ent->client->renderInfo.customRGBA[1] = g_char_color_green->integer;
		ent->client->renderInfo.customRGBA[2] = g_char_color_blue->integer;
		ent->client->renderInfo.customRGBA[3] = 255;
	}
}

void G_ChangePlayerModel( gentity_t *ent, const char *newModel )
{
	if ( !ent || !ent->client || !newModel )
	{
		return;
	}

	G_RemovePlayerModel( ent );
	if ( Q_stricmp( "player", newModel ) == 0 )
	{
		G_InitPlayerFromCvars( ent );
		return;
	}

	if ( ent->NPC_type && gi.bIsFromZone( ent->NPC_type, TAG_G_ALLOC ) )
	{
		gi.Free( ent->NPC_type );
	}
	ent->NPC_type = G_NewString( newModel );
	G_RemoveWeaponModels( ent );

	if ( strchr( newModel, '|' ) )
	{
		char name[MAX_QPATH];
		Q_strncpyz( name, newModel );
		char *p = strchr( name, '|' );
		*p = 0;
		p++;

		if ( strstr( p, "model_default" ) )
			G_SetG2PlayerModel( ent, name, NULL, NULL, NULL );
		else
			G_SetG2PlayerModel( ent, name, p, NULL, NULL );
	}
	else
	{
		if ( NPC_ParseParms( ent->NPC_type, ent ) )
		{
			G_AddWeaponModels( ent );
			NPC_SetAnim( ent, SETANIM_LEGS, ent->client->ps.legsAnim, SETANIM_FLAG_NORMAL | SETANIM_FLAG_RESTART );
			NPC_SetAnim( ent, SETANIM_TORSO, ent->client->ps.torsoAnim, SETANIM_FLAG_NORMAL | SETANIM_FLAG_RESTART );
			ClientUserinfoChanged( ent->s.number );
			if ( ent->client->NPC_class == CLASS_BOBAFETT
				|| ent->client->NPC_class == CLASS_ROCKETTROOPER )
			{
				Boba_Precache();
			}
		}
		else
		{
			gi.Printf( S_COLOR_RED"G_ChangePlayerModel: cannot find NPC %s\n", newModel );
			G_ChangePlayerModel( ent, "stormtrooper" );
		}
	}
}

void G_ReloadSaberData( gentity_t *ent )
{
	if ( ent->client->ps.saber[0].name != NULL )
	{
		WP_SaberParseParms( ent->client->ps.saber[0].name, &ent->client->ps.saber[0], qfalse );
		if ( ent->client->ps.saber[0].stylesLearned )
		{
			ent->client->ps.saberStylesKnown |= ent->client->ps.saber[0].stylesLearned;
		}
		if ( ent->client->ps.saber[0].singleBladeStyle )
		{
			ent->client->ps.saberStylesKnown |= ent->client->ps.saber[0].singleBladeStyle;
		}
	}
	if ( ent->client->ps.saber[1].name != NULL )
	{
		WP_SaberParseParms( ent->client->ps.saber[1].name, &ent->client->ps.saber[1], qfalse );
		if ( ent->client->ps.saber[1].stylesLearned )
		{
			ent->client->ps.saberStylesKnown |= ent->client->ps.saber[1].stylesLearned;
		}
		if ( ent->client->ps.saber[1].singleBladeStyle )
		{
			ent->client->ps.saberStylesKnown |= ent->client->ps.saber[1].singleBladeStyle;
		}
	}
}

qboolean G_CheckPlayerDarkSide( void )
{
	if ( player && player->client && player->client->sess.mission_objectives[LIGHTSIDE_OBJ].status == 2 )
	{
		player->client->playerTeam = TEAM_FREE;
		player->client->enemyTeam = TEAM_FREE;
		if ( g_saberDarkSideSaberColor->integer )
		{
			for ( int n = 0; n < MAX_BLADES; n++ )
			{
				player->client->ps.saber[0].blade[n].color = player->client->ps.saber[1].blade[n].color = SABER_RED;
			}
		}
		G_SoundIndex( "sound/chars/jedi2/28je2008.wav" );
		G_SoundIndex( "sound/chars/jedi2/28je2009.wav" );
		G_SoundIndex( "sound/chars/jedi2/28je2012.wav" );
		return qtrue;
	}
	return qfalse;
}

void G_ClientSpawnFullSaveRestore( gentity_t *ent )
{
	if ( ent->NPC_type && Q_stricmp( ent->NPC_type, "player" ) )
	{
		char bleh[MAX_SPAWN_VARS_CHARS];
		Q_strncpyz( bleh, ent->NPC_type, sizeof( bleh ) );
		G_ChangePlayerModel( ent, bleh );
	}
	else
	{
		G_LoadAnimFileSet( ent, ent->NPC_type );
		G_SetSkin( ent );
	}
	G_ReloadSaberData( ent );
}

void G_ClientSpawnIdentityAndLoadout( gentity_t *ent, gentity_t *spawnPoint, SavedGameJustLoaded_e eSavedGameJustLoaded )
{
	gclient_t *client = ent->client;

	ent->m_iIcarusID = IIcarusInterface::ICARUS_INVALID;
	if ( !ent->NPC_type )
	{
		ent->NPC_type = (char *)"player";
	}
	ent->classname = "player";
	ent->targetname = ent->script_targetname = "player";
	if ( ent->client->NPC_class == CLASS_NONE )
	{
		ent->client->NPC_class = CLASS_PLAYER;
	}

	client->ps.stats[STAT_WEAPONS] = ( 1 << WP_NONE );

	if ( spawnPoint->spawnflags & 32 ) // STUN_BATON
	{
		client->ps.stats[STAT_WEAPONS] |= ( 1 << WP_STUN_BATON );
		client->ps.weapon = WP_STUN_BATON;
	}
	else
	{
		client->ps.stats[STAT_WEAPONS] |= ( 1 << WP_SABER );
		client->ps.weapon = WP_SABER;
	}
	client->ps.weaponstate = WEAPON_READY;

	for ( int i = FIRST_WEAPON; i < MAX_PLAYER_WEAPONS; i++ )
	{
		if ( (client->ps.stats[STAT_WEAPONS] & ( 1 << i )) )
		{
			client->ps.ammo[weaponData[i].ammoIndex] = ammoData[weaponData[i].ammoIndex].max;
		}
	}

	if ( eSavedGameJustLoaded == eNO )
	{
		client->ps.dualSabers = qfalse;
		WP_SaberParseParms( g_saber->string, &client->ps.saber[0] );
		client->ps.saberStylesKnown |= ( 1 << gi.Cvar_VariableIntegerValue( "g_fighting_style" ) );
		WP_InitForcePowers( ent );
	}
}

void G_ClientSpawnRestoreAndModel( gentity_t *ent, gentity_t *spawnPoint, SavedGameJustLoaded_e eSavedGameJustLoaded, qboolean qbLoadTransition )
{
	(void)qbLoadTransition;
	gclient_t *client = ent->client;

	Player_RestoreFromPrevLevel( ent, eSavedGameJustLoaded );

	if ( eSavedGameJustLoaded == eNO )
	{
		if ( !(spawnPoint->spawnflags & 1) ) // not KEEP_PREV
		{
			ent->health = client->ps.stats[STAT_ARMOR] = client->ps.stats[STAT_HEALTH] = client->ps.stats[STAT_MAX_HEALTH];
			ent->client->ps.forcePower = ent->client->ps.forcePowerMax;
		}
		G_InitPlayerFromCvars( ent );
	}
	else
	{
		if ( ent->NPC_type && Q_stricmp( ent->NPC_type, "player" ) )
		{
			char bleh[MAX_SPAWN_VARS_CHARS];
			Q_strncpyz( bleh, ent->NPC_type, sizeof( bleh ) );
			G_ChangePlayerModel( ent, bleh );
		}
		else
		{
			G_LoadAnimFileSet( ent, ent->NPC_type );
			G_SetSkin( ent );
		}
		G_ReloadSaberData( ent );
	}

	ent->client->ps.SaberDeactivate();
}

void G_ClientSpawnIcarus( gentity_t *ent )
{
	Df3Game()->FreeEntity( ent );
	Df3Game()->InitEntity( ent );
	IIcarusInterface::GetIcarus()->DeleteIcarusID( ent->m_iIcarusID );
	ent->m_iIcarusID = IIcarusInterface::GetIcarus()->GetIcarusID( ent->s.number );
}

void G_ClientSpawnAttachSaber( gentity_t *ent )
{
	if ( (ent->weaponModel[0] <= 0 || (ent->weaponModel[1] <= 0 && ent->client->ps.dualSabers))
		&& ent->client->ps.weapon == WP_SABER )
	{
		WP_SaberAddG2SaberModels( ent );
	}
}

void G_ClientSpawnFinalize( gentity_t *ent )
{
	if ( ent->s.number == 0 )
	{
		G_CheckPlayerDarkSide();
	}
	if ( (ent->client->ps.stats[STAT_WEAPONS] & ( 1 << WP_SABER ))
		&& !ent->client->ps.saberStylesKnown )
	{
		ent->client->ps.saberStylesKnown |= ( 1 << SS_MEDIUM );
	}
}

void G_ClientDisconnectIcarus( gentity_t *ent )
{
	IIcarusInterface::GetIcarus()->DeleteIcarusID( ent->m_iIcarusID );
}
