/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// CIN-18: Pure dev-only cinematic transport & storyboard planner.
// Zero engine dependencies so timestamp parsing, seek-step budgeting, and
// storyboard manifest generation can be unit-tested standalone.

#include "core/frame_inspector.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace df3 {

constexpr int64_t kMaxStoryboardTimestampMs = 600000; // 10 minutes cap
constexpr size_t kMaxStoryboardShots = 64;

inline bool SanitizeStoryboardPrefix(std::string_view raw, std::string& out) {
	out.clear();
	if (raw.empty()) {
		return false;
	}
	for (unsigned char c : raw) {
		if (std::isalnum(c) || c == '_' || c == '-') {
			out.push_back(static_cast<char>(c));
		} else {
			return false;
		}
	}
	return !out.empty() && out.size() <= 48;
}

// Parses comma- or whitespace-separated non-negative integer millisecond timestamps
// (e.g. "0,500,1500,3000"), sorts ascending, deduplicates, and validates bounds.
inline bool ParseStoryboardTimestampsMs(std::string_view spec, std::vector<int64_t>& out) {
	out.clear();
	size_t i = 0;
	const size_t n = spec.size();
	while (i < n) {
		while (i < n && (spec[i] == ',' || spec[i] == ';' || std::isspace(static_cast<unsigned char>(spec[i])))) {
			++i;
		}
		if (i >= n) {
			break;
		}
		const size_t start = i;
		while (i < n && spec[i] != ',' && spec[i] != ';' && !std::isspace(static_cast<unsigned char>(spec[i]))) {
			++i;
		}
		const std::string token(spec.substr(start, i - start));
		if (token.empty()) {
			continue;
		}
		for (unsigned char c : token) {
			if (!std::isdigit(c)) {
				out.clear();
				return false;
			}
		}
		char* endPtr = nullptr;
		const long long val = std::strtoll(token.c_str(), &endPtr, 10);
		if (!endPtr || *endPtr != '\0' || val < 0 || val > kMaxStoryboardTimestampMs) {
			out.clear();
			return false;
		}
		out.push_back(static_cast<int64_t>(val));
		if (out.size() > kMaxStoryboardShots) {
			out.clear();
			return false;
		}
	}
	if (out.empty()) {
		return false;
	}
	std::sort(out.begin(), out.end());
	out.erase(std::unique(out.begin(), out.end()), out.end());
	return true;
}

struct StoryboardShotRecord {
	int64_t timestampMs = 0;
	std::string pngName;
	std::string jsonName;
};

struct CinStoryboardState {
	bool active = false;
	std::string prefix;
	std::string scriptName;
	std::vector<int64_t> targetsMs;
	size_t nextIndex = 0;
	bool waitingRenderFrame = false;
	std::vector<StoryboardShotRecord> captured;

	void Reset() {
		active = false;
		prefix.clear();
		scriptName.clear();
		targetsMs.clear();
		nextIndex = 0;
		waitingRenderFrame = false;
		captured.clear();
	}

	bool Start(const std::string& cleanPrefix, const std::string& script, std::vector<int64_t> timesMs) {
		Reset();
		if (cleanPrefix.empty() || timesMs.empty()) {
			return false;
		}
		active = true;
		prefix = cleanPrefix;
		scriptName = script;
		targetsMs = std::move(timesMs);
		nextIndex = 0;
		waitingRenderFrame = false;
		return true;
	}

	bool HasNextTarget() const {
		return active && nextIndex < targetsMs.size();
	}

	int64_t CurrentTargetMs() const {
		return HasNextTarget() ? targetsMs[nextIndex] : 0;
	}

	StoryboardShotRecord MakeCurrentRecord() const {
		const int64_t ts = CurrentTargetMs();
		StoryboardShotRecord rec;
		rec.timestampMs = ts;
		rec.pngName = prefix + "_" + std::to_string(ts);
		rec.jsonName = prefix + "_" + std::to_string(ts) + ".json";
		return rec;
	}

	void CommitCurrentShot() {
		if (!HasNextTarget()) {
			return;
		}
		captured.push_back(MakeCurrentRecord());
		++nextIndex;
		waitingRenderFrame = false;
		if (nextIndex >= targetsMs.size()) {
			active = false;
		}
	}
};

inline std::string FormatStoryboardManifestJson(
	const std::string& prefix,
	const std::string& scriptName,
	const std::vector<StoryboardShotRecord>& shots) {
	std::string out;
	out.reserve(512 + shots.size() * 128);
	out += "{\n";
	out += "  \"schemaVersion\": 1,\n";
	out += "  \"prefix\": " + JsonEscapeString(prefix) + ",\n";
	out += "  \"script\": " + JsonEscapeString(scriptName) + ",\n";
	out += "  \"shotCount\": " + std::to_string(shots.size()) + ",\n";
	out += "  \"shots\": [";
	if (!shots.empty()) {
		out += "\n";
	}
	for (size_t i = 0; i < shots.size(); ++i) {
		out += "    {\n";
		out += "      \"timestampMs\": " + std::to_string(shots[i].timestampMs) + ",\n";
		out += "      \"image\": " + JsonEscapeString(shots[i].pngName + ".png") + ",\n";
		out += "      \"frameDump\": " + JsonEscapeString(shots[i].jsonName) + "\n";
		out += (i + 1 < shots.size()) ? "    },\n" : "    }\n";
	}
	out += shots.empty() ? "]\n" : "  ]\n";
	out += "}\n";
	return out;
}

} // namespace df3
