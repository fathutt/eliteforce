/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The sun's shadow volume, checked as arithmetic.
//
// A cascaded shadow map is five claims about a matrix and one about a picture,
// and only the last of them needs a renderer. The five are: the sun's basis is
// orthonormal and looks at the scene rather than at itself; every corner of the
// camera's frustum slice lands inside the volume; the projection is
// orthographic, so moving along the sun's own direction does not move anything
// sideways; depth increases away from the sun; and the volume moves in whole
// texels or not at all.
//
// Each is cheap here and expensive in a frame. A volume that misses a corner
// drops shadows off the edge of the map along a line across the floor. One that
// follows the camera continuously makes every shadow edge crawl at walking pace
// - the defect people describe as the shadows swimming, and very hard to
// attribute by looking. A projection that is quietly perspective puts the
// occluder and the surface it shades on different texels, so the comparison is
// between two unrelated depths and the shadows are simply wrong everywhere.
//
// Five mutations, all caught: a bounding box instead of a sphere (133
// failures), no snap (199), a perspective projection (480), a sun looking at
// itself (5), and no setback for the eye (122).
//
// No renderer, no window, no graphics card, no map. Float arithmetic.

#include "../code/rd-vulkan/tr_sun_shadow.h"

#include <cstdio>
#include <cmath>
#include <cstdlib>

