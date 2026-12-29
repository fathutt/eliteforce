/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/nav_build.h"

#include "DetourAlloc.h"
#include "DetourNavMeshBuilder.h"
#include "Recast.h"
#include "src/asset/dfnav.h"
#include "src/core/surfaceflags.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

namespace df3convert
{

namespace
{

constexpr uint32_t kNavSolidContents = CONTENTS_SOLID;
constexpr uint32_t kNavClipContents = CONTENTS_MONSTERCLIP | CONTENTS_BOTCLIP;
constexpr uint32_t kNavAllContents = kNavSolidContents | kNavClipContents;

struct Vec3
{
	float x, y, z;
};

Vec3 Sub(const Vec3& a, const Vec3& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
Vec3 Add(const Vec3& a, const Vec3& b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
Vec3 Scale(const Vec3& a, float s) { return { a.x * s, a.y * s, a.z * s }; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b)
{
	return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
}

Vec3 Normalize(const Vec3& v)
{
	const float len = std::sqrt(Dot(v, v));
	return (len > 1e-6f) ? Scale(v, 1.0f / len) : Vec3{ 0.0f, 0.0f, 0.0f };
}

struct NavGeom
{
	std::vector<float> verts;    // Recast Y-up (3 * V)
	std::vector<int> tris;       // CCW indices (3 * T)
	std::vector<uint8_t> solid;  // 1 = walkable candidate (CONTENTS_SOLID), 0 = clip-only blocker
	float bmin[3] = { std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
					  std::numeric_limits<float>::max() };
	float bmax[3] = { -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
					  -std::numeric_limits<float>::max() };

	int PushZUpVert(float x, float y, float z)
	{
		const float in[3] = { x, y, z };
		float rc[3];
		dfnav::ZUpToRecast(in, rc);
		const int idx = (int)(verts.size() / 3);
		verts.push_back(rc[0]);
		verts.push_back(rc[1]);
		verts.push_back(rc[2]);
		for (int a = 0; a < 3; ++a)
		{
			bmin[a] = std::min(bmin[a], rc[a]);
			bmax[a] = std::max(bmax[a], rc[a]);
		}
		return idx;
	}

	void PushTri(int i0, int i1, int i2, bool isSolid)
	{
		tris.push_back(i0);
		tris.push_back(i1);
		tris.push_back(i2);
		solid.push_back(isSolid ? 1u : 0u);
	}
};

// Build a large CCW quad lying on plane (dot(n, p) == d) with outward normal n.
std::vector<Vec3> BaseWindingForPlane(const Vec3& n, float d)
{
	Vec3 up{ 0.0f, 0.0f, 1.0f };
	if (std::fabs(Dot(n, up)) > 0.9f)
		up = { 1.0f, 0.0f, 0.0f };
	Vec3 right = Normalize(Cross(up, n));
	Vec3 fwd = Cross(n, right); // Cross(right, fwd) == n -> CCW from outside

	const float kMaxExtent = 65536.0f;
	const Vec3 org = Scale(n, d);
	const Vec3 rx = Scale(right, kMaxExtent);
	const Vec3 ry = Scale(fwd, kMaxExtent);
	return {
		Sub(Sub(org, rx), ry),
		Sub(Add(org, rx), ry),
		Add(Add(org, rx), ry),
		Add(Sub(org, rx), ry),
	};
}

// Clip convex polygon against half-space dot(n, p) <= d.
void ClipPolygonByPlane(std::vector<Vec3>& poly, const Vec3& n, float d)
{
	if (poly.size() < 3)
	{
		poly.clear();
		return;
	}
	constexpr float kEps = 0.01f;
	std::vector<Vec3> out;
	out.reserve(poly.size() + 2);

	const size_t count = poly.size();
	for (size_t i = 0; i < count; ++i)
	{
		const Vec3& a = poly[i];
		const Vec3& b = poly[(i + 1) % count];
		const float da = Dot(n, a) - d;
		const float db = Dot(n, b) - d;
		const bool inA = da <= kEps;
		const bool inB = db <= kEps;

		if (inA)
			out.push_back(a);
		if (inA != inB)
		{
			const float denom = da - db;
			if (std::fabs(denom) > 1e-6f)
			{
				const float t = std::clamp(da / denom, 0.0f, 1.0f);
				out.push_back(Add(a, Scale(Sub(b, a), t)));
			}
		}
	}
	poly = std::move(out);
}

void AppendColBrush(const dfw::World& world, const dfw::ColBrush& brush, NavGeom& geom)
{
	if ((brush.contentFlags & kNavAllContents) == 0 || brush.sideCount < 4)
		return;
	if ((size_t)brush.firstSide + brush.sideCount > world.collision.brushSides.size())
		return;

	const bool isSolid = (brush.contentFlags & kNavSolidContents) != 0;
	const uint32_t sideCount = brush.sideCount;
	const auto& sides = world.collision.brushSides;
	const auto& planes = world.collision.planes;

	for (uint32_t i = 0; i < sideCount; ++i)
	{
		const auto& s = sides[brush.firstSide + i];
		if (s.planeNum >= planes.size())
			continue;
		if ((s.surfaceFlags & SURF_SKY) != 0)
			continue;

		const auto& pl = planes[s.planeNum];
		const Vec3 n{ pl.normal[0], pl.normal[1], pl.normal[2] };
		if (Dot(n, n) < 0.25f)
			continue;

		std::vector<Vec3> poly = BaseWindingForPlane(n, pl.dist);
		for (uint32_t j = 0; j < sideCount && poly.size() >= 3; ++j)
		{
			if (j == i)
				continue;
			const auto& os = sides[brush.firstSide + j];
			if (os.planeNum >= planes.size())
				continue;
			const auto& opl = planes[os.planeNum];
			ClipPolygonByPlane(poly, { opl.normal[0], opl.normal[1], opl.normal[2] }, opl.dist);
		}
		if (poly.size() < 3)
			continue;

		const int base = (int)(geom.verts.size() / 3);
		for (const Vec3& p : poly)
			geom.PushZUpVert(p.x, p.y, p.z);
		for (size_t k = 1; k + 1 < poly.size(); ++k)
			geom.PushTri(base, base + (int)k, base + (int)k + 1, isSolid);
	}
}

void AppendColMesh(const dfw::ColMesh& cm, NavGeom& geom)
{
	if ((cm.contentFlags & kNavAllContents) == 0)
		return;
	if ((cm.surfaceFlags & SURF_SKY) != 0)
		return;
	const size_t vc = cm.vertices.size() / 3;
	if (vc == 0 || cm.indices.size() < 3)
		return;

	const bool isSolid = (cm.contentFlags & kNavSolidContents) != 0;
	const int base = (int)(geom.verts.size() / 3);
	for (size_t i = 0; i < vc; ++i)
	{
		geom.PushZUpVert(cm.vertices[i * 3 + 0], cm.vertices[i * 3 + 1], cm.vertices[i * 3 + 2]);
	}

	// dfw::ColMesh uses Q3 CW winding (cm_dfw.cpp / glb_io.cpp). Swap (i1, i2)
	// so Recast receives outward CCW normals (det(ZUpToRecast) == +1).
	for (size_t i = 0; i + 2 < cm.indices.size(); i += 3)
	{
		const uint32_t i0 = cm.indices[i + 0];
		const uint32_t i1 = cm.indices[i + 1];
		const uint32_t i2 = cm.indices[i + 2];
		if (i0 < vc && i1 < vc && i2 < vc)
			geom.PushTri(base + (int)i0, base + (int)i2, base + (int)i1, isSolid);
	}
}

uint32_t NextPow2(uint32_t v)
{
	if (v <= 1)
		return 1;
	--v;
	v |= v >> 1;
	v |= v >> 2;
	v |= v >> 4;
	v |= v >> 8;
	v |= v >> 16;
	return v + 1;
}

int ILog2(uint32_t v)
{
	int r = 0;
	while (v >>= 1)
		++r;
	return r;
}

struct OffMeshLadderLink
{
	float startRc[3] = {};
	float endRc[3] = {};
	float rad = 32.0f;
	uint32_t userId = 0;
};

bool TryParseEntityVec3(const dfw::Entity& ent, const char* key, float out[3])
{
	for (const dfw::EntityProp& p : ent.props)
	{
		if (p.key != key)
			continue;
		if (p.type == dfw::EntityPropType::Vec3 || p.type == dfw::EntityPropType::Vec4)
		{
			out[0] = p.vecVal[0];
			out[1] = p.vecVal[1];
			out[2] = p.vecVal[2];
			return true;
		}
		if (p.type == dfw::EntityPropType::String)
		{
			if (std::sscanf(p.strVal.c_str(), "%f %f %f", &out[0], &out[1], &out[2]) == 3)
				return true;
		}
	}
	return false;
}

const char* FindEntityStr(const dfw::Entity& ent, const char* key)
{
	for (const dfw::EntityProp& p : ent.props)
	{
		if (p.key == key && !p.strVal.empty())
			return p.strVal.c_str();
	}
	return nullptr;
}

void ExtractLadderLinks(const dfw::World& world, const NavBuildOptions& opt, std::vector<OffMeshLadderLink>& outLinks)
{
	outLinks.clear();
	if (!opt.enableLadderLinks)
		return;

	const float linkRad = std::max(32.0f, opt.agentRadius * 2.5f);
	uint32_t nextId = 1;
	for (const dfw::Entity& ent : world.entityList)
	{
		if (ent.classname != "trigger_ladder" && ent.classname != "func_ladder" &&
			ent.classname != "info_ladder_link")
		{
			continue;
		}

		float botZUp[3] = {};
		float topZUp[3] = {};
		const bool hasBot = TryParseEntityVec3(ent, "ladder_bottom", botZUp);
		const bool hasTop = TryParseEntityVec3(ent, "ladder_top", topZUp);
		if (hasBot && hasTop)
		{
			OffMeshLadderLink link;
			dfnav::ZUpToRecast(botZUp, link.startRc);
			dfnav::ZUpToRecast(topZUp, link.endRc);
			link.rad = linkRad;
			link.userId = nextId++;
			outLinks.push_back(link);
			continue;
		}

		float org[3] = { 0.0f, 0.0f, 0.0f };
		const bool hasOrg = TryParseEntityVec3(ent, "origin", org);
		float bmin[3] = {}, bmax[3] = {};
		bool hasBounds = false;

		const char* mdl = FindEntityStr(ent, "model");
		if (mdl && mdl[0] == '*')
		{
			const unsigned long idx = std::strtoul(mdl + 1, nullptr, 10);
			if (idx > 0 && idx < world.models.size())
			{
				for (int a = 0; a < 3; ++a)
				{
					bmin[a] = world.models[idx].mins[a] + (hasOrg ? org[a] : 0.0f);
					bmax[a] = world.models[idx].maxs[a] + (hasOrg ? org[a] : 0.0f);
				}
				hasBounds = true;
			}
		}
		if (!hasBounds)
		{
			float mn[3] = {}, mx[3] = {};
			if (TryParseEntityVec3(ent, "mins", mn) && TryParseEntityVec3(ent, "maxs", mx))
			{
				for (int a = 0; a < 3; ++a)
				{
					bmin[a] = mn[a] + (hasOrg ? org[a] : 0.0f);
					bmax[a] = mx[a] + (hasOrg ? org[a] : 0.0f);
				}
				hasBounds = true;
			}
		}
		if (!hasBounds || (bmax[2] - bmin[2]) < 32.0f)
			continue;

		float yawDeg = 0.0f;
		if (const char* angStr = FindEntityStr(ent, "angle"))
		{
			yawDeg = std::strtof(angStr, nullptr);
		}
		else
		{
			float angles[3] = {};
			if (TryParseEntityVec3(ent, "angles", angles))
				yawDeg = angles[1];
		}
		const float yawRad = yawDeg * 0.017453292519943295f;
		const float stepOff = std::max(18.0f, opt.agentRadius * 1.5f);
		const float cx = 0.5f * (bmin[0] + bmax[0]) + std::cos(yawRad) * stepOff;
		const float cy = 0.5f * (bmin[1] + bmax[1]) + std::sin(yawRad) * stepOff;
		botZUp[0] = cx; botZUp[1] = cy; botZUp[2] = bmin[2] + 4.0f;
		topZUp[0] = cx; topZUp[1] = cy; topZUp[2] = bmax[2] + 4.0f;

		OffMeshLadderLink link;
		dfnav::ZUpToRecast(botZUp, link.startRc);
		dfnav::ZUpToRecast(topZUp, link.endRc);
		link.rad = linkRad;
		link.userId = nextId++;
		outLinks.push_back(link);
	}
}

void MarkCrawlSpans(rcHeightfield& hf, int crawlMinCells, int standMinCells)
{
	if (crawlMinCells >= standMinCells)
		return;
	const int w = hf.width;
	const int h = hf.height;
	for (int y = 0; y < h; ++y)
	{
		for (int x = 0; x < w; ++x)
		{
			for (rcSpan* s = hf.spans[x + y * w]; s != nullptr; s = s->next)
			{
				if (s->area == RC_NULL_AREA)
					continue;
				const int bot = (int)s->smax;
				const int top = s->next ? (int)s->next->smin : 0x7fffffff;
				const int gap = top - bot;
				if (gap >= crawlMinCells && gap < standMinCells)
					s->area = DFNAV_AREA_CRAWL;
			}
		}
	}
}

bool BuildTileData(int tx,
				   int ty,
				   const float tileBMin[3],
				   const float tileBMax[3],
				   const rcConfig& baseCfg,
				   const NavBuildOptions& opt,
				   const NavGeom& geom,
				   const std::vector<int>& tileTris,
				   const std::vector<OffMeshLadderLink>& allLadders,
				   unsigned char*& outData,
				   int& outDataSize,
				   int& outPolyCount,
				   int& outCrawlPolyCount,
				   int& outLadderCount,
				   int& outVertCount)
{
	outData = nullptr;
	outDataSize = 0;
	outPolyCount = 0;
	outCrawlPolyCount = 0;
	outLadderCount = 0;
	outVertCount = 0;
	if (tileTris.empty())
		return true;

	rcConfig cfg = baseCfg;
	std::memcpy(cfg.bmin, tileBMin, sizeof(cfg.bmin));
	std::memcpy(cfg.bmax, tileBMax, sizeof(cfg.bmax));
	const float pad = cfg.borderSize * cfg.cs;
	cfg.bmin[0] -= pad;
	cfg.bmin[2] -= pad;
	cfg.bmax[0] += pad;
	cfg.bmax[2] += pad;

	rcContext ctx(false);
	rcHeightfield* solid = rcAllocHeightfield();
	rcCompactHeightfield* chf = rcAllocCompactHeightfield();
	rcContourSet* cset = rcAllocContourSet();
	rcPolyMesh* pmesh = rcAllocPolyMesh();
	rcPolyMeshDetail* dmesh = rcAllocPolyMeshDetail();

	auto cleanup = [&]() {
		rcFreeHeightField(solid);
		rcFreeCompactHeightfield(chf);
		rcFreeContourSet(cset);
		rcFreePolyMesh(pmesh);
		rcFreePolyMeshDetail(dmesh);
	};

	if (!solid || !chf || !cset || !pmesh || !dmesh)
	{
		cleanup();
		return false;
	}

	if (!rcCreateHeightfield(&ctx, *solid, cfg.width, cfg.height, cfg.bmin, cfg.bmax, cfg.cs, cfg.ch))
	{
		cleanup();
		return false;
	}

	const int numVerts = (int)(geom.verts.size() / 3);
	const int ntris = (int)tileTris.size();
	std::vector<int> localTris;
	localTris.reserve((size_t)ntris * 3);
	std::vector<unsigned char> areas((size_t)ntris, RC_NULL_AREA);

	for (int i = 0; i < ntris; ++i)
	{
		const int ti = tileTris[(size_t)i];
		localTris.push_back(geom.tris[(size_t)ti * 3 + 0]);
		localTris.push_back(geom.tris[(size_t)ti * 3 + 1]);
		localTris.push_back(geom.tris[(size_t)ti * 3 + 2]);
	}

	rcMarkWalkableTriangles(&ctx, cfg.walkableSlopeAngle, geom.verts.data(), numVerts, localTris.data(), ntris,
							areas.data());
	// Clip-only obstacles (MONSTERCLIP/BOTCLIP) block space without creating walkable roofs.
	for (int i = 0; i < ntris; ++i)
	{
		if (geom.solid[(size_t)tileTris[(size_t)i]] == 0)
			areas[(size_t)i] = RC_NULL_AREA;
	}

	if (!rcRasterizeTriangles(&ctx, geom.verts.data(), numVerts, localTris.data(), areas.data(), ntris, *solid,
							  cfg.walkableClimb))
	{
		cleanup();
		return false;
	}

	rcFilterLowHangingWalkableObstacles(&ctx, cfg.walkableClimb, *solid);

	const int standMinCells = cfg.walkableHeight;
	int filterHeight = standMinCells;
	if (opt.enableCrawlZones && opt.crawlAgentHeight > 0.0f && opt.crawlAgentHeight < opt.agentHeight)
	{
		const int crawlMinCells = std::max(1, (int)std::floor(opt.crawlAgentHeight / cfg.ch));
		if (crawlMinCells < standMinCells)
		{
			MarkCrawlSpans(*solid, crawlMinCells, standMinCells);
			filterHeight = crawlMinCells;
		}
	}

	rcFilterLedgeSpans(&ctx, filterHeight, cfg.walkableClimb, *solid);
	rcFilterWalkableLowHeightSpans(&ctx, filterHeight, *solid);

	if (!rcBuildCompactHeightfield(&ctx, filterHeight, cfg.walkableClimb, *solid, *chf) ||
		!rcErodeWalkableArea(&ctx, cfg.walkableRadius, *chf) ||
		!rcBuildDistanceField(&ctx, *chf) ||
		!rcBuildRegions(&ctx, *chf, cfg.borderSize, cfg.minRegionArea, cfg.mergeRegionArea) ||
		!rcBuildContours(&ctx, *chf, cfg.maxSimplificationError, cfg.maxEdgeLen, *cset) ||
		!rcBuildPolyMesh(&ctx, *cset, cfg.maxVertsPerPoly, *pmesh))
	{
		cleanup();
		return false;
	}

	if (pmesh->npolys == 0)
	{
		cleanup();
		return true; // empty tile is valid
	}

	if (!rcBuildPolyMeshDetail(&ctx, *pmesh, *chf, cfg.detailSampleDist, cfg.detailSampleMaxError, *dmesh))
	{
		cleanup();
		return false;
	}

	int crawlPolys = 0;
	for (int i = 0; i < pmesh->npolys; ++i)
	{
		if (pmesh->areas[i] == RC_WALKABLE_AREA)
		{
			pmesh->areas[i] = kNavPolyAreaGround;
			pmesh->flags[i] = kNavPolyFlagWalk;
		}
		else if (pmesh->areas[i] == DFNAV_AREA_CRAWL)
		{
			pmesh->areas[i] = DFNAV_AREA_CRAWL;
			pmesh->flags[i] = kNavPolyFlagCrawl;
			++crawlPolys;
		}
	}

	std::vector<float> conVerts;
	std::vector<float> conRads;
	std::vector<unsigned short> conFlags;
	std::vector<unsigned char> conAreas;
	std::vector<unsigned char> conDirs;
	std::vector<unsigned int> conIds;
	for (const OffMeshLadderLink& lk : allLadders)
	{
		if (lk.startRc[0] < tileBMin[0] || lk.startRc[0] >= tileBMax[0] ||
			lk.startRc[2] < tileBMin[2] || lk.startRc[2] >= tileBMax[2])
		{
			continue;
		}
		conVerts.push_back(lk.startRc[0]);
		conVerts.push_back(lk.startRc[1]);
		conVerts.push_back(lk.startRc[2]);
		conVerts.push_back(lk.endRc[0]);
		conVerts.push_back(lk.endRc[1]);
		conVerts.push_back(lk.endRc[2]);
		conRads.push_back(lk.rad);
		conFlags.push_back(kNavPolyFlagWalk | kNavPolyFlagLadder);
		conAreas.push_back(kNavPolyAreaLadder);
		conDirs.push_back(1u); // DT_OFFMESH_CON_BIDIR
		conIds.push_back(lk.userId);
	}

	dtNavMeshCreateParams params{};
	params.verts = pmesh->verts;
	params.vertCount = pmesh->nverts;
	params.polys = pmesh->polys;
	params.polyAreas = pmesh->areas;
	params.polyFlags = pmesh->flags;
	params.polyCount = pmesh->npolys;
	params.nvp = pmesh->nvp;
	params.detailMeshes = dmesh->meshes;
	params.detailVerts = dmesh->verts;
	params.detailVertsCount = dmesh->nverts;
	params.detailTris = dmesh->tris;
	params.detailTriCount = dmesh->ntris;
	if (!conRads.empty())
	{
		params.offMeshConVerts = conVerts.data();
		params.offMeshConRad = conRads.data();
		params.offMeshConFlags = conFlags.data();
		params.offMeshConAreas = conAreas.data();
		params.offMeshConDir = conDirs.data();
		params.offMeshConUserID = conIds.data();
		params.offMeshConCount = (int)conRads.size();
	}
	params.walkableHeight = opt.agentHeight;
	params.walkableRadius = opt.agentRadius;
	params.walkableClimb = opt.agentMaxClimb;
	params.tileX = tx;
	params.tileY = ty;
	params.tileLayer = 0;
	std::memcpy(params.bmin, pmesh->bmin, sizeof(params.bmin));
	std::memcpy(params.bmax, pmesh->bmax, sizeof(params.bmax));
	params.cs = cfg.cs;
	params.ch = cfg.ch;
	params.buildBvTree = true;

	const bool ok = dtCreateNavMeshData(&params, &outData, &outDataSize);
	if (ok)
	{
		outPolyCount = pmesh->npolys;
		outCrawlPolyCount = crawlPolys;
		outLadderCount = (int)conRads.size();
		outVertCount = pmesh->nverts;
	}
	cleanup();
	return ok;
}

} // namespace

bool BuildNavMeshFromWorld(const dfw::World& world,
						   const NavBuildOptions& opt,
						   dtNavMesh& outMesh,
						   NavBuildStats* stats,
						   std::string& err)
{
	if (opt.cellSize <= 0.0f || opt.cellHeight <= 0.0f || opt.tileSize < 8)
		return err = "nav_build: invalid voxel/tile options", false;
	if (world.models.empty())
		return err = "nav_build: world has no models", false;

	NavGeom geom;
	const dfw::Model& m0 = world.models[0];
	uint32_t brushCount = 0;
	uint32_t meshCount = 0;

	for (uint32_t i = 0; i < m0.brushCount && (m0.firstBrush + i) < world.collision.brushes.size(); ++i)
	{
		AppendColBrush(world, world.collision.brushes[m0.firstBrush + i], geom);
		++brushCount;
	}
	for (uint32_t i = 0; i < m0.colMeshCount && (m0.firstColMesh + i) < world.collision.meshes.size(); ++i)
	{
		AppendColMesh(world.collision.meshes[m0.firstColMesh + i], geom);
		++meshCount;
	}

	const uint32_t triCount = (uint32_t)(geom.tris.size() / 3);
	if (triCount == 0)
		return err = "nav_build: world model 0 has no solid collision geometry", false;

	std::vector<OffMeshLadderLink> ladderLinks;
	ExtractLadderLinks(world, opt, ladderLinks);

	// Pad vertical bounds slightly so top floors and bottom slabs stay strictly inside grid.
	geom.bmin[1] -= opt.cellHeight * 2.0f;
	geom.bmax[1] += opt.agentHeight + opt.cellHeight * 2.0f;

	int gw = 0, gh = 0;
	rcCalcGridSize(geom.bmin, geom.bmax, opt.cellSize, &gw, &gh);
	int ts = opt.tileSize;
	int tw = std::max(1, (gw + ts - 1) / ts);
	int th = std::max(1, (gh + ts - 1) / ts);
	while ((int64_t)tw * (int64_t)th > (1 << 14) && ts < 512)
	{
		ts *= 2;
		tw = std::max(1, (gw + ts - 1) / ts);
		th = std::max(1, (gh + ts - 1) / ts);
	}

	const int tileBits = std::clamp(ILog2(NextPow2((uint32_t)(tw * th))), 1, 14);
	const int polyBits = 22 - tileBits;
	const int maxTiles = 1 << tileBits;
	const int maxPolys = 1 << polyBits;
	if (tw * th > maxTiles)
		return err = "nav_build: world exceeds Detour 14-bit tile grid limit", false;

	const float tileWorldSize = (float)ts * opt.cellSize;
	dtNavMeshParams mp{};
	std::memcpy(mp.orig, geom.bmin, sizeof(mp.orig));
	mp.tileWidth = tileWorldSize;
	mp.tileHeight = tileWorldSize;
	mp.maxTiles = maxTiles;
	mp.maxPolys = maxPolys;
	if (dtStatusFailed(outMesh.init(&mp)))
		return err = "nav_build: dtNavMesh::init failed", false;

	rcConfig baseCfg{};
	baseCfg.cs = opt.cellSize;
	baseCfg.ch = opt.cellHeight;
	baseCfg.walkableSlopeAngle = opt.agentMaxSlope;
	baseCfg.walkableHeight = (int)std::ceil(opt.agentHeight / opt.cellHeight);
	baseCfg.walkableClimb = (int)std::floor(opt.agentMaxClimb / opt.cellHeight);
	baseCfg.walkableRadius = (int)std::ceil(opt.agentRadius / opt.cellSize);
	baseCfg.maxEdgeLen = (int)(opt.edgeMaxLen / opt.cellSize);
	baseCfg.maxSimplificationError = opt.edgeMaxError;
	baseCfg.minRegionArea = (int)(opt.regionMinSize * opt.regionMinSize);
	baseCfg.mergeRegionArea = (int)(opt.regionMergeSize * opt.regionMergeSize);
	baseCfg.maxVertsPerPoly = 6;
	baseCfg.tileSize = ts;
	baseCfg.borderSize = baseCfg.walkableRadius + 3;
	baseCfg.width = ts + baseCfg.borderSize * 2;
	baseCfg.height = ts + baseCfg.borderSize * 2;
	baseCfg.detailSampleDist = opt.detailSampleDist < 0.9f ? 0.0f : opt.detailSampleDist;
	baseCfg.detailSampleMaxError = opt.detailSampleMaxError;

	// Bin triangles into overlapping padded tile AABBs so per-tile rasterization is O(T).
	const float pad = baseCfg.borderSize * baseCfg.cs;
	std::vector<std::vector<int>> bins((size_t)tw * (size_t)th);
	for (uint32_t ti = 0; ti < triCount; ++ti)
	{
		const float* v0 = &geom.verts[(size_t)geom.tris[(size_t)ti * 3 + 0] * 3];
		const float* v1 = &geom.verts[(size_t)geom.tris[(size_t)ti * 3 + 1] * 3];
		const float* v2 = &geom.verts[(size_t)geom.tris[(size_t)ti * 3 + 2] * 3];
		const float minX = std::min({ v0[0], v1[0], v2[0] }) - pad;
		const float maxX = std::max({ v0[0], v1[0], v2[0] }) + pad;
		const float minZ = std::min({ v0[2], v1[2], v2[2] }) - pad;
		const float maxZ = std::max({ v0[2], v1[2], v2[2] }) + pad;

		const int x0 = std::clamp((int)std::floor((minX - geom.bmin[0]) / tileWorldSize), 0, tw - 1);
		const int x1 = std::clamp((int)std::floor((maxX - geom.bmin[0]) / tileWorldSize), 0, tw - 1);
		const int y0 = std::clamp((int)std::floor((minZ - geom.bmin[2]) / tileWorldSize), 0, th - 1);
		const int y1 = std::clamp((int)std::floor((maxZ - geom.bmin[2]) / tileWorldSize), 0, th - 1);
		for (int ty = y0; ty <= y1; ++ty)
		{
			for (int tx = x0; tx <= x1; ++tx)
				bins[(size_t)ty * (size_t)tw + (size_t)tx].push_back((int)ti);
		}
	}

	uint32_t builtTiles = 0;
	uint32_t totalPolys = 0;
	uint32_t totalCrawlPolys = 0;
	uint32_t totalLadderLinks = 0;
	uint32_t totalVerts = 0;
	for (int ty = 0; ty < th; ++ty)
	{
		for (int tx = 0; tx < tw; ++tx)
		{
			const auto& tileTris = bins[(size_t)ty * (size_t)tw + (size_t)tx];
			if (tileTris.empty())
				continue;

			float tbmin[3] = { geom.bmin[0] + tx * tileWorldSize, geom.bmin[1], geom.bmin[2] + ty * tileWorldSize };
			float tbmax[3] = { geom.bmin[0] + (tx + 1) * tileWorldSize, geom.bmax[1],
							   geom.bmin[2] + (ty + 1) * tileWorldSize };

			unsigned char* data = nullptr;
			int dataSize = 0, nPolys = 0, nCrawl = 0, nLadders = 0, nVerts = 0;
			if (!BuildTileData(tx, ty, tbmin, tbmax, baseCfg, opt, geom, tileTris, ladderLinks,
							   data, dataSize, nPolys, nCrawl, nLadders, nVerts))
				return err = "nav_build: tile build failed at (" + std::to_string(tx) + "," + std::to_string(ty) + ")",
					   false;
			if (!data || dataSize == 0)
				continue;

			if (dtStatusFailed(outMesh.addTile(data, dataSize, DT_TILE_FREE_DATA, 0, nullptr)))
			{
				dtFree(data);
				return err = "nav_build: dtNavMesh::addTile failed", false;
			}
			++builtTiles;
			totalPolys += (uint32_t)nPolys;
			totalCrawlPolys += (uint32_t)nCrawl;
			totalLadderLinks += (uint32_t)nLadders;
			totalVerts += (uint32_t)nVerts;
		}
	}

	if (builtTiles == 0 || totalPolys == 0)
		return err = "nav_build: generated 0 walkable polygons", false;

	if (stats)
	{
		stats->inputBrushes = brushCount;
		stats->inputColMeshes = meshCount;
		stats->inputTriangles = triCount;
		stats->tileGridX = (uint32_t)tw;
		stats->tileGridY = (uint32_t)th;
		stats->builtTiles = builtTiles;
		stats->totalPolys = totalPolys;
		stats->crawlPolys = totalCrawlPolys;
		stats->ladderLinks = totalLadderLinks;
		stats->totalVerts = totalVerts;
	}
	return true;
}

} // namespace df3convert
