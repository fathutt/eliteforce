/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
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

#include "../src/render/vulkan/tr_sun_shadow.h"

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

// THE SPLITS TILE THE RANGE, AND EACH ONE IS BIGGER THAN THE LAST.
//
// Three claims, and the third is the one that catches a wrong blend: a scheme
// that is monotonic and covers the range can still put three of four cascades
// in the first hundredth of the view, which is what pure logarithm does. Every
// cascade being at least as deep as the one before it is what "the near
// cascade is the small one" actually means.
void testSplits()
{
	static const float lambdas[3] = { 0.0f, 0.5f, 1.0f };
	float	out[9];
	int		li, i;

	printf( "  splits\n" );

	for ( li = 0; li < 3; li++ ) {
		for ( int count = 1; count <= 8; count++ ) {
			SunShadowSplits( 4.0f, 4000.0f, count, lambdas[li], out );

			checkNear( out[0], 4.0f, 0.001f, "the first split is not the near plane" );
			checkNear( out[count], 4000.0f, 0.001f, "the last split is not the far plane" );

			for ( i = 0; i < count; i++ ) {
				check( out[i + 1] > out[i], "the splits do not increase" );
			}

			for ( i = 1; i < count; i++ ) {
				const float prev = out[i] - out[i - 1];
				const float here = out[i + 1] - out[i];

				// A thousandth of slack: the uniform end of the blend makes
				// every cascade the same depth, and equal is not smaller.
				check( here >= prev * 0.999f,
					"a cascade is shallower than the one in front of it" );
			}
		}
	}

	// AND THE TWO ENDS OF THE BLEND ARE THE TWO SCHEMES THEMSELVES.
	//
	// Without this, lambda could be ignored entirely and everything above would
	// still pass: uniform splits are monotonic and cover the range.
	SunShadowSplits( 4.0f, 4000.0f, 4, 0.0f, out );
	checkNear( out[1], 1003.0f, 0.5f, "lambda 0 is not the uniform split" );
	checkNear( out[2], 2002.0f, 0.5f, "lambda 0 is not the uniform split" );

	SunShadowSplits( 4.0f, 4000.0f, 4, 1.0f, out );
	checkNear( out[1], 4.0f * powf( 1000.0f, 0.25f ), 0.5f,
		"lambda 1 is not the logarithmic split" );
	checkNear( out[2], 4.0f * powf( 1000.0f, 0.50f ), 0.5f,
		"lambda 1 is not the logarithmic split" );

	// A blend of the two lies between them, at every cut. This is what makes
	// lambda a dial rather than a switch.
	{
		float lo[9], mid[9], hi[9];

		SunShadowSplits( 4.0f, 4000.0f, 4, 0.0f, lo );
		SunShadowSplits( 4.0f, 4000.0f, 4, 0.5f, mid );
		SunShadowSplits( 4.0f, 4000.0f, 4, 1.0f, hi );

		for ( i = 1; i < 4; i++ ) {
			check( mid[i] < lo[i] && mid[i] > hi[i],
				"a blended split is not between the two schemes it blends" );
		}
	}
}

