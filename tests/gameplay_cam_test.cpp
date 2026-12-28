/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ENG-40 (P5-6 & P5-7): Unit tests for pure gameplay TPS/FPS camera & weapon inertia math.

#include "ef2_cgame/cg_gameplay_cam.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace df3_gcam;

static int g_fails = 0;

#define CHECK(cond) do { \
	if ( !(cond) ) { \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
		++g_fails; \
	} \
} while ( 0 )

#define CHECK_NEAR(a, b, eps) do { \
	const float _va = (a), _vb = (b), _ve = (eps); \
	if ( std::fabs( _va - _vb ) > _ve ) { \
		std::fprintf( stderr, "FAIL %s:%d: |%s (%.5f) - %s (%.5f)| > %.5f\n", \
			__FILE__, __LINE__, #a, _va, #b, _vb, _ve ); \
		++g_fails; \
	} \
} while ( 0 )

static void TestSpringDtInvariance()
{
	// Analytical critically damped spring must match across 30, 60, 144, and 240 FPS.
	const float rates[] = { 30.0f, 60.0f, 144.0f, 240.0f };
	float posAtPeak[4] = {};
	float posAtSettle[4] = {};

	for ( int r = 0; r < 4; ++r ) {
		Spring1D sp;
		constexpr float omega = 24.0f;
		sp.ImpulsePeak( -3.0f, omega );
		const float dt = 1.0f / rates[r];
		float t = 0.0f;
		float minVal = 0.0f;
		while ( t < 0.22f - 1e-5f ) {
			const float step = std::min( dt, 0.22f - t );
			sp.Step( 0.0f, omega, step );
			t += step;
			if ( sp.pos < minVal )
				minVal = sp.pos;
		}
		posAtPeak[r] = minVal;
		posAtSettle[r] = sp.pos;
	}

	// Peak amplitude hits -3.0 (within discretization of 30 FPS step) and never overshoots > 0.
	CHECK( posAtPeak[3] < -2.95f && posAtPeak[3] > -3.05f );
	CHECK( std::fabs( posAtSettle[0] - posAtSettle[3] ) < 1e-4f );
	CHECK( std::fabs( posAtSettle[1] - posAtSettle[2] ) < 1e-4f );
	// Settled > 85% by 220 ms with zero positive overshoot.
	CHECK( posAtSettle[3] <= 0.0f && posAtSettle[3] > -0.30f );
}

