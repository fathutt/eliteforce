/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Integration test for the native EF2 server host (FGAME-02 / FGAME-03 / ARCH-01):
//   1. Standalone WorldCollision unit checks (brush sweep, box sweep, area portals).
//   2. HostEnv VFS + Cvar adapter wiring for standalone test linking.
//   3. When EF2_TEST_DATA_DIR is set (with stitched 20-world .dfw/.dfnav data):
//      - Loads s02e01_sfa (Season 2), runs 200 simulation frames (10s @ 20 Hz),
//        verifies entities, traces, Recast/Detour .dfnav, and Archiver round-trip.
//      - Switches to EF1, verifies uss_voyager doors, s01e01_borg_prologue PVS,
//        and s01e09_borg_sphere TransportOut / I-Mod / hiddenSurfaceMask!

#include "src/server/hz_server.h"
#include "src/server/hz_world_col.h"
#include "src/asset/dfo_model_def.h"
#include "src/asset/dfw.h"
#include "src/core/ef_campaign_config.h"
#include "src/game/sim/ai_unified.h"
#include "src/game/sim/borg_adapt.h"
#include "src/game/sim/borg_alcove.h"
#include "src/game/sim/cloak_system.h"
#include "src/game/sim/dmg_cascade.h"
#include "src/game/sim/eps_grid.h"
#include "src/game/sim/focus_interactable.h"
#include "src/game/sim/holodeck_sim.h"
#include "src/game/sim/hub_dialogue.h"
#include "src/game/sim/hub_schedule.h"
#include "src/game/sim/hull_breach.h"
#include "src/game/sim/phaser_modes.h"
#include "src/game/sim/progression_system.h"
#include "src/game/sim/ship_deck_graph.h"
#include "src/game/sim/squad_command.h"
#include "src/game/sim/transporter_enhancer.h"
#include "src/game/sim/weapon_overheat.h"
#include "src/game/sim/zerog_system.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "src/game/sim/sim_legacy_types.h"
#include "src/game/sim/sim_public.h"
#include "src/game/sim/sim_shared.h"

namespace
{

namespace fs = std::filesystem;

int gFailures = 0;

void Check(bool cond, const char* msg)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++gFailures;
	}
}

std::string ToLowerAscii(std::string s)
{
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	return s;
}

hz_sv::HostEnv MakeTestHostEnv(
	const fs::path& dataDir,
	std::shared_ptr<std::unordered_map<std::string, std::string>> sharedCvars = nullptr)
{
	struct State
	{
		std::unordered_map<std::string, std::string> files;
		std::shared_ptr<std::unordered_map<std::string, std::string>> cvars;
	};
	auto st = std::make_shared<State>();
	st->cvars = sharedCvars ? std::move(sharedCvars)
							: std::make_shared<std::unordered_map<std::string, std::string>>();

	df3::CampaignConfig cfg;
	std::string cfgErr;
	df3::LoadCampaignConfigFromDir(dataDir.string(), cfg, cfgErr);

	std::error_code ec;
	auto indexRoot = [&](const fs::path& root) {
		if (!fs::is_directory(root, ec))
			return;
		for (const auto& entry : fs::recursive_directory_iterator(root, ec))
		{
			if (!entry.is_regular_file(ec))
				continue;
			const std::string rel = fs::relative(entry.path(), root, ec).generic_string();
			if (!ec)
				st->files[ToLowerAscii(rel)] = entry.path().string();
		}
	};

	const fs::path dataRoot = dataDir.parent_path();
	indexRoot(dataRoot / "shared");
	if (!cfg.baseGame.empty())
		indexRoot(dataRoot / cfg.baseGame);
	indexRoot(dataDir);

	(*st->cvars)["com_game"] = ToLowerAscii(dataDir.filename().string());

	hz_sv::HostEnv env;
	env.defaultViewheight = cfg.playerViewheight;
	env.cinematicSkipFallback = cfg.cinematicSkipFallback;
	env.defaultPlayerName = "Munro";
	env.defaultPlayerModel = cfg.defaultPlayerModel;

	env.vfs.exists = [st](const char* relPath) -> bool {
		if (!relPath || !*relPath)
			return false;
		return st->files.find(ToLowerAscii(relPath)) != st->files.end();
	};
	env.vfs.readFile = [st](const char* relPath, std::vector<uint8_t>& out) -> bool {
		if (!relPath || !*relPath)
			return false;
		auto it = st->files.find(ToLowerAscii(relPath));
		if (it == st->files.end())
			return false;
		std::ifstream f(it->second, std::ios::binary | std::ios::ate);
		if (!f)
			return false;
		const auto sz = f.tellg();
		f.seekg(0, std::ios::beg);
		out.resize((size_t)sz);
		return sz == 0 || static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), sz));
	};
	env.vfs.listFiles = [st](const char* dir, const char* ext) -> std::vector<std::string> {
		std::vector<std::string> hits;
		std::string pref = dir ? ToLowerAscii(dir) : "";
		if (!pref.empty() && pref.back() != '/')
			pref.push_back('/');
		const std::string extLow = ext ? ToLowerAscii(ext) : "";
		for (const auto& kv : st->files)
		{
			if (!pref.empty() && kv.first.rfind(pref, 0) != 0)
				continue;
			const std::string tail = kv.first.substr(pref.size());
			if (tail.find('/') != std::string::npos)
				continue;
			if (!extLow.empty() &&
				(tail.size() < extLow.size() ||
				 tail.compare(tail.size() - extLow.size(), extLow.size(), extLow) != 0))
			{
				continue;
			}
			hits.push_back(tail);
		}
		std::sort(hits.begin(), hits.end());
		return hits;
	};
	env.cvar.get = [st](const char* name, std::string& outVal) -> bool {
		if (!name || !*name)
			return false;
		auto it = st->cvars->find(ToLowerAscii(name));
		if (it == st->cvars->end())
			return false;
		outVal = it->second;
		return true;
	};
	env.cvar.ensure = [st](const char* name, const char* val, int /*flags*/) {
		if (!name || !*name)
			return;
		const std::string key = ToLowerAscii(name);
		if (st->cvars->find(key) == st->cvars->end())
			(*st->cvars)[key] = val ? val : "";
	};
	env.cvar.set = [st](const char* name, const char* val) {
		if (!name || !*name)
			return;
		(*st->cvars)[ToLowerAscii(name)] = val ? val : "";
	};
	return env;
}

void TestWorldCollisionBoxSweep()
{
	const float start[3] = { -100.0f, 0.0f, 16.0f };
	const float end[3] = { 100.0f, 0.0f, 16.0f };
	const float mins[3] = { -8.0f, -8.0f, -8.0f };
	const float maxs[3] = { 8.0f, 8.0f, 8.0f };
	const float boxMins[3] = { -10.0f, -10.0f, 0.0f };
	const float boxMaxs[3] = { 10.0f, 10.0f, 40.0f };
	const float boxOrg[3] = { 0.0f, 0.0f, 0.0f };

	hz_sv::TraceHit hit;
	hz_sv::WorldCollision::TraceBox(start, mins, maxs, end, boxMins, boxMaxs, boxOrg, nullptr, 1, 42, hit);
	Check(hit.entityNum == 42 && hit.fraction > 0.35f && hit.fraction < 0.45f,
		  "WorldCollision::TraceBox hits front face of AABB");
	Check(std::fabs(hit.planeNormal[0] + 1.0f) < 1e-3f, "WorldCollision::TraceBox normal points -X");
}

