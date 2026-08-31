/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The cluster grid, checked as arithmetic.
//
// Clustered forward shading is one structure and four claims about it, and none
// of the four needs a renderer: the depth slices tile the range, a point lands
// in the cluster its own coordinates name, the clusters tile the frustum with
// no gap and no overlap, and a light sphere is reported against a cluster when
// and only when it reaches its bounds.
//
// Each is cheap here and expensive in a frame. A gap between slices is a band
// across the world where every light switches off, at a fixed distance from the
// camera, that moves when the player walks. A point that lands in the wrong
// cluster reads the wrong light list, which is a light that comes on when you
// step sideways. And a bound that is too tight is a straight edge across the
// floor - the failure that looks most like a bug in the lighting and is not.
//
// No renderer, no window, no graphics card, no map. Float arithmetic.

#include "../code/rd-vulkan/tr_cluster.h"

#include <cstdio>
#include <cmath>

namespace
{

int g_failures = 0;
int g_checks = 0;

void check( bool ok, const char *what )
{
	g_checks++;
	if ( !ok ) {
		g_failures++;
		if ( g_failures < 20 ) {
			printf( "  FAIL: %s\n", what );
		}
	}
}

void checkNear( float got, float want, float tol, const char *what )
{
	g_checks++;
	if ( !( fabsf( got - want ) <= tol ) ) {
		g_failures++;
		if ( g_failures < 20 ) {
			printf( "  FAIL: %s: got %.6f, wanted %.6f +/- %.6f\n",
				what, got, want, tol );
		}
	}
}

// The bench's own numbers, and one awkward set beside them. 16 by 9 is the
// shape of the frame; 24 slices is what everything in this field settled on.
const int TX = 16, TY = 9, TZ = 24;
const float NEAR_ = 4.0f, FAR_ = 4000.0f;

// Ninety degrees across and the vertical that goes with 16:9, as tangents of
// the half angle - which is what a projection matrix holds.
const float HX = 1.0f;
const float HY = 0.5625f;


// THE SLICES TILE THE DEPTH RANGE, and the two directions agree.
//
// ClusterSliceNear is the inverse of ClusterSliceFromDepth, and neither is
// checked against a number typed here: they are checked against each other.
// That is the only way to catch a change to one that was not made to the other,
// which is the realistic failure - the shader runs one of them and the light
// assignment runs the other.
void testSlicesTile()
{
	printf( "  slices\n" );

	checkNear( ClusterSliceNear( 0, NEAR_, FAR_, TZ ), NEAR_, 0.001f,
		"slice zero does not start at the near plane" );
	checkNear( ClusterSliceNear( TZ, NEAR_, FAR_, TZ ), FAR_, 0.01f,
		"the last slice does not end at the far plane" );

	for ( int k = 0; k + 1 <= TZ; k++ ) {
		const float a = ClusterSliceNear( k, NEAR_, FAR_, TZ );
		const float b = ClusterSliceNear( k + 1, NEAR_, FAR_, TZ );

		check( b > a, "the slices do not increase" );

		// Every slice is deeper than the one in front of it, which is what
		// "exponential" means and what an even split fails.
		if ( k > 0 ) {
			const float prev = a - ClusterSliceNear( k - 1, NEAR_, FAR_, TZ );

			check( ( b - a ) > prev * 0.999f,
				"a slice is shallower than the one in front of it" );
		}

		// AND A DEPTH JUST INSIDE THE SLICE COMES BACK AS THAT SLICE. Just
		// inside rather than at the boundary: a boundary belongs to one of the
		// two and which one is a rounding question, not a claim worth making.
		const float mid = a + ( b - a ) * 0.5f;

		check( ClusterSliceFromDepth( mid, NEAR_, FAR_, TZ ) == k,
			"the middle of a slice does not map back to that slice" );
	}

	// The ratio between consecutive slices is constant - that IS the scheme,
	// and an even split satisfies everything above except this.
	{
		const float r1 = ClusterSliceNear( 5, NEAR_, FAR_, TZ )
			/ ClusterSliceNear( 4, NEAR_, FAR_, TZ );
		const float r2 = ClusterSliceNear( 19, NEAR_, FAR_, TZ )
			/ ClusterSliceNear( 18, NEAR_, FAR_, TZ );

		checkNear( r1, r2, 0.0001f,
			"the slices are not spaced by a constant ratio" );
		checkNear( r1, (float)pow( FAR_ / NEAR_, 1.0 / TZ ), 0.0001f,
			"the ratio is not the one the range and the count ask for" );
	}
}


// OUT OF RANGE IS CLAMPED, NOT REJECTED.
//
// A fragment nearer than the near plane cannot exist and one past the far plane
// was not drawn, so anything outside is a rounding error at a boundary.
// Answering "no cluster" would unlight it, which is a black pixel rather than a
// wrong one - worse, because it is not obviously wrong.
void testClamped()
{
	printf( "  out of range\n" );

	check( ClusterSliceFromDepth( 0.0f, NEAR_, FAR_, TZ ) == 0,
		"depth nought is not clamped to the first slice" );
	check( ClusterSliceFromDepth( -100.0f, NEAR_, FAR_, TZ ) == 0,
		"depth behind the eye is not clamped to the first slice" );
	check( ClusterSliceFromDepth( NEAR_ * 0.5f, NEAR_, FAR_, TZ ) == 0,
		"depth inside the near plane is not clamped to the first slice" );
	check( ClusterSliceFromDepth( FAR_, NEAR_, FAR_, TZ ) == TZ - 1,
		"depth at the far plane is not the last slice" );
	check( ClusterSliceFromDepth( FAR_ * 100.0f, NEAR_, FAR_, TZ ) == TZ - 1,
		"depth past the far plane is not clamped to the last slice" );

	// And every depth in between lands in range, which is the claim the buffer
	// index depends on: one step outside is a read past the end of the light
	// lists.
	for ( int i = 0; i <= 2000; i++ ) {
		const float d = NEAR_ + ( FAR_ - NEAR_ ) * (float)i / 2000.0f;
		const int k = ClusterSliceFromDepth( d, NEAR_, FAR_, TZ );

		check( k >= 0 && k < TZ, "a depth inside the range left the grid" );
	}
}


// A POINT LANDS IN THE CLUSTER ITS OWN COORDINATES NAME.
//
// ClusterIndex is what the fragment shader runs and ClusterCorners is what the
// light assignment runs, and if they disagree the lights are correct for a
// cluster the pixel is not in. So the round trip is asserted directly: take a
// cluster, take a point inside it by construction, and ask the index function
// which cluster that is.
void testRoundTrip()
{
	printf( "  round trip\n" );

	for ( int iz = 0; iz < TZ; iz += 3 ) {
		for ( int iy = 0; iy < TY; iy++ ) {
			for ( int ix = 0; ix < TX; ix++ ) {
				float corners[8][3];

				ClusterCorners( ix, iy, iz, TX, TY, TZ, NEAR_, FAR_, HX, HY,
					corners );

				// The centre of the near face, pushed a little into the slice.
				float c[3] = { 0.0f, 0.0f, 0.0f };
				for ( int i = 0; i < 4; i++ ) {
					c[0] += corners[i][0] * 0.25f;
					c[1] += corners[i][1] * 0.25f;
					c[2] += corners[i][2] * 0.25f;
				}

				const float z0 = ClusterSliceNear( iz, NEAR_, FAR_, TZ );
				const float z1 = ClusterSliceNear( iz + 1, NEAR_, FAR_, TZ );
				const float zmid = z0 + ( z1 - z0 ) * 0.5f;

				// Scaled out to the middle depth of the slice: a frustum's
				// cross-section grows with distance, so the same screen point
				// at a deeper z is the corner set scaled.
				const float s = zmid / c[0];
				const float px = -c[1] * s / ( HX * zmid );
				const float py =  c[2] * s / ( HY * zmid );

				// Back to fractions of the frame, 0,0 top left.
				const float fx = ( px + 1.0f ) * 0.5f;
				const float fy = ( 1.0f - py ) * 0.5f;

				const int want = ( iz * TY + iy ) * TX + ix;
				const int got = ClusterIndex( fx, fy, zmid, TX, TY, TZ,
					NEAR_, FAR_ );

				check( got == want,
					"a point in the middle of a cluster names a different cluster" );
			}
		}
	}
}


// THE CLUSTERS TILE THE FRUSTUM: every point in it belongs to exactly one, and
// no point belongs to none.
//
// Walked as a grid over the frame and over depth rather than over clusters, so
// that a gap between two of them is found by landing in it rather than by
// asking each cluster whether it has one.
void testCoverage()
{
	printf( "  coverage\n" );

	int seen[TX * TY * TZ];
	for ( int i = 0; i < TX * TY * TZ; i++ ) {
		seen[i] = 0;
	}

	for ( int sy = 0; sy < TY * 3; sy++ ) {
		for ( int sx = 0; sx < TX * 3; sx++ ) {
			const float fx = ( (float)sx + 0.5f ) / (float)( TX * 3 );
			const float fy = ( (float)sy + 0.5f ) / (float)( TY * 3 );

			for ( int k = 0; k < TZ; k++ ) {
				const float z0 = ClusterSliceNear( k, NEAR_, FAR_, TZ );
				const float z1 = ClusterSliceNear( k + 1, NEAR_, FAR_, TZ );
				const float z = z0 + ( z1 - z0 ) * 0.5f;

				const int idx = ClusterIndex( fx, fy, z, TX, TY, TZ,
					NEAR_, FAR_ );

				check( idx >= 0 && idx < TX * TY * TZ,
					"a point in the frustum indexes outside the grid" );

				if ( idx >= 0 && idx < TX * TY * TZ ) {
					seen[idx] = 1;
				}
			}
		}
	}

	for ( int i = 0; i < TX * TY * TZ; i++ ) {
		check( seen[i] != 0, "a cluster is not reachable from inside the frustum" );
	}
}


// THE LIGHT TEST SAYS YES WHEN IT SHOULD, AND NO WHEN IT SHOULD.
//
// Both halves, because each on its own is satisfied by a constant: a test that
// always says yes never loses a light, and a test that always says no is the
// fastest renderer there is.
void testSphere()
{
	printf( "  light against cluster\n" );

	float corners[8][3];

	ClusterCorners( TX / 2, TY / 2, 10, TX, TY, TZ, NEAR_, FAR_, HX, HY,
		corners );

	// The centre of the cluster, by construction.
	float c[3] = { 0.0f, 0.0f, 0.0f };
	for ( int i = 0; i < 8; i++ ) {
		c[0] += corners[i][0] * 0.125f;
		c[1] += corners[i][1] * 0.125f;
		c[2] += corners[i][2] * 0.125f;
	}

	check( SphereTouchesClusterBounds( corners, c, 0.001f ) == 1,
		"a light at the centre of a cluster does not touch it" );

	// Far away in each of the six directions, with a radius that cannot reach.
	for ( int axis = 0; axis < 3; axis++ ) {
		for ( int sign = -1; sign <= 1; sign += 2 ) {
			float far_[3] = { c[0], c[1], c[2] };

			far_[axis] += (float)sign * 100000.0f;

			check( SphereTouchesClusterBounds( corners, far_, 10.0f ) == 0,
				"a light a hundred thousand units away touches a cluster" );

			// And the same point with a radius that reaches all the way back.
			check( SphereTouchesClusterBounds( corners, far_, 200000.0f ) == 1,
				"a light whose radius reaches the cluster does not touch it" );
		}
	}

	// THE BOUNDARY, FROM BOTH SIDES. A sphere whose surface just fails to reach
	// the box is out; the same sphere grown by a hair is in. Without this pair
	// the radius could be ignored entirely - every check above would still pass
	// with the test reading "is the centre within a hundred thousand units".
	{
		float mins[3], maxs[3];

		for ( int j = 0; j < 3; j++ ) {
			mins[j] = maxs[j] = corners[0][j];
		}
		for ( int i = 1; i < 8; i++ ) {
			for ( int j = 0; j < 3; j++ ) {
				if ( corners[i][j] < mins[j] ) mins[j] = corners[i][j];
				if ( corners[i][j] > maxs[j] ) maxs[j] = corners[i][j];
			}
		}

		float p[3] = { maxs[0] + 50.0f, c[1], c[2] };

		check( SphereTouchesClusterBounds( corners, p, 49.0f ) == 0,
			"a sphere one unit short of the box is reported as touching it" );
		check( SphereTouchesClusterBounds( corners, p, 51.0f ) == 1,
			"a sphere one unit past the box is reported as missing it" );
	}
}


// AND THE BOUNDS ARE NOT TIGHTER THAN THE CLUSTER.
//
// The box is the corners' axis-aligned bounds, which is larger than the frustum
// they describe - deliberately, because a bound that is too tight switches a
// light off at a cluster boundary and draws a straight edge across the floor.
// This says the generosity is real: every corner is inside its own box, and a
// point on the far face's edge is too.
void testBoundsContainCluster()
{
	printf( "  bounds hold the cluster\n" );

	for ( int iz = 0; iz < TZ; iz += 5 ) {
		for ( int iy = 0; iy < TY; iy += 2 ) {
			for ( int ix = 0; ix < TX; ix += 3 ) {
				float corners[8][3];

				ClusterCorners( ix, iy, iz, TX, TY, TZ, NEAR_, FAR_, HX, HY,
					corners );

				for ( int i = 0; i < 8; i++ ) {
					check( SphereTouchesClusterBounds( corners, corners[i],
						0.0f ) == 1,
						"a cluster's own corner is outside its bounds" );
				}
			}
		}
	}
}

// THE ASSIGNMENT VISITS EVERY CLUSTER, AND THE GENEROSITY OF THE BOUNDS IS
// MEASURED RATHER THAN ASSUMED.
//
// One light per cluster, each at its own cluster's centre with a radius of a
// hundredth of a unit - a light that reaches nothing at all in world terms.
//
// The first claim is coverage: every cluster holds its own light. A sweep that
// skipped a row, or that indexed x and y the way ClusterIndex does not, fails
// this and passes anything a self-comparison could ask.
//
// The second is the one that makes the structure worth having. The bounds are
// the axis-aligned box of a cluster's corners, which is deliberately larger
// than the cluster, so neighbouring boxes OVERLAP and a light lands in more
// than one. The first version of this test asserted "exactly its own" and was
// wrong: it failed ninety times, and what it had found was the design rather
// than a defect. What can honestly be asserted is that the overlap is BOUNDED -
// measured, a point light lands in exactly TWO clusters of sixty, itself and
// one lateral neighbour whose far face is wider than its own near face.
//
// Three is the bar. Without it "put every light in every cluster" satisfies
// coverage perfectly and separates nothing, which is the whole point of the
// grid.
void testAssignVisitsEverything()
{
	printf( "  assignment covers the grid\n" );

	// A coarse grid, because this allocates a light per cluster and the point
	// is coverage rather than size.
	const int ax = 4, ay = 3, az = 5;
	const int total = ax * ay * az;

	static clusterLight_t lights[4 * 3 * 5];
	static unsigned char counts[4 * 3 * 5];
	static unsigned short indices[4 * 3 * 5 * CLUSTER_MAX_LIGHTS];

	for ( int iz = 0; iz < az; iz++ ) {
		for ( int iy = 0; iy < ay; iy++ ) {
			for ( int ix = 0; ix < ax; ix++ ) {
				const int at = ( iz * ay + iy ) * ax + ix;
				float corners[8][3];

				ClusterCorners( ix, iy, iz, ax, ay, az, NEAR_, FAR_, HX, HY,
					corners );

				float c[3] = { 0.0f, 0.0f, 0.0f };
				for ( int i = 0; i < 8; i++ ) {
					c[0] += corners[i][0] * 0.125f;
					c[1] += corners[i][1] * 0.125f;
					c[2] += corners[i][2] * 0.125f;
				}

				lights[at].origin[0] = c[0];
				lights[at].origin[1] = c[1];
				lights[at].origin[2] = c[2];
				lights[at].radius = 0.01f;
			}
		}
	}

	const int dropped = ClusterAssign( lights, total, ax, ay, az,
		NEAR_, FAR_, HX, HY, counts, indices );

	check( dropped == 0, "lights were dropped where none should have been" );

	for ( int at = 0; at < total; at++ ) {
		int mine = 0;

		for ( int i = 0; i < counts[at]; i++ ) {
			if ( indices[at * CLUSTER_MAX_LIGHTS + i] == (unsigned short)at ) {
				mine = 1;
			}
		}

		check( mine == 1, "a cluster does not hold the light at its own centre" );
		check( counts[at] <= 3,
			"a point light reaches more than three clusters, so the bounds have "
			"stopped separating anything" );
	}

	// AND FROM THE LIGHT'S SIDE, which is the number that matters for cost: how
	// many clusters one light is written into. Measured two of sixty.
	{
		static int per[4 * 3 * 5];

		for ( int i = 0; i < total; i++ ) {
			per[i] = 0;
		}
		for ( int at = 0; at < total; at++ ) {
			for ( int i = 0; i < counts[at]; i++ ) {
				per[indices[at * CLUSTER_MAX_LIGHTS + i]]++;
			}
		}
		for ( int i = 0; i < total; i++ ) {
			check( per[i] >= 1, "a light is in no cluster at all" );
			check( per[i] <= 3, "one point light is written into more than three clusters" );
		}
	}
}


// A LIGHT THAT REACHES NOTHING APPEARS NOWHERE, and the cap is respected.
//
// The first half is what stops the assignment from being "put every light in
// every cluster", which would pass the coverage check above perfectly. The
// second is the one behaviour that has to be counted rather than swallowed: a
// cluster past the cap drops lights, and a renderer that does that silently
// produces "the lights went out in the middle of a firefight" with nothing to
// confirm it.
void testAssignRejectsAndCaps()
{
	printf( "  assignment rejects and caps\n" );

	const int ax = 2, ay = 2, az = 2;
	const int total = ax * ay * az;

	static unsigned char counts[2 * 2 * 2];
	static unsigned short indices[2 * 2 * 2 * CLUSTER_MAX_LIGHTS];

	// One light far behind the eye, which no cluster of a forward frustum can
	// reach.
	{
		clusterLight_t away[1];

		away[0].origin[0] = -100000.0f;
		away[0].origin[1] = 0.0f;
		away[0].origin[2] = 0.0f;
		away[0].radius = 10.0f;

		const int dropped = ClusterAssign( away, 1, ax, ay, az,
			NEAR_, FAR_, HX, HY, counts, indices );

		check( dropped == 0, "a light nothing can see was counted as dropped" );

		for ( int at = 0; at < total; at++ ) {
			check( counts[at] == 0,
				"a light a hundred thousand units behind the eye is in a cluster" );
		}
	}

	// And more lights than the cap, all enormous, so every cluster overflows by
	// a known amount.
	{
		const int many = CLUSTER_MAX_LIGHTS + 5;
		static clusterLight_t big[CLUSTER_MAX_LIGHTS + 5];

		for ( int i = 0; i < many; i++ ) {
			big[i].origin[0] = 100.0f;
			big[i].origin[1] = 0.0f;
			big[i].origin[2] = 0.0f;
			big[i].radius = 1000000.0f;
		}

		const int dropped = ClusterAssign( big, many, ax, ay, az,
			NEAR_, FAR_, HX, HY, counts, indices );

		check( dropped == total * 5,
			"the overflow count is not the number of pairs that did not fit" );

		for ( int at = 0; at < total; at++ ) {
			check( counts[at] == CLUSTER_MAX_LIGHTS,
				"a cluster kept a different number of lights than the cap" );

			// AND THE ONES IT KEPT ARE THE FIRST ONES, in order, with no
			// duplicates and nothing past the array. An overflow that scribbled
			// would be caught here rather than by a sanitizer three commits
			// later.
			for ( int i = 0; i < CLUSTER_MAX_LIGHTS; i++ ) {
				check( indices[at * CLUSTER_MAX_LIGHTS + i] == (unsigned short)i,
					"the lights a full cluster kept are not the first ones in order" );
			}
		}
	}
}

// THE MASK SAYS THE SAME THING AS THE LIST, and that is the only claim worth
// making about it: it is a second spelling of an answer already checked above,
// so what has to be true is that the two agree.
//
// Not everywhere, and the exception is the point of having the mask at all: the
// index list caps at sixteen and the mask does not. So the two are asserted
// EQUAL where the list did not overflow, and the mask is asserted to be a
// SUPERSET where it did.
void testMaskAgreesWithList()
{
	printf( "  mask against list\n" );

	const int ax = 4, ay = 3, az = 5;
	const int total = ax * ay * az;

	static clusterLight_t lights[40];
	static unsigned char counts[4 * 3 * 5];
	static unsigned short indices[4 * 3 * 5 * CLUSTER_MAX_LIGHTS];
	static unsigned int masks[4 * 3 * 5];

	// Twenty lights at a spread of depths, offsets and sizes, so that some
	// clusters see none, some a few and some most of them.
	const int many = 20;

	for ( int i = 0; i < many; i++ ) {
		const float t = (float)i / (float)many;
		const float depth = NEAR_ * powf( FAR_ / NEAR_, t );

		lights[i].origin[0] = depth;
		lights[i].origin[1] = (float)( ( i % 5 ) - 2 ) * depth * 0.3f;
		lights[i].origin[2] = (float)( ( i % 3 ) - 1 ) * depth * 0.3f;
		lights[i].radius = depth * 0.25f;
	}

	ClusterAssign( lights, many, ax, ay, az, NEAR_, FAR_, HX, HY,
		counts, indices );
	ClusterAssignMask( lights, many, ax, ay, az, NEAR_, FAR_, HX, HY, masks );

	int anySet = 0, anyClear = 0;

	for ( int at = 0; at < total; at++ ) {
		unsigned int fromList = 0;

		for ( int i = 0; i < counts[at]; i++ ) {
			fromList |= ( 1u << indices[at * CLUSTER_MAX_LIGHTS + i] );
		}

		if ( counts[at] < CLUSTER_MAX_LIGHTS ) {
			check( masks[at] == fromList,
				"the mask and the list disagree about which lights reach a cluster" );
		} else {
			check( ( masks[at] & fromList ) == fromList,
				"the mask is missing a light the list found" );
		}

		if ( masks[at] != 0 ) anySet = 1;
		if ( masks[at] == 0 ) anyClear = 1;
	}

	// AND THE FIXTURE IS NOT DEGENERATE. Twenty lights that reached everything,
	// or nothing, would satisfy every comparison above without exercising the
	// arithmetic once.
	check( anySet == 1, "no cluster sees any light, so nothing was compared" );
	check( anyClear == 1, "every cluster sees a light, so nothing was compared" );

	// A LIGHT PAST THE THIRTY-SECOND HAS NO BIT TO LIVE IN, and the test for it
	// has to be built so that a wrapped shift is VISIBLE.
	//
	// The first version handed it forty lights that all reached everything and
	// asserted the mask came back with all thirty-two bits set. Removing the
	// clamp left that green, and the mutation run is what said so: on x86 a
	// shift count is taken modulo the word, so light thirty-two sets bit zero -
	// a bit the first thirty-two lights had already set. The check could not
	// see the wrap because the wrap landed where the answer already was.
	//
	// So the first thirty-two reach NOTHING and the last eight reach
	// everything. Clamped, the answer is nought. Unclamped, lights thirty-two
	// through thirty-nine wrap onto bits nought through seven and the mask
	// comes back 0x000000FF.
	{
		static clusterLight_t crowd[40];

		for ( int i = 0; i < 40; i++ ) {
			if ( i < 32 ) {
				crowd[i].origin[0] = -100000.0f;
				crowd[i].origin[1] = 0.0f;
				crowd[i].origin[2] = 0.0f;
				crowd[i].radius = 1.0f;
			} else {
				crowd[i].origin[0] = 100.0f;
				crowd[i].origin[1] = 0.0f;
				crowd[i].origin[2] = 0.0f;
				crowd[i].radius = 1000000.0f;
			}
		}

		ClusterAssignMask( crowd, 40, ax, ay, az, NEAR_, FAR_, HX, HY, masks );

		for ( int at = 0; at < total; at++ ) {
			check( masks[at] == 0u,
				"a light past the thirty-second reached a cluster, so its bit "
				"wrapped onto somebody else's" );
		}
	}

	// And the mirror of it: thirty-two lights that all reach everything set
	// every bit and no more. Without this the clamp could be a return.
	{
		static clusterLight_t full[32];

		for ( int i = 0; i < 32; i++ ) {
			full[i].origin[0] = 100.0f;
			full[i].origin[1] = 0.0f;
			full[i].origin[2] = 0.0f;
			full[i].radius = 1000000.0f;
		}

		ClusterAssignMask( full, 32, ax, ay, az, NEAR_, FAR_, HX, HY, masks );

		for ( int at = 0; at < total; at++ ) {
			check( masks[at] == 0xFFFFFFFFu,
				"thirty-two lights that all reach everything did not set every bit" );
		}
	}
}

} // namespace

