/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// FX-06 unit tests: SMAA 1x analytical Area/Search LUTs and quality presets.

#include "render/vulkan/tr_smaa_lut.h"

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
	using namespace df3::smaa;

	// 1. Quality presets are strictly monotonic: higher quality -> lower threshold, more search steps.
	{
		const QualityParams q0 = GetQualityParams( 0 );
		const QualityParams q1 = GetQualityParams( 1 );
		const QualityParams q2 = GetQualityParams( 2 );
		const QualityParams q3 = GetQualityParams( 3 );
		CHECK( q0.threshold > q1.threshold && q1.threshold > q2.threshold && q2.threshold > q3.threshold );
		CHECK( q0.maxSearchSteps < q1.maxSearchSteps && q1.maxSearchSteps < q2.maxSearchSteps && q2.maxSearchSteps < q3.maxSearchSteps );
		// Out-of-range clamps cleanly.
		CHECK( GetQualityParams( -5 ).threshold == q0.threshold );
		CHECK( GetQualityParams( 99 ).maxSearchSteps == q3.maxSearchSteps );
	}

	// 2. Analytical Area LUT mathematical invariants.
	{
		float aTop = 0.0f, aBot = 0.0f;

		// Straight uncrossed edge (0,0) -> strictly zero coverage.
		EvalOrthoArea( 0, 0, 3.0f, 3.0f, aTop, aBot );
		CHECK( aTop == 0.0f && aBot == 0.0f );

		// L-shape top crossing on left (3,0): positive top area near left, zero bottom.
		EvalOrthoArea( 3, 0, 0.0f, 4.0f, aTop, aBot );
		CHECK( aTop > 0.30f && aTop <= 0.50f );
		CHECK( aBot == 0.0f );

		// Mirror L-shape bottom crossing on left (1,0): exact mirror into bottom channel.
		float mTop = 0.0f, mBot = 0.0f;
		EvalOrthoArea( 1, 0, 0.0f, 4.0f, mTop, mBot );
		CHECK( mTop == 0.0f );
		CHECK( std::fabs( mBot - aTop ) < 1e-5f );

		// Z-shape (1,3) at exact midpoint (left == right): symmetric top & bottom halves!
		EvalOrthoArea( 1, 3, 4.0f, 4.0f, aTop, aBot );
		CHECK( aTop > 0.01f && aBot > 0.01f );
		CHECK( std::fabs( aTop - aBot ) < 1e-4f );
	}

	// 3. Generated RGBA8 LUT buffers have non-zero entries and opaque alpha.
	{
		std::vector<uint8_t> area( kAreaWidth * kAreaHeight * 4, 0 );
		BuildAreaLutRgba8( area.data() );
		int nonZeroArea = 0;
		for ( int i = 0; i < kAreaWidth * kAreaHeight; ++i ) {
			CHECK( area[i * 4 + 3] == 255 );
			if ( area[i * 4 + 0] > 0 || area[i * 4 + 1] > 0 ) {
				++nonZeroArea;
			}
		}
		CHECK( nonZeroArea > 1000 );

		std::vector<uint8_t> search( kSearchWidth * kSearchHeight * 4, 0 );
		BuildSearchLutRgba8( search.data() );
		int nonZeroSearch = 0;
		for ( int i = 0; i < kSearchWidth * kSearchHeight; ++i ) {
			CHECK( search[i * 4 + 3] == 255 );
			if ( search[i * 4 + 0] > 0 ) {
				++nonZeroSearch;
			}
		}
		CHECK( nonZeroSearch > 32 );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "smaa_lut_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
