/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "core/quicksave_rotation.h"

#include <cstdio>
#include <set>
#include <string>

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
	if (!cond) {
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++g_failures;
	}
}

void TestClassification() {
	Check(df3::IsQuicksaveName("quick"), "quick recognized");
	Check(df3::IsQuicksaveName("QUICK"), "QUICK case-insensitive");
	Check(df3::IsQuicksaveName("quik"), "legacy quik recognized");
	Check(!df3::IsQuicksaveName("quick_1"), "quick_1 is backup slot, not trigger");
	Check(!df3::IsQuicksaveName("auto"), "auto is not quicksave");
	Check(!df3::IsQuicksaveName("manual01"), "manual save is not quicksave");
	Check(df3::ClampQuicksaveBackups(-5) == 0, "negative clamped to 0");
	Check(df3::ClampQuicksaveBackups(99) == df3::kMaxQuicksaveBackups, "excess clamped to max");
}

void TestRotationSequence() {
	std::set<std::string> disk;
	auto exists = [&](const std::string& name) { return disk.count(name) > 0; };

	// Empty disk: no rename ops needed
	auto ops0 = df3::PlanQuicksaveRotation("quick", 3, exists);
	Check(ops0.empty(), "empty disk yields 0 ops");

	// Save #1 wrote "quick"; before Save #2 expect quick -> quick_1
	disk.insert("quick");
	auto ops1 = df3::PlanQuicksaveRotation("quick", 3, exists);
	Check(ops1.size() == 1 && ops1[0].from == "quick" && ops1[0].to == "quick_1",
		"first rotation moves quick -> quick_1");

	// Simulate applying ops and writing new quick
	for (const auto& op : ops1) {
		disk.erase(op.from);
		disk.insert(op.to);
	}
	disk.insert("quick");

	// Before Save #3 expect top-down order: quick_1 -> quick_2, then quick -> quick_1
	auto ops2 = df3::PlanQuicksaveRotation("quick", 3, exists);
	Check(ops2.size() == 2 &&
		ops2[0].from == "quick_1" && ops2[0].to == "quick_2" &&
		ops2[1].from == "quick" && ops2[1].to == "quick_1",
		"second rotation shifts top-down without clobbering");

	for (const auto& op : ops2) {
		disk.erase(op.from);
		disk.insert(op.to);
	}
	disk.insert("quick");

	// Before Save #4 expect full ring: quick_2 -> quick_3, quick_1 -> quick_2, quick -> quick_1
	auto ops3 = df3::PlanQuicksaveRotation("quick", 3, exists);
	Check(ops3.size() == 3 &&
		ops3[0].from == "quick_2" && ops3[0].to == "quick_3" &&
		ops3[1].from == "quick_1" && ops3[1].to == "quick_2" &&
		ops3[2].from == "quick" && ops3[2].to == "quick_1",
		"full 3-backup ring rotates strictly top-down");

	// Disabled rotation (0 backups) produces no ops
	auto opsDisabled = df3::PlanQuicksaveRotation("quick", 0, exists);
	Check(opsDisabled.empty(), "0 backups disables rotation");

	// Non-quicksave name produces no ops
	auto opsManual = df3::PlanQuicksaveRotation("slot1", 3, exists);
	Check(opsManual.empty(), "non-quicksave ignored");
}

} // namespace

int main() {
	TestClassification();
	TestRotationSequence();
	if (g_failures > 0) {
		std::fprintf(stderr, "quicksave_rotation_test: %d FAILURE(S)\n", g_failures);
		return 1;
	}
	std::printf("quicksave_rotation_test: ALL PASS\n");
	return 0;
}