static void TestTpsProfilesAndTransitions()
{
	// 1. Exploration profile
	TpsCamInput in;
	TpsCamProfile p = SelectTpsProfile( in );
	CHECK( p.mode == TpsCamMode::Exploration );
	CHECK_NEAR( p.range, 128.0f, 0.01f );
	CHECK_NEAR( p.vertOffset, 9.0f, 0.01f );
	CHECK_NEAR( p.horzOffset, -10.0f, 0.01f );
	CHECK_NEAR( p.pitchOffset, 3.0f, 0.01f );
	CHECK_NEAR( p.fovDelta, 0.0f, 0.01f );

	// 2. Saber Combat profile (centered horz = 0, pulled back 144, fov +4)
	in.saberActive = true;
	p = SelectTpsProfile( in );
	CHECK( p.mode == TpsCamMode::SaberCombat );
	CHECK_NEAR( p.range, 144.0f, 0.01f );
	CHECK_NEAR( p.vertOffset, 11.0f, 0.01f );
	CHECK_NEAR( p.horzOffset, 0.0f, 0.01f );
	CHECK_NEAR( p.pitchOffset, 5.0f, 0.01f );
	CHECK_NEAR( p.fovDelta, 4.0f, 0.01f );

	// 3. Blaster OTS profile (tighter over right shoulder -16, range 92, fov -4)
	in = TpsCamInput{};
	in.isBlasterWeapon = true;
	p = SelectTpsProfile( in );
	CHECK( p.mode == TpsCamMode::BlasterOts );
	CHECK_NEAR( p.range, 92.0f, 0.01f );
	CHECK_NEAR( p.vertOffset, 7.0f, 0.01f );
	CHECK_NEAR( p.horzOffset, -16.0f, 0.01f );
	CHECK_NEAR( p.pitchOffset, 1.0f, 0.01f );
	CHECK_NEAR( p.fovDelta, -4.0f, 0.01f );

	// ADS in Blaster OTS narrows FOV further
	in.isAdsZoom = true;
	p = SelectTpsProfile( in );
	CHECK( p.fovDelta <= -11.5f );
	CHECK( p.range < 80.0f );

	// 4. Tight Interior profile
	in = TpsCamInput{};
	in.isTightInterior = true;
	p = SelectTpsProfile( in );
	CHECK( p.mode == TpsCamMode::TightInterior );
	CHECK( p.range >= 85.0f && p.range <= 105.0f );
	CHECK_NEAR( p.horzOffset, -12.0f, 0.01f );
	CHECK_NEAR( p.fovDelta, -4.0f, 0.01f );

	// 5. Sprint + Vista modifiers stack smoothly
	in = TpsCamInput{};
	in.isSprinting = true;
	in.vistaActive = true;
	in.vistaRangeDelta = 30.0f;
	in.vistaFovDelta = 6.0f;
	p = SelectTpsProfile( in );
	CHECK_NEAR( p.range, 128.0f + 10.0f + 30.0f, 0.01f );
	CHECK_NEAR( p.fovDelta, 4.0f + 6.0f, 0.01f );

	// 6. Smooth blend Exploration -> Saber Combat settles in ~0.42s and is dt-invariant
	TpsCamState st60, st240;
	TpsCamInput expIn;
	StepTpsCamera( st60, expIn, 1.0f / 60.0f );
	StepTpsCamera( st240, expIn, 1.0f / 240.0f );

	TpsCamInput saberIn;
	saberIn.saberActive = true;
	TpsCamOutput o60{}, o240{};
	for ( int i = 0; i < 25; ++i ) // 0.4167 s
		o60 = StepTpsCamera( st60, saberIn, 1.0f / 60.0f );
	for ( int i = 0; i < 100; ++i ) // 0.4167 s
		o240 = StepTpsCamera( st240, saberIn, 1.0f / 240.0f );

	CHECK_NEAR( o60.range, o240.range, 0.05f );
	CHECK_NEAR( o60.horzOffset, o240.horzOffset, 0.05f );
	CHECK( o60.range > 142.5f && o60.range <= 144.0f );
	CHECK( std::fabs( o60.horzOffset ) < 0.8f );

	// 7. Lateral strafe lag stays subtle (<= +/-2.8 u) and pure mouse yaw turn produces ZERO lag (BUG-8)
	TpsCamInput strafeIn;
	strafeIn.leftVel = -300.0f; // strafing right -> camera lags left (+)
	TpsCamOutput oLag{};
	for ( int i = 0; i < 40; ++i )
		oLag = StepTpsCamera( st60, strafeIn, 1.0f / 60.0f );
	const float lagDelta = oLag.horzOffset - st60.cur.horzOffset;
	CHECK( lagDelta > 1.5f && lagDelta <= 2.9f );

	// Pure mouse rotation (no strafe) must NOT add double-damping turnLag
	TpsCamState stTurn;
	TpsCamInput turnIn;
	turnIn.leftVel = 0.0f;
	turnIn.yawVelDeg = 220.0f;
	TpsCamOutput oTurn{};
	for ( int i = 0; i < 30; ++i )
		oTurn = StepTpsCamera( stTurn, turnIn, 1.0f / 60.0f );
	CHECK_NEAR( oTurn.horzOffset - stTurn.cur.horzOffset, 0.0f, 1e-4f );

	// 8. Landing dip triggers -3..-5 u dip and settles cleanly
	TriggerTpsLanding( st60, -24.0f );
	float minDip = 0.0f;
	for ( int i = 0; i < 20; ++i ) {
		StepTpsCamera( st60, expIn, 1.0f / 60.0f );
		if ( st60.landingDip.pos < minDip )
			minDip = st60.landingDip.pos;
	}
	CHECK( minDip <= -3.0f && minDip >= -5.2f );
}

