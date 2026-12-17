/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// Which way a point on the sky box faces, and where on a face a direction
// lands. The two are inverses of each other, and until now they lived as two
// unrelated tables in the middle of two unrelated functions in tr_sky.cpp:
// st_to_vec inside MakeSkyVec, vec_to_st inside AddSkyPolygon.
//
// They are here because a third caller needs them. Building a cubemap out of
// the six box faces means asking, for every texel of the cube, which box face
// that direction belongs to and where on it - which is exactly the second
// table - and the answer has to agree with the first one exactly, or the
// cubemap draws a different sky from the one the box drew.
//
// Header-only and free of the engine on purpose: it is float arithmetic and two
// tables, so it can be tested without a renderer, a window or a graphics card.
// See tests/sky_projection_test.cpp, which round-trips every face.
//
// The axes are +X, -X, +Y, -Y, +Z, -Z, in that order. Note that this is NOT the
// order the six images are named in - ParseSkyParms reads rt, bk, lf, ft, up,
// dn and DrawSkyBox looks them up through sky_texorder = { 0, 2, 1, 3, 4, 5 },
// which swaps the second and third. Looking along +Y shows "bk".

#include <math.h>

// 1 = s, 2 = t, 3 = the box size. A negative entry means the negated component.
static const int sky_st_to_vec[6][3] =
{
	{  3, -1,  2 },
	{ -3,  1,  2 },

	{  1,  3,  2 },
	{ -1, -3,  2 },

	{ -2, -1,  3 },		// straight up
	{  2, -1, -3 }		// straight down
};

// The inverse: s = [0]/[2], t = [1]/[2], same negation convention.
static const int sky_vec_to_st[6][3] =
{
	{ -2,  3,  1 },
	{  2,  3, -1 },

	{  1,  3,  2 },
	{ -1,  3, -2 },

	{ -2, -1,  3 },
	{ -2,  1, -3 }
};

// The cube map's own parameterisation, which is a different thing from the box
// above and is not negotiable: it is fixed by the Vulkan and OpenGL
// specifications, in the (ma, sc, tc) table that says which face a direction
// selects and where on that face it lands. Layer order is +X, -X, +Y, -Y, +Z,
// -Z, and s = (sc/|ma| + 1)/2, t = (tc/|ma| + 1)/2.
//
// It exists here because the box tables and this one agree on exactly one face
// out of six - +Y - and that was the face the test fixture's camera happened to
// look at. Building the cube's layers with the box's table therefore produced a
// picture that was correct in the middle of the screen and rotated or mirrored
// at every edge, and the box/cube comparison showed it as a red border with a
// clean centre. Which is a hard defect to read backwards from a screenshot and
// a trivial one to read off a table.
//
// Same encoding as above: 1 = s, 2 = t, 3 = the major axis, negative for the
// negated component.
static const int sky_cube_st_to_vec[6][3] =
{
	{  3, -2, -1 },
	{ -3, -2,  1 },

	{  1,  3,  2 },
	{  1, -3, -2 },

	{  1, -2,  3 },
	{ -1, -2, -3 }
};

// The inverse: s = [0]/[2], t = [1]/[2].
static const int sky_cube_vec_to_st[6][3] =
{
	{ -3, -2,  1 },
	{  3, -2, -1 },

	{  1,  3,  2 },
	{  1, -3, -2 },

	{  1, -2,  3 },
	{ -1, -2, -3 }
};

/*
================
SkyVecForST

The direction of the point at (s,t) on a face, with s and t in [-1,1]. Scale is
arbitrary - callers normalise or multiply by the box size themselves.
================
*/
static inline void SkyVecForST( int axis, float s, float t, float out[3] )
{
	float b[3];
	int j, k;

	b[0] = s;
	b[1] = t;
	b[2] = 1.0f;

	for ( j = 0; j < 3; j++ ) {
		k = sky_st_to_vec[axis][j];
		out[j] = ( k < 0 ) ? -b[-k - 1] : b[k - 1];
	}
}

