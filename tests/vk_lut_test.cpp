/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ENG-55 unit tests for Adobe .cube 3D LUT parsing, CPU sampling, and
// zonal post_process_volume morphing (portable DF1/DF2/DF3/DF4 core).

#include "render/vulkan/vk_lut.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL line %d: %s\n", __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

static bool Near( float a, float b, float eps = 0.02f ) {
	return std::fabs( a - b ) <= eps;
}

int main() {
	using namespace df3::lut;

	// 1. Identity 16^3 LUT preserves arbitrary RGB values.
	{
		Lut3DData id = BuildIdentityLut( 16 );
		CHECK( id.size == 16 );
		CHECK( id.rgba8.size() == 16u * 16u * 16u * 4u );
		float out[3] = {};
		SampleLutTrilinear( id, 0.25f, 0.60f, 0.85f, out );
		CHECK( Near( out[0], 0.25f, 0.015f ) );
		CHECK( Near( out[1], 0.60f, 0.015f ) );
		CHECK( Near( out[2], 0.85f, 0.015f ) );
	}

	// 2. Parse valid Adobe .cube 2x2x2 LUT (R fastest, then G, then B) with comments & domain.
	{
		// Simple channel-swizzle LUT (R->B, G->R, B->G) in 2x2x2.
		const std::string cubeText =
			"# DF3 test LUT\n"
			"TITLE \"Swizzle Test\"\n"
			"LUT_3D_SIZE 2\n"
			"DOMAIN_MIN 0.0 0.0 0.0\n"
			"DOMAIN_MAX 1.0 1.0 1.0\n"
			"0.0 0.0 0.0\n" // (0,0,0)
			"0.0 0.0 1.0\n" // (1,0,0) -> B=1
			"1.0 0.0 0.0\n" // (0,1,0) -> R=1
			"1.0 0.0 1.0\n" // (1,1,0)
			"0.0 1.0 0.0\n" // (0,0,1) -> G=1
			"0.0 1.0 1.0\n" // (1,0,1)
			"1.0 1.0 0.0\n" // (0,1,1)
			"1.0 1.0 1.0\n"; // (1,1,1)
		Lut3DData parsed{};
		std::string err;
		CHECK( ParseCubeLut( cubeText, parsed, err ) );
		CHECK( parsed.size == 2 );
		float out[3] = {};
		SampleLutTrilinear( parsed, 1.0f, 0.0f, 0.0f, out );
		CHECK( Near( out[0], 0.0f ) && Near( out[1], 0.0f ) && Near( out[2], 1.0f ) );
		SampleLutTrilinear( parsed, 0.0f, 1.0f, 0.0f, out );
		CHECK( Near( out[0], 1.0f ) && Near( out[1], 0.0f ) && Near( out[2], 0.0f ) );
	}

	// 3. Reject malformed / truncated .cube files cleanly.
	{
		Lut3DData bad{};
		std::string err;
		CHECK( !ParseCubeLut( "LUT_3D_SIZE 4\n0 0 0\n1 1 1\n", bad, err ) );
		CHECK( !err.empty() );
		CHECK( !ParseCubeLut( "LUT_3D_SIZE 128\n", bad, err ) );
		CHECK( !ParseCubeLut( "no header at all\n0 0 0\n", bad, err ) );
	}

	// 4. Parse worldspawn defaults + post_process_volume entities from entity string.
	{
		const char *entStr =
			"{\n"
			"\"classname\" \"worldspawn\"\n"
			"\"lut\" \"imperial_cold\"\n"
			"\"lut_strength\" \"0.75\"\n"
			"\"pp_exposure_bias\" \"0.15\"\n"
			"\"pp_bloom_scale\" \"0.9\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"post_process_volume\"\n"
			"\"origin\" \"100 0 0\"\n"
			"\"radius\" \"50\"\n"
			"\"blend_dist\" \"20\"\n"
			"\"priority\" \"5\"\n"
			"\"lut\" \"mcquarrie_warm\"\n"
			"\"lut_strength\" \"0.85\"\n"
			"\"exposure_bias\" \"0.6\"\n"
			"\"height_fog_scale\" \"0.15\"\n"
			"\"height_fog_color\" \"0.20 0.12 0.08\"\n"
			"\"bloom_scale\" \"1.25\"\n"
			"}\n";
		PostProcessLevelConfig cfg = ParsePostProcessEntityString( entStr );
		CHECK( cfg.worldDefault.lutName == "imperial_cold" );
		CHECK( Near( cfg.worldDefault.lutStrength, 0.75f ) );
		CHECK( Near( cfg.worldDefault.exposureBias, 0.15f ) );
		CHECK( Near( cfg.worldDefault.bloomScale, 0.9f ) );
		CHECK( cfg.volumes.size() == 1 );
		CHECK( cfg.volumes[0].lutName == "mcquarrie_warm" );
		CHECK( cfg.volumes[0].priority == 5 );
		CHECK( cfg.volumes[0].hasHeightFogScale && Near( cfg.volumes[0].heightFogScale, 0.15f ) );
		CHECK( cfg.volumes[0].hasHeightFogColor && Near( cfg.volumes[0].heightFogColor[0], 0.20f ) );

		// 5. Spatial & temporal morphing: outside volume -> worldDefault, inside -> volume.
		PostProcessRuntimeState rt{};
		const float outsidePos[3] = { -500.0f, 0.0f, 0.0f };
		EvaluatePostProcessState( cfg, outsidePos, 0.0f, true, rt );
		CHECK( rt.lutA == "imperial_cold" );
		CHECK( Near( rt.lutBlend, 0.0f ) );
		CHECK( Near( rt.lutStrength, 0.75f ) );
		CHECK( Near( rt.exposureBias, 0.15f ) );
		CHECK( Near( rt.heightFogScale, 1.0f ) );

		// Enter interior volume center: mid-transition shows active crossfade lutA -> lutB.
		const float insidePos[3] = { 100.0f, 0.0f, 0.0f };
		EvaluatePostProcessState( cfg, insidePos, 0.4f, false, rt );
		CHECK( rt.lutA == "imperial_cold" && rt.lutB == "mcquarrie_warm" );
		CHECK( rt.lutBlend > 0.05f && rt.lutBlend < 0.95f );
		CHECK( rt.exposureBias > 0.15f && rt.exposureBias < 0.60f );
		CHECK( rt.heightFogScale < 0.95f && rt.heightFogScale > 0.15f );

		// After settling (~3s), lutA becomes target and blend completes to 0.
		for ( int i = 0; i < 30; ++i ) {
			EvaluatePostProcessState( cfg, insidePos, 0.15f, false, rt );
		}
		CHECK( rt.lutA == "mcquarrie_warm" );
		CHECK( Near( rt.lutBlend, 0.0f ) );
		CHECK( Near( rt.lutStrength, 0.85f ) );
		CHECK( Near( rt.exposureBias, 0.60f ) );
		CHECK( Near( rt.heightFogScale, 0.15f ) );
		CHECK( Near( rt.bloomScale, 1.25f ) );
	}

	// 6. P5-10 (ENG-64): worldspawn & post_process_volume air_particles parsing + crossfade.
	{
		const char *entStr =
			"{\n"
			"\"classname\" \"worldspawn\"\n"
			"\"air_particles\" \"mist_motes\"\n"
			"\"air_particles_density\" \"1.1\"\n"
			"}\n"
			"{\n"
			"\"classname\" \"post_process_volume\"\n"
			"\"mins\" \"0 0 -200\"\n"
			"\"maxs\" \"400 400 200\"\n"
			"\"blend_dist\" \"80\"\n"
			"\"transition_sec\" \"1.0\"\n"
			"\"priority\" \"10\"\n"
			"\"air_particles\" \"dust_motes\"\n"
			"\"air_particles_density\" \"0.8\"\n"
			"\"air_particles_color\" \"1.0 0.85 0.65\"\n"
			"}\n";
		PostProcessLevelConfig cfg = ParsePostProcessEntityString( entStr );
		CHECK( cfg.worldDefault.airParticlesPreset == "mist_motes" );
		CHECK( Near( cfg.worldDefault.airParticlesDensity, 1.1f ) );
		CHECK( cfg.volumes.size() == 1 );
		CHECK( cfg.volumes[0].hasAirParticles && cfg.volumes[0].airParticlesPreset == "dust_motes" );
		CHECK( cfg.volumes[0].hasAirParticlesDensity && Near( cfg.volumes[0].airParticlesDensity, 0.8f ) );
		CHECK( cfg.volumes[0].hasAirParticlesColor && Near( cfg.volumes[0].airParticlesColor[1], 0.85f ) );

		PostProcessRuntimeState rt{};
		const float outPos[3] = { -500.0f, 0.0f, 0.0f };
		EvaluatePostProcessState( cfg, outPos, 0.0f, true, rt );
		CHECK( rt.airParticlesA == "mist_motes" );
		CHECK( Near( rt.airParticlesBlend, 0.0f ) );
		CHECK( Near( rt.airParticlesDensity, 1.1f ) );

		const float inPos[3] = { 200.0f, 200.0f, 0.0f };
		EvaluatePostProcessState( cfg, inPos, 0.4f, false, rt );
		CHECK( rt.airParticlesA == "mist_motes" && rt.airParticlesB == "dust_motes" );
		CHECK( rt.airParticlesBlend > 0.1f && rt.airParticlesBlend < 0.9f );

		for ( int i = 0; i < 20; ++i ) {
			EvaluatePostProcessState( cfg, inPos, 0.1f, false, rt );
		}
		CHECK( rt.airParticlesA == "dust_motes" );
		CHECK( Near( rt.airParticlesBlend, 0.0f ) );
		CHECK( Near( rt.airParticlesDensity, 0.8f ) );
		CHECK( Near( rt.airParticlesColor[0], 1.0f ) && Near( rt.airParticlesColor[2], 0.65f ) );
		CHECK( rt.airParticlesColorWeight > 0.95f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "vk_lut_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "vk_lut_test: all checks passed\n" );
	return 0;
}
