/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// P4-2 (ENG-33) unit tests for 35mm film-finish parameter packing, ultrawide
// vignette compensation, neutral-black grading invariant, and debug/off bypass.

#include "render/vulkan/vk_film_finish.h"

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
	using namespace df3::film;

	// 1. Master off (mode = 0) produces strict zero film parameters.
	{
		FilmFinishInput in{};
		in.mode = 0;
		in.hasBloom = true;
		const TonemapPushConstants p = BuildTonemapPush( in );
		CHECK( p.filmC[0] == 0.0f );
		CHECK( p.filmA[0] == 0.0f && p.filmA[1] == 0.0f && p.filmA[2] == 0.0f && p.filmA[3] == 0.0f );
		CHECK( p.filmB[0] == 0.0f );
	}

	// 2. Subtle default (mode = 1) packs all 5 components, bloom flag, inv size, and 24Hz grain frame.
	{
		FilmFinishInput in{};
		in.mode = 1;
		in.width = 1920;
		in.height = 1080;
		in.timeSec = 1.51f;
		in.hasBloom = true;
		const TonemapPushConstants p = BuildTonemapPush( in );
		CHECK( p.filmC[0] > 0.5f );
		CHECK( p.tonemap[3] == 1.0f );
		CHECK( std::fabs( p.filmA[0] - 0.35f ) < 1e-4f );
		CHECK( std::fabs( p.filmA[1] - 0.24f ) < 1e-4f );
		CHECK( std::fabs( p.filmA[2] - 0.35f ) < 1e-4f );
		CHECK( std::fabs( p.filmA[3] - 0.18f ) < 1e-4f );
		CHECK( std::fabs( p.filmB[0] - 0.12f ) < 1e-4f );
		CHECK( std::fabs( p.filmB[1] - 1.0f ) < 1e-3f ); // 16:9 standard ellipse
		CHECK( std::fabs( p.filmB[2] - ( 1.0f / 1920.0f ) ) < 1e-6f );
		CHECK( std::fabs( p.filmB[3] - ( 1.0f / 1080.0f ) ) < 1e-6f );
		CHECK( std::fabs( p.filmC[1] - 36.0f ) < 1e-3f ); // floor(1.51 * 24) == 36
	}

	// 3. Cinema preset (mode = 2) boosts effect cleanly while respecting clamps.
	{
		FilmFinishInput in{};
		in.mode = 2;
		const TonemapPushConstants p = BuildTonemapPush( in );
		CHECK( p.filmC[0] > 0.5f );
		CHECK( p.filmA[0] > 0.45f && p.filmA[0] <= 1.5f );
		CHECK( p.filmA[1] > 0.30f && p.filmA[1] <= 1.0f );
		CHECK( p.filmA[2] > 0.45f && p.filmA[2] <= 1.0f );
		CHECK( p.filmA[3] > 0.22f && p.filmA[3] <= 1.0f );
		CHECK( p.filmB[0] > 0.15f && p.filmB[0] <= 1.0f );
	}

	// 4. Ultrawide 32:9 (5120x1440) compresses horizontal vignette scale so sides do not tunnel.
	{
		const float s169 = ComputeUltrawideVignetteXScale( 16.0f / 9.0f );
		const float s219 = ComputeUltrawideVignetteXScale( 3440.0f / 1440.0f );
		const float s329 = ComputeUltrawideVignetteXScale( 5120.0f / 1440.0f );
		CHECK( std::fabs( s169 - 1.0f ) < 1e-4f );
		CHECK( s219 < 0.95f && s219 > 0.75f );
		CHECK( s329 < 0.78f && s329 > 0.60f );
	}

	// 5. Debug views and disabled tonemapping automatically suppress film finish.
	{
		FilmFinishInput inDbg{};
		inDbg.mode = 1;
		inDbg.debugViewActive = true;
		CHECK( BuildTonemapPush( inDbg ).filmC[0] == 0.0f );

		FilmFinishInput inNoTm{};
		inNoTm.mode = 1;
		inNoTm.toneMapActive = false;
		CHECK( BuildTonemapPush( inNoTm ).filmC[0] == 0.0f );
	}

	// 6. Neutral-black grading invariant: pure black stays (0,0,0), deep neutral shadow
	//    keeps R == G == B (no cyan/blue shadow cast), while highlights get subtle warm tint.
	{
		const float black[3] = { 0.0f, 0.0f, 0.0f };
		float outBlack[3] = { 1.0f, 1.0f, 1.0f };
		EvalFilmGradeNeutralCheck( black, 1.0f, outBlack );
		CHECK( outBlack[0] == 0.0f && outBlack[1] == 0.0f && outBlack[2] == 0.0f );

		const float deepShadow[3] = { 0.03f, 0.03f, 0.03f };
		float outShadow[3] = {};
		EvalFilmGradeNeutralCheck( deepShadow, 1.0f, outShadow );
		CHECK( std::fabs( outShadow[0] - outShadow[1] ) < 1e-5f );
		CHECK( std::fabs( outShadow[1] - outShadow[2] ) < 1e-5f );

		const float hiNeutral[3] = { 0.80f, 0.80f, 0.80f };
		float outHi[3] = {};
		EvalFilmGradeNeutralCheck( hiNeutral, 0.5f, outHi );
		CHECK( outHi[0] > outHi[2] ); // subtle warm film highlight shift
	}

	// 7. ENG-59: Ordered dithering mode packing into filmD[3], bypassed on debugView or toneMap=0.
	{
		FilmFinishInput inD{};
		inD.mode = 0;
		inD.toneMapActive = true;
		inD.ditherMode = 3;
		const TonemapPushConstants p3 = BuildTonemapPush( inD );
		CHECK( p3.filmD[3] == 3.0f );

		inD.debugViewActive = true;
		CHECK( BuildTonemapPush( inD ).filmD[3] == 0.0f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "vk_film_finish_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
