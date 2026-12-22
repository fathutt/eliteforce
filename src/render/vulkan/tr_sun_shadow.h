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

// Where the sun looks from, and how far it can see - the arithmetic half of a
// cascaded shadow map, with nothing of the renderer in it.

#include <math.h>

#ifndef SUN_SHADOW_EPSILON
#define SUN_SHADOW_EPSILON	0.000001f
#endif

// The same matrix R_RotateForViewer and R_SetupShadowMatrices both end with,
// repeated here rather than shared because this header has nothing else of the
// renderer in it and one four-by-four of constants is a smaller price than a
// dependency. If tr_main.cpp's ever changes, the test in tests/ will not notice
// - so the value is written out with its meaning attached: it turns the
// engine's axes, which look down +X with +Z up, into the ones the projection
// expects, which look down -Z with +Y up.
static const float sun_flipMatrix[16] = {
	0, 0, -1, 0,
	-1, 0, 0, 0,
	0, 1, 0, 0,
	0, 0, 0, 1
};

static inline void SunMatMul( const float a[16], const float b[16], float out[16] )
{
	int i, j;

	for ( i = 0; i < 4; i++ ) {
		for ( j = 0; j < 4; j++ ) {
			out[i * 4 + j] =
				a[i * 4 + 0] * b[0 * 4 + j] +
				a[i * 4 + 1] * b[1 * 4 + j] +
				a[i * 4 + 2] * b[2 * 4 + j] +
				a[i * 4 + 3] * b[3 * 4 + j];
		}
	}
}

static inline float SunVecNormalize( float v[3] )
{
	const float len = (float)sqrt( v[0] * v[0] + v[1] * v[1] + v[2] * v[2] );

	if ( len < SUN_SHADOW_EPSILON ) {
		v[0] = 1.0f;
		v[1] = 0.0f;
		v[2] = 0.0f;
		return 0.0f;
	}

	v[0] /= len;
	v[1] /= len;
	v[2] /= len;
	return len;
}

// An orthonormal basis for a sun shining from sunDir.
static inline void SunShadowBasis( const float sunDir[3],
	float forward[3], float left[3], float up[3] )
{
	float	dir[3];
	float	seed[3] = { 0.0f, 0.0f, 1.0f };
	float	dot;

	dir[0] = sunDir[0];
	dir[1] = sunDir[1];
	dir[2] = sunDir[2];
	SunVecNormalize( dir );

	forward[0] = -dir[0];
	forward[1] = -dir[1];
	forward[2] = -dir[2];

	dot = forward[0] * seed[0] + forward[1] * seed[1] + forward[2] * seed[2];
	if ( dot > 0.999f || dot < -0.999f ) {
		seed[0] = 1.0f;
		seed[1] = 0.0f;
		seed[2] = 0.0f;
	}

	// left = seed x forward, up = forward x left. Right-handed, and in the
	// order the view matrix below wants them.
	left[0] = seed[1] * forward[2] - seed[2] * forward[1];
	left[1] = seed[2] * forward[0] - seed[0] * forward[2];
	left[2] = seed[0] * forward[1] - seed[1] * forward[0];
	SunVecNormalize( left );

	up[0] = forward[1] * left[2] - forward[2] * left[1];
	up[1] = forward[2] * left[0] - forward[0] * left[2];
	up[2] = forward[0] * left[1] - forward[1] * left[0];
	SunVecNormalize( up );
}

// The view matrix for a sun looking at a point, built the way every other view
// matrix in this renderer is built - basis in the rows, translation folded in,
// then through the flip.
static inline void SunShadowView( const float origin[3], const float sunDir[3],
	float viewMatrix[16] )
{
	float	forward[3], left[3], up[3];
	float	viewer[16];

	SunShadowBasis( sunDir, forward, left, up );

	viewer[0] = forward[0];
	viewer[4] = forward[1];
	viewer[8] = forward[2];
	viewer[12] = -origin[0] * viewer[0] + -origin[1] * viewer[4] + -origin[2] * viewer[8];

	viewer[1] = left[0];
	viewer[5] = left[1];
	viewer[9] = left[2];
	viewer[13] = -origin[0] * viewer[1] + -origin[1] * viewer[5] + -origin[2] * viewer[9];

	viewer[2] = up[0];
	viewer[6] = up[1];
	viewer[10] = up[2];
	viewer[14] = -origin[0] * viewer[2] + -origin[1] * viewer[6] + -origin[2] * viewer[10];

	viewer[3] = 0.0f;
	viewer[7] = 0.0f;
	viewer[11] = 0.0f;
	viewer[15] = 1.0f;

	SunMatMul( viewer, sun_flipMatrix, viewMatrix );
}

