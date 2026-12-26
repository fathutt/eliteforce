/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for GEO-01 / GEO-02 seamless LevelSource stitcher.

#include "src/core/surfaceflags.h"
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

df3migrate::StitchPart MakeSamplePart(const std::string& name, const std::string& nextMap, bool addNoDrawDup = false)
{
	df3migrate::StitchPart p;
	p.mapName = name;
	if (addNoDrawDup)
	{
		dfw::Material nd;
		nd.name = "texture/borg/wall";
		nd.surfaceFlags = SURF_NODRAW;
		p.src.materials.push_back(nd);
	}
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
	m.positions = { 0, 0, 0, 100, 0, 0, 0, 100, 128 };
	m.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
	m.uv0 = { 0, 0, 1, 0, 0, 1 };
	m.indices = { 0, 1, 2 };
	p.src.meshes.push_back(m);

	dfw::AreaCell ac;
	ac.mins[0] = -100; ac.mins[1] = -100; ac.mins[2] = 0;
	ac.maxs[0] = 100;  ac.maxs[1] = 100;  ac.maxs[2] = 128;
	ac.area = 0;
	ac.cluster = 0;
	p.src.areaCells.push_back(ac);
	p.src.vis.numClusters = 1;
	p.src.vis.rowBytes = 1;
	p.src.vis.bits = { 0x01 };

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
	// 1. Campaign episode stitch: worldspawn-first, SURF_NODRAW isolation, Z-stacking, block-diagonal PVS.
	{
		std::vector<df3migrate::StitchPart> parts;
		parts.push_back(MakeSamplePart("m1l1a-borg_sphere", "m1l1b-borg_sphere", true));
		parts.push_back(MakeSamplePart("m1l1b-borg_sphere", "", false));

		df3convert::LevelSource merged;
		df3migrate::StitchStats st;
		std::string err;
		CHECK(df3migrate::StitchLevelSources(parts, merged, &st, err));
		CHECK(err.empty());
		CHECK(st.partsMerged == 2);
		CHECK(st.totalMeshes == 2);
		CHECK(st.totalModels == 3); // world + *1 (part 0) + *2 (part 1)
		CHECK(st.seamlessLinks == 1);
		CHECK(st.placements.size() == 2);

		// Visible material and SURF_NODRAW duplicate stay distinct.
		CHECK(merged.materials.size() == 2);
		CHECK((merged.materials[0].surfaceFlags & SURF_NODRAW) != 0);
		CHECK((merged.materials[1].surfaceFlags & SURF_NODRAW) == 0);

		// Part 0 stays at (0,0,0); Part 1 stacks below Part 0 along -Z with 512u clearance.
		CHECK(std::fabs(st.placements[0].offset[2]) < 0.01f);
		CHECK(st.placements[1].playableMaxs[2] <= st.placements[0].playableMins[2] - 511.0f);

		// worldspawn MUST be entity #0 before any synthetic stitch_map_* markers.
		const size_t posWorld = merged.entities.find("\"worldspawn\"");
		const size_t posMarker = merged.entities.find("stitch_map_");
		CHECK(posWorld != std::string::npos);
		CHECK(posMarker != std::string::npos);
		CHECK(posWorld < posMarker);

		// Submodels, targetnames, seamless markers, and trigger_changelevel preserved.
		CHECK(merged.meshes[0].modelIdx == 1);
		CHECK(merged.meshes[1].modelIdx == 2);
		CHECK(merged.entities.find("\"model\" \"*2\"") != std::string::npos);
		CHECK(merged.entities.find("\"targetname\" \"s1_door_a\"") != std::string::npos);
		CHECK(merged.entities.find("\"targetname\" \"s1_entry_spawn\"") != std::string::npos);
		CHECK(merged.entities.find("\"targetname\" \"s1_spawn\"") != std::string::npos);
		CHECK(merged.entities.find("\"targetname\" \"stitch_map_m1l1b_borg_sphere\"") != std::string::npos);
		CHECK(merged.entities.find("\"classname\" \"trigger_changelevel\"") != std::string::npos);

		// Block-diagonal PVS isolates part 0 (cluster 0) from part 1 (cluster 1).
		CHECK(merged.vis.numClusters == 2);
		CHECK(merged.vis.rowBytes == 1);
		CHECK(merged.vis.bits.size() == 2);
		CHECK(merged.vis.bits[0] == 0x01); // cluster 0 sees only cluster 0
		CHECK(merged.vis.bits[1] == 0x02); // cluster 1 sees only cluster 1
	}

	// 2. Unified Ship Hub layout: vertical deck stack + XY holodeck annex.
	{
		std::vector<df3migrate::StitchPart> parts;
		parts.push_back(MakeSamplePart("tour/deck01", ""));
		parts.push_back(MakeSamplePart("tour/deck02", ""));
		parts.push_back(MakeSamplePart("_holodeck_proton", ""));

		df3convert::LevelSource merged;
		df3migrate::StitchStats st;
		df3migrate::StitchOptions opt;
		opt.isHub = true;
		opt.hubDeckCount = 2;
		std::string err;
		CHECK(df3migrate::StitchLevelSources(parts, merged, &st, err, opt));
		CHECK(st.placements.size() == 3);
		// Deck 2 stacks below Deck 1; Holodeck sits beside the ship in +X.
		CHECK(st.placements[1].playableMaxs[2] <= st.placements[0].playableMins[2] - 511.0f);
		CHECK(st.placements[2].playableMins[0] >= st.placements[0].playableMaxs[0] + 511.0f);
		CHECK(merged.entities.find("\"targetname\" \"stitch_map_tour_deck02\"") != std::string::npos);
		CHECK(merged.entities.find("\"targetname\" \"stitch_map__holodeck_proton\"") != std::string::npos);
	}

	if (gFailures)
	{
		std::fprintf(stderr, "ef_stitch_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("ef_stitch_test: %d checks passed\n", gChecks);
	return 0;
}
