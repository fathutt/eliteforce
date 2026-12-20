/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// SAV-23: Pure quicksave ring-buffer rotation planner.
// Zero engine dependencies so it can be unit-tested standalone and reused
// directly across DF1 / DF2 / DF3 / DF4.

#include <algorithm>
#include <cctype>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace df3 {

constexpr int kDefaultQuicksaveBackups = 3;
constexpr int kMaxQuicksaveBackups = 10;

struct QuicksaveRotateOp {
	std::string from;
	std::string to;
};

inline bool IsQuicksaveName(std::string_view name) {
	if (name.size() != 5 && name.size() != 4) {
		return false;
	}
	std::string lower;
	lower.reserve(name.size());
	for (unsigned char c : name) {
		lower.push_back(static_cast<char>(std::tolower(c)));
	}
	return lower == "quick" || lower == "quik";
}

inline int ClampQuicksaveBackups(int requested) {
	return std::clamp(requested, 0, kMaxQuicksaveBackups);
}

inline std::string FormatQuicksaveSlotName(std::string_view baseName, int index) {
	if (index <= 0) {
		return std::string(baseName);
	}
	return std::string(baseName) + "_" + std::to_string(index);
}

// Plans the top-down rename sequence to rotate existing quicksaves BEFORE
// writing a fresh save to `baseName` (e.g. "quick"):
//   quick_2 -> quick_3
//   quick_1 -> quick_2
//   quick   -> quick_1
// Only slots that currently exist (per `existsFn`) emit a rename op.
// Preserves 100% compatibility with `load quick` (F9) since the newest save
// always lands at `baseName` ("quick").
inline std::vector<QuicksaveRotateOp> PlanQuicksaveRotation(
	std::string_view baseName,
	int backupCount,
	const std::function<bool(const std::string&)>& existsFn) {
	std::vector<QuicksaveRotateOp> ops;
	if (!IsQuicksaveName(baseName)) {
		return ops;
	}
	const int clamped = ClampQuicksaveBackups(backupCount);
	if (clamped <= 0 || !existsFn) {
		return ops;
	}

	for (int idx = clamped; idx >= 1; --idx) {
		const std::string src = FormatQuicksaveSlotName(baseName, idx - 1);
		if (!existsFn(src)) {
			continue;
		}
		const std::string dst = FormatQuicksaveSlotName(baseName, idx);
		ops.push_back(QuicksaveRotateOp{src, dst});
	}
	return ops;
}

} // namespace df3
