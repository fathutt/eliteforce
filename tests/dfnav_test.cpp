/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for thin .dfnav binary codec and Recast/Detour v1.6.0 integration (NAV-02).

#include "src/asset/dfnav.h"

#include "DetourNavMeshBuilder.h"
#include "DetourNavMeshQuery.h"
#include "Recast.h"

#include <cmath>
#include <cstdio>
#include <cstring>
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

bool BuildSingleQuadMesh(dtNavMesh& mesh)
{
	// Build a single walkable quad tile using Recast -> dtCreateNavMeshData.
	const float verts[4 * 3] = {
		0.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 10.0f,
		10.0f, 0.0f, 10.0f,
		10.0f, 0.0f, 0.0f,
	};
	const int tris[2 * 3] = { 0, 1, 2, 0, 2, 3 };

	rcConfig cfg{};
	cfg.cs = 0.5f;
	cfg.ch = 0.25f;
	cfg.walkableSlopeAngle = 45.0f;
	cfg.walkableHeight = 8;
	cfg.walkableClimb = 2;
	cfg.walkableRadius = 1;
	cfg.maxEdgeLen = 24;
	cfg.maxSimplificationError = 1.3f;
	cfg.minRegionArea = 4;
	cfg.mergeRegionArea = 16;
	cfg.maxVertsPerPoly = 6;
	cfg.detailSampleDist = 3.0f;
	cfg.detailSampleMaxError = 0.5f;
	cfg.bmin[0] = -1.0f; cfg.bmin[1] = -1.0f; cfg.bmin[2] = -1.0f;
	cfg.bmax[0] = 11.0f; cfg.bmax[1] = 4.0f; cfg.bmax[2] = 11.0f;
	rcCalcGridSize(cfg.bmin, cfg.bmax, cfg.cs, &cfg.width, &cfg.height);

	rcContext ctx(false);
	rcHeightfield* hf = rcAllocHeightfield();
	rcCompactHeightfield* chf = rcAllocCompactHeightfield();
	rcContourSet* cset = rcAllocContourSet();
	rcPolyMesh* pmesh = rcAllocPolyMesh();
	rcPolyMeshDetail* dmesh = rcAllocPolyMeshDetail();

	bool ok = hf && chf && cset && pmesh && dmesh &&
			  rcCreateHeightfield(&ctx, *hf, cfg.width, cfg.height, cfg.bmin, cfg.bmax, cfg.cs, cfg.ch);
	unsigned char areas[2] = { 0, 0 };
	if (ok)
	{
		rcMarkWalkableTriangles(&ctx, cfg.walkableSlopeAngle, verts, 4, tris, 2, areas);
		ok = rcRasterizeTriangles(&ctx, verts, 4, tris, areas, 2, *hf, cfg.walkableClimb) &&
			 rcBuildCompactHeightfield(&ctx, cfg.walkableHeight, cfg.walkableClimb, *hf, *chf) &&
			 rcErodeWalkableArea(&ctx, cfg.walkableRadius, *chf) &&
			 rcBuildDistanceField(&ctx, *chf) &&
			 rcBuildRegions(&ctx, *chf, 0, cfg.minRegionArea, cfg.mergeRegionArea) &&
			 rcBuildContours(&ctx, *chf, cfg.maxSimplificationError, cfg.maxEdgeLen, *cset) &&
			 rcBuildPolyMesh(&ctx, *cset, cfg.maxVertsPerPoly, *pmesh) &&
			 rcBuildPolyMeshDetail(&ctx, *pmesh, *chf, cfg.detailSampleDist, cfg.detailSampleMaxError, *dmesh);
	}

	if (ok)
	{
		for (int i = 0; i < pmesh->npolys; ++i)
			pmesh->flags[i] = 1;

		dtNavMeshCreateParams cp{};
		cp.verts = pmesh->verts;
		cp.vertCount = pmesh->nverts;
		cp.polys = pmesh->polys;
		cp.polyAreas = pmesh->areas;
		cp.polyFlags = pmesh->flags;
		cp.polyCount = pmesh->npolys;
		cp.nvp = pmesh->nvp;
		cp.detailMeshes = dmesh->meshes;
		cp.detailVerts = dmesh->verts;
		cp.detailVertsCount = dmesh->nverts;
		cp.detailTris = dmesh->tris;
		cp.detailTriCount = dmesh->ntris;
		cp.walkableHeight = 2.0f;
		cp.walkableRadius = 0.5f;
		cp.walkableClimb = 0.5f;
		std::memcpy(cp.bmin, pmesh->bmin, sizeof(cp.bmin));
		std::memcpy(cp.bmax, pmesh->bmax, sizeof(cp.bmax));
		cp.cs = cfg.cs;
		cp.ch = cfg.ch;
		cp.buildBvTree = true;

		unsigned char* navData = nullptr;
		int navDataSize = 0;
		ok = dtCreateNavMeshData(&cp, &navData, &navDataSize);
		if (ok)
		{
			dtNavMeshParams mp{};
			std::memcpy(mp.orig, cfg.bmin, sizeof(mp.orig));
			mp.tileWidth = 12.0f;
			mp.tileHeight = 12.0f;
			mp.maxTiles = 1;
			mp.maxPolys = 256;
			ok = dtStatusSucceed(mesh.init(&mp)) &&
				 dtStatusSucceed(mesh.addTile(navData, navDataSize, DT_TILE_FREE_DATA, 0, nullptr));
			if (!ok)
				dtFree(navData);
		}
	}

	rcFreeHeightField(hf);
	rcFreeCompactHeightfield(chf);
	rcFreeContourSet(cset);
	rcFreePolyMesh(pmesh);
	rcFreePolyMeshDetail(dmesh);
	return ok;
}

} // namespace

