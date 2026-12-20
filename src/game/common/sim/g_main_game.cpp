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

// Unified per-game lifecycle, cvar, navigation, and live appearance hooks
// for src/game/common/sim/g_main.cpp (ARC-83).

#include "sim/g_local.h"
#include "sim/g_functions.h"
#include "sim/df3_script_iface.h"
#include "script/game_script.h"
#include "sim/g_nav.h"
#include "sim/b_local.h"
#include "sim/wp_saber.h"
#include "sim/g_rpg.h"
#include "sim/g_sparring.h"
#include "sim/game_defs.h"
#include "core/game_desc.h"

extern qboolean g_bCollidableRoffs;
extern int giMapChecksum;

extern void WP_SaberLoadParms( void );
extern void WP_SetSaber( gentity_t *ent, int saberNum, const char *saberName );
extern void CP_FindCombatPointWaypoints( void );
extern void G_SetSkin( gentity_t *ent );
extern saber_colors_t TranslateSaberColor( const char *name );

cvar_t *g_forceManual;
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
static int g_saber_seen = 0;
static int g_saber_color_seen = 0;

void G_InitGameCvars( void )
{
	g_saber = gi.cvar( "g_saber", G_IsOutcastGame() ? "kyle" : "single_1",
		CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"the saber catalog name of the player's first saber" );
	g_saberDarkSideSaberColor = gi.cvar( "g_saberDarkSideSaberColor", "0", CVAR_ARCHIVE,
		"1 turns every blade red once the light side objective has been failed" );
	g_campaignCleared = gi.cvar( "g_campaignCleared", "0", CVAR_ARCHIVE,
		"1 once the campaign has been completed; unlocks New Game+ modifiers (FRC-11)" );

	if ( G_IsOutcastGame() )
	{
		g_forceManual = gi.cvar( "g_forceManual", "0", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
			"the campaign's force loadout is a floor rather than an assignment, so levels a person raised themselves are kept" );
		g_dismemberStoryTypes = gi.cvar( "g_dismemberStoryTypes", "rosh galak", CVAR_ARCHIVE,
			"which kinds of dismemberment the story's named cast may suffer, as a bit mask" );
		g_saber_color = gi.cvar( "g_saber_color", "blue",
			CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
			"the colour of the player's lightsaber blade: red, orange, yellow, "
			"green, blue, purple or random" );
	}
	else
	{
		g_forceManual = nullptr;
		g_dismemberStoryTypes = gi.cvar( "g_dismemberStoryTypes", "rosh chewie alora galak", CVAR_ARCHIVE,
			"which kinds of dismemberment the story's named cast may suffer, as a bit mask" );

		g_char_model = gi.cvar( "g_char_model", "jedi_hf", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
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
		g_saber2 = gi.cvar( "g_saber2", "", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
			"the .sab name of a second saber; non-empty gives two, unless the first is two-handed" );
		g_saber_color = gi.cvar( "g_saber_color", "yellow", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
			"blade colour of the first saber" );
		g_saber2_color = gi.cvar( "g_saber2_color", "yellow", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
			"blade colour of the second saber" );

		gi.cvar( "tier_storyinfo", "0", CVAR_ROM | CVAR_SAVEGAME | CVAR_NORESTART, nullptr );
		gi.cvar( "tiers_complete", "", CVAR_ROM | CVAR_SAVEGAME | CVAR_NORESTART,
			"which tiers of the mission select the player has finished; the gamecode writes it" );
	}
}

void G_ResetGameLevelState( void )
{
	g_char_seen = 0;
	g_saber_seen = 0;
	g_saber_color_seen = 0;
	G_RpgResetLevelTimers();
	G_Sparring_Reset();
	navCalculatePaths = false;
	Df3Game()->InitVariables();
}

void G_InitGameEarly( void )
{
	if ( !G_IsOutcastGame() )
	{
		gi.cvar_set( "RMG", "0" );
		g_bCollidableRoffs = qfalse;
	}
}

void G_InitGamePreNPC( void )
{
	// FRC-11: load saber catalog in both JO and JA so Workbench hilt switching works in JO too.
	WP_SaberLoadParms();
}

void G_InitGamePostNPC( void )
{
}

void G_InitGameLoadNav( const char *mapname, int checkSum )
{
	(void)checkSum;
	NAV_LoadMap( mapname );
}

void G_InitGamePostSpawn( void )
{
	CP_FindCombatPointWaypoints();
}

void G_ShutdownGameSpecific( void )
{
	CDf3GameInterface::Destroy();
	df3::script::ShutdownVm();
	NAV_Shutdown();
}

void G_SetGameExports( game_export_t *ge )
{
	ge->ConnectNavs = nullptr;
}

void G_RunFrameGamePre( void )
{
	if ( g_saber_color && g_saber_color->modificationCount != g_saber_color_seen )
	{
		g_saber_color_seen = g_saber_color->modificationCount;

		if ( g_entities[0].inuse && g_entities[0].client )
		{
			g_entities[0].client->ps.saber[0].blade[0].color =
				TranslateSaberColor( g_saber_color->string );

			Com_Printf( "saber: the blade turned %s (%i)\n",
				g_saber_color->string,
				(int)g_entities[0].client->ps.saber[0].blade[0].color );
		}
	}

	if ( g_saber && g_saber->modificationCount != g_saber_seen )
	{
		g_saber_seen = g_saber->modificationCount;

		if ( g_entities[0].inuse && g_entities[0].client )
		{
			if ( g_saber->string && g_saber->string[0]
				&& ( g_entities[0].client->ps.stats[STAT_WEAPONS] & ( 1 << WP_SABER ) ) )
			{
				WP_SetSaber( &g_entities[0], 0, g_saber->string );
				if ( g_saber_color && g_saber_color->string[0] )
				{
					g_entities[0].client->ps.saber[0].blade[0].color =
						TranslateSaberColor( g_saber_color->string );
				}
			}
			Com_Printf( "saber: hilt set to %s\n", g_saber->string );
		}
	}

	if ( !G_IsOutcastGame() )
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

	NAV_DecayDangerSenses();
}

void G_RunFrameGameAfterGroups( void )
{
}

void G_RunFrameGamePlayerNav( gentity_t *ent )
{
	Game_NavNearestWaypoint( ent );
}

void G_RunFrameGameShowNavDebug( gentity_t *ent )
{
	NAV_ShowDebugInfo( ent->currentOrigin );
}
