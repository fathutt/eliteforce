/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ENG-44 (BUG-12): Unit tests for 3-layer dynamic & contact character shadow math.

#include "render/vulkan/tr_char_shadows.h"

#include <cmath>
#include <cstdio>

using namespace df3::char_shadows;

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

static void TestWorldAabbAndLightIntersection()
{
	// 90 deg CCW rotation around +Z with scale 2 on X/Y: local X -> +2*worldY, local Y -> -2*worldX.
	const float origin[3] = { 100.0f, 50.0f, 10.0f };
	const float axis[3][3] = {
		{  0.0f, 2.0f, 0.0f },
		{ -2.0f, 0.0f, 0.0f },
		{  0.0f, 0.0f, 1.0f }
	};
	const float lMin[3] = { -10.0f, -5.0f, -24.0f };
	const float lMax[3] = {  20.0f,  8.0f,  40.0f };
	float wMin[3], wMax[3];
	ComputeEntityWorldAabb( origin, axis, lMin, lMax, wMin, wMax );

	CHECK_NEAR( wMin[0], 100.0f - 16.0f, 1e-4f );
	CHECK_NEAR( wMax[0], 100.0f + 10.0f, 1e-4f );
	CHECK_NEAR( wMin[1],  50.0f - 20.0f, 1e-4f );
	CHECK_NEAR( wMax[1],  50.0f + 40.0f, 1e-4f );
	CHECK_NEAR( wMin[2],  10.0f - 24.0f, 1e-4f );
	CHECK_NEAR( wMax[2],  10.0f + 40.0f, 1e-4f );

	// Point light overlapping vs outside
	const float nearLight[3] = { 130.0f, 60.0f, 20.0f };
	const float farLight[3]  = { 500.0f, 500.0f, 20.0f };
	CHECK( AabbIntersectsLightWorld( wMin, wMax, nearLight, nearLight, 50.0f, false ) );
	CHECK( !AabbIntersectsLightWorld( wMin, wMax, farLight, farLight, 50.0f, false ) );

	// Linear sun cascade capsule overlapping vs outside
	const float segA[3] = { 100.0f, 50.0f, 0.0f };
	const float segB[3] = { 300.0f, 250.0f, 600.0f };
	CHECK( AabbIntersectsLightWorld( wMin, wMax, segA, segB, 100.0f, true ) );
	const float segFarA[3] = { -1000.0f, -1000.0f, 0.0f };
	const float segFarB[3] = { -900.0f, -900.0f, 500.0f };
	CHECK( !AabbIntersectsLightWorld( wMin, wMax, segFarA, segFarB, 100.0f, true ) );
}

static void TestDynamicSunShadowBox()
{
	const float focusA[3] = { 250.0f, -120.0f, 40.0f };
	const float sunDir[3] = { 0.35f, -0.45f, 0.82f };
	constexpr float halfExtent = 480.0f;
	constexpr int tilePx = 1024;
	constexpr float depthPad = 1024.0f;

	float viewA[16], projA[16], depthA = 0.0f;
	float cullA0[3], cullA1[3], cullRA = 0.0f;
	FitDynamicSunShadowBox( focusA, sunDir, halfExtent, tilePx, depthPad,
		viewA, projA, &depthA, cullA0, cullA1, &cullRA );

	CHECK_NEAR( depthA, 2.0f * halfExtent + depthPad, 1e-3f );
	CHECK( cullRA > halfExtent * 1.5f );

	// Focus point projects strictly near the center of clip space with reversed-Z depth in (0, 1).
	float mvp[16];
	SunMatMul( viewA, projA, mvp );
	const float cx = mvp[0] * focusA[0] + mvp[4] * focusA[1] + mvp[8] * focusA[2] + mvp[12];
	const float cy = mvp[1] * focusA[0] + mvp[5] * focusA[1] + mvp[9] * focusA[2] + mvp[13];
	const float cz = mvp[2] * focusA[0] + mvp[6] * focusA[1] + mvp[10] * focusA[2] + mvp[14];
	CHECK( std::fabs( cx ) < 0.05f && std::fabs( cy ) < 0.05f );
	CHECK( cz > 0.1f && cz < 0.9f );

	// A point closer to the sun must have LARGER reversed-Z clip depth than focusA.
	const float higher[3] = { focusA[0] + sunDir[0] * 40.0f, focusA[1] + sunDir[1] * 40.0f, focusA[2] + sunDir[2] * 40.0f };
	const float czHigh = mvp[2] * higher[0] + mvp[6] * higher[1] + mvp[10] * higher[2] + mvp[14];
	CHECK( czHigh > cz + 0.01f );

	// Sub-texel camera jitter (0.1 texel) must keep view matrix bit-stable (zero shimmer).
	const float texel = ( 2.0f * halfExtent ) / (float)tilePx;
	const float focusB[3] = { focusA[0] + texel * 0.10f, focusA[1] - texel * 0.08f, focusA[2] + texel * 0.05f };
	float viewB[16], projB[16], depthB = 0.0f;
	float cullB0[3], cullB1[3], cullRB = 0.0f;
	FitDynamicSunShadowBox( focusB, sunDir, halfExtent, tilePx, depthPad,
		viewB, projB, &depthB, cullB0, cullB1, &cullRB );
	for ( int i = 0; i < 16; ++i ) {
		CHECK_NEAR( viewA[i], viewB[i], 1e-4f );
		CHECK_NEAR( projA[i], projB[i], 1e-4f );
	}
}