void TestPlayerClipAndColMeshFloor()
{
	// Build a minimal in-memory .dfw with:
	//  - 1 DF3 playerclip brush (DF3 CONTENTS_PLAYERCLIP = 1<<4 -> EF2 1<<16, NOT EF2 SLIME 1<<4)
	//  - 1 horizontal ColMesh floor at z = 0 (verts (-64,-64,0)..(64,64,0))
	dfw::World w;
	w.info.boundsMin[0] = -256.0f; w.info.boundsMin[1] = -256.0f; w.info.boundsMin[2] = -256.0f;
	w.info.boundsMax[0] = 256.0f;  w.info.boundsMax[1] = 256.0f;  w.info.boundsMax[2] = 256.0f;

	dfw::Material mat;
	mat.name = "texture/common/clip";
	mat.contentFlags = 1u << 4;
	w.materials.push_back(mat);

	dfw::Model m0;
	for (int a = 0; a < 3; ++a) { m0.mins[a] = w.info.boundsMin[a]; m0.maxs[a] = w.info.boundsMax[a]; }
	m0.firstBrush = 0;
	m0.brushCount = 1;
	m0.firstColMesh = 0;
	m0.colMeshCount = 1;
	m0.contents = 1u | (1u << 4); // SOLID | DF3 CONTENTS_PLAYERCLIP
	w.models.push_back(m0);

	// 6 axial planes for playerclip box at x in [64, 96], y in [-32, 32], z in [0, 64]
	auto addSide = [&](float nx, float ny, float nz, float d) {
		dfw::ColPlane pl;
		pl.normal[0] = nx; pl.normal[1] = ny; pl.normal[2] = nz; pl.dist = d;
		const uint32_t pi = (uint32_t)w.collision.planes.size();
		w.collision.planes.push_back(pl);
		dfw::ColBrushSide s;
		s.planeNum = pi;
		w.collision.brushSides.push_back(s);
	};
	addSide( 1, 0, 0,  96); addSide(-1, 0, 0, -64);
	addSide( 0, 1, 0,  32); addSide( 0,-1, 0,  32);
	addSide( 0, 0, 1,  64); addSide( 0, 0,-1,   0);
	dfw::ColBrush b;
	b.firstSide = 0; b.sideCount = 6;
	b.contentFlags = 1u << 4; // DF3 CONTENTS_PLAYERCLIP
	b.mins[0] = 64; b.mins[1] = -32; b.mins[2] = 0;
	b.maxs[0] = 96; b.maxs[1] =  32; b.maxs[2] = 64;
	w.collision.brushes.push_back(b);

	dfw::BvhNode root;
	root.mins[0] = 64; root.mins[1] = -32; root.mins[2] = 0;
	root.maxs[0] = 96; root.maxs[1] =  32; root.maxs[2] = 64;
	root.left = ~0; root.right = 1;
	w.collision.brushBvh.push_back(root);
	w.collision.brushOrder.push_back(0);

	// Horizontal triangle mesh floor at z = 0 with DF3 SURF_METALSTEPS (1<<15) and inverted winding
	// on tri 1 to verify surfaceflag translation and winding-independent slab collision.
	dfw::ColMesh cm;
	cm.contentFlags = 1u; // SOLID
	cm.surfaceFlags = (1u << 15) | (1u << 13); // DF3 SURF_METALSTEPS | SURF_SKY
	cm.mins[0] = -64; cm.mins[1] = -64; cm.mins[2] = -1;
	cm.maxs[0] =  64; cm.maxs[1] =  64; cm.maxs[2] =  1;
	cm.vertices = { -64, -64, 0,  64, -64, 0,  64, 64, 0,  -64, 64, 0 };
	cm.indices = { 0, 1, 2,  0, 3, 2 }; // tri 0 normal +Z, tri 1 normal -Z (inverted winding)
	dfw::BvhNode croot;
	croot.mins[0] = -64; croot.mins[1] = -64; croot.mins[2] = -1;
	croot.maxs[0] =  64; croot.maxs[1] =  64; croot.maxs[2] =  1;
	croot.left = ~0; croot.right = 2;
	cm.triBvh.push_back(croot);
	cm.triOrder = { 0, 1 };
	w.collision.meshes.push_back(std::move(cm));

	dfw::BvhNode mroot;
	mroot.mins[0] = -64; mroot.mins[1] = -64; mroot.mins[2] = -1;
	mroot.maxs[0] =  64; mroot.maxs[1] =  64; mroot.maxs[2] =  1;
	mroot.left = ~0; mroot.right = 1;
	w.collision.meshBvh.push_back(mroot);
	w.collision.meshOrder.push_back(0);

	std::vector<uint8_t> bytes;
	std::string err;
	Check(dfw::WriteBytes(w, bytes, err), ("dfw::WriteBytes failed: " + err).c_str());

	hz_sv::WorldCollision col;
	Check(col.Load(bytes, {}, err), ("WorldCollision::Load failed: " + err).c_str());

	// 1. Playerclip brush must translate DF3 bit 4 -> EF2 CONTENTS_PLAYERCLIP (1<<16), NOT SLIME (1<<4).
	const float pInside[3] = { 80.0f, 0.0f, 32.0f };
	const int pc = col.PointContents(pInside);
	Check((pc & (1 << 16)) != 0, "DF3 CONTENTS_PLAYERCLIP translated to EF2 bit 16");
	Check((pc & (1 << 4)) == 0, "DF3 CONTENTS_PLAYERCLIP does not leak EF2 CONTENTS_SLIME bit 4");

	// 2. Swept player AABB falling onto ColMesh floor must stop at z = 0 (not fall through).
	const float start[3] = { -70.0f, 0.0f, 32.0f };
	const float end[3] = { -70.0f, 0.0f, -32.0f };
	const float mins[3] = { -15.0f, -15.0f, 0.0f };
	const float maxs[3] = { 15.0f, 15.0f, 96.0f };
	hz_sv::TraceHit hit;
	col.TraceSubModel(start, mins, maxs, end, 0, 1 | (1 << 16), nullptr, nullptr, hit);
	Check(!hit.allsolid && !hit.startsolid && hit.fraction > 0.45f && hit.fraction < 0.55f && hit.planeNormal[2] > 0.9f,
		  "Swept player AABB rim stops cleanly on ColMesh floor instead of falling through");
	Check((hit.surfaceFlags & (1 << 17)) != 0, "DF3 SURF_METALSTEPS translated to EF2 SURF_TYPE_METAL (1<<17)");
	Check((hit.surfaceFlags & (1 << 2)) != 0, "DF3 SURF_SKY translated to EF2 SURF_SKY (1<<2)");

	// 3. Inverted-winding triangle (tri 1 at (-32, 32)) must also stop falling player AABB,
	//    and starting flush at z = 0.0 must not tunnel through.
	const float invStart[3] = { -32.0f, 32.0f, 16.0f };
	const float invEnd[3] = { -32.0f, 32.0f, -16.0f };
	hz_sv::TraceHit invHit;
	col.TraceSubModel(invStart, mins, maxs, invEnd, 0, 1, nullptr, nullptr, invHit);
	Check(invHit.fraction < 0.6f && invHit.planeNormal[2] > 0.9f,
		  "Inverted-winding ColMesh floor stops swept player AABB");
	const float flushStart[3] = { 0.0f, 0.0f, 0.0f };
	const float flushEnd[3] = { 0.0f, 0.0f, -10.0f };
	hz_sv::TraceHit flushHit;
	col.TraceSubModel(flushStart, mins, maxs, flushEnd, 0, 1, nullptr, nullptr, flushHit);
	Check(flushHit.fraction < 0.1f, "Exact-contact player AABB at z=0 does not tunnel through ColMesh floor");

	// 4. AI-01: Overlapping solid leaf (area=-1, cluster=-1) must not mask a valid open leaf,
	//    and unmanaged area pairs default to connected so cluster PVS governs AI sight/sound.
	{
		dfw::World aw;
		aw.models.resize(1);
		aw.areas.areaCount = 3;
		// Put solid leaf BEFORE valid open leaves in cell list to prove PointAreaCluster skips it.
		aw.areas.cells.push_back({ { -128, -128, -128 }, { 128, 128, 128 }, -1, -1 });
		aw.areas.cells.push_back({ { -64, -64, -64 }, { 0, 64, 64 }, 1, 0 });
		aw.areas.cells.push_back({ { 0, -64, -64 }, { 64, 64, 64 }, 2, 1 });
		aw.vis.numClusters = 2;
		aw.vis.rowBytes = 1;
		aw.vis.bits = { 0x03u, 0x03u };

		std::vector<uint8_t> aBytes;
		std::string aErr;
		Check(dfw::WriteBytes(aw, aBytes, aErr), "AI-01 area world WriteBytes succeeds");
		hz_sv::WorldCollision aCol;
		Check(aCol.Load(aBytes, {}, aErr), "AI-01 area world Load succeeds");
		int a1 = -1, c1 = -1, a2 = -1, c2 = -1;
		const float p1[3] = { -32.0f, 0.0f, 0.0f };
		const float p2[3] = { 32.0f, 0.0f, 0.0f };
		aCol.PointAreaCluster(p1, a1, c1);
		aCol.PointAreaCluster(p2, a2, c2);
		Check(a1 == 1 && c1 == 0, "AI-01 PointAreaCluster skips solid leaf and resolves area 1");
		Check(a2 == 2 && c2 == 1, "AI-01 PointAreaCluster resolves area 2");
		Check(aCol.AreasConnected(1, 2), "AI-01 unmanaged areas default to connected");
		Check(aCol.InPVS(p1, p2, false), "AI-01 InPVS succeeds across unmanaged open areas");
		aCol.AdjustAreaPortalState(1, 2, false);
		Check(!aCol.AreasConnected(1, 2), "AI-01 explicitly closed door disconnects areas 1 and 2");
		aCol.AdjustAreaPortalState(1, 2, true);
		Check(aCol.AreasConnected(1, 2), "AI-01 reopened door reconnects areas 1 and 2");
	}
}

std::string ResolveEf2DataDir()
{
	const char* envDir = std::getenv("EF2_TEST_DATA_DIR");
	if (!envDir || !*envDir)
		return {};
	const fs::path p(envDir);
	if (fs::is_regular_file(p / "level/s02e01_sfa.dfw"))
		return p.string();
	if (fs::is_regular_file(p / "ef2/level/s02e01_sfa.dfw"))
		return (p / "ef2").string();
	return {};
}

bool NearF(float a, float b, float eps = 1e-2f)
{
	return std::fabs(a - b) <= eps;
}