// An orthographic projection into Vulkan's depth range.
static inline void SunShadowOrtho( float halfWidth, float halfHeight,
	float zNear, float zFar, int reversed, float projectionMatrix[16] )
{
	const float depth = ( zFar - zNear > SUN_SHADOW_EPSILON )
		? zFar - zNear : SUN_SHADOW_EPSILON;
	int i;

	for ( i = 0; i < 16; i++ ) {
		projectionMatrix[i] = 0.0f;
	}

	projectionMatrix[0] = 1.0f / ( halfWidth > SUN_SHADOW_EPSILON ? halfWidth : SUN_SHADOW_EPSILON );
	projectionMatrix[5] = 1.0f / ( halfHeight > SUN_SHADOW_EPSILON ? halfHeight : SUN_SHADOW_EPSILON );
	projectionMatrix[15] = 1.0f;

	// After the flip the sun looks down -Z, so a point d units in front of it
	// has z = -d. Depth has to come out 0 at zNear and 1 at zFar - or the other
	// way round when reversed - and both of those are one multiply and one add
	// away, which is the whole of what "orthographic" buys.
	if ( reversed ) {
		projectionMatrix[10] = 1.0f / depth;
		projectionMatrix[14] = zFar / depth;
	} else {
		projectionMatrix[10] = -1.0f / depth;
		projectionMatrix[14] = -zNear / depth;
	}
}

// Fit a sun volume to eight points - in practice the corners of one slice of
// the camera frustum - and give back the two matrices that draw it.
static inline void SunShadowFit( const float corners[8][3], const float sunDir[3],
	int texelsPerSide, float depthPad, int reversed,
	float viewMatrix[16], float projectionMatrix[16],
	float outCentre[3], float *outRadius )
{
	float	forward[3], left[3], up[3];
	float	centre[3] = { 0.0f, 0.0f, 0.0f };
	float	radius = 0.0f;
	float	texel;
	float	eye[3];
	float	lx, ly, lz;
	int		i;

	SunShadowBasis( sunDir, forward, left, up );

	for ( i = 0; i < 8; i++ ) {
		centre[0] += corners[i][0];
		centre[1] += corners[i][1];
		centre[2] += corners[i][2];
	}
	centre[0] *= 0.125f;
	centre[1] *= 0.125f;
	centre[2] *= 0.125f;

	for ( i = 0; i < 8; i++ ) {
		const float dx = corners[i][0] - centre[0];
		const float dy = corners[i][1] - centre[1];
		const float dz = corners[i][2] - centre[2];
		const float d = (float)sqrt( dx * dx + dy * dy + dz * dz );

		if ( d > radius ) {
			radius = d;
		}
	}

	if ( radius < SUN_SHADOW_EPSILON ) {
		radius = SUN_SHADOW_EPSILON;
	}

	// The snap is done in the sun's basis, because that is the grid the shadow
	// map's texels actually lie on. Rounding the world position instead would
	// snap to a grid at an angle to the one that matters and do nothing.
	if ( texelsPerSide > 0 ) {
		texel = ( 2.0f * radius ) / (float)texelsPerSide;

		lx = centre[0] * left[0] + centre[1] * left[1] + centre[2] * left[2];
		ly = centre[0] * up[0] + centre[1] * up[1] + centre[2] * up[2];
		lz = centre[0] * forward[0] + centre[1] * forward[1] + centre[2] * forward[2];

		// ALL THREE AND NOT TWO, which is the correction one run of the test
		// asked for. The textbook snap rounds the two axes across the light,
		// because those are the ones the texel grid lies on, and lets the
		// third follow the camera - and that is enough to stop the shimmer.
		// It is not enough to stop the MATRIX moving: the eye is placed by
		// stepping back along the sun from this centre, so a centre that
		// slides along the sun slides the view matrix with it. The depth range
		// then shifts under the geometry by a fraction of a texel every frame,
		// which is a second, smaller crawl in exactly the value the comparison
		// is made against. Rounding the third axis too costs a texel of the
		// padding and makes the whole matrix bit-stable below one texel, which
		// is what the test can actually assert.
		lx = (float)floor( lx / texel + 0.5f ) * texel;
		ly = (float)floor( ly / texel + 0.5f ) * texel;
		lz = (float)floor( lz / texel + 0.5f ) * texel;

		centre[0] = left[0] * lx + up[0] * ly + forward[0] * lz;
		centre[1] = left[1] * lx + up[1] * ly + forward[1] * lz;
		centre[2] = left[2] * lx + up[2] * ly + forward[2] * lz;
	}

	// Stand the sun far enough back that the whole sphere, plus whatever is
	// casting into it from behind, is in front of the near plane.
	eye[0] = centre[0] - forward[0] * ( radius + depthPad );
	eye[1] = centre[1] - forward[1] * ( radius + depthPad );
	eye[2] = centre[2] - forward[2] * ( radius + depthPad );

	SunShadowView( eye, sunDir, viewMatrix );
	SunShadowOrtho( radius, radius, 0.0f, 2.0f * radius + depthPad, reversed,
		projectionMatrix );

	if ( outCentre != nullptr ) {
		outCentre[0] = centre[0];
		outCentre[1] = centre[1];
		outCentre[2] = centre[2];
	}
	if ( outRadius != nullptr ) {
		*outRadius = radius;
	}
}


