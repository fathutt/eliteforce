/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for CIN-02 upgraded real-time 3D SpaceScene parser, Catmull-Rom
// spline camera, multi-shot montage cues, timed credits, and on-disk scenes.

#include "src/asset/space_cin.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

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

std::string ReadWholeFile(const fs::path& p)
{
	std::ifstream in(p, std::ios::binary);
	if (!in)
		return {};
	std::ostringstream ss;
	ss << in.rdbuf();
	return ss.str();
}

bool AssetExistsForGame(const fs::path& dataRoot, const std::string& game, const std::string& rel)
{
	if (rel.empty())
		return true;
	if (fs::is_regular_file(dataRoot / game / rel))
		return true;
	if (game == "ef1" && fs::is_regular_file(dataRoot / "ef2" / rel))
		return true;
	return false;
}

void TestBasicAndActor()
{
	const char* script =
		"@version 1\n"
		"@kind data\n"
		"cinematic {\n"
		"  id: st_01\n"
		"  title: USS Voyager Patrol\n"
		"  duration_ms: 5000\n"
		"  camera_drift_deg: 0.0\n"
		"  audio: sound/cinematics/st_01.ogg\n"
		"  skydome: model/sky/neb1-stardome.dfo\n"
		"  camera_key_0 {\n"
		"    at_ms: 0\n"
		"    pos: (-200, -100, 40)\n"
		"    look_at: (0, 0, 0)\n"
		"    fov: 58\n"
		"  }\n"
		"  camera_key_1 {\n"
		"    at_ms: 5000\n"
		"    pos: (200, -100, 40)\n"
		"    look_at: (0, 0, 0)\n"
		"    fov: 48\n"
		"  }\n"
		"  actor_0 {\n"
		"    model: model/vehicle/voyager.dfo\n"
		"    start_ms: 0\n"
		"    end_ms: 5000\n"
		"    pos0: (-100, 0, 0)\n"
		"    pos1: (100, 0, 0)\n"
		"    angles0: (0, 0, 0)\n"
		"    angles1: (0, 20, 0)\n"
		"    target_radius: 120\n"
		"  }\n"
		"}\n";

	df3::cin::SpaceScene scene;
	std::string err;
	CHECK(df3::cin::ParseSpaceScene(script, "st_01.dfscript", scene, err));
	CHECK(err.empty());
	CHECK(scene.id == "st_01");
	CHECK(scene.durationMs == 5000);
	CHECK(scene.cameraKeys.size() == 2);

	df3::cin::SpaceCameraEval cam;
	df3::cin::EvaluateSpaceCamera(scene, 2500, cam);
	CHECK(std::fabs(cam.pos[0] - 0.0f) < 0.01f);
	CHECK(std::fabs(cam.pos[1] - (-100.0f)) < 0.01f);
	CHECK(std::fabs(cam.fov - 53.0f) < 0.01f);

	const float dot01 = cam.axis[0][0] * cam.axis[1][0] + cam.axis[0][1] * cam.axis[1][1] + cam.axis[0][2] * cam.axis[1][2];
	const float len0 = std::sqrt(cam.axis[0][0] * cam.axis[0][0] + cam.axis[0][1] * cam.axis[0][1] + cam.axis[0][2] * cam.axis[0][2]);
	CHECK(std::fabs(dot01) < 1e-4f);
	CHECK(std::fabs(len0 - 1.0f) < 1e-4f);

	df3::cin::SpaceActorEval act;
	df3::cin::EvaluateSpaceActor(scene.actors[0], 2500, act);
	CHECK(act.visible);
	CHECK(std::fabs(act.pos[0] - 0.0f) < 0.01f);
	CHECK(std::fabs(act.angles[1] - 10.0f) < 0.01f);

	df3::cin::EvaluateSpaceActor(scene.actors[0], 6000, act);
	CHECK(!act.visible);

	df3::cin::SpaceScene bad;
	CHECK(!df3::cin::ParseSpaceScene("@version 1\n@kind data\ncinematic { duration_ms: 1000 }\n", "bad", bad, err));
	CHECK(!err.empty());
}

