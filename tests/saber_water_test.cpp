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

#include "core/saber_water_rules.h"

#include <cstdio>

namespace {

int g_failures = 0;

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++g_failures;
	}
}

} // namespace

int main() {
	constexpr int kLiquidMask = 0x1 | 0x2 | 0x4;

	// 1. Equipped & active saber auto-deactivates on submerge and auto-reactivates on shore.
	{
		df3::SaberWaterState st;
		df3::SaberWaterInput in;
		in.holdingSaber = true;
		in.alive = true;
		in.submergedInWater = true;
		in.saberActive = true;

		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::Deactivate,
			"active saber deactivates when submerged" );
		Check( st.autoDeactivatedInWater, "state remembers auto-deactivation" );

		// While swimming with saber now off, state stays remembered.
		in.saberActive = false;
		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::None,
			"stays off while swimming" );
		Check( st.autoDeactivatedInWater, "still remembers auto-deactivation while swimming" );

		// Stepping onto shore reactivates the saber once.
		in.submergedInWater = false;
		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::Activate,
			"auto-reactivates when exiting water" );
		Check( !st.autoDeactivatedInWater, "flag cleared after reactivation" );

		// Subsequent ticks on shore do nothing.
		in.saberActive = true;
		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::None,
			"no repeat activation on shore" );
	}

	// 2. Saber manually turned off before entering water must NOT turn on at shore.
	{
		df3::SaberWaterState st;
		df3::SaberWaterInput in;
		in.holdingSaber = true;
		in.alive = true;
		in.submergedInWater = true;
		in.saberActive = false;

		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::None,
			"already-off saber does nothing when submerged" );
		Check( !st.autoDeactivatedInWater, "manual off does not set auto-off flag" );

		in.submergedInWater = false;
		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::None,
			"manual off stays off on shore" );
	}

	// 3. Switching away from saber in water clears auto-reignite memory.
	{
		df3::SaberWaterState st;
		df3::SaberWaterInput in;
		in.holdingSaber = true;
		in.alive = true;
		in.submergedInWater = true;
		in.saberActive = true;
		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::Deactivate,
			"deactivate on submerge before weapon swap" );

		in.holdingSaber = false;
		in.saberActive = false;
		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::None,
			"weapon swap clears flag" );
		Check( !st.autoDeactivatedInWater, "flag cleared after weapon swap" );

		in.holdingSaber = true;
		in.submergedInWater = false;
		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::None,
			"no surprise ignite after switching weapons in water" );
	}

	// 4. Underwater-capable saber stays on in water.
	{
		df3::SaberWaterState st;
		df3::SaberWaterInput in;
		in.holdingSaber = true;
		in.alive = true;
		in.submergedInWater = true;
		in.worksUnderwater = true;
		in.saberActive = true;

		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::None,
			"SFL_ON_IN_WATER saber stays active underwater" );
		Check( !st.autoDeactivatedInWater, "no auto-off flag for waterproof saber" );
	}

	// 5. Cutscene defers auto-reignite until cutscene ends.
	{
		df3::SaberWaterState st;
		df3::SaberWaterInput in;
		in.holdingSaber = true;
		in.alive = true;
		in.submergedInWater = true;
		in.saberActive = true;
		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::Deactivate,
			"deactivate before cutscene" );

		in.submergedInWater = false;
		in.saberActive = false;
		in.allowAutoReignite = false;
		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::None,
			"deferred during cutscene" );
		Check( st.autoDeactivatedInWater, "flag preserved while deferred" );

		in.allowAutoReignite = true;
		Check( df3::EvalSaberWaterTransition( st, in ) == df3::SaberWaterAction::Activate,
			"reignites once cutscene ends" );
	}

	// 6. Shallow water (waterlevel 1) or ladder (no liquid bits) does not block saber.
	Check( !df3::SaberBlockedByWater( 1, 0x1, kLiquidMask, false ), "ankle-deep water allowed" );
	Check( !df3::SaberBlockedByWater( 2, 0x8, kLiquidMask, false ), "non-liquid (ladder) allowed" );
	Check( df3::SaberBlockedByWater( 2, 0x1, kLiquidMask, false ), "waist-deep water blocks saber" );
	Check( !df3::SaberBlockedByWater( 3, 0x1, kLiquidMask, true ), "waterproof saber allowed at waterlevel 3" );

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "saber_water_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "saber_water_test: OK\n" );
	return 0;
}
