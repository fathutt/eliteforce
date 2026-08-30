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

} // namespace

int main( void )
{
	printf( "cluster grid\n" );

	testSlicesTile();
	testClamped();
	testRoundTrip();
	testCoverage();
	testSphere();
	testBoundsContainCluster();

	printf( "%d check(s), %d failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
