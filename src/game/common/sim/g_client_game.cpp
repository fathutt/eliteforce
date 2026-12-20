/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.
===========================================================================
*/

// Unified player identity, appearance, saber loadout, and spawn hooks
// for src/game/common/sim/g_client.cpp (ARC-83).

#include "cgame/cg_local.h"
#include "sim/df3_script_iface.h"
#include "script/game_script.h"
#include "sim/g_local.h"
#include "sim/g_functions.h"
#include "sim/anims.h"
#include "sim/wp_saber.h"
#include "sim/objectives.h"
#include "sim/b_local.h"
#include "core/game_desc.h"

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

extern void G_SetG2PlayerModel( gentity_t * const ent, const char *modelName, const char *customSkin, const char *surfOff, const char *surfOn );
extern void G_CreateG2AttachedWeaponModel( gentity_t *ent, const char *weaponModel, int boltNum, int weaponNum );
extern void G_LoadAnimFileSet( gentity_t *ent, const char *modelName );
extern void Boba_Precache( void );
extern saber_colors_t TranslateSaberColor( const char *name );
extern void WP_RemoveSaber( gentity_t *ent, int saberNum );
extern void WP_InitForcePowers( gentity_t *ent );
extern void G_RestorePlayerFromPrevLevel( gentity_t *ent );

void G_ClientPrecachePlayerDeathmatch( gentity_t *ent )
{
	if ( G_IsOutcastGame() )
	{
		(void)ent;
		RegisterItem( FindItemForWeapon( WP_SABER ) );
		G_SkinIndex( "models/players/kyle/model_fpls2.skin" );
		return;
	}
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
	if ( G_IsOutcastGame() )
	{
		// Outcast keeps previous health/armor/weapons across all campaign maps.
		ent->spawnflags |= 1; // KEEP_PREV
	}
}

void G_ClientSetupHowlerBolts( gentity_t *ent )
{
	if ( G_IsOutcastGame() )
	{
		ent->headBolt = gi.G2API_AddBolt( &ent->ghoul2[ent->playerModel], "cranium" );
	}
	else
	{
		ent->genericBolt1 = gi.G2API_AddBolt( &ent->ghoul2[ent->playerModel], "Tongue01" );
		ent->genericBolt2 = gi.G2API_AddBolt( &ent->ghoul2[ent->playerModel], "Tongue08" );
	}
}