void TestCatmullRomAndMontageCues()
{
	const char* script =
		"@version 1\n"
		"@kind data\n"
		"cinematic {\n"
		"  id: montage_test\n"
		"  duration_ms: 10000\n"
		"  camera_drift_deg: 0.20\n"
		"  camera_spline: yes\n"
		"  skydome: model/sky/neb1-stardome.dfo\n"
		"  shot_0 {\n"
		"    id: a\n"
		"    start_ms: 0\n"
		"    end_ms: 5000\n"
		"    skydome: model/sky/neb1-stardome.dfo\n"
		"    caption: \"Shot A\"\n"
		"  }\n"
		"  shot_1 {\n"
		"    id: b\n"
		"    start_ms: 5000\n"
		"    end_ms: 10000\n"
		"    skydome: model/sky/sky_earth-high.dfo\n"
		"    caption: \"Shot B\"\n"
		"  }\n"
		"  camera_key_0 {\n"
		"    at_ms: 0\n"
		"    pos: (0, 0, 0)\n"
		"    look_at: (100, 0, 0)\n"
		"    fov: 60\n"
		"  }\n"
		"  camera_key_1 {\n"
		"    at_ms: 2500\n"
		"    pos: (100, 100, 0)\n"
		"    look_at: (100, 0, 0)\n"
		"    fov: 52\n"
		"  }\n"
		"  camera_key_2 {\n"
		"    at_ms: 4900\n"
		"    pos: (200, 0, 0)\n"
		"    look_at: (100, 0, 0)\n"
		"    fov: 48\n"
		"  }\n"
		"  camera_key_3 {\n"
		"    at_ms: 5000\n"
		"    cut: yes\n"
		"    pos: (-500, 0, 50)\n"
		"    look_at: (0, 0, 0)\n"
		"    fov: 56\n"
		"  }\n"
		"  camera_key_4 {\n"
		"    at_ms: 10000\n"
		"    pos: (-300, 0, 50)\n"
		"    look_at: (0, 0, 0)\n"
		"    fov: 46\n"
		"  }\n"
		"  voice_0 {\n"
		"    at_ms: 0\n"
		"    end_ms: 4000\n"
		"    audio: sound/recap/captainslog1.mp3\n"
		"    speaker: \"JANEWAY\"\n"
		"    text: \"Log 1\"\n"
		"  }\n"
		"  voice_1 {\n"
		"    at_ms: 5200\n"
		"    end_ms: 9000\n"
		"    audio: sound/recap/theforge.mp3\n"
		"    speaker: \"TUVOK\"\n"
		"    text: \"Forge\"\n"
		"  }\n"
		"  credit_0 {\n"
		"    start_ms: 500\n"
		"    end_ms: 4500\n"
		"    role: \"STARRING\"\n"
		"    title: \"MUNRO\"\n"
		"    subtitle: \"HAZARD TEAM\"\n"
		"    style: starring\n"
		"    align: bottom-left\n"
		"  }\n"
		"}\n";

	df3::cin::SpaceScene sc;
	std::string err;
	CHECK(df3::cin::ParseSpaceScene(script, "montage_test.dfscript", sc, err));
	CHECK(sc.shots.size() == 2);
	CHECK(sc.voiceCues.size() == 2);
	CHECK(sc.credits.size() == 1);

	// Curved spline at t=1250 should arch outward (> 50 on Y) due to Catmull-Rom pull toward key_2.
	df3::cin::SpaceCameraEval cMid;
	df3::cin::EvaluateSpaceCamera(sc, 1250, cMid);
	CHECK(cMid.pos[0] > 40.0f && cMid.pos[0] < 60.0f);
	CHECK(cMid.pos[1] > 55.0f);
	// Orthonormal even with cameraDriftDeg > 0.
	const float dot01 = cMid.axis[0][0] * cMid.axis[1][0] + cMid.axis[0][1] * cMid.axis[1][1] + cMid.axis[0][2] * cMid.axis[1][2];
	CHECK(std::fabs(dot01) < 1e-4f);

	// Hard cut at 5000ms must jump cleanly to (-500, 0, 50) without spline bleed from (200, 0, 0).
	df3::cin::SpaceCameraEval cCut;
	df3::cin::EvaluateSpaceCamera(sc, 5000, cCut);
	CHECK(std::fabs(cCut.pos[0] - (-500.0f)) < 0.01f);
	CHECK(std::fabs(cCut.pos[2] - 50.0f) < 0.01f);

	const df3::cin::SpaceShot* sh = df3::cin::EvaluateSpaceShot(sc, 6000);
	CHECK(sh != nullptr && sh->id == "b");

	std::vector<df3::cin::SpaceCreditEval> creds;
	df3::cin::EvaluateSpaceCredits(sc, 2000, creds);
	CHECK(creds.size() == 1 && std::fabs(creds[0].opacity - 1.0f) < 1e-4f);
	df3::cin::EvaluateSpaceCredits(sc, 6000, creds);
	CHECK(creds.empty());

	std::vector<const df3::cin::SpaceVoiceCue*> fired;
	df3::cin::CollectTriggeredVoiceCues(sc, 0, 100, fired);
	CHECK(fired.size() == 1 && fired[0]->speaker == "JANEWAY");
	df3::cin::CollectTriggeredVoiceCues(sc, 100, 5300, fired);
	CHECK(fired.size() == 1 && fired[0]->speaker == "TUVOK");
	const df3::cin::SpaceVoiceCue* sub = df3::cin::EvaluateActiveSubtitleCue(sc, 6000);
	CHECK(sub != nullptr && sub->text == "Forge");
}

