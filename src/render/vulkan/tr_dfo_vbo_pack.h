/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// Pure CPU packing of .dfo 2.0 geometry into Vulkan static VBO/IBO layouts
// matching vk_pipelines.cpp (USE_VBO_GHOUL2 64-byte stride / USE_VBO_MDV 56-byte stride).

#include "asset/dfo_runtime.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

struct DfoGpuSkinnedVert
{
	float pos[4];     // offset 0  -> location 0 (R32G32B32A32_SFLOAT)
	float normal[4];  // offset 16 -> location 5 (R32G32B32A32_SFLOAT)
	float tangent[4]; // offset 32 -> location 8 (R32G32B32A32_SFLOAT)
	float uv[2];      // offset 48 -> location 2 (R32G32_SFLOAT)
	uint8_t bones[4]; // offset 56 -> location 10 (R8G8B8A8_UINT)
	uint8_t weights[4]; // offset 60 -> location 11 (R8G8B8A8_UNORM)
};

struct DfoGpuStaticVert
{
	float pos[4];     // offset 0  -> location 0 (R32G32B32A32_SFLOAT)
	float normal[4];  // offset 16 -> location 5 (R32G32B32A32_SFLOAT)
	float tangent[4]; // offset 32 -> location 8 (R32G32B32A32_SFLOAT)
	float uv[2];      // offset 48 -> location 2 (R32G32_SFLOAT)
};

static_assert(sizeof(DfoGpuSkinnedVert) == 64, "DfoGpuSkinnedVert must match get_mdxm_stride() (64B)");
static_assert(sizeof(DfoGpuStaticVert) == 56, "DfoGpuStaticVert must match get_mdv_stride() (56B)");
static_assert(offsetof(DfoGpuSkinnedVert, pos) == 0, "pos offset");
static_assert(offsetof(DfoGpuSkinnedVert, normal) == 16, "normal offset");
static_assert(offsetof(DfoGpuSkinnedVert, tangent) == 32, "tangent offset");
static_assert(offsetof(DfoGpuSkinnedVert, uv) == 48, "uv offset");
static_assert(offsetof(DfoGpuSkinnedVert, bones) == 56, "bones offset");
static_assert(offsetof(DfoGpuSkinnedVert, weights) == 60, "weights offset");
static_assert(offsetof(DfoGpuStaticVert, pos) == 0, "static pos offset");
static_assert(offsetof(DfoGpuStaticVert, normal) == 16, "static normal offset");
static_assert(offsetof(DfoGpuStaticVert, tangent) == 32, "static tangent offset");
static_assert(offsetof(DfoGpuStaticVert, uv) == 48, "static uv offset");

// Populates Vulkan per-binding vertex buffer offsets (locations 0..11) for a
// packed DFO GPU VBO.
inline void DfoFillVboAttributeOffsets(bool isSkinned, uint32_t offsets[12]) noexcept
{
	std::memset(offsets, 0, sizeof(uint32_t) * 12);
	offsets[0] = (uint32_t)offsetof(DfoGpuSkinnedVert, pos);
	offsets[2] = (uint32_t)offsetof(DfoGpuSkinnedVert, uv);
	// ENG-30: multi-stage character skins (e.g. jedi_tf/face.dfm stage0+stage1)
	// sample location 3 (in_tex_coord1) / location 4 (in_tex_coord2); leaving them
	// at 0 bound pos.xy instead of UV and projected vertical streaks across faces.
	offsets[3] = (uint32_t)offsetof(DfoGpuSkinnedVert, uv);
	offsets[4] = (uint32_t)offsetof(DfoGpuSkinnedVert, uv);
	offsets[5] = (uint32_t)offsetof(DfoGpuSkinnedVert, normal);
	offsets[8] = (uint32_t)offsetof(DfoGpuSkinnedVert, tangent);
	if (isSkinned)
	{
		offsets[10] = (uint32_t)offsetof(DfoGpuSkinnedVert, bones);
		offsets[11] = (uint32_t)offsetof(DfoGpuSkinnedVert, weights);
	}
}

