/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// SKY-10 unit tests: 2.5D distant horizon cylinder sorting, Scaled Parallax
// clamping without zFar inflation, cylindrical ray intersection, aerial
// perspective monotonicity, and Mie forward-scattering rim.

#include "render/vulkan/tr_sky_horizon.h"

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
	using namespace df3::sky_horizon;

	// 1. Rings sort strictly back-to-front (largest radius first, deterministic tie-break).
	{
		std::vector<RingSortKey> rings = {
			{ 1800.0f, 0 },
			{ 8000.0f, 1 },
			{ 4000.0f, 2 },
			{ 4000.0f, 3 },
		};
		SortRingsBackToFront( rings );
		CHECK( rings[0].sourceIndex == 1 && rings[0].radius == 8000.0f );
		CHECK( rings[1].sourceIndex == 2 && rings[1].radius == 4000.0f );
		CHECK( rings[2].sourceIndex == 3 && rings[2].radius == 4000.0f );
		CHECK( rings[3].sourceIndex == 0 && rings[3].radius == 1800.0f );
	}

	// 2. Band height matches 4096x1024 (4:1) and 4096x512 (8:1) panorama aspect.
	{
		const float h41 = ComputeBandHeight( 4000.0f, 4096, 1024 );
		const float h81 = ComputeBandHeight( 4000.0f, 4096, 512 );
		CHECK( std::fabs( h41 - ( kTwoPi * 4000.0f * 0.25f ) ) < 1.0f );
		CHECK( std::fabs( h81 - ( h41 * 0.5f ) ) < 1.0f );
	}

	// 3. Scaled Parallax shifts camera inside cylinder and clamps far camera inside 0.85 * R.
	{
		const float camNear[3] = { 1000.0f, 0.0f, 200.0f };
		float scaledNear[3] = {};
		ComputeScaledOrigin( camNear, 0.2f, 4000.0f, scaledNear );
		CHECK( std::fabs( scaledNear[0] - 200.0f ) < 1e-3f );
		CHECK( std::fabs( scaledNear[2] - 40.0f ) < 1e-3f );

		const float camHuge[3] = { 50000.0f, 50000.0f, 0.0f };
		float scaledClamped[3] = {};
		ComputeScaledOrigin( camHuge, 1.0f, 2000.0f, scaledClamped );
		const float distXY = std::sqrt( scaledClamped[0] * scaledClamped[0] + scaledClamped[1] * scaledClamped[1] );
		CHECK( distXY <= 2000.0f * kMaxParallaxOffsetRatio + 1e-2f );
		CHECK( distXY > 2000.0f * 0.80f );
	}

	// 4. Ray-cylinder intersection gives parallax shift, rejects zenith rays, and wraps U in [0, 1).
	{
		const float org0[3] = { 0.0f, 0.0f, 0.0f };
		const float orgShifted[3] = { 0.0f, 500.0f, 0.0f };
		const float rayEast[3] = { 1.0f, 0.0f, 0.0f };
		const float rayZenith[3] = { 0.0f, 0.0f, 1.0f };
		const float bandH = ComputeBandHeight( 4000.0f, 4096, 1024 );

		float u0 = 0.0f, v0 = 0.0f, d0 = 0.0f;
		float u1 = 0.0f, v1 = 0.0f, d1 = 0.0f;
		CHECK( SolveRayCylinder( org0, rayEast, 4000.0f, 0.0f, bandH, u0, v0, d0 ) );
		CHECK( std::fabs( d0 - 4000.0f ) < 1e-2f );
		CHECK( std::fabs( v0 - 0.5f ) < 1e-4f );
		CHECK( u0 >= 0.0f && u0 < 1.0f );

		CHECK( SolveRayCylinder( orgShifted, rayEast, 4000.0f, 0.0f, bandH, u1, v1, d1 ) );
		CHECK( std::fabs( u1 - u0 ) > 0.01f ); // lateral camera motion shifts silhouette azimuth
		CHECK( d1 < d0 );

		float uz = 0.0f, vz = 0.0f, dz = 0.0f;
		CHECK( !SolveRayCylinder( org0, rayZenith, 4000.0f, 0.0f, bandH, uz, vz, dz ) );
	}

	// 5. Aerial perspective increases with distance & fogDensityScale; Mie rim peaks toward sun.
	{
		const float fogNear = EvalAerialBlend( 1000.0f, 1.0f );
		const float fogFar  = EvalAerialBlend( 6000.0f, 1.0f );
		const float fogZero = EvalAerialBlend( 6000.0f, 0.0f );
		CHECK( fogZero == 0.0f );
		CHECK( fogNear > 0.1f && fogFar > fogNear && fogFar < 1.0f );

		const float mieFwd  = EvalMieRim( 0.96f, 0.72f, 1.0f );
		const float mieSide = EvalMieRim( 0.00f, 0.72f, 1.0f );
		const float mieOff  = EvalMieRim( 0.96f, 0.72f, 0.0f );
		CHECK( mieOff == 0.0f );
		CHECK( mieFwd > mieSide * 5.0f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "sky_horizon_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