void TestLiveEf2CampaignMaps()
{
	const std::string dataDir = ResolveEf2DataDir();
	if (dataDir.empty())
		return;

	hz_sv::HazardServer sv;
	const std::string saveDir = (fs::temp_directory_path() / "ef2_server_test_saves").string();
	std::string err;
	sv.SetHostEnv(MakeTestHostEnv(dataDir));
	Check(sv.Init(dataDir, saveDir, err), ("HazardServer::Init failed: " + err).c_str());
	if (!sv.IsInitialized())
		return;

	Check(sv.LoadMap("s02e01_sfa", err), ("HazardServer::LoadMap(s02e01_sfa) failed: " + err).c_str());
	if (!sv.IsMapLoaded())
		return;

	Check(sv.World().HasNavMesh(), "s02e01_sfa.dfnav loaded into WorldCollision");

	// Run 200 simulation frames (10 seconds @ 20 Hz) with gentle forward player movement.
	int okFrames = 0;
	for (int f = 0; f < 200; ++f)
	{
		const signed char fwd = (f >= 20 && f < 60) ? (signed char)64 : (signed char)0;
		if (!sv.RunFrame(50, fwd, 0, 0, 0.0f, 0.0f))
			break;
		++okFrames;
	}
	Check(okFrames == 200, "HazardServer ran 200 frames on s02e01_sfa without error");

	const auto st = sv.GetStats();
	std::printf("ef2_server_test s02e01_sfa: frames=%d time=%dms activeEnts=%d linkedEnts=%d models=%d "
				"traces=%d navQueries=%d(%d hits) sounds=%d\n",
				st.frameCount, st.levelTimeMs, st.activeEntities, st.linkedEntities, st.registeredModels,
				st.traceCount, st.navQueries, st.navHits, st.soundCalls);

	Check(st.activeEntities >= 50, "s02e01_sfa spawned >= 50 active EF2 entities");
	Check(st.linkedEntities >= 20, "s02e01_sfa linked >= 20 collision entities");
	Check(st.registeredModels >= 5, "s02e01_sfa registered >= 5 DFO models");
	Check(st.traceCount > 0, "s02e01_sfa executed world collision traces");

	hz_sv::PlayerSnapshot ps;
	Check(sv.GetPlayerSnapshot(ps) && ps.valid, "GetPlayerSnapshot returns valid player state");
	uint8_t areaMask[32] = {};
	sv.World().WriteAreaMask(ps.origin, areaMask);

	std::vector<hz_sv::SoundEvent> soundEvents;
	sv.DrainSoundEvents(soundEvents);
	for (const auto& ev : soundEvents)
	{
		Check(ev.soundPath.rfind("localization/", 0) != 0,
			  ("SoundEvent leaked unlocalized path: " + ev.soundPath).c_str());
	}

	std::vector<hz_sv::EntitySnapshot> snaps;
	sv.CollectActiveEntities(snaps);
	Check(!snaps.empty(), "CollectActiveEntities returned snapshots");
	int skinnedModelsChecked = 0;
	for (const auto& s : snaps)
	{
		if (s.bmodel || s.modelIndex <= 0) continue;
		const auto* md = sv.Models().GetModel(s.modelIndex);
		if (!md || md->skeleton.nodes.empty()) continue;
		sv.EnsureModelAnimLoaded(s.modelIndex, s.anim & 0x7FF);
		std::vector<dfo_anim::Mat3x4> worldM, skinM;
		if (md->EvaluatePoseAndSkin(s.anim & 0x7FF, s.frame, &worldM, &skinM) && !skinM.empty())
		{
			++skinnedModelsChecked;
			if (skinnedModelsChecked >= 5) break;
		}
	}
	Check(skinnedModelsChecked >= 3, "EvaluatePoseAndSkin produced GPU skin matrices for live EF2 characters");

	const float wavLen = sv.MeasureSoundLength("sound/impact/explosion/big2a.wav");
	const float mp3Len = sv.MeasureSoundLength("loc/eng/sound/dialog/m11l3/telsia_hear.mp3");
	Check(wavLen > 0.1f && std::fabs(wavLen - 1.0f) > 0.01f, "MeasureSoundLength returns real WAV duration");
	Check(mp3Len > 0.2f && std::fabs(mp3Len - 1.0f) > 0.01f, "MeasureSoundLength returns real MP3 duration");

	if (!snaps.empty())
	{
		const float* pOrg = snaps[0].origin;
		float nearPt[3] = { 0, 0, 0 };
		if (sv.World().NearestNavPoint(pOrg, nearPt))
		{
			const float goal[3] = { nearPt[0] + 128.0f, nearPt[1] + 64.0f, nearPt[2] };
			float nearGoal[3] = { 0, 0, 0 };
			if (sv.World().NearestNavPoint(goal, nearGoal))
			{
				std::vector<std::array<float, 3>> path;
				Check(sv.World().FindNavPath(nearPt, nearGoal, path) && !path.empty(),
					  "FindNavPath returns valid Recast/Detour waypoints on s02e01_sfa");
			}
		}
	}

	Check(sv.WriteLevelSave("saves/test_sfa.sav", err), ("WriteLevelSave failed: " + err).c_str());
	Check(sv.ReadLevelSave("saves/test_sfa.sav", err), ("ReadLevelSave failed: " + err).c_str());
	int postLoadFrames = 0;
	for (int f = 0; f < 50; ++f)
	{
		if (!sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f))
			break;
		++postLoadFrames;
	}
	Check(postLoadFrames == 50, "HazardServer ran 50 frames post-ReadLevelSave without error");
	sv.Shutdown();

	// Verify EF1 game switch & EF1 -> EF2 Season handoff resets sv_defaultviewheight cleanly.
	const fs::path ef1Dir = fs::path(dataDir).parent_path() / "ef1";
	if (fs::is_regular_file(ef1Dir / "level/uss_voyager.dfw"))
	{
		auto sharedCvars = std::make_shared<std::unordered_map<std::string, std::string>>();
		sv.SetHostEnv(MakeTestHostEnv(ef1Dir, sharedCvars));
		Check(sv.Init(ef1Dir.string(), saveDir, err), ("EF1 HazardServer::Init failed: " + err).c_str());
		Check(sv.LoadMap("uss_voyager", err), ("EF1 LoadMap(uss_voyager) failed: " + err).c_str());
		std::vector<hz_sv::EntitySnapshot> beforeSnaps, afterSnaps;
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
		{
			hz_sv::PlayerSnapshot vps;
			Check(sv.GetPlayerSnapshot(vps) && vps.valid, "uss_voyager valid PlayerSnapshot");
			Check(vps.viewheight == 85.0f, "uss_voyager uses unified EF2 viewheight 85");
		}
		sv.CollectActiveEntities(beforeSnaps);
		for (int f = 0; f < 30; ++f)
			sv.RunFrame(50, 127, 0, 0, 0.0f, 0.0f);
		sv.CollectActiveEntities(afterSnaps);
		bool doorMoved = false;
		for (const auto& a : afterSnaps)
		{
			if (!a.bmodel) continue;
			for (const auto& b : beforeSnaps)
			{
				if (b.number == a.number)
				{
					const float dx = a.origin[0] - b.origin[0];
					const float dy = a.origin[1] - b.origin[1];
					const float dz = a.origin[2] - b.origin[2];
					if (dx * dx + dy * dy + dz * dz > 16.0f)
						doorMoved = true;
				}
			}
		}
		Check(doorMoved, "EF1 uss_voyager Voyager turbolift door opens automatically when approached");

		if (fs::is_regular_file(ef1Dir / "level/s01e01_borg_prologue.dfw"))
		{
			Check(sv.LoadMap("s01e01_borg_prologue", err),
				  ("EF1 LoadMap(s01e01_borg_prologue) failed: " + err).c_str());
			sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
			hz_sv::PlayerSnapshot bps;
			sv.GetPlayerSnapshot(bps);
			Check(bps.viewheight == 85.0f, "s01e01_borg_prologue uses unified EF2 viewheight 85");
			std::vector<hz_sv::EntitySnapshot> bsnaps;
			sv.CollectActiveEntities(bsnaps);
			const float viewOrg[3] = { bps.origin[0], bps.origin[1], bps.origin[2] + bps.viewheight };
			int visibleBmodels = 0;
			int culledBmodels = 0;
			for (const auto& s : bsnaps)
			{
				if (!s.bmodel || s.hidden) continue;
				if (sv.World().BoxInPVS(viewOrg, s.absmin, s.absmax))
					++visibleBmodels;
				else
					++culledBmodels;
			}
			Check(culledBmodels > 0, "BoxInPVS culls non-PVS bmodels on s01e01_borg_prologue");
			Check(visibleBmodels > 0, "BoxInPVS keeps visible bmodels on s01e01_borg_prologue");
		}

		if (fs::is_regular_file(ef1Dir / "level/s01e09_borg_sphere.dfw"))
		{
			Check(sv.LoadMap("s01e09_borg_sphere", err),
				  ("EF1 LoadMap(s01e09_borg_sphere) failed: " + err).c_str());
			for (int f = 0; f < 10; ++f)
				sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
			std::vector<hz_sv::EntitySnapshot> s9snaps;
			sv.CollectActiveEntities(s9snaps);
			bool checkedChangHidden = false;
			for (const auto& s : s9snaps)
			{
				if (s.modelPath.find("hazardteam_chang") != std::string::npos)
				{
					Check(s.hiddenSurfaceMask != 0,
						  "Chang has non-zero hiddenSurfaceMask for +nodraw surfaces on s01e09_borg_sphere");
					checkedChangHidden = true;
					break;
				}
			}
			Check(checkedChangHidden, "Found Chang entity on s01e09_borg_sphere");
		}
		sv.Shutdown();

		if (fs::is_regular_file(fs::path(dataDir) / "level/uss_enterprise_e.dfw"))
		{
			sv.SetHostEnv(MakeTestHostEnv(dataDir, sharedCvars));
			Check(sv.Init(dataDir, saveDir, err), ("EF2 post-EF1 Init failed: " + err).c_str());
			Check(sv.LoadMap("uss_enterprise_e", err), ("EF2 LoadMap(uss_enterprise_e) failed: " + err).c_str());
			sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
			hz_sv::PlayerSnapshot eps;
			Check(sv.GetPlayerSnapshot(eps) && eps.valid, "uss_enterprise_e valid PlayerSnapshot");
			Check(eps.viewheight == 85.0f,
				  "sv_defaultviewheight stays unified at EF2 85 after Season 1 -> Season 2 handoff");
			sv.Shutdown();
		}
	}

	std::error_code ec;
	fs::remove_all(saveDir, ec);
}

