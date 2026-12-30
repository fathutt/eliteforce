/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// MOV-01 unit tests: Tactical Slide, FBA slide framing, slide camera drop/roll,
// Kinetic Melee Bash, Personal Shield Discharge, EVA Thruster Dash, and
// Newtonian Zero-G weapon recoil.

#include "src/game/cgame/cg_camera.h"
#include "src/game/cgame/cg_firstperson_body.h"
#include "src/game/sim/zerog_system.h"
#include "src/server/hz_server.h"

#include <cmath>
#include <cstdio>

namespace
{

int gChecks = 0;
int gFails = 0;

#define CHECK( cond )                                                                         \
	do                                                                                        \
	{                                                                                         \
		++gChecks;                                                                            \
		if ( !( cond ) )                                                                      \
		{                                                                                     \
			++gFails;                                                                         \
			std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond );            \
		}                                                                                     \
	} while ( 0 )

float Dot3( const float a[3], const float b[3] )
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

float Len3( const float a[3] )
{
	return std::sqrt( Dot3( a, a ) );
}

bool AllFinite3( const float a[3] )
{
	return std::isfinite( a[0] ) && std::isfinite( a[1] ) && std::isfinite( a[2] );
}

void TestTacticalSlide()
{
	auto& zg = hz_sim::ZeroGSystem::Get();
	zg.Reset();

	const float floorUp[3] = { 0.0f, 0.0f, 1.0f };
	float hullH = 96.0f;

	// 1. Speed below 170 u/s must NOT trigger slide.
	float slowVel[3] = { 150.0f, 0.0f, 0.0f };
	CHECK( !zg.StepSlide( true, true, false, floorUp, slowVel, 0.016f, &hullH ) );
	CHECK( !zg.IsSliding() );

	// 2. Speed >= 170 u/s + grounded + crouch triggers slide with boosted speed & 49u Jefferies clearance.
	float vel[3] = { 220.0f, 0.0f, 0.0f };
	CHECK( zg.StepSlide( true, true, false, floorUp, vel, 0.016f, &hullH ) );
	CHECK( zg.IsSliding() );
	CHECK( std::fabs( vel[0] - 340.0f ) < 1e-2f ); // clamp(220 * 1.38 = 303.6, 340, 460) -> 340
	CHECK( hullH <= 49.01f && hullH < 52.0f );     // fits 52u Jefferies tubes

	// 3. Smooth exponential friction decay and slide camera blend/roll.
	const float startSpeed = Len3( vel );
	for ( int i = 0; i < 15; ++i )
	{
		zg.StepSlide( true, true, false, floorUp, vel, 0.02f, &hullH );
	}
	CHECK( zg.IsSliding() );
	const float midSpeed = Len3( vel );
	CHECK( midSpeed < startSpeed && midSpeed > 200.0f );
	CHECK( zg.GetSlideFrac() > 0.85f );
	CHECK( std::fabs( zg.GetSlideRollDeg() ) > 4.5f && std::fabs( zg.GetSlideRollDeg() ) <= 5.55f );

	// 4. Frame-rate independence: stepping 0.30s in 10ms vs 20ms steps decays identically.
	zg.Reset();
	float velA[3] = { 300.0f, 0.0f, 0.0f };
	zg.StepSlide( true, true, false, floorUp, velA, 0.016f );
	for ( int i = 0; i < 15; ++i )
		zg.StepSlide( true, true, false, floorUp, velA, 0.02f );

	zg.Reset();
	float velB[3] = { 300.0f, 0.0f, 0.0f };
	zg.StepSlide( true, true, false, floorUp, velB, 0.016f );
	for ( int i = 0; i < 30; ++i )
		zg.StepSlide( true, true, false, floorUp, velB, 0.01f );
	CHECK( std::fabs( velA[0] - velB[0] ) < 0.5f );

	// 5. Slide finishes cleanly after 0.62s and enforces 0.9s cooldown.
	for ( int i = 0; i < 40; ++i )
		zg.StepSlide( true, true, false, floorUp, velB, 0.02f );
	CHECK( !zg.IsSliding() );

	// Immediately attempting another slide during cooldown is rejected.
	float retryVel[3] = { 280.0f, 0.0f, 0.0f };
	for ( int i = 0; i < 10; ++i ) // 0.2s < 0.9s cooldown
		zg.StepSlide( true, true, false, floorUp, retryVel, 0.02f );
	CHECK( !zg.IsSliding() );

	// After full 0.9s cooldown expires, slide triggers again (and clamps max speed to 460 u/s).
	for ( int i = 0; i < 40; ++i ) // +0.8s -> total 1.0s > 0.9s
		zg.StepSlide( true, false, false, floorUp, retryVel, 0.02f );
	float fastVel[3] = { 400.0f, 0.0f, 0.0f };
	CHECK( zg.StepSlide( true, true, false, floorUp, fastVel, 0.02f ) );
	CHECK( std::fabs( fastVel[0] - 460.0f ) < 1e-2f );

	// 6. Early jump cancels slide cleanly with +40 u/s bunny-hop momentum preserve.
	const float preJumpSpeed = fastVel[0];
	bool jumpCancelled = false;
	CHECK( !zg.StepSlide( true, true, true, floorUp, fastVel, 0.016f, &hullH, &jumpCancelled ) );
	CHECK( jumpCancelled );
	CHECK( !zg.IsSliding() );
	CHECK( std::fabs( fastVel[0] - ( preJumpSpeed + 40.0f ) ) < 1e-2f );

	// 7. ZEROG-02 mag-locked slide on vertical +X wall stays tangent to wall plane.
	zg.Reset();
	const float wallN[3] = { 1.0f, 0.0f, 0.0f };
	float wallVel[3] = { 0.0f, 250.0f, 0.0f };
	CHECK( zg.StepSlide( true, true, false, wallN, wallVel, 0.016f ) );
	CHECK( std::fabs( wallVel[0] ) < 1e-4f );
	CHECK( wallVel[1] >= 340.0f );
}

