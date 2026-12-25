/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for GEO-01 seamless LevelSource stitcher.

#include "tools/migrate/ef_stitch.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace
{

int gChecks = 0;
int gFailures = 0;

#define CHECK(cond)                                                               \
	do {                                                                          \
		++gChecks;                                                                \
		if (!(cond)) {                                                            \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
			++gFailures;                                                          \
		}                                                                         \
	} while (0)

df3migrate::StitchPart MakeSamplePart(const std::string& name, const std::string& nextMap)
{
	df3migrate::StitchPart p;
	p.mapName = name;
	dfw::Material mat;
	mat.name = "texture/borg/wall";
	p.src.materials.push_back(mat);

	df3convert::ModelBrushRange wm;
	wm.mins[0] = -100; wm.mins[1] = -100; wm.mins[2] = 0;
	wm.maxs[0] = 100;  wm.maxs[1] = 100;  wm.maxs[2] = 128;
	wm.firstBrush = 0; wm.brushCount = 0;
	p.src.models.push_back(wm);

	df3convert::ModelBrushRange sub;
	sub.mins[0] = -16; sub.mins[1] = -16; sub.mins[2] = 0;
	sub.maxs[0] = 16;  sub.maxs[1] = 16;  sub.maxs[2] = 64;
	sub.firstBrush = 0; sub.brushCount = 0;
	p.src.models.push_back(sub);

	df3convert::SceneMesh m;
	m.name = "wall_0";
	m.material = "texture/borg/wall";
	m.modelIdx = 1;
	m.positions = { 0, 0, 0, 100, 0, 0, 0, 100, 0 };
	m.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
	m.uv0 = { 0, 0, 1, 0, 0, 1 };
	m.indices = { 0, 1, 2 };
	p.src.meshes.push_back(m);

	p.src.entities =
		"{\n\"classname\" \"worldspawn\"\n}\n"
		"{\n\"classname\" \"info_player_start\"\n\"origin\" \"0 0 32\"\n}\n"
		"{\n\"classname\" \"func_door\"\n\"model\" \"*1\"\n\"targetname\" \"door_a\"\n}\n";
	if (!nextMap.empty())
	{
		p.src.entities += "{\n\"classname\" \"trigger_changelevel\"\n\"map\" \"" + nextMap + "\"\n}\n";
	}
	return p;
}

} // namespace

int main()
{
	std::vector<df3migrate::StitchPart> parts;
	parts.push_back(MakeSamplePart("m1l1a-borg_sphere", "m1l1b-borg_sphere"));
	parts.push_back(MakeSamplePart("m1l1b-borg_sphere", ""));

	df3convert::LevelSource merged;
	df3migrate::StitchStats st;
	std::string err;
	CHECK(df3migrate::StitchLevelSources(parts, merged, &st, err));
	CHECK(err.empty());
	CHECK(st.partsMerged == 2);
	CHECK(st.totalMeshes == 2);
	CHECK(st.totalModels == 3); // world + *1 (part 0) + *2 (part 1)
	CHECK(st.seamlessLinks == 1);
	// Materials deduplicated.
	CHECK(merged.materials.size() == 1);
	// Part 1 submodel remapped from *1 -> *2, targetname prefixed s1_door_a.
	CHECK(merged.meshes[0].modelIdx == 1);
	CHECK(merged.meshes[1].modelIdx == 2);
	// Part 1 geometry shifted cleanly past part 0 maxX (100 + 512 - (-100) = 712).
	CHECK(std::fabs(merged.meshes[1].positions[0] - 712.0f) < 0.01f);
	CHECK(merged.entities.find("\"model\" \"*2\"") != std::string::npos);
	CHECK(merged.entities.find("\"targetname\" \"s1_door_a\"") != std::string::npos);
	CHECK(merged.entities.find("\"targetname\" \"s1_entry_spawn\"") != std::string::npos);
	CHECK(merged.entities.find("\"target\" \"s1_entry_spawn\"") != std::string::npos);
	CHECK(merged.entities.find("trigger_changelevel") == std::string::npos);

	if (gFailures)
	{
		std::fprintf(stderr, "ef_stitch_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("ef_stitch_test: %d checks passed\n", gChecks);
	return 0;
}
