/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "sim/bg_thirdperson_orbit.h"

#include <cmath>
#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !(cond) ) { \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

static bool NearAngle( float a, float b, float eps = 0.5f ) {
	return std::fabs( BG_ThirdPersonOrbit_Normalize180( a - b ) ) <= eps;
}

int main() {
	// 1. Standing still: orbiting camera 360 deg never rotates the body.
	{
		ThirdPersonOrbitState st{};
		float body[3] = { 0.0f, 30.0f, 0.0f };
		ThirdPersonActionInput noAct{ false, false, false, false };
		bool snapped = false, moving = false;

		for ( int deg = 0; deg <= 360; deg += 45 ) {
			float cam[3] = { -15.0f, (float)deg, 0.0f };
			BG_ThirdPersonOrbit_UpdateOnFoot( st, body, cam, 0, 0, noAct, false, 0.008f, snapped, moving );
			CHECK( !snapped );
			CHECK( !moving );
			CHECK( NearAngle( body[1], 30.0f, 0.01f ) );
			CHECK( NearAngle( body[0], 0.0f, 0.01f ) );
		}
		CHECK( st.valid );
	}

	// 2. Camera-relative wishdir (W/A/S/D) after orbit to 90 deg.
	{
		float wish = 0.0f;
		// Camera faces +Y (yaw = 90)
		CHECK( BG_ThirdPersonOrbit_ComputeWishYaw( 90.0f, 127, 0, wish ) && NearAngle( wish, 90.0f ) );   // W -> forward along cam
		CHECK( BG_ThirdPersonOrbit_ComputeWishYaw( 90.0f, -127, 0, wish ) && NearAngle( wish, -90.0f ) ); // S -> toward camera
		CHECK( BG_ThirdPersonOrbit_ComputeWishYaw( 90.0f, 0, -127, wish ) && NearAngle( wish, 180.0f ) ); // A -> left of cam
		CHECK( BG_ThirdPersonOrbit_ComputeWishYaw( 90.0f, 0, 127, wish ) && NearAngle( wish, 0.0f ) );    // D -> right of cam
	}

	// 3. Moving turns body smoothly at 360 deg/s toward wishdir (and S runs toward camera).
	{
		ThirdPersonOrbitState st{};
		float body[3] = { 20.0f, 0.0f, 0.0f };
		float cam[3] = { 0.0f, 0.0f, 0.0f };
		ThirdPersonActionInput noAct{ false, false, false, false };
		bool snapped = false, moving = false;

		// Press S: target is 180 deg. After 0.25s at 360 deg/s -> turns 90 deg.
		BG_ThirdPersonOrbit_UpdateOnFoot( st, body, cam, -127, 0, noAct, false, 0.25f, snapped, moving );
		CHECK( !snapped && moving );
		CHECK( std::fabs( std::fabs( body[1] ) - 90.0f ) < 0.5f );
		CHECK( std::fabs( body[0] ) < 0.01f ); // pitch leveled back to 0

		// Another 0.25s -> reaches 180 deg.
		BG_ThirdPersonOrbit_UpdateOnFoot( st, body, cam, -127, 0, noAct, false, 0.25f, snapped, moving );
		CHECK( NearAngle( body[1], 180.0f ) );
	}

	// 4. Instant snap on attack, targeted Force, and edge-triggered Use (not hold, not lean).
	{
		ThirdPersonOrbitState st{};
		float body[3] = { 0.0f, 0.0f, 0.0f };
		float cam[3] = { -12.0f, 170.0f, 0.0f };
		bool snapped = false, moving = false;

		// Attack snaps immediately in 1 tick.
		ThirdPersonActionInput atk{ true, false, false, false };
		BG_ThirdPersonOrbit_UpdateOnFoot( st, body, cam, 0, 0, atk, false, 0.008f, snapped, moving );
		CHECK( snapped );
		CHECK( NearAngle( body[1], 170.0f ) );
		CHECK( NearAngle( body[0], -12.0f ) );

		// Targeted Force snaps immediately.
		body[0] = 0.0f; body[1] = 10.0f;
		ThirdPersonActionInput force{ false, true, false, false };
		BG_ThirdPersonOrbit_UpdateOnFoot( st, body, cam, 0, 0, force, false, 0.008f, snapped, moving );
		CHECK( snapped && NearAngle( body[1], 170.0f ) );

		// Use pressed (prevUseDown=false, not leaning) snaps once.
		body[0] = 0.0f; body[1] = 10.0f;
		ThirdPersonActionInput usePress{ false, false, true, false };
		BG_ThirdPersonOrbit_UpdateOnFoot( st, body, cam, 0, 0, usePress, false, 0.008f, snapped, moving );
		CHECK( snapped && NearAngle( body[1], 170.0f ) );

		// Holding Use (prevUseDown=true) does NOT snap again when camera moves.
		float cam2[3] = { 0.0f, -90.0f, 0.0f };
		BG_ThirdPersonOrbit_UpdateOnFoot( st, body, cam2, 0, 0, usePress, true, 0.008f, snapped, moving );
		CHECK( !snapped && NearAngle( body[1], 170.0f ) );

		// Use while leaning does NOT snap.
		body[1] = 10.0f;
		ThirdPersonActionInput leanUse{ false, false, true, true };
		BG_ThirdPersonOrbit_UpdateOnFoot( st, body, cam2, 0, 0, leanUse, false, 0.008f, snapped, moving );
		CHECK( !snapped && NearAngle( body[1], 10.0f ) );
	}

	// 5. Vehicle stationary check & smooth start-of-drive yaw catch-up.
	{
		float zeroVel[3] = { 0.0f, 0.0f, 0.0f };
		float moveVel[3] = { 50.0f, 0.0f, 0.0f };
		CHECK( BG_ThirdPersonOrbit_IsVehicleStationary( 0.0f, zeroVel, 0, 0, 0, false ) );
		CHECK( !BG_ThirdPersonOrbit_IsVehicleStationary( 0.0f, zeroVel, 127, 0, 0, false ) );
		CHECK( !BG_ThirdPersonOrbit_IsVehicleStationary( 10.0f, zeroVel, 0, 0, 0, false ) );
		CHECK( !BG_ThirdPersonOrbit_IsVehicleStationary( 0.0f, moveVel, 0, 0, 0, false ) );
		CHECK( !BG_ThirdPersonOrbit_IsVehicleStationary( 0.0f, zeroVel, 0, 0, 0, true ) );

		ThirdPersonOrbitState st{};
		st.cameraAngles[1] = 180.0f;
		st.valid = true;
		st.vehicleSteerSync = true;
		float vehYaw = 0.0f;

		// 0.25s at 240 deg/s -> 60 deg turn (no instant 180 teleport).
		CHECK( BG_ThirdPersonOrbit_UpdateVehicleSync( st, vehYaw, 0.25f ) );
		CHECK( std::fabs( std::fabs( vehYaw ) - 60.0f ) < 0.5f );
		CHECK( st.vehicleSteerSync );

		// 0.6s more -> completes sync and clears flag.
		CHECK( BG_ThirdPersonOrbit_UpdateVehicleSync( st, vehYaw, 0.6f ) );
		CHECK( NearAngle( vehYaw, 180.0f ) );
		CHECK( !st.vehicleSteerSync );
	}

	if ( g_failures == 0 ) {
		std::printf( "thirdperson_orbit_test: OK\n" );
		return 0;
	}
	return 1;
}