/*
================
SkyAxisForVec

Which of the six faces a direction belongs to: the one its largest component
points at. Ties go the same way AddSkyPolygon takes them, which is what makes
this the inverse of the table above rather than merely a similar idea.
================
*/
static inline int SkyAxisForVec( const float v[3] )
{
	const float ax = (float)fabs( v[0] );
	const float ay = (float)fabs( v[1] );
	const float az = (float)fabs( v[2] );

	if ( ax > ay && ax > az ) {
		return ( v[0] < 0.0f ) ? 1 : 0;
	}
	if ( ay > az && ay > ax ) {
		return ( v[1] < 0.0f ) ? 3 : 2;
	}
	return ( v[2] < 0.0f ) ? 5 : 4;
}

/*
================
SkySTForVec

Where on its face a direction lands, in the same [-1,1] the function above
takes. Returns false when the direction is edge-on to the face, which is the
divide-by-zero AddSkyPolygon skips rather than clamps.
================
*/
static inline int SkySTForVec( int axis, const float v[3], float *s, float *t )
{
	int j;
	float dv;

	j = sky_vec_to_st[axis][2];
	dv = ( j > 0 ) ? v[j - 1] : -v[-j - 1];

	if ( dv < 0.001f ) {
		return 0;
	}

	j = sky_vec_to_st[axis][0];
	*s = ( j < 0 ) ? -v[-j - 1] / dv : v[j - 1] / dv;

	j = sky_vec_to_st[axis][1];
	*t = ( j < 0 ) ? -v[-j - 1] / dv : v[j - 1] / dv;

	return 1;
}

/*
================
SkyCubeVecForST

The direction the hardware will sample when it reaches texel (s,t) of cube face
`face`, with s and t in [-1,1] across the face image and t increasing downwards,
the way cube face images are stored.

This is what the cubemap builder has to walk, rather than the box's own
parameterisation: the builder fills the layers, and the hardware reads them
back by its own rule, so the two only meet if the builder speaks the hardware's
rule.
================
*/
static inline void SkyCubeVecForST( int face, float s, float t, float out[3] )
{
	float b[3];
	int j, k;

	b[0] = s;
	b[1] = t;
	b[2] = 1.0f;

	for ( j = 0; j < 3; j++ ) {
		k = sky_cube_st_to_vec[face][j];
		out[j] = ( k < 0 ) ? -b[-k - 1] : b[k - 1];
	}
}

/*
================
SkyCubeSTForVec

Where on cube face `face` a direction lands. Returns false when the direction
does not point at that face at all.
================
*/
static inline int SkyCubeSTForVec( int face, const float v[3], float *s, float *t )
{
	int j;
	float dv;

	j = sky_cube_vec_to_st[face][2];
	dv = ( j > 0 ) ? v[j - 1] : -v[-j - 1];

	if ( dv < 0.001f ) {
		return 0;
	}

	j = sky_cube_vec_to_st[face][0];
	*s = ( j < 0 ) ? -v[-j - 1] / dv : v[j - 1] / dv;

	j = sky_cube_vec_to_st[face][1];
	*t = ( j < 0 ) ? -v[-j - 1] / dv : v[j - 1] / dv;

	return 1;
}

/*
================
SkyTexCoordForST

The texture coordinate the box path samples for a point at (s,t) on a face.
BuildSkyTexCoords does this to every grid vertex; the cubemap builder has to do
the same thing to every texel, so it is written down once here.

The vertical flip is not decoration - it is why a face drawn from the cubemap
without it comes out upside down.
================
*/
static inline void SkyTexCoordForST( float s, float t, float *u, float *v )
{
	*u = ( s + 1.0f ) * 0.5f;
	*v = 1.0f - ( t + 1.0f ) * 0.5f;
}

