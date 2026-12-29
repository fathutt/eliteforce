/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Black-box Wave 1 acceptance suite covering SCALE-01, STITCH-01, HUB-02, and FX-02.

#include "DetourNavMeshQuery.h"
#include "dffx/dffx_bolt_cache.h"
#include "dffx/dffx_parser.h"
#include "dffx/dffx_pool.h"
#include "dffx/dffx_registry.h"
#include "render/vulkan/tr_fx_batch.h"
#include "src/asset/dfmap.h"
#include "src/asset/dfnav.h"
#include "src/asset/dfw.h"
#include "src/core/ef_campaign_config.h"
#include "src/game/cgame/cg_fx_policy.h"
#include "src/game/sim/sim_legacy_types.h"
#include "src/game/sim/sim_shared.h"
#include "src/ui/rml/rml_level_map.h"
#include "tools/convert/nav_build.h"
#include "tools/migrate/bsp_level.h"
#include "tools/migrate/ef1_entity_map.h"
#include "tools/migrate/ef_stitch.h"
#include "tools/migrate/tiki_fx_convert.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{

int gChecks = 0;
int gFailures = 0;

#define ACCEPT_CHECK(cond, msg)                                                 \
	do {                                                                        \
		++gChecks;                                                              \
		if (!(cond)) {                                                          \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);  \
			++gFailures;                                                        \
		}                                                                       \
	} while (0)

bool NearF(float a, float b, float eps = 1e-2f)
{
	return std::fabs(a - b) <= eps;
}

std::string ReadText(const std::filesystem::path& p)
{
	std::ifstream is(p, std::ios::binary);
	return std::string((std::istreambuf_iterator<char>(is)), std::istreambuf_iterator<char>());
}

void WriteText(const std::filesystem::path& p, const std::string& body)
{
	std::error_code ec;
	std::filesystem::create_directories(p.parent_path(), ec);
	std::ofstream os(p, std::ios::binary);
	os << body;
}

void AddSolidBoxBrush(dfw::World& world,
					  float x0, float y0, float z0,
					  float x1, float y1, float z1,
					  uint32_t contentFlags = CONTENTS_SOLID)
{
	dfw::ColBrush b;
	b.firstSide = static_cast<uint32_t>(world.collision.brushSides.size());
	b.sideCount = 6;
	b.contentFlags = contentFlags;
	b.mins[0] = x0; b.mins[1] = y0; b.mins[2] = z0;
	b.maxs[0] = x1; b.maxs[1] = y1; b.maxs[2] = z1;

	const float planes[6][4] = {
		{ -1.0f, 0.0f, 0.0f, -x0 }, { 1.0f, 0.0f, 0.0f, x1 },
		{ 0.0f, -1.0f, 0.0f, -y0 }, { 0.0f, 1.0f, 0.0f, y1 },
		{ 0.0f, 0.0f, -1.0f, -z0 }, { 0.0f, 0.0f, 1.0f, z1 },
	};
	for (const auto& p : planes)
	{
		dfw::ColPlane cp;
		cp.normal[0] = p[0];
		cp.normal[1] = p[1];
		cp.normal[2] = p[2];
		cp.dist = p[3];
		const uint32_t pi = static_cast<uint32_t>(world.collision.planes.size());
		world.collision.planes.push_back(cp);
		dfw::ColBrushSide side;
		side.planeNum = pi;
		world.collision.brushSides.push_back(side);
	}
	world.collision.brushes.push_back(b);
}

bool HasNavPath(const dtNavMesh& mesh,
				const float startZ[3],
				const float goalZ[3],
				unsigned short includeFlags)
{
	dtNavMeshQuery query;
	if (dtStatusFailed(query.init(&mesh, 512)))
		return false;

	float s[3], g[3];
	dfnav::ZUpToRecast(startZ, s);
	dfnav::ZUpToRecast(goalZ, g);

	const float ext[3] = { 48.0f, 64.0f, 48.0f };
	dtQueryFilter filter;
	filter.setIncludeFlags(includeFlags);

	dtPolyRef startRef = 0, goalRef = 0;
	float ns[3], ng[3];
	if (dtStatusFailed(query.findNearestPoly(s, ext, &filter, &startRef, ns)) || !startRef)
		return false;
	if (dtStatusFailed(query.findNearestPoly(g, ext, &filter, &goalRef, ng)) || !goalRef)
		return false;

	dtPolyRef polys[256];
	int nPolys = 0;
	if (dtStatusFailed(query.findPath(startRef, goalRef, ns, ng, &filter, polys, &nPolys, 256)) || nPolys <= 0)
		return false;
	return polys[nPolys - 1] == goalRef;
}

class AcceptanceFxHost final : public dffx::IHost
{
public:
	std::vector<dffx::BillboardDraw> billboards;
	std::vector<dffx::LineDraw> lines;
	std::vector<dffx::LightDraw> lights;

	dffx::MaterialHandle RegisterMaterial(std::string_view) override { return 1; }
	dffx::ModelHandle RegisterModel(std::string_view) override { return 1; }
	dffx::SoundHandle RegisterSound(std::string_view) override { return 1; }
	bool ReadTextFile(std::string_view, std::string&) override { return false; }
	bool ResolveSocket(int32_t, int32_t, int32_t, dffx::Vec3& o, dffx::Mat3& a) override
	{
		o = {};
		a = dffx::Mat3{};
		return true;
	}
	bool GetEntityOrigin(int32_t, dffx::Vec3& o) override { o = {}; return true; }
	dffx::ViewState GetViewState() override { return {}; }
	void TraceWorld(const dffx::Vec3&, const dffx::Vec3&, const dffx::Vec3&,
					const dffx::Vec3& end, int32_t, bool, dffx::TraceResult& out) override
	{
		out = {};
		out.endPos = end;
	}
	uint32_t PointContents(const dffx::Vec3&) override { return 0; }
	void GetWindVector(const dffx::Vec3&, dffx::Vec3& w) override { w = {}; }

