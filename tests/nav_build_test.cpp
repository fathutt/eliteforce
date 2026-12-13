/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for offline .dfnav generation from dfw::ColMesh and dfw::ColBrush (NAV-03).

#include "DetourNavMeshQuery.h"
#include "src/asset/dfnav.h"
#include "src/core/surfaceflags.h"
#include "tools/convert/nav_build.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace
{

int g_pass = 0;
int g_fail = 0;

void Check(bool cond, const char* msg)
{
	if (cond)
	{
		++g_pass;
	}
	else
	{
		++g_fail;
		std::fprintf(stderr, "FAIL: %s\n", msg);
	}
}

// Add an axis-aligned solid box as a Q3 CW ColMesh (6 faces, 12 triangles).
void AddBoxColMesh(dfw::World& world,
				   float x0, float y0, float z0,
				   float x1, float y1, float z1,
				   uint32_t contentFlags = CONTENTS_SOLID)
{
	dfw::ColMesh cm;
	cm.contentFlags = contentFlags;
	cm.mins[0] = x0; cm.mins[1] = y0; cm.mins[2] = z0;
	cm.maxs[0] = x1; cm.maxs[1] = y1; cm.maxs[2] = z1;
	// 8 corners
	const float v[8][3] = {
		{ x0, y0, z0 }, { x1, y0, z0 }, { x1, y1, z0 }, { x0, y1, z0 },
		{ x0, y0, z1 }, { x1, y0, z1 }, { x1, y1, z1 }, { x0, y1, z1 },
	};
	for (const auto& p : v)
	{
		cm.vertices.push_back(p[0]);
		cm.vertices.push_back(p[1]);
		cm.vertices.push_back(p[2]);
	}
	// Q3 CW winding from outside: cross(v2-v0, v1-v0) points outward.
	// Top (+Z): 4,7,6 and 4,6,5  (e1=(0,dy,0), e2=(dx,dy,0), cross(e2,e1)=(0,0,+dx*dy))
	const uint32_t idx[] = {
		4, 7, 6, 4, 6, 5, // +Z
		0, 1, 2, 0, 2, 3, // -Z
		0, 4, 5, 0, 5, 1, // -Y
		2, 6, 7, 2, 7, 3, // +Y
		0, 3, 7, 0, 7, 4, // -X
		1, 5, 6, 1, 6, 2, // +X
	};
	cm.indices.assign(std::begin(idx), std::end(idx));
	world.collision.meshes.push_back(std::move(cm));
}

// Add an axis-aligned convex ColBrush (6 half-space planes).
void AddBoxColBrush(dfw::World& world,
					float x0, float y0, float z0,
					float x1, float y1, float z1,
					uint32_t contentFlags = CONTENTS_SOLID)
{
	dfw::ColBrush b;
	b.firstSide = (uint32_t)world.collision.brushSides.size();
	b.sideCount = 6;
	b.contentFlags = contentFlags;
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
		const uint32_t pi = (uint32_t)world.collision.planes.size();
		world.collision.planes.push_back(cp);
		dfw::ColBrushSide s;
		s.planeNum = pi;
		world.collision.brushSides.push_back(s);
	}
	world.collision.brushes.push_back(b);
}

bool FindPathZUp(const dtNavMesh& mesh, const float startZ[3], const float goalZ[3], std::vector<float>& outPtsZ)
{
	dtNavMeshQuery q;
	if (dtStatusFailed(q.init(&mesh, 256)))
		return false;
	float s[3], g[3];
	dfnav::ZUpToRecast(startZ, s);
	dfnav::ZUpToRecast(goalZ, g);
	const float ext[3] = { 32.0f, 64.0f, 32.0f };
	dtQueryFilter filter;
	dtPolyRef sRef = 0, gRef = 0;
	float ns[3], ng[3];
	if (dtStatusFailed(q.findNearestPoly(s, ext, &filter, &sRef, ns)) || !sRef)
		return false;
	if (dtStatusFailed(q.findNearestPoly(g, ext, &filter, &gRef, ng)) || !gRef)
		return false;
	dtPolyRef polys[128];
	int nPolys = 0;
	if (dtStatusFailed(q.findPath(sRef, gRef, ns, ng, &filter, polys, &nPolys, 128)) || nPolys <= 0)
		return false;
	if (polys[nPolys - 1] != gRef)
		return false; // partial path: goal unreachable
	float straight[128 * 3];
	int nStraight = 0;
	if (dtStatusFailed(q.findStraightPath(ns, ng, polys, nPolys, straight, nullptr, nullptr, &nStraight, 128)) ||
		nStraight <= 0)
		return false;
	outPtsZ.clear();
	for (int i = 0; i < nStraight; ++i)
	{
		float p[3];
		dfnav::RecastToZUp(&straight[i * 3], p);
		outPtsZ.push_back(p[0]);
		outPtsZ.push_back(p[1]);
		outPtsZ.push_back(p[2]);
	}
	return true;
}

} // namespace

