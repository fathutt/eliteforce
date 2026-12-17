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
//
// WHY IT IS A HEADER AND NOT A FUNCTION IN tr_main.cpp. Everything the sun's
// shadow depends on is a claim about a matrix: that every corner of the camera
// frustum slice lands inside the volume, that the projection is orthographic
// rather than perspective, that depth increases away from the sun, and that the
// volume does not slide when the camera moves by less than one shadow texel.
// Every one of those is cheap to check and expensive to get wrong, and none of
// them needs a window, a graphics card or a map. tr_sky_projection.h is here for
// the same reason and for the same kind of claim; see tests/sun_shadow_test.cpp.
//
// THE SUN IS NOT A LIGHT WITH A POSITION, and that is the whole difference from
// R_SetupShadowMatrices next door. A point light has an origin and a radius, so
// its six faces are ninety-degree perspectives and its far plane is the radius:
// past it the light contributes nothing. The sun has neither. It has a
// DIRECTION and it reaches everything, so the volume has to be chosen instead -
// fitted to the part of the world the camera can actually see, because a volume
// fitted to the world would spend its whole depth range on geometry nobody is
// looking at. That fitting is what this file does.
//
// The vector convention is the engine's: tr.sunDirection points TOWARDS the
// sun, the same way dir points towards a dynamic light in R_SetupEntityLighting.
// So the sun LOOKS along its negation.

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
//
// forward is where the sun LOOKS, which is the negation of where it is. The
// other two are any pair at right angles to it and to each other - a
// directional light has no roll that anybody can see, so the only requirement
// on them is that they are stable: a basis that flips as the sun crosses an
// axis would swing the whole shadow map by ninety degrees for no reason.
//
// Hence the choice of seed. Crossing with +Z fails only when the sun is
// straight up or straight down, and there the seed becomes +X - which is a
// discontinuity, but at a sun elevation of exactly ninety degrees, where the
// shadows are directly under everything and nobody is looking at their
// orientation.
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
//
// The perspective sibling next door divides by w; this does not, which is the
// one structural difference between a light that has a position and one that
// does not - and it is why the shader cannot use the same depth conversion for
// both. Reading a value back out of THIS depth buffer is a linear step, not a
// reciprocal one.
//
// halfWidth and halfHeight are the volume's extent to each side in world units,
// zNear and zFar its extent along the sun's own direction. reversed selects the
// convention the rest of the renderer was built with: with it, near is 1 and far
// is 0, which puts the floating point mantissa's fine end where the geometry is.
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
//
// THE SPHERE, AND WHY IT IS NOT A BOX. The obvious fit is the bounding box of
// the corners in light space, and it is wrong in a way that is invisible in a
// screenshot and obvious in motion: the box changes size and shape as the camera
// turns, so every texel of the shadow map covers a different amount of world
// from one frame to the next and every shadow edge crawls. The bounding SPHERE
// of the same corners does not depend on the camera's orientation at all - only
// on where it is - so turning on the spot changes nothing about the volume.
//
// THE SNAP, AND WHY IT IS THE OTHER HALF. A sphere fixes turning; walking still
// slides the volume by a fraction of a texel each frame, and a shadow edge that
// moves by a fraction of a texel is a shadow edge that shimmers. So the centre
// is rounded to a whole number of texels in the sun's own basis: below that
// distance the camera moves and the shadow map does not, which is exactly the
// resolution it has anyway.
//
// texelsPerSide is the tile's resolution. depthPad is how far behind the slice
// the volume still has to reach, because a caster standing outside the camera's
// view can still throw a shadow into it - that is the one thing a shadow map
// cannot get back later, and the padding is the whole of the answer to it.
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
//
// A single volume fitted to the whole view frustum spends nearly all of its
// texels on the far half, because a frustum's volume grows with the cube of
// the distance: at a hundred metres the slice is a thousand times the size of
// the one at ten, and it gets the same square of texels. The near shadows -
// the ones the player is standing in and looking at - come out of a map whose
// texel covers a foot of floor.
//
// Cascades are the answer, and where to cut is the whole question. Two schemes
// exist and each is wrong on its own:
//
//   UNIFORM        near + (far - near) * i/N. Correct for the far cascades and
//                  useless near the eye - with four cascades and a range of
//                  4 to 4000, the first cut is at a thousand units and the
//                  first cascade is doing the same job the single volume did.
//
//   LOGARITHMIC    near * (far/near)^(i/N). What the geometry actually asks
//                  for, because perspective is a division and the error is
//                  proportional to depth. On its own it puts the first cut a
//                  few units in front of the camera, and then three of the
//                  four cascades cover the first hundredth of the view.
//
// lambda blends them - Zhang's practical split scheme - and it is exposed
// rather than fixed because the right value depends on how much of a map is
// close. 0.5 is the usual starting point; 0 is uniform and 1 is logarithmic,
// and both extremes are available so a bad picture can be attributed.
//
// out holds count + 1 distances: out[0] is zNear and out[count] is zFar, so
// cascade i covers out[i] to out[i + 1] and the cascades tile the frustum with
// no gap. A gap is a band across the floor with no shadows in it, at a fixed
// distance from the camera, that moves when the player does.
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
//
// Built from the camera's own origin, axes and field of view rather than by
// inverting a view-projection matrix. The inversion is the usual way and it is
// worse here for two reasons: it goes through the projection's depth
// convention, which can go either way - SunShadowOrtho builds both and tests/
// checks both, though the renderer now uses only the reversed one - so the same
// code would produce different corners on the two paths; and it cannot be
// checked against anything, because the thing it is checked against is the
// matrix it came from.
//
// The axes are the engine's: axis[0] forward, axis[1] LEFT, axis[2] up. Which
// of left and right is passed does not actually matter, and that is worth
// saying rather than leaving as a trap: a camera frustum is symmetrical about
// its own forward axis, so mirroring it produces the same eight points in a
// different order. What DOES matter is that the two vectors are the camera's
// own and square to forward - a caller that passes the world's axes instead
// gets a box around the camera rather than in front of it, and every corner
// check below still passes, because the fit is fitted to whatever it is given.
//
// fovX and fovY are the FULL angles in degrees, the way viewParms stores them.
//
// The corner ORDER is near face then far face, and within a face it goes
// (-left, -up), (+left, -up), (+left, +up), (-left, +up) - the same winding
// SunShadowFit's caller in the test uses. Nothing in the fit depends on the
// order; the tiling check in tests/ does, because it asks that corner k of one
// slice's far face is corner k of the next slice's near face.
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
