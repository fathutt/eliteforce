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

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// cg_marks.c -- wall marks

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. Enforced by tools/ci/check_game_shared.py.
#include "cgame/cg_local.h"
#include "cgame/cg_media.h"

/*
===================================================================

WALL DECALS (MIG-02)

Persistent wall/floor impact marks live in the renderer's 2048-decal ring pool
(src/render/vulkan/tr_marks.cpp + tr_decal_pool.h) instead of a 256-poly CPU
list rewritten every frame. Temporary single-frame marks (e.g. turret shadows)
still submit directly via AddPolyToScene.

===================================================================
*/

void CG_InitMarkPolys( void ) {
	cgi_R_ClearDecals();
}

#define	MAX_MARK_FRAGMENTS	128
#define	MAX_MARK_POINTS		384

static void CG_SubmitDecalToPool( qhandle_t markShader, const vec3_t origin, const vec3_t dir,
	float orientation, float red, float green, float blue, float alpha,
	qboolean alphaFade, float radius, int durationMs, int fadeMs )
{
	vec3_t norm;
	if ( VectorNormalize2( dir, norm ) == 0.0f ) {
		return;
	}
	refDecal_t d;
	memset( &d, 0, sizeof( d ) );
	d.hShader = markShader;
	VectorCopy( origin, d.origin );
	VectorCopy( norm, d.dir );
	d.orientation = orientation;
	d.radius = radius;
	d.rgba[0] = red;
	d.rgba[1] = green;
	d.rgba[2] = blue;
	d.rgba[3] = alpha;
	d.alphaFade = alphaFade;
	d.spawnTimeMs = DF3_UsToMs( cg.time );
	d.durationMs = durationMs;
	d.fadeMs = fadeMs;
	cgi_R_AddDecal( &d );
}

void CG_ImpactMarkTimed( qhandle_t markShader, const vec3_t origin, const vec3_t dir, float orientation,
	float red, float green, float blue, float alpha, qboolean alphaFade,
	float radius, int durationMs, int fadeMs )
{
	if ( !cg_addMarks.integer ) {
		return;
	}
	if ( radius <= 0 ) {
		CG_Error( "CG_ImpactMarkTimed called with <= 0 radius" );
	}
	CG_SubmitDecalToPool( markShader, origin, dir, orientation, red, green, blue, alpha,
		alphaFade, radius, ( durationMs > 0 ) ? durationMs : 10000, ( fadeMs >= 0 ) ? fadeMs : 1000 );
}

void CG_ImpactMark( qhandle_t markShader, const vec3_t origin, const vec3_t dir, float orientation, float red,
	float green, float blue, float alpha, qboolean alphaFade, float radius, qboolean temporary )
{
	if ( !cg_addMarks.integer ) {
		return;
	}

	if ( radius <= 0 ) {
		CG_Error( "CG_ImpactMark called with <= 0 radius" );
	}

	// FX-21 / MIG-02: Weapon & blast impact decals stay for the entire level when
	// cg_persistentMarks is enabled (durationMs = -1 -> 4096-slot persistent pool).
	if ( !temporary ) {
		const int durationMs = cg_persistentMarks.integer ? -1 : 10000;
		const int fadeMs = cg_persistentMarks.integer ? 0 : 1000;
		CG_SubmitDecalToPool( markShader, origin, dir, orientation, red, green, blue, alpha,
			alphaFade, radius, durationMs, fadeMs );
		return;
	}

	// Single-frame temporary marks (e.g. turret shadow) emit immediately.
	vec3_t			axis[3];
	float			texCoordScale;
	vec3_t			originalPoints[4];
	byte			colors[4];
	int				i, j;
	int				numFragments;
	markFragment_t	markFragments[MAX_MARK_FRAGMENTS], *mf;
	vec3_t			markPoints[MAX_MARK_POINTS];
	vec3_t			projection;

	if ( VectorNormalize2( dir, axis[0] ) == 0.0f ) {
		return;
	}
	PerpendicularVector( axis[1], axis[0] );
	RotatePointAroundVector( axis[2], axis[0], axis[1], orientation );
	CrossProduct( axis[0], axis[2], axis[1] );

	texCoordScale = 0.5f / radius;

	for ( i = 0 ; i < 3 ; i++ ) {
		originalPoints[0][i] = origin[i] - radius * axis[1][i] - radius * axis[2][i];
		originalPoints[1][i] = origin[i] + radius * axis[1][i] - radius * axis[2][i];
		originalPoints[2][i] = origin[i] + radius * axis[1][i] + radius * axis[2][i];
		originalPoints[3][i] = origin[i] - radius * axis[1][i] + radius * axis[2][i];
	}

	VectorScale( dir, -20, projection );
	numFragments = cgi_CM_MarkFragments( 4, (const float (*)[3])originalPoints,
					projection, MAX_MARK_POINTS, markPoints[0],
					MAX_MARK_FRAGMENTS, markFragments );

	colors[0] = (byte)( red * 255.0f );
	colors[1] = (byte)( green * 255.0f );
	colors[2] = (byte)( blue * 255.0f );
	colors[3] = (byte)( alpha * 255.0f );

	for ( i = 0, mf = markFragments ; i < numFragments ; i++, mf++ ) {
		polyVert_t	*v;
		polyVert_t	verts[MAX_VERTS_ON_POLY];

		if ( mf->numPoints > MAX_VERTS_ON_POLY ) {
			mf->numPoints = MAX_VERTS_ON_POLY;
		}
		for ( j = 0, v = verts ; j < mf->numPoints ; j++, v++ ) {
			vec3_t delta;

			VectorCopy( markPoints[mf->firstPoint + j], v->xyz );
			VectorSubtract( v->xyz, origin, delta );
			v->st[0] = 0.5f + DotProduct( delta, axis[1] ) * texCoordScale;
			v->st[1] = 0.5f + DotProduct( delta, axis[2] ) * texCoordScale;
			for ( int k = 0; k < 4; k++ ) {
				v->modulate[k] = colors[k];
			}
		}
		cgi_R_AddPolyToScene( markShader, mf->numPoints, verts );
	}
}

void CG_AddMarks( void ) {
	// Persistent decals are owned and rendered directly by the renderer ring pool (MIG-02).
}

