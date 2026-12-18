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

#define DF3_CREDITS_END_CMD			( G_IsOutcastGame() ? "set nextmap disconnect ; cinematic outcast\n" : "disconnect\n" )
#define DF3_BOWCASTER_BOUNCE_FX		( G_IsOutcastGame() ? "bowcaster/bounce" : "bowcaster/bounce_wall" )
#define DF3_SABER_SPARK_FX			( G_IsOutcastGame() ? "spark" : "sparks/spark_nosnd" )
#define DF3_SELECT_SOUND2			( G_IsOutcastGame() ? "sound/interface/button1.wav" : "sound/interface/sub_select.wav" )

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
