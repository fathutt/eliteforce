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

// Jedi Academy per-game lifecycle, cvar, navigation (NAV-01), and live
// appearance hooks for src/game/common/game/g_main.cpp (ARC-03b).

#include "game/g_local.h"
#include "game/g_functions.h"
#include "game/Q3_Interface.h"
#include "game/g_nav.h"
#include "game/g_navigator.h"
#include "game/b_local.h"

extern qboolean g_bCollidableRoffs;
extern int giMapChecksum;

extern void WP_SaberLoadParms( void );
extern void CP_FindCombatPointWaypoints( void );
extern void G_SetSkin( gentity_t *ent );

extern void Rail_Initialize( void );
extern void Rail_Update( void );
extern void Rail_Reset( void );
extern void Troop_Initialize( void );
extern void Troop_Update( void );
extern void Troop_Reset( void );
extern void Pilot_Reset( void );
extern void Pilot_Update( void );

extern void AI_ResetAnimalState( void );
extern void AI_ResetBobaState( void );
extern void NPC_ResetStatsState( void );
extern int LastMatrixJumpTime;

int g_lastAnimWarningNum = 0;

cvar_t *g_sex;
cvar_t *g_dismemberStoryTypes;
cvar_t *g_char_model;
cvar_t *g_char_skin_head;
cvar_t *g_char_skin_torso;
cvar_t *g_char_skin_legs;
cvar_t *g_char_color_red;
cvar_t *g_char_color_green;
cvar_t *g_char_color_blue;
cvar_t *g_saber;
cvar_t *g_saber2;
cvar_t *g_saber_color;
cvar_t *g_saber2_color;
cvar_t *g_saberDarkSideSaberColor;

static int g_char_seen = 0;

void G_ConnectNavs( const char *mapname, int checkSum )
{
	NAV::LoadFromEntitiesAndSaveToFile( mapname, checkSum );
	CP_FindCombatPointWaypoints();
}

void G_InitGameCvars( void )
{
	g_sex = gi.cvar( "sex", "f", CVAR_USERINFO | CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"f gives the female player voice and the female sound paths" );
	g_dismemberStoryTypes = gi.cvar( "g_dismemberStoryTypes", "rosh chewie alora galak", CVAR_ARCHIVE,
		"which kinds of dismemberment the story's named cast may suffer, as a bit mask" );

	g_char_model = gi.cvar( "g_char_model", "jedi_tf", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"which folder under models/players the player character is built from" );
	g_char_skin_head = gi.cvar( "g_char_skin_head", "head_a1", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"the head part of the player model's three-part skin" );
	g_char_skin_torso = gi.cvar( "g_char_skin_torso", "torso_a1", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"the torso part of the player model's three-part skin" );
	g_char_skin_legs = gi.cvar( "g_char_skin_legs", "lower_a1", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"the legs part of the player model's three-part skin" );
	g_char_color_red = gi.cvar( "g_char_color_red", "255", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"red part of the player model's tint, 0 to 255" );
	g_char_color_green = gi.cvar( "g_char_color_green", "255", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"green part of the player model's tint, 0 to 255" );
	g_char_color_blue = gi.cvar( "g_char_color_blue", "255", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"blue part of the player model's tint, 0 to 255; all three zero means no tint" );
	g_saber = gi.cvar( "g_saber", "single_1", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"the .sab name of the player's first saber" );
	g_saber2 = gi.cvar( "g_saber2", "", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"the .sab name of a second saber; non-empty gives two, unless the first is two-handed" );
	g_saber_color = gi.cvar( "g_saber_color", "yellow", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"blade colour of the first saber" );
	g_saber2_color = gi.cvar( "g_saber2_color", "yellow", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"blade colour of the second saber" );
	g_saberDarkSideSaberColor = gi.cvar( "g_saberDarkSideSaberColor", "0", CVAR_ARCHIVE,
		"1 turns every blade red once the light side objective has been failed" );

	gi.cvar( "tier_storyinfo", "0", CVAR_ROM | CVAR_SAVEGAME | CVAR_NORESTART, NULL );
	gi.cvar( "tiers_complete", "", CVAR_ROM | CVAR_SAVEGAME | CVAR_NORESTART,
		"which tiers of the mission select the player has finished; the gamecode writes it" );
	gi.cvar( "ui_prisonerobj_currtotal", "0", CVAR_ROM | CVAR_SAVEGAME | CVAR_NORESTART,
		"prisoners rescued so far, printed into the t2_rancor objective text" );
	gi.cvar( "ui_prisonerobj_maxtotal", "0", CVAR_ROM | CVAR_SAVEGAME | CVAR_NORESTART,
		"how many prisoners there are, printed into the t2_rancor objective text" );
}

void G_ResetGameLevelState( void )
{
	g_lastAnimWarningNum = 0;
	g_char_seen = 0;
	LastMatrixJumpTime = 0;
	navCalculatePaths = false;

	AI_ResetAnimalState();
	AI_ResetBobaState();
	NPC_ResetStatsState();
}

void G_InitGameEarly( void )
{
	//rww - default this to 0, we will auto-set it to 1 if we run into a terrain ent
	gi.cvar_set( "RMG", "0" );
	g_bCollidableRoffs = qfalse;
}

void G_InitGamePreNPC( void )
{
	WP_SaberLoadParms();
}

void G_InitGamePostNPC( void )
{
	Rail_Reset();
	Troop_Reset();
	Pilot_Reset();
}

void G_InitGameLoadNav( const char *mapname, int checkSum )
{
	NAV::LoadFromFile( mapname, checkSum );
}

void G_InitGamePostSpawn( void )
{
	Rail_Initialize();
	Troop_Initialize();
}

void G_ShutdownGameSpecific( void )
{
	// Destroy the Game Interface.
	IGameInterface::Destroy();

	// Shut ICARUS down.
	IIcarusInterface::DestroyIcarus();

	// Destroy the Game Interface again. Only way to really free everything.
	IGameInterface::Destroy();
}

void G_SetGameExports( game_export_t *ge )
{
	ge->ConnectNavs = G_ConnectNavs;
}

void G_RunFrameGamePre( void )
{
	{
		const int now = g_char_model->modificationCount
			+ g_char_skin_head->modificationCount
			+ g_char_skin_torso->modificationCount
			+ g_char_skin_legs->modificationCount
			+ g_char_color_red->modificationCount
			+ g_char_color_green->modificationCount
			+ g_char_color_blue->modificationCount;

		if ( now != g_char_seen )
		{
			if ( g_entities[0].inuse && g_entities[0].client
				&& g_entities[0].ghoul2.size() )
			{
				g_char_seen = now;
				G_SetSkin( &g_entities[0] );
				Com_Printf( "character: the player changed into %s %s %s\n",
					g_char_skin_head->string, g_char_skin_torso->string,
					g_char_skin_legs->string );
			}
		}
	}

	NAV::DecayDangerSenses();
	Rail_Update();
	Troop_Update();
	Pilot_Update();
}

void G_RunFrameGameAfterGroups( void )
{
}

void G_RunFrameGamePlayerNav( gentity_t *ent )
{
	NAV::GetNearestNode( ent );
}

void G_RunFrameGameShowNavDebug( gentity_t *ent )
{
	NAV::ShowDebugInfo( ent->currentOrigin, ent->waypoint );
}