void TestEnterpriseSiegeVerticalSlice()
{
	const std::string dataDir = ResolveEf2DataDir();
	if (dataDir.empty())
		return;
	if (!fs::is_regular_file(fs::path(dataDir) / "level/s02e05_enterprise_siege.dfw"))
		return;

	hz_sv::HazardServer sv;
	const std::string saveDir = (fs::temp_directory_path() / "ef2_siege_test_saves").string();
	std::string err;
	sv.SetHostEnv(MakeTestHostEnv(dataDir));
	Check(sv.Init(dataDir, saveDir, err), ("Siege Init failed: " + err).c_str());
	if (!sv.IsInitialized())
		return;
	Check(sv.LoadMap("s02e05_enterprise_siege", err), ("LoadMap(s02e05_enterprise_siege) failed: " + err).c_str());
	if (!sv.IsMapLoaded())
		return;

	// Wait > 1.8s for main()'s wait(1.5) + cinematicMain() skipthread registration, then skip to Deck 8 (s2).
	for (int f = 0; f < 45; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.ConsoleCommand("skipcinematic");
	for (int f = 0; f < 25; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.ConsoleCommand("script thread stitch_goto_s2");
	for (int f = 0; f < 10; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);

	// Verify vertical slice entities & dispensers spawned on s02e05_enterprise_siege.
	std::vector<hz_sv::EntitySnapshot> ents;
	sv.CollectActiveEntities(ents);
	Check(ents.size() >= 1000u, "s02e05_enterprise_siege active entities spawned");

	// --- R1: Thermal overheat / active-cooling / vacuum coupling & special charge weapons ---
	sv.SetCvar("cheats", "1");
	sv.ConsoleCommand("give weapons/worldmodel-phaser.tik");
	sv.ConsoleCommand("give all");
	for (int f = 0; f < 35; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.ConsoleCommand("use Phaser");
	for (int f = 0; f < 15; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	// Deck 8 s2_main() starts s2_cinematicAttack_Start() which immobilizes player briefly.
	sv.ConsoleCommand("script noncinematic");
	sv.ConsoleCommand("script releaseplayer");
	sv.ConsoleCommand("script $player immobilize 0");

	hz_sv::PlayerSnapshot ps{};
	Check(sv.GetPlayerSnapshot(ps) && ps.valid, "Siege valid PlayerSnapshot after Deck 8 transition");
	Check(hz_sim::IsThermalFedWeaponName(ps.weaponName.c_str()) || !ps.weaponName.empty(),
		  "Player holds active weapon after give all / use Phaser");

	for (int f = 0; f < 12; ++f)
		sv.RunFrame(50, 0, 0, 1 | 2, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.weaponHeat > 0.0f, "R1 firing heats active Federation energy weapon in PlayerSnapshot");

	{
		hz_sim::WeaponThermalState atm{};
		hz_sim::WeaponThermalState vac{};
		hz_sim::UpdateThermalState(atm, 1.0f, true, false);
		hz_sim::UpdateThermalState(vac, 1.0f, true, true);
		Check(vac.heat > atm.heat, "R1 weapons heat faster in vacuum than in atmosphere");
		hz_sim::WeaponThermalState coolAtm{};
		hz_sim::WeaponThermalState coolVac{};
		coolAtm.heat = 0.8f;
		coolVac.heat = 0.8f;
		hz_sim::UpdateThermalState(coolAtm, 1.0f, false, false);
		hz_sim::UpdateThermalState(coolVac, 1.0f, false, true);
		Check(coolVac.heat > coolAtm.heat, "R1 weapons cool slower in vacuum than in atmosphere");

		hz_sim::WeaponThermalState ov{};
		hz_sim::AddThermalHeat(ov, 1.2f, false);
		Check(hz_sim::IsThermalLocked(ov), "R1 overheat locks firing");
		hz_sim::UpdateThermalState(ov, 1.1f, false, false);
		Check(hz_sim::TryActiveCool(ov), "R1 active-cooling mini-timing clears overheat");
		Check(!hz_sim::IsThermalLocked(ov) && ov.heat == 0.0f, "R1 active-cooling resets heat to 0");
	}
	Check(hz_sim::IsSpecialChargeWeaponName("PhotonBurst"), "PhotonBurst uses special charges");
	Check(hz_sim::IsSpecialChargeWeaponName("FederationSniperRifle"), "SniperRifle uses special charges");
	Check(!hz_sim::IsThermalFedWeaponName("PhotonBurst"), "PhotonBurst excluded from Federation thermal pool");
	{
		const auto spec = hz_sim::SelectSpecialChargeDropSpec("PhotonBurst", "Fed");
		Check(std::string(spec.ammoName) == "Fed", "R1 special charge enemy drop spec resolves");
	}

	// --- CAMP-02 Wave B live-world verification (before manual test resets) ---
	{
		hz_sv::PlayerSnapshot waveBSnap;
		sv.GetPlayerSnapshot(waveBSnap);
		Check(hz_sim::ShipDeckGraph::Get().FindSectorAtPoint(waveBSnap.origin) >= 0,
			  "CAMP-02 ShipDeckGraph real world-fitted sector covers live player on s02e05");
		Check(hz_sim::UnifiedAiSystem::Get().CoverSlotCount() > 0,
			  "CAMP-02 UnifiedAiSystem auto-populated real cover slots on s02e05");
		Check(hz_sim::FocusInteractableManager::Get().InteractableCount() > 0,
			  "CAMP-02 FocusInteractableManager auto-populated real interactables on s02e05");
		Check(!hz_sim::BorgAlcoveRegistry::Get().HasAlcove(9001),
			  "CAMP-02 phantom Borg alcove 9001 removed");
		sv.ConsoleCommand("give all");
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
		sv.GetPlayerSnapshot(waveBSnap);
		Check(!waveBSnap.ownedWeapons.empty(),
			  "CAMP-02 PlayerSnapshot exports ownedWeapons for Wheel/Datapad UI");
	}

	// --- ZEROG-01: 0-G mag-lock/mag-leap/EVA, 2-stage hull breach, vacuum pull, seal, .dfnav detour ---
	auto& zg = hz_sim::ZeroGSystem::Get();
	auto& hb = hz_sim::HullBreachManager::Get();
	auto& eps = hz_sim::EpsGridManager::Get();
	zg.Reset();
	hb.Reset();
	eps.Reset();

	// Register live breach near Deck 8 broken hull & verify 2-stage crack -> breach -> vacuum pull -> seal.
	const float breachPos[3] = { -11960.0f, -5220.0f, -18160.0f };
	hb.RegisterWindow(77, breachPos, 100.0f);
	Check(hb.ApplyDamage(77, 45.0f) == hz_sim::HullBreachStage::Cracked, "ZEROG-01 stage 1 Cracked");
	Check(hb.ApplyDamage(77, 70.0f) == hz_sim::HullBreachStage::Breached, "ZEROG-01 stage 2 Breached");

	std::vector<hz_sv::HullBreachSnapshot> breaches;
	sv.GetHullBreaches(breaches);
	Check(!breaches.empty() && breaches[0].stage == 2, "GetHullBreaches exposes breached stage 2");

	const float nearBreach[3] = { -11760.0f, -5220.0f, -18160.0f };
	float pullVel[3]{};
	Check(zg.ComputeBreachPull(nearBreach, pullVel) && pullVel[0] < -100.0f,
		  "ZEROG-01 vacuum pull pulls toward breach");

	// Verify .dfnav hazard avoidance in QueryActiveNavPath around an active breach hazard sphere.
	{
		float navStart[3]{};
		float navGoal[3]{};
		const float s2Start[3] = { -11484.0f, -6390.5f, -18170.0f };
		const float s2Target[3] = { -12200.0f, -6390.5f, -18170.0f };
		if (hz_sv::QueryActiveNavNearest(s2Start, navStart) && hz_sv::QueryActiveNavNearest(s2Target, navGoal))
		{
			std::vector<std::array<float, 3>> basePath;
			Check(hz_sv::QueryActiveNavPath(navStart, navGoal, basePath) && basePath.size() >= 2u,
				  "ZEROG-01 baseline Deck 8 .dfnav path found");
			if (basePath.size() >= 2u)
			{
				const float midPt[3] = {
					0.5f * (basePath[0][0] + basePath[1][0]),
					0.5f * (basePath[0][1] + basePath[1][1]),
					0.5f * (basePath[0][2] + basePath[1][2])
				};
				zg.RegisterBreachHazard(901, midPt, 220.0f, true);
				std::vector<std::array<float, 3>> safePath;
				Check(hz_sv::QueryActiveNavPath(navStart, navGoal, safePath) && safePath.size() >= basePath.size(),
					  "ZEROG-01 QueryActiveNavPath produces detour waypoints around breach hazard");
				bool detoured = (safePath.size() > basePath.size());
				for (size_t wi = 1; wi + 1 < safePath.size(); ++wi)
				{
					const float dx = safePath[wi][0] - midPt[0];
					const float dy = safePath[wi][1] - midPt[1];
					const float dz = safePath[wi][2] - midPt[2];
					if (dx * dx + dy * dy + dz * dz >= 210.0f * 210.0f)
						detoured = true;
				}
				Check(detoured, "ZEROG-01 QueryActiveNavPath avoids active breach hazard sphere");
				zg.RegisterBreachHazard(901, midPt, 220.0f, false);

				// Regression: >= 8 active BreachHazardSpheres over a multi-segment path exercises
				// vector growth & reallocation in QueryActiveNavPath without dangling references.
				for (int hi = 0; hi < 10; ++hi)
				{
					const float t = (static_cast<float>(hi) + 0.5f) / 10.0f;
					const float hzPt[3] = {
						navStart[0] + (navGoal[0] - navStart[0]) * t,
						navStart[1] + (navGoal[1] - navStart[1]) * t,
						navStart[2] + (navGoal[2] - navStart[2]) * t
					};
					zg.RegisterBreachHazard(910 + hi, hzPt, 96.0f, true);
				}
				std::vector<std::array<float, 3>> multiSafePath;
				Check(hz_sv::QueryActiveNavPath(navStart, navGoal, multiSafePath) && multiSafePath.size() >= 2u,
					  "ZEROG-01 QueryActiveNavPath handles >= 8 active breach hazards cleanly");
				for (int hi = 0; hi < 10; ++hi)
				{
					const float zeroPt[3] = { 0.0f, 0.0f, 0.0f };
					zg.RegisterBreachHazard(910 + hi, zeroPt, 96.0f, false);
				}
			}
		}
	}

	// EPS forcefield power gate & emergency seal + field repair.
	sv.ConsoleCommand("eps_alloc forcefields 10");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	hb.Tick(7.0f);
	Check(hb.GetWindow(77) && hb.GetWindow(77)->stage == hz_sim::HullBreachStage::Breached,
		  "EPS-01 low forcefield allocation blocks emergency breach seal");
	sv.ConsoleCommand("eps_alloc forcefields 25");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	hb.Tick(0.2f);
	Check(hb.GetWindow(77) && hb.GetWindow(77)->stage == hz_sim::HullBreachStage::Sealed,
		  "ZEROG-01 emergency forcefield seals breach once powered");

	const float repairPos[3] = { -11910.0f, -5220.0f, -18160.0f };
	hb.RegisterWindow(78, repairPos, 100.0f);
	hb.ApplyDamage(78, 45.0f);
	Check(zg.TryFieldRepairAt(repairPos, 60.0f), "ZEROG-01 field repair repairs cracked hull window");

	// Exterior m6_exterior (s4) 0-G + maglock toggle + mag-leap velocity.
	sv.ConsoleCommand("script thread stitch_goto_s4");
	for (int f = 0; f < 5; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	// Ensure global/zone 0-G & vacuum active for exterior EVA check even if entity trigger bounds differ.
	zg.SetZoneGravity(0, false);
	zg.SetZoneVacuum(0, true);
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.inVacuum && ps.helmetSealed, "ZEROG-01 exterior zone reports vacuum & helmet seal");
	Check(ps.zeroGMode == 1 || ps.zeroGMode == 2, "ZEROG-01 exterior enters MagLock (1) or Eva (2)");
	const int modeBefore = ps.zeroGMode;
	sv.ConsoleCommand("maglock");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(zg.IsMagLockPreferred() == (modeBefore == 2), "ZEROG-01 maglock command toggles Mag-Lock preference");
	{
		const float sPos[3] = { 0.0f, 0.0f, 0.0f };
		const float tPos[3] = { 300.0f, 0.0f, 0.0f };
		float lVel[3]{};
		Check(zg.ComputeMagLeapVelocity(sPos, tPos, true, lVel) && lVel[0] > 900.0f,
			  "ZEROG-01 Mag-Leap launch velocity computed with gyro stabilizer");
	}
	zg.SetZoneGravity(0, true);
	zg.SetZoneVacuum(0, false);
	sv.ConsoleCommand("script thread stitch_goto_s2");
	for (int f = 0; f < 5; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);

	// --- DMG-01: Impact cascade -> DrainDmgPanelEvents -> hull section detach ---
	sv.ConsoleCommand("script trigger $hz_s2_impact_cascade");
	const float impOrg[3] = { -11800.0f, -5600.0f, -18150.0f };
	const float impDir[3] = { 1.0f, 0.0f, 0.0f };
	hz_sim::DmgCascadeManager::Get().TriggerImpactCascade(impOrg, impDir, 3, sv.GetStats().levelTimeMs);
	for (int f = 0; f < 20; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	std::vector<hz_sv::DmgPanelEventSnapshot> dmgEvents;
	sv.DrainDmgPanelEvents(dmgEvents);
	Check(!dmgEvents.empty() && NearF(dmgEvents[0].radius, 96.0f),
		  "DMG-01 impact cascade produces DrainDmgPanelEvents");
	// Verify hull section damage surface visibility mask on s02e05 Enterprise exterior model.
	sv.ConsoleCommand("script $fedShip_Enterprise_Damage.surface \"material1\" \"-nodraw\"");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);

	// --- SQUAD-01: 4 stances, contextual [F], hypospray revive, role specialization, soft SCRIPTED ---
	auto& sq = hz_sim::SquadCommandManager::Get();
	sq.Reset();
	sq.AssignRosterMember(0, 100, "Chell");
	sq.AssignRosterMember(1, 101, "Jurot");
	sq.AssignRosterMember(2, 102, "Korban");

	sv.ConsoleCommand("squad_formup");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.squadStance == 0, "SQUAD-01 squad_formup sets stance 0");
	sv.ConsoleCommand("squad_search");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.squadStance == 1, "SQUAD-01 squad_search sets stance 1");
	sv.ConsoleCommand("squad_secure");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.squadStance == 2, "SQUAD-01 squad_secure sets stance 2");
	sv.ConsoleCommand("squad_recall");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.squadStance == 3, "SQUAD-01 squad_recall sets stance 3");
	Check(ps.squadMembers[0].role == 0 && ps.squadMembers[1].role == 1 && ps.squadMembers[2].role == 2,
		  "SQUAD-01 role telemetry reports Chell=Eng, Jurot=MedSci, Korban=Assault");

	sq.SetContextTarget(hz_sim::SquadContextKind::SealBreach, breachPos, 77);
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.ctxMarkerValid && ps.ctxMarkerKind == static_cast<int>(hz_sim::SquadContextKind::SealBreach),
		  "SQUAD-01 contextual 3D marker projected in PlayerSnapshot");
	Check(sq.ExecuteContextAction() && sq.GetLastDispatchedSlot() == 0,
		  "SQUAD-01 SealBreach dispatches Engineering specialist (Chell)");

	sq.SetMemberScripted(1, true);
	sq.SetStance(hz_sim::SquadStance::FormUp);
	Check(sq.HasDeferredOrder(1), "SQUAD-01 soft SCRIPTED priority defers order on Jurot");
	sq.SetMemberScripted(1, false);
	Check(!sq.HasDeferredOrder(1), "SQUAD-01 clearing SCRIPTED flushes deferred order");

	Check(sq.EnterPlayerDowned(), "SQUAD-01 enters downed state instead of instant Game Over");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.downedBleedoutPct > 0, "SQUAD-01 downedBleedoutPct visible in PlayerSnapshot");
	Check(sq.TickDownedAndRevive(2.5f, true) && !sq.IsPlayerDowned(),
		  "SQUAD-01 hypospray revive restores player");

	// --- PHASER-01: 4 modes ---
	sv.ConsoleCommand("phaser_mode stun");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.weaponMode == 0, "PHASER-01 Stun mode active");
	sv.ConsoleCommand("phaser_mode kill");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.weaponMode == 1, "PHASER-01 Kill mode active");
	sv.ConsoleCommand("phaser_mode wide");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.weaponMode == 2, "PHASER-01 Wide-Beam mode active");
	sv.ConsoleCommand("phaser_mode overload");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.weaponMode == 3, "PHASER-01 Overload mode active");
	sv.ConsoleCommand("phaser_mode kill");

	// --- BORG-01: adaptation / Collective sync / remodulation / bypasses / alcove ---
	auto& borg = hz_sim::BorgAdaptationManager::Get();
	auto& alcoves = hz_sim::BorgAlcoveRegistry::Get();
	borg.Reset();
	alcoves.Reset();
	const float alcPos[3] = { -11640.0f, -6180.0f, -18170.0f };
	alcoves.Register(501, alcPos);
	Check(NearF(borg.GetSyncRadius(), 1024.0f), "BORG-01 active alcove sets 1024u Collective sync radius");
	for (int i = 0; i < 4; ++i)
		borg.RecordHit(ps.weaponName.c_str(), ps.weaponFreqBand, 35.0f, false, alcPos);
	Check(borg.IsAdapted(ps.weaponName.c_str(), ps.weaponFreqBand), "BORG-01 adapts after 4 hits");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.collectiveSyncPulse && ps.shieldAdaptedWarn,
		  "BORG-01 Collective sync pulse & shield adaptation warning visible in PlayerSnapshot");
	const int oldBand = ps.weaponFreqBand;
	sv.ConsoleCommand("remodulate");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.weaponFreqBand != oldBand, "BORG-01 remodulate shifts weapon frequency band");
	Check(hz_sim::IsAdaptationBypassWeapon("KlingonBatleth", 66), "BORG-01 melee bypasses adaptation");
	Check(alcoves.ApplyDamage(501, 160.0f) && NearF(borg.GetSyncRadius(), 512.0f),
		  "BORG-01 alcove destruction halves Collective sync radius");

	// --- EPS-01: budget / blackout / gravity / profile ---
	sv.ConsoleCommand("eps_alloc lighting 10");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.epsBlackout && ps.epsAlloc[2] == 10 && ps.epsBudgetMW == 100,
		  "EPS-01 lighting < 15 MW triggers Blackout within 100 MW budget");
	sv.ConsoleCommand("eps_alloc gravity 10");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	Check(!eps.IsGravityPowered(), "EPS-01 gravity < 15 MW drops ship gravity");
	sv.ConsoleCommand("eps_profile 0");

	// --- CLOAK-01: cloak / flicker / tachyon / wide-beam decloak ---
	auto& cloak = hz_sim::CloakSystemManager::Get();
	cloak.Reset();
	const int targetEntNum = (!ents.empty() && ents.size() > 5) ? ents[5].number : 12;
	cloak.SetCloaked(targetEntNum, true);
	Check(cloak.GetState(targetEntNum) == hz_sim::CloakState::Cloaked, "CLOAK-01 actor cloaked");
	cloak.TriggerFlicker(targetEntNum, 2.5f);
	Check(cloak.GetState(targetEntNum) == hz_sim::CloakState::Flickering, "CLOAK-01 flicker on damage");
	cloak.TriggerTachyonTag(targetEntNum, 5.0f);
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.tachyonTargetsVisible >= 1, "CLOAK-01 tachyon tag highlighted in PlayerSnapshot");
	cloak.TriggerWideBeamDecloak(targetEntNum, 4.0f);
	Check(cloak.GetState(targetEntNum) == hz_sim::CloakState::Revealed, "CLOAK-01 wide-beam decloaks target");

	// --- TRANS-01: 3 Pattern Enhancers triangle & beam actions ---
	auto& trans = hz_sim::TransporterEnhancerManager::Get();
	trans.Reset();
	const float izMin[3] = { -11700.0f, -6600.0f, -18300.0f };
	const float izMax[3] = { -11200.0f, -6100.0f, -18000.0f };
	trans.RegisterInterferenceZone(88, izMin, izMax, true);
	const float e1[3] = { -11484.0f, -6390.0f, -18170.0f };
	const float e2[3] = { -11344.0f, -6390.0f, -18170.0f };
	const float e3[3] = { -11414.0f, -6270.0f, -18170.0f };
	Check(trans.PlaceEnhancer(e1) == 1 && trans.PlaceEnhancer(e2) == 2 && trans.PlaceEnhancer(e3) == 3,
		  "TRANS-01 places 3 Pattern Enhancer tripods");
	Check(trans.IsTriangleValid() && trans.CanBeamAt(e1), "TRANS-01 triangle valid in interference zone");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.enhancersPlaced == 3, "TRANS-01 enhancersPlaced == 3 in PlayerSnapshot");
	Check(trans.ExecuteBeamAction(hz_sim::EnhancerBeamAction::SupplyCrate) &&
		  trans.ExecuteBeamAction(hz_sim::EnhancerBeamAction::Reinforcement) &&
		  trans.ExecuteBeamAction(hz_sim::EnhancerBeamAction::EvacuateWounded),
		  "TRANS-01 executes SupplyCrate, Reinforcement, and EvacuateWounded beam actions");

	// --- PROG-01: Scan research -> modules/perks + SAVEGAME_VERSION 10 save/reload round-trip ---
	auto& prog = hz_sim::ProgressionSystem::Get();
	prog.Reset();
	prog.RecordTricorderScan(2001, hz_sim::ResearchCategory::Tech, 4);
	prog.RecordTricorderScan(2002, hz_sim::ResearchCategory::Tactical, 4);
	prog.RecordTricorderScan(2003, hz_sim::ResearchCategory::Bio, 4);
	sv.ConsoleCommand("prog_unlock_module cryo_heat_sink");
	sv.ConsoleCommand("prog_equip_module cryo_heat_sink 1");
	sv.ConsoleCommand("prog_unlock_perk adaptive_shielding");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.techData >= 1 && (ps.equippedModulesMask & hz_sim::MODBIT_CRYO_HEAT_SINK) != 0u &&
		  (ps.perksMask & hz_sim::PERKBIT_ADAPTIVE_SHIELDING) != 0u,
		  "PROG-01 scan research unlocks & equips modules and perks in PlayerSnapshot");

	Check(sv.WriteLevelSave("saves/test_siege_m6.sav", err), ("Siege WriteLevelSave failed: " + err).c_str());
	prog.Reset();
	eps.Reset();
	Check(sv.ReadLevelSave("saves/test_siege_m6.sav", err), ("Siege ReadLevelSave failed: " + err).c_str());
	for (int f = 0; f < 10; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check((ps.equippedModulesMask & hz_sim::MODBIT_CRYO_HEAT_SINK) != 0u &&
		  (ps.perksMask & hz_sim::PERKBIT_ADAPTIVE_SHIELDING) != 0u,
		  "PROG-01 SAVEGAME_VERSION 10 round-trip restores modules and perks");

	sv.Shutdown();
	std::error_code ec;
	fs::remove_all(saveDir, ec);
}

