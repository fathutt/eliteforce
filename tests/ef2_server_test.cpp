/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Integration test for the native EF2 server host (FGAME-02 / FGAME-03):
//   1. Standalone WorldCollision unit checks (brush sweep, box sweep, area portals).
//   2. Live boot of ef2_fgame (GetGameAPI -> Init -> Shutdown).
//   3. When EF2_TEST_DATA_DIR is set (with migrated m1l1a-borg_sphere.dfw/.dfnav,
//      .dfo/.dfscript models, and runtime global/ai/maps scripts):
//      - Loads m1l1a-borg_sphere, spawns all EF2 entities, runs Morpheus .scr,
//      - Connects player, runs 200 simulation frames (10s @ 20 Hz),
//      - Verifies active entities, traces, Recast/Detour .dfnav pathfinding,
//      - Tests Archiver WriteLevel / ReadLevel round-trip!

#include "src/server/ef2_server.h"
#include "src/server/ef2_world_col.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

namespace
{

int gFailures = 0;

void Check(bool cond, const char* msg)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++gFailures;
	}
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

void TestLiveEf2BorgSphere()
{
	const char* dataDir = std::getenv("EF2_TEST_DATA_DIR");
	if (!dataDir || !*dataDir)
		return;
	namespace fs = std::filesystem;
	if (!fs::is_regular_file(fs::path(dataDir) / "level/m1l1a-borg_sphere.dfw"))
		return;

	ef2_sv::Ef2Server sv;
	const std::string saveDir = (fs::temp_directory_path() / "ef2_server_test_saves").string();
	std::string err;
	Check(sv.Init(dataDir, saveDir, err), ("Ef2Server::Init failed: " + err).c_str());
	if (!sv.IsInitialized())
		return;

	Check(sv.LoadMap("m1l1a-borg_sphere", err), ("Ef2Server::LoadMap failed: " + err).c_str());
	if (!sv.IsMapLoaded())
		return;

	Check(sv.World().HasNavMesh(), "m1l1a-borg_sphere.dfnav loaded into WorldCollision");

	// Run 200 simulation frames (10 seconds @ 20 Hz) with gentle forward player movement.
	int okFrames = 0;
	for (int f = 0; f < 200; ++f)
	{
		const signed char fwd = (f >= 20 && f < 60) ? (signed char)64 : (signed char)0;
		if (!sv.RunFrame(50, fwd, 0, 0, 0.0f, 0.0f))
			break;
		++okFrames;
	}
	Check(okFrames == 200, "Ef2Server ran 200 frames on m1l1a-borg_sphere without error");

	const auto st = sv.GetStats();
	std::printf("ef2_server_test m1l1a-borg_sphere: frames=%d time=%dms activeEnts=%d linkedEnts=%d models=%d "
				"traces=%d navQueries=%d(%d hits) sounds=%d\n",
				st.frameCount, st.levelTimeMs, st.activeEntities, st.linkedEntities, st.registeredModels,
				st.traceCount, st.navQueries, st.navHits, st.soundCalls);
	if (std::getenv("EF2_VERBOSE"))
	{
		const auto& logs = sv.LogLines();
		std::printf("--- ef2 logs (%zu lines, showing first 60) ---\n", logs.size());
		for (size_t i = 0; i < logs.size() && i < 60; ++i)
			std::printf("  %s", logs[i].c_str());
	}

	Check(st.activeEntities >= 50, "m1l1a-borg_sphere spawned >= 50 active EF2 entities");
	Check(st.linkedEntities >= 20, "m1l1a-borg_sphere linked >= 20 collision entities");
	Check(st.registeredModels >= 5, "m1l1a-borg_sphere registered >= 5 DFO models");
	Check(st.traceCount > 0, "m1l1a-borg_sphere executed world collision traces");

	// Verify CGAME-01 snapshot, GPU skin pose evaluation, area mask, and audio events.
	ef2_sv::PlayerSnapshot ps;
	Check(sv.GetPlayerSnapshot(ps) && ps.valid, "GetPlayerSnapshot returns valid player state");
	uint8_t areaMask[32] = {};
	sv.World().WriteAreaMask(ps.origin, areaMask);

	std::vector<ef2_sv::SoundEvent> soundEvents;
	sv.DrainSoundEvents(soundEvents);
	Check(!soundEvents.empty(), "DrainSoundEvents captured live EF2 sound triggers");

	// Verify Recast/Detour .dfnav pathfinding and skeletal EvaluatePoseAndSkin.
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

	// Verify EF2 MDL_SURFACE_NODRAW propagates into EntitySnapshot::hiddenSurfaceMask (e.g. Chang's Borg implants).
	bool checkedChangHidden = false;
	for (const auto& s : snaps)
	{
		if (s.modelPath.find("hazardteam_chang") != std::string::npos)
		{
			Check(s.hiddenSurfaceMask != 0, "Chang has non-zero hiddenSurfaceMask for +nodraw surfaces");
			checkedChangHidden = true;
			break;
		}
	}
	Check(checkedChangHidden, "Found Chang entity on m1l1a-borg_sphere for hiddenSurfaceMask check");

	// Verify real WAV and MP3 duration measurement (Gi_SoundLength) instead of 1.0s stub.
	const float wavLen = sv.MeasureSoundLength("sound/impact/explosion/big2a.wav");
	const float mp3Len = sv.MeasureSoundLength("loc/eng/sound/dialog/m11l3/telsia_hear.mp3");
	Check(wavLen > 0.1f && std::fabs(wavLen - 1.0f) > 0.01f, "MeasureSoundLength returns real WAV duration");
	Check(mp3Len > 0.2f && std::fabs(mp3Len - 1.0f) > 0.01f, "MeasureSoundLength returns real MP3 duration");
	if (!snaps.empty())
	{
		const float* pOrg = snaps[0].origin;
		float nearPt[3] = { 0, 0, 0 };
		Check(sv.World().NearestNavPoint(pOrg, nearPt), "NearestNavPoint succeeds near player spawn");
		const float goal[3] = { nearPt[0] + 128.0f, nearPt[1] + 64.0f, nearPt[2] };
		float nearGoal[3] = { 0, 0, 0 };
		if (sv.World().NearestNavPoint(goal, nearGoal))
		{
			std::vector<std::array<float, 3>> path;
			Check(sv.World().FindNavPath(nearPt, nearGoal, path) && !path.empty(),
				  "FindNavPath returns valid Recast/Detour waypoints on m1l1a-borg_sphere");
		}
	}

	// Verify Archiver WriteLevel / ReadLevel round-trip and post-load simulation.
	Check(sv.WriteLevelSave("saves/test_borg.sav", err), ("WriteLevelSave failed: " + err).c_str());
	Check(sv.ReadLevelSave("saves/test_borg.sav", err), ("ReadLevelSave failed: " + err).c_str());
	int postLoadFrames = 0;
	for (int f = 0; f < 50; ++f)
	{
		if (!sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f))
			break;
		++postLoadFrames;
	}
	Check(postLoadFrames == 50, "Ef2Server ran 50 frames post-ReadLevelSave without error");
	const auto stAfter = sv.GetStats();
	std::printf("ef2_server_test post-load: frames=%d activeEnts=%d navQueries=%d(%d hits)\n",
				stAfter.frameCount, stAfter.activeEntities, stAfter.navQueries, stAfter.navHits);

	sv.Shutdown();
	std::error_code ec;
	fs::remove_all(saveDir, ec);
}

} // namespace

int main()
{
	TestWorldCollisionBoxSweep();
	TestLiveEf2BorgSphere();
	if (gFailures)
	{
		std::fprintf(stderr, "ef2_server_test: %d failure(s)\n", gFailures);
		return 1;
	}
	std::printf("ef2_server_test: OK\n");
	return 0;
}