void TestSpaceBattleChoreography()
{
	const char* script =
		"@version 1\n"
		"@kind data\n"
		"cinematic {\n"
		"  id: battle_test\n"
		"  duration_ms: 8000\n"
		"  camera_drift_deg: 0.0\n"
		"  shot_0 {\n"
		"    id: engage\n"
		"    start_ms: 0\n"
		"    end_ms: 8000\n"
		"    key_dir: (0.8, -0.4, 0.44)\n"
		"    key_color: (1.5, 1.3, 1.1)\n"
		"    fill_color: (0.2, 0.3, 0.5)\n"
		"    rim_color: (0.4, 0.7, 1.0)\n"
		"  }\n"
		"  camera_key_0 {\n"
		"    at_ms: 0\n"
		"    pos: (-200, -150, 60)\n"
		"    look_at: (0, 0, 0)\n"
		"    fov: 54\n"
		"    mode: track_pair\n"
		"    target_actor: hero\n"
		"    secondary_actor: enemy\n"
		"    dof_actor: hero\n"
		"    dof_aperture: 2.0\n"
		"  }\n"
		"  camera_key_1 {\n"
		"    at_ms: 4000\n"
		"    cut: yes\n"
		"    pos: (0, 0, 0)\n"
		"    look_at: (100, 0, 0)\n"
		"    fov: 58\n"
		"    mode: attach\n"
		"    target_actor: hero\n"
		"    local_offset: (-60, 35, 20)\n"
		"  }\n"
		"  actor_0 {\n"
		"    id: hero\n"
		"    model: model/vehicle/enterprise.dfo\n"
		"    start_ms: 0\n"
		"    end_ms: 8000\n"
		"    auto_bank: yes\n"
		"    bank_scale: 1.5\n"
		"    max_bank_deg: 50\n"
		"    thrusters: yes\n"
		"    thruster_style: 1\n"
		"    path_0 {\n"
		"      at_ms: 0\n"
		"      pos: (0, 0, 0)\n"
		"      throttle: 0.8\n"
		"    }\n"
		"    path_1 {\n"
		"      at_ms: 2000\n"
		"      pos: (200, 0, 10)\n"
		"      throttle: 1.2\n"
		"    }\n"
		"    path_2 {\n"
		"      at_ms: 4000\n"
		"      pos: (300, 180, 20)\n"
		"      throttle: 1.5\n"
		"    }\n"
		"    path_3 {\n"
		"      at_ms: 8000\n"
		"      pos: (200, 420, 30)\n"
		"      throttle: 1.0\n"
		"    }\n"
		"  }\n"
		"  actor_1 {\n"
		"    id: enemy\n"
		"    model: model/vehicle/borg_sphere.dfo\n"
		"    start_ms: 0\n"
		"    end_ms: 8000\n"
		"    pos0: (400, 100, 0)\n"
		"    pos1: (400, 100, 0)\n"
		"  }\n"
		"  beam_0 {\n"
		"    start_ms: 1000\n"
		"    end_ms: 3000\n"
		"    from_actor: hero\n"
		"    from_tag: tag_phaser_array\n"
		"    to_actor: enemy\n"
		"    to_offset: (-30, 0, 10)\n"
		"    to_offset1: (30, 0, -10)\n"
		"    color: (1.0, 0.55, 0.14)\n"
		"    radius: 4.5\n"
		"  }\n"
		"  torpedo_0 {\n"
		"    start_ms: 2000\n"
		"    end_ms: 3500\n"
		"    impact_duration_ms: 800\n"
		"    from_actor: hero\n"
		"    from_tag: tag_torpedo_fore\n"
		"    to_actor: enemy\n"
		"    arc_height: 45\n"
		"    color: (1.0, 0.35, 0.10)\n"
		"  }\n"
		"  shield_hit_0 {\n"
		"    actor: enemy\n"
		"    at_ms: 3500\n"
		"    duration_ms: 900\n"
		"    hit_local: (-1, 0, 0)\n"
		"    color: (0.2, 1.0, 0.4)\n"
		"  }\n"
		"}\n";

	df3::cin::SpaceScene sc;
	std::string err;
	CHECK(df3::cin::ParseSpaceScene(script, "battle_test.dfscript", sc, err));
	CHECK(df3::cin::FindSpaceActorIndex(sc, "hero") == 0);
	CHECK(df3::cin::FindSpaceActorIndex(sc, "enemy") == 1);
	CHECK(sc.torpedoes.size() == 1);
	CHECK(sc.shieldHits.size() == 1);
	CHECK(sc.beams.size() == 1 && sc.beams[0].hasSweep);

	// Ship spline auto-banking during curved left turn (t=2500ms) produces non-zero roll + throttle > 1.0.
	df3::cin::SpaceActorEval heroTurn;
	df3::cin::EvaluateSpaceActor(sc.actors[0], 2500, heroTurn);
	CHECK(heroTurn.visible);
	CHECK(std::fabs(heroTurn.angles[2]) > 5.0f && std::fabs(heroTurn.angles[2]) <= 50.0f);
	CHECK(heroTurn.throttle > 1.1f);

	// 3-point space light rig resolves from active shot.
	const df3::cin::SpaceLightRig rig = df3::cin::EvaluateActiveSpaceLightRig(sc, 2500);
	CHECK(rig.enabled && rig.keyColor[0] > 1.4f && rig.rimColor[2] > 0.9f);

	// Camera track_pair + rack focus DoF on hero.
	std::vector<df3::cin::SpaceActorEval> evals(2);
	df3::cin::EvaluateSpaceActor(sc.actors[0], 2000, evals[0]);
	df3::cin::EvaluateSpaceActor(sc.actors[1], 2000, evals[1]);
	df3::cin::SpaceCameraEval camPair;
	df3::cin::EvaluateSpaceCameraWithActors(sc, 2000, evals, camPair);
	CHECK(camPair.dofEnable && camPair.dofFocusDist > 100.0f && camPair.dofAperture > 1.5f);

	// Attach camera follows hero position + offset at 5000ms.
	df3::cin::EvaluateSpaceActor(sc.actors[0], 5000, evals[0]);
	df3::cin::EvaluateSpaceActor(sc.actors[1], 5000, evals[1]);
	df3::cin::SpaceCameraEval camAttach;
	df3::cin::EvaluateSpaceCameraWithActors(sc, 5000, evals, camAttach);
	const float dx = camAttach.pos[0] - evals[0].pos[0];
	const float dy = camAttach.pos[1] - evals[0].pos[1];
	const float dz = camAttach.pos[2] - evals[0].pos[2];
	const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
	CHECK(dist > 60.0f && dist < 85.0f);

	// Curved torpedo trajectory arcs upward above linear midpoint and impacts cleanly.
	const float fromP[3] = { 0, 0, 0 };
	const float toP[3] = { 200, 0, 0 };
	df3::cin::SpaceTorpedoEval tMid, tImp;
	df3::cin::EvaluateSpaceTorpedo(sc.torpedoes[0], fromP, toP, 2750, tMid);
	CHECK(tMid.flying && !tMid.impacting && tMid.pos[2] > 35.0f);
	df3::cin::EvaluateSpaceTorpedo(sc.torpedoes[0], fromP, toP, 3700, tImp);
	CHECK(!tImp.flying && tImp.impacting && tImp.impactFrac > 0.2f && tImp.impactFrac < 0.3f);

	// Shield hit ripples on impact and decays smoothly to zero.
	df3::cin::SpaceShieldHitEval shEarly, shLate, shDone;
	df3::cin::EvaluateSpaceShieldHit(sc.shieldHits[0], 3550, shEarly);
	df3::cin::EvaluateSpaceShieldHit(sc.shieldHits[0], 4200, shLate);
	df3::cin::EvaluateSpaceShieldHit(sc.shieldHits[0], 4600, shDone);
	CHECK(shEarly.active && shEarly.intensity > 0.7f);
	CHECK(shLate.active && shLate.intensity < shEarly.intensity);
	CHECK(!shDone.active);

	// cin_dumpkey produces valid parseable camera_key snippet.
	const std::string dump = df3::cin::FormatCameraKeySnippet(1234, camPair.pos, camPair.axis, camPair.fov);
	CHECK(dump.find("at_ms: 1234") != std::string::npos && dump.find("look_at:") != std::string::npos);
}

