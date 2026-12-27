/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_TR_DFW_INSTANCING_H
#define DF3_RENDER_VULKAN_TR_DFW_INSTANCING_H

// MAP-01c: Pure C++ CPU culling, LOD selection, and 2-pass counting-sort
// batching for 3D vegetation & static prop instances stored in .dfw INST.
// Zero engine/Vulkan dependencies so dfw_instancing_test runs standalone.

#include "asset/dfw.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace df3::instancing
{

inline constexpr uint32_t kMaxInstanceLods = 4;
inline constexpr uint32_t kDefaultMaxGpuInstances = 32768;

// Per-instance precomputed .dfl 3D lightgrid radiance & dominant direction (ENG-45 / BUG-13).
struct InstanceLight
{
	float ambientLight[4] = { 0.0f, 0.0f, 0.0f, 0.0f }; // rgb = linear HDR ambient, w = 1 if valid else 0
	float directedLight[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	float lightDir[4] = { 0.0f, 0.0f, 1.0f, 0.0f };
};

// std430-aligned 112-byte per-instance GPU payload matching vkInstanceData_t
// in assets/shaders/glsl/gen_vert.tmpl (set 0, binding 12).
struct alignas(16) GpuInstanceData
{
	float row0[4];          // m00, m01, m02, tx
	float row1[4];          // m10, m11, m12, ty
	float row2[4];          // m20, m21, m22, tz
	float color[4];
	float ambientLight[4];  // ENG-45: rgb = linear HDR ambient, w > 0.5 = per-instance lit
	float directedLight[4]; // ENG-45: rgb = linear HDR directed
	float lightDir[4];      // ENG-45: xyz = world unit light direction
};

static_assert(sizeof(GpuInstanceData) == 112, "GpuInstanceData must be 112 bytes (std430)");

// Plane convention matching DF3/Q3 cplane_t: dot(normal, p) - dist >= 0 is inside.
struct FrustumPlane
{
	float normal[3] = { 0.0f, 0.0f, 0.0f };
	float dist = 0.0f;
};

struct InstanceBatch
{
	uint32_t modelIdx = 0;
	uint32_t lod = 0;
	uint32_t firstInstance = 0; // relative to start of outGpuInstances
	uint32_t instanceCount = 0;
};

struct CullView
{
	float viewOrigin[3] = { 0.0f, 0.0f, 0.0f };
	const FrustumPlane* planes = nullptr;
	uint32_t planeCount = 0;
	float maxViewDist = 0.0f;       // global distance cull (0 = unlimited)
	float lodBias = 1.0f;           // multiplies LOD thresholds (>1 = higher detail further)
	bool noCull = false;            // skip frustum culling (r_nocull)
	uint32_t maxGpuInstances = kDefaultMaxGpuInstances;
	const uint32_t* modelAvailableLods = nullptr; // optional per-model LOD count
	uint32_t modelAvailableLodsCount = 0;
	const InstanceLight* instanceLights = nullptr; // ENG-45: optional per-instance .dfl lightgrid cache
	uint32_t instanceLightsCount = 0;
};

struct CullStats
{
	uint32_t totalInstances = 0;
	uint32_t bvhNodesVisited = 0;
	uint32_t bvhNodesCulled = 0;
	uint32_t frustumCulled = 0;
	uint32_t distanceCulled = 0;
	uint32_t capDropped = 0;
	uint32_t visibleInstances = 0;
	uint32_t batchCount = 0;
};

struct CullScratch
{
	struct VisibleRef
	{
		uint32_t instIdx;
		uint32_t bucket;
	};
	std::vector<VisibleRef> visible;
	std::vector<uint32_t> bucketCounts;
	std::vector<uint32_t> bucketOffsets;
	std::vector<uint32_t> bvhStack;
};

inline bool AabbOutsideFrustum(const float mins[3],
							   const float maxs[3],
							   const FrustumPlane* planes,
							   uint32_t planeCount) noexcept
{
	for (uint32_t i = 0; i < planeCount; ++i)
	{
		const FrustumPlane& pl = planes[i];
		const float px = (pl.normal[0] >= 0.0f) ? maxs[0] : mins[0];
		const float py = (pl.normal[1] >= 0.0f) ? maxs[1] : mins[1];
		const float pz = (pl.normal[2] >= 0.0f) ? maxs[2] : mins[2];
		if (pl.normal[0] * px + pl.normal[1] * py + pl.normal[2] * pz - pl.dist < 0.0f)
			return true;
	}
	return false;
}

inline bool AabbOutsideDistance(const float mins[3],
								const float maxs[3],
								const float origin[3],
								float maxDistSq) noexcept
{
	float distSq = 0.0f;
	for (int a = 0; a < 3; ++a)
	{
		float d = 0.0f;
		if (origin[a] < mins[a])
			d = mins[a] - origin[a];
		else if (origin[a] > maxs[a])
			d = origin[a] - maxs[a];
		distSq += d * d;
	}
	return distSq > maxDistSq;
}

inline bool SphereOutsideFrustum(const float center[3],
								 float radius,
								 const FrustumPlane* planes,
								 uint32_t planeCount) noexcept
{
	for (uint32_t i = 0; i < planeCount; ++i)
	{
		const FrustumPlane& pl = planes[i];
		const float d = pl.normal[0] * center[0] + pl.normal[1] * center[1] + pl.normal[2] * center[2] - pl.dist;
		if (d < -radius)
			return true;
	}
	return false;
}

inline uint32_t SelectLod(const dfw::InstanceModel& model,
						  float distSq,
						  float lodBias,
						  uint32_t availableLods) noexcept
{
	const uint32_t maxLod = (availableLods > 0) ? std::min<uint32_t>(availableLods - 1u, kMaxInstanceLods - 1u) : 0u;
	if (maxLod == 0u)
		return 0u;

	const float bias = (lodBias > 0.01f) ? lodBias : 0.01f;
	uint32_t lod = 0u;
	for (uint32_t i = 0; i < maxLod && i < 3u; ++i)
	{
		const float thresh = model.lodDistances[i] * bias;
		if (thresh > 0.0f && distSq >= thresh * thresh)
			lod = i + 1u;
		else
			break;
	}
	return lod;
}

inline float ResolveEffectiveMaxDist(const dfw::Instance& inst,
									 const dfw::InstanceModel& model,
									 float globalMaxDist) noexcept
{
	float d = globalMaxDist;
	if (inst.maxDist > 0.0f && (!(d > 0.0f) || inst.maxDist < d))
		d = inst.maxDist;
	if (model.lodDistances[3] > 0.0f && (!(d > 0.0f) || model.lodDistances[3] < d))
		d = model.lodDistances[3];
	return d;
}

inline void CullAndBatchInstances(const dfw::InstanceData& data,
								  const CullView& view,
								  CullScratch& scratch,
								  std::vector<GpuInstanceData>& outGpuInstances,
								  std::vector<InstanceBatch>& outBatches,
								  CullStats* outStats = nullptr)
{
	outGpuInstances.clear();
	outBatches.clear();
	CullStats stats;
	stats.totalInstances = static_cast<uint32_t>(data.instances.size());

	const uint32_t modelCount = static_cast<uint32_t>(data.models.size());
	const uint32_t instCount = static_cast<uint32_t>(data.instances.size());
	if (modelCount == 0u || instCount == 0u || view.maxGpuInstances == 0u)
	{
		if (outStats)
			*outStats = stats;
		return;
	}

	const uint32_t numBuckets = modelCount * kMaxInstanceLods;
	scratch.visible.clear();
	scratch.bucketCounts.assign(numBuckets, 0u);
	scratch.bucketOffsets.resize(numBuckets);

	const bool useFrustum = !view.noCull && view.planes != nullptr && view.planeCount > 0u;
	const bool hasGlobalDist = view.maxViewDist > 0.0f;
	const float globalDistSq = hasGlobalDist ? (view.maxViewDist * view.maxViewDist) : 0.0f;

	auto testInstance = [&](uint32_t instIdx) {
		if (instIdx >= instCount)
			return;
		const dfw::Instance& inst = data.instances[instIdx];
		if (inst.modelIdx >= modelCount)
			return;
		const dfw::InstanceModel& model = data.models[inst.modelIdx];

		const float center[3] = { inst.transform[3], inst.transform[7], inst.transform[11] };
		const float radius = (inst.cullRadius > 0.0f) ? inst.cullRadius : 64.0f;

		const float dx = center[0] - view.viewOrigin[0];
		const float dy = center[1] - view.viewOrigin[1];
		const float dz = center[2] - view.viewOrigin[2];
		const float distSq = dx * dx + dy * dy + dz * dz;

		const float maxDist = ResolveEffectiveMaxDist(inst, model, view.maxViewDist);
		if (maxDist > 0.0f)
		{
			const float padded = maxDist + radius;
			if (distSq > padded * padded)
			{
				++stats.distanceCulled;
				return;
			}
		}

		if (useFrustum && SphereOutsideFrustum(center, radius, view.planes, view.planeCount))
		{
			++stats.frustumCulled;
			return;
		}

		if (scratch.visible.size() >= view.maxGpuInstances)
		{
			++stats.capDropped;
			return;
		}

		uint32_t availLods = kMaxInstanceLods;
		if (view.modelAvailableLods && inst.modelIdx < view.modelAvailableLodsCount)
			availLods = std::max<uint32_t>(1u, view.modelAvailableLods[inst.modelIdx]);

		const uint32_t lod = SelectLod(model, distSq, view.lodBias, availLods);
		const uint32_t bucket = inst.modelIdx * kMaxInstanceLods + lod;
		scratch.visible.push_back({ instIdx, bucket });
		++scratch.bucketCounts[bucket];
	};

	// Pass 1: Traverse spatial BVH if present, otherwise scan linearly.
	if (!data.bvh.empty() && !data.instanceOrder.empty())
	{
		scratch.bvhStack.clear();
		scratch.bvhStack.push_back(0u);
		while (!scratch.bvhStack.empty())
		{
			const uint32_t nodeIdx = scratch.bvhStack.back();
			scratch.bvhStack.pop_back();
			if (nodeIdx >= data.bvh.size())
				continue;
			const dfw::BvhNode& node = data.bvh[nodeIdx];
			++stats.bvhNodesVisited;

			if ((hasGlobalDist && AabbOutsideDistance(node.mins, node.maxs, view.viewOrigin, globalDistSq)) ||
				(useFrustum && AabbOutsideFrustum(node.mins, node.maxs, view.planes, view.planeCount)))
			{
				++stats.bvhNodesCulled;
				continue;
			}

			if (node.left < 0)
			{
				const uint32_t first = static_cast<uint32_t>(~node.left);
				const uint32_t count = static_cast<uint32_t>(node.right);
				const uint32_t end = std::min<uint32_t>(first + count, static_cast<uint32_t>(data.instanceOrder.size()));
				for (uint32_t k = first; k < end; ++k)
					testInstance(data.instanceOrder[k]);
			}
			else
			{
				if (node.right >= 0)
					scratch.bvhStack.push_back(static_cast<uint32_t>(node.right));
				if (node.left >= 0)
					scratch.bvhStack.push_back(static_cast<uint32_t>(node.left));
			}
		}
	}
	else
	{
		for (uint32_t i = 0; i < instCount; ++i)
			testInstance(i);
	}

	const uint32_t totalVisible = static_cast<uint32_t>(scratch.visible.size());
	stats.visibleInstances = totalVisible;
	if (totalVisible == 0u)
	{
		if (outStats)
			*outStats = stats;
		return;
	}

	// Prefix sum & batch table emission.
	uint32_t cursor = 0u;
	for (uint32_t b = 0; b < numBuckets; ++b)
	{
		const uint32_t c = scratch.bucketCounts[b];
		scratch.bucketOffsets[b] = cursor;
		if (c > 0u)
		{
			InstanceBatch batch;
			batch.modelIdx = b / kMaxInstanceLods;
			batch.lod = b % kMaxInstanceLods;
			batch.firstInstance = cursor;
			batch.instanceCount = c;
			outBatches.push_back(batch);
			cursor += c;
		}
	}
	stats.batchCount = static_cast<uint32_t>(outBatches.size());

	// Pass 2: Scatter visible instances into contiguous per-batch GPU payload.
	outGpuInstances.resize(totalVisible);
	for (const auto& ref : scratch.visible)
	{
		const uint32_t dstIdx = scratch.bucketOffsets[ref.bucket]++;
		const dfw::Instance& src = data.instances[ref.instIdx];
		GpuInstanceData& dst = outGpuInstances[dstIdx];
		std::memcpy(dst.row0, src.transform + 0, sizeof(dst.row0));
		std::memcpy(dst.row1, src.transform + 4, sizeof(dst.row1));
		std::memcpy(dst.row2, src.transform + 8, sizeof(dst.row2));
		std::memcpy(dst.color, src.color, sizeof(dst.color));
		if (view.instanceLights && ref.instIdx < view.instanceLightsCount)
		{
			const InstanceLight& li = view.instanceLights[ref.instIdx];
			std::memcpy(dst.ambientLight, li.ambientLight, sizeof(dst.ambientLight));
			std::memcpy(dst.directedLight, li.directedLight, sizeof(dst.directedLight));
			std::memcpy(dst.lightDir, li.lightDir, sizeof(dst.lightDir));
		}
		else
		{
			std::memset(dst.ambientLight, 0, sizeof(dst.ambientLight));
			std::memset(dst.directedLight, 0, sizeof(dst.directedLight));
			dst.lightDir[0] = 0.0f; dst.lightDir[1] = 0.0f; dst.lightDir[2] = 1.0f; dst.lightDir[3] = 0.0f;
		}
	}

	if (outStats)
		*outStats = stats;
}

} // namespace df3::instancing

#endif // DF3_RENDER_VULKAN_TR_DFW_INSTANCING_H
