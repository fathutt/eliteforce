/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/level_compile.h"

#include "src/asset/normal_weld.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <tuple>
#include <unordered_map>

namespace df3convert
{

namespace
{

constexpr uint32_t kSurfNoDraw = 0x80u;       // SURF_NODRAW
constexpr uint32_t kContentsSolid = 0x01u;    // CONTENTS_SOLID
constexpr uint32_t kContentsLava = 0x02u;     // CONTENTS_LAVA
constexpr uint32_t kContentsWater = 0x04u;    // CONTENTS_WATER
constexpr uint32_t kContentsSlime = 0x20000u; // CONTENTS_SLIME
constexpr uint32_t kContentsLiquidMask = kContentsLava | kContentsWater | kContentsSlime;

std::string LowerStem(const std::string& s)
{
	std::string r;
	r.reserve(s.size());
	for (char c : s)
		r.push_back(c == '\\' ? '/' : (char)std::tolower((unsigned char)c));
	return r;
}

struct ClusterKey
{
	uint32_t modelIdx;
	uint32_t regionIdx;
	uint32_t materialIdx;
	uint32_t attrBits;
	uint32_t surfaceFlags;
	int32_t fogNum;
	std::array<int16_t, 4> lmNum;
	std::array<uint8_t, 4> lmStyles;
	std::array<uint8_t, 4> vStyles;

