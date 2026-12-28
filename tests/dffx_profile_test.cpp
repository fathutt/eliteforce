/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dffx/dffx_parser.h"
#include "dffx/dffx_profile.h"
#include "render/vulkan/tr_fx_batch.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

namespace {

int g_failures = 0;

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++g_failures;
	}
}

bool Near( float a, float b, float eps = 1e-4f ) {
	return std::fabs( a - b ) <= eps;
}

void TestProfileParsingAndCaps() {
	using dffx::Profile;
	Check( dffx::ParseProfile( "df1" ) == Profile::DF1, "parse df1" );
	Check( dffx::ParseProfile( "DF2" ) == Profile::DF2, "parse DF2" );
	Check( dffx::ParseProfile( "Df3" ) == Profile::DF3, "parse Df3" );
	Check( dffx::ParseProfile( "df4" ) == Profile::DF4, "parse df4" );
	Check( dffx::ParseProfile( "df5" ) == Profile::Unspecified, "reject df5" );
	Check( dffx::ParseProfile( "" ) == Profile::Unspecified, "reject empty" );

	const auto c1 = dffx::GetProfileCaps( Profile::DF1 );
	const auto c2 = dffx::GetProfileCaps( Profile::DF2 );
	const auto c3 = dffx::GetProfileCaps( Profile::DF3 );
	const auto c4 = dffx::GetProfileCaps( Profile::DF4 );

	Check( !c1.allowSoftParticles && !c1.allowDebris && !c1.allowBlackbody && c1.maxEmissive <= 1.0f, "DF1 retro caps" );
	Check( c2.allowSoftParticles && !c2.allowDebris && !c2.allowDistortion && c2.maxEmissive <= 1.5f, "DF2 early-3D caps" );
	Check( c3.allowSoftParticles && c3.allowDebris && c3.allowBlackbody && c3.allowInnerGlow && c3.maxFlipbookDim == 8, "DF3 OT remaster caps" );
	Check( c4.maxFlipbookDim == 16 && c4.maxEmissive > c3.maxEmissive, "DF4 next-gen headroom" );

	// ENG-56: Monotonic retro pixelation ladder DF1 (chunky) -> DF2 -> DF3 -> DF4 (smooth).
	Check( c1.retroPixelTier == 3 && c2.retroPixelTier == 2 && c3.retroPixelTier == 1 && c4.retroPixelTier == 0,
		"retroPixelTier descends DF1(3) -> DF2(2) -> DF3(1) -> DF4(0)" );
	Check( c1.fxPixelGrid > 0 && c1.fxPixelGrid < c2.fxPixelGrid && c2.fxPixelGrid < c3.fxPixelGrid && c4.fxPixelGrid == 0,
		"fxPixelGrid refines DF1 -> DF2 -> DF3 and disables in DF4" );
	Check( c1.saberAxialCells > 0 && c1.saberAxialCells < c2.saberAxialCells &&
		c2.saberAxialCells < c3.saberAxialCells && c4.saberAxialCells == 0,
		"saberAxialCells refines DF1 -> DF2 -> DF3 and disables in DF4" );
	Check( c1.saberRadialSteps > 0 && c1.saberRadialSteps <= c2.saberRadialSteps &&
		c2.saberRadialSteps <= c3.saberRadialSteps && c4.saberRadialSteps == 0,
		"saberRadialSteps refines DF1 -> DF2 -> DF3 and disables in DF4" );

	// ENG-59..61: Boomer-shooter craft ladder (dithering, hitstop, micro-debris).
	Check( c1.ditherMode == 3 && c2.ditherMode == 2 && c3.ditherMode == 1 && c4.ditherMode == 0,
		"ditherMode descends Bayer6(3) -> Bayer7(2) -> anti-band(1) -> off(0)" );
	Check( c1.hitstopMs == 0 && c2.hitstopMs > 0 && c3.hitstopMs >= c2.hitstopMs && c4.hitstopMs >= c3.hitstopMs,
		"hitstopMs scales cleanly DF1 -> DF4" );
	Check( c1.impactDebrisScale == 0 && c2.impactDebrisScale == 1 &&
		c3.impactDebrisScale == 2 && c4.impactDebrisScale == 3,
		"impactDebrisScale scales 0 -> 1 -> 2 -> 3 across DF1 -> DF4" );
}

