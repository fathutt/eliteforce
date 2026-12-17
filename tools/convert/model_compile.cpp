/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/model_compile.h"

#include "src/render/vulkan/utils/mikktspace/mikktspace.h"
#include "third_party/meshoptimizer/meshoptimizer.h"
#include "tools/convert/gltf_doc.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <map>
#include <set>

namespace df3convert
{

namespace
{

constexpr double kMpu = 0.0254;
constexpr double kInvMpu = 1.0 / kMpu;

// ---------------------------------------------------------------------------
// Basis conversion: glTF (+X left, +Y up, +Z fwd, metres, CCW)
//                -> DF3  (+X fwd,  +Y left, +Z up, units,  CW)
// Cyclic permutation B(g) = (g.z, g.x, g.y), det(B) = +1 (proper rotation).

inline void PointFromGltf(const double g[3], double out[3])
{
	out[0] = g[2] * kInvMpu;
	out[1] = g[0] * kInvMpu;
	out[2] = g[1] * kInvMpu;
}

inline void DirFromGltf(const double g[3], double out[3])
{
	out[0] = g[2];
	out[1] = g[0];
	out[2] = g[1];
}

inline void NormalizeQuat(double q[4], bool canonicalW = false)
{
	const double len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
	if (len > 1e-12)
	{
		for (int i = 0; i < 4; ++i)
			q[i] /= len;
	}
	else
	{
		q[0] = 0.0;
		q[1] = 0.0;
		q[2] = 0.0;
		q[3] = 1.0;
	}
	if (canonicalW && q[3] < 0.0)
	{
		for (int i = 0; i < 4; ++i)
			q[i] = -q[i];
	}
}

inline void QuatFromGltf(const double gq[4], double out[4], bool canonicalW = false)
{
	// Since B is a proper rotation (det = +1), the rotation axis maps by B directly.
	out[0] = gq[2];
	out[1] = gq[0];
	out[2] = gq[1];
	out[3] = gq[3];
	NormalizeQuat(out, canonicalW);
}

void QuatToMat3(const double q[4], double r[3][3])
{
	const double x = q[0], y = q[1], z = q[2], w = q[3];
	r[0][0] = 1.0 - 2.0 * (y * y + z * z);
	r[0][1] = 2.0 * (x * y - z * w);
	r[0][2] = 2.0 * (x * z + y * w);
	r[1][0] = 2.0 * (x * y + z * w);
	r[1][1] = 1.0 - 2.0 * (x * x + z * z);
	r[1][2] = 2.0 * (y * z - x * w);
	r[2][0] = 2.0 * (x * z - y * w);
	r[2][1] = 2.0 * (y * z + x * w);
	r[2][2] = 1.0 - 2.0 * (x * x + y * y);
}

void Mat3ToQuat(const double r[3][3], double q[4])
{
	const double tr = r[0][0] + r[1][1] + r[2][2];
	if (tr > 0.0)
	{
		const double s = std::sqrt(tr + 1.0) * 2.0;
		q[3] = 0.25 * s;
		q[0] = (r[2][1] - r[1][2]) / s;
		q[1] = (r[0][2] - r[2][0]) / s;
		q[2] = (r[1][0] - r[0][1]) / s;
	}
	else if (r[0][0] > r[1][1] && r[0][0] > r[2][2])
	{
		const double s = std::sqrt(std::max(1e-18, 1.0 + r[0][0] - r[1][1] - r[2][2])) * 2.0;
		q[3] = (r[2][1] - r[1][2]) / s;
		q[0] = 0.25 * s;
		q[1] = (r[0][1] + r[1][0]) / s;
		q[2] = (r[0][2] + r[2][0]) / s;
	}
	else if (r[1][1] > r[2][2])
	{
		const double s = std::sqrt(std::max(1e-18, 1.0 + r[1][1] - r[0][0] - r[2][2])) * 2.0;
		q[3] = (r[0][2] - r[2][0]) / s;
		q[0] = (r[0][1] + r[1][0]) / s;
		q[1] = 0.25 * s;
		q[2] = (r[1][2] + r[2][1]) / s;
	}
	else
	{
		const double s = std::sqrt(std::max(1e-18, 1.0 + r[2][2] - r[0][0] - r[1][1])) * 2.0;
		q[3] = (r[1][0] - r[0][1]) / s;
		q[0] = (r[0][2] + r[2][0]) / s;
		q[1] = (r[1][2] + r[2][1]) / s;
		q[2] = 0.25 * s;
	}
	NormalizeQuat(q, true);
}

// Column-major 4x4 matrix (m[col*4 + row]).
struct Mat4
{
	double m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
};

Mat4 MulMat4(const Mat4& a, const Mat4& b)
{
	Mat4 r;
	for (int c = 0; c < 4; ++c)
	{
		for (int row = 0; row < 4; ++row)
		{
			double s = 0.0;
			for (int k = 0; k < 4; ++k)
				s += a.m[k * 4 + row] * b.m[c * 4 + k];
			r.m[c * 4 + row] = s;
		}
	}
	return r;
}

Mat4 FromTRS(const double t[3], const double q[4], const double s[3])
{
	double r[3][3];
	QuatToMat3(q, r);
	Mat4 out;
	for (int col = 0; col < 3; ++col)
	{
		for (int row = 0; row < 3; ++row)
			out.m[col * 4 + row] = r[row][col] * s[col];
		out.m[col * 4 + 3] = 0.0;
	}
	out.m[12] = t[0];
	out.m[13] = t[1];
	out.m[14] = t[2];
	out.m[15] = 1.0;
	return out;
}

void MulPoint(const Mat4& m, const double p[3], double out[3])
{
	out[0] = m.m[0] * p[0] + m.m[4] * p[1] + m.m[8] * p[2] + m.m[12];
	out[1] = m.m[1] * p[0] + m.m[5] * p[1] + m.m[9] * p[2] + m.m[13];
	out[2] = m.m[2] * p[0] + m.m[6] * p[1] + m.m[10] * p[2] + m.m[14];
}

void MulNormal(const Mat4& m, const double n[3], double out[3])
{
	// Cofactor matrix of upper 3x3 for correct normal transform under non-uniform scale.
	const double a00 = m.m[0], a01 = m.m[4], a02 = m.m[8];
	const double a10 = m.m[1], a11 = m.m[5], a12 = m.m[9];
	const double a20 = m.m[2], a21 = m.m[6], a22 = m.m[10];
	const double c00 = a11 * a22 - a12 * a21;
	const double c01 = -(a10 * a22 - a12 * a20);
	const double c02 = a10 * a21 - a11 * a20;
	const double c10 = -(a01 * a22 - a02 * a21);
	const double c11 = a00 * a22 - a02 * a20;
	const double c12 = -(a00 * a21 - a01 * a20);
	const double c20 = a01 * a12 - a02 * a11;
	const double c21 = -(a00 * a12 - a02 * a10);
	const double c22 = a00 * a11 - a01 * a10;
	out[0] = c00 * n[0] + c01 * n[1] + c02 * n[2];
	out[1] = c10 * n[0] + c11 * n[1] + c12 * n[2];
	out[2] = c20 * n[0] + c21 * n[1] + c22 * n[2];
	const double len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
	if (len > 1e-12)
	{
		out[0] /= len;
		out[1] /= len;
		out[2] /= len;
	}
	else
	{
		out[0] = 0.0;
		out[1] = 0.0;
		out[2] = 1.0;
	}
}

double Mat3Det(const Mat4& m)
{
	return m.m[0] * (m.m[5] * m.m[10] - m.m[9] * m.m[6]) -
		   m.m[4] * (m.m[1] * m.m[10] - m.m[9] * m.m[2]) +
		   m.m[8] * (m.m[1] * m.m[6] - m.m[5] * m.m[2]);
}

bool InvertAffineMat4(const Mat4& a, Mat4& inv)
{
	const double a00 = a.m[0], a01 = a.m[4], a02 = a.m[8];
	const double a10 = a.m[1], a11 = a.m[5], a12 = a.m[9];
	const double a20 = a.m[2], a21 = a.m[6], a22 = a.m[10];
	const double c00 = a11 * a22 - a12 * a21;
	const double c01 = -(a10 * a22 - a12 * a20);
	const double c02 = a10 * a21 - a11 * a20;
	const double det = a00 * c00 + a01 * c01 + a02 * c02;
	if (std::fabs(det) < 1e-18)
		return false;
	const double idet = 1.0 / det;
	const double c10 = -(a01 * a22 - a02 * a21);
	const double c11 = a00 * a22 - a02 * a20;
	const double c12 = -(a00 * a21 - a01 * a20);
	const double c20 = a01 * a12 - a02 * a11;
	const double c21 = -(a00 * a12 - a02 * a10);
	const double c22 = a00 * a11 - a01 * a10;

	// Inverse of upper 3x3 is adjugate / det = transpose(cofactor) / det.
	inv.m[0] = c00 * idet;
	inv.m[1] = c01 * idet;
	inv.m[2] = c02 * idet;
	inv.m[3] = 0.0;
	inv.m[4] = c10 * idet;
	inv.m[5] = c11 * idet;
	inv.m[6] = c12 * idet;
	inv.m[7] = 0.0;
	inv.m[8] = c20 * idet;
	inv.m[9] = c21 * idet;
	inv.m[10] = c22 * idet;
	inv.m[11] = 0.0;

	const double tx = a.m[12], ty = a.m[13], tz = a.m[14];
	inv.m[12] = -(inv.m[0] * tx + inv.m[4] * ty + inv.m[8] * tz);
	inv.m[13] = -(inv.m[1] * tx + inv.m[5] * ty + inv.m[9] * tz);
	inv.m[14] = -(inv.m[2] * tx + inv.m[6] * ty + inv.m[10] * tz);
	inv.m[15] = 1.0;
	return true;
}

// Convert a glTF column-major 4x4 matrix (e.g. IBM) to DF3 frame & units:
// M_df3 = S^-1 * B * M_gltf * B^T * S.
Mat4 Mat4FromGltf(const double gm[16])
{
	static constexpr int src[3] = { 2, 0, 1 };
	Mat4 out;
	for (int col = 0; col < 3; ++col)
	{
		for (int row = 0; row < 3; ++row)
			out.m[col * 4 + row] = gm[src[col] * 4 + src[row]];
		out.m[col * 4 + 3] = 0.0;
	}
	for (int row = 0; row < 3; ++row)
		out.m[12 + row] = gm[12 + src[row]] * kInvMpu;
	out.m[15] = 1.0;
	return out;
}

// Read a glTF node's local transform in DF3 frame & units.
void ReadNodeLocalDf3(const JsonValue& node, double t[3], double q[4], double s[3], Mat4& local)
{
	t[0] = t[1] = t[2] = 0.0;
	q[0] = q[1] = q[2] = 0.0;
	q[3] = 1.0;
	s[0] = s[1] = s[2] = 1.0;

	if (const JsonValue* mat = node.Get("matrix"); mat && mat->Size() == 16)
	{
		double gm[16];
		for (size_t i = 0; i < 16; ++i)
			gm[i] = (*mat)[i].num;
		local = Mat4FromGltf(gm);
		t[0] = local.m[12];
		t[1] = local.m[13];
		t[2] = local.m[14];
		double r[3][3];
		for (int c = 0; c < 3; ++c)
		{
			const double cx = local.m[c * 4 + 0];
			const double cy = local.m[c * 4 + 1];
			const double cz = local.m[c * 4 + 2];
			const double len = std::sqrt(cx * cx + cy * cy + cz * cz);
			s[c] = len > 1e-12 ? len : 1.0;
			const double inv = len > 1e-12 ? 1.0 / len : 0.0;
			r[0][c] = cx * inv;
			r[1][c] = cy * inv;
			r[2][c] = cz * inv;
		}
		if (Mat3Det(local) < 0.0)
		{
			s[0] = -s[0];
			r[0][0] = -r[0][0];
			r[1][0] = -r[1][0];
			r[2][0] = -r[2][0];
		}
		Mat3ToQuat(r, q);
		return;
	}

	double gt[3] = { 0.0, 0.0, 0.0 };
	double gq[4] = { 0.0, 0.0, 0.0, 1.0 };
	double gs[3] = { 1.0, 1.0, 1.0 };
	if (const JsonValue* p = node.Get("translation"); p && p->Size() >= 3)
	{
		gt[0] = (*p)[0].num;
		gt[1] = (*p)[1].num;
		gt[2] = (*p)[2].num;
	}
	if (const JsonValue* p = node.Get("rotation"); p && p->Size() >= 4)
	{
		gq[0] = (*p)[0].num;
		gq[1] = (*p)[1].num;
		gq[2] = (*p)[2].num;
		gq[3] = (*p)[3].num;
	}
	if (const JsonValue* p = node.Get("scale"); p && p->Size() >= 3)
	{
		gs[0] = (*p)[0].num;
		gs[1] = (*p)[1].num;
		gs[2] = (*p)[2].num;
	}
	PointFromGltf(gt, t);
	QuatFromGltf(gq, q, true);
	// Scale axes permute by B: df3 (x, y, z) = glTF (z, x, y).
	s[0] = gs[2];
	s[1] = gs[0];
	s[2] = gs[1];
	local = FromTRS(t, q, s);
}

std::string StripBlenderNumericSuffix(const std::string& s)
{
	if (s.size() > 4 && s[s.size() - 4] == '.' &&
		std::isdigit((unsigned char)s[s.size() - 3]) &&
		std::isdigit((unsigned char)s[s.size() - 2]) &&
		std::isdigit((unsigned char)s[s.size() - 1]))
	{
		return s.substr(0, s.size() - 4);
	}
	return s;
}

std::string ToLowerAscii(const std::string& s)
{
	std::string out;
	out.reserve(s.size());
	for (unsigned char c : s)
		out.push_back((char)std::tolower(c));
	return out;
}

std::string ResolveMaterialName(const GltfDoc& doc, int matIdx, const JsonValue* nodeExtras)
{
	if (const JsonValue* mats = doc.root.Get("materials"); mats && matIdx >= 0 && (size_t)matIdx < mats->Size())
	{
		const JsonValue& m = (*mats)[(size_t)matIdx];
		if (const JsonValue* ex = m.Get("extras"))
		{
			const std::string df3Mat = ex->Str("df3_material");
			if (!df3Mat.empty())
				return NormalizeMaterialName(df3Mat);
		}
		const std::string name = m.Str("name");
		if (!name.empty())
			return NormalizeMaterialName(StripBlenderNumericSuffix(name));
	}
	if (nodeExtras)
	{
		const std::string sh = nodeExtras->Str("df3_shader");
		if (!sh.empty() && sh[0] != '[')
			return NormalizeMaterialName(sh);
	}
	return {};
}

// Compute world matrices for all glTF nodes in DF3 frame.
void ComputeGltfWorldMatrices(const JsonValue* nodes,
							  std::vector<int>& outParents,
							  std::vector<Mat4>& outLocals,
							  std::vector<Mat4>& outWorlds)
{
	const size_t n = nodes ? nodes->Size() : 0;
	outParents.assign(n, -1);
	outLocals.resize(n);
	outWorlds.resize(n);

	for (size_t i = 0; i < n; ++i)
	{
		double t[3], q[4], s[3];
		ReadNodeLocalDf3((*nodes)[i], t, q, s, outLocals[i]);
		if (const JsonValue* ch = (*nodes)[i].Get("children"))
		{
			for (size_t k = 0; k < ch->Size(); ++k)
			{
				const int childIdx = (int)std::llround((*ch)[k].num);
				if (childIdx >= 0 && (size_t)childIdx < n)
					outParents[(size_t)childIdx] = (int)i;
			}
		}
	}

	std::vector<uint8_t> state(n, 0); // 0=unvisited, 1=visiting, 2=done
	for (size_t i = 0; i < n; ++i)
	{
		if (state[i] == 2)
			continue;
		std::vector<int> chain;
		int cur = (int)i;
		while (cur >= 0 && state[(size_t)cur] == 0)
		{
			state[(size_t)cur] = 1;
			chain.push_back(cur);
			cur = outParents[(size_t)cur];
		}
		for (auto it = chain.rbegin(); it != chain.rend(); ++it)
		{
			const int idx = *it;
			const int p = outParents[(size_t)idx];
			if (p >= 0 && state[(size_t)p] == 2)
				outWorlds[(size_t)idx] = MulMat4(outWorlds[(size_t)p], outLocals[(size_t)idx]);
			else
				outWorlds[(size_t)idx] = outLocals[(size_t)idx];
			state[(size_t)idx] = 2;
		}
	}
}

// ---------------------------------------------------------------------------
// MikkTSpace tangents for a Df2DfoMesh.

struct MikkContext
{
	const Df2DfoMesh* mesh = nullptr;
	std::vector<uint32_t> flatIndices; // concatenated indices of all surfaces
	std::vector<float> tangents;       // 4 * nv
	std::vector<uint8_t> written;      // nv
};

int MikkGetNumFaces(const SMikkTSpaceContext* ctx)
{
	const auto* mc = static_cast<const MikkContext*>(ctx->m_pUserData);
	return (int)(mc->flatIndices.size() / 3);
}

int MikkGetNumVertsOfFace(const SMikkTSpaceContext*, const int)
{
	return 3;
}

void MikkGetPosition(const SMikkTSpaceContext* ctx, float outPos[3], const int face, const int vert)
{
	const auto* mc = static_cast<const MikkContext*>(ctx->m_pUserData);
	const uint32_t idx = mc->flatIndices[(size_t)face * 3 + (size_t)vert];
	outPos[0] = mc->mesh->positions[(size_t)idx * 3 + 0];
	outPos[1] = mc->mesh->positions[(size_t)idx * 3 + 1];
	outPos[2] = mc->mesh->positions[(size_t)idx * 3 + 2];
}

void MikkGetNormal(const SMikkTSpaceContext* ctx, float outNorm[3], const int face, const int vert)
{
	const auto* mc = static_cast<const MikkContext*>(ctx->m_pUserData);
	const uint32_t idx = mc->flatIndices[(size_t)face * 3 + (size_t)vert];
	outNorm[0] = mc->mesh->normals[(size_t)idx * 3 + 0];
	outNorm[1] = mc->mesh->normals[(size_t)idx * 3 + 1];
	outNorm[2] = mc->mesh->normals[(size_t)idx * 3 + 2];
}

void MikkGetTexCoord(const SMikkTSpaceContext* ctx, float outUv[2], const int face, const int vert)
{
	const auto* mc = static_cast<const MikkContext*>(ctx->m_pUserData);
	const uint32_t idx = mc->flatIndices[(size_t)face * 3 + (size_t)vert];
	outUv[0] = mc->mesh->uvs[(size_t)idx * 2 + 0];
	outUv[1] = mc->mesh->uvs[(size_t)idx * 2 + 1];
}

void MikkSetTSpaceBasic(const SMikkTSpaceContext* ctx, const float tangent[3], const float sign, const int face,
						const int vert)
{
	auto* mc = static_cast<MikkContext*>(ctx->m_pUserData);
	const uint32_t idx = mc->flatIndices[(size_t)face * 3 + (size_t)vert];
	if (mc->written[idx])
		return;
	const float len = std::sqrt(tangent[0] * tangent[0] + tangent[1] * tangent[1] + tangent[2] * tangent[2]);
	if (std::isfinite(len) && len > 1e-6f && std::isfinite(sign) && std::fabs(sign) > 0.5f)
	{
		mc->tangents[(size_t)idx * 4 + 0] = tangent[0] / len;
		mc->tangents[(size_t)idx * 4 + 1] = tangent[1] / len;
		mc->tangents[(size_t)idx * 4 + 2] = tangent[2] / len;
		mc->tangents[(size_t)idx * 4 + 3] = (sign >= 0.0f) ? 1.0f : -1.0f;
		mc->written[idx] = 1;
	}
}

void MakeFallbackTangent(const float n[3], float outT[4])
{
	const float ax = std::fabs(n[0]);
	const float ay = std::fabs(n[1]);
	const float az = std::fabs(n[2]);
	float ref[3] = { 0.0f, 0.0f, 0.0f };
	if (ax <= ay && ax <= az)
		ref[0] = 1.0f;
	else if (ay <= az)
		ref[1] = 1.0f;
	else
		ref[2] = 1.0f;
	// cross(ref, n)
	float tx = ref[1] * n[2] - ref[2] * n[1];
	float ty = ref[2] * n[0] - ref[0] * n[2];
	float tz = ref[0] * n[1] - ref[1] * n[0];
	const float len = std::sqrt(tx * tx + ty * ty + tz * tz);
	if (len > 1e-6f)
	{
		outT[0] = tx / len;
		outT[1] = ty / len;
		outT[2] = tz / len;
	}
	else
	{
		outT[0] = 1.0f;
		outT[1] = 0.0f;
		outT[2] = 0.0f;
	}
	outT[3] = 1.0f;
}

void ComputeMeshTangents(const Df2DfoMesh& mesh, std::vector<float>& outTangents)
{
	const size_t nv = mesh.VertexCount();
	outTangents.assign(nv * 4, 0.0f);
	if (nv == 0)
		return;

	MikkContext mc;
	mc.mesh = &mesh;
	for (const Df2DfoSurface& s : mesh.surfaces)
		mc.flatIndices.insert(mc.flatIndices.end(), s.indices.begin(), s.indices.end());
	mc.tangents.assign(nv * 4, 0.0f);
	mc.written.assign(nv, 0);

	if (!mc.flatIndices.empty())
	{
		SMikkTSpaceInterface iface{};
		iface.m_getNumFaces = MikkGetNumFaces;
		iface.m_getNumVerticesOfFace = MikkGetNumVertsOfFace;
		iface.m_getPosition = MikkGetPosition;
		iface.m_getNormal = MikkGetNormal;
		iface.m_getTexCoord = MikkGetTexCoord;
		iface.m_setTSpaceBasic = MikkSetTSpaceBasic;

		SMikkTSpaceContext ctx{};
		ctx.m_pInterface = &iface;
		ctx.m_pUserData = &mc;
		genTangSpaceDefault(&ctx);
	}

	for (size_t v = 0; v < nv; ++v)
	{
		if (mc.written[v])
		{
			std::memcpy(&outTangents[v * 4], &mc.tangents[v * 4], 4 * sizeof(float));
		}
		else
		{
			MakeFallbackTangent(&mesh.normals[v * 3], &outTangents[v * 4]);
		}
	}
}

void OptimizeMeshBuffers(Df2DfoMesh& mesh,
						 dfo_df3::MeshSkin& skin,
						 std::vector<float>& tangents,
						 dfo_df3::MeshMorphs& morphs)
{
	const size_t nv = mesh.VertexCount();
	if (nv == 0 || mesh.surfaces.empty())
		return;

	size_t totalIndices = 0;
	for (Df2DfoSurface& s : mesh.surfaces)
	{
		if (s.indices.empty())
			continue;
		meshopt_optimizeVertexCache(s.indices.data(), s.indices.data(), s.indices.size(), nv);
		meshopt_optimizeOverdraw(s.indices.data(), s.indices.data(), s.indices.size(), mesh.positions.data(), nv,
								 3 * sizeof(float), 1.05f);
		totalIndices += s.indices.size();
	}
	if (totalIndices == 0)
		return;

	std::vector<uint32_t> allIdx;
	allIdx.reserve(totalIndices);
	for (const Df2DfoSurface& s : mesh.surfaces)
		allIdx.insert(allIdx.end(), s.indices.begin(), s.indices.end());

	std::vector<uint32_t> remap(nv);
	const size_t uniqueVerts = meshopt_optimizeVertexFetchRemap(remap.data(), allIdx.data(), allIdx.size(), nv);
	if (uniqueVerts == 0)
		return;

	for (Df2DfoSurface& s : mesh.surfaces)
	{
		if (!s.indices.empty())
			meshopt_remapIndexBuffer(s.indices.data(), s.indices.data(), s.indices.size(), remap.data());
	}

	std::vector<float> newPos(uniqueVerts * 3);
	std::vector<float> newNorm(uniqueVerts * 3);
	std::vector<float> newUv(uniqueVerts * 2);
	meshopt_remapVertexBuffer(newPos.data(), mesh.positions.data(), nv, 3 * sizeof(float), remap.data());
	meshopt_remapVertexBuffer(newNorm.data(), mesh.normals.data(), nv, 3 * sizeof(float), remap.data());
	meshopt_remapVertexBuffer(newUv.data(), mesh.uvs.data(), nv, 2 * sizeof(float), remap.data());
	mesh.positions.swap(newPos);
	mesh.normals.swap(newNorm);
	mesh.uvs.swap(newUv);

	if (mesh.bIntensity && mesh.intensity.size() == nv)
	{
		std::vector<float> newInt(uniqueVerts);
		meshopt_remapVertexBuffer(newInt.data(), mesh.intensity.data(), nv, sizeof(float), remap.data());
		mesh.intensity.swap(newInt);
	}
	if (!tangents.empty() && tangents.size() == nv * 4)
	{
		std::vector<float> newTan(uniqueVerts * 4);
		meshopt_remapVertexBuffer(newTan.data(), tangents.data(), nv, 4 * sizeof(float), remap.data());
		tangents.swap(newTan);
	}
	if (skin.weightCount > 0)
	{
		const size_t wc = skin.weightCount;
		std::vector<uint16_t> newJoints(uniqueVerts * wc);
		std::vector<float> newWeights(uniqueVerts * wc);
		meshopt_remapVertexBuffer(newJoints.data(), skin.joints.data(), nv, wc * sizeof(uint16_t), remap.data());
		meshopt_remapVertexBuffer(newWeights.data(), skin.weights.data(), nv, wc * sizeof(float), remap.data());
		skin.joints.swap(newJoints);
		skin.weights.swap(newWeights);
	}
	if (!morphs.Empty())
	{
		for (dfo_df3::MorphTarget& mt : morphs.targets)
		{
			std::vector<dfo_df3::MorphDelta> remapped;
			remapped.reserve(mt.deltas.size());
			for (const dfo_df3::MorphDelta& d : mt.deltas)
			{
				if (d.vertex >= nv)
					continue;
				const uint32_t newIdx = remap[d.vertex];
				if (newIdx >= uniqueVerts)
					continue;
				dfo_df3::MorphDelta nd = d;
				nd.vertex = newIdx;
				remapped.push_back(nd);
			}
			std::sort(remapped.begin(), remapped.end(),
					  [](const dfo_df3::MorphDelta& a, const dfo_df3::MorphDelta& b) { return a.vertex < b.vertex; });
			std::vector<dfo_df3::MorphDelta> unique;
			unique.reserve(remapped.size());
			for (const dfo_df3::MorphDelta& d : remapped)
			{
				if (!unique.empty() && unique.back().vertex == d.vertex)
					continue;
				unique.push_back(d);
			}
			mt.deltas.swap(unique);
		}
	}
}

// ---------------------------------------------------------------------------
// Extract a Ghoul2 *-bolt triangle into a standard PNTS attachment socket on
// its dominant bone (exact G2_ProcessSurfaceBolt triangle basis).

bool ExtractBoltSocket(const GltfDoc& doc,
					   const JsonValue& node,
					   const Mat4& nodeWorldDf3,
					   bool skinnedModel,
					   const std::vector<Mat4>& jointWorldsDf3,
					   const std::vector<double>& jointWorldScales,
					   Df2DfoPoint& outPt,
					   std::vector<std::string>& notes,
					   std::string& err)
{
	const int meshIdx = (int)node.Int("mesh", -1);
	const JsonValue* meshes = doc.root.Get("meshes");
	if (!meshes || meshIdx < 0 || (size_t)meshIdx >= meshes->Size())
		return err = "bolt node references missing mesh", false;

	const JsonValue* prims = (*meshes)[(size_t)meshIdx].Get("primitives");
	if (!prims || prims->Size() == 0)
		return err = "bolt mesh has no primitives", false;
	const JsonValue& prim = (*prims)[0];
	const JsonValue* attrs = prim.Get("attributes");
	if (!attrs)
		return err = "bolt primitive has no attributes", false;

	const int posAcc = (int)attrs->Int("POSITION", -1);
	std::vector<double> posG;
	int posComp = 0;
	if (!doc.ReadAccessorDouble(posAcc, posG, posComp, err) || posComp != 3 || posG.size() < 9)
		return err = "bolt primitive needs at least 3 POSITION vertices: " + err, false;

	// Vertex order 0, 1, 2 matches original mdxmVertex_t order (gltf.cpp only reversed indices).
	double pTri[3][3];
	for (int v = 0; v < 3; ++v)
	{
		double pDf3[3];
		PointFromGltf(&posG[(size_t)v * 3], pDf3);
		if (skinnedModel)
		{
			pTri[v][0] = pDf3[0];
			pTri[v][1] = pDf3[1];
			pTri[v][2] = pDf3[2];
		}
		else
		{
			MulPoint(nodeWorldDf3, pDf3, pTri[v]);
		}
	}

	// Determine dominant bone from JOINTS_0 / WEIGHTS_0 when skinned.
	int dominantNode = 0;
	if (skinnedModel && !jointWorldsDf3.empty())
	{
		const int jAcc = (int)attrs->Int("JOINTS_0", -1);
		const int wAcc = (int)attrs->Int("WEIGHTS_0", -1);
		if (jAcc >= 0 && wAcc >= 0)
		{
			std::vector<uint32_t> jData;
			std::vector<double> wData;
			int jc = 0, wc = 0;
			std::string dummyErr;
			if (doc.ReadAccessorU32(jAcc, jData, jc, dummyErr) && jc == 4 &&
				doc.ReadAccessorDouble(wAcc, wData, wc, dummyErr) && wc == 4 &&
				jData.size() >= 12 && wData.size() >= 12)
			{
				std::map<uint32_t, double> weightSum;
				for (size_t v = 0; v < 3; ++v)
				{
					for (size_t k = 0; k < 4; ++k)
					{
						const uint32_t j = jData[v * 4 + k];
						const double w = wData[v * 4 + k];
						if (w > 0.0 && j < jointWorldsDf3.size())
							weightSum[j] += w;
					}
				}
				double bestW = -1.0;
				for (const auto& kv : weightSum)
				{
					if (kv.second > bestW)
					{
						bestW = kv.second;
						dominantNode = (int)kv.first;
					}
				}
			}
		}
	}

	// Exact Ghoul2 G2_ProcessSurfaceBolt triangle basis:
	//   sides[0] = pTri[1] - pTri[0] (LONGEST)
	//   sides[2] = pTri[0] - pTri[2] (SHORTEST)
	//   origin   = pTri[2]           (MDX_TAG_ORIGIN)
	//   axes[0]  = ortho(norm(sides[0]), axes[1])
	//   axes[1]  = norm(sides[2])
	//   axes[2]  = norm(cross(sides[0], sides[2]))
	//   R_world  = [axes[1], axes[0], -axes[2]]  (det = +1)
	double sides0[3] = { pTri[1][0] - pTri[0][0], pTri[1][1] - pTri[0][1], pTri[1][2] - pTri[0][2] };
	double sides2[3] = { pTri[0][0] - pTri[2][0], pTri[0][1] - pTri[2][1], pTri[0][2] - pTri[2][2] };
	const double len0 = std::sqrt(sides0[0] * sides0[0] + sides0[1] * sides0[1] + sides0[2] * sides0[2]);
	const double len2 = std::sqrt(sides2[0] * sides2[0] + sides2[1] * sides2[1] + sides2[2] * sides2[2]);

	double rBoltWorld[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	if (len0 > 1e-8 && len2 > 1e-8)
	{
		double ax0[3] = { sides0[0] / len0, sides0[1] / len0, sides0[2] / len0 };
		double ax1[3] = { sides2[0] / len2, sides2[1] / len2, sides2[2] / len2 };
		const double d = ax0[0] * ax1[0] + ax0[1] * ax1[1] + ax0[2] * ax1[2];
		ax0[0] -= d * ax1[0];
		ax0[1] -= d * ax1[1];
		ax0[2] -= d * ax1[2];
		const double l0p = std::sqrt(ax0[0] * ax0[0] + ax0[1] * ax0[1] + ax0[2] * ax0[2]);
		double ax2[3] = {
			sides0[1] * sides2[2] - sides0[2] * sides2[1],
			sides0[2] * sides2[0] - sides0[0] * sides2[2],
			sides0[0] * sides2[1] - sides0[1] * sides2[0],
		};
		const double l2c = std::sqrt(ax2[0] * ax2[0] + ax2[1] * ax2[1] + ax2[2] * ax2[2]);
		if (l0p > 1e-8 && l2c > 1e-8)
		{
			ax0[0] /= l0p;
			ax0[1] /= l0p;
			ax0[2] /= l0p;
			ax2[0] /= l2c;
			ax2[1] /= l2c;
			ax2[2] /= l2c;
			for (int r = 0; r < 3; ++r)
			{
				rBoltWorld[r][0] = ax1[r];
				rBoltWorld[r][1] = ax0[r];
				rBoltWorld[r][2] = -ax2[r];
			}
		}
		else
		{
			notes.push_back("bolt `" + node.Str("name") + "` has collinear triangle; using identity orientation");
		}
	}
	else
	{
		notes.push_back("bolt `" + node.Str("name") + "` has degenerate triangle; using identity orientation");
	}

	const double originWorld[3] = { pTri[2][0], pTri[2][1], pTri[2][2] };

	// Convert world bolt frame into dominantNode's local space.
	double localT[3] = { originWorld[0], originWorld[1], originWorld[2] };
	double localQ[4] = { 0.0, 0.0, 0.0, 1.0 };
	if (dominantNode >= 0 && (size_t)dominantNode < jointWorldsDf3.size())
	{
		const Mat4& jw = jointWorldsDf3[(size_t)dominantNode];
		const double sw = jointWorldScales[(size_t)dominantNode];
		const double invSw = (sw > 1e-8) ? (1.0 / sw) : 1.0;

		// Orthonormal rotation columns of joint world transform.
		double rw[3][3];
		for (int c = 0; c < 3; ++c)
		{
			const double cx = jw.m[c * 4 + 0];
			const double cy = jw.m[c * 4 + 1];
			const double cz = jw.m[c * 4 + 2];
			const double cl = std::sqrt(cx * cx + cy * cy + cz * cz);
			const double invCl = (cl > 1e-12) ? (1.0 / cl) : 1.0;
			rw[0][c] = cx * invCl;
			rw[1][c] = cy * invCl;
			rw[2][c] = cz * invCl;
		}
		const double diff[3] = { originWorld[0] - jw.m[12], originWorld[1] - jw.m[13], originWorld[2] - jw.m[14] };
		for (int r = 0; r < 3; ++r)
			localT[r] = invSw * (rw[0][r] * diff[0] + rw[1][r] * diff[1] + rw[2][r] * diff[2]);

		double rLocal[3][3];
		for (int r = 0; r < 3; ++r)
		{
			for (int c = 0; c < 3; ++c)
			{
				rLocal[r][c] = rw[0][r] * rBoltWorld[0][c] + rw[1][r] * rBoltWorld[1][c] + rw[2][r] * rBoltWorld[2][c];
			}
		}
		Mat3ToQuat(rLocal, localQ);
	}
	else
	{
		Mat3ToQuat(rBoltWorld, localQ);
	}

	outPt = Df2DfoPoint{};
	outPt.name = node.Str("name");
	outPt.node = dominantNode;
	for (int i = 0; i < 3; ++i)
		outPt.t[i] = (float)localT[i];
	for (int i = 0; i < 4; ++i)
		outPt.q[i] = (float)localQ[i];
	return true;
}

bool IsBoltNode(const GltfDoc& doc, const JsonValue& node)
{
	if (const JsonValue* ex = node.Get("extras"))
	{
		if (ex->Bool("df3_bolt", false))
			return true;
	}
	// Fallback for Blender-edited models where extras were dropped: a 1-triangle
	// mesh node whose name starts with '*'.
	const std::string name = node.Str("name");
	const int meshIdx = (int)node.Int("mesh", -1);
	if (!name.empty() && name[0] == '*' && meshIdx >= 0)
	{
		const JsonValue* meshes = doc.root.Get("meshes");
		if (meshes && (size_t)meshIdx < meshes->Size())
		{
			const JsonValue* prims = (*meshes)[(size_t)meshIdx].Get("primitives");
			if (prims && prims->Size() == 1)
			{
				const int idxAcc = (int)(*prims)[0].Int("indices", -1);
				const JsonValue* accs = doc.root.Get("accessors");
				if (accs && idxAcc >= 0 && (size_t)idxAcc < accs->Size() && (*accs)[(size_t)idxAcc].Int("count", 0) == 3)
					return true;
			}
		}
	}
	return false;
}

// ---------------------------------------------------------------------------
// Per-LOD extracted mesh data prior to cross-LOD slot alignment.

struct ExtractedMesh
{
	std::string name;
	int gltfNode = -1;
	int gltfParent = -1;
	bool defaultOff = false;
	int dominantNode = -1;
	Df2DfoMesh mesh;
	dfo_df3::MeshSkin skin;
	std::vector<float> tangents;
	dfo_df3::MeshMorphs morphs;
	std::vector<std::string> surfaceMaterials; // per surface in mesh
	// Variant overrides: variantIndex -> list of (surfaceIdx, materialName)
	std::vector<std::tuple<int, uint32_t, std::string>> variantMats;
	std::vector<std::string> offVariants;
};

struct ExtractedLod
{
	std::vector<Df2DfoNode> nodes;
	std::vector<float> nodeScales; // empty if all ~1.0, else nodes.size()
	std::vector<int> gltfToDfoNode;
	std::vector<Mat4> jointWorlds;
	std::vector<double> jointWorldScales;
	std::vector<float> inverseBindMatrices; // 16 * nodes.size() when skinned
	std::vector<Df2DfoPoint> points;
	std::vector<ExtractedMesh> meshes;
	std::vector<std::string> variantNames;
	std::string skeletonName;
	float skeletonScale = 1.0f;
	uint32_t skeletonFlags = 0;
	bool isSkinned = false;
	bool hasAnimatedTags = false;
};

void ComputeJointWorldFromNodes(const std::vector<Df2DfoNode>& nodes,
								const std::vector<float>& nodeScales,
								std::vector<Mat4>& outWorlds,
								std::vector<double>& outWorldScales)
{
	const size_t n = nodes.size();
	outWorlds.resize(n);
	outWorldScales.assign(n, 1.0);
	std::vector<Mat4> locals(n);
	std::vector<double> localScales(n, 1.0);

	for (size_t i = 0; i < n; ++i)
	{
		const double t[3] = { nodes[i].t[0], nodes[i].t[1], nodes[i].t[2] };
		const double q[4] = { nodes[i].q[0], nodes[i].q[1], nodes[i].q[2], nodes[i].q[3] };
		const double sc = (!nodeScales.empty()) ? (double)nodeScales[i] : 1.0;
		const double s3[3] = { sc, sc, sc };
		localScales[i] = sc;
		locals[i] = FromTRS(t, q, s3);
	}

	std::vector<uint8_t> done(n, 0);
	for (size_t i = 0; i < n; ++i)
	{
		if (done[i])
			continue;
		std::vector<int> chain;
		int cur = (int)i;
		while (cur >= 0 && !done[(size_t)cur])
		{
			chain.push_back(cur);
			cur = nodes[(size_t)cur].parent;
		}
		for (auto it = chain.rbegin(); it != chain.rend(); ++it)
		{
			const int idx = *it;
			const int p = nodes[(size_t)idx].parent;
			if (p >= 0)
			{
				outWorlds[(size_t)idx] = MulMat4(outWorlds[(size_t)p], locals[(size_t)idx]);
				outWorldScales[(size_t)idx] = outWorldScales[(size_t)p] * localScales[(size_t)idx];
			}
			else
			{
				outWorlds[(size_t)idx] = locals[(size_t)idx];
				outWorldScales[(size_t)idx] = localScales[(size_t)idx];
			}
			done[(size_t)idx] = 1;
		}
	}
}

bool ExtractMeshPrimitive(const GltfDoc& doc,
						  const JsonValue& node,
						  const Mat4& bakeTransform,
						  bool applyBake,
						  bool isSkinned,
						  int numJoints,
						  ExtractedMesh& em,
						  const ModelCompileOptions& opt,
						  std::vector<std::string>& notes,
						  std::string& err)
{
	const int meshIdx = (int)node.Int("mesh", -1);
	const JsonValue* meshes = doc.root.Get("meshes");
	if (!meshes || meshIdx < 0 || (size_t)meshIdx >= meshes->Size())
		return err = "mesh index out of range", false;

	const JsonValue& meshObj = (*meshes)[(size_t)meshIdx];
	const JsonValue* prims = meshObj.Get("primitives");
	if (!prims || prims->Size() == 0)
		return true; // empty mesh

	// Read glTF mesh-level morph target names (extras.targetNames) & default weights (MDL-17).
	std::vector<std::string> meshTargetNames;
	std::vector<float> meshTargetWeights;
	if (const JsonValue* mex = meshObj.Get("extras"))
	{
		if (const JsonValue* tns = mex->Get("targetNames"))
		{
			for (size_t k = 0; k < tns->Size(); ++k)
			{
				if ((*tns)[k].type == JsonValue::kString)
					meshTargetNames.push_back((*tns)[k].str);
				else
					meshTargetNames.push_back("target_" + std::to_string(k));
			}
		}
	}
	if (const JsonValue* mw = meshObj.Get("weights"))
	{
		for (size_t k = 0; k < mw->Size(); ++k)
			meshTargetWeights.push_back((float)(*mw)[k].num);
	}

	const JsonValue* nodeExtras = node.Get("extras");
	const bool flipForMirror = applyBake && (Mat3Det(bakeTransform) < 0.0);

	// Track per-vertex 4-slot skin weights before compacting to 0/1/2/4.
	std::vector<std::array<uint16_t, 4>> rawJoints;
	std::vector<std::array<float, 4>> rawWeights;
	bool anySkinnedPrim = false;
	bool allHaveTangents = true;
	std::vector<float> providedTangents;

	for (size_t pi = 0; pi < prims->Size(); ++pi)
	{
		const JsonValue& prim = (*prims)[pi];
		const int mode = (int)prim.Int("mode", 4);
		if (mode != 4)
		{
			notes.push_back("mesh `" + em.name + "`: skipped non-TRIANGLES primitive (mode " + std::to_string(mode) + ")");
			continue;
		}
		const JsonValue* attrs = prim.Get("attributes");
		if (!attrs)
			continue;
		const int posAcc = (int)attrs->Int("POSITION", -1);
		if (posAcc < 0)
			return err = "mesh `" + em.name + "` primitive missing POSITION", false;

		std::vector<double> posG, normG, uvG, tanG, wG;
		std::vector<uint32_t> jG, idxG;
		int cPos = 0, cNorm = 0, cUv = 0, cTan = 0, cJ = 0, cW = 0, cIdx = 0;

		if (!doc.ReadAccessorDouble(posAcc, posG, cPos, err) || cPos != 3)
			return err = "mesh `" + em.name + "` POSITION: " + err, false;
		const size_t nv = posG.size() / 3;
		if (nv == 0)
			continue;

		const int normAcc = (int)attrs->Int("NORMAL", -1);
		bool hasNorm = false;
		if (normAcc >= 0)
		{
			if (!doc.ReadAccessorDouble(normAcc, normG, cNorm, err) || cNorm != 3 || normG.size() != nv * 3)
				return err = "mesh `" + em.name + "` NORMAL: " + err, false;
			hasNorm = true;
		}

		const int uvAcc = (int)attrs->Int("TEXCOORD_0", -1);
		bool hasUv = false;
		if (uvAcc >= 0)
		{
			if (!doc.ReadAccessorDouble(uvAcc, uvG, cUv, err) || cUv != 2 || uvG.size() != nv * 2)
				return err = "mesh `" + em.name + "` TEXCOORD_0: " + err, false;
			hasUv = true;
		}

		const int tanAcc = (int)attrs->Int("TANGENT", -1);
		bool hasTan = false;
		if (tanAcc >= 0)
		{
			if (!doc.ReadAccessorDouble(tanAcc, tanG, cTan, err) || cTan != 4 || tanG.size() != nv * 4)
				return err = "mesh `" + em.name + "` TANGENT: " + err, false;
			hasTan = true;
		}
		else
		{
			allHaveTangents = false;
		}

		const int jAcc = (int)attrs->Int("JOINTS_0", -1);
		const int wAcc = (int)attrs->Int("WEIGHTS_0", -1);
		bool hasSkin = false;
		if (isSkinned && jAcc >= 0 && wAcc >= 0)
		{
			if (!doc.ReadAccessorU32(jAcc, jG, cJ, err) || cJ != 4 || jG.size() != nv * 4)
				return err = "mesh `" + em.name + "` JOINTS_0: " + err, false;
			if (!doc.ReadAccessorDouble(wAcc, wG, cW, err) || cW != 4 || wG.size() != nv * 4)
				return err = "mesh `" + em.name + "` WEIGHTS_0: " + err, false;
			hasSkin = true;
			anySkinnedPrim = true;
		}

		const int idxAcc = (int)prim.Int("indices", -1);
		if (idxAcc >= 0)
		{
			if (!doc.ReadAccessorU32(idxAcc, idxG, cIdx, err) || cIdx != 1)
				return err = "mesh `" + em.name + "` indices: " + err, false;
		}
		else
		{
			idxG.resize(nv);
			for (size_t i = 0; i < nv; ++i)
				idxG[i] = (uint32_t)i;
		}
		if (idxG.size() % 3 != 0)
			return err = "mesh `" + em.name + "` index count not a multiple of 3", false;

		const uint32_t baseVertex = (uint32_t)em.mesh.VertexCount();
		if (baseVertex + nv > DF2DFO_MAX_VERTICES)
			return err = "mesh `" + em.name + "` exceeds DF2DFO_MAX_VERTICES", false;

		em.mesh.positions.reserve((baseVertex + nv) * 3);
		em.mesh.normals.reserve((baseVertex + nv) * 3);
		em.mesh.uvs.reserve((baseVertex + nv) * 2);

		for (size_t v = 0; v < nv; ++v)
		{
			double p[3];
			PointFromGltf(&posG[v * 3], p);
			if (applyBake)
			{
				double bp[3];
				MulPoint(bakeTransform, p, bp);
				p[0] = bp[0];
				p[1] = bp[1];
				p[2] = bp[2];
			}
			em.mesh.positions.push_back((float)p[0]);
			em.mesh.positions.push_back((float)p[1]);
			em.mesh.positions.push_back((float)p[2]);

			double n[3] = { 0.0, 0.0, 1.0 };
			if (hasNorm)
			{
				DirFromGltf(&normG[v * 3], n);
				if (applyBake)
				{
					double bn[3];
					MulNormal(bakeTransform, n, bn);
					n[0] = bn[0];
					n[1] = bn[1];
					n[2] = bn[2];
				}
				const double nl = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
				if (nl > 1e-8)
				{
					n[0] /= nl;
					n[1] /= nl;
					n[2] /= nl;
				}
				else
				{
					n[0] = 0.0;
					n[1] = 0.0;
					n[2] = 1.0;
				}
			}
			em.mesh.normals.push_back((float)n[0]);
			em.mesh.normals.push_back((float)n[1]);
			em.mesh.normals.push_back((float)n[2]);

			if (hasUv)
			{
				em.mesh.uvs.push_back((float)uvG[v * 2 + 0]);
				em.mesh.uvs.push_back((float)uvG[v * 2 + 1]);
			}
			else
			{
				em.mesh.uvs.push_back(0.0f);
				em.mesh.uvs.push_back(0.0f);
			}

			if (hasTan)
			{
				double td[3];
				DirFromGltf(&tanG[v * 4], td);
				if (applyBake)
				{
					double bt[3];
					MulNormal(bakeTransform, td, bt);
					td[0] = bt[0];
					td[1] = bt[1];
					td[2] = bt[2];
				}
				const double tl = std::sqrt(td[0] * td[0] + td[1] * td[1] + td[2] * td[2]);
				const float sign = (tanG[v * 4 + 3] < 0.0) ? -1.0f : 1.0f;
				if (tl > 1e-8)
				{
					providedTangents.push_back((float)(td[0] / tl));
					providedTangents.push_back((float)(td[1] / tl));
					providedTangents.push_back((float)(td[2] / tl));
					providedTangents.push_back(flipForMirror ? -sign : sign);
				}
				else
				{
					float nf[3] = { (float)n[0], (float)n[1], (float)n[2] };
					float tf[4];
					MakeFallbackTangent(nf, tf);
					providedTangents.insert(providedTangents.end(), tf, tf + 4);
				}
			}

			if (isSkinned)
			{
				std::array<uint16_t, 4> jArr = { 0, 0, 0, 0 };
				std::array<float, 4> wArr = { 1.0f, 0.0f, 0.0f, 0.0f };
				if (hasSkin)
				{
					std::array<std::pair<float, uint16_t>, 4> pairs;
					float sum = 0.0f;
					for (int k = 0; k < 4; ++k)
					{
						uint32_t j = jG[v * 4 + (size_t)k];
						float w = (float)wG[v * 4 + (size_t)k];
						if (!std::isfinite(w) || w < 0.0f)
							w = 0.0f;
						if ((int)j >= numJoints)
						{
							if (w > 1e-6f)
								return err = "mesh `" + em.name + "` JOINTS_0 out of skin range", false;
							j = 0;
							w = 0.0f;
						}
						pairs[(size_t)k] = { w, (uint16_t)j };
						sum += w;
					}
					// Sort descending by weight so we can compact cleanly to 1/2/4 influences.
					std::sort(pairs.begin(), pairs.end(),
							  [](const auto& a, const auto& b) { return a.first > b.first; });
					if (sum > 1e-6f)
					{
						for (int k = 0; k < 4; ++k)
						{
							wArr[(size_t)k] = pairs[(size_t)k].first / sum;
							jArr[(size_t)k] = (wArr[(size_t)k] > 0.0f) ? pairs[(size_t)k].second : 0;
						}
					}
					else
					{
						jArr = { 0, 0, 0, 0 };
						wArr = { 1.0f, 0.0f, 0.0f, 0.0f };
					}
				}
				rawJoints.push_back(jArr);
				rawWeights.push_back(wArr);
			}
		}

		// MDL-17: Extract glTF morph targets (primitives.targets[]) as sparse DF3 deltas.
		if (const JsonValue* targets = prim.Get("targets"))
		{
			const size_t nTargets = std::min<size_t>(targets->Size(), dfo_df3::kMaxMorphTargetsPerMesh);
			if (em.morphs.targets.size() < nTargets)
			{
				const size_t oldN = em.morphs.targets.size();
				em.morphs.targets.resize(nTargets);
				for (size_t ti = oldN; ti < nTargets; ++ti)
				{
					em.morphs.targets[ti].name =
						(ti < meshTargetNames.size() && !meshTargetNames[ti].empty())
							? meshTargetNames[ti]
							: ("target_" + std::to_string(ti));
					em.morphs.targets[ti].defaultWeight =
						(ti < meshTargetWeights.size() && std::isfinite(meshTargetWeights[ti]))
							? meshTargetWeights[ti]
							: 0.0f;
				}
			}
			for (size_t ti = 0; ti < nTargets; ++ti)
			{
				const JsonValue& tgt = (*targets)[ti];
				const int tPosAcc = (int)tgt.Int("POSITION", -1);
				const int tNormAcc = (int)tgt.Int("NORMAL", -1);
				std::vector<double> tPosG, tNormG;
				int tcPos = 0, tcNorm = 0;
				bool hasTPos = false;
				bool hasTNorm = false;
				if (tPosAcc >= 0)
				{
					if (!doc.ReadAccessorDouble(tPosAcc, tPosG, tcPos, err) || tcPos != 3 || tPosG.size() != nv * 3)
						return err = "mesh `" + em.name + "` morph target POSITION: " + err, false;
					hasTPos = true;
				}
				if (tNormAcc >= 0)
				{
					if (!doc.ReadAccessorDouble(tNormAcc, tNormG, tcNorm, err) || tcNorm != 3 || tNormG.size() != nv * 3)
						return err = "mesh `" + em.name + "` morph target NORMAL: " + err, false;
					hasTNorm = true;
				}
				if (!hasTPos && !hasTNorm)
					continue;
				auto& dstDeltas = em.morphs.targets[ti].deltas;
				for (size_t v = 0; v < nv; ++v)
				{
					double dp[3] = { 0.0, 0.0, 0.0 };
					double dn[3] = { 0.0, 0.0, 0.0 };
					if (hasTPos)
					{
						PointFromGltf(&tPosG[v * 3], dp);
						if (applyBake)
						{
							double bdp[3];
							for (int r = 0; r < 3; ++r)
							{
								bdp[r] = bakeTransform.m[0 * 4 + r] * dp[0] + bakeTransform.m[1 * 4 + r] * dp[1] +
										 bakeTransform.m[2 * 4 + r] * dp[2];
							}
							dp[0] = bdp[0];
							dp[1] = bdp[1];
							dp[2] = bdp[2];
						}
					}
					if (hasTNorm)
					{
						DirFromGltf(&tNormG[v * 3], dn);
						if (applyBake && (dn[0] * dn[0] + dn[1] * dn[1] + dn[2] * dn[2] > 1e-12))
						{
							double bdn[3];
							for (int r = 0; r < 3; ++r)
							{
								bdn[r] = bakeTransform.m[0 * 4 + r] * dn[0] + bakeTransform.m[1 * 4 + r] * dn[1] +
										 bakeTransform.m[2 * 4 + r] * dn[2];
							}
							dn[0] = bdn[0];
							dn[1] = bdn[1];
							dn[2] = bdn[2];
						}
					}
					const double p2 = dp[0] * dp[0] + dp[1] * dp[1] + dp[2] * dp[2];
					const double n2 = dn[0] * dn[0] + dn[1] * dn[1] + dn[2] * dn[2];
					if (p2 > 1e-10 || n2 > 1e-10)
					{
						dfo_df3::MorphDelta md;
						md.vertex = baseVertex + (uint32_t)v;
						md.dp[0] = (float)dp[0];
						md.dp[1] = (float)dp[1];
						md.dp[2] = (float)dp[2];
						md.dn[0] = (float)dn[0];
						md.dn[1] = (float)dn[1];
						md.dn[2] = (float)dn[2];
						dstDeltas.push_back(md);
					}
				}
			}
		}

		// Triangles: reverse glTF CCW -> DF3 CW (unless mirrored by a negative-det node transform).
		Df2DfoSurface surf;
		surf.indices.reserve(idxG.size());
		for (size_t t = 0; t < idxG.size(); t += 3)
		{
			const uint32_t i0 = idxG[t + 0];
			const uint32_t i1 = idxG[t + 1];
			const uint32_t i2 = idxG[t + 2];
			if (i0 >= nv || i1 >= nv || i2 >= nv)
				return err = "mesh `" + em.name + "` triangle index out of range", false;
			surf.indices.push_back(baseVertex + i0);
			if (flipForMirror)
			{
				surf.indices.push_back(baseVertex + i1);
				surf.indices.push_back(baseVertex + i2);
			}
			else
			{
				surf.indices.push_back(baseVertex + i2);
				surf.indices.push_back(baseVertex + i1);
			}
		}

		// If NORMAL was absent, compute flat face normals accumulated to vertices.
		if (!hasNorm && !surf.indices.empty())
		{
			std::vector<double> acc(nv * 3, 0.0);
			for (size_t t = 0; t < surf.indices.size(); t += 3)
			{
				const uint32_t a = surf.indices[t + 0] - baseVertex;
				const uint32_t b = surf.indices[t + 1] - baseVertex;
				const uint32_t c = surf.indices[t + 2] - baseVertex;
				const float* pa = &em.mesh.positions[(baseVertex + a) * 3];
				const float* pb = &em.mesh.positions[(baseVertex + b) * 3];
				const float* pc = &em.mesh.positions[(baseVertex + c) * 3];
				// CW front-face in DF3: (pc - pa) x (pb - pa) points outward.
				const double e1[3] = { pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2] };
				const double e2[3] = { pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2] };
				const double fn[3] = {
					e1[1] * e2[2] - e1[2] * e2[1],
					e1[2] * e2[0] - e1[0] * e2[2],
					e1[0] * e2[1] - e1[1] * e2[0],
				};
				for (uint32_t idx : { a, b, c })
				{
					acc[(size_t)idx * 3 + 0] += fn[0];
					acc[(size_t)idx * 3 + 1] += fn[1];
					acc[(size_t)idx * 3 + 2] += fn[2];
				}
			}
			for (size_t v = 0; v < nv; ++v)
			{
				const double nx = acc[v * 3 + 0], ny = acc[v * 3 + 1], nz = acc[v * 3 + 2];
				const double nl = std::sqrt(nx * nx + ny * ny + nz * nz);
				if (nl > 1e-8)
				{
					em.mesh.normals[(baseVertex + v) * 3 + 0] = (float)(nx / nl);
					em.mesh.normals[(baseVertex + v) * 3 + 1] = (float)(ny / nl);
					em.mesh.normals[(baseVertex + v) * 3 + 2] = (float)(nz / nl);
				}
			}
		}

		const uint32_t surfIdx = (uint32_t)em.mesh.surfaces.size();
		const int matIdx = (int)prim.Int("material", -1);
		em.surfaceMaterials.push_back(ResolveMaterialName(doc, matIdx, nodeExtras));
		em.mesh.surfaces.push_back(std::move(surf));

		// Read KHR_materials_variants mappings on this primitive.
		if (const JsonValue* exts = prim.Get("extensions"))
		{
			if (const JsonValue* kv = exts->Get("KHR_materials_variants"))
			{
				if (const JsonValue* mappings = kv->Get("mappings"))
				{
					for (size_t mi = 0; mi < mappings->Size(); ++mi)
					{
						const JsonValue& mp = (*mappings)[mi];
						const int vm = (int)mp.Int("material", -1);
						const std::string matName = ResolveMaterialName(doc, vm, nullptr);
						if (const JsonValue* vars = mp.Get("variants"))
						{
							for (size_t vi = 0; vi < vars->Size(); ++vi)
							{
								const int varIdx = (int)std::llround((*vars)[vi].num);
								if (varIdx >= 0)
									em.variantMats.emplace_back(varIdx, surfIdx, matName);
							}
						}
					}
				}
			}
		}
	}

