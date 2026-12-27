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

} // namespace

int main(int argc, char** argv)
{
	TestBasicAndActor();
	TestCatmullRomAndMontageCues();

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
