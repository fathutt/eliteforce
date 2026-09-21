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

// The view frustum cut into clusters, and which lights touch which - the
// arithmetic half of clustered forward shading, with nothing of the renderer
// in it.
//
// WHAT IT IS FOR. Every fragment on the summed-lights path walks the whole
// light array: "for i < u_lights.num_lights", and num_lights is however many
// the scene has. A room with a saber, two blaster bolts and a lamp is four
// distance tests and four early-outs on every pixel of every wall, including
// the walls those lights are nowhere near. The count is bounded by MAX_DLIGHTS,
// which is thirty-two, so the worst case is thirty-two of them.
//
// A cluster is a box of the view frustum - a tile across the screen, a slice in
// depth - and the list of lights that reach it is worked out once per frame on
// the processor rather than per pixel on the card. The fragment then walks the
// lights that can possibly reach where it is standing, which in a corridor is
// usually none.
//
// WHY IT IS A HEADER AND A TEST BEFORE IT IS A RENDERER. Everything here is a
// claim about arithmetic: that the slices tile the depth range, that a point
// lands in the cluster its own coordinates name, that a light sphere is
// reported against a box when and only when it touches it. Every one is cheap
// to check and expensive to get wrong - a cluster that is missed is a light
// that switches off when the player takes a step, and that is very hard to
// attribute by looking. tr_sun_shadow.h and tr_sky_projection.h are here for
// the same reason; see tests/cluster_test.cpp.

#include <math.h>

#ifndef CLUSTER_EPSILON
#define CLUSTER_EPSILON		0.0001f
#endif

// THE DEPTH SLICING IS EXPONENTIAL, AND THAT IS NOT AN OPTIMISATION.
//
// Perspective is a division: at twice the distance, the same screen tile covers
// twice the world in each direction. Slicing depth evenly therefore makes the
// far clusters enormous and the near ones tiny, and the enormous ones are the
// ones a light ends up in - so nearly every light lands in nearly every far
// cluster and the whole structure stops separating anything.
//
// Slicing by RATIO keeps every cluster about the same shape: slice k runs from
// near*(far/near)^(k/n) to near*(far/near)^((k+1)/n). It is the same argument
// the sun's cascades make - see SunShadowSplits - and it arrives at the pure
// logarithm rather than at a blend, because there is no near-eye detail to
// protect here: a cluster is a bucket, not a shadow map.
//
// The inverse is the one the fragment shader runs, so it is written as the
// primary function and the forward one is derived from it. A fragment knows its
// depth and wants its slice; nothing on the card ever wants slice k's near
// plane except to check this file.
static inline int ClusterSliceFromDepth( float depth, float zNear, float zFar,
	int slices )
{
	float k;

	if ( slices < 1 ) {
		return 0;
	}

	if ( zNear < CLUSTER_EPSILON ) {
		zNear = CLUSTER_EPSILON;
	}
	if ( zFar < zNear * ( 1.0f + CLUSTER_EPSILON ) ) {
		zFar = zNear * ( 1.0f + CLUSTER_EPSILON );
	}

	// CLAMPED AT BOTH ENDS RATHER THAN REJECTED. A fragment nearer than the near
	// plane cannot exist and one past the far plane was not drawn, so anything
	// outside is a rounding error at a boundary - and answering "no cluster"
	// would unlight it. The first and last slices are slightly deeper than the
	// rest by exactly this much, which costs nothing: they are buckets.
	if ( depth <= zNear ) {
		return 0;
	}
	if ( depth >= zFar ) {
		return slices - 1;
	}

	k = (float)( log( depth / zNear ) / log( zFar / zNear ) ) * (float)slices;

	if ( k < 0.0f ) {
		return 0;
	}
	if ( k > (float)( slices - 1 ) ) {
		return slices - 1;
	}

	return (int)k;
}


// Where slice k begins, in view depth. The inverse of the above, and the two are
// checked against each other rather than against numbers typed here.
static inline float ClusterSliceNear( int slice, float zNear, float zFar,
	int slices )
{
	if ( slices < 1 || slice <= 0 ) {
		return zNear;
	}
	if ( slice >= slices ) {
		return zFar;
	}

	if ( zNear < CLUSTER_EPSILON ) {
		zNear = CLUSTER_EPSILON;
	}
	if ( zFar < zNear * ( 1.0f + CLUSTER_EPSILON ) ) {
		zFar = zNear * ( 1.0f + CLUSTER_EPSILON );
	}

	return zNear * (float)pow( zFar / zNear, (double)slice / (double)slices );
}


