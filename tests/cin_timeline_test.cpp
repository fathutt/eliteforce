/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// CIN-16: Unit tests for decoupled cinematic audio-stem & cue timeline parser/runner.

#include "asset/cin_timeline.h"

#include <cstdio>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace
{

int gFailures = 0;

void Check( bool cond, const char *msg )
{
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFailures;
	}
}

void TestParseAndRunner()
{
	const char *script =
"@version 1\n"
"@kind data\n"
"\n"
"audio {\n"
"	music: music/cinematic_1\n"
"	sfx: sound/video/intro_sfx\n"
"	voice: sound/video/intro_voice\n"
"}\n"
"\n"
"cues {\n"
"	c_late {\n"
"		at_ms: 4000\n"
"		sound: sound/weapons/saber/saberon\n"
"		channel: sfx\n"
"	}\n"
"	c_first {\n"
"		at_ms: 1000\n"
"		sound: sound/chars/kyle/01kyk001\n"
"		channel: voice\n"
"		speaker: Kyle Katarn\n"
"		text: INTRO_LINE_1\n"
"		duration_ms: 2000\n"
"	}\n"
"	c_overlap {\n"
"		at_ms: 2500\n"
"		speaker: Jan Ors\n"
"		text: INTRO_LINE_2\n"
"		duration_ms: 1000\n"
"	}\n"
"}\n";

	df3::cin::Timeline tl;
	std::string err;
	const bool ok = df3::cin::ParseTimeline( script, "video/test.dfscript", tl, err );
	if ( !ok ) {
		std::fprintf( stderr, "Parse error: %s\n", err.c_str() );
	}
	Check( ok, "Parse valid timeline" );
	Check( tl.audio.music == "music/cinematic_1", "Parsed audio.music" );
	Check( tl.audio.sfx == "sound/video/intro_sfx", "Parsed audio.sfx" );
	Check( tl.audio.voice == "sound/video/intro_voice", "Parsed audio.voice" );
	Check( tl.cues.size() == 3, "Parsed 3 cues" );
	if ( tl.cues.size() != 3 ) {
		return;
	}
	Check( tl.cues[0].id == "c_first" && tl.cues[1].id == "c_overlap" && tl.cues[2].id == "c_late",
	       "Cues stably sorted by at_ms" );
	Check( tl.cues[0].channel == df3::cin::CueChannel::Voice, "Voice channel parsed" );
	Check( tl.cues[2].channel == df3::cin::CueChannel::Sfx, "Sfx channel parsed" );

	df3::cin::TimelineRunner runner;
	runner.Load( tl );

	std::vector<std::string> soundsFired;
	std::vector<std::pair<std::string, std::string>> subEvents;

	auto onSound = [&]( const df3::cin::Cue &c ) { soundsFired.push_back( c.id ); };
	auto onSub   = [&]( const std::string &sp, const std::string &tx ) { subEvents.emplace_back( sp, tx ); };

	// Before first cue (500 ms): nothing fires.
	runner.Advance( 500000, onSound, onSub );
	Check( soundsFired.empty() && subEvents.empty(), "Nothing fires at 500 ms" );

	// At 1200 ms: c_first fires sound + subtitle.
	runner.Advance( 1200000, onSound, onSub );
	Check( soundsFired.size() == 1 && soundsFired[0] == "c_first", "c_first sound fires at 1200 ms" );
	Check( subEvents.size() == 1 && subEvents[0].first == "Kyle Katarn" && subEvents[0].second == "INTRO_LINE_1",
	       "c_first subtitle activates at 1200 ms" );

	// At 1500 ms: no duplicate sound or subtitle callback.
	runner.Advance( 1500000, onSound, onSub );
	Check( soundsFired.size() == 1 && subEvents.size() == 1, "No duplicate firing within active window" );

	// At 2600 ms: c_overlap replaces c_first subtitle (no sound on c_overlap).
	runner.Advance( 2600000, onSound, onSub );
	Check( soundsFired.size() == 1, "Subtitle-only cue fires no sound" );
	Check( subEvents.size() == 2 && subEvents[1].first == "Jan Ors" && subEvents[1].second == "INTRO_LINE_2",
	       "Overlapping later subtitle takes over cleanly" );

	// At 3600 ms: c_overlap expired (2500+1000=3500 ms) -> clears subtitle.
	runner.Advance( 3600000, onSound, onSub );
	Check( subEvents.size() == 3 && subEvents[2].first.empty() && subEvents[2].second.empty(),
	       "Expired subtitle emits clear transition" );
	Check( !runner.HasActiveSubtitle(), "Runner reports no active subtitle after expiry" );

	// At 4100 ms: c_late fires SFX only.
	runner.Advance( 4100000, onSound, onSub );
	Check( soundsFired.size() == 2 && soundsFired[1] == "c_late", "c_late SFX fires at 4100 ms" );

	// Reset allows clean replay on looping cinematic.
	runner.Reset();
	soundsFired.clear();
	subEvents.clear();
	runner.Advance( 1100000, onSound, onSub );
	Check( soundsFired.size() == 1 && subEvents.size() == 1, "Reset re-arms cues for looping" );
}