void G_ClientSetupHowlerBones( gentity_t *ent, const vec3_t angles )
{
	if ( !G_IsOutcastGame() )
	{
		return;
	}
	ent->thoracicBone = gi.G2API_GetBoneIndex( &ent->ghoul2[ent->playerModel], "thoracic", qtrue );
	if ( ent->thoracicBone >= 0 )
	{
		gi.G2API_SetBoneAnglesIndex( &ent->ghoul2[ent->playerModel], ent->thoracicBone, angles, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, nullptr, 0, 0 );
	}
	ent->craniumBone = gi.G2API_GetBoneIndex( &ent->ghoul2[ent->playerModel], "cranium", qtrue );
	if ( ent->craniumBone >= 0 )
	{
		gi.G2API_SetBoneAnglesIndex( &ent->ghoul2[ent->playerModel], ent->craniumBone, angles, BONE_ANGLES_POSTMULT, POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z, nullptr, 0, 0 );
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

void G_SetSkin( gentity_t *ent )
{
	if ( G_IsOutcastGame() )
	{
		G_SetSkinOutcast( ent, "kyle", nullptr );
		return;
	}
	char skinName[MAX_QPATH];
	const df3MapDesc_t *mapDesc = DF3_FindMapDesc( gi.GameDesc(), level.mapname );
	if ( mapDesc && mapDesc->overrideTorso[0] && mapDesc->overrideLegs[0] )
	{
		Com_sprintf( skinName, sizeof( skinName ), "models/players/%s/|%s|%s|%s",
			g_char_model->string, g_char_skin_head->string, mapDesc->overrideTorso, mapDesc->overrideLegs );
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
		gi.G2API_SetSkin( &ent->ghoul2[ent->playerModel], G_SkinIndex( skinName ), skin );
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
	if ( !g_saber )
	{
		return;
	}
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

	if ( !G_IsOutcastGame()
		&& player
		&& player->client
		&& player->client->sess.mission_objectives[LIGHTSIDE_OBJ].status == 2
		&& g_saberDarkSideSaberColor && g_saberDarkSideSaberColor->integer )
	{
		for ( int n = 0; n < MAX_BLADES; n++ )
		{
			ent->client->ps.saber[0].blade[n].color = SABER_RED;
		}
	}
	else if ( g_saber_color && g_saber_color->string )
	{
		saber_colors_t color = TranslateSaberColor( g_saber_color->string );
		for ( int n = 0; n < MAX_BLADES; n++ )
		{
			ent->client->ps.saber[0].blade[n].color = color;
		}
	}
	if ( g_saber2
		&& g_saber2->string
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
				if ( !G_IsOutcastGame()
					&& player
					&& player->client
					&& player->client->sess.mission_objectives[LIGHTSIDE_OBJ].status == 2
					&& g_saberDarkSideSaberColor && g_saberDarkSideSaberColor->integer )
				{
					for ( int n = 0; n < MAX_BLADES; n++ )
					{
						ent->client->ps.saber[1].blade[n].color = SABER_RED;
					}
				}
				else if ( g_saber2_color && g_saber2_color->string )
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
	if ( !g_char_model )
	{
		return;
	}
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
			G_SetG2PlayerModel( ent, name, nullptr, nullptr, nullptr );
		else
			G_SetG2PlayerModel( ent, name, p, nullptr, nullptr );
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
	if ( ent->client->ps.saber[0].name != nullptr )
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
	if ( ent->client->ps.saber[1].name != nullptr )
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
	if ( G_IsOutcastGame() )
	{
		return qfalse;
	}
	if ( player && player->client && player->client->sess.mission_objectives[LIGHTSIDE_OBJ].status == 2 )
	{
		player->client->playerTeam = TEAM_FREE;
		player->client->enemyTeam = TEAM_FREE;
		if ( g_saberDarkSideSaberColor && g_saberDarkSideSaberColor->integer )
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
	if ( G_IsOutcastGame() )
	{
		if ( ent->client->NPC_class == CLASS_ATST )
		{
			G_LoadAnimFileSet( ent, "atst" );
			G_SetSkinOutcast( ent, "atst", nullptr );
		}
		else
		{
			G_LoadAnimFileSet( ent, "kyle" );
			G_SetSkinOutcast( ent, "kyle", nullptr );
		}
		return;
	}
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
	gclient_t *entClient = ent->client;

	if ( G_IsOutcastGame() )
	{
		ent->classname = "player";
		entClient->squadname = ent->targetname = ent->script_targetname = ent->NPC_type = "kyle";
		if ( ent->client->NPC_class == CLASS_NONE )
		{
			ent->client->NPC_class = CLASS_KYLE;
		}

		entClient->ps.stats[STAT_WEAPONS] = ( 1 << WP_NONE );
		entClient->ps.stats[STAT_WEAPONS] |= ( 1 << WP_BLASTER_PISTOL );
		entClient->ps.inventory[INV_ELECTROBINOCULARS] = 1;
		entClient->ps.stats[STAT_ITEMS] |= ( 1 << INV_ELECTROBINOCULARS );

		if ( spawnPoint->spawnflags & 32 ) // STUN_BATON
		{
			entClient->ps.stats[STAT_WEAPONS] |= ( 1 << WP_STUN_BATON );
		}
		else
		{
			entClient->ps.stats[STAT_WEAPONS] |= ( 1 << WP_SABER );
		}

		for ( int i = 0; i < AMMO_THERMAL; i++ )
		{
			entClient->ps.ammo[i] = ammoData[i].max;
		}

		const char *hilt = ( g_saber && g_saber->string && g_saber->string[0] ) ? g_saber->string : "kyle";
		if ( !WP_SaberParseParms( hilt, &entClient->ps.saber[0] ) )
		{
			WP_SaberParseParms( "kyle", &entClient->ps.saber[0] );
		}
		entClient->ps.saber[0].blade[0].color = TranslateSaberColor( g_saber_color->string );
		Com_Printf( "saber: blade colour %i from \"%s\"\n",
			(int)entClient->ps.saber[0].blade[0].color, g_saber_color->string );
		entClient->ps.SaberDeactivate();
		entClient->ps.SetSaberLength( 0 );
		WP_InitForcePowers( ent );

		entClient->ps.weapon = WP_BLASTER_PISTOL;
		entClient->ps.weaponstate = WEAPON_READY;
		return;
	}

	ent->m_iIcarusID = df3::script::kInvalidVmId;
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

	entClient->ps.stats[STAT_WEAPONS] = ( 1 << WP_NONE );

	// ITM-02: unified binoculars/night-vision device available from start in both games.
	entClient->ps.inventory[INV_ELECTROBINOCULARS] = 1;
	entClient->ps.stats[STAT_ITEMS] |= ( 1 << INV_ELECTROBINOCULARS );

	if ( spawnPoint->spawnflags & 32 ) // STUN_BATON
	{
		entClient->ps.stats[STAT_WEAPONS] |= ( 1 << WP_STUN_BATON );
		entClient->ps.weapon = WP_STUN_BATON;
	}
	else
	{
		entClient->ps.stats[STAT_WEAPONS] |= ( 1 << WP_SABER );
		entClient->ps.weapon = WP_SABER;
	}
	entClient->ps.weaponstate = WEAPON_READY;

	for ( int i = FIRST_WEAPON; i < MAX_PLAYER_WEAPONS; i++ )
	{
		if ( (entClient->ps.stats[STAT_WEAPONS] & ( 1 << i )) )
		{
			entClient->ps.ammo[weaponData[i].ammoIndex] = ammoData[weaponData[i].ammoIndex].max;
		}
	}

	if ( eSavedGameJustLoaded == eNO )
	{
		entClient->ps.dualSabers = qfalse;
		WP_SaberParseParms( g_saber->string, &entClient->ps.saber[0] );
		entClient->ps.saberStylesKnown |= ( 1 << gi.Cvar_VariableIntegerValue( "g_fighting_style" ) );
		WP_InitForcePowers( ent );
	}
}

void G_ClientSpawnRestoreAndModel( gentity_t *ent, gentity_t *spawnPoint, SavedGameJustLoaded_e eSavedGameJustLoaded, qboolean qbLoadTransition )
{
	if ( G_IsOutcastGame() )
	{
		if ( eSavedGameJustLoaded == eAUTO ||
			(spawnPoint->spawnflags & 1) ||
			qbLoadTransition == qtrue )
		{
			G_RestorePlayerFromPrevLevel( ent );
		}

		if ( eSavedGameJustLoaded == eNO )
		{
			ent->weaponModel[0] = -1;
			G_SetG2PlayerModel( ent, "kyle", nullptr, nullptr, nullptr );
		}
		else
		{
			G_ClientSpawnFullSaveRestore( ent );
		}
		return;
	}

	gclient_t *entClient = ent->client;

	G_RestorePlayerFromPrevLevel( ent );

	if ( eSavedGameJustLoaded == eNO )
	{
		if ( !(spawnPoint->spawnflags & 1) ) // not KEEP_PREV
		{
			ent->health = entClient->ps.stats[STAT_ARMOR] = entClient->ps.stats[STAT_HEALTH] = entClient->ps.stats[STAT_MAX_HEALTH];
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
}

void G_ClientSpawnFinalize( gentity_t *ent )
{
	if ( G_IsOutcastGame() )
	{
		return;
	}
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
	if ( !G_IsOutcastGame() )
	{
		Df3Game()->FreeEntity( ent );
	}
}
