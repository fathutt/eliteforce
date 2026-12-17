/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// MIG-01 unit tests: fullscreen underwater post-pass parameter packing.

#include "render/vulkan/tr_underwater.h"

#include <cmath>
#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL line %d: %s\n", __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

int main() {
	using namespace df3::underwater;

	float proj[16] = {};
	// Reversed-Z projection matrix entries: p[10] = zNear/(zFar-zNear), p[11] = -1, p[14] = zNear*zFar/(zFar-zNear)
	proj[10] = 0.0001f;
	proj[11] = -1.0f;
	proj[14] = 4.0f;

	const df3::dfm::LiquidParams water = df3::dfm::DefaultLiquidParams( df3::dfm::LiquidKind::Water );
	const df3::dfm::LiquidParams slime = df3::dfm::DefaultLiquidParams( df3::dfm::LiquidKind::Slime );
	const df3::dfm::LiquidParams lava  = df3::dfm::DefaultLiquidParams( df3::dfm::LiquidKind::Lava );

	// 1. Air (viewContents == 0) disables underwater pass.
	PushData pd{};
	CHECK( !BuildPushData( 0, water, 1.0f, proj, true, pd ) );

	// 2. Water builds valid Beer-Lambert absorption + linear depth coefficients + bounded UV warp.
	CHECK( KindFromContents( kContentsWater ) == df3::dfm::LiquidKind::Water );
	CHECK( BuildPushData( kContentsWater, water, 2.5f, proj, true, pd ) );
	CHECK( pd.hasDepth > 0.5f );
	CHECK( std::fabs( pd.projC - 4.0f ) < 1e-4f );
	CHECK( pd.warpAmp >= 0.0015f && pd.warpAmp <= 0.0065f );
	// Water absorbs red faster than blue (Beer-Lambert physical property).
	CHECK( pd.absorbR > pd.absorbB );

	// 3. Slime and lava select distinct kinds and carry emissive terms where defined.
	CHECK( KindFromContents( kContentsSlime ) == df3::dfm::LiquidKind::Slime );
	CHECK( KindFromContents( kContentsLava ) == df3::dfm::LiquidKind::Lava );
	CHECK( KindFromContents( kContentsLava | kContentsWater ) == df3::dfm::LiquidKind::Lava );

	PushData pdSlime{}, pdLava{};
	CHECK( BuildPushData( kContentsSlime, slime, 1.0f, proj, true, pdSlime ) );
	CHECK( BuildPushData( kContentsLava, lava, 1.0f, proj, false, pdLava ) );
	CHECK( pdLava.hasDepth < 0.5f );
	CHECK( pdLava.emisR > pdLava.emisB );

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "underwater_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