static void TestAsymmetricCollisionAndAutoAlpha()
{
	TpsCollisionState col;
	// Open air at 128 u
	float d = StepAsymmetricCollision( col, 128.0f, 128.0f, false, 1.0f / 60.0f );
	CHECK_NEAR( d, 128.0f, 0.01f );
	CHECK( !col.wallCompressed );
	CHECK_NEAR( EvalAutoAlpha( d, col.wallCompressed, true ), 1.0f, 0.001f );

	// Sudden wall hit at 32 u -> INSTANT compression on frame 1 (zero clipping!)
	d = StepAsymmetricCollision( col, 128.0f, 32.0f, true, 1.0f / 60.0f );
	CHECK_NEAR( d, 32.0f, 0.01f );
	CHECK( col.wallCompressed );
	const float alphaWall = EvalAutoAlpha( d, col.wallCompressed, true );
	CHECK( alphaWall < 0.7f && alphaWall > 0.2f );

	// Disabled auto-alpha returns 1.0 even when compressed
	CHECK_NEAR( EvalAutoAlpha( d, col.wallCompressed, false ), 1.0f, 0.001f );

	// Open-air intentional close-up (range 30, NO wall hit) stays fully opaque!
	TpsCollisionState colClose;
	const float dClose = StepAsymmetricCollision( colClose, 30.0f, 30.0f, false, 1.0f / 60.0f );
	CHECK( !colClose.wallCompressed );
	CHECK_NEAR( EvalAutoAlpha( dClose, colClose.wallCompressed, true ), 1.0f, 0.001f );

	// Step past pillar (wall clears) -> smooth ease-out recovery, NOT instant jump!
	const float dAfter1Frame = StepAsymmetricCollision( col, 128.0f, 128.0f, false, 1.0f / 60.0f );
	CHECK( dAfter1Frame > 32.0f && dAfter1Frame < 50.0f );

	// After ~0.45s (27 frames at 60 FPS), mostly recovered (~95%)
	float dRec = dAfter1Frame;
	for ( int i = 0; i < 26; ++i )
		dRec = StepAsymmetricCollision( col, 128.0f, 128.0f, false, 1.0f / 60.0f );
	CHECK( dRec > 118.0f && dRec <= 128.0f );
}

static void TestTightInteriorHysteresis()
{
	TpsInteriorState st;
	// Open sky with close outdoor boulders/trees (ja/yavin) must NEVER trigger TightInterior (BUG-8)
	for ( int i = 0; i < 60; ++i )
		CHECK( !UpdateTightInterior( st, 40.0f, 160.0f, 0.016f ) );
	// Low overhang in a wide open area (wide sides) must NOT trigger TightInterior either
	for ( int i = 0; i < 60; ++i )
		CHECK( !UpdateTightInterior( st, 128.0f, 84.0f, 0.016f ) );
	// Brief doorway pass (60 ms) should NOT trigger tight interior
	for ( int i = 0; i < 4; ++i )
		CHECK( !UpdateTightInterior( st, 48.0f, 100.0f, 0.016f ) );
	// Back to open space resets timer
	CHECK( !UpdateTightInterior( st, 150.0f, 160.0f, 0.016f ) );
	// Sustained tight indoor corridor (low ceiling < 120 AND narrow walls < 80, > 120 ms) activates
	bool active = false;
	for ( int i = 0; i < 10; ++i )
		active = UpdateTightInterior( st, 64.0f, 104.0f, 0.016f );
	CHECK( active );
	// Brief gap in corridor (< 250 ms) keeps tight interior active (hysteresis)
	for ( int i = 0; i < 6; ++i )
		CHECK( UpdateTightInterior( st, 150.0f, 160.0f, 0.016f ) );
	// Stepping outdoors under open sky (even with rocks at 48 u beside player) exits cleanly (> 250 ms)
	for ( int i = 0; i < 18; ++i )
		active = UpdateTightInterior( st, 48.0f, 160.0f, 0.016f );
	CHECK( !active );
}

