/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of the DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation -- version 2 only, not
"or any later version".
===========================================================================
*/

#pragma once

namespace df3 {

enum class SaberWaterAction : int {
	None = 0,
	Deactivate = 1,
	Activate = 2,
};

struct SaberWaterState {
	bool autoDeactivatedInWater = false;
};

struct SaberWaterInput {
	bool holdingSaber = false;
	bool alive = false;
	bool submergedInWater = false;
	bool worksUnderwater = false;
	bool saberActive = false;
	bool allowAutoReignite = true;
};

// Decide whether a lightsaber should automatically deactivate when entering
// deep water (waterlevel >= 2) and automatically reignite upon returning to
// shore / shallow water (waterlevel <= 1).
//
// Rules:
// - If the player is dead or not holding a saber (e.g. switched weapons or
//   threw the saber), clear the remembered auto-off state.
// - If submerged in water and the saber does not support underwater ignition:
//   - If currently active, remember autoDeactivatedInWater = true and request
//     Deactivate.
//   - If already off, keep autoDeactivatedInWater as-is (manual off stays off).
// - If out of deep water and autoDeactivatedInWater is true:
//   - If already active, clear the flag and do nothing.
//   - If allowAutoReignite is true (not in cutscene / locked to turret), clear
//     the flag and request Activate.
inline SaberWaterAction EvalSaberWaterTransition( SaberWaterState &state, const SaberWaterInput &in ) {
	if ( !in.alive || !in.holdingSaber ) {
		state.autoDeactivatedInWater = false;
		return SaberWaterAction::None;
	}

	if ( in.submergedInWater && !in.worksUnderwater ) {
		if ( in.saberActive ) {
			state.autoDeactivatedInWater = true;
			return SaberWaterAction::Deactivate;
		}
		return SaberWaterAction::None;
	}

	if ( state.autoDeactivatedInWater ) {
		if ( in.saberActive ) {
			state.autoDeactivatedInWater = false;
			return SaberWaterAction::None;
		}
		if ( in.allowAutoReignite ) {
			state.autoDeactivatedInWater = false;
			return SaberWaterAction::Activate;
		}
	}

	return SaberWaterAction::None;
}

inline bool SaberBlockedByWater( int waterlevel, int watertype, int liquidMask, bool worksUnderwater ) {
	if ( worksUnderwater ) {
		return false;
	}
	return ( waterlevel >= 2 ) && ( ( watertype & liquidMask ) != 0 );
}

} // namespace df3
