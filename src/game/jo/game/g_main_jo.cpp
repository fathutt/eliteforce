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
#include "game/g_local.h"
#include "game/g_functions.h"
#include "game/g_icarus.h"
#include "game/g_nav.h"
#include "game/g_navigator.h"
#include "game/b_local.h"
#include "game/wp_saber.h"

extern CNavigator navigator;
extern int giMapChecksum;
extern SavedGameJustLoaded_e g_eSavedGameJustLoaded;
extern qboolean fatalErrors;

extern void CP_FindCombatPointWaypoints( void );
extern void Q3_InitVariables( void );
extern void NPC_ResetStatsState( void );
extern saber_colors_t TranslateSaberColor( const char *name );

cvar_t *g_sex;
cvar_t *g_forceManual;
cvar_t *g_dismemberStoryTypes;
cvar_t *g_saber_color;
cvar_t *d_altRoutes;
cvar_t *d_patched;

static int navCalcPathTime = 0;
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
	d_altRoutes = gi.cvar( "d_altRoutes", "1", CVAR_CHEAT,
		"let navigation take alternative routes when the direct one is blocked" );
	d_patched = gi.cvar( "d_patched", "1", CVAR_CHEAT,
		"use the patched navigation data where a map has it" );
}

void G_ResetGameLevelState( void )
{
	navCalcPathTime = 0;
	g_saber_color_seen = 0;
	Q3_InitVariables();
	NPC_ResetStatsState();
}

void G_InitGameEarly( void )
{
}

void G_InitGamePreNPC( void )
{
}

void G_InitGamePostNPC( void )
{
	gi.Printf( "------ ICARUS Initialization ------\n" );
	gi.Printf( "ICARUS version : %1.2f\n", ICARUS_VERSION );
	ICARUS_Init();
	gi.Printf( "-----------------------------------\n" );
}

void G_InitGameLoadNav( const char *mapname, int checkSum )
{
	navCalculatePaths = ( navigator.Load( mapname, checkSum ) == qfalse );
}

void G_InitGamePostSpawn( void )
{
	if ( navCalculatePaths )
	{
		navCalcPathTime = level.time + START_TIME_NAV_CALC;
	}
	else
	{
		navigator.pathsCalculated = qtrue;
		CP_FindCombatPointWaypoints();
		navCalcPathTime = 0;

		if ( g_eSavedGameJustLoaded == eNO )
		{
			navigator.ClearAllFailedEdges();
		}
	}
}

void G_ShutdownGameSpecific( void )
{
	gi.Printf( "... ICARUS_Shutdown\n" );
	ICARUS_Shutdown();

	gi.Printf( "... Navigation Data Cleared\n" );
	NAV_Shutdown();
}

void G_SetGameExports( game_export_t *ge )
{
	ge->ConnectNavs = NULL;
}

static void NAV_CheckCalcPaths( void )
{
	if ( navCalcPathTime && navCalcPathTime < level.time )
	{
		navigator.ClearAllFailedEdges();
		NAV_CalculatePaths( level.mapname, giMapChecksum );
		navigator.CalculatePaths();

#ifndef FINAL_BUILD
		if ( fatalErrors )
		{
			gi.Printf( S_COLOR_RED"Not saving .nav file due to fatal nav errors\n" );
		}
		else
#endif
		if ( navigator.Save( level.mapname, giMapChecksum ) == qfalse )
		{
			gi.Printf( "Unable to save navigations data for map \"%s\" (checksum:%d)\n", level.mapname, giMapChecksum );
		}
		navCalcPathTime = 0;
	}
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

	NAV_CheckCalcPaths();
}

void G_RunFrameGameAfterGroups( void )
{
	if ( d_altRoutes->integer )
	{
		navigator.CheckAllFailedEdges();
	}
	navigator.ClearCheckedNodes();

	for ( int i = 0; i < globals.num_entities; i++ )
	{
		if ( !PInUse( i ) )
		{
			continue;
		}
		gentity_t *ent = &g_entities[i];
		if ( ent->waypoint != WAYPOINT_NONE
			&& ent->noWaypointTime < level.time )
		{
			ent->lastWaypoint = ent->waypoint;
			ent->waypoint = WAYPOINT_NONE;
		}
		if ( d_altRoutes->integer )
		{
			navigator.CheckFailedNodes( ent );
		}
	}
}

void G_RunFrameGamePlayerNav( gentity_t *ent )
{
	(void)ent;
	NAV_FindPlayerWaypoint();
}

void G_RunFrameGameShowNavDebug( gentity_t *ent )
{
	(void)ent;
	NAV_ShowDebugInfo();
}
