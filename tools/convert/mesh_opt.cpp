/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/mesh_opt.h"

#include "src/render/vulkan/utils/mikktspace/mikktspace.h"
#include "third_party/meshoptimizer/meshoptimizer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace df3convert
{

namespace
{

inline void VecCross(const float a[3], const float b[3], float out[3])
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

inline float VecNormalize(float v[3])
{
	const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	if (len > 1e-8f)
	{
		const float inv = 1.0f / len;
		v[0] *= inv;
		v[1] *= inv;
		v[2] *= inv;
	}
	return len;
}

struct MikkCtx
{
	const dfw::Cluster* cluster = nullptr;
	const std::vector<uint32_t>* indices = nullptr;
	std::vector<float>* tangents = nullptr; // 4 * V
	std::vector<uint32_t> counts;
};

int MikkGetNumFaces(const SMikkTSpaceContext* ctx)
{
	const auto* m = static_cast<const MikkCtx*>(ctx->m_pUserData);
	return (int)(m->indices->size() / 3);
}

int MikkGetNumVerts(const SMikkTSpaceContext*, const int)
{
	return 3;
}

void MikkGetPos(const SMikkTSpaceContext* ctx, float out[], const int face, const int vert)
{
	const auto* m = static_cast<const MikkCtx*>(ctx->m_pUserData);
	const uint32_t idx = (*m->indices)[(size_t)face * 3 + (size_t)vert];
	out[0] = m->cluster->positions[(size_t)idx * 3 + 0];
	out[1] = m->cluster->positions[(size_t)idx * 3 + 1];
	out[2] = m->cluster->positions[(size_t)idx * 3 + 2];
}

void MikkGetNormal(const SMikkTSpaceContext* ctx, float out[], const int face, const int vert)
{
	const auto* m = static_cast<const MikkCtx*>(ctx->m_pUserData);
	const uint32_t idx = (*m->indices)[(size_t)face * 3 + (size_t)vert];
	out[0] = m->cluster->normals[(size_t)idx * 3 + 0];
	out[1] = m->cluster->normals[(size_t)idx * 3 + 1];
	out[2] = m->cluster->normals[(size_t)idx * 3 + 2];
}

void MikkGetTexCoord(const SMikkTSpaceContext* ctx, float out[], const int face, const int vert)
{
	const auto* m = static_cast<const MikkCtx*>(ctx->m_pUserData);
	const uint32_t idx = (*m->indices)[(size_t)face * 3 + (size_t)vert];
	out[0] = m->cluster->uv0[(size_t)idx * 2 + 0];
	out[1] = m->cluster->uv0[(size_t)idx * 2 + 1];
}

void MikkSetTSpaceBasic(const SMikkTSpaceContext* ctx,
						const float tangent[],
						const float sign,
						const int face,
						const int vert)
{
	auto* m = static_cast<MikkCtx*>(ctx->m_pUserData);
	const uint32_t idx = (*m->indices)[(size_t)face * 3 + (size_t)vert];
	(*m->tangents)[(size_t)idx * 4 + 0] += tangent[0];
	(*m->tangents)[(size_t)idx * 4 + 1] += tangent[1];
	(*m->tangents)[(size_t)idx * 4 + 2] += tangent[2];
	(*m->tangents)[(size_t)idx * 4 + 3] += sign;
	m->counts[idx] += 1;
}

void ComputeClusterTangents(dfw::Cluster& cluster)
{
	const uint32_t vc = cluster.VertexCount();
	if (vc == 0 || cluster.lods.empty() || cluster.lods[0].indices.empty())
		return;

	cluster.tangents.assign((size_t)vc * 4, 0.0f);
	MikkCtx data;
	data.cluster = &cluster;
	data.indices = &cluster.lods[0].indices;
	data.tangents = &cluster.tangents;
	data.counts.assign(vc, 0);

	SMikkTSpaceInterface iface{};
	iface.m_getNumFaces = MikkGetNumFaces;
	iface.m_getNumVerticesOfFace = MikkGetNumVerts;
	iface.m_getPosition = MikkGetPos;
	iface.m_getNormal = MikkGetNormal;
	iface.m_getTexCoord = MikkGetTexCoord;
	iface.m_setTSpaceBasic = MikkSetTSpaceBasic;

	SMikkTSpaceContext ctx{};
	ctx.m_pInterface = &iface;
	ctx.m_pUserData = &data;
	genTangSpaceDefault(&ctx);

	for (uint32_t i = 0; i < vc; ++i)
	{
		float* t = &cluster.tangents[(size_t)i * 4];
		if (data.counts[i] > 0 && VecNormalize(t) > 1e-6f)
		{
			t[3] = (t[3] >= 0.0f) ? 1.0f : -1.0f;
		}
		else
		{
			const float* n = &cluster.normals[(size_t)i * 3];
			float up[3] = { 0.0f, 0.0f, 1.0f };
			if (std::fabs(n[2]) > 0.9f)
			{
				up[0] = 1.0f;
				up[2] = 0.0f;
			}
			VecCross(up, n, t);
			if (VecNormalize(t) <= 1e-6f)
			{
				t[0] = 1.0f;
				t[1] = 0.0f;
				t[2] = 0.0f;
			}
			t[3] = 1.0f;
		}
	}
	cluster.attrBits |= dfw::kAttrTangent;
}

} // namespace

void OptimizeCluster(dfw::Cluster& cluster, uint32_t lodLevels, bool computeTangents)
{
	const uint32_t vc = cluster.VertexCount();
	if (vc == 0 || cluster.lods.empty() || cluster.lods[0].indices.empty())
		return;

	if (computeTangents && ((cluster.attrBits & dfw::kAttrTangent) == 0 || cluster.tangents.size() != (size_t)vc * 4))
		ComputeClusterTangents(cluster);

	std::vector<meshopt_Stream> streams;
	streams.push_back({ cluster.positions.data(), 3 * sizeof(float), 3 * sizeof(float) });
	streams.push_back({ cluster.normals.data(), 3 * sizeof(float), 3 * sizeof(float) });
	streams.push_back({ cluster.uv0.data(), 2 * sizeof(float), 2 * sizeof(float) });
	if (cluster.attrBits & dfw::kAttrUv1)
		streams.push_back({ cluster.uv1.data(), 2 * sizeof(float), 2 * sizeof(float) });
	if (cluster.attrBits & dfw::kAttrUv2)
		streams.push_back({ cluster.uv2.data(), 2 * sizeof(float), 2 * sizeof(float) });
	if (cluster.attrBits & dfw::kAttrColor)
		streams.push_back({ cluster.colors.data(), 4 * sizeof(uint8_t), 4 * sizeof(uint8_t) });
	if (cluster.attrBits & dfw::kAttrTangent)
		streams.push_back({ cluster.tangents.data(), 4 * sizeof(float), 4 * sizeof(float) });

	auto& baseIndices = cluster.lods[0].indices;
	std::vector<unsigned int> remap(vc);
	const size_t uniqueVerts = meshopt_generateVertexRemapMulti(
		remap.data(), baseIndices.data(), baseIndices.size(), vc, streams.data(), streams.size());

	auto remapStreams = [&](const std::vector<unsigned int>& map, size_t newCount) {
		auto applyF = [&](std::vector<float>& vec, size_t comps) {
			std::vector<float> tmp(newCount * comps);
			meshopt_remapVertexBuffer(tmp.data(), vec.data(), vec.size() / comps, comps * sizeof(float), map.data());
			vec = std::move(tmp);
		};
		auto applyU8 = [&](std::vector<uint8_t>& vec, size_t comps) {
			std::vector<uint8_t> tmp(newCount * comps);
			meshopt_remapVertexBuffer(tmp.data(), vec.data(), vec.size() / comps, comps * sizeof(uint8_t), map.data());
			vec = std::move(tmp);
		};
		applyF(cluster.positions, 3);
		applyF(cluster.normals, 3);
		applyF(cluster.uv0, 2);
		if (cluster.attrBits & dfw::kAttrUv1)
			applyF(cluster.uv1, 2);
		if (cluster.attrBits & dfw::kAttrUv2)
			applyF(cluster.uv2, 2);
		if (cluster.attrBits & dfw::kAttrColor)
			applyU8(cluster.colors, 4);
		if (cluster.attrBits & dfw::kAttrTangent)
			applyF(cluster.tangents, 4);
	};

	meshopt_remapIndexBuffer(baseIndices.data(), baseIndices.data(), baseIndices.size(), remap.data());
	remapStreams(remap, uniqueVerts);

	meshopt_optimizeVertexCache(baseIndices.data(), baseIndices.data(), baseIndices.size(), uniqueVerts);
	meshopt_optimizeOverdraw(baseIndices.data(), baseIndices.data(), baseIndices.size(), cluster.positions.data(),
							 uniqueVerts, 3 * sizeof(float), 1.05f);

	std::vector<unsigned int> fetchRemap(uniqueVerts);
	const size_t fetchedVerts =
		meshopt_optimizeVertexFetchRemap(fetchRemap.data(), baseIndices.data(), baseIndices.size(), uniqueVerts);
	meshopt_remapIndexBuffer(baseIndices.data(), baseIndices.data(), baseIndices.size(), fetchRemap.data());
	remapStreams(fetchRemap, fetchedVerts);

	cluster.mins[0] = cluster.mins[1] = cluster.mins[2] = std::numeric_limits<float>::max();
	cluster.maxs[0] = cluster.maxs[1] = cluster.maxs[2] = -std::numeric_limits<float>::max();
	for (size_t i = 0; i < fetchedVerts; ++i)
	{
		for (int a = 0; a < 3; ++a)
		{
			const float v = cluster.positions[i * 3 + a];
			cluster.mins[a] = std::min(cluster.mins[a], v);
			cluster.maxs[a] = std::max(cluster.maxs[a], v);
		}
	}

	cluster.lods.resize(1);
	cluster.lods[0].maxError = 0.0f;
	const uint32_t clampedLods = std::min<uint32_t>(lodLevels, dfw::kMaxLods);
	if (clampedLods > 1 && cluster.lods[0].indices.size() >= 24)
	{
		cluster.lods.reserve(clampedLods);
		const float ratios[] = { 0.5f, 0.25f, 0.125f, 0.0625f, 0.04f, 0.02f, 0.01f };
		for (uint32_t li = 1; li < clampedLods; ++li)
		{
			const auto& lod0 = cluster.lods[0].indices;
			const float ratio = ratios[std::min<uint32_t>(li - 1, 6u)];
			const size_t targetIdx = std::max<size_t>(12, ((size_t)(lod0.size() * ratio) / 3) * 3);
			if (targetIdx >= cluster.lods.back().indices.size())
				break;

			std::vector<uint32_t> simp(lod0.size());
			float resultError = 0.0f;
			const size_t outCount = meshopt_simplify(
				simp.data(), lod0.data(), lod0.size(), cluster.positions.data(), fetchedVerts,
				3 * sizeof(float), targetIdx, 0.05f * (float)li, meshopt_SimplifyLockBorder, &resultError);
			if (outCount == 0 || outCount >= cluster.lods.back().indices.size())
				break;
			simp.resize(outCount);
			meshopt_optimizeVertexCache(simp.data(), simp.data(), simp.size(), fetchedVerts);

			dfw::Lod lod;
			lod.maxError = resultError;
			lod.indices = std::move(simp);
			cluster.lods.push_back(std::move(lod));
		}
	}
}

dfw::ColMesh BuildColMeshFromTris(const std::vector<float>& positions,
								  const std::vector<uint32_t>& indices,
								  uint32_t contentFlags,
								  uint32_t surfaceFlags,
								  uint32_t materialIdx)
{
	dfw::ColMesh cm;
	cm.contentFlags = contentFlags;
	cm.surfaceFlags = surfaceFlags;
	cm.materialIdx = materialIdx;
	cm.vertices = positions;
	cm.indices = indices;

	cm.mins[0] = cm.mins[1] = cm.mins[2] = std::numeric_limits<float>::max();
	cm.maxs[0] = cm.maxs[1] = cm.maxs[2] = -std::numeric_limits<float>::max();
	const size_t vc = cm.vertices.size() / 3;
	for (size_t i = 0; i < vc; ++i)
	{
		for (int a = 0; a < 3; ++a)
		{
			const float v = cm.vertices[i * 3 + a];
			cm.mins[a] = std::min(cm.mins[a], v);
			cm.maxs[a] = std::max(cm.maxs[a], v);
		}
	}
	if (vc == 0)
	{
		std::memset(cm.mins, 0, sizeof(cm.mins));
		std::memset(cm.maxs, 0, sizeof(cm.maxs));
	}

	const uint32_t triCount = (uint32_t)(cm.indices.size() / 3);
	std::vector<dfw::BvhItemBounds> triBounds;
	triBounds.reserve(triCount);
	for (uint32_t t = 0; t < triCount; ++t)
	{
		dfw::BvhItemBounds b;
		b.itemIndex = t;
		b.mins[0] = b.mins[1] = b.mins[2] = std::numeric_limits<float>::max();
		b.maxs[0] = b.maxs[1] = b.maxs[2] = -std::numeric_limits<float>::max();
		for (int k = 0; k < 3; ++k)
		{
			const uint32_t vi = cm.indices[(size_t)t * 3 + (size_t)k];
			for (int a = 0; a < 3; ++a)
			{
				const float v = cm.vertices[(size_t)vi * 3 + (size_t)a];
				b.mins[a] = std::min(b.mins[a], v);
				b.maxs[a] = std::max(b.maxs[a], v);
			}
		}
		triBounds.push_back(b);
	}
	dfw::BuildBvh(triBounds, cm.triBvh, cm.triOrder, 4);
	return cm;
}

} // namespace df3convert