int main()
{
	// Coordinate conversion roundtrip (det = +1)
	{
		const float orig[3] = { 123.5f, -45.25f, 67.75f };
		float rc[3], back[3];
		dfnav::ZUpToRecast(orig, rc);
		Check(rc[0] == 123.5f && rc[1] == 67.75f && rc[2] == 45.25f, "ZUpToRecast axis map");
		dfnav::RecastToZUp(rc, back);
		Check(back[0] == orig[0] && back[1] == orig[1] && back[2] == orig[2], "RecastToZUp roundtrip");
	}

	// Build real Recast+Detour tile and roundtrip through .dfnav
	dtNavMesh srcMesh;
	Check(BuildSingleQuadMesh(srcMesh), "build single-tile navmesh with Recast");

	std::vector<uint8_t> bytes;
	std::string err;
	Check(dfnav::Write(srcMesh, bytes, err), "dfnav::Write succeeds");
	Check(bytes.size() > dfnav::kHeaderSize + dfnav::kTileHeaderSize, "serialized size > header");

	dtNavMesh dstMesh;
	dfnav::Header hdr{};
	Check(dfnav::Read(bytes.data(), bytes.size(), dstMesh, err, &hdr), "dfnav::Read roundtrip succeeds");
	Check(hdr.magic == dfnav::kMagic && hdr.version == dfnav::kVersion && hdr.numTiles == 1, "header fields match");

	// Query loaded navmesh with dtNavMeshQuery
	dtNavMeshQuery query;
	Check(dtStatusSucceed(query.init(&dstMesh, 64)), "dtNavMeshQuery::init succeeds");
	const float start[3] = { 2.0f, 0.0f, 2.0f };
	const float goal[3] = { 8.0f, 0.0f, 8.0f };
	const float ext[3] = { 2.0f, 4.0f, 2.0f };
	dtQueryFilter filter;
	dtPolyRef startRef = 0, goalRef = 0;
	float nearestStart[3], nearestGoal[3];
	Check(dtStatusSucceed(query.findNearestPoly(start, ext, &filter, &startRef, nearestStart)) && startRef != 0,
		  "findNearestPoly start");
	Check(dtStatusSucceed(query.findNearestPoly(goal, ext, &filter, &goalRef, nearestGoal)) && goalRef != 0,
		  "findNearestPoly goal");
	dtPolyRef path[16];
	int pathCount = 0;
	Check(dtStatusSucceed(query.findPath(startRef, goalRef, nearestStart, nearestGoal, &filter, path, &pathCount, 16)) &&
			  pathCount > 0,
		  "findPath succeeds on loaded .dfnav");

	// Negative tests: bad magic, bad version, CRC corruption, truncation, trailing bytes
	{
		auto bad = bytes;
		bad[0] ^= 0xFF;
		dtNavMesh m;
		Check(!dfnav::Read(bad.data(), bad.size(), m, err), "reject bad magic");
	}
	{
		auto bad = bytes;
		bad[4] = 99;
		dtNavMesh m;
		Check(!dfnav::Read(bad.data(), bad.size(), m, err), "reject bad version");
	}
	{
		auto bad = bytes;
		bad.back() ^= 0x01;
		dtNavMesh m;
		Check(!dfnav::Read(bad.data(), bad.size(), m, err), "reject CRC corruption");
	}
	{
		dtNavMesh m;
		Check(!dfnav::Read(bytes.data(), dfnav::kHeaderSize - 1, m, err), "reject truncated header");
	}
	{
		auto bad = bytes;
		bad.push_back(0);
		// Recompute CRC over payload with extra trailing byte so we test trailing-byte check specifically
		const uint32_t newCrc = dfnav::Crc32(bad.data() + dfnav::kHeaderSize, bad.size() - dfnav::kHeaderSize);
		std::memcpy(bad.data() + 40, &newCrc, sizeof(newCrc));
		dtNavMesh m;
		Check(!dfnav::Read(bad.data(), bad.size(), m, err), "reject trailing bytes");
	}

	std::printf("dfnav_test: %d passed, %d failed\n", g_pass, g_fail);
	return g_fail == 0 ? 0 : 1;
}