	const size_t totalVerts = em.mesh.VertexCount();
	// Compact per-vertex skin weights to weightCount = 0 / 1 / 2 / 4 and compute dominantNode.
	if (anySkinnedPrim && totalVerts > 0)
	{
		uint8_t maxUsed = 1;
		std::map<uint16_t, double> jointWeightTotals;
		for (size_t v = 0; v < totalVerts; ++v)
		{
			uint8_t used = 0;
			for (int k = 0; k < 4; ++k)
			{
				if (rawWeights[v][(size_t)k] > 1e-5f)
				{
					used = (uint8_t)(k + 1);
					jointWeightTotals[rawJoints[v][(size_t)k]] += (double)rawWeights[v][(size_t)k];
				}
			}
			if (used > maxUsed)
				maxUsed = used;
		}
		const uint8_t wc = (maxUsed <= 1) ? 1 : (maxUsed <= 2 ? 2 : 4);
		em.skin.weightCount = wc;
		em.skin.joints.resize(totalVerts * wc);
		em.skin.weights.resize(totalVerts * wc);
		for (size_t v = 0; v < totalVerts; ++v)
		{
			float sum = 0.0f;
			for (uint8_t k = 0; k < wc; ++k)
				sum += rawWeights[v][k];
			if (sum <= 1e-6f)
			{
				em.skin.joints[v * wc + 0] = 0;
				em.skin.weights[v * wc + 0] = 1.0f;
				for (uint8_t k = 1; k < wc; ++k)
				{
					em.skin.joints[v * wc + k] = 0;
					em.skin.weights[v * wc + k] = 0.0f;
				}
			}
			else
			{
				for (uint8_t k = 0; k < wc; ++k)
				{
					em.skin.joints[v * wc + k] = rawJoints[v][k];
					em.skin.weights[v * wc + k] = rawWeights[v][k] / sum;
				}
			}
		}
		double bestW = -1.0;
		for (const auto& kv : jointWeightTotals)
		{
			if (kv.second > bestW)
			{
				bestW = kv.second;
				em.dominantNode = (int)kv.first;
			}
		}
	}

