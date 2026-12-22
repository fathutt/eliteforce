/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "game/common/sim/bg_sprint.h"

#include <cmath>
#include <cstdio>

namespace {

int g_checks = 0;
int g_failures = 0;

void Check( bool cond, const char *msg )
{
	++g_checks;
	if ( !cond ) {
		++g_failures;
		std::fprintf( stderr, "FAIL: %s\n", msg );
	}
}

void CheckNear( float got, float want, const char *msg )
{
	++g_checks;
	if ( std::fabs( got - want ) > 1e-4f ) {
		++g_failures;
		std::fprintf( stderr, "FAIL: %s (got %.4f, want %.4f)\n", msg, got, want );
	}
}

} // namespace

int main()
{
	// Active forward sprint while standing.
	const bool fwd = df3::CanPlayerSprint( true, 127, false, 0, false, false, false, 0 );
	Check( fwd, "Shift + forward standing allows sprint" );
	CheckNear( df3::SprintSpeedScale( fwd, df3::kDefaultSprintScale ), 1.35f,
		"default sprint scale boosts speed by 1.35x" );

	// Without Shift held -> normal run (1.0x), never slowed to walk.
	const bool noShift = df3::CanPlayerSprint( false, 127, false, 0, false, false, false, 0 );
	Check( !noShift, "no Shift means no sprint" );
	CheckNear( df3::SprintSpeedScale( noShift, df3::kDefaultSprintScale ), 1.0f,
		"no Shift stays at 1.0x run speed" );

	// Backward, idle, crouched, swimming, vehicle, holding client, saber attack, zoomed -> no sprint.
	Check( !df3::CanPlayerSprint( true, -127, false, 0, false, false, false, 0 ), "no backward sprint" );
	Check( !df3::CanPlayerSprint( true, 0, false, 0, false, false, false, 0 ), "no pure strafe/idle sprint" );
	Check( !df3::CanPlayerSprint( true, 127, true, 0, false, false, false, 0 ), "no crouched sprint" );
	Check( !df3::CanPlayerSprint( true, 127, false, 2, false, false, false, 0 ), "no waist-deep water sprint" );
	Check( df3::CanPlayerSprint( true, 127, false, 1, false, false, false, 0 ), "ankle water still allows sprint" );
	Check( !df3::CanPlayerSprint( true, 127, false, 0, true, false, false, 0 ), "no vehicle sprint" );
	Check( !df3::CanPlayerSprint( true, 127, false, 0, false, true, false, 0 ), "no sprint while holding client" );
	Check( !df3::CanPlayerSprint( true, 127, false, 0, false, false, true, 0 ), "no sprint while swinging saber" );
	Check( !df3::CanPlayerSprint( true, 127, false, 0, false, false, false, 1 ), "no sprint while zoomed" );

	// Scale clamping: never slower than 1.0x (walk removed), never insane (> 2.5x).
	CheckNear( df3::SprintSpeedScale( true, 0.5f ), 1.0f, "sprint scale never slows player below 1.0x" );
	CheckNear( df3::SprintSpeedScale( true, 9.0f ), df3::kMaxSprintScale, "sprint scale clamped to ceiling" );
	CheckNear( df3::SprintSpeedScale( true, 1.5f ), 1.5f, "custom sprint scale respected" );

	std::printf( "sprint_test: %d check(s), %d failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
