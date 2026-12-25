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
#include "src/core/surfaceflags.h"
#include "tools/convert/mesh_opt.h"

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

constexpr uint32_t kSurfSky = SURF_SKY;
constexpr uint32_t kSurfNoDraw = SURF_NODRAW;
constexpr uint32_t kContentsSolid = CONTENTS_SOLID;
constexpr uint32_t kContentsLava = CONTENTS_LAVA;
constexpr uint32_t kContentsWater = CONTENTS_WATER;
constexpr uint32_t kContentsSlime = CONTENTS_SLIME;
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
	int16_t lmNum;

	bool operator<(const ClusterKey& o) const
	{
		return std::tie(modelIdx, regionIdx, materialIdx, attrBits, surfaceFlags, fogNum, lmNum) <
			   std::tie(o.modelIdx, o.regionIdx, o.materialIdx, o.attrBits, o.surfaceFlags, o.fogNum, o.lmNum);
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

// Shelf packer for automatic lightmap UV1 atlas generation (Blender workflow, 08.12).
// Handles both:
//   1. Meshes with Blender-authored UV1 (remapped by world surface area onto non-overlapping pages).
//   2. Meshes without UV1 (isometric per-triangle chart projection packed onto pages).
struct ShelfAtlas
{
	float pageSize = 128.0f;
	float pad = 2.0f;
	int16_t curPage = 0;
	float cursorX = 2.0f;
	float cursorY = 2.0f;
	float rowH = 0.0f;
	uint32_t pagesUsed = 0;

	void Init(int16_t startPage, uint32_t pagePixels, float padding)
	{
		pageSize = (float)std::max<uint32_t>(32u, pagePixels);
		pad = std::clamp(padding, 1.0f, pageSize * 0.1f);
		curPage = startPage;
		cursorX = pad;
		cursorY = pad;
		rowH = 0.0f;
		pagesUsed = 0;
	}

	int16_t AllocDedicatedPage()
	{
		if (rowH > 0.0f || cursorY > pad || cursorX > pad)
		{
			curPage++;
			cursorX = pad;
			cursorY = pad;
			rowH = 0.0f;
		}
		const int16_t p = curPage++;
		pagesUsed++;
		return p;
	}

	void AllocRect(float w, float h, int16_t& outPage, float& outX, float& outY)
	{
		const float usable = pageSize - 2.0f * pad;
		w = std::clamp(w, 1.0f, usable);
		h = std::clamp(h, 1.0f, usable);
		if (cursorX + w + pad > pageSize)
		{
			cursorX = pad;
			cursorY += rowH + pad;
			rowH = 0.0f;
		}
		if (cursorY + h + pad > pageSize)
		{
			curPage++;
			cursorX = pad;
			cursorY = pad;
			rowH = 0.0f;
		}
		if (pagesUsed == 0 || (uint32_t)(curPage + 1) > pagesUsed)
			pagesUsed = (uint32_t)(curPage + 1);
		outPage = curPage;
		outX = cursorX;
		outY = cursorY;
		cursorX += w + pad;
		if (h > rowH)
			rowH = h;
	}
};

double ComputeMeshSurfaceArea(const SceneMesh& sm)
{
	double area = 0.0;
	for (size_t i = 0; i + 2 < sm.indices.size(); i += 3)
	{
		const uint32_t i0 = sm.indices[i + 0];
		const uint32_t i1 = sm.indices[i + 1];
		const uint32_t i2 = sm.indices[i + 2];
		const float ax = sm.positions[(size_t)i1 * 3 + 0] - sm.positions[(size_t)i0 * 3 + 0];
		const float ay = sm.positions[(size_t)i1 * 3 + 1] - sm.positions[(size_t)i0 * 3 + 1];
		const float az = sm.positions[(size_t)i1 * 3 + 2] - sm.positions[(size_t)i0 * 3 + 2];
		const float bx = sm.positions[(size_t)i2 * 3 + 0] - sm.positions[(size_t)i0 * 3 + 0];
		const float by = sm.positions[(size_t)i2 * 3 + 1] - sm.positions[(size_t)i0 * 3 + 1];
		const float bz = sm.positions[(size_t)i2 * 3 + 2] - sm.positions[(size_t)i0 * 3 + 2];
		const float cx = ay * bz - az * by;
		const float cy = az * bx - ax * bz;
		const float cz = ax * by - ay * bx;
		area += 0.5 * std::sqrt((double)cx * cx + (double)cy * cy + (double)cz * cz);
	}
	return area;
}

void PackUnmappedTriangles(const SceneMesh& sm,
						   const CompileOptions& opt,
						   ShelfAtlas& atlas,
						   std::vector<SceneMesh>& outSplit)
{
	const size_t triCount = sm.indices.size() / 3;
	const size_t vc = sm.positions.size() / 3;
	if (triCount == 0 || vc < 3)
		return;

	const float usable = atlas.pageSize - 2.0f * atlas.pad;
	const float invScale = 1.0f / std::max(0.5f, opt.lightmapUnitsPerTexel);
	const float invPage = 1.0f / atlas.pageSize;

	// Fast path: if all vertices lie in a single plane with consistent normal (e.g. a planar wall/floor),
	// project the mesh as one continuous planar chart without duplicating shared vertices.
	if (sm.normals.size() == vc * 3)
	{
		float n0[3] = { sm.normals[0], sm.normals[1], sm.normals[2] };
		const float nlen = std::sqrt(n0[0] * n0[0] + n0[1] * n0[1] + n0[2] * n0[2]);
		if (nlen > 1e-5f)
		{
			n0[0] /= nlen;
			n0[1] /= nlen;
			n0[2] /= nlen;
			const float p0[3] = { sm.positions[0], sm.positions[1], sm.positions[2] };
			bool coplanar = true;
			for (size_t i = 1; i < vc; ++i)
			{
				const float* pi = &sm.positions[i * 3];
				const float* ni = &sm.normals[i * 3];
				const float dist = std::fabs((pi[0] - p0[0]) * n0[0] + (pi[1] - p0[1]) * n0[1] + (pi[2] - p0[2]) * n0[2]);
				const float dot = ni[0] * n0[0] + ni[1] * n0[1] + ni[2] * n0[2];
				if (dist > 0.25f || dot < 0.999f)
				{
					coplanar = false;
					break;
				}
			}
			if (coplanar)
			{
				float up[3] = { 0.0f, 0.0f, 1.0f };
				if (std::fabs(n0[2]) > 0.9f)
				{
					up[0] = 1.0f;
					up[2] = 0.0f;
				}
				float tx[3] = { up[1] * n0[2] - up[2] * n0[1], up[2] * n0[0] - up[0] * n0[2],
								up[0] * n0[1] - up[1] * n0[0] };
				const float tlen = std::sqrt(tx[0] * tx[0] + tx[1] * tx[1] + tx[2] * tx[2]);
				tx[0] /= tlen;
				tx[1] /= tlen;
				tx[2] /= tlen;
				float ty[3] = { n0[1] * tx[2] - n0[2] * tx[1], n0[2] * tx[0] - n0[0] * tx[2],
								n0[0] * tx[1] - n0[1] * tx[0] };

				std::vector<float> lu(vc), lv(vc);
				float minU = std::numeric_limits<float>::max(), maxU = -std::numeric_limits<float>::max();
				float minV = std::numeric_limits<float>::max(), maxV = -std::numeric_limits<float>::max();
				for (size_t i = 0; i < vc; ++i)
				{
					const float dx = sm.positions[i * 3 + 0] - p0[0];
					const float dy = sm.positions[i * 3 + 1] - p0[1];
					const float dz = sm.positions[i * 3 + 2] - p0[2];
					lu[i] = (dx * tx[0] + dy * tx[1] + dz * tx[2]) * invScale;
					lv[i] = (dx * ty[0] + dy * ty[1] + dz * ty[2]) * invScale;
					minU = std::min(minU, lu[i]);
					maxU = std::max(maxU, lu[i]);
					minV = std::min(minV, lv[i]);
					maxV = std::max(maxV, lv[i]);
				}
				float cw = std::max(2.0f, maxU - minU);
				float ch = std::max(2.0f, maxV - minV);
				float fit = 1.0f;
				if (cw > usable || ch > usable)
				{
					fit = std::min(usable / cw, usable / ch);
					cw *= fit;
					ch *= fit;
				}
				int16_t page = 0;
				float ox = 0.0f, oy = 0.0f;
				atlas.AllocRect(cw, ch, page, ox, oy);

				SceneMesh dst = sm;
				dst.attrBits = (dst.attrBits & ~dfw::kAttrTangent) | dfw::kAttrUv1;
				dst.tangents.clear();
				dst.lightmapNum = page;
				dst.uv1.resize(vc * 2);
				for (size_t i = 0; i < vc; ++i)
				{
					dst.uv1[i * 2 + 0] = (ox + (lu[i] - minU) * fit) * invPage;
					dst.uv1[i * 2 + 1] = (oy + (lv[i] - minV) * fit) * invPage;
				}
				outSplit.push_back(std::move(dst));
				return;
			}
		}
	}

	struct TriChart
	{
		size_t triIdx = 0;
		uint32_t v0 = 0, v1 = 0, v2 = 0;
		float localU[3] = {};
		float localV[3] = {};
		float w = 2.0f;
		float h = 2.0f;
	};

	std::vector<TriChart> charts;
	charts.reserve(triCount);

	for (size_t t = 0; t < triCount; ++t)
	{
		uint32_t v[3] = { sm.indices[t * 3 + 0], sm.indices[t * 3 + 1], sm.indices[t * 3 + 2] };
		const float* p0 = &sm.positions[(size_t)v[0] * 3];
		const float* p1 = &sm.positions[(size_t)v[1] * 3];
		const float* p2 = &sm.positions[(size_t)v[2] * 3];

		auto distSq = [](const float* a, const float* b) {
			const float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
			return dx * dx + dy * dy + dz * dz;
		};
		const float d01 = distSq(p0, p1);
		const float d12 = distSq(p1, p2);
		const float d20 = distSq(p2, p0);
		// Rotate vertex order so edge (0->1) is the longest edge (minimizes bounding box height).
		if (d12 >= d01 && d12 >= d20)
		{
			uint32_t tmp = v[0];
			v[0] = v[1];
			v[1] = v[2];
			v[2] = tmp;
		}
		else if (d20 >= d01 && d20 >= d12)
		{
			uint32_t tmp = v[2];
			v[2] = v[1];
			v[1] = v[0];
			v[0] = tmp;
		}

		p0 = &sm.positions[(size_t)v[0] * 3];
		p1 = &sm.positions[(size_t)v[1] * 3];
		p2 = &sm.positions[(size_t)v[2] * 3];

		float e0[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
		float e1[3] = { p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2] };
		const float len0 = std::sqrt(e0[0] * e0[0] + e0[1] * e0[1] + e0[2] * e0[2]);

		TriChart c;
		c.triIdx = t;
		c.v0 = v[0];
		c.v1 = v[1];
		c.v2 = v[2];

		if (len0 > 1e-5f)
		{
			const float ux = e0[0] / len0, uy = e0[1] / len0, uz = e0[2] / len0;
			const float proj = e1[0] * ux + e1[1] * uy + e1[2] * uz;
			const float px = e1[0] - proj * ux;
			const float py = e1[1] - proj * uy;
			const float pz = e1[2] - proj * uz;
			const float height = std::sqrt(px * px + py * py + pz * pz);

			float u0 = 0.0f, u1 = len0 * invScale, u2 = proj * invScale;
			float v0 = 0.0f, v1 = 0.0f, v2 = height * invScale;
			const float minU = std::min({ u0, u1, u2 });
			const float maxU = std::max({ u0, u1, u2 });
			u0 -= minU;
			u1 -= minU;
			u2 -= minU;
			// Guarantee sub-texel triangles still cover at least one texel center.
			const float spanU = maxU - minU;
			const float spanV = v2;
			if (spanU < 1.5f && spanV < 1.5f)
			{
				const float shiftU = 0.5f * (2.0f - spanU);
				const float shiftV = 0.5f * (2.0f - spanV);
				u0 += shiftU; u1 += shiftU; u2 += shiftU;
				v0 += shiftV; v1 += shiftV; v2 += shiftV;
			}
			float cw = std::max(2.0f, spanU);
			float ch = std::max(2.0f, spanV);
			if (cw > usable || ch > usable)
			{
				const float fit = std::min(usable / cw, usable / ch);
				u0 *= fit; u1 *= fit; u2 *= fit;
				v2 *= fit;
				cw *= fit; ch *= fit;
			}
			c.localU[0] = u0; c.localU[1] = u1; c.localU[2] = u2;
			c.localV[0] = v0; c.localV[1] = v1; c.localV[2] = v2;
			c.w = std::max(2.0f, cw);
			c.h = std::max(2.0f, ch);
		}
		else
		{
			c.localU[0] = 0.0f; c.localU[1] = 2.0f; c.localU[2] = 0.0f;
			c.localV[0] = 0.0f; c.localV[1] = 0.0f; c.localV[2] = 2.0f;
			c.w = 2.0f;
			c.h = 2.0f;
		}
		charts.push_back(c);
	}

	std::sort(charts.begin(), charts.end(), [](const TriChart& a, const TriChart& b) {
		if (a.h != b.h)
			return a.h > b.h;
		return a.w > b.w;
	});

	const bool hasUv2 = (sm.attrBits & dfw::kAttrUv2) && sm.uv2.size() == (sm.positions.size() / 3) * 2;
	const bool hasCol = (sm.attrBits & dfw::kAttrColor) && sm.colors.size() == (sm.positions.size() / 3) * 4;

	std::map<int16_t, SceneMesh> byPage;
	for (const auto& c : charts)
	{
		int16_t page = 0;
		float ox = 0.0f, oy = 0.0f;
		atlas.AllocRect(c.w, c.h, page, ox, oy);

		auto it = byPage.find(page);
		if (it == byPage.end())
		{
			SceneMesh dst;
			dst.name = sm.name;
			dst.material = sm.material;
			dst.modelIdx = sm.modelIdx;
			dst.regionIdx = sm.regionIdx;
			dst.attrBits = (sm.attrBits & ~dfw::kAttrTangent) | dfw::kAttrUv1;
			dst.surfaceFlags = sm.surfaceFlags;
			dst.contentFlags = sm.contentFlags;
			dst.fogNum = sm.fogNum;
			dst.lightmapNum = page;
			it = byPage.emplace(page, std::move(dst)).first;
		}
		SceneMesh& dst = it->second;
		const uint32_t base = (uint32_t)(dst.positions.size() / 3);
		const uint32_t vs[3] = { c.v0, c.v1, c.v2 };
		for (int k = 0; k < 3; ++k)
		{
			const uint32_t sv = vs[k];
			dst.positions.insert(dst.positions.end(), &sm.positions[(size_t)sv * 3], &sm.positions[(size_t)sv * 3 + 3]);
			dst.normals.insert(dst.normals.end(), &sm.normals[(size_t)sv * 3], &sm.normals[(size_t)sv * 3 + 3]);
			dst.uv0.insert(dst.uv0.end(), &sm.uv0[(size_t)sv * 2], &sm.uv0[(size_t)sv * 2 + 2]);
			dst.uv1.push_back((ox + c.localU[k]) * invPage);
			dst.uv1.push_back((oy + c.localV[k]) * invPage);
			if (hasUv2)
				dst.uv2.insert(dst.uv2.end(), &sm.uv2[(size_t)sv * 2], &sm.uv2[(size_t)sv * 2 + 2]);
			if (hasCol)
				dst.colors.insert(dst.colors.end(), &sm.colors[(size_t)sv * 4], &sm.colors[(size_t)sv * 4 + 4]);
			dst.indices.push_back(base + (uint32_t)k);
		}
	}

	for (auto& kv : byPage)
		outSplit.push_back(std::move(kv.second));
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

	// Build material lookup table keyed by (canonical name, isNoDraw).
	// EF2 BSPs frequently emit duplicate LUMP_SHADERS entries sharing a texture name
	// where an earlier slot carries SURF_NODRAW (clip/shadow brush) and a later slot
	// is visible; keying by name alone would attach kSurfNoDraw to visible geometry.
	outWorld.materials = src.materials;
	std::map<std::pair<std::string, bool>, uint32_t> matLookup;
	for (uint32_t i = 0; i < outWorld.materials.size(); ++i)
	{
		outWorld.materials[i].name = dfw::CanonicalizePath(LowerStem(outWorld.materials[i].name));
		outWorld.materials[i].surfaceFlags = dfw::SanitizeSurfaceFlags(outWorld.materials[i].surfaceFlags);
		outWorld.materials[i].contentFlags = dfw::SanitizeContentFlags(outWorld.materials[i].contentFlags);
		const bool isNoDraw = (outWorld.materials[i].surfaceFlags & kSurfNoDraw) != 0;
		matLookup.emplace(std::make_pair(outWorld.materials[i].name, isNoDraw), i);
	}
	auto ensureMaterial = [&](const std::string& name, bool wantNoDraw = false) -> uint32_t {
		const std::string key = dfw::CanonicalizePath(LowerStem(name.empty() ? "default" : name));
		auto it = matLookup.find(std::make_pair(key, wantNoDraw));
		if (it != matLookup.end())
			return it->second;
		const uint32_t idx = (uint32_t)outWorld.materials.size();
		outWorld.materials.push_back({ key, wantNoDraw ? kSurfNoDraw : 0u, dfw::kContentSolid });
		matLookup[std::make_pair(key, wantNoDraw)] = idx;
		return idx;
	};

	// Determine number of models (at least 1: model 0 = world).
	uint32_t modelCount = std::max<uint32_t>(1u, (uint32_t)src.models.size());
	for (const auto& m : src.meshes)
		modelCount = std::max(modelCount, m.modelIdx + 1);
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
		outWorld.models[i].contents = dfw::SanitizeContentFlags(src.models[i].contents);
	}

	// Copy collision brushes & planes (sanitizing to DF3-known flag bits, FMT-15).
	outWorld.collision.planes = src.planes;
	outWorld.collision.brushSides = src.brushSides;
	for (auto& bs : outWorld.collision.brushSides)
		bs.surfaceFlags = dfw::SanitizeSurfaceFlags(bs.surfaceFlags);
	outWorld.collision.brushes = src.brushes;
	for (auto& b : outWorld.collision.brushes)
		b.contentFlags = dfw::SanitizeContentFlags(b.contentFlags);

	// 1. Auto-pack lightmap UV1 for static world meshes without explicit lightmapNum >= 0.
	int16_t maxExplicitLmPage = -1;
	for (const auto& sm : src.meshes)
	{
		if (sm.lightmapNum > maxExplicitLmPage)
			maxExplicitLmPage = sm.lightmapNum;
	}

	std::vector<SceneMesh> workingMeshes;
	workingMeshes.reserve(src.meshes.size());
	ShelfAtlas lmAtlas;
	lmAtlas.Init((int16_t)(maxExplicitLmPage + 1), opt.lightmapPagePixels, opt.lightmapChartPadding);

	for (const auto& sm : src.meshes)
	{
		if (sm.positions.empty() || sm.indices.empty())
			continue;
		const bool meshNoDraw = (sm.surfaceFlags & kSurfNoDraw) != 0;
		const uint32_t matIdx = ensureMaterial(sm.material, meshNoDraw);
		const uint32_t sflags = sm.surfaceFlags | outWorld.materials[matIdx].surfaceFlags;
		const uint32_t cflags = outWorld.materials[matIdx].contentFlags;
		if ((sflags & kSurfNoDraw) != 0)
			continue;

		const bool hasBlenderUv1 = (sm.attrBits & dfw::kAttrUv1) != 0 &&
								   sm.uv1.size() == (sm.positions.size() / 3) * 2;
		// Preserve vertex-lit BSP props/terrain (MST_TRIANGLE_SOUP / MST_TERRAIN) that
		// already carry baked non-white vertex colors; per-triangle auto-packing breaks
		// small prop triangles into sub-texel faceted charts.
		bool hasBakedVertexColor = false;
		if (!hasBlenderUv1 && (sm.attrBits & dfw::kAttrColor) != 0 &&
			sm.colors.size() == (sm.positions.size() / 3) * 4)
		{
			for (size_t ci = 0; ci + 3 < sm.colors.size(); ci += 4)
			{
				if (sm.colors[ci] < 250 || sm.colors[ci + 1] < 250 || sm.colors[ci + 2] < 250)
				{
					hasBakedVertexColor = true;
					break;
				}
			}
		}

		const bool needsAutoLm = opt.autoPackLightmapUv1 && sm.lightmapNum < 0 && sm.modelIdx == 0 &&
								 (sflags & kSurfSky) == 0 && (cflags & kContentsLiquidMask) == 0 &&
								 !hasBakedVertexColor;
		if (!needsAutoLm)
		{
			workingMeshes.push_back(sm);
			continue;
		}
		if (hasBlenderUv1)
		{
			// Preserve Blender-authored UV1 layout, placing it into a non-overlapping
			// slot (or dedicated page for large meshes) based on world surface area.
			// Account for ~55% UV packing efficiency after Smart UV Project + margin
			// so compact architectural meshes (e.g. shuttle hull parts) keep crisp shadows.
			SceneMesh packed = sm;
			const double area = ComputeMeshSurfaceArea(sm);
			const float sidePx = (float)std::sqrt(std::max(1.0, area / 0.55)) / std::max(0.5f, opt.lightmapUnitsPerTexel);
			const float usable = lmAtlas.pageSize - 2.0f * lmAtlas.pad;
			const float invP = 1.0f / lmAtlas.pageSize;

			float minU = std::numeric_limits<float>::max(), maxU = -std::numeric_limits<float>::max();
			float minV = std::numeric_limits<float>::max(), maxV = -std::numeric_limits<float>::max();
			for (size_t i = 0; i + 1 < packed.uv1.size(); i += 2)
			{
				minU = std::min(minU, packed.uv1[i]);
				maxU = std::max(maxU, packed.uv1[i]);
				minV = std::min(minV, packed.uv1[i + 1]);
				maxV = std::max(maxV, packed.uv1[i + 1]);
			}
			const float spanU = std::max(1e-5f, maxU - minU);
			const float spanV = std::max(1e-5f, maxV - minV);

			int16_t page = 0;
			float ox = lmAtlas.pad, oy = lmAtlas.pad, w = usable, h = usable;
			if (sidePx >= usable * 0.65f)
			{
				page = lmAtlas.AllocDedicatedPage();
			}
			else
			{
				const float sz = std::clamp(sidePx, 28.0f, usable);
				w = sz;
				h = sz;
				lmAtlas.AllocRect(w, h, page, ox, oy);
			}
			for (size_t i = 0; i + 1 < packed.uv1.size(); i += 2)
			{
				const float nu = (packed.uv1[i] - minU) / spanU;
				const float nv = (packed.uv1[i + 1] - minV) / spanV;
				packed.uv1[i] = (ox + nu * w) * invP;
				packed.uv1[i + 1] = (oy + nv * h) * invP;
			}
			packed.lightmapNum = page;
			workingMeshes.push_back(std::move(packed));
		}
		else
		{
			// Fallback: mesh arrived without UV1; generate isometric per-triangle UV1 charts.
			PackUnmappedTriangles(sm, opt, lmAtlas, workingMeshes);
		}
	}

	// 2. Group & merge surfaces into material-merged clusters per (model, region, material, fog, lightmap).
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
		c.surfaceFlags = dfw::SanitizeSurfaceFlags(key.surfaceFlags);
		c.fogNum = key.fogNum;
		c.lightmapNum = key.lmNum;
		return merged.emplace(key, std::move(c)).first->second;
	};

	uint32_t totalSubdividedLiquidTris = 0;
	for (const auto& sm : workingMeshes)
	{
		if (sm.positions.empty() || sm.indices.empty())
			continue;
		const uint32_t matIdx = ensureMaterial(sm.material, (sm.surfaceFlags & kSurfNoDraw) != 0);
		const uint32_t sflags = sm.surfaceFlags | outWorld.materials[matIdx].surfaceFlags;
		const uint32_t cflags = outWorld.materials[matIdx].contentFlags;
		ClusterKey key{ sm.modelIdx,
						sm.regionIdx,
						matIdx,
						sm.attrBits & ~dfw::kAttrTangent, // tangents recomputed uniformly below if needed
						sflags,
						sm.fogNum,
						sm.lightmapNum };
		if (sm.attrBits & dfw::kAttrTangent)
			key.attrBits |= dfw::kAttrTangent;
		dfw::Cluster& dst = addCluster(key);
		if (opt.liquidSubdivideStep > 0.0f && (cflags & kContentsLiquidMask) != 0)
		{
			SceneMesh sub;
			totalSubdividedLiquidTris += SubdivideLiquidMesh(sm, opt.liquidSubdivideStep, opt.liquidMaxCellsPerMesh, sub);
			AppendMeshToCluster(dst, sub.positions, sub.normals, sub.uv0, sub.uv1, sub.uv2, sub.colors, sub.tangents,
								sub.indices);
		}
		else
		{
			AppendMeshToCluster(dst, sm.positions, sm.normals, sm.uv0, sm.uv1, sm.uv2, sm.colors, sm.tangents,
								sm.indices);
		}
	}

	// Collision meshes per model (from collision.src extraColMeshes + collision.glb).
	std::vector<std::vector<dfw::ColMesh>> perModelColMeshes(modelCount);

	// Extra authored collision meshes from collision.src attach to their declared modelIdx.
	for (const auto& ecm : src.extraColMeshes)
	{
		if (ecm.vertices.empty() || ecm.indices.empty())
			continue;
		perModelColMeshes[ecm.modelIdx].push_back(
			BuildColMeshFromTris(ecm.vertices,
								 ecm.indices,
								 dfw::SanitizeContentFlags(ecm.contentFlags),
								 dfw::SanitizeSurfaceFlags(ecm.surfaceFlags),
								 ecm.materialIdx));
	}

	// Blender-authored collision meshes from optional collision.glb (GEO-09).
	for (const auto& cm : src.collisionMeshes)
	{
		if (cm.positions.empty() || cm.indices.empty())
			continue;
		const uint32_t matIdx = ensureMaterial(cm.material);
		const uint32_t matContent = outWorld.materials[matIdx].contentFlags;
		const uint32_t cflags = dfw::SanitizeContentFlags(
			cm.contentFlags != 0 ? cm.contentFlags : (matContent != 0 ? matContent : dfw::kContentSolid));
		const uint32_t sflags = dfw::SanitizeSurfaceFlags(cm.surfaceFlags | outWorld.materials[matIdx].surfaceFlags);
		perModelColMeshes[cm.modelIdx].push_back(
			BuildColMeshFromTris(cm.positions, cm.indices, cflags, sflags, matIdx));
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
			const uint32_t lods = isLiquid ? 1u : opt.lodLevels;
			OptimizeCluster(c, lods, opt.computeTangents);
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

	outWorld.vis = src.vis;
	outWorld.hasSky = src.hasSky;
	outWorld.sky = src.sky;
	outWorld.sky.skyMaterial = dfw::CanonicalizePath(outWorld.sky.skyMaterial);
	outWorld.sky.cubemap = dfw::CanonicalizePath(outWorld.sky.cubemap);
	for (auto& hl : outWorld.sky.horizonLayers)
	{
		hl.texture = dfw::CanonicalizePath(hl.texture);
		hl.emissive = dfw::CanonicalizePath(hl.emissive);
	}
	outWorld.fogs = src.fogs;
	for (auto& fg : outWorld.fogs)
		fg.material = dfw::CanonicalizePath(fg.material);
	outWorld.globalFog = src.globalFog;
	outWorld.entities = src.entities;
	dfw::ParseLegacyEntitiesText(src.entities, outWorld.entityList);
	outWorld.flares = src.flares;
	outWorld.lights = src.lights;

	// MAP-01c: Copy authored 3D prop/vegetation instances and build spatial AABB-BVH.
	outWorld.instances.models = src.instances.models;
	for (auto& im : outWorld.instances.models)
		im.path = dfw::CanonicalizePath(im.path);
	outWorld.instances.instances = src.instances.instances;
	dfw::BuildRoofDepthMap(outWorld, outWorld.roof);
	if (!outWorld.instances.instances.empty())
	{
		std::vector<dfw::BvhItemBounds> instBounds;
		instBounds.reserve(outWorld.instances.instances.size());
		for (uint32_t i = 0; i < (uint32_t)outWorld.instances.instances.size(); ++i)
		{
			const dfw::Instance& inst = outWorld.instances.instances[i];
			const float cx = inst.transform[3];
			const float cy = inst.transform[7];
			const float cz = inst.transform[11];
			float r = inst.cullRadius;
			if (!(r > 0.0f) && inst.modelIdx < outWorld.instances.models.size())
			{
				const dfw::InstanceModel& m = outWorld.instances.models[inst.modelIdx];
				const float dx = (m.boundsMax[0] - m.boundsMin[0]) * 0.5f;
				const float dy = (m.boundsMax[1] - m.boundsMin[1]) * 0.5f;
				const float dz = (m.boundsMax[2] - m.boundsMin[2]) * 0.5f;
				const float sx = std::sqrt(inst.transform[0] * inst.transform[0] + inst.transform[4] * inst.transform[4] + inst.transform[8] * inst.transform[8]);
				const float sy = std::sqrt(inst.transform[1] * inst.transform[1] + inst.transform[5] * inst.transform[5] + inst.transform[9] * inst.transform[9]);
				const float sz = std::sqrt(inst.transform[2] * inst.transform[2] + inst.transform[6] * inst.transform[6] + inst.transform[10] * inst.transform[10]);
				const float smax = std::max(sx, std::max(sy, sz));
				r = std::sqrt(dx * dx + dy * dy + dz * dz) * smax;
			}
			if (!(r > 0.0f))
				r = 64.0f;
			dfw::BvhItemBounds b;
			b.mins[0] = cx - r; b.mins[1] = cy - r; b.mins[2] = cz - r;
			b.maxs[0] = cx + r; b.maxs[1] = cy + r; b.maxs[2] = cz + r;
			b.itemIndex = i;
			instBounds.push_back(b);
		}
		dfw::BuildBvh(instBounds, outWorld.instances.bvh, outWorld.instances.instanceOrder, 16);
	}

	// IBL-02: Extract misc_cubemap entities into the native DFW IBLP chunk so offline
	// df3bake and the Vulkan runtime share one authoritative probe table.
	{
		auto parseQuoted = [](const std::string& text, size_t& pos, std::string& tok) -> bool {
			while (pos < text.size() && text[pos] != '"' && text[pos] != '{' && text[pos] != '}')
				++pos;
			if (pos >= text.size() || text[pos] != '"')
				return false;
			++pos;
			tok.clear();
			while (pos < text.size() && text[pos] != '"')
				tok.push_back(text[pos++]);
			if (pos < text.size() && text[pos] == '"')
				++pos;
			return true;
		};
		size_t pos = 0;
		const std::string& ents = outWorld.entities;
		while (pos < ents.size())
		{
			const size_t open = ents.find('{', pos);
			if (open == std::string::npos)
				break;
			const size_t close = ents.find('}', open + 1);
			if (close == std::string::npos)
				break;
			size_t cur = open + 1;
			std::string cls, name, targetname;
			float origin[3] = { 0.0f, 0.0f, 0.0f };
			bool hasOrigin = false;
			float radius = 512.0f;
			while (cur < close)
			{
				std::string k, v;
				if (!parseQuoted(ents, cur, k) || cur >= close)
					break;
				if (!parseQuoted(ents, cur, v))
					break;
				if (k == "classname")
					cls = v;
				else if (k == "name")
					name = v;
				else if (k == "targetname")
					targetname = v;
				else if (k == "origin")
					hasOrigin = (std::sscanf(v.c_str(), "%f %f %f", &origin[0], &origin[1], &origin[2]) == 3);
				else if (k == "radius")
					std::sscanf(v.c_str(), "%f", &radius);
			}
			if (cls == "misc_cubemap" && hasOrigin && outWorld.probes.size() < dfw::kMaxIblProbes)
			{
				dfw::IblProbe pr;
				pr.name = !name.empty() ? name : (!targetname.empty() ? targetname : ("probe_" + std::to_string(outWorld.probes.size())));
				pr.origin[0] = origin[0];
				pr.origin[1] = origin[1];
				pr.origin[2] = origin[2];
				pr.radius = (radius > 0.0f) ? radius : 512.0f;
				outWorld.probes.push_back(std::move(pr));
			}
			pos = close + 1;
		}
	}

	// If scene.glb defines a Directional sun light (KHR_lights_punctual), sync sky sunDir/sunColor
	// so runtime CSM shadows and water reflections automatically match Blender's sun.
	for (const auto& lt : outWorld.lights)
	{
		if (lt.type == dfw::LightType::Directional)
		{
			outWorld.sky.sunDir[0] = -lt.direction[0];
			outWorld.sky.sunDir[1] = -lt.direction[1];
			outWorld.sky.sunDir[2] = -lt.direction[2];
			outWorld.sky.sunColor[0] = lt.color[0];
			outWorld.sky.sunColor[1] = lt.color[1];
			outWorld.sky.sunColor[2] = lt.color[2];
			break;
		}
	}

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
		stats->autoPackedPages = lmAtlas.pagesUsed;
		stats->lightsCount = (uint32_t)outWorld.lights.size();
	}

	return true;
}

} // namespace df3convert