static void TestBakedShadowStrength()
{
	const float zeroSun[3] = { 0.0f, 0.0f, 0.0f };
	CHECK_NEAR( ComputeBakedDynamicShadowStrength( zeroSun ), 0.0f, 1e-5f );

	// Night Yavin moonlight (0.045, 0.058, 0.088): gentle but clearly visible moonlight shadow.
	const float moonSun[3] = { 0.045f, 0.058f, 0.088f };
	const float moonStr = ComputeBakedDynamicShadowStrength( moonSun );
	CHECK( moonStr >= 0.35f && moonStr <= 0.52f );

	// Bright daytime Coruscant / Kejim sun: strong directional shadow, never pitch black.
	const float daySun[3] = { 1.0f, 0.92f, 0.78f };
	const float dayStr = ComputeBakedDynamicShadowStrength( daySun );
	CHECK( dayStr >= 0.62f && dayStr <= 0.75f );
	CHECK( dayStr > moonStr + 0.15f );
}

static void TestContactShadows()
{
	const float cam[3] = { 0.0f, 0.0f, 50.0f };
	const float entOrg[3] = { 120.0f, 0.0f, 24.0f };
	const float charMin[3] = { -16.0f, -16.0f, -24.0f };
	const float charMax[3] = {  16.0f,  16.0f,  40.0f };
	ContactShadowEntry e{};
	CHECK( BuildContactShadowEntry( entOrg, charMin, charMax, 1.0f, 1.0f, cam, 768.0f, e ) );
	CHECK_NEAR( e.feetPos[0], 120.0f, 1e-3f );
	CHECK_NEAR( e.feetPos[2], 0.0f, 1e-3f );
	CHECK( e.radius >= 15.0f && e.radius <= 24.0f );

	// Small prop/weapon rejected (too short to be a grounded character).
	const float propMin[3] = { -4.0f, -4.0f, -4.0f };
	const float propMax[3] = {  4.0f,  4.0f,  4.0f };
	CHECK( !BuildContactShadowEntry( entOrg, propMin, propMax, 1.0f, 1.0f, cam, 768.0f, e ) );

	// Too far from camera rejected.
	const float farOrg[3] = { 1500.0f, 0.0f, 24.0f };
	CHECK( !BuildContactShadowEntry( farOrg, charMin, charMax, 1.0f, 1.0f, cam, 768.0f, e ) );

	// Analytical AO evaluation matches physical grounding expectations.
	const float feet[3] = { 120.0f, 0.0f, 0.0f };
	const float upN[3] = { 0.0f, 0.0f, 1.0f };
	const float wallN[3] = { 1.0f, 0.0f, 0.0f };
	const float ceilN[3] = { 0.0f, 0.0f, -1.0f };

	// Directly beneath soles on floor -> visible soft darkening (< 0.55).
	const float floorUnder[3] = { 120.0f, 0.0f, -2.0f };
	const float aoUnder = EvalContactShadowAo( floorUnder, upN, feet, 20.0f, 0.58f );
	CHECK( aoUnder < 0.52f && aoUnder > 0.35f );

	// Vertical wall or ceiling -> ZERO darkening (1.0).
	CHECK_NEAR( EvalContactShadowAo( floorUnder, wallN, feet, 20.0f, 0.58f ), 1.0f, 1e-5f );
	CHECK_NEAR( EvalContactShadowAo( floorUnder, ceilN, feet, 20.0f, 0.58f ), 1.0f, 1e-5f );

	// High jump (floor 40 u below feet) -> shadow lifts cleanly to 1.0.
	const float floorJump[3] = { 120.0f, 0.0f, -40.0f };
	CHECK_NEAR( EvalContactShadowAo( floorJump, upN, feet, 20.0f, 0.58f ), 1.0f, 1e-5f );

	// Horizontally outside shadow radius (3x radius) -> exact 1.0 (no hard edge).
	const float floorSide[3] = { 180.0f, 0.0f, -2.0f };
	CHECK_NEAR( EvalContactShadowAo( floorSide, upN, feet, 20.0f, 0.58f ), 1.0f, 1e-5f );

	// Nearest-16 insertion keeps strictly the 16 closest characters.
	ContactShadowEntry list[kMaxContactShadows]{};
	int count = 0;
	for ( int i = 24; i >= 1; --i ) {
		ContactShadowEntry c{};
		c.feetPos[0] = (float)( i * 20 );
		c.radius = 18.0f;
		c.distSqToCam = (float)( i * i * 400 );
		InsertContactShadowNearest( list, count, kMaxContactShadows, c );
	}
	CHECK( count == kMaxContactShadows );
	float maxKeptSq = 0.0f;
	for ( int i = 0; i < count; ++i ) {
		if ( list[i].distSqToCam > maxKeptSq ) maxKeptSq = list[i].distSqToCam;
	}
	CHECK_NEAR( maxKeptSq, (float)( 16 * 16 * 400 ), 1e-2f );

	// FIX-07: Feet-origin skeletal characters (EF2 Bip01 rotated bind poses & Borg +Z bounds)
	// anchor their grounding AO directly at entOrigin[2] instead of sinking below the floor.
	const float picardOrg[3] = { 120.0f, 0.0f, 0.0f };
	const float picardMin[3] = {  0.08f, -16.57f, -16.61f };
	const float picardMax[3] = { 108.21f,  5.72f,  16.77f };
	ContactShadowEntry pe{};
	CHECK( BuildFeetOriginContactShadowEntry( picardOrg, picardMin, picardMax, 1.0f, 1.0f, cam, 1400.0f, pe ) );
	CHECK_NEAR( pe.feetPos[2], 0.0f, 1e-3f );
	CHECK( pe.radius >= 14.0f && pe.radius <= 28.0f );

	const float borgMin[3] = { -9.4f, -20.76f,  56.55f };
	const float borgMax[3] = {  9.41f, 20.64f, 154.14f };
	ContactShadowEntry be{};
	CHECK( BuildFeetOriginContactShadowEntry( picardOrg, borgMin, borgMax, 1.0f, 1.0f, cam, 1400.0f, be ) );
	CHECK_NEAR( be.feetPos[2], 0.0f, 1e-3f );
	CHECK( be.radius >= 14.0f && be.radius <= 28.0f );

	// Tiny weapons/props still rejected by feet-origin builder.
	CHECK( !BuildFeetOriginContactShadowEntry( picardOrg, propMin, propMax, 1.0f, 1.0f, cam, 1400.0f, be ) );
}

