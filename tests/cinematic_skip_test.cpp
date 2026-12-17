/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "core/anim_model_dir.h"
#include "core/cinematic_skip.h"

#include <cstdio>
#include <cstring>

namespace
{

int g_failures = 0;

void Check( bool cond, const char *msg )
{
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++g_failures;
	}
}

void TestAnimModelDirResolution()
{
	char buf[64];

	// Variant NPC: NPC_type="stormtrooper2", ghoul2 path has "models/players/stormtrooper/model.glm".
	DF3_ResolveAnimEventModelDir(
		"models/players/stormtrooper/model.glm",
		"stormtrooper",
		"stormtrooper2",
		buf, sizeof( buf ) );
	Check( std::strcmp( buf, "stormtrooper" ) == 0,
		   "ANI-05: variant NPC resolves model dir from ghoul2 path" );

	// New data/ layout ("model/players/...") and backslashes.
	DF3_ResolveAnimEventModelDir(
		"model\\players\\reborn_new\\model.dfo",
		"",
		"reborn_acrobat",
		buf, sizeof( buf ) );
	Check( std::strcmp( buf, "reborn_new" ) == 0,
		   "ANI-05: resolves model/players/<dir> with backslashes" );

	// Long (>31 chars) model dir beats 32-byte renderInfo.modelName truncation.
	DF3_ResolveAnimEventModelDir(
		"models/players/very_long_custom_npc_model_directory_name/model.dfo",
		"very_long_custom_npc_model_dire",
		"variant_npc",
		buf, sizeof( buf ) );
	Check( std::strcmp( buf, "very_long_custom_npc_model_directory_name" ) == 0,
		   "ANI-05: ghoul2 path avoids 32-byte renderInfo.modelName truncation" );

	// Fallback to renderInfo.modelName (stripping optional /skin suffix).
	DF3_ResolveAnimEventModelDir(
		nullptr,
		"imperial/commander",
		"impcommander",
		buf, sizeof( buf ) );
	Check( std::strcmp( buf, "imperial" ) == 0,
		   "ANI-05: falls back to renderInfo.modelName stripped at '/'" );

	// Final fallback to NPC_type when both model path and renderInfo are empty.
	DF3_ResolveAnimEventModelDir( nullptr, "", "kyle", buf, sizeof( buf ) );
	Check( std::strcmp( buf, "kyle" ) == 0,
		   "ANI-05: falls back to NPC_type when no model path exists" );
}

void TestFullCutsceneSkipStateMachine()
{
	// While skipping, queued scripted videos are skipped outright.
	Check( DF3_ShouldSkipQueuedVideo( true ),
		   "CIN-13: queued in-game video skipped when skippingCinematic=1" );
	Check( !DF3_ShouldSkipQueuedVideo( false ),
		   "CIN-13: queued in-game video plays normally when skippingCinematic=0" );

	// Chained cutscene: camera_disable -> 1..2 ticks of !inCamera -> camera_enable
	// must NOT clear skippingCinematic.
	int clearTicks = 0;
	Check( !DF3_CinematicSkipStep( true, false, true, clearTicks ),
		   "CIN-13: stays skipping while inCamera" );
	Check( clearTicks == 0, "CIN-13: clearTicks stays 0 while inCamera" );

	// 1-2 tick gap between chained cutscenes (e.g. cinematic2_skip -> cinematic3).
	for ( int t = 0; t < DF3_CINEMATIC_SKIP_GRACE_TICKS - 1; ++t ) {
		Check( !DF3_CinematicSkipStep( false, false, true, clearTicks ),
			   "CIN-13: brief gap between chained cutscenes does not clear skip" );
	}
	// Next cutscene starts: camera_enable resets grace counter.
	Check( !DF3_CinematicSkipStep( true, false, true, clearTicks ),
		   "CIN-13: chained camera_enable stays skipping" );
	Check( clearTicks == 0, "CIN-13: chained camera_enable resets clearTicks" );

	// Gameplay truly resumes: after DF3_CINEMATIC_SKIP_GRACE_TICKS consecutive
	// ticks with !inCamera and !videoActive, skip clears cleanly.
	for ( int t = 0; t < DF3_CINEMATIC_SKIP_GRACE_TICKS - 1; ++t ) {
		Check( !DF3_CinematicSkipStep( false, false, true, clearTicks ),
			   "CIN-13: waits full grace window before clearing" );
	}
	Check( DF3_CinematicSkipStep( false, false, true, clearTicks ),
		   "CIN-13: clears skippingCinematic once gameplay resumes" );
	Check( clearTicks == 0, "CIN-13: clearTicks resets after clearing" );

	// Video active also holds clearTicks at 0.
	Check( !DF3_CinematicSkipStep( false, true, true, clearTicks ),
		   "CIN-13: videoActive holds skip state" );
	Check( clearTicks == 0, "CIN-13: videoActive keeps clearTicks at 0" );
}

} // namespace

int main()
{
	TestAnimModelDirResolution();
	TestFullCutsceneSkipStateMachine();
	if ( g_failures != 0 ) {
		std::fprintf( stderr, "cinematic_skip_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "cinematic_skip_test: OK\n" );
	return 0;
}