void TestFbaAndCameraSlideFraming()
{
	// 1. FBA FirstPersonBodyController slide framing (outstretched legs visible, zero NaN).
	hz_fba::FirstPersonBodyController ctrl;
	hz_fba::FirstPersonBodyInput in{};
	in.playerOrigin[0] = 50.0f;
	in.playerOrigin[1] = 20.0f;
	in.playerOrigin[2] = 0.0f;
	in.velocity[0] = 360.0f;
	in.viewYawDeg = 0.0f;
	in.viewPitchDeg = 0.0f;

	const auto standPose = ctrl.Update( in, 0.016f );
	CHECK( standPose.active );
	CHECK( standPose.backOffsetUnits > 10.0f );
	CHECK( std::fabs( standPose.slidePitchOffsetDeg ) < 1e-4f );

	in.sliding = true;
	in.slideFrac = 1.0f;
	in.viewPitchDeg = 0.0f;
	const auto slideLevel = ctrl.Update( in, 0.016f );
	CHECK( slideLevel.active );
	CHECK( slideLevel.backOffsetUnits >= -2.01f && slideLevel.backOffsetUnits <= 1.51f );
	CHECK( slideLevel.slidePitchOffsetDeg < -20.0f );
	CHECK( AllFinite3( slideLevel.origin ) );
	CHECK( AllFinite3( slideLevel.axis[0] ) && AllFinite3( slideLevel.axis[1] ) && AllFinite3( slideLevel.axis[2] ) );
	CHECK( std::fabs( Len3( slideLevel.axis[0] ) - 1.0f ) < 1e-3f );
	CHECK( std::fabs( Len3( slideLevel.axis[1] ) - 1.0f ) < 1e-3f );
	CHECK( std::fabs( Len3( slideLevel.axis[2] ) - 1.0f ) < 1e-3f );
	CHECK( std::fabs( Dot3( slideLevel.axis[0], slideLevel.axis[2] ) ) < 1e-3f );

	in.viewPitchDeg = 60.0f;
	const auto slideLookDown = ctrl.Update( in, 0.016f );
	CHECK( slideLookDown.backOffsetUnits < 0.0f && slideLookDown.backOffsetUnits >= -2.01f );

	// 2. CG_Camera slide drop (-18u along up) and subtle roll (~5.0 deg).
	CG_Camera_Init( nullptr );
	hz_sv::PlayerSnapshot ps{};
	ps.valid = true;
	ps.origin[0] = 0.0f;
	ps.origin[1] = 0.0f;
	ps.origin[2] = 0.0f;
	ps.viewheight = 43.0f;
	ps.fov = 90.0f;
	ps.health = 100;
	ps.pmFlags = 1; // PMF_DUCKED
	ps.velocity[0] = 100.0f;

	CameraFrameOutput baseCam{};
	for ( int i = 0; i < 30; ++i )
		CG_Camera_EvaluateFrame( ps, 1920, 1080, 0.016f, 16000 * ( i + 1 ), baseCam );
	CHECK( !baseCam.isSliding );
	CHECK( baseCam.slideFrac < 0.01f );

	ps.velocity[0] = 360.0f;
	CameraFrameOutput slideCam{};
	for ( int i = 0; i < 30; ++i )
		CG_Camera_EvaluateFrame( ps, 1920, 1080, 0.016f, 600000 + 16000 * i, slideCam );
	CHECK( slideCam.isSliding );
	CHECK( slideCam.slideFrac > 0.90f );
	CHECK( ( baseCam.viewOrg[2] - slideCam.viewOrg[2] ) > 15.5f ); // ~18u drop
	CHECK( std::fabs( slideCam.viewAng[2] ) > 4.2f && std::fabs( slideCam.viewAng[2] ) < 6.0f );
}