// THE SLICES TILE THE FRUSTUM, WITH NO BAND BETWEEN THEM.
//
// Corner k of one slice's far face has to be corner k of the next slice's near
// face, to the float. If it is not, there is a shell of the world that no
// cascade covers: a band across the floor at a fixed distance from the camera,
// with no shadows in it, that moves when the player walks. That is very hard to
// see as a gap and very easy to read as "the shadows flicker".
//
// It is also what catches the fov being applied to the wrong axis, which is
// otherwise invisible on a square window and subtle on any other.
void testSliceCorners()
{
	const float origin[3] = { 120.0f, -40.0f, 65.0f };
	float	forward[3] = { 0.6f, 0.8f, 0.0f };
	float	left[3] = { -0.8f, 0.6f, 0.0f };
	float	up[3] = { 0.0f, 0.0f, 1.0f };
	float	splits[5];
	float	a[8][3], b[8][3];
	int		c, i, j;

	printf( "  slice corners\n" );

	SunShadowSplits( 4.0f, 4000.0f, 4, 0.5f, splits );

	for ( c = 0; c + 1 < 4; c++ ) {
		SunShadowSliceCorners( origin, forward, left, up, 90.0f, 73.74f,
			splits[c], splits[c + 1], a );
		SunShadowSliceCorners( origin, forward, left, up, 90.0f, 73.74f,
			splits[c + 1], splits[c + 2], b );

		for ( i = 0; i < 4; i++ ) {
			for ( j = 0; j < 3; j++ ) {
				checkNear( a[4 + i][j], b[i][j], 0.01f,
					"one cascade's far face is not the next one's near face" );
			}
		}
	}

	// The near face sits at the near distance along forward, and the far face
	// at the far one. Measured as a projection onto forward, which is the only
	// thing that survives the camera being turned.
	SunShadowSliceCorners( origin, forward, left, up, 90.0f, 73.74f,
		100.0f, 900.0f, a );

	for ( i = 0; i < 8; i++ ) {
		const float dx = a[i][0] - origin[0];
		const float dy = a[i][1] - origin[1];
		const float dz = a[i][2] - origin[2];
		const float along = dx * forward[0] + dy * forward[1] + dz * forward[2];

		checkNear( along, ( i < 4 ) ? 100.0f : 900.0f, 0.01f,
			"a corner is not on the face it belongs to" );
	}

	// AND THE FIELD OF VIEW IS THE ANGLE IT SAYS IT IS. At ninety degrees the
	// half-width equals the distance, which is the one value of the tangent
	// anybody can check by eye - and it is on the LEFT axis, not the up one.
	{
		const float dx = a[0][0] - origin[0];
		const float dy = a[0][1] - origin[1];
		const float dz = a[0][2] - origin[2];

		checkNear( fabsf( dx * left[0] + dy * left[1] + dz * left[2] ),
			100.0f, 0.01f, "ninety degrees across is not one distance wide" );
		checkNear( fabsf( dx * up[0] + dy * up[1] + dz * up[2] ),
			100.0f * tanf( 73.74f * 0.5f * 3.14159265358979323846f / 180.0f ),
			0.5f, "the vertical field of view is not the one asked for" );
	}

	// EVERY CORNER OF EVERY CASCADE LANDS INSIDE THE VOLUME FITTED TO IT, at
	// sun angles all round the compass. testCornersInside asks this of a
	// hand-written frustum; this asks it of the ones the renderer will
	// actually pass, which are longer and thinner and are the shape that
	// breaks a fit that was tuned on a cube.
	for ( c = 0; c < 4; c++ ) {
		for ( int az = 0; az < 360; az += 30 ) {
			for ( int el = 5; el <= 85; el += 20 ) {
				float sun[3], view[16], proj[16], clip[4];

				sunFromAngles( (float)az, (float)el, sun );
				SunShadowSliceCorners( origin, forward, left, up, 90.0f, 73.74f,
					splits[c], splits[c + 1], a );
				SunShadowFit( a, sun, 1024, 64.0f, 0, view, proj, 0, 0 );

				for ( i = 0; i < 8; i++ ) {
					project( view, proj, a[i], clip );

					check( clip[0] >= -1.001f && clip[0] <= 1.001f,
						"a cascade corner is off the side of its own shadow map" );
					check( clip[1] >= -1.001f && clip[1] <= 1.001f,
						"a cascade corner is off the top of its own shadow map" );
					check( clip[2] >= -0.001f && clip[2] <= 1.001f,
						"a cascade corner is outside its own depth range" );
				}
			}
		}
	}
}

