/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// RG-30: Unit tests for Reversed-Z float32 projection, precision on space-scale
// scenes (10u..50000u), linearization, and far-clip selection.

#include "src/render/vulkan/tr_depth_proj.h"

#include <cmath>
#include <cstdio>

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

bool Near(float a, float b, float eps)
{
	return std::fabs(a - b) <= eps;
}

void TestReversedZMappingAndMonotonicity()
{
	float m10 = 0.0f, m14 = 0.0f;
	const float zNear = 4.0f;
	const float zFar = 65536.0f;
	df3::depth::BuildReversedZProjection(zNear, zFar, m10, m14);

	const float dNear = df3::depth::ProjectReversedZ(zNear, m10, m14);
	const float dMid = df3::depth::ProjectReversedZ(1000.0f, m10, m14);
	const float dFar = df3::depth::ProjectReversedZ(zFar, m10, m14);

	Check(Near(dNear, 1.0f, 1e-6f), "zNear maps to NDC 1.0 in Reversed-Z");
	Check(Near(dFar, 0.0f, 1e-6f), "zFar maps to NDC 0.0 in Reversed-Z");
	Check(dNear > dMid && dMid > dFar, "Reversed-Z depth decreases monotonically with distance");
}

void TestFloat32SpacePrecision()
{
	float m10 = 0.0f, m14 = 0.0f;
	df3::depth::BuildReversedZProjection(4.0f, 65536.0f, m10, m14);

	// Ship hull at 10u: 0.01u separation must resolve cleanly in float32.
	const float shipA = df3::depth::ProjectReversedZ(10.00f, m10, m14);
	const float shipB = df3::depth::ProjectReversedZ(10.01f, m10, m14);
	Check(shipA > shipB, "10u vs 10.01u distinguishable in float32 Reversed-Z");

	// Distant planet at 50000u: 1.0u separation must still resolve cleanly in float32.
	const float planetA = df3::depth::ProjectReversedZ(50000.0f, m10, m14);
	const float planetB = df3::depth::ProjectReversedZ(50001.0f, m10, m14);
	Check(planetA > planetB, "50000u vs 50001u distinguishable in float32 Reversed-Z");
	Check(planetB > 0.0f, "50001u stays strictly inside [0..1] depth range");
}

void TestLinearizeRoundTripAndSkySentinel()
{
	float proj[16] = {};
	proj[11] = -1.0f;
	df3::depth::BuildReversedZProjection(4.0f, 65536.0f, proj[10], proj[14]);

	float b = 0.0f, c = 0.0f;
	df3::depth::ExtractViewDepthParams(proj, b, c);

	const float samples[] = { 4.5f, 10.0f, 250.0f, 5000.0f, 50000.0f };
	for (float dist : samples)
	{
		const float rawD = df3::depth::ProjectReversedZ(dist, proj[10], proj[14]);
		const float lin = df3::depth::LinearizeReversedZ(rawD, b, c);
		Check(Near(lin, dist, dist * 1e-4f + 1e-3f), "LinearizeReversedZ round-trips camera distance");
	}

	// Reversed-Z sky sentinel is 0.0 (NOT 1.0!).
	Check(df3::depth::LinearizeReversedZ(0.0f, b, c) >= 99999.0f, "rawD == 0.0 treated as far sky");
	Check(df3::depth::LinearizeReversedZ(1.0f, b, c) < 10.0f, "rawD == 1.0 treated as zNear, not sky");
}

void TestFarClipSelection()
{
	// Normal small room stays tight to visBounds.
	Check(Near(df3::depth::SelectFarClip(3500.0f, 6000.0f), 3500.0f, 1e-3f),
		  "small room keeps tight zFar");
	// Tiny interior clamps to kMinFarClip.
	Check(Near(df3::depth::SelectFarClip(500.0f, 6000.0f), 2048.0f, 1e-3f),
		  "tiny room clamps to minimum zFar");
	// Space scene with planet at 50000u is not clipped by legacy 6000*1.732 cap.
	Check(Near(df3::depth::SelectFarClip(52000.0f, 6000.0f), 52000.0f, 1e-3f),
		  "space scene at 52000u is not truncated by legacy distanceCull ceiling");
}

} // namespace

int main()
{
	TestReversedZMappingAndMonotonicity();
	TestFloat32SpacePrecision();
	TestLinearizeRoundTripAndSkySentinel();
	TestFarClipSelection();

	if (gFailures == 0)
	{
		std::printf("reversed_z_test: all checks passed\n");
		return 0;
	}
	std::fprintf(stderr, "reversed_z_test: %d failure(s)\n", gFailures);
	return 1;
}