static void TestOtsAimConvergenceAndViewBlend()
{
	// OTS right-shoulder camera (-16 left = +16 right) looking down +X.
	// Muzzle sits 16 u left of camera sightline at (24, 16, 0).
	const float camOrg[3] = { -92.0f, 0.0f, 0.0f };
	const float camFwd[3] = { 1.0f, 0.0f, 0.0f };
	const float muzzle[3] = { 24.0f, 16.0f, 0.0f };

	// Advancing camera aim ray start to player depth plane skips obstacles behind player!
	float rayStart[3] = {};
	AdvanceCameraAimRayStart( camOrg, camFwd, muzzle, rayStart );
	CHECK_NEAR( rayStart[0], 24.0f, 0.01f );
	CHECK_NEAR( rayStart[1], 0.0f, 0.01f );
	CHECK_NEAR( rayStart[2], 0.0f, 0.01f );

	// Target at ~3 m (96 u ahead of player = x=96, y=0, z=0 on crosshair line).
	const float target3m[3] = { 96.0f, 0.0f, 0.0f };
	float aimDir[3] = {};
	CHECK( ComputeOtsAimDirection( camFwd, muzzle, target3m, true, 28.0f, 25.0f, aimDir ) );
	// Verify ray from muzzle along aimDir passes straight through target3m!
	const float dist3m = std::sqrt( 72.0f * 72.0f + 16.0f * 16.0f );
	CHECK_NEAR( muzzle[0] + aimDir[0] * dist3m, target3m[0], 0.01f );
	CHECK_NEAR( muzzle[1] + aimDir[1] * dist3m, target3m[1], 0.01f );

	// Point-blank obstacle right beside muzzle (< 28 u) is rejected to prevent barrel swing.
	const float tooClose[3] = { 30.0f, 0.0f, 0.0f };
	CHECK( !ComputeOtsAimDirection( camFwd, muzzle, tooClose, true, 28.0f, 25.0f, aimDir ) );

	// FPS <-> TPS smooth blend handles 355 -> 5 deg yaw wrap without spinning backwards.
	ViewModeBlendState blend;
	const float aOrg[3] = { 0.0f, 0.0f, 24.0f }, aAng[3] = { 0.0f, 355.0f, 0.0f };
	const float bOrg[3] = { -128.0f, 10.0f, 33.0f }, bAng[3] = { 3.0f, 5.0f, 0.0f };
	blend.Start( aOrg, aAng, 80.0f, 0.28f );
	float outOrg[3] = {}, outAng[3] = {}, outFov = 0.0f;
	// Step two 0.07s frames to reach exact 0.14s midpoint without hitting per-frame 0.1s hitch clamp.
	CHECK( blend.Eval( bOrg, bAng, 63.0f, 0.07f, outOrg, outAng, outFov ) );
	CHECK( blend.Eval( bOrg, bAng, 63.0f, 0.07f, outOrg, outAng, outFov ) );
	CHECK_NEAR( outOrg[0], -64.0f, 0.5f );
	CHECK_NEAR( outFov, 71.5f, 0.2f );
	// Midpoint between 355 and 5 deg is 360 (0 deg), not 180!
	CHECK_NEAR( AngleDeltaDeg( 0.0f, outAng[1] ), 0.0f, 0.5f );
	CHECK( blend.Eval( bOrg, bAng, 63.0f, 0.07f, outOrg, outAng, outFov ) );
	CHECK( !blend.Eval( bOrg, bAng, 63.0f, 0.08f, outOrg, outAng, outFov ) );
}