namespace
{

int g_failures = 0;
int g_checks = 0;

void check( bool ok, const char *what )
{
	g_checks++;
	if ( !ok ) {
		g_failures++;
		printf( "  FAIL: %s\n", what );
	}
}

void checkNear( float got, float want, float tol, const char *what )
{
	g_checks++;
	if ( !( fabsf( got - want ) <= tol ) ) {
		g_failures++;
		printf( "  FAIL: %s: got %.6f, wanted %.6f +/- %.6f\n",
			what, got, want, tol );
	}
}

// A point through view then projection. No divide by w: that is the assertion
// this whole file is built around, and doing it here would hide a projection
// that had quietly become a perspective one.
void project( const float view[16], const float proj[16], const float p[3],
	float out[4] )
{
	float	v[4];
	int		i;

	for ( i = 0; i < 4; i++ ) {
		v[i] = view[0 * 4 + i] * p[0] + view[1 * 4 + i] * p[1] +
			view[2 * 4 + i] * p[2] + view[3 * 4 + i];
	}

	for ( i = 0; i < 4; i++ ) {
		out[i] = proj[0 * 4 + i] * v[0] + proj[1 * 4 + i] * v[1] +
			proj[2 * 4 + i] * v[2] + proj[3 * 4 + i] * v[3];
	}
}

// Eight corners of something frustum-shaped, in the engine's axes: looking
// along +X from the origin, near face 100 units out and 60 across, far face 900
// units out and 400 across. The numbers are not special; the shape is - a slice
// of a camera frustum is a truncated pyramid and its corners are not
// symmetrical about its own centre, which is what makes the sphere fit worth
// checking rather than assuming.
void sampleCorners( float out[8][3], const float offset[3] )
{
	static const float base[8][3] = {
		{ 100.0f, -30.0f, -30.0f }, { 100.0f,  30.0f, -30.0f },
		{ 100.0f,  30.0f,  30.0f }, { 100.0f, -30.0f,  30.0f },
		{ 900.0f, -200.0f, -200.0f }, { 900.0f,  200.0f, -200.0f },
		{ 900.0f,  200.0f,  200.0f }, { 900.0f, -200.0f,  200.0f },
	};
	int i;

	for ( i = 0; i < 8; i++ ) {
		out[i][0] = base[i][0] + offset[0];
		out[i][1] = base[i][1] + offset[1];
		out[i][2] = base[i][2] + offset[2];
	}
}

// q3map_sun's own convention: azimuth and elevation in degrees, pointing
// TOWARDS the sun. Written the same way tr_shader.cpp writes it so that a
// change to one is visibly a change to the other.
void sunFromAngles( float azimuth, float elevation, float out[3] )
{
	const float a = azimuth / 180.0f * 3.14159265358979323846f;
	const float b = elevation / 180.0f * 3.14159265358979323846f;

	out[0] = cosf( a ) * cosf( b );
	out[1] = sinf( a ) * cosf( b );
	out[2] = sinf( b );
}

// EVERY CORNER IS INSIDE, which is the claim the whole thing exists to make.
//
// A corner outside the volume is geometry with no depth written for it, and
// what that looks like in a frame is a shadow that stops at a line across the
// floor. Checked over a spread of sun angles because the volume is fitted in
// the sun's basis and a fit that is right for one direction can be wrong for
// another: the first version of the basis flipped as the sun crossed +Z and
// nothing here noticed until the elevations went past eighty.
void testCornersInside()
{
	static const float azimuths[] = { 0.0f, 37.0f, 90.0f, 180.0f, 271.0f, 359.0f };
	static const float elevations[] = { 5.0f, 30.0f, 45.0f, 70.0f, 89.0f };
	const float zero[3] = { 0.0f, 0.0f, 0.0f };
	float corners[8][3];
	unsigned a, e;
	int i, r;

	sampleCorners( corners, zero );

	for ( r = 0; r < 2; r++ ) {
		for ( a = 0; a < sizeof( azimuths ) / sizeof( azimuths[0] ); a++ ) {
			for ( e = 0; e < sizeof( elevations ) / sizeof( elevations[0] ); e++ ) {
				float sun[3], view[16], proj[16], centre[3], radius;

				sunFromAngles( azimuths[a], elevations[e], sun );
				SunShadowFit( corners, sun, 1024, 500.0f, r,
					view, proj, centre, &radius );

				for ( i = 0; i < 8; i++ ) {
					float c[4];

					project( view, proj, corners[i], c );

					check( c[0] >= -1.0001f && c[0] <= 1.0001f,
						"a frustum corner is outside the volume across" );
					check( c[1] >= -1.0001f && c[1] <= 1.0001f,
						"a frustum corner is outside the volume up" );
					check( c[2] >= -0.0001f && c[2] <= 1.0001f,
						"a frustum corner is outside the volume in depth" );
					checkNear( c[3], 1.0f, 0.0001f,
						"w is not one, so the projection is not orthographic" );
				}
			}
		}
	}
}

// ORTHOGRAPHIC MEANS THE SIDEWAYS POSITION DOES NOT DEPEND ON THE DISTANCE.
//
// Two points on the same ray from the sun have to land on the same texel, and
// that is not a nicety: it is the definition of the shadow lookup. If the
// projection were perspective the occluder and the surface it shades would fall
// on different texels and the comparison would be between two unrelated depths.
void testOrthographic()
{
	const float zero[3] = { 0.0f, 0.0f, 0.0f };
	float corners[8][3], sun[3], view[16], proj[16];
	float a[3], b[3], ca[4], cb[4];
	int i;

	sampleCorners( corners, zero );
	sunFromAngles( 30.0f, 40.0f, sun );
	SunShadowFit( corners, sun, 1024, 500.0f, 1, view, proj, 0, 0 );

	a[0] = 400.0f; a[1] = 20.0f; a[2] = -10.0f;
	for ( i = 0; i < 3; i++ ) {
		b[i] = a[i] + sun[i] * 120.0f;
	}

	project( view, proj, a, ca );
	project( view, proj, b, cb );

	checkNear( cb[0], ca[0], 0.0005f, "moving towards the sun moved the point across" );
	checkNear( cb[1], ca[1], 0.0005f, "moving towards the sun moved the point up" );
	check( fabsf( cb[2] - ca[2] ) > 0.001f,
		"moving towards the sun did not change the depth at all" );
}

// DEPTH GOES ONE WAY, and which way is the renderer's choice rather than a fact
// about suns - so both conventions are checked rather than one being assumed.
void testDepthDirection()
{
	const float zero[3] = { 0.0f, 0.0f, 0.0f };
	float corners[8][3], sun[3], view[16], proj[16];
	float near_[3], far_[3], cn[4], cf[4];
	int i, r;

	sampleCorners( corners, zero );
	sunFromAngles( 210.0f, 55.0f, sun );

	for ( r = 0; r < 2; r++ ) {
		SunShadowFit( corners, sun, 1024, 500.0f, r, view, proj, 0, 0 );

		near_[0] = 500.0f; near_[1] = 0.0f; near_[2] = 0.0f;
		for ( i = 0; i < 3; i++ ) {
			far_[i] = near_[i] - sun[i] * 200.0f;
		}

		project( view, proj, near_, cn );
		project( view, proj, far_, cf );

		if ( r ) {
			check( cf[2] < cn[2],
				"with reversed depth, further from the sun is not a smaller value" );
		} else {
			check( cf[2] > cn[2],
				"with ordinary depth, further from the sun is not a larger value" );
		}
	}
}

// THE VOLUME DOES NOT CHANGE SHAPE WHEN THE CAMERA TURNS.
//
// This is the reason the fit is a sphere and not a bounding box. Rotate the
// same eight corners about their own centre - which is exactly what turning on
// the spot does to them - and a box fit changes size every frame, so every
// texel covers a different amount of world and every shadow edge crawls. A
// sphere does not care.
void testRotationStable()
{
	const float zero[3] = { 0.0f, 0.0f, 0.0f };
	float corners[8][3], turned[8][3], sun[3];
	float view[16], proj[16], centre0[3], centre1[3], r0, r1;
	float mid[3] = { 0.0f, 0.0f, 0.0f };
	const float angle = 0.7f;
	int i;

	sampleCorners( corners, zero );
	sunFromAngles( 15.0f, 35.0f, sun );

	for ( i = 0; i < 8; i++ ) {
		mid[0] += corners[i][0] * 0.125f;
		mid[1] += corners[i][1] * 0.125f;
		mid[2] += corners[i][2] * 0.125f;
	}

	for ( i = 0; i < 8; i++ ) {
		const float dx = corners[i][0] - mid[0];
		const float dy = corners[i][1] - mid[1];

		turned[i][0] = mid[0] + dx * cosf( angle ) - dy * sinf( angle );
		turned[i][1] = mid[1] + dx * sinf( angle ) + dy * cosf( angle );
		turned[i][2] = corners[i][2];
	}

	SunShadowFit( corners, sun, 1024, 500.0f, 1, view, proj, centre0, &r0 );
	SunShadowFit( turned, sun, 1024, 500.0f, 1, view, proj, centre1, &r1 );

	checkNear( r1, r0, 0.01f, "turning the camera changed the size of the volume" );
}

// AND IT MOVES IN WHOLE TEXELS OR NOT AT ALL.
//
// This is the reason the centre is rounded, and the first version of this test
// asked for the wrong thing. It asked that a step of a tenth of a texel leave
// the matrix untouched, and that is not what a snap promises: a tenth of a texel
// can cross a rounding boundary, and there the volume jumps - by exactly one
// texel, which is the quantum the shadow map has anyway. The test failed and the
// code was right, which is the better half of that outcome and is why it is
// written down rather than quietly corrected.
//
// What a snap actually promises is that the volume's position is always a whole
// number of texels from where it was. Continuous following is the defect: it
// re-samples the same geometry onto a grid shifted by a fraction of a texel
// every frame, and the edge of every shadow crawls at walking pace - the thing
// people describe as the shadows swimming, and very hard to attribute by
// looking.
//
// So: walk a hundred tenth-of-a-texel steps and require every displacement, in
// the sun's own two across-axes, to be an integer number of texels. And require
// that the walk does move the volume, or the snap has become a freeze - which
// would look like shadows working perfectly at the spawn point and nowhere
// else.
void testTexelSnap()
{
	float corners[8][3], moved[8][3], sun[3];
	float view[16], proj[16], centre0[3], centre[3], r0, r;
	float f[3], l[3], u[3];
	const float zero[3] = { 0.0f, 0.0f, 0.0f };
	float step[3], texel, spread = 0.0f;
	int i, n;

	sampleCorners( corners, zero );
	sunFromAngles( 70.0f, 25.0f, sun );
	SunShadowBasis( sun, f, l, u );
	SunShadowFit( corners, sun, 256, 500.0f, 1, view, proj, centre0, &r0 );

	texel = ( 2.0f * r0 ) / 256.0f;

	for ( n = 1; n <= 100; n++ ) {
		float d[3], across, upward;

		step[0] = texel * 0.1f * (float)n;
		step[1] = texel * 0.07f * (float)n;
		step[2] = 0.0f;
		sampleCorners( moved, step );
		SunShadowFit( moved, sun, 256, 500.0f, 1, view, proj, centre, &r );

		checkNear( r, r0, 0.01f, "walking changed the size of the volume" );

		for ( i = 0; i < 3; i++ ) {
			d[i] = centre[i] - centre0[i];
		}

		across = d[0] * l[0] + d[1] * l[1] + d[2] * l[2];
		upward = d[0] * u[0] + d[1] * u[1] + d[2] * u[2];

		checkNear( ( across / texel ) - floorf( across / texel + 0.5f ), 0.0f, 0.002f,
			"the volume moved across by a fraction of a texel" );
		checkNear( ( upward / texel ) - floorf( upward / texel + 0.5f ), 0.0f, 0.002f,
			"the volume moved up by a fraction of a texel" );

		if ( fabsf( across ) + fabsf( upward ) > spread ) {
			spread = fabsf( across ) + fabsf( upward );
		}
	}

	check( spread > texel * 4.0f,
		"a hundred tenth-of-a-texel steps did not move the volume, so the snap "
		"is a freeze" );
}

// The basis stays orthonormal wherever the sun is, including straight overhead
// where the seed has to change. A basis that quietly stops being orthonormal
// does not fail loudly - it skews the shadow map, which reads as shadows that
// are the wrong shape.
void testBasisOrthonormal()
{
	static const float elevations[] = { 0.0f, 1.0f, 44.0f, 89.0f, 89.9f, 90.0f, -90.0f };
	unsigned e;

	for ( e = 0; e < sizeof( elevations ) / sizeof( elevations[0] ); e++ ) {
		float sun[3], f[3], l[3], u[3];

		sunFromAngles( 23.0f, elevations[e], sun );
		SunShadowBasis( sun, f, l, u );

		checkNear( f[0] * f[0] + f[1] * f[1] + f[2] * f[2], 1.0f, 0.001f, "forward is not unit" );
		checkNear( l[0] * l[0] + l[1] * l[1] + l[2] * l[2], 1.0f, 0.001f, "left is not unit" );
		checkNear( u[0] * u[0] + u[1] * u[1] + u[2] * u[2], 1.0f, 0.001f, "up is not unit" );
		checkNear( f[0] * l[0] + f[1] * l[1] + f[2] * l[2], 0.0f, 0.001f, "forward and left are not square" );
		checkNear( f[0] * u[0] + f[1] * u[1] + f[2] * u[2], 0.0f, 0.001f, "forward and up are not square" );
		checkNear( l[0] * u[0] + l[1] * u[1] + l[2] * u[2], 0.0f, 0.001f, "left and up are not square" );

		// And it looks AT the scene, not at the sun: forward is the negation of
		// the direction the engine stores, which is the one thing about this
		// convention that is easy to write backwards and impossible to see.
		checkNear( f[0] * sun[0] + f[1] * sun[1] + f[2] * sun[2], -1.0f, 0.001f,
			"the sun is not looking along the negation of its own direction" );
	}
}

} // namespace

int main( void )
{
	printf( "sun shadow volume\n" );

	testBasisOrthonormal();
	testCornersInside();
	testOrthographic();
	testDepthDirection();
	testRotationStable();
	testTexelSnap();

	printf( "%d check(s), %d failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
