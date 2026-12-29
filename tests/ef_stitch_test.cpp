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
#include <cstdlib>
#include <filesystem>
#include <fstream>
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

	// 4. STITCH-01 Red-to-Green: origin-brush bmodel (*1) + shared worldspawn plane + thread key prefixing.
	{
		auto makeOriginBrushPart = [](const std::string& name, float zOff) {
			df3migrate::StitchPart p;
			p.mapName = name;
			p.hasExplicitOffset = true;
			p.offset[0] = 0.0f; p.offset[1] = 0.0f; p.offset[2] = zOff;

			dfw::Material mat;
			mat.name = "texture/enterprise/door";
			p.src.materials.push_back(mat);

			// Shared plane 0 used by BOTH worldspawn (*0) and origin-brush submodel (*1).
			dfw::ColPlane pl;
			pl.normal[0] = 0.0f; pl.normal[1] = 0.0f; pl.normal[2] = 1.0f;
			pl.dist = 64.0f;
			p.src.planes.push_back(pl);

			dfw::ColBrushSide bs0; bs0.planeNum = 0; bs0.materialIdx = 0;
			dfw::ColBrushSide bs1; bs1.planeNum = 0; bs1.materialIdx = 0;
			p.src.brushSides.push_back(bs0);
			p.src.brushSides.push_back(bs1);

			dfw::ColBrush b0;
			b0.firstSide = 0; b0.sideCount = 1;
			b0.mins[0] = -100; b0.mins[1] = -100; b0.mins[2] = 0;
			b0.maxs[0] = 100;  b0.maxs[1] = 100;  b0.maxs[2] = 64;
			dfw::ColBrush b1;
			b1.firstSide = 1; b1.sideCount = 1;
			b1.mins[0] = -16; b1.mins[1] = -16; b1.mins[2] = -32;
			b1.maxs[0] = 16;  b1.maxs[1] = 16;  b1.maxs[2] = 64;
			p.src.brushes.push_back(b0);
			p.src.brushes.push_back(b1);

			df3convert::ModelBrushRange wm;
			wm.mins[0] = -100; wm.mins[1] = -100; wm.mins[2] = 0;
			wm.maxs[0] = 100;  wm.maxs[1] = 100;  wm.maxs[2] = 64;
			wm.firstBrush = 0; wm.brushCount = 1;
			p.src.models.push_back(wm);

			df3convert::ModelBrushRange subOrig;
			subOrig.mins[0] = -16; subOrig.mins[1] = -16; subOrig.mins[2] = -32;
			subOrig.maxs[0] = 16;  subOrig.maxs[1] = 16;  subOrig.maxs[2] = 64;
			subOrig.firstBrush = 1; subOrig.brushCount = 1;
			p.src.models.push_back(subOrig);

			df3convert::SceneMesh mOrig;
			mOrig.name = "orig_door";
			mOrig.material = "texture/enterprise/door";
			mOrig.modelIdx = 1;
			mOrig.positions = { -16, -16, -32, 16, -16, -32, 16, 16, 64 };
			mOrig.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
			mOrig.uv0 = { 0, 0, 1, 0, 1, 1 };
			mOrig.indices = { 0, 1, 2 };
			p.src.meshes.push_back(mOrig);

			df3convert::AuthoredColMesh ecm;
			ecm.modelIdx = 1;
			ecm.vertices = { -16, -16, -32, 16, -16, -32, 16, 16, 64 };
			ecm.indices = { 0, 1, 2 };
			p.src.extraColMeshes.push_back(ecm);

			p.src.entities =
				"{\n\"classname\" \"worldspawn\"\n}\n"
				"{\n\"classname\" \"info_player_start\"\n\"origin\" \"0 0 32\"\n}\n"
				"{\n\"classname\" \"func_door\"\n\"model\" \"*1\"\n\"origin\" \"10 20 30\"\n"
				"\"targetname\" \"lift_door\"\n\"thread\" \"door_open_seq\"\n"
				"\"killthread\" \"globalCommon_Autosave\"\n}\n";
			return p;
		};

		std::vector<df3migrate::StitchPart> parts;
		parts.push_back(makeOriginBrushPart("part_a", 0.0f));
		parts.push_back(makeOriginBrushPart("part_b", 1000.0f));

		df3convert::LevelSource merged;
		df3migrate::StitchStats st;
		std::string err;
		CHECK(df3migrate::StitchLevelSources(parts, merged, &st, err));

		// Part 1's origin-brush submodel (*2) MUST stay in local space while entity origin shifts by +1000.
		CHECK(merged.models.size() == 3);
		CHECK(std::fabs(merged.models[2].mins[2] - (-32.0f)) < 0.01f);
		CHECK(std::fabs(merged.models[2].maxs[2] - 64.0f) < 0.01f);
		CHECK(merged.brushes.size() == 4);
		CHECK(std::fabs(merged.brushes[3].mins[2] - (-32.0f)) < 0.01f);
		CHECK(std::fabs(merged.meshes[1].positions[2] - (-32.0f)) < 0.01f);
		CHECK(merged.extraColMeshes.size() == 2);
		CHECK(std::fabs(merged.extraColMeshes[1].vertices[2] - (-32.0f)) < 0.01f);

		// Shared plane 0 for worldspawn (brush 1 in Pass 1) MUST be shifted to 1064, while
		// origin-brush (brush 3 in Pass 2) MUST reference a distinct unshifted plane with dist == 64!
		const uint32_t worldPlaneIdx = merged.brushSides[merged.brushes[1].firstSide].planeNum;
		const uint32_t origPlaneIdx = merged.brushSides[merged.brushes[3].firstSide].planeNum;
		CHECK(worldPlaneIdx != origPlaneIdx);
		CHECK(std::fabs(merged.planes[worldPlaneIdx].dist - 1064.0f) < 0.01f);
		CHECK(std::fabs(merged.planes[origPlaneIdx].dist - 64.0f) < 0.01f);

		// Entity origin shifts to "10 20 1030", map-local thread prefixes to "s1_door_open_seq",
		// while global allowlist thread "globalCommon_Autosave" stays unprefixed.
		CHECK(merged.entities.find("\"origin\" \"10 20 1030\"") != std::string::npos);
		CHECK(merged.entities.find("\"thread\" \"s1_door_open_seq\"") != std::string::npos);
		CHECK(merged.entities.find("\"killthread\" \"globalCommon_Autosave\"") != std::string::npos);
	}

	// 5. STITCH-01 ScaleLevelSource + StitchLevelSources with part.scale = 1.45f on origin-brush bmodel.
	{
		df3migrate::StitchPart p0 = MakeSamplePart("p0", "");
		df3migrate::StitchPart p1 = MakeSamplePart("p1", "");
		p1.scale = 1.45f;
		p1.hasExplicitOffset = true;
		p1.offset[0] = 0.0f; p1.offset[1] = 0.0f; p1.offset[2] = -2000.0f;
		p1.src.entities =
			"{\n\"classname\" \"worldspawn\"\n}\n"
			"{\n\"classname\" \"info_player_start\"\n\"origin\" \"0 0 32\"\n}\n"
			"{\n\"classname\" \"func_door\"\n\"model\" \"*1\"\n\"origin\" \"100 0 0\"\n}\n";

		df3convert::LevelSource merged;
		df3migrate::StitchStats st;
		std::string err;
		CHECK(df3migrate::StitchLevelSources({ p0, p1 }, merged, &st, err));
		CHECK(st.placements.size() == 2);
		CHECK(std::fabs(st.placements[1].scale - 1.45f) < 0.001f);
		// Entity origin scaled by 1.45 (100 -> 145) + offset (0, 0, -2000).
		CHECK(merged.entities.find("\"origin\" \"145 0 -2000\"") != std::string::npos);
		// Unshifted local origin-brush bmodel (*2) stays scaled by 1.45 around local (0,0,0), NOT -2000!
		CHECK(std::fabs(merged.models[2].mins[0] - (-16.0f * 1.45f)) < 0.05f);
		CHECK(std::fabs(merged.models[2].maxs[2] - (64.0f * 1.45f)) < 0.05f);
	}

	// 6. STITCH-01 ef_stitch_scripts.py: 1.45x + offset, allowlist, shared @include hoisting,
	//    dual-reference safe .cam/.kfc/.cin shifting, soundtrack + setactivesection + stitch_started_s1.
	{
		namespace fs = std::filesystem;
		const fs::path scriptPy = fs::path(__FILE__).parent_path().parent_path() / "tools/migrate/ef_stitch_scripts.py";
		CHECK(fs::is_regular_file(scriptPy));
		const fs::path tmpRoot = fs::temp_directory_path() / "ef_stitch_scripts_test_tmp";
		std::error_code ec;
		fs::remove_all(tmpRoot, ec);

		auto writeTxt = [](const fs::path& p, const std::string& body) {
			std::error_code dec;
			fs::create_directories(p.parent_path(), dec);
			std::ofstream os(p, std::ios::binary);
			os << body;
		};
		auto readTxt = [](const fs::path& p) -> std::string {
			std::ifstream is(p, std::ios::binary);
			return std::string((std::istreambuf_iterator<char>(is)), std::istreambuf_iterator<char>());
		};

		const fs::path ef1Dir = tmpRoot / "ef1";
		writeTxt(ef1Dir / "maps/global_scripts/global_common.dfscript",
			"@version 1\n@kind script\n\nfloat globalCommon_SharedCounter = 0;\n"
			"void globalCommon_Autosave()\n{\n    print(\"save\");\n}\n");
		writeTxt(ef1Dir / "music/ef1_part_a.dfscript", "@version 1\n@kind data\nmusic { path: music }\n");
		writeTxt(ef1Dir / "music/ef1_part_b.dfscript", "@version 1\n@kind data\nmusic { path: music }\n");
		writeTxt(ef1Dir / "cams/cam_b.dfscript",
			"@version 1\n@kind data\n\ncamera_path {\n\tn0 {\n\t\ttargetname: cam_b\n"
			"\t\torigin: (100.0, 200.0, 300.0)\n\t\twatch: player\n\t}\n}\n");
		writeTxt(ef1Dir / "cams/kfc_shared.dfscript",
			"@version 1\n@kind data\n\nkeyframe_camera {\n\tpath_0 {\n\t\tframecount: 1\n"
			"\t\tf0 {\n\t\t\tposition: (10.0, 20.0, 30.0)\n\t\t}\n\t}\n}\n");
		writeTxt(ef1Dir / "cins/cin_b.dfscript",
			"@version 1\n@kind script\n\nOrigins\n{\n    Origin\n    {\n"
			"        name \"cin_b\"\n        origin 100.0 200.0 300.0\n    }\n}\n"
			"Actors\n{\n    Actor\n    {\n        name \"a0\"\n        origin 10.0 0.0 0.0\n    }\n}\n"
			"Cameras\n{\n    Camera\n    {\n        name \"c0\"\n        camfile \"kfc_shared\"\n    }\n}\n");

		writeTxt(ef1Dir / "maps/part_a.dfscript",
			"@version 1\n@kind script\n\n@include \"maps/global_scripts/global_common.dfscript\"\n"
			"float secFlag = 0;\nvoid localFn()\n{\n    $door.origin( '10 20 30' );\n}\n"
			"void main()\n{\n    waitForPlayer();\n    thread localFn();\n}\n");
		writeTxt(ef1Dir / "maps/part_b.dfscript",
			"@version 1\n@kind script\n\n@include \"maps/global_scripts/global_common.dfscript\"\n"
			"float secFlag = 0;\nvoid localFn()\n{\n"
			"    $door.origin( '100 200 300' );\n"
			"    $cam1.load( \"cam_b\" );\n"
			"    $cam2.loadKFC( \"kfc_shared\" );\n"
			"    entity cin = createCinematic( \"cin_b\" );\n"
			"    cin.startAtOrigin( '100 200 300' );\n"
			"    globalCommon_Autosave();\n"
			"    globalCommon_SharedCounter = 1;\n"
			"}\n"
			"void main()\n{\n    waitForPlayer();\n    $btn.onuse( \"localFn\" );\n    thread localFn();\n}\n");

		const fs::path manPath = tmpRoot / "manifest.json";
		writeTxt(manPath,
			"{\n"
			"  \"world\": \"uss_voyager\",\n"
			"  \"game\": \"ef1\",\n"
			"  \"scale\": 1.45,\n"
			"  \"parts\": [\n"
			"    {\"index\": 0, \"map\": \"part_a\", \"id\": \"part_a\", \"prefix\": \"\", \"scale\": 1.45, \"offset\": [0, 0, 0], \"entryOrigin\": [0, 0, 32], \"entryAngle\": 0},\n"
			"    {\"index\": 1, \"map\": \"part_b\", \"id\": \"part_b\", \"prefix\": \"s1_\", \"scale\": 1.45, \"offset\": [4000, -2000, 1000], \"entryOrigin\": [4000, -2000, 1032], \"entryAngle\": 90}\n"
			"  ]\n"
			"}\n");

		const std::string cmd = "python3 \"" + scriptPy.string() + "\" --data-root \"" + tmpRoot.string() +
			"\" --game ef1 --src-game ef1 --world uss_voyager --manifest \"" + manPath.string() + "\"";
		CHECK(std::system(cmd.c_str()) == 0);

		const std::string mergedScr = readTxt(ef1Dir / "maps/uss_voyager.dfscript");
		// Shared include hoisted ONCE at top.
		const size_t firstInc = mergedScr.find("@include \"maps/global_scripts/global_common.dfscript\"");
		CHECK(firstInc != std::string::npos);
		CHECK(mergedScr.find("@include \"maps/global_scripts/global_common.dfscript\"", firstInc + 1) == std::string::npos);
		// Section 1 symbols prefixed while global allowlist symbols stay unprefixed.
		CHECK(mergedScr.find("void s1_main()") != std::string::npos);
		CHECK(mergedScr.find("void s1_localFn()") != std::string::npos);
		CHECK(mergedScr.find("float s1_secFlag = 0;") != std::string::npos);
		CHECK(mergedScr.find("$s1_door.origin( '4145.00 -1710.00 1435.00' );") != std::string::npos);
		CHECK(mergedScr.find("cin.startAtOrigin( '4145.00 -1710.00 1435.00' );") != std::string::npos);
		CHECK(mergedScr.find("$s1_btn.onuse( \"s1_localFn\" );") != std::string::npos);
		CHECK(mergedScr.find("globalCommon_Autosave();") != std::string::npos);
		CHECK(mergedScr.find("globalCommon_SharedCounter = 1;") != std::string::npos);
		// Part 0 scaled by 1.45 with 0 offset.
		CHECK(mergedScr.find("$door.origin( '14.50 29.00 43.50' );") != std::string::npos);
		// stitch_enter_part_b switches section, soundtrack, and starts s1_main once.
		CHECK(mergedScr.find("stuffcmd( \"setactivesection 1\\n\" );") != std::string::npos);
		CHECK(mergedScr.find("soundtrack( \"music/ef1_part_b.mus\" );") != std::string::npos);
		CHECK(mergedScr.find("thread s1_main();") != std::string::npos);
		CHECK(mergedScr.find("HUB02_REBIND_BEGIN") != std::string::npos);

		// Dual-reference safety: standalone kfc_shared shifted by *1.45 + offset, while .cin-owned
		// kfc_shared scaled by *1.45 ONLY (NO +offset)!
		const std::string camB = readTxt(ef1Dir / "cams/s1_cam_b.dfscript");
		CHECK(camB.find("origin: (4145.0000, -1710.0000, 1435.0000)") != std::string::npos);
		CHECK(camB.find("targetname: s1_cam_b") != std::string::npos);
		CHECK(camB.find("watch: player") != std::string::npos);

		const std::string kfcStandalone = readTxt(ef1Dir / "cams/s1_kfc_shared.dfscript");
		CHECK(kfcStandalone.find("position: (4014.5000, -1971.0000, 1043.5000)") != std::string::npos);

		const std::string cinB = readTxt(ef1Dir / "cins/s1_cin_b.dfscript");
		CHECK(cinB.find("origin 4145.000000 -1710.000000 1435.000000") != std::string::npos);
		CHECK(cinB.find("camfile \"s1_cin_kfc_shared\"") != std::string::npos);

		const std::string kfcCin = readTxt(ef1Dir / "cams/s1_cin_kfc_shared.dfscript");
		CHECK(kfcCin.find("position: (14.5000, 29.0000, 43.5000)") != std::string::npos);

		fs::remove_all(tmpRoot, ec);
	}

	if (gFailures)
	{
		std::fprintf(stderr, "ef_stitch_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("ef_stitch_test: %d checks passed\n", gChecks);
	return 0;
}