// WHICH CLUSTER A POINT IS IN, from where it is on the screen and how far away.
//
// x and y are fractions of the frame, 0,0 TOP LEFT - the same convention every
// measuring tool in this project uses, and the same one gl_FragCoord has once
// it is divided by the viewport, because Vulkan's framebuffer y runs down.
// Getting this backwards mirrors the light list vertically, which looks like
// lights leaking through floors.
//
// Returns the flat index, which is the only form anything downstream wants: a
// buffer of light lists is indexed by one number.
static inline int ClusterIndex( float x, float y, float depth,
	int tilesX, int tilesY, int slices,
	float zNear, float zFar )
{
	int ix, iy, iz;

	if ( tilesX < 1 ) tilesX = 1;
	if ( tilesY < 1 ) tilesY = 1;
	if ( slices < 1 ) slices = 1;

	ix = (int)( x * (float)tilesX );
	iy = (int)( y * (float)tilesY );

	if ( ix < 0 ) ix = 0;
	if ( ix > tilesX - 1 ) ix = tilesX - 1;
	if ( iy < 0 ) iy = 0;
	if ( iy > tilesY - 1 ) iy = tilesY - 1;

	iz = ClusterSliceFromDepth( depth, zNear, zFar, slices );

	return ( iz * tilesY + iy ) * tilesX + ix;
}


// The eight corners of one cluster, in VIEW space, in the engine's axes: +X
// forward, +Y left, +Z up.
//
// A cluster is a frustum and not a box - its sides are the four planes through
// the eye - so the near face is smaller than the far one and the corners are
// not symmetrical about the cluster's own centre. The light test below is
// written against the corners for that reason rather than against a centre and
// a half-extent, which would describe a box that is not this shape.
//
// halfX and halfY are the tangents of the half field of view, which is what a
// projection matrix is built from: at depth d the frame spans d*halfX to each
// side. Passed rather than recomputed so that the caller and this file cannot
// disagree about what field of view means.
static inline void ClusterCorners( int ix, int iy, int iz,
	int tilesX, int tilesY, int slices,
	float zNear, float zFar, float halfX, float halfY,
	float corners[8][3] )
{
	const float z0 = ClusterSliceNear( iz, zNear, zFar, slices );
	const float z1 = ClusterSliceNear( iz + 1, zNear, zFar, slices );
	const float d[2] = { z0, z1 };

	// The tile's edges as fractions of the frame, turned into the -1..1 the
	// projection works in. y is NEGATED on the way, because the fractions run
	// down the screen and the view's up axis runs up: tile row zero is the top
	// of the frame and the top of the frame is +up.
	const float u0 = (float)ix / (float)tilesX * 2.0f - 1.0f;
	const float u1 = (float)( ix + 1 ) / (float)tilesX * 2.0f - 1.0f;
	const float v0 = 1.0f - (float)iy / (float)tilesY * 2.0f;
	const float v1 = 1.0f - (float)( iy + 1 ) / (float)tilesY * 2.0f;

	int face, i, k = 0;

	// Left is +Y, so a coordinate that grows to the RIGHT of the frame has to
	// be negated to become a left-handed one. The two u values are already in
	// screen order; the negation happens here, once.
	static const int uSel[4] = { 0, 1, 1, 0 };
	static const int vSel[4] = { 0, 0, 1, 1 };

	const float u[2] = { u0, u1 };
	const float v[2] = { v0, v1 };

	for ( face = 0; face < 2; face++ ) {
		for ( i = 0; i < 4; i++ ) {
			corners[k][0] = d[face];
			corners[k][1] = -u[uSel[i]] * halfX * d[face];
			corners[k][2] =  v[vSel[i]] * halfY * d[face];
			k++;
		}
	}
}