void testShadowCubeFaceMask()
{
	const float origin[3] = { 10.0f, -20.0f, 30.0f };

	// Strictly inside each of the 6 faces -> exact single bit.
	const float boxes[6][2][3] = {
		{ {  60.0f, -30.0f,  20.0f }, {  80.0f, -10.0f,  40.0f } }, // +X
		{ { -80.0f, -30.0f,  20.0f }, { -60.0f, -10.0f,  40.0f } }, // -X
		{ {   0.0f,  40.0f,  20.0f }, {  20.0f,  60.0f,  40.0f } }, // +Y
		{ {   0.0f, -90.0f,  20.0f }, {  20.0f, -70.0f,  40.0f } }, // -Y
		{ {   0.0f, -30.0f,  90.0f }, {  20.0f, -10.0f, 110.0f } }, // +Z
		{ {   0.0f, -30.0f, -60.0f }, {  20.0f, -10.0f, -40.0f } }, // -Z
	};
	for ( int f = 0; f < 6; f++ ) {
		const unsigned char m = ShadowCubeFaceMask( origin, boxes[f][0], boxes[f][1] );
		check( m == (unsigned char)(1u << f), "box strictly in one face sets only that face bit" );
	}

	// Box containing the light -> all 6 faces.
	const float aroundMin[3] = { 0.0f, -30.0f, 20.0f };
	const float aroundMax[3] = { 20.0f, -10.0f, 40.0f };
	check( ShadowCubeFaceMask( origin, aroundMin, aroundMax ) == 0x3Fu,
		"box enclosing light touches all 6 faces" );

	// Box straddling (+X, +Y, +Z) corner -> exactly those 3 faces.
	const float cornerMin[3] = { 90.0f,  60.0f, 110.0f };
	const float cornerMax[3] = { 130.0f, 100.0f, 150.0f };
	check( ShadowCubeFaceMask( origin, cornerMin, cornerMax ) == ( (1u << 0) | (1u << 2) | (1u << 4) ),
		"box straddling +X/+Y/+Z octant diagonal touches exactly those 3 faces" );

	// Exhaustive conservatism check: sample deterministic grid of boxes and points,
	// verify every point's dominant face bit is present in ShadowCubeFaceMask.
	unsigned int seed = 0x13579BDFu;
	auto nextF = [&seed]() -> float {
		seed = seed * 1664525u + 1013904223u;
		return ( (float)( (seed >> 8) & 0xFFFFu ) / 65535.0f ) * 200.0f - 100.0f;
	};
	int totalBits = 0;
	for ( int b = 0; b < 500; b++ ) {
		float mn[3], mx[3];
		for ( int a = 0; a < 3; a++ ) {
			const float c = nextF();
			const float h = 2.0f + fabsf( nextF() ) * 0.25f;
			mn[a] = origin[a] + c - h;
			mx[a] = origin[a] + c + h;
		}
		const unsigned char mask = ShadowCubeFaceMask( origin, mn, mx );
		for ( int f = 0; f < 6; f++ ) {
			if ( mask & (1u << f) ) totalBits++;
		}
		for ( int s = 0; s < 20; s++ ) {
			float p[3];
			for ( int a = 0; a < 3; a++ ) {
				seed = seed * 1664525u + 1013904223u;
				const float t = (float)( (seed >> 8) & 0xFFFFu ) / 65535.0f;
				p[a] = mn[a] + (mx[a] - mn[a]) * t - origin[a];
			}
			const float ax = fabsf( p[0] ), ay = fabsf( p[1] ), az = fabsf( p[2] );
			int face;
			if ( ax >= ay && ax >= az ) face = (p[0] >= 0.0f) ? 0 : 1;
			else if ( ay >= ax && ay >= az ) face = (p[1] >= 0.0f) ? 2 : 3;
			else face = (p[2] >= 0.0f) ? 4 : 5;
			check( ( mask & (1u << face) ) != 0, "ShadowCubeFaceMask missed a point's actual face" );
		}
	}
	// Average active faces per random box should be well below 6 (typically ~1.6-2.5).
	check( totalBits < 500 * 3, "ShadowCubeFaceMask must meaningfully cull faces" );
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
	testSplits();
	testSliceCorners();
	testShadowCubeFaceMask();

	printf( "%d check(s), %d failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
