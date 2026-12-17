/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "sim/g_nav_detour.h"

#include "asset/dfnav.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace df3::nav
{

namespace
{

constexpr int kInfiniteCost = 16777216; // matches DF3_INFINITE

float Dist3(const float a[3], const float b[3])
{
	const float dx = a[0] - b[0];
	const float dy = a[1] - b[1];
	const float dz = a[2] - b[2];
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

float Dist2DSq(const float a[3], const float b[3])
{
	const float dx = a[0] - b[0];
	const float dy = a[1] - b[1];
	return dx * dx + dy * dy;
}

} // namespace

bool DetourRuntime::LoadFromMemory(const uint8_t* data, size_t size, std::string& err)
{
	Clear();

	auto mesh = std::make_unique<dtNavMesh>();
	dfnav::Header hdr{};
	if (!dfnav::Read(data, size, *mesh, err, &hdr))
		return false;

	auto query = std::make_unique<dtNavMeshQuery>();
	if (dtStatusFailed(query->init(mesh.get(), kMaxQueryNodes)))
	{
		err = "dtNavMeshQuery::init failed";
		return false;
	}

	uint32_t polys = 0;
	const dtNavMesh* cmesh = mesh.get();
	for (int i = 0; i < cmesh->getMaxTiles(); ++i)
	{
		const dtMeshTile* t = cmesh->getTile(i);
		if (t && t->header)
			polys += (uint32_t)t->header->polyCount;
	}

	m_mesh = std::move(mesh);
	m_query = std::move(query);
	m_tileCount = hdr.numTiles;
	m_polyCount = polys;
	m_loaded = true;
	BuildConnectedComponents();
	return true;
}

void DetourRuntime::Clear()
{
	m_query.reset();
	m_mesh.reset();
	m_tilePolyOffset.clear();
	m_tilePolyCount.clear();
	m_polyComponent.clear();
	m_loaded = false;
	m_tileCount = 0;
	m_polyCount = 0;
}

int DetourRuntime::PolyLinearIndex(dtPolyRef ref) const
{
	if (!m_loaded || !m_mesh || ref == 0)
		return -1;
	unsigned int salt = 0, it = 0, ip = 0;
	m_mesh->decodePolyId(ref, salt, it, ip);
	if (it >= m_tilePolyOffset.size() || ip >= m_tilePolyCount[it])
		return -1;
	return (int)(m_tilePolyOffset[it] + ip);
}

uint32_t DetourRuntime::PolyComponent(dtPolyRef ref) const
{
	const int idx = PolyLinearIndex(ref);
	if (idx < 0 || (size_t)idx >= m_polyComponent.size())
		return 0;
	return m_polyComponent[(size_t)idx];
}

void DetourRuntime::BuildConnectedComponents()
{
	m_tilePolyOffset.clear();
	m_tilePolyCount.clear();
	m_polyComponent.clear();
	if (!m_mesh)
		return;

	const dtNavMesh* cmesh = m_mesh.get();
	const int maxTiles = cmesh->getMaxTiles();
	m_tilePolyOffset.assign((size_t)maxTiles, 0);
	m_tilePolyCount.assign((size_t)maxTiles, 0);

	uint32_t total = 0;
	for (int ti = 0; ti < maxTiles; ++ti)
	{
		const dtMeshTile* t = cmesh->getTile(ti);
		if (t && t->header && t->header->polyCount > 0)
		{
			m_tilePolyOffset[(size_t)ti] = total;
			m_tilePolyCount[(size_t)ti] = (uint32_t)t->header->polyCount;
			total += (uint32_t)t->header->polyCount;
		}
	}
	if (total == 0)
		return;

	m_polyComponent.assign((size_t)total, 0);
	std::vector<dtPolyRef> queue;
	queue.reserve(256);

	uint32_t nextComp = 0;
	for (int ti = 0; ti < maxTiles; ++ti)
	{
		const dtMeshTile* t = cmesh->getTile(ti);
		if (!t || !t->header || t->header->polyCount <= 0)
			continue;
		const dtPolyRef baseRef = cmesh->getPolyRefBase(t);
		for (int pi = 0; pi < t->header->polyCount; ++pi)
		{
			const uint32_t lin = m_tilePolyOffset[(size_t)ti] + (uint32_t)pi;
			if (m_polyComponent[lin] != 0)
				continue;
			const dtPolyRef startRef = baseRef | (dtPolyRef)pi;
			const dtPoly& sp = t->polys[pi];
			if ((sp.flags & m_filter.getIncludeFlags()) == 0 || (sp.flags & m_filter.getExcludeFlags()) != 0)
				continue;

			++nextComp;
			m_polyComponent[lin] = nextComp;
			queue.clear();
			queue.push_back(startRef);

			for (size_t qh = 0; qh < queue.size(); ++qh)
			{
				const dtPolyRef curRef = queue[qh];
				const dtMeshTile* curTile = nullptr;
				const dtPoly* curPoly = nullptr;
				if (dtStatusFailed(cmesh->getTileAndPolyByRef(curRef, &curTile, &curPoly)) || !curTile || !curPoly)
					continue;
				for (unsigned int k = curPoly->firstLink; k != DT_NULL_LINK; k = curTile->links[k].next)
				{
					const dtPolyRef nr = curTile->links[k].ref;
					if (nr == 0)
						continue;
					const int nIdx = PolyLinearIndex(nr);
					if (nIdx < 0 || m_polyComponent[(size_t)nIdx] != 0)
						continue;
					const dtMeshTile* nTile = nullptr;
					const dtPoly* nPoly = nullptr;
					if (dtStatusFailed(cmesh->getTileAndPolyByRef(nr, &nTile, &nPoly)) || !nTile || !nPoly)
						continue;
					if ((nPoly->flags & m_filter.getIncludeFlags()) == 0 || (nPoly->flags & m_filter.getExcludeFlags()) != 0)
						continue;
					m_polyComponent[(size_t)nIdx] = nextComp;
					queue.push_back(nr);
				}
			}
		}
	}
}

bool DetourRuntime::FindNearestPoly(const float posZ[3],
									dtPolyRef& outRef,
									float outPtZ[3],
									float searchXY,
									float searchZ) const
{
	outRef = 0;
	if (!m_loaded)
		return false;

	float rcPos[3];
	dfnav::ZUpToRecast(posZ, rcPos);
	const float ext[3] = { searchXY, searchZ, searchXY };
	float rcOut[3] = { 0.0f, 0.0f, 0.0f };
	if (dtStatusFailed(m_query->findNearestPoly(rcPos, ext, &m_filter, &outRef, rcOut)) || outRef == 0)
	{
		// Widen vertical/horizontal search once for elevated spawns or slopes.
		const float wideExt[3] = { searchXY * 3.0f, searchZ * 2.0f, searchXY * 3.0f };
		if (dtStatusFailed(m_query->findNearestPoly(rcPos, wideExt, &m_filter, &outRef, rcOut)) || outRef == 0)
			return false;
	}
	dfnav::RecastToZUp(rcOut, outPtZ);
	return true;
}

bool DetourRuntime::GetPolyCenter(dtPolyRef ref, float outPtZ[3]) const
{
	if (!m_loaded || ref == 0)
		return false;

	const dtMeshTile* tile = nullptr;
	const dtPoly* poly = nullptr;
	if (dtStatusFailed(m_mesh->getTileAndPolyByRef(ref, &tile, &poly)) || !tile || !poly || poly->vertCount == 0)
		return false;

	float c[3] = { 0.0f, 0.0f, 0.0f };
	for (unsigned char i = 0; i < poly->vertCount; ++i)
	{
		const float* v = &tile->verts[poly->verts[i] * 3];
		c[0] += v[0];
		c[1] += v[1];
		c[2] += v[2];
	}
	const float inv = 1.0f / (float)poly->vertCount;
	c[0] *= inv;
	c[1] *= inv;
	c[2] *= inv;
	dfnav::RecastToZUp(c, outPtZ);
	return true;
}

dtPolyRef DetourRuntime::ChooseRandomNeighbor(dtPolyRef ref, float (*frand)()) const
{
	if (!m_loaded || ref == 0)
		return 0;

	const dtMeshTile* tile = nullptr;
	const dtPoly* poly = nullptr;
	if (dtStatusFailed(m_mesh->getTileAndPolyByRef(ref, &tile, &poly)) || !tile || !poly)
		return 0;

	dtPolyRef neighbors[32];
	int count = 0;
	for (unsigned int k = poly->firstLink; k != DT_NULL_LINK && count < 32; k = tile->links[k].next)
	{
		const dtPolyRef nr = tile->links[k].ref;
		if (nr != 0 && nr != ref)
			neighbors[count++] = nr;
	}
	if (count == 0)
		return ref;
	const float r = frand ? std::clamp(frand(), 0.0f, 0.9999f) : 0.0f;
	return neighbors[(int)(r * (float)count)];
}

bool DetourRuntime::FindStraightPath(const float startZ[3],
									 const float goalZ[3],
									 float* outCornersZ,
									 int maxCorners,
									 int& outCount,
									 bool* outPartial) const
{
	outCount = 0;
	if (outPartial)
		*outPartial = true;
	if (!m_loaded || !outCornersZ || maxCorners <= 0)
		return false;

	dtPolyRef sRef = 0, gRef = 0;
	float sPtZ[3], gPtZ[3];
	if (!FindNearestPoly(startZ, sRef, sPtZ) || !FindNearestPoly(goalZ, gRef, gPtZ))
		return false;

	// Fast O(1) rejection when start and goal lie on disconnected navmesh islands
	// so unreachable goals never exhaust the 2048-node A* search.
	if (sRef != gRef)
	{
		const uint32_t cs = PolyComponent(sRef);
		const uint32_t cg = PolyComponent(gRef);
		if (cs == 0 || cs != cg)
			return false;
	}

	float sRc[3], gRc[3];
	dfnav::ZUpToRecast(sPtZ, sRc);
	dfnav::ZUpToRecast(gPtZ, gRc);

	dtPolyRef polys[kMaxPolyPath];
	int nPolys = 0;
	const dtStatus pathSt = m_query->findPath(sRef, gRef, sRc, gRc, &m_filter, polys, &nPolys, kMaxPolyPath);
	if (dtStatusFailed(pathSt) || nPolys <= 0)
		return false;

	const bool partial = (polys[nPolys - 1] != gRef);
	if (outPartial)
		*outPartial = partial;

	float endRc[3];
	std::memcpy(endRc, gRc, sizeof(endRc));
	if (partial)
		m_query->closestPointOnPoly(polys[nPolys - 1], gRc, endRc, nullptr);

	const int cap = std::min(maxCorners, kMaxPolyPath);
	float straightRc[kMaxPolyPath * 3];
	int nStraight = 0;
	if (dtStatusFailed(m_query->findStraightPath(sRc, endRc, polys, nPolys, straightRc, nullptr, nullptr, &nStraight,
												 cap)) ||
		nStraight <= 0)
	{
		return false;
	}

	for (int i = 0; i < nStraight; ++i)
		dfnav::RecastToZUp(&straightRc[i * 3], &outCornersZ[i * 3]);
	outCount = nStraight;
	return true;
}

bool DetourRuntime::AreConnected(const float aZ[3], const float bZ[3]) const
{
	if (!m_loaded)
		return true;

	dtPolyRef aRef = 0, bRef = 0;
	float aPtZ[3], bPtZ[3];
	if (!FindNearestPoly(aZ, aRef, aPtZ) || !FindNearestPoly(bZ, bRef, bPtZ))
		return false;
	if (aRef == bRef)
		return true;

	const uint32_t ca = PolyComponent(aRef);
	const uint32_t cb = PolyComponent(bRef);
	return ca != 0 && ca == cb;
}

int DetourRuntime::EstimatePathCost(dtPolyRef startRef, dtPolyRef goalRef) const
{
	if (!m_loaded || startRef == 0 || goalRef == 0)
		return kInfiniteCost;
	if (startRef == goalRef)
		return 0;

	const uint32_t cs = PolyComponent(startRef);
	const uint32_t cg = PolyComponent(goalRef);
	if (cs == 0 || cs != cg)
		return kInfiniteCost;

	float sZ[3], gZ[3], sRc[3], gRc[3];
	if (!GetPolyCenter(startRef, sZ) || !GetPolyCenter(goalRef, gZ))
		return kInfiniteCost;
	dfnav::ZUpToRecast(sZ, sRc);
	dfnav::ZUpToRecast(gZ, gRc);

	dtPolyRef polys[kMaxPolyPath];
	int nPolys = 0;
	if (dtStatusFailed(m_query->findPath(startRef, goalRef, sRc, gRc, &m_filter, polys, &nPolys, kMaxPolyPath)) ||
		nPolys <= 0 || polys[nPolys - 1] != goalRef)
	{
		return kInfiniteCost;
	}

	float total = 0.0f;
	float prev[3] = { sZ[0], sZ[1], sZ[2] };
	for (int i = 1; i < nPolys; ++i)
	{
		float cur[3];
		if (GetPolyCenter(polys[i], cur))
		{
			total += Dist3(prev, cur);
			std::memcpy(prev, cur, sizeof(prev));
		}
	}
	return (int)total;
}

bool DetourRuntime::SafePathExists(const float startZ[3],
								   const float goalZ[3],
								   const float dangerZ[3],
								   float dangerDist) const
{
	if (!m_loaded)
		return true;
	if (!AreConnected(startZ, goalZ))
		return false;

	float corners[64 * 3];
	int count = 0;
	bool partial = true;
	if (!FindStraightPath(startZ, goalZ, corners, 64, count, &partial) || partial || count <= 0)
		return false;

	const float minSq = dangerDist * dangerDist;
	for (int i = 0; i < count; ++i)
	{
		if (Dist2DSq(&corners[i * 3], dangerZ) < minSq)
			return false;
	}
	return true;
}

bool DetourRuntime::FindRandomPointAround(const float originZ[3],
										  float radius,
										  float outPtZ[3],
										  float (*frand)()) const
{
	if (!m_loaded || !frand)
		return false;

	dtPolyRef ref = 0;
	float ptZ[3];
	if (!FindNearestPoly(originZ, ref, ptZ))
		return false;

	float rcOrg[3], rcOut[3];
	dfnav::ZUpToRecast(ptZ, rcOrg);
	dtPolyRef rndRef = 0;
	if (dtStatusFailed(m_query->findRandomPointAroundCircle(ref, rcOrg, radius, &m_filter, frand, &rndRef, rcOut)) ||
		rndRef == 0)
	{
		return false;
	}
	dfnav::RecastToZUp(rcOut, outPtZ);
	return true;
}

bool DetourRuntime::FindFarthestPointFrom(const float originZ[3],
										  const float threatZ[3],
										  float searchRadius,
										  float outPtZ[3],
										  float (*frand)()) const
{
	if (!m_loaded || !frand)
		return false;

	float bestDistSq = -1.0f;
	float bestPt[3] = { originZ[0], originZ[1], originZ[2] };
	bool found = false;
	for (int i = 0; i < 8; ++i)
	{
		float cand[3];
		if (!FindRandomPointAround(originZ, searchRadius, cand, frand))
			continue;
		const float dSq = Dist2DSq(cand, threatZ);
		if (dSq > bestDistSq)
		{
			bestDistSq = dSq;
			std::memcpy(bestPt, cand, sizeof(bestPt));
			found = true;
		}
	}
	if (found)
		std::memcpy(outPtZ, bestPt, sizeof(bestPt));
	return found;
}

bool DetourRuntime::Raycast(const float startZ[3], const float endZ[3], float& outT) const
{
	outT = 0.0f;
	if (!m_loaded)
	{
		outT = 1.0f;
		return true;
	}

	dtPolyRef sRef = 0;
	float sPtZ[3];
	if (!FindNearestPoly(startZ, sRef, sPtZ))
		return false;

	float sRc[3], eRc[3], hitNormal[3];
	dfnav::ZUpToRecast(sPtZ, sRc);
	dfnav::ZUpToRecast(endZ, eRc);
	dtPolyRef visited[64];
	int nVisited = 0;
	if (dtStatusFailed(m_query->raycast(sRef, sRc, eRc, &m_filter, &outT, hitNormal, visited, &nVisited, 64)))
		return false;
	return true;
}

} // namespace df3::nav