// THE SAME BOX, WITHOUT BUILDING THE CORNERS FIRST - and this exists because
// the corner version cost 1.4 ms a frame.
//
// ClusterCorners calls ClusterSliceNear twice, and ClusterSliceNear calls pow.
// Two transcendentals per cluster, 2304 clusters, twice per view and two views:
// about nine thousand pow() pairs a frame, paid whether the scene has thirty
// dynamic lights in it or none. Measured on a 3070: the frame went from 2.127
// ms to 0.724 with the whole thing switched off, and the profile put every
// microsecond of it inside RB_DrawSurfs before a single surface was recorded.
//
// The slab's bounds do not need the corners. Its extent along forward IS the
// two depths; along the other two axes it is the tile's edge angles times the
// FURTHER depth, because the slab widens with distance and the near face is
// strictly inside the far one. So four multiplies instead of eight corners, and
// the depths arrive as arguments so the pow is hoisted out of the loop.
//
// ClusterCorners stays, and the test asserts the two agree on every cluster of
// a grid: this is the fast spelling of that function, not a different answer.
static inline void ClusterBoundsAt( int ix, int iy, int tilesX, int tilesY,
	float z0, float z1, float halfX, float halfY,
	float mins[3], float maxs[3] )
{
	const float u0 = (float)ix / (float)tilesX * 2.0f - 1.0f;
	const float u1 = (float)( ix + 1 ) / (float)tilesX * 2.0f - 1.0f;
	const float v0 = 1.0f - (float)iy / (float)tilesY * 2.0f;
	const float v1 = 1.0f - (float)( iy + 1 ) / (float)tilesY * 2.0f;

	// Left is +Y and the screen's x grows to the right, so the sign flips - the
	// same negation ClusterCorners does, in one place instead of four.
	const float y0 = -u1 * halfX;
	const float y1 = -u0 * halfX;
	const float zz0 = v1 * halfY;
	const float zz1 = v0 * halfY;

	// NOT CALLED far. Windows headers define far and near as macros - they are
	// left over from segmented memory in the 1980s and windef.h still has them -
	// so a local called far compiles here and fails on the cross build with
	// "expected unqualified-id before '=' token", which names the line and not
	// the reason. Caught by tools/ci/win_cross.sh, which is what it is for.
	const float dFar = ( z1 > z0 ) ? z1 : z0;

	mins[0] = ( z0 < z1 ) ? z0 : z1;
	maxs[0] = dFar;

	// A tile edge can be on either side of the eye axis, so the extreme is not
	// simply "the further depth times the larger edge": an edge whose angle is
	// negative reaches furthest at the far plane in the NEGATIVE direction. Both
	// products are taken and ordered, which is two comparisons and no thought.
	{
		const float a = y0 * dFar, b = y0 * mins[0];
		const float c = y1 * dFar, d = y1 * mins[0];
		float lo = a, hi = a;

		if ( b < lo ) { lo = b; }
		if ( b > hi ) { hi = b; }
		if ( c < lo ) { lo = c; }
		if ( c > hi ) { hi = c; }
		if ( d < lo ) { lo = d; }
		if ( d > hi ) { hi = d; }

		mins[1] = lo;
		maxs[1] = hi;
	}

	{
		const float a = zz0 * dFar, b = zz0 * mins[0];
		const float c = zz1 * dFar, d = zz1 * mins[0];
		float lo = a, hi = a;

		if ( b < lo ) { lo = b; }
		if ( b > hi ) { hi = b; }
		if ( c < lo ) { lo = c; }
		if ( c > hi ) { hi = c; }
		if ( d < lo ) { lo = d; }
		if ( d > hi ) { hi = d; }

		mins[2] = lo;
		maxs[2] = hi;
	}
}


// The sphere against a box already reduced to its bounds.
static inline int SphereTouchesBounds( const float mins[3], const float maxs[3],
	const float centre[3], float radius )
{
	float d = 0.0f;
	int j;

	for ( j = 0; j < 3; j++ ) {
		float e = 0.0f;

		if ( centre[j] < mins[j] ) {
			e = mins[j] - centre[j];
		} else if ( centre[j] > maxs[j] ) {
			e = centre[j] - maxs[j];
		}

		d += e * e;
	}

	return ( d <= radius * radius ) ? 1 : 0;
}


// DOES THIS SPHERE REACH THIS BOX. The box is the corners' axis-aligned bounds
// in view space, which is a LARGER volume than the cluster frustum.
//
// Larger on purpose, and this is the one approximation in the file. The exact
// test is the sphere against six planes, and it is both slower and - more to
// the point - able to answer NO when the truthful answer is nearly yes: a
// sphere just outside a plane still lights the pixels at the very edge of the
// cluster once the surface normal is taken into account. A bound that is
// slightly too generous puts a light in a cluster it barely reaches, which
// costs one distance test per pixel of that cluster and nothing else. A bound
// that is too tight switches a light off at a cluster boundary, and the player
// sees a straight edge across the floor that moves when they turn.
//
// So: too generous by construction, and the test says so rather than leaving it
// to be discovered.
static inline int SphereTouchesClusterBounds( const float corners[8][3],
	const float centre[3], float radius )
{
	float mins[3], maxs[3];
	float d = 0.0f;
	int i, j;

	for ( j = 0; j < 3; j++ ) {
		mins[j] = maxs[j] = corners[0][j];
	}

	for ( i = 1; i < 8; i++ ) {
		for ( j = 0; j < 3; j++ ) {
			if ( corners[i][j] < mins[j] ) mins[j] = corners[i][j];
			if ( corners[i][j] > maxs[j] ) maxs[j] = corners[i][j];
		}
	}

	// The squared distance from the point to the box, which is the sum over the
	// axes of how far outside it is on that axis. Zero for a point inside.
	for ( j = 0; j < 3; j++ ) {
		float e = 0.0f;

		if ( centre[j] < mins[j] ) {
			e = mins[j] - centre[j];
		} else if ( centre[j] > maxs[j] ) {
			e = centre[j] - maxs[j];
		}

		d += e * e;
	}

	return ( d <= radius * radius ) ? 1 : 0;
}