// WHERE ONE CASCADE ENDS AND THE NEXT BEGINS.
static inline void SunShadowSplits( float zNear, float zFar, int count,
	float lambda, float *out )
{
	int i;

	if ( count < 1 ) {
		return;
	}

	if ( zNear < SUN_SHADOW_EPSILON ) {
		zNear = SUN_SHADOW_EPSILON;
	}
	if ( zFar < zNear + SUN_SHADOW_EPSILON ) {
		zFar = zNear + SUN_SHADOW_EPSILON;
	}
	if ( lambda < 0.0f ) {
		lambda = 0.0f;
	}
	if ( lambda > 1.0f ) {
		lambda = 1.0f;
	}

	out[0] = zNear;
	out[count] = zFar;

	for ( i = 1; i < count; i++ ) {
		const float f = (float)i / (float)count;
		const float uniform = zNear + ( zFar - zNear ) * f;
		const float logarithmic = zNear * (float)pow( zFar / zNear, f );

		out[i] = lambda * logarithmic + ( 1.0f - lambda ) * uniform;
	}
}


// THE EIGHT CORNERS OF ONE SLICE OF THE CAMERA FRUSTUM, IN THE WORLD.
static inline void SunShadowSliceCorners( const float origin[3],
	const float forward[3], const float left[3], const float up[3],
	float fovX, float fovY, float dNear, float dFar, float corners[8][3] )
{
	const float halfX = (float)tan( fovX * 0.5f * 3.14159265358979323846 / 180.0 );
	const float halfY = (float)tan( fovY * 0.5f * 3.14159265358979323846 / 180.0 );
	const float d[2] = { dNear, dFar };
	int face, i, k;

	static const float sign[4][2] = {
		{ -1.0f, -1.0f }, { 1.0f, -1.0f }, { 1.0f, 1.0f }, { -1.0f, 1.0f }
	};

	k = 0;
	for ( face = 0; face < 2; face++ ) {
		const float w = d[face] * halfX;
		const float h = d[face] * halfY;

		for ( i = 0; i < 4; i++ ) {
			corners[k][0] = origin[0] + forward[0] * d[face]
				+ left[0] * w * sign[i][0] + up[0] * h * sign[i][1];
			corners[k][1] = origin[1] + forward[1] * d[face]
				+ left[1] * w * sign[i][0] + up[1] * h * sign[i][1];
			corners[k][2] = origin[2] + forward[2] * d[face]
				+ left[2] * w * sign[i][0] + up[2] * h * sign[i][1];
			k++;
		}
	}
}

