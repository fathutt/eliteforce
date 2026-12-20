/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for Zero-G movement rules and Jolt PhysicsWorld gravity sync.

#include "core/zero_g_rules.h"
#include "physics/physics_world.h"

#include <cmath>
#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
		g_failures++; \
	} \
} while ( 0 )

int main( void )
{
	// 1. Pure Zero-G rules.
	CHECK( DF3_ZeroGIsActive( 0.0f ) );
	CHECK( DF3_ZeroGIsActive( -10.0f ) );
	CHECK( !DF3_ZeroGIsActive( 800.0f ) );

	// Inertial drag damps smoothly without sign reversal and snaps tiny drift to 0.
	float vel[3] = { 200.0f, -100.0f, 50.0f };
	DF3_ZeroGApplyDrag( vel, 0.5f );
	CHECK( vel[0] > 100.0f && vel[0] < 160.0f );
	CHECK( vel[1] < -50.0f && vel[1] > -80.0f );
	CHECK( vel[2] > 25.0f && vel[2] < 40.0f );

	float tiny[3] = { 0.1f, -0.1f, 0.05f };
	DF3_ZeroGApplyDrag( tiny, 0.016f );
	CHECK( tiny[0] == 0.0f && tiny[1] == 0.0f && tiny[2] == 0.0f );

	// 6-DOF wishvel preserves upward thrust from Space (upMove > 0) and downward from Crouch.
	const float fwd[3] = { 1.0f, 0.0f, 0.0f };
	const float right[3] = { 0.0f, -1.0f, 0.0f };
	float wish[3] = {};
	DF3_ZeroGComputeWishVel( fwd, right, 0.0f, 0.0f, 127.0f, 2.0f, wish );
	CHECK( wish[2] > 150.0f );
	DF3_ZeroGComputeWishVel( fwd, right, 0.0f, 0.0f, -127.0f, 2.0f, wish );
	CHECK( wish[2] < -150.0f );

	// Push-off direction blends away from wall if looking into it.
	const float wallNormal[3] = { -1.0f, 0.0f, 0.0f };
	float pushDir[3] = {};
	DF3_ZeroGComputePushOffDir( fwd, wallNormal, pushDir );
	const float dot = pushDir[0] * wallNormal[0] + pushDir[1] * wallNormal[1] + pushDir[2] * wallNormal[2];
	CHECK( dot > 0.1f );

	// Camera roll stays bounded and responds to strafe direction.
	const float strafeRight[3] = { 0.0f, -220.0f, 0.0f };
	const float rollRight = DF3_ZeroGComputeCameraRoll( strafeRight, right, 0.0, 220.0f );
	CHECK( rollRight > 2.0f && rollRight <= DF3_ZEROG_MAX_ROLL_DEG + DF3_ZEROG_SWAY_DEG + 0.01f );
	const float rollZero = DF3_ZeroGComputeCameraRoll( tiny, right, 0.0, 220.0f );
	CHECK( std::fabs( rollZero ) < 0.01f );

	// Gravity conversion.
	CHECK( std::fabs( DF3_ZeroGJoltGravityZ( 800.0f ) - ( -800.0f ) ) < 0.01f );
	CHECK( std::fabs( DF3_ZeroGJoltGravityZ( 0.0f ) ) < 0.01f );

	// 2. Live Jolt PhysicsWorld gravity sync + WakeDynamicBodies float & fall back.
	df3::physics::PhysicsWorld world;
	df3::physics::WorldConfig cfg;
	cfg.workerThreads = 0;
	CHECK( world.Init( cfg ) );

	// Static floor at Z = 0 (top surface at Z = 0).
	const float floorCenter[3] = { 0.0f, 0.0f, -16.0f };
	const float floorHalf[3] = { 512.0f, 512.0f, 16.0f };
	CHECK( world.CreateStaticBox( floorCenter, floorHalf ) != df3::physics::kInvalidBodyId );

	// Dynamic crate resting on the floor.
	df3::physics::BodyDesc desc;
	desc.position[0] = 0.0f;
	desc.position[1] = 0.0f;
	desc.position[2] = 16.0f;
	const float boxHalf[3] = { 12.0f, 12.0f, 12.0f };
	const df3::physics::BodyId box = world.CreateDynamicBox( boxHalf, desc );
	CHECK( box != df3::physics::kInvalidBodyId );

	// Settle crate under normal gravity.
	for ( int i = 0; i < 120; ++i ) {
		world.Step( 1.0f / 60.0f );
	}
	df3::physics::BodyState settled{};
	CHECK( world.GetBodyState( box, settled ) );
	CHECK( settled.position[2] > 10.0f && settled.position[2] < 14.0f );

	// Switch to Zero-G and wake dynamic bodies with upward float impulse.
	world.SetGravity( 0.0f, 0.0f, DF3_ZeroGJoltGravityZ( 0.0f ) );
	CHECK( std::fabs( world.GetGravityZ() ) < 0.01f );
	world.WakeDynamicBodies( DF3_ZEROG_JOLT_LIFT_Z, DF3_ZEROG_JOLT_TUMBLE_RAD );
	for ( int i = 0; i < 60; ++i ) {
		world.Step( 1.0f / 60.0f );
	}
	df3::physics::BodyState floating{};
	CHECK( world.GetBodyState( box, floating ) );
	CHECK( floating.position[2] > settled.position[2] + 10.0f );

	// Restore gravity -> crate wakes and falls back down to the deck.
	world.SetGravity( 0.0f, 0.0f, DF3_ZeroGJoltGravityZ( 800.0f ) );
	CHECK( std::fabs( world.GetGravityZ() - ( -800.0f ) ) < 0.5f );
	world.WakeDynamicBodies( 0.0f, 0.0f );
	for ( int i = 0; i < 120; ++i ) {
		world.Step( 1.0f / 60.0f );
	}
	df3::physics::BodyState landed{};
	CHECK( world.GetBodyState( box, landed ) );
	CHECK( landed.position[2] < floating.position[2] - 8.0f );

	world.Shutdown();

	if ( g_failures ) {
		return 1;
	}
	std::printf( "zero_g_test: OK\n" );
	return 0;
}