static void TestShadowBoundaryGatingAndSunOcclusion()
{
	// ENG-52 (BUG-16): dynamic character sun shadow must NOT double-darken floors
	// already in deep building shade (deluxeDirectness <= 0.15), while preserving
	// full shadows on sunlit floors (deluxeDirectness >= 0.55).
	const float shadedFloor = EvalDynamicSunShadowFactor( 0.85f, 0.08f, 0.65f, 0.0f );
	CHECK_NEAR( shadedFloor, 1.0f, 1e-5f );

	const float sunlitFloor = EvalDynamicSunShadowFactor( 0.85f, 0.70f, 0.65f, 0.0f );
	CHECK_NEAR( sunlitFloor, 0.35f, 1e-3f );

	const float midBoundary = EvalDynamicSunShadowFactor( 0.85f, 0.35f, 0.65f, 0.0f );
	CHECK( midBoundary > sunlitFloor + 0.15f && midBoundary < 0.85f );

	// Sunlit pixel (shadowSample == 1.0) stays 1.0 regardless of directness.
	CHECK_NEAR( EvalDynamicSunShadowFactor( 0.85f, 0.70f, 0.65f, 1.0f ), 1.0f, 1e-5f );

	// Character sun-visibility occlusion attenuates leaked sun-aligned directedLight
	// in building shadow while leaving indoor point lights perpendicular/opposite to sun intact.
	const float sunDir[3] = { 0.0f, 0.5f, 0.8660254f };
	const float lampDir[3] = { 0.0f, -0.8660254f, 0.5f };

	// In full sun -> no attenuation.
	CHECK_NEAR( ComputeSunOcclusionDirectedMul( sunDir, sunDir, 1.0f ), 1.0f, 1e-5f );
	// In deep shadow with leaked sun-aligned lightDir -> strong attenuation down to bounce residual.
	const float occludedSun = ComputeSunOcclusionDirectedMul( sunDir, sunDir, 0.0f );
	CHECK( occludedSun >= 0.10f && occludedSun <= 0.20f );
	// In deep shadow but lit by an indoor lamp away from sun -> untouched.
	CHECK_NEAR( ComputeSunOcclusionDirectedMul( lampDir, sunDir, 0.0f ), 1.0f, 1e-5f );

	// Temporal damping converges smoothly without snapping or overshooting.
	float v = 1.0f;
	v = StepDampedVisibility( v, 0.0f, 0.05f );
	CHECK( v > 0.45f && v < 0.80f );
	for ( int i = 0; i < 30; ++i ) {
		v = StepDampedVisibility( v, 0.0f, 0.05f );
	}
	CHECK( v < 0.01f && v >= 0.0f );
}

int main()
{
	TestWorldAabbAndLightIntersection();
	TestDynamicSunShadowBox();
	TestBakedShadowStrength();
	TestContactShadows();
	TestShadowBoundaryGatingAndSunOcclusion();

	if ( g_fails == 0 ) {
		std::printf( "PASS: char_shadows_test\n" );
		return 0;
	}
	std::fprintf( stderr, "FAIL: char_shadows_test (%d failures)\n", g_fails );
	return 1;
}