void TestValidationErrors()
{
	df3::cin::Timeline tl;
	std::string err;

	Check( !df3::cin::ParseTimeline( "@version 1\n@kind data\ncues { c1 { sound: a } }\n", "t", tl, err ),
	       "Missing at_ms rejected" );
	Check( !df3::cin::ParseTimeline( "@version 1\n@kind data\ncues { c1 { at_ms: -5\nsound: a } }\n", "t", tl, err ),
	       "Negative at_ms rejected" );
	Check( !df3::cin::ParseTimeline( "@version 1\n@kind data\ncues { c1 { at_ms: 100 } }\n", "t", tl, err ),
	       "Cue with neither sound nor text rejected" );
	Check( !df3::cin::ParseTimeline( "@version 1\n@kind data\ncues { c1 { at_ms: 100\nsound: a\nchannel: bog } }\n", "t", tl, err ),
	       "Unknown channel rejected" );
	Check( !df3::cin::ParseTimeline( "@version 1\n@kind data\nunknown_block { x: 1 }\n", "t", tl, err ),
	       "Unknown top-level key rejected" );
}

void TestResolveStemPath()
{
	const std::set<std::string> vfs = {
		"sound/video/ja01_voice.ogg",
		"sound/video/ja01_voice_russian.ogg",
		"sound/german/video/ja02_voice.ogg",
		"music/cinematic_1.ogg",
	};
	auto exists = [&]( const char *p ) { return vfs.count( p ) > 0; };

	Check( df3::cin::ResolveStemPath( "sound/video/ja01_voice", "english", true, exists ) ==
	           "sound/video/ja01_voice.ogg",
	       "English resolves base .ogg" );
	Check( df3::cin::ResolveStemPath( "sound/video/ja01_voice", "russian", true, exists ) ==
	           "sound/video/ja01_voice_russian.ogg",
	       "Foreign language prefers suffix-localized .ogg" );
	Check( df3::cin::ResolveStemPath( "sound/video/ja02_voice", "german", true, exists ) ==
	           "sound/german/video/ja02_voice.ogg",
	       "Foreign language supports sound/<lang>/ directory override" );
	Check( df3::cin::ResolveStemPath( "sound/video/ja01_voice", "french", true, exists ) ==
	           "sound/video/ja01_voice.ogg",
	       "Missing foreign stem falls back to base .ogg" );
	Check( df3::cin::ResolveStemPath( "music/cinematic_1", "russian", false, exists ) ==
	           "music/cinematic_1.ogg",
	       "Non-localized music stem resolves directly" );
}

} // namespace

int main()
{
	TestParseAndRunner();
	TestValidationErrors();
	TestResolveStemPath();

	if ( gFailures != 0 ) {
		std::fprintf( stderr, "cin_timeline_test: %d failure(s)\n", gFailures );
		return 1;
	}
	std::printf( "cin_timeline_test: PASS\n" );
	return 0;
}