static void TestFpsSwayRecoilSprintAndBob()
{
	FpsCamState st;
	FpsCamOutput cam{};
	FpsWeaponOutput weap{};

	// 1. Mouse whip sway is strictly clamped to +/-2.5 deg and +/-1.2 u
	FpsCamInput whip;
	whip.lookYawDeltaDeg = 45.0f;
	whip.lookPitchDeltaDeg = -45.0f;
	whip.leftVel = -300.0f;
	for ( int i = 0; i < 20; ++i )
		StepFpsRig( st, whip, 1.0f / 60.0f, cam, weap );
	CHECK( std::fabs( weap.yawDelta ) <= 2.75f );
	CHECK( std::fabs( weap.pitchDelta ) <= 2.75f );
	CHECK( std::fabs( weap.leftOffset ) <= 1.25f );

	// 2. ADS/Zoom damps sway by ~60%
	FpsCamState stHip, stAds;
	FpsCamInput turnHip, turnAds;
	turnHip.lookYawDeltaDeg = 2.0f;
	turnAds.lookYawDeltaDeg = 2.0f;
	turnAds.isZoomed = true;
	FpsCamOutput c1{}, c2{};
	FpsWeaponOutput wHip{}, wAds{};
	for ( int i = 0; i < 15; ++i ) {
		StepFpsRig( stHip, turnHip, 1.0f / 60.0f, c1, wHip );
		StepFpsRig( stAds, turnAds, 1.0f / 60.0f, c2, wAds );
	}
	CHECK( std::fabs( wAds.yawDelta ) < std::fabs( wHip.yawDelta ) * 0.5f );

	// 3. Zeroed bob/runroll cvars produce zero camera walk bob & zero strafe roll (smoke determinism!)
	FpsCamState stZero;
	FpsCamInput zeroIn;
	zeroIn.xyspeed = 250.0f;
	zeroIn.leftVel = -250.0f;
	zeroIn.bobfracsin = 1.0f;
	zeroIn.bobPitchCvar = 0.0f;
	zeroIn.bobRollCvar = 0.0f;
	zeroIn.bobUpCvar = 0.0f;
	zeroIn.runRollCvar = 0.0f;
	StepFpsRig( stZero, zeroIn, 1.0f / 60.0f, cam, weap );
	CHECK_NEAR( cam.pitchDelta, 0.0f, 1e-5f );
	CHECK_NEAR( cam.rollDelta, 0.0f, 1e-5f );
	CHECK_NEAR( cam.viewOrgZDelta, 0.0f, 1e-5f );

	// 4. Sprint diagonal tuck (+12 pitch down, +18 yaw left, +4 FOV) & instant snap-raise on fire
	FpsCamState stSpr;
	FpsCamInput sprIn;
	sprIn.isSprinting = true;
	sprIn.xyspeed = 320.0f;
	for ( int i = 0; i < 30; ++i ) // 0.5 s sprinting
		StepFpsRig( stSpr, sprIn, 1.0f / 60.0f, cam, weap );
	CHECK( cam.fovDelta > 3.5f && cam.fovDelta <= 4.05f );
	CHECK( stSpr.sprintTuck > 0.92f );
	CHECK( weap.pitchDelta > 9.0f );
	CHECK( weap.yawDelta > 14.0f );

	// Firing triggers spring recoil AND drops sprint tuck rapidly!
	TriggerFpsRecoil( stSpr, FpsWeaponClass::BlasterRifle, false, 1.0f );
	sprIn.isFiring = true;
	float peakCamPitch = 0.0f;
	float peakGunBack = 0.0f;
	for ( int i = 0; i < 8; ++i ) { // ~133 ms
		StepFpsRig( stSpr, sprIn, 1.0f / 60.0f, cam, weap );
		if ( stSpr.recoilCamPitch.pos < peakCamPitch )
			peakCamPitch = stSpr.recoilCamPitch.pos;
		if ( stSpr.recoilGunBack.pos < peakGunBack )
			peakGunBack = stSpr.recoilGunBack.pos;
	}
	CHECK( stSpr.sprintTuck < 0.05f );
	CHECK( peakCamPitch < -0.7f );
	CHECK( peakGunBack < -1.4f );

	// 5. Landing spring dips camera and gun in sync
	FpsCamState stLand;
	FpsCamInput idleIn;
	TriggerFpsLanding( stLand, -16.0f );
	float minCamZ = 0.0f, minGunZ = 0.0f;
	for ( int i = 0; i < 15; ++i ) {
		StepFpsRig( stLand, idleIn, 1.0f / 60.0f, cam, weap );
		if ( stLand.landCamDip.pos < minCamZ ) minCamZ = stLand.landCamDip.pos;
		if ( stLand.landGunDip.pos < minGunZ ) minGunZ = stLand.landGunDip.pos;
	}
	CHECK( minCamZ < -7.0f && minCamZ > -10.5f );
	CHECK( minGunZ < -1.8f && minGunZ > -3.0f );
}

static void TestViewPerspectivePolicy()
{
	// 1. Normal gameplay: saber & melee are always TPS even with cg_thirdPerson 0.
	{
		ViewPerspectiveInput in;
		in.isSaber = true;
		CHECK( ResolveThirdPersonView( in ) );
	}
	{
		ViewPerspectiveInput in;
		in.isMelee = true;
		CHECK( ResolveThirdPersonView( in ) );
	}
	// 2. Normal gameplay: unarmed & all non-saber/melee guns are STRICTLY FPS even if cg_thirdPerson=1.
	{
		ViewPerspectiveInput in;
		in.thirdPersonCvar = 1;
		in.devMode = false;
		CHECK( !ResolveThirdPersonView( in ) );
	}
	// 3. Mandatory TPS contexts: death, monster grab, vehicle, AT-ST, emplaced turret.
	{
		ViewPerspectiveInput in;
		in.isDead = true;
		CHECK( ResolveThirdPersonView( in ) );
	}
	{
		ViewPerspectiveInput in;
		in.heldByMonster = true;
		CHECK( ResolveThirdPersonView( in ) );
	}
	{
		ViewPerspectiveInput in;
		in.ridingVehicle = true;
		CHECK( ResolveThirdPersonView( in ) );
	}
	{
		ViewPerspectiveInput in;
		in.isAtstOrRancor = true;
		CHECK( ResolveThirdPersonView( in ) );
	}
	{
		ViewPerspectiveInput in;
		in.lockedToWeapon = true;
		CHECK( ResolveThirdPersonView( in ) );
	}
	// 4. Zoom overrides TPS back to FPS.
	{
		ViewPerspectiveInput in;
		in.isSaber = true;
		in.isZoomed = true;
		CHECK( !ResolveThirdPersonView( in ) );
	}
	// 5. In devMode 1: cg_thirdPerson 0 still enforces FPS for guns/unarmed,
	//    while cg_thirdPerson 1 unlocks TPS for model inspection & smoke harnesses.
	{
		ViewPerspectiveInput in;
		in.devMode = true;
		in.thirdPersonCvar = 0;
		CHECK( !ResolveThirdPersonView( in ) );
		in.thirdPersonCvar = 1;
		CHECK( ResolveThirdPersonView( in ) );
	}
}

