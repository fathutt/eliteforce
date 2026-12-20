/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Pure Zero-G player movement, camera roll, and physics gravity rules (unit-testable).

#pragma once

#include <algorithm>
#include <cmath>

constexpr float DF3_ZEROG_FRICTION        = 0.95f;  // soft inertial air damping (1/s)
constexpr float DF3_ZEROG_ACCEL           = 2.8f;   // responsive 6-DOF maneuver acceleration
constexpr float DF3_ZEROG_SPEED_SCALE     = 0.72f;  // max thrust speed relative to normal move
constexpr float DF3_ZEROG_PUSHOFF_DIST    = 22.0f;  // surface probe reach around player bbox (units)
constexpr float DF3_ZEROG_PUSHOFF_SPEED   = 240.0f; // crisp push-off boost when tapping jump near surface
constexpr float DF3_ZEROG_LIFTOFF_Z       = 24.0f;  // gentle upward drift when deck gravity fails
constexpr float DF3_ZEROG_MAX_ROLL_DEG    = 2.6f;   // subtle camera bank on strafe
constexpr float DF3_ZEROG_SWAY_DEG        = 0.65f;  // slow zero-G float micro-sway amplitude
constexpr float DF3_ZEROG_SWAY_HZ         = 0.35f;  // sway frequency (Hz)
constexpr float DF3_ZEROG_JOLT_LIFT_Z     = 22.0f;  // upward impulse for Jolt dynamic bodies on 0-G onset
constexpr float DF3_ZEROG_JOLT_TUMBLE_RAD = 0.7f;   // gentle tumble angular velocity (rad/s)

inline bool DF3_ZeroGIsActive( float gravity )
{
	return gravity <= 0.0f;
}

// Applies smooth inertial damping in zero-G without zero-cross oscillation.
inline void DF3_ZeroGApplyDrag( float vel[3], float dtSeconds )
{
	if ( !vel || dtSeconds <= 0.0f ) {
		return;
	}
	const float speedSq = vel[0] * vel[0] + vel[1] * vel[1] + vel[2] * vel[2];
	if ( speedSq < 0.25f ) {
		vel[0] = 0.0f;
		vel[1] = 0.0f;
		vel[2] = 0.0f;
		return;
	}
	const float damp = std::exp( -DF3_ZEROG_FRICTION * dtSeconds );
	vel[0] *= damp;
	vel[1] *= damp;
	vel[2] *= damp;
}

// Computes full 6-DOF wish velocity from 3D view forward/right + WASD + Space/Crouch.
inline void DF3_ZeroGComputeWishVel( const float forward[3], const float right[3],
	float forwardMove, float rightMove, float upMove, float cmdScale, float outWishVel[3] )
{
	if ( !outWishVel ) {
		return;
	}
	if ( cmdScale <= 0.0f || !forward || !right ) {
		outWishVel[0] = 0.0f;
		outWishVel[1] = 0.0f;
		outWishVel[2] = 0.0f;
		return;
	}
	for ( int i = 0; i < 3; ++i ) {
		outWishVel[i] = cmdScale * forward[i] * forwardMove + cmdScale * right[i] * rightMove;
	}
	outWishVel[2] += cmdScale * upMove;
	outWishVel[0] *= DF3_ZEROG_SPEED_SCALE;
	outWishVel[1] *= DF3_ZEROG_SPEED_SCALE;
	outWishVel[2] *= DF3_ZEROG_SPEED_SCALE;
}

// Computes a push-off direction biased away from the surface normal if the player
// looks into the surface they are pushing off.
inline void DF3_ZeroGComputePushOffDir( const float viewForward[3], const float surfaceNormal[3],
	float outDir[3] )
{
	float dx = viewForward[0];
	float dy = viewForward[1];
	float dz = viewForward[2];
	const float dot = dx * surfaceNormal[0] + dy * surfaceNormal[1] + dz * surfaceNormal[2];
	if ( dot < 0.15f ) {
		// Looking into or tangent to the wall: blend push away from the surface.
		const float push = ( 0.35f - dot );
		dx += surfaceNormal[0] * push;
		dy += surfaceNormal[1] * push;
		dz += surfaceNormal[2] * push;
	}
	const float len = std::sqrt( dx * dx + dy * dy + dz * dz );
	if ( len > 1e-4f ) {
		outDir[0] = dx / len;
		outDir[1] = dy / len;
		outDir[2] = dz / len;
	} else {
		outDir[0] = surfaceNormal[0];
		outDir[1] = surfaceNormal[1];
		outDir[2] = surfaceNormal[2];
	}
}

// Subtle camera roll: lateral strafe banking + slow zero-G micro-sway.
inline float DF3_ZeroGComputeCameraRoll( const float velocity[3], const float right[3],
	double timeSec, float refSpeed )
{
	if ( !velocity || !right ) {
		return 0.0f;
	}
	const float denom = ( refSpeed > 1.0f ) ? refSpeed : 200.0f;
	const float lat = velocity[0] * right[0] + velocity[1] * right[1] + velocity[2] * right[2];
	const float bank = std::clamp( ( lat / denom ) * DF3_ZEROG_MAX_ROLL_DEG,
		-DF3_ZEROG_MAX_ROLL_DEG, DF3_ZEROG_MAX_ROLL_DEG );
	const float sway = static_cast<float>( std::sin( timeSec * ( 2.0 * 3.14159265358979323846 * DF3_ZEROG_SWAY_HZ ) ) )
		* DF3_ZEROG_SWAY_DEG;
	return bank + sway;
}

// Converts positive-downward g_gravity (e.g. 800, 0) into Jolt Z gravity (negative = down).
inline float DF3_ZeroGJoltGravityZ( float gGravityValue )
{
	return -std::clamp( gGravityValue, -2400.0f, 2400.0f );
}
