/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "core/cin_storyboard.h"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
	if (!cond) {
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++g_failures;
	}
}

void TestPrefixAndTimestamps() {
	std::string clean;
	Check(df3::SanitizeStoryboardPrefix("coruscant_sb-01", clean) && clean == "coruscant_sb-01", "valid prefix");
	Check(!df3::SanitizeStoryboardPrefix("../evil", clean), "path traversal rejected");
	Check(!df3::SanitizeStoryboardPrefix("bad/slash", clean), "slash rejected");
	Check(!df3::SanitizeStoryboardPrefix("", clean), "empty prefix rejected");

	std::vector<int64_t> ts;
	Check(df3::ParseStoryboardTimestampsMs("1500, 0, 500, 1500, 3000", ts), "valid csv timestamps");
	Check(ts.size() == 4 && ts[0] == 0 && ts[1] == 500 && ts[2] == 1500 && ts[3] == 3000,
		"timestamps sorted and deduplicated");

	Check(!df3::ParseStoryboardTimestampsMs("", ts), "empty list rejected");
	Check(!df3::ParseStoryboardTimestampsMs("-100,500", ts), "negative timestamp rejected");
	Check(!df3::ParseStoryboardTimestampsMs("500,abc", ts), "non-numeric rejected");
	Check(!df3::ParseStoryboardTimestampsMs("9999999", ts), "out-of-range timestamp rejected");
}

void TestStateMachineAndManifest() {
	df3::CinStoryboardState sb;
	Check(sb.Start("briefing", "coruscant/intro", {0, 1200, 2500}), "storyboard started");
	Check(sb.active && sb.HasNextTarget() && sb.CurrentTargetMs() == 0, "first target is 0ms");

	const auto rec0 = sb.MakeCurrentRecord();
	Check(rec0.pngName == "briefing_0" && rec0.jsonName == "briefing_0.json", "record 0 names");
	sb.CommitCurrentShot();
	Check(sb.active && sb.CurrentTargetMs() == 1200, "advanced to 1200ms");

	sb.CommitCurrentShot();
	Check(sb.active && sb.CurrentTargetMs() == 2500, "advanced to 2500ms");

	sb.CommitCurrentShot();
	Check(!sb.active && !sb.HasNextTarget() && sb.captured.size() == 3, "completed after 3 shots");

	const std::string manifest = df3::FormatStoryboardManifestJson(sb.prefix, sb.scriptName, sb.captured);
	Check(manifest.find("\"shotCount\": 3") != std::string::npos, "manifest shotCount=3");
	Check(manifest.find("\"image\": \"briefing_1200.png\"") != std::string::npos, "manifest image entry");
	Check(manifest.find("\"frameDump\": \"briefing_2500.json\"") != std::string::npos, "manifest frameDump entry");
}

} // namespace

int main() {
	TestPrefixAndTimestamps();
	TestStateMachineAndManifest();
	if (g_failures > 0) {
		std::fprintf(stderr, "cin_storyboard_test: %d FAILURE(S)\n", g_failures);
		return 1;
	}
	std::printf("cin_storyboard_test: ALL PASS\n");
	return 0;
}