void TestParserAndProfileAdaptation() {
	const char *doc = R"DFX(@version 1
@kind data

effect {
	profile: df3
	repeat_delay: 250
	prim_0 {
		type: particle
		name: RetroLayer
		max_profile: df2
		count: 4
		materials: gfx/exp/explosion1
	}
	prim_1 {
		type: particle
		name: Fireball
		count: 4, 6
		flipbook: (8, 8, 42)
		erosion: 0.05, 0.90
		distortion: 0.03
		emissive: 5.5
		blackbody: 1.0
		soft_distance: 24
		materials: gfx/exp/df3_fireball
	}
	prim_2 {
		type: particle
		name: Smoke
		count: 6
		flipbook: (8, 8, 20)
		inner_glow: 1.25, 0.0
		soft_distance: 28
		materials: gfx/exp/df3_smoke
	}
	prim_3 {
		type: debris
		name: Shrapnel
		min_profile: df3
		count: 6, 10
		debris_material: metal
		debris_radius: 64
		debris_intensity: 1.4
		debris_hot_embers: 1
	}
}
)DFX";

	dffx::ParseCallbacks cb;
	dffx::EffectDesc base;
	std::string err;
	Check( dffx::ParseEffectDfscript( doc, "effect/test_exp.dfscript", cb, base, err ), err.c_str() );
	if ( base.primitives.size() != 4 ) {
		std::fprintf( stderr, "FAIL: parse error: %s (got %zu prims)\n", err.c_str(), base.primitives.size() );
		++g_failures;
		return;
	}
	Check( base.targetProfile == dffx::Profile::DF3, "effect profile parsed as df3" );
	Check( Near( base.primitives[1].blackbody, 1.0f ), "blackbody parsed" );
	Check( Near( base.primitives[2].innerGlowStart, 1.25f ) && Near( base.primitives[2].innerGlowEnd, 0.0f ),
		"inner_glow preserves decaying order 1.25 -> 0.0" );
	Check( base.primitives[3].type == dffx::PrimType::Debris &&
		base.primitives[3].debrisMaterial == dffx::DebrisMaterial::Metal &&
		Near( base.primitives[3].debrisRadius, 64.0f ), "debris primitive parsed" );

	// Adapt to DF1: keeps RetroLayer, drops Debris, clamps Fireball & Smoke
	dffx::EffectDesc df1 = base;
	dffx::ApplyProfileToEffect( df1, dffx::Profile::DF1 );
	Check( df1.primitives.size() == 3, "DF1 drops debris, keeps retro + fire + smoke" );
	Check( df1.primitives[1].flipbookCols == 4 && df1.primitives[1].flipbookRows == 4, "DF1 clamps flipbook to 4x4" );
	Check( Near( df1.primitives[1].emissive, 1.0f ), "DF1 clamps emissive to 1.0" );
	Check( Near( df1.primitives[1].blackbody, 0.0f ) && Near( df1.primitives[1].distortion, 0.0f ), "DF1 disables blackbody & distortion" );
	Check( df1.primitives[1].softDistance < 0.0f, "DF1 disables soft particles" );
	Check( df1.primitives[1].spawnCount.minVal == 2 && df1.primitives[1].spawnCount.maxVal == 3, "DF1 halves particle count" );
	Check( Near( df1.primitives[2].innerGlowStart, 0.0f ), "DF1 disables smoke inner_glow" );

	// Adapt to DF3: drops RetroLayer (max_profile: df2), keeps Fireball + Smoke + Debris, caps emissive at 3.5
	dffx::EffectDesc df3 = base;
	dffx::ApplyProfileToEffect( df3, dffx::Profile::DF3 );
	Check( df3.primitives.size() == 3, "DF3 drops max_profile:df2 layer, keeps 3 layers" );
	Check( df3.primitives[0].name == "Fireball", "DF3 first prim is Fireball" );
	Check( df3.primitives[0].flipbookCols == 8 && Near( df3.primitives[0].emissive, 3.5f ), "DF3 caps emissive at 3.5, keeps 8x8" );
	Check( Near( df3.primitives[0].blackbody, 1.0f ) && Near( df3.primitives[1].innerGlowStart, 1.25f ), "DF3 keeps blackbody and inner_glow" );
	Check( df3.primitives[2].type == dffx::PrimType::Debris, "DF3 keeps Debris" );

	// Adapt to DF4: allows higher emissive 5.5 unclipped
	dffx::EffectDesc df4 = base;
	dffx::ApplyProfileToEffect( df4, dffx::Profile::DF4 );
	Check( Near( df4.primitives[0].emissive, 5.5f ), "DF4 keeps emissive 5.5" );
}

void TestFxModeFlagPacking() {
	using namespace df3::fx;
	for ( uint8_t m = 0; m < 4; ++m ) {
		const FxMode mode = static_cast<FxMode>( m );
		for ( uint32_t flags : { 0u, kFxFlagBlackbody, kFxFlagInnerGlow, kFxFlagBlackbody | kFxFlagInnerGlow } ) {
			const float packed = PackFxModeAndFlags( mode, flags );
			FxMode outMode = FxMode::Billboard;
			uint32_t outFlags = 0u;
			UnpackFxModeAndFlags( packed, outMode, outFlags );
			Check( outMode == mode && outFlags == flags, "mode+flags roundtrip exact" );
		}
	}
}

void TestValidateDiskEffects( const char *dirPath ) {
	namespace fs = std::filesystem;
	if ( !dirPath || !fs::is_directory( dirPath ) ) {
		return;
	}
	dffx::ParseCallbacks cb;
	int checked = 0;
	for ( const auto &entry : fs::recursive_directory_iterator( dirPath ) ) {
		if ( !entry.is_regular_file() || entry.path().extension() != ".dfscript" ) {
			continue;
		}
		std::ifstream in( entry.path(), std::ios::binary );
		std::ostringstream ss;
		ss << in.rdbuf();
		const std::string body = ss.str();
		if ( body.find( "FX-20:" ) == std::string::npos ) {
			continue;
		}
		dffx::EffectDesc desc;
		std::string err;
		if ( !dffx::ParseEffectDfscript( body, entry.path().string(), cb, desc, err ) ) {
			std::fprintf( stderr, "FAIL: disk effect %s: %s\n", entry.path().string().c_str(), err.c_str() );
			++g_failures;
		} else {
			dffx::ApplyProfileToEffect( desc, dffx::Profile::DF3 );
			Check( !desc.primitives.empty(), "upgraded effect has primitives after DF3 profile" );
		}
		++checked;
	}
	Check( checked > 0, "validated at least 1 FX-20 explosion .dfscript on disk" );
}

} // namespace

int main( int argc, char **argv ) {
	TestProfileParsingAndCaps();
	TestParserAndProfileAdaptation();
	TestFxModeFlagPacking();
	for ( int i = 1; i < argc; ++i ) {
		TestValidateDiskEffects( argv[i] );
	}
	if ( g_failures > 0 ) {
		std::fprintf( stderr, "dffx_profile_test: %d FAILURE(S)\n", g_failures );
		return 1;
	}
	std::printf( "dffx_profile_test: ALL PASS\n" );
	return 0;
}