// SHD-10: conservative 6-bit mask of point-light cubemap faces (+X,-X,+Y,-Y,+Z,-Z)
// whose 90-degree frustum pyramid intersects the world-space AABB [mins, maxs].
// Each face pyramid is bounded by 5 half-spaces through lightOrigin:
//   axis >= 0,  axis - u >= 0,  axis + u >= 0,  axis - v >= 0,  axis + v >= 0.
// An AABB can only intersect a face if the maximum of each linear form over the
// box is >= -eps. Guaranteed zero false negatives.
static inline unsigned char ShadowCubeFaceMask(
	const float lightOrigin[3],
	const float mins[3],
	const float maxs[3] )
{
	const float eps = 1e-3f;
	const float minX = mins[0] - lightOrigin[0];
	const float minY = mins[1] - lightOrigin[1];
	const float minZ = mins[2] - lightOrigin[2];
	const float maxX = maxs[0] - lightOrigin[0];
	const float maxY = maxs[1] - lightOrigin[1];
	const float maxZ = maxs[2] - lightOrigin[2];

	unsigned char mask = 0;

	// Face 0: +X
	if ( maxX >= -eps && (maxX - minY) >= -eps && (maxX + maxY) >= -eps &&
		 (maxX - minZ) >= -eps && (maxX + maxZ) >= -eps )
	{
		mask |= (1u << 0);
	}
	// Face 1: -X
	if ( -minX >= -eps && (-minX - minY) >= -eps && (-minX + maxY) >= -eps &&
		 (-minX - minZ) >= -eps && (-minX + maxZ) >= -eps )
	{
		mask |= (1u << 1);
	}
	// Face 2: +Y
	if ( maxY >= -eps && (maxY - minX) >= -eps && (maxY + maxX) >= -eps &&
		 (maxY - minZ) >= -eps && (maxY + maxZ) >= -eps )
	{
		mask |= (1u << 2);
	}
	// Face 3: -Y
	if ( -minY >= -eps && (-minY - minX) >= -eps && (-minY + maxX) >= -eps &&
		 (-minY - minZ) >= -eps && (-minY + maxZ) >= -eps )
	{
		mask |= (1u << 3);
	}
	// Face 4: +Z
	if ( maxZ >= -eps && (maxZ - minX) >= -eps && (maxZ + maxX) >= -eps &&
		 (maxZ - minY) >= -eps && (maxZ + maxY) >= -eps )
	{
		mask |= (1u << 4);
	}
	// Face 5: -Z
	if ( -minZ >= -eps && (-minZ - minX) >= -eps && (-minZ + maxX) >= -eps &&
		 (-minZ - minY) >= -eps && (-minZ + maxY) >= -eps )
	{
		mask |= (1u << 5);
	}

	return mask;
}

// Compute linear-capsule culling bounds (origin -> origin2, inflated by cullRadius)
// that conservatively enclose the rotated orthographic sun cascade volume
// [-radius, +radius]^2 x [-radius, +radius + depthPad] along sunDir.
static inline void SunShadowCullBounds(
	const float centre[3],
	const float sunDir[3],
	float radius,
	float depthPad,
	float outOrigin[3],
	float outOrigin2[3],
	float *outCullRadius )
{
	const float pad = ( depthPad > 0.0f ) ? depthPad : 0.0f;
	outOrigin[0] = centre[0];
	outOrigin[1] = centre[1];
	outOrigin[2] = centre[2];
	outOrigin2[0] = centre[0] + sunDir[0] * pad;
	outOrigin2[1] = centre[1] + sunDir[1] * pad;
	outOrigin2[2] = centre[2] + sunDir[2] * pad;
	// Any point in [-R, R]^2 x [-R, R + pad] lies within R*sqrt(3) of the
	// segment [centre, centre + sunDir * pad] along every world axis.
	*outCullRadius = radius * 1.7320508f + 1.0f;
}