// ONE LIGHT, AS THE ASSIGNMENT SEES IT: where it is in VIEW space and how far
// it reaches. Nothing else about a light matters to which clusters it is in.
//
// View space and not world space, because the grid is the view frustum and
// putting the grid in world space would mean rebuilding it whenever the camera
// turned. Transforming the lights is a handful of vectors; transforming the
// grid is every cluster.
typedef struct {
	float	origin[3];
	float	radius;
} clusterLight_t;


// WHAT THE ASSIGNMENT WRITES: a count and a fixed run of indices per cluster.
//
// FIXED AND NOT A LIST, because the fragment shader reads this and a fragment
// cannot chase pointers. The cost of the cap is that a cluster reached by more
// than CLUSTER_MAX_LIGHTS lights drops the rest - and the count of those drops
// is returned rather than swallowed, because "the lights went out in the middle
// of a firefight" is exactly the report this would otherwise produce with no
// way to confirm it.
#ifndef CLUSTER_MAX_LIGHTS
#define CLUSTER_MAX_LIGHTS	16
#endif


// Fill one cluster's slot. Returns how many lights did not fit.
//
// Separate from the sweep below so the sweep is a loop and nothing else: this
// is where the cap and the overflow live, in one place, rather than repeated
// inside three nested loops where one of the three would eventually be written
// differently.
static inline int ClusterAssignOne( const clusterLight_t *lights, int numLights,
	const float corners[8][3], unsigned char *outCount, unsigned short *outIndices )
{
	int n = 0;
	int dropped = 0;
	int i;

	for ( i = 0; i < numLights; i++ ) {
		if ( !SphereTouchesClusterBounds( corners, lights[i].origin,
			lights[i].radius ) )
		{
			continue;
		}

		if ( n >= CLUSTER_MAX_LIGHTS ) {
			dropped++;
			continue;
		}

		outIndices[n] = (unsigned short)i;
		n++;
	}

	*outCount = (unsigned char)n;

	return dropped;
}


// THE WHOLE GRID, ONCE A FRAME.
//
// counts holds one byte per cluster and indices holds CLUSTER_MAX_LIGHTS
// shorts per cluster, both supplied by the caller: this file allocates nothing,
// because a renderer wants that memory to be a mapped buffer and a test wants
// it to be a local array.
//
// Returns the total number of light-cluster pairs that did not fit. Zero is the
// ordinary answer and anything else is worth printing once - see the note on
// the cap.
//
// THE COST IS THE PRODUCT AND IT IS WORTH SAYING OUT LOUD: tilesX * tilesY *
// slices * numLights sphere tests. At 16 by 9 by 24 with thirty-two lights that
// is a hundred and ten thousand, once a frame, on the processor - against the
// same thirty-two tests on every one of nine hundred thousand pixels, which is
// what it replaces. The trade only makes sense in that direction, and it stops
// making sense if the grid is ever made much finer.
static inline int ClusterAssign( const clusterLight_t *lights, int numLights,
	int tilesX, int tilesY, int slices,
	float zNear, float zFar, float halfX, float halfY,
	unsigned char *counts, unsigned short *indices )
{
	int dropped = 0;
	int ix, iy, iz;

	if ( tilesX < 1 ) tilesX = 1;
	if ( tilesY < 1 ) tilesY = 1;
	if ( slices < 1 ) slices = 1;
	if ( numLights < 0 ) numLights = 0;

	for ( iz = 0; iz < slices; iz++ ) {
		for ( iy = 0; iy < tilesY; iy++ ) {
			for ( ix = 0; ix < tilesX; ix++ ) {
				const int at = ( iz * tilesY + iy ) * tilesX + ix;
				float corners[8][3];

				ClusterCorners( ix, iy, iz, tilesX, tilesY, slices,
					zNear, zFar, halfX, halfY, corners );

				dropped += ClusterAssignOne( lights, numLights, corners,
					counts + at, indices + at * CLUSTER_MAX_LIGHTS );
			}
		}
	}

	return dropped;
}


