/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFO_RUNTIME_H
#define DF3_ASSET_DFO_RUNTIME_H

// Engine-side .dfo 2.0 model runtime (MDL-05 core):
//   - G2-03: Engine evaluates skeleton pose & caches bone/skin matrices beside
//            the skeleton; the renderer only receives ready Mat3x4 arrays.
//   - G2-04 / GEO-09: Model collision trace caches skinned vertices + AABB per
//            pose generation and never re-transforms vertices until the
//            skeleton actually moves.
//   - G2-01: Skin gore decals built from uaxis basis, 6 clip planes, depth
//            clipping, and non-zero trace radius.
//   - G2-02: Failed model instance creation leaves no empty/invalid slot in
//            the instance list.
//   - Unified SUBT visibility/dismemberment, VARS material/visibility variants,
//     PNTS attachment sockets (MD3 tags + extracted *-bolts), layered clips
//     with dt-compensated 1 - exp(-k * dt) crossfading, and strict state
//     serialization for savegames.

#include "dfo.h"
#include "dfo_anim.h"
#include "dfo_facial.h"
#include "dfo_spring.h"
#include "dfo_df3.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace dfo_rt
{

constexpr uint32_t kStateMagic = DF2DFO_ID('D', 'F', 'R', 'T');
constexpr uint32_t kStateVersion = 1;

// Bone angle override flags.
constexpr uint32_t kAngleOverridePost = 1u << 0;
constexpr uint32_t kAngleOverrideReplace = 1u << 1;
constexpr uint32_t kAngleOverridePre = 1u << 2;

// Matches Eorientations in src/core/q_shared.h.
enum class BoneOrient : int
{
	Origin = 0,
	PosX = 1,
	PosZ = 2,
	PosY = 3,
	NegX = 4,
	NegZ = 5,
	NegY = 6,
};

// Exact port of legacy Ghoul2 G2_Generate_Matrix rotation mapping (without
// BasePoseMat conjugation, since dfo_anim applies overrides in bone-local
// space where W_anim * R * IBM == (W_anim * IBM) * (BasePose * R * IBM)).
void G2BoneAnglesToQuat(const float angles[3], BoneOrient up, BoneOrient left, BoneOrient forward,
						bool premultOrPostmult, float outQ[4]);

// Immutable loaded .dfo 2.0 model asset (shared across all instances).
struct DfoModel
{
	std::string path;
	DfoAsset dfo;
	dfo_df3::Extension ext;
	dfo_anim::Skeleton skeleton;

	static bool LoadFromBytes(const uint8_t* data, size_t size, DfoModel& out, std::vector<std::string>& warnings,
							  std::string& err, const char* sourceName = nullptr);

	int FindSubtree(const char* name) const;
	int FindPoint(const char* name) const;
	int FindVariant(const char* name) const;
	int FindMorphTarget(const char* name) const;
	int FindBone(const char* name) const { return skeleton.FindBone(name); }
	bool HasMorphTargets() const { return !morphTargetNames.empty(); }

	// Deduplicated union of MRPH target names across all geosets/meshes (MDL-17).
	std::vector<std::string> morphTargetNames;
	std::vector<float> morphDefaultWeights;

	uint32_t ClampLod(uint32_t lod) const;
	size_t MeshSlotCount() const { return dfo.geosets.empty() ? 0 : dfo.geosets[0].size(); }

	// Build a per-bone mask (0/1) covering `rootBone` and all its descendants.
	std::vector<uint8_t> BuildSubtreeBoneMask(int rootBone) const;

private:
	std::unordered_map<std::string, int> subtreeIndex_;
	std::unordered_map<std::string, int> pointIndex_;
	std::unordered_map<std::string, int> variantIndex_;
	std::unordered_map<std::string, int> morphIndex_;
	void RebuildLookups();
};

struct BoneAngleOverride
{
	int bone = -1;
	float q[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	uint32_t flags = kAngleOverridePost;
};

struct AnimLayer
{
	std::shared_ptr<const dfo_anim::Clip> clip;
	dfo_anim::ClipBinding binding;
	std::vector<uint8_t> boneMask; // empty = all bones
	float timeSec = 0.0f;
	float speed = 1.0f;
	bool loop = false;
	bool paused = false;
};

// ENG-54: Ring cap per model instance so prolonged combat / persistent corpses
// never grow unbounded while still keeping dozens of scars visible.
constexpr size_t kMaxSkinGorePerInstance = 48;

// Portable projection parameters for skinned DFO character marks (DF1/DF2/DF3).
struct SkinGoreDesc
{
	float hitLoc[3] = { 0.0f, 0.0f, 0.0f };
	float rayDir[3] = { 0.0f, 0.0f, 0.0f };
	float uaxis[3] = { 0.0f, 0.0f, 0.0f };
	float sizeU = 8.0f;          // extent along uaxis (slash length)
	float sizeV = 8.0f;          // extent across vaxis (slash width)
	float depth = 16.0f;         // projection slab thickness along rayDir
	float traceRadius = 0.5f;
	int shaderHandle = 0;
	float curTimeSec = 0.0f;
	float fadeTimeSec = 0.0f;    // fade-out duration ending at deleteTimeSec
	float deleteTimeSec = 0.0f;  // <= 0 means persistent until FIFO eviction
	float rgba[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	bool rgbFade = false;        // true: quadratic RGB cooling (additive glow), alpha stays constant
	bool backFaces = false;      // false: only front-facing triangles toward incoming hit ray
	uint32_t lod = 0;
};

// Skin gore decal (G2-01 / ENG-54): triangles clipped against 6 planes in uaxis frame,
// bound via source-triangle barycentrics so they deform accurately with skinning & ragdolls.
struct GoreTriangle
{
	float pos[3][3] = {};
	float normal[3][3] = {};
	float uv[3][2] = {};
	uint32_t srcVert[3] = { 0u, 0u, 0u };
	float bary[3][3] = {
		{ 1.0f, 0.0f, 0.0f },
		{ 0.0f, 1.0f, 0.0f },
		{ 0.0f, 0.0f, 1.0f },
	};
	uint32_t lod = 0;
	uint32_t meshSlot = 0;
	bool hasBarycentricSkin = false;
};

// Frame-evaluated world/model-space triangle ready for any renderer backend (DF1/DF2/DF3).
struct EvaluatedGoreTri
{
	float pos[3][3] = {};
	float normal[3][3] = {};
	float uv[3][2] = {};
};

struct SkinGoreDecal
{
	int shaderHandle = 0;
	float createTimeSec = 0.0f;
	float fadeTimeSec = 0.0f;
	float deleteTimeSec = 0.0f;
	float rgba[4] = { 1.0f, 1.0f, 1.0f, 1.0f };
	bool rgbFade = false;
	std::vector<GoreTriangle> triangles;
};

// Compute modulated RGBA8 for a skin gore decal at curTimeSec.
// Returns false once the decal has expired past deleteTimeSec (> 0).
inline bool ComputeGoreColor(const SkinGoreDecal& decal, float curTimeSec, uint8_t outRgba[4])
{
	float fade = 1.0f;
	if (decal.deleteTimeSec > 0.0f)
	{
		if (curTimeSec >= decal.deleteTimeSec)
		{
			outRgba[0] = outRgba[1] = outRgba[2] = outRgba[3] = 0;
			return false;
		}
		if (decal.fadeTimeSec > 1e-5f)
		{
			const float remaining = decal.deleteTimeSec - curTimeSec;
			if (remaining < decal.fadeTimeSec)
			{
				fade = std::clamp(remaining / decal.fadeTimeSec, 0.0f, 1.0f);
			}
		}
	}

	const float rgbMul = decal.rgbFade ? (fade * fade) : 1.0f;
	const float alphaMul = decal.rgbFade ? 1.0f : fade;
	auto toByte = [](float v) -> uint8_t {
		const float clamped = std::clamp(v, 0.0f, 1.0f);
		return static_cast<uint8_t>(clamped * 255.0f + 0.5f);
	};
	outRgba[0] = toByte(decal.rgba[0] * rgbMul);
	outRgba[1] = toByte(decal.rgba[1] * rgbMul);
	outRgba[2] = toByte(decal.rgba[2] * rgbMul);
	outRgba[3] = toByte(decal.rgba[3] * alphaMul);
	return true;
}

struct TraceHit
{
	bool hit = false;
	float fraction = 1.0f;
	float point[3] = { 0.0f, 0.0f, 0.0f };
	float normal[3] = { 0.0f, 0.0f, 1.0f };
	uint32_t meshSlot = 0;
	uint32_t triIndex = 0;
};

// Live runtime instance of a .dfo model (pose, bone cache, collision cache,
// submesh visibility, variants, sockets, and skin gore).
struct DfoModelInstance
{
	std::shared_ptr<const DfoModel> model;
	std::vector<uint8_t> subtreeFlags; // aligned with model->ext.subtree.nodes (or MeshSlotCount)
	int activeVariant = -1;
	std::vector<AnimLayer> layers;
	std::vector<BoneAngleOverride> angleOverrides;
	dfo_anim::PoseBlender blender;

	// G2-03: Engine-side bone cache (renderer reads skinMatrices directly).
	std::vector<dfo_anim::BonePose> localPoses;
	std::vector<dfo_anim::Mat3x4> worldMatrices;
	std::vector<dfo_anim::Mat3x4> skinMatrices;
	float cachedTimeSec = -1.0f;
	bool poseDirty = true;
	uint64_t poseGeneration = 0;
	uint64_t boneEvalCount = 0;

	// G2-04: Cached skinned collision geometry & bounds (rebuilt only on poseGeneration change).
	uint64_t collisionPoseGen = 0;
	uint32_t collisionLod = 0;
	bool collisionValid = false;
	std::vector<std::vector<float>> collisionVerts; // per mesh slot: 3 * nv in model space
	float collisionMin[3] = { 0.0f, 0.0f, 0.0f };
	float collisionMax[3] = { 0.0f, 0.0f, 0.0f };
	uint64_t collisionRebuildCount = 0;

	// G2-01: Active skin gore decals.
	std::vector<SkinGoreDecal> goreDecals;

	// PHY-10: Client-side cosmetic spring/Verlet secondary bones (never serialized).
	dfo_anim::SpringBoneSolver springSolver;
	// MDL-1: Client-side additive facial rig (visemes, emotions, blink; never serialized).
	dfo_anim::FacialLayer facialLayer;
	// MDL-17: Client-side morph target weights aligned with model->morphTargetNames (never serialized).
	std::vector<float> morphWeights;
	// PHY-04: Client-side cosmetic ragdoll external world-pose override (never serialized).
	bool externalPoseActive = false;

	bool Init(std::shared_ptr<const DfoModel> m);
	void MarkPoseDirty() { poseDirty = true; }

	// Animation & bone angle controls.
	void SetLayerClip(size_t layerIndex, std::shared_ptr<const dfo_anim::Clip> clip, int rootBone = -1,
					  float speed = 1.0f, bool loop = false, float startTimeSec = 0.0f);
	void ClearLayer(size_t layerIndex);
	bool SetBoneAngleOverride(int bone, const float q[4], uint32_t flags = kAngleOverridePost);
	void ClearBoneAngleOverride(int bone);

	// Submesh visibility (SUBT) & skin variants (VARS).
	bool SetSubtreeFlags(const char* name, uint32_t flags);
	bool IsSubtreeVisible(uint32_t subIdx) const;
	bool SetVariant(const char* variantName);
	int32_t ResolveMaterial(uint32_t meshSlot, uint32_t surfIdx, int32_t baseMaterial) const;

	// G2-03 / PHY-10: Evaluate pose & bone cache if dirty or time advanced.
	// Optional `entityOrigin` / `entityAxis` (9 floats) drive client-side spring/Verlet
	// secondary bones (ltail/rtail & cloaks) without affecting server sim or savegames.
	void UpdatePose(float timeSec,
	                float dtSec,
	                bool snap = false,
	                const float* entityOrigin = nullptr,
	                const float* entityAxis = nullptr);

	// PHY-04: Apply external cosmetic world-space bone poses (ragdoll) directly to skinMatrices.
	bool ApplyWorldBoneMatrices(const dfo_anim::Mat3x4* world, size_t count);
	void ClearExternalPose();

	// MDL-1: Update client-side facial viseme/emotion/blink target state (never serialized).
	void SetFacialState(int viseme, float visemeWeight, int emotion, float emotionWeight, float blinkWeight);

	// MDL-17: Set/clear client-side blendshape morph target weights (never serialized).
	bool SetMorphWeight(const char* name, float weight);
	void ClearMorphWeights();
	bool HasActiveMorphs() const;

	// Evaluate a named PNTS attachment socket or skeleton bone in model space.
	bool EvaluateSocket(const char* name, dfo_anim::Mat3x4& outWorld) const;

	// G2-04: Ray/sphere-swept collision trace against cached skinned geometry.
	bool TraceRay(const float start[3], const float end[3], float radius, TraceHit& outHit, uint32_t lod = 0);

	// G2-01 / ENG-54: Project and clip a skinned gore decal onto the current posed surface.
	bool AddSkinGore(const SkinGoreDesc& desc);
	bool AddSkinGore(const float hitLoc[3], const float rayDir[3], const float uaxis[3], float size, float depth,
					 float traceRadius, int shaderHandle, float curTimeSec, float fadeTimeSec, float deleteTimeSec,
					 uint32_t lod = 0);
	// Evaluate a decal's triangles in current model space using live skinMatrices/worldMatrices,
	// automatically skipping triangles belonging to hidden/severed subtrees.
	void EvaluateGoreTriangles(const SkinGoreDecal& decal, std::vector<EvaluatedGoreTri>& outTris) const;
	void ClearSkinGore() { goreDecals.clear(); }
	void PruneExpiredGore(float curTimeSec);

	// Strict state serialization for savegames.
	void SerializeState(std::vector<uint8_t>& out) const;
	bool DeserializeState(const uint8_t* data, size_t size, std::string& err);

private:
	void EnsureCollisionCache(uint32_t lod);
};

// G2-02: Instance container that never leaves an empty/uninitialized slot on
// failed creation.
class DfoInstanceList
{
public:
	// Returns new slot index >= 0 on success, or -1 on failure without growing.
	int AddModel(std::shared_ptr<const DfoModel> model);
	bool RemoveModel(int slot);
	void Clear();

	size_t Size() const { return slots_.size(); }
	bool IsValid(int slot) const;
	DfoModelInstance* Get(int slot);
	const DfoModelInstance* Get(int slot) const;

private:
	std::vector<std::unique_ptr<DfoModelInstance>> slots_;
};

} // namespace dfo_rt

#endif // DF3_ASSET_DFO_RUNTIME_H
