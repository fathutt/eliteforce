/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// THE CLIENT GAME'S OWN DICE - DET-04.
//
// In single player the game and the client game are one library, and
// Q_irand, Q_flrand and the C library's rand() were one generator for both. So
// every random number the client game drew for a spark, a footstep sample, a
// blink or a nod was one the game did not get, and which number the game got
// next depended on how much the client game had drawn - which depends on what
// is on screen, on the graphics settings, and (CG_AddHeadBob) on how loud the
// mixer said a voice was. A tape recorded with the sound on and played back
// without it drifted by exactly that: the same ICARUS trace, and 22 chunks of a
// save apart, in animations picked, timers set and NPCs placed.
//
// So every translation unit of the client game is compiled with Q_irand and
// Q_flrand renamed to these (see the game libraries' CMakeLists), its few
// direct rand() calls became Q_irand( 0, 32767 ), and the game keeps the
// generator in q_math.cpp to itself. The arithmetic is the same as q_math's, so
// what the client game draws is distributed as it was; only the stream is
// different.

// q_shared.h for the declarations: compiled as client game, they already read
// CG_irand and CG_flrand, and they are what gives these their linkage.
#include "core/q_shared.h"

#include <stdint.h>

static uint32_t	cg_holdrand = 0x0df30df3u;

// CG_Init, every level: the client game's pictures start from the same dice
// each time a level starts, which is what a replay needs of them too.
void CG_SeedRandom( int seed )
{
	cg_holdrand = (uint32_t)seed;
}

float CG_flrand( float min, float max )
{
	cg_holdrand = ( cg_holdrand * 214013u ) + 2531011u;
	const float result = (float)( cg_holdrand >> 17 );	// 0 - 32767
	return ( ( result * ( max - min ) ) / 32768.0f ) + min;
}

int CG_irand( int min, int max )
{
	max++;
	cg_holdrand = ( cg_holdrand * 214013u ) + 2531011u;
	const int result = (int)( cg_holdrand >> 17 );
	return ( ( result * ( max - min ) ) >> 15 ) + min;
}