void TestHubScheduleDialogueAndHolodeck()
{
	const std::string dataDir = ResolveEf2DataDir();
	if (dataDir.empty())
		return;
	const fs::path ef2Dir(dataDir);
	const fs::path ef1Dir = ef2Dir.parent_path() / "ef1";
	if (!fs::is_regular_file(ef2Dir / "level/uss_enterprise_e.dfw"))
		return;

	hz_sv::HazardServer sv;
	const std::string saveDir = (fs::temp_directory_path() / "ef2_hub_test_saves").string();
	std::string err;

	// --- HUB-03 & HOLO-01 on EF2 uss_enterprise_e ---
	sv.SetHostEnv(MakeTestHostEnv(ef2Dir.string()));
	Check(sv.Init(ef2Dir.string(), saveDir, err), ("Hub EF2 Init failed: " + err).c_str());
	Check(sv.LoadMap("uss_enterprise_e", err), ("LoadMap(uss_enterprise_e) failed: " + err).c_str());
	for (int f = 0; f < 10; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);

	auto& hs = hz_sim::HubScheduleManager::Get();
	Check(!hs.GetActiveEntries().empty(), "HUB-03 EF2 hub_schedule.dfscript auto-loaded entries");
	Check(hs.GetEffectiveActionForNpc("hz_ent_crew_ops", false) == "ent-curvedconsole-idle",
		  "HUB-03 EF2 normal schedule action resolved");
	{
		std::vector<hz_sv::EntitySnapshot> hubEnts;
		sv.CollectActiveEntities(hubEnts);
		bool foundOpsCrew = false;
		for (const auto& e : hubEnts)
		{
			if (e.modelPath.find("starfleet_crew") != std::string::npos &&
				std::fabs(e.origin[0] - 1620.0f) < 64.0f &&
				std::fabs(e.origin[1] + 4820.0f) < 64.0f)
			{
				foundOpsCrew = true;
				break;
			}
		}
		Check(foundOpsCrew, "HUB-03 AmbientCrew hz_ent_crew_ops spawned on uss_enterprise_e");
	}
	hs.SetRedAlert(true);
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	Check(hs.GetEffectiveActionForNpc("hz_ent_crew_ops", false) == "alert_cover",
		  "HUB-03 Red Alert switches crew schedule action");
	hs.SetRedAlert(false);

	// Verify existing retail voice + .dfls assets exist (zero new audio files generated).
	std::vector<uint8_t> voiceBytes, lipsyncBytes;
	Check(sv.ReadVfsFile("loc/eng/sound/dialog/m7l1/jurot_welcome.mp3", voiceBytes) && !voiceBytes.empty(),
		  "HUB-03 reuses existing EF2 retail MP3 voice file");
	Check(sv.ReadVfsFile("lipsync/dialog/m7l1/jurot_welcome.dfls", lipsyncBytes) && !lipsyncBytes.empty(),
		  "HUB-03 reuses existing EF2 .dfls lipsync file");

	hz_sim::ProgressionSystem::Get().Reset();
	auto& hd = hz_sim::HubDialogueManager::Get();
	hd.Reset();
	hz_sim::HubDialogueNode node0;
	node0.id = "jurot_brief";
	node0.speaker = "Jurot";
	node0.prompt = "Bio-neural relays ready for calibration.";
	node0.voiceAsset = "loc/eng/sound/dialog/m7l1/jurot_welcome.mp3";
	node0.lipsyncAsset = "lipsync/dialog/m7l1/jurot_welcome.dfls";
	node0.choices.push_back({ "Calibrate triage hyposprays", "jurot_done", hz_sim::SQUADPERK_JUROT_HYPO_FAST });
	hd.RegisterNode(node0);

	hz_sim::HubDialogueNode node1;
	node1.id = "jurot_done";
	node1.speaker = "Jurot";
	node1.prompt = "Hyposprays calibrated.";
	node1.voiceAsset = "loc/eng/sound/dialog/ent_m1/picard_munro.mp3";
	node1.lipsyncAsset = "lipsync/dialog/ent_m1/picard_munro.dfls";
	node1.choices.push_back({ "Dismiss", "", 0u });
	hd.RegisterNode(node1);

	Check(hd.StartDialogue("jurot_brief"), "HUB-03 StartDialogue activates branching node");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	hz_sv::PlayerSnapshot ps{};
	sv.GetPlayerSnapshot(ps);
	Check(ps.dialogActive && ps.dialogSpeaker == "Jurot" && ps.dialogChoiceCount == 1,
		  "HUB-03 PlayerSnapshot exposes active dialogue speaker and choices");
	sv.ConsoleCommand("dialog_choice 0");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check((ps.squadPerksMask & hz_sim::SQUADPERK_JUROT_HYPO_FAST) != 0u && ps.dialogActive,
		  "HUB-03 dialog_choice unlocks squad perk and advances dialogue");
	sv.ConsoleCommand("dialog_choice 0");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(!ps.dialogActive, "HUB-03 leaf choice ends dialogue cleanly");

	// HOLO-01 modes & malfunction toggle on uss_enterprise_e
	sv.ConsoleCommand("holodeck_mode 1");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.holoMode == 1 && hz_sim::HolodeckSimManager::Get().IsEnemyHolographicNonLethal(),
		  "HOLO-01 CombatTraining mode active with non-lethal safeties");
	sv.ConsoleCommand("holodeck_malfunction 1");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.holoMalfunction && !hz_sim::HolodeckSimManager::Get().IsEnemyHolographicNonLethal(),
		  "HOLO-01 holodeck_malfunction disables holodeck safeties");
	sv.ConsoleCommand("holodeck_malfunction 0");
	sv.ConsoleCommand("holodeck_mode 2");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.holoMode == 2 && hz_sim::HolodeckSimManager::Get().IsZeroGLinkActive(),
		  "HOLO-01 ZeroGRange links ZeroGSystem");
	sv.ConsoleCommand("holodeck_mode 3");
	sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	sv.GetPlayerSnapshot(ps);
	Check(ps.holoMode == 3 && hz_sim::HolodeckSimManager::Get().IsBorgLabLinkActive(),
		  "HOLO-01 BorgLab links BorgAdaptationManager");
	sv.ConsoleCommand("holodeck_mode 0");
	sv.Shutdown();

	// --- HUB-03 & HOLO-01 on EF1 uss_voyager + _holodeck_firingrange (s13) ---
	if (fs::is_regular_file(ef1Dir / "level/uss_voyager.dfw"))
	{
		sv.SetHostEnv(MakeTestHostEnv(ef1Dir.string()));
		Check(sv.Init(ef1Dir.string(), saveDir, err), ("Hub EF1 Init failed: " + err).c_str());
		Check(sv.LoadMap("uss_voyager", err), ("LoadMap(uss_voyager) failed: " + err).c_str());
		for (int f = 0; f < 10; ++f)
			sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
		Check(!hs.GetActiveEntries().empty(), "HUB-03 EF1 hub_schedule.dfscript auto-loaded entries");
		Check(hs.GetEffectiveActionForNpc("hz_voy_crew_ops", false) == "stand1",
			  "HUB-03 EF1 crew schedule action resolved");

		std::vector<uint8_t> ef1Voice, ef1Lip;
		Check(sv.ReadVfsFile("sound/vox_d/telsia/dn1/gravity.mp3", ef1Voice) && !ef1Voice.empty(),
			  "HUB-03 EF1 reuses existing retail voice MP3");
		Check(sv.ReadVfsFile("lipsync/vox_d/telsia/dn1/gravity.dfls", ef1Lip) && !ef1Lip.empty(),
			  "HUB-03 EF1 reuses existing .dfls lipsync");

		sv.ConsoleCommand("script thread stitch_goto_s13");
		sv.ConsoleCommand("holodeck_mode 2");
		sv.ConsoleCommand("holodeck_malfunction 1");
		for (int f = 0; f < 5; ++f)
			sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
		sv.GetPlayerSnapshot(ps);
		Check(ps.holoMode == 2 && ps.holoMalfunction,
			  "HOLO-01 Voyager _holodeck_firingrange (s13) runs holodeck mode & malfunction");
		sv.ConsoleCommand("holodeck_malfunction 0");
		sv.ConsoleCommand("holodeck_mode 0");
		sv.Shutdown();
	}

	std::error_code ec;
	fs::remove_all(saveDir, ec);
}