	void SubmitBillboard(const dffx::BillboardDraw& d) override { billboards.push_back(d); }
	void SubmitOrientedQuad(const dffx::OrientedQuadDraw&) override {}
	void SubmitLine(const dffx::LineDraw& d) override { lines.push_back(d); }
	void SubmitCylinder(const dffx::CylinderDraw&) override {}
	void SubmitElectricity(const dffx::ElectricityDraw&) override {}
	void SubmitRibbonQuad(const dffx::RibbonQuadDraw&) override {}
	void SubmitModel(const dffx::ModelDraw&) override {}
	void SubmitLight(const dffx::LightDraw& d) override { lights.push_back(d); }
	void SubmitDecal(const dffx::DecalDraw&) override {}
	void PlaySound(const dffx::Vec3&, int32_t, int32_t, dffx::SoundHandle, bool) override {}
	void PlayLocalSound(dffx::SoundHandle, int32_t) override {}
	void CameraShake(const dffx::Vec3&, float, int32_t, int64_t) override {}
};

void VerifyScale01Acceptance(const std::filesystem::path& repoRoot)
{
	// 1. Unified playerViewheight == 85.0f across all EF1 & EF2 episodes and both hubs.
	df3::CampaignConfig ef1Cfg;
	df3::CampaignConfig ef2Cfg;
	std::string err;
	ACCEPT_CHECK(df3::LoadCampaignConfigFromDir((repoRoot / "games/ef1").string(), ef1Cfg, err),
				 "Load ef1 campaign.dfscript");
	err.clear();
	ACCEPT_CHECK(df3::LoadCampaignConfigFromDir((repoRoot / "games/ef2").string(), ef2Cfg, err),
				 "Load ef2 campaign.dfscript");

	ACCEPT_CHECK(NearF(ef1Cfg.playerViewheight, 85.0f), "ef1 campaign playerViewheight == 85");
	ACCEPT_CHECK(NearF(ef2Cfg.playerViewheight, 85.0f), "ef2 campaign playerViewheight == 85");

	const std::array<const char*, 9> ef1Eps = {
		"s01e01", "s01e02", "s01e03", "s01e04", "s01e05",
		"s01e06", "s01e07", "s01e08", "s01e09"
	};
	for (const char* epId : ef1Eps)
	{
		bool found = false;
		for (const auto& ep : ef1Cfg.episodes)
		{
			if (ep.id == epId)
			{
				found = true;
				const float effective = (ep.playerViewheight > 0.0f) ? ep.playerViewheight : ef1Cfg.playerViewheight;
				ACCEPT_CHECK(NearF(effective, 85.0f), "ef1 episode effective playerViewheight == 85");
			}
		}
		ACCEPT_CHECK(found, "ef1 episode present in manifest");
	}
	const auto* voyHub = ef1Cfg.FindEpisodeForMap("uss_voyager");
	ACCEPT_CHECK(voyHub != nullptr && voyHub->isHub, "uss_voyager hub present");
	if (voyHub)
	{
		const float eff = (voyHub->playerViewheight > 0.0f) ? voyHub->playerViewheight : ef1Cfg.playerViewheight;
		ACCEPT_CHECK(NearF(eff, 85.0f), "uss_voyager hub effective playerViewheight == 85");
	}

	const std::array<const char*, 9> ef2Eps = {
		"s02e01", "s02e02", "s02e03", "s02e04", "s02e05",
		"s02e06", "s02e07", "s02e08", "s02e09"
	};
	for (const char* epId : ef2Eps)
	{
		bool found = false;
		for (const auto& ep : ef2Cfg.episodes)
		{
			if (ep.id == epId)
			{
				found = true;
				const float effective = (ep.playerViewheight > 0.0f) ? ep.playerViewheight : ef2Cfg.playerViewheight;
				ACCEPT_CHECK(NearF(effective, 85.0f), "ef2 episode effective playerViewheight == 85");
			}
		}
		ACCEPT_CHECK(found, "ef2 episode present in manifest");
	}
	const auto* entHub = ef2Cfg.FindEpisodeForMap("uss_enterprise_e");
	ACCEPT_CHECK(entHub != nullptr && entHub->isHub, "uss_enterprise_e hub present");
	if (entHub)
	{
		const float eff = (entHub->playerViewheight > 0.0f) ? entHub->playerViewheight : ef2Cfg.playerViewheight;
		ACCEPT_CHECK(NearF(eff, 85.0f), "uss_enterprise_e hub effective playerViewheight == 85");
	}

	// 2. Unified kDefaultPlayerHull invariants.
	ACCEPT_CHECK(NearF(kDefaultPlayerHull.minsX, -22.0f) && NearF(kDefaultPlayerHull.maxsX, 22.0f),
				 "kDefaultPlayerHull X bounds [-22, 22]");
	ACCEPT_CHECK(NearF(kDefaultPlayerHull.minsY, -22.0f) && NearF(kDefaultPlayerHull.maxsY, 22.0f),
				 "kDefaultPlayerHull Y bounds [-22, 22]");
	ACCEPT_CHECK(NearF(kDefaultPlayerHull.minsZ, 0.0f), "kDefaultPlayerHull minsZ == 0");
	ACCEPT_CHECK(NearF(kDefaultPlayerHull.standMaxZ, 96.0f), "kDefaultPlayerHull standMaxZ == 96");
	ACCEPT_CHECK(kDefaultPlayerHull.standViewHeight == 85, "kDefaultPlayerHull standViewHeight == 85");
	ACCEPT_CHECK(NearF(kDefaultPlayerHull.crouchMaxZ, 49.0f), "kDefaultPlayerHull crouchMaxZ == 49");
	ACCEPT_CHECK(kDefaultPlayerHull.crouchViewHeight == 43, "kDefaultPlayerHull crouchViewHeight == 43");
	ACCEPT_CHECK(NearF(kDefaultPlayerHull.deadMaxZ, 32.0f), "kDefaultPlayerHull deadMaxZ == 32");
	ACCEPT_CHECK(kDefaultPlayerHull.deadViewHeight == 90, "kDefaultPlayerHull deadViewHeight == 90");
	ACCEPT_CHECK(NearF(kDefaultPlayerHull.stepSize, 33.0f), "kDefaultPlayerHull stepSize == 33");
	ACCEPT_CHECK(NearF(STEPSIZE, 33.0f) && NearF(MAXS_Z, 96.0f) && NearF(CROUCH_MAXS_Z, 49.0f) &&
				 CROUCH_VIEWHEIGHT == 43, "shared hull macros match kDefaultPlayerHull");

	// 3. MapEf1EntitiesToEf2 + ScaleLevelSource(..., kEf1ToEf2Scale) contract.
	ACCEPT_CHECK(NearF(df3migrate::kEf1ToEf2Scale, 1.45f, 1e-4f), "kEf1ToEf2Scale == 1.45");

	const std::string rawEnts =
		"{\n"
		"\"classname\" \"worldspawn\"\n"
		"\"distancecull\" \"1000\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"npc_borg\"\n"
		"\"origin\" \"100 0 24\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"npc_species8472\"\n"
		"\"origin\" \"200 0 24\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"misc_model_breakable\"\n"
		"\"model\" \"models/mapobjects/tour_mode/chair.md3\"\n"
		"\"origin\" \"60 40 0\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"func_door\"\n"
		"\"model\" \"*1\"\n"
		"\"speed\" \"100\"\n"
		"}\n"
		"{\n"
		"\"classname\" \"func_door\"\n"
		"\"model\" \"*2\"\n"
		"\"lip\" \"10\"\n"
		"\"speed\" \"120\"\n"
		"}\n";

	const auto mapped = df3migrate::MapEf1EntitiesToEf2(rawEnts, "borg1");
	ACCEPT_CHECK(mapped.mappedEntities.find("\"scale\" \"0.68\"") == std::string::npos,
				 "no legacy 0.68 scale hack emitted");
	ACCEPT_CHECK(mapped.mappedEntities.find("models/char/borg-sphere-drone-m1.tik") != std::string::npos,
				 "EF2 humanoid mapped cleanly");
	ACCEPT_CHECK(mapped.mappedEntities.find("models/ef1_char/species8472.tik") != std::string::npos,
				 "native EF1 NPC mapped cleanly");
	ACCEPT_CHECK(mapped.mappedEntities.find("\"scale\" \"1.45\"") != std::string::npos,
				 "native EF1 NPC/prop receives 1.45 scale");

	df3convert::LevelSource src;
	src.info.boundsMin[0] = -100.0f; src.info.boundsMin[1] = -100.0f; src.info.boundsMin[2] = 0.0f;
	src.info.boundsMax[0] = 100.0f;  src.info.boundsMax[1] = 100.0f;  src.info.boundsMax[2] = 120.0f;
	df3convert::ModelBrushRange doorBr;
	doorBr.mins[0] = -32.0f; doorBr.mins[1] = -8.0f; doorBr.mins[2] = 0.0f;
	doorBr.maxs[0] = 32.0f;  doorBr.maxs[1] = 8.0f;  doorBr.maxs[2] = 96.0f;
	src.models.push_back(doorBr);
	dfw::Light pt;
	pt.type = dfw::LightType::Point;
	pt.position[0] = 100.0f; pt.position[1] = 0.0f; pt.position[2] = 80.0f;
	pt.range = 200.0f;
	pt.intensity = 10.0f;
	src.lights.push_back(pt);
	src.entities = mapped.mappedEntities;

	ACCEPT_CHECK(df3migrate::ScaleLevelSource(src, df3migrate::kEf1ToEf2Scale), "ScaleLevelSource succeeds");
	ACCEPT_CHECK(NearF(src.info.boundsMax[2], 120.0f * 1.45f), "world bounds scaled by 1.45");
	ACCEPT_CHECK(NearF(src.models[0].maxs[2], 96.0f * 1.45f), "door brush bounds scaled by 1.45");
	ACCEPT_CHECK(NearF(src.lights[0].range, 200.0f * 1.45f), "point light range scaled by 1.45");
	ACCEPT_CHECK(NearF(src.lights[0].intensity, 10.0f * 1.45f * 1.45f), "point light intensity scaled by 1.45^2");
	ACCEPT_CHECK(src.entities.find("\"lip\" \"12\"") != std::string::npos, "unkeyed door gets proportional lip 12");
	ACCEPT_CHECK(src.entities.find("\"lip\" \"14.5\"") != std::string::npos, "keyed door lip scaled by 1.45");
	ACCEPT_CHECK(src.entities.find("\"speed\" \"145\"") != std::string::npos, "door speed scaled by 1.45");
}

