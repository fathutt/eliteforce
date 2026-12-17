/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// FX-04 unit tests: camera-only motion blur matrix inversion, reprojection,
// and cut-reset history handling.

#include "render/vulkan/tr_motion_blur.h"

#include <cmath>
#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL line %d: %s\n", __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

static void MakeTranslate( float tx, float ty, float tz, float out[16] ) {
	for ( int i = 0; i < 16; ++i ) out[i] = 0.0f;
	out[0] = out[5] = out[10] = out[15] = 1.0f;
	out[12] = tx; out[13] = ty; out[14] = tz;
}

int main() {
	using namespace df3::motion_blur;

	// 1. InvertMat4 * M == Identity on a non-trivial translation + scale matrix.
	{
		float m[16], inv[16], prod[16];
		MakeTranslate( 3.0f, -5.0f, 12.0f, m );
		m[0] = 2.0f; m[5] = -1.5f; m[10] = 0.25f;
		CHECK( InvertMat4( m, inv ) );
		MultiplyMat4( m, inv, prod );
		for ( int c = 0; c < 4; ++c ) {
			for ( int r = 0; r < 4; ++r ) {
				const float expected = ( c == r ) ? 1.0f : 0.0f;
				CHECK( std::fabs( prod[c * 4 + r] - expected ) < 1e-5f );
			}
		}

		// Singular matrix returns false.
		float zero[16] = {};
		CHECK( !InvertMat4( zero, inv ) );
	}

	// 2. First frame and camera cuts suppress blur; steady camera gives Identity currToPrev.
	{
		float vpA[16], vpB[16];
		MakeTranslate( 0.0f, 0.0f, 0.0f, vpA );
		MakeTranslate( 0.1f, 0.0f, 0.0f, vpB );

		History hist;
		PushData pd{};

		// First frame: records history, returns false (no blur).
		CHECK( !BuildPushData( vpA, hist, false, 1.0f, pd ) );
		CHECK( hist.valid );

		// Second frame with identical camera: currToPrev == Identity.
		CHECK( BuildPushData( vpA, hist, false, 1.0f, pd ) );
		CHECK( std::fabs( pd.currToPrev[0] - 1.0f ) < 1e-5f );
		CHECK( std::fabs( pd.currToPrev[12] ) < 1e-5f );

		// Third frame with translated camera: non-zero reprojection delta.
		CHECK( BuildPushData( vpB, hist, false, 1.0f, pd ) );
		CHECK( std::fabs( pd.currToPrev[12] + 0.1f ) < 1e-5f );
		CHECK( pd.maxRadiusUV <= 0.03f );

		// Hard editorial cut (RDF_CAMERA_CUT): suppresses blur for the cut frame.
		CHECK( !BuildPushData( vpA, hist, true, 1.0f, pd ) );

		// Strength 0 disables blur.
		CHECK( !BuildPushData( vpB, hist, false, 0.0f, pd ) );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "motion_blur_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