/*
================
SkyCubeSourceForTexel

The whole of the cubemap build, minus the pixels: for the texel at (cs,ct) on
cube face `face`, which of the six box images it should be copied from and
where in that image. Returns false when the direction is edge-on, which cannot
happen for a texel centre but is checked rather than assumed.

Note that `axis` is a box axis and still has to go through sky_texorder to
become an image index - the renderer owns that table, so it is done by the
caller.

It is here rather than inline in the builder so that a test with no renderer can
walk the same path the builder walks. That test is not decoration: this function
is the one place the two parameterisations meet, and the first version of it
used the box's table for both halves.
================
*/
static inline int SkyCubeSourceForTexel( int face, float cs, float ct,
	int *axis, float *u, float *v )
{
	float dir[3];
	float fs, ft;

	SkyCubeVecForST( face, cs, ct, dir );

	*axis = SkyAxisForVec( dir );

	if ( !SkySTForVec( *axis, dir, &fs, &ft ) ) {
		return 0;
	}

	SkyTexCoordForST( fs, ft, u, v );

	return 1;
}

/*
================
SkyValidateCubemapFaces

Strict 6-face sky cubemap check (SKY-01): every face (rt, bk, lf, ft, up, dn)
must be present, square, positive-sized, and match the same resolution.
Returns 1 on success and writes *outSize; returns 0 with a diagnostic message
in errBuf on any failure (no silent fallback to incomplete 1-face boxes).
================
*/
static inline int SkyValidateCubemapFaces( const int widths[6], const int heights[6],
	const int present[6], int *outSize, char *errBuf, int errSize )
{
	static const char *suf[6] = { "rt", "bk", "lf", "ft", "up", "dn" };
	int i;
	int size = 0;

	if ( errBuf != nullptr && errSize > 0 ) {
		errBuf[0] = '\0';
	}

	for ( i = 0; i < 6; i++ ) {
		if ( !present[i] ) {
			if ( errBuf != nullptr && errSize > 0 ) {
				int n = 0;
				const char *p = "missing face _";
				while ( *p && n + 1 < errSize ) errBuf[n++] = *p++;
				p = suf[i];
				while ( *p && n + 1 < errSize ) errBuf[n++] = *p++;
				errBuf[n] = '\0';
			}
			return 0;
		}
		if ( widths[i] < 1 || heights[i] < 1 || widths[i] != heights[i] ) {
			if ( errBuf != nullptr && errSize > 0 ) {
				int n = 0;
				const char *p = "non-square or empty face _";
				while ( *p && n + 1 < errSize ) errBuf[n++] = *p++;
				p = suf[i];
				while ( *p && n + 1 < errSize ) errBuf[n++] = *p++;
				errBuf[n] = '\0';
			}
			return 0;
		}
		if ( size == 0 ) {
			size = widths[i];
		} else if ( widths[i] != size ) {
			if ( errBuf != nullptr && errSize > 0 ) {
				int n = 0;
				const char *p = "mismatched face size at _";
				while ( *p && n + 1 < errSize ) errBuf[n++] = *p++;
				p = suf[i];
				while ( *p && n + 1 < errSize ) errBuf[n++] = *p++;
				errBuf[n] = '\0';
			}
			return 0;
		}
	}

	if ( outSize != nullptr ) {
		*outSize = size;
	}
	return 1;
}

