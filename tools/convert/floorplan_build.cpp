/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/floorplan_build.h"

#include "src/asset/dfnav.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <vector>

namespace df3convert
{
namespace
{

constexpr uint32_t kContentsSolid = 0x1u;
constexpr uint32_t kSurfSky = 0x4u;

struct RawTri
{
	float v[3][3];
	float z;
	int32_t cluster;
};

struct RawEdge
{
	float a[3];
	float b[3];
	float z;
	int32_t cluster;
	uint16_t flags = 0;
};

bool PointInBox(const float p[3], const float mins[3], const float maxs[3])
{
	return p[0] >= mins[0] && p[0] <= maxs[0] &&
		   p[1] >= mins[1] && p[1] <= maxs[1] &&
		   p[2] >= mins[2] && p[2] <= maxs[2];
}

int32_t FindWorldCluster(const dfw::World& world, float x, float y, float z)
{
	const dfw::AreaData& areas = world.areas;
	if (areas.cells.empty())
		return -1;

	const float p[3] = { x, y, z };
	int32_t bestCluster = -1;
	float bestVol = std::numeric_limits<float>::infinity();

	if (!areas.bvh.empty() && !areas.cellOrder.empty())
	{
		uint32_t stack[128];
		uint32_t sp = 0;
		stack[sp++] = 0u;
		while (sp > 0)
		{
			const dfw::BvhNode& node = areas.bvh[stack[--sp]];
			if (!PointInBox(p, node.mins, node.maxs))
				continue;
			if (node.left < 0)
			{
				const uint32_t first = (uint32_t)(~node.left);
				const uint32_t count = (uint32_t)node.right;
				for (uint32_t i = 0; i < count; ++i)
				{
					const uint32_t ci = areas.cellOrder[first + i];
					if (ci >= areas.cells.size())
						continue;
					const dfw::AreaCell& c = areas.cells[ci];
					if (!PointInBox(p, c.mins, c.maxs))
						continue;
					const float vol = (c.maxs[0] - c.mins[0]) * (c.maxs[1] - c.mins[1]) * (c.maxs[2] - c.mins[2]);
					if (vol < bestVol)
					{
						bestVol = vol;
						bestCluster = c.cluster;
					}
				}
			}
			else
			{
				if (sp + 2 <= 128)
				{
					stack[sp++] = (uint32_t)node.left;
					stack[sp++] = (uint32_t)node.right;
				}
			}
		}
		return bestCluster;
	}

	// Linear fallback when BVH is absent (e.g. small unit-test synthetic worlds).
	for (const dfw::AreaCell& c : areas.cells)
	{
		if (!PointInBox(p, c.mins, c.maxs))
			continue;
		const float vol = (c.maxs[0] - c.mins[0]) * (c.maxs[1] - c.mins[1]) * (c.maxs[2] - c.mins[2]);
		if (vol < bestVol)
		{
			bestVol = vol;
			bestCluster = c.cluster;
		}
	}
	return bestCluster;
}

struct VertexKey
{
	int32_t qx;
	int32_t qy;
	int32_t qz;
	bool operator==(const VertexKey& o) const { return qx == o.qx && qy == o.qy && qz == o.qz; }
};

struct VertexKeyHash
{
	size_t operator()(const VertexKey& k) const
	{
		const uint64_t a = (uint32_t)k.qx;
		const uint64_t b = (uint32_t)k.qy;
		const uint64_t c = (uint32_t)k.qz;
		return (size_t)((a * 0x9E3779B185EBCA87ULL) ^ (b * 0xC2B2AE3D27D4EB4FULL) ^ (c * 0x165667B19E3779F9ULL));
	}
};

struct EdgePairKey
{
	uint32_t a;
	uint32_t b;
	bool operator==(const EdgePairKey& o) const { return a == o.a && b == o.b; }
};

struct EdgePairHash
{
	size_t operator()(const EdgePairKey& k) const
	{
		return (size_t)(((uint64_t)k.a << 32) ^ (uint64_t)k.b);
	}
};

std::vector<dfmap::Floor> ClusterFloors(std::vector<float>& zs, float gapZ, uint32_t maxFloors)
{
	std::vector<dfmap::Floor> floors;
	if (zs.empty())
		return floors;

	std::sort(zs.begin(), zs.end());

	struct Bucket
	{
		float minZ;
		float maxZ;
		double sumZ;
		size_t count;
	};
	std::vector<Bucket> buckets;
	buckets.push_back({ zs[0], zs[0], zs[0], 1 });
	for (size_t i = 1; i < zs.size(); ++i)
	{
		if (zs[i] - buckets.back().maxZ > gapZ)
		{
			buckets.push_back({ zs[i], zs[i], zs[i], 1 });
		}
		else
		{
			buckets.back().maxZ = zs[i];
			buckets.back().sumZ += zs[i];
			buckets.back().count += 1;
		}
	}

	// Merge closest adjacent floor buckets if count exceeds maxFloors.
	const uint32_t cap = std::max<uint32_t>(1u, std::min<uint32_t>(maxFloors, dfmap::kMaxFloors));
	while (buckets.size() > cap)
	{
		size_t bestIdx = 0;
		float bestGap = std::numeric_limits<float>::infinity();
		for (size_t i = 0; i + 1 < buckets.size(); ++i)
		{
			const float g = buckets[i + 1].minZ - buckets[i].maxZ;
			if (g < bestGap)
			{
				bestGap = g;
				bestIdx = i;
			}
		}
		buckets[bestIdx].maxZ = buckets[bestIdx + 1].maxZ;
		buckets[bestIdx].sumZ += buckets[bestIdx + 1].sumZ;
		buckets[bestIdx].count += buckets[bestIdx + 1].count;
		buckets.erase(buckets.begin() + (ptrdiff_t)(bestIdx + 1));
	}

	floors.reserve(buckets.size());
	for (const Bucket& b : buckets)
	{
		dfmap::Floor f;
		f.minZ = b.minZ;
		f.maxZ = b.maxZ;
		f.meanZ = (float)(b.sumZ / (double)b.count);
		floors.push_back(f);
	}
	return floors;
}

bool ExtractFromNavMesh(const dfw::World& world,
						const dtNavMesh& navMesh,
						std::vector<RawTri>& tris,
						std::vector<RawEdge>& edges,
						uint32_t& outPolyCount)
{
	outPolyCount = 0;
	const int maxTiles = navMesh.getMaxTiles();
	for (int ti = 0; ti < maxTiles; ++ti)
	{
		const dtMeshTile* tile = navMesh.getTile(ti);
		if (!tile || !tile->header)
			continue;

		const int polyCount = tile->header->polyCount;
		for (int pi = 0; pi < polyCount; ++pi)
		{
			const dtPoly& poly = tile->polys[pi];
			if (poly.getType() != DT_POLYTYPE_GROUND || poly.vertCount < 3)
				continue;

			++outPolyCount;

			float pts[DT_VERTS_PER_POLYGON][3];
			float cx = 0.0f, cy = 0.0f, cz = 0.0f;
			for (int k = 0; k < poly.vertCount; ++k)
			{
				const float* rv = &tile->verts[poly.verts[k] * 3];
				dfnav::RecastToZUp(rv, pts[k]);
				cx += pts[k][0];
				cy += pts[k][1];
				cz += pts[k][2];
			}
			const float invN = 1.0f / (float)poly.vertCount;
			cx *= invN;
			cy *= invN;
			cz *= invN;

			const int32_t cluster = FindWorldCluster(world, cx, cy, cz + 24.0f);

			// Fan-triangulate convex Detour polygon.
			for (int k = 1; k + 1 < poly.vertCount; ++k)
			{
				RawTri rt;
				rt.v[0][0] = pts[0][0];     rt.v[0][1] = pts[0][1];     rt.v[0][2] = pts[0][2];
				rt.v[1][0] = pts[k][0];     rt.v[1][1] = pts[k][1];     rt.v[1][2] = pts[k][2];
				rt.v[2][0] = pts[k + 1][0]; rt.v[2][1] = pts[k + 1][1]; rt.v[2][2] = pts[k + 1][2];
				rt.z = cz;
				rt.cluster = cluster;
				tris.push_back(rt);
			}

			// Boundary wall contours: edges with no neighbour (neis == 0).
			for (int k = 0; k < poly.vertCount; ++k)
			{
				if (poly.neis[k] != 0)
					continue;
				const int next = (k + 1) % poly.vertCount;
				RawEdge re;
				re.a[0] = pts[k][0];    re.a[1] = pts[k][1];    re.a[2] = pts[k][2];
				re.b[0] = pts[next][0]; re.b[1] = pts[next][1]; re.b[2] = pts[next][2];
				re.z = 0.5f * (pts[k][2] + pts[next][2]);
				re.cluster = cluster;
				edges.push_back(re);
			}
		}
	}
	return !tris.empty();
}

void ExtractFromColMeshes(const dfw::World& world,
						  float minWalkableNz,
						  float vertexSnap,
						  std::vector<RawTri>& tris,
						  std::vector<RawEdge>& edges,
						  uint32_t& outColTris)
{
	outColTris = 0;
	const uint32_t firstMesh = world.models.empty() ? 0u : world.models[0].firstColMesh;
	const uint32_t meshCount = world.models.empty()
		? (uint32_t)world.collision.meshes.size()
		: world.models[0].colMeshCount;

	const float invSnap = (vertexSnap > 0.0f) ? (1.0f / vertexSnap) : 2.0f;
	struct Vert3Key
	{
		int32_t qx, qy, qz;
		bool operator==(const Vert3Key& o) const { return qx == o.qx && qy == o.qy && qz == o.qz; }
	};
	struct Vert3Hash
	{
		size_t operator()(const Vert3Key& k) const
		{
			const uint64_t a = (uint32_t)k.qx;
			const uint64_t b = (uint32_t)k.qy;
			const uint64_t c = (uint32_t)k.qz;
			return (size_t)((a * 0x9E3779B185EBCA87ULL) ^ (b * 0xC2B2AE3D27D4EB4FULL) ^ (c * 0x165667B19E3779F9ULL));
		}
	};
	std::unordered_map<Vert3Key, uint32_t, Vert3Hash> tmpVertMap;
	std::vector<dfmap::Vertex> tmpVerts;
	auto getTmpVert = [&](float x, float y, float z) -> uint32_t {
		const Vert3Key k{
			(int32_t)std::lround(x * invSnap),
			(int32_t)std::lround(y * invSnap),
			(int32_t)std::lround(z * invSnap)
		};
		auto it = tmpVertMap.find(k);
		if (it != tmpVertMap.end())
			return it->second;
		const uint32_t idx = (uint32_t)tmpVerts.size();
		tmpVerts.push_back({ x, y, z });
		tmpVertMap.emplace(k, idx);
		return idx;
	};

	struct EdgeAcc
	{
		uint32_t count = 0;
		float z = 0.0f;
		int32_t cluster = -1;
	};
	std::unordered_map<EdgePairKey, EdgeAcc, EdgePairHash> edgeCounts;

	for (uint32_t mi = 0; mi < meshCount; ++mi)
	{
		const uint32_t idx = firstMesh + mi;
		if (idx >= world.collision.meshes.size())
			break;
		const dfw::ColMesh& m = world.collision.meshes[idx];
		if ((m.surfaceFlags & kSurfSky) != 0 || (m.contentFlags & kContentsSolid) == 0)
			continue;

		const size_t triCount = m.indices.size() / 3u;
		for (size_t t = 0; t < triCount; ++t)
		{
			const uint32_t i0 = m.indices[t * 3 + 0];
			const uint32_t i1 = m.indices[t * 3 + 1];
			const uint32_t i2 = m.indices[t * 3 + 2];
			if ((size_t)i0 * 3 + 2 >= m.vertices.size() ||
				(size_t)i1 * 3 + 2 >= m.vertices.size() ||
				(size_t)i2 * 3 + 2 >= m.vertices.size())
			{
				continue;
			}
			const float* p0 = &m.vertices[i0 * 3];
			const float* p1 = &m.vertices[i1 * 3];
			const float* p2 = &m.vertices[i2 * 3];

			// Q3/DFW ColMesh uses CW front-face winding: outward normal = cross(v, u).
			const float ux = p1[0] - p0[0], uy = p1[1] - p0[1], uz = p1[2] - p0[2];
			const float vx = p2[0] - p0[0], vy = p2[1] - p0[1], vz = p2[2] - p0[2];
			const float nx = vy * uz - vz * uy;
			const float ny = vz * ux - vx * uz;
			const float nz = vx * uy - vy * ux;
			const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
			if (len < 1e-4f || (nz / len) < minWalkableNz)
				continue;

			++outColTris;
			const float cx = (p0[0] + p1[0] + p2[0]) / 3.0f;
			const float cy = (p0[1] + p1[1] + p2[1]) / 3.0f;
			const float cz = (p0[2] + p1[2] + p2[2]) / 3.0f;
			const int32_t cluster = FindWorldCluster(world, cx, cy, cz + 24.0f);

			RawTri rt;
			rt.v[0][0] = p0[0]; rt.v[0][1] = p0[1]; rt.v[0][2] = p0[2];
			rt.v[1][0] = p1[0]; rt.v[1][1] = p1[1]; rt.v[1][2] = p1[2];
			rt.v[2][0] = p2[0]; rt.v[2][1] = p2[1]; rt.v[2][2] = p2[2];
			rt.z = cz;
			rt.cluster = cluster;
			tris.push_back(rt);

			const uint32_t tv[3] = {
				getTmpVert(p0[0], p0[1], p0[2]),
				getTmpVert(p1[0], p1[1], p1[2]),
				getTmpVert(p2[0], p2[1], p2[2])
			};
			for (int e = 0; e < 3; ++e)
			{
				uint32_t a = tv[e], b = tv[(e + 1) % 3];
				if (a == b)
					continue;
				if (a > b)
					std::swap(a, b);
				EdgeAcc& acc = edgeCounts[{ a, b }];
				acc.count += 1;
				acc.z = cz;
				acc.cluster = cluster;
			}
		}
	}

	for (const auto& kv : edgeCounts)
	{
		if (kv.second.count != 1u)
			continue;
		const dfmap::Vertex& va = tmpVerts[kv.first.a];
		const dfmap::Vertex& vb = tmpVerts[kv.first.b];
		RawEdge re;
		re.a[0] = va.x; re.a[1] = va.y; re.a[2] = va.z;
		re.b[0] = vb.x; re.b[1] = vb.y; re.b[2] = vb.z;
		re.z = kv.second.z;
		re.cluster = kv.second.cluster;
		edges.push_back(re);
	}
}

void ExtractSilhouetteEdges(const dfw::World& world,
							uint32_t maxEdges,
							std::vector<RawEdge>& outEdges)
{
	if (world.clusters.empty() || maxEdges == 0u)
		return;

	constexpr float kGridSnap = 64.0f;
	constexpr float kInvSnap = 1.0f / kGridSnap;
	constexpr float kMinEdgeLenSq = 96.0f * 96.0f;

	std::unordered_map<VertexKey, uint32_t, VertexKeyHash> vmap;
	std::vector<dfmap::Vertex> verts;
	auto intern = [&](float x, float y, float z) -> uint32_t {
		const VertexKey k{
			(int32_t)std::lround(x * kInvSnap),
			(int32_t)std::lround(y * kInvSnap),
			(int32_t)std::lround(z * kInvSnap)
		};
		auto it = vmap.find(k);
		if (it != vmap.end())
			return it->second;
		const uint32_t idx = (uint32_t)verts.size();
		verts.push_back({ x, y, z });
		vmap.emplace(k, idx);
		return idx;
	};

	struct SilEdgeAcc
	{
		uint32_t count = 0;
		float n0[3] = { 0.0f, 0.0f, 0.0f };
		float n1[3] = { 0.0f, 0.0f, 0.0f };
	};
	std::unordered_map<EdgePairKey, SilEdgeAcc, EdgePairHash> edgeMap;

	for (const dfw::Cluster& cl : world.clusters)
	{
		if (cl.modelIdx != 0u || cl.lods.empty())
			continue;
		if ((cl.surfaceFlags & (dfw::kSurfSky | dfw::kSurfNoDraw)) != 0u)
			continue;
		const auto& idx = cl.lods[0].indices;
		const size_t vc = cl.positions.size() / 3u;
		for (size_t t = 0; t + 2 < idx.size(); t += 3u)
		{
			const uint32_t i0 = idx[t + 0];
			const uint32_t i1 = idx[t + 1];
			const uint32_t i2 = idx[t + 2];
			if (i0 >= vc || i1 >= vc || i2 >= vc)
				continue;
			const float* p0 = &cl.positions[i0 * 3];
			const float* p1 = &cl.positions[i1 * 3];
			const float* p2 = &cl.positions[i2 * 3];
			const float ux = p1[0] - p0[0], uy = p1[1] - p0[1], uz = p1[2] - p0[2];
			const float vx = p2[0] - p0[0], vy = p2[1] - p0[1], vz = p2[2] - p0[2];
			float nx = uy * vz - uz * vy;
			float ny = uz * vx - ux * vz;
			float nz = ux * vy - uy * vx;
			const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
			if (len < 1e-3f)
				continue;
			nx /= len; ny /= len; nz /= len;

			const uint32_t tv[3] = {
				intern(p0[0], p0[1], p0[2]),
				intern(p1[0], p1[1], p1[2]),
				intern(p2[0], p2[1], p2[2])
			};
			for (int e = 0; e < 3; ++e)
			{
				uint32_t a = tv[e], b = tv[(e + 1) % 3];
				if (a == b)
					continue;
				if (a > b)
					std::swap(a, b);
				SilEdgeAcc& acc = edgeMap[{ a, b }];
				if (acc.count == 0u)
				{
					acc.n0[0] = nx; acc.n0[1] = ny; acc.n0[2] = nz;
				}
				else if (acc.count == 1u)
				{
					acc.n1[0] = nx; acc.n1[1] = ny; acc.n1[2] = nz;
				}
				acc.count += 1u;
			}
		}
	}

	struct RankedEdge
	{
		uint32_t a, b;
		float lenSq;
	};
	std::vector<RankedEdge> ranked;
	ranked.reserve(edgeMap.size());
	for (const auto& kv : edgeMap)
	{
		const SilEdgeAcc& acc = kv.second;
		bool keep = (acc.count == 1u);
		if (acc.count == 2u)
		{
			const float dot = acc.n0[0] * acc.n1[0] + acc.n0[1] * acc.n1[1] + acc.n0[2] * acc.n1[2];
			if (dot < 0.72f)
				keep = true;
		}
		if (!keep)
			continue;
		const dfmap::Vertex& va = verts[kv.first.a];
		const dfmap::Vertex& vb = verts[kv.first.b];
		const float dx = vb.x - va.x, dy = vb.y - va.y, dz = vb.z - va.z;
		const float lenSq = dx * dx + dy * dy + dz * dz;
		if (lenSq < kMinEdgeLenSq)
			continue;
		ranked.push_back({ kv.first.a, kv.first.b, lenSq });
	}
	if (ranked.size() > maxEdges)
	{
		std::partial_sort(ranked.begin(), ranked.begin() + maxEdges, ranked.end(),
						  [](const RankedEdge& l, const RankedEdge& r) { return l.lenSq > r.lenSq; });
		ranked.resize(maxEdges);
	}
	for (const RankedEdge& r : ranked)
	{
		const dfmap::Vertex& va = verts[r.a];
		const dfmap::Vertex& vb = verts[r.b];
		RawEdge re;
		re.a[0] = va.x; re.a[1] = va.y; re.a[2] = va.z;
		re.b[0] = vb.x; re.b[1] = vb.y; re.b[2] = vb.z;
		re.z = 0.5f * (va.z + vb.z);
		re.cluster = -1;
		re.flags = dfmap::kEdgeFlagExteriorSilhouette;
		outEdges.push_back(re);
	}
}

bool TryGetEntityOrigin(const dfw::Entity& ent, float outOrigin[3])
{
	for (const dfw::EntityProp& prop : ent.props)
	{
		if (prop.key == "origin")
		{
			if (prop.type == dfw::EntityPropType::Vec3 || prop.type == dfw::EntityPropType::Vec4)
			{
				outOrigin[0] = prop.vecVal[0];
				outOrigin[1] = prop.vecVal[1];
				outOrigin[2] = prop.vecVal[2];
				return true;
			}
			if (prop.type == dfw::EntityPropType::String)
			{
				if (std::sscanf(prop.strVal.c_str(), "%f %f %f",
						&outOrigin[0], &outOrigin[1], &outOrigin[2]) == 3)
				{
					return true;
				}
			}
		}
	}
	return false;
}

const char* FindEntityStringProp(const dfw::Entity& ent, const char* key)
{
	for (const dfw::EntityProp& prop : ent.props)
	{
		if (prop.key == key && !prop.strVal.empty())
			return prop.strVal.c_str();
	}
	return nullptr;
}

} // namespace

bool BuildFloorplanFromWorld(const dfw::World& world,
							 const dtNavMesh* navMesh,
							 const FloorplanBuildOptions& opt,
							 dfmap::Floorplan& outPlan,
							 FloorplanBuildStats* stats,
							 std::string& err)
{
	FloorplanBuildStats localStats;
	std::vector<RawTri> rawTris;
	std::vector<RawEdge> rawEdges;

	if (navMesh && ExtractFromNavMesh(world, *navMesh, rawTris, rawEdges, localStats.sourceNavPolys))
	{
		localStats.usedNavMesh = true;
	}
	else
	{
		rawTris.clear();
		rawEdges.clear();
		ExtractFromColMeshes(world, opt.minWalkableNz, opt.vertexSnap, rawTris, rawEdges, localStats.sourceColTris);
		localStats.usedNavMesh = false;
	}

	if (rawTris.empty())
	{
		err = "floorplan: no walkable geometry found in navmesh or ColMesh";
		return false;
	}

	std::vector<float> allZ;
	allZ.reserve(rawTris.size());
	for (const RawTri& rt : rawTris)
		allZ.push_back(rt.z);

	dfmap::Floorplan plan;
	plan.floors = ClusterFloors(allZ, opt.floorGapZ, opt.maxFloors);

	const bool is3D = (opt.mode == FloorplanMode::Mode3D);
	if (is3D && opt.includeSilhouette && plan.floors.size() >= 2u && !world.clusters.empty())
		ExtractSilhouetteEdges(world, opt.maxSilhouetteEdges, rawEdges);

	const float invSnap = (opt.vertexSnap > 0.0f) ? (1.0f / opt.vertexSnap) : 2.0f;
	std::unordered_map<VertexKey, uint32_t, VertexKeyHash> vertMap;
	vertMap.reserve(rawTris.size());

	auto internVert = [&](float x, float y, float z) -> uint32_t {
		const int32_t qz = is3D ? (int32_t)std::lround(z * invSnap) : 0;
		const VertexKey k{ (int32_t)std::lround(x * invSnap), (int32_t)std::lround(y * invSnap), qz };
		auto it = vertMap.find(k);
		if (it != vertMap.end())
			return it->second;
		const uint32_t idx = (uint32_t)plan.verts.size();
		plan.verts.push_back({ x, y, is3D ? z : 0.0f });
		vertMap.emplace(k, idx);
		return idx;
	};

	plan.tris.reserve(rawTris.size());
	for (const RawTri& rt : rawTris)
	{
		const uint32_t i0 = internVert(rt.v[0][0], rt.v[0][1], rt.v[0][2]);
		const uint32_t i1 = internVert(rt.v[1][0], rt.v[1][1], rt.v[1][2]);
		const uint32_t i2 = internVert(rt.v[2][0], rt.v[2][1], rt.v[2][2]);
		if (i0 == i1 || i1 == i2 || i2 == i0)
			continue;
		dfmap::Tri t;
		t.i0 = i0;
		t.i1 = i1;
		t.i2 = i2;
		t.floorIdx = (int16_t)dfmap::FloorForZ(plan, rt.z);
		t.cluster = rt.cluster;
		plan.tris.push_back(t);
	}

	plan.edges.reserve(rawEdges.size());
	for (const RawEdge& re : rawEdges)
	{
		const uint32_t v0 = internVert(re.a[0], re.a[1], re.a[2]);
		const uint32_t v1 = internVert(re.b[0], re.b[1], re.b[2]);
		if (v0 == v1)
			continue;
		dfmap::Edge e;
		e.v0 = v0;
		e.v1 = v1;
		e.floorIdx = (re.flags & dfmap::kEdgeFlagExteriorSilhouette)
			? (int16_t)-1
			: (int16_t)dfmap::FloorForZ(plan, re.z);
		e.flags = re.flags;
		e.cluster = re.cluster;
		plan.edges.push_back(e);
	}

	// Compute tight 2D/3D bounds over the floorplan geometry.
	float minX = std::numeric_limits<float>::infinity();
	float minY = std::numeric_limits<float>::infinity();
	float maxX = -std::numeric_limits<float>::infinity();
	float maxY = -std::numeric_limits<float>::infinity();
	for (const dfmap::Vertex& v : plan.verts)
	{
		if (v.x < minX) minX = v.x;
		if (v.y < minY) minY = v.y;
		if (v.x > maxX) maxX = v.x;
		if (v.y > maxY) maxY = v.y;
	}
	plan.boundsMin[0] = minX;
	plan.boundsMin[1] = minY;
	plan.boundsMin[2] = plan.floors.empty() ? world.info.boundsMin[2] : plan.floors.front().minZ;
	plan.boundsMax[0] = maxX;
	plan.boundsMax[1] = maxY;
	plan.boundsMax[2] = plan.floors.empty() ? world.info.boundsMax[2] : plan.floors.back().maxZ;

	// Extract static level markers (start / level exits).
	for (const dfw::Entity& ent : world.entityList)
	{
		dfmap::MarkerKind kind = dfmap::MarkerKind::Poi;
		const char* defaultLabel = nullptr;
		if (ent.classname == "info_player_start")
		{
			kind = dfmap::MarkerKind::Start;
			defaultLabel = "START";
		}
		else if (ent.classname == "target_level_change" || ent.classname == "trigger_changelevel")
		{
			kind = dfmap::MarkerKind::Exit;
			defaultLabel = FindEntityStringProp(ent, "mapname");
			if (!defaultLabel)
				defaultLabel = "EXIT";
		}
		else
		{
			continue;
		}

		float org[3] = {};
		if (!TryGetEntityOrigin(ent, org))
			continue;

		dfmap::Marker m;
		m.x = org[0];
		m.y = org[1];
		m.z = org[2];
		m.kind = kind;
		m.floorIdx = (int16_t)dfmap::FloorForZ(plan, org[2]);
		m.cluster = FindWorldCluster(world, org[0], org[1], org[2] + 24.0f);
		std::snprintf(m.label, sizeof(m.label), "%s", defaultLabel);
		plan.markers.push_back(m);
		if (plan.markers.size() >= dfmap::kMaxMarkers)
			break;
	}

	localStats.floors = (uint32_t)plan.floors.size();
	localStats.verts = (uint32_t)plan.verts.size();
	localStats.tris = (uint32_t)plan.tris.size();
	localStats.edges = (uint32_t)plan.edges.size();
	localStats.markers = (uint32_t)plan.markers.size();
	if (stats)
		*stats = localStats;

	outPlan = std::move(plan);
	return true;
}

} // namespace df3convert
