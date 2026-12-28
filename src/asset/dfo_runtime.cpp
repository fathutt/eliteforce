/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfo_runtime.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>

namespace dfo_rt
{

namespace
{

std::string LowerName(const char* s)
{
	std::string out;
	if (!s)
		return out;
	for (; *s; ++s)
		out.push_back(*s == '\\' ? '/' : (char)std::tolower((unsigned char)*s));
	return out;
}

void NormalizeVec3(float v[3])
{
	const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	if (len > 1e-8f)
	{
		v[0] /= len;
		v[1] /= len;
		v[2] /= len;
	}
}

float Dot3(const float a[3], const float b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void Cross3(const float a[3], const float b[3], float out[3])
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

void QuatMul(const float a[4], const float b[4], float out[4])
{
	const float ax = a[0], ay = a[1], az = a[2], aw = a[3];
	const float bx = b[0], by = b[1], bz = b[2], bw = b[3];
	out[0] = aw * bx + ax * bw + ay * bz - az * by;
	out[1] = aw * by - ax * bz + ay * bw + az * bx;
	out[2] = aw * bz + ax * by - ay * bx + az * bw;
	out[3] = aw * bw - ax * bx - ay * by - az * bz;
	const float len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
	if (len > 1e-8f)
	{
		out[0] /= len;
		out[1] /= len;
		out[2] /= len;
		out[3] /= len;
	}
}

void AnglesToRot3x3(const float angles[3], float m[3][3])
{
	constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
	const float p = angles[0] * kDegToRad;
	const float y = angles[1] * kDegToRad;
	const float r = angles[2] * kDegToRad;
	const float sp = std::sin(p), cp = std::cos(p);
	const float sy = std::sin(y), cy = std::cos(y);
	const float sr = std::sin(r), cr = std::cos(r);

	// Matches Quake AngleVectors -> AnglesToAxis -> Ghoul2 Create_Matrix
	// (columns = forward, left (= -right), up).
	const float fwd[3] = { cp * cy, cp * sy, -sp };
	const float left[3] = { sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp };
	const float up[3] = { cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp };

	for (int row = 0; row < 3; ++row)
	{
		m[row][0] = fwd[row];
		m[row][1] = left[row];
		m[row][2] = up[row];
	}
}

void Mat3x3ToQuat(const float m[3][3], float outQ[4])
{
	const float tr = m[0][0] + m[1][1] + m[2][2];
	if (tr > 0.0f)
	{
		const float s = std::sqrt(tr + 1.0f) * 2.0f;
		outQ[3] = 0.25f * s;
		outQ[0] = (m[2][1] - m[1][2]) / s;
		outQ[1] = (m[0][2] - m[2][0]) / s;
		outQ[2] = (m[1][0] - m[0][1]) / s;
	}
	else if (m[0][0] > m[1][1] && m[0][0] > m[2][2])
	{
		const float s = std::sqrt(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2.0f;
		outQ[3] = (m[2][1] - m[1][2]) / s;
		outQ[0] = 0.25f * s;
		outQ[1] = (m[0][1] + m[1][0]) / s;
		outQ[2] = (m[0][2] + m[2][0]) / s;
	}
	else if (m[1][1] > m[2][2])
	{
		const float s = std::sqrt(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2.0f;
		outQ[3] = (m[0][2] - m[2][0]) / s;
		outQ[0] = (m[0][1] + m[1][0]) / s;
		outQ[1] = 0.25f * s;
		outQ[2] = (m[1][2] + m[2][1]) / s;
	}
	else
	{
		const float s = std::sqrt(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2.0f;
		outQ[3] = (m[1][0] - m[0][1]) / s;
		outQ[0] = (m[0][2] + m[2][0]) / s;
		outQ[1] = (m[1][2] + m[2][1]) / s;
		outQ[2] = 0.25f * s;
	}
	const float len = std::sqrt(outQ[0] * outQ[0] + outQ[1] * outQ[1] + outQ[2] * outQ[2] + outQ[3] * outQ[3]);
	if (len > 1e-8f)
	{
		for (int i = 0; i < 4; ++i)
			outQ[i] /= len;
	}
	else
	{
		outQ[0] = outQ[1] = outQ[2] = 0.0f;
		outQ[3] = 1.0f;
	}
}

void TransformPoint3x4(const dfo_anim::Mat3x4& m, const float p[3], float out[3])
{
	out[0] = m.m[0] * p[0] + m.m[1] * p[1] + m.m[2] * p[2] + m.m[3];
	out[1] = m.m[4] * p[0] + m.m[5] * p[1] + m.m[6] * p[2] + m.m[7];
	out[2] = m.m[8] * p[0] + m.m[9] * p[1] + m.m[10] * p[2] + m.m[11];
}

// Ray vs inflated AABB slab test (returns true if segment [0, 1] intersects).
bool RayIntersectsBox(const float start[3], const float dir[3], const float bmin[3], const float bmax[3], float pad)
{
	float tmin = 0.0f;
	float tmax = 1.0f;
	for (int a = 0; a < 3; ++a)
	{
		const float mn = bmin[a] - pad;
		const float mx = bmax[a] + pad;
		if (std::fabs(dir[a]) < 1e-8f)
		{
			if (start[a] < mn || start[a] > mx)
				return false;
		}
		else
		{
			float t1 = (mn - start[a]) / dir[a];
			float t2 = (mx - start[a]) / dir[a];
			if (t1 > t2)
				std::swap(t1, t2);
			tmin = std::max(tmin, t1);
			tmax = std::min(tmax, t2);
			if (tmin > tmax)
				return false;
		}
	}
	return true;
}

// Closest point on triangle ABC to point P.
void ClosestPointOnTri(const float p[3], const float a[3], const float b[3], const float c[3], float out[3])
{
	const float ab[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	const float ac[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
	const float ap[3] = { p[0] - a[0], p[1] - a[1], p[2] - a[2] };
	const float d1 = Dot3(ab, ap);
	const float d2 = Dot3(ac, ap);
	if (d1 <= 0.0f && d2 <= 0.0f)
	{
		std::memcpy(out, a, 12);
		return;
	}

	const float bp[3] = { p[0] - b[0], p[1] - b[1], p[2] - b[2] };
	const float d3 = Dot3(ab, bp);
	const float d4 = Dot3(ac, bp);
	if (d3 >= 0.0f && d4 <= d3)
	{
		std::memcpy(out, b, 12);
		return;
	}

	const float vc = d1 * d4 - d3 * d2;
	if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
	{
		const float v = d1 / (d1 - d3);
		for (int i = 0; i < 3; ++i)
			out[i] = a[i] + v * ab[i];
		return;
	}

	const float cp[3] = { p[0] - c[0], p[1] - c[1], p[2] - c[2] };
	const float d5 = Dot3(ab, cp);
	const float d6 = Dot3(ac, cp);
	if (d6 >= 0.0f && d5 <= d6)
	{
		std::memcpy(out, c, 12);
		return;
	}

	const float vb = d5 * d2 - d1 * d6;
	if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
	{
		const float w = d2 / (d2 - d6);
		for (int i = 0; i < 3; ++i)
			out[i] = a[i] + w * ac[i];
		return;
	}

	const float va = d3 * d6 - d5 * d4;
	if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
	{
		const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
		for (int i = 0; i < 3; ++i)
			out[i] = b[i] + w * (c[i] - b[i]);
		return;
	}

	const float denom = 1.0f / (va + vb + vc);
	const float v = vb * denom;
	const float w = vc * denom;
	for (int i = 0; i < 3; ++i)
		out[i] = a[i] + ab[i] * v + ac[i] * w;
}

// Moller-Trumbore ray-triangle test (exact for radius == 0, plus sphere-radius
// proximity fallback when radius > 0 so G2-01 / non-zero radius traces hit).
bool IntersectSegmentTriangle(const float start[3],
							  const float dir[3],
							  float radius,
							  const float v0[3],
							  const float v1[3],
							  const float v2[3],
							  float& outT,
							  float outPoint[3],
							  float outNormal[3])
{
	const float e1[3] = { v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2] };
	const float e2[3] = { v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2] };
	float faceN[3];
	// DF3 CW front-face outward normal: e2 x e1.
	Cross3(e2, e1, faceN);
	const float nLen = std::sqrt(Dot3(faceN, faceN));
	if (nLen < 1e-8f)
		return false;
	faceN[0] /= nLen;
	faceN[1] /= nLen;
	faceN[2] /= nLen;

	float h[3];
	Cross3(dir, e2, h);
	const float a = Dot3(e1, h);
	if (std::fabs(a) > 1e-8f)
	{
		const float f = 1.0f / a;
		const float s[3] = { start[0] - v0[0], start[1] - v0[1], start[2] - v0[2] };
		const float u = f * Dot3(s, h);
		if (u >= -1e-5f && u <= 1.0f + 1e-5f)
		{
			float q[3];
			Cross3(s, e1, q);
			const float v = f * Dot3(dir, q);
			if (v >= -1e-5f && u + v <= 1.0f + 1e-5f)
			{
				const float t = f * Dot3(e2, q);
				if (t >= 0.0f && t <= 1.0f)
				{
					outT = t;
					for (int i = 0; i < 3; ++i)
					{
						outPoint[i] = start[i] + dir[i] * t;
						outNormal[i] = faceN[i];
					}
					return true;
				}
			}
		}
	}

	if (radius <= 0.0f)
		return false;

	// Non-zero radius sphere-swept hit against triangle plane & closest point.
	const float denom = Dot3(faceN, dir);
	float tCandidate = 0.0f;
	if (std::fabs(denom) > 1e-6f)
	{
		const float d0 = Dot3(faceN, start) - Dot3(faceN, v0);
		const float targetDist = (d0 >= 0.0f) ? radius : -radius;
		tCandidate = std::clamp((targetDist - d0) / denom, 0.0f, 1.0f);
	}
	else
	{
		const float len2 = Dot3(dir, dir);
		if (len2 > 1e-8f)
		{
			const float mid[3] = { (v0[0] + v1[0] + v2[0]) / 3.0f, (v0[1] + v1[1] + v2[1]) / 3.0f,
								   (v0[2] + v1[2] + v2[2]) / 3.0f };
			const float rel[3] = { mid[0] - start[0], mid[1] - start[1], mid[2] - start[2] };
			tCandidate = std::clamp(Dot3(rel, dir) / len2, 0.0f, 1.0f);
		}
	}
	const float probe[3] = { start[0] + dir[0] * tCandidate, start[1] + dir[1] * tCandidate,
							 start[2] + dir[2] * tCandidate };
	float closest[3];
	ClosestPointOnTri(probe, v0, v1, v2, closest);
	const float diff[3] = { probe[0] - closest[0], probe[1] - closest[1], probe[2] - closest[2] };
	const float dist2 = Dot3(diff, diff);
	if (dist2 <= radius * radius)
	{
		outT = tCandidate;
		for (int i = 0; i < 3; ++i)
		{
			outPoint[i] = closest[i];
			outNormal[i] = faceN[i];
		}
		return true;
	}
	return false;
}

// ---------------------------------------------------------------------------
// Sutherland-Hodgman polygon clipping against 6 planes for skin gore (G2-01).

struct ClipVert
{
	float pos[3];
	float normal[3];
	float uv[2];
	float bary[3];
};

struct Plane
{
	float n[3];
	float d; // inside when dot(n, p) >= d
};

void ClipPolygonByPlane(const std::vector<ClipVert>& in, const Plane& pl, std::vector<ClipVert>& out)
{
	out.clear();
	if (in.empty())
		return;
	const size_t count = in.size();
	for (size_t i = 0; i < count; ++i)
	{
		const ClipVert& a = in[i];
		const ClipVert& b = in[(i + 1) % count];
		const float da = Dot3(pl.n, a.pos) - pl.d;
		const float db = Dot3(pl.n, b.pos) - pl.d;
		const bool inA = da >= -1e-6f;
		const bool inB = db >= -1e-6f;

		if (inA && inB)
		{
			out.push_back(b);
		}
		else if (inA && !inB)
		{
			const float denom = da - db;
			const float f = (std::fabs(denom) > 1e-8f) ? std::clamp(da / denom, 0.0f, 1.0f) : 0.0f;
			ClipVert v{};
			for (int k = 0; k < 3; ++k)
			{
				v.pos[k] = a.pos[k] + (b.pos[k] - a.pos[k]) * f;
				v.normal[k] = a.normal[k] + (b.normal[k] - a.normal[k]) * f;
				v.bary[k] = a.bary[k] + (b.bary[k] - a.bary[k]) * f;
			}
			NormalizeVec3(v.normal);
			v.uv[0] = a.uv[0] + (b.uv[0] - a.uv[0]) * f;
			v.uv[1] = a.uv[1] + (b.uv[1] - a.uv[1]) * f;
			out.push_back(v);
		}
		else if (!inA && inB)
		{
			const float denom = da - db;
			const float f = (std::fabs(denom) > 1e-8f) ? std::clamp(da / denom, 0.0f, 1.0f) : 0.0f;
			ClipVert v{};
			for (int k = 0; k < 3; ++k)
			{
				v.pos[k] = a.pos[k] + (b.pos[k] - a.pos[k]) * f;
				v.normal[k] = a.normal[k] + (b.normal[k] - a.normal[k]) * f;
				v.bary[k] = a.bary[k] + (b.bary[k] - a.bary[k]) * f;
			}
			NormalizeVec3(v.normal);
			v.uv[0] = a.uv[0] + (b.uv[0] - a.uv[0]) * f;
			v.uv[1] = a.uv[1] + (b.uv[1] - a.uv[1]) * f;
			out.push_back(v);
			out.push_back(b);
		}
	}
}

void WriteU32(std::vector<uint8_t>& out, uint32_t v)
{
	out.push_back((uint8_t)(v & 0xFFu));
	out.push_back((uint8_t)((v >> 8) & 0xFFu));
	out.push_back((uint8_t)((v >> 16) & 0xFFu));
	out.push_back((uint8_t)((v >> 24) & 0xFFu));
}

void WriteI32(std::vector<uint8_t>& out, int32_t v)
{
	WriteU32(out, (uint32_t)v);
}

void WriteF32(std::vector<uint8_t>& out, float f)
{
	uint32_t bits = 0;
	std::memcpy(&bits, &f, 4);
	WriteU32(out, bits);
}

struct StateReader
{
	const uint8_t* p = nullptr;
	size_t n = 0;
	size_t at = 0;
	bool bad = false;

	bool Has(size_t k) const { return !bad && k <= n - at; }
	uint32_t U32()
	{
		if (!Has(4))
		{
			bad = true;
			return 0;
		}
		const uint32_t v = (uint32_t)p[at] | ((uint32_t)p[at + 1] << 8) | ((uint32_t)p[at + 2] << 16) |
						   ((uint32_t)p[at + 3] << 24);
		at += 4;
		return v;
	}
	int32_t I32() { return (int32_t)U32(); }
	float F32()
	{
		const uint32_t bits = U32();
		float f = 0.0f;
		std::memcpy(&f, &bits, 4);
		return f;
	}
};

} // namespace

// ---------------------------------------------------------------------------
// DfoModel

void DfoModel::RebuildLookups()
{
	subtreeIndex_.clear();
	pointIndex_.clear();
	variantIndex_.clear();
	morphIndex_.clear();
	morphTargetNames.clear();
	morphDefaultWeights.clear();

	for (size_t i = 0; i < ext.subtree.nodes.size(); ++i)
		subtreeIndex_.emplace(LowerName(ext.subtree.nodes[i].name.c_str()), (int)i);
	for (size_t i = 0; i < dfo.points.size(); ++i)
		pointIndex_.emplace(LowerName(dfo.points[i].name.c_str()), (int)i);
	for (size_t i = 0; i < ext.variants.variants.size(); ++i)
		variantIndex_.emplace(LowerName(ext.variants.variants[i].name.c_str()), (int)i);
	for (const auto& gs : ext.morphs.geosets)
	{
		for (const auto& mm : gs)
		{
			for (const auto& mt : mm.targets)
			{
				const std::string key = LowerName(mt.name.c_str());
				if (morphIndex_.find(key) == morphIndex_.end())
				{
					morphIndex_.emplace(key, (int)morphTargetNames.size());
					morphTargetNames.push_back(mt.name);
					morphDefaultWeights.push_back(mt.defaultWeight);
				}
			}
		}
	}
}

bool DfoModel::LoadFromBytes(const uint8_t* data, size_t size, DfoModel& out, std::vector<std::string>& warnings,
							 std::string& err, const char* sourceName)
{
	out = DfoModel{};
	if (sourceName)
		out.path = sourceName;
	if (!dfo_df3::Read(data, size, out.dfo, out.ext, warnings, err, sourceName))
		return false;
	if (out.dfo.bClip)
		return err = "expected a model .dfo, got a clip .dfo", false;
	if (!dfo_anim::Skeleton::FromDfo(out.dfo, out.ext, out.skeleton, err))
		return false;
	out.RebuildLookups();
	return true;
}

int DfoModel::FindSubtree(const char* name) const
{
	if (!name || !*name)
		return -1;
	auto it = subtreeIndex_.find(LowerName(name));
	return (it != subtreeIndex_.end()) ? it->second : -1;
}

int DfoModel::FindPoint(const char* name) const
{
	if (!name || !*name)
		return -1;
	auto it = pointIndex_.find(LowerName(name));
	return (it != pointIndex_.end()) ? it->second : -1;
}

int DfoModel::FindVariant(const char* name) const
{
	if (!name || !*name)
		return -1;
	auto it = variantIndex_.find(LowerName(name));
	return (it != variantIndex_.end()) ? it->second : -1;
}

int DfoModel::FindMorphTarget(const char* name) const
{
	if (!name || !*name)
		return -1;
	auto it = morphIndex_.find(LowerName(name));
	return (it != morphIndex_.end()) ? it->second : -1;
}

uint32_t DfoModel::ClampLod(uint32_t lod) const
{
	if (dfo.geosets.empty())
		return 0;
	return std::min<uint32_t>(lod, (uint32_t)dfo.geosets.size() - 1);
}

std::vector<uint8_t> DfoModel::BuildSubtreeBoneMask(int rootBone) const
{
	const size_t n = skeleton.nodes.size();
	std::vector<uint8_t> mask(n, 0);
	if (rootBone < 0 || (size_t)rootBone >= n)
	{
		mask.assign(n, 1);
		return mask;
	}
	mask[(size_t)rootBone] = 1;
	for (int idx : skeleton.topoOrder)
	{
		const int p = skeleton.nodes[(size_t)idx].parent;
		if (p >= 0 && mask[(size_t)p])
			mask[(size_t)idx] = 1;
	}
	return mask;
}

// ---------------------------------------------------------------------------
// DfoModelInstance

bool DfoModelInstance::Init(std::shared_ptr<const DfoModel> m)
{
	if (!m)
		return false;
	model = std::move(m);
	layers.clear();
	angleOverrides.clear();
	goreDecals.clear();
	activeVariant = -1;

	const size_t subCount = !model->ext.subtree.nodes.empty() ? model->ext.subtree.nodes.size() : model->MeshSlotCount();
	subtreeFlags.assign(subCount, 0);
	for (size_t i = 0; i < model->ext.subtree.nodes.size(); ++i)
		subtreeFlags[i] = (uint8_t)(model->ext.subtree.nodes[i].flags & 0xFFu);

	dfo_anim::FillRestPose(model->skeleton, localPoses);
	blender.Reset(localPoses);
	dfo_anim::ComputeWorldMatrices(model->skeleton, localPoses, worldMatrices);
	dfo_anim::ComputeSkinMatrices(model->skeleton, worldMatrices, skinMatrices);

	springSolver.Init(model->skeleton);
	facialLayer.Init(model->skeleton);
	morphWeights = model->morphDefaultWeights;
	externalPoseActive = false;

	cachedTimeSec = 0.0f;
	poseDirty = false;
	poseGeneration = 1;
	boneEvalCount = 1;
	collisionPoseGen = 0;
	collisionValid = false;
	collisionRebuildCount = 0;
	return true;
}

void DfoModelInstance::SetLayerClip(size_t layerIndex, std::shared_ptr<const dfo_anim::Clip> clip, int rootBone,
									float speed, bool loop, float startTimeSec)
{
	if (!model)
		return;
	if (layerIndex >= layers.size())
		layers.resize(layerIndex + 1);
	AnimLayer& l = layers[layerIndex];
	l.clip = std::move(clip);
	l.binding = l.clip ? dfo_anim::ClipBinding::Bind(*l.clip, model->skeleton) : dfo_anim::ClipBinding{};
	l.boneMask = (rootBone >= 0) ? model->BuildSubtreeBoneMask(rootBone) : std::vector<uint8_t>{};
	l.timeSec = startTimeSec;
	l.speed = speed;
	l.loop = loop;
	l.paused = false;
	poseDirty = true;
}

void DfoModelInstance::ClearLayer(size_t layerIndex)
{
	if (layerIndex < layers.size())
	{
		layers[layerIndex] = AnimLayer{};
		poseDirty = true;
	}
}

bool DfoModelInstance::SetBoneAngleOverride(int bone, const float q[4], uint32_t flags)
{
	if (!model || bone < 0 || (size_t)bone >= model->skeleton.BoneCount())
		return false;
	for (BoneAngleOverride& ov : angleOverrides)
	{
		if (ov.bone == bone)
		{
			std::memcpy(ov.q, q, 16);
			ov.flags = flags;
			poseDirty = true;
			return true;
		}
	}
	BoneAngleOverride ov;
	ov.bone = bone;
	std::memcpy(ov.q, q, 16);
	ov.flags = flags;
	angleOverrides.push_back(ov);
	poseDirty = true;
	return true;
}

void DfoModelInstance::ClearBoneAngleOverride(int bone)
{
	auto it = std::remove_if(angleOverrides.begin(), angleOverrides.end(),
							 [bone](const BoneAngleOverride& ov) { return ov.bone == bone; });
	if (it != angleOverrides.end())
	{
		angleOverrides.erase(it, angleOverrides.end());
		poseDirty = true;
	}
}

bool DfoModelInstance::SetSubtreeFlags(const char* name, uint32_t flags)
{
	if (!model)
		return false;
	const int idx = model->FindSubtree(name);
	if (idx < 0 || (size_t)idx >= subtreeFlags.size())
		return false;
	subtreeFlags[(size_t)idx] = (uint8_t)(flags & dfo_df3::kSubtKnownFlags);
	return true;
}

bool DfoModelInstance::IsSubtreeVisible(uint32_t subIdx) const
{
	if (!model || subIdx >= subtreeFlags.size())
		return false;
	if ((subtreeFlags[subIdx] & dfo_df3::kSubtDefaultOff) != 0)
		return false;
	// Check active VARS hiddenSubtrees.
	if (activeVariant >= 0 && (size_t)activeVariant < model->ext.variants.variants.size())
	{
		const auto& hidden = model->ext.variants.variants[(size_t)activeVariant].hiddenSubtrees;
		if (std::find(hidden.begin(), hidden.end(), subIdx) != hidden.end())
			return false;
	}
	// Check ancestors for kSubtNoDescendants.
	if (!model->ext.subtree.nodes.empty())
	{
		int32_t p = model->ext.subtree.nodes[subIdx].parent;
		for (size_t guard = 0; p >= 0 && (size_t)p < subtreeFlags.size() && guard < subtreeFlags.size(); ++guard)
		{
			if ((subtreeFlags[(size_t)p] & dfo_df3::kSubtNoDescendants) != 0)
				return false;
			p = model->ext.subtree.nodes[(size_t)p].parent;
		}
	}
	return true;
}

bool DfoModelInstance::SetVariant(const char* variantName)
{
	if (!model)
		return false;
	if (!variantName || !*variantName)
	{
		activeVariant = -1;
		return true;
	}
	const int idx = model->FindVariant(variantName);
	if (idx < 0)
		return false;
	activeVariant = idx;
	return true;
}

int32_t DfoModelInstance::ResolveMaterial(uint32_t meshSlot, uint32_t surfIdx, int32_t baseMaterial) const
{
	if (!model || activeVariant < 0 || (size_t)activeVariant >= model->ext.variants.variants.size())
		return baseMaterial;
	const auto& mats = model->ext.variants.variants[(size_t)activeVariant].materials;
	for (const dfo_df3::VariantMaterialOverride& mo : mats)
	{
		if (mo.mesh == meshSlot && mo.surface == surfIdx)
			return mo.material;
	}
	return baseMaterial;
}

void DfoModelInstance::UpdatePose(float timeSec,
                                  float dtSec,
                                  bool snap,
                                  const float* entityOrigin,
                                  const float* entityAxis)
{
	if (!model || externalPoseActive)
		return;
	bool anyActiveLayer = false;
	for (const AnimLayer& l : layers)
	{
		if (l.clip && !l.paused)
		{
			anyActiveLayer = true;
			break;
		}
	}
	const bool wantsSpring = (entityOrigin != nullptr && springSolver.HasChains() && dtSec > 0.0f);
	const bool wantsFacial = (facialLayer.HasActiveState() && (dtSec > 0.0f || poseDirty));
	if (!poseDirty && !anyActiveLayer && !wantsSpring && !wantsFacial && std::fabs(timeSec - cachedTimeSec) <= 1e-6f)
		return;

	std::vector<dfo_anim::BonePose> target;
	dfo_anim::FillRestPose(model->skeleton, target);

	for (AnimLayer& l : layers)
	{
		if (!l.clip)
			continue;
		if (!l.paused && dtSec > 0.0f)
			l.timeSec += dtSec * l.speed;
		const std::vector<uint8_t>* maskPtr = l.boneMask.empty() ? nullptr : &l.boneMask;
		dfo_anim::SampleClip(*l.clip, l.binding, model->skeleton, l.timeSec, target, l.loop, maskPtr);
	}

	// Apply dt-compensated 1 - exp(-k * dt) crossfade.
	// Preserve an in-flight crossfade across same-tick re-evaluations (dtSec <= 0)
	// unless the caller explicitly requested a snap or rateK <= 0 (instant snap).
	if (snap || blender.current.size() != target.size() || blender.rateK <= 0.0f)
		blender.Reset(target);
	else if (dtSec > 0.0f)
		blender.Step(target, dtSec);

	localPoses = blender.current;

	// Apply explicit bone angle overrides (torso/head aim, turrets).
	for (const BoneAngleOverride& ov : angleOverrides)
	{
		if (ov.bone < 0 || (size_t)ov.bone >= localPoses.size())
			continue;
		if ((ov.flags & kAngleOverrideReplace) != 0)
		{
			std::memcpy(localPoses[(size_t)ov.bone].q, ov.q, 16);
		}
		else if ((ov.flags & kAngleOverridePre) != 0)
		{
			float combined[4];
			QuatMul(ov.q, localPoses[(size_t)ov.bone].q, combined);
			std::memcpy(localPoses[(size_t)ov.bone].q, combined, 16);
		}
		else
		{
			float combined[4];
			QuatMul(localPoses[(size_t)ov.bone].q, ov.q, combined);
			std::memcpy(localPoses[(size_t)ov.bone].q, combined, 16);
		}
	}

	// MDL-1: Additive facial layer on FaceRoot bones (after head/eye overrides, before FK).
	if (facialLayer.HasActiveState())
	{
		facialLayer.Apply(model->skeleton, localPoses, dtSec, snap);
		if (model->HasMorphTargets())
		{
			const dfo_anim::FacialMorphHints hints = facialLayer.ComputeMorphHints();
			SetMorphWeight("jawOpen", hints.jawOpen);
			SetMorphWeight("mouthFunnel", hints.mouthFunnel);
			SetMorphWeight("mouthSmile", hints.mouthSmile);
			SetMorphWeight("browDown", hints.browDown);
			SetMorphWeight("browUp", hints.browUp);
			SetMorphWeight("eyeBlink", hints.eyeBlink);
			SetMorphWeight("noseSneer", hints.noseSneer);
		}
	}

	dfo_anim::ComputeWorldMatrices(model->skeleton, localPoses, worldMatrices);
	if (entityOrigin != nullptr && springSolver.HasChains())
	{
		springSolver.Step(model->skeleton, worldMatrices, dtSec, entityOrigin, entityAxis, snap);
	}
	dfo_anim::ComputeSkinMatrices(model->skeleton, worldMatrices, skinMatrices);

	cachedTimeSec = timeSec;
	poseDirty = false;
	++poseGeneration;
	++boneEvalCount;
}

bool DfoModelInstance::ApplyWorldBoneMatrices(const dfo_anim::Mat3x4* world, size_t count)
{
	if (!model || !world || count != model->skeleton.BoneCount())
		return false;
	worldMatrices.assign(world, world + count);
	dfo_anim::ComputeSkinMatrices(model->skeleton, worldMatrices, skinMatrices);
	externalPoseActive = true;
	poseDirty = false;
	++poseGeneration;
	++boneEvalCount;
	return true;
}

void DfoModelInstance::ClearExternalPose()
{
	if (externalPoseActive)
	{
		externalPoseActive = false;
		springSolver.ResetPose();
		poseDirty = true;
	}
}

void DfoModelInstance::SetFacialState(int viseme, float visemeWeight, int emotion, float emotionWeight, float blinkWeight)
{
	if (facialLayer.SetTarget(viseme, visemeWeight, emotion, emotionWeight, blinkWeight))
		poseDirty = true;
}

bool DfoModelInstance::SetMorphWeight(const char* name, float weight)
{
	if (!model || !name || !*name)
		return false;
	const int idx = model->FindMorphTarget(name);
	if (idx < 0 || (size_t)idx >= morphWeights.size())
		return false;
	morphWeights[(size_t)idx] = std::isfinite(weight) ? std::clamp(weight, -2.0f, 2.0f) : 0.0f;
	return true;
}

void DfoModelInstance::ClearMorphWeights()
{
	if (model)
		morphWeights = model->morphDefaultWeights;
	else
		morphWeights.clear();
}

bool DfoModelInstance::HasActiveMorphs() const
{
	if (!model || !model->HasMorphTargets())
		return false;
	for (float w : morphWeights)
	{
		if (std::fabs(w) > 1e-4f)
			return true;
	}
	return false;
}

bool DfoModelInstance::EvaluateSocket(const char* name, dfo_anim::Mat3x4& outWorld) const
{
	if (!model || !name || !*name)
		return false;
	const int ptIdx = model->FindPoint(name);
	if (ptIdx >= 0)
	{
		dfo_anim::EvaluatePoint(model->dfo.points[(size_t)ptIdx], worldMatrices, outWorld);
		return true;
	}
	const int boneIdx = model->FindBone(name);
	if (boneIdx >= 0 && (size_t)boneIdx < worldMatrices.size())
	{
		outWorld = worldMatrices[(size_t)boneIdx];
		return true;
	}
	return false;
}

void DfoModelInstance::EnsureCollisionCache(uint32_t lod)
{
	if (!model || model->dfo.geosets.empty())
		return;
	const uint32_t clampedLod = model->ClampLod(lod);
	if (collisionValid && collisionPoseGen == poseGeneration && collisionLod == clampedLod)
		return;

	const auto& gs = model->dfo.geosets[clampedLod];
	const bool hasSkin = !model->ext.skin.geosets.empty() && clampedLod < model->ext.skin.geosets.size();

	collisionVerts.resize(gs.size());
	float bmin[3] = { std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
					  std::numeric_limits<float>::max() };
	float bmax[3] = { std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest(),
					  std::numeric_limits<float>::lowest() };
	bool anyVert = false;

	for (size_t m = 0; m < gs.size(); ++m)
	{
		const Df2DfoMesh& me = gs[m];
		const size_t nv = me.VertexCount();
		auto& dst = collisionVerts[m];
		dst.resize(nv * 3);
		if (nv == 0)
			continue;

		const dfo_df3::MeshSkin* ms = (hasSkin && m < model->ext.skin.geosets[clampedLod].size())
										  ? &model->ext.skin.geosets[clampedLod][m]
										  : nullptr;

		for (size_t v = 0; v < nv; ++v)
		{
			const float* p = &me.positions[v * 3];
			float outP[3] = { 0.0f, 0.0f, 0.0f };
			if (ms && ms->weightCount > 0 && !skinMatrices.empty())
			{
				const uint8_t wc = ms->weightCount;
				for (uint8_t k = 0; k < wc; ++k)
				{
					const float wt = ms->weights[v * wc + k];
					if (wt <= 0.0f)
						continue;
					const uint16_t j = ms->joints[v * wc + k];
					if (j >= skinMatrices.size())
						continue;
					float tp[3];
					TransformPoint3x4(skinMatrices[j], p, tp);
					outP[0] += wt * tp[0];
					outP[1] += wt * tp[1];
					outP[2] += wt * tp[2];
				}
			}
			else if (me.node >= 0 && (size_t)me.node < worldMatrices.size())
			{
				TransformPoint3x4(worldMatrices[(size_t)me.node], p, outP);
			}
			else
			{
				outP[0] = p[0];
				outP[1] = p[1];
				outP[2] = p[2];
			}
			dst[v * 3 + 0] = outP[0];
			dst[v * 3 + 1] = outP[1];
			dst[v * 3 + 2] = outP[2];
			for (int a = 0; a < 3; ++a)
			{
				if (outP[a] < bmin[a])
					bmin[a] = outP[a];
				if (outP[a] > bmax[a])
					bmax[a] = outP[a];
			}
			anyVert = true;
		}
	}

	if (anyVert)
	{
		std::memcpy(collisionMin, bmin, 12);
		std::memcpy(collisionMax, bmax, 12);
	}
	else
	{
		std::memset(collisionMin, 0, 12);
		std::memset(collisionMax, 0, 12);
	}
	collisionPoseGen = poseGeneration;
	collisionLod = clampedLod;
	collisionValid = true;
	++collisionRebuildCount;
}

bool DfoModelInstance::TraceRay(const float start[3], const float end[3], float radius, TraceHit& outHit, uint32_t lod)
{
	outHit = TraceHit{};
	if (!model || model->dfo.geosets.empty())
		return false;

	EnsureCollisionCache(lod);
	const float dir[3] = { end[0] - start[0], end[1] - start[1], end[2] - start[2] };
	const float pad = std::max(0.0f, radius);
	if (!RayIntersectsBox(start, dir, collisionMin, collisionMax, pad))
		return false;

	const auto& gs = model->dfo.geosets[collisionLod];
	for (size_t m = 0; m < gs.size(); ++m)
	{
		if (m < subtreeFlags.size() && !IsSubtreeVisible((uint32_t)m))
			continue;
		const auto& verts = collisionVerts[m];
		if (verts.empty())
			continue;
		uint32_t triCounter = 0;
		for (const Df2DfoSurface& s : gs[m].surfaces)
		{
			for (size_t i = 0; i + 2 < s.indices.size(); i += 3, ++triCounter)
			{
				const float* v0 = &verts[(size_t)s.indices[i + 0] * 3];
				const float* v1 = &verts[(size_t)s.indices[i + 1] * 3];
				const float* v2 = &verts[(size_t)s.indices[i + 2] * 3];
				float t = 1.0f;
				float pt[3], nrm[3];
				if (IntersectSegmentTriangle(start, dir, pad, v0, v1, v2, t, pt, nrm) && t < outHit.fraction)
				{
					outHit.hit = true;
					outHit.fraction = t;
					std::memcpy(outHit.point, pt, 12);
					std::memcpy(outHit.normal, nrm, 12);
					outHit.meshSlot = (uint32_t)m;
					outHit.triIndex = triCounter;
				}
			}
		}
	}
	return outHit.hit;
}

bool DfoModelInstance::AddSkinGore(const SkinGoreDesc& desc)
{
	if (!model || model->dfo.geosets.empty() || desc.sizeU <= 1e-4f || desc.sizeV <= 1e-4f || desc.depth <= 1e-4f)
		return false;

	// Build orthonormal decal basis from rayDir (W = projection axis) and uaxis (U).
	float w[3] = { desc.rayDir[0], desc.rayDir[1], desc.rayDir[2] };
	const float wLen = std::sqrt(Dot3(w, w));
	if (wLen < 1e-6f)
		return false;
	w[0] /= wLen;
	w[1] /= wLen;
	w[2] /= wLen;

	float u[3] = { desc.uaxis[0], desc.uaxis[1], desc.uaxis[2] };
	// Orthogonalize u against w; fall back if collinear or zero.
	const float uw = Dot3(u, w);
	u[0] -= uw * w[0];
	u[1] -= uw * w[1];
	u[2] -= uw * w[2];
	if (std::sqrt(Dot3(u, u)) < 1e-5f)
	{
		const float ref[3] = { (std::fabs(w[0]) < 0.9f) ? 1.0f : 0.0f, (std::fabs(w[0]) < 0.9f) ? 0.0f : 1.0f, 0.0f };
		Cross3(ref, w, u);
	}
	NormalizeVec3(u);

	float v[3];
	Cross3(w, u, v);
	NormalizeVec3(v);

	// Trace with non-zero radius to snap the decal center onto the posed surface.
	const float rStart[3] = { desc.hitLoc[0] - w[0] * desc.depth, desc.hitLoc[1] - w[1] * desc.depth,
							  desc.hitLoc[2] - w[2] * desc.depth };
	const float rEnd[3] = { desc.hitLoc[0] + w[0] * desc.depth, desc.hitLoc[1] + w[1] * desc.depth,
							desc.hitLoc[2] + w[2] * desc.depth };
	TraceHit hit;
	float origin[3] = { desc.hitLoc[0], desc.hitLoc[1], desc.hitLoc[2] };
	if (TraceRay(rStart, rEnd, std::max(desc.traceRadius, 0.25f), hit, desc.lod))
	{
		std::memcpy(origin, hit.point, 12);
	}
	else
	{
		EnsureCollisionCache(desc.lod);
	}

	const float halfU = desc.sizeU * 0.5f;
	const float halfV = desc.sizeV * 0.5f;
	const float halfD = desc.depth * 0.5f;

	// 6 clip planes: +/-U (sizeU), +/-V (sizeV), +/-W (depth clipping).
	const float oU = Dot3(u, origin);
	const float oV = Dot3(v, origin);
	const float oW = Dot3(w, origin);
	const Plane planes[6] = {
		{ { u[0], u[1], u[2] }, oU - halfU },
		{ { -u[0], -u[1], -u[2] }, -(oU + halfU) },
		{ { v[0], v[1], v[2] }, oV - halfV },
		{ { -v[0], -v[1], -v[2] }, -(oV + halfV) },
		{ { w[0], w[1], w[2] }, oW - halfD },
		{ { -w[0], -w[1], -w[2] }, -(oW + halfD) },
	};

	SkinGoreDecal decal;
	decal.shaderHandle = desc.shaderHandle;
	decal.createTimeSec = desc.curTimeSec;
	decal.fadeTimeSec = desc.fadeTimeSec;
	decal.deleteTimeSec = desc.deleteTimeSec;
	std::memcpy(decal.rgba, desc.rgba, sizeof(decal.rgba));
	decal.rgbFade = desc.rgbFade;

	const uint32_t clampedLod = collisionLod;
	const auto& gs = model->dfo.geosets[clampedLod];
	std::vector<ClipVert> polyA, polyB;
	polyA.reserve(10);
	polyB.reserve(10);

	for (size_t m = 0; m < gs.size(); ++m)
	{
		if (m < subtreeFlags.size() && !IsSubtreeVisible((uint32_t)m))
			continue;
		const auto& verts = collisionVerts[m];
		if (verts.empty())
			continue;
		for (const Df2DfoSurface& s : gs[m].surfaces)
		{
			for (size_t i = 0; i + 2 < s.indices.size(); i += 3)
			{
				const uint32_t idx0 = s.indices[i + 0];
				const uint32_t idx1 = s.indices[i + 1];
				const uint32_t idx2 = s.indices[i + 2];
				const float* p0 = &verts[(size_t)idx0 * 3];
				const float* p1 = &verts[(size_t)idx1 * 3];
				const float* p2 = &verts[(size_t)idx2 * 3];
				const float e1[3] = { p1[0] - p0[0], p1[1] - p0[1], p1[2] - p0[2] };
				const float e2[3] = { p2[0] - p0[0], p2[1] - p0[1], p2[2] - p0[2] };
				float fn[3];
				Cross3(e2, e1, fn);
				const float fl = std::sqrt(Dot3(fn, fn));
				if (fl < 1e-8f)
					continue;
				fn[0] /= fl;
				fn[1] /= fl;
				fn[2] /= fl;
				// Reject back-facing triangles unless backFaces is requested.
				if (!desc.backFaces && Dot3(fn, w) > 0.25f)
					continue;

				polyA.resize(3);
				const float* pts[3] = { p0, p1, p2 };
				for (int k = 0; k < 3; ++k)
				{
					std::memcpy(polyA[(size_t)k].pos, pts[k], 12);
					std::memcpy(polyA[(size_t)k].normal, fn, 12);
					const float rel[3] = { pts[k][0] - origin[0], pts[k][1] - origin[1], pts[k][2] - origin[2] };
					polyA[(size_t)k].uv[0] = Dot3(rel, u) / desc.sizeU + 0.5f;
					polyA[(size_t)k].uv[1] = Dot3(rel, v) / desc.sizeV + 0.5f;
					polyA[(size_t)k].bary[0] = (k == 0) ? 1.0f : 0.0f;
					polyA[(size_t)k].bary[1] = (k == 1) ? 1.0f : 0.0f;
					polyA[(size_t)k].bary[2] = (k == 2) ? 1.0f : 0.0f;
				}
				for (int p = 0; p < 6 && !polyA.empty(); ++p)
				{
					ClipPolygonByPlane(polyA, planes[p], polyB);
					polyA.swap(polyB);
				}
				if (polyA.size() < 3)
					continue;
				for (size_t k = 1; k + 1 < polyA.size(); ++k)
				{
					GoreTriangle gt{};
					gt.lod = clampedLod;
					gt.meshSlot = (uint32_t)m;
					gt.srcVert[0] = idx0;
					gt.srcVert[1] = idx1;
					gt.srcVert[2] = idx2;
					gt.hasBarycentricSkin = true;
					const ClipVert* tri[3] = { &polyA[0], &polyA[k], &polyA[k + 1] };
					for (int tv = 0; tv < 3; ++tv)
					{
						std::memcpy(gt.pos[tv], tri[tv]->pos, 12);
						std::memcpy(gt.normal[tv], tri[tv]->normal, 12);
						gt.uv[tv][0] = tri[tv]->uv[0];
						gt.uv[tv][1] = tri[tv]->uv[1];
						std::memcpy(gt.bary[tv], tri[tv]->bary, 12);
					}
					decal.triangles.push_back(gt);
				}
			}
		}
	}

	if (decal.triangles.empty())
		return false;
	if (goreDecals.size() >= kMaxSkinGorePerInstance)
	{
		goreDecals.erase(goreDecals.begin(), goreDecals.begin() + (goreDecals.size() - kMaxSkinGorePerInstance + 1));
	}
	goreDecals.push_back(std::move(decal));
	return true;
}

bool DfoModelInstance::AddSkinGore(const float hitLoc[3], const float rayDir[3], const float uaxis[3], float size,
								   float depth, float traceRadius, int shaderHandle, float curTimeSec,
								   float fadeTimeSec, float deleteTimeSec, uint32_t lod)
{
	SkinGoreDesc desc;
	std::memcpy(desc.hitLoc, hitLoc, 12);
	std::memcpy(desc.rayDir, rayDir, 12);
	std::memcpy(desc.uaxis, uaxis, 12);
	desc.sizeU = size;
	desc.sizeV = size;
	desc.depth = depth;
	desc.traceRadius = traceRadius;
	desc.shaderHandle = shaderHandle;
	desc.curTimeSec = curTimeSec;
	desc.fadeTimeSec = fadeTimeSec;
	desc.deleteTimeSec = deleteTimeSec;
	desc.lod = lod;
	return AddSkinGore(desc);
}

void DfoModelInstance::EvaluateGoreTriangles(const SkinGoreDecal& decal, std::vector<EvaluatedGoreTri>& outTris) const
{
	outTris.clear();
	if (!model || model->dfo.geosets.empty() || decal.triangles.empty())
		return;
	outTris.reserve(decal.triangles.size());

	auto evalMeshVert = [&](uint32_t lod, uint32_t meshSlot, uint32_t vIdx, float outP[3]) -> bool {
		if (lod >= model->dfo.geosets.size())
			return false;
		const auto& gs = model->dfo.geosets[lod];
		if (meshSlot >= gs.size())
			return false;
		const Df2DfoMesh& me = gs[meshSlot];
		const size_t nv = me.VertexCount();
		if (vIdx >= nv)
			return false;

		const float* p = &me.positions[(size_t)vIdx * 3];
		const bool hasSkin = !model->ext.skin.geosets.empty() && lod < model->ext.skin.geosets.size() &&
							 meshSlot < model->ext.skin.geosets[lod].size();
		const dfo_df3::MeshSkin* ms = hasSkin ? &model->ext.skin.geosets[lod][meshSlot] : nullptr;

		if (ms && ms->weightCount > 0 && !skinMatrices.empty())
		{
			outP[0] = outP[1] = outP[2] = 0.0f;
			const uint8_t wc = ms->weightCount;
			for (uint8_t k = 0; k < wc; ++k)
			{
				const float wt = ms->weights[(size_t)vIdx * wc + k];
				if (wt <= 0.0f)
					continue;
				const uint16_t j = ms->joints[(size_t)vIdx * wc + k];
				if (j >= skinMatrices.size())
					continue;
				float tp[3];
				TransformPoint3x4(skinMatrices[j], p, tp);
				outP[0] += wt * tp[0];
				outP[1] += wt * tp[1];
				outP[2] += wt * tp[2];
			}
			return true;
		}
		if (me.node >= 0 && (size_t)me.node < worldMatrices.size())
		{
			TransformPoint3x4(worldMatrices[(size_t)me.node], p, outP);
			return true;
		}
		outP[0] = p[0];
		outP[1] = p[1];
		outP[2] = p[2];
		return true;
	};

	for (const GoreTriangle& gt : decal.triangles)
	{
		if (gt.meshSlot < subtreeFlags.size() && !IsSubtreeVisible(gt.meshSlot))
			continue;

		EvaluatedGoreTri out{};
		for (int k = 0; k < 3; ++k)
		{
			out.uv[k][0] = gt.uv[k][0];
			out.uv[k][1] = gt.uv[k][1];
		}

		if (gt.hasBarycentricSkin)
		{
			float sv[3][3];
			if (!evalMeshVert(gt.lod, gt.meshSlot, gt.srcVert[0], sv[0]) ||
				!evalMeshVert(gt.lod, gt.meshSlot, gt.srcVert[1], sv[1]) ||
				!evalMeshVert(gt.lod, gt.meshSlot, gt.srcVert[2], sv[2]))
			{
				continue;
			}
			const float e1[3] = { sv[1][0] - sv[0][0], sv[1][1] - sv[0][1], sv[1][2] - sv[0][2] };
			const float e2[3] = { sv[2][0] - sv[0][0], sv[2][1] - sv[0][1], sv[2][2] - sv[0][2] };
			float fn[3];
			Cross3(e2, e1, fn);
			const float fl = std::sqrt(Dot3(fn, fn));
			if (fl < 1e-8f)
				continue;
			fn[0] /= fl;
			fn[1] /= fl;
			fn[2] /= fl;

			for (int k = 0; k < 3; ++k)
			{
				const float b0 = gt.bary[k][0];
				const float b1 = gt.bary[k][1];
				const float b2 = gt.bary[k][2];
				for (int a = 0; a < 3; ++a)
				{
					out.pos[k][a] = b0 * sv[0][a] + b1 * sv[1][a] + b2 * sv[2][a];
					out.normal[k][a] = fn[a];
				}
			}
		}
		else
		{
			std::memcpy(out.pos, gt.pos, sizeof(out.pos));
			std::memcpy(out.normal, gt.normal, sizeof(out.normal));
		}
		outTris.push_back(out);
	}
}

void DfoModelInstance::PruneExpiredGore(float curTimeSec)
{
	goreDecals.erase(std::remove_if(goreDecals.begin(), goreDecals.end(),
									[curTimeSec](const SkinGoreDecal& g) {
										return g.deleteTimeSec > 0.0f && curTimeSec >= g.deleteTimeSec;
									}),
					 goreDecals.end());
}

void DfoModelInstance::SerializeState(std::vector<uint8_t>& out) const
{
	WriteU32(out, kStateMagic);
	WriteU32(out, kStateVersion);
	WriteI32(out, activeVariant);
	WriteU32(out, (uint32_t)subtreeFlags.size());
	for (uint8_t fl : subtreeFlags)
		out.push_back(fl);
	WriteU32(out, (uint32_t)angleOverrides.size());
	for (const BoneAngleOverride& ov : angleOverrides)
	{
		WriteI32(out, ov.bone);
		WriteU32(out, ov.flags);
		for (int i = 0; i < 4; ++i)
			WriteF32(out, ov.q[i]);
	}
}

bool DfoModelInstance::DeserializeState(const uint8_t* data, size_t size, std::string& err)
{
	if (!model)
		return err = "cannot deserialize state into uninitialized instance", false;
	StateReader r{ data, size, 0, false };
	const uint32_t magic = r.U32();
	const uint32_t ver = r.U32();
	if (r.bad || magic != kStateMagic || ver != kStateVersion)
		return err = "invalid DfoModelInstance state header", false;

	const int32_t var = r.I32();
	const uint32_t subCount = r.U32();
	if (r.bad || subCount > dfo_df3::kMaxSubtreeNodes || subCount != subtreeFlags.size() || !r.Has(subCount))
		return err = "DfoModelInstance state subtree count mismatch", false;
	if (var < -1 || (var >= 0 && (size_t)var >= model->ext.variants.variants.size()))
		return err = "DfoModelInstance state variant index out of range", false;

	std::vector<uint8_t> newSub(subCount);
	for (uint32_t i = 0; i < subCount; ++i)
	{
		const uint8_t fl = r.p[r.at++];
		if ((fl & ~dfo_df3::kSubtKnownFlags) != 0)
			return err = "DfoModelInstance state carries unknown subtree flag bits", false;
		newSub[i] = fl;
	}

	const uint32_t ovCount = r.U32();
	if (r.bad || ovCount > DF2DFO_MAX_NODES)
		return err = "DfoModelInstance state angle override count out of range", false;
	std::vector<BoneAngleOverride> newOv(ovCount);
	const int32_t numBones = (int32_t)model->skeleton.BoneCount();
	for (uint32_t i = 0; i < ovCount; ++i)
	{
		newOv[i].bone = r.I32();
		newOv[i].flags = r.U32();
		for (int k = 0; k < 4; ++k)
			newOv[i].q[k] = r.F32();
		if (r.bad || newOv[i].bone < 0 || newOv[i].bone >= numBones)
			return err = "DfoModelInstance state bone override out of range", false;
		for (int k = 0; k < 4; ++k)
		{
			if (!std::isfinite(newOv[i].q[k]))
				return err = "DfoModelInstance state bone quaternion non-finite", false;
		}
	}
	if (r.bad || r.at != r.n)
		return err = "DfoModelInstance state truncated or has trailing bytes", false;

	activeVariant = var;
	subtreeFlags.swap(newSub);
	angleOverrides.swap(newOv);
	poseDirty = true;
	return true;
}

// ---------------------------------------------------------------------------
// DfoInstanceList (G2-02)

int DfoInstanceList::AddModel(std::shared_ptr<const DfoModel> model)
{
	if (!model)
		return -1; // G2-02: never leave an empty slot on failure
	auto inst = std::make_unique<DfoModelInstance>();
	if (!inst->Init(std::move(model)))
		return -1;
	for (size_t i = 0; i < slots_.size(); ++i)
	{
		if (!slots_[i])
		{
			slots_[i] = std::move(inst);
			return (int)i;
		}
	}
	slots_.push_back(std::move(inst));
	return (int)slots_.size() - 1;
}

bool DfoInstanceList::RemoveModel(int slot)
{
	if (slot < 0 || (size_t)slot >= slots_.size() || !slots_[(size_t)slot])
		return false;
	slots_[(size_t)slot].reset();
	while (!slots_.empty() && !slots_.back())
		slots_.pop_back();
	return true;
}

void DfoInstanceList::Clear()
{
	slots_.clear();
}

bool DfoInstanceList::IsValid(int slot) const
{
	return slot >= 0 && (size_t)slot < slots_.size() && slots_[(size_t)slot] != nullptr;
}

DfoModelInstance* DfoInstanceList::Get(int slot)
{
	return IsValid(slot) ? slots_[(size_t)slot].get() : nullptr;
}

const DfoModelInstance* DfoInstanceList::Get(int slot) const
{
	return IsValid(slot) ? slots_[(size_t)slot].get() : nullptr;
}

void G2BoneAnglesToQuat(const float angles[3], BoneOrient up, BoneOrient left, BoneOrient forward,
						bool premultOrPostmult, float outQ[4])
{
	if (!angles)
	{
		outQ[0] = outQ[1] = outQ[2] = 0.0f;
		outQ[3] = 1.0f;
		return;
	}

	float rot[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };

	if (premultOrPostmult)
	{
		// Exact Ghoul2 G2_Generate_Matrix mapping for BONE_ANGLES_PREMULT | BONE_ANGLES_POSTMULT.
		float newAngles[3] = { 0.0f, 0.0f, 0.0f };
		switch (up)
		{
		case BoneOrient::NegX: newAngles[1] = angles[2] + 180.0f; break;
		case BoneOrient::PosX: newAngles[1] = angles[2]; break;
		case BoneOrient::NegY: newAngles[1] = angles[0]; break;
		case BoneOrient::PosY: newAngles[1] = angles[0]; break;
		case BoneOrient::NegZ: newAngles[1] = angles[1] + 180.0f; break;
		case BoneOrient::PosZ: newAngles[1] = angles[1]; break;
		default: break;
		}
		switch (left)
		{
		case BoneOrient::NegX: newAngles[0] = angles[2]; break;
		case BoneOrient::PosX: newAngles[0] = angles[2] + 180.0f; break;
		case BoneOrient::NegY: newAngles[0] = angles[0]; break;
		case BoneOrient::PosY: newAngles[0] = angles[0] + 180.0f; break;
		case BoneOrient::NegZ: newAngles[0] = angles[1]; break;
		case BoneOrient::PosZ: newAngles[0] = angles[1]; break;
		default: break;
		}
		switch (forward)
		{
		case BoneOrient::NegX: newAngles[2] = angles[2]; break;
		case BoneOrient::PosX: newAngles[2] = angles[2]; break;
		case BoneOrient::NegY: newAngles[2] = angles[0]; break;
		case BoneOrient::PosY: newAngles[2] = angles[0] + 180.0f; break;
		case BoneOrient::NegZ: newAngles[2] = angles[1]; break;
		case BoneOrient::PosZ: newAngles[2] = angles[1] + 180.0f; break;
		default: break;
		}
		AnglesToRot3x3(newAngles, rot);
	}
	else
	{
		// Exact Ghoul2 G2_Generate_Matrix mapping for BONE_ANGLES_REPLACE.
		float newAngles[3] = { angles[0], angles[1], angles[2] };
		if (left == BoneOrient::PosY)
			newAngles[0] += 180.0f;

		float temp[3][3];
		AnglesToRot3x3(newAngles, temp);

		float perm[3][3] = { { 0, 0, 0 }, { 0, 0, 0 }, { 0, 0, 0 } };
		switch (forward)
		{
		case BoneOrient::NegX: perm[0][0] = -1.0f; break;
		case BoneOrient::PosX: perm[0][0] = 1.0f; break;
		case BoneOrient::NegY: perm[1][0] = -1.0f; break;
		case BoneOrient::PosY: perm[1][0] = 1.0f; break;
		case BoneOrient::NegZ: perm[2][0] = -1.0f; break;
		case BoneOrient::PosZ: perm[2][0] = 1.0f; break;
		default: perm[0][0] = 1.0f; break;
		}
		switch (left)
		{
		case BoneOrient::NegX: perm[0][1] = -1.0f; break;
		case BoneOrient::PosX: perm[0][1] = 1.0f; break;
		case BoneOrient::NegY: perm[1][1] = -1.0f; break;
		case BoneOrient::PosY: perm[1][1] = 1.0f; break;
		case BoneOrient::NegZ: perm[2][1] = -1.0f; break;
		case BoneOrient::PosZ: perm[2][1] = 1.0f; break;
		default: perm[1][1] = 1.0f; break;
		}
		switch (up)
		{
		case BoneOrient::NegX: perm[0][2] = -1.0f; break;
		case BoneOrient::PosX: perm[0][2] = 1.0f; break;
		case BoneOrient::NegY: perm[1][2] = -1.0f; break;
		case BoneOrient::PosY: perm[1][2] = 1.0f; break;
		case BoneOrient::NegZ: perm[2][2] = -1.0f; break;
		case BoneOrient::PosZ: perm[2][2] = 1.0f; break;
		default: perm[2][2] = 1.0f; break;
		}
		for (int r = 0; r < 3; ++r)
		{
			for (int c = 0; c < 3; ++c)
				rot[r][c] = temp[r][0] * perm[0][c] + temp[r][1] * perm[1][c] + temp[r][2] * perm[2][c];
		}
	}

	float g2Q[4];
	Mat3x3ToQuat(rot, g2Q);
	// Migrated Ghoul2 skeletons are conjugated from G2 (-Y fwd, +X left, +Z up)
	// through glTF into DF3 (+X fwd, +Y left, +Z up): P = +90 deg around +Z,
	// mapping v_df3 = (-v_y, +v_x, +v_z). Conjugate the bone-space rotation by P
	// so POSTMULT/PREMULT/REPLACE act along the exact DF3 bone axes.
	outQ[0] = -g2Q[1];
	outQ[1] = g2Q[0];
	outQ[2] = g2Q[2];
	outQ[3] = g2Q[3];
}

} // namespace dfo_rt