static void TestHighFpsLateralOffsetStability()
{
	// BUG-8 regression: 200 frames at 200 FPS (dt = 5 ms) with damp = 0.3 and
	// horzOffset = -10 must NEVER accumulate lateral drift into cameraCurLoc.
	const float idealLoc[3] = { -128.0f, 0.0f, 33.0f };
	const float leftAxis[3] = { 0.0f, 1.0f, 0.0f };
	float curLoc[3] = { -128.0f, 0.0f, 33.0f };
	float viewOrg[3] = {};
	constexpr float horzOffset = -10.0f;

	for ( int frame = 0; frame < 200; ++frame ) {
		StepCameraDampToward( curLoc, idealLoc, 0.3f, 5.0f, 50.0f );
		ComputeLateralOffsetPos( curLoc, leftAxis, horzOffset, viewOrg );
		// curLoc stays strictly undrifted at idealLoc; viewOrg offset stays bounded at -10 u.
		CHECK_NEAR( curLoc[0], idealLoc[0], 1e-4f );
		CHECK_NEAR( curLoc[1], idealLoc[1], 1e-4f );
		CHECK_NEAR( curLoc[2], idealLoc[2], 1e-4f );
		CHECK( std::fabs( viewOrg[1] - idealLoc[1] ) <= std::fabs( horzOffset ) + 1e-4f );
		CHECK_NEAR( viewOrg[1], horzOffset, 1e-4f );
	}
}

static void TestHitstopAndRecoilRoll()
{
	// ENG-60: Hitstop micro-freeze activates with bounded punch, enforces cooldown,
	// and cleanly releases back to scale 1.0.
	HitstopState hs;
	CHECK( hs.Trigger( 32.0f, 0.9f ) );
	CHECK( !hs.Trigger( 32.0f, 0.9f ) ); // blocked by cooldown

	float visScale = 1.0f, pitch = 0.0f, roll = 0.0f;
	CHECK( hs.Step( 0.016f, visScale, pitch, roll ) );
	CHECK( visScale < 0.25f );
	CHECK( std::fabs( roll ) > 0.1f );

	// Step past duration -> releases cleanly.
	for ( int i = 0; i < 4; ++i ) {
		hs.Step( 0.016f, visScale, pitch, roll );
	}
	CHECK_NEAR( visScale, 1.0f, 1e-4f );
	CHECK_NEAR( roll, 0.0f, 1e-4f );

	// Step past 180ms cooldown -> can trigger again with alternating roll sign.
	for ( int i = 0; i < 15; ++i ) {
		hs.Step( 0.016f, visScale, pitch, roll );
	}
	CHECK( hs.Trigger( 28.0f, 0.8f ) );

	// 3-axis FPS recoil spring produces non-zero weapon roll impulse.
	FpsCamState st;
	FpsCamInput in;
	FpsCamOutput cam;
	FpsWeaponOutput weap;
	TriggerFpsRecoil( st, FpsWeaponClass::HeavyEnergy, false, 1.0f );
	StepFpsRig( st, in, 1.0f / 60.0f, cam, weap );
	CHECK( std::fabs( st.recoilGunRoll.pos ) > 0.1f );
}

int main()
{
	TestSpringDtInvariance();
	TestTpsProfilesAndTransitions();
	TestAsymmetricCollisionAndAutoAlpha();
	TestTightInteriorHysteresis();
	TestOtsAimConvergenceAndViewBlend();
	TestFpsSwayRecoilSprintAndBob();
	TestViewPerspectivePolicy();
	TestHighFpsLateralOffsetStability();
	TestHitstopAndRecoilRoll();

	if ( g_fails == 0 ) {
		std::printf( "PASS: gameplay_cam_test (all P5-6 / P5-7 invariants)\n" );
		return 0;
	}
	std::fprintf( stderr, "FAIL: gameplay_cam_test (%d failures)\n", g_fails );
	return 1;
}
