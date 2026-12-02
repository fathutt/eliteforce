/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Per-game cgame data tables and small helpers for Jedi Academy (ARC-03).
// Outcast carries a file of the same name beside it, so the shared sources
// under src/game/common/cgame/ stay free of #ifdefs.

#pragma once

#include "core/q_shared.h"

#define DF3_FIRST_MAP				"yavin1"
#define DF3_CREDITS_END_CMD			"disconnect\n"
#define DF3_BOWCASTER_BOUNCE_FX		"bowcaster/bounce_wall"
#define DF3_SABER_SPARK_FX			"sparks/spark_nosnd"
#define DF3_SELECT_SOUND2			"sound/interface/sub_select.wav"

// Per-game cvar table entries (Academy starts in third person).
#define DF3_GAME_CVAR_TABLE_ENTRIES \
	{ &cg_thirdPerson, "cg_thirdPerson", "1", CVAR_SAVEGAME },

#define DF3_WEAPON_DESC_INIT \
	"SABER_DESC", \
	"NEW_BLASTER_PISTOL_DESC", \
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
	"CONCUSSION_DESC"

static const stripFallback_t DF3_STRIP_FALLBACKS[] =
{
	{ NULL, NULL }
};

static const stripExtra_t DF3_STRIP_EXTRAS[] =
{
	{ "YAVIN1B",			1,	"YAVIN1" },
	{ NULL, 0, NULL }
};

static inline const char *CG_LevelshotMapName( const char *mapname )
{
	return mapname;
}

static inline qboolean CG_ShouldNudgeOpaqueWater( void )
{
	return qfalse;
}

static inline qboolean CG_PlayFirstPersonAnimEvents( void )
{
	return qtrue;
}

static inline void CG_ClearGameAnimCache( void )
{
}

static inline saberTrail_t *CG_GetBladeTrail( gclient_t *client, int saberNum, int bladeNum )
{
	return &client->ps.saber[saberNum].blade[bladeNum].trail;
}

// Academy's bolted effects are authored with matrix column 0 in axis[1] and
// column 1 in axis[0]. Outcast's copy swaps them back to match its .efx files.
static inline void CG_BoltAxisFromMatrix( const mdxaBone_t &boltMatrix, vec3_t axis[3] )
{
	axis[1][0] = boltMatrix.matrix[0][0];
	axis[1][1] = boltMatrix.matrix[1][0];
	axis[1][2] = boltMatrix.matrix[2][0];

	axis[0][0] = boltMatrix.matrix[0][1];
	axis[0][1] = boltMatrix.matrix[1][1];
	axis[0][2] = boltMatrix.matrix[2][1];

	axis[2][0] = boltMatrix.matrix[0][2];
	axis[2][1] = boltMatrix.matrix[1][2];
	axis[2][2] = boltMatrix.matrix[2][2];
}