	// Compute MikkTSpace tangents (or reuse glTF TANGENT if all primitives had it).
	if (opt.computeTangents && totalVerts > 0)
	{
		if (allHaveTangents && providedTangents.size() == totalVerts * 4)
			em.tangents.swap(providedTangents);
		else
			ComputeMeshTangents(em.mesh, em.tangents);
	}

	// Optimize vertex cache / overdraw / fetch.
	if (opt.optimizeMeshes && totalVerts > 0)
		OptimizeMeshBuffers(em.mesh, em.skin, em.tangents, em.morphs);

	// Bounding sphere radius of the mesh.
	double maxR2 = 0.0;
	for (size_t v = 0; v < em.mesh.VertexCount(); ++v)
	{
		const double x = em.mesh.positions[v * 3 + 0];
		const double y = em.mesh.positions[v * 3 + 1];
		const double z = em.mesh.positions[v * 3 + 2];
		const double r2 = x * x + y * y + z * z;
		if (r2 > maxR2)
			maxR2 = r2;
	}
	em.mesh.radius = (float)std::sqrt(maxR2);
	return true;
}

bool ExtractLodFromGlb(const GltfDoc& doc,
					   bool isLod0,
					   ExtractedLod& out,
					   const ModelCompileOptions& opt,
					   std::vector<std::string>& notes,
					   std::string& err)
{
	out = ExtractedLod{};
	const JsonValue* nodes = doc.root.Get("nodes");
	const size_t numGltf = nodes ? nodes->Size() : 0;
	if (numGltf == 0)
		return err = "GLB has no nodes", false;

	std::vector<int> gltfParent;
	std::vector<Mat4> gltfLocal, gltfWorld;
	ComputeGltfWorldMatrices(nodes, gltfParent, gltfLocal, gltfWorld);

	// Read KHR_materials_variants top-level variant names.
	if (const JsonValue* exts = doc.root.Get("extensions"))
	{
		if (const JsonValue* kv = exts->Get("KHR_materials_variants"))
		{
			if (const JsonValue* vars = kv->Get("variants"))
			{
				for (size_t i = 0; i < vars->Size(); ++i)
					out.variantNames.push_back(ToLowerAscii((*vars)[i].Str("name")));
			}
		}
	}

	// Skeleton reference metadata on root node 0 or any Armature/skin node carrying df3_gla / df3_canonical_axes.
	for (size_t ni = 0; ni < numGltf; ++ni)
	{
		if (const JsonValue* nex = (*nodes)[ni].Get("extras"))
		{
			if (out.skeletonName.empty())
			{
				const std::string gla = nex->Str("df3_gla");
				if (!gla.empty())
					out.skeletonName = NormalizeSkeletonName(gla);
			}
			if (out.skeletonScale == 1.0f)
			{
				const double gs = nex->Num("df3_gla_scale", 1.0);
				if (std::isfinite(gs) && gs > 0.0 && std::fabs(gs - 1.0) > 1e-6)
					out.skeletonScale = (float)gs;
			}
			if (nex->Bool("df3_canonical_axes", false))
				out.skeletonFlags |= dfo_df3::kSkelCanonicalAxes;
		}
	}

	out.gltfToDfoNode.assign(numGltf, -1);

	// 1. Build NODE hierarchy.
	const JsonValue* skins = doc.root.Get("skins");
	if (skins && skins->Size() > 0)
	{
		out.isSkinned = true;
		const JsonValue& sk = (*skins)[0];
		const JsonValue* joints = sk.Get("joints");
		if (!joints || joints->Size() == 0)
			return err = "skin[0] has no joints", false;
		if (joints->Size() > DF2DFO_MAX_NODES)
			return err = "skin[0] exceeds DF2DFO_MAX_NODES", false;

		const size_t nj = joints->Size();
		std::vector<int> jointGltf(nj, -1);
		for (size_t j = 0; j < nj; ++j)
		{
			const int gn = (int)std::llround((*joints)[j].num);
			if (gn < 0 || (size_t)gn >= numGltf)
				return err = "skin joint index out of nodes range", false;
			jointGltf[j] = gn;
			out.gltfToDfoNode[(size_t)gn] = (int)j;
		}

		out.nodes.resize(nj);
		std::vector<float> rawScales(nj, 1.0f);
		bool anyNonUnitScale = false;
		for (size_t j = 0; j < nj; ++j)
		{
			const int gn = jointGltf[j];
			const JsonValue& jn = (*nodes)[(size_t)gn];
			Df2DfoNode& dn = out.nodes[j];
			dn.name = jn.Str("name");
			if (dn.name.empty())
				dn.name = "joint_" + std::to_string(j);
			const int gp = gltfParent[(size_t)gn];
			dn.parent = (gp >= 0) ? out.gltfToDfoNode[(size_t)gp] : -1;
			if (const JsonValue* jex = jn.Get("extras"))
				dn.flags = (uint32_t)jex->Int("df3_bone_flags", 0);

			double t[3], q[4], s[3];
			Mat4 loc;
			ReadNodeLocalDf3(jn, t, q, s, loc);
			for (int a = 0; a < 3; ++a)
				dn.t[a] = (float)t[a];
			for (int a = 0; a < 4; ++a)
				dn.q[a] = (float)q[a];

			const double avgS = (s[0] + s[1] + s[2]) / 3.0;
			if (std::fabs(s[0] - s[1]) > 1e-3 || std::fabs(s[0] - s[2]) > 1e-3)
				notes.push_back("joint `" + dn.name + "` has non-uniform rest scale; averaging to uniform");
			if (avgS > 1e-6)
			{
				rawScales[j] = (float)avgS;
				if (std::fabs(avgS - 1.0) > 1e-5)
					anyNonUnitScale = true;
			}
		}
		if (anyNonUnitScale)
			out.nodeScales = std::move(rawScales);

		ComputeJointWorldFromNodes(out.nodes, out.nodeScales, out.jointWorlds, out.jointWorldScales);

		// Read or compute inverseBindMatrices.
		out.inverseBindMatrices.resize(nj * 16);
		const int ibmAcc = (int)sk.Int("inverseBindMatrices", -1);
		if (ibmAcc >= 0)
		{
			std::vector<double> ibmG;
			int cIbm = 0;
			if (!doc.ReadAccessorDouble(ibmAcc, ibmG, cIbm, err) || cIbm != 16 || ibmG.size() != nj * 16)
				return err = "inverseBindMatrices: " + err, false;
			for (size_t j = 0; j < nj; ++j)
			{
				const Mat4 m = Mat4FromGltf(&ibmG[j * 16]);
				for (int k = 0; k < 16; ++k)
					out.inverseBindMatrices[j * 16 + (size_t)k] = (float)m.m[k];
			}
		}
		else
		{
			for (size_t j = 0; j < nj; ++j)
			{
				Mat4 inv;
				if (!InvertAffineMat4(out.jointWorlds[j], inv))
					inv = Mat4{};
				for (int k = 0; k < 16; ++k)
					out.inverseBindMatrices[j * 16 + (size_t)k] = (float)inv.m[k];
			}
		}
	}
	else
	{
		// Unskinned model (static MD3, tags-only MD3, *default GLM, static Blender GLB).
		Df2DfoNode root;
		root.name = (*nodes)[0].Str("name");
		if (root.name.empty())
			root.name = "root";
		root.parent = -1;
		out.nodes.push_back(root);
		out.gltfToDfoNode[0] = 0;

		// Check if any non-skin nodes are targeted by animations (e.g. tags-only MD3).
		std::set<int> animatedNodes;
		if (const JsonValue* anims = doc.root.Get("animations"))
		{
			for (size_t ai = 0; ai < anims->Size(); ++ai)
			{
				if (const JsonValue* chans = (*anims)[ai].Get("channels"))
				{
					for (size_t ci = 0; ci < chans->Size(); ++ci)
					{
						if (const JsonValue* tg = (*chans)[ci].Get("target"))
						{
							const int gn = (int)tg->Int("node", -1);
							if (gn >= 0 && (size_t)gn < numGltf)
								animatedNodes.insert(gn);
						}
					}
				}
			}
		}
		out.hasAnimatedTags = !animatedNodes.empty();

		for (int gn : animatedNodes)
		{
			if (out.gltfToDfoNode[(size_t)gn] >= 0)
				continue;
			if (out.nodes.size() >= DF2DFO_MAX_NODES)
				return err = "animated nodes exceed DF2DFO_MAX_NODES", false;
			const JsonValue& n = (*nodes)[(size_t)gn];
			Df2DfoNode dn;
			dn.name = n.Str("name");
			if (dn.name.empty())
				dn.name = "node_" + std::to_string(gn);
			const int gp = gltfParent[(size_t)gn];
			dn.parent = (gp >= 0 && out.gltfToDfoNode[(size_t)gp] >= 0) ? out.gltfToDfoNode[(size_t)gp] : 0;
			double t[3], q[4], s[3];
			Mat4 loc;
			ReadNodeLocalDf3(n, t, q, s, loc);
			for (int a = 0; a < 3; ++a)
				dn.t[a] = (float)t[a];
			for (int a = 0; a < 4; ++a)
				dn.q[a] = (float)q[a];
			out.gltfToDfoNode[(size_t)gn] = (int)out.nodes.size();
			out.nodes.push_back(dn);
		}
		ComputeJointWorldFromNodes(out.nodes, out.nodeScales, out.jointWorlds, out.jointWorldScales);
	}

	// 2. Walk glTF nodes: extract tags (df3_tag), *-bolts (df3_bolt -> PNTS), and render meshes.
	std::set<std::string> seenPointNames;
	for (size_t i = 0; i < numGltf; ++i)
	{
		const JsonValue& n = (*nodes)[i];
		const JsonValue* ex = n.Get("extras");
		const int meshIdx = (int)n.Int("mesh", -1);

		// MD3 tag node (no mesh, extras.df3_tag == true).
		if (ex && ex->Bool("df3_tag", false))
		{
			if (isLod0)
			{
				const std::string tagName = n.Str("name");
				if (!tagName.empty() && seenPointNames.insert(tagName).second)
				{
					Df2DfoPoint pt;
					pt.name = tagName;
					if (out.gltfToDfoNode[i] >= 0)
					{
						// Animated tag node: point rides on its own node at identity.
						pt.node = out.gltfToDfoNode[i];
					}
					else
					{
						pt.node = 0;
						const Mat4& w = gltfWorld[i];
						pt.t[0] = (float)w.m[12];
						pt.t[1] = (float)w.m[13];
						pt.t[2] = (float)w.m[14];
						double rw[3][3], q[4];
						for (int c = 0; c < 3; ++c)
						{
							const double cx = w.m[c * 4 + 0];
							const double cy = w.m[c * 4 + 1];
							const double cz = w.m[c * 4 + 2];
							const double cl = std::sqrt(cx * cx + cy * cy + cz * cz);
							const double inv = cl > 1e-12 ? 1.0 / cl : 1.0;
							rw[0][c] = cx * inv;
							rw[1][c] = cy * inv;
							rw[2][c] = cz * inv;
						}
						Mat3ToQuat(rw, q);
						for (int a = 0; a < 4; ++a)
							pt.q[a] = (float)q[a];
					}
					out.points.push_back(std::move(pt));
				}
			}
			continue;
		}

		// Clean Empty bolt node (MDL-15): no mesh, not a skin joint, carrying
		// extras.df3_bolt == true or leading '*' name; attached to nearest ancestor joint.
		if (meshIdx < 0)
		{
			const std::string nodeName = n.Str("name");
			const bool isEmptyBolt = (out.gltfToDfoNode[i] < 0) && !nodeName.empty() &&
									 ((ex && ex->Bool("df3_bolt", false)) || nodeName[0] == '*');
			if (isEmptyBolt && isLod0 && seenPointNames.insert(nodeName).second)
			{
				int parentBone = 0;
				int gp = gltfParent[i];
				for (size_t guard = 0; gp >= 0 && (size_t)gp < numGltf && guard < numGltf; ++guard)
				{
					if (out.gltfToDfoNode[(size_t)gp] >= 0)
					{
						parentBone = out.gltfToDfoNode[(size_t)gp];
						break;
					}
					gp = gltfParent[(size_t)gp];
				}

				const Mat4& bw = gltfWorld[i];
				double rBoltWorld[3][3];
				for (int c = 0; c < 3; ++c)
				{
					const double cx = bw.m[c * 4 + 0];
					const double cy = bw.m[c * 4 + 1];
					const double cz = bw.m[c * 4 + 2];
					const double cl = std::sqrt(cx * cx + cy * cy + cz * cz);
					const double inv = (cl > 1e-12) ? (1.0 / cl) : 1.0;
					rBoltWorld[0][c] = cx * inv;
					rBoltWorld[1][c] = cy * inv;
					rBoltWorld[2][c] = cz * inv;
				}
				const double originWorld[3] = { bw.m[12], bw.m[13], bw.m[14] };

				double localT[3] = { originWorld[0], originWorld[1], originWorld[2] };
				double localQ[4] = { 0.0, 0.0, 0.0, 1.0 };
				if (parentBone >= 0 && (size_t)parentBone < out.jointWorlds.size())
				{
					const Mat4& jw = out.jointWorlds[(size_t)parentBone];
					const double sw = out.jointWorldScales[(size_t)parentBone];
					const double invSw = (sw > 1e-8) ? (1.0 / sw) : 1.0;

					double rw[3][3];
					for (int c = 0; c < 3; ++c)
					{
						const double cx = jw.m[c * 4 + 0];
						const double cy = jw.m[c * 4 + 1];
						const double cz = jw.m[c * 4 + 2];
						const double cl = std::sqrt(cx * cx + cy * cy + cz * cz);
						const double invCl = (cl > 1e-12) ? (1.0 / cl) : 1.0;
						rw[0][c] = cx * invCl;
						rw[1][c] = cy * invCl;
						rw[2][c] = cz * invCl;
					}
					const double diff[3] = { originWorld[0] - jw.m[12], originWorld[1] - jw.m[13],
											 originWorld[2] - jw.m[14] };
					for (int r = 0; r < 3; ++r)
						localT[r] = invSw * (rw[0][r] * diff[0] + rw[1][r] * diff[1] + rw[2][r] * diff[2]);

					double rLocal[3][3];
					for (int r = 0; r < 3; ++r)
					{
						for (int c = 0; c < 3; ++c)
						{
							rLocal[r][c] = rw[0][r] * rBoltWorld[0][c] + rw[1][r] * rBoltWorld[1][c] +
										   rw[2][r] * rBoltWorld[2][c];
						}
					}
					Mat3ToQuat(rLocal, localQ);
				}
				else
				{
					Mat3ToQuat(rBoltWorld, localQ);
				}

				Df2DfoPoint pt;
				pt.name = nodeName;
				pt.node = parentBone;
				for (int a = 0; a < 3; ++a)
					pt.t[a] = (float)localT[a];
				for (int a = 0; a < 4; ++a)
					pt.q[a] = (float)localQ[a];
				out.points.push_back(std::move(pt));
			}
			continue;
		}

		// Ghoul2 *-bolt surface -> extract to PNTS on dominant bone (never into GEOS).
		if (IsBoltNode(doc, n))
		{
			if (isLod0)
			{
				Df2DfoPoint pt;
				if (!ExtractBoltSocket(doc, n, gltfWorld[i], out.isSkinned, out.jointWorlds, out.jointWorldScales, pt,
									   notes, err))
					return false;
				if (seenPointNames.insert(pt.name).second)
					out.points.push_back(std::move(pt));
			}
			continue;
		}

		// Render mesh node.
		ExtractedMesh em;
		em.name = n.Str("name");
		if (em.name.empty())
			em.name = "mesh_" + std::to_string(i);
		em.gltfNode = (int)i;
		em.gltfParent = gltfParent[i];
		em.mesh.name = em.name;
		em.mesh.node = 0;
		em.dominantNode = 0;
		if (ex)
		{
			em.defaultOff = ex->Bool("df3_off", false);
			if (const JsonValue* ov = ex->Get("df3_off_variants"))
			{
				for (size_t k = 0; k < ov->Size(); ++k)
				{
					if ((*ov)[k].type == JsonValue::kString)
						em.offVariants.push_back(ToLowerAscii((*ov)[k].str));
				}
			}
		}

		const bool nodeSkinned = out.isSkinned && (n.Int("skin", -1) >= 0);
		if (!ExtractMeshPrimitive(doc, n, gltfWorld[i], !nodeSkinned, nodeSkinned, (int)out.nodes.size(), em, opt,
								  notes, err))
			return false;
		if (em.mesh.VertexCount() > 0 && !em.mesh.surfaces.empty())
			out.meshes.push_back(std::move(em));
	}

	return true;
}

// ---------------------------------------------------------------------------
// Compile animations from a parsed GltfDoc against a node list.

struct ChannelData
{
	std::vector<double> tTimes, tVals; // 3 per key (DF3 units)
	std::vector<double> rTimes, rVals; // 4 per key (DF3 quat)
	std::vector<double> sTimes, sVals; // 1 per key (uniform scale)
};

void SampleVec3Linear(const std::vector<double>& times, const std::vector<double>& vals, double t, double out[3])
{
	const size_t n = times.size();
	if (n == 0)
	{
		out[0] = out[1] = out[2] = 0.0;
		return;
	}
	if (n == 1 || t <= times.front())
	{
		out[0] = vals[0];
		out[1] = vals[1];
		out[2] = vals[2];
		return;
	}
	if (t >= times.back())
	{
		out[0] = vals[(n - 1) * 3 + 0];
		out[1] = vals[(n - 1) * 3 + 1];
		out[2] = vals[(n - 1) * 3 + 2];
		return;
	}
	auto it = std::lower_bound(times.begin(), times.end(), t);
	const size_t hi = (size_t)(it - times.begin());
	if (std::fabs(times[hi] - t) <= 1e-7)
	{
		out[0] = vals[hi * 3 + 0];
		out[1] = vals[hi * 3 + 1];
		out[2] = vals[hi * 3 + 2];
		return;
	}
	const size_t lo = hi - 1;
	const double dt = times[hi] - times[lo];
	const double f = (dt > 1e-12) ? (t - times[lo]) / dt : 0.0;
	for (int a = 0; a < 3; ++a)
		out[a] = vals[lo * 3 + a] + (vals[hi * 3 + a] - vals[lo * 3 + a]) * f;
}

void SampleQuatSlerp(const std::vector<double>& times, const std::vector<double>& vals, double t, double out[4])
{
	const size_t n = times.size();
	if (n == 0)
	{
		out[0] = out[1] = out[2] = 0.0;
		out[3] = 1.0;
		return;
	}
	if (n == 1 || t <= times.front())
	{
		std::memcpy(out, &vals[0], 4 * sizeof(double));
		return;
	}
	if (t >= times.back())
	{
		std::memcpy(out, &vals[(n - 1) * 4], 4 * sizeof(double));
		return;
	}
	auto it = std::lower_bound(times.begin(), times.end(), t);
	const size_t hi = (size_t)(it - times.begin());
	if (std::fabs(times[hi] - t) <= 1e-7)
	{
		std::memcpy(out, &vals[hi * 4], 4 * sizeof(double));
		return;
	}
	const size_t lo = hi - 1;
	const double dt = times[hi] - times[lo];
	const double f = (dt > 1e-12) ? (t - times[lo]) / dt : 0.0;

	const double* a = &vals[lo * 4];
	double b[4] = { vals[hi * 4 + 0], vals[hi * 4 + 1], vals[hi * 4 + 2], vals[hi * 4 + 3] };
	double dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
	if (dot < 0.0)
	{
		dot = -dot;
		for (int k = 0; k < 4; ++k)
			b[k] = -b[k];
	}
	if (dot > 0.9995)
	{
		for (int k = 0; k < 4; ++k)
			out[k] = a[k] + (b[k] - a[k]) * f;
		NormalizeQuat(out, false);
		return;
	}
	const double theta = std::acos(std::clamp(dot, -1.0, 1.0));
	const double sinTheta = std::sin(theta);
	const double wa = std::sin((1.0 - f) * theta) / sinTheta;
	const double wb = std::sin(f * theta) / sinTheta;
	for (int k = 0; k < 4; ++k)
		out[k] = wa * a[k] + wb * b[k];
	NormalizeQuat(out, false);
}

double SampleScalarLinear(const std::vector<double>& times, const std::vector<double>& vals, double t, double defVal)
{
	const size_t n = times.size();
	if (n == 0)
		return defVal;
	if (n == 1 || t <= times.front())
		return vals.front();
	if (t >= times.back())
		return vals.back();
	auto it = std::lower_bound(times.begin(), times.end(), t);
	const size_t hi = (size_t)(it - times.begin());
	if (std::fabs(times[hi] - t) <= 1e-7)
		return vals[hi];
	const size_t lo = hi - 1;
	const double dt = times[hi] - times[lo];
	const double f = (dt > 1e-12) ? (t - times[lo]) / dt : 0.0;
	return vals[lo] + (vals[hi] - vals[lo]) * f;
}

bool CompileAnimationsFromDoc(const GltfDoc& doc,
							  const std::vector<Df2DfoNode>& nodes,
							  const std::vector<float>& nodeScales,
							  const std::string& skeletonName,
							  float skeletonScale,
							  uint32_t skeletonFlags,
							  const std::vector<int>& gltfToDfoNode,
							  uint64_t sourceHash,
							  bool isRoff,
							  std::vector<CompiledClip>& outClips,
							  std::vector<std::string>& notes,
							  std::string& err)
{
	const JsonValue* anims = doc.root.Get("animations");
	if (!anims || anims->Size() == 0)
		return true;

	// Cache decoded accessors so a multi-clip library like _humanoid.anim.glb
	// never decodes shared time arrays redundantly.
	std::map<int, std::pair<int, std::vector<double>>> accCache;
	auto readAcc = [&](int idx, const std::vector<double>*& outVec, int& outComp) -> bool {
		auto it = accCache.find(idx);
		if (it != accCache.end())
		{
			outComp = it->second.first;
			outVec = &it->second.second;
			return true;
		}
		std::vector<double> data;
		int comp = 0;
		if (!doc.ReadAccessorDouble(idx, data, comp, err))
			return false;
		auto ins = accCache.emplace(idx, std::make_pair(comp, std::move(data))).first;
		outComp = ins->second.first;
		outVec = &ins->second.second;
		return true;
	};

	// Check if stripping "<level>/" prefixes would cause filename collisions within this file.
	std::set<std::string> strippedStems;
	bool keepPrefix = false;
	for (size_t ai = 0; ai < anims->Size(); ++ai)
	{
		std::string nm = (*anims)[ai].Str("name");
		if (nm.empty())
			nm = "clip_" + std::to_string(ai);
		const std::string st = SanitizeClipFileStem(nm, false);
		if (!strippedStems.insert(st).second)
		{
			keepPrefix = true;
			break;
		}
	}

	outClips.reserve(outClips.size() + anims->Size());
	for (size_t ai = 0; ai < anims->Size(); ++ai)
	{
		const JsonValue& an = (*anims)[ai];
		const JsonValue* chans = an.Get("channels");
		const JsonValue* samps = an.Get("samplers");
		if (!chans || !samps)
			return err = "animation " + std::to_string(ai) + " missing channels or samplers", false;

		std::string clipName = an.Str("name");
		if (clipName.empty())
			clipName = "clip_" + std::to_string(ai);

		CompiledClip cc;
		cc.name = clipName;
		cc.fileStem = SanitizeClipFileStem(clipName, keepPrefix);
		dfo_df3::InitClipDefaults(cc.dfo);
		cc.dfo.compilerVersion = kClipCompilerVersion;
		cc.dfo.sourceHash = sourceHash;
		cc.dfo.nodes = nodes;
		cc.dfo.clip.name = clipName;
		cc.dfo.clip.joints = (uint32_t)nodes.size();

		if (!skeletonName.empty() || !nodeScales.empty() || skeletonScale != 1.0f || skeletonFlags != 0)
		{
			cc.ext.skeleton.name = skeletonName;
			cc.ext.skeleton.scale = skeletonScale;
			cc.ext.skeleton.flags = skeletonFlags;
			cc.ext.skeleton.nodeScales = nodeScales;
		}

		// Parse animation extras (GLA / MD3 / ROFF).
		const JsonValue* aex = an.Get("extras");
		double fps = 20.0;
		uint32_t frames = 0;
		if (isRoff)
		{
			const double frameMs = aex ? aex->Num("df3_frame_ms", 50.0) : 50.0;
			fps = (frameMs > 0.0) ? (1000.0 / frameMs) : 20.0;
			frames = (uint32_t)std::max<int64_t>(0, aex ? aex->Int("df3_frames", 0) : 0);
			cc.ext.clipMeta.flags |= dfo_df3::kClipRoff;
			cc.ext.clipMeta.loopFrame = -1;
			if (aex)
			{
				if (const JsonValue* notesArr = aex->Get("df3_notes"))
				{
					for (size_t ni = 0; ni < notesArr->Size(); ++ni)
					{
						const JsonValue& nObj = (*notesArr)[ni];
						const int64_t fIdx = nObj.Int("frame", 0);
						const std::string text = nObj.Str("text");
						if (text.empty())
						{
							notes.push_back("roff clip `" + clipName + "`: skipped empty note");
							continue;
						}
						dfo_df3::ClipNote cn;
						cn.time = (float)(std::max<int64_t>(0, fIdx) * (frameMs / 1000.0));
						cn.text = text;
						cc.ext.clipMeta.notes.push_back(std::move(cn));
					}
				}
			}
		}
		else if (aex)
		{
			if (aex->Get("df3_fps"))
			{
				const double rawFps = aex->Num("df3_fps", 20.0);
				if (rawFps < 0.0)
				{
					cc.ext.clipMeta.flags |= dfo_df3::kClipBackwards;
					fps = -rawFps;
				}
				else if (rawFps > 0.0)
				{
					fps = rawFps;
				}
			}
			else if (aex->Get("df3_seconds_per_frame"))
			{
				const double spf = aex->Num("df3_seconds_per_frame", 0.1);
				if (spf > 0.0)
					fps = 1.0 / spf;
			}
			if (aex->Get("df3_count"))
				frames = (uint32_t)std::max<int64_t>(0, aex->Int("df3_count", 0));
			else if (aex->Get("df3_frames"))
				frames = (uint32_t)std::max<int64_t>(0, aex->Int("df3_frames", 0));

			const int32_t loopFrame = (int32_t)aex->Int("df3_loop", -1);
			cc.ext.clipMeta.loopFrame = loopFrame;
			if (loopFrame >= 0)
				cc.ext.clipMeta.flags |= dfo_df3::kClipLoop;
		}
		cc.dfo.clip.fps = (float)(fps > 0.0 ? fps : 20.0);

		std::map<int, ChannelData> byNode;
		uint32_t maxKeys = 0;

		for (size_t ci = 0; ci < chans->Size(); ++ci)
		{
			const JsonValue& ch = (*chans)[ci];
			const JsonValue* tg = ch.Get("target");
			const int si = (int)ch.Int("sampler", -1);
			if (!tg || si < 0 || (size_t)si >= samps->Size())
				return err = "clip `" + clipName + "` channel missing target or sampler", false;
			const int gn = (int)tg->Int("node", -1);
			if (gn < 0 || (size_t)gn >= gltfToDfoNode.size() || gltfToDfoNode[(size_t)gn] < 0)
				continue; // channel targets a non-skeleton helper node; skip safely

			const int dfoNode = gltfToDfoNode[(size_t)gn];
			const std::string path = tg->Str("path");
			if (path != "translation" && path != "rotation" && path != "scale")
				continue;

			const JsonValue& sm = (*samps)[(size_t)si];
			const std::vector<double>* inVec = nullptr;
			const std::vector<double>* outVec = nullptr;
			int cIn = 0, cOut = 0;
			if (!readAcc((int)sm.Int("input", -1), inVec, cIn) || cIn != 1 ||
				!readAcc((int)sm.Int("output", -1), outVec, cOut))
				return err = "clip `" + clipName + "` sampler accessor: " + err, false;

			const size_t nKeys = inVec->size();
			if (nKeys == 0)
				continue;
			if ((uint32_t)nKeys > maxKeys)
				maxKeys = (uint32_t)nKeys;

			ChannelData& cd = byNode[dfoNode];
			if (path == "translation" && cOut == 3 && outVec->size() == nKeys * 3)
			{
				cd.tTimes = *inVec;
				cd.tVals.resize(nKeys * 3);
				for (size_t k = 0; k < nKeys; ++k)
					PointFromGltf(&(*outVec)[k * 3], &cd.tVals[k * 3]);
			}
			else if (path == "rotation" && cOut == 4 && outVec->size() == nKeys * 4)
			{
				cd.rTimes = *inVec;
				cd.rVals.resize(nKeys * 4);
				for (size_t k = 0; k < nKeys; ++k)
				{
					QuatFromGltf(&(*outVec)[k * 4], &cd.rVals[k * 4], false);
					// Preserve shortest-arc sign continuity across keys.
					if (k > 0)
					{
						const double* prev = &cd.rVals[(k - 1) * 4];
						double* cur = &cd.rVals[k * 4];
						const double dot = prev[0] * cur[0] + prev[1] * cur[1] + prev[2] * cur[2] + prev[3] * cur[3];
						if (dot < 0.0)
						{
							for (int a = 0; a < 4; ++a)
								cur[a] = -cur[a];
						}
					}
				}
			}
			else if (path == "scale" && cOut == 3 && outVec->size() == nKeys * 3)
			{
				cd.sTimes = *inVec;
				cd.sVals.resize(nKeys);
				for (size_t k = 0; k < nKeys; ++k)
				{
					const double avg = ((*outVec)[k * 3 + 0] + (*outVec)[k * 3 + 1] + (*outVec)[k * 3 + 2]) / 3.0;
					cd.sVals[k] = (avg > 1e-6) ? avg : 1.0;
				}
			}
		}

		cc.dfo.clip.frames = (frames > 0) ? frames : maxKeys;

		for (const auto& kv : byNode)
		{
			const int nodeIdx = kv.first;
			const ChannelData& cd = kv.second;
			const Df2DfoNode& rest = nodes[(size_t)nodeIdx];
			const float restScale = (!nodeScales.empty()) ? nodeScales[(size_t)nodeIdx] : 1.0f;

			// Build unified strictly increasing time grid.
			std::vector<double> rawTimes;
			rawTimes.reserve(cd.tTimes.size() + cd.rTimes.size() + cd.sTimes.size());
			rawTimes.insert(rawTimes.end(), cd.tTimes.begin(), cd.tTimes.end());
			rawTimes.insert(rawTimes.end(), cd.rTimes.begin(), cd.rTimes.end());
			rawTimes.insert(rawTimes.end(), cd.sTimes.begin(), cd.sTimes.end());
			if (rawTimes.empty())
				continue;
			std::sort(rawTimes.begin(), rawTimes.end());

			std::vector<double> times;
			times.reserve(rawTimes.size());
			for (double tv : rawTimes)
			{
				const double clamped = (tv < 0.0) ? 0.0 : tv;
				if (times.empty() || (float)clamped > (float)times.back())
					times.push_back(clamped);
			}
			if (times.empty())
				continue;
			if (times.size() > DF2DFO_MAX_KEYS)
				return err = "clip `" + clipName + "` track exceeds DF2DFO_MAX_KEYS", false;

			Df2DfoTrack tr;
			tr.node = nodeIdx;
			tr.times.reserve(times.size());
			tr.t.reserve(times.size() * 3);
			tr.q.reserve(times.size() * 4);
			tr.scales.reserve(times.size());

			bool allRestT = true;
			bool allRestS = true;

			for (double tv : times)
			{
				tr.times.push_back((float)tv);

				double pt[3] = { rest.t[0], rest.t[1], rest.t[2] };
				if (!cd.tTimes.empty())
					SampleVec3Linear(cd.tTimes, cd.tVals, tv, pt);
				for (int a = 0; a < 3; ++a)
				{
					const float vf = (float)pt[a];
					tr.t.push_back(vf);
					if (std::fabs(vf - rest.t[a]) > 1e-5f)
						allRestT = false;
				}

				double rq[4] = { rest.q[0], rest.q[1], rest.q[2], rest.q[3] };
				if (!cd.rTimes.empty())
					SampleQuatSlerp(cd.rTimes, cd.rVals, tv, rq);
				for (int a = 0; a < 4; ++a)
					tr.q.push_back((float)rq[a]);

				const float sc = (float)SampleScalarLinear(cd.sTimes, cd.sVals, tv, (double)restScale);
				tr.scales.push_back(sc > 1e-6f ? sc : 1.0f);
				// Note: Df2DfoTrack without `scales` defaults to 1.0f in the base container;
				// keep explicit scales whenever either the clip varies or restScale != 1.0f.
				if (std::fabs(sc - 1.0f) > 1e-5f)
					allRestS = false;
			}

			// Owner rule (22.09): drop constant rest translations & unit scales losslessly.
			if (allRestT)
				tr.t.clear();
			if (allRestS)
				tr.scales.clear();

			cc.dfo.clip.tracks.push_back(std::move(tr));
		}

		// Validate via extension check before returning.
		if (!dfo_df3::ValidateExtension(cc.dfo, cc.ext, err))
			return err = "clip `" + clipName + "` validation failed: " + err, false;

		outClips.push_back(std::move(cc));
	}
	return true;
}

} // namespace

