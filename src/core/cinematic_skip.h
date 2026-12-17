/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// CIN-13: Full cutscene skip state machine helpers.
//
// Holding the skip key must skip an entire multi-segment cutscene (chained
// videos and/or back-to-back in-game camera scripts) until interactive
// gameplay resumes, instead of stopping after a single segment.

constexpr int DF3_CINEMATIC_SKIP_GRACE_TICKS = 3;

// While skipping a cutscene, any scripted in-game video queued by
// SET_VIDEO_PLAY / PlayCinematic(qbInGame=true) is skipped outright.
inline bool DF3_ShouldSkipQueuedVideo( bool skippingCinematic )
{
	return skippingCinematic;
}

// Advances the post-camera skip-clear counter once per player server tick.
// Returns true when interactive gameplay has genuinely resumed (neither camera
// nor video active for DF3_CINEMATIC_SKIP_GRACE_TICKS consecutive ticks) and
// the caller should clear skippingCinematic=0 and timescale=1.
inline bool DF3_CinematicSkipStep(
	bool inCamera,
	bool videoActive,
	bool skippingCinematic,
	int &clearTicks )
{
	if ( !skippingCinematic || inCamera || videoActive ) {
		clearTicks = 0;
		return false;
	}
	++clearTicks;
	if ( clearTicks >= DF3_CINEMATIC_SKIP_GRACE_TICKS ) {
		clearTicks = 0;
		return true;
	}
	return false;
}
