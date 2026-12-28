/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// P5-10 (ENG-64) unit tests for portable atmospheric camera-centered 3D air
// particles (presets, wrap-box continuity, near-camera aim safety, honest
// lightgrid + dlight response, emissive accents).

#include "render/vulkan/tr_air_particles.h"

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
	using namespace df3::air_particles;

	// 1. Preset name parsing & round-trip.
	{
		CHECK( ParsePresetName( "" ) == Preset::None );
		CHECK( ParsePresetName( "none" ) == Preset::None );
		CHECK( ParsePresetName( "off" ) == Preset::None );
		CHECK( ParsePresetName( "dust_motes" ) == Preset::DustMotes );
		CHECK( ParsePresetName( " MIST_MOTES " ) == Preset::MistMotes );
		CHECK( ParsePresetName( "jungle_spores" ) == Preset::JungleSpores );
		CHECK( ParsePresetName( "ash_embers" ) == Preset::AshEmbers );
		CHECK( ParsePresetName( "snow_drift" ) == Preset::SnowDrift );
		CHECK( ParsePresetName( "bogus_preset" ) == Preset::None );

		CHECK( GetPresetSpec( Preset::DustMotes ).baseCount > 0 );
		CHECK( GetPresetSpec( Preset::MistMotes ).baseCount > 0 );
		CHECK( GetPresetSpec( Preset::JungleSpores ).accentFraction > 0.0f );
		CHECK( GetPresetSpec( Preset::AshEmbers ).accentEmissive > 0.0f );
		CHECK( GetPresetSpec( Preset::SnowDrift ).driftVel[2] < 0.0f );
	}

	// 2. Zero emission when Preset::None or density == 0.
	{
		EvalParams p{};
		p.density = 1.0f;
		std::vector<df3::fx::GpuFxInstance> alpha, add;
		auto brightGrid = []( const float[3], float out[3] ) {
			out[0] = out[1] = out[2] = 0.8f;
		};
		EmitAirParticles( Preset::None, p, brightGrid, alpha, add );
		CHECK( alpha.empty() && add.empty() );

		p.density = 0.0f;
		EmitAirParticles( Preset::DustMotes, p, brightGrid, alpha, add );
		CHECK( alpha.empty() && add.empty() );
	}

	// 3. Honest illumination: dust_motes stays invisible in pitch-black room,
	//    and illuminates immediately when a dynamic light (e.g. saber) is nearby.
	{
		EvalParams p{};
		p.camPos[0] = 0.0f; p.camPos[1] = 0.0f; p.camPos[2] = 64.0f;
		p.camForward[0] = 1.0f; p.camForward[1] = 0.0f; p.camForward[2] = 0.0f;
		p.timeSec = 3.5f;
		p.density = 1.0f;

		auto pitchBlack = []( const float[3], float out[3] ) {
			out[0] = out[1] = out[2] = 0.0f;
		};

		std::vector<df3::fx::GpuFxInstance> alphaDark, addDark;
		EmitAirParticles( Preset::DustMotes, p, pitchBlack, alphaDark, addDark );
		CHECK( alphaDark.empty() );
		CHECK( addDark.empty() );

		// Add a blue saber dlight 120u in front of camera.
		PointLight saber{};
		saber.pos[0] = 120.0f; saber.pos[1] = 0.0f; saber.pos[2] = 64.0f;
		saber.radius = 220.0f;
		saber.color[0] = 0.15f; saber.color[1] = 0.55f; saber.color[2] = 1.0f;
		p.lights = &saber;
		p.lightCount = 1;

		std::vector<df3::fx::GpuFxInstance> alphaLit, addLit;
		EmitAirParticles( Preset::DustMotes, p, pitchBlack, alphaLit, addLit );
		CHECK( !alphaLit.empty() );
		CHECK( addLit.empty() );
		// Motes lit by blue dlight must have blue > red.
		CHECK( alphaLit[0].color[2] > alphaLit[0].color[0] );
	}

	// 4. Reticle/aim protection: NO emitted particle may be closer than kNearClearStart
	//    to the camera, and every particle stays inside the camera wrap-box.
	{
		EvalParams p{};
		p.camPos[0] = 4321.5f; p.camPos[1] = -9876.2f; p.camPos[2] = 128.0f;
		p.camForward[0] = 0.0f; p.camForward[1] = 1.0f; p.camForward[2] = 0.0f;
		p.timeSec = 17.25f;
		p.density = 1.5f;

		auto roomLight = []( const float[3], float out[3] ) {
			out[0] = 0.6f; out[1] = 0.55f; out[2] = 0.5f;
		};

		const PresetSpec spec = GetPresetSpec( Preset::JungleSpores );
		std::vector<df3::fx::GpuFxInstance> alpha, add;
		EmitAirParticles( Preset::JungleSpores, p, roomLight, alpha, add );
		CHECK( !alpha.empty() );
		CHECK( !add.empty() ); // JungleSpores includes subtle glowing fireflies

		auto checkAll = [&]( const std::vector<df3::fx::GpuFxInstance> &list ) {
			for ( const auto &inst : list ) {
				const float dx = inst.posRadius[0] - p.camPos[0];
				const float dy = inst.posRadius[1] - p.camPos[1];
				const float dz = inst.posRadius[2] - p.camPos[2];
				const float dist = std::sqrt( dx * dx + dy * dy + dz * dz );
				CHECK( dist > kNearClearStart );
				CHECK( std::fabs( dx ) <= spec.halfExtentXY + 1e-3f );
				CHECK( std::fabs( dy ) <= spec.halfExtentXY + 1e-3f );
				CHECK( std::fabs( dz ) <= spec.halfExtentZ + 1e-3f );
				CHECK( inst.fxParams[0] == kAirMoteFxMode );
				CHECK( inst.color[3] > 0.0f && inst.color[3] <= 1.0f );
			}
		};
		checkAll( alpha );
		checkAll( add );
	}

	// 5. Wrap continuity across huge camera teleport produces valid bounded positions.
	{
		CHECK( std::fabs( WrapSigned( 10000.0f, 360.0f ) ) <= 360.0f );
		CHECK( std::fabs( WrapSigned( -10000.0f, 360.0f ) ) <= 360.0f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "tr_air_particles_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "tr_air_particles_test: all checks passed\n" );
	return 0;
}