std::string SanitizeClipFileStem(const std::string& clipName, bool keepPrefix)
{
	std::string src = clipName;
	if (!keepPrefix)
	{
		const size_t slash = src.find_last_of('/');
		if (slash != std::string::npos && slash + 1 < src.size())
			src = src.substr(slash + 1);
	}
	std::string out;
	out.reserve(src.size() + 4);
	for (unsigned char c : src)
	{
		if (c == '/' || c == '\\')
		{
			out += "__";
		}
		else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')
		{
			out.push_back((char)c);
		}
		else if (c >= 'A' && c <= 'Z')
		{
			out.push_back((char)(c - 'A' + 'a'));
		}
		else
		{
			out.push_back('_');
		}
	}
	if (out.empty())
		out = "clip";
	return out;
}

std::string NormalizeSkeletonName(const std::string& raw)
{
	std::string s;
	s.reserve(raw.size());
	for (char c : raw)
		s.push_back(c == '\\' ? '/' : (char)std::tolower((unsigned char)c));
	while (!s.empty() && s.front() == '/')
		s.erase(s.begin());
	if (s.rfind("models/", 0) == 0)
		s.erase(0, 7);
	else if (s.rfind("model/", 0) == 0)
		s.erase(0, 6);
	const size_t dot = s.find_last_of('.');
	const size_t slash = s.find_last_of('/');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
		s.erase(dot);
	return s;
}

