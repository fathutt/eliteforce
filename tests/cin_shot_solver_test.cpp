/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// P5 (ENG-37) unit tests: CinematicShotSolver (8 presets, 180-deg axis lock,
// trace wall-safety), AutoDirector montage + anti-monotony + 5s reaction cutaway,
// 3-point PBR Hero Light Rig, Open-V staging, and seamless gameplay<->cutscene blend.

#include "ef2_cgame/cin_shot_solver.h"

#include <cmath>
#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

#define CHECK_NEAR( a, b, eps ) do { \
	const float _a = ( a ); \
	const float _b = ( b ); \
	if ( std::fabs( _a - _b ) > ( eps ) ) { \
		std::fprintf( stderr, "FAIL %s:%d: |%g - %g| > %g\n", __FILE__, __LINE__, _a, _b, ( eps ) ); \
		++g_failures; \
	} \
} while ( 0 )

int main()
{
	using namespace df3_cam;

	// 1. Parse all 8 prime-ladder shot presets + aliases.
	{
		CHECK( ParseShotPreset( "establishing" ) == ShotPreset::Establishing );
		CHECK( ParseShotPreset( "two_shot" ) == ShotPreset::TwoShot );
		CHECK( ParseShotPreset( "ots" ) == ShotPreset::Ots );
		CHECK( ParseShotPreset( "ots_tight" ) == ShotPreset::Ots );
		CHECK( ParseShotPreset( "mcu_dolly" ) == ShotPreset::McuDolly );
		CHECK( ParseShotPreset( "reaction" ) == ShotPreset::Reaction );
		CHECK( ParseShotPreset( "low_angle" ) == ShotPreset::LowAngle );
		CHECK( ParseShotPreset( "high_angle" ) == ShotPreset::HighAngle );
		CHECK( ParseShotPreset( "holo" ) == ShotPreset::Holo );
		CHECK( ParseShotPreset( "invalid_xyz" ) == ShotPreset::Invalid );
	}

	// 2. 180-degree axis lock invariant across shot reversals and reactions.
	{
		const float actorA[3] = { 0.0f, 0.0f, 56.0f };
		const float actorB[3] = { 96.0f, 0.0f, 56.0f };
		const float mid[3] = { 48.0f, 0.0f, 56.0f };
		const float prevCam[3] = { 48.0f, 120.0f, 60.0f }; // +Y hemisphere

		Axis180State axis{};
		const auto noWall = []( const float[3], const float end[3], float &frac, float hit[3] ) {
			frac = 1.0f;
			hit[0] = end[0]; hit[1] = end[1]; hit[2] = end[2];
		};

		const ShotPreset seq[] = {
			ShotPreset::Establishing,
			ShotPreset::TwoShot,
			ShotPreset::Ots,
			ShotPreset::Reaction,
			ShotPreset::McuDolly,
			ShotPreset::LowAngle,
			ShotPreset::HighAngle
		};

		for ( ShotPreset p : seq )
		{
			ShotResult rA{}, rB{};
			CHECK( SolveShotWithTrace( p, actorA, actorB, true, prevCam, 3.0f, axis, noWall, rA ) );
			CHECK( axis.locked );
			// Camera MUST stay strictly on the locked +Y hemisphere (dot > 0).
			const float sideDotA = ( rA.origin[0] - mid[0] ) * axis.worldSideNormal[0]
			                     + ( rA.origin[1] - mid[1] ) * axis.worldSideNormal[1];
			CHECK( sideDotA > 1.0f );

			// Swap speaker/listener: camera MUST STILL stay strictly on the SAME +Y hemisphere!
			CHECK( SolveShotWithTrace( p, actorB, actorA, true, rA.origin, 3.0f, axis, noWall, rB ) );
			const float sideDotB = ( rB.origin[0] - mid[0] ) * axis.worldSideNormal[0]
			                     + ( rB.origin[1] - mid[1] ) * axis.worldSideNormal[1];
			CHECK( sideDotB > 1.0f );
		}

		// Verify low_angle is below eye Z and high_angle is above eye Z.
		ShotResult rLow{}, rHigh{};
		CHECK( SolveShotWithTrace( ShotPreset::LowAngle, actorA, actorB, true, prevCam, 2.0f, axis, noWall, rLow ) );
		CHECK( SolveShotWithTrace( ShotPreset::HighAngle, actorA, actorB, true, prevCam, 2.0f, axis, noWall, rHigh ) );
		CHECK( rLow.origin[2] < actorA[2] - 5.0f );
		CHECK( rHigh.origin[2] > actorA[2] + 5.0f );
		CHECK( rLow.fovDeg < rHigh.fovDeg );
	}

	// 3. Wall-safety trace pulls camera in front of obstacles.
	{
		const float actorA[3] = { 0.0f, 0.0f, 56.0f };
		const float actorB[3] = { 80.0f, 0.0f, 56.0f };
		const float prevCam[3] = { 40.0f, 100.0f, 56.0f };
		Axis180State axis{};

		// Simulate an enclosing room wall at y = 45.0.
		const auto wallAtY45 = []( const float start[3], const float end[3], float &frac, float hit[3] ) {
			const float dy = end[1] - start[1];
			if ( dy > 1e-4f && end[1] > 45.0f )
			{
				frac = std::clamp( ( 45.0f - start[1] ) / dy, 0.0f, 1.0f );
				hit[0] = start[0] + ( end[0] - start[0] ) * frac;
				hit[1] = 45.0f;
				hit[2] = start[2] + ( end[2] - start[2] ) * frac;
				return;
			}
			frac = 1.0f;
			hit[0] = end[0]; hit[1] = end[1]; hit[2] = end[2];
		};

		ShotResult r{};
		CHECK( SolveShotWithTrace( ShotPreset::TwoShot, actorA, actorB, true, prevCam, 3.0f, axis, wallAtY45, r ) );
		CHECK( r.wallClamped );
		CHECK( r.origin[1] < 45.0f );
	}

	// 4. 3-Point PBR Hero Light Rig: warm key, cool ~0.45x fill, behind-actor rim, dims in bright rooms.
	{
		const float headPos[3] = { 100.0f, 0.0f, 56.0f };
		const float camPos[3] = { 20.0f, 0.0f, 56.0f };
		HeroLightRig darkRig{}, brightRig{};
		ComputeHeroLightRig( headPos, camPos, 0.05f, 1.0f, darkRig );
		ComputeHeroLightRig( headPos, camPos, 0.85f, 1.0f, brightRig );

		// Key is warmer (R > B); Fill and Rim are cooler (B > R).
		CHECK( darkRig.lights[0].color[0] > darkRig.lights[0].color[2] );
		CHECK( darkRig.lights[1].color[2] > darkRig.lights[1].color[0] );
		CHECK( darkRig.lights[2].color[2] > darkRig.lights[2].color[0] );

		// Fill is softer than Key (~0.45x).
		const float keyLum = darkRig.lights[0].color[0] + darkRig.lights[0].color[1] + darkRig.lights[0].color[2];
		const float fillLum = darkRig.lights[1].color[0] + darkRig.lights[1].color[1] + darkRig.lights[1].color[2];
		CHECK( fillLum < keyLum * 0.60f && fillLum > keyLum * 0.30f );

		// Rim sits behind actor relative to camera (+X > headPos.x when cam is at -X).
		CHECK( darkRig.lights[2].origin[0] > headPos[0] + 10.0f );
		// Bright room attenuates rig substantially vs dark room.
		CHECK( brightRig.lights[0].color[0] < darkRig.lights[0].color[0] * 0.55f );
	}

	// 5. AutoDirector: opening shot, Anti-Monotony (never > 2 identical consecutively), 5s reaction cutaway.
	{
		AutoDirectorState dir{};
		const ShotPreset firstLong = dir.DecideShot( 1, 2, 4.5f );
		CHECK( firstLong == ShotPreset::Establishing );

		AutoDirectorState dirShort{};
		const ShotPreset firstShort = dirShort.DecideShot( 1, 2, 2.5f );
		CHECK( firstShort == ShotPreset::TwoShot );

		ShotPreset prev1 = firstLong;
		ShotPreset prev2 = ShotPreset::Invalid;
		for ( int i = 0; i < 12; ++i )
		{
			const int spk = ( i % 2 == 0 ) ? 2 : 1;
			const int lst = ( i % 2 == 0 ) ? 1 : 2;
			const ShotPreset p = dir.DecideShot( spk, lst, 3.0f );
			CHECK( !( p == prev1 && p == prev2 ) ); // strict anti-monotony
			prev2 = prev1;
			prev1 = p;
		}

		// Monologue >= 5.0s triggers reaction cutaway at ~48% duration (1.4..2.2s).
		float reactDur = 0.0f;
		CHECK( !dir.ShouldTriggerReaction( 1.0f, 6.0f, reactDur ) );
		CHECK( dir.ShouldTriggerReaction( 3.0f, 6.0f, reactDur ) );
		CHECK( reactDur >= 1.4f && reactDur <= 2.2f );
		// Does not re-trigger on same monologue.
		CHECK( !dir.ShouldTriggerReaction( 3.5f, 6.0f, reactDur ) );
	}

	// 6. Open-V staging: comfortable spacing (64..96u) and +/-16 deg open facing toward camera side.
	{
		const float posA[3] = { 0.0f, 0.0f, 0.0f };
		const float posB[3] = { 160.0f, 0.0f, 0.0f };
		float outA[3], outB[3];
		float yawA = 0.0f, yawB = 0.0f;
		ComputeOpenVStaging( posA, posB, 80.0f, 1.0f, outA, yawA, outB, yawB );
		const float dist = std::hypot( outB[0] - outA[0], outB[1] - outA[1] );
		CHECK_NEAR( dist, 80.0f, 0.5f );
		// A faces +X (0 deg) opened +16 deg toward +Y; B faces -X (180 deg) opened -16 deg toward +Y (164 deg).
		CHECK_NEAR( yawA, 16.0f, 1.0f );
		CHECK_NEAR( yawB, 164.0f, 1.0f );
	}

	// 7. Seamless gameplay <-> cutscene blend pose.
	{
		const float aOrg[3] = { 0.0f, 0.0f, 0.0f };
		const float bOrg[3] = { 100.0f, 50.0f, 20.0f };
		const float aAng[3] = { 0.0f, 350.0f, 0.0f };
		const float bAng[3] = { 10.0f, 10.0f, 0.0f };
		float outOrg[3], outAng[3], outFov = 0.0f;

		EvalBlendPose( aOrg, aAng, 80.0f, bOrg, bAng, 40.0f, 0.5f, outOrg, outAng, outFov );
		CHECK_NEAR( outOrg[0], 50.0f, 1e-3f );
		CHECK_NEAR( outFov, 60.0f, 1e-3f );
		// Shortest-path slerp across 350 -> 10 deg must pass through 0 deg, NOT 180 deg!
		CHECK( std::fabs( NormalizeAngle180( outAng[1] ) ) < 1.0f );
	}

	if ( g_failures > 0 )
	{
		std::fprintf( stderr, "cin_shot_solver_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::puts( "cin_shot_solver_test: PASS" );
	return 0;
}
