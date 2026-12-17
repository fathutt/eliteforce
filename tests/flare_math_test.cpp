/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// VOL-32 unit tests: GPU billboard flare projection, Reversed-Z clip culling,
// KOTOR-style screen-edge fade, normal facing fade, and probe UV sizing.

#include "src/render/vulkan/tr_flare_math.h"

#include <cmath>
#include <cstdio>

namespace
{

int gFail = 0;

void Check(bool cond, const char* msg)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++gFail;
	}
}

void MakeIdentity(float m[16])
{
	for (int i = 0; i < 16; ++i) m[i] = 0.0f;
	m[0] = m[5] = m[10] = m[15] = 1.0f;
}

// Column-major Vulkan Reversed-Z perspective (camera looking down -Z in eye space,
// matching Q3/DF3 R_SetupProjection: zNear maps to 1.0, zFar maps to 0.0).
void MakeReversedZProj(float zNear, float zFar, float m[16])
{
	for (int i = 0; i < 16; ++i) m[i] = 0.0f;
	m[0] = 1.0f; // 90 deg HFOV
	m[5] = 1.0f; // 90 deg VFOV
	m[10] = zNear / (zFar - zNear);
	m[11] = -1.0f;
	m[14] = (zFar * zNear) / (zFar - zNear);
}

void TestFlareProjection()
{
	using namespace df3::flare;

	float mv[16], proj[16];
	MakeIdentity(mv);
	MakeReversedZProj(4.0f, 4096.0f, proj);
	const float viewOrg[3] = { 0.0f, 0.0f, 0.0f };

	// 1. Centered flare in front of camera (-Z)
	FlareInput in;
	in.origin[0] = 0.0f; in.origin[1] = 0.0f; in.origin[2] = -256.0f;
	in.normal[0] = 0.0f; in.normal[1] = 0.0f; in.normal[2] = 1.0f;
	in.color[0] = 1.0f; in.color[1] = 0.5f; in.color[2] = 0.25f;
	in.baseSize = 30.0f;

	ProjectedFlare out;
	Check(ProjectFlare(in, viewOrg, mv, proj, true, out), "Centered flare projects cleanly");
	Check(std::fabs(out.screenUV[0] - 0.5f) < 1e-4f && std::fabs(out.screenUV[1] - 0.5f) < 1e-4f,
		  "Centered flare screenUV is (0.5, 0.5)");
	Check(out.clipZ > 0.0f && out.clipZ < 1.0f, "Reversed-Z clipZ in (0, 1)");
	Check(out.probeRadiusUV >= 0.002f && out.probeRadiusUV <= 0.012f, "Probe UV radius clamped in valid range");
	Check(std::fabs(out.intensity - 1.0f) < 1e-4f, "Centered facing flare has full intensity");
	Check(out.rgba[0] == 255 && out.rgba[1] == 128 && out.rgba[2] == 64, "Color packed accurately");

	// 2. Behind camera (+Z) -> culled
	FlareInput behind = in;
	behind.origin[2] = 256.0f;
	Check(!ProjectFlare(behind, viewOrg, mv, proj, true, out), "Flare behind camera is culled");

	// 3. Past zFar -> culled in Reversed-Z
	FlareInput tooFar = in;
	tooFar.origin[2] = -5000.0f;
	Check(!ProjectFlare(tooFar, viewOrg, mv, proj, true, out), "Flare beyond zFar is culled");

	// 4. KOTOR-style smooth screen-edge fade: NDC x = 1.075 (halfway in [0.90, 1.25]) -> fade ~0.5
	FlareInput edge = in;
	edge.normal[0] = edge.normal[1] = edge.normal[2] = 0.0f; // omnidirectional
	edge.origin[0] = 256.0f * 1.075f;
	edge.origin[2] = -256.0f;
	Check(ProjectFlare(edge, viewOrg, mv, proj, true, out), "Edge flare inside 1.25 NDC survives");
	Check(std::fabs(out.intensity - 0.5f) < 0.02f, "KOTOR edge fade ~0.5 at NDC 1.075");

	// 5. Beyond 1.25 NDC -> culled
	FlareInput offScreen = edge;
	offScreen.origin[0] = 256.0f * 1.30f;
	Check(!ProjectFlare(offScreen, viewOrg, mv, proj, true, out), "Flare beyond 1.25 NDC is culled");

	// 6. Grazing normal (perpendicular to view ray) -> culled
	FlareInput grazing = in;
	grazing.normal[0] = 1.0f; grazing.normal[1] = 0.0f; grazing.normal[2] = 0.0f;
	Check(!ProjectFlare(grazing, viewOrg, mv, proj, true, out), "Perpendicular normal flare is culled");

	// 7. Depth probe disabled -> probeRadiusUV == 0
	Check(ProjectFlare(in, viewOrg, mv, proj, false, out) && out.probeRadiusUV == 0.0f,
		  "Disabled depth probe outputs probeRadiusUV = 0");
}

} // namespace

int main()
{
	TestFlareProjection();
	if (gFail == 0)
	{
		std::printf("flare_math_test: PASS\n");
		return 0;
	}
	std::fprintf(stderr, "flare_math_test: %d failure(s)\n", gFail);
	return 1;
}
