/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/patch_tess.h"

#include "src/render/vulkan/utils/mikktspace/mikktspace.h"
#include "third_party/meshoptimizer/meshoptimizer.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <tuple>

namespace df3convert
{

namespace
{

inline void VecSub(const float a[3], const float b[3], float out[3])
{
	out[0] = a[0] - b[0];
	out[1] = a[1] - b[1];
	out[2] = a[2] - b[2];
}

inline void VecCross(const float a[3], const float b[3], float out[3])
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

inline float VecLen(const float v[3])
{
	return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

inline float VecNormalize(float v[3])
{
	const float len = VecLen(v);
	if (len > 1e-8f)
	{
		const float inv = 1.0f / len;
		v[0] *= inv;
		v[1] *= inv;
		v[2] *= inv;
	}
	return len;
}

PatchCtrlVert LerpCtrl(const PatchCtrlVert& a, const PatchCtrlVert& b)
{
	PatchCtrlVert out;
	for (int i = 0; i < 3; ++i)
	{
		out.pos[i] = 0.5f * (a.pos[i] + b.pos[i]);
		out.normal[i] = 0.5f * (a.normal[i] + b.normal[i]);
	}
	for (int i = 0; i < 2; ++i)
	{
		out.uv0[i] = 0.5f * (a.uv0[i] + b.uv0[i]);
		out.uv1[i] = 0.5f * (a.uv1[i] + b.uv1[i]);
		out.uv2[i] = 0.5f * (a.uv2[i] + b.uv2[i]);
	}
	for (int i = 0; i < 4; ++i)
		out.color[i] = (uint8_t)(((uint32_t)a.color[i] + (uint32_t)b.color[i]) >> 1);
	for (int i = 0; i < 6; ++i)
		out.uv1Extra[i] = 0.5f * (a.uv1Extra[i] + b.uv1Extra[i]);
	return out;
}

// Distance from midpoint of quadratic Bezier (p0, p1, p2) to chord midpoint.
// Matches Q3 tr_curve.cpp::SubdividePatchToGrid error metric.
float CurveFlatnessError(const float p0[3], const float p1[3], const float p2[3])
{
	float midChord[3], midCurve[3], diff[3];
	for (int i = 0; i < 3; ++i)
	{
		midChord[i] = 0.5f * (p0[i] + p2[i]);
		midCurve[i] = 0.25f * p0[i] + 0.5f * p1[i] + 0.25f * p2[i];
		diff[i] = midCurve[i] - midChord[i];
	}
	return VecLen(diff);
}

struct GridWork
{
	uint32_t w = 0;
	uint32_t h = 0;
	std::vector<PatchCtrlVert> verts; // h rows * w cols

	PatchCtrlVert& At(uint32_t x, uint32_t y) { return verts[(size_t)y * w + x]; }
	const PatchCtrlVert& At(uint32_t x, uint32_t y) const { return verts[(size_t)y * w + x]; }
};

void TransposeGrid(GridWork& g)
{
	GridWork t;
	t.w = g.h;
	t.h = g.w;
	t.verts.resize(g.verts.size());
	for (uint32_t y = 0; y < g.h; ++y)
		for (uint32_t x = 0; x < g.w; ++x)
			t.At(y, x) = g.At(x, y);
	g = std::move(t);
}

// Subdivide horizontally along columns (matches Q3 de Casteljau midpoint split).
void SubdivideHorizontal(GridWork& g, float maxError, uint32_t maxDim)
{
	for (uint32_t j = 0; j + 2 < g.w; j += 2)
	{
		if (g.w + 2 > maxDim)
			break;

		float worst = 0.0f;
		for (uint32_t row = 0; row < g.h; ++row)
		{
			const float err = CurveFlatnessError(g.At(j, row).pos, g.At(j + 1, row).pos, g.At(j + 2, row).pos);
			if (err > worst)
				worst = err;
		}
		if (worst <= maxError)
			continue;

		// Insert 2 new columns at j+1..j+3 via de Casteljau split of [j, j+1, j+2].
		const uint32_t newW = g.w + 2;
		std::vector<PatchCtrlVert> next((size_t)g.h * newW);
		for (uint32_t row = 0; row < g.h; ++row)
		{
			for (uint32_t col = 0; col <= j; ++col)
				next[(size_t)row * newW + col] = g.At(col, row);

			const PatchCtrlVert& a = g.At(j, row);
			const PatchCtrlVert& b = g.At(j + 1, row);
			const PatchCtrlVert& c = g.At(j + 2, row);
			const PatchCtrlVert ab = LerpCtrl(a, b);
			const PatchCtrlVert bc = LerpCtrl(b, c);
			const PatchCtrlVert mid = LerpCtrl(ab, bc);
			next[(size_t)row * newW + (j + 1)] = ab;
			next[(size_t)row * newW + (j + 2)] = mid;
			next[(size_t)row * newW + (j + 3)] = bc;

			for (uint32_t col = j + 2; col < g.w; ++col)
				next[(size_t)row * newW + (col + 2)] = g.At(col, row);
		}
		g.w = newW;
		g.verts = std::move(next);

		// Re-test the newly created left half (j will be incremented by 2 in loop).
		if (j >= 2)
			j -= 2;
		else
			break; // will be revisited on outer pass if needed
	}
}

void SubdivideGrid(GridWork& g, float maxError, uint32_t maxDim)
{
	// Repeat horizontal subdivision until converged (handles j==0 splits cleanly).
	for (int pass = 0; pass < 8; ++pass)
	{
		const uint32_t prevW = g.w;
		SubdivideHorizontal(g, maxError, maxDim);
		if (g.w == prevW)
			break;
	}
	TransposeGrid(g);
	for (int pass = 0; pass < 8; ++pass)
	{
		const uint32_t prevW = g.w;
		SubdivideHorizontal(g, maxError, maxDim);
		if (g.w == prevW)
			break;
	}
	TransposeGrid(g);

	// Snap odd control points onto the quadratic Bezier curve (PutPointsOnCurve).
	for (uint32_t row = 0; row < g.h; ++row)
	{
		for (uint32_t col = 1; col + 1 < g.w; col += 2)
		{
			const PatchCtrlVert prev = LerpCtrl(g.At(col, row), g.At(col - 1, row));
			const PatchCtrlVert next = LerpCtrl(g.At(col, row), g.At(col + 1, row));
			g.At(col, row) = LerpCtrl(prev, next);
		}
	}
	for (uint32_t col = 0; col < g.w; ++col)
	{
		for (uint32_t row = 1; row + 1 < g.h; row += 2)
		{
			const PatchCtrlVert prev = LerpCtrl(g.At(col, row), g.At(col, row - 1));
			const PatchCtrlVert next = LerpCtrl(g.At(col, row), g.At(col, row + 1));
			g.At(col, row) = LerpCtrl(prev, next);
		}
	}
}

void ComputeGridNormals(GridWork& g)
{
	// Smooth normals from surrounding 8 neighbours (matches MakeMeshNormals
	// without degenerate zero-area triangle artefacts).
	static constexpr int kNeigh[8][2] = {
		{ 0, 1 }, { 1, 1 }, { 1, 0 }, { 1, -1 }, { 0, -1 }, { -1, -1 }, { -1, 0 }, { -1, 1 },
	};

	const bool wrapW = (g.w >= 3) && (VecLen(std::array<float, 3>{
										  g.At(0, 0).pos[0] - g.At(g.w - 1, 0).pos[0],
										  g.At(0, 0).pos[1] - g.At(g.w - 1, 0).pos[1],
										  g.At(0, 0).pos[2] - g.At(g.w - 1, 0).pos[2] }
												 .data()) < 0.5f);
	const bool wrapH = (g.h >= 3) && (VecLen(std::array<float, 3>{
										  g.At(0, 0).pos[0] - g.At(0, g.h - 1).pos[0],
										  g.At(0, 0).pos[1] - g.At(0, g.h - 1).pos[1],
										  g.At(0, 0).pos[2] - g.At(0, g.h - 1).pos[2] }
												 .data()) < 0.5f);

	for (uint32_t y = 0; y < g.h; ++y)
	{
		for (uint32_t x = 0; x < g.w; ++x)
		{
			const float* base = g.At(x, y).pos;
			float sum[3] = { 0.0f, 0.0f, 0.0f };
			int count = 0;

			for (int k = 0; k < 8; ++k)
			{
				const int k2 = (k + 1) & 7;
				auto sample = [&](int dx, int dy, float out[3]) -> bool {
					int nx = (int)x + dx;
					int ny = (int)y + dy;
					if (nx < 0)
					{
						if (!wrapW)
							return false;
						nx = (int)g.w - 2;
					}
					else if (nx >= (int)g.w)
					{
						if (!wrapW)
							return false;
						nx = 1;
					}
					if (ny < 0)
					{
						if (!wrapH)
							return false;
						ny = (int)g.h - 2;
					}
					else if (ny >= (int)g.h)
					{
						if (!wrapH)
							return false;
						ny = 1;
					}
					VecSub(g.At((uint32_t)nx, (uint32_t)ny).pos, base, out);
					return VecLen(out) > 1e-4f;
				};

				float d1[3], d2[3];
				if (sample(kNeigh[k][0], kNeigh[k][1], d1) && sample(kNeigh[k2][0], kNeigh[k2][1], d2))
				{
					float n[3];
					// Matches Q3 CW winding (cross(d2, d1)).
					VecCross(d2, d1, n);
					if (VecNormalize(n) > 1e-6f)
					{
						sum[0] += n[0];
						sum[1] += n[1];
						sum[2] += n[2];
						++count;
					}
				}
			}

			if (count > 0 && VecNormalize(sum) > 1e-6f)
			{
				g.At(x, y).normal[0] = sum[0];
				g.At(x, y).normal[1] = sum[1];
				g.At(x, y).normal[2] = sum[2];
			}
			else if (VecNormalize(g.At(x, y).normal) <= 1e-6f)
			{
				g.At(x, y).normal[0] = 0.0f;
				g.At(x, y).normal[1] = 0.0f;
				g.At(x, y).normal[2] = 1.0f;
			}
		}
	}
}

struct PosKey
{
	int32_t x, y, z;
	bool operator<(const PosKey& o) const { return std::tie(x, y, z) < std::tie(o.x, o.y, o.z); }
};

PosKey QuantizePos(const float p[3])
{
	// Snap to 0.25-unit grid for boundary seam welding.
	return { (int32_t)std::lround(p[0] * 4.0f), (int32_t)std::lround(p[1] * 4.0f), (int32_t)std::lround(p[2] * 4.0f) };
}

// Offline boundary seam stitching: weld coincident boundary vertices across
// adjacent patches in the same model (averages positions & smooth normals if
// within 60 degrees), replacing runtime R_StitchAllPatches / R_FixSharedVertexLodError.
void StitchPatchBoundaries(std::vector<GridWork>& grids, const std::vector<PatchInput>& patches)
{
	struct SeamRef
	{
		size_t gridIdx;
		uint32_t x;
		uint32_t y;
	};
	std::map<std::pair<uint32_t, PosKey>, std::vector<SeamRef>> buckets;

	for (size_t gi = 0; gi < grids.size(); ++gi)
	{
		const GridWork& g = grids[gi];
		const uint32_t modelIdx = patches[gi].modelIdx;
		for (uint32_t y = 0; y < g.h; ++y)
		{
			for (uint32_t x = 0; x < g.w; ++x)
			{
				if (x != 0 && x != g.w - 1 && y != 0 && y != g.h - 1)
					continue;
				buckets[{ modelIdx, QuantizePos(g.At(x, y).pos) }].push_back({ gi, x, y });
			}
		}
	}

	for (const auto& kv : buckets)
	{
		const auto& refs = kv.second;
		if (refs.size() < 2)
			continue;

		float avgPos[3] = { 0.0f, 0.0f, 0.0f };
		for (const auto& r : refs)
		{
			const float* p = grids[r.gridIdx].At(r.x, r.y).pos;
			avgPos[0] += p[0];
			avgPos[1] += p[1];
			avgPos[2] += p[2];
		}
		const float inv = 1.0f / (float)refs.size();
		avgPos[0] *= inv;
		avgPos[1] *= inv;
		avgPos[2] *= inv;

		// Check if all boundary normals agree enough (< 60 deg) to blend smoothly.
		const float* refN = grids[refs[0].gridIdx].At(refs[0].x, refs[0].y).normal;
		bool smooth = true;
		float avgN[3] = { 0.0f, 0.0f, 0.0f };
		for (const auto& r : refs)
		{
			const float* n = grids[r.gridIdx].At(r.x, r.y).normal;
			const float dot = refN[0] * n[0] + refN[1] * n[1] + refN[2] * n[2];
			if (dot < 0.5f)
				smooth = false;
			avgN[0] += n[0];
			avgN[1] += n[1];
			avgN[2] += n[2];
		}
		if (smooth && VecNormalize(avgN) <= 1e-6f)
			smooth = false;

		for (const auto& r : refs)
		{
			auto& v = grids[r.gridIdx].At(r.x, r.y);
			std::memcpy(v.pos, avgPos, sizeof(avgPos));
			if (smooth)
				std::memcpy(v.normal, avgN, sizeof(avgN));
		}
	}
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
			// Fallback orthonormal tangent from normal.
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

bool TessellatePatches(const std::vector<PatchInput>& patches,
					   const TessOptions& opt,
					   std::vector<TessMesh>& outMeshes,
					   std::string& err)
{
	outMeshes.clear();
	err.clear();
	if (patches.empty())
		return true;

	std::vector<GridWork> grids(patches.size());
	const float maxErr = (opt.mode == PatchMode::Adaptive) ? std::max(0.25f, opt.subdivisions * 0.5f)
														   : std::max(0.5f, opt.subdivisions);
	const uint32_t maxDim = (opt.mode == PatchMode::Adaptive) ? std::max<uint32_t>(opt.maxGridDim, 65u)
															  : std::min<uint32_t>(opt.maxGridDim, 65u);

	for (size_t i = 0; i < patches.size(); ++i)
	{
		const PatchInput& p = patches[i];
		if (p.width < 3 || p.height < 3 || (p.width & 1u) == 0 || (p.height & 1u) == 0 ||
			p.ctrl.size() != (size_t)p.width * p.height)
		{
			err = "patch control grid dimensions invalid (must be odd >= 3)";
			return false;
		}
		GridWork& g = grids[i];
		g.w = p.width;
		g.h = p.height;
		g.verts = p.ctrl;
		SubdivideGrid(g, maxErr, maxDim);
		ComputeGridNormals(g);
	}

	if (opt.weldSeams && grids.size() > 1)
		StitchPatchBoundaries(grids, patches);

	outMeshes.resize(patches.size());
	for (size_t i = 0; i < patches.size(); ++i)
	{
		const PatchInput& p = patches[i];
		const GridWork& g = grids[i];
		TessMesh& m = outMeshes[i];

		const size_t vc = (size_t)g.w * g.h;
		m.positions.reserve(vc * 3);
		m.normals.reserve(vc * 3);
		m.uv0.reserve(vc * 2);
		if (p.attrBits & dfw::kAttrUv1)
			m.uv1.reserve(vc * 2);
		if (p.attrBits & dfw::kAttrUv2)
			m.uv2.reserve(vc * 2);
		if (p.attrBits & dfw::kAttrColor)
			m.colors.reserve(vc * 4);
		if (p.attrBits & dfw::kAttrLmStyles)
			m.uv1Extra.reserve(vc * 6);

		for (const auto& v : g.verts)
		{
			m.positions.insert(m.positions.end(), v.pos, v.pos + 3);
			m.normals.insert(m.normals.end(), v.normal, v.normal + 3);
			m.uv0.insert(m.uv0.end(), v.uv0, v.uv0 + 2);
			if (p.attrBits & dfw::kAttrUv1)
				m.uv1.insert(m.uv1.end(), v.uv1, v.uv1 + 2);
			if (p.attrBits & dfw::kAttrUv2)
				m.uv2.insert(m.uv2.end(), v.uv2, v.uv2 + 2);
			if (p.attrBits & dfw::kAttrColor)
				m.colors.insert(m.colors.end(), v.color, v.color + 4);
			if (p.attrBits & dfw::kAttrLmStyles)
				m.uv1Extra.insert(m.uv1Extra.end(), v.uv1Extra, v.uv1Extra + 6);
		}

		// Triangulate grid quads with consistent Q3 winding (matches tr_surface.cpp RB_SurfaceGrid).
		m.indices.reserve((size_t)(g.w - 1) * (g.h - 1) * 6);
		for (uint32_t y = 0; y + 1 < g.h; ++y)
		{
			for (uint32_t x = 0; x + 1 < g.w; ++x)
			{
				const uint32_t i0 = y * g.w + x;
				const uint32_t i1 = i0 + 1;
				const uint32_t i2 = i0 + g.w;
				const uint32_t i3 = i2 + 1;
				m.indices.push_back(i0);
				m.indices.push_back(i2);
				m.indices.push_back(i1);
				m.indices.push_back(i1);
				m.indices.push_back(i2);
				m.indices.push_back(i3);
			}
		}
	}

	return true;
}

void OptimizeCluster(dfw::Cluster& cluster, uint32_t lodLevels, bool computeTangents)
{
	const uint32_t vc = cluster.VertexCount();
	if (vc == 0 || cluster.lods.empty() || cluster.lods[0].indices.empty())
		return;

	if (computeTangents && ((cluster.attrBits & dfw::kAttrTangent) == 0 || cluster.tangents.size() != (size_t)vc * 4))
		ComputeClusterTangents(cluster);

	// 1. Deduplicate identical vertices via meshoptimizer multi-stream remap.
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
	if (cluster.attrBits & dfw::kAttrLmStyles)
		streams.push_back({ cluster.uv1Extra.data(), 6 * sizeof(float), 6 * sizeof(float) });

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
		if (cluster.attrBits & dfw::kAttrLmStyles)
			applyF(cluster.uv1Extra, 6);
	};

	meshopt_remapIndexBuffer(baseIndices.data(), baseIndices.data(), baseIndices.size(), remap.data());
	remapStreams(remap, uniqueVerts);

	// 2. Optimize vertex cache, overdraw, and vertex fetch ordering on LOD 0.
	meshopt_optimizeVertexCache(baseIndices.data(), baseIndices.data(), baseIndices.size(), uniqueVerts);
	meshopt_optimizeOverdraw(baseIndices.data(), baseIndices.data(), baseIndices.size(), cluster.positions.data(),
							 uniqueVerts, 3 * sizeof(float), 1.05f);

	std::vector<unsigned int> fetchRemap(uniqueVerts);
	const size_t fetchedVerts =
		meshopt_optimizeVertexFetchRemap(fetchRemap.data(), baseIndices.data(), baseIndices.size(), uniqueVerts);
	meshopt_remapIndexBuffer(baseIndices.data(), baseIndices.data(), baseIndices.size(), fetchRemap.data());
	remapStreams(fetchRemap, fetchedVerts);

	// 3. Recompute tight AABB.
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

	// 4. Optional discrete LODs via meshopt_simplify (border-locked to prevent cracks).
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

dfw::ColMesh BuildColMeshFromTess(const TessMesh& mesh,
								  uint32_t contentFlags,
								  uint32_t surfaceFlags,
								  uint32_t materialIdx)
{
	dfw::ColMesh cm;
	cm.contentFlags = contentFlags;
	cm.surfaceFlags = surfaceFlags;
	cm.materialIdx = materialIdx;
	cm.vertices = mesh.positions;
	cm.indices = mesh.indices;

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