	bool operator<(const ClusterKey& o) const
	{
		return std::tie(modelIdx, regionIdx, materialIdx, attrBits, surfaceFlags, fogNum, lmNum, lmStyles, vStyles) <
			   std::tie(o.modelIdx, o.regionIdx, o.materialIdx, o.attrBits, o.surfaceFlags, o.fogNum, o.lmNum,
						o.lmStyles, o.vStyles);
	}
};

void AppendMeshToCluster(dfw::Cluster& dst,
						 const std::vector<float>& pos,
						 const std::vector<float>& norm,
						 const std::vector<float>& uv0,
						 const std::vector<float>& uv1,
						 const std::vector<float>& uv2,
						 const std::vector<uint8_t>& col,
						 const std::vector<float>& tan,
						 const std::vector<float>& uv1Extra,
						 const std::vector<uint32_t>& idx)
{
	const uint32_t baseV = dst.VertexCount();
	const uint32_t addV = (uint32_t)(pos.size() / 3);
	dst.positions.insert(dst.positions.end(), pos.begin(), pos.end());
	dst.normals.insert(dst.normals.end(), norm.begin(), norm.end());
	dst.uv0.insert(dst.uv0.end(), uv0.begin(), uv0.end());

	if (dst.attrBits & dfw::kAttrUv1)
	{
		if (uv1.size() == (size_t)addV * 2)
			dst.uv1.insert(dst.uv1.end(), uv1.begin(), uv1.end());
		else
			dst.uv1.insert(dst.uv1.end(), (size_t)addV * 2, 0.0f);
	}
	if (dst.attrBits & dfw::kAttrUv2)
	{
		if (uv2.size() == (size_t)addV * 2)
			dst.uv2.insert(dst.uv2.end(), uv2.begin(), uv2.end());
		else
			dst.uv2.insert(dst.uv2.end(), (size_t)addV * 2, 0.0f);
	}
	if (dst.attrBits & dfw::kAttrColor)
	{
		if (col.size() == (size_t)addV * 4)
			dst.colors.insert(dst.colors.end(), col.begin(), col.end());
		else
			dst.colors.insert(dst.colors.end(), (size_t)addV * 4, 255u);
	}
	if (dst.attrBits & dfw::kAttrTangent)
	{
		if (tan.size() == (size_t)addV * 4)
			dst.tangents.insert(dst.tangents.end(), tan.begin(), tan.end());
		else
		{
			for (uint32_t i = 0; i < addV; ++i)
			{
				dst.tangents.push_back(1.0f);
				dst.tangents.push_back(0.0f);
				dst.tangents.push_back(0.0f);
				dst.tangents.push_back(1.0f);
			}
		}
	}
	if (dst.attrBits & dfw::kAttrLmStyles)
	{
		if (uv1Extra.size() == (size_t)addV * 6)
			dst.uv1Extra.insert(dst.uv1Extra.end(), uv1Extra.begin(), uv1Extra.end());
		else
			dst.uv1Extra.insert(dst.uv1Extra.end(), (size_t)addV * 6, 0.0f);
	}

	if (dst.lods.empty())
		dst.lods.emplace_back();
	auto& dstIdx = dst.lods[0].indices;
	dstIdx.reserve(dstIdx.size() + idx.size());
	for (uint32_t i : idx)
		dstIdx.push_back(baseV + i);
}

// VOL-06: Offline Red-Green edge-midpoint subdivision for large planar liquid meshes.
// Every edge longer than effectiveStep is split identically across adjacent triangles
// via a shared edge-midpoint map, guaranteeing 0 T-junctions on arbitrary shapes.
uint32_t SubdivideLiquidMesh(const SceneMesh& src,
							 float step,
							 uint32_t maxCells,
							 SceneMesh& out)
{
	out = src;
	if (step <= 0.0f || out.positions.size() < 9 || out.indices.size() < 3)
		return 0;

	const auto edgeLenSq = [&](uint32_t a, uint32_t b) -> float {
		const float dx = out.positions[(size_t)a * 3 + 0] - out.positions[(size_t)b * 3 + 0];
		const float dy = out.positions[(size_t)a * 3 + 1] - out.positions[(size_t)b * 3 + 1];
		const float dz = out.positions[(size_t)a * 3 + 2] - out.positions[(size_t)b * 3 + 2];
		return dx * dx + dy * dy + dz * dz;
	};

	double totalArea = 0.0;
	for (size_t i = 0; i + 2 < out.indices.size(); i += 3)
	{
		const uint32_t i0 = out.indices[i + 0];
		const uint32_t i1 = out.indices[i + 1];
		const uint32_t i2 = out.indices[i + 2];
		const float ax = out.positions[(size_t)i1 * 3 + 0] - out.positions[(size_t)i0 * 3 + 0];
		const float ay = out.positions[(size_t)i1 * 3 + 1] - out.positions[(size_t)i0 * 3 + 1];
		const float az = out.positions[(size_t)i1 * 3 + 2] - out.positions[(size_t)i0 * 3 + 2];
		const float bx = out.positions[(size_t)i2 * 3 + 0] - out.positions[(size_t)i0 * 3 + 0];
		const float by = out.positions[(size_t)i2 * 3 + 1] - out.positions[(size_t)i0 * 3 + 1];
		const float bz = out.positions[(size_t)i2 * 3 + 2] - out.positions[(size_t)i0 * 3 + 2];
		const float cx = ay * bz - az * by;
		const float cy = az * bx - ax * bz;
		const float cz = ax * by - ay * bx;
		totalArea += 0.5 * std::sqrt((double)cx * cx + (double)cy * cy + (double)cz * cz);
	}

	float effectiveStep = step;
	if (maxCells > 0 && totalArea > 0.0)
	{
		const float minStepForBudget = (float)std::sqrt(totalArea / (double)maxCells);
		if (minStepForBudget > effectiveStep)
			effectiveStep = minStepForBudget;
	}
	const float maxEdgeSq = effectiveStep * effectiveStep * 1.32f;

	const bool hasNorm = out.normals.size() == out.positions.size();
	const bool hasUv0 = out.uv0.size() == (out.positions.size() / 3) * 2;
	const bool hasUv1 = out.uv1.size() == (out.positions.size() / 3) * 2;
	const bool hasUv2 = out.uv2.size() == (out.positions.size() / 3) * 2;
	const bool hasCol = out.colors.size() == (out.positions.size() / 3) * 4;
	const bool hasTan = out.tangents.size() == (out.positions.size() / 3) * 4;
	const bool hasUv1Ex = out.uv1Extra.size() == (out.positions.size() / 3) * 6;

	auto addMidpoint = [&](uint32_t a, uint32_t b, std::unordered_map<uint64_t, uint32_t>& edgeMid) -> uint32_t {
		const uint32_t lo = std::min(a, b);
		const uint32_t hi = std::max(a, b);
		const uint64_t key = ((uint64_t)lo << 32) | (uint64_t)hi;
		auto it = edgeMid.find(key);
		if (it != edgeMid.end())
			return it->second;

		const uint32_t idx = (uint32_t)(out.positions.size() / 3);
		for (int c = 0; c < 3; ++c)
			out.positions.push_back(0.5f * (out.positions[(size_t)a * 3 + c] + out.positions[(size_t)b * 3 + c]));

		if (hasNorm)
		{
			float nx = out.normals[(size_t)a * 3 + 0] + out.normals[(size_t)b * 3 + 0];
			float ny = out.normals[(size_t)a * 3 + 1] + out.normals[(size_t)b * 3 + 1];
			float nz = out.normals[(size_t)a * 3 + 2] + out.normals[(size_t)b * 3 + 2];
			const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
			if (len > 1e-6f) { nx /= len; ny /= len; nz /= len; }
			out.normals.push_back(nx); out.normals.push_back(ny); out.normals.push_back(nz);
		}
		if (hasUv0)
		{
			out.uv0.push_back(0.5f * (out.uv0[(size_t)a * 2 + 0] + out.uv0[(size_t)b * 2 + 0]));
			out.uv0.push_back(0.5f * (out.uv0[(size_t)a * 2 + 1] + out.uv0[(size_t)b * 2 + 1]));
		}
		if (hasUv1)
		{
			out.uv1.push_back(0.5f * (out.uv1[(size_t)a * 2 + 0] + out.uv1[(size_t)b * 2 + 0]));
			out.uv1.push_back(0.5f * (out.uv1[(size_t)a * 2 + 1] + out.uv1[(size_t)b * 2 + 1]));
		}
		if (hasUv2)
		{
			out.uv2.push_back(0.5f * (out.uv2[(size_t)a * 2 + 0] + out.uv2[(size_t)b * 2 + 0]));
			out.uv2.push_back(0.5f * (out.uv2[(size_t)a * 2 + 1] + out.uv2[(size_t)b * 2 + 1]));
		}
		if (hasCol)
		{
			for (int c = 0; c < 4; ++c)
				out.colors.push_back((uint8_t)(((int)out.colors[(size_t)a * 4 + c] + (int)out.colors[(size_t)b * 4 + c] + 1) / 2));
		}
		if (hasTan)
		{
			float tx = out.tangents[(size_t)a * 4 + 0] + out.tangents[(size_t)b * 4 + 0];
			float ty = out.tangents[(size_t)a * 4 + 1] + out.tangents[(size_t)b * 4 + 1];
			float tz = out.tangents[(size_t)a * 4 + 2] + out.tangents[(size_t)b * 4 + 2];
			const float len = std::sqrt(tx * tx + ty * ty + tz * tz);
			if (len > 1e-6f) { tx /= len; ty /= len; tz /= len; }
			out.tangents.push_back(tx); out.tangents.push_back(ty); out.tangents.push_back(tz);
			out.tangents.push_back(out.tangents[(size_t)a * 4 + 3]);
		}
		if (hasUv1Ex)
		{
			for (int c = 0; c < 6; ++c)
				out.uv1Extra.push_back(0.5f * (out.uv1Extra[(size_t)a * 6 + c] + out.uv1Extra[(size_t)b * 6 + c]));
		}

		edgeMid.emplace(key, idx);
		return idx;
	};

	const uint32_t origTris = (uint32_t)(out.indices.size() / 3);
	const uint32_t maxTris = (maxCells > 0) ? (maxCells * 4u) : 65536u;

	for (int pass = 0; pass < 10; ++pass)
	{
		if (out.indices.size() / 3 >= maxTris)
			break;

		std::unordered_map<uint64_t, uint32_t> edgeMid;
		std::vector<uint32_t> nextIndices;
		nextIndices.reserve(out.indices.size() * 2);
		bool anySplit = false;

		for (size_t i = 0; i + 2 < out.indices.size(); i += 3)
		{
			const uint32_t v0 = out.indices[i + 0];
			const uint32_t v1 = out.indices[i + 1];
			const uint32_t v2 = out.indices[i + 2];

			const bool s0 = edgeLenSq(v0, v1) > maxEdgeSq;
			const bool s1 = edgeLenSq(v1, v2) > maxEdgeSq;
			const bool s2 = edgeLenSq(v2, v0) > maxEdgeSq;
			const int mask = (s0 ? 1 : 0) | (s1 ? 2 : 0) | (s2 ? 4 : 0);

			if (mask == 0)
			{
				nextIndices.push_back(v0); nextIndices.push_back(v1); nextIndices.push_back(v2);
				continue;
			}
			anySplit = true;

			if (mask == 7)
			{
				const uint32_t m0 = addMidpoint(v0, v1, edgeMid);
				const uint32_t m1 = addMidpoint(v1, v2, edgeMid);
				const uint32_t m2 = addMidpoint(v2, v0, edgeMid);
				nextIndices.insert(nextIndices.end(), { v0, m0, m2,  m0, v1, m1,  m2, m1, v2,  m0, m1, m2 });
			}
			else if (mask == 1 || mask == 2 || mask == 4)
			{
				uint32_t a = v0, b = v1, c = v2;
				if (mask == 2)      { a = v1; b = v2; c = v0; }
				else if (mask == 4) { a = v2; b = v0; c = v1; }
				const uint32_t m = addMidpoint(a, b, edgeMid);
				nextIndices.insert(nextIndices.end(), { a, m, c,  m, b, c });
			}
			else
			{
				uint32_t a = v0, b = v1, c = v2;
				if (mask == 6)      { a = v1; b = v2; c = v0; }
				else if (mask == 5) { a = v2; b = v0; c = v1; }
				const uint32_t mab = addMidpoint(a, b, edgeMid);
				const uint32_t mbc = addMidpoint(b, c, edgeMid);
				nextIndices.insert(nextIndices.end(), { mab, b, mbc });
				if (edgeLenSq(a, mbc) <= edgeLenSq(mab, c))
					nextIndices.insert(nextIndices.end(), { a, mab, mbc,  a, mbc, c });
				else
					nextIndices.insert(nextIndices.end(), { a, mab, c,  mab, mbc, c });
			}
		}

		out.indices = std::move(nextIndices);
		if (!anySplit)
			break;
	}

	const uint32_t newTris = (uint32_t)(out.indices.size() / 3);
	return (newTris > origTris) ? (newTris - origTris) : 0u;
}

} // namespace

bool CompileLevel(const LevelSource& src,
				  uint64_t sourceHash,
				  const CompileOptions& opt,
				  dfw::World& outWorld,
				  CompileStats* stats,
				  std::string& err)
{
	outWorld = dfw::World{};
	err.clear();

	outWorld.info = src.info;
	outWorld.info.compilerVersion = dfw::kCompilerVersion;
	outWorld.info.sourceHash = sourceHash;

	// Build material lookup table (preserving level.src materials + adding any new Blender materials).
	outWorld.materials = src.materials;
	std::map<std::string, uint32_t> matLookup;
	for (uint32_t i = 0; i < outWorld.materials.size(); ++i)
	{
		outWorld.materials[i].name = LowerStem(outWorld.materials[i].name);
		matLookup.emplace(outWorld.materials[i].name, i);
	}
	auto ensureMaterial = [&](const std::string& name) -> uint32_t {
		const std::string key = LowerStem(name.empty() ? "default" : name);
		auto it = matLookup.find(key);
		if (it != matLookup.end())
			return it->second;
		const uint32_t idx = (uint32_t)outWorld.materials.size();
		outWorld.materials.push_back({ key, 0u, kContentsSolid });
		matLookup[key] = idx;
		return idx;
	};

	// Determine number of models (at least 1: model 0 = world).
	uint32_t modelCount = std::max<uint32_t>(1u, (uint32_t)src.models.size());
	for (const auto& m : src.meshes)
		modelCount = std::max(modelCount, m.modelIdx + 1);
	for (const auto& p : src.patches)
		modelCount = std::max(modelCount, p.modelIdx + 1);
	for (const auto& ecm : src.extraColMeshes)
		modelCount = std::max(modelCount, ecm.modelIdx + 1);
	for (const auto& cm : src.collisionMeshes)
		modelCount = std::max(modelCount, cm.modelIdx + 1);

	outWorld.models.resize(modelCount);
	for (size_t i = 0; i < src.models.size(); ++i)
	{
		std::memcpy(outWorld.models[i].mins, src.models[i].mins, sizeof(src.models[i].mins));
		std::memcpy(outWorld.models[i].maxs, src.models[i].maxs, sizeof(src.models[i].maxs));
		outWorld.models[i].firstBrush = src.models[i].firstBrush;
		outWorld.models[i].brushCount = src.models[i].brushCount;
		outWorld.models[i].contents = src.models[i].contents;
	}

	// Copy collision brushes & planes.
	outWorld.collision.planes = src.planes;
	outWorld.collision.brushSides = src.brushSides;
	outWorld.collision.brushes = src.brushes;

	// 1. Offline Bezier patch tessellation (FMT-04).
	// Collision patches use opt.colPatchMode independently from render opt.tess.mode (GEO-09).
	std::vector<TessMesh> tessPatches;
	std::vector<TessMesh> colTessPatches;
	const std::vector<TessMesh>* colTessPtr = &tessPatches;
	if (!src.patches.empty())
	{
		if (!TessellatePatches(src.patches, opt.tess, tessPatches, err))
			return false;
		if (opt.colPatchMode != opt.tess.mode)
		{
			TessOptions colOpt = opt.tess;
			colOpt.mode = opt.colPatchMode;
			colOpt.computeTangents = false;
			colOpt.lodLevels = 1;
			if (!TessellatePatches(src.patches, colOpt, colTessPatches, err))
				return false;
			colTessPtr = &colTessPatches;
		}
	}

	// 2. Group & merge surfaces into material-merged clusters per (model, region, material, fog, lightmap, styles).
	std::map<ClusterKey, dfw::Cluster> merged;

	auto addCluster = [&](const ClusterKey& key) -> dfw::Cluster& {
		auto it = merged.find(key);
		if (it != merged.end())
			return it->second;
		dfw::Cluster c;
		c.modelIdx = key.modelIdx;
		c.regionIdx = key.regionIdx;
		c.materialIdx = key.materialIdx;
		c.attrBits = key.attrBits;
		c.surfaceFlags = key.surfaceFlags;
		c.fogNum = key.fogNum;
		for (int k = 0; k < 4; ++k)
		{
			c.lightmapNum[k] = key.lmNum[k];
			c.lightmapStyles[k] = key.lmStyles[k];
			c.vertexStyles[k] = key.vStyles[k];
		}
		return merged.emplace(key, std::move(c)).first->second;
	};

	uint32_t totalSubdividedLiquidTris = 0;
	for (const auto& sm : src.meshes)
	{
		if (sm.positions.empty() || sm.indices.empty())
			continue;
		const uint32_t matIdx = ensureMaterial(sm.material);
		const uint32_t sflags = sm.surfaceFlags | outWorld.materials[matIdx].surfaceFlags;
		const uint32_t cflags = outWorld.materials[matIdx].contentFlags;
		ClusterKey key{ sm.modelIdx,
						sm.regionIdx,
						matIdx,
						sm.attrBits & ~dfw::kAttrTangent, // tangents recomputed uniformly below if needed
						sflags,
						sm.fogNum,
						{ sm.lightmapNum[0], sm.lightmapNum[1], sm.lightmapNum[2], sm.lightmapNum[3] },
						{ sm.lightmapStyles[0], sm.lightmapStyles[1], sm.lightmapStyles[2], sm.lightmapStyles[3] },
						{ sm.vertexStyles[0], sm.vertexStyles[1], sm.vertexStyles[2], sm.vertexStyles[3] } };
		if (sm.attrBits & dfw::kAttrTangent)
			key.attrBits |= dfw::kAttrTangent;
		dfw::Cluster& dst = addCluster(key);
		if (opt.liquidSubdivideStep > 0.0f && (cflags & kContentsLiquidMask) != 0)
		{
			SceneMesh sub;
			totalSubdividedLiquidTris += SubdivideLiquidMesh(sm, opt.liquidSubdivideStep, opt.liquidMaxCellsPerMesh, sub);
			AppendMeshToCluster(dst, sub.positions, sub.normals, sub.uv0, sub.uv1, sub.uv2, sub.colors, sub.tangents,
								sub.uv1Extra, sub.indices);
		}
		else
		{
			AppendMeshToCluster(dst, sm.positions, sm.normals, sm.uv0, sm.uv1, sm.uv2, sm.colors, sm.tangents,
								sm.uv1Extra, sm.indices);
		}
	}

	// Per-model patch collision meshes (replaces runtime cm_patch.cpp!).
	std::vector<std::vector<dfw::ColMesh>> perModelColMeshes(modelCount);
	for (size_t i = 0; i < src.patches.size(); ++i)
	{
		const PatchInput& p = src.patches[i];
		const TessMesh& tm = tessPatches[i];
		if (tm.positions.empty() || tm.indices.empty())
			continue;

		const uint32_t matIdx = (p.materialIdx < outWorld.materials.size()) ? p.materialIdx : ensureMaterial("default");
		const uint32_t sflags = p.surfaceFlags | outWorld.materials[matIdx].surfaceFlags;
		const uint32_t cflags = p.contentFlags | outWorld.materials[matIdx].contentFlags;

		// Add render cluster (unless NODRAW-only).
		if ((sflags & kSurfNoDraw) == 0)
		{
			ClusterKey key{ p.modelIdx,
							p.regionIdx,
							matIdx,
							p.attrBits & ~dfw::kAttrTangent,
							sflags,
							p.fogNum,
							{ p.lightmapNum[0], p.lightmapNum[1], p.lightmapNum[2], p.lightmapNum[3] },
							{ p.lightmapStyles[0], p.lightmapStyles[1], p.lightmapStyles[2], p.lightmapStyles[3] },
							{ p.vertexStyles[0], p.vertexStyles[1], p.vertexStyles[2], p.vertexStyles[3] } };
			dfw::Cluster& dst = addCluster(key);
			AppendMeshToCluster(dst, tm.positions, tm.normals, tm.uv0, tm.uv1, tm.uv2, tm.colors, tm.tangents,
								tm.uv1Extra, tm.indices);
		}

		// Add collision triangle mesh for solid/clip patches (replaces CM_GeneratePatchCollide).
		if (cflags != 0)
		{
			const TessMesh& colTm = (*colTessPtr)[i];
			if (!colTm.positions.empty() && !colTm.indices.empty())
				perModelColMeshes[p.modelIdx].push_back(BuildColMeshFromTess(colTm, cflags, sflags, matIdx));
		}
	}

	// Extra authored collision meshes from collision.src attach to their declared modelIdx.
	for (const auto& ecm : src.extraColMeshes)
	{
		if (ecm.vertices.empty() || ecm.indices.empty())
			continue;
		TessMesh tm;
		tm.positions = ecm.vertices;
		tm.indices = ecm.indices;
		perModelColMeshes[ecm.modelIdx].push_back(
			BuildColMeshFromTess(tm, ecm.contentFlags, ecm.surfaceFlags, ecm.materialIdx));
	}

	// Blender-authored collision meshes from optional collision.glb (GEO-09).
	for (const auto& cm : src.collisionMeshes)
	{
		if (cm.positions.empty() || cm.indices.empty())
			continue;
		const uint32_t matIdx = ensureMaterial(cm.material);
		const uint32_t matContent = outWorld.materials[matIdx].contentFlags;
		const uint32_t cflags = cm.contentFlags != 0 ? cm.contentFlags
													 : (matContent != 0 ? matContent : kContentsSolid);
		const uint32_t sflags = cm.surfaceFlags | outWorld.materials[matIdx].surfaceFlags;
		TessMesh tm;
		tm.positions = cm.positions;
		tm.indices = cm.indices;
		perModelColMeshes[cm.modelIdx].push_back(BuildColMeshFromTess(tm, cflags, sflags, matIdx));
	}

	// Flatten clusters ordered by modelIdx so each Model holds a contiguous slice!
	std::vector<std::vector<dfw::Cluster>> perModelClusters(modelCount);
	for (auto& kv : merged)
		perModelClusters[kv.second.modelIdx].push_back(std::move(kv.second));

	// 3. Offline angle-threshold normal welding across all clusters per model (GEO-02).
	// Runs before tangent calculation and vertex deduplication; invalidates pre-authored
	// tangents on clusters whose normals changed so MikkTSpace recomputes them cleanly.
	uint32_t totalWeldedNormals = 0;
	if (opt.normalWeldAngle > 0.0f && opt.normalWeldAngle < 180.0f)
	{
		for (uint32_t mi = 0; mi < modelCount; ++mi)
		{
			auto& clusters = perModelClusters[mi];
			size_t totalVerts = 0;
			for (const auto& c : clusters)
				totalVerts += c.VertexCount();
			if (totalVerts < 2)
				continue;

			std::vector<df3asset::WeldVertex> weldList;
			weldList.reserve(totalVerts);
			std::vector<std::vector<float>> origNormals;
			origNormals.reserve(clusters.size());
			for (auto& c : clusters)
			{
				origNormals.push_back(c.normals);
				const uint32_t vc = c.VertexCount();
				for (uint32_t vi = 0; vi < vc; ++vi)
				{
					weldList.push_back({ &c.positions[(size_t)vi * 3], &c.normals[(size_t)vi * 3] });
				}
			}

			const int welded = df3asset::WeldVertexNormals(
				weldList.data(), (int)weldList.size(), opt.normalWeldAngle, opt.normalWeldEpsilon);
			if (welded > 0)
			{
				totalWeldedNormals += (uint32_t)welded;
				for (size_t ci = 0; ci < clusters.size(); ++ci)
				{
					if (clusters[ci].normals != origNormals[ci])
					{
						clusters[ci].attrBits &= ~dfw::kAttrTangent;
						clusters[ci].tangents.clear();
					}
				}
			}
		}
	}

	// 4. Tangent generation, meshoptimizer deduplication/cache/overdraw/fetch, and discrete LODs.
	// VOL-06: keep subdivided liquid clusters at 1 LOD (skip meshopt_simplify collapse).
	for (uint32_t mi = 0; mi < modelCount; ++mi)
	{
		for (auto& c : perModelClusters[mi])
		{
			const bool isLiquid = (c.materialIdx < outWorld.materials.size()) &&
								  ((outWorld.materials[c.materialIdx].contentFlags & kContentsLiquidMask) != 0);
			const uint32_t lods = isLiquid ? 1u : opt.tess.lodLevels;
			OptimizeCluster(c, lods, opt.tess.computeTangents);
		}
	}

	for (uint32_t mi = 0; mi < modelCount; ++mi)
	{
		dfw::Model& mod = outWorld.models[mi];
		mod.firstCluster = (uint32_t)outWorld.clusters.size();
		mod.clusterCount = (uint32_t)perModelClusters[mi].size();
		for (auto& c : perModelClusters[mi])
			outWorld.clusters.push_back(std::move(c));

		mod.firstColMesh = (uint32_t)outWorld.collision.meshes.size();
		mod.colMeshCount = (uint32_t)perModelColMeshes[mi].size();
		for (auto& cm : perModelColMeshes[mi])
		{
			mod.contents |= cm.contentFlags;
			outWorld.collision.meshes.push_back(std::move(cm));
		}

		// Recompute model bounds if empty.
		if (mod.mins[0] == 0.0f && mod.maxs[0] == 0.0f && (mod.clusterCount > 0 || mod.colMeshCount > 0))
		{
			mod.mins[0] = mod.mins[1] = mod.mins[2] = std::numeric_limits<float>::max();
			mod.maxs[0] = mod.maxs[1] = mod.maxs[2] = -std::numeric_limits<float>::max();
			for (uint32_t ci = 0; ci < mod.clusterCount; ++ci)
			{
				const auto& c = outWorld.clusters[mod.firstCluster + ci];
				for (int a = 0; a < 3; ++a)
				{
					mod.mins[a] = std::min(mod.mins[a], c.mins[a]);
					mod.maxs[a] = std::max(mod.maxs[a], c.maxs[a]);
				}
			}
			for (uint32_t bi = 0; bi < mod.brushCount && (mod.firstBrush + bi) < outWorld.collision.brushes.size(); ++bi)
			{
				const auto& b = outWorld.collision.brushes[mod.firstBrush + bi];
				for (int a = 0; a < 3; ++a)
				{
					mod.mins[a] = std::min(mod.mins[a], b.mins[a]);
					mod.maxs[a] = std::max(mod.maxs[a], b.maxs[a]);
				}
			}
			for (uint32_t cmi = 0;
				 cmi < mod.colMeshCount && (mod.firstColMesh + cmi) < outWorld.collision.meshes.size(); ++cmi)
			{
				const auto& cm = outWorld.collision.meshes[mod.firstColMesh + cmi];
				for (int a = 0; a < 3; ++a)
				{
					mod.mins[a] = std::min(mod.mins[a], cm.mins[a]);
					mod.maxs[a] = std::max(mod.maxs[a], cm.maxs[a]);
				}
			}
		}
	}

	// World bounds from model 0.
	std::memcpy(outWorld.info.boundsMin, outWorld.models[0].mins, sizeof(outWorld.info.boundsMin));
	std::memcpy(outWorld.info.boundsMax, outWorld.models[0].maxs, sizeof(outWorld.info.boundsMax));

	// Regions (default to single "main" region if none authored).
	if (src.regions.empty())
	{
		dfw::Region defReg;
		defReg.name = "main";
		std::memcpy(defReg.mins, outWorld.info.boundsMin, sizeof(defReg.mins));
		std::memcpy(defReg.maxs, outWorld.info.boundsMax, sizeof(defReg.maxs));
		defReg.firstCluster = 0;
		defReg.clusterCount = (uint32_t)outWorld.clusters.size();
		defReg.firstArea = 0;
		defReg.areaCount = std::max<uint32_t>(1u, src.areaCount);
		outWorld.regions.push_back(std::move(defReg));
	}
	else
	{
		outWorld.regions = src.regions;
	}

	// Areas + Area BVH.
	outWorld.areas.areaCount = std::max<uint32_t>(1u, src.areaCount);
	outWorld.areas.cells = src.areaCells;
	if (!outWorld.areas.cells.empty())
	{
		std::vector<dfw::BvhItemBounds> items;
		items.reserve(outWorld.areas.cells.size());
		for (uint32_t i = 0; i < outWorld.areas.cells.size(); ++i)
		{
			dfw::BvhItemBounds b;
			std::memcpy(b.mins, outWorld.areas.cells[i].mins, sizeof(b.mins));
			std::memcpy(b.maxs, outWorld.areas.cells[i].maxs, sizeof(b.maxs));
			b.itemIndex = i;
			items.push_back(b);
		}
		dfw::BuildBvh(items, outWorld.areas.bvh, outWorld.areas.cellOrder, 4);
	}

	outWorld.portals = src.portals;
	outWorld.vis = src.vis;
	outWorld.hasSky = src.hasSky;
	outWorld.sky = src.sky;
	outWorld.fogs = src.fogs;
	outWorld.globalFog = src.globalFog;
	outWorld.entities = src.entities;
	outWorld.flares = src.flares;

	// Build world-model (model 0) cluster BVH for frustum culling & R_MarkFragments.
	{
		const auto& m0 = outWorld.models[0];
		std::vector<dfw::BvhItemBounds> items;
		items.reserve(m0.clusterCount);
		for (uint32_t i = 0; i < m0.clusterCount; ++i)
		{
			const uint32_t ci = m0.firstCluster + i;
			dfw::BvhItemBounds b;
			std::memcpy(b.mins, outWorld.clusters[ci].mins, sizeof(b.mins));
			std::memcpy(b.maxs, outWorld.clusters[ci].maxs, sizeof(b.maxs));
			b.itemIndex = ci;
			items.push_back(b);
		}
		dfw::BuildBvh(items, outWorld.clusterBvh, outWorld.clusterOrder, 4);
	}

	// Build world-model (model 0) collision brush BVH and collision mesh BVH.
	{
		const auto& m0 = outWorld.models[0];
		std::vector<dfw::BvhItemBounds> brushItems;
		brushItems.reserve(m0.brushCount);
		for (uint32_t i = 0; i < m0.brushCount && (m0.firstBrush + i) < outWorld.collision.brushes.size(); ++i)
		{
			const uint32_t bi = m0.firstBrush + i;
			dfw::BvhItemBounds b;
			std::memcpy(b.mins, outWorld.collision.brushes[bi].mins, sizeof(b.mins));
			std::memcpy(b.maxs, outWorld.collision.brushes[bi].maxs, sizeof(b.maxs));
			b.itemIndex = bi;
			brushItems.push_back(b);
		}
		dfw::BuildBvh(brushItems, outWorld.collision.brushBvh, outWorld.collision.brushOrder, 4);

		std::vector<dfw::BvhItemBounds> meshItems;
		meshItems.reserve(m0.colMeshCount);
		for (uint32_t i = 0; i < m0.colMeshCount && (m0.firstColMesh + i) < outWorld.collision.meshes.size(); ++i)
		{
			const uint32_t mi = m0.firstColMesh + i;
			dfw::BvhItemBounds b;
			std::memcpy(b.mins, outWorld.collision.meshes[mi].mins, sizeof(b.mins));
			std::memcpy(b.maxs, outWorld.collision.meshes[mi].maxs, sizeof(b.maxs));
			b.itemIndex = mi;
			meshItems.push_back(b);
		}
		dfw::BuildBvh(meshItems, outWorld.collision.meshBvh, outWorld.collision.meshOrder, 4);
	}

	// Finalize geometryHash (key for .dfl validation).
	outWorld.info.geometryHash = dfw::ComputeGeometryHash(outWorld);

	if (stats)
	{
		stats->inputMeshes = (uint32_t)src.meshes.size();
		stats->inputPatches = (uint32_t)src.patches.size();
		stats->outputClusters = (uint32_t)outWorld.clusters.size();
		stats->outputVertices = 0;
		stats->outputTriangles = 0;
		for (const auto& c : outWorld.clusters)
		{
			stats->outputVertices += c.VertexCount();
			if (!c.lods.empty())
				stats->outputTriangles += (uint32_t)(c.lods[0].indices.size() / 3);
		}
		stats->outputColBrushes = (uint32_t)outWorld.collision.brushes.size();
		stats->outputColMeshes = (uint32_t)outWorld.collision.meshes.size();
		stats->weldedNormals = totalWeldedNormals;
		stats->subdividedLiquidTris = totalSubdividedLiquidTris;
	}

	return true;
}

} // namespace df3convert