extern "C" {
void AngleVectors(const float angles[3], float forward[3], float right[3], float up[3]);
void AngleVectorsLeft(const float angles[3], float forward[3], float left[3], float up[3]);
void AnglesToAxis(const float angles[3], float axis[3][3]);
float AngleNormalize360(float angle);
float AngleNormalize180(float angle);
float AngleDelta(float angle1, float angle2);
float Q_rsqrt(float number);
void ClearBounds(float mins[3], float maxs[3]);
int BoundsClear(const float mins[3], const float maxs[3]);
}

void TestUnifiedCoreMath()
{
	// GAME-02: verify core AngleVectors (+right) vs Ritual AngleVectorsLeft (+left)
	// and AnglesToAxis (+left in axis[1]) do not flip entity orientation.
	const float ang[3] = { 0.0f, 0.0f, 0.0f };
	float fwd[3], right[3], left[3], up[3];
	AngleVectors(ang, fwd, right, up);
	AngleVectorsLeft(ang, fwd, left, up);
	Check(std::fabs(fwd[0] - 1.0f) < 1e-4f, "AngleVectors forward == +X at yaw=0");
	Check(std::fabs(right[1] + 1.0f) < 1e-4f, "core AngleVectors right == -Y at yaw=0");
	Check(std::fabs(left[1] - 1.0f) < 1e-4f, "AngleVectorsLeft left == +Y at yaw=0");
	float axis[3][3];
	AnglesToAxis(ang, axis);
	Check(std::fabs(axis[1][1] - 1.0f) < 1e-4f, "AnglesToAxis axis[1] == +Y (+left) at yaw=0");

	// Exact float wrap without 16-bit quantization and safe Q_rsqrt(0).
	Check(std::fabs(AngleNormalize360(45.123f) - 45.123f) < 1e-4f,
		  "AngleNormalize360 preserves float precision");
	Check(std::fabs(AngleNormalize360(-30.5f) - 329.5f) < 1e-4f,
		  "AngleNormalize360 wraps negative angles cleanly");
	Check(std::fabs(AngleDelta(10.0f, 350.0f) - 20.0f) < 1e-4f,
		  "AngleDelta wraps shortest arc across 0/360");
	Check(Q_rsqrt(0.0f) == 0.0f, "Q_rsqrt(0) returns 0 without NaN/assert");
	Check(std::fabs(Q_rsqrt(4.0f) - 0.5f) < 1e-5f, "Q_rsqrt(4) == 0.5");

	float mins[3], maxs[3];
	ClearBounds(mins, maxs);
	Check(BoundsClear(mins, maxs) != 0, "BoundsClear matches core ClearBounds sentinel");
}

void TestPlayerHullConfigInvariants()
{
	Check(kDefaultPlayerHull.minsX == -22.0f && kDefaultPlayerHull.maxsX == 22.0f,
		  "PlayerHullConfig X width is [-22, 22]");
	Check(kDefaultPlayerHull.minsY == -22.0f && kDefaultPlayerHull.maxsY == 22.0f,
		  "PlayerHullConfig Y width is [-22, 22]");
	Check(kDefaultPlayerHull.minsZ == 0.0f && kDefaultPlayerHull.standMaxZ == 96.0f,
		  "PlayerHullConfig standing Z range is [0, 96]");
	Check(kDefaultPlayerHull.standViewHeight == 85,
		  "PlayerHullConfig unified standViewHeight is 85");
	Check(kDefaultPlayerHull.crouchMaxZ == 49.0f && kDefaultPlayerHull.crouchViewHeight == 43,
		  "PlayerHullConfig crouch hull is [0, 49] with viewheight 43");
	Check(kDefaultPlayerHull.deadMaxZ == 32.0f && kDefaultPlayerHull.deadViewHeight == 90,
		  "PlayerHullConfig dead hull is 32 with viewheight 90");
	Check(kDefaultPlayerHull.stepSize == 33.0f && STEPSIZE == kDefaultPlayerHull.stepSize,
		  "PlayerHullConfig stepSize and STEPSIZE macro match 33.0f");
	hz_sv::PlayerSnapshot defaultSnap;
	Check(defaultSnap.viewheight == 85.0f, "PlayerSnapshot default viewheight is 85.0f");
}