void VerifyStitch01Acceptance(const std::filesystem::path& repoRoot)
{
	// 1. Multi-section StitchLevelSources: origin-brush bmodel + world bmodel sharing a plane + scale=1.45.
	auto makePart = [](const std::string& name, float scale, const float off[3]) {
		df3migrate::StitchPart p;
		p.mapName = name;
		p.scale = scale;
		p.hasExplicitOffset = true;
		p.offset[0] = off[0]; p.offset[1] = off[1]; p.offset[2] = off[2];

		dfw::Material mat;
		mat.name = "texture/common/caulk";
		p.src.materials.push_back(mat);

		// Shared plane 0 used by BOTH worldspawn (*0) and origin-brush submodel (*1).
		dfw::ColPlane pl;
		pl.normal[0] = 0.0f; pl.normal[1] = 0.0f; pl.normal[2] = 1.0f;
		pl.dist = 64.0f;
		p.src.planes.push_back(pl);

		dfw::ColBrushSide bsWorld{ 0, 0 };
		dfw::ColBrushSide bsOrig{ 0, 0 };
		p.src.brushSides.push_back(bsWorld);
		p.src.brushSides.push_back(bsOrig);

		dfw::ColBrush bWorld;
		bWorld.firstSide = 0; bWorld.sideCount = 1;
		bWorld.mins[0] = -100; bWorld.mins[1] = -100; bWorld.mins[2] = 0;
		bWorld.maxs[0] = 100;  bWorld.maxs[1] = 100;  bWorld.maxs[2] = 64;

		dfw::ColBrush bOrig;
		bOrig.firstSide = 1; bOrig.sideCount = 1;
		bOrig.mins[0] = -16; bOrig.mins[1] = -16; bOrig.mins[2] = -20;
		bOrig.maxs[0] = 16;  bOrig.maxs[1] = 16;  bOrig.maxs[2] = 64;
		p.src.brushes.push_back(bWorld);
		p.src.brushes.push_back(bOrig);

		df3convert::ModelBrushRange mWorld;
		mWorld.mins[0] = -100; mWorld.mins[1] = -100; mWorld.mins[2] = 0;
		mWorld.maxs[0] = 100;  mWorld.maxs[1] = 100;  mWorld.maxs[2] = 64;
		mWorld.firstBrush = 0; mWorld.brushCount = 1;

		df3convert::ModelBrushRange mOrig;
		mOrig.mins[0] = -16; mOrig.mins[1] = -16; mOrig.mins[2] = -20;
		mOrig.maxs[0] = 16;  mOrig.maxs[1] = 16;  mOrig.maxs[2] = 64;
		mOrig.firstBrush = 1; mOrig.brushCount = 1;

		df3convert::ModelBrushRange mNoOrig;
		mNoOrig.mins[0] = 10; mNoOrig.mins[1] = 20; mNoOrig.mins[2] = 0;
		mNoOrig.maxs[0] = 30; mNoOrig.maxs[1] = 40; mNoOrig.maxs[2] = 80;
		mNoOrig.firstBrush = 0; mNoOrig.brushCount = 0;

		p.src.models.push_back(mWorld);
		p.src.models.push_back(mOrig);
		p.src.models.push_back(mNoOrig);

		df3convert::SceneMesh meshOrig;
		meshOrig.name = "origin_bmodel";
		meshOrig.material = "texture/common/caulk";
		meshOrig.modelIdx = 1;
		meshOrig.positions = { -16, -16, -20, 16, -16, -20, 16, 16, 64 };
		meshOrig.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
		meshOrig.uv0 = { 0, 0, 1, 0, 1, 1 };
		meshOrig.indices = { 0, 1, 2 };
		p.src.meshes.push_back(meshOrig);

		df3convert::SceneMesh meshWorldBmodel;
		meshWorldBmodel.name = "world_bmodel";
		meshWorldBmodel.material = "texture/common/caulk";
		meshWorldBmodel.modelIdx = 2;
		meshWorldBmodel.positions = { 10, 20, 0, 30, 20, 0, 30, 40, 80 };
		meshWorldBmodel.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
		meshWorldBmodel.uv0 = { 0, 0, 1, 0, 1, 1 };
		meshWorldBmodel.indices = { 0, 1, 2 };
		p.src.meshes.push_back(meshWorldBmodel);

		p.src.entities =
			"{\n\"classname\" \"worldspawn\"\n}\n"
			"{\n\"classname\" \"info_player_start\"\n\"origin\" \"0 0 32\"\n}\n"
			"{\n\"classname\" \"func_door\"\n\"model\" \"*1\"\n\"origin\" \"100 200 300\"\n"
			"\"targetname\" \"sec_door\"\n\"thread\" \"open_lift\"\n\"usethread\" \"globalCommon_Autosave\"\n}\n"
			"{\n\"classname\" \"func_wall\"\n\"model\" \"*2\"\n\"targetname\" \"sec_wall\"\n}\n";
		return p;
	};

	const float off0[3] = { 0.0f, 0.0f, 0.0f };
	const float off1[3] = { 4000.0f, -2000.0f, 1000.0f };
	df3convert::LevelSource merged;
	df3migrate::StitchStats stats;
	std::string err;
	ACCEPT_CHECK(df3migrate::StitchLevelSources(
		{ makePart("sec_a", 1.0f, off0), makePart("sec_b", 1.45f, off1) }, merged, &stats, err),
		"StitchLevelSources succeeds with origin and world bmodels");
	ACCEPT_CHECK(stats.partsMerged == 2 && merged.models.size() == 5, "merged 2 parts and 5 models");

	// Runtime computes ent.origin + local. For Part 1 origin-brush (*3):
	// ent.origin = (100, 200, 300) * 1.45 + (4000, -2000, 1000) = (4145, -1710, 1435)
	// local vertex 0 = (-16, -16, -20) * 1.45 = (-23.2, -23.2, -29) -> world = (4121.8, -1733.2, 1406).
	ACCEPT_CHECK(merged.entities.find("\"origin\" \"4145 -1710 1435\"") != std::string::npos,
				 "origin-brush entity origin transformed once (1.45 * origin + off)");
	ACCEPT_CHECK(NearF(merged.models[3].mins[0], -16.0f * 1.45f, 0.05f) &&
				 NearF(merged.models[3].maxs[2], 64.0f * 1.45f, 0.05f),
				 "origin-brush model bounds stay unshifted in scaled local space");
	// meshes[2] is Part 1's origin-brush mesh, meshes[3] is Part 1's world-space bmodel mesh.
	ACCEPT_CHECK(NearF(4145.0f + merged.meshes[2].positions[0], 4121.8f, 0.1f) &&
				 NearF(-1710.0f + merged.meshes[2].positions[1], -1733.2f, 0.1f) &&
				 NearF(1435.0f + merged.meshes[2].positions[2], 1406.0f, 0.1f),
				 "runtime ent.origin + local equals exact single-shifted world coordinate");

	// World-space bmodel (*4, no origin key) MUST shift by scale + off.
	ACCEPT_CHECK(NearF(merged.meshes[3].positions[0], 10.0f * 1.45f + 4000.0f, 0.1f) &&
				 NearF(merged.meshes[3].positions[1], 20.0f * 1.45f - 2000.0f, 0.1f) &&
				 NearF(merged.meshes[3].positions[2], 0.0f * 1.45f + 1000.0f, 0.1f),
				 "world-space bmodel without origin shifts by scale + off");

	// Shared plane split: world brush shifts plane dist, origin-brush keeps unshifted scaled plane dist.
	// merged.brushes order: [0]=Part0 world, [1]=Part1 world, [2]=Part0 origin-brush, [3]=Part1 origin-brush.
	const uint32_t worldPlaneIdx = merged.brushSides[merged.brushes[1].firstSide].planeNum;
	const uint32_t origPlaneIdx = merged.brushSides[merged.brushes[3].firstSide].planeNum;
	ACCEPT_CHECK(worldPlaneIdx != origPlaneIdx, "shared plane split between world and origin-brush");
	ACCEPT_CHECK(NearF(merged.planes[worldPlaneIdx].dist, 64.0f * 1.45f + 1000.0f, 0.1f),
				 "world brush plane dist shifted by scale + off");
	ACCEPT_CHECK(NearF(merged.planes[origPlaneIdx].dist, 64.0f * 1.45f, 0.1f),
				 "origin-brush plane dist stays scaled local");

	ACCEPT_CHECK(merged.entities.find("\"thread\" \"s1_open_lift\"") != std::string::npos,
				 "section 1 thread key prefixed with s1_");
	ACCEPT_CHECK(merged.entities.find("\"usethread\" \"globalCommon_Autosave\"") != std::string::npos,
				 "global allowlist usethread preserved");

#ifndef _WIN32
	// 2. Black-box ef_stitch_scripts.py subprocess check on isolated fixture.
	namespace fs = std::filesystem;
	const fs::path scriptPy = repoRoot / "tools/migrate/ef_stitch_scripts.py";
	ACCEPT_CHECK(fs::is_regular_file(scriptPy), "ef_stitch_scripts.py exists");

	const fs::path tmpRoot = fs::temp_directory_path() / "wave1_accept_stitch_tmp";
	std::error_code ec;
	fs::remove_all(tmpRoot, ec);

	const fs::path ef1Dir = tmpRoot / "ef1";
	WriteText(ef1Dir / "maps/global_scripts/global_common.dfscript",
			  "@version 1\n@kind script\n\nvoid globalCommon_Autosave()\n{\n    print(\"save\");\n}\n");
	WriteText(ef1Dir / "music/ef1_sec_a.dfscript", "@version 1\n@kind data\nmusic { path: music }\n");
	WriteText(ef1Dir / "music/ef1_sec_b.dfscript", "@version 1\n@kind data\nmusic { path: music }\n");
	WriteText(ef1Dir / "cams/sec_cam.dfscript",
			  "@version 1\n@kind data\n\ncamera_path {\n\tn0 {\n\t\ttargetname: sec_cam\n"
			  "\t\torigin: (100.0, 200.0, 300.0)\n\t\twatch: player\n\t}\n}\n");
	WriteText(ef1Dir / "cams/shared_kfc.dfscript",
			  "@version 1\n@kind data\n\nkeyframe_camera {\n\tpath_0 {\n\t\tframecount: 1\n"
			  "\t\tf0 {\n\t\t\tposition: (10.0, 20.0, 30.0)\n\t\t}\n\t}\n}\n");
	WriteText(ef1Dir / "cins/sec_cin.dfscript",
			  "@version 1\n@kind script\n\nOrigins\n{\n    Origin\n    {\n"
			  "        name \"sec_cin\"\n        origin 100.0 200.0 300.0\n    }\n}\n"
			  "Cameras\n{\n    Camera\n    {\n        name \"c0\"\n        camfile \"shared_kfc\"\n    }\n}\n");
	WriteText(ef1Dir / "maps/sec_a.dfscript",
			  "@version 1\n@kind script\n\n@include \"maps/global_scripts/global_common.dfscript\"\n"
			  "void main()\n{\n    $gate.origin( '10 20 30' );\n}\n");
	WriteText(ef1Dir / "maps/sec_b.dfscript",
			  "@version 1\n@kind script\n\n@include \"maps/global_scripts/global_common.dfscript\"\n"
			  "void helper()\n{\n"
			  "    $gate.origin( '100 200 300' );\n"
			  "    $cam1.load( \"sec_cam\" );\n"
			  "    $cam2.loadKFC( \"shared_kfc\" );\n"
			  "    entity c = createCinematic( \"sec_cin\" );\n"
			  "    c.startAtOrigin( '100 200 300' );\n"
			  "    globalCommon_Autosave();\n"
			  "}\n"
			  "void main()\n{\n    $btn.onuse( \"helper\" );\n    thread helper();\n}\n");

	const fs::path manPath = tmpRoot / "manifest.json";
	WriteText(manPath,
			  "{\n"
			  "  \"world\": \"s01e01_accept\",\n"
			  "  \"game\": \"ef1\",\n"
			  "  \"scale\": 1.45,\n"
			  "  \"parts\": [\n"
			  "    {\"index\": 0, \"map\": \"sec_a\", \"id\": \"sec_a\", \"prefix\": \"\", \"scale\": 1.45, \"offset\": [0, 0, 0], \"entryOrigin\": [0, 0, 32], \"entryAngle\": 0},\n"
			  "    {\"index\": 1, \"map\": \"sec_b\", \"id\": \"sec_b\", \"prefix\": \"s1_\", \"scale\": 1.45, \"offset\": [4000, -2000, 1000], \"entryOrigin\": [4000, -2000, 1032], \"entryAngle\": 90}\n"
			  "  ]\n"
			  "}\n");

	const std::string cmd = "python3 \"" + scriptPy.string() + "\" --data-root \"" + tmpRoot.string() +
		"\" --game ef1 --src-game ef1 --world s01e01_accept --manifest \"" + manPath.string() + "\"";
	ACCEPT_CHECK(std::system(cmd.c_str()) == 0, "ef_stitch_scripts.py subprocess exits 0");

	const std::string mergedScr = ReadText(ef1Dir / "maps/s01e01_accept.dfscript");
	const size_t firstInc = mergedScr.find("@include \"maps/global_scripts/global_common.dfscript\"");
	ACCEPT_CHECK(firstInc != std::string::npos &&
				 mergedScr.find("@include \"maps/global_scripts/global_common.dfscript\"", firstInc + 1) == std::string::npos,
				 "shared include hoisted once");
	ACCEPT_CHECK(mergedScr.find("void s1_main()") != std::string::npos &&
				 mergedScr.find("void s1_helper()") != std::string::npos &&
				 mergedScr.find("$s1_btn.onuse( \"s1_helper\" );") != std::string::npos,
				 "section 1 functions and $entity callbacks rewritten with s1_");
	ACCEPT_CHECK(mergedScr.find("globalCommon_Autosave();") != std::string::npos,
				 "global allowlist function preserved");
	ACCEPT_CHECK(mergedScr.find("$s1_gate.origin( '4145.00 -1710.00 1435.00' );") != std::string::npos,
				 "section 1 inline coords scaled by 1.45 + offset");
	ACCEPT_CHECK(mergedScr.find("soundtrack( \"music/ef1_sec_b.mus\" );") != std::string::npos &&
				 mergedScr.find("thread s1_main();") != std::string::npos &&
				 mergedScr.find("setactivesection 1") != std::string::npos,
				 "section 1 transition switches section, soundtrack, and starts s1_main");

	const std::string kfcStandalone = ReadText(ef1Dir / "cams/s1_shared_kfc.dfscript");
	const std::string cinMoved = ReadText(ef1Dir / "cins/s1_sec_cin.dfscript");
	const std::string kfcCinOwned = ReadText(ef1Dir / "cams/s1_cin_shared_kfc.dfscript");
	ACCEPT_CHECK(kfcStandalone.find("position: (4014.5000, -1971.0000, 1043.5000)") != std::string::npos,
				 "standalone .kfc shifted by 1.45 * pos + offset");
	ACCEPT_CHECK(cinMoved.find("origin 4145.000000 -1710.000000 1435.000000") != std::string::npos,
				 ".cin Origin shifted by 1.45 * pos + offset");
	ACCEPT_CHECK(kfcCinOwned.find("position: (14.5000, 29.0000, 43.5000)") != std::string::npos,
				 ".cin-owned .kfc scaled by 1.45 only (zero double-shift)");

	fs::remove_all(tmpRoot, ec);
#else
	(void)repoRoot;
#endif
}

