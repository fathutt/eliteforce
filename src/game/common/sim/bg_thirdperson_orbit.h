/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// Third-person camera orbit and decoupled character facing (CAM-02).
//
// Platform rules shared with DF2 (CAM-01/CAM-02, owner decisions 22.10, 26.10, 06.11):
// - Standing still (on foot or on a stationary vehicle): mouse orbits the camera
//   freely around the hero/vehicle without rotating the body or breaking saber block.
// - Moving on foot: movement is relative to the camera yaw, body turns toward wishdir
//   at 360 deg/s, and pressing S turns the hero to run toward the camera (no backpedal).
// - Action (attack, alt-attack, targeted Force power, or edge-triggered Use when not
//   leaning): body snaps instantaneously to the camera angles before the action fires.
// - Vehicles: stationary vehicle allows free orbit; firing while stationary turns/aims
//   to camera; starting to move smoothly steers the vehicle toward camera yaw.
// - Runtime-only state (not archived in savegames; after load, camera starts behind hero).

constexpr float DF3_THIRD_PERSON_BODY_TURN_DEG_PER_SEC = 360.0f;
constexpr float DF3_THIRD_PERSON_VEH_SYNC_DEG_PER_SEC = 240.0f;

struct ThirdPersonOrbitState {
	float	cameraAngles[3];
	float	predictedCameraAngles[3];
	int		prevButtons;
	bool	valid;
	bool	predictedValid;
	bool	vehicleOrbiting;
	bool	vehicleSteerSync;
};

struct ThirdPersonActionInput {
	bool	attackOrAlt;
	bool	targetedForce;
	bool	useDown;
	bool	okayToLean;
};

float	BG_ThirdPersonOrbit_Normalize180( float deg );
float	BG_ThirdPersonOrbit_StepAngleTowards( float currentDeg, float targetDeg, float maxDeltaDeg );
bool	BG_ThirdPersonOrbit_ComputeWishYaw( float cameraYawDeg, int forwardmove, int rightmove, float &outWishYawDeg );
bool	BG_ThirdPersonOrbit_ShouldSnapAction( const ThirdPersonActionInput &input, bool prevUseDown );

void	BG_ThirdPersonOrbit_UpdateOnFoot(
			ThirdPersonOrbitState &state,
			float bodyAngles[3],
			const float inputCameraAngles[3],
			int forwardmove,
			int rightmove,
			const ThirdPersonActionInput &action,
			bool prevUseDown,
			float dtSec,
			bool &outSnapped,
			bool &outMoving );

bool	BG_ThirdPersonOrbit_IsVehicleStationary(
			float speed,
			const float velocity[3],
			int forwardmove,
			int rightmove,
			int upmove,
			bool dynamicMotionActive );

bool	BG_ThirdPersonOrbit_UpdateVehicleSync(
			ThirdPersonOrbitState &state,
			float &vehicleYawDeg,
			float dtSec );

// Global runtime state for player 0 (cleared on level reset, not saved in savegames).
ThirdPersonOrbitState	&BG_ThirdPersonOrbit_State( void );
void					BG_ThirdPersonOrbit_Reset( void );
void					BG_ThirdPersonOrbit_SyncToBody( const float bodyAngles[3] );
bool					BG_ThirdPersonOrbit_HasCamera( void );
void					BG_ThirdPersonOrbit_GetCamera( float outAngles[3] );
bool					BG_ThirdPersonOrbit_IsVehicleOrbiting( void );
bool					BG_ThirdPersonOrbit_IsVehicleSteerSync( void );