/*
================
SkyBuildFullscreenRayMatrix

Builds a column-major 4x4 matrix packed into the sky push constant (mvp) so
that for any NDC coordinate (ndc.x, ndc.y), the world-space ray direction is:
    rayDir = col0.xyz + ndc.x * col1.xyz + ndc.y * col2.xyz

Uses the analytical inverse of the upper-left 3x3 of modelView (handles both
orthonormal cameras and reflected mirrors/portals) and the perspective terms of
proj directly, avoiding any Reverse-Z / infinite-far singularity.
================
*/
static inline void SkyBuildFullscreenRayMatrix( const float modelView[16],
	const float proj[16], float outMat[16] )
{
	// Upper 3x3 of column-major modelView: M[row][col] = modelView[col*4 + row].
	const float m00 = modelView[0],  m01 = modelView[4],  m02 = modelView[8];
	const float m10 = modelView[1],  m11 = modelView[5],  m12 = modelView[9];
	const float m20 = modelView[2],  m21 = modelView[6],  m22 = modelView[10];

	const float c00 =  ( m11 * m22 - m12 * m21 );
	const float c01 = -( m10 * m22 - m12 * m20 );
	const float c02 =  ( m10 * m21 - m11 * m20 );
	const float c10 = -( m01 * m22 - m02 * m21 );
	const float c11 =  ( m00 * m22 - m02 * m20 );
	const float c12 = -( m00 * m21 - m01 * m20 );
	const float c20 =  ( m01 * m12 - m02 * m11 );
	const float c21 = -( m00 * m12 - m02 * m10 );
	const float c22 =  ( m00 * m11 - m01 * m10 );

	const float det = m00 * c00 + m01 * c01 + m02 * c02;
	float inv[3][3];

	if ( fabs( det ) > 1e-8 ) {
		const float invDet = (float)( 1.0 / det );
		// adjugate = transpose of cofactor matrix
		inv[0][0] = c00 * invDet; inv[0][1] = c10 * invDet; inv[0][2] = c20 * invDet;
		inv[1][0] = c01 * invDet; inv[1][1] = c11 * invDet; inv[1][2] = c21 * invDet;
		inv[2][0] = c02 * invDet; inv[2][1] = c12 * invDet; inv[2][2] = c22 * invDet;
	} else {
		inv[0][0] = 1.0f; inv[0][1] = 0.0f; inv[0][2] = 0.0f;
		inv[1][0] = 0.0f; inv[1][1] = 1.0f; inv[1][2] = 0.0f;
		inv[2][0] = 0.0f; inv[2][1] = 0.0f; inv[2][2] = 1.0f;
	}

	const float invPx = ( fabs( proj[0] ) > 1e-8 ) ? ( 1.0f / proj[0] ) : 1.0f;
	const float invPy = ( fabs( proj[5] ) > 1e-8 ) ? ( 1.0f / proj[5] ) : 1.0f;
	const float wSign = ( proj[11] > 0.0f ) ? 1.0f : -1.0f;

	// View-space basis for z_view = wSign (so clip.w = +1).
	const float v0[3] = { -proj[8] * wSign * invPx, -proj[9] * wSign * invPy, wSign };
	const float vx[3] = { invPx, 0.0f, 0.0f };
	const float vy[3] = { 0.0f, invPy, 0.0f };

	int r;
	for ( r = 0; r < 3; r++ ) {
		outMat[0 + r] = inv[r][0] * v0[0] + inv[r][1] * v0[1] + inv[r][2] * v0[2];
		outMat[4 + r] = inv[r][0] * vx[0] + inv[r][1] * vx[1] + inv[r][2] * vx[2];
		outMat[8 + r] = inv[r][0] * vy[0] + inv[r][1] * vy[1] + inv[r][2] * vy[2];
		outMat[12 + r] = 0.0f;
	}
	outMat[3] = 0.0f;
	outMat[7] = 0.0f;
	outMat[11] = 0.0f;
	outMat[15] = 1.0f;
}

