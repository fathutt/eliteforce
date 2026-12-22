/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_BG_SPRINT_H
#define DF3_BG_SPRINT_H

namespace df3 {

constexpr float kDefaultSprintScale = 1.35f;
constexpr float kMaxSprintScale = 2.5f;

// Pure predicate for modern Shift (+speed -> BUTTON_SPRINT) player sprinting.
// Walk-on-Shift is removed for the player; BUTTON_WALKING remains for NPC AI.
inline bool CanPlayerSprint( bool sprintHeld, signed char forwardmove, bool ducked,
	int waterlevel, bool inVehicle, bool holdingClient,
	bool swingingSaber, int zoomMode )
{
	if ( !sprintHeld ) {
		return false;
	}
	if ( forwardmove <= 0 ) {
		return false;
	}
	if ( ducked ) {
		return false;
	}
	if ( waterlevel >= 2 ) {
		return false;
	}
	if ( inVehicle || holdingClient || swingingSaber || zoomMode != 0 ) {
		return false;
	}
	return true;
}

inline float SprintSpeedScale( bool canSprint, float sprintScale )
{
	if ( !canSprint ) {
		return 1.0f;
	}
	if ( sprintScale < 1.0f ) {
		return 1.0f;
	}
	if ( sprintScale > kMaxSprintScale ) {
		return kMaxSprintScale;
	}
	return sprintScale;
}

} // namespace df3

#endif // DF3_BG_SPRINT_H
