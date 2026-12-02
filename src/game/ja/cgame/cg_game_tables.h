/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Per-game cgame data tables and small asset-path helpers for Jedi Academy
// (ARC-03). Outcast carries a file of the same name beside it, so the shared
// sources under src/game/common/cgame/ stay free of #ifdefs.

#pragma once

#include "core/q_shared.h"

#define DF3_FIRST_MAP	"yavin1"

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