void TestOnDiskCinematics(const fs::path& dataRoot)
{
	if (!fs::is_directory(dataRoot))
		return;

	for (const std::string& game : { std::string("ef1"), std::string("ef2") })
	{
		const fs::path cinDir = dataRoot / game / "cinematics";
		CHECK(fs::is_directory(cinDir));
		int count = 0;
		for (const auto& entry : fs::directory_iterator(cinDir))
		{
			if (entry.path().extension() != ".dfscript")
				continue;
			++count;
			const std::string txt = ReadWholeFile(entry.path());
			df3::cin::SpaceScene sc;
			std::string err;
			const bool ok = df3::cin::ParseSpaceScene(txt.c_str(), entry.path().string().c_str(), sc, err);
			if (!ok)
				std::fprintf(stderr, "Parse error in %s: %s\n", entry.path().string().c_str(), err.c_str());
			CHECK(ok);
			CHECK(AssetExistsForGame(dataRoot, game, sc.audio));
			CHECK(AssetExistsForGame(dataRoot, game, sc.skydome));
			for (const auto& a : sc.actors)
				CHECK(AssetExistsForGame(dataRoot, game, a.model));
			for (const auto& sh : sc.shots)
				CHECK(AssetExistsForGame(dataRoot, game, sh.skydome));
			for (const auto& vc : sc.voiceCues)
				CHECK(AssetExistsForGame(dataRoot, game, vc.audio));
		}
		if (game == "ef1")
			CHECK(count >= 22);
		else
			CHECK(count >= 6);
	}

	// Verify Season 2 "Previously on..." and Opening Credits content.
	{
		const std::string txt = ReadWholeFile(dataRoot / "ef2" / "cinematics" / "previously_on.dfscript");
		df3::cin::SpaceScene prev;
		std::string err;
		CHECK(df3::cin::ParseSpaceScene(txt.c_str(), "previously_on.dfscript", prev, err));
		CHECK(prev.shots.size() >= 4);
		CHECK(prev.voiceCues.size() >= 4);
		CHECK(prev.credits.size() >= 4);
	}
	for (const std::string& game : { std::string("ef1"), std::string("ef2") })
	{
		const std::string txt = ReadWholeFile(dataRoot / game / "cinematics" / "opening_credits.dfscript");
		df3::cin::SpaceScene cred;
		std::string err;
		CHECK(df3::cin::ParseSpaceScene(txt.c_str(), "opening_credits.dfscript", cred, err));
		CHECK(cred.credits.size() >= 6);
		CHECK(!cred.audio.empty());
	}
}

