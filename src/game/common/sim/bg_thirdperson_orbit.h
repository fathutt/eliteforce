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
