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

	// 4. P4-3 + BUG-7: IEC sRGB -> linear conversion matches dark fog expectations.
	{
		CHECK( std::fabs( SrgbToLinear( 0.0f ) - 0.0f ) < 1e-6f );
		CHECK( std::fabs( SrgbToLinear( 1.0f ) - 1.0f ) < 1e-6f );
		// BUG-7 concrete value: sRGB 0.11 must drop to ~0.0116 linear, never stay 0.11.
		const float linDark = SrgbToLinear( 0.11f );
		CHECK( linDark > 0.010f && linDark < 0.014f );
		const float linMid = SrgbToLinear( 0.5f );
		CHECK( linMid > 0.210f && linMid < 0.220f );
	}

	// 5. P4-3: Analytical exponential height fog optical depth & transmittance.
	{
		// Below planeZ: constant density -> tau = D * segLen.
		const float tauBelow = EvalSegmentOpticalDepth( -100.0f, -50.0f, 200.0f, 0.002f, 0.01f, 0.0f );
		CHECK( std::fabs( tauBelow - 0.4f ) < 1e-4f );

		// Above planeZ horizontally at z = 100 with falloff 0.01 -> D * exp(-1) * segLen.
		const float tauHoriz = EvalSegmentOpticalDepth( 100.0f, 100.0f, 200.0f, 0.002f, 0.01f, 0.0f );
		CHECK( std::fabs( tauHoriz - 0.4f * std::exp( -1.0f ) ) < 1e-4f );

		// Upward ray from planeZ=0 to z=500 of length 500: exact integral = D/F * (1 - exp(-F*500)).
		const float tauUp = EvalSegmentOpticalDepth( 0.0f, 500.0f, 500.0f, 0.002f, 0.01f, 0.0f );
		const float expectedUp = ( 0.002f / 0.01f ) * ( 1.0f - std::exp( -5.0f ) );
		CHECK( std::fabs( tauUp - expectedUp ) < 1e-4f );

		// Symmetric regardless of ray direction (zA->zB == zB->zA).
		const float tauDown = EvalSegmentOpticalDepth( 500.0f, 0.0f, 500.0f, 0.002f, 0.01f, 0.0f );
		CHECK( std::fabs( tauDown - tauUp ) < 1e-4f );

		// Segment crossing planeZ splits cleanly into below + above.
		const float tauCross = EvalSegmentOpticalDepth( -100.0f, 100.0f, 200.0f, 0.002f, 0.01f, 0.0f );
		const float expectedCross = 0.002f * 100.0f + ( 0.002f / 0.01f ) * ( 1.0f - std::exp( -1.0f ) );
		CHECK( std::fabs( tauCross - expectedCross ) < 1e-4f );
	}

	// 6. P4-3: Analytic ray-sphere intersection for local volumetric light shafts.
	{
		const float org[3] = { 0.0f, 0.0f, 0.0f };
		const float dir[3] = { 1.0f, 0.0f, 0.0f };
		const float center[3] = { 200.0f, 0.0f, 0.0f };
		float t0 = 0.0f, t1 = 0.0f;

		// Full pass through sphere [100, 300]
		CHECK( IntersectRaySphere( org, dir, center, 100.0f, 1000.0f, t0, t1 ) );
		CHECK( std::fabs( t0 - 100.0f ) < 1e-3f && std::fabs( t1 - 300.0f ) < 1e-3f );

		// Clamped by closer wall at tMax = 180
		CHECK( IntersectRaySphere( org, dir, center, 100.0f, 180.0f, t0, t1 ) );
		CHECK( std::fabs( t0 - 100.0f ) < 1e-3f && std::fabs( t1 - 180.0f ) < 1e-3f );

		// Ray misses sphere entirely
		const float missCenter[3] = { 200.0f, 250.0f, 0.0f };
		CHECK( !IntersectRaySphere( org, dir, missCenter, 100.0f, 1000.0f, t0, t1 ) );

		// Sphere behind camera
		const float behindCenter[3] = { -200.0f, 0.0f, 0.0f };
		CHECK( !IntersectRaySphere( org, dir, behindCenter, 50.0f, 1000.0f, t0, t1 ) );
	}

	// 7. P4-3: Worldspawn heightfog entity parsing and enclosed-map push activation (no sun).
	{
		const char *ents = R"(
{
"classname" "worldspawn"
"heightfog" "0.12 0.18 0.24 0.0022 0.006 880 120 0.82"
}
)";
		HeightFogParams hf{};
		CHECK( ParseWorldHeightFog( ents, hf ) );
		CHECK( hf.enabled );
		CHECK( std::fabs( hf.colorSrgb[0] - 0.12f ) < 1e-4f );
		CHECK( std::fabs( hf.colorSrgb[2] - 0.24f ) < 1e-4f );
		CHECK( std::fabs( hf.density - 0.0022f ) < 1e-5f );
		CHECK( std::fabs( hf.falloff - 0.006f ) < 1e-5f );
		CHECK( std::fabs( hf.planeZ - 880.0f ) < 1e-3f );
		CHECK( std::fabs( hf.startDist - 120.0f ) < 1e-3f );
		CHECK( std::fabs( hf.maxOpacity - 0.82f ) < 1e-4f );

		// Enclosed map with zero sun MUST still build valid PushData when heightFog or localShafts is active.
		float vp[16] = {};
		vp[0] = 1.0f; vp[5] = -1.0f; vp[10] = 0.01f; vp[11] = -1.0f; vp[14] = 4.0f;
		float vpInvTest[16] = {};
		vpInvTest[0] = 1.5f; vpInvTest[5] = -1.5f; vpInvTest[10] = 0.001f; vpInvTest[11] = -1.0f; vpInvTest[14] = 4.0f;
		float cam[3] = { 0.0f, 0.0f, 64.0f };
		float zeroSun[3] = { 0.0f, 0.0f, 0.0f };

		PushData pd{};
		CHECK( !BuildAtmospherePushData( vpInvTest, vp, cam, zeroSun, zeroSun, 0.0f, 4096.0f, false, false, pd ) );
		CHECK( BuildAtmospherePushData( vpInvTest, vp, cam, zeroSun, zeroSun, 0.0f, 4096.0f, true, false, pd ) );
		CHECK( std::fabs( pd.camOrgIntensity[3] ) < 1e-6f );
		CHECK( std::fabs( pd.sunColorMaxDist[3] - 4096.0f ) < 1e-3f );
		CHECK( BuildAtmospherePushData( vpInvTest, vp, cam, zeroSun, zeroSun, 0.0f, 2048.0f, false, true, pd ) );
	}

	// ENG-53 (P5-9): Aerial Perspective sky-blend gating & dlight fog scatter gain.
	{
		// Dark interior inside lightgrid -> ZERO sky bleed into rooms.
		const float darkRoom = ComputeAerialSkyBlendWeight( 1800.0f, true, 0.0f, 0.55f );
		CHECK( darkRoom < 1e-5f );

		// Near foreground outdoor (< 900 u) -> zero aerial shift.
		const float nearOutdoor = ComputeAerialSkyBlendWeight( 400.0f, true, 0.8f, 0.55f );
		CHECK( nearOutdoor < 1e-5f );

		// Distant mountain outside lightgrid -> strong smooth aerial sky blend.
		const float farRidge = ComputeAerialSkyBlendWeight( 5000.0f, false, 0.0f, 0.55f );
		CHECK( farRidge > 0.35f && farRidge <= 0.85f );

		// Unshadowed dlight scatter in height fog: zero in clear air, active in mist, decays with altitude.
		CHECK( ComputeFogDlightGain( 0.0f, 0.0f, 0.001f, 0.55f ) < 1e-6f );
		CHECK( ComputeFogDlightGain( 0.00062f, 0.0f, 0.00075f, 0.0f ) < 1e-6f );
		const float lowMist = ComputeFogDlightGain( 0.00062f, 0.0f, 0.00075f, 0.55f );
		const float highMist = ComputeFogDlightGain( 0.00062f, 2000.0f, 0.00075f, 0.55f );
		CHECK( lowMist > 0.05f && highMist > 0.0f && highMist < lowMist * 0.4f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "godrays_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
