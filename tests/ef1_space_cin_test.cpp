/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for CIN-01 real-time 3D EF1 space cutscene parser & evaluator.

#include "src/asset/ef1_space_cin.h"

#include <cmath>
#include <cstdio>
#include <string>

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

} // namespace

int main()
{
	const char* script =
		"@version 1\n"
		"@kind data\n"
		"cinematic {\n"
		"  id: st_01\n"
		"  title: USS Voyager Patrol\n"
		"  duration_ms: 5000\n"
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
		"  light_0 {\n"
		"    start_ms: 0\n"
		"    end_ms: 5000\n"
		"    pos0: (300, -200, 250)\n"
		"    pos1: (300, -200, 250)\n"
		"    color: (1.0, 0.9, 0.8)\n"
		"    intensity: 1200\n"
		"  }\n"
		"  beam_0 {\n"
		"    start_ms: 1000\n"
		"    end_ms: 3000\n"
		"    from: (200, 100, 0)\n"
		"    to: (0, 0, 0)\n"
		"    color: (0.2, 1.0, 0.4)\n"
		"    radius: 5\n"
		"  }\n"
		"}\n";

	df3::cin::SpaceScene scene;
	std::string err;
	CHECK(df3::cin::ParseSpaceScene(script, "st_01.dfscript", scene, err));
	CHECK(err.empty());
	CHECK(scene.id == "st_01");
	CHECK(scene.durationMs == 5000);
	CHECK(scene.audio == "sound/cinematics/st_01.ogg");
	CHECK(scene.cameraKeys.size() == 2);
	CHECK(scene.actors.size() == 1);
	CHECK(scene.lights.size() == 1);
	CHECK(scene.beams.size() == 1);

	df3::cin::SpaceCameraEval cam;
	df3::cin::EvaluateSpaceCamera(scene, 2500, cam);
	CHECK(std::fabs(cam.pos[0] - 0.0f) < 0.01f);
	CHECK(std::fabs(cam.pos[1] - (-100.0f)) < 0.01f);
	CHECK(std::fabs(cam.fov - 53.0f) < 0.01f);
	// Orthonormal basis check.
	const float dot01 = cam.axis[0][0] * cam.axis[1][0] + cam.axis[0][1] * cam.axis[1][1] + cam.axis[0][2] * cam.axis[1][2];
	const float len0 = std::sqrt(cam.axis[0][0] * cam.axis[0][0] + cam.axis[0][1] * cam.axis[0][1] + cam.axis[0][2] * cam.axis[0][2]);
	CHECK(std::fabs(dot01) < 1e-4f);
	CHECK(std::fabs(len0 - 1.0f) < 1e-4f);

	df3::cin::SpaceActorEval act;
	df3::cin::EvaluateSpaceActor(scene.actors[0], 2500, act);
	CHECK(act.visible);
	CHECK(std::fabs(act.pos[0] - 0.0f) < 0.01f);
	CHECK(std::fabs(act.angles[1] - 10.0f) < 0.01f);
	CHECK(std::fabs(act.targetRadius - 120.0f) < 0.01f);

	df3::cin::EvaluateSpaceActor(scene.actors[0], 6000, act);
	CHECK(!act.visible);

	// Reject malformed script without camera_key.
	df3::cin::SpaceScene bad;
	CHECK(!df3::cin::ParseSpaceScene("@version 1\n@kind data\ncinematic { duration_ms: 1000 }\n", "bad", bad, err));
	CHECK(!err.empty());

	if (gFailures)
	{
		std::fprintf(stderr, "ef1_space_cin_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("ef1_space_cin_test: %d checks passed\n", gChecks);
	return 0;
}
