/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Runtime per-game cgame data tables and helpers for unified df3game (ARC-83).

#pragma once

#include "core/q_shared.h"
#include "sim/game_defs.h"

#define DF3_FIRST_MAP				( G_IsOutcastGame() ? "kejim" : "yavin1" )
#define DF3_CREDITS_END_CMD			( G_IsOutcastGame() ? "set nextmap disconnect ; cinematic outcast\n" : "disconnect\n" )
#define DF3_BOWCASTER_BOUNCE_FX		( G_IsOutcastGame() ? "bowcaster/bounce" : "bowcaster/bounce_wall" )
#define DF3_SABER_SPARK_FX			( G_IsOutcastGame() ? "spark" : "sparks/spark_nosnd" )
#define DF3_SELECT_SOUND2			( G_IsOutcastGame() ? "sound/interface/button1.wav" : "sound/interface/sub_select.wav" )

static const stripFallback_t DF3_STRIP_FALLBACKS_JA[] =
{
	{ nullptr, nullptr }
};

static const stripFallback_t DF3_STRIP_FALLBACKS_JO[] =
{
	// Merged 10-world JO maps (WLD-09)
	{ "KEJIM",				"KEJIM_POST" },
	{ "ARTUS",				"ARTUS_MINE" },
	{ "NAR_SHADDAA",		"NS_STREETS" },
	{ "BESPIN",				"BESPIN_UNDERCITY" },
	{ "CAIRN",				"CAIRN_BAY" },
	{ "DOOMGIVER",			"DOOM_COMM" },
	// Legacy split map aliases
	{ "YAVIN_FINAL",		"YAVIN_CANYON" },
	{ "YAVIN_SWAMP",		"YAVIN_CANYON" },
	{ "YAVIN_TRIAL",		"YAVIN_TEMPLE" },
	{ "VALLEY",				"ARTUS_TOPSIDE" },
	{ nullptr, nullptr }
};

static const stripExtra_t DF3_STRIP_EXTRAS_JA[] =
{
	{ "YAVIN1B",			1,	"YAVIN1" },
	{ nullptr, 0, nullptr }
};

static const stripExtra_t DF3_STRIP_EXTRAS_JO[] =
{
	// Merged 10-world JO maps (WLD-09): load every component .def package
	{ "KEJIM",				1,	"KEJIM_BASE" },
	{ "KEJIM",				2,	"ARTUS_MINE" },
	{ "ARTUS",				1,	"ARTUS_DETENTION" },
	{ "ARTUS",				2,	"ARTUS_TOPSIDE" },
	{ "NAR_SHADDAA",		1,	"NS_HIDEOUT" },
	{ "NAR_SHADDAA",		2,	"NS_STARPAD" },
	{ "NAR_SHADDAA",		3,	"ARTUS_TOPSIDE" },
	{ "NAR_SHADDAA",		4,	"BESPIN_UNDERCITY" },
	{ "BESPIN",				1,	"BESPIN_STREETS" },
	{ "BESPIN",				2,	"BESPIN_PLATFORM" },
	{ "CAIRN",				1,	"CAIRN_ASSEMBLY" },
	{ "CAIRN",				2,	"CAIRN_DOCK1" },
	{ "DOOMGIVER",			1,	"DOOM_DETENTION" },
	{ "DOOMGIVER",			2,	"DOOM_SHIELDS" },
	{ "DOOMGIVER",			3,	"CAIRN_BAY" },
	// Legacy split map extras
	{ "KEJIM_BASE",			1,	"ARTUS_MINE" },
	{ "KEJIM_POST",			1,	"ARTUS_MINE" },
	{ "DOOM_DETENTION",		1,	"DOOM_COMM" },
	{ "DOOM_SHIELDS",		1,	"DOOM_COMM" },
	{ "DOOM_COMM",			1,	"CAIRN_BAY" },
	{ "NS_STARPAD",			1,	"ARTUS_TOPSIDE" },
	{ "NS_STARPAD",			2,	"BESPIN_UNDERCITY" },
	{ "BESPIN_PLATFORM",	1,	"BESPIN_UNDERCITY" },
	{ nullptr, 0, nullptr }
};

#define DF3_STRIP_FALLBACKS	( G_IsOutcastGame() ? DF3_STRIP_FALLBACKS_JO : DF3_STRIP_FALLBACKS_JA )
#define DF3_STRIP_EXTRAS	( G_IsOutcastGame() ? DF3_STRIP_EXTRAS_JO : DF3_STRIP_EXTRAS_JA )

static inline const char *CG_LevelshotMapName( const char *mapname )
{
	if ( G_IsOutcastGame() && !strcmp( mapname, "bespin" ) )
	{
		return "kejim";
	}
	return mapname;
}

static inline qboolean CG_ShouldNudgeOpaqueWater( void )
{
	return G_IsOutcastGame();
}

static inline void CG_ClearGameAnimCache( void )
{
}

// Academy's bolted effects are authored with matrix column 0 in axis[1] and
// column 1 in axis[0]; Outcast's .efx files use column 0 in axis[0] and
// column 1 in axis[1].
static inline void CG_BoltAxisFromMatrix( const mdxaBone_t &boltMatrix, vec3_t axis[3] )
{
	if ( G_IsOutcastGame() )
	{
		axis[0][0] = boltMatrix.matrix[0][0];
		axis[0][1] = boltMatrix.matrix[1][0];
		axis[0][2] = boltMatrix.matrix[2][0];

		axis[1][0] = boltMatrix.matrix[0][1];
		axis[1][1] = boltMatrix.matrix[1][1];
		axis[1][2] = boltMatrix.matrix[2][1];
	}
	else
	{
		axis[1][0] = boltMatrix.matrix[0][0];
		axis[1][1] = boltMatrix.matrix[1][0];
		axis[1][2] = boltMatrix.matrix[2][0];

		axis[0][0] = boltMatrix.matrix[0][1];
		axis[0][1] = boltMatrix.matrix[1][1];
		axis[0][2] = boltMatrix.matrix[2][1];
	}

	axis[2][0] = boltMatrix.matrix[0][2];
	axis[2][1] = boltMatrix.matrix[1][2];
	axis[2][2] = boltMatrix.matrix[2][2];
}
