/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// VOL-27 unit tests: sun godrays push-constant packing, Henyey-Greenstein phase
// visibility floor, and 64x64 tiled blue-noise uniformity.

#include "render/vulkan/tr_godrays.h"

#include <cmath>
#include <cstdio>
#include <vector>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL line %d: %s\n", __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

int main() {
	using namespace df3::godrays;

	// 1. Phase function: strong Mie forward scatter towards sun, zero milky
	//    washout when facing away from the sun into shadowed geometry.
	{
		const float forward = EvalPhase( 0.95f, 0.78f, 0.02f );
		const float side    = EvalPhase( 0.00f, 0.78f, 0.02f );
		const float back    = EvalPhase( -0.90f, 0.78f, 0.02f );
		CHECK( forward > 0.60f );
		CHECK( forward > side * 20.0f );
		CHECK( side < 0.02f );
		CHECK( back <= 0.001f );
	}

	// 2. 64x64 blue-noise LUT covers [0..255] uniformly with mean ~127.5 and opaque alpha.
	{
		std::vector<uint8_t> noise( kBlueNoiseSize * kBlueNoiseSize * 4, 0 );
		BuildBlueNoise64Rgba8( noise.data() );
		double sum = 0.0;
		int minV = 255, maxV = 0;
		for ( int i = 0; i < kBlueNoiseSize * kBlueNoiseSize; ++i ) {
			const int v = noise[i * 4 + 0];
			sum += v;
			if ( v < minV ) minV = v;
			if ( v > maxV ) maxV = v;
			CHECK( noise[i * 4 + 3] == 255 );
		}
		const double mean = sum / ( kBlueNoiseSize * kBlueNoiseSize );
		CHECK( minV == 0 && maxV == 255 );
		CHECK( std::fabs( mean - 127.5 ) < 2.0 );
	}

	// 3. BuildPushData rejects zero sun/intensity and packs valid inverse VP + sun params.
	{
		float vp[16] = {};
		vp[0] = 1.0f; vp[5] = -1.0f; vp[10] = 0.01f; vp[11] = -1.0f; vp[14] = 4.0f; vp[15] = 0.0f;
		// Make invertible non-singular matrix:
		float vpInvTest[16] = {};
		vpInvTest[0] = 1.5f; vpInvTest[5] = -1.5f; vpInvTest[10] = 0.001f; vpInvTest[11] = -1.0f; vpInvTest[14] = 4.0f;
		float cam[3] = { 10.0f, 20.0f, 30.0f };
		float sunDir[3] = { 0.0f, 1.0f, 1.0f };
		float sunLight[3] = { 255.0f, 220.0f, 180.0f };
		float zeroLight[3] = { 0.0f, 0.0f, 0.0f };

		PushData pd{};
		CHECK( !BuildPushData( vpInvTest, vp, cam, sunDir, sunLight, 0.0f, 2048.0f, pd ) );
		CHECK( !BuildPushData( vpInvTest, vp, cam, sunDir, zeroLight, 1.0f, 2048.0f, pd ) );
		CHECK( BuildPushData( vpInvTest, vp, cam, sunDir, sunLight, 1.25f, 2048.0f, pd ) );
		CHECK( std::fabs( pd.camOrgIntensity[3] - 1.25f ) < 1e-5f );
		// Sun direction must be normalized.
		const float nLen = std::sqrt(
			pd.sunDirScatter[0] * pd.sunDirScatter[0] +
			pd.sunDirScatter[1] * pd.sunDirScatter[1] +
			pd.sunDirScatter[2] * pd.sunDirScatter[2] );
		CHECK( std::fabs( nLen - 1.0f ) < 1e-5f );
		CHECK( pd.sunColorMaxDist[0] > pd.sunColorMaxDist[2] );
		CHECK( pd.depthStepParams[2] >= 16.0f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "godrays_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
