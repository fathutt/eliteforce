/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFO_ANIM_H
#define DF3_ASSET_DFO_ANIM_H

// Standalone named skeletons, clips addressed by bone name, and dt-compensated
// pose crossfading (1 - exp(-k * dt)) for DF3 .dfo 2.0 (MDL-06 / ANI-02).
//
// Zero engine or renderer dependencies: shared by runtime engine pose
// evaluation (G2-03: engine computes bones, renderer receives final matrices),
// ROFF playback, and headless C++ unit tests.

#include "dfo.h"
#include "dfo_df3.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace dfo_anim
{

// Row-major 3x4 affine matrix (rows 0..2, 4 floats per row; matches mdxaBone_t).
struct Mat3x4
{
	float m[12] = {
		1.0f, 0.0f, 0.0f, 0.0f,
		0.0f, 1.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 1.0f, 0.0f,
	};
};

// Local bone transform (translation in DF3 units, unit quaternion xyzw, uniform scale).
struct BonePose
{
	float t[3] = { 0.0f, 0.0f, 0.0f };
	float q[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	float s = 1.0f;
};

// Standalone named skeleton resource (shared by many models and clips).
struct Skeleton
{
	std::string name;
	float globalScale = 1.0f;
	std::vector<Df2DfoNode> nodes;
	std::vector<float> restScales;          // nodes.size(), uniform rest scale per bone
	std::vector<float> inverseBindMatrices; // empty or 16 * nodes.size() column-major IBMs
	std::vector<int> topoOrder;             // parent-before-child evaluation order

	// Exact bone lookup first, with case-insensitive fallback. Returns -1 if absent.
	int FindBone(const char* boneName) const;
	size_t BoneCount() const { return nodes.size(); }

	// Build a Skeleton from a parsed model or clip .dfo + DF3 extension.
	static bool FromDfo(const Df2Dfo& dfo, const dfo_df3::Extension& ext, Skeleton& out, std::string& err);

private:
	std::unordered_map<std::string, int> exactIndex_;
	std::unordered_map<std::string, int> lowerIndex_;
	void RebuildIndex();
};

// Standalone clip resource: tracks carry bone names (via sourceNodes) so any
// clip binds onto any skeleton by bone name, never by raw bone index.
struct Clip
{
	std::string name;
	std::string skeletonName; // optional hint from SKEL chunk
	float fps = 20.0f;
	float duration = 0.0f; // seconds
	uint32_t frames = 0;
	int32_t loopFrame = -1;
	uint32_t flags = 0; // dfo_df3::kClipLoop / kClipBackwards / kClipRoff

	std::vector<Df2DfoNode> sourceNodes;
	std::vector<float> sourceRestScales; // sourceNodes.size(), default 1.0f
	std::vector<Df2DfoTrack> tracks;
	std::vector<Df2DfoMarker> markers;
	std::vector<dfo_df3::ClipNote> notes;
	float totalDelta[3] = { 0.0f, 0.0f, 0.0f };
	bool hasTotalDelta = false;
	std::vector<dfo_df3::ClipFrameMeta> frameMeta;

	bool IsLooping() const { return (flags & dfo_df3::kClipLoop) != 0 || loopFrame >= 0; }
	bool IsBackwards() const { return (flags & dfo_df3::kClipBackwards) != 0; }
	bool IsRoff() const { return (flags & dfo_df3::kClipRoff) != 0; }

	// Loop restart time in seconds (0 if loopFrame <= 0).
	float LoopStartTime() const;

	static bool FromDfo(const Df2Dfo& dfo, const dfo_df3::Extension& ext, Clip& out, std::string& err);
	static bool FromBytes(const uint8_t* data, size_t size, Clip& out, std::vector<std::string>& warnings,
						  std::string& err, const char* sourceName = nullptr);
};

// Precomputed binding of a Clip's tracks to a target Skeleton by bone name.
struct ClipBinding
{
	std::vector<int> trackToBone; // track index -> Skeleton bone index, or -1 if unmapped
	size_t matchedBones = 0;
	size_t unmatchedTracks = 0;

	static ClipBinding Bind(const Clip& clip, const Skeleton& skel);
};

// Wrap or clamp playback time according to clip duration & loopFrame.
float WrapClipTime(const Clip& clip, float timeSec, bool loop);

// Initialize a local pose buffer to the skeleton's rest pose.
void FillRestPose(const Skeleton& skel, std::vector<BonePose>& outLocal);

// Sample a clip into `outLocal` (sized to skel.BoneCount()).
// Bones not driven by the clip keep their existing values in `outLocal` (rest
// pose when initialized via FillRestPose). Optional `boneMask` (0/1 per bone)
// restricts writes to masked bones (for upper/lower body layering).
void SampleClip(const Clip& clip,
				const ClipBinding& binding,
				const Skeleton& skel,
				float timeSec,
				std::vector<BonePose>& outLocal,
				bool loop = false,
				const std::vector<uint8_t>* boneMask = nullptr);

// Collect clip markers and DF3C timed notes triggered on (prevTimeSec, curTimeSec].
// Pass prevTimeSec < 0 on the first tick so t == 0 events fire once.
void CollectEvents(const Clip& clip,
				   float prevTimeSec,
				   float curTimeSec,
				   bool wrapped,
				   std::vector<const Df2DfoMarker*>& outMarkers,
				   std::vector<const dfo_df3::ClipNote*>& outNotes);

// Frame-rate independent exponential smoothing factor: 1 - exp(-k * dt).
// k <= 0 snaps immediately (returns 1.0f); dt <= 0 returns 0.0f.
float BlendAlpha(float rateK, float dtSec);

// Interpolate a single BonePose (linear T/S, shortest-arc slerp Q).
void BlendBonePose(const BonePose& from, const BonePose& to, float alpha, BonePose& out);

// Blend two full poses with factor `alpha` in [0, 1], optionally masked per bone.
void BlendPoses(const std::vector<BonePose>& from,
				const std::vector<BonePose>& to,
				float alpha,
				std::vector<BonePose>& out,
				const std::vector<uint8_t>* boneMask = nullptr);

// Stateful dt-compensated pose crossfader: Step(target, dt) moves current pose
// toward target by 1 - exp(-rateK * dt), invariant to frame-step subdivision.
struct PoseBlender
{
	std::vector<BonePose> current;
	float rateK = 15.0f;

	void Reset(const std::vector<BonePose>& pose) { current = pose; }
	void Step(const std::vector<BonePose>& target, float dtSec, const std::vector<uint8_t>* boneMask = nullptr);
};

// Build parent-to-child world matrices in topological order.
void ComputeWorldMatrices(const Skeleton& skel,
						  const std::vector<BonePose>& localPoses,
						  std::vector<Mat3x4>& outWorld);

// Multiply worldMatrices[j] * inverseBindMatrices[j] to produce final skinning
// matrices for the renderer (G2-03). Identity in rest pose.
void ComputeSkinMatrices(const Skeleton& skel,
						 const std::vector<Mat3x4>& worldMatrices,
						 std::vector<Mat3x4>& outSkin);

// Evaluate a PNTS attachment socket in model space from the current world pose.
void EvaluatePoint(const Df2DfoPoint& pt, const std::vector<Mat3x4>& worldMatrices, Mat3x4& outWorld);

// Simple named resource caches (case-insensitive keys, zero engine dependency).
class SkeletonCache
{
public:
	std::shared_ptr<const Skeleton> Find(const std::string& key) const;
	std::shared_ptr<const Skeleton> Store(const std::string& key, Skeleton skel);
	void Clear();
	size_t Size() const { return items_.size(); }

private:
	std::unordered_map<std::string, std::shared_ptr<const Skeleton>> items_;
};

class ClipCache
{
public:
	std::shared_ptr<const Clip> Find(const std::string& key) const;
	std::shared_ptr<const Clip> Store(const std::string& key, Clip clip);
	void Clear();
	size_t Size() const { return items_.size(); }

private:
	std::unordered_map<std::string, std::shared_ptr<const Clip>> items_;
};

} // namespace dfo_anim

#endif // DF3_ASSET_DFO_ANIM_H
