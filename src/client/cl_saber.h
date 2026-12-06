/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// WHAT A LIGHTSABRE IS, read from ext_data/sabers/*.sab.
//
// Same argument as the character list next door: reading a file is not drawing,
// and the thing that drew has gone. This is the half of ui_saber.cpp that
// answered questions - which hilts exist, what model each one uses, how many
// blades it has and how long they are - lifted out ahead of the half that put
// pixels on the screen, and it is all that survives that file.
//
// ONE DIFFERENCE FROM THE ORIGINAL, and it is not cosmetic. The old reader
// concatenates every .sab file into a single quarter-megabyte buffer and
// re-parses THE WHOLE BUFFER for every parameter it is asked for. Drawing one
// blade asks six or seven times. So the sabres are indexed once, on the first
// question, and a lookup scans one block instead of all of them. The format,
// the parameter names and the first-one-wins rule for a duplicated name are all
// unchanged - what changes is how far the reader walks to answer.

#pragma once

#include "../core/q_shared.h"

// Read on first use. Nothing here holds a renderer handle.
int			CL_SaberCount( void );
const char	*CL_SaberName( int saber );
int			CL_SaberIndex( const char *name );

// One parameter of one sabre, as text. False when the sabre or the parameter is
// not there, and then the buffer is untouched.
qboolean	CL_SaberParm( const char *saberName, const char *parm,
				char *out, size_t size );

// The parameters the screen and the blade drawing actually use, with the
// defaults the game applies when a file says nothing.
const char	*CL_SaberModel( const char *saberName );
const char	*CL_SaberSkin( const char *saberName );
const char	*CL_SaberProperName( const char *saberName );
saberType_t	CL_SaberType( const char *saberName );
int			CL_SaberNumBlades( const char *saberName );
qboolean	CL_SaberBladeShown( const char *saberName, int blade );
float		CL_SaberBladeLength( const char *saberName, int blade );
float		CL_SaberBladeRadius( const char *saberName, int blade );

// A colour by name, for the cvars that hold one as a word.
saber_colors_t	CL_SaberColor( const char *name );
const char		*CL_SaberColorName( saber_colors_t color );

// The "sabers" console command, which is how anything outside this file can see
// what was found without a screen being written first.
void		CL_InitSabers( void );

// THE BLADES OF ONE HILT, added to whatever scene is being built.
//
// The hilt is a Ghoul2 model already in the instance vector - on its own when a
// screen shows a hilt, or attached to a character's hand when a screen shows a
// person holding one - and the blades come out of its "*blade1", "*blade2" bolts.
// The angles and origin are the ENTITY's, because a bolt is only a position
// relative to whatever is carrying it.
//
// Adds ref entities and nothing else: no scene is cleared and none is rendered,
// so this composes with whatever else is in the picture.
void		CL_SaberDrawBlades( CGhoul2Info_v &ghoul2, int saberModel,
				const char *saberName, saber_colors_t color,
				const vec3_t angles, const vec3_t origin, float scale );

// Thrown away with the renderer: the blade shaders are handles.
void		CL_SaberRendererLost( void );
void		CL_SaberForget( void );