std::string NormalizeMaterialName(const std::string& raw)
{
	std::string s;
	s.reserve(raw.size());
	for (char c : raw)
		s.push_back(c == '\\' ? '/' : (char)std::tolower((unsigned char)c));
	while (!s.empty() && s.front() == '/')
		s.erase(s.begin());
	// Strip known image/material extensions if present.
	const size_t dot = s.find_last_of('.');
	const size_t slash = s.find_last_of('/');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
	{
		const std::string ext = s.substr(dot);
		if (ext == ".tga" || ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".dfm" || ext == ".dds")
			s.erase(dot);
	}
	return s;
}

bool IsRoffGlb(const std::vector<uint8_t>& glb)
{
	GltfDoc doc;
	std::string err;
	if (!ReadGlbDocument(glb.data(), glb.size(), doc, err))
		return false;
	const JsonValue* nodes = doc.root.Get("nodes");
	if (!nodes || nodes->Size() == 0)
		return false;
	const JsonValue* ex = (*nodes)[0].Get("extras");
	return ex && ex->Str("df3_from") == "rof";
}

bool CompileModelGlbs(const std::vector<std::vector<uint8_t>>& lodGlbs,
					  Df2Dfo& outDfo,
					  dfo_df3::Extension& outExt,
					  std::vector<CompiledClip>& outEmbeddedClips,
					  std::vector<std::string>& notes,
					  std::string& err,
					  const ModelCompileOptions& opt)
{
	dfo_df3::InitModelDefaults(outDfo);
	outExt = dfo_df3::Extension{};
	outEmbeddedClips.clear();

	if (lodGlbs.empty() || lodGlbs.size() > DF2DFO_MAX_GEOSETS)
		return err = "a model requires 1 to 4 LOD .glb inputs", false;

	uint64_t hash = df2Dfo_HashStart();
	std::vector<GltfDoc> docs(lodGlbs.size());
	std::vector<ExtractedLod> lods(lodGlbs.size());

	for (size_t g = 0; g < lodGlbs.size(); ++g)
	{
		hash = df2Dfo_Hash(hash, lodGlbs[g].data(), lodGlbs[g].size());
		if (!ReadGlbDocument(lodGlbs[g].data(), lodGlbs[g].size(), docs[g], err))
			return err = "LOD " + std::to_string(g) + ": " + err, false;
		if (!ExtractLodFromGlb(docs[g], g == 0, lods[g], opt, notes, err))
			return err = "LOD " + std::to_string(g) + ": " + err, false;
	}

	const ExtractedLod& l0 = lods[0];
	outDfo.compilerVersion = kModelCompilerVersion;
	outDfo.sourceHash = hash;
	outDfo.nodes = l0.nodes;
	outDfo.points = l0.points;

	if (!l0.skeletonName.empty() || !l0.nodeScales.empty() || l0.skeletonScale != 1.0f || l0.skeletonFlags != 0)
	{
		outExt.skeleton.name = l0.skeletonName;
		outExt.skeleton.scale = l0.skeletonScale;
		outExt.skeleton.flags = l0.skeletonFlags;
		outExt.skeleton.nodeScales = l0.nodeScales;
	}

	// Align mesh slots across all LODs by submesh name (LOD 0 sets slot order).
	std::vector<std::string> slotNames;
	std::map<std::string, size_t> slotByName;
	std::vector<std::vector<size_t>> slotOf(lods.size());

	for (size_t g = 0; g < lods.size(); ++g)
	{
		slotOf[g].resize(lods[g].meshes.size());
		for (size_t m = 0; m < lods[g].meshes.size(); ++m)
		{
			const std::string& name = lods[g].meshes[m].name;
			auto it = slotByName.find(name);
			if (it == slotByName.end())
			{
				const size_t slot = slotNames.size();
				slotNames.push_back(name);
				slotByName.emplace(name, slot);
				slotOf[g][m] = slot;
			}
			else
			{
				slotOf[g][m] = it->second;
			}
		}
	}
	if (slotNames.size() > DF2DFO_MAX_MESHES)
		return err = "model exceeds DF2DFO_MAX_MESHES (" + std::to_string(slotNames.size()) + ")", false;

	// Deduplicated material table.
	std::map<std::string, int32_t> matTable;
	auto internMaterial = [&](const std::string& name) -> int32_t {
		if (name.empty())
			return -1;
		auto it = matTable.find(name);
		if (it != matTable.end())
			return it->second;
		const int32_t idx = (int32_t)outDfo.materials.size();
		matTable.emplace(name, idx);
		outDfo.materials.push_back(name);
		return idx;
	};

	const bool hasAnyMeshes = !slotNames.empty();
	bool anySkinnedMesh = false;
	bool anyTangents = false;
	bool anyMorphs = false;

	if (hasAnyMeshes)
	{
		outDfo.geosets.resize(lods.size());
		outExt.skin.geosets.resize(lods.size());
		outExt.tangents.geosets.resize(lods.size());
		outExt.morphs.geosets.resize(lods.size());

		for (size_t g = 0; g < lods.size(); ++g)
		{
			outDfo.geosets[g].resize(slotNames.size());
			outExt.skin.geosets[g].resize(slotNames.size());
			outExt.tangents.geosets[g].resize(slotNames.size());
			outExt.morphs.geosets[g].resize(slotNames.size());

			for (size_t s = 0; s < slotNames.size(); ++s)
			{
				outDfo.geosets[g][s].name = slotNames[s];
				outDfo.geosets[g][s].node = 0;
			}

			for (size_t m = 0; m < lods[g].meshes.size(); ++m)
			{
				const size_t slot = slotOf[g][m];
				ExtractedMesh& em = lods[g].meshes[m];
				for (size_t su = 0; su < em.mesh.surfaces.size(); ++su)
					em.mesh.surfaces[su].material = internMaterial(em.surfaceMaterials[su]);

				outDfo.geosets[g][slot] = std::move(em.mesh);
				if (em.skin.weightCount > 0)
					anySkinnedMesh = true;
				outExt.skin.geosets[g][slot] = std::move(em.skin);
				if (!em.tangents.empty())
					anyTangents = true;
				outExt.tangents.geosets[g][slot] = std::move(em.tangents);
				if (!em.morphs.Empty())
					anyMorphs = true;
				outExt.morphs.geosets[g][slot] = std::move(em.morphs);
			}
		}
	}

	if (l0.isSkinned || anySkinnedMesh)
	{
		outExt.skin.inverseBindMatrices = l0.inverseBindMatrices;
		if (!anySkinnedMesh)
			outExt.skin.geosets.clear();
	}
	else
	{
		outExt.skin = dfo_df3::SkinData{};
	}
	if (!anyTangents)
		outExt.tangents = dfo_df3::TangentData{};
	if (!anyMorphs)
		outExt.morphs = dfo_df3::MorphData{};

	// Build SUBT submesh hierarchy aligned 1:1 with slotNames (from LOD 0 parent links).
	if (hasAnyMeshes)
	{
		outExt.subtree.nodes.resize(slotNames.size());
		std::map<int, int32_t> gltfNodeToSub;
		for (size_t m = 0; m < l0.meshes.size(); ++m)
		{
			const size_t slot = slotOf[0][m];
			gltfNodeToSub[l0.meshes[m].gltfNode] = (int32_t)slot;
		}
		for (size_t s = 0; s < slotNames.size(); ++s)
		{
			outExt.subtree.nodes[s].name = slotNames[s];
			outExt.subtree.nodes[s].parent = -1;
			outExt.subtree.nodes[s].flags = 0;
			outExt.subtree.nodes[s].dominantNode = -1;
		}
		const JsonValue* gnodes = docs[0].root.Get("nodes");
		std::vector<int> gparents;
		std::vector<Mat4> gloc, gw;
		ComputeGltfWorldMatrices(gnodes, gparents, gloc, gw);
		for (size_t m = 0; m < l0.meshes.size(); ++m)
		{
			const size_t slot = slotOf[0][m];
			const ExtractedMesh& em = l0.meshes[m];
			dfo_df3::SubtreeNode& sn = outExt.subtree.nodes[slot];
			sn.flags = em.defaultOff ? dfo_df3::kSubtDefaultOff : 0;
			sn.dominantNode = em.dominantNode;
			// Walk glTF parents up until another SUBT mesh node is found.
			int p = em.gltfParent;
			for (size_t guard = 0; p >= 0 && (size_t)p < gparents.size() && guard < gparents.size(); ++guard)
			{
				auto it = gltfNodeToSub.find(p);
				if (it != gltfNodeToSub.end() && it->second != (int32_t)slot)
				{
					sn.parent = it->second;
					break;
				}
				p = gparents[(size_t)p];
			}
		}
	}

	// Build VARS (skin variants from KHR_materials_variants + df3_off_variants in LOD 0).
	if (!l0.variantNames.empty() && hasAnyMeshes)
	{
		std::map<std::string, size_t> varIndexByName;
		for (size_t vi = 0; vi < l0.variantNames.size(); ++vi)
		{
			std::string vname = l0.variantNames[vi];
			if (vname.empty())
				vname = "variant_" + std::to_string(vi);
			if (varIndexByName.count(vname))
				continue;
			varIndexByName[vname] = outExt.variants.variants.size();
			dfo_df3::VariantDef vd;
			vd.name = vname;
			outExt.variants.variants.push_back(std::move(vd));
		}

		for (size_t m = 0; m < l0.meshes.size(); ++m)
		{
			const uint32_t slot = (uint32_t)slotOf[0][m];
			const ExtractedMesh& em = l0.meshes[m];

			for (const auto& vm : em.variantMats)
			{
				const int rawVarIdx = std::get<0>(vm);
				const uint32_t surfIdx = std::get<1>(vm);
				const std::string& matName = std::get<2>(vm);
				if (rawVarIdx < 0 || (size_t)rawVarIdx >= l0.variantNames.size())
					continue;
				auto vit = varIndexByName.find(l0.variantNames[(size_t)rawVarIdx]);
				if (vit == varIndexByName.end())
					continue;
				dfo_df3::VariantMaterialOverride mo;
				mo.mesh = slot;
				mo.surface = surfIdx;
				mo.material = internMaterial(matName);
				outExt.variants.variants[vit->second].materials.push_back(mo);
			}

			for (const std::string& ovName : em.offVariants)
			{
				auto vit = varIndexByName.find(ovName);
				if (vit == varIndexByName.end())
				{
					vit = varIndexByName.emplace(ovName, outExt.variants.variants.size()).first;
					dfo_df3::VariantDef vd;
					vd.name = ovName;
					outExt.variants.variants.push_back(std::move(vd));
				}
				auto& hidden = outExt.variants.variants[vit->second].hiddenSubtrees;
				if (std::find(hidden.begin(), hidden.end(), slot) == hidden.end())
					hidden.push_back(slot);
			}
		}
	}

	// Compute model bounding radius from all geoset 0 vertices.
	if (!outDfo.geosets.empty())
	{
		float bmin[3], bmax[3];
		df2Dfo_Bounds(outDfo, bmin, bmax);
		float maxR = 0.0f;
		for (const Df2DfoMesh& me : outDfo.geosets[0])
		{
			if (me.radius > maxR)
				maxR = me.radius;
		}
		outDfo.radius = maxR;
	}

	// Validate the compiled model + DF3 extensions right away.
	std::vector<uint8_t> probe;
	if (!dfo_df3::Write(outDfo, outExt, probe, err))
		return false;

	// If LOD 0 embeds animations (e.g. animated MD3), compile them as standalone clips.
	if (docs[0].root.Get("animations") && docs[0].root.Get("animations")->Size() > 0)
	{
		if (!CompileAnimationsFromDoc(docs[0], outDfo.nodes, outExt.skeleton.nodeScales, outExt.skeleton.name,
									  outExt.skeleton.scale, outExt.skeleton.flags, l0.gltfToDfoNode, hash, false,
									  outEmbeddedClips, notes, err))
			return false;
	}

	return true;
}

