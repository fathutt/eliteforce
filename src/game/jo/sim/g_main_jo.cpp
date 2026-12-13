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

// Jedi Outcast per-game lifecycle, cvar, navigation (NAV-01), ICARUS, and live
// blade-color hooks for src/game/common/game/g_main.cpp (ARC-03b).

#include "g_headers.h"
#include "sim/g_local.h"
#include "sim/g_functions.h"
#include "sim/Q3_Interface.h"
#include "script/game_script.h"
#include "sim/g_nav.h"
#include "sim/b_local.h"
#include "sim/wp_saber.h"

extern int giMapChecksum;
extern SavedGameJustLoaded_e g_eSavedGameJustLoaded;

extern void CP_FindCombatPointWaypoints( void );
extern void NPC_ResetStatsState( void );
extern saber_colors_t TranslateSaberColor( const char *name );

cvar_t *g_sex;
cvar_t *g_forceManual;
cvar_t *g_dismemberStoryTypes;
cvar_t *g_saber_color;

static int g_saber_color_seen = 0;

void G_InitGameCvars( void )
{
	g_sex = gi.cvar( "sex", "male", CVAR_USERINFO | CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"f gives the female player voice and the female sound paths" );
	g_forceManual = gi.cvar( "g_forceManual", "0", CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"the campaign's force loadout is a floor rather than an assignment, so levels a person raised themselves are kept" );
	g_dismemberStoryTypes = gi.cvar( "g_dismemberStoryTypes", "rosh galak", CVAR_ARCHIVE,
		"which kinds of dismemberment the story's named cast may suffer, as a bit mask" );
	g_saber_color = gi.cvar( "g_saber_color", "blue",
		CVAR_ARCHIVE | CVAR_SAVEGAME | CVAR_NORESTART,
		"the colour of the player's lightsaber blade: red, orange, yellow, "
		"green, blue, purple or random" );
}

void G_ResetGameLevelState( void )
{
	g_saber_color_seen = 0;
	Df3Game()->InitVariables();
}

void G_InitGameEarly( void )
{
}

void G_InitGamePreNPC( void )
{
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
	ge->ConnectNavs = NULL;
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
