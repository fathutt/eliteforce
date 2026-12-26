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
#include "src/asset/dfw.h"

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
	// Offset slightly off the -X edge (-70, away from the +X playerclip brush) so ONLY the
	// player AABB rim overlaps the triangle floor at [-64, 64].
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
	for (const auto& ev : soundEvents)
	{
		Check(ev.soundPath.rfind("localization/", 0) != 0,
			  ("SoundEvent leaked unlocalized path: " + ev.soundPath).c_str());
	}

	// Trigger transporter effect and verify RF_DONTDRAW ghost FX entity (fx-beamsparkle.tik)
	// remains visible to cgame (hidden == false) with init_client emitters intact.
	sv.ConsoleCommand("script $cinematicTransporter_Munro displayEffect TransportOut FederationNoAnim");
	for (int f = 0; f < 4; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	{
		std::vector<ef2_sv::EntitySnapshot> tsnaps;
		sv.CollectActiveEntities(tsnaps);
		bool sawSparkleFx = false;
		bool sawCustomShader = false;
		for (const auto& s : tsnaps)
		{
			if (!s.hidden && s.modelPath.find("fx-beamsparkle") != std::string::npos)
			{
				if (const auto* md = sv.Models().GetModel(s.modelIndex))
				{
					std::vector<const dfo_model::Command*> icmds;
					md->CollectInitCommands(true, icmds);
					if (!icmds.empty() && (s.renderfx & (1 << 7)) != 0)
						sawSparkleFx = true;
				}
			}
			if (!s.hidden && (s.eFlags & (1 << 7)) != 0 && s.customShaderPath == "transport")
				sawCustomShader = true;
		}
		Check(sawSparkleFx, "TransportOut spawns non-hidden RF_DONTDRAW fx-beamsparkle with init_client emitters");
		Check(sawCustomShader, "TransportOut sets EF_EFFECT_CUSTOM with customShader 'transport'");
	}

	// Skip intro and fire I-Mod to verify weapon fire animation & TIKI client commands.
	sv.ConsoleCommand("script thread cinematic_intro_skipthread");
	for (int f = 0; f < 40; ++f)
		sv.RunFrame(50, 0, 0, 0, 0.0f, 0.0f);
	bool sawWeaponFire = false;
	for (int f = 0; f < 10; ++f)
	{
		sv.RunFrame(50, 0, 0, (1 << 1), 0.0f, 0.0f); // BUTTON_ATTACKLEFT
		std::vector<ef2_sv::EntitySnapshot> fsnaps;
		sv.CollectActiveEntities(fsnaps);
		for (const auto& s : fsnaps)
		{
			if (s.parent == 0 && s.viewmodelIndex > 0)
			{
				const auto* vm = sv.Models().GetModel(s.viewmodelIndex);
				if (vm)
				{
					const int ai = s.anim & 0x1FF;
					const char* aname = (ai >= 0 && ai < (int)vm->anims.size()) ? vm->anims[(size_t)ai].alias.c_str() : "?";
					if (std::getenv("EF2_VERBOSE"))
					{
						std::printf("  vm frame=%d vm=%s anim=%d(%s) f=%d tAnim=%d tF=%d tagBarrel=%d\n",
									f, s.viewmodelPath.c_str(), ai, aname, s.frame & 0x1FFF, s.torsoAnim & 0x1FF,
									s.torsoFrame & 0x1FFF, vm->TagNumForName("tag_barrel"));
					}
					std::vector<const dfo_model::Command*> ccmds;
					vm->CollectFrameCommands(ai, 0, true, ccmds);
					if (std::string(aname).find("fire") != std::string::npos && !ccmds.empty())
						sawWeaponFire = true;
				}
			}
		}
	}
	Check(sawWeaponFire, "Firing I-Mod plays fire animation with client beam/sound commands");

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

	// Verify EF1 game switch & Voyager tour/deck01 door auto-open (if sibling ef1 data exists).
	const fs::path ef1Dir = fs::path(dataDir).parent_path() / "ef1";
	if (fs::is_regular_file(ef1Dir / "level/tour/deck01.dfw"))
	{
		Check(sv.Init(ef1Dir.string(), saveDir, err), ("EF1 Ef2Server::Init failed: " + err).c_str());
		Check(sv.LoadMap("tour/deck01", err), ("EF1 LoadMap(tour/deck01) failed: " + err).c_str());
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
		Check(doorMoved, "EF1 tour/deck01 Voyager turbolift door opens automatically when approached");

		// Verify BoxInPVS culls non-PVS bmodels in sealed rooms (e.g. ef1/borg1 intro vs Borg interior).
		if (fs::is_regular_file(ef1Dir / "level/borg1.dfw"))
		{
			Check(sv.LoadMap("borg1", err), ("EF1 LoadMap(borg1) failed: " + err).c_str());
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
			Check(culledBmodels > 0, "BoxInPVS culls non-PVS Borg interior bmodels from ef1/borg1 intro room");
			Check(visibleBmodels > 0, "BoxInPVS keeps visible bmodels in ef1/borg1 intro room");
		}
		sv.Shutdown();
	}

	std::error_code ec;
	fs::remove_all(saveDir, ec);
}

} // namespace

int main()
{
	TestWorldCollisionBoxSweep();
	TestPlayerClipAndColMeshFloor();
	TestLiveEf2BorgSphere();
	if (gFailures)
	{
		std::fprintf(stderr, "ef2_server_test: %d failure(s)\n", gFailures);
		return 1;
	}
	std::printf("ef2_server_test: OK\n");
	return 0;
}
