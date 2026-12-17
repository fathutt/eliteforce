/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The single-player export surface: the entry points that exist in both
// renderers with different shapes, and the storage behind the ones the client
// writes to through the table.
//
// This file used to hold something else as well - twenty-five stubs, one per
// single-player feature this renderer did not have, each warning once and
// returning something harmless. `grep -c DF3_UNPORTED` counted them, and the
// count is now zero: the screen wipe, the goggles, the scissor, the save-game
// thumbnail, the scripted fog, the model bounds and the Ghoul2 index API are
// all real, and the refraction knobs point at the refraction pass. What is left
// here is adaptation, and every place that loses something in the adapting says
// so above itself.

#include "tr_local.h"


#include "tr_cache.h"
#include "tr_exports.h"

// Defined in tr_init.cpp beside the rest of the level-load hooks, and not in a
// header on either side.
extern void		C_LevelLoadBegin( const char *psMapName, ForceReload_e eForceReload );
extern void		C_SetAllowScreenDissolve( qboolean allow );

// The weather system's own header declares only the part multiplayer uses.
extern bool		R_GetWindGusting( vec3_t atPoint );
extern bool		R_GetWindVector( vec3_t windVector, vec3_t atPoint );
extern bool		R_IsShaking( vec3_t pos );

// ---------------------------------------------------------------------------
// Adapters
// ---------------------------------------------------------------------------

void RE_RegisterMedia_LevelLoadBegin( const char *psMapName, ForceReload_e eForceReload, qboolean bAllowScreenDissolve )
{
	C_SetAllowScreenDissolve( bAllowScreenDissolve );
	C_LevelLoadBegin( psMapName, eForceReload );
}

void RE_AddSinglePolyToScene( qhandle_t hShader, int numVerts, const polyVert_t *verts )
{
	RE_AddPolyToScene( hShader, numVerts, verts, 1 );
}

void RE_LerpTagVoid( orientation_t *tag, qhandle_t handle, int startFrame, int endFrame,
	float frac, const char *tagName )
{
	R_LerpTag( tag, handle, startFrame, endFrame, frac, tagName );
}

qboolean RE_inPVS( vec3_t p1, vec3_t p2 )
{
	return R_inPVS( p1, p2, nullptr );
}

bool RE_GetWindGusting( vec3_t atPoint )
{
	return R_GetWindGusting( atPoint );
}

bool RE_GetWindVector( vec3_t windVector, vec3_t atPoint )
{
	return R_GetWindVector( windVector, atPoint );
}

bool RE_IsShaking( vec3_t pos )
{
	return R_IsShaking( pos );
}

// Single-player's second string reader advances the caller's pointer instead of
// reporting how far it moved. rd-vanilla only defines it in JK2 mode and
// forwards to the other one; here it is the same forward, without the mode.
unsigned int AnyLanguage_ReadCharFromString2( char **psText, qboolean *pbIsTrailingPunctuation )
{
	int iAdvanceCount = 0;
	unsigned int c = AnyLanguage_ReadCharFromString( *psText, &iAdvanceCount, pbIsTrailingPunctuation );

	*psText += iAdvanceCount;
	return c;
}