void TestKineticBashAndShieldDischarge()
{
	auto& zg = hz_sim::ZeroGSystem::Get();
	zg.Reset();

	// 1. Kinetic Melee Bash: cooldown, range, damage, knockback, kinetic flag.
	const float eye[3] = { 10.0f, 20.0f, 85.0f };
	const float aim[3] = { 1.0f, 0.0f, 0.0f };
	hz_sim::KineticBashResult bash{};
	CHECK( zg.TryKineticBash( eye, aim, 1.0f, bash ) );
	CHECK( bash.triggered );
	CHECK( bash.kinetic );
	CHECK( std::fabs( bash.range - 84.0f ) < 1e-3f );
	CHECK( std::fabs( bash.damage - 45.0f ) < 1e-3f );
	CHECK( std::fabs( bash.knockbackSpeed - 340.0f ) < 1e-3f );
	CHECK( std::fabs( bash.impulseVel[0] - 340.0f ) < 1e-2f );

	// Cooldown (0.45s) rejects early repeat, accepts after 0.45s.
	CHECK( !zg.TryKineticBash( eye, aim, 1.25f, bash ) );
	CHECK( !bash.triggered );
	CHECK( zg.TryKineticBash( eye, aim, 1.46f, bash ) );
	CHECK( bash.triggered );

	// 2. Personal Shield Discharge: armor threshold (< 20 rejected), consumption, radial scaling, EVA thrust.
	const float pos[3] = { 0.0f, 0.0f, 0.0f };
	float lowArmor = 19.5f;
	hz_sim::ShieldDischargeResult sd{};
	CHECK( !zg.TryShieldDischarge( pos, aim, lowArmor, false, 2.0f, sd ) );
	CHECK( !sd.triggered );
	CHECK( std::fabs( lowArmor - 19.5f ) < 1e-3f );

	float armor = 80.0f;
	CHECK( zg.TryShieldDischarge( pos, aim, armor, false, 2.0f, sd ) );
	CHECK( sd.triggered );
	CHECK( std::fabs( armor - 0.0f ) < 1e-3f );
	CHECK( std::fabs( sd.armorConsumed - 80.0f ) < 1e-3f );
	CHECK( std::fabs( sd.radius - ( 180.0f + 1.2f * 80.0f ) ) < 1e-2f );
	CHECK( std::fabs( sd.knockbackSpeed - ( 260.0f + 2.4f * 80.0f ) ) < 1e-2f );
	CHECK( std::fabs( sd.damage - ( 18.0f + 0.45f * 80.0f ) ) < 1e-2f );
	CHECK( Len3( sd.evaRecoilVel ) < 1e-4f );

	// 2.5s cooldown blocks early reuse.
	float moreArmor = 100.0f;
	CHECK( !zg.TryShieldDischarge( pos, aim, moreArmor, true, 3.5f, sd ) );
	CHECK( std::fabs( moreArmor - 100.0f ) < 1e-3f );

	// In open EVA after cooldown, caps consumption at 100 and applies Newtonian backward thrust.
	float evaArmor = 150.0f;
	CHECK( zg.TryShieldDischarge( pos, aim, evaArmor, true, 4.6f, sd ) );
	CHECK( sd.triggered );
	CHECK( std::fabs( sd.armorConsumed - 100.0f ) < 1e-3f );
	CHECK( std::fabs( evaArmor - 50.0f ) < 1e-3f );
	CHECK( std::fabs( sd.evaRecoilVel[0] + ( 140.0f + 1.6f * 100.0f ) ) < 1e-2f );
}