void TestVectorLogoCreditCard()
{
	// UI-05: vector MSDF logo cards (both icon+text cinema cards and icon-only logo cards).
	const char* script =
		"@version 1\n"
		"@kind data\n"
		"cinematic {\n"
		"  id: logo_test\n"
		"  duration_ms: 8000\n"
		"  camera_key_0 {\n"
		"    at_ms: 0\n"
		"    pos: (0, 0, 0)\n"
		"    look_at: (100, 0, 0)\n"
		"    fov: 50\n"
		"  }\n"
		"  credit_0 {\n"
		"    start_ms: 500\n"
		"    end_ms: 3500\n"
		"    icon: icon-title-logo\n"
		"    style: cinema\n"
		"    align: center\n"
		"  }\n"
		"  credit_1 {\n"
		"    start_ms: 4000\n"
		"    end_ms: 7500\n"
		"    role: \"STARRING\"\n"
		"    title: \"ALEX MUNRO\"\n"
		"    icon: icon-starfleet-delta\n"
		"    style: cinema\n"
		"    align: bottom-left\n"
		"  }\n"
		"}\n";

	df3::cin::SpaceScene sc;
	std::string err;
	CHECK(df3::cin::ParseSpaceScene(script, "logo_test.dfscript", sc, err));
	CHECK(sc.credits.size() == 2);
	if (sc.credits.size() == 2)
	{
		CHECK(sc.credits[0].icon == "icon-title-logo");
		CHECK(sc.credits[0].style == "cinema");
		CHECK(sc.credits[0].title.empty());
		CHECK(sc.credits[1].icon == "icon-starfleet-delta");
		CHECK(sc.credits[1].title == "ALEX MUNRO");
	}
	std::vector<df3::cin::SpaceCreditEval> eval;
	df3::cin::EvaluateSpaceCredits(sc, 2000, eval);
	CHECK(eval.size() == 1);
	if (eval.size() == 1 && eval[0].card)
	{
		CHECK(eval[0].card->icon == "icon-title-logo");
		CHECK(eval[0].opacity > 0.9f);
	}
}

} // namespace

int main(int argc, char** argv)
{
	TestBasicAndActor();
	TestCatmullRomAndMontageCues();
	TestSpaceBattleChoreography();
	TestVectorLogoCreditCard();

	fs::path dataRoot;
	if (argc > 1 && argv[1] && argv[1][0])
		dataRoot = argv[1];
	else if (fs::is_directory("/home/ivan/eliteforce/data"))
		dataRoot = "/home/ivan/eliteforce/data";

	if (!dataRoot.empty())
		TestOnDiskCinematics(dataRoot);

	if (gFailures)
	{
		std::fprintf(stderr, "space_cin_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("space_cin_test: %d checks passed\n", gChecks);
	return 0;
}