void VerifyHub02Acceptance()
{
	// 1. .dfmap v1/v2 round-trip & 3D projection sanity.
	dfmap::Floorplan plan;
	plan.boundsMin[0] = -500.0f; plan.boundsMin[1] = -300.0f; plan.boundsMin[2] = -216.0f;
	plan.boundsMax[0] = 500.0f;  plan.boundsMax[1] = 300.0f;  plan.boundsMax[2] = 216.0f;
	plan.floors.push_back({ -230.0f, -180.0f, -216.0f });
	plan.floors.push_back({ -16.0f, 32.0f, 0.0f });
	plan.verts.push_back({ -200.0f, -100.0f, -216.0f });
	plan.verts.push_back({ 200.0f, 100.0f, 0.0f });
	plan.tris.push_back({ 0, 1, 1, 0, 0 });
	dfmap::Edge hullEdge;
	hullEdge.v0 = 0; hullEdge.v1 = 1; hullEdge.floorIdx = -1;
	hullEdge.flags = dfmap::kEdgeFlagExteriorSilhouette;
	plan.edges.push_back(hullEdge);
	dfmap::Marker m;
	m.x = 10.0f; m.y = 20.0f; m.z = 0.0f;
	m.kind = dfmap::MarkerKind::Start;
	m.floorIdx = 1;
	std::snprintf(m.label, sizeof(m.label), "bridge");
	plan.markers.push_back(m);

	std::vector<uint8_t> v1Bytes, v2Bytes;
	std::string err;
	ACCEPT_CHECK(dfmap::Write(plan, v1Bytes, err, dfmap::kVersionV1), "dfmap v1 write succeeds");
	ACCEPT_CHECK(dfmap::Write(plan, v2Bytes, err, dfmap::kVersion), "dfmap v2 write succeeds");

	dfmap::Floorplan dec1, dec2;
	ACCEPT_CHECK(dfmap::Read(v1Bytes.data(), v1Bytes.size(), dec1, err), "dfmap v1 read succeeds");
	ACCEPT_CHECK(dfmap::Read(v2Bytes.data(), v2Bytes.size(), dec2, err), "dfmap v2 read succeeds");
	ACCEPT_CHECK(NearF(dec2.verts[0].z, -216.0f) &&
				 (dec2.edges[0].flags & dfmap::kEdgeFlagExteriorSilhouette) != 0,
				 "dfmap v2 preserves 3D Z and exterior silhouette edge flag");
	ACCEPT_CHECK(dfmap::FloorForZ(dec2, -210.0f) == 0 && dfmap::FloorForZ(dec2, 4.0f) == 1,
				 "dfmap FloorForZ selects matching deck");

	df3MapView_t mv;
	mv.mode3D = true;
	mv.centerX = 0.0f; mv.centerY = 0.0f; mv.centerZ = 0.0f;
	mv.zoom = 0.5f;
	mv.yawDeg = 0.0f; mv.pitchDeg = 90.0f;
	float sx2 = 0.0f, sy2 = 0.0f, sx3 = 0.0f, sy3 = 0.0f;
	DF3_MapWorldToScreen(mv, 0.0f, 0.0f, 800.0f, 600.0f, 120.0f, -80.0f, sx2, sy2);
	DF3_MapWorld3DToScreen(mv, 0.0f, 0.0f, 800.0f, 600.0f, 120.0f, -80.0f, 50.0f, sx3, sy3);
	ACCEPT_CHECK(NearF(sx2, sx3) && NearF(sy2, sy3), "3D projection at yaw=0 pitch=90 matches 2D");

	mv.yawDeg = 35.0f; mv.pitchDeg = 32.0f;
	float topX = 0.0f, topY = 0.0f, botX = 0.0f, botY = 0.0f;
	DF3_MapWorld3DToScreen(mv, 0.0f, 0.0f, 800.0f, 600.0f, 0.0f, 0.0f, 216.0f, topX, topY);
	DF3_MapWorld3DToScreen(mv, 0.0f, 0.0f, 800.0f, 600.0f, 0.0f, 0.0f, -216.0f, botX, botY);
	ACCEPT_CHECK(topY < botY, "isometric projection places dorsal deck above ventral deck");

	// 2. nav_build 48u Jefferies crawl clearance + bidirectional ladder reachability.
	dfw::World w;
	AddSolidBoxBrush(w, -256.0f, -128.0f, -16.0f, 0.0f, 128.0f, 0.0f);
	AddSolidBoxBrush(w, -256.0f, -128.0f, 160.0f, 0.0f, 128.0f, 176.0f);
	AddSolidBoxBrush(w, 0.0f, -64.0f, -16.0f, 384.0f, 64.0f, 0.0f);
	AddSolidBoxBrush(w, 0.0f, -64.0f, 48.0f, 384.0f, 64.0f, 64.0f);
	AddSolidBoxBrush(w, 0.0f, -80.0f, 0.0f, 384.0f, -64.0f, 64.0f);
	AddSolidBoxBrush(w, 0.0f, 64.0f, 0.0f, 384.0f, 80.0f, 64.0f);
	AddSolidBoxBrush(w, 256.0f, -128.0f, 176.0f, 512.0f, 128.0f, 192.0f);
	AddSolidBoxBrush(w, 256.0f, -128.0f, 320.0f, 512.0f, 128.0f, 336.0f);

	dfw::Model m0;
	m0.firstBrush = 0;
	m0.brushCount = static_cast<uint32_t>(w.collision.brushes.size());
	m0.contents = CONTENTS_SOLID;
	w.models.push_back(m0);

	dfw::Entity ladder;
	ladder.classname = "trigger_ladder";
	auto addStrProp = [&](const char* key, const char* val) {
		dfw::EntityProp p;
		p.key = key;
		p.type = dfw::EntityPropType::String;
		p.strVal = val;
		ladder.props.push_back(std::move(p));
	};
	addStrProp("targetname", "accept_ladder");
	addStrProp("ladder_bottom", "320 0 4");
	addStrProp("ladder_top", "320 0 196");
	w.entityList.push_back(ladder);

	dtNavMesh navMesh;
	df3convert::NavBuildOptions opt;
	df3convert::NavBuildStats navStats;
	ACCEPT_CHECK(df3convert::BuildNavMeshFromWorld(w, opt, navMesh, &navStats, err),
				 "BuildNavMeshFromWorld succeeds for 48u crawl + ladder");
	ACCEPT_CHECK(navStats.crawlPolys > 0 && navStats.ladderLinks == 1,
				 "48u crawl tube and ladder link generated");

	const float lowPt[3] = { -128.0f, 0.0f, 4.0f };
	const float highPt[3] = { 448.0f, 0.0f, 196.0f };
	ACCEPT_CHECK(!HasNavPath(navMesh, lowPt, highPt, df3convert::kNavPolyFlagWalk | df3convert::kNavPolyFlagLadder),
				 "walk-only agent blocked by 48u crawl tube");
	const unsigned short fullFlags =
		df3convert::kNavPolyFlagWalk | df3convert::kNavPolyFlagCrawl | df3convert::kNavPolyFlagLadder;
	ACCEPT_CHECK(HasNavPath(navMesh, lowPt, highPt, fullFlags) &&
				 HasNavPath(navMesh, highPt, lowPt, fullFlags),
				 "bidirectional ladder + 48u crawl path reachable in both directions");
}

