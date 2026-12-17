/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Declarations for tr_exports.cpp - renderer export adapters.

#pragma once


// Adapters
void			RE_RegisterMedia_LevelLoadBegin( const char *psMapName, ForceReload_e eForceReload, qboolean bAllowScreenDissolve );
void			RE_AddSinglePolyToScene( qhandle_t hShader, int numVerts, const polyVert_t *verts );
void			RE_LerpTagVoid( orientation_t *tag, qhandle_t handle, int startFrame, int endFrame, float frac, const char *tagName );
qboolean		RE_inPVS( vec3_t p1, vec3_t p2 );
bool			RE_GetWindGusting( vec3_t atPoint );
bool			RE_GetWindVector( vec3_t windVector, vec3_t atPoint );
bool			RE_IsShaking( vec3_t pos );

unsigned int	AnyLanguage_ReadCharFromString2( char **psText, qboolean *pbIsTrailingPunctuation );


