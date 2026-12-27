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

	// 3. FIX-06: Giant outer skyportal / exterior shell (like s02e05 m6-exterior) MUST NOT
	//    overlap any other part's full geometry/areaCells/entity bounds and MUST stay inside +/-64000.
	{
		auto makeBoxPart = [](const std::string& name,
							  const float playMin[3], const float playMax[3],
							  const float skyMin[3], const float skyMax[3]) {
			df3migrate::StitchPart p;
			p.mapName = name;
			dfw::Material matWall;
			matWall.name = "texture/enterprise/wall";
			p.src.materials.push_back(matWall);
			dfw::Material matSky;
			matSky.name = "texture/common/skyportal";
			matSky.surfaceFlags = SURF_SKY;
			p.src.materials.push_back(matSky);

			df3convert::ModelBrushRange wm;
			for (int a = 0; a < 3; ++a)
			{
				wm.mins[a] = std::min(playMin[a], skyMin[a]);
				wm.maxs[a] = std::max(playMax[a], skyMax[a]);
			}
			wm.firstBrush = 0; wm.brushCount = 0;
			p.src.models.push_back(wm);

			df3convert::SceneMesh mPlay;
			mPlay.name = "play";
			mPlay.material = "texture/enterprise/wall";
			mPlay.modelIdx = 0;
			mPlay.positions = {
				playMin[0], playMin[1], playMin[2],
				playMax[0], playMin[1], playMin[2],
				playMax[0], playMax[1], playMax[2]
			};
			mPlay.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
			mPlay.uv0 = { 0, 0, 1, 0, 1, 1 };
			mPlay.indices = { 0, 1, 2 };
			p.src.meshes.push_back(mPlay);

			df3convert::SceneMesh mSky;
			mSky.name = "sky";
			mSky.material = "texture/common/skyportal";
			mSky.surfaceFlags = SURF_SKY;
			mSky.modelIdx = 0;
			mSky.positions = {
				skyMin[0], skyMin[1], skyMin[2],
				skyMax[0], skyMin[1], skyMin[2],
				skyMax[0], skyMax[1], skyMax[2]
			};
			mSky.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
			mSky.uv0 = { 0, 0, 1, 0, 1, 1 };
			mSky.indices = { 0, 1, 2 };
			p.src.meshes.push_back(mSky);

			dfw::AreaCell ac;
			for (int a = 0; a < 3; ++a)
			{
				ac.mins[a] = std::min(playMin[a], skyMin[a]);
				ac.maxs[a] = std::max(playMax[a], skyMax[a]);
			}
			ac.area = 0;
			ac.cluster = 0;
			p.src.areaCells.push_back(ac);
			p.src.vis.numClusters = 1;
			p.src.vis.rowBytes = 1;
			p.src.vis.bits = { 0x01 };
			p.src.entities = "{\n\"classname\" \"worldspawn\"\n}\n{\n\"classname\" \"info_player_start\"\n\"origin\" \"0 0 32\"\n}\n";
			return p;
		};

		const float p0PlayMin[3] = { -1000, -1000, 0 }, p0PlayMax[3] = { 1000, 1000, 500 };
		const float p0SkyMin[3]  = { -12000, -10000, -3500 }, p0SkyMax[3] = { 2000, -2000, 1000 };
		const float p1PlayMin[3] = { -800, -800, 0 }, p1PlayMax[3] = { 800, 800, 400 };
		const float p1SkyMin[3]  = { -1200, -1200, -200 }, p1SkyMax[3] = { 1200, 1200, 600 };
		const float p2PlayMin[3] = { -2500, -1500, 0 }, p2PlayMax[3] = { 2500, 1500, 600 };
		const float p2SkyMin[3]  = { -2600, -1600, -100 }, p2SkyMax[3] = { 2600, 1600, 700 };
		const float p3PlayMin[3] = { -2000, -2000, -500 }, p3PlayMax[3] = { 2000, 2000, 1000 };
		const float p3SkyMin[3]  = { -52000, -22000, -10000 }, p3SkyMax[3] = { 28000, 30000, 6000 };

		std::vector<df3migrate::StitchPart> parts;
		parts.push_back(makeBoxPart("m6l0-attack", p0PlayMin, p0PlayMax, p0SkyMin, p0SkyMax));
		parts.push_back(makeBoxPart("m6-deck1", p1PlayMin, p1PlayMax, p1SkyMin, p1SkyMax));
		parts.push_back(makeBoxPart("m6-deck8", p2PlayMin, p2PlayMax, p2SkyMin, p2SkyMax));
		parts.push_back(makeBoxPart("m6-exterior", p3PlayMin, p3PlayMax, p3SkyMin, p3SkyMax));

		df3convert::LevelSource merged;
		df3migrate::StitchStats st;
		std::string err;
		CHECK(df3migrate::StitchLevelSources(parts, merged, &st, err));
		CHECK(st.placements.size() == 4);
		CHECK(merged.areaCells.size() == 4);

		for (size_t i = 0; i < merged.areaCells.size(); ++i)
		{
			for (int a = 0; a < 3; ++a)
			{
				CHECK(merged.areaCells[i].mins[a] >= -64000.0f);
				CHECK(merged.areaCells[i].maxs[a] <= 64000.0f);
			}
			for (size_t j = i + 1; j < merged.areaCells.size(); ++j)
			{
				const bool overlap =
					merged.areaCells[i].mins[0] < merged.areaCells[j].maxs[0] &&
					merged.areaCells[i].maxs[0] > merged.areaCells[j].mins[0] &&
					merged.areaCells[i].mins[1] < merged.areaCells[j].maxs[1] &&
					merged.areaCells[i].maxs[1] > merged.areaCells[j].mins[1] &&
					merged.areaCells[i].mins[2] < merged.areaCells[j].maxs[2] &&
					merged.areaCells[i].maxs[2] > merged.areaCells[j].mins[2];
				CHECK(!overlap);
			}
		}
	}

	if (gFailures)
	{
		std::fprintf(stderr, "ef_stitch_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("ef_stitch_test: %d checks passed\n", gChecks);
	return 0;
}
