/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for ENG-30: holding Space across multi-substep pmove_fixed frames
// must NOT clear PMF_JUMP_HELD when PM_CheckJump zeroes cmd.upmove on substep 1.

#include "../src/game/common/sim/bg_pmove_substep.h"

#include <cstdio>

static int gFails = 0;

#define CHECK(cond, msg)                                                           \
	do                                                                             \
	{                                                                              \
		if (!(cond))                                                               \
		{                                                                          \
			std::fprintf(stderr, "FAIL (%s:%d): %s\n", __FILE__, __LINE__, (msg)); \
			++gFails;                                                              \
		}                                                                          \
	} while (0)

static void TestJumpHeldPreservedAcrossFixedSubsteps()
{
	// Simulate 20ms frame (3 substeps at 8ms = 8000us) while Space is held (upmove = 127)
	// and player already jumped (jumpHeld = true).
	int64_t commandTime = 100000;
	const int64_t finalTime = 120000; // +20ms
	int64_t cmdServerTime = finalTime;
	signed char cmdUpmove = 127;
	bool jumpHeld = true;
	int jumpCount = 0;
	int substepCount = 0;

	df3::pmove::RunFixedSubsteps(
		commandTime, finalTime, 8000, 200000, cmdServerTime, cmdUpmove,
		[&]() {
			++substepCount;
			// Mirrors bg_pmove.cpp:14656 (PmoveSingle top)
			if ( cmdUpmove < 10 ) {
				jumpHeld = false;
			}
			// Mirrors bg_pmove.cpp:1395 (PM_CheckJump)
			if ( cmdUpmove >= 10 ) {
				if ( jumpHeld ) {
					cmdUpmove = 0;
				} else {
					jumpHeld = true;
					++jumpCount;
				}
			}
			commandTime = cmdServerTime;
		} );

	CHECK( substepCount == 3, "20ms frame at 8ms fixed step must execute 3 substeps" );
	CHECK( jumpHeld, "PMF_JUMP_HELD must stay set while Space is held across substeps" );
	CHECK( jumpCount == 0, "must not re-trigger jump while Space is still held" );
	CHECK( cmdUpmove == 127, "caller cmd.upmove restored after Pmove" );
	CHECK( cmdServerTime == finalTime, "caller cmd.serverTime restored after Pmove" );
}

static void TestJumpReleasedClearsHeldFlag()
{
	int64_t commandTime = 120000;
	const int64_t finalTime = 136000; // +16ms (2 substeps)
	int64_t cmdServerTime = finalTime;
	signed char cmdUpmove = 0; // Space released
	bool jumpHeld = true;

	df3::pmove::RunFixedSubsteps(
		commandTime, finalTime, 8000, 200000, cmdServerTime, cmdUpmove,
		[&]() {
			if ( cmdUpmove < 10 ) {
				jumpHeld = false;
			}
			commandTime = cmdServerTime;
		} );

	CHECK( !jumpHeld, "releasing Space (upmove=0) must clear PMF_JUMP_HELD" );
	CHECK( cmdUpmove == 0, "cmd.upmove stays 0" );
}

int main()
{
	TestJumpHeldPreservedAcrossFixedSubsteps();
	TestJumpReleasedClearsHeldFlag();
	if ( gFails > 0 )
	{
		std::fprintf( stderr, "pmove_jump_held_test: %d failure(s)\n", gFails );
		return 1;
	}
	std::printf( "pmove_jump_held_test: PASS\n" );
	return 0;
}