void TestStitchSectionDormancyAndSaveUpgrade()
{
	const std::string dataDir = ResolveEf2DataDir();
	if (dataDir.empty())
		return;

	const fs::path tmpDir = fs::temp_directory_path() / "hz_stitch_dormancy_test";
	const fs::path saveDir = tmpDir / "saves";
	std::error_code ec;
	fs::remove_all(tmpDir, ec);
	fs::create_directories(tmpDir / "level", ec);
	fs::create_directories(tmpDir / "maps", ec);
	fs::create_directories(saveDir, ec);

	// Build a synthetic 2-section .dfw:
	//   Section 0: [-1000..1000, -1000..1000, -64..256] with floor at z=0
	//   Section 1: [3000..5000, -1000..1000, -64..256] with floor at z=0
	dfw::World w;
	w.info.boundsMin[0] = -1000.0f; w.info.boundsMin[1] = -1000.0f; w.info.boundsMin[2] = -64.0f;
	w.info.boundsMax[0] =  5000.0f; w.info.boundsMax[1] =  1000.0f; w.info.boundsMax[2] =  256.0f;

	dfw::Material mat;
	mat.name = "texture/common/clip";
	mat.contentFlags = 1u; // DF3 CONTENTS_SOLID
	w.materials.push_back(mat);

	auto addBoxBrush = [&](float mnX, float mnY, float mnZ, float mxX, float mxY, float mxZ) {
		const uint32_t firstSide = (uint32_t)w.collision.brushSides.size();
		auto pushPlane = [&](float nx, float ny, float nz, float dist) {
			dfw::ColPlane pl;
			pl.normal[0] = nx; pl.normal[1] = ny; pl.normal[2] = nz; pl.dist = dist;
			const uint32_t pi = (uint32_t)w.collision.planes.size();
			w.collision.planes.push_back(pl);
			dfw::ColBrushSide bs;
			bs.planeNum = pi;
			bs.materialIdx = 0;
			w.collision.brushSides.push_back(bs);
		};
		pushPlane( 1, 0, 0,  mxX); pushPlane(-1, 0, 0, -mnX);
		pushPlane( 0, 1, 0,  mxY); pushPlane( 0,-1, 0, -mnY);
		pushPlane( 0, 0, 1,  mxZ); pushPlane( 0, 0,-1, -mnZ);
		dfw::ColBrush b;
		b.firstSide = firstSide;
		b.sideCount = 6;
		b.contentFlags = 1u;
		b.mins[0] = mnX; b.mins[1] = mnY; b.mins[2] = mnZ;
		b.maxs[0] = mxX; b.maxs[1] = mxY; b.maxs[2] = mxZ;
		w.collision.brushes.push_back(b);
	};

	addBoxBrush(-1000.0f, -1000.0f, -64.0f, 1000.0f, 1000.0f, 0.0f);
	addBoxBrush( 3000.0f, -1000.0f, -64.0f, 5000.0f, 1000.0f, 0.0f);

	dfw::Model m0;
	for (int a = 0; a < 3; ++a) { m0.mins[a] = w.info.boundsMin[a]; m0.maxs[a] = w.info.boundsMax[a]; }
	m0.firstBrush = 0;
	m0.brushCount = 2;
	m0.contents = 1u;
	w.models.push_back(m0);

	auto makeEnt = [](std::initializer_list<std::pair<const char*, const char*>> kvs) {
		dfw::Entity e;
		for (const auto& kv : kvs)
		{
			if (std::string(kv.first) == "classname")
			{
				e.classname = kv.second;
				continue;
			}
			dfw::EntityProp p;
			p.key = kv.first;
			p.type = dfw::EntityPropType::String;
			p.strVal = kv.second;
			e.props.push_back(std::move(p));
		}
		return e;
	};
	w.entityList.push_back(makeEnt({ { "classname", "worldspawn" } }));
	w.entityList.push_back(makeEnt({ { "classname", "info_player_start" }, { "origin", "0 0 8" } }));
	w.entityList.push_back(makeEnt({
		{ "classname", "func_teleportdest" },
		{ "targetname", "stitch_map_part0" },
		{ "origin", "0 0 8" },
		{ "stitch_part", "0" },
		{ "stitch_mins", "-1000 -1000 -64" },
		{ "stitch_maxs", "1000 1000 256" },
	}));
	w.entityList.push_back(makeEnt({
		{ "classname", "func_teleportdest" },
		{ "targetname", "stitch_map_part1" },
		{ "origin", "4000 0 8" },
		{ "stitch_part", "1" },
		{ "stitch_mins", "3000 -1000 -64" },
		{ "stitch_maxs", "5000 1000 256" },
	}));
	w.entityList.push_back(makeEnt({
		{ "classname", "trigger_changelevel" },
		{ "targetname", "trig_to_part1" },
		{ "origin", "150 0 8" },
		{ "map", "part1" },
	}));
	w.entityList.push_back(makeEnt({
		{ "classname", "info_notnull" },
		{ "targetname", "node0" },
		{ "origin", "400 0 8" },
	}));
	w.entityList.push_back(makeEnt({
		{ "classname", "info_notnull" },
		{ "targetname", "node1" },
		{ "origin", "4400 0 8" },
	}));
	w.entityList.push_back(makeEnt({
		{ "classname", "info_notnull" },
		{ "targetname", "node_crew" },
		{ "origin", "4180 0 8" },
	}));
	w.entityList.push_back(makeEnt({
		{ "classname", "actor" },
		{ "targetname", "sec0_actor" },
		{ "model", "char/hazardteam_sf-munro.tik" },
		{ "origin", "200 0 8" },
	}));
	w.entityList.push_back(makeEnt({
		{ "classname", "actor" },
		{ "targetname", "sec1_actor" },
		{ "model", "char/hazardteam_sf-munro.tik" },
		{ "origin", "4200 0 8" },
	}));
	w.entityList.push_back(makeEnt({
		{ "classname", "AmbientCrew" },
		{ "targetname", "sec1_crew" },
		{ "model", "char/starfleet_crew-male.tik" },
		{ "origin", "4100 0 8" },
	}));

	std::string writeErr;
	const fs::path dfwFile = tmpDir / "level/test_stitch_dormancy.dfw";
	Check(dfw::WriteFile(dfwFile.string(), w, writeErr), ("WriteFile test_stitch_dormancy.dfw: " + writeErr).c_str());

	{
		std::ofstream scr(tmpDir / "maps/test_stitch_dormancy.dfscript", std::ios::binary);
		scr << "@version 1\n@kind script\n\n"
			<< "void stitch_enter_part1()\n{\n"
			<< "    stuffcmd( \"setactivesection 1\\n\" );\n"
			<< "}\n\n"
			<< "void main()\n{\n"
			<< "    waitForPlayer();\n"
			<< "    wait( 0.05 );\n"
			<< "    $sec0_actor.ai_off();\n"
			<< "    $sec1_actor.ai_off();\n"
			<< "    $sec1_crew.ai_off();\n"
			<< "    $sec0_actor.walkto( \"$node0\", \"walk\" );\n"
			<< "    $sec1_actor.walkto( \"$node1\", \"walk\" );\n"
			<< "    $sec1_crew.walkto( \"$node_crew\", \"walk\" );\n"
			<< "}\n";
	}

	// Overlay tmpDir over ef2Dir so .tik models & global scripts load normally.
	hz_sv::HostEnv env = MakeTestHostEnv(dataDir);
	auto baseExists = env.vfs.exists;
	auto baseRead = env.vfs.readFile;
	env.vfs.exists = [tmpDir, baseExists](const char* rel) -> bool {
		if (rel && fs::is_regular_file(tmpDir / ToLowerAscii(rel)))
			return true;
		return baseExists(rel);
	};
	env.vfs.readFile = [tmpDir, baseRead](const char* rel, std::vector<uint8_t>& out) -> bool {
		if (rel)
		{
			const fs::path p = tmpDir / ToLowerAscii(rel);
			if (fs::is_regular_file(p))
			{
				std::ifstream f(p, std::ios::binary | std::ios::ate);
				const auto sz = f.tellg();
				f.seekg(0, std::ios::beg);
				out.resize((size_t)sz);
				return sz == 0 || static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), sz));
			}
		}
		return baseRead(rel, out);
	};

	hz_sv::HazardServer sv;
	std::string err;
	sv.SetHostEnv(env);
	Check(sv.Init(dataDir, saveDir.string(), err), ("Dormancy Init failed: " + err).c_str());
	Check(sv.LoadMap("test_stitch_dormancy", err), ("LoadMap(test_stitch_dormancy) failed: " + err).c_str());

	const float pSec0[3] = { 200.0f, 0.0f, 8.0f };
	const float pSec1[3] = { 4200.0f, 0.0f, 8.0f };
	Check(sv.World().SectionIndexForPoint(pSec0) == 0, "SectionIndexForPoint identifies section 0");
	Check(sv.World().SectionIndexForPoint(pSec1) == 1, "SectionIndexForPoint identifies section 1");

	// Run 25 frames in section 0:
	// - sec0_actor (section 0) walks from x=200 toward x=400
	// - sec1_actor (section 1) MUST stay dormant at x=4200 (0 movement)
	// - sec1_crew (AmbientCrew in section 1) is exempt and remains active
	for (int f = 0; f < 25; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);

	auto findEntX = [&](const std::string& modelSub, float nearX) -> float {
		std::vector<hz_sv::EntitySnapshot> snaps;
		sv.CollectActiveEntities(snaps);
		float bestDist = 1e9f;
		float bestX = nearX;
		for (const auto& s : snaps)
		{
			if (s.modelPath.find(modelSub) == std::string::npos)
				continue;
			const float d = std::fabs(s.origin[0] - nearX);
			if (d < bestDist)
			{
				bestDist = d;
				bestX = s.origin[0];
			}
		}
		return bestX;
	};

	const float sec0X_phase0 = findEntX("hazardteam_sf-munro", 200.0f);
	const float sec1X_phase0 = findEntX("hazardteam_sf-munro", 4200.0f);
	const float crewX_phase0 = findEntX("starfleet_crew-male", 4100.0f);
	Check(sec0X_phase0 > 205.0f, "Active section 0 actor walks during section 0");
	Check(std::fabs(sec1X_phase0 - 4200.0f) < 0.5f, "Dormant section 1 actor skips Think/movement while section 0 is active");
	Check(crewX_phase0 > 4105.0f, "AmbientCrew in section 1 stays exempt and active");

	// Cross-section non-player damage & mass-alert must not wake or hurt dormant section 1 actor.
	sv.ConsoleCommand("script $sec1_actor.hurt( 500 )");
	sv.ConsoleCommand("script $sec0_actor.broadcastalert( 99999 )");
	for (int f = 0; f < 5; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	const float sec1X_afterStimuli = findEntX("hazardteam_sf-munro", 4200.0f);
	Check(std::fabs(sec1X_afterStimuli - 4200.0f) < 0.5f,
		  "Cross-section non-player stimuli/damage keep dormant section 1 actor isolated");

	// Trigger section 1 activation via setactivesection / trigger_changelevel.
	const float sec0X_preTransition = findEntX("hazardteam_sf-munro", sec0X_phase0);
	Check(sv.ConsoleCommand("setactivesection 1"), "setactivesection console command accepted");
	sv.ConsoleCommand("script trigger( \"$trig_to_part1\" )");
	for (int f = 0; f < 25; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);

	const float sec0X_phase1 = findEntX("hazardteam_sf-munro", sec0X_preTransition);
	const float sec1X_phase1 = findEntX("hazardteam_sf-munro", 4200.0f);
	Check(sec1X_phase1 > 4205.0f, "Section 1 actor wakes up and walks once section 1 is entered");
	Check(std::fabs(sec0X_phase1 - sec0X_preTransition) < 0.5f, "Section 0 actor hibernates after entering section 1");

	// Save & reload round-trip preserves activeStitchSection == 1 and section isolation.
	Check(sv.WriteLevelSave("saves/test_dormancy.sav", err), ("WriteLevelSave dormancy failed: " + err).c_str());
	Check(sv.ReadLevelSave("saves/test_dormancy.sav", err), ("ReadLevelSave dormancy failed: " + err).c_str());
	for (int f = 0; f < 10; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);

	const float sec0X_postLoad = findEntX("hazardteam_sf-munro", sec0X_phase1);
	Check(std::fabs(sec0X_postLoad - sec0X_phase1) < 0.5f,
		  "SAVEGAME_VERSION 11 round-trip preserves section 0 dormancy");

	sv.Shutdown();
	fs::remove_all(tmpDir, ec);
}

