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
#include <cstring>

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

ThirdPersonOrbitState g_orbitState{};

} // namespace

float BG_ThirdPersonOrbit_Normalize180( float deg )
{
	deg = std::fmod( deg, 360.0f );
	if ( deg > 180.0f ) {
		deg -= 360.0f;
	} else if ( deg <= -180.0f ) {
		deg += 360.0f;
	}
	return deg;
}

float BG_ThirdPersonOrbit_StepAngleTowards( float currentDeg, float targetDeg, float maxDeltaDeg )
{
	const float diff = BG_ThirdPersonOrbit_Normalize180( targetDeg - currentDeg );
	if ( maxDeltaDeg <= 0.0f ) {
		return BG_ThirdPersonOrbit_Normalize180( currentDeg );
	}
	if ( std::fabs( diff ) <= maxDeltaDeg ) {
		return BG_ThirdPersonOrbit_Normalize180( targetDeg );
	}
	return BG_ThirdPersonOrbit_Normalize180( currentDeg + ( ( diff > 0.0f ) ? maxDeltaDeg : -maxDeltaDeg ) );
}

bool BG_ThirdPersonOrbit_ComputeWishYaw( float cameraYawDeg, int forwardmove, int rightmove, float &outWishYawDeg )
{
	if ( forwardmove == 0 && rightmove == 0 ) {
		return false;
	}

	// Quake AngleVectors horizontal basis for yaw:
	//   forward = (cos(yaw), sin(yaw))
	//   right   = (sin(yaw), -cos(yaw))
	const float rad = cameraYawDeg * kDegToRad;
	const float c = std::cos( rad );
	const float s = std::sin( rad );

	const float f = static_cast<float>( forwardmove );
	const float r = static_cast<float>( rightmove );

	const float wx = c * f + s * r;
	const float wy = s * f - c * r;
	if ( wx * wx + wy * wy < 1e-6f ) {
		return false;
	}

	outWishYawDeg = BG_ThirdPersonOrbit_Normalize180( std::atan2( wy, wx ) * kRadToDeg );
	return true;
}

bool BG_ThirdPersonOrbit_ShouldSnapAction( const ThirdPersonActionInput &input, bool prevUseDown )
{
	if ( input.attackOrAlt || input.targetedForce ) {
		return true;
	}
	// Edge-triggered Use (press, not hold), excluding third-person lean/dodge.
	if ( input.useDown && !prevUseDown && !input.okayToLean ) {
		return true;
	}
	return false;
}

void BG_ThirdPersonOrbit_UpdateOnFoot(
	ThirdPersonOrbitState &state,
	float bodyAngles[3],
	const float inputCameraAngles[3],
	int forwardmove,
	int rightmove,
	const ThirdPersonActionInput &action,
	bool prevUseDown,
	float dtSec,
	bool &outSnapped,
	bool &outMoving )
{
	state.cameraAngles[0] = inputCameraAngles[0];
	state.cameraAngles[1] = BG_ThirdPersonOrbit_Normalize180( inputCameraAngles[1] );
	state.cameraAngles[2] = 0.0f;
	state.valid = true;

	outSnapped = false;
	outMoving = false;

	if ( BG_ThirdPersonOrbit_ShouldSnapAction( action, prevUseDown ) ) {
		bodyAngles[0] = state.cameraAngles[0];
		bodyAngles[1] = state.cameraAngles[1];
		bodyAngles[2] = 0.0f;
		outSnapped = true;
		return;
	}

	float wishYaw = bodyAngles[1];
	if ( BG_ThirdPersonOrbit_ComputeWishYaw( state.cameraAngles[1], forwardmove, rightmove, wishYaw ) ) {
		const float maxStep = ( dtSec > 0.0f ) ? ( DF3_THIRD_PERSON_BODY_TURN_DEG_PER_SEC * dtSec ) : 0.0f;
		bodyAngles[1] = BG_ThirdPersonOrbit_StepAngleTowards( bodyAngles[1], wishYaw, maxStep );
		bodyAngles[0] = BG_ThirdPersonOrbit_StepAngleTowards( bodyAngles[0], 0.0f, maxStep );
		bodyAngles[2] = 0.0f;
		outMoving = true;
	}
}

bool BG_ThirdPersonOrbit_IsVehicleStationary(
	float speed,
	const float velocity[3],
	int forwardmove,
	int rightmove,
	int upmove,
	bool dynamicMotionActive )
{
	if ( dynamicMotionActive ) {
		return false;
	}
	if ( forwardmove != 0 || rightmove != 0 || upmove > 0 ) {
		return false;
	}
	if ( std::fabs( speed ) >= 1.0f ) {
		return false;
	}
	const float velSq = velocity[0] * velocity[0] + velocity[1] * velocity[1] + velocity[2] * velocity[2];
	return velSq < 1.0f;
}

bool BG_ThirdPersonOrbit_UpdateVehicleSync(
	ThirdPersonOrbitState &state,
	float &vehicleYawDeg,
	float dtSec )
{
	if ( !state.vehicleSteerSync || !state.valid ) {
		return false;
	}
	const float maxStep = ( dtSec > 0.0f ) ? ( DF3_THIRD_PERSON_VEH_SYNC_DEG_PER_SEC * dtSec ) : 0.0f;
	vehicleYawDeg = BG_ThirdPersonOrbit_StepAngleTowards( vehicleYawDeg, state.cameraAngles[1], maxStep );
	if ( std::fabs( BG_ThirdPersonOrbit_Normalize180( state.cameraAngles[1] - vehicleYawDeg ) ) < 2.0f ) {
		vehicleYawDeg = state.cameraAngles[1];
		state.vehicleSteerSync = false;
	}
	return true;
}

ThirdPersonOrbitState &BG_ThirdPersonOrbit_State( void )
{
	return g_orbitState;
}

void BG_ThirdPersonOrbit_Reset( void )
{
	std::memset( &g_orbitState, 0, sizeof( g_orbitState ) );
}

void BG_ThirdPersonOrbit_SyncToBody( const float bodyAngles[3] )
{
	g_orbitState.cameraAngles[0] = bodyAngles[0];
	g_orbitState.cameraAngles[1] = BG_ThirdPersonOrbit_Normalize180( bodyAngles[1] );
	g_orbitState.cameraAngles[2] = 0.0f;
	g_orbitState.predictedCameraAngles[0] = g_orbitState.cameraAngles[0];
	g_orbitState.predictedCameraAngles[1] = g_orbitState.cameraAngles[1];
	g_orbitState.predictedCameraAngles[2] = 0.0f;
	g_orbitState.valid = true;
	g_orbitState.predictedValid = true;
	g_orbitState.vehicleOrbiting = false;
	g_orbitState.vehicleSteerSync = false;
}

bool BG_ThirdPersonOrbit_HasCamera( void )
{
	return g_orbitState.valid || g_orbitState.predictedValid;
}

void BG_ThirdPersonOrbit_GetCamera( float outAngles[3] )
{
	const float *src = g_orbitState.predictedValid
		? g_orbitState.predictedCameraAngles
		: g_orbitState.cameraAngles;
	outAngles[0] = src[0];
	outAngles[1] = src[1];
	outAngles[2] = src[2];
}

bool BG_ThirdPersonOrbit_IsVehicleOrbiting( void )
{
	return g_orbitState.vehicleOrbiting;
}

bool BG_ThirdPersonOrbit_IsVehicleSteerSync( void )
{
	return g_orbitState.vehicleSteerSync;
}