bool CompileClipGlb(const std::vector<uint8_t>& glb,
					std::vector<CompiledClip>& outClips,
					std::vector<std::string>& notes,
					std::string& err)
{
	outClips.clear();
	GltfDoc doc;
	if (!ReadGlbDocument(glb.data(), glb.size(), doc, err))
		return false;

	const JsonValue* nodes = doc.root.Get("nodes");
	if (!nodes || nodes->Size() == 0)
		return err = "clip GLB has no nodes", false;

	const uint64_t hash = df2Dfo_Hash(df2Dfo_HashStart(), glb.data(), glb.size());
	const JsonValue* rootEx = (*nodes)[0].Get("extras");
	const bool isRoff = rootEx && rootEx->Str("df3_from") == "rof";

	if (isRoff)
	{
		std::vector<Df2DfoNode> dfoNodes(1);
		dfoNodes[0].name = (*nodes)[0].Str("name", "roff");
		if (dfoNodes[0].name.empty())
			dfoNodes[0].name = "roff";
		dfoNodes[0].parent = -1;
		std::vector<int> gltfToDfo(nodes->Size(), -1);
		gltfToDfo[0] = 0;
		return CompileAnimationsFromDoc(doc, dfoNodes, {}, "", 1.0f, 0u, gltfToDfo, hash, true, outClips, notes, err);
	}

	// Skeleton clip library (.anim.glb): extract skeleton nodes & scales without
	// wasting time optimizing preview meshes.
	ModelCompileOptions fastOpt;
	fastOpt.computeTangents = false;
	fastOpt.optimizeMeshes = false;

	// Build only the skeleton/node list directly (skipping preview mesh decoding for speed).
	const size_t numGltf = nodes->Size();
	std::vector<int> gltfParent;
	std::vector<Mat4> gltfLocal, gltfWorld;
	ComputeGltfWorldMatrices(nodes, gltfParent, gltfLocal, gltfWorld);

	std::string skelName;
	float skelScale = 1.0f;
	uint32_t skelFlags = 0;
	for (size_t ni = 0; ni < numGltf; ++ni)
	{
		if (const JsonValue* nex = (*nodes)[ni].Get("extras"))
		{
			if (skelName.empty())
			{
				const std::string gla = nex->Str("df3_gla");
				if (!gla.empty())
					skelName = NormalizeSkeletonName(gla);
			}
			if (skelScale == 1.0f)
			{
				const double gs = nex->Num("df3_gla_scale", 1.0);
				if (std::isfinite(gs) && gs > 0.0 && std::fabs(gs - 1.0) > 1e-6)
					skelScale = (float)gs;
			}
			if (nex->Bool("df3_canonical_axes", false))
				skelFlags |= dfo_df3::kSkelCanonicalAxes;
		}
	}

	std::vector<Df2DfoNode> dfoNodes;
	std::vector<float> nodeScales;
	std::vector<int> gltfToDfo(numGltf, -1);

	const JsonValue* skins = doc.root.Get("skins");
	if (skins && skins->Size() > 0)
	{
		const JsonValue* joints = (*skins)[0].Get("joints");
		if (!joints || joints->Size() == 0)
			return err = "clip GLB skin[0] has no joints", false;
		if (joints->Size() > DF2DFO_MAX_NODES)
			return err = "clip GLB exceeds DF2DFO_MAX_NODES", false;

		const size_t nj = joints->Size();
		std::vector<int> jointGltf(nj, -1);
		for (size_t j = 0; j < nj; ++j)
		{
			const int gn = (int)std::llround((*joints)[j].num);
			if (gn < 0 || (size_t)gn >= numGltf)
				return err = "clip GLB joint index out of range", false;
			jointGltf[j] = gn;
			gltfToDfo[(size_t)gn] = (int)j;
		}
		dfoNodes.resize(nj);
		std::vector<float> rawScales(nj, 1.0f);
		bool anyNonUnit = false;
		for (size_t j = 0; j < nj; ++j)
		{
			const int gn = jointGltf[j];
			const JsonValue& jn = (*nodes)[(size_t)gn];
			Df2DfoNode& dn = dfoNodes[j];
			dn.name = jn.Str("name");
			if (dn.name.empty())
				dn.name = "joint_" + std::to_string(j);
			const int gp = gltfParent[(size_t)gn];
			dn.parent = (gp >= 0) ? gltfToDfo[(size_t)gp] : -1;
			if (const JsonValue* jex = jn.Get("extras"))
				dn.flags = (uint32_t)jex->Int("df3_bone_flags", 0);

			double t[3], q[4], s[3];
			Mat4 loc;
			ReadNodeLocalDf3(jn, t, q, s, loc);
			for (int a = 0; a < 3; ++a)
				dn.t[a] = (float)t[a];
			for (int a = 0; a < 4; ++a)
				dn.q[a] = (float)q[a];
			const double avgS = (s[0] + s[1] + s[2]) / 3.0;
			if (avgS > 1e-6)
			{
				rawScales[j] = (float)avgS;
				if (std::fabs(avgS - 1.0) > 1e-5)
					anyNonUnit = true;
			}
		}
		if (anyNonUnit)
			nodeScales = std::move(rawScales);
	}
	else
	{
		// Unskinned clip (e.g. standalone Blender node animation or tags-only clip).
		if (numGltf > DF2DFO_MAX_NODES)
			return err = "clip GLB nodes exceed DF2DFO_MAX_NODES", false;
		dfoNodes.resize(numGltf);
		for (size_t i = 0; i < numGltf; ++i)
			gltfToDfo[i] = (int)i;
		for (size_t i = 0; i < numGltf; ++i)
		{
			const JsonValue& n = (*nodes)[i];
			Df2DfoNode& dn = dfoNodes[i];
			dn.name = n.Str("name");
			if (dn.name.empty())
				dn.name = "node_" + std::to_string(i);
			dn.parent = gltfParent[i];
			double t[3], q[4], s[3];
			Mat4 loc;
			ReadNodeLocalDf3(n, t, q, s, loc);
			for (int a = 0; a < 3; ++a)
				dn.t[a] = (float)t[a];
			for (int a = 0; a < 4; ++a)
				dn.q[a] = (float)q[a];
		}
	}

	if (!CompileAnimationsFromDoc(doc, dfoNodes, nodeScales, skelName, skelScale, skelFlags, gltfToDfo, hash, false,
								  outClips, notes, err))
		return false;
	if (outClips.empty())
		return err = "clip GLB contains no animations", false;
	return true;
}

} // namespace df3convert