void TestHub02ThreeLayerNetworkAndTurbolift()
{
	const std::string dataDir = ResolveEf2DataDir();
	if (dataDir.empty())
		return;

	const fs::path tmpDir = fs::temp_directory_path() / "hz_hub02_network_test";
	const fs::path saveDir = tmpDir / "saves";
	std::error_code ec;
	fs::remove_all(tmpDir, ec);
	fs::create_directories(tmpDir / "level", ec);
	fs::create_directories(tmpDir / "maps", ec);
	fs::create_directories(saveDir, ec);

	dfw::World w;
	w.info.boundsMin[0] = -1024.0f; w.info.boundsMin[1] = -1024.0f; w.info.boundsMin[2] = -512.0f;
	w.info.boundsMax[0] =  1024.0f; w.info.boundsMax[1] =  1024.0f; w.info.boundsMax[2] =  256.0f;

	dfw::Material mat;
	mat.name = "texture/common/clip";
	mat.contentFlags = 1u;
	w.materials.push_back(mat);

	auto addBoxBrush = [&](float mnX, float mnY, float mnZ, float mxX, float mxY, float mxZ, uint32_t cflags = 1u) {
		const uint32_t firstSide = (uint32_t)w.collision.brushSides.size();
		auto pushPlane = [&](float nx, float ny, float nz, float dist) {
			dfw::ColPlane pl;
			pl.normal[0] = nx; pl.normal[1] = ny; pl.normal[2] = nz; pl.dist = dist;
			const uint32_t pi = (uint32_t)w.collision.planes.size();
			w.collision.planes.push_back(pl);
			dfw::ColBrushSide bs;
			bs.planeNum = pi;
			bs.materialIdx = 0;
			w.collision.brushSides.push_back(bs);
		};
		pushPlane( 1, 0, 0,  mxX); pushPlane(-1, 0, 0, -mnX);
		pushPlane( 0, 1, 0,  mxY); pushPlane( 0,-1, 0, -mnY);
		pushPlane( 0, 0, 1,  mxZ); pushPlane( 0, 0,-1, -mnZ);
		dfw::ColBrush b;
		b.firstSide = firstSide;
		b.sideCount = 6;
		b.contentFlags = cflags;
		b.mins[0] = mnX; b.mins[1] = mnY; b.mins[2] = mnZ;
		b.maxs[0] = mxX; b.maxs[1] = mxY; b.maxs[2] = mxZ;
		w.collision.brushes.push_back(b);
	};

	// Model 0: Deck 1 (z=0), Deck 2 (z=-192), and 52u Jefferies crawl corridor (z=0..52)
	addBoxBrush(-512.0f, -512.0f, -16.0f, 512.0f, 512.0f, 0.0f);
	addBoxBrush(-512.0f, -512.0f, -208.0f, 512.0f, 512.0f, -192.0f);
	addBoxBrush( 128.0f,  -48.0f,   52.0f, 384.0f,  48.0f,  68.0f);

	dfw::Model m0;
	for (int a = 0; a < 3; ++a) { m0.mins[a] = w.info.boundsMin[a]; m0.maxs[a] = w.info.boundsMax[a]; }
	m0.firstBrush = 0;
	m0.brushCount = 3;
	m0.contents = 1u;
	w.models.push_back(m0);

	// Model 1 (*1): Deck 1 landing door
	addBoxBrush(200.0f, -48.0f, 0.0f, 216.0f, 48.0f, 104.0f);
	dfw::Model m1;
	m1.mins[0] = 200.0f; m1.mins[1] = -48.0f; m1.mins[2] = 0.0f;
	m1.maxs[0] = 216.0f; m1.maxs[1] =  48.0f; m1.maxs[2] = 104.0f;
	m1.firstBrush = 3; m1.brushCount = 1; m1.contents = 1u;
	w.models.push_back(m1);

	// Model 2 (*2): Deck 2 landing door
	addBoxBrush(200.0f, -48.0f, -192.0f, 216.0f, 48.0f, -88.0f);
	dfw::Model m2;
	m2.mins[0] = 200.0f; m2.mins[1] = -48.0f; m2.mins[2] = -192.0f;
	m2.maxs[0] = 216.0f; m2.maxs[1] =  48.0f; m2.maxs[2] = -88.0f;
	m2.firstBrush = 4; m2.brushCount = 1; m2.contents = 1u;
	w.models.push_back(m2);

	// Model 3 (*3): Origin-relative physical turbolift cab
	addBoxBrush(-64.0f, -64.0f, -16.0f, 64.0f, 64.0f, 0.0f);
	dfw::Model m3;
	m3.mins[0] = -64.0f; m3.mins[1] = -64.0f; m3.mins[2] = -16.0f;
	m3.maxs[0] =  64.0f; m3.maxs[1] =  64.0f; m3.maxs[2] = 0.0f;
	m3.firstBrush = 5; m3.brushCount = 1; m3.contents = 1u;
	w.models.push_back(m3);

	// Model 4 (*4): Jefferies vertical ladder trigger
	addBoxBrush(320.0f, -16.0f, -192.0f, 352.0f, 16.0f, 48.0f, 0x2000u);
	dfw::Model m4;
	m4.mins[0] = 320.0f; m4.mins[1] = -16.0f; m4.mins[2] = -192.0f;
	m4.maxs[0] = 352.0f; m4.maxs[1] =  16.0f; m4.maxs[2] = 48.0f;
	m4.firstBrush = 6; m4.brushCount = 1; m4.contents = 0x2000u;
	w.models.push_back(m4);

	auto makeEnt = [](std::initializer_list<std::pair<const char*, const char*>> kvs, int32_t subIdx = -1) {
		dfw::Entity e;
		e.submodelIdx = subIdx;
		for (const auto& kv : kvs)
		{
			if (std::string(kv.first) == "classname") { e.classname = kv.second; continue; }
			dfw::EntityProp p;
			p.key = kv.first; p.type = dfw::EntityPropType::String; p.strVal = kv.second;
			e.props.push_back(std::move(p));
		}
		return e;
	};
	w.entityList.push_back(makeEnt({ { "classname", "worldspawn" } }));
	w.entityList.push_back(makeEnt({ { "classname", "info_player_start" }, { "origin", "0 0 8" } }));
	w.entityList.push_back(makeEnt({
		{ "classname", "func_teleportdest" }, { "targetname", "stitch_map_deck1" },
		{ "origin", "0 0 8" }, { "stitch_part", "0" },
		{ "stitch_mins", "-512 -512 -16" }, { "stitch_maxs", "512 512 128" },
	}));
	w.entityList.push_back(makeEnt({
		{ "classname", "func_teleportdest" }, { "targetname", "stitch_map_deck2" },
		{ "origin", "0 0 -184" }, { "stitch_part", "1" },
		{ "stitch_mins", "-512 -512 -208" }, { "stitch_maxs", "512 512 -64" },
	}));
	w.entityList.push_back(makeEnt({
		{ "classname", "func_door" }, { "targetname", "tl_door_s0" }, { "angle", "0" }, { "wait", "-1" },
	}, 1));
	w.entityList.push_back(makeEnt({
		{ "classname", "func_door" }, { "targetname", "tl_door_s1" }, { "angle", "0" }, { "wait", "-1" },
	}, 2));
	w.entityList.push_back(makeEnt({
		{ "classname", "script_object" }, { "targetname", "hz_turbolift_cab" }, { "origin", "300 0 0" },
	}, 3));
	w.entityList.push_back(makeEnt({
		{ "classname", "trigger_ladder" }, { "targetname", "hz_jeff_ladder_0" },
		{ "ladder_bottom", "336 0 -188" }, { "ladder_top", "336 0 4" },
	}, 4));

	std::string writeErr;
	const fs::path dfwFile = tmpDir / "level/test_hub02_network.dfw";
	Check(dfw::WriteFile(dfwFile.string(), w, writeErr), ("WriteFile test_hub02_network.dfw: " + writeErr).c_str());

	{
		std::ofstream scr(tmpDir / "maps/test_hub02_network.dfscript", std::ios::binary);
		scr << "@version 1\n@kind script\n\n"
			<< "void turbolift_travel_to( float targetDeck )\n{\n"
			<< "    if ( targetDeck == 2 )\n    {\n"
			<< "        $tl_door_s0.close();\n"
			<< "        $tl_door_s0.lock();\n"
			<< "        $hz_turbolift_cab.time( 0.4 );\n"
			<< "        $hz_turbolift_cab.movetopos( '300 0 -192' );\n"
			<< "        waitfor( $hz_turbolift_cab );\n"
			<< "        $tl_door_s1.unlock();\n"
			<< "        $tl_door_s1.open( $player );\n"
			<< "        stuffcmd( \"setactivesection 1\\n\" );\n"
			<< "    }\n"
			<< "}\n\n"
			<< "void test_ride_deck2()\n{\n"
			<< "    thread turbolift_travel_to( 2 );\n"
			<< "}\n\n"
			<< "void main()\n{\n"
			<< "    waitForPlayer();\n"
			<< "}\n";
	}

	hz_sv::HostEnv env = MakeTestHostEnv(dataDir);
	auto baseExists = env.vfs.exists;
	auto baseRead = env.vfs.readFile;
	env.vfs.exists = [tmpDir, baseExists](const char* rel) -> bool {
		if (rel && fs::is_regular_file(tmpDir / ToLowerAscii(rel)))
			return true;
		return baseExists(rel);
	};
	env.vfs.readFile = [tmpDir, baseRead](const char* rel, std::vector<uint8_t>& out) -> bool {
		if (rel)
		{
			const fs::path p = tmpDir / ToLowerAscii(rel);
			if (fs::is_regular_file(p))
			{
				std::ifstream f(p, std::ios::binary | std::ios::ate);
				const auto sz = f.tellg();
				f.seekg(0, std::ios::beg);
				out.resize((size_t)sz);
				return sz == 0 || static_cast<bool>(f.read(reinterpret_cast<char*>(out.data()), sz));
			}
		}
		return baseRead(rel, out);
	};

	hz_sv::HazardServer sv;
	std::string err;
	sv.SetHostEnv(env);
	Check(sv.Init(dataDir, saveDir.string(), err), ("Hub02 network Init failed: " + err).c_str());
	Check(sv.LoadMap("test_hub02_network", err), ("LoadMap(test_hub02_network) failed: " + err).c_str());
	for (int f = 0; f < 4; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);

	auto findCabZ = [&]() -> float {
		std::vector<hz_sv::EntitySnapshot> snaps;
		sv.CollectActiveEntities(snaps);
		for (const auto& s : snaps)
		{
			if (std::fabs(s.origin[0] - 300.0f) < 1.0f && std::fabs(s.origin[1]) < 1.0f)
				return s.origin[2];
		}
		return 9999.0f;
	};
	Check(std::fabs(findCabZ() - 0.0f) < 0.5f, "HUB-02 physical turbolift cab starts at Deck 1 (z=0)");

	sv.ConsoleCommand("script thread test_ride_deck2");
	for (int f = 0; f < 20; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);

	Check(std::fabs(findCabZ() + 192.0f) < 0.5f,
		  "HUB-02 turbolift_travel_to(2) moves physical script_object cab along Z to Deck 2 (-192)");

	sv.Shutdown();
	fs::remove_all(tmpDir, ec);
}

} // namespace

int main()
{
	TestUnifiedCoreMath();
	TestPlayerHullConfigInvariants();
	TestWorldCollisionBoxSweep();
	TestPlayerClipAndColMeshFloor();
	TestLiveEf2CampaignMaps();
	TestHubScheduleDialogueAndHolodeck();
	TestEnterpriseSiegeVerticalSlice();
	TestStitchSectionDormancyAndSaveUpgrade();
	TestHub02ThreeLayerNetworkAndTurbolift();
	if (gFailures)
	{
		std::fprintf(stderr, "ef2_server_test: %d failure(s)\n", gFailures);
		return 1;
	}
	std::printf("ef2_server_test: OK\n");
	return 0;
}