// AND THE SAME THING AS ONE WORD PER CLUSTER, which is the form this renderer
// actually wants.
//
// A list of indices needs a cap, an overflow and a fixed run of shorts per
// cluster - sixteen by nine by twenty-four clusters at seventeen bytes each is
// a hundred and fourteen kilobytes, past what a uniform buffer is guaranteed to
// hold. It would need a storage buffer, a new binding, and a change to a
// descriptor layout, and the note at the top of global.h is about how scarce
// those are here: five sets holding one image each once switched the whole PBR
// path off on every integrated part.
//
// A BITMASK NEEDS NONE OF THAT. MAX_DLIGHTS is thirty-two and tr_types.h says
// it "can't be increased, because bit flags are used on surfaces" - so one
// uint32 per cluster covers every light there can ever be, the whole grid is
// thirteen kilobytes, and it fits inside the light uniform block that is
// already bound. No cap, no overflow, no second buffer, no descriptor work.
//
// The fragment side is the loop it already runs with one test in front of it:
// the bit is the light's own index, so nothing has to be looked up.
//
// The list above is not dead: it is what this is checked against. Two spellings
// of one answer, and the test asserts they agree.
//
// If MAX_DLIGHTS ever stops being thirty-two this stops fitting in a word, and
// that is the thing to check before raising it - hence the clamp below rather
// than a shift by thirty-two, which is undefined and in practice shifts by
// nought, so light thirty-three would silently become light one.

// AND THE SENTENCE ABOVE, SAID BY THE COMPILER INSTEAD OF BY A COMMENT.
//
// A comment in this file is read by somebody who is already looking at this
// file. The person who raises MAX_DLIGHTS is looking at tr_types.h, three
// directories away, and has no reason to come here at all - so the comment is
// addressed to everybody except the one reader it is for.
//
// GUARDED, because this header deliberately has nothing of the renderer in it
// and does not include tr_types.h: tests/cluster_test.cpp compiles it on its
// own with no engine behind it, and that is the property that lets the
// arithmetic be tested at all. Where the header is used for real - tr_backend.cpp
// includes tr_local.h first - MAX_DLIGHTS is defined and the assertion is live.
//
// SEEN TO FAIL: changed to <= 16 for one build, and the build stopped with this
// text. Without that, "it compiled" would only have meant the guard was never
// true.
#ifdef MAX_DLIGHTS
static_assert( MAX_DLIGHTS <= 32,
	"one uint32 per cluster holds one bit per light; MAX_DLIGHTS no longer "
	"fits in a word, so ClusterAssignMask and the shader's mask both need a "
	"wider type before this can be raised" );
#endif
static inline void ClusterAssignMask( const clusterLight_t *lights, int numLights,
	int tilesX, int tilesY, int slices,
	float zNear, float zFar, float halfX, float halfY,
	unsigned int *masks )
{
	int ix, iy, iz, i;

	if ( tilesX < 1 ) tilesX = 1;
	if ( tilesY < 1 ) tilesY = 1;
	if ( slices < 1 ) slices = 1;
	if ( numLights < 0 ) numLights = 0;
	if ( numLights > 32 ) numLights = 32;

	// NOTHING TO ASSIGN. The caller is expected to skip the grid entirely in
	// this case - see the note in vk_update_light_constants - but a mask of
	// nought is the right answer either way and it costs one pass over the
	// array instead of a pass over the arithmetic.
	if ( numLights == 0 ) {
		const int total = tilesX * tilesY * slices;

		for ( i = 0; i < total; i++ ) {
			masks[i] = 0;
		}

		return;
	}

	// THE DEPTHS ARE HOISTED, and that is the whole of the optimisation. Two
	// pow() calls per SLICE instead of two per CLUSTER: seventeen instead of
	// four and a half thousand, on a grid this size.
	for ( iz = 0; iz < slices; iz++ ) {
		const float z0 = ClusterSliceNear( iz, zNear, zFar, slices );
		const float z1 = ClusterSliceNear( iz + 1, zNear, zFar, slices );

		for ( iy = 0; iy < tilesY; iy++ ) {
			for ( ix = 0; ix < tilesX; ix++ ) {
				const int at = ( iz * tilesY + iy ) * tilesX + ix;
				float mins[3], maxs[3];
				unsigned int mask = 0;

				ClusterBoundsAt( ix, iy, tilesX, tilesY, z0, z1,
					halfX, halfY, mins, maxs );

				for ( i = 0; i < numLights; i++ ) {
					if ( SphereTouchesBounds( mins, maxs, lights[i].origin,
						lights[i].radius ) )
					{
						mask |= ( 1u << i );
					}
				}

				masks[at] = mask;
			}
		}
	}
}
