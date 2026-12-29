/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit & integration tests for HUB-02:
//  1. Zoned .dfnav: 48u Jefferies tube crawl clearance (DFNAV_AREA_CRAWL) +
//     standing-agent blockage + bidirectional vertical off-mesh ladder links.
//  2. Zoned lightgrid in df3_adapter: worldspawn _lightgrid_bounds and
//     is_holodeck_annex=1 exclusion prevent annex coordinates from bloating grid.
//  3. Canonical MSD layout tool (tools/migrate/ef_hub02_layout.py --self-test).

#include "DetourNavMeshQuery.h"
#include "src/asset/dfnav.h"
#include "src/asset/dfw.h"
#include "src/core/surfaceflags.h"
#include "tools/convert/nav_build.h"

#ifdef HUB02_HAVE_BAKE
#include "tools/bake/df3_adapter.h"
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

namespace
{

int g_pass = 0;
int g_fail = 0;

void Check(bool cond, const char* msg)
{
	if (cond)
	{
		++g_pass;
	}
	else
	{
		++g_fail;
		std::fprintf(stderr, "FAIL: %s\n", msg);
	}
}

void AddBoxColBrush(dfw::World& world,
					float x0, float y0, float z0,
					float x1, float y1, float z1,
					uint32_t contentFlags = CONTENTS_SOLID)
{
	dfw::ColBrush b;
	b.firstSide = (uint32_t)world.collision.brushSides.size();
	b.sideCount = 6;
	b.contentFlags = contentFlags;
	b.mins[0] = x0; b.mins[1] = y0; b.mins[2] = z0;
	b.maxs[0] = x1; b.maxs[1] = y1; b.maxs[2] = z1;

	const float planes[6][4] = {
		{ -1, 0, 0, -x0 }, { 1, 0, 0, x1 },
		{ 0, -1, 0, -y0 }, { 0, 1, 0, y1 },
		{ 0, 0, -1, -z0 }, { 0, 0, 1, z1 },
	};
	for (const auto& p : planes)
	{
		dfw::ColPlane cp;
		cp.normal[0] = p[0]; cp.normal[1] = p[1]; cp.normal[2] = p[2]; cp.dist = p[3];
		const uint32_t pi = (uint32_t)world.collision.planes.size();
		world.collision.planes.push_back(cp);
		dfw::ColBrushSide s;
		s.planeNum = pi;
		world.collision.brushSides.push_back(s);
	}
	world.collision.brushes.push_back(b);
}

bool FindPathWithFilter(const dtNavMesh& mesh,
						const float startZ[3],
						const float goalZ[3],
						unsigned short includeFlags,
						std::vector<float>& outPtsZ)
{
	dtNavMeshQuery q;
	if (dtStatusFailed(q.init(&mesh, 512)))
		return false;
	float s[3], g[3];
	dfnav::ZUpToRecast(startZ, s);
	dfnav::ZUpToRecast(goalZ, g);
	const float ext[3] = { 48.0f, 64.0f, 48.0f };
	dtQueryFilter filter;
	filter.setIncludeFlags(includeFlags);

	dtPolyRef sRef = 0, gRef = 0;
	float ns[3], ng[3];
	if (dtStatusFailed(q.findNearestPoly(s, ext, &filter, &sRef, ns)) || !sRef)
		return false;
	if (dtStatusFailed(q.findNearestPoly(g, ext, &filter, &gRef, ng)) || !gRef)
		return false;
	dtPolyRef polys[256];
	int nPolys = 0;
	if (dtStatusFailed(q.findPath(sRef, gRef, ns, ng, &filter, polys, &nPolys, 256)) || nPolys <= 0)
		return false;
	if (polys[nPolys - 1] != gRef)
		return false;

	float straight[256 * 3];
	int nStraight = 0;
	if (dtStatusFailed(q.findStraightPath(ns, ng, polys, nPolys, straight, nullptr, nullptr, &nStraight, 256)) ||
		nStraight <= 0)
		return false;
	outPtsZ.clear();
	for (int i = 0; i < nStraight; ++i)
	{
		float p[3];
		dfnav::RecastToZUp(&straight[i * 3], p);
		outPtsZ.push_back(p[0]);
		outPtsZ.push_back(p[1]);
		outPtsZ.push_back(p[2]);
	}
	return true;
}

void TestCrawlNavAndLadderLinks()
{
	dfw::World w;
	// Deck 1 main hall (z=0 floor, tall ceiling z=160)
	AddBoxColBrush(w, -256.0f, -128.0f, -16.0f, 0.0f, 128.0f, 0.0f);
	AddBoxColBrush(w, -256.0f, -128.0f, 160.0f, 0.0f, 128.0f, 176.0f);

	// 48u-tall Jefferies crawl tube from x=0..256 (z=0 floor, z=48 ceiling) + side walls
	AddBoxColBrush(w, 0.0f, -64.0f, -16.0f, 384.0f, 64.0f, 0.0f);
	AddBoxColBrush(w, 0.0f, -64.0f, 48.0f, 384.0f, 64.0f, 64.0f);
	AddBoxColBrush(w, 0.0f, -80.0f, 0.0f, 384.0f, -64.0f, 64.0f);
	AddBoxColBrush(w, 0.0f, 64.0f, 0.0f, 384.0f, 80.0f, 64.0f);

	// Deck 2 upper room (z=192 floor, tall ceiling)
	AddBoxColBrush(w, 256.0f, -128.0f, 176.0f, 512.0f, 128.0f, 192.0f);
	AddBoxColBrush(w, 256.0f, -128.0f, 320.0f, 512.0f, 128.0f, 336.0f);

	dfw::Model m0;
	m0.firstBrush = 0;
	m0.brushCount = (uint32_t)w.collision.brushes.size();
	m0.contents = CONTENTS_SOLID;
	w.models.push_back(m0);

	// Vertical trigger_ladder connecting Jefferies landing (320, 0, 4) <-> Upper room (320, 0, 196)
	dfw::Entity ladder;
	ladder.classname = "trigger_ladder";
	auto addStrProp = [&](const char* k, const char* v) {
		dfw::EntityProp p;
		p.key = k;
		p.type = dfw::EntityPropType::String;
		p.strVal = v;
		ladder.props.push_back(p);
	};
	addStrProp("targetname", "test_jeff_ladder");
	addStrProp("ladder_bottom", "320 0 4");
	addStrProp("ladder_top", "320 0 196");
	w.entityList.push_back(ladder);

	dtNavMesh mesh;
	df3convert::NavBuildOptions opt;
	df3convert::NavBuildStats stats;
	std::string err;
	Check(df3convert::BuildNavMeshFromWorld(w, opt, mesh, &stats, err), "crawl+ladder navmesh builds");
	Check(stats.crawlPolys > 0, "48u Jefferies tube emitted DFNAV_AREA_CRAWL polys");
	Check(stats.ladderLinks == 1, "vertical trigger_ladder emitted off-mesh ladder link");

	const float lowerStart[3] = { -128.0f, 0.0f, 4.0f };
	const float upperGoal[3] = { 448.0f, 0.0f, 196.0f };

	// Standing-only filter (excludes kNavPolyFlagCrawl) cannot pass through the 48u Jefferies tube.
	std::vector<float> blockedPts;
	Check(!FindPathWithFilter(mesh, lowerStart, upperGoal, df3convert::kNavPolyFlagWalk | df3convert::kNavPolyFlagLadder,
							  blockedPts),
		  "standing-only agent is blocked by 48u Jefferies tube");

	// Crawl + ladder filter navigates Deck 1 -> 48u Jefferies tube -> Ladder -> Deck 2 (and back down!).
	const unsigned short fullFlags =
		df3convert::kNavPolyFlagWalk | df3convert::kNavPolyFlagCrawl | df3convert::kNavPolyFlagLadder;
	std::vector<float> upPts;
	Check(FindPathWithFilter(mesh, lowerStart, upperGoal, fullFlags, upPts),
		  "crawl+ladder agent navigates 48u Jefferies tube up vertical ladder to Deck 2");

	std::vector<float> downPts;
	Check(FindPathWithFilter(mesh, upperGoal, lowerStart, fullFlags, downPts),
		  "bidirectional ladder link navigates Deck 2 down to Deck 1");
}

#ifdef HUB02_HAVE_BAKE
void TestZonedLightgridBounds()
{
	auto makeBaseWorld = [](const char* entsText) {
		dfw::World w;
		// World model 0 inflated to Y=-64000 by distant holodeck annex
		dfw::Model m0;
		m0.mins[0] = -8600.0f; m0.mins[1] = -65000.0f; m0.mins[2] = -1600.0f;
		m0.maxs[0] = 8600.0f;  m0.maxs[1] = 3325.0f;   m0.maxs[2] = 1600.0f;
		w.models.push_back(m0);
		std::memcpy(w.info.boundsMin, m0.mins, sizeof(m0.mins));
		std::memcpy(w.info.boundsMax, m0.maxs, sizeof(m0.maxs));
		dfw::Material mat;
		mat.name = "texture/common/caulk";
		w.materials.push_back(mat);
		w.entities = entsText;
		return w;
	};

	df3::bake::Df3AdapterOptions adapterOpts;
	df3::bake::BakeOptions bakeOpts;
	df3::bake::Df3AdapterReport report;
	df3::bake::BakeScene scene;
	std::string err;

	// Case A: Explicit worldspawn "_lightgrid_bounds" keeps ship lightgrid tight (<= 64u cell size)
	const dfw::World wExplicit = makeBaseWorld(
		"{\n\"classname\" \"worldspawn\"\n\"_lightgrid_bounds\" \"-8600 -3325 -1600 8600 3325 1600\"\n}\n");
	Check(df3::bake::BuildSceneFromDfw(wExplicit, adapterOpts, scene, bakeOpts, report, err),
		  "BuildSceneFromDfw with _lightgrid_bounds succeeds");
	Check(scene.grid.enabled && std::fabs(scene.grid.cellSize[0] - 64.0f) < 0.01f,
		  "_lightgrid_bounds keeps tight 64u lightgrid without annex coarsening");
	Check(scene.grid.origin[1] >= -3328.0f && scene.grid.origin[1] <= -3200.0f,
		  "_lightgrid_bounds excludes Y=-65000 annex origin");

	// Case B: Automatic exclusion of is_holodeck_annex = 1 stitch_map_* sections
	const dfw::World wAnnex = makeBaseWorld(
		"{\n\"classname\" \"worldspawn\"\n}\n"
		"{\n\"classname\" \"func_teleportdest\"\n\"targetname\" \"stitch_map_deck1\"\n"
		"\"is_holodeck_annex\" \"0\"\n\"stitch_mins\" \"-8600 -3325 -1600\"\n\"stitch_maxs\" \"8600 3325 1600\"\n}\n"
		"{\n\"classname\" \"func_teleportdest\"\n\"targetname\" \"stitch_map_holo1\"\n"
		"\"is_holodeck_annex\" \"1\"\n\"stitch_mins\" \"-2000 -65000 -1600\"\n\"stitch_maxs\" \"2000 -61000 0\"\n}\n");
	Check(df3::bake::BuildSceneFromDfw(wAnnex, adapterOpts, scene, bakeOpts, report, err),
		  "BuildSceneFromDfw with is_holodeck_annex succeeds");
	Check(scene.grid.enabled && std::fabs(scene.grid.cellSize[0] - 64.0f) < 0.01f &&
			  scene.grid.origin[1] >= -3328.0f,
		  "is_holodeck_annex=1 automatically excluded from ship lightgrid bounds");
}
#endif

#ifndef _WIN32
std::string ReadTextFile(const std::filesystem::path& p)
{
	std::ifstream is(p, std::ios::binary);
	return std::string((std::istreambuf_iterator<char>(is)), std::istreambuf_iterator<char>());
}

std::string TrimAscii(const std::string& s)
{
	size_t a = 0;
	while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n'))
		++a;
	size_t b = s.size();
	while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n'))
		--b;
	return s.substr(a, b - a);
}

bool ParseVec3(const std::string& s, float out[3])
{
	std::istringstream iss(s);
	return static_cast<bool>(iss >> out[0] >> out[1] >> out[2]);
}

void TestCoplanarDeckTurboliftAndLadders(const char* repoRoot)
{
	const std::filesystem::path tmpDir =
		std::filesystem::temp_directory_path() / ("hub02_coplanar_reg_" + std::to_string((long long)getpid()));
	std::error_code ec;
	std::filesystem::remove_all(tmpDir, ec);
	std::filesystem::create_directories(tmpDir, ec);

	const std::string pyCmd =
		"python3 -c '\n"
		"import json, sys\n"
		"from pathlib import Path\n"
		"repo = Path(sys.argv[1])\n"
		"root = Path(sys.argv[2])\n"
		"sys.path.insert(0, str(repo / \"tools/migrate\"))\n"
		"import ef_hub02_layout as h\n"
		"sd = root / \"ef2/level/src/uss_enterprise_e\"\n"
		"sd.mkdir(parents=True, exist_ok=True)\n"
		"gltf = {\"asset\": {\"version\": \"2.0\"}, \"buffers\": [{\"byteLength\": 0}], \"bufferViews\": [], \"accessors\": [], \"materials\": [], \"meshes\": [], \"nodes\": [], \"scenes\": [{\"nodes\": []}]}\n"
		"bdata = bytearray()\n"
		"h._append_box_mesh_to_glb(gltf, bdata, \"p0_m0_0\", \"texture/enterprise/floor\", (1400, -5000, -16), (1800, -4500, 0), 0, 0)\n"
		"h._write_glb(sd / \"scene.glb\", gltf, bdata)\n"
		"(sd / \"level.src\").write_text(\"df3_level 1\\ngrid_size 64 64 128\\nglobal_fog -1\\narea_count 1\\nmaterial \\\"texture/enterprise/floor\\\" 0 1\\nmodel -12000 -6000 -6000 2500 500 500 0 1 1\\n\", encoding=\"utf-8\")\n"
		"(sd / \"collision.src\").write_text(\"df3_collision 1\\nplane 1 0 0 100\\nplane -1 0 0 100\\nplane 0 1 0 100\\nplane 0 -1 0 100\\nplane 0 0 1 100\\nplane 0 0 -1 100\\nside 0 0 0\\nside 1 0 0\\nside 2 0 0\\nside 3 0 0\\nside 4 0 0\\nside 5 0 0\\nbrush 0 6 1 -100 -100 -16 100 100 0\\n\", encoding=\"utf-8\")\n"
		"(sd / \"entities.src\").write_text(\"{\\n\\\"classname\\\" \\\"worldspawn\\\"\\n}\\n{\\n\\\"classname\\\" \\\"func_teleportdest\\\"\\n\\\"targetname\\\" \\\"stitch_map_ent_deck1_bridge\\\"\\n\\\"origin\\\" \\\"1512 -4753 0\\\"\\n\\\"stitch_part\\\" \\\"0\\\"\\n\\\"stitch_mins\\\" \\\"1386 -5996 -48\\\"\\n\\\"stitch_maxs\\\" \\\"2480 -4394 299\\\"\\n}\\n\", encoding=\"utf-8\")\n"
		"manifest = {\n"
		"  \"world\": \"uss_enterprise_e\", \"game\": \"ef2\", \"hub\": True,\n"
		"  \"parts\": [\n"
		"    {\"index\": 0, \"map\": \"ent-deck1_bridge\", \"id\": \"ent_deck1_bridge\", \"prefix\": \"\", \"offset\": [0, 0, 0], \"playableMins\": [1386, -5996, -48], \"playableMaxs\": [2480, -4394, 299], \"entryOrigin\": [1512, -4753, 0], \"entryAngle\": 315},\n"
		"    {\"index\": 1, \"map\": \"ent-deck7a\", \"id\": \"ent_deck7a\", \"prefix\": \"s1_\", \"offset\": [0, 0, -5376], \"playableMins\": [-10000, -1000, -5392], \"playableMaxs\": [-9600, 1000, -5376], \"entryOrigin\": [-9928, 768, -5376], \"entryAngle\": 135},\n"
		"    {\"index\": 2, \"map\": \"ent-deck7b\", \"id\": \"ent_deck7b\", \"prefix\": \"s2_\", \"offset\": [0, 0, 16032], \"playableMins\": [-11000, -6000, 15392], \"playableMaxs\": [-8500, -3500, 16448], \"entryOrigin\": [-9696, -3560, 16036], \"entryAngle\": 45},\n"
		"    {\"index\": 3, \"map\": \"ent-deck7c\", \"id\": \"ent_deck7c\", \"prefix\": \"s3_\", \"offset\": [0, 0, -7496], \"playableMins\": [-11000, -2500, -7504], \"playableMaxs\": [-9100, 1900, -7304], \"entryOrigin\": [-9928, 768, -7492], \"entryAngle\": 135},\n"
		"    {\"index\": 4, \"map\": \"ent-deck8\", \"id\": \"ent_deck8\", \"prefix\": \"s4_\", \"offset\": [0, 0, -12872], \"playableMins\": [-12840, -2741, -12880], \"playableMaxs\": [-9252, 200, -12640], \"entryOrigin\": [-12216, -2241, -12872], \"entryAngle\": 315},\n"
		"    {\"index\": 5, \"map\": \"ent-deck11\", \"id\": \"ent_deck11\", \"prefix\": \"s5_\", \"offset\": [0, 0, -19016], \"playableMins\": [-11716, -1508, -19272], \"playableMaxs\": [-9208, 2060, -18696], \"entryOrigin\": [-9928, 1, -19016], \"entryAngle\": 135},\n"
		"    {\"index\": 6, \"map\": \"ent-deck16_engineering\", \"id\": \"ent_deck16_engineering\", \"prefix\": \"s6_\", \"offset\": [40000, 0, -192], \"playableMins\": [36152, -1664, -400], \"playableMaxs\": [39245, 1024, 608], \"entryOrigin\": [38758, -447, -192], \"entryAngle\": 225},\n"
		"    {\"index\": 7, \"map\": \"ent-training1\", \"id\": \"ent_training1\", \"prefix\": \"s7_\", \"offset\": [47000, -64000, -2230], \"playableMins\": [47420, -65090, -2552], \"playableMaxs\": [53096, -61408, -1592], \"entryOrigin\": [48952, -62272, -2056], \"entryAngle\": 270}\n"
		"  ]\n"
		"}\n"
		"(sd / \"stitch_manifest.json\").write_text(json.dumps(manifest), encoding=\"utf-8\")\n"
		"(root / \"ef2/maps\").mkdir(parents=True, exist_ok=True)\n"
		"(root / \"ef2/maps/uss_enterprise_e.dfscript\").write_text(\"@version 1\\n@kind script\\nvoid main()\\n{\\n}\\n# === HUB02_REBIND_BEGIN ===\\n# === HUB02_REBIND_END ===\\n\", encoding=\"utf-8\")\n"
		"h.apply_hub02_layout(root, \"ef2\", \"uss_enterprise_e\", repo / \"tools/migrate/ef_stitch_groups.json\")\n"
		"' \"" + std::string(repoRoot) + "\" \"" + tmpDir.string() + "\"";

	const int pyRc = std::system(pyCmd.c_str());
	Check(pyRc == 0, "coplanar-deck synthetic apply_hub02_layout succeeds");

	const std::filesystem::path srcDir = tmpDir / "ef2/level/src/uss_enterprise_e";
	const std::string entText = ReadTextFile(srcDir / "entities.src");
	const std::string lvlText = ReadTextFile(srcDir / "level.src");
	const std::string mapScriptText = ReadTextFile(tmpDir / "ef2/maps/uss_enterprise_e.dfscript");
	const std::string rebindText = ReadTextFile(tmpDir / "ef2/maps/generated/uss_enterprise_e_hub_rebind.dfscript");

	// Parse model AABBs from level.src
	struct Box { float mins[3]; float maxs[3]; std::string name; };
	std::vector<Box> models;
	{
		std::istringstream ls(lvlText);
		std::string line;
		while (std::getline(ls, line))
		{
			if (line.rfind("model ", 0) == 0)
			{
				std::istringstream ms(line.substr(6));
				Box b{};
				if (ms >> b.mins[0] >> b.mins[1] >> b.mins[2] >> b.maxs[0] >> b.maxs[1] >> b.maxs[2])
					models.push_back(b);
			}
		}
	}

	// Parse entities.src
	std::vector<std::map<std::string, std::string>> entities;
	{
		std::istringstream es(entText);
		std::string line;
		bool inEnt = false;
		std::map<std::string, std::string> cur;
		while (std::getline(es, line))
		{
			const std::string t = TrimAscii(line);
			if (t == "{")
			{
				inEnt = true;
				cur.clear();
			}
			else if (t == "}")
			{
				if (inEnt)
					entities.push_back(cur);
				inEnt = false;
			}
			else if (inEnt)
			{
				const size_t q1 = t.find('"');
				const size_t q2 = (q1 != std::string::npos) ? t.find('"', q1 + 1) : std::string::npos;
				const size_t q3 = (q2 != std::string::npos) ? t.find('"', q2 + 1) : std::string::npos;
				const size_t q4 = (q3 != std::string::npos) ? t.find('"', q3 + 1) : std::string::npos;
				if (q4 != std::string::npos)
				{
					cur[t.substr(q1 + 1, q2 - q1 - 1)] = t.substr(q3 + 1, q4 - q3 - 1);
				}
			}
		}
	}

	// 1. No two generated func_door (tl_door_*) share overlapping AABBs / identical coordinates.
	std::vector<Box> tlDoors;
	for (const auto& e : entities)
	{
		const auto cnIt = e.find("classname");
		const auto tnIt = e.find("targetname");
		const auto mdIt = e.find("model");
		if (cnIt == e.end() || tnIt == e.end() || mdIt == e.end())
			continue;
		if (cnIt->second == "func_door" && tnIt->second.rfind("tl_door_", 0) == 0 && mdIt->second.size() > 1 &&
			mdIt->second[0] == '*')
		{
			const unsigned long idx = std::strtoul(mdIt->second.c_str() + 1, nullptr, 10);
			if (idx < models.size())
			{
				Box b = models[idx];
				b.name = tnIt->second;
				const auto orgIt = e.find("origin");
				float org[3] = { 0.0f, 0.0f, 0.0f };
				if (orgIt != e.end() && ParseVec3(orgIt->second, org))
				{
					for (int k = 0; k < 3; ++k)
					{
						b.mins[k] += org[k];
						b.maxs[k] += org[k];
					}
				}
				tlDoors.push_back(b);
			}
		}
	}
	Check(!tlDoors.empty(), "coplanar hub generates tl_door_* func_door entities");
	bool doorOverlap = false;
	for (size_t i = 0; i < tlDoors.size(); ++i)
	{
		for (size_t j = i + 1; j < tlDoors.size(); ++j)
		{
			bool sep = false;
			for (int k = 0; k < 3; ++k)
			{
				if (tlDoors[i].maxs[k] <= tlDoors[j].mins[k] + 0.5f ||
					tlDoors[j].maxs[k] <= tlDoors[i].mins[k] + 0.5f)
				{
					sep = true;
					break;
				}
			}
			if (!sep)
			{
				doorOverlap = true;
				std::fprintf(stderr, "OVERLAP tl_door: %s vs %s\n", tlDoors[i].name.c_str(), tlDoors[j].name.c_str());
			}
		}
	}
	Check(!doorOverlap, "no two generated tl_door_* func_door entities share overlapping AABBs");

	// 2. turbolift_travel_to has strictly unique targetDeck branches (no shadowed duplicate if blocks).
	bool duplicateBranch = false;
	bool foundTurboliftFn = false;
	{
		const size_t fnPos = rebindText.find("void turbolift_travel_to(");
		if (fnPos != std::string::npos)
		{
			const size_t bodyStart = rebindText.find('{', fnPos);
			if (bodyStart != std::string::npos)
			{
				foundTurboliftFn = true;
				int depth = 1;
				size_t pos = bodyStart + 1;
				while (pos < rebindText.size() && depth > 0)
				{
					if (rebindText[pos] == '{')
						++depth;
					else if (rebindText[pos] == '}')
						--depth;
					++pos;
				}
				const std::string fnBody = rebindText.substr(bodyStart, pos - bodyStart);
				std::set<std::string> seenConds;
				size_t scan = 0;
				while ((scan = fnBody.find("if", scan)) != std::string::npos)
				{
					const bool prevOk = (scan == 0) || !(std::isalnum((unsigned char)fnBody[scan - 1]) || fnBody[scan - 1] == '_');
					const size_t lp = fnBody.find('(', scan + 2);
					if (prevOk && lp != std::string::npos && TrimAscii(fnBody.substr(scan + 2, lp - (scan + 2))).empty())
					{
						const size_t rp = fnBody.find(')', lp + 1);
						if (rp != std::string::npos)
						{
							const std::string cond = TrimAscii(fnBody.substr(lp + 1, rp - (lp + 1)));
							if (cond.find("targetDeck") != std::string::npos && !seenConds.insert(cond).second)
							{
								duplicateBranch = true;
								std::fprintf(stderr, "SHADOWED branch in turbolift_travel_to: if (%s)\n", cond.c_str());
							}
						}
					}
					scan += 2;
				}
			}
		}
	}
	Check(foundTurboliftFn, "turbolift_travel_to definition exists in hub_rebind.dfscript");
	Check(!duplicateBranch, "turbolift_travel_to has strictly unique targetDeck branches");

	// 3. turbolift_travel_to has at least one live caller/trigger wiring in hub scripts/entities.
	int liveCallers = 0;
	for (const std::string* scr : { &rebindText, &mapScriptText })
	{
		size_t scan = 0;
		while ((scan = scr->find("turbolift_travel_to", scan)) != std::string::npos)
		{
			const size_t lineStart = scr->rfind('\n', scan);
			const size_t ls = (lineStart == std::string::npos) ? 0 : lineStart + 1;
			const std::string prefix = TrimAscii(scr->substr(ls, scan - ls));
			const bool isDeclOrDef = (prefix.rfind("void", 0) == 0);
			if (!isDeclOrDef)
			{
				const size_t after = scan + std::strlen("turbolift_travel_to");
				size_t p = after;
				while (p < scr->size() && ((*scr)[p] == ' ' || (*scr)[p] == '\t'))
					++p;
				if (p < scr->size() && (*scr)[p] == '(')
					++liveCallers;
			}
			scan += std::strlen("turbolift_travel_to");
		}
	}
	for (const auto& e : entities)
	{
		const auto cnIt = e.find("classname");
		const auto tnIt = e.find("targetname");
		const auto thIt = e.find("thread");
		if (cnIt != e.end() && cnIt->second == "trigger_use" && tnIt != e.end() &&
			tnIt->second.rfind("hz_tl_call_", 0) == 0)
		{
			++liveCallers;
		}
		if (thIt != e.end() && (thIt->second.find("turbolift_travel_to") != std::string::npos ||
								thIt->second.rfind("hz_tl_call", 0) == 0))
		{
			++liveCallers;
		}
	}
	Check(liveCallers > 0, "turbolift_travel_to has live caller or trigger wiring");

	// 4. Every generated trigger_ladder (hz_jeff_ladder_*) spans real vertical height (>= 64u).
	int ladderCount = 0;
	bool degenerateLadder = false;
	for (const auto& e : entities)
	{
		const auto cnIt = e.find("classname");
		const auto tnIt = e.find("targetname");
		if (cnIt == e.end() || tnIt == e.end())
			continue;
		if (cnIt->second == "trigger_ladder" && tnIt->second.rfind("hz_jeff_ladder_", 0) == 0)
		{
			++ladderCount;
			float bot[3] = {}, top[3] = {};
			const auto bIt = e.find("ladder_bottom");
			const auto tIt = e.find("ladder_top");
			if (bIt == e.end() || tIt == e.end() || !ParseVec3(bIt->second, bot) || !ParseVec3(tIt->second, top) ||
				std::fabs(top[2] - bot[2]) < 64.0f)
			{
				degenerateLadder = true;
				std::fprintf(stderr, "DEGENERATE ladder: %s (dz=%.2f)\n", tnIt->second.c_str(),
							 std::fabs(top[2] - bot[2]));
			}
		}
	}
	Check(ladderCount > 0, "coplanar hub generates hz_jeff_ladder_* trigger_ladder entities");
	Check(!degenerateLadder, "every hz_jeff_ladder_* spans >= 64u vertical distance");

	std::filesystem::remove_all(tmpDir, ec);
}
#endif

} // namespace

int main(int argc, char** argv)
{
	TestCrawlNavAndLadderLinks();
#ifdef HUB02_HAVE_BAKE
	TestZonedLightgridBounds();
#endif

#ifndef _WIN32
	if (argc >= 2 && argv[1] && argv[1][0] != '\0')
	{
		const std::string cmd =
			"python3 \"" + std::string(argv[1]) + "/tools/migrate/ef_hub02_layout.py\" --self-test";
		const int rc = std::system(cmd.c_str());
		Check(rc == 0, "ef_hub02_layout.py --self-test passes");
		TestCoplanarDeckTurboliftAndLadders(argv[1]);
	}
#else
	(void)argc;
	(void)argv;
#endif

	std::printf("hub02_layout_test: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail == 0 ? 0 : 1;
}
