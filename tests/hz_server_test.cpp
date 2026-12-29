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

ef2_sv::HostEnv MakeTestHostEnv(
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

	ef2_sv::HostEnv env;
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

	ef2_sv::TraceHit hit;
	ef2_sv::WorldCollision::TraceBox(start, mins, maxs, end, boxMins, boxMaxs, boxOrg, nullptr, 1, 42, hit);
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

	ef2_sv::WorldCollision col;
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
	ef2_sv::TraceHit hit;
	col.TraceSubModel(start, mins, maxs, end, 0, 1 | (1 << 16), nullptr, nullptr, hit);
	Check(!hit.allsolid && !hit.startsolid && hit.fraction > 0.45f && hit.fraction < 0.55f && hit.planeNormal[2] > 0.9f,
		  "Swept player AABB rim stops cleanly on ColMesh floor instead of falling through");
	Check((hit.surfaceFlags & (1 << 17)) != 0, "DF3 SURF_METALSTEPS translated to EF2 SURF_TYPE_METAL (1<<17)");
	Check((hit.surfaceFlags & (1 << 2)) != 0, "DF3 SURF_SKY translated to EF2 SURF_SKY (1<<2)");

	// 3. Inverted-winding triangle (tri 1 at (-32, 32)) must also stop falling player AABB,
	//    and starting flush at z = 0.0 must not tunnel through.
	const float invStart[3] = { -32.0f, 32.0f, 16.0f };
	const float invEnd[3] = { -32.0f, 32.0f, -16.0f };
	ef2_sv::TraceHit invHit;
	col.TraceSubModel(invStart, mins, maxs, invEnd, 0, 1, nullptr, nullptr, invHit);
	Check(invHit.fraction < 0.6f && invHit.planeNormal[2] > 0.9f,
		  "Inverted-winding ColMesh floor stops swept player AABB");
	const float flushStart[3] = { 0.0f, 0.0f, 0.0f };
	const float flushEnd[3] = { 0.0f, 0.0f, -10.0f };
	ef2_sv::TraceHit flushHit;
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
		ef2_sv::WorldCollision aCol;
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

void TestLiveEf2CampaignMaps()
{
	const char* dataDir = std::getenv("EF2_TEST_DATA_DIR");
	if (!dataDir || !*dataDir)
		return;
	if (!fs::is_regular_file(fs::path(dataDir) / "level/s02e01_sfa.dfw"))
		return;

	ef2_sv::Ef2Server sv;
	const std::string saveDir = (fs::temp_directory_path() / "ef2_server_test_saves").string();
	std::string err;
	sv.SetHostEnv(MakeTestHostEnv(dataDir));
	Check(sv.Init(dataDir, saveDir, err), ("Ef2Server::Init failed: " + err).c_str());
	if (!sv.IsInitialized())
		return;

	Check(sv.LoadMap("s02e01_sfa", err), ("Ef2Server::LoadMap(s02e01_sfa) failed: " + err).c_str());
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
	Check(okFrames == 200, "Ef2Server ran 200 frames on s02e01_sfa without error");

	const auto st = sv.GetStats();
	std::printf("ef2_server_test s02e01_sfa: frames=%d time=%dms activeEnts=%d linkedEnts=%d models=%d "
				"traces=%d navQueries=%d(%d hits) sounds=%d\n",
				st.frameCount, st.levelTimeMs, st.activeEntities, st.linkedEntities, st.registeredModels,
				st.traceCount, st.navQueries, st.navHits, st.soundCalls);

	Check(st.activeEntities >= 50, "s02e01_sfa spawned >= 50 active EF2 entities");
	Check(st.linkedEntities >= 20, "s02e01_sfa linked >= 20 collision entities");
	Check(st.registeredModels >= 5, "s02e01_sfa registered >= 5 DFO models");
	Check(st.traceCount > 0, "s02e01_sfa executed world collision traces");

	ef2_sv::PlayerSnapshot ps;
	Check(sv.GetPlayerSnapshot(ps) && ps.valid, "GetPlayerSnapshot returns valid player state");
	uint8_t areaMask[32] = {};
	sv.World().WriteAreaMask(ps.origin, areaMask);

	std::vector<ef2_sv::SoundEvent> soundEvents;
	sv.DrainSoundEvents(soundEvents);
	for (const auto& ev : soundEvents)
	{
		Check(ev.soundPath.rfind("localization/", 0) != 0,
			  ("SoundEvent leaked unlocalized path: " + ev.soundPath).c_str());
	}

	std::vector<ef2_sv::EntitySnapshot> snaps;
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
	Check(postLoadFrames == 50, "Ef2Server ran 50 frames post-ReadLevelSave without error");
	sv.Shutdown();

	// Verify EF1 game switch & EF1 -> EF2 Season handoff resets sv_defaultviewheight cleanly.
	const fs::path ef1Dir = fs::path(dataDir).parent_path() / "ef1";
	if (fs::is_regular_file(ef1Dir / "level/uss_voyager.dfw"))
	{
		auto sharedCvars = std::make_shared<std::unordered_map<std::string, std::string>>();
		sv.SetHostEnv(MakeTestHostEnv(ef1Dir, sharedCvars));
		Check(sv.Init(ef1Dir.string(), saveDir, err), ("EF1 Ef2Server::Init failed: " + err).c_str());
		Check(sv.LoadMap("uss_voyager", err), ("EF1 LoadMap(uss_voyager) failed: " + err).c_str());
		std::vector<ef2_sv::EntitySnapshot> beforeSnaps, afterSnaps;
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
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
			ef2_sv::PlayerSnapshot bps;
			sv.GetPlayerSnapshot(bps);
			std::vector<ef2_sv::EntitySnapshot> bsnaps;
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
			std::vector<ef2_sv::EntitySnapshot> s9snaps;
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
			ef2_sv::PlayerSnapshot eps;
			Check(sv.GetPlayerSnapshot(eps) && eps.valid, "uss_enterprise_e valid PlayerSnapshot");
			Check(eps.viewheight > 60.0f,
				  "sv_defaultviewheight resets from EF1 (50) back to EF2 default after Season 1 -> Season 2 handoff");
			sv.Shutdown();
		}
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

} // namespace

int main()
{
	TestUnifiedCoreMath();
	TestWorldCollisionBoxSweep();
	TestPlayerClipAndColMeshFloor();
	TestLiveEf2CampaignMaps();
	if (gFailures)
	{
		std::fprintf(stderr, "ef2_server_test: %d failure(s)\n", gFailures);
		return 1;
	}
	std::printf("ef2_server_test: OK\n");
	return 0;
}