int main()
{
	// Test 1: Pure single-sided dfw::ColMesh floor (no bottom slab, proves CW->CCW winding)
	// with a central pillar obstacle + .dfnav roundtrip.
	{
		dfw::World w;
		// Single-sided floor quad at z=0 in Q3 CW winding (+Z outward: cross(v2-v0, v1-v0) = +Z)
		{
			dfw::ColMesh fl;
			fl.contentFlags = CONTENTS_SOLID;
			fl.mins[0] = -256; fl.mins[1] = -256; fl.mins[2] = 0;
			fl.maxs[0] = 256; fl.maxs[1] = 256; fl.maxs[2] = 0;
			fl.vertices = {
				-256, -256, 0,
				 256, -256, 0,
				 256,  256, 0,
				-256,  256, 0,
			};
			fl.indices = { 0, 3, 2, 0, 2, 1 }; // CW from +Z
			w.collision.meshes.push_back(std::move(fl));
		}
		AddBoxColMesh(w, -48, -48, 0, 48, 48, 128);       // solid pillar in the center
		dfw::Model m0;
		m0.firstColMesh = 0;
		m0.colMeshCount = (uint32_t)w.collision.meshes.size();
		w.models.push_back(m0);

		dtNavMesh built;
		df3convert::NavBuildOptions opt;
		df3convert::NavBuildStats stats;
		std::string err;
		Check(df3convert::BuildNavMeshFromWorld(w, opt, built, &stats, err), "ColMesh navmesh builds");
		Check(stats.builtTiles >= 1 && stats.totalPolys >= 2, "ColMesh produced walkable polys");

		// Roundtrip via .dfnav
		std::vector<uint8_t> bytes;
		dtNavMesh loaded;
		Check(dfnav::Write(built, bytes, err) && dfnav::Read(bytes.data(), bytes.size(), loaded, err),
			  "ColMesh .dfnav roundtrip");

		// Path from (-180, 0, 0) to (+180, 0, 0) must detour around the pillar (|y| > 48 at x~0)
		const float start[3] = { -180.0f, 0.0f, 4.0f };
		const float goal[3] = { 180.0f, 0.0f, 4.0f };
		std::vector<float> pts;
		Check(FindPathZUp(loaded, start, goal, pts), "ColMesh path across room succeeds");
		Check(pts.size() >= 9, "path bends around central pillar (>= 3 waypoints)");
		bool detoured = false;
		for (size_t i = 0; i + 2 < pts.size(); i += 3)
		{
			if (std::fabs(pts[i + 1]) > 48.0f)
				detoured = true;
		}
		Check(detoured, "path detours outside pillar footprint");
	}

	// Test 2: ColBrush room with climbable 16u staircase + CONTENTS_MONSTERCLIP divider wall.
	{
		dfw::World w;
		AddBoxColBrush(w, -256, -128, -16, 256, 128, 0);                      // lower floor
		AddBoxColBrush(w, 64, -128, 0, 128, 128, 16);                         // step 1 (+16u)
		AddBoxColBrush(w, 128, -128, 0, 256, 128, 32);                        // upper deck (+32u)
		AddBoxColBrush(w, -256, -128, 0, -128, 128, 128, CONTENTS_MONSTERCLIP); // clip-only blocker on left
		dfw::Model m0;
		m0.firstBrush = 0;
		m0.brushCount = (uint32_t)w.collision.brushes.size();
		w.models.push_back(m0);

		dtNavMesh built;
		df3convert::NavBuildOptions opt;
		df3convert::NavBuildStats stats;
		std::string err;
		Check(df3convert::BuildNavMeshFromWorld(w, opt, built, &stats, err), "ColBrush navmesh builds");

		const float low[3] = { -64.0f, 0.0f, 4.0f };
		const float high[3] = { 200.0f, 0.0f, 36.0f };
		std::vector<float> pts;
		Check(FindPathZUp(built, low, high, pts), "path climbs 16u ColBrush stairs to upper deck");

		// Point on top of MONSTERCLIP roof (z=128) must NOT have walkable navmesh
		const float clipRoof[3] = { -192.0f, 0.0f, 132.0f };
		std::vector<float> badPts;
		Check(!FindPathZUp(built, low, clipRoof, badPts), "MONSTERCLIP roof is not walkable");
	}

	std::printf("nav_build_test: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail == 0 ? 0 : 1;
}
