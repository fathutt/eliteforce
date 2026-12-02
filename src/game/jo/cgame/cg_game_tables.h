/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Per-game cgame data tables and small helpers for Jedi Outcast (ARC-03).
// Academy carries a file of the same name beside it, so the shared sources
// under src/game/common/cgame/ stay free of #ifdefs.

#pragma once

#include "core/q_shared.h"

#define DF3_FIRST_MAP				"kejim_post"
#define DF3_CREDITS_END_CMD			"set nextmap disconnect ; cinematic outcast\n"
#define DF3_BOWCASTER_BOUNCE_FX		"bowcaster/bounce"
#define DF3_SABER_SPARK_FX			"spark"
#define DF3_SELECT_SOUND2			"sound/interface/button1.wav"

// Per-game cvar table entries (Outcast starts in first person on Kejim).
#define DF3_GAME_CVAR_TABLE_ENTRIES \
	{ &cg_thirdPerson, "cg_thirdPerson", "0", CVAR_SAVEGAME },

#define DF3_WEAPON_DESC_INIT \
	"SABER_DESC", \
	"BLASTER_PISTOL_DESC", \
	"BLASTER_RIFLE_DESC", \
	"DISRUPTOR_RIFLE_DESC", \
	"BOWCASTER_DESC", \
	"HEAVYREPEATER_DESC", \
	"DEMP2_DESC", \
	"FLECHETTE_DESC", \
	"MERR_SONN_DESC", \
	"THERMAL_DETONATOR_DESC", \
	"TRIP_MINE_DESC", \
	"DET_PACK_DESC", \
	"STUN_BATON_DESC"

static const stripFallback_t DF3_STRIP_FALLBACKS[] =
{
	{ "YAVIN_FINAL",		"YAVIN_CANYON" },
	{ "YAVIN_SWAMP",		"YAVIN_CANYON" },
	{ "YAVIN_TRIAL",		"YAVIN_TEMPLE" },
	{ "VALLEY",				"ARTUS_TOPSIDE" },
	{ NULL, NULL }
};

static const stripExtra_t DF3_STRIP_EXTRAS[] =
{
	{ "KEJIM_BASE",			1,	"ARTUS_MINE" },
	{ "KEJIM_POST",			1,	"ARTUS_MINE" },
	{ "DOOM_DETENTION",		1,	"DOOM_COMM" },
	{ "DOOM_SHIELDS",		1,	"DOOM_COMM" },
	{ "DOOM_COMM",			1,	"CAIRN_BAY" },
	{ "NS_STARPAD",			1,	"ARTUS_TOPSIDE" },		// for dream sequence...
	{ "NS_STARPAD",			2,	"BESPIN_UNDERCITY" },	// ...and the rest of it
	{ "BESPIN_PLATFORM",	1,	"BESPIN_UNDERCITY" },
	{ NULL, 0, NULL }
};

static inline const char *CG_LevelshotMapName( const char *mapname )
{
	if ( !strcmp( mapname, "bespin_undercity" ) ) // this map has no levelshot
	{
		return "kejim_post";
	}
	return mapname;
}

static inline qboolean CG_ShouldNudgeOpaqueWater( void )
{
	return qtrue;
}

// Until jo/game/bg_pmove.cpp is unified (ARC-03f), Outcast plays 1st-person
// footsteps via EV_FOOTSTEP and suppresses keyframed animsounds in 1st person.
static inline qboolean CG_PlayFirstPersonAnimEvents( void )
{
	return qfalse;
}

extern void CG_ClearAnimSndCache( void );
static inline void CG_ClearGameAnimCache( void )
{
	CG_ClearAnimSndCache();
}

// Until jo/game/{bg_pmove,bg_panimate,wp_saber}.cpp are unified (ARC-03d/f),
// Outcast writes blade 0 trail state into client->saberTrail.
static inline saberTrail_t *CG_GetBladeTrail( gclient_t *client, int saberNum, int bladeNum )
{
	if ( saberNum == 0 && bladeNum == 0 )
	{
		return &client->saberTrail;
	}
	return &client->ps.saber[saberNum].blade[bladeNum].trail;
}

// Outcast's bolted effects are authored with matrix column 0 in axis[0] and
// column 1 in axis[1] (90 degrees rotated relative to Academy's .efx files).
static inline void CG_BoltAxisFromMatrix( const mdxaBone_t &boltMatrix, vec3_t axis[3] )
{
	axis[0][0] = boltMatrix.matrix[0][0];
	axis[0][1] = boltMatrix.matrix[1][0];
	axis[0][2] = boltMatrix.matrix[2][0];

	axis[1][0] = boltMatrix.matrix[0][1];
	axis[1][1] = boltMatrix.matrix[1][1];
	axis[1][2] = boltMatrix.matrix[2][1];

	axis[2][0] = boltMatrix.matrix[0][2];
	axis[2][1] = boltMatrix.matrix[1][2];
	axis[2][2] = boltMatrix.matrix[2][2];
}
