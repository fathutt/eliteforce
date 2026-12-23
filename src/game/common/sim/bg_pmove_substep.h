/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// ENG-30: Fixed-step Pmove sub-step driver shared between bg_pmove.cpp and
// pmove_jump_held_test.cpp so cmd.upmove preservation across fixed sub-steps
// is directly unit-tested.

#include <cstdint>

namespace df3::pmove {

// Runs fixed-step movement ticks up to finalTime while keeping the caller's
// command time and jump input (upmove) consistent across sub-steps.
// stepFn(cmdServerTime, cmdUpmove) executes one PmoveSingle-equivalent step
// and advances commandTime (and may clear cmdUpmove in place as PM_CheckJump does).
template <typename StepFn>
inline void RunFixedSubsteps(
	int64_t &commandTime,
	int64_t finalTime,
	int64_t stepUsec,
	int64_t maxCatchupUsec,
	int64_t &cmdServerTime,
	signed char &cmdUpmove,
	StepFn &&stepFn )
{
	const signed char savedUpmove = cmdUpmove;

	if ( finalTime <= commandTime )
	{
		stepFn();
		return;
	}

	if ( finalTime > commandTime + maxCatchupUsec )
	{
		commandTime = finalTime - maxCatchupUsec;
	}

	while ( commandTime != finalTime )
	{
		int64_t usec = finalTime - commandTime;
		if ( usec > stepUsec )
		{
			usec = stepUsec;
		}
		cmdServerTime = commandTime + usec;
		// ENG-30: restore the player's actual upmove before each fixed sub-step
		// so PM_CheckJump zeroing cmd.upmove on sub-step 1 does not make sub-step 2
		// clear PMF_JUMP_HELD while Space is still held.
		cmdUpmove = savedUpmove;
		stepFn();
	}

	cmdServerTime = finalTime;
	cmdUpmove = savedUpmove;
}

} // namespace df3::pmove