void TestEvaDashAndNewtonianRecoil()
{
	auto& zg = hz_sim::ZeroGSystem::Get();
	zg.Reset();

	const float wish[3] = { 0.0f, 3.0f, 4.0f }; // length 5 -> (0, 0.6, 0.8)
	const float aim[3] = { 1.0f, 0.0f, 0.0f };
	float delta[3]{};

	// Grounded & MagLock disallow EVA dash and return zero weapon recoil.
	zg.GetPlayerStateMutable().mode = hz_sim::ZeroGMode::Gravity;
	CHECK( !zg.TryEvaDash( wish, delta, 1.0f ) );
	CHECK( zg.ComputeEvaWeaponRecoil( "PhotonBurst", aim, delta ) == 0.0f );

	zg.GetPlayerStateMutable().mode = hz_sim::ZeroGMode::MagLock;
	CHECK( !zg.TryEvaDash( wish, delta, 1.0f ) );
	CHECK( zg.ComputeEvaWeaponRecoil( "PhotonBurst", aim, delta ) == 0.0f );

	// Open EVA enables 265 u/s dash with 1.6s cooldown & zero-wish fallback.
	zg.GetPlayerStateMutable().mode = hz_sim::ZeroGMode::EvaFreeFloat;
	CHECK( zg.TryEvaDash( wish, delta, 1.0f ) );
	CHECK( std::fabs( Len3( delta ) - 265.0f ) < 1e-2f );
	CHECK( std::fabs( delta[1] - 265.0f * 0.6f ) < 1e-2f );
	CHECK( std::fabs( delta[2] - 265.0f * 0.8f ) < 1e-2f );

	// Rejected during 1.6s cooldown.
	CHECK( !zg.TryEvaDash( wish, delta, 2.0f ) );

	// Zero wishDir falls back to camera forward after cooldown.
	const float zeroWish[3] = { 0.0f, 0.0f, 0.0f };
	const float camFwd[3] = { 0.0f, 1.0f, 0.0f };
	CHECK( zg.TryEvaDash( zeroWish, delta, 2.65f, camFwd ) );
	CHECK( std::fabs( delta[1] - 265.0f ) < 1e-2f );

	// Newtonian weapon recoil scaling: heavy photon >> compression >> light phaser, along -aimDir.
	float photonDelta[3]{}, compDelta[3]{}, phaserDelta[3]{};
	const float photonMag = zg.ComputeEvaWeaponRecoil( "PhotonBurst", aim, photonDelta );
	const float compMag = zg.ComputeEvaWeaponRecoil( "CompressionRifle", aim, compDelta );
	const float phaserMag = zg.ComputeEvaWeaponRecoil( "Phaser", aim, phaserDelta );

	CHECK( photonMag >= 140.0f && photonMag <= 165.0f );
	CHECK( compMag >= 60.0f && compMag <= 165.0f );
	CHECK( std::fabs( phaserMag - 14.0f ) < 1e-2f );
	CHECK( photonMag > compMag && compMag > phaserMag );
	CHECK( photonDelta[0] < -140.0f && phaserDelta[0] < -13.5f );

	float evaVel[3] = { 50.0f, 0.0f, 0.0f };
	CHECK( zg.ApplyEvaWeaponRecoil( "GrenadeLauncher", aim, evaVel ) );
	CHECK( evaVel[0] < 50.0f - 60.0f );
}

} // namespace

int main()
{
	TestTacticalSlide();
	TestFbaAndCameraSlideFraming();
	TestKineticBashAndShieldDischarge();
	TestEvaDashAndNewtonianRecoil();
	if ( gFails > 0 )
	{
		std::fprintf( stderr, "mov01_movement_test: %d of %d checks failed\n", gFails, gChecks );
		return 1;
	}
	std::printf( "mov01_movement_test: %d checks passed\n", gChecks );
	return 0;
}
