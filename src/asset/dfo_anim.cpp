/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfo_anim.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace dfo_anim
{

namespace
{

std::string LowerKey(const std::string& s)
{
	std::string out;
	out.reserve(s.size());
	for (unsigned char c : s)
		out.push_back(c == '\\' ? '/' : (char)std::tolower(c));
	return out;
}

void NormalizeQuat(float q[4])
{
	const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
	if (len > 1e-8f)
	{
		const float inv = 1.0f / len;
		q[0] *= inv;
		q[1] *= inv;
		q[2] *= inv;
		q[3] *= inv;
	}
	else
	{
		q[0] = 0.0f;
		q[1] = 0.0f;
		q[2] = 0.0f;
		q[3] = 1.0f;
	}
}

void SlerpQuat(const float a[4], const float bIn[4], float alpha, float out[4])
{
	float b[4] = { bIn[0], bIn[1], bIn[2], bIn[3] };
	float dot = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
	if (dot < 0.0f)
	{
		dot = -dot;
		b[0] = -b[0];
		b[1] = -b[1];
		b[2] = -b[2];
		b[3] = -b[3];
	}
	if (dot > 0.9995f)
	{
		for (int i = 0; i < 4; ++i)
			out[i] = a[i] + (b[i] - a[i]) * alpha;
		NormalizeQuat(out);
		return;
	}
	const float clamped = std::clamp(dot, -1.0f, 1.0f);
	const float theta = std::acos(clamped);
	const float sinTheta = std::sin(theta);
	const float wa = std::sin((1.0f - alpha) * theta) / sinTheta;
	const float wb = std::sin(alpha * theta) / sinTheta;
	for (int i = 0; i < 4; ++i)
		out[i] = wa * a[i] + wb * b[i];
	NormalizeQuat(out);
}

Mat3x4 MatFromTRS(const float t[3], const float q[4], float s)
{
	const float x = q[0], y = q[1], z = q[2], w = q[3];
	const float r00 = 1.0f - 2.0f * (y * y + z * z);
	const float r01 = 2.0f * (x * y - z * w);
	const float r02 = 2.0f * (x * z + y * w);
	const float r10 = 2.0f * (x * y + z * w);
	const float r11 = 1.0f - 2.0f * (x * x + z * z);
	const float r12 = 2.0f * (y * z - x * w);
	const float r20 = 2.0f * (x * z - y * w);
	const float r21 = 2.0f * (y * z + x * w);
	const float r22 = 1.0f - 2.0f * (x * x + y * y);

	Mat3x4 out;
	out.m[0] = r00 * s;
	out.m[1] = r01 * s;
	out.m[2] = r02 * s;
	out.m[3] = t[0];
	out.m[4] = r10 * s;
	out.m[5] = r11 * s;
	out.m[6] = r12 * s;
	out.m[7] = t[1];
	out.m[8] = r20 * s;
	out.m[9] = r21 * s;
	out.m[10] = r22 * s;
	out.m[11] = t[2];
	return out;
}

Mat3x4 MulMat3x4(const Mat3x4& a, const Mat3x4& b)
{
	Mat3x4 r;
	for (int row = 0; row < 3; ++row)
	{
		const float a0 = a.m[row * 4 + 0];
		const float a1 = a.m[row * 4 + 1];
		const float a2 = a.m[row * 4 + 2];
		const float a3 = a.m[row * 4 + 3];
		r.m[row * 4 + 0] = a0 * b.m[0] + a1 * b.m[4] + a2 * b.m[8];
		r.m[row * 4 + 1] = a0 * b.m[1] + a1 * b.m[5] + a2 * b.m[9];
		r.m[row * 4 + 2] = a0 * b.m[2] + a1 * b.m[6] + a2 * b.m[10];
		r.m[row * 4 + 3] = a0 * b.m[3] + a1 * b.m[7] + a2 * b.m[11] + a3;
	}
	return r;
}

// Multiply row-major 3x4 `a` by column-major 4x4 `colMaj4x4`.
Mat3x4 MulMat3x4ByColMajor4x4(const Mat3x4& a, const float* b)
{
	Mat3x4 r;
	for (int row = 0; row < 3; ++row)
	{
		const float a0 = a.m[row * 4 + 0];
		const float a1 = a.m[row * 4 + 1];
		const float a2 = a.m[row * 4 + 2];
		const float a3 = a.m[row * 4 + 3];
		// b[col * 4 + k]
		r.m[row * 4 + 0] = a0 * b[0] + a1 * b[1] + a2 * b[2];
		r.m[row * 4 + 1] = a0 * b[4] + a1 * b[5] + a2 * b[6];
		r.m[row * 4 + 2] = a0 * b[8] + a1 * b[9] + a2 * b[10];
		r.m[row * 4 + 3] = a0 * b[12] + a1 * b[13] + a2 * b[14] + a3;
	}
	return r;
}

bool BuildTopoOrder(const std::vector<Df2DfoNode>& nodes, std::vector<int>& outOrder, std::string& err)
{
	const size_t n = nodes.size();
	outOrder.clear();
	outOrder.reserve(n);
	std::vector<uint8_t> state(n, 0); // 0=unvisited, 1=visiting, 2=done

	for (size_t i = 0; i < n; ++i)
	{
		if (state[i] == 2)
			continue;
		std::vector<int> chain;
		int cur = (int)i;
		while (cur >= 0)
		{
			if (cur >= (int)n)
				return err = "skeleton node parent out of range", false;
			if (state[(size_t)cur] == 1)
				return err = "skeleton hierarchy contains a cycle", false;
			if (state[(size_t)cur] == 2)
				break;
			state[(size_t)cur] = 1;
			chain.push_back(cur);
			cur = nodes[(size_t)cur].parent;
		}
		for (auto it = chain.rbegin(); it != chain.rend(); ++it)
		{
			state[(size_t)*it] = 2;
			outOrder.push_back(*it);
		}
	}
	return true;
}

bool EventInWindow(float evTime, float prevT, float curT, bool wrapped, float loopStart = 0.0f)
{
	if (!wrapped)
	{
		if (prevT < 0.0f)
			return evTime >= 0.0f && evTime <= curT + 1e-6f;
		return evTime > prevT + 1e-6f && evTime <= curT + 1e-6f;
	}
	// Wrapped across loop boundary: (prevT, +inf) U [loopStart, curT].
	const float minLoopT = (loopStart > 0.0f) ? (loopStart - 1e-6f) : 0.0f;
	return (evTime > prevT + 1e-6f) || (evTime >= minLoopT && evTime <= curT + 1e-6f);
}

} // namespace

// ---------------------------------------------------------------------------
// Skeleton

void Skeleton::RebuildIndex()
{
	exactIndex_.clear();
	lowerIndex_.clear();
	exactIndex_.reserve(nodes.size());
	lowerIndex_.reserve(nodes.size());
	for (size_t i = 0; i < nodes.size(); ++i)
	{
		exactIndex_.emplace(nodes[i].name, (int)i);
		lowerIndex_.emplace(LowerKey(nodes[i].name), (int)i);
	}
}

int Skeleton::FindBone(const char* boneName) const
{
	if (!boneName || !*boneName)
		return -1;
	const std::string key(boneName);
	auto it = exactIndex_.find(key);
	if (it != exactIndex_.end())
		return it->second;
	auto lit = lowerIndex_.find(LowerKey(key));
	if (lit != lowerIndex_.end())
		return lit->second;
	return -1;
}

bool Skeleton::FromDfo(const Df2Dfo& dfo, const dfo_df3::Extension& ext, Skeleton& out, std::string& err)
{
	out = Skeleton{};
	out.name = !ext.skeleton.name.empty() ? ext.skeleton.name : (dfo.nodes.empty() ? std::string() : dfo.nodes[0].name);
	out.globalScale = (ext.skeleton.scale > 0.0f) ? ext.skeleton.scale : 1.0f;
	out.nodes = dfo.nodes;
	if (!ext.skeleton.nodeScales.empty())
	{
		if (ext.skeleton.nodeScales.size() != dfo.nodes.size())
			return err = "SKEL nodeScales length disagrees with NODE count", false;
		out.restScales = ext.skeleton.nodeScales;
	}
	else
	{
		out.restScales.assign(dfo.nodes.size(), 1.0f);
	}
	if (!ext.skin.inverseBindMatrices.empty())
	{
		if (ext.skin.inverseBindMatrices.size() != dfo.nodes.size() * 16)
			return err = "SKIN inverseBindMatrices length disagrees with NODE count", false;
		out.inverseBindMatrices = ext.skin.inverseBindMatrices;
	}
	if (!BuildTopoOrder(out.nodes, out.topoOrder, err))
		return false;
	out.RebuildIndex();
	return true;
}

// ---------------------------------------------------------------------------
// Clip

float Clip::LoopStartTime() const
{
	if (loopFrame <= 0 || fps <= 0.0f)
		return 0.0f;
	const float t = (float)loopFrame / fps;
	return (duration > 0.0f && t < duration) ? t : 0.0f;
}

bool Clip::FromDfo(const Df2Dfo& dfo, const dfo_df3::Extension& ext, Clip& out, std::string& err)
{
	if (!dfo.bClip)
		return err = "expected a clip .dfo, got a model .dfo", false;
	out = Clip{};
	out.name = dfo.clip.name;
	out.skeletonName = ext.skeleton.name;
	out.fps = (dfo.clip.fps > 0.0f) ? dfo.clip.fps : 20.0f;
	out.frames = dfo.clip.frames;
	out.loopFrame = ext.clipMeta.loopFrame;
	out.flags = ext.clipMeta.flags;
	out.sourceNodes = dfo.nodes;
	if (!ext.skeleton.nodeScales.empty() && ext.skeleton.nodeScales.size() == dfo.nodes.size())
		out.sourceRestScales = ext.skeleton.nodeScales;
	else
		out.sourceRestScales.assign(dfo.nodes.size(), 1.0f);
	out.tracks = dfo.clip.tracks;
	out.markers = dfo.clip.markers;
	out.notes = ext.clipMeta.notes;
	out.totalDelta[0] = ext.clipMeta.totalDelta[0];
	out.totalDelta[1] = ext.clipMeta.totalDelta[1];
	out.totalDelta[2] = ext.clipMeta.totalDelta[2];
	out.hasTotalDelta = ext.clipMeta.hasTotalDelta;
	out.frameMeta = ext.clipMeta.frameMeta;

	float maxTime = 0.0f;
	for (const Df2DfoTrack& tr : out.tracks)
	{
		if (!tr.times.empty() && tr.times.back() > maxTime)
			maxTime = tr.times.back();
	}
	if (maxTime <= 0.0f && out.frames > 1 && out.fps > 0.0f)
		maxTime = (float)(out.frames - 1) / out.fps;
	out.duration = maxTime;
	return true;
}

bool Clip::FromBytes(const uint8_t* data, size_t size, Clip& out, std::vector<std::string>& warnings, std::string& err,
					 const char* sourceName)
{
	Df2Dfo dfo;
	dfo_df3::Extension ext;
	if (!dfo_df3::Read(data, size, dfo, ext, warnings, err, sourceName))
		return false;
	return FromDfo(dfo, ext, out, err);
}

// ---------------------------------------------------------------------------
// ClipBinding (strictly by bone name!)

ClipBinding ClipBinding::Bind(const Clip& clip, const Skeleton& skel)
{
	ClipBinding b;
	b.trackToBone.assign(clip.tracks.size(), -1);
	for (size_t i = 0; i < clip.tracks.size(); ++i)
	{
		const int srcNode = clip.tracks[i].node;
		if (srcNode < 0 || (size_t)srcNode >= clip.sourceNodes.size())
		{
			++b.unmatchedTracks;
			continue;
		}
		const int dstBone = skel.FindBone(clip.sourceNodes[(size_t)srcNode].name.c_str());
		b.trackToBone[i] = dstBone;
		if (dstBone >= 0)
			++b.matchedBones;
		else
			++b.unmatchedTracks;
	}
	return b;
}

// ---------------------------------------------------------------------------
// Sampling, Events & dt-Compensated Blending

float WrapClipTime(const Clip& clip, float timeSec, bool loop)
{
	if (clip.duration <= 0.0f)
		return 0.0f;
	if (timeSec <= 0.0f)
		return 0.0f;
	if (!loop)
		return std::min(timeSec, clip.duration);

	const float loopStart = clip.LoopStartTime();
	if (timeSec <= clip.duration)
		return timeSec;
	const float span = clip.duration - loopStart;
	if (span <= 1e-6f)
		return loopStart;
	return loopStart + std::fmod(timeSec - loopStart, span);
}

void FillRestPose(const Skeleton& skel, std::vector<BonePose>& outLocal)
{
	const size_t n = skel.nodes.size();
	outLocal.resize(n);
	for (size_t i = 0; i < n; ++i)
	{
		for (int a = 0; a < 3; ++a)
			outLocal[i].t[a] = skel.nodes[i].t[a];
		for (int a = 0; a < 4; ++a)
			outLocal[i].q[a] = skel.nodes[i].q[a];
		NormalizeQuat(outLocal[i].q);
		outLocal[i].s = (i < skel.restScales.size()) ? skel.restScales[i] : 1.0f;
	}
}

void SampleClip(const Clip& clip,
				const ClipBinding& binding,
				const Skeleton& skel,
				float timeSec,
				std::vector<BonePose>& outLocal,
				bool loop,
				const std::vector<uint8_t>* boneMask)
{
	if (outLocal.size() != skel.nodes.size())
		FillRestPose(skel, outLocal);

	const float frameDur = (clip.fps > 1e-4f) ? (1.0f / clip.fps) : 0.0f;
	const float loopStart = clip.LoopStartTime();
	bool inWrapSeam = false;
	float wrapFrac = 0.0f;
	float tEval = 0.0f;
	if (loop && clip.duration > 0.0f && frameDur > 0.0f && timeSec > clip.duration)
	{
		const float loopSpan = (clip.duration - loopStart) + frameDur;
		const float tMod = (loopSpan > 1e-6f) ? (loopStart + std::fmod(timeSec - loopStart, loopSpan)) : loopStart;
		if (tMod > clip.duration)
		{
			inWrapSeam = true;
			wrapFrac = std::clamp((tMod - clip.duration) / frameDur, 0.0f, 1.0f);
			tEval = clip.duration;
		}
		else
		{
			tEval = tMod;
		}
	}
	else
	{
		tEval = WrapClipTime(clip, timeSec, loop);
	}
	const size_t nTracks = std::min(clip.tracks.size(), binding.trackToBone.size());

	for (size_t ti = 0; ti < nTracks; ++ti)
	{
		const int bone = binding.trackToBone[ti];
		if (bone < 0 || (size_t)bone >= outLocal.size())
			continue;
		if (boneMask && (size_t)bone < boneMask->size() && (*boneMask)[(size_t)bone] == 0)
			continue;

		const Df2DfoTrack& tr = clip.tracks[ti];
		const size_t nk = tr.times.size();
		if (nk == 0)
			continue;

		BonePose& dst = outLocal[(size_t)bone];
		const int srcNode = tr.node;
		const Df2DfoNode& srcRest = clip.sourceNodes[(size_t)srcNode];

		// Find keyframe bracket [lo, hi] and local interpolation factor `f`.
		size_t lo = 0;
		size_t hi = 0;
		float f = 0.0f;
		if (nk == 1)
		{
			lo = hi = 0;
		}
		else if (inWrapSeam)
		{
			lo = nk - 1;
			if (loopStart <= tr.times.front())
			{
				hi = 0;
			}
			else
			{
				auto it = std::lower_bound(tr.times.begin(), tr.times.end(), loopStart);
				hi = (it == tr.times.end()) ? 0 : (size_t)(it - tr.times.begin());
			}
			f = wrapFrac;
		}
		else if (tEval <= tr.times.front())
		{
			lo = hi = 0;
		}
		else if (tEval >= tr.times.back())
		{
			lo = hi = nk - 1;
		}
		else
		{
			auto it = std::upper_bound(tr.times.begin(), tr.times.end(), tEval);
			hi = (size_t)(it - tr.times.begin());
			lo = hi - 1;
			const float dt = tr.times[hi] - tr.times[lo];
			f = (dt > 1e-7f) ? (tEval - tr.times[lo]) / dt : 0.0f;
		}

		// Translation: empty track.t means the source node's rest translation holds.
		if (!tr.t.empty())
		{
			for (int a = 0; a < 3; ++a)
				dst.t[a] = tr.t[lo * 3 + (size_t)a] + (tr.t[hi * 3 + (size_t)a] - tr.t[lo * 3 + (size_t)a]) * f;
		}
		else
		{
			for (int a = 0; a < 3; ++a)
				dst.t[a] = srcRest.t[a];
		}

		// Rotation: shortest-arc slerp.
		if (lo == hi || f <= 1e-7f)
		{
			for (int a = 0; a < 4; ++a)
				dst.q[a] = tr.q[lo * 4 + (size_t)a];
			NormalizeQuat(dst.q);
		}
		else
		{
			SlerpQuat(&tr.q[lo * 4], &tr.q[hi * 4], f, dst.q);
		}

		// Scale: empty track.scales means scale 1.0f (or target rest scale when source has none).
		if (!tr.scales.empty())
		{
			dst.s = tr.scales[lo] + (tr.scales[hi] - tr.scales[lo]) * f;
		}
		else
		{
			dst.s = 1.0f;
		}
	}
}

void CollectEvents(const Clip& clip,
				   float prevTimeSec,
				   float curTimeSec,
				   bool wrapped,
				   std::vector<const Df2DfoMarker*>& outMarkers,
				   std::vector<const dfo_df3::ClipNote*>& outNotes)
{
	outMarkers.clear();
	outNotes.clear();
	const float loopStart = clip.LoopStartTime();
	for (const Df2DfoMarker& m : clip.markers)
	{
		if (EventInWindow(m.time, prevTimeSec, curTimeSec, wrapped, loopStart))
			outMarkers.push_back(&m);
	}
	for (const dfo_df3::ClipNote& n : clip.notes)
	{
		if (EventInWindow(n.time, prevTimeSec, curTimeSec, wrapped, loopStart))
			outNotes.push_back(&n);
	}
}

float BlendAlpha(float rateK, float dtSec)
{
	if (dtSec <= 0.0f)
		return 0.0f;
	if (rateK <= 0.0f)
		return 1.0f;
	const float a = 1.0f - std::exp(-rateK * dtSec);
	return std::clamp(a, 0.0f, 1.0f);
}

void BlendBonePose(const BonePose& from, const BonePose& to, float alpha, BonePose& out)
{
	const float a = std::clamp(alpha, 0.0f, 1.0f);
	if (a <= 0.0f)
	{
		out = from;
		return;
	}
	if (a >= 1.0f)
	{
		out = to;
		return;
	}
	for (int i = 0; i < 3; ++i)
		out.t[i] = from.t[i] + (to.t[i] - from.t[i]) * a;
	SlerpQuat(from.q, to.q, a, out.q);
	out.s = from.s + (to.s - from.s) * a;
}

void BlendPoses(const std::vector<BonePose>& from,
				const std::vector<BonePose>& to,
				float alpha,
				std::vector<BonePose>& out,
				const std::vector<uint8_t>* boneMask)
{
	const size_t n = std::min(from.size(), to.size());
	const bool preSized = (out.size() == n);
	if (!preSized)
		out.resize(n);
	for (size_t i = 0; i < n; ++i)
	{
		if (boneMask && i < boneMask->size() && (*boneMask)[i] == 0)
		{
			if (!preSized)
				out[i] = from[i];
			continue;
		}
		BlendBonePose(from[i], to[i], alpha, out[i]);
	}
}

void PoseBlender::Step(const std::vector<BonePose>& target, float dtSec, const std::vector<uint8_t>* boneMask)
{
	if (current.size() != target.size())
	{
		current = target;
		return;
	}
	const float alpha = BlendAlpha(rateK, dtSec);
	BlendPoses(current, target, alpha, current, boneMask);
}

// ---------------------------------------------------------------------------
// World / Skinning / Attachment Point Evaluation

void ComputeWorldMatrices(const Skeleton& skel,
						  const std::vector<BonePose>& localPoses,
						  std::vector<Mat3x4>& outWorld)
{
	const size_t n = skel.nodes.size();
	outWorld.resize(n);
	for (int idx : skel.topoOrder)
	{
		const size_t i = (size_t)idx;
		const BonePose& bp = (i < localPoses.size()) ? localPoses[i] : BonePose{};
		const Mat3x4 local = MatFromTRS(bp.t, bp.q, bp.s);
		const int p = skel.nodes[i].parent;
		if (p >= 0 && (size_t)p < n)
			outWorld[i] = MulMat3x4(outWorld[(size_t)p], local);
		else
			outWorld[i] = local;
	}
}

void ComputeSkinMatrices(const Skeleton& skel,
						 const std::vector<Mat3x4>& worldMatrices,
						 std::vector<Mat3x4>& outSkin)
{
	const size_t n = skel.nodes.size();
	outSkin.resize(n);
	const bool hasIbm = (skel.inverseBindMatrices.size() == n * 16);
	for (size_t i = 0; i < n; ++i)
	{
		const Mat3x4& w = (i < worldMatrices.size()) ? worldMatrices[i] : Mat3x4{};
		if (hasIbm)
			outSkin[i] = MulMat3x4ByColMajor4x4(w, &skel.inverseBindMatrices[i * 16]);
		else
			outSkin[i] = w;
	}
}

void EvaluatePoint(const Df2DfoPoint& pt, const std::vector<Mat3x4>& worldMatrices, Mat3x4& outWorld)
{
	const Mat3x4 local = MatFromTRS(pt.t, pt.q, 1.0f);
	if (pt.node >= 0 && (size_t)pt.node < worldMatrices.size())
		outWorld = MulMat3x4(worldMatrices[(size_t)pt.node], local);
	else
		outWorld = local;
}

// ---------------------------------------------------------------------------
// Caches

std::shared_ptr<const Skeleton> SkeletonCache::Find(const std::string& key) const
{
	auto it = items_.find(LowerKey(key));
	return (it != items_.end()) ? it->second : nullptr;
}

std::shared_ptr<const Skeleton> SkeletonCache::Store(const std::string& key, Skeleton skel)
{
	auto ptr = std::make_shared<const Skeleton>(std::move(skel));
	items_[LowerKey(key)] = ptr;
	return ptr;
}

void SkeletonCache::Clear()
{
	items_.clear();
}

std::shared_ptr<const Clip> ClipCache::Find(const std::string& key) const
{
	auto it = items_.find(LowerKey(key));
	return (it != items_.end()) ? it->second : nullptr;
}

std::shared_ptr<const Clip> ClipCache::Store(const std::string& key, Clip clip)
{
	auto ptr = std::make_shared<const Clip>(std::move(clip));
	items_[LowerKey(key)] = ptr;
	return ptr;
}

void ClipCache::Clear()
{
	items_.clear();
}

} // namespace dfo_anim