void VerifyFx02Acceptance()
{
	// 1. Multi-layer spark/beam/explosion conversion + dffx::ParseEffectDfscript + EffectLibrary.
	const char* sparkWeapon = R"(@version 1
@kind data
model {
	mesh: model/actorweapons/accept-phaser
	animations {
		a0 {
			alias: fire
			client {
				c0: entry, tagspawn, tag_barrel, %28, model, phaserspark.spr, count, 6, life, 0.4, scale, 0.2, velocity, 140, bouncefactor, 0.4, collision, color, 1.0, 0.7, 0.3, fade, %29
				c1: 0, tagbeamspawn, tag_barrel, %28, beamshader, phaserbeam01.spr, beamlength, 750, scale, 2.0, life, 0.2, fade, %29
			}
		}
	}
}
)";
	std::vector<df3migrate::TikiFxFileOutput> weaponOuts;
	std::string err;
	ACCEPT_CHECK(df3migrate::ConvertModelDfscriptToDffx(sparkWeapon, "model/actorweapons/accept-phaser.dfscript", weaponOuts, err),
				 "ConvertModelDfscriptToDffx succeeds");
	ACCEPT_CHECK(weaponOuts.size() == 1, "fire.dffx emitted");

	const char* boomDfm = R"(@version 2
@kind dfm
material {
	cull: none
	sort: additive
	stage0 {
		map: gfx/misc/fire.tga
		blend: one one
	}
}
)";
	std::string boomDffx;
	ACCEPT_CHECK(df3migrate::ConvertDfmFxToDffx(boomDfm, "photonexplosion.dfm", boomDffx, err),
				 "ConvertDfmFxToDffx succeeds for explosion");

	dffx::EffectLibrary lib;
	dffx::EffectDesc* sparkDesc = nullptr;
	const dffx::EffectId sparkId = lib.Allocate("accept/spark", &sparkDesc);
	ACCEPT_CHECK(sparkId > 0 && sparkDesc != nullptr, "EffectLibrary allocates spark effect");
	ACCEPT_CHECK(dffx::ParseEffectDfscript(weaponOuts[0].dffxText, weaponOuts[0].relPath, {}, *sparkDesc, err),
				 "ParseEffectDfscript loads weapon fire.dffx");

	dffx::EffectDesc* boomDesc = nullptr;
	const dffx::EffectId boomId = lib.Allocate("accept/boom", &boomDesc);
	ACCEPT_CHECK(boomId > 0 && boomDesc != nullptr, "EffectLibrary allocates explosion effect");
	ACCEPT_CHECK(dffx::ParseEffectDfscript(boomDffx, "photonexplosion.dffx", {}, *boomDesc, err),
				 "ParseEffectDfscript loads explosion .dffx");

	bool hasBlackbody = false;
	bool hasInnerGlow = false;
	bool hasTail = false;
	bool hasLight = false;
	for (const auto& pr : boomDesc->primitives)
	{
		if (pr.blackbody > 0.5f) hasBlackbody = true;
		if (pr.innerGlowStart > 0.5f) hasInnerGlow = true;
		if (pr.type == dffx::PrimType::Tail) hasTail = true;
		if (pr.type == dffx::PrimType::Light) hasLight = true;
	}
	ACCEPT_CHECK(hasBlackbody && hasInnerGlow && hasTail && hasLight,
				 "explosion effect contains blackbody, inner_glow, tail sparks, and dynamic light");

	// 2. Step ParticlePool + verify cg_fx_policy shader mode packing for spark, blackbody, innerGlow, and beam.
	dffx::ParticlePool pool(64, 128);
	dffx::BoltCache boltCache;
	dffx::Rng rng(42);
	AcceptanceFxHost host;

	for (const auto& pr : sparkDesc->primitives)
	{
		if (pr.type != dffx::PrimType::Tail && pr.type != dffx::PrimType::Line)
			continue;
		dffx::ParticleSpawn sp{};
		sp.type = pr.type;
		sp.flags = pr.flags;
		sp.fxId = sparkId;
		sp.material = 1;
		sp.startTimeUs = 1000000;
		sp.lifeUs = pr.lifeUs.minVal;
		sp.velocity = { 120.0f, 0.0f, 30.0f };
		sp.endOrNormal = { 750.0f, 0.0f, 0.0f };
		sp.sizeStart = 2.0f;
		sp.sizeEnd = 2.0f;
		sp.lengthStart = 4.0f;
		sp.lengthEnd = 1.0f;
		pool.Spawn(sp);
	}
	for (const auto& pr : boomDesc->primitives)
	{
		if (pr.type != dffx::PrimType::Particle || (pr.blackbody <= 0.0f && pr.innerGlowStart <= 0.0f))
			continue;
		dffx::ParticleSpawn sp{};
		sp.type = pr.type;
		sp.flags = pr.flags;
		sp.fxId = boomId;
		sp.material = 1;
		sp.startTimeUs = 1000000;
		sp.lifeUs = 1000000;
		sp.blackbody = pr.blackbody;
		sp.innerGlowStart = pr.innerGlowStart;
		sp.innerGlowEnd = pr.innerGlowEnd;
		pool.Spawn(sp);
	}

	boltCache.BeginFrame(1);
	const uint32_t emitted = pool.StepAndEmit(1100000, 16000, false, host, boltCache, rng);
	ACCEPT_CHECK(emitted >= 4, "ParticlePool emitted multi-layer primitives");

	bool sawStreakMode = false;
	bool sawBeamMode = false;
	for (const auto& ld : host.lines)
	{
		const auto lm = df3::cgame::BuildLineShaderMode(ld.velocityStreak, ld.widthStart, ld.widthEnd, 0, false);
		df3::fx::FxMode mode = df3::fx::FxMode::Billboard;
		uint32_t flags = 0;
		df3::fx::UnpackFxModeAndFlags(static_cast<float>(lm.modeAndFlags), mode, flags);
		if (ld.velocityStreak && mode == df3::fx::FxMode::VelocityStreak)
			sawStreakMode = true;
		if (!ld.velocityStreak && mode == df3::fx::FxMode::EnergyBeam)
			sawBeamMode = true;
	}
	ACCEPT_CHECK(sawStreakMode, "spark tail maps to RFX_MODE_VELOCITY_STREAK");
	ACCEPT_CHECK(sawBeamMode, "beam line maps to RFX_MODE_ENERGY_BEAM");

	bool sawBlackbodyFlag = false;
	bool sawInnerGlowFlag = false;
	for (const auto& bd : host.billboards)
	{
		const auto bm = df3::cgame::BuildBillboardShaderMode(bd.blackbody, bd.innerGlow, bd.erosion, 0, false);
		df3::fx::FxMode mode = df3::fx::FxMode::OrientedQuad;
		uint32_t flags = 0;
		df3::fx::UnpackFxModeAndFlags(static_cast<float>(bm.modeAndFlags), mode, flags);
		if ((flags & df3::fx::kFxFlagBlackbody) != 0)
			sawBlackbodyFlag = true;
		if ((flags & df3::fx::kFxFlagInnerGlow) != 0)
			sawInnerGlowFlag = true;
	}
	ACCEPT_CHECK(sawBlackbodyFlag, "blackbody billboard sets kFxFlagBlackbody");
	ACCEPT_CHECK(sawInnerGlowFlag, "inner_glow billboard sets kFxFlagInnerGlow");

	boltCache.BeginFrame(2);
	ACCEPT_CHECK(pool.StepAndEmit(5000000, 16000, false, host, boltCache, rng) == 0 && pool.Count() == 0,
				 "all particles expire cleanly after lifetime");
}

} // namespace

int main(int argc, char** argv)
{
	const std::filesystem::path repoRoot = (argc > 1 && argv[1] && argv[1][0])
		? std::filesystem::path(argv[1])
		: std::filesystem::path(".");

	VerifyScale01Acceptance(repoRoot);
	VerifyStitch01Acceptance(repoRoot);
	VerifyHub02Acceptance();
	VerifyFx02Acceptance();

	if (gFailures > 0)
	{
		std::fprintf(stderr, "wave1_acceptance_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("wave1_acceptance_test: %d checks passed\n", gChecks);
	return 0;
}
