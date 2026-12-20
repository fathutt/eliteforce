/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "core/frame_inspector.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

namespace {

int g_failures = 0;

void Check(bool cond, const char* msg) {
	if (!cond) {
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++g_failures;
	}
}

bool Near(float a, float b, float eps = 1e-3f) {
	return std::fabs(a - b) <= eps;
}

void TestProjectionCenterAndEdges() {
	df3::FrameCameraInfo cam;
	cam.origin[0] = 0.0f; cam.origin[1] = 0.0f; cam.origin[2] = 0.0f;
	cam.angles[0] = 0.0f; cam.angles[1] = 0.0f; cam.angles[2] = 0.0f;
	df3::ComputeBasisFromQuakeAngles(cam.angles, cam.axis);
	cam.fovX = 90.0f;
	cam.fovY = 90.0f;
	cam.viewWidth = 1000;
	cam.viewHeight = 1000;

	// Box centered at (100, 0, 0) with half-size (0, 25, 25) -> projects to [0.375, 0.625]
	const float mins[3] = {100.0f, -25.0f, -25.0f};
	const float maxs[3] = {100.0f,  25.0f,  25.0f};
	df3::FrameActorBox box;
	Check(df3::ProjectAabbToScreen(cam, mins, maxs, box), "centered box visible");
	Check(box.visible && !box.clipped, "centered box unclipped");
	Check(Near(box.screenMin[0], 0.375f) && Near(box.screenMax[0], 0.625f), "screen X exact");
	Check(Near(box.screenMin[1], 0.375f) && Near(box.screenMax[1], 0.625f), "screen Y exact");
	Check(Near(box.pixelMin[0], 375.0f) && Near(box.pixelMax[0], 625.0f), "pixel X exact");

	// Box behind camera must not be visible
	const float backMins[3] = {-120.0f, -10.0f, -10.0f};
	const float backMaxs[3] = { -80.0f,  10.0f,  10.0f};
	df3::FrameActorBox backBox;
	Check(!df3::ProjectAabbToScreen(cam, backMins, backMaxs, backBox), "box behind camera culled");
	Check(!backBox.visible, "behind camera visible=false");

	// Box straddling the near plane must clip cleanly without inverting
	const float straddleMins[3] = {-20.0f, -10.0f, -10.0f};
	const float straddleMaxs[3] = { 40.0f,  10.0f,  10.0f};
	df3::FrameActorBox straddleBox;
	Check(df3::ProjectAabbToScreen(cam, straddleMins, straddleMaxs, straddleBox), "straddling box visible");
	Check(straddleBox.visible && straddleBox.clipped, "straddling box marked clipped");
	Check(straddleBox.screenMin[0] >= 0.0f && straddleBox.screenMax[0] <= 1.0f &&
		straddleBox.screenMin[0] < straddleBox.screenMax[0], "clipped X ordered in [0,1]");
}

void TestExposureAndJsonFormat() {
	Check(Near(df3::ComputeExposureEV(1.0f), 0.0f), "exposure 1.0 -> EV 0.0");
	Check(Near(df3::ComputeExposureEV(0.5f), 1.0f), "exposure 0.5 -> EV +1.0");
	Check(Near(df3::ComputeExposureEV(2.0f), -1.0f), "exposure 2.0 -> EV -1.0");
	Check(Near(df3::ComputeExposureEV(0.0f), 0.0f), "zero exposure safe");

	df3::FrameDump dump;
	dump.mapName = "coruscant_briefing";
	dump.timeMs = 12345;
	dump.camera.inCinematic = true;
	dump.camera.dofEnable = true;
	dump.camera.dofFocusDist = 142.5f;
	dump.camera.fovX = 65.0f;
	dump.renderer.exposure = 0.5f;
	dump.renderer.exposureEV = df3::ComputeExposureEV(0.5f);
	dump.renderer.exposureKnown = true;
	dump.renderer.debugViewMode = 23;
	dump.renderer.debugViewName = "clay";
	dump.renderer.drawTriangles = 90000;
	dump.renderer.vramUsageBytes = 123456789ULL;
	dump.cinematic.active = true;
	dump.cinematic.scriptName = "coruscant/intro";
	dump.cinematic.elapsedMs = 4200;
	dump.cinematic.paused = true;

	df3::FrameActorBox actor;
	actor.entNum = 1;
	actor.name = "npc_\"kyle\"\\lead";
	actor.classname = "NPC_Kyle";
	actor.visible = true;
	actor.distance = 142.5f;
	actor.screenMin[0] = 0.25f; actor.screenMin[1] = 0.10f;
	actor.screenMax[0] = 0.55f; actor.screenMax[1] = 0.90f;
	actor.origin[0] = std::numeric_limits<float>::quiet_NaN(); // must sanitize to 0.0
	dump.actors.push_back(actor);

	const std::string json = df3::FormatFrameDumpJson(dump);
	Check(json.find("\"schemaVersion\": 1") != std::string::npos, "schemaVersion present");
	Check(json.find("\"map\": \"coruscant_briefing\"") != std::string::npos, "map present");
	Check(json.find("\"debugViewName\": \"clay\"") != std::string::npos, "clay debugView serialized");
	Check(json.find("\"name\": \"npc_\\\"kyle\\\"\\\\lead\"") != std::string::npos, "JSON string escaped");
	Check(json.find("nan") == std::string::npos && json.find("NaN") == std::string::npos, "NaN sanitized");
}

} // namespace

int main() {
	TestProjectionCenterAndEdges();
	TestExposureAndJsonFormat();
	if (g_failures > 0) {
		std::fprintf(stderr, "frame_inspector_test: %d FAILURE(S)\n", g_failures);
		return 1;
	}
	std::printf("frame_inspector_test: ALL PASS\n");
	return 0;
}