// THE FAST BOUNDS AGAINST THE SLOW ONES, on every cluster of a grid.
//
// ClusterBoundsAt exists because ClusterCorners cost 1.4 ms a frame - two pow()
// calls per cluster, paid whether the scene had any lights in it or none. It is
// a different SPELLING of the same box and not a different box, and that is a
// claim, so it is checked here rather than asserted in a comment: same mins,
// same maxs, every tile, every slice, and the same yes-or-no for a sphere.
void testFastBoundsAgreeWithCorners()
{
	printf( "  the hoisted bounds against the corners\n" );

	const int TX = 16, TY = 9, TZ = 16;
	const float zNear = 4.0f, zFar = 7150.0f;
	const float halfX = 1.1f, halfY = 0.63f;

	for ( int iz = 0; iz < TZ; iz++ ) {
		const float z0 = ClusterSliceNear( iz, zNear, zFar, TZ );
		const float z1 = ClusterSliceNear( iz + 1, zNear, zFar, TZ );

		for ( int iy = 0; iy < TY; iy++ ) {
			for ( int ix = 0; ix < TX; ix++ ) {
				float corners[8][3];
				float cmins[3], cmaxs[3];
				float fmins[3], fmaxs[3];

				ClusterCorners( ix, iy, iz, TX, TY, TZ, zNear, zFar,
					halfX, halfY, corners );

				for ( int j = 0; j < 3; j++ ) {
					cmins[j] = cmaxs[j] = corners[0][j];
				}
				for ( int c = 1; c < 8; c++ ) {
					for ( int j = 0; j < 3; j++ ) {
						if ( corners[c][j] < cmins[j] ) cmins[j] = corners[c][j];
						if ( corners[c][j] > cmaxs[j] ) cmaxs[j] = corners[c][j];
					}
				}

				ClusterBoundsAt( ix, iy, TX, TY, z0, z1, halfX, halfY,
					fmins, fmaxs );

				for ( int j = 0; j < 3; j++ ) {
					char what[96];

					snprintf( what, sizeof( what ), "min %i at %i,%i,%i", j, ix, iy, iz );
					checkNear( fmins[j], cmins[j], 0.001f, what );

					snprintf( what, sizeof( what ), "max %i at %i,%i,%i", j, ix, iy, iz );
					checkNear( fmaxs[j], cmaxs[j], 0.001f, what );
				}

				// And the answer they are asked for, not just the numbers they
				// hold. A box that agreed to a thousandth and disagreed about a
				// sphere on the boundary would be a defect this missed.
				{
					static const float probes[6][4] = {
						{   0.0f,    0.0f,   0.0f, 100.0f },
						{ 160.0f,    0.0f,  40.0f, 256.0f },
						{ 500.0f,  200.0f, -50.0f,  64.0f },
						{  10.0f,   -5.0f,   3.0f,   1.0f },
						{ 2000.0f, 900.0f, 400.0f, 700.0f },
						{  50.0f,   50.0f,  50.0f,   0.0f },
					};

					for ( int pI = 0; pI < 6; pI++ ) {
						float centre[3] = { probes[pI][0], probes[pI][1], probes[pI][2] };
						const float r = probes[pI][3];
						char what[96];

						snprintf( what, sizeof( what ), "sphere %i at %i,%i,%i",
							pI, ix, iy, iz );
						check(
							SphereTouchesBounds( fmins, fmaxs, centre, r )
								== SphereTouchesClusterBounds( corners, centre, r ),
							what );
					}
				}
			}
		}
	}
}


// No lights means no bits, and it must not cost a grid to say so.
void testEmptyMask()
{
	printf( "  a grid with no lights in it\n" );

	const int TX = 4, TY = 3, TZ = 2;
	unsigned int masks[4 * 3 * 2];
	clusterLight_t lights[1];

	for ( int i = 0; i < TX * TY * TZ; i++ ) {
		masks[i] = 0xDEADBEEFu;
	}

	ClusterAssignMask( lights, 0, TX, TY, TZ, 4.0f, 4000.0f, 1.0f, 0.6f, masks );

	for ( int i = 0; i < TX * TY * TZ; i++ ) {
		check( masks[i] == 0u, "no lights, no bits" );
	}
}


int main( void )
{
	printf( "cluster grid\n" );

	testSlicesTile();
	testClamped();
	testRoundTrip();
	testCoverage();
	testSphere();
	testBoundsContainCluster();
	testAssignVisitsEverything();
	testAssignRejectsAndCaps();
	testMaskAgreesWithList();
	testFastBoundsAgreeWithCorners();
	testEmptyMask();

	printf( "%d check(s), %d failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