/*
================
SkyEvalGradientColor

SKY-08 / SKY-09: Evaluates linear HDR physical sky radiance for a direction
using single-scattering Rayleigh + Henyey-Greenstein Mie optics parameterized
by the level's zenith, horizon, sunDir, and sunColor (preserving exotic Star
Wars planet palettes while adding realistic atmospheric horizon depth, forward
Mie aureole around the sun, and an HDR sun disc).
================
*/
static inline void SkyEvalGradientColor( const float dir[3],
	const float zenith[3], const float horizon[3],
	const float sunDir[3], const float sunColor[3], float outRgb[3] )
{
	const float len = sqrtf( dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2] );
	const float invLen = ( len > 1e-6f ) ? ( 1.0f / len ) : 1.0f;
	const float dx = dir[0] * invLen;
	const float dy = dir[1] * invLen;
	const float dz = dir[2] * invLen;
	int c;

	const float sLen = sqrtf( sunDir[0] * sunDir[0] + sunDir[1] * sunDir[1] + sunDir[2] * sunDir[2] );
	const int hasSun = ( sLen > 0.5f &&
		( sunColor[0] > 0.0f || sunColor[1] > 0.0f || sunColor[2] > 0.0f ) ) ? 1 : 0;
	const float invS = hasSun ? ( 1.0f / sLen ) : 1.0f;
	const float sx = hasSun ? ( sunDir[0] * invS ) : 0.0f;
	const float sy = hasSun ? ( sunDir[1] * invS ) : 0.0f;
	const float sz = hasSun ? ( sunDir[2] * invS ) : 1.0f;
	const float cosA = hasSun ? ( dx * sx + dy * sy + dz * sz ) : 0.0f;

	if ( dz >= 0.0f ) {
		// Optical air mass: rises smoothly toward the horizon (Kasten-Young style).
		const float elev = ( dz > 1.0f ) ? 1.0f : dz;
		const float airMass = 1.0f / ( elev + 0.12f );
		// Normalized transmittance [0 at horizon -> 1 at zenith].
		const float tZenith = 1.0f - expf( -1.65f * powf( elev, 0.72f ) );
		// Rayleigh phase modulation: 0.75 * (1 + cos^2) normalized around 1.0.
		const float rayPhase = hasSun ? ( 0.88f + 0.16f * cosA * cosA ) : 1.0f;
		// Horizon scatter stays close to authored horizonColor; upper sky carries Rayleigh curve.
		const float phaseBlend = 1.0f - ( 1.0f - tZenith ) * 0.75f;
		const float rMod = 1.0f + ( rayPhase - 1.0f ) * phaseBlend;
		for ( c = 0; c < 3; c++ ) {
			outRgb[c] = ( horizon[c] * ( 1.0f - tZenith ) + zenith[c] * tZenith ) * rMod;
		}

		// Henyey-Greenstein Mie forward-scattering aureole (g = 0.76), strongest near horizon / low sun.
		if ( hasSun ) {
			const float g = 0.76f;
			const float g2 = g * g;
			const float denom = 1.0f + g2 - 2.0f * g * cosA;
			const float hg = ( 1.0f - g2 ) / ( 4.0f * 3.14159265f * powf( denom > 1e-4f ? denom : 1e-4f, 1.5f ) );
			const float lowSunBoost = 1.0f + 0.85f * expf( -3.5f * ( sz > 0.0f ? sz : 0.0f ) );
			const float horizonDepth = 0.45f + 0.55f * ( 1.0f - expf( -0.35f * airMass ) );
			const float mieWeight = hg * 0.42f * lowSunBoost * horizonDepth;
			for ( c = 0; c < 3; c++ ) {
				outRgb[c] += sunColor[c] * mieWeight;
			}
		}
	} else {
		const float below = ( -dz > 1.0f ) ? 1.0f : -dz;
		const float dim = 1.0f - 0.65f * below;
		for ( c = 0; c < 3; c++ ) {
			outRgb[c] = horizon[c] * dim;
		}
	}

	// Crisp HDR sun disc with limb softening.
	if ( hasSun && cosA > 0.9985f ) {
		float u = ( cosA - 0.9985f ) / ( 0.9995f - 0.9985f );
		if ( u > 1.0f ) u = 1.0f;
		const float disc = u * u * ( 3.0f - 2.0f * u ) * 4.5f;
		for ( c = 0; c < 3; c++ ) {
			outRgb[c] += sunColor[c] * disc;
		}
	}
}
