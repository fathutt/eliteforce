/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for df3::nav::DetourRuntime (NAV-01): pathing around obstacles,
// disconnected islands, path cost, danger avoidance, raycast, and reload/clear.

#include "src/asset/dfnav.h"
#include "src/core/surfaceflags.h"
#include "src/game/common/sim/g_nav_detour.h"
#include "tools/convert/nav_build.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace
{

int g_pass = 0;
int g_fail = 0;
uint32_t g_rng = 123456789u;

float DetRand()
{
	g_rng = g_rng * 1664525u + 1013904223u;
	return (float)(g_rng & 0xFFFFu) / 65536.0f;
}

void Check(bool cond, const char* msg)
{
	if (cond)
		++g_pass;
	else
	{
		++g_fail;
		std::fprintf(stderr, "FAIL: %s\n", msg);
	}
}

void AddBrush(dfw::World& w, float x0, float y0, float z0, float x1, float y1, float z1)
{
	dfw::ColBrush b;
	b.firstSide = (uint32_t)w.collision.brushSides.size();
	b.sideCount = 6;
	b.contentFlags = CONTENTS_SOLID;
	b.mins[0] = x0; b.mins[1] = y0; b.mins[2] = z0;
	b.maxs[0] = x1; b.maxs[1] = y1; b.maxs[2] = z1;
	const float planes[6][4] = {
		{ -1, 0, 0, -x0 }, { 1, 0, 0, x1 },
		{ 0, -1, 0, -y0 }, { 0, 1, 0, y1 },
		{ 0, 0, -1, -z0 }, { 0, 0, 1, z1 },
	};
	for (const auto& p : planes)
	{
		dfw::ColPlane cp;
		cp.normal[0] = p[0]; cp.normal[1] = p[1]; cp.normal[2] = p[2]; cp.dist = p[3];
		const uint32_t pi = (uint32_t)w.collision.planes.size();
		w.collision.planes.push_back(cp);
		dfw::ColBrushSide s;
		s.planeNum = pi;
		w.collision.brushSides.push_back(s);
	}
	w.collision.brushes.push_back(b);
}

} // namespace

int main()
{
	// Two rooms: main room [-256..256]^2 with a pillar [-48..48]^2, plus a disconnected island at x=[500..700].
	dfw::World w;
	AddBrush(w, -256, -256, -16, 256, 256, 0);
	AddBrush(w, -48, -48, 0, 48, 48, 128);
	AddBrush(w, 500, -128, -16, 700, 128, 0);
	dfw::Model m0;
	m0.firstBrush = 0;
	m0.brushCount = (uint32_t)w.collision.brushes.size();
	w.models.push_back(m0);

	dtNavMesh built;
	df3convert::NavBuildOptions opt;
	std::string err;
	std::vector<uint8_t> bytes;
	Check(df3convert::BuildNavMeshFromWorld(w, opt, built, nullptr, err), "build test navmesh");
	Check(dfnav::Write(built, bytes, err), "serialize test navmesh");

	df3::nav::DetourRuntime rt;
	Check(rt.LoadFromMemory(bytes.data(), bytes.size(), err), "DetourRuntime::LoadFromMemory");
	Check(rt.IsLoaded() && rt.TileCount() >= 1 && rt.PolyCount() >= 2, "loaded counts valid");

	const float a[3] = { -180.0f, 0.0f, 4.0f };
	const float b[3] = { 180.0f, 0.0f, 4.0f };
	const float island[3] = { 600.0f, 0.0f, 4.0f };

	// Straight path around pillar
	float corners[32 * 3];
	int count = 0;
	bool partial = true;
	Check(rt.FindStraightPath(a, b, corners, 32, count, &partial) && !partial && count >= 3,
		  "FindStraightPath detours around pillar");

	// Connected vs disconnected regions
	Check(rt.AreConnected(a, b), "same-room points connected");
	Check(!rt.AreConnected(a, island), "disconnected island reported unreachable");

	// EstimatePathCost & ChooseRandomNeighbor & GetPolyCenter
	dtPolyRef refA = 0, refB = 0, refIsl = 0;
	float tmp[3];
	Check(rt.FindNearestPoly(a, refA, tmp) && rt.FindNearestPoly(b, refB, tmp) && rt.FindNearestPoly(island, refIsl, tmp),
		  "FindNearestPoly finds all 3 refs");
	const int costAB = rt.EstimatePathCost(refA, refB);
	const int costAI = rt.EstimatePathCost(refA, refIsl);
	Check(costAB > 250 && costAB < 2000, "EstimatePathCost realistic length");
	Check(costAI >= 16777216, "EstimatePathCost infinite for disconnected island");
	const dtPolyRef nbr = rt.ChooseRandomNeighbor(refA, DetRand);
	Check(nbr != 0 && rt.GetPolyCenter(nbr, tmp), "ChooseRandomNeighbor + GetPolyCenter");

	// SafePathExists rejects danger right on start/goal corridor and accepts realistic linear radius
	const float dangerOnGoal[3] = { 180.0f, 0.0f, 4.0f };
	const float dangerFar[3] = { 600.0f, 0.0f, 4.0f };
	Check(!rt.SafePathExists(a, b, dangerOnGoal, 64.0f), "SafePathExists rejects danger at goal");
	Check(rt.SafePathExists(a, b, dangerFar, 64.0f), "SafePathExists accepts distant danger");
	Check(rt.SafePathExists(a, b, dangerFar, 200.0f), "SafePathExists accepts 200u linear avoidDist at 420u");
	Check(!rt.SafePathExists(a, b, dangerFar, 200.0f * 200.0f),
		  "SafePathExists rejects if caller passes squared avoidDist (regression guard)");
	Check(!rt.SafePathExists(a, island, dangerFar, 64.0f), "SafePathExists fast-rejects disconnected island");

	// Random point + flee point
	float rndPt[3], fleePt[3];
	Check(rt.FindRandomPointAround(a, 128.0f, rndPt, DetRand), "FindRandomPointAround");
	Check(rt.FindFarthestPointFrom(a, b, 128.0f, fleePt, DetRand), "FindFarthestPointFrom");

	// Raycast hits pillar when aiming straight through origin
	float hitT = 1.0f;
	Check(rt.Raycast(a, b, hitT) && hitT < 0.8f, "Raycast stops at central pillar");

	// Clear & reload idempotency (simulates level reset / savegame load)
	rt.Clear();
	Check(!rt.IsLoaded(), "Clear unloads mesh");
	Check(rt.LoadFromMemory(bytes.data(), bytes.size(), err) && rt.AreConnected(a, b), "reload works cleanly");

	std::printf("nav_runtime_test: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail == 0 ? 0 : 1;
}