struct DfoGpuSurfaceRange
{
	uint32_t firstIndex = 0;
	uint32_t numIndexes = 0;
	uint32_t baseVertex = 0;
	uint32_t numVerts = 0;
};

// Matches std430 vkMorphDelta_t in gen_vert.tmpl (MDL-17, 32 bytes).
struct DfoGpuMorphDelta
{
	float dp[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	float dn[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
};
static_assert(sizeof(DfoGpuMorphDelta) == 32, "DfoGpuMorphDelta must be 32 bytes std430");

// Combine sparse MRPH deltas for (lod, meshSlot) weighted by `modelWeights`
// (aligned with model.morphTargetNames) into a dense [0..nv) delta buffer.
// Returns true iff at least one target had a non-zero weight on this mesh.
inline bool DfoEvaluateMeshMorphDeltas(const dfo_rt::DfoModel& model,
									   uint32_t lod,
									   uint32_t meshSlot,
									   const std::vector<float>& modelWeights,
									   std::vector<DfoGpuMorphDelta>& outDeltas)
{
	outDeltas.clear();
	if (modelWeights.empty() || lod >= model.dfo.geosets.size() || meshSlot >= model.dfo.geosets[lod].size())
		return false;
	if (lod >= model.ext.morphs.geosets.size() || meshSlot >= model.ext.morphs.geosets[lod].size())
		return false;
	const dfo_df3::MeshMorphs& mm = model.ext.morphs.geosets[lod][meshSlot];
	if (mm.targets.empty())
		return false;
	const size_t nv = model.dfo.geosets[lod][meshSlot].VertexCount();
	if (nv == 0)
		return false;

	bool anyActive = false;
	for (const dfo_df3::MorphTarget& mt : mm.targets)
	{
		const int idx = model.FindMorphTarget(mt.name.c_str());
		if (idx < 0 || (size_t)idx >= modelWeights.size())
			continue;
		const float w = modelWeights[(size_t)idx];
		if (std::fabs(w) <= 1e-4f || mt.deltas.empty())
			continue;
		if (!anyActive)
		{
			outDeltas.assign(nv, DfoGpuMorphDelta{});
			anyActive = true;
		}
		for (const dfo_df3::MorphDelta& d : mt.deltas)
		{
			if (d.vertex >= nv)
				continue;
			DfoGpuMorphDelta& dst = outDeltas[d.vertex];
			dst.dp[0] += d.dp[0] * w;
			dst.dp[1] += d.dp[1] * w;
			dst.dp[2] += d.dp[2] * w;
			dst.dn[0] += d.dn[0] * w;
			dst.dn[1] += d.dn[1] * w;
			dst.dn[2] += d.dn[2] * w;
		}
	}
	return anyActive;
}

struct DfoPackedGpuModel
{
	bool isSkinned = false;
	uint32_t totalVertices = 0;
	std::vector<uint8_t> vertexBytes;
	std::vector<uint32_t> indices;
	// ranges[lod][meshSlot][surfaceIndex]
	std::vector<std::vector<std::vector<DfoGpuSurfaceRange>>> ranges;
};

// Quantize up to 4 bone influences into R8G8B8A8_UINT + R8G8B8A8_UNORM with exact sum 255.
// Returns false if weightCount > 4 or any non-zero influence references joint >= maxBones.
inline bool DfoQuantizeWeights4(const uint16_t* joints, const float* weights, uint8_t weightCount,
								uint32_t maxBones, uint8_t outBones[4], uint8_t outWeights[4])
{
	outBones[0] = outBones[1] = outBones[2] = outBones[3] = 0;
	outWeights[0] = 255;
	outWeights[1] = outWeights[2] = outWeights[3] = 0;

	if (!joints || !weights || weightCount == 0)
		return true;
	if (weightCount > 4)
		return false;

	float w[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	uint8_t b[4] = { 0, 0, 0, 0 };
	float total = 0.0f;
	uint8_t nActive = 0;
	for (uint8_t k = 0; k < weightCount; ++k)
	{
		const float wk = weights[k];
		if (!(wk > 0.0f))
			continue;
		if (joints[k] >= maxBones)
			return false;
		b[nActive] = static_cast<uint8_t>(joints[k]);
		w[nActive] = wk;
		total += wk;
		++nActive;
	}

	if (nActive == 0 || total <= 1e-8f)
		return true;

	int q[4] = { 0, 0, 0, 0 };
	int sum = 0;
	int maxIdx = 0;
	for (uint8_t k = 0; k < nActive; ++k)
	{
		const float norm = w[k] / total;
		q[k] = static_cast<int>(std::lround(norm * 255.0f));
		if (q[k] < 0)
			q[k] = 0;
		if (q[k] > 255)
			q[k] = 255;
		sum += q[k];
		if (w[k] > w[maxIdx])
			maxIdx = k;
	}

	q[maxIdx] += (255 - sum);
	if (q[maxIdx] < 0)
		q[maxIdx] = 0;
	if (q[maxIdx] > 255)
		q[maxIdx] = 255;

	for (int k = 0; k < 4; ++k)
	{
		outBones[k] = b[k];
		outWeights[k] = static_cast<uint8_t>(q[k]);
	}
	return true;
}

inline bool DfoPackModelGeometry(const dfo_rt::DfoModel& model, uint32_t maxBones, DfoPackedGpuModel& out)
{
	out = DfoPackedGpuModel{};
	if (model.dfo.geosets.empty())
		return false;

	// Determine whether any mesh slot uses skinning and validate GPU skinning limits.
	bool hasSkin = false;
	for (size_t lod = 0; lod < model.ext.skin.geosets.size(); ++lod)
	{
		for (size_t ms = 0; ms < model.ext.skin.geosets[lod].size(); ++ms)
		{
			const dfo_df3::MeshSkin& sk = model.ext.skin.geosets[lod][ms];
			if (sk.weightCount > 0)
			{
				if (sk.weightCount > 4)
					return false;
				hasSkin = true;
			}
		}
	}

	out.isSkinned = hasSkin;
	const size_t stride = hasSkin ? sizeof(DfoGpuSkinnedVert) : sizeof(DfoGpuStaticVert);

	size_t totalVerts = 0;
	size_t totalIdx = 0;
	for (const auto& gs : model.dfo.geosets)
	{
		for (const auto& me : gs)
		{
			totalVerts += me.VertexCount();
			for (const auto& ds : me.surfaces)
				totalIdx += ds.indices.size();
		}
	}
	if (totalVerts == 0 || totalIdx == 0)
		return false;

	out.vertexBytes.resize(totalVerts * stride);
	out.indices.reserve(totalIdx);
	out.ranges.resize(model.dfo.geosets.size());

	uint32_t baseVertex = 0;
	for (size_t lod = 0; lod < model.dfo.geosets.size(); ++lod)
	{
		const auto& gs = model.dfo.geosets[lod];
		out.ranges[lod].resize(gs.size());
		for (size_t mIdx = 0; mIdx < gs.size(); ++mIdx)
		{
			const Df2DfoMesh& me = gs[mIdx];
			const size_t nv = me.VertexCount();
			out.ranges[lod][mIdx].resize(me.surfaces.size());

			const dfo_df3::MeshSkin* sk =
				(lod < model.ext.skin.geosets.size() && mIdx < model.ext.skin.geosets[lod].size())
					? &model.ext.skin.geosets[lod][mIdx]
					: nullptr;

			const std::vector<float>* tangents =
				(lod < model.ext.tangents.geosets.size() && mIdx < model.ext.tangents.geosets[lod].size() &&
				 model.ext.tangents.geosets[lod][mIdx].size() == nv * 4)
					? &model.ext.tangents.geosets[lod][mIdx]
					: nullptr;

			for (size_t v = 0; v < nv; ++v)
			{
				const float* p = &me.positions[v * 3];
				const float* n = &me.normals[v * 3];
				const float* uv = &me.uvs[v * 2];
				float t[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
				if (tangents)
					std::memcpy(t, &(*tangents)[v * 4], sizeof(t));

				const size_t dstOff = static_cast<size_t>(baseVertex + v) * stride;
				if (hasSkin)
				{
					DfoGpuSkinnedVert gv{};
					gv.pos[0] = p[0]; gv.pos[1] = p[1]; gv.pos[2] = p[2]; gv.pos[3] = 1.0f;
					gv.normal[0] = n[0]; gv.normal[1] = n[1]; gv.normal[2] = n[2]; gv.normal[3] = 0.0f;
					std::memcpy(gv.tangent, t, sizeof(t));
					gv.uv[0] = uv[0]; gv.uv[1] = uv[1];

					const uint8_t wc = (sk && sk->weightCount > 0) ? sk->weightCount : 0;
					const uint16_t* jPtr = (wc > 0) ? &sk->joints[v * wc] : nullptr;
					const float* wPtr = (wc > 0) ? &sk->weights[v * wc] : nullptr;
					if (!DfoQuantizeWeights4(jPtr, wPtr, wc, maxBones, gv.bones, gv.weights))
						return false;

					std::memcpy(out.vertexBytes.data() + dstOff, &gv, sizeof(gv));
				}
				else
				{
					DfoGpuStaticVert gv{};
					gv.pos[0] = p[0]; gv.pos[1] = p[1]; gv.pos[2] = p[2]; gv.pos[3] = 1.0f;
					gv.normal[0] = n[0]; gv.normal[1] = n[1]; gv.normal[2] = n[2]; gv.normal[3] = 0.0f;
					std::memcpy(gv.tangent, t, sizeof(t));
					gv.uv[0] = uv[0]; gv.uv[1] = uv[1];
					std::memcpy(out.vertexBytes.data() + dstOff, &gv, sizeof(gv));
				}
			}

			for (size_t sIdx = 0; sIdx < me.surfaces.size(); ++sIdx)
			{
				const Df2DfoSurface& ds = me.surfaces[sIdx];
				DfoGpuSurfaceRange range;
				range.firstIndex = static_cast<uint32_t>(out.indices.size());
				range.numIndexes = static_cast<uint32_t>(ds.indices.size());
				range.baseVertex = baseVertex;
				range.numVerts = static_cast<uint32_t>(nv);
				for (uint32_t idx : ds.indices)
					out.indices.push_back(baseVertex + idx);
				out.ranges[lod][mIdx][sIdx] = range;
			}

			baseVertex += static_cast<uint32_t>(nv);
		}
	}

	out.totalVertices = baseVertex;
	return true;
}

// Per-pose frame cache for GPU morph SSBO uploads and morphed bone UBO pushes (FIX-05).
// Prevents shadow tiles + depth prepass + main pass from re-uploading identical morph
// deltas and diverging GPU-vs-CPU skinning on SSBO overflow.
struct DfoMorphSlotCacheEntry
{
	uint64_t key = 0;
	uint32_t frame = 0;
	const void* cmd = nullptr;
	bool uploaded = false;
	uint32_t firstDelta = 0;
	uint32_t numVerts = 0;
	uint32_t bonesOffset = 0;
	bool bonesValid = false;
};

struct DfoMorphSlotCache
{
	std::vector<DfoMorphSlotCacheEntry> entries;

	static uint64_t MakeKey(uint32_t lod, uint32_t meshSlot) noexcept
	{
		return (static_cast<uint64_t>(lod) << 32) | static_cast<uint64_t>(meshSlot);
	}

	const DfoMorphSlotCacheEntry* Find(uint32_t lod, uint32_t meshSlot, uint32_t frame,
									   const void* cmd) const noexcept
	{
		const uint64_t k = MakeKey(lod, meshSlot);
		for (const DfoMorphSlotCacheEntry& e : entries)
		{
			if (e.key == k && e.frame == frame && e.cmd == cmd)
				return &e;
		}
		return nullptr;
	}

	void Store(const DfoMorphSlotCacheEntry& entry)
	{
		for (DfoMorphSlotCacheEntry& e : entries)
		{
			if (e.key == entry.key)
			{
				e = entry;
				return;
			}
		}
		entries.push_back(entry);
	}
};
