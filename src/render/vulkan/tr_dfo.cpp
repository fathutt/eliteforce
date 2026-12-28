/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unified .dfo 2.0 model loader, Vulkan surface submission & tessellation,
// VARS skin registry, .dfo clip registry, and engine-side G2API facade (MDL-05).

#include "tr_dfo.h"
#include "tr_thruster_mesh.h"
#include "tr_dfw_instancing.h"
#include "tr_dfo_pose_batch.h"
#include "tr_dfo_vbo_pack.h"
#include "tr_char_shadows.h"

#include "asset/dfm.h"
#include "asset/dfo.h"
#include "asset/dfo_anim.h"
#include "asset/dfo_df3.h"
#include "asset/dfo_runtime.h"
#include "core/saved_game.h"
#include "core/saved_game_helper.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace
{

// ---------------------------------------------------------------------------
// Helpers

std::string NormalizePathLower(const char* raw)
{
	std::string out;
	if (!raw)
		return out;
	for (; *raw; ++raw)
		out.push_back(*raw == '\\' ? '/' : (char)std::tolower((unsigned char)*raw));
	while (!out.empty() && out.front() == '/')
		out.erase(out.begin());
	return out;
}

std::string StripExtension(const std::string& p)
{
	const size_t dot = p.find_last_of('.');
	const size_t slash = p.find_last_of('/');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
		return p.substr(0, dot);
	return p;
}

bool EndsWith(const std::string& s, const std::string& suffix)
{
	return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string ToDataModelStem(const std::string& lowerStem)
{
	if (lowerStem.rfind("models/", 0) == 0)
		return "model/" + lowerStem.substr(7);
	return lowerStem;
}

// Retail humanoid bone name -> unified Mixamo 75-bone skeleton name
// (mirrors tools/migrate/gltf.cpp::HumanoidName).
const char* RetailToMixamoBone(const char* raw)
{
	if (!raw || !*raw)
		return nullptr;
	static const std::unordered_map<std::string, const char*> kMap = {
		{ "pelvis", "Hips" },
		{ "lower_lumbar", "Spine" },
		{ "upper_lumbar", "Spine1" },
		{ "thoracic", "Spine2" },
		{ "cervical", "Neck" },
		{ "cranium", "Head" },
		{ "jaw", "Jaw" },
		{ "reye", "RightEye" },
		{ "leye", "LeftEye" },
		{ "lclavicle", "LeftShoulder" },
		{ "lhumerus", "LeftArm" },
		{ "lradius", "LeftForeArm" },
		{ "lhand", "LeftHand" },
		{ "rclavicle", "RightShoulder" },
		{ "rhumerus", "RightArm" },
		{ "rradius", "RightForeArm" },
		{ "rhand", "RightHand" },
		{ "lfemuryz", "LeftUpLeg" },
		{ "ltibia", "LeftLeg" },
		{ "ltalus", "LeftFoot" },
		{ "l_toe", "LeftToeBase" },
		{ "ltarsal", "LeftFoot" },
		{ "rfemuryz", "RightUpLeg" },
		{ "rtibia", "RightLeg" },
		{ "rtalus", "RightFoot" },
		{ "r_toe", "RightToeBase" },
		{ "rtarsal", "RightFoot" },
		{ "l_d1_j1", "LeftHandThumb1" },
		{ "l_d1_j2", "LeftHandThumb2" },
		{ "l_d1_j3", "LeftHandThumb3" },
		{ "l_d2_j1", "LeftHandIndex1" },
		{ "l_d2_j2", "LeftHandIndex2" },
		{ "l_d2_j3", "LeftHandIndex3" },
		{ "l_d3_j1", "LeftHandMiddle1" },
		{ "l_d3_j2", "LeftHandMiddle2" },
		{ "l_d3_j3", "LeftHandMiddle3" },
		{ "l_d4_j1", "LeftHandRing1" },
		{ "l_d4_j2", "LeftHandRing2" },
		{ "l_d4_j3", "LeftHandRing3" },
		{ "l_d5_j1", "LeftHandPinky1" },
		{ "l_d5_j2", "LeftHandPinky2" },
		{ "l_d5_j3", "LeftHandPinky3" },
		{ "r_d1_j1", "RightHandThumb1" },
		{ "r_d1_j2", "RightHandThumb2" },
		{ "r_d1_j3", "RightHandThumb3" },
		{ "r_d2_j1", "RightHandIndex1" },
		{ "r_d2_j2", "RightHandIndex2" },
		{ "r_d2_j3", "RightHandIndex3" },
		{ "r_d3_j1", "RightHandMiddle1" },
		{ "r_d3_j2", "RightHandMiddle2" },
		{ "r_d3_j3", "RightHandMiddle3" },
		{ "r_d4_j1", "RightHandRing1" },
		{ "r_d4_j2", "RightHandRing2" },
		{ "r_d4_j3", "RightHandRing3" },
		{ "r_d5_j1", "RightHandPinky1" },
		{ "r_d5_j2", "RightHandPinky2" },
		{ "r_d5_j3", "RightHandPinky3" },
	};
	const std::string key = NormalizePathLower(raw);
	auto it = kMap.find(key);
	return (it != kMap.end()) ? it->second : nullptr;
}

int ResolveBoneIndex(const dfo_anim::Skeleton& skel, const char* rawName)
{
	if (!rawName || !*rawName)
		return -1;
	int idx = skel.FindBone(rawName);
	if (idx >= 0)
		return idx;
	if (const char* alias = RetailToMixamoBone(rawName))
	{
		idx = skel.FindBone(alias);
		if (idx >= 0)
			return idx;
	}
	// Clean DF3 canonical humanoid (MDL-15) aliases where names differ from legacy _humanoid.
	static const std::unordered_map<std::string, const char*> kDf3Map = {
		{ "face", "FaceRoot" },
		{ "reye", "Eye_R" },
		{ "leye", "Eye_L" },
		{ "righteye", "Eye_R" },
		{ "lefteye", "Eye_L" },
		{ "rhang_tag_bone", "WeaponHand_R" },
		{ "lhang_tag_bone", "WeaponHand_L" },
		{ "lhumerusx", "LeftArmTwist" },
		{ "lradiusx", "LeftForeArmTwist" },
		{ "lfemurx", "LeftUpLegTwist" },
		{ "rhumerusx", "RightArmTwist" },
		{ "rradiusx", "RightForeArmTwist" },
		{ "rfemurx", "RightUpLegTwist" },
	};
	const std::string key = NormalizePathLower(rawName);
	auto it = kDf3Map.find(key);
	if (it != kDf3Map.end())
		return skel.FindBone(it->second);
	return -1;
}

// ---------------------------------------------------------------------------
// Math helpers (row-major 3x4 <-> mdxaBone_t)

dfo_anim::Mat3x4 Identity3x4()
{
	return dfo_anim::Mat3x4{};
}

dfo_anim::Mat3x4 Mul3x4(const dfo_anim::Mat3x4& a, const dfo_anim::Mat3x4& b)
{
	dfo_anim::Mat3x4 r;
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

void CopyToMdxaBone(const dfo_anim::Mat3x4& src, mdxaBone_t& dst)
{
	std::memcpy(dst.matrix, src.m, sizeof(dst.matrix));
}

dfo_anim::Mat3x4 WorldMatrixFromAnglesPosScale(const vec3_t angles, const vec3_t position, const vec3_t scale)
{
	vec3_t axis[3];
	AnglesToAxis(angles, axis);
	const float sx = (scale && scale[0] != 0.0f) ? scale[0] : 1.0f;
	const float sy = (scale && scale[1] != 0.0f) ? scale[1] : 1.0f;
	const float sz = (scale && scale[2] != 0.0f) ? scale[2] : 1.0f;

	dfo_anim::Mat3x4 w;
	w.m[0] = axis[0][0] * sx;
	w.m[1] = axis[1][0] * sy;
	w.m[2] = axis[2][0] * sz;
	w.m[3] = position ? position[0] : 0.0f;
	w.m[4] = axis[0][1] * sx;
	w.m[5] = axis[1][1] * sy;
	w.m[6] = axis[2][1] * sz;
	w.m[7] = position ? position[1] : 0.0f;
	w.m[8] = axis[0][2] * sx;
	w.m[9] = axis[1][2] * sy;
	w.m[10] = axis[2][2] * sz;
	w.m[11] = position ? position[2] : 0.0f;
	return w;
}

bool Invert3x4(const dfo_anim::Mat3x4& a, dfo_anim::Mat3x4& inv)
{
	const float a00 = a.m[0], a01 = a.m[1], a02 = a.m[2];
	const float a10 = a.m[4], a11 = a.m[5], a12 = a.m[6];
	const float a20 = a.m[8], a21 = a.m[9], a22 = a.m[10];
	const float c00 = a11 * a22 - a12 * a21;
	const float c01 = -(a10 * a22 - a12 * a20);
	const float c02 = a10 * a21 - a11 * a20;
	const float det = a00 * c00 + a01 * c01 + a02 * c02;
	if (std::fabs(det) < 1e-12f)
		return false;
	const float idet = 1.0f / det;
	const float c10 = -(a01 * a22 - a02 * a21);
	const float c11 = a00 * a22 - a02 * a20;
	const float c12 = -(a00 * a21 - a01 * a20);
	const float c20 = a01 * a12 - a02 * a11;
	const float c21 = -(a00 * a12 - a02 * a10);
	const float c22 = a00 * a11 - a01 * a10;

	inv.m[0] = c00 * idet;
	inv.m[1] = c10 * idet;
	inv.m[2] = c20 * idet;
	inv.m[4] = c01 * idet;
	inv.m[5] = c11 * idet;
	inv.m[6] = c21 * idet;
	inv.m[8] = c02 * idet;
	inv.m[9] = c12 * idet;
	inv.m[10] = c22 * idet;

	const float tx = a.m[3], ty = a.m[7], tz = a.m[11];
	inv.m[3] = -(inv.m[0] * tx + inv.m[1] * ty + inv.m[2] * tz);
	inv.m[7] = -(inv.m[4] * tx + inv.m[5] * ty + inv.m[6] * tz);
	inv.m[11] = -(inv.m[8] * tx + inv.m[9] * ty + inv.m[10] * tz);
	return true;
}

void TransformPoint(const dfo_anim::Mat3x4& m, const float p[3], float out[3])
{
	out[0] = m.m[0] * p[0] + m.m[1] * p[1] + m.m[2] * p[2] + m.m[3];
	out[1] = m.m[4] * p[0] + m.m[5] * p[1] + m.m[6] * p[2] + m.m[7];
	out[2] = m.m[8] * p[0] + m.m[9] * p[1] + m.m[10] * p[2] + m.m[11];
}

void TransformDir(const dfo_anim::Mat3x4& m, const float d[3], float out[3])
{
	out[0] = m.m[0] * d[0] + m.m[1] * d[1] + m.m[2] * d[2];
	out[1] = m.m[4] * d[0] + m.m[5] * d[1] + m.m[6] * d[2];
	out[2] = m.m[8] * d[0] + m.m[9] * d[1] + m.m[10] * d[2];
}

static_assert((int)dfo_rt::BoneOrient::Origin == (int)ORIGIN &&
				  (int)dfo_rt::BoneOrient::PosX == (int)POSITIVE_X &&
				  (int)dfo_rt::BoneOrient::PosZ == (int)POSITIVE_Z &&
				  (int)dfo_rt::BoneOrient::PosY == (int)POSITIVE_Y &&
				  (int)dfo_rt::BoneOrient::NegX == (int)NEGATIVE_X &&
				  (int)dfo_rt::BoneOrient::NegZ == (int)NEGATIVE_Z &&
				  (int)dfo_rt::BoneOrient::NegY == (int)NEGATIVE_Y,
			  "dfo_rt::BoneOrient must match Eorientations");

// ---------------------------------------------------------------------------
// Render model wrapper & registries (all heap-owned, zero hunk-allocated STL)

struct dfoRenderModel_t
{
	std::shared_ptr<const dfo_rt::DfoModel> model;
	std::vector<shader_t*> materials;
	std::shared_ptr<const dfo_anim::Clip> embeddedClip;
	std::vector<dfo_anim::Mat3x4> restSkinMatrices;
	std::string skeletonPath; // canonical "models/players/_humanoid/_humanoid" for G2API_GetGLAName
	std::string resolvedVfsPath; // lowercase VFS path actually loaded (e.g. "model/players/kyle/model.dfo")
	std::string registeredKey;   // lowercase registration key passed to RE_RegisterModel
	vec3_t bounds[2] = { { -16, -16, -16 }, { 16, 16, 16 } };
	bool isSkeletonOnly = false;

	// MDL-14: static device-local VBO/IBO cache (rebuilt automatically on vid_restart or hot-reload).
	VBO_t* gpuVbo = nullptr;
	IBO_t* gpuIbo = nullptr;
	bool gpuIsSkinned = false;
	bool gpuFailed = false;
	uint32_t gpuGeneration = 0;
	std::vector<std::vector<std::vector<DfoGpuSurfaceRange>>> gpuRanges;
	// ENG-58 / ENG-66: Auto-detected local thruster nozzles from ship engine-glow meshes.
	struct AutoThruster {
		float localPos[3];
		float localDir[3];
		float radius;
		float radiusRight;
		float radiusUp;
		float rectness;
		float length;
		float throttle;
		int style;
		bool hasCustomColor;
		float colorRgb[3];
	};
	std::vector<AutoThruster> autoThrusters;
};

struct SkinSlot
{
	std::string name;
	std::vector<std::string> variantNames;
	// Optional explicit surface -> shader overrides (for synthetic/custom tests if needed).
	std::vector<std::pair<std::string, shader_t*>> surfaceShaders;
};

// Virtual frame range -> standalone .dfo clip registry (bridges game frame numbers to MDL-06 clips).
struct RegisteredAnimClip
{
	std::string skeletonKey;
	std::string clipName;
	int firstFrame = 0;
	int numFrames = 0;
	int loopFrame = -1;
	float fps = 20.0f;
	std::shared_ptr<const dfo_anim::Clip> clip;
};

// Per-instance bookkeeping attached to CGhoul2Info::mInstanceId.
struct BoneAnimTrackState
{
	int boneIndex = -1;
	int startFrame = 0;
	int endFrame = 0;
	int flags = 0;
	float animSpeed = 1.0f;
	int64_t startTimeUs = 0;
	int64_t pauseTimeUs = 0;
	float currentFrame = 0.0f;
	int64_t blendTimeUs = 0;
	int64_t blendStartUs = 0;
	std::shared_ptr<const dfo_anim::Clip> clip;
	int clipFirstFrame = 0;
};

struct BoltSlot
{
	std::string name; // PNTS socket or bone name
	int boneIndex = -1;
	int pointIndex = -1;
	int genSurfaceIndex = -1;
	bool active = false;
};

struct GeneratedSurfSlot
{
	int surfaceNumber = -1;
	int polyNumber = -1;
	float baryI = 0.0f;
	float baryJ = 0.0f;
	int lod = 0;
	bool active = false;
};

struct DfoG2Instance
{
	dfo_rt::DfoModelInstance rt;
	const dfoRenderModel_t* renderModel = nullptr;
	std::vector<BoneAnimTrackState> boneAnims;
	std::vector<BoltSlot> bolts;
	std::vector<GeneratedSurfSlot> genSurfs;
	int animIndex = 0;
	int64_t lastEvalTimeUs = -1;
	bool ragdollActive = false;
	// PHY-10: client-only entity transform passed into spring/Verlet secondary bones.
	float renderOrigin[3] = { 0.0f, 0.0f, 0.0f };
	float renderAxis[9] = { 1, 0, 0,  0, 1, 0,  0, 0, 1 };
	bool hasRenderTransform = false;
};

struct FramePoseEntry
{
	std::vector<dfo_anim::Mat3x4> skinMatrices;
	std::vector<float> morphWeights;
	uint32_t gpuBonesFrame = 0;
	const void* gpuBonesCmd = nullptr;
	uint32_t gpuBonesOffset = 0;
	bool gpuBonesValid = false;
	DfoMorphSlotCache morphCache;
};

struct FrameGoreEntry
{
	std::vector<dfo_rt::EvaluatedGoreTri> tris;
	uint8_t rgba[4] = { 255, 255, 255, 255 };
};

// Global renderer-private state (owned cleanly across map loads and vid_restart).
std::vector<std::unique_ptr<dfoRenderModel_t>> gDfoModels;
std::unordered_map<std::string, qhandle_t> gModelHandleByKey;
std::vector<SkinSlot> gSkins;
std::vector<RegisteredAnimClip> gAnimClips;
std::unordered_map<std::string, std::string> gAnimCfgCache;
int gNextVirtualFrame = 1;

std::vector<std::unique_ptr<DfoG2Instance>> gInstances;
struct DirectDfoGoreStore
{
	qhandle_t hModel = 0;
	dfo_rt::DfoModelInstance rt;
};
std::unordered_map<int, DirectDfoGoreStore> gDirectDfoGore;
std::vector<FramePoseEntry> gFramePoses;
size_t gFramePoseCount = 0;

FramePoseEntry& AllocFramePose(int& outIndex)
{
	if (gFramePoseCount >= gFramePoses.size())
		gFramePoses.emplace_back();
	outIndex = (int)gFramePoseCount++;
	FramePoseEntry& pe = gFramePoses[(size_t)outIndex];
	pe.skinMatrices.clear();
	pe.morphWeights.clear();
	pe.gpuBonesFrame = 0;
	pe.gpuBonesCmd = nullptr;
	pe.gpuBonesOffset = 0;
	pe.gpuBonesValid = false;
	pe.morphCache = DfoMorphSlotCache{};
	return pe;
}
std::vector<FrameGoreEntry> gFrameGore;
std::deque<srfDfo_t> gFrameDfoSurfs;
std::deque<srfDfoGore_t> gFrameGoreSurfs;
std::deque<srfDfoInstanced_t> gFrameInstancedSurfs;
std::vector<df3::instancing::GpuInstanceData> gFrameInstanceData;

struct ShipMotionTrack
{
	qhandle_t hModel = 0;
	vec3_t origin = { 0.0f, 0.0f, 0.0f };
	float smoothThrottle = 0.0f;
	int lastTimeMs = 0;
	bool matched = false;
};

std::vector<ShipMotionTrack> gPrevShipMotion;
std::vector<ShipMotionTrack> gCurShipMotion;

int64_t gG2Time[NUM_G2T_TIME] = { 0, 0 };

void InvalidateDfoGpuBuffers(dfoRenderModel_t* rm)
{
	if (!rm)
		return;
	rm->gpuVbo = nullptr;
	rm->gpuIbo = nullptr;
	rm->gpuIsSkinned = false;
	rm->gpuFailed = false;
	rm->gpuGeneration = 0;
	rm->gpuRanges.clear();
}

bool EnsureDfoGpuBuffers(dfoRenderModel_t* rm)
{
#ifdef USE_VBO
	if (!rm || !rm->model || !r_vbo || !r_vbo->integer || !tr.inited || vk.device == VK_NULL_HANDLE)
		return false;
	if (rm->gpuGeneration == vk.model_vbo_generation && rm->gpuVbo && rm->gpuIbo)
		return true;
	if (rm->gpuGeneration == vk.model_vbo_generation && rm->gpuFailed)
		return false;

	rm->gpuVbo = nullptr;
	rm->gpuIbo = nullptr;
	rm->gpuRanges.clear();
	rm->gpuIsSkinned = false;
	rm->gpuGeneration = vk.model_vbo_generation;
	rm->gpuFailed = true;

	DfoPackedGpuModel packed;
	if (!DfoPackModelGeometry(*rm->model, VK_MAX_BONES, packed))
		return false;
	if (packed.vertexBytes.empty() || packed.indices.empty())
		return false;

	const char* label = rm->skeletonPath.empty() ? "dfo" : rm->skeletonPath.c_str();
	VBO_t* vbo = R_CreateVBO(label, packed.vertexBytes.data(), (int)packed.vertexBytes.size());
	IBO_t* ibo = R_CreateIBO(label, reinterpret_cast<const byte*>(packed.indices.data()),
							 (int)(packed.indices.size() * sizeof(uint32_t)));
	if (!vbo || !ibo)
		return false;

	DfoFillVboAttributeOffsets(packed.isSkinned, vbo->offsets);

	rm->gpuVbo = vbo;
	rm->gpuIbo = ibo;
	rm->gpuIsSkinned = packed.isSkinned;
	rm->gpuRanges = std::move(packed.ranges);
	rm->gpuFailed = false;
	return true;
#else
	(void)rm;
	return false;
#endif
}

// ---------------------------------------------------------------------------
// IGhoul2InfoArray implementation

class CDfoGhoul2InfoArray final : public IGhoul2InfoArray
{
	std::vector<std::vector<CGhoul2Info>> mSlots;
	std::vector<bool> mInUse;

public:
	int New() override
	{
		for (size_t i = 1; i < mSlots.size(); ++i)
		{
			if (!mInUse[i])
			{
				mInUse[i] = true;
				mSlots[i].clear();
				return (int)i;
			}
		}
		if (mSlots.empty())
		{
			mSlots.emplace_back();
			mInUse.push_back(false);
		}
		const int handle = (int)mSlots.size();
		mSlots.emplace_back();
		mInUse.push_back(true);
		return handle;
	}

	void Delete(int handle) override
	{
		if (handle <= 0 || (size_t)handle >= mSlots.size() || !mInUse[(size_t)handle])
			return;
		for (CGhoul2Info& info : mSlots[(size_t)handle])
		{
			if (info.mInstanceId >= 0 && (size_t)info.mInstanceId < gInstances.size())
				gInstances[(size_t)info.mInstanceId].reset();
			info.mInstanceId = -1;
		}
		mSlots[(size_t)handle].clear();
		mInUse[(size_t)handle] = false;
	}

	bool IsValid(int handle) const override
	{
		return handle > 0 && (size_t)handle < mSlots.size() && mInUse[(size_t)handle];
	}

	std::vector<CGhoul2Info>& Get(int handle) override
	{
		assert(IsValid(handle));
		return mSlots[(size_t)handle];
	}

	const std::vector<CGhoul2Info>& Get(int handle) const override
	{
		assert(IsValid(handle));
		return mSlots[(size_t)handle];
	}

	void ResetAll()
	{
		mSlots.clear();
		mInUse.clear();
		gInstances.clear();
	}
};

CDfoGhoul2InfoArray gGhoul2InfoArray;

// ---------------------------------------------------------------------------
// Instance pool helpers

int AllocInstance(const dfoRenderModel_t* rm)
{
	if (!rm || !rm->model)
		return -1;
	auto inst = std::make_unique<DfoG2Instance>();
	if (!inst->rt.Init(rm->model))
		return -1;
	inst->renderModel = rm;
	inst->rt.blender.rateK = 15.0f;
	for (size_t i = 0; i < gInstances.size(); ++i)
	{
		if (!gInstances[i])
		{
			gInstances[i] = std::move(inst);
			return (int)i;
		}
	}
	gInstances.push_back(std::move(inst));
	return (int)gInstances.size() - 1;
}

void FreeInstance(int id)
{
	if (id >= 0 && (size_t)id < gInstances.size())
		gInstances[(size_t)id].reset();
}

DfoG2Instance* GetInstance(CGhoul2Info* ghl)
{
	if (!ghl || !ghl->mValid)
		return nullptr;
	if (ghl->mInstanceId >= 0 && (size_t)ghl->mInstanceId < gInstances.size() && gInstances[(size_t)ghl->mInstanceId])
		return gInstances[(size_t)ghl->mInstanceId].get();
	return nullptr;
}

const dfoRenderModel_t* GetDfoRenderModel(qhandle_t hModel)
{
	const model_t* mod = R_GetModelByHandle(hModel);
	if (!mod || mod->type != MOD_DFO || !mod->data.dfo)
		return nullptr;
	return static_cast<const dfoRenderModel_t*>(mod->data.dfo);
}

// Ensure ghl->mInstanceId points to a live DfoG2Instance for ghl->mModel.
DfoG2Instance* EnsureInstance(CGhoul2Info* ghl)
{
	if (!ghl)
		return nullptr;
	if (DfoG2Instance* inst = GetInstance(ghl))
		return inst;
	if (ghl->mModel <= 0 && ghl->mFileName[0])
		ghl->mModel = RE_RegisterModel(ghl->mFileName);
	const dfoRenderModel_t* rm = GetDfoRenderModel(ghl->mModel);
	if (!rm || !rm->model)
		return nullptr;
	ghl->mInstanceId = AllocInstance(rm);
	if (ghl->mInstanceId < 0)
		return nullptr;
	ghl->mValid = true;
	return gInstances[(size_t)ghl->mInstanceId].get();
}

// ---------------------------------------------------------------------------
// Clip lookup & animation evaluation

const RegisteredAnimClip* FindRegisteredClipForFrame(const std::string& skelKey, int frame)
{
	const RegisteredAnimClip* fallback = nullptr;
	for (const RegisteredAnimClip& c : gAnimClips)
	{
		if (frame >= c.firstFrame && frame <= c.firstFrame + std::max(1, c.numFrames))
		{
			if (!skelKey.empty() && c.skeletonKey == skelKey)
				return &c;
			if (!fallback)
				fallback = &c;
		}
	}
	return fallback;
}

int BoneHierarchyDepth(const dfo_anim::Skeleton& skel, int boneIndex)
{
	int depth = 0;
	int cur = boneIndex;
	const int limit = (int)skel.nodes.size();
	while (cur >= 0 && cur < limit && depth < limit)
	{
		const int p = skel.nodes[(size_t)cur].parent;
		if (p < 0 || p == cur)
			break;
		cur = p;
		++depth;
	}
	return depth;
}

void SortBoneAnimTracksParentFirst(DfoG2Instance* inst)
{
	if (!inst || !inst->renderModel || !inst->renderModel->model || inst->boneAnims.size() <= 1)
		return;
	const dfo_anim::Skeleton& skel = inst->renderModel->model->skeleton;
	std::stable_sort(inst->boneAnims.begin(), inst->boneAnims.end(),
					 [&skel](const BoneAnimTrackState& a, const BoneAnimTrackState& b)
					 { return BoneHierarchyDepth(skel, a.boneIndex) < BoneHierarchyDepth(skel, b.boneIndex); });
	// Force UpdateInstancePoseAtTime to rebuild rt.layers with matching boneMasks in the new order.
	inst->rt.layers.clear();
	inst->rt.MarkPoseDirty();
}

void UpdateInstancePoseAtTime(DfoG2Instance* inst, int64_t currentTimeUs, bool applySpring = false)
{
	if (!inst || !inst->renderModel || !inst->renderModel->model)
		return;
	if (inst->rt.externalPoseActive)
		return;
	if (inst->lastEvalTimeUs >= 0 && currentTimeUs <= inst->lastEvalTimeUs && !inst->rt.poseDirty)
		return;

	const bool firstEval = (inst->lastEvalTimeUs < 0);
	const float curSec = DF3_UsToSecF(currentTimeUs);
	const float dtSec = (!firstEval && currentTimeUs > inst->lastEvalTimeUs)
							? std::clamp(DF3_UsToSecF(currentTimeUs - inst->lastEvalTimeUs), 0.0f, 0.25f)
							: 0.0f;

	if (inst->rt.layers.size() > inst->boneAnims.size())
		inst->rt.layers.resize(inst->boneAnims.size());

	int64_t maxBlendTimeUs = 0;
	bool anyClipLayer = false;

	for (size_t i = 0; i < inst->boneAnims.size(); ++i)
	{
		BoneAnimTrackState& ba = inst->boneAnims[i];
		// Cold save-game loads restore bone tracks before G_LoadAnimFileSet
		// registers skeleton clips; bind lazily once the clip table is populated.
		if (!ba.clip && inst->renderModel)
		{
			const std::string& sp = inst->renderModel->skeletonPath;
			const size_t sl = sp.find_last_of('/');
			const std::string skelStem =
				NormalizePathLower((sl != std::string::npos) ? sp.c_str() + sl + 1 : sp.c_str());
			const int lookupFrame = std::min(ba.startFrame, ba.endFrame);
			if (const RegisteredAnimClip* reg = FindRegisteredClipForFrame(skelStem, lookupFrame))
			{
				ba.clip = reg->clip;
				ba.clipFirstFrame = reg->firstFrame;
			}
			else if (inst->renderModel->embeddedClip)
			{
				ba.clip = inst->renderModel->embeddedClip;
				ba.clipFirstFrame = 0;
			}
		}
		const int64_t evalTimeUs = (ba.pauseTimeUs != 0) ? ba.pauseTimeUs : currentTimeUs;
		const float elapsedSec = DF3_UsToSecF(evalTimeUs - ba.startTimeUs);
		// JKA animSpeed is already normalized to a 20 fps base (50 ms/frame in G2_TimingModel);
		// multiplying by clip->fps would double-scale speed (e.g. 40 fps clips at 80 fps).
		constexpr float kG2BaseFps = 20.0f;
		const float clipFps = (ba.clip && ba.clip->fps > 1e-4f) ? ba.clip->fps : 20.0f;
		const float span = std::fabs((float)(ba.endFrame - ba.startFrame));
		float f = (std::fabs(ba.animSpeed) <= 1e-6f)
					  ? ba.currentFrame
					  : ((float)ba.startFrame + elapsedSec * kG2BaseFps * ba.animSpeed);

		if (span > 0.0f)
		{
			const float lo = (float)std::min(ba.startFrame, ba.endFrame);
			const float hi = (float)std::max(ba.startFrame, ba.endFrame);
			if ((ba.flags & BONE_ANIM_OVERRIDE_LOOP) != 0)
			{
				const bool forward = (ba.animSpeed >= 0.0f) ? (ba.endFrame >= ba.startFrame) : false;
				float rel = forward ? std::fmod(f - lo, span) : std::fmod(hi - f, span);
				if (rel < 0.0f)
					rel += span;
				f = forward ? (lo + rel) : (hi - rel);
			}
			else
			{
				f = std::clamp(f, lo, hi);
			}
		}
		else
		{
			f = (float)ba.startFrame;
		}
		ba.currentFrame = f;

		if (ba.clip)
		{
			anyClipLayer = true;
			if (ba.blendTimeUs > 0 && currentTimeUs < ba.blendStartUs + (ba.blendTimeUs * 3) / 2 &&
				ba.blendTimeUs > maxBlendTimeUs)
			{
				maxBlendTimeUs = ba.blendTimeUs;
			}

			const bool isLoop = (ba.flags & BONE_ANIM_OVERRIDE_LOOP) != 0;
			const float localTimeSec = std::max(0.0f, (f - (float)ba.clipFirstFrame) / clipFps);
			if (i < inst->rt.layers.size() && inst->rt.layers[i].clip == ba.clip && inst->rt.layers[i].loop == isLoop)
			{
				inst->rt.layers[i].timeSec = localTimeSec;
				inst->rt.layers[i].paused = true; // time driven explicitly from startTimeUs
				inst->rt.MarkPoseDirty();
			}
			else
			{
				inst->rt.SetLayerClip(i, ba.clip, ba.boneIndex, 0.0f, isLoop, localTimeSec);
				inst->rt.layers[i].paused = true;
			}
		}
	}

	if (anyClipLayer)
	{
		if (maxBlendTimeUs > 0)
			inst->rt.blender.rateK = 3.0f / DF3_UsToSecF(maxBlendTimeUs);
		else
			inst->rt.blender.rateK = 0.0f; // instant snap only when no layer wants blending
	}

	const float* springOrigin = (applySpring && inst->hasRenderTransform) ? inst->renderOrigin : nullptr;
	const float* springAxis = (applySpring && inst->hasRenderTransform) ? inst->renderAxis : nullptr;
	inst->rt.UpdatePose(curSec, dtSec, firstEval, springOrigin, springAxis);
	if (currentTimeUs > inst->lastEvalTimeUs)
		inst->lastEvalTimeUs = currentTimeUs;
}

bool EvaluateBoltLocal(DfoG2Instance* inst, int boltIndex, dfo_anim::Mat3x4& outLocal)
{
	outLocal = Identity3x4();
	if (!inst || boltIndex < 0 || (size_t)boltIndex >= inst->bolts.size())
		return false;
	const BoltSlot& bs = inst->bolts[(size_t)boltIndex];
	if (!bs.active)
		return false;

	if (bs.pointIndex >= 0 && (size_t)bs.pointIndex < inst->renderModel->model->dfo.points.size())
	{
		dfo_anim::EvaluatePoint(inst->renderModel->model->dfo.points[(size_t)bs.pointIndex], inst->rt.worldMatrices,
								outLocal);
		return true;
	}
	if (bs.boneIndex >= 0 && (size_t)bs.boneIndex < inst->rt.worldMatrices.size())
	{
		const dfo_anim::Mat3x4& w = inst->rt.worldMatrices[(size_t)bs.boneIndex];
		// Native DF3 canonical skeletons (MDL-15, kSkelCanonicalAxes) are already
		// authored in +X forward / +Y left / +Z up with no legacy Ghoul2 +90 deg Z offset.
		if ((inst->renderModel->model->ext.skeleton.flags & dfo_df3::kSkelCanonicalAxes) != 0)
		{
			outLocal = w;
			return true;
		}
		// Migrated .dfo bone worldMatrices are conjugated by P (+90 deg Z) on both sides
		// (P * W_g2 * P^T). Right-multiply by P to restore legacy Ghoul2 bolt axes
		// (NEGATIVE_Y = +X forward, NEGATIVE_X = -Y right, POSITIVE_Z = +Z up) expected
		// by G2API_GiveMeVectorFromMatrix / cg_motionBoneComp / headBolt.
		outLocal.m[0] = w.m[1];
		outLocal.m[1] = -w.m[0];
		outLocal.m[2] = w.m[2];
		outLocal.m[3] = w.m[3];
		outLocal.m[4] = w.m[5];
		outLocal.m[5] = -w.m[4];
		outLocal.m[6] = w.m[6];
		outLocal.m[7] = w.m[7];
		outLocal.m[8] = w.m[9];
		outLocal.m[9] = -w.m[8];
		outLocal.m[10] = w.m[10];
		outLocal.m[11] = w.m[11];
		return true;
	}
	if (bs.genSurfaceIndex >= 0 && (size_t)bs.genSurfaceIndex < inst->genSurfs.size() &&
		inst->genSurfs[(size_t)bs.genSurfaceIndex].active)
	{
		// Evaluate generated surface bolt at triangle barycentric point.
		const GeneratedSurfSlot& gs = inst->genSurfs[(size_t)bs.genSurfaceIndex];
		const auto& dfo = inst->renderModel->model->dfo;
		const uint32_t lod = inst->renderModel->model->ClampLod((uint32_t)std::max(0, gs.lod));
		if (!dfo.geosets.empty() && gs.surfaceNumber >= 0 && (size_t)gs.surfaceNumber < dfo.geosets[lod].size())
		{
			const Df2DfoMesh& me = dfo.geosets[lod][(size_t)gs.surfaceNumber];
			if (!me.surfaces.empty() && gs.polyNumber >= 0)
			{
				const size_t base = (size_t)gs.polyNumber * 3;
				const auto& idx = me.surfaces[0].indices;
				if (base + 2 < idx.size())
				{
					const float* p0 = &me.positions[(size_t)idx[base + 0] * 3];
					const float* p1 = &me.positions[(size_t)idx[base + 1] * 3];
					const float* p2 = &me.positions[(size_t)idx[base + 2] * 3];
					const float k = 1.0f - gs.baryI - gs.baryJ;
					outLocal.m[3] = p0[0] * gs.baryI + p1[0] * gs.baryJ + p2[0] * k;
					outLocal.m[7] = p0[1] * gs.baryI + p1[1] * gs.baryJ + p2[1] * k;
					outLocal.m[11] = p0[2] * gs.baryI + p1[2] * gs.baryJ + p2[2] * k;
					return true;
				}
			}
		}
	}
	return false;
}

// ---------------------------------------------------------------------------
// File resolution for .dfo models & clips

bool ReadFileToVector(const std::string& vfsPath, std::vector<uint8_t>& out)
{
	void* buf = nullptr;
	const long len = FS_ReadFile(vfsPath.c_str(), &buf);
	if (len <= 0 || !buf)
		return false;
	out.assign((const uint8_t*)buf, (const uint8_t*)buf + len);
	FS_FreeFile(buf);
	return true;
}

bool LoadDfoFileCandidates(const char* rawName, std::vector<uint8_t>& outBytes, std::string& outResolvedPath,
						   bool& outWasGla)
{
	outWasGla = false;
	const std::string lower = NormalizePathLower(rawName);
	if (lower.empty())
		return false;
	const bool wantGlm = EndsWith(lower, ".glm");
	outWasGla = EndsWith(lower, ".gla");

	const std::string stem = StripExtension(lower);
	const std::string dataStem = ToDataModelStem(stem);

	std::vector<std::string> candidates;
	if (EndsWith(lower, ".dfo"))
	{
		candidates.push_back(lower);
		if (lower.rfind("models/", 0) == 0)
			candidates.push_back("model/" + lower.substr(7));
	}
	if (wantGlm)
	{
		candidates.push_back(dataStem + "_glm.dfo");
		candidates.push_back(stem + "_glm.dfo");
	}
	candidates.push_back(dataStem + ".dfo");
	if (dataStem != stem)
		candidates.push_back(stem + ".dfo");

	for (const std::string& cand : candidates)
	{
		if (ReadFileToVector(cand, outBytes))
		{
			outResolvedPath = cand;
			return true;
		}
	}
	return false;
}

// Compute fog number for a model origin + radius (same rule as tr_mesh.cpp).
int ComputeDfoFogNum(const vec3_t origin, float radius)
{
	if (tr.refdef.rdflags & RDF_NOWORLDMODEL)
		return 0;
	if (!tr.world || tr.world->numfogs <= 1)
		return 0;
	for (int i = 1; i < tr.world->numfogs; ++i)
	{
		const fog_t* fog = &tr.world->fogs[i];
		if (origin[0] - radius >= fog->bounds[0][0] && origin[0] + radius <= fog->bounds[1][0] &&
			origin[1] - radius >= fog->bounds[0][1] && origin[1] + radius <= fog->bounds[1][1] &&
			origin[2] - radius >= fog->bounds[0][2] && origin[2] + radius <= fog->bounds[1][2])
		{
			return i;
		}
	}
	return 0;
}

uint32_t SelectDfoLod(const dfo_rt::DfoModel& model, const trRefEntity_t* ent, int lodBias)
{
	const size_t numLods = model.dfo.geosets.size();
	if (numLods <= 1)
		return 0;
	if (ent->e.renderfx & RF_G2MINLOD)
		return (uint32_t)(numLods - 1);

	vec3_t diff;
	VectorSubtract(ent->e.origin, tr.viewParms.ori.origin, diff);
	const float dist = VectorLength(diff);
	const float radius = std::max(8.0f, model.dfo.radius);
	int lod = lodBias;
	if (dist > radius * 18.0f)
		lod += 2;
	else if (dist > radius * 9.0f)
		lod += 1;
	if (lod < 0)
		lod = 0;
	if ((size_t)lod >= numLods)
		lod = (int)numLods - 1;
	return (uint32_t)lod;
}

// Resolve shader for (meshSlot, surfIdx) respecting customShader > SkinSlot VARS > model base material.
shader_t* ResolveSurfaceShader(const dfoRenderModel_t* rm, qhandle_t customShader, qhandle_t customSkin,
							   uint32_t meshSlot, uint32_t surfIdx, int32_t baseMatIdx, bool& outHiddenByVariant)
{
	outHiddenByVariant = false;
	if (customShader > 0)
		return R_GetShaderByHandle(customShader);

	int32_t matIdx = baseMatIdx;
	if (customSkin > 0 && (size_t)customSkin < gSkins.size())
	{
		const SkinSlot& sk = gSkins[(size_t)customSkin];
		// Check explicit surface->shader overrides first (synthetic tests).
		if (!sk.surfaceShaders.empty() && meshSlot < rm->model->dfo.geosets[0].size())
		{
			const std::string surfLower = NormalizePathLower(rm->model->dfo.geosets[0][meshSlot].name.c_str());
			for (const auto& kv : sk.surfaceShaders)
			{
				if (kv.first == surfLower)
				{
					if (!kv.second)
					{
						outHiddenByVariant = true;
						return nullptr;
					}
					return kv.second;
				}
			}
		}
		// Apply VARS overrides for each variant name in the skin handle.
		for (const std::string& vname : sk.variantNames)
		{
			const int vIdx = rm->model->FindVariant(vname.c_str());
			if (vIdx < 0)
				continue;
			const dfo_df3::VariantDef& vd = rm->model->ext.variants.variants[(size_t)vIdx];
			if (std::find(vd.hiddenSubtrees.begin(), vd.hiddenSubtrees.end(), meshSlot) != vd.hiddenSubtrees.end())
			{
				outHiddenByVariant = true;
				return nullptr;
			}
			for (const dfo_df3::VariantMaterialOverride& mo : vd.materials)
			{
				if (mo.mesh == meshSlot && mo.surface == surfIdx)
				{
					matIdx = mo.material;
					break;
				}
			}
		}
	}

	if (matIdx >= 0 && (size_t)matIdx < rm->materials.size() && rm->materials[(size_t)matIdx])
		return rm->materials[(size_t)matIdx];
	return tr.defaultShader;
}

// Parse a skin path such as "models/players/kyle/model_blue.skin" or
// "models/players/jedi/head_a1|torso_a1|lower_a1" into VARS variant names.
std::vector<std::string> ParseVariantNamesFromSkinPath(const char* rawName)
{
	std::vector<std::string> out;
	const std::string lower = NormalizePathLower(rawName);
	if (lower.empty())
		return out;

	// Split on '|' (multi-part player skin syntax from cl_rml.cpp / g_client.cpp).
	size_t start = 0;
	while (start <= lower.size())
	{
		size_t bar = lower.find('|', start);
		std::string part = (bar == std::string::npos) ? lower.substr(start) : lower.substr(start, bar - start);
		if (!part.empty())
		{
			// Take basename, strip .skin, and strip leading "model_".
			const size_t slash = part.find_last_of('/');
			if (slash != std::string::npos)
				part = part.substr(slash + 1);
			if (EndsWith(part, ".skin"))
				part.erase(part.size() - 5);
			if (part.rfind("model_", 0) == 0 && part.size() > 6)
				part.erase(0, 6);
			if (!part.empty())
				out.push_back(part);
		}
		if (bar == std::string::npos)
			break;
		start = bar + 1;
	}
	return out;
}

// Build a canonical "models/players/<skel>/<skel>" path for G2API_GetGLAName.
std::string MakeGlaDisplayPath(const dfo_rt::DfoModel& m)
{
	if (!m.ext.skeleton.name.empty())
	{
		std::string s = m.ext.skeleton.name;
		if (s.rfind("models/", 0) != 0)
			s = "models/" + s;
		return s;
	}
	return "*default";
}

// Load all .dfo clips from <dir>/<skel>.clips/*.dfo and synthesize animation.cfg lines.
int SynthesizeAnimCfgFromDfoClips(const char* psCFGFilename, char* psDest, int iDestSize)
{
	if (!psCFGFilename || !*psCFGFilename || !psDest || iDestSize <= 1)
		return 0;

	const std::string lower = NormalizePathLower(psCFGFilename);
	auto cacheIt = gAnimCfgCache.find(lower);
	if (cacheIt != gAnimCfgCache.end())
	{
		const int n = std::min<int>((int)cacheIt->second.size(), iDestSize - 1);
		std::memcpy(psDest, cacheIt->second.data(), (size_t)n);
		psDest[n] = '\0';
		return n;
	}

	// Extract skeleton directory and stem from "models/players/<skel>/animation.cfg".
	const size_t slash = lower.find_last_of('/');
	const std::string dir = (slash != std::string::npos) ? lower.substr(0, slash) : std::string();
	const size_t prevSlash = dir.find_last_of('/');
	const std::string skelStem = (prevSlash != std::string::npos) ? dir.substr(prevSlash + 1) : dir;
	if (skelStem.empty())
		return 0;

	const std::string dataDir = ToDataModelStem(dir);
	const std::string clipDirCandidates[2] = {
		dataDir + "/" + skelStem + ".clips",
		dir + "/" + skelStem + ".clips",
	};

	std::string foundDir;
	char** files = nullptr;
	int numFiles = 0;
	for (const std::string& cand : clipDirCandidates)
	{
		files = FS_ListFiles(cand.c_str(), ".dfo", &numFiles);
		if (files && numFiles > 0)
		{
			foundDir = cand;
			break;
		}
		if (files)
		{
			FS_FreeFileList(files);
			files = nullptr;
		}
	}

	if (!files || numFiles <= 0)
	{
		// Fallback for legacy animation.cfg if present (e.g. partial fixtures).
		void* buf = nullptr;
		const long len = FS_ReadFile(psCFGFilename, &buf);
		if (len <= 0 || !buf)
			return 0;
		const int copyLen = std::min<int>((int)len, iDestSize - 1);
		std::memcpy(psDest, buf, (size_t)copyLen);
		psDest[copyLen] = '\0';
		FS_FreeFile(buf);
		return copyLen;
	}

	std::vector<std::string> sortedFiles;
	sortedFiles.reserve((size_t)numFiles);
	for (int i = 0; i < numFiles; ++i)
	{
		if (files[i] && files[i][0])
			sortedFiles.emplace_back(files[i]);
	}
	FS_FreeFileList(files);
	std::sort(sortedFiles.begin(), sortedFiles.end());

	std::string synth;
	synth.reserve(sortedFiles.size() * 48);

	for (const std::string& fname : sortedFiles)
	{
		const std::string fullPath = foundDir + "/" + fname;
		std::vector<uint8_t> bytes;
		if (!ReadFileToVector(fullPath, bytes))
			continue;
		dfo_anim::Clip clip;
		std::vector<std::string> warnings;
		std::string err;
		if (!dfo_anim::Clip::FromBytes(bytes.data(), bytes.size(), clip, warnings, err, fullPath.c_str()))
			continue;

		// Strip leading "<level>/" prefix so per-level clips match animTable names.
		std::string animName = clip.name;
		const size_t sl = animName.find_last_of('/');
		if (sl != std::string::npos && sl + 1 < animName.size())
			animName = animName.substr(sl + 1);
		// Stitched planets merge per-segment _humanoid_<part> clips into one
		// _humanoid_<planet>.clips/ and remap colliding BOTH_CIN_* slots by filename.
		if (skelStem.rfind("_humanoid_", 0) == 0)
		{
			std::string fileStem = StripExtension(fname);
			for (char& ch : fileStem)
				ch = (char)std::toupper((unsigned char)ch);
			if (!fileStem.empty())
				animName = fileStem;
		}

		const int firstFrame = gNextVirtualFrame;
		const int numFrames = std::max<int>(1, (int)clip.frames);
		gNextVirtualFrame += numFrames + 1;

		RegisteredAnimClip reg;
		reg.skeletonKey = skelStem;
		reg.clipName = animName;
		reg.firstFrame = firstFrame;
		reg.numFrames = numFrames;
		reg.loopFrame = clip.loopFrame;
		reg.fps = clip.IsBackwards() ? -clip.fps : clip.fps;
		reg.clip = std::make_shared<const dfo_anim::Clip>(std::move(clip));
		gAnimClips.push_back(std::move(reg));

		char line[256];
		std::snprintf(line, sizeof(line), "%s\t%d\t%d\t%d\t%.3f\n", animName.c_str(), firstFrame, numFrames,
					  gAnimClips.back().loopFrame, (double)gAnimClips.back().fps);
		synth += line;
	}

	gAnimCfgCache[lower] = synth;
	const int n = std::min<int>((int)synth.size(), iDestSize - 1);
	std::memcpy(psDest, synth.data(), (size_t)n);
	psDest[n] = '\0';
	return n;
}

} // namespace

// ---------------------------------------------------------------------------
// Lifecycle

void WeldDfoModelNormals(dfo_rt::DfoModel& model, float maxAngleDeg)
{
	const float clampedDeg = std::clamp(maxAngleDeg, 0.0f, 180.0f);
	const float cosThresh = std::cos(clampedDeg * (3.14159265358979323846f / 180.0f));

	struct PosKey
	{
		int64_t x, y, z;
		bool operator==(const PosKey& o) const { return x == o.x && y == o.y && z == o.z; }
	};
	struct PosKeyHash
	{
		size_t operator()(const PosKey& k) const noexcept
		{
			uint64_t h = (uint64_t)k.x * 73856093ULL ^ (uint64_t)k.y * 19349663ULL ^ (uint64_t)k.z * 83492791ULL;
			return (size_t)(h ^ (h >> 32));
		}
	};

	for (auto& gs : model.dfo.geosets)
	{
		for (Df2DfoMesh& me : gs)
		{
			const size_t nv = me.VertexCount();
			if (nv < 2 || me.normals.size() < nv * 3)
				continue;

			std::unordered_map<PosKey, std::vector<size_t>, PosKeyHash> buckets;
			buckets.reserve(nv);
			for (size_t i = 0; i < nv; ++i)
			{
				const float* p = &me.positions[i * 3];
				PosKey key{ (int64_t)std::llround(p[0] * 1000.0f), (int64_t)std::llround(p[1] * 1000.0f),
							(int64_t)std::llround(p[2] * 1000.0f) };
				buckets[key].push_back(i);
			}

			std::vector<float> welded = me.normals;
			for (const auto& kv : buckets)
			{
				const auto& ids = kv.second;
				if (ids.size() < 2)
					continue;
				for (size_t a : ids)
				{
					const float* na = &me.normals[a * 3];
					float sx = 0.0f, sy = 0.0f, sz = 0.0f;
					for (size_t b : ids)
					{
						const float* nb = &me.normals[b * 3];
						const float dot = na[0] * nb[0] + na[1] * nb[1] + na[2] * nb[2];
						if (dot >= cosThresh)
						{
							sx += nb[0];
							sy += nb[1];
							sz += nb[2];
						}
					}
					const float len = std::sqrt(sx * sx + sy * sy + sz * sz);
					if (len > 1e-6f)
					{
						welded[a * 3 + 0] = sx / len;
						welded[a * 3 + 1] = sy / len;
						welded[a * 3 + 2] = sz / len;
					}
				}
			}
			me.normals.swap(welded);
		}
	}
}

void ResolveModelShaders(dfoRenderModel_t* rm)
{
	if (!rm || !rm->model)
		return;
	rm->materials.assign(rm->model->dfo.materials.size(), tr.defaultShader);
	if (!tr.defaultShader)
		return;
	for (size_t i = 0; i < rm->model->dfo.materials.size(); ++i)
	{
		const std::string& matName = rm->model->dfo.materials[i];
		if (!matName.empty())
			rm->materials[i] = R_FindShader(matName.c_str(), lightmapsNone, stylesDefault, qtrue);
	}
}

void RE_AnimationCFGs_DeleteAll(void)
{
	gAnimClips.clear();
	gAnimCfgCache.clear();
	gNextVirtualFrame = 1;
}

void RE_BeginRegistration(glconfig_t* glconfigOut)
{
	R_Init();
	*glconfigOut = glConfig;
	tr.viewCluster = -1;
	R_ClearFlares();
	RE_ClearScene();
	tr.registered = qtrue;
	// SHD-17: Defer serial pipeline compiles during map/cgame shader registration
	// so RE_EndRegistration can compile all unique PSOs in parallel on df3Jobs.
	vk_set_pipeline_defer( qtrue );
}

void R_DfoInit(void)
{
	// R_Init() wiped tr.models[] and rebuilt tr.shaders[] (step 4 of map load).
	// Keep gDfoModels, gInstances and gAnimClips alive for server entities
	// spawned between SVModelInit() and R_Init(), re-resolving their shader_t*
	// pointers now that R_InitShaders() has finished.
	gModelHandleByKey.clear();
	gSkins.clear();
	gFramePoses.clear();
	gFramePoseCount = 0;
	gFrameGore.clear();
	gFrameDfoSurfs.clear();
	gFrameGoreSurfs.clear();
	gFrameInstancedSurfs.clear();
	gFrameInstanceData.clear();
	for (auto& rm : gDfoModels)
		ResolveModelShaders(rm.get());
}

void R_DfoShutdown(void)
{
	gDfoModels.clear();
	gModelHandleByKey.clear();
	gSkins.clear();
	gAnimClips.clear();
	gAnimCfgCache.clear();
	gNextVirtualFrame = 1;
	gInstances.clear();
	gDirectDfoGore.clear();
	gGhoul2InfoArray.ResetAll();
	gFramePoses.clear();
	gFramePoseCount = 0;
	gFrameGore.clear();
	gFrameDfoSurfs.clear();
	gFrameGoreSurfs.clear();
	gFrameInstancedSurfs.clear();
	gFrameInstanceData.clear();
	gPrevShipMotion.clear();
	gCurShipMotion.clear();
}

void R_DfoBeginFrame(void)
{
	// Keep gFramePoses vector & inner bone/morph capacities warm across frames (FIX-06).
	gFramePoseCount = 0;
	gFrameGore.clear();
	gFrameDfoSurfs.clear();
	gFrameGoreSurfs.clear();
	gFrameInstancedSurfs.clear();
	gFrameInstanceData.clear();
	gPrevShipMotion.swap(gCurShipMotion);
	gCurShipMotion.clear();
	for (auto& t : gPrevShipMotion)
		t.matched = false;
}

void R_DfoClearForHunk(void)
{
	// Hunk_Clear wipes tr.models[] / shader_t* pointers; drop renderer model
	// tables cleanly so RE_RegisterModel re-registers fresh shader_t* handles.
	gDfoModels.clear();
	gModelHandleByKey.clear();
	gSkins.clear();
	gAnimClips.clear();
	gAnimCfgCache.clear();
	gNextVirtualFrame = 1;
	gInstances.clear();
	gFramePoses.clear();
	gFramePoseCount = 0;
	gPrevShipMotion.clear();
	gCurShipMotion.clear();
	gFrameGore.clear();
	gFrameDfoSurfs.clear();
	gFrameGoreSurfs.clear();
	gFrameInstancedSurfs.clear();
	gFrameInstanceData.clear();
}

// ---------------------------------------------------------------------------
// Model registration & queries (replaces tr_model.cpp & tr_mesh.cpp)

model_t* R_AllocModel(void)
{
	if (tr.numModels >= MAX_MOD_KNOWN)
		return nullptr;
	model_t* mod = (model_t*)R_Hunk_Alloc(sizeof(*mod), h_low);
	mod->index = tr.numModels;
	tr.models[tr.numModels++] = mod;
	return mod;
}

void R_ModelInit(void)
{
	tr.numModels = 0;
	model_t* mod = R_AllocModel();
	if (mod)
	{
		mod->type = MOD_BAD;
		Q_strncpyz(mod->name, "<bad>", sizeof(mod->name));
	}
}

void R_SVModelInit(void)
{
	// Put tr.models[] back into a valid empty state after Hunk_Clear so the
	// server's entity-spawn pass can register .dfo models before R_Init().
	R_ModelInit();
}

model_t* R_GetModelByHandle(qhandle_t index)
{
	if (index < 1 || index >= tr.numModels)
		return tr.models[0];
	return tr.models[index];
}

// Load accompanying <stem>.clip.dfo, precompute rest-pose skin matrices, and
// compute accurate bounds (for skin=1 models, vertices are in model space and
// must be evaluated in rest pose rather than rotated by mesh.node).
static void InitDfoClipRestPoseAndBounds(dfoRenderModel_t* dst, const std::string& resolvedPath)
{
	dst->embeddedClip.reset();
	dst->restSkinMatrices.clear();

	const std::string clipPath = StripExtension(resolvedPath) + ".clip.dfo";
	std::vector<uint8_t> clipBytes;
	if (ReadFileToVector(clipPath, clipBytes))
	{
		dfo_anim::Clip clip;
		std::vector<std::string> cw;
		std::string cerr;
		if (dfo_anim::Clip::FromBytes(clipBytes.data(), clipBytes.size(), clip, cw, cerr, clipPath.c_str()))
			dst->embeddedClip = std::make_shared<const dfo_anim::Clip>(std::move(clip));
	}

	VectorCopy(dst->model->dfo.boundsMin, dst->bounds[0]);
	VectorCopy(dst->model->dfo.boundsMax, dst->bounds[1]);

	if (!dst->model->ext.skin.Empty() && dst->model->skeleton.BoneCount() > 0)
	{
		std::vector<dfo_anim::BonePose> local;
		std::vector<dfo_anim::Mat3x4> world;
		dfo_anim::FillRestPose(dst->model->skeleton, local);
		dfo_anim::ComputeWorldMatrices(dst->model->skeleton, local, world);
		dfo_anim::ComputeSkinMatrices(dst->model->skeleton, world, dst->restSkinMatrices);

		if (!dst->model->dfo.geosets.empty() && !dst->restSkinMatrices.empty())
		{
			vec3_t bmin = { 1e9f, 1e9f, 1e9f };
			vec3_t bmax = { -1e9f, -1e9f, -1e9f };
			bool anyVert = false;
			const auto& gs = dst->model->dfo.geosets[0];
			const auto* skinGs = (!dst->model->ext.skin.geosets.empty()) ? &dst->model->ext.skin.geosets[0] : nullptr;
			for (size_t mIdx = 0; mIdx < gs.size(); ++mIdx)
			{
				const Df2DfoMesh& me = gs[mIdx];
				const size_t nv = me.VertexCount();
				const dfo_df3::MeshSkin* sk = (skinGs && mIdx < skinGs->size()) ? &(*skinGs)[mIdx] : nullptr;
				const uint8_t wc = (sk && sk->weightCount > 0) ? sk->weightCount : 0;
				for (size_t v = 0; v < nv; ++v)
				{
					const float* p = &me.positions[v * 3];
					float sp[3] = { p[0], p[1], p[2] };
					if (wc > 0)
					{
						float acc[3] = { 0.0f, 0.0f, 0.0f };
						float wSum = 0.0f;
						for (uint8_t k = 0; k < wc; ++k)
						{
							const uint16_t bi = sk->joints[v * wc + k];
							const float w = sk->weights[v * wc + k];
							if (w <= 0.0f || bi >= dst->restSkinMatrices.size())
								continue;
							float tp[3];
							TransformPoint(dst->restSkinMatrices[bi], p, tp);
							acc[0] += tp[0] * w;
							acc[1] += tp[1] * w;
							acc[2] += tp[2] * w;
							wSum += w;
						}
						if (wSum > 1e-6f)
						{
							sp[0] = acc[0] / wSum;
							sp[1] = acc[1] / wSum;
							sp[2] = acc[2] / wSum;
						}
					}
					for (int a = 0; a < 3; ++a)
					{
						if (sp[a] < bmin[a]) bmin[a] = sp[a];
						if (sp[a] > bmax[a]) bmax[a] = sp[a];
					}
					anyVert = true;
				}
			}
			if (anyVert)
			{
				VectorCopy(bmin, dst->bounds[0]);
				VectorCopy(bmax, dst->bounds[1]);
			}
		}
	}
}

// PHY-12 / MIG-11: Procedural faceted 3D debris and glass-shard models built in memory
// as standard .dfo meshes (hard face normals for crisp specular glints, zero extra data/ files).
static void AddFlatTri(Df2DfoMesh& mesh,
                       Df2DfoSurface& surf,
                       const float a[3],
                       const float b[3],
                       const float c[3])
{
	const float ab[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	const float ac[3] = { c[0] - a[0], c[1] - a[1], c[2] - a[2] };
	float n[3] = {
		ab[1] * ac[2] - ab[2] * ac[1],
		ab[2] * ac[0] - ab[0] * ac[2],
		ab[0] * ac[1] - ab[1] * ac[0],
	};
	const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
	if (len < 1e-6f)
		return;
	n[0] /= len; n[1] /= len; n[2] /= len;

	const uint32_t base = static_cast<uint32_t>(mesh.positions.size() / 3);
	const float* pts[3] = { a, b, c };
	const float uvs[3][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.5f, 1.0f } };
	for (int i = 0; i < 3; ++i)
	{
		mesh.positions.push_back(pts[i][0]);
		mesh.positions.push_back(pts[i][1]);
		mesh.positions.push_back(pts[i][2]);
		mesh.normals.push_back(n[0]);
		mesh.normals.push_back(n[1]);
		mesh.normals.push_back(n[2]);
		mesh.uvs.push_back(uvs[i][0]);
		mesh.uvs.push_back(uvs[i][1]);
	}
	surf.indices.push_back(base + 0);
	surf.indices.push_back(base + 1);
	surf.indices.push_back(base + 2);
}

static void AddFlatQuad(Df2DfoMesh& mesh,
                        Df2DfoSurface& surf,
                        const float a[3],
                        const float b[3],
                        const float c[3],
                        const float d[3])
{
	AddFlatTri(mesh, surf, a, b, c);
	AddFlatTri(mesh, surf, a, c, d);
}

static void AddPrism(Df2DfoMesh& mesh,
                     Df2DfoSurface& surf,
                     const float (*polyXY)[2],
                     int count,
                     float halfZ)
{
	if (count < 3)
		return;
	float top0[3] = { polyXY[0][0], polyXY[0][1], halfZ };
	float bot0[3] = { polyXY[0][0], polyXY[0][1], -halfZ };
	for (int i = 1; i + 1 < count; ++i)
	{
		float t1[3] = { polyXY[i][0], polyXY[i][1], halfZ };
		float t2[3] = { polyXY[i + 1][0], polyXY[i + 1][1], halfZ };
		AddFlatTri(mesh, surf, top0, t1, t2);

		float b1[3] = { polyXY[i][0], polyXY[i][1], -halfZ };
		float b2[3] = { polyXY[i + 1][0], polyXY[i + 1][1], -halfZ };
		AddFlatTri(mesh, surf, bot0, b2, b1);
	}
	for (int i = 0; i < count; ++i)
	{
		const int nxt = (i + 1) % count;
		float b0[3] = { polyXY[i][0], polyXY[i][1], -halfZ };
		float b1[3] = { polyXY[nxt][0], polyXY[nxt][1], -halfZ };
		float t1[3] = { polyXY[nxt][0], polyXY[nxt][1], halfZ };
		float t0[3] = { polyXY[i][0], polyXY[i][1], halfZ };
		AddFlatQuad(mesh, surf, b0, b1, t1, t0);
	}
}

static bool TryBuildBuiltinDebrisDfo(const std::string& key, std::vector<uint8_t>& outBytes)
{
	static constexpr const char* kPrefix = "builtin/debris/";
	if (key.compare(0, 15, kPrefix) != 0)
		return false;

	const std::string kind = key.substr(15);
	Df2Dfo dfo;
	dfo.materials.push_back("gfx/effects/solidWhite");
	Df2DfoNode root;
	root.name = "root";
	root.parent = -1;
	dfo.nodes.push_back(root);

	Df2DfoMesh mesh;
	mesh.name = kind;
	mesh.node = 0;
	Df2DfoSurface surf;
	surf.material = 0;

	if (kind == "shard_tri")
	{
		const float poly[3][2] = { { -1.0f, -0.72f }, { 1.0f, -0.58f }, { -0.05f, 1.0f } };
		AddPrism(mesh, surf, poly, 3, 1.0f);
	}
	else if (kind == "shard_quad")
	{
		const float poly[4][2] = { { -0.95f, -0.82f }, { 0.88f, -0.68f }, { 1.0f, 0.74f }, { -0.72f, 1.0f } };
		AddPrism(mesh, surf, poly, 4, 1.0f);
	}
	else if (kind == "shard_wedge")
	{
		const float poly[4][2] = { { -1.0f, -0.45f }, { 1.0f, -0.18f }, { 0.82f, 0.32f }, { -0.78f, 0.72f } };
		AddPrism(mesh, surf, poly, 4, 1.0f);
	}
	else if (kind == "metal_plate")
	{
		const float poly[5][2] = {
			{ -1.0f, -0.75f }, { 0.75f, -0.92f }, { 1.0f, 0.15f }, { 0.45f, 0.95f }, { -0.88f, 0.62f }
		};
		AddPrism(mesh, surf, poly, 5, 1.0f);
	}
	else if (kind == "wood_splinter")
	{
		const float poly[4][2] = { { -1.0f, -0.35f }, { 1.0f, -0.08f }, { 0.95f, 0.18f }, { -0.92f, 0.42f } };
		AddPrism(mesh, surf, poly, 4, 1.0f);
	}
	else if (kind == "rock")
	{
		// Faceted irregular 3D rock (8 vertices, 12 crisp angular faces).
		const float v[8][3] = {
			{  1.00f,  0.08f,  0.12f },
			{ -0.95f,  0.15f, -0.08f },
			{  0.10f,  0.96f,  0.14f },
			{ -0.18f, -0.98f, -0.12f },
			{  0.16f,  0.12f,  1.00f },
			{ -0.14f, -0.10f, -0.96f },
			{  0.68f, -0.64f,  0.48f },
			{ -0.66f,  0.58f, -0.52f },
		};
		AddFlatTri(mesh, surf, v[4], v[0], v[2]);
		AddFlatTri(mesh, surf, v[4], v[2], v[1]);
		AddFlatTri(mesh, surf, v[4], v[1], v[3]);
		AddFlatTri(mesh, surf, v[4], v[3], v[6]);
		AddFlatTri(mesh, surf, v[4], v[6], v[0]);
		AddFlatTri(mesh, surf, v[5], v[2], v[0]);
		AddFlatTri(mesh, surf, v[5], v[7], v[2]);
		AddFlatTri(mesh, surf, v[5], v[1], v[7]);
		AddFlatTri(mesh, surf, v[5], v[3], v[1]);
		AddFlatTri(mesh, surf, v[5], v[6], v[3]);
		AddFlatTri(mesh, surf, v[5], v[0], v[6]);
		AddFlatTri(mesh, surf, v[2], v[7], v[1]);
	}
	else
	{
		return false;
	}

	if (surf.indices.empty())
		return false;

	mesh.surfaces.push_back(std::move(surf));
	mesh.radius = 1.75f;
	dfo.geosets.resize(1);
	dfo.geosets[0].push_back(std::move(mesh));
	dfo.radius = 1.75f;
	df2Dfo_Bounds(dfo, dfo.boundsMin, dfo.boundsMax);

	std::string err;
	return df2Dfo_Write(dfo, outBytes, err);
}

qhandle_t RE_RegisterModel(const char* name)
{
	if (!name || !name[0])
	{
		CL_RefPrintf(PRINT_DEVELOPER, "RE_RegisterModel: NULL name\n");
		return 0;
	}
	if (std::strlen(name) >= MAX_QPATH)
	{
		CL_RefPrintf(PRINT_WARNING, "RE_RegisterModel: model name exceeds MAX_QPATH (%s)\n", name);
		return 0;
	}

	// Inline brush models (*1, *2, ...) belong to the loaded world.
	if (name[0] == '*')
	{
		for (int i = 1; i < tr.numModels; ++i)
		{
			if (tr.models[i] && Q_stricmp(tr.models[i]->name, name) == 0)
				return i;
		}
		return 0;
	}

	const std::string key = NormalizePathLower(name);
	auto it = gModelHandleByKey.find(key);
	if (it != gModelHandleByKey.end() && it->second > 0 && it->second < tr.numModels)
		return it->second;

	std::vector<uint8_t> bytes;
	std::string resolved;
	bool wasGla = false;
	const bool isBuiltinDebris = TryBuildBuiltinDebrisDfo(key, bytes);
	const bool loadedBytes = isBuiltinDebris
		? (resolved = key, true)
		: LoadDfoFileCandidates(name, bytes, resolved, wasGla);

	// Skeleton-only .gla precache request (e.g. "models/players/_humanoid/_humanoid.gla"):
	// register a lightweight skeleton handle so G_ParseAnimFileSet gets a non-zero index.
	if (!loadedBytes && wasGla)
	{
		const std::string stem = StripExtension(key);
		const size_t sl = stem.find_last_of('/');
		const std::string skelStem = (sl != std::string::npos) ? stem.substr(sl + 1) : stem;
		const std::string dataDir = ToDataModelStem((sl != std::string::npos) ? stem.substr(0, sl) : std::string());
		int numFiles = 0;
		char** files = FS_ListFiles((dataDir + "/" + skelStem + ".clips").c_str(), ".dfo", &numFiles);
		if (!files || numFiles <= 0)
		{
			if (files)
				FS_FreeFileList(files);
			const std::string rawDir = (sl != std::string::npos) ? stem.substr(0, sl) : std::string();
			files = FS_ListFiles((rawDir + "/" + skelStem + ".clips").c_str(), ".dfo", &numFiles);
		}
		const bool hasClips = (files && numFiles > 0);
		if (files)
			FS_FreeFileList(files);
		if (!hasClips)
			return 0;

		model_t* mod = R_AllocModel();
		if (!mod)
			return 0;
		auto rm = std::make_unique<dfoRenderModel_t>();
		rm->isSkeletonOnly = true;
		rm->skeletonPath = StripExtension(key);
		Q_strncpyz(mod->name, name, sizeof(mod->name));
		mod->type = MOD_DFO;
		mod->data.dfo = rm.get();
		mod->numLods = 0;
		gDfoModels.push_back(std::move(rm));
		gModelHandleByKey[key] = mod->index;
		return mod->index;
	}

	if (!loadedBytes)
	{
		CL_RefPrintf(PRINT_DEVELOPER, "RE_RegisterModel: could not load .dfo for '%s'\n", name);
		return 0;
	}

	auto dfoModel = std::make_shared<dfo_rt::DfoModel>();
	std::vector<std::string> warnings;
	std::string err;
	if (!dfo_rt::DfoModel::LoadFromBytes(bytes.data(), bytes.size(), *dfoModel, warnings, err, resolved.c_str()))
	{
		CL_RefPrintf(PRINT_WARNING, "RE_RegisterModel: invalid .dfo '%s': %s\n", resolved.c_str(), err.c_str());
		return 0;
	}
	for (const std::string& w : warnings)
		CL_RefPrintf(PRINT_WARNING, "%s\n", w.c_str());

	if (!isBuiltinDebris && r_weldModelNormals && r_weldModelNormals->integer)
	{
		const float angleDeg = r_weldModelNormalsAngle ? r_weldModelNormalsAngle->value : 60.0f;
		WeldDfoModelNormals(*dfoModel, angleDeg);
	}

	model_t* mod = R_AllocModel();
	if (!mod)
	{
		CL_RefPrintf(PRINT_WARNING, "RE_RegisterModel: MAX_MOD_KNOWN exceeded for '%s'\n", name);
		return 0;
	}

	auto rm = std::make_unique<dfoRenderModel_t>();
	rm->model = dfoModel;
	rm->skeletonPath = MakeGlaDisplayPath(*dfoModel);
	rm->resolvedVfsPath = NormalizePathLower(resolved.c_str());
	rm->registeredKey = key;
	ResolveModelShaders(rm.get());
	EnsureDfoGpuBuffers(rm.get());

	InitDfoClipRestPoseAndBounds(rm.get(), resolved);

	// ENG-58 / ENG-66 (BUG-22): Scan LOD0 meshes once for ship engine-glow / thruster nozzles
	// using connected triangle islands so multi-grille and twin-nacelle spacecraft
	// place nozzles strictly inside each actual engine housing without AABB drift.
	{
		auto hasSub = [](const std::string& hay, const char* needle) -> bool {
			const std::string low = NormalizePathLower(hay.c_str());
			return low.find(needle) != std::string::npos;
		};
		const auto& dfoData = dfoModel->dfo;
		if (!dfoData.geosets.empty()) {
			const auto& meshes = dfoData.geosets[0];
			for (const auto& m : meshes) {
				const size_t nv = m.VertexCount();
				if (nv < 3) continue;
				if (hasSub(m.name, "headlight") || hasSub(m.name, "beacon") || hasSub(m.name, "cockpit")) continue;
				const bool isGlowMesh = hasSub(m.name, "ion_glow") || hasSub(m.name, "engine_glow") || hasSub(m.name, "thruster");
				if (!isGlowMesh) continue;

				std::vector<uint32_t> parent(nv);
				for (size_t i = 0; i < nv; ++i) parent[i] = static_cast<uint32_t>(i);
				auto findRoot = [&](uint32_t x) {
					while (parent[x] != x) { parent[x] = parent[parent[x]]; x = parent[x]; }
					return x;
				};
				auto unite = [&](uint32_t a, uint32_t b) {
					a = findRoot(a); b = findRoot(b);
					if (a != b) parent[a] = b;
				};
				for (const auto& s : m.surfaces) {
					for (size_t k = 0; k + 2 < s.indices.size(); k += 3) {
						const uint32_t i0 = s.indices[k], i1 = s.indices[k + 1], i2 = s.indices[k + 2];
						if (i0 < nv && i1 < nv && i2 < nv) {
							unite(i0, i1);
							unite(i1, i2);
						}
					}
				}
				if (nv <= 512) {
					for (size_t i = 0; i < nv; ++i) {
						const float xi = m.positions[i * 3], yi = m.positions[i * 3 + 1], zi = m.positions[i * 3 + 2];
						for (size_t j = i + 1; j < nv; ++j) {
							const float dx = xi - m.positions[j * 3];
							const float dy = yi - m.positions[j * 3 + 1];
							const float dz = zi - m.positions[j * 3 + 2];
							if (dx * dx + dy * dy + dz * dz <= 16.0f)
								unite(static_cast<uint32_t>(i), static_cast<uint32_t>(j));
						}
					}
				}

				struct Island {
					float mn[3] = { 1e9f, 1e9f, 1e9f };
					float mx[3] = { -1e9f, -1e9f, -1e9f };
					std::vector<uint32_t> vertIndices;
				};
				std::unordered_map<uint32_t, Island> islands;
				for (size_t i = 0; i < nv; ++i) {
					Island& isl = islands[findRoot(static_cast<uint32_t>(i))];
					for (int c = 0; c < 3; ++c) {
						const float v = m.positions[i * 3 + c];
						isl.mn[c] = std::min(isl.mn[c], v);
						isl.mx[c] = std::max(isl.mx[c], v);
					}
					isl.vertIndices.push_back(static_cast<uint32_t>(i));
				}

				std::vector<Island> sortedIslands;
				sortedIslands.reserve(islands.size());
				for (auto& kv : islands) {
					if (kv.second.vertIndices.size() >= 3) sortedIslands.push_back(std::move(kv.second));
				}
				std::sort(sortedIslands.begin(), sortedIslands.end(), [](const Island& a, const Island& b) {
					return (a.mn[1] + a.mx[1]) < (b.mn[1] + b.mx[1]);
				});

				bool hasMeshColor = false;
				float meshColorRgb[3] = { 0.0f, 0.0f, 0.0f };
				for (const auto& s : m.surfaces) {
					if (s.material < 0 || (size_t)s.material >= rm->materials.size()) continue;
					const shader_t* sh = rm->materials[(size_t)s.material];
					if (!sh || sh == tr.defaultShader) continue;
					const shaderStage_t* pickedStage = nullptr;
					for (int st = 0; st < MAX_SHADER_STAGES; ++st) {
						const shaderStage_t* stg = sh->stages[st];
						if (!stg || !stg->active) continue;
						if (stg->glow && stg->bundle[0].image[0] && stg->bundle[0].image[0]->imgName[0]) {
							pickedStage = stg;
							break;
						}
						if (!pickedStage && !stg->bundle[0].isLightmap && stg->bundle[0].image[0] && stg->bundle[0].image[0]->imgName[0]) {
							pickedStage = stg;
						}
					}
					if (!pickedStage) continue;
					float tint[3] = { 1.0f, 1.0f, 1.0f };
					if (pickedStage->bundle[0].rgbGen == CGEN_CONST) {
						tint[0] = pickedStage->bundle[0].constantColor[0] * (1.0f / 255.0f);
						tint[1] = pickedStage->bundle[0].constantColor[1] * (1.0f / 255.0f);
						tint[2] = pickedStage->bundle[0].constantColor[2] * (1.0f / 255.0f);
					}
					byte* pic = nullptr;
					int pw = 0, ph = 0;
					R_LoadImage(pickedStage->bundle[0].image[0]->imgName, &pic, &pw, &ph);
					if (pic) {
						hasMeshColor = df3::volumetric::ExtractNozzleColorFromRgba8(pic, pw, ph, tint, meshColorRgb);
						R_ImageFreePixels(pic);
						if (hasMeshColor) break;
					}
				}

				const bool isIon = hasSub(m.name, "ion");
				const int style = isIon
					? static_cast<int>(df3::volumetric::ThrusterStyle::IonCyan)
					: static_cast<int>(df3::volumetric::ThrusterStyle::AfterburnerOrange);

				for (const Island& isl : sortedIslands) {
					float halfW = 8.0f, halfH = 8.0f, rectness = 0.0f;
					df3::volumetric::ClassifyNozzleShape(
						m.positions.data(), isl.vertIndices.data(), isl.vertIndices.size(),
						halfW, halfH, rectness);

					const float radRight = Com_Clamp(6.0f, 120.0f, halfW * 0.86f);
					const float radUp    = Com_Clamp(6.0f, 45.0f, halfH * 0.88f);
					const float minR = std::min(radRight, radUp);
					const float maxR = std::max(radRight, radUp);

					dfoRenderModel_t::AutoThruster at{};
					at.localPos[0] = isl.mn[0] - 4.0f;
					at.localPos[1] = 0.5f * (isl.mn[1] + isl.mx[1]);
					at.localPos[2] = 0.5f * (isl.mn[2] + isl.mx[2]);
					at.localDir[0] = -1.0f; at.localDir[1] = 0.0f; at.localDir[2] = 0.0f;
					at.radius = 0.5f * (radRight + radUp);
					at.radiusRight = radRight;
					at.radiusUp = radUp;
					at.rectness = rectness;
					at.length = Com_Clamp(40.0f, 165.0f, minR * 5.2f + maxR * 0.55f);
					at.throttle = (rectness > 0.5f) ? 0.82f : 0.85f;
					at.style = style;
					at.hasCustomColor = hasMeshColor;
					if (hasMeshColor) {
						at.colorRgb[0] = meshColorRgb[0];
						at.colorRgb[1] = meshColorRgb[1];
						at.colorRgb[2] = meshColorRgb[2];
					}
					rm->autoThrusters.push_back(at);
				}
			}
			if (rm->autoThrusters.empty()) {
				for (const auto& m : meshes) {
					if (m.positions.size() < 9 || !hasSub(m.name, "pod")) continue;
					bool hasEngineMat = false;
					for (const auto& s : m.surfaces) {
						if (s.material >= 0 && (size_t)s.material < dfoData.materials.size()
							&& hasSub(dfoData.materials[(size_t)s.material], "engine")) {
							hasEngineMat = true;
							break;
						}
					}
					if (!hasEngineMat) continue;
					float mn[3] = { 1e9f, 1e9f, 1e9f }, mx[3] = { -1e9f, -1e9f, -1e9f };
					for (size_t vi = 0; vi + 2 < m.positions.size(); vi += 3) {
						for (int k = 0; k < 3; ++k) {
							mn[k] = std::min(mn[k], m.positions[vi + k]);
							mx[k] = std::max(mx[k], m.positions[vi + k]);
						}
					}
					const float rad = Com_Clamp(12.0f, 28.0f, (mx[2] - mn[2]) * 0.14f);
					dfoRenderModel_t::AutoThruster at{};
					at.localPos[0] = mn[0] - 4.0f;
					at.localPos[1] = 0.5f * (mn[1] + mx[1]);
					at.localPos[2] = 0.5f * (mn[2] + mx[2]);
					at.localDir[0] = -1.0f; at.localDir[1] = 0.0f; at.localDir[2] = 0.0f;
					at.radius = rad; at.radiusRight = rad; at.radiusUp = rad; at.rectness = 0.0f;
					at.length = rad * 6.8f; at.throttle = 0.90f;
					at.style = static_cast<int>(df3::volumetric::ThrusterStyle::AfterburnerOrange);
					rm->autoThrusters.push_back(at);
				}
			}
		}
	}

	Q_strncpyz(mod->name, name, sizeof(mod->name));
	mod->type = MOD_DFO;
	mod->dataSize = (int)bytes.size();
	mod->data.dfo = rm.get();
	mod->numLods = (int)dfoModel->dfo.geosets.size();

	gDfoModels.push_back(std::move(rm));
	gModelHandleByKey[key] = mod->index;
	return mod->index;
}

qhandle_t RE_RegisterServerModel(const char* name)
{
	return RE_RegisterModel(name);
}

static void RebindInstancesForModel(const dfoRenderModel_t* rm)
{
	if (!rm || !rm->model)
		return;
	for (auto& up : gInstances)
	{
		DfoG2Instance* inst = up.get();
		if (!inst || inst->renderModel != rm)
			continue;

		std::string prevVariantName;
		if (inst->rt.model && inst->rt.activeVariant >= 0 &&
			(size_t)inst->rt.activeVariant < inst->rt.model->ext.variants.variants.size())
		{
			prevVariantName = inst->rt.model->ext.variants.variants[(size_t)inst->rt.activeVariant].name;
		}

		const float savedRateK = inst->rt.blender.rateK;
		inst->rt.Init(rm->model);
		inst->rt.blender.rateK = savedRateK;

		if (!prevVariantName.empty())
		{
			const int newVar = rm->model->FindVariant(prevVariantName.c_str());
			if (newVar >= 0)
				inst->rt.activeVariant = newVar;
		}

		for (BoltSlot& bolt : inst->bolts)
		{
			if (!bolt.active || bolt.name.empty())
				continue;
			bolt.pointIndex = rm->model->FindPoint(bolt.name.c_str());
			bolt.boneIndex = (bolt.pointIndex < 0)
				? ResolveBoneIndex(rm->model->skeleton, bolt.name.c_str())
				: -1;
		}
		inst->lastEvalTimeUs = -1;
	}
}

qboolean RE_ReloadModelByPath(const char* vfsPath)
{
	if (!vfsPath || !vfsPath[0] || !tr.inited)
		return qfalse;

	const std::string normVfsPath = NormalizePathLower(vfsPath);
	const std::string targetStem = ToDataModelStem(StripExtension(normVfsPath));
	if (targetStem.empty())
		return qfalse;

	auto matchesRenderModel = [&](const dfoRenderModel_t* rm) -> bool {
		if (!rm || rm->isSkeletonOnly || !rm->model)
			return false;
		if (!rm->resolvedVfsPath.empty() && rm->resolvedVfsPath == normVfsPath)
			return true;
		if (!rm->resolvedVfsPath.empty() &&
			ToDataModelStem(StripExtension(rm->resolvedVfsPath)) == targetStem)
			return true;
		if (!rm->registeredKey.empty() &&
			ToDataModelStem(StripExtension(rm->registeredKey)) == targetStem)
			return true;
		return false;
	};

	std::vector<dfoRenderModel_t*> matchedModels;
	for (auto& up : gDfoModels)
	{
		if (matchesRenderModel(up.get()))
			matchedModels.push_back(up.get());
	}

	std::vector<qhandle_t> handles;
	for (int h = 1; h < tr.numModels; ++h)
	{
		if (!tr.models[h] || tr.models[h]->type != MOD_DFO)
			continue;
		auto* rm = static_cast<dfoRenderModel_t*>(tr.models[h]->data.dfo);
		if (matchesRenderModel(rm))
		{
			handles.push_back(h);
			if (std::find(matchedModels.begin(), matchedModels.end(), rm) == matchedModels.end())
				matchedModels.push_back(rm);
		}
	}

	if (matchedModels.empty())
		return qfalse;

	std::vector<uint8_t> bytes;
	if (!ReadFileToVector(vfsPath, bytes) || bytes.empty())
	{
		CL_RefPrintf(PRINT_WARNING, "HotReload: unreadable .dfo '%s' - keeping last-known-good\n", vfsPath);
		return qfalse;
	}

	auto dfoModel = std::make_shared<dfo_rt::DfoModel>();
	std::vector<std::string> warnings;
	std::string err;
	if (!dfo_rt::DfoModel::LoadFromBytes(bytes.data(), bytes.size(), *dfoModel, warnings, err, vfsPath))
	{
		CL_RefPrintf(PRINT_WARNING, "HotReload: invalid .dfo '%s' (%s) - keeping last-known-good\n",
			vfsPath, err.c_str());
		return qfalse;
	}
	for (const std::string& w : warnings)
		CL_RefPrintf(PRINT_WARNING, "%s\n", w.c_str());

	if (r_weldModelNormals && r_weldModelNormals->integer)
	{
		const float angleDeg = r_weldModelNormalsAngle ? r_weldModelNormalsAngle->value : 60.0f;
		WeldDfoModelNormals(*dfoModel, angleDeg);
	}

	// BUG-5: clear negative image cache and refresh any previously-registered shaders
	// whose .dfm was just created/updated alongside the .dfo.
	R_ForgetMissingImages();
	for (const std::string& matName : dfoModel->dfo.materials)
	{
		if (matName.empty())
			continue;
		const std::string dfmPath = df3::dfm::MaterialPath(matName);
		if (!dfmPath.empty() && FS_FileExists(dfmPath.c_str()))
			RE_ReloadMaterialByPath(dfmPath.c_str());
	}

	int reloaded = 0;
	for (dfoRenderModel_t* rm : matchedModels)
	{
		if (!rm)
			continue;
		rm->model = dfoModel;
		rm->skeletonPath = MakeGlaDisplayPath(*dfoModel);
		rm->resolvedVfsPath = normVfsPath;
		ResolveModelShaders(rm);
		InvalidateDfoGpuBuffers(rm);
		EnsureDfoGpuBuffers(rm);
		InitDfoClipRestPoseAndBounds(rm, vfsPath);
		RebindInstancesForModel(rm);
		++reloaded;
	}

	for (qhandle_t h : handles)
	{
		if (h > 0 && h < tr.numModels && tr.models[h])
		{
			tr.models[h]->dataSize = static_cast<int>(bytes.size());
			tr.models[h]->numLods = static_cast<int>(dfoModel->dfo.geosets.size());
		}
	}

	if (reloaded > 0 && vk.device != VK_NULL_HANDLE)
	{
		vk_flush_staging_buffer(qfalse);
	}

	CL_RefPrintf(PRINT_ALL, "HotReload: reloaded model '%s' (%d slot%s)\n",
		vfsPath, reloaded, reloaded == 1 ? "" : "s");
	return reloaded > 0 ? qtrue : qfalse;
}

int R_LerpTag(orientation_t* tag, qhandle_t handle, int startFrame, int endFrame, float frac, const char* tagName)
{
	AxisClear(tag->axis);
	VectorClear(tag->origin);
	const dfoRenderModel_t* rm = GetDfoRenderModel(handle);
	if (!rm || !rm->model || !tagName || !*tagName)
		return qfalse;

	const dfo_rt::DfoModel& m = *rm->model;
	const int ptIdx = m.FindPoint(tagName);
	const int boneIdx = (ptIdx < 0) ? ResolveBoneIndex(m.skeleton, tagName) : -1;
	if (ptIdx < 0 && boneIdx < 0)
		return qfalse;

	std::vector<dfo_anim::BonePose> local;
	dfo_anim::FillRestPose(m.skeleton, local);
	if (rm->embeddedClip && rm->embeddedClip->fps > 0.0f)
	{
		const float frameF = (float)startFrame + ((float)endFrame - (float)startFrame) * frac;
		const float tSec = std::max(0.0f, frameF / rm->embeddedClip->fps);
		const dfo_anim::ClipBinding bind = dfo_anim::ClipBinding::Bind(*rm->embeddedClip, m.skeleton);
		dfo_anim::SampleClip(*rm->embeddedClip, bind, m.skeleton, tSec, local, false);
	}
	std::vector<dfo_anim::Mat3x4> world;
	dfo_anim::ComputeWorldMatrices(m.skeleton, local, world);

	dfo_anim::Mat3x4 mat;
	if (ptIdx >= 0)
		dfo_anim::EvaluatePoint(m.dfo.points[(size_t)ptIdx], world, mat);
	else
		mat = world[(size_t)boneIdx];

	tag->origin[0] = mat.m[3];
	tag->origin[1] = mat.m[7];
	tag->origin[2] = mat.m[11];
	tag->axis[0][0] = mat.m[0];
	tag->axis[0][1] = mat.m[4];
	tag->axis[0][2] = mat.m[8];
	tag->axis[1][0] = mat.m[1];
	tag->axis[1][1] = mat.m[5];
	tag->axis[1][2] = mat.m[9];
	tag->axis[2][0] = mat.m[2];
	tag->axis[2][1] = mat.m[6];
	tag->axis[2][2] = mat.m[10];
	return qtrue;
}

void R_ModelBounds(qhandle_t handle, vec3_t mins, vec3_t maxs)
{
	const model_t* model = R_GetModelByHandle(handle);
	if (model->type == MOD_BRUSH && model->data.bmodel)
	{
		VectorCopy(model->data.bmodel->bounds[0], mins);
		VectorCopy(model->data.bmodel->bounds[1], maxs);
		return;
	}
	if (model->type == MOD_DFO && model->data.dfo)
	{
		const auto* rm = static_cast<const dfoRenderModel_t*>(model->data.dfo);
		VectorCopy(rm->bounds[0], mins);
		VectorCopy(rm->bounds[1], maxs);
		return;
	}
	VectorClear(mins);
	VectorClear(maxs);
}

void RE_GetModelBounds(refEntity_t* refEnt, vec3_t bounds1, vec3_t bounds2)
{
	if (!refEnt)
	{
		VectorClear(bounds1);
		VectorClear(bounds2);
		return;
	}
	if (refEnt->hModel > 0)
	{
		R_ModelBounds(refEnt->hModel, bounds1, bounds2);
		return;
	}
	if (refEnt->ghoul2 && refEnt->ghoul2->size() > 0 && (*refEnt->ghoul2)[0].mModel > 0)
	{
		R_ModelBounds((*refEnt->ghoul2)[0].mModel, bounds1, bounds2);
		return;
	}
	VectorClear(bounds1);
	VectorClear(bounds2);
}

void R_Modellist_f(void)
{
	int total = 0;
	for (int i = 1; i < tr.numModels; ++i)
	{
		const model_t* mod = tr.models[i];
		if (!mod)
			continue;
		const char* kind = (mod->type == MOD_BRUSH) ? "BRUSH" : (mod->type == MOD_DFO ? "DFO" : "BAD");
		CL_RefPrintf(PRINT_ALL, "%8i [%s] %s\n", mod->dataSize, kind, mod->name);
		total += mod->dataSize;
	}
	CL_RefPrintf(PRINT_ALL, "%8i : Total .dfo/brush models (%i)\n", total, tr.numModels - 1);
}

// ---------------------------------------------------------------------------
// VARS Skin registry (replaces tr_skin.cpp)

void R_InitSkins(void)
{
	gSkins.clear();
	gSkins.emplace_back(); // slot 0 = invalid/default
	gSkins[0].name = "<default>";
}

qhandle_t RE_RegisterSkin(const char* name)
{
	if (!name || !name[0])
		return 0;
	if (gSkins.empty())
		R_InitSkins();

	const std::string key = NormalizePathLower(name);
	for (size_t i = 1; i < gSkins.size(); ++i)
	{
		if (gSkins[i].name == key)
			return (qhandle_t)i;
	}
	if (gSkins.size() >= MAX_SKINS)
	{
		CL_RefPrintf(PRINT_WARNING, "RE_RegisterSkin: MAX_SKINS hit for '%s'\n", name);
		return 0;
	}

	SkinSlot slot;
	slot.name = key;
	slot.variantNames = ParseVariantNamesFromSkinPath(name);

	// Reject obviously bogus empty variant names (e.g. "models/players//model_default.skin").
	if (slot.variantNames.empty() || key.find("//") != std::string::npos)
		return 0;

	// Validate requested VARS variant(s) against the target model's .dfo so
	// missing skins return 0 without taking a handle slot (required for
	// multi-part skin fallback to model_default).
	const std::string firstPart = (key.find('|') != std::string::npos) ? key.substr(0, key.find('|')) : key;
	const size_t lastSlash = firstPart.find_last_of('/');
	if (lastSlash != std::string::npos)
	{
		const std::string dir = firstPart.substr(0, lastSlash);
		const dfo_rt::DfoModel* checkModel = nullptr;
		dfo_rt::DfoModel tmpModel;

		const std::string loadedKey = dir + "/model.glm";
		const std::string loadedDfoKey = dir + "/model.dfo";
		auto itLoaded = gModelHandleByKey.find(loadedKey);
		if (itLoaded == gModelHandleByKey.end())
			itLoaded = gModelHandleByKey.find(loadedDfoKey);
		if (itLoaded != gModelHandleByKey.end())
		{
			if (const dfoRenderModel_t* rm = GetDfoRenderModel(itLoaded->second))
				checkModel = rm->model.get();
		}

		if (!checkModel)
		{
			std::vector<uint8_t> bytes;
			std::string resolved;
			bool wasGla = false;
			if (LoadDfoFileCandidates((dir + "/model.dfo").c_str(), bytes, resolved, wasGla))
			{
				std::vector<std::string> w;
				std::string err;
				if (dfo_rt::DfoModel::LoadFromBytes(bytes.data(), bytes.size(), tmpModel, w, err, resolved.c_str()))
					checkModel = &tmpModel;
			}
		}

		if (!checkModel)
			return 0;

		bool matched = false;
		if (!checkModel->ext.variants.variants.empty())
		{
			for (const std::string& vn : slot.variantNames)
			{
				if (checkModel->FindVariant(vn.c_str()) >= 0)
				{
					matched = true;
					break;
				}
			}
		}
		else
		{
			for (const std::string& vn : slot.variantNames)
			{
				if (vn == "default" || vn == "model_default")
				{
					matched = true;
					break;
				}
			}
		}
		if (!matched)
			return 0;
	}

	const qhandle_t h = (qhandle_t)gSkins.size();
	gSkins.push_back(std::move(slot));
	return h;
}

void R_SkinList_f(void)
{
	for (size_t i = 1; i < gSkins.size(); ++i)
		CL_RefPrintf(PRINT_ALL, "%3zu: %s\n", i, gSkins[i].name.c_str());
	CL_RefPrintf(PRINT_ALL, "%zu skins registered (VARS)\n", gSkins.size() > 0 ? gSkins.size() - 1 : 0);
}

int RE_GetAnimationCFG(const char* psCFGFilename, char* psDest, int iDestSize)
{
	return SynthesizeAnimCfgFromDfoClips(psCFGFilename, psDest, iDestSize);
}

// ---------------------------------------------------------------------------
// ENG-44 (BUG-12): Character & Dynamic .dfo Shadow Submission Helpers

static bool CanCastDfoEntityShadow(const trRefEntity_t* ent)
{
	if (!ent || !tr.buildShadowLists)
		return false;
	if (!r_characterShadows || !r_characterShadows->integer)
		return false;
	if (ent->e.renderfx & (RF_FIRST_PERSON | RF_DEPTHHACK | RF_NOSHADOW | RF_VOLUMETRIC | RF_HOLOGRAM | RF_ALPHA_FADE))
		return false;
	if ((ent->e.renderfx & RF_FORCE_ENT_ALPHA) && ent->e.shaderRGBA[3] < 128)
		return false;
	return true;
}

static bool CanCastDfoShaderShadow(const shader_t* sh)
{
	if (!sh || sh->isSky)
		return false;
	if (sh->surfaceFlags & (SURF_NODRAW | SURF_SKY))
		return false;
	if (sh->liquidType != LIQUID_NONE)
		return false;
	if (sh->sort == (float)SS_DECAL || sh->sort > (float)SS_SEE_THROUGH)
		return false;
	return true;
}

static void ComputeDfoShadowWorldBounds(const trRefEntity_t* ent,
										const dfoRenderModel_t* rm,
										const dfo_anim::Mat3x4* localTransform,
										float pad,
										vec3_t outMins,
										vec3_t outMaxs)
{
	vec3_t localMin, localMax;
	if (localTransform)
	{
		float axis3[3][3] = {
			{ localTransform->m[0], localTransform->m[4], localTransform->m[8] },
			{ localTransform->m[1], localTransform->m[5], localTransform->m[9] },
			{ localTransform->m[2], localTransform->m[6], localTransform->m[10] },
		};
		const float orig3[3] = { localTransform->m[3], localTransform->m[7], localTransform->m[11] };
		df3::char_shadows::ComputeEntityWorldAabb(orig3, axis3, rm->bounds[0], rm->bounds[1], localMin, localMax);
	}
	else
	{
		VectorCopy(rm->bounds[0], localMin);
		VectorCopy(rm->bounds[1], localMax);
	}
	if (pad > 0.0f)
	{
		for (int a = 0; a < 3; ++a)
		{
			localMin[a] -= pad;
			localMax[a] += pad;
		}
	}
	df3::char_shadows::ComputeEntityWorldAabb(ent->e.origin, ent->e.axis, localMin, localMax, outMins, outMaxs);
}

static void RegisterDfoShadowSurf(surfaceType_t* surf,
								  int entityNum,
								  shader_t* sh,
								  int fogNum,
								  const vec3_t worldMins,
								  const vec3_t worldMaxs,
								  bool allowSunCascades)
{
	dlight_t* const savedLight = tr.light;

	for (uint32_t li = 0; li < tr.viewParms.num_dlights; ++li)
	{
		dlight_t* dl = &tr.viewParms.dlights[li];
		if (R_CullDlight(dl) == CULL_OUT)
			continue;
		if (!df3::char_shadows::AabbIntersectsLightWorld(
				worldMins, worldMaxs, dl->origin, dl->origin2, dl->radius, dl->linear != qfalse))
		{
			continue;
		}
		const uint8_t faceMask = ShadowCubeFaceMask(dl->origin, worldMins, worldMaxs);
		if (faceMask == 0)
			continue;
		tr.light = dl;
		R_AddShadowSurf(surf, entityNum, sh, fogNum, faceMask);
	}

	if (allowSunCascades)
	{
		for (int c = 0; c < tr.viewParms.num_sunCascades; ++c)
		{
			dlight_t* dl = &tr.viewParms.sunCascade[c];
			if (!df3::char_shadows::AabbIntersectsLightWorld(
					worldMins, worldMaxs, dl->origin, dl->origin2, dl->radius, true))
			{
				continue;
			}
			tr.light = dl;
			R_AddShadowSurf(surf, entityNum, sh, fogNum, 0x3Fu);
		}

		if (tr.viewParms.hasDynSunShadow)
		{
			dlight_t* dl = &tr.viewParms.dynSunCascade;
			if (df3::char_shadows::AabbIntersectsLightWorld(
					worldMins, worldMaxs, dl->origin, dl->origin2, dl->radius, true))
			{
				tr.light = dl;
				R_AddShadowSurf(surf, entityNum, sh, fogNum, 0x3Fu);
			}
		}
	}

	tr.light = savedLight;
}

static void RecordDfoContactShadow(const trRefEntity_t* ent, const dfoRenderModel_t* rm, bool originAtFeet = false)
{
	if (!ent || !rm)
		return;
	if (!r_characterContactShadow || !r_characterContactShadow->integer)
		return;
	if (tr.viewParms.portalView != PV_NONE || (tr.refdef.rdflags & RDF_SKYBOXPORTAL))
		return;
	if (ent->e.renderfx & (RF_FIRST_PERSON | RF_DEPTHHACK | RF_NOSHADOW | RF_VOLUMETRIC | RF_HOLOGRAM | RF_ALPHA_FADE))
		return;
	if ((ent->e.renderfx & RF_FORCE_ENT_ALPHA) && ent->e.shaderRGBA[3] < 128)
		return;

	const float scaleXY = 0.5f * (VectorLength(ent->e.axis[0]) + VectorLength(ent->e.axis[1]));
	const float scaleZ = VectorLength(ent->e.axis[2]);

	df3::char_shadows::ContactShadowEntry entry{};
	const bool ok = originAtFeet
		? df3::char_shadows::BuildFeetOriginContactShadowEntry(
			ent->e.origin, rm->bounds[0], rm->bounds[1], scaleXY, scaleZ,
			tr.viewParms.ori.origin, 1400.0f, entry)
		: df3::char_shadows::BuildContactShadowEntry(
			ent->e.origin, rm->bounds[0], rm->bounds[1], scaleXY, scaleZ,
			tr.viewParms.ori.origin, 1400.0f, entry);
	if (!ok)
	{
		return;
	}

	if (tr.viewParms.numContactShadows < MAX_CONTACT_SHADOWS)
	{
		const int idx = tr.viewParms.numContactShadows++;
		tr.viewParms.contactShadows[idx][0] = entry.feetPos[0];
		tr.viewParms.contactShadows[idx][1] = entry.feetPos[1];
		tr.viewParms.contactShadows[idx][2] = entry.feetPos[2];
		tr.viewParms.contactShadows[idx][3] = entry.radius;
		tr.viewParms.contactShadowDistSq[idx] = entry.distSqToCam;
		return;
	}

	int farIdx = 0;
	float farDistSq = tr.viewParms.contactShadowDistSq[0];
	for (int i = 1; i < MAX_CONTACT_SHADOWS; ++i)
	{
		if (tr.viewParms.contactShadowDistSq[i] > farDistSq)
		{
			farDistSq = tr.viewParms.contactShadowDistSq[i];
			farIdx = i;
		}
	}
	if (entry.distSqToCam < farDistSq)
	{
		tr.viewParms.contactShadows[farIdx][0] = entry.feetPos[0];
		tr.viewParms.contactShadows[farIdx][1] = entry.feetPos[1];
		tr.viewParms.contactShadows[farIdx][2] = entry.feetPos[2];
		tr.viewParms.contactShadows[farIdx][3] = entry.radius;
		tr.viewParms.contactShadowDistSq[farIdx] = entry.distSqToCam;
	}
}

// ---------------------------------------------------------------------------
// Unified Vulkan Draw Submission & Tessellation (SF_DFO / SF_DFO_GORE)

static void SubmitDfoModelSurfaces(const dfoRenderModel_t* rm,
								   const dfo_rt::DfoModelInstance* inst,
								   const trRefEntity_t* ent,
								   int entityNum,
								   uint32_t lod,
								   qhandle_t customShader,
								   qhandle_t customSkin,
								   int skinPoseIndex,
								   const dfo_anim::Mat3x4* localTransform,
								   int fogNum,
								   int cubemapIndex,
								   bool castShadows,
								   bool allowSunShadows,
								   const vec3_t shadowWorldMins,
								   const vec3_t shadowWorldMaxs)
{
	if (!rm || !rm->model || rm->model->dfo.geosets.empty())
		return;
	const uint32_t clampedLod = rm->model->ClampLod(lod);
	const auto& gs = rm->model->dfo.geosets[clampedLod];
	const bool drawNormal = !(ent->e.renderfx & RF_SHADOW_ONLY);

	for (size_t m = 0; m < gs.size(); ++m)
	{
		if (ent && m < 64 && (ent->e.dfoHiddenSurfaceMask & (1ULL << m)) != 0)
			continue;
		if (inst && m < inst->subtreeFlags.size() && !inst->IsSubtreeVisible((uint32_t)m))
			continue;
		const Df2DfoMesh& me = gs[m];
		if (me.VertexCount() == 0 || me.surfaces.empty())
			continue;

		for (size_t s = 0; s < me.surfaces.size(); ++s)
		{
			if (me.surfaces[s].indices.empty())
				continue;
			bool hiddenByVar = false;
			shader_t* sh = ResolveSurfaceShader(rm, customShader, customSkin, (uint32_t)m, (uint32_t)s,
												me.surfaces[s].material, hiddenByVar);
			if (hiddenByVar || !sh)
				continue;

			const bool wantSurfShadow = castShadows && CanCastDfoShaderShadow(sh);
			if (!drawNormal && !wantSurfShadow)
				continue;

			srfDfo_t surf{};
			surf.surfaceType = SF_DFO;
			surf.modelPtr = rm;
			surf.lod = clampedLod;
			surf.meshSlot = (uint32_t)m;
			surf.surfaceIndex = (uint32_t)s;
			surf.skinPoseIndex = skinPoseIndex;
			if (localTransform)
			{
				surf.hasLocalTransform = qtrue;
				std::memcpy(surf.localTransform, localTransform->m, sizeof(surf.localTransform));
			}
			gFrameDfoSurfs.push_back(surf);
			surfaceType_t* surfPtr = (surfaceType_t*)&gFrameDfoSurfs.back();

			if (drawNormal)
				R_AddDrawSurf(surfPtr, entityNum, sh, fogNum, cubemapIndex);
			if (wantSurfShadow)
				RegisterDfoShadowSurf(surfPtr, entityNum, sh, fogNum, shadowWorldMins, shadowWorldMaxs, allowSunShadows);
		}
	}
}

void R_AddDfoSurfaces(trRefEntity_t* ent, int entityNum)
{
	if (!ent || !tr.currentModel || tr.currentModel->type != MOD_DFO || !tr.currentModel->data.dfo)
		return;
	if ((ent->e.renderfx & RF_THIRD_PERSON) && tr.viewParms.portalView == PV_NONE)
	{
		if (!(ent->e.renderfx & RF_SHADOW_ONLY))
			return;
	}
	if ((ent->e.renderfx & RF_FIRST_PERSON) && tr.viewParms.portalView != PV_NONE)
		return;

	const auto* rm = static_cast<const dfoRenderModel_t*>(tr.currentModel->data.dfo);
	if (!rm->model || rm->model->dfo.geosets.empty())
		return;

	const bool hasDirectPose = (ent->e.dfoSkinMatrices && ent->e.numDfoBones > 0) ||
							   (ent->e.dfoMorphWeights && ent->e.numDfoMorphs > 0);
	if ((ent->e.renderfx & RF_FIRST_PERSON) == 0)
	{
		if (!rm->embeddedClip && !hasDirectPose)
		{
			if (R_CullLocalBox(rm->bounds) == CULL_OUT)
				return;
		}
		else
		{
			// Conservative animated-limb padding culls off-screen skinned actors without popping (FIX-06).
			const float pad = std::max(48.0f, rm->model->dfo.radius * 0.5f);
			vec3_t cullBox[2] = {
				{ rm->bounds[0][0] - pad, rm->bounds[0][1] - pad, rm->bounds[0][2] - pad * 0.65f },
				{ rm->bounds[1][0] + pad, rm->bounds[1][1] + pad, rm->bounds[1][2] + pad * 0.65f }
			};
			if (R_CullLocalBox(cullBox) == CULL_OUT)
				return;
		}
	}

	if (!(ent->e.renderfx & RF_SHADOW_ONLY))
		R_SetupEntityLighting(&tr.refdef, ent);

	const int fogNum = ComputeDfoFogNum(ent->e.origin, rm->model->dfo.radius);
	const uint32_t lod = SelectDfoLod(*rm->model, ent, 0);

	int skinPoseIndex = -1;
	dfo_anim::Mat3x4 rigidTransform;
	const dfo_anim::Mat3x4* rigidTransformPtr = nullptr;
	if (hasDirectPose)
	{
		FramePoseEntry& entry = AllocFramePose(skinPoseIndex);
		if (ent->e.dfoSkinMatrices && ent->e.numDfoBones > 0)
		{
			entry.skinMatrices.resize((size_t)ent->e.numDfoBones);
			for (int b = 0; b < ent->e.numDfoBones; ++b)
				std::memcpy(entry.skinMatrices[(size_t)b].m, ent->e.dfoSkinMatrices + (size_t)b * 12u,
							sizeof(float) * 12u);
		}
		else if (!rm->restSkinMatrices.empty())
		{
			entry.skinMatrices = rm->restSkinMatrices;
		}
		if (ent->e.dfoMorphWeights && ent->e.numDfoMorphs > 0)
		{
			entry.morphWeights.assign(ent->e.dfoMorphWeights, ent->e.dfoMorphWeights + ent->e.numDfoMorphs);
		}
	}
	else if (rm->embeddedClip)
	{
		const float fps = rm->embeddedClip->fps > 0.0f ? rm->embeddedClip->fps : 10.0f;
		const float f = (float)ent->e.frame + ((float)ent->e.oldframe - (float)ent->e.frame) * ent->e.backlerp;
		const bool wrap = (ent->e.renderfx & RF_WRAP_FRAMES) != 0;
		std::vector<dfo_anim::BonePose> local;
		dfo_anim::FillRestPose(rm->model->skeleton, local);
		const dfo_anim::ClipBinding bind = dfo_anim::ClipBinding::Bind(*rm->embeddedClip, rm->model->skeleton);
		dfo_anim::SampleClip(*rm->embeddedClip, bind, rm->model->skeleton, std::max(0.0f, f / fps), local, wrap);
		std::vector<dfo_anim::Mat3x4> world;
		dfo_anim::ComputeWorldMatrices(rm->model->skeleton, local, world);
		if (!rm->model->ext.skin.Empty())
		{
			FramePoseEntry& entry = AllocFramePose(skinPoseIndex);
			dfo_anim::ComputeSkinMatrices(rm->model->skeleton, world, entry.skinMatrices);
		}
		else if (!world.empty())
		{
			rigidTransform = world[0];
			rigidTransformPtr = &rigidTransform;
		}
	}
	else if (!rm->restSkinMatrices.empty())
	{
		FramePoseEntry& entry = AllocFramePose(skinPoseIndex);
		entry.skinMatrices = rm->restSkinMatrices;
	}

	const int cubemapIndex = ( r_cubeMapping && r_cubeMapping->integer && tr.numCubemaps )
		? R_CubemapForPoint( ent->e.origin )
		: 0;
	const bool isSkinnedChar = hasDirectPose || (skinPoseIndex >= 0 && !rm->model->ext.skin.Empty());
	const bool castShadows = CanCastDfoEntityShadow(ent);
	vec3_t shadowMins = { 0.0f, 0.0f, 0.0f };
	vec3_t shadowMaxs = { 0.0f, 0.0f, 0.0f };
	bool allowSunShadows = false;
	if (castShadows)
	{
		ComputeDfoShadowWorldBounds(ent, rm, rigidTransformPtr, isSkinnedChar ? 16.0f : 0.0f, shadowMins, shadowMaxs);
		if (isSkinnedChar && hasDirectPose)
		{
			// EF2 Bip01 bind poses can lie along +X; guarantee upright standing shadow AABB.
			const float sXY = std::max(0.5f * (VectorLength(ent->e.axis[0]) + VectorLength(ent->e.axis[1])), 0.25f);
			const float sZ = std::max(VectorLength(ent->e.axis[2]), 0.25f);
			shadowMins[0] = std::min(shadowMins[0], ent->e.origin[0] - 28.0f * sXY);
			shadowMins[1] = std::min(shadowMins[1], ent->e.origin[1] - 28.0f * sXY);
			shadowMins[2] = std::min(shadowMins[2], ent->e.origin[2] - 4.0f * sZ);
			shadowMaxs[0] = std::max(shadowMaxs[0], ent->e.origin[0] + 28.0f * sXY);
			shadowMaxs[1] = std::max(shadowMaxs[1], ent->e.origin[1] + 28.0f * sXY);
			shadowMaxs[2] = std::max(shadowMaxs[2], ent->e.origin[2] + 92.0f * sZ);
		}
		vec3_t camDelta;
		VectorSubtract(ent->e.origin, tr.viewParms.ori.origin, camDelta);
		allowSunShadows = isSkinnedChar || (DotProduct(camDelta, camDelta) <= 1200.0f * 1200.0f);
	}
	SubmitDfoModelSurfaces(rm, nullptr, ent, entityNum, lod, ent->e.customShader, ent->e.customSkin, skinPoseIndex,
						   rigidTransformPtr, fogNum, cubemapIndex, castShadows, allowSunShadows, shadowMins, shadowMaxs);
	if (isSkinnedChar)
		RecordDfoContactShadow(ent, rm, hasDirectPose);

	// ENG-54 / ENG-02: Evaluate live skinned scorch marks attached to direct-pose DFO entities.
	if (!(ent->e.renderfx & RF_SHADOW_ONLY) && ent->e.dfoEntityKey > 0 && !gDirectDfoGore.empty())
	{
		auto git = gDirectDfoGore.find(ent->e.dfoEntityKey);
		if (git != gDirectDfoGore.end() && git->second.hModel == ent->e.hModel &&
			!git->second.rt.goreDecals.empty())
		{
			DirectDfoGoreStore& store = git->second;
			const float curSec = (float)tr.refdef.time * 0.001f;
			store.rt.PruneExpiredGore(curSec);
			if (!store.rt.goreDecals.empty())
			{
				if (skinPoseIndex >= 0 && (size_t)skinPoseIndex < gFramePoses.size())
					store.rt.skinMatrices = gFramePoses[(size_t)skinPoseIndex].skinMatrices;
				for (const dfo_rt::SkinGoreDecal& decal : store.rt.goreDecals)
				{
					if (decal.triangles.empty())
						continue;
					shader_t* gsh = R_GetShaderByHandle(decal.shaderHandle);
					if (!gsh)
						continue;
					FrameGoreEntry ge;
					if (!dfo_rt::ComputeGoreColor(decal, curSec, ge.rgba))
						continue;
					store.rt.EvaluateGoreTriangles(decal, ge.tris);
					if (ge.tris.empty())
						continue;
					const int goreIdx = (int)gFrameGore.size();
					gFrameGore.push_back(std::move(ge));

					srfDfoGore_t gs{};
					gs.surfaceType = SF_DFO_GORE;
					gs.gorePoseIndex = goreIdx;
					gs.firstTri = 0;
					gs.numTris = (uint32_t)gFrameGore.back().tris.size();
					gs.fade = 1.0f;
					gFrameGoreSurfs.push_back(gs);
					srfDfoGore_t* gsurf = &gFrameGoreSurfs.back();
					R_AddDrawSurf(reinterpret_cast<surfaceType_t*>(gsurf), entityNum, gsh, fogNum, cubemapIndex);
				}
			}
		}
	}
}

void R_DfoEmitAutoThrusters(const refEntity_t* ent)
{
	if (!ent || ent->reType != RT_MODEL || ent->hModel <= 0 || (ent->renderfx & RF_FIRST_PERSON))
		return;
	const int mode = r_autoThrusters ? r_autoThrusters->integer : 1;
	if (mode <= 0)
		return;
	model_t* mod = R_GetModelByHandle(ent->hModel);
	if (!mod || mod->type != MOD_DFO || !mod->data.dfo)
		return;
	const dfoRenderModel_t* rm = static_cast<const dfoRenderModel_t*>(mod->data.dfo);
	if (rm->autoThrusters.empty())
		return;

	// BUG-22: Track per-ship motion across frames so plumes ignite only while moving/flying.
	float throttleScale = 1.0f;
	if (mode == 1) {
		const int nowMs = tr.refdef.time;
		ShipMotionTrack* bestPrev = nullptr;
		float bestDistSq = 512.0f * 512.0f;
		for (auto& prev : gPrevShipMotion) {
			if (prev.matched || prev.hModel != ent->hModel)
				continue;
			vec3_t delta;
			VectorSubtract(ent->origin, prev.origin, delta);
			const float dSq = DotProduct(delta, delta);
			if (dSq < bestDistSq) {
				bestDistSq = dSq;
				bestPrev = &prev;
			}
		}

		float smoothThrottle = 0.0f;
		if (bestPrev) {
			bestPrev->matched = true;
			const float dt = static_cast<float>(nowMs - bestPrev->lastTimeMs) * 0.001f;
			if (dt > 0.0005f && dt < 0.25f) {
				const float speed = std::sqrt(bestDistSq) / dt;
				const float target = (speed > 18.0f)
					? Com_Clamp(0.45f, 1.35f, 0.45f + (speed - 18.0f) / 360.0f)
					: 0.0f;
				const float alpha = 1.0f - std::exp(-8.0f * dt);
				smoothThrottle = bestPrev->smoothThrottle + (target - bestPrev->smoothThrottle) * alpha;
			} else if (dt <= 0.0005f) {
				smoothThrottle = bestPrev->smoothThrottle;
			}
		}

		ShipMotionTrack cur{};
		cur.hModel = ent->hModel;
		VectorCopy(ent->origin, cur.origin);
		cur.smoothThrottle = smoothThrottle;
		cur.lastTimeMs = nowMs;
		gCurShipMotion.push_back(cur);

		if (smoothThrottle < 0.03f)
			return;
		throttleScale = smoothThrottle;
	}

	const float sx = (ent->modelScale[0] > 1e-4f) ? ent->modelScale[0] : 1.0f;
	const float sy = (ent->modelScale[1] > 1e-4f) ? ent->modelScale[1] : 1.0f;
	const float sz = (ent->modelScale[2] > 1e-4f) ? ent->modelScale[2] : 1.0f;
	const float avgScale = (sx + sy + sz) * (1.0f / 3.0f);

	for (size_t i = 0; i < rm->autoThrusters.size(); ++i) {
		const auto& at = rm->autoThrusters[i];
		const float lx = at.localPos[0] * sx;
		const float ly = at.localPos[1] * sy;
		const float lz = at.localPos[2] * sz;

		refEntity_t thr;
		Com_Memset(&thr, 0, sizeof(thr));
		thr.reType = RT_THRUSTER;
		for (int c = 0; c < 3; ++c) {
			thr.origin[c] = ent->origin[c]
				+ ent->axis[0][c] * lx
				+ ent->axis[1][c] * ly
				+ ent->axis[2][c] * lz;
			thr.axis[0][c] = ent->axis[0][c] * at.localDir[0]
				+ ent->axis[1][c] * at.localDir[1]
				+ ent->axis[2][c] * at.localDir[2];
		}
		if (VectorNormalize(thr.axis[0]) < 1e-4f)
			continue;
		VectorCopy(ent->axis[1], thr.axis[1]);
		VectorCopy(ent->axis[2], thr.axis[2]);
		thr.radius = at.radius * avgScale;
		thr.oldorigin[0] = (at.radiusRight > 0.0f ? at.radiusRight : at.radius) * sy;
		thr.oldorigin[1] = (at.radiusUp > 0.0f ? at.radiusUp : at.radius) * sz;
		thr.oldorigin[2] = at.rectness;
		thr.saberLength = at.length * avgScale;
		thr.skinNum = at.style;
		if (at.hasCustomColor) {
			thr.shaderRGBA[0] = static_cast<byte>(Com_Clamp(0.0f, 255.0f, at.colorRgb[0] * 255.0f));
			thr.shaderRGBA[1] = static_cast<byte>(Com_Clamp(0.0f, 255.0f, at.colorRgb[1] * 255.0f));
			thr.shaderRGBA[2] = static_cast<byte>(Com_Clamp(0.0f, 255.0f, at.colorRgb[2] * 255.0f));
		}
		thr.shaderTexCoord[0] = at.throttle * throttleScale;
		thr.shaderTexCoord[1] = (i == 0 || i == rm->autoThrusters.size() - 1) ? 1.0f : 0.0f;
		thr.shaderTime = static_cast<float>(i + 1) * 1.37f;
		RE_AddRefEntityToScene(&thr);
	}
}

void R_DfoPrepareEntityPoses(const trRefdef_t* refdef)
{
	if (!refdef || refdef->num_entities <= 0)
		return;

	const int64_t cgTimeUs = G2API_GetTime(0);
	const int64_t curTime = (cgTimeUs > 0) ? cgTimeUs : DF3_MsToUs(refdef->time);
	const float curSec = DF3_UsToSecF(curTime);

	// Collect unique DFO instances on the main thread (EnsureInstance may create
	// instance slots or touch registries), then evaluate all bone hierarchies in
	// parallel via df3Jobs. Later R_AddDfoGhoulSurfaces() hits the O(1) cache.
	std::vector<DfoG2Instance*> batch;
	batch.reserve((size_t)std::min(refdef->num_entities, 64));

	for (int e = 0; e < refdef->num_entities; ++e)
	{
		trRefEntity_t* ent = refdef->entities + e;
		if (ent->e.reType != RT_MODEL || !ent->e.ghoul2)
			continue;
		if ((ent->e.renderfx & RF_THIRD_PERSON) && tr.viewParms.portalView == PV_NONE)
		{
			if (!(ent->e.renderfx & RF_SHADOW_ONLY))
				continue;
		}
		if ((ent->e.renderfx & RF_FIRST_PERSON) && tr.viewParms.portalView != PV_NONE)
			continue;

		CGhoul2Info_v& ghoul2 = *ent->e.ghoul2;
		if (!G2API_HaveWeGhoul2Models(ghoul2))
			continue;

		const int numModels = ghoul2.size();
		for (int i = 0; i < numModels; ++i)
		{
			CGhoul2Info& g2 = ghoul2[i];
			if (!g2.mValid || (g2.mFlags & (GHOUL2_NOMODEL | GHOUL2_NORENDER)) != 0)
				continue;
			DfoG2Instance* inst = EnsureInstance(&g2);
			if (!inst || !inst->renderModel || !inst->renderModel->model)
				continue;
			VectorCopy(ent->e.origin, inst->renderOrigin);
			std::memcpy(inst->renderAxis, ent->e.axis, sizeof(inst->renderAxis));
			inst->hasRenderTransform = true;
			const bool needsPose = !inst->rt.externalPoseActive &&
				(inst->lastEvalTimeUs < 0 || curTime > inst->lastEvalTimeUs || inst->rt.poseDirty);
			const bool needsGore = !inst->rt.goreDecals.empty();
			if (needsPose || needsGore)
				batch.push_back(inst);
		}
	}

	if (batch.empty())
		return;

	df3::dfo_jobs::DispatchPoseBatch(batch,
									 [curTime, curSec](DfoG2Instance* inst)
									 {
										 UpdateInstancePoseAtTime(inst, curTime, true);
										 inst->rt.PruneExpiredGore(curSec);
									 });
}

void R_AddDfoGhoulSurfaces(trRefEntity_t* ent, int entityNum)
{
	if (!ent || !ent->e.ghoul2)
		return;
	CGhoul2Info_v& ghoul2 = *ent->e.ghoul2;
	if (!G2API_HaveWeGhoul2Models(ghoul2))
		return;

	if ((ent->e.renderfx & RF_THIRD_PERSON) && tr.viewParms.portalView == PV_NONE)
	{
		if (!(ent->e.renderfx & RF_SHADOW_ONLY))
			return;
	}
	if ((ent->e.renderfx & RF_FIRST_PERSON) && tr.viewParms.portalView != PV_NONE)
		return;

	if (!(ent->e.renderfx & RF_SHADOW_ONLY))
		R_SetupEntityLighting(&tr.refdef, ent);

	const int64_t cgTimeUs = G2API_GetTime(0);
	const int64_t curTime = (cgTimeUs > 0) ? cgTimeUs : DF3_MsToUs(tr.refdef.time);
	const int numModels = ghoul2.size();

	// Evaluate all model poses first (root models before bolted child models).
	std::vector<dfo_anim::Mat3x4> boltTransforms((size_t)numModels, Identity3x4());
	std::vector<bool> hasBoltTransform((size_t)numModels, false);

	for (int i = 0; i < numModels; ++i)
	{
		CGhoul2Info& g2 = ghoul2[i];
		if (!g2.mValid || (g2.mFlags & (GHOUL2_NOMODEL | GHOUL2_NORENDER)) != 0)
			continue;
		DfoG2Instance* inst = EnsureInstance(&g2);
		if (!inst)
			continue;
		VectorCopy(ent->e.origin, inst->renderOrigin);
		std::memcpy(inst->renderAxis, ent->e.axis, sizeof(inst->renderAxis));
		inst->hasRenderTransform = true;
		UpdateInstancePoseAtTime(inst, curTime, true);
		inst->rt.PruneExpiredGore(DF3_UsToSecF(curTime));
	}

	// Resolve bolted child offsets relative to parent model.
	for (int i = 0; i < numModels; ++i)
	{
		CGhoul2Info& g2 = ghoul2[i];
		if (!g2.mValid || g2.mModelBoltLink == -1)
			continue;
		const int parentMod = (g2.mModelBoltLink >> MODEL_SHIFT) & MODEL_AND;
		const int boltNum = (g2.mModelBoltLink >> BOLT_SHIFT) & BOLT_AND;
		if (parentMod >= 0 && parentMod < numModels && parentMod != i)
		{
			if (DfoG2Instance* parentInst = GetInstance(&ghoul2[parentMod]))
			{
				dfo_anim::Mat3x4 bm;
				if (EvaluateBoltLocal(parentInst, boltNum, bm))
				{
					boltTransforms[(size_t)i] = bm;
					hasBoltTransform[(size_t)i] = true;
				}
			}
		}
	}

	// Reserve draw surf slots safely so pointers into gFrameDfoSurfs stay stable.
	for (int i = 0; i < numModels; ++i)
	{
		CGhoul2Info& g2 = ghoul2[i];
		if (!g2.mValid || (g2.mFlags & (GHOUL2_NOMODEL | GHOUL2_NORENDER)) != 0)
			continue;
		DfoG2Instance* inst = GetInstance(&g2);
		if (!inst || !inst->renderModel || !inst->renderModel->model)
			continue;
		const dfoRenderModel_t* rm = inst->renderModel;

		const int fogNum = ComputeDfoFogNum(ent->e.origin, rm->model->dfo.radius);
		const uint32_t lod = SelectDfoLod(*rm->model, ent, g2.mLodBias);

		int skinPoseIndex = -1;
		if (!inst->rt.skinMatrices.empty() || inst->rt.HasActiveMorphs())
		{
			FramePoseEntry& entry = AllocFramePose(skinPoseIndex);
			entry.skinMatrices = inst->rt.skinMatrices;
			if (inst->rt.HasActiveMorphs())
				entry.morphWeights = inst->rt.morphWeights;
		}

		const qhandle_t customShader = ent->e.customShader ? ent->e.customShader : g2.mCustomShader;
		const qhandle_t customSkin = g2.mSkin ? g2.mSkin : ent->e.customSkin;
		const dfo_anim::Mat3x4* xform = hasBoltTransform[(size_t)i] ? &boltTransforms[(size_t)i] : nullptr;

		// Ensure gFrameDfoSurfs has capacity before pushing pointers into R_AddDrawSurf.
		const int cubemapIndex = ( r_cubeMapping && r_cubeMapping->integer && tr.numCubemaps )
			? R_CubemapForPoint( ent->e.origin )
			: 0;
		const bool castShadows = CanCastDfoEntityShadow(ent);
		vec3_t shadowMins = { 0.0f, 0.0f, 0.0f };
		vec3_t shadowMaxs = { 0.0f, 0.0f, 0.0f };
		if (castShadows)
		{
			const float animPad = (i == 0 && !inst->rt.skinMatrices.empty()) ? 16.0f : 4.0f;
			ComputeDfoShadowWorldBounds(ent, rm, xform, animPad, shadowMins, shadowMaxs);
		}
		SubmitDfoModelSurfaces(rm, &inst->rt, ent, entityNum, lod, customShader, customSkin, skinPoseIndex, xform,
							   fogNum, cubemapIndex, castShadows, true, shadowMins, shadowMaxs);
		if (i == 0 && !inst->rt.skinMatrices.empty())
			RecordDfoContactShadow(ent, rm);

		// Submit active G2-01 / ENG-54 skinned gore overlays.
		if (!(ent->e.renderfx & RF_SHADOW_ONLY) && !inst->rt.goreDecals.empty())
		{
			const float curSec = DF3_UsToSecF(curTime);
			for (const dfo_rt::SkinGoreDecal& decal : inst->rt.goreDecals)
			{
				if (decal.triangles.empty())
					continue;
				shader_t* gsh = R_GetShaderByHandle(decal.shaderHandle);
				if (!gsh)
					continue;
				FrameGoreEntry ge;
				if (!dfo_rt::ComputeGoreColor(decal, curSec, ge.rgba))
					continue;
				inst->rt.EvaluateGoreTriangles(decal, ge.tris);
				if (ge.tris.empty())
					continue;
				if (xform)
				{
					for (dfo_rt::EvaluatedGoreTri& gt : ge.tris)
					{
						for (int k = 0; k < 3; ++k)
						{
							float tp[3], tn[3];
							TransformPoint(*xform, gt.pos[k], tp);
							TransformDir(*xform, gt.normal[k], tn);
							const float nl = std::sqrt(tn[0] * tn[0] + tn[1] * tn[1] + tn[2] * tn[2]);
							if (nl > 1e-6f)
							{
								tn[0] /= nl;
								tn[1] /= nl;
								tn[2] /= nl;
							}
							std::memcpy(gt.pos[k], tp, 12);
							std::memcpy(gt.normal[k], tn, 12);
						}
					}
				}
				const int goreIdx = (int)gFrameGore.size();
				gFrameGore.push_back(std::move(ge));

				srfDfoGore_t gs{};
				gs.surfaceType = SF_DFO_GORE;
				gs.gorePoseIndex = goreIdx;
				gs.firstTri = 0;
				gs.numTris = (uint32_t)gFrameGore.back().tris.size();
				gs.fade = 1.0f;
				gFrameGoreSurfs.push_back(gs);
				R_AddDrawSurf((surfaceType_t*)&gFrameGoreSurfs.back(), entityNum, gsh, fogNum, 0);
			}
		}
	}
}

void RB_SurfaceDfo(const srfDfo_t* surf)
{
	if (!surf || !surf->modelPtr)
		return;
	auto* rm = const_cast<dfoRenderModel_t*>(static_cast<const dfoRenderModel_t*>(surf->modelPtr));
	if (!rm->model || surf->lod >= rm->model->dfo.geosets.size())
		return;
	const auto& gs = rm->model->dfo.geosets[surf->lod];
	if (surf->meshSlot >= gs.size())
		return;
	const Df2DfoMesh& me = gs[surf->meshSlot];
	if (surf->surfaceIndex >= me.surfaces.size())
		return;
	const Df2DfoSurface& ds = me.surfaces[surf->surfaceIndex];
	const size_t nv = me.VertexCount();
	const size_t nidx = ds.indices.size();
	if (nv == 0 || nidx == 0)
		return;

	tess.surfType = SF_DFO;

#ifdef USE_VBO
	if (tess.vbo_dfw_world != nullptr)
		VBO_Flush();
#endif

	const dfo_df3::MeshSkin* ms = (!rm->model->ext.skin.geosets.empty() && surf->lod < rm->model->ext.skin.geosets.size() &&
								   surf->meshSlot < rm->model->ext.skin.geosets[surf->lod].size())
									  ? &rm->model->ext.skin.geosets[surf->lod][surf->meshSlot]
									  : nullptr;
	const bool doSkin = (ms && ms->weightCount > 0 && surf->skinPoseIndex >= 0 &&
						 (size_t)surf->skinPoseIndex < gFramePoseCount &&
						 !gFramePoses[(size_t)surf->skinPoseIndex].skinMatrices.empty());
	const std::vector<dfo_anim::Mat3x4>* skinMats =
		doSkin ? &gFramePoses[(size_t)surf->skinPoseIndex].skinMatrices : nullptr;

	// MDL-17 + FIX-05: Reuse cached GPU morph upload across shadow/prepass/main/portal
	// passes so morphed heads never exhaust the SSBO mid-frame and diverge GPU vs CPU depth.
	const bool poseHasMorphs =
		(surf->skinPoseIndex >= 0 && (size_t)surf->skinPoseIndex < gFramePoseCount &&
		 !gFramePoses[(size_t)surf->skinPoseIndex].morphWeights.empty());
	std::vector<DfoGpuMorphDelta> morphDeltas;
	bool morphEvaluated = false;
	bool hasMorphDeltas = false;
	auto ensureMorphDeltas = [&]() {
		if (morphEvaluated)
			return;
		morphEvaluated = true;
		if (poseHasMorphs)
		{
			hasMorphDeltas = DfoEvaluateMeshMorphDeltas(*rm->model, surf->lod, surf->meshSlot,
														gFramePoses[(size_t)surf->skinPoseIndex].morphWeights, morphDeltas);
		}
	};

	dfo_anim::Mat3x4 localXform;
	if (surf->hasLocalTransform)
		std::memcpy(localXform.m, surf->localTransform, sizeof(localXform.m));

#ifdef USE_VBO
	// MDL-14: static GPU VBO/IBO + 256-bone GPU vertex skinning path.
	{
		const bool allowGpu =
			vk.device != VK_NULL_HANDLE &&
			r_vbo && r_vbo->integer &&
			(!r_showtris || !r_showtris->integer) &&
			(!r_shownormals || !r_shownormals->integer) &&
			tess.shader &&
			!ShaderRequiresCPUDeforms(tess.shader) &&
			!(backEnd.currentEntity && (backEnd.currentEntity->e.renderfx & RF_VOLUMETRIC)) &&
			EnsureDfoGpuBuffers(rm) &&
			surf->lod < rm->gpuRanges.size() &&
			surf->meshSlot < rm->gpuRanges[surf->lod].size() &&
			surf->surfaceIndex < rm->gpuRanges[surf->lod][surf->meshSlot].size();

		bool useGpu = allowGpu;
		uint32_t bonesOffset = 0u;
		if (useGpu)
		{
			if (!rm->gpuIsSkinned)
			{
				if (poseHasMorphs)
					ensureMorphDeltas();
				if (!vk.vboMdvActive || surf->hasLocalTransform || hasMorphDeltas)
					useGpu = false;
			}
			else
			{
				uint32_t morphMeta[4] = { 0u, 0u, 0u, 0u };
				const uint32_t* morphMetaPtr = nullptr;
				const DfoMorphSlotCacheEntry* cachedMorph = nullptr;
				bool storeMorphCache = false;
				DfoMorphSlotCacheEntry newMorphEntry{};

				if (poseHasMorphs)
				{
					FramePoseEntry& pe = gFramePoses[(size_t)surf->skinPoseIndex];
					cachedMorph = pe.morphCache.Find(surf->lod, surf->meshSlot, (uint32_t)tr.frameCount, vk.cmd);
					if (cachedMorph)
					{
						if (cachedMorph->numVerts > 0u)
						{
							if (cachedMorph->uploaded)
							{
								const DfoGpuSurfaceRange& mr = rm->gpuRanges[surf->lod][surf->meshSlot][surf->surfaceIndex];
								morphMeta[0] = cachedMorph->firstDelta;
								morphMeta[1] = mr.baseVertex;
								morphMeta[2] = cachedMorph->numVerts;
								morphMeta[3] = 0u;
								morphMetaPtr = morphMeta;
							}
							else
							{
								useGpu = false;
							}
						}
					}
					else
					{
						ensureMorphDeltas();
						newMorphEntry.key = DfoMorphSlotCache::MakeKey(surf->lod, surf->meshSlot);
						newMorphEntry.frame = (uint32_t)tr.frameCount;
						newMorphEntry.cmd = vk.cmd;
						if (hasMorphDeltas)
						{
							const DfoGpuSurfaceRange& mr = rm->gpuRanges[surf->lod][surf->meshSlot][surf->surfaceIndex];
							uint32_t firstDelta = 0u;
							if (vk_upload_morph_deltas(morphDeltas.data(), (uint32_t)morphDeltas.size(), &firstDelta) ==
								(uint32_t)morphDeltas.size())
							{
								morphMeta[0] = firstDelta;
								morphMeta[1] = mr.baseVertex;
								morphMeta[2] = mr.numVerts;
								morphMeta[3] = 0u;
								morphMetaPtr = morphMeta;
								newMorphEntry.uploaded = true;
								newMorphEntry.firstDelta = firstDelta;
								newMorphEntry.numVerts = mr.numVerts;
							}
							else
							{
								newMorphEntry.uploaded = false;
								newMorphEntry.numVerts = mr.numVerts;
								useGpu = false;
							}
						}
						else
						{
							newMorphEntry.uploaded = true;
							newMorphEntry.numVerts = 0u;
						}
						storeMorphCache = true;
					}
				}

				if (!useGpu || !vk.vboGhoul2Active)
				{
					useGpu = false;
				}
				else if (doSkin)
				{
					if (skinMats->size() > VK_MAX_BONES)
					{
						useGpu = false;
					}
					else if (!surf->hasLocalTransform)
					{
						FramePoseEntry& pe = gFramePoses[(size_t)surf->skinPoseIndex];
						if (morphMetaPtr && cachedMorph && cachedMorph->bonesValid &&
							cachedMorph->bonesOffset < vk.cmd->vertex_buffer_offset)
						{
							bonesOffset = cachedMorph->bonesOffset;
						}
						else if (!morphMetaPtr && pe.gpuBonesValid && pe.gpuBonesFrame == (uint32_t)tr.frameCount &&
							pe.gpuBonesCmd == vk.cmd && pe.gpuBonesOffset < vk.cmd->vertex_buffer_offset)
						{
							bonesOffset = pe.gpuBonesOffset;
						}
						else
						{
							bonesOffset = vk_push_uniform_bones(pe.skinMatrices[0].m, (uint32_t)pe.skinMatrices.size(), morphMetaPtr);
							if (!morphMetaPtr)
							{
								pe.gpuBonesFrame = (uint32_t)tr.frameCount;
								pe.gpuBonesCmd = vk.cmd;
								pe.gpuBonesOffset = bonesOffset;
								pe.gpuBonesValid = (vk.geometry_buffer_size_new == 0);
							}
							else if (storeMorphCache)
							{
								newMorphEntry.bonesOffset = bonesOffset;
								newMorphEntry.bonesValid = (vk.geometry_buffer_size_new == 0);
							}
						}
					}
					else
					{
						std::array<dfo_anim::Mat3x4, VK_MAX_BONES> xformed;
						const size_t nBones = skinMats->size();
						for (size_t bi = 0; bi < nBones; ++bi)
							xformed[bi] = Mul3x4(localXform, (*skinMats)[bi]);
						bonesOffset = vk_push_uniform_bones(xformed[0].m, (uint32_t)nBones, morphMetaPtr);
					}
				}
				else
				{
					const dfo_anim::Mat3x4 m0 = surf->hasLocalTransform ? localXform : Identity3x4();
					const size_t nBones = std::max<size_t>(1u, rm->model->skeleton.BoneCount());
					if (nBones > VK_MAX_BONES)
					{
						useGpu = false;
					}
					else if (nBones == 1u)
					{
						bonesOffset = vk_push_uniform_bones(m0.m, 1u, morphMetaPtr);
					}
					else
					{
						std::array<dfo_anim::Mat3x4, VK_MAX_BONES> fill;
						for (size_t bi = 0; bi < nBones; ++bi)
							fill[bi] = m0;
						bonesOffset = vk_push_uniform_bones(fill[0].m, (uint32_t)nBones, morphMetaPtr);
					}
				}

				if (storeMorphCache)
				{
					gFramePoses[(size_t)surf->skinPoseIndex].morphCache.Store(newMorphEntry);
				}
			}
		}

		if (useGpu)
		{
			const DfoGpuSurfaceRange& range = rm->gpuRanges[surf->lod][surf->meshSlot][surf->surfaceIndex];
			if (range.numIndexes == 0)
				return;

			const qboolean wantSkinned = rm->gpuIsSkinned ? qtrue : qfalse;
			const bool sameVboBatch =
				(tess.vbo_model == rm->gpuVbo &&
				 tess.ibo_model == rm->gpuIbo &&
				 tess.vbo_model_skinned == wantSkinned &&
				 (!rm->gpuIsSkinned || tess.vbo_model_bones_offset == bonesOffset) &&
				 tess.multiDrawPrimitives < MAX_MULTIDRAW_PRIMITIVES);

			if (!sameVboBatch && (tess.numIndexes > 0 || tess.vbo_model != nullptr))
			{
				shader_t* savedShader = tess.shader;
				int savedFog = tess.fogNum;
				int savedCube = tess.cubemapIndex;
				RB_EndSurface();
				RB_BeginSurface(savedShader, savedFog, savedCube);
			}

			tess.surfType = SF_DFO;
			tess.vbo_model = rm->gpuVbo;
			tess.ibo_model = rm->gpuIbo;
			tess.vbo_model_skinned = wantSkinned;
			tess.vbo_model_bones_offset = rm->gpuIsSkinned ? bonesOffset : 0u;
			const int slot = tess.multiDrawPrimitives++;
			tess.multiDrawFirstIndex[slot] = reinterpret_cast<glIndex_t*>(static_cast<uintptr_t>(range.firstIndex));
			tess.multiDrawNumIndexes[slot] = static_cast<GLsizei>(range.numIndexes);
			return;
		}

		// Flush any pending VBO batch before falling back to CPU tessellation.
		if (tess.vbo_model != nullptr)
		{
			shader_t* savedShader = tess.shader;
			int savedFog = tess.fogNum;
			int savedCube = tess.cubemapIndex;
			RB_EndSurface();
			RB_BeginSurface(savedShader, savedFog, savedCube);
			tess.surfType = SF_DFO;
		}
	}
#endif

	if (poseHasMorphs)
		ensureMorphDeltas();

	const std::vector<float>* tangents =
		(!rm->model->ext.tangents.geosets.empty() && surf->lod < rm->model->ext.tangents.geosets.size() &&
		 surf->meshSlot < rm->model->ext.tangents.geosets[surf->lod].size() &&
		 rm->model->ext.tangents.geosets[surf->lod][surf->meshSlot].size() == nv * 4)
			? &rm->model->ext.tangents.geosets[surf->lod][surf->meshSlot]
			: nullptr;

	const auto emitVertex = [&](size_t v, int dstIdx) {
		const float* pRaw = &me.positions[v * 3];
		const float* nRaw = &me.normals[v * 3];
		float pMorphed[3] = { pRaw[0], pRaw[1], pRaw[2] };
		float nMorphed[3] = { nRaw[0], nRaw[1], nRaw[2] };
		if (hasMorphDeltas && v < morphDeltas.size())
		{
			pMorphed[0] += morphDeltas[v].dp[0];
			pMorphed[1] += morphDeltas[v].dp[1];
			pMorphed[2] += morphDeltas[v].dp[2];
			nMorphed[0] += morphDeltas[v].dn[0];
			nMorphed[1] += morphDeltas[v].dn[1];
			nMorphed[2] += morphDeltas[v].dn[2];
			const float mNLen = std::sqrt(nMorphed[0] * nMorphed[0] + nMorphed[1] * nMorphed[1] + nMorphed[2] * nMorphed[2]);
			if (mNLen > 1e-6f)
			{
				nMorphed[0] /= mNLen;
				nMorphed[1] /= mNLen;
				nMorphed[2] /= mNLen;
			}
		}
		const float* p = pMorphed;
		const float* n = nMorphed;
		float outP[3] = { p[0], p[1], p[2] };
		float outN[3] = { n[0], n[1], n[2] };
		float outT[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
		if (tangents)
			std::memcpy(outT, &(*tangents)[v * 4], 16);

		if (doSkin)
		{
			outP[0] = outP[1] = outP[2] = 0.0f;
			outN[0] = outN[1] = outN[2] = 0.0f;
			float txyz[3] = { 0.0f, 0.0f, 0.0f };
			const uint8_t wc = ms->weightCount;
			for (uint8_t k = 0; k < wc; ++k)
			{
				const float wt = ms->weights[v * wc + k];
				if (wt <= 0.0f)
					continue;
				const uint16_t j = ms->joints[v * wc + k];
				if (j >= skinMats->size())
					continue;
				const dfo_anim::Mat3x4& bm = (*skinMats)[j];
				float tp[3], tn[3], tt[3];
				TransformPoint(bm, p, tp);
				TransformDir(bm, n, tn);
				outP[0] += wt * tp[0];
				outP[1] += wt * tp[1];
				outP[2] += wt * tp[2];
				outN[0] += wt * tn[0];
				outN[1] += wt * tn[1];
				outN[2] += wt * tn[2];
				if (tangents)
				{
					TransformDir(bm, &(*tangents)[v * 4], tt);
					txyz[0] += wt * tt[0];
					txyz[1] += wt * tt[1];
					txyz[2] += wt * tt[2];
				}
			}
			const float nLen = std::sqrt(outN[0] * outN[0] + outN[1] * outN[1] + outN[2] * outN[2]);
			if (nLen > 1e-6f)
			{
				outN[0] /= nLen;
				outN[1] /= nLen;
				outN[2] /= nLen;
			}
			if (tangents)
			{
				const float tLen = std::sqrt(txyz[0] * txyz[0] + txyz[1] * txyz[1] + txyz[2] * txyz[2]);
				if (tLen > 1e-6f)
				{
					outT[0] = txyz[0] / tLen;
					outT[1] = txyz[1] / tLen;
					outT[2] = txyz[2] / tLen;
				}
			}
		}

		if (surf->hasLocalTransform)
		{
			float tp[3], tn[3], tt[3];
			TransformPoint(localXform, outP, tp);
			TransformDir(localXform, outN, tn);
			TransformDir(localXform, outT, tt);
			std::memcpy(outP, tp, 12);
			std::memcpy(outN, tn, 12);
			outT[0] = tt[0];
			outT[1] = tt[1];
			outT[2] = tt[2];
		}

		tess.xyz[dstIdx][0] = outP[0];
		tess.xyz[dstIdx][1] = outP[1];
		tess.xyz[dstIdx][2] = outP[2];
		tess.xyz[dstIdx][3] = 1.0f;
		tess.normal[dstIdx][0] = outN[0];
		tess.normal[dstIdx][1] = outN[1];
		tess.normal[dstIdx][2] = outN[2];
		tess.normal[dstIdx][3] = 0.0f;
		tess.qtangent[dstIdx][0] = outT[0];
		tess.qtangent[dstIdx][1] = outT[1];
		tess.qtangent[dstIdx][2] = outT[2];
		tess.qtangent[dstIdx][3] = outT[3];
		tess.texCoords[0][dstIdx][0] = me.uvs[v * 2 + 0];
		tess.texCoords[0][dstIdx][1] = me.uvs[v * 2 + 1];
		tess.vertexColors[dstIdx][0] = 255;
		tess.vertexColors[dstIdx][1] = 255;
		tess.vertexColors[dstIdx][2] = 255;
		tess.vertexColors[dstIdx][3] = 255;
	};

	// Fast path: entire surface fits in a single tess batch.
	if (nv < SHADER_MAX_VERTEXES && nidx < SHADER_MAX_INDEXES)
	{
		RB_CHECKOVERFLOW((int)nv, (int)nidx);
		const int baseV = tess.numVertexes;
		const int baseI = tess.numIndexes;
		for (size_t v = 0; v < nv; ++v)
			emitVertex(v, baseV + (int)v);
		for (size_t i = 0; i < nidx; ++i)
			tess.indexes[baseI + (int)i] = (glIndex_t)(baseV + (int)ds.indices[i]);
		tess.numVertexes += (int)nv;
		tess.numIndexes += (int)nidx;
		return;
	}

	// Chunked fallback for very large high-poly meshes (> SHADER_MAX_VERTEXES).
	for (size_t i = 0; i + 2 < nidx; i += 3)
	{
		RB_CHECKOVERFLOW(3, 3);
		const int baseV = tess.numVertexes;
		const int baseI = tess.numIndexes;
		for (int k = 0; k < 3; ++k)
		{
			emitVertex(ds.indices[i + (size_t)k], baseV + k);
			tess.indexes[baseI + k] = (glIndex_t)(baseV + k);
		}
		tess.numVertexes += 3;
		tess.numIndexes += 3;
	}
}

uint32_t R_DfoGetModelLodCount(qhandle_t hModel)
{
	const dfoRenderModel_t* rm = GetDfoRenderModel(hModel);
	if (!rm || !rm->model || rm->model->dfo.geosets.empty())
		return 1u;
	return static_cast<uint32_t>(rm->model->dfo.geosets.size());
}

void R_DfoSubmitInstancedBatch(qhandle_t hModel,
							   uint32_t lod,
							   const void* gpuInstanceData,
							   uint32_t instanceCount,
							   int fogIndex)
{
	if (!gpuInstanceData || instanceCount == 0u)
		return;
	const dfoRenderModel_t* rm = GetDfoRenderModel(hModel);
	if (!rm || !rm->model || rm->model->dfo.geosets.empty())
		return;
	if (!rm->model->ext.skin.Empty())
		return; // MAP-01c instancing targets static .dfo vegetation & props

	const uint32_t baseOffset = static_cast<uint32_t>(gFrameInstanceData.size());
	const auto* src = static_cast<const df3::instancing::GpuInstanceData*>(gpuInstanceData);
	gFrameInstanceData.insert(gFrameInstanceData.end(), src, src + instanceCount);

	const uint32_t clampedLod = rm->model->ClampLod(lod);
	const auto& gs = rm->model->dfo.geosets[clampedLod];
	for (size_t m = 0; m < gs.size(); ++m)
	{
		const Df2DfoMesh& me = gs[m];
		if (me.VertexCount() == 0 || me.surfaces.empty())
			continue;
		for (size_t s = 0; s < me.surfaces.size(); ++s)
		{
			if (me.surfaces[s].indices.empty())
				continue;
			bool hiddenByVar = false;
			shader_t* sh = ResolveSurfaceShader(rm, 0, 0, (uint32_t)m, (uint32_t)s,
												me.surfaces[s].material, hiddenByVar);
			if (hiddenByVar || !sh)
				continue;

			srfDfoInstanced_t surf{};
			surf.surfaceType = SF_DFW_INSTANCES;
			surf.modelPtr = rm;
			surf.lod = clampedLod;
			surf.meshSlot = (uint32_t)m;
			surf.surfaceIndex = (uint32_t)s;
			surf.frameInstanceOffset = baseOffset;
			surf.instanceCount = instanceCount;
			surf.gpuCmd = nullptr;
			surf.gpuFirstInstance = 0u;
			surf.gpuUploadedCount = 0u;
			gFrameInstancedSurfs.push_back(surf);
			R_AddDrawSurf((surfaceType_t*)&gFrameInstancedSurfs.back(), REFENTITYNUM_WORLD, sh, fogIndex, 0);
		}
	}
}

void RB_SurfaceDfoInstanced(const srfDfoInstanced_t* surf)
{
#ifdef USE_VBO
	if (!surf || !surf->modelPtr || surf->instanceCount == 0u)
		return;
	if (!vk.vboMdvActive || vk.device == VK_NULL_HANDLE || !r_vbo || !r_vbo->integer)
		return;
	if ((size_t)surf->frameInstanceOffset + (size_t)surf->instanceCount > gFrameInstanceData.size())
		return;

	auto* rm = const_cast<dfoRenderModel_t*>(static_cast<const dfoRenderModel_t*>(surf->modelPtr));
	if (!EnsureDfoGpuBuffers(rm) || rm->gpuIsSkinned)
		return;
	if (surf->lod >= rm->gpuRanges.size() ||
		surf->meshSlot >= rm->gpuRanges[surf->lod].size() ||
		surf->surfaceIndex >= rm->gpuRanges[surf->lod][surf->meshSlot].size())
	{
		return;
	}

	const DfoGpuSurfaceRange& range = rm->gpuRanges[surf->lod][surf->meshSlot][surf->surfaceIndex];
	if (range.numIndexes == 0u)
		return;

	VBO_Flush();

	if (surf->gpuCmd != vk.cmd)
	{
		uint32_t firstInst = 0u;
		const uint32_t uploaded = vk_upload_instances(
			&gFrameInstanceData[surf->frameInstanceOffset], surf->instanceCount, &firstInst);
		surf->gpuCmd = vk.cmd;
		surf->gpuFirstInstance = firstInst;
		surf->gpuUploadedCount = uploaded;
	}
	if (surf->gpuUploadedCount == 0u)
		return;

	const bool sameBatch =
		(tess.surfType == SF_DFW_INSTANCES &&
		 tess.vbo_model == rm->gpuVbo &&
		 tess.ibo_model == rm->gpuIbo &&
		 tess.vbo_instance_count == surf->gpuUploadedCount &&
		 tess.vbo_first_instance == surf->gpuFirstInstance &&
		 tess.multiDrawPrimitives < MAX_MULTIDRAW_PRIMITIVES);

	if (!sameBatch && (tess.numIndexes > 0 || tess.vbo_model != nullptr || tess.vbo_dfw_world != nullptr))
	{
		shader_t* savedShader = tess.shader;
		int savedFog = tess.fogNum;
		int savedCube = tess.cubemapIndex;
		RB_EndSurface();
		RB_BeginSurface(savedShader, savedFog, savedCube);
	}

	tess.surfType = SF_DFW_INSTANCES;
	tess.vbo_model = rm->gpuVbo;
	tess.ibo_model = rm->gpuIbo;
	tess.vbo_model_skinned = qfalse;
	tess.vbo_model_bones_offset = 0u;
	tess.vbo_instance_count = surf->gpuUploadedCount;
	tess.vbo_first_instance = surf->gpuFirstInstance;
	const int slot = tess.multiDrawPrimitives++;
	tess.multiDrawFirstIndex[slot] = reinterpret_cast<glIndex_t*>(static_cast<uintptr_t>(range.firstIndex));
	tess.multiDrawNumIndexes[slot] = static_cast<GLsizei>(range.numIndexes);
#else
	(void)surf;
#endif
}

void RB_SurfaceDfoGore(const srfDfoGore_t* surf)
{
	if (!surf || surf->gorePoseIndex < 0 || (size_t)surf->gorePoseIndex >= gFrameGore.size())
		return;
	const FrameGoreEntry& ge = gFrameGore[(size_t)surf->gorePoseIndex];
	const auto& tris = ge.tris;
	tess.surfType = SF_DFO_GORE;
#ifdef USE_VBO
	VBO_Flush();
#endif

	constexpr float kGoreNormalOffset = 0.15f;
	for (uint32_t ti = 0; ti < surf->numTris && (surf->firstTri + ti) < tris.size(); ++ti)
	{
		const dfo_rt::EvaluatedGoreTri& gt = tris[surf->firstTri + ti];
		RB_CHECKOVERFLOW(3, 3);
		const int baseV = tess.numVertexes;
		const int baseI = tess.numIndexes;
		for (int k = 0; k < 3; ++k)
		{
			const int d = baseV + k;
			tess.xyz[d][0] = gt.pos[k][0] + gt.normal[k][0] * kGoreNormalOffset;
			tess.xyz[d][1] = gt.pos[k][1] + gt.normal[k][1] * kGoreNormalOffset;
			tess.xyz[d][2] = gt.pos[k][2] + gt.normal[k][2] * kGoreNormalOffset;
			tess.xyz[d][3] = 1.0f;
			tess.normal[d][0] = gt.normal[k][0];
			tess.normal[d][1] = gt.normal[k][1];
			tess.normal[d][2] = gt.normal[k][2];
			tess.normal[d][3] = 0.0f;
			tess.qtangent[d][0] = 1.0f;
			tess.qtangent[d][1] = 0.0f;
			tess.qtangent[d][2] = 0.0f;
			tess.qtangent[d][3] = 1.0f;
			tess.texCoords[0][d][0] = gt.uv[k][0];
			tess.texCoords[0][d][1] = gt.uv[k][1];
			tess.vertexColors[d][0] = ge.rgba[0];
			tess.vertexColors[d][1] = ge.rgba[1];
			tess.vertexColors[d][2] = ge.rgba[2];
			tess.vertexColors[d][3] = ge.rgba[3];
			tess.indexes[baseI + k] = (glIndex_t)d;
		}
		tess.numVertexes += 3;
		tess.numIndexes += 3;
	}
}

// ---------------------------------------------------------------------------
// G2API Facade (58 live entry points backed by dfo_rt::DfoModelInstance)

IGhoul2InfoArray& TheGhoul2InfoArray(void)
{
	return gGhoul2InfoArray;
}

void G2Time_ResetTimers(void) {}
void G2Time_ReportTimers(void) {}

void G2API_SetTime(int64_t currentTime, int clock)
{
	if (clock >= 0 && clock < NUM_G2T_TIME)
		gG2Time[clock] = currentTime;
}

int64_t G2API_GetTime(int64_t argTime)
{
	return argTime ? argTime : gG2Time[G2T_CG_TIME];
}

qhandle_t G2API_PrecacheGhoul2Model(const char* fileName)
{
	return RE_RegisterModel(fileName);
}

int G2API_InitGhoul2Model(CGhoul2Info_v& ghoul2, const char* fileName, int modelIndex, qhandle_t customSkin,
						  qhandle_t customShader, int modelFlags, int lodBias)
{
	if (!fileName || !fileName[0])
		return -1;

	const qhandle_t hModel = RE_RegisterModel(fileName);
	const dfoRenderModel_t* rm = GetDfoRenderModel(hModel);
	if (!rm || !rm->model)
		return -1; // G2-02: never grow ghoul2 or leave an empty slot on failure

	const int instId = AllocInstance(rm);
	if (instId < 0)
		return -1;

	CGhoul2Info info;
	info.mModelindex = modelIndex;
	info.mModel = hModel;
	info.mCustomSkin = (customSkin > 0) ? customSkin : 0;
	info.mSkin = 0;
	info.mCustomShader = customShader;
	info.mFlags = modelFlags;
	info.mLodBias = lodBias;
	info.mValid = true;
	info.mInstanceId = instId;
	Q_strncpyz(info.mFileName, fileName, sizeof(info.mFileName));

	// Reuse an empty slot if one exists, otherwise append.
	for (int i = 0; i < ghoul2.size(); ++i)
	{
		if (ghoul2[i].mModelindex == -1 && !ghoul2[i].mValid)
		{
			ghoul2[i] = info;
			return i;
		}
	}
	ghoul2.push_back(info);
	return ghoul2.size() - 1;
}

qboolean G2API_RemoveGhoul2Model(CGhoul2Info_v& ghlInfo, const int modelIndex)
{
	if (!ghlInfo.IsValid() || modelIndex < 0 || modelIndex >= ghlInfo.size())
		return qfalse;
	FreeInstance(ghlInfo[modelIndex].mInstanceId);
	ghlInfo[modelIndex] = CGhoul2Info{};
	return qtrue;
}

void G2API_CleanGhoul2Models(CGhoul2Info_v& ghoul2)
{
	ghoul2.clear();
}

qboolean G2API_HaveWeGhoul2Models(CGhoul2Info_v& ghoul2)
{
	if (!ghoul2.IsValid())
		return qfalse;
	for (int i = 0; i < ghoul2.size(); ++i)
	{
		if (ghoul2[i].mValid && ghoul2[i].mModelindex != -1 && !(ghoul2[i].mFlags & GHOUL2_NOMODEL))
			return qtrue;
	}
	return qfalse;
}

void G2API_CopyGhoul2Instance(CGhoul2Info_v& from, CGhoul2Info_v& to, int modelIndex)
{
	to.clear();
	if (!from.IsValid())
		return;
	const int start = (modelIndex >= 0 && modelIndex < from.size()) ? modelIndex : 0;
	const int end = (modelIndex >= 0 && modelIndex < from.size()) ? modelIndex + 1 : from.size();
	for (int i = start; i < end; ++i)
	{
		CGhoul2Info copy = from[i];
		copy.mInstanceId = -1;
		if (DfoG2Instance* srcInst = GetInstance(&from[i]))
		{
			const int newId = AllocInstance(srcInst->renderModel);
			if (newId >= 0)
			{
				*gInstances[(size_t)newId] = *srcInst;
				copy.mInstanceId = newId;
			}
		}
		to.push_back(copy);
	}
}

void G2API_SetGhoul2ModelIndexes(CGhoul2Info_v& ghoul2, qhandle_t* modelList, qhandle_t* skinList)
{
	if (!ghoul2.IsValid())
		return;
	for (int i = 0; i < ghoul2.size(); ++i)
	{
		CGhoul2Info& g2 = ghoul2[i];
		if (!g2.mValid)
			continue;
		if (modelList && g2.mModelindex > 0 && g2.mModel <= 0)
			g2.mModel = modelList[g2.mModelindex];
		// Resolve CS_CHARSKINS configstring index (mCustomSkin) to the current
		// renderer skin handle (mSkin). Required after RE_BeginRegistration,
		// vid_restart, and save/load where gSkins[] slot order differs from
		// server-side registration order (e.g. JO model_fpls2.skin at slot 1).
		if (skinList && g2.mCustomSkin > 0 && g2.mCustomSkin < MAX_CHARSKINS)
			g2.mSkin = skinList[g2.mCustomSkin];
		EnsureInstance(&g2);
	}
}

qboolean G2API_SetLodBias(CGhoul2Info* ghlInfo, int lodBias)
{
	if (!ghlInfo || !ghlInfo->mValid)
		return qfalse;
	ghlInfo->mLodBias = lodBias;
	return qtrue;
}

qboolean G2API_SetSkin(CGhoul2Info* ghlInfo, qhandle_t customSkin, qhandle_t renderSkin)
{
	if (!ghlInfo || !ghlInfo->mValid)
		return qfalse;
	// mCustomSkin holds the CS_CHARSKINS configstring index (0 for UI/preview
	// instances that pass only renderSkin); mSkin holds the live renderer handle.
	ghlInfo->mCustomSkin = (customSkin > 0) ? customSkin : 0;
	ghlInfo->mSkin = renderSkin;
	return qtrue;
}

char* G2API_GetGLAName(CGhoul2Info* ghlInfo)
{
	static char sBuf[MAX_QPATH];
	sBuf[0] = '\0';
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || !inst->renderModel)
		return sBuf;
	Q_strncpyz(sBuf, inst->renderModel->skeletonPath.c_str(), sizeof(sBuf));
	return sBuf;
}

char* G2API_GetAnimFileNameIndex(qhandle_t modelIndex)
{
	static char sBuf[MAX_QPATH];
	sBuf[0] = '\0';
	const dfoRenderModel_t* rm = GetDfoRenderModel(modelIndex);
	if (rm)
		Q_strncpyz(sBuf, rm->skeletonPath.c_str(), sizeof(sBuf));
	return sBuf;
}

char* G2API_GetAnimFileInternalNameIndex(qhandle_t modelIndex)
{
	return G2API_GetAnimFileNameIndex(modelIndex);
}

int G2API_GetAnimIndex(CGhoul2Info* ghlInfo)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	return inst ? inst->animIndex : 0;
}

qboolean G2API_SetAnimIndex(CGhoul2Info* ghlInfo, const int index)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst)
		return qfalse;
	inst->animIndex = index;
	return qtrue;
}

int G2API_GetBoneIndex(CGhoul2Info* ghlInfo, const char* boneName, qboolean)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || !inst->renderModel || !inst->renderModel->model)
		return -1;
	return ResolveBoneIndex(inst->renderModel->model->skeleton, boneName);
}

qboolean G2API_SetBoneAnimIndex(CGhoul2Info* ghlInfo, const int index, const int startFrame, const int endFrame,
								const int flags, const float animSpeed, const int64_t currentTime, const float setFrame,
								const int64_t blendTime)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || !inst->renderModel || !inst->renderModel->model)
		return qfalse;
	const int boneIdx = (index >= 0 && (size_t)index < inst->renderModel->model->skeleton.BoneCount()) ? index : 0;

	// Extract skeleton stem for clip lookup.
	const std::string& sp = inst->renderModel->skeletonPath;
	const size_t sl = sp.find_last_of('/');
	const std::string skelStem = NormalizePathLower((sl != std::string::npos) ? sp.c_str() + sl + 1 : sp.c_str());

	const int lookupFrame = std::min(startFrame, endFrame);
	const RegisteredAnimClip* reg = FindRegisteredClipForFrame(skelStem, lookupFrame);

	BoneAnimTrackState* slot = nullptr;
	bool addedTrack = false;
	for (BoneAnimTrackState& ba : inst->boneAnims)
	{
		if (ba.boneIndex == boneIdx)
		{
			slot = &ba;
			break;
		}
	}
	if (!slot)
	{
		inst->boneAnims.emplace_back();
		slot = &inst->boneAnims.back();
		slot->boneIndex = boneIdx;
		addedTrack = true;
	}

	slot->startFrame = startFrame;
	slot->endFrame = endFrame;
	slot->flags = flags;
	slot->animSpeed = animSpeed;
	if (setFrame >= 0.0f && std::fabs(animSpeed) > 1e-6f)
	{
		// Backdate startTimeUs so playback resumes seamlessly at setFrame
		// (matches legacy G2_bones.cpp: ((setFrame - startFrame) * 50ms) / animSpeed).
		const double backUs = ((double)(setFrame - (float)startFrame) * 50000.0) / (double)animSpeed;
		slot->startTimeUs = currentTime - (int64_t)std::llround(backUs);
	}
	else
	{
		slot->startTimeUs = currentTime;
	}
	slot->pauseTimeUs = 0;
	slot->currentFrame = (setFrame >= 0.0f) ? setFrame : (float)startFrame;
	slot->blendTimeUs = ((flags & BONE_ANIM_BLEND) != 0 && blendTime > 0) ? blendTime : 0;
	slot->blendStartUs = currentTime;
	if (reg)
	{
		slot->clip = reg->clip;
		slot->clipFirstFrame = reg->firstFrame;
	}
	else if (inst->renderModel->embeddedClip)
	{
		slot->clip = inst->renderModel->embeddedClip;
		slot->clipFirstFrame = 0;
	}
	if (addedTrack)
		SortBoneAnimTracksParentFirst(inst);
	inst->rt.MarkPoseDirty();
	return qtrue;
}

qboolean G2API_SetBoneAnim(CGhoul2Info* ghlInfo, const char* boneName, const int startFrame, const int endFrame,
						   const int flags, const float animSpeed, const int64_t currentTime, const float setFrame,
						   const int64_t blendTime)
{
	const int idx = G2API_GetBoneIndex(ghlInfo, boneName, qtrue);
	if (idx < 0)
		return qfalse;
	return G2API_SetBoneAnimIndex(ghlInfo, idx, startFrame, endFrame, flags, animSpeed, currentTime, setFrame,
								  blendTime);
}

qboolean G2API_GetBoneAnimIndex(CGhoul2Info* ghlInfo, const int iBoneIndex, const int64_t currentTime, float* currentFrame,
								int* startFrame, int* endFrame, int* flags, float* animSpeed, qhandle_t*)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst)
		return qfalse;
	UpdateInstancePoseAtTime(inst, currentTime);
	for (const BoneAnimTrackState& ba : inst->boneAnims)
	{
		if (ba.boneIndex == iBoneIndex)
		{
			if (currentFrame)
				*currentFrame = ba.currentFrame;
			if (startFrame)
				*startFrame = ba.startFrame;
			if (endFrame)
				*endFrame = ba.endFrame;
			if (flags)
				*flags = ba.flags;
			if (animSpeed)
				*animSpeed = ba.animSpeed;
			return qtrue;
		}
	}
	return qfalse;
}

qboolean G2API_GetBoneAnim(CGhoul2Info* ghlInfo, const char* boneName, const int64_t currentTime, float* currentFrame,
						   int* startFrame, int* endFrame, int* flags, float* animSpeed, qhandle_t* modelList)
{
	const int idx = G2API_GetBoneIndex(ghlInfo, boneName, qfalse);
	if (idx < 0)
		return qfalse;
	return G2API_GetBoneAnimIndex(ghlInfo, idx, currentTime, currentFrame, startFrame, endFrame, flags, animSpeed,
								  modelList);
}

qboolean G2API_GetAnimRangeIndex(CGhoul2Info* ghlInfo, const int boneIndex, int* startFrame, int* endFrame)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst)
		return qfalse;
	for (const BoneAnimTrackState& ba : inst->boneAnims)
	{
		if (ba.boneIndex == boneIndex)
		{
			if (startFrame)
				*startFrame = ba.startFrame;
			if (endFrame)
				*endFrame = ba.endFrame;
			return qtrue;
		}
	}
	return qfalse;
}

qboolean G2API_PauseBoneAnimIndex(CGhoul2Info* ghlInfo, const int boneIndex, const int64_t currentTime)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst)
		return qfalse;
	for (BoneAnimTrackState& ba : inst->boneAnims)
	{
		if (ba.boneIndex == boneIndex)
		{
			ba.pauseTimeUs = currentTime;
			return qtrue;
		}
	}
	return qfalse;
}

qboolean G2API_PauseBoneAnim(CGhoul2Info* ghlInfo, const char* boneName, const int64_t currentTime)
{
	const int idx = G2API_GetBoneIndex(ghlInfo, boneName, qfalse);
	return idx >= 0 ? G2API_PauseBoneAnimIndex(ghlInfo, idx, currentTime) : qfalse;
}

qboolean G2API_StopBoneAnimIndex(CGhoul2Info* ghlInfo, const int index)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst)
		return qfalse;
	for (size_t i = 0; i < inst->boneAnims.size(); ++i)
	{
		if (inst->boneAnims[i].boneIndex == index)
		{
			inst->boneAnims.erase(inst->boneAnims.begin() + (ptrdiff_t)i);
			inst->rt.layers.clear();
			inst->rt.MarkPoseDirty();
			return qtrue;
		}
	}
	return qfalse;
}

qboolean G2API_StopBoneAnim(CGhoul2Info* ghlInfo, const char* boneName)
{
	const int idx = G2API_GetBoneIndex(ghlInfo, boneName, qfalse);
	return idx >= 0 ? G2API_StopBoneAnimIndex(ghlInfo, idx) : qfalse;
}

qboolean G2API_SetBoneAnglesIndex(CGhoul2Info* ghlInfo, const int index, const vec3_t angles, const int flags,
								  const Eorientations yaw, const Eorientations pitch, const Eorientations roll,
								  qhandle_t*, int64_t, int64_t)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || !angles)
		return qfalse;
	const bool premultOrPostmult = (flags & (BONE_ANGLES_PREMULT | BONE_ANGLES_POSTMULT)) != 0;
	float q[4];
	dfo_rt::G2BoneAnglesToQuat(angles, static_cast<dfo_rt::BoneOrient>(yaw), static_cast<dfo_rt::BoneOrient>(pitch),
							   static_cast<dfo_rt::BoneOrient>(roll), premultOrPostmult, q);
	uint32_t ovFlags = dfo_rt::kAngleOverridePost;
	if (flags & BONE_ANGLES_REPLACE)
		ovFlags = dfo_rt::kAngleOverrideReplace;
	else if (flags & BONE_ANGLES_PREMULT)
		ovFlags = dfo_rt::kAngleOverridePre;
	return inst->rt.SetBoneAngleOverride(index, q, ovFlags) ? qtrue : qfalse;
}

qboolean G2API_SetBoneAngles(CGhoul2Info* ghlInfo, const char* boneName, const vec3_t angles, const int flags,
							 const Eorientations up, const Eorientations right, const Eorientations forward,
							 qhandle_t* modelList, int64_t blendTime, int64_t currentTime)
{
	const int idx = G2API_GetBoneIndex(ghlInfo, boneName, qtrue);
	if (idx < 0)
		return qfalse;
	return G2API_SetBoneAnglesIndex(ghlInfo, idx, angles, flags, up, right, forward, modelList, blendTime, currentTime);
}

qboolean G2API_SetSurfaceOnOff(CGhoul2Info* ghlInfo, const char* surfaceName, const int flags)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || !surfaceName || !*surfaceName)
		return qfalse;
	uint32_t dfoFlags = 0;
	if (flags & G2SURFACEFLAG_OFF)
		dfoFlags |= dfo_df3::kSubtDefaultOff;
	if (flags & G2SURFACEFLAG_NODESCENDANTS)
		dfoFlags |= dfo_df3::kSubtNoDescendants;
	return inst->rt.SetSubtreeFlags(surfaceName, dfoFlags) ? qtrue : qfalse;
}

int G2API_GetSurfaceRenderStatus(CGhoul2Info* ghlInfo, const char* surfaceName)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || !inst->renderModel || !inst->renderModel->model || !surfaceName)
		return -1;
	const int idx = inst->renderModel->model->FindSubtree(surfaceName);
	if (idx < 0)
		return -1;
	return inst->rt.IsSubtreeVisible((uint32_t)idx) ? 0 : 1;
}

qboolean G2API_SetRootSurface(CGhoul2Info_v& ghlInfo, const int modelIndex, const char* surfaceName)
{
	if (!ghlInfo.IsValid() || modelIndex < 0 || modelIndex >= ghlInfo.size())
		return qfalse;
	DfoG2Instance* inst = EnsureInstance(&ghlInfo[modelIndex]);
	if (!inst || !inst->renderModel || !inst->renderModel->model)
		return qfalse;
	const int idx = inst->renderModel->model->FindSubtree(surfaceName);
	if (idx < 0)
		return qfalse;
	ghlInfo[modelIndex].mSurfaceRoot = idx;
	return qtrue;
}

char* G2API_GetSurfaceName(CGhoul2Info* ghlInfo, int surfNumber)
{
	static char sName[MAX_QPATH];
	sName[0] = '\0';
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || !inst->renderModel || !inst->renderModel->model)
		return sName;
	const auto& subt = inst->renderModel->model->ext.subtree.nodes;
	if (surfNumber >= 0 && (size_t)surfNumber < subt.size())
		Q_strncpyz(sName, subt[(size_t)surfNumber].name.c_str(), sizeof(sName));
	return sName;
}

int G2API_AddSurface(CGhoul2Info* ghlInfo, int surfaceNumber, int polyNumber, float BarycentricI, float BarycentricJ,
					 int lod)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst)
		return -1;
	GeneratedSurfSlot gs;
	gs.surfaceNumber = surfaceNumber;
	gs.polyNumber = polyNumber;
	gs.baryI = BarycentricI;
	gs.baryJ = BarycentricJ;
	gs.lod = lod;
	gs.active = true;
	inst->genSurfs.push_back(gs);
	ghlInfo->mGenSurfCount = (int)inst->genSurfs.size();
	return (int)inst->genSurfs.size() - 1;
}

qboolean G2API_RemoveSurface(CGhoul2Info* ghlInfo, const int index)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || index < 0 || (size_t)index >= inst->genSurfs.size())
		return qfalse;
	inst->genSurfs[(size_t)index].active = false;
	return qtrue;
}

int G2API_AddBolt(CGhoul2Info* ghlInfo, const char* boneName)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || !inst->renderModel || !inst->renderModel->model || !boneName || !*boneName)
		return -1;
	const dfo_rt::DfoModel& m = *inst->renderModel->model;
	const int ptIdx = m.FindPoint(boneName);
	const int boneIdx = (ptIdx < 0) ? ResolveBoneIndex(m.skeleton, boneName) : -1;
	if (ptIdx < 0 && boneIdx < 0)
		return -1;

	for (size_t i = 0; i < inst->bolts.size(); ++i)
	{
		if (inst->bolts[i].active && inst->bolts[i].pointIndex == ptIdx && inst->bolts[i].boneIndex == boneIdx)
			return (int)i;
	}
	BoltSlot bs;
	bs.name = boneName;
	bs.pointIndex = ptIdx;
	bs.boneIndex = boneIdx;
	bs.active = true;
	inst->bolts.push_back(std::move(bs));
	ghlInfo->mBoltCount = (int)inst->bolts.size();
	return (int)inst->bolts.size() - 1;
}

int G2API_AddBoltSurfNum(CGhoul2Info* ghlInfo, const int surfIndex)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || surfIndex < 0 || (size_t)surfIndex >= inst->genSurfs.size())
		return -1;
	BoltSlot bs;
	bs.genSurfaceIndex = surfIndex;
	bs.active = true;
	inst->bolts.push_back(std::move(bs));
	ghlInfo->mBoltCount = (int)inst->bolts.size();
	return (int)inst->bolts.size() - 1;
}

qboolean G2API_RemoveBolt(CGhoul2Info* ghlInfo, const int index)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || index < 0 || (size_t)index >= inst->bolts.size())
		return qfalse;
	inst->bolts[(size_t)index].active = false;
	return qtrue;
}

qboolean G2API_AttachG2Model(CGhoul2Info* ghlInfo, CGhoul2Info* ghlInfoTo, int toBoltIndex, int toModel)
{
	if (!ghlInfo || !ghlInfoTo || !ghlInfo->mValid || !ghlInfoTo->mValid || toBoltIndex < 0 || toModel < 0)
		return qfalse;
	ghlInfo->mModelBoltLink = ((toModel & MODEL_AND) << MODEL_SHIFT) | ((toBoltIndex & BOLT_AND) << BOLT_SHIFT);
	return qtrue;
}

qboolean G2API_DetachG2Model(CGhoul2Info* ghlInfo)
{
	if (!ghlInfo)
		return qfalse;
	ghlInfo->mModelBoltLink = -1;
	return qtrue;
}

qboolean G2API_AttachEnt(int* boltInfo, CGhoul2Info* ghlInfoTo, int toBoltIndex, int entNum, int toModelNum)
{
	if (!boltInfo || !ghlInfoTo || !ghlInfoTo->mValid || toBoltIndex < 0)
		return qfalse;
	*boltInfo = ((entNum & ENTITY_AND) << ENTITY_SHIFT) | ((toModelNum & MODEL_AND) << MODEL_SHIFT) |
				((toBoltIndex & BOLT_AND) << BOLT_SHIFT);
	return qtrue;
}

qboolean G2API_SetNewOrigin(CGhoul2Info* ghlInfo, const int boltIndex)
{
	if (!ghlInfo || !ghlInfo->mValid)
		return qfalse;
	ghlInfo->mNewOrigin = boltIndex;
	return qtrue;
}

qboolean G2API_GetBoltMatrix(CGhoul2Info_v& ghoul2, const int modelIndex, const int boltIndex, mdxaBone_t* matrix,
							 const vec3_t angles, const vec3_t position, const int64_t frameNum, qhandle_t*,
							 const vec3_t scale)
{
	if (!matrix)
		return qfalse;
	dfo_anim::Mat3x4 worldEnt = WorldMatrixFromAnglesPosScale(angles, position, scale);
	CopyToMdxaBone(worldEnt, *matrix);
	if (!ghoul2.IsValid() || modelIndex < 0 || modelIndex >= ghoul2.size())
		return qfalse;

	DfoG2Instance* inst = EnsureInstance(&ghoul2[modelIndex]);
	if (!inst)
		return qfalse;
	UpdateInstancePoseAtTime(inst, frameNum);

	dfo_anim::Mat3x4 localBolt;
	if (!EvaluateBoltLocal(inst, boltIndex, localBolt))
		return qfalse;

	// Compose through parent bolt chain if this model is bolted onto another model.
	if (ghoul2[modelIndex].mModelBoltLink != -1)
	{
		const int parentMod = (ghoul2[modelIndex].mModelBoltLink >> MODEL_SHIFT) & MODEL_AND;
		const int parentBolt = (ghoul2[modelIndex].mModelBoltLink >> BOLT_SHIFT) & BOLT_AND;
		if (parentMod >= 0 && parentMod < ghoul2.size() && parentMod != modelIndex)
		{
			if (DfoG2Instance* pInst = EnsureInstance(&ghoul2[parentMod]))
			{
				UpdateInstancePoseAtTime(pInst, frameNum);
				dfo_anim::Mat3x4 pBolt;
				if (EvaluateBoltLocal(pInst, parentBolt, pBolt))
					localBolt = Mul3x4(pBolt, localBolt);
			}
		}
	}

	const dfo_anim::Mat3x4 finalMat = Mul3x4(worldEnt, localBolt);
	CopyToMdxaBone(finalMat, *matrix);
	return qtrue;
}

void G2API_GiveMeVectorFromMatrix(mdxaBone_t& boltMatrix, Eorientations flags, vec3_t& vec)
{
	switch (flags)
	{
	case ORIGIN:
		vec[0] = boltMatrix.matrix[0][3];
		vec[1] = boltMatrix.matrix[1][3];
		vec[2] = boltMatrix.matrix[2][3];
		break;
	case POSITIVE_Y:
		vec[0] = boltMatrix.matrix[0][1];
		vec[1] = boltMatrix.matrix[1][1];
		vec[2] = boltMatrix.matrix[2][1];
		break;
	case POSITIVE_X:
		vec[0] = boltMatrix.matrix[0][0];
		vec[1] = boltMatrix.matrix[1][0];
		vec[2] = boltMatrix.matrix[2][0];
		break;
	case POSITIVE_Z:
		vec[0] = boltMatrix.matrix[0][2];
		vec[1] = boltMatrix.matrix[1][2];
		vec[2] = boltMatrix.matrix[2][2];
		break;
	case NEGATIVE_Y:
		vec[0] = -boltMatrix.matrix[0][1];
		vec[1] = -boltMatrix.matrix[1][1];
		vec[2] = -boltMatrix.matrix[2][1];
		break;
	case NEGATIVE_X:
		vec[0] = -boltMatrix.matrix[0][0];
		vec[1] = -boltMatrix.matrix[1][0];
		vec[2] = -boltMatrix.matrix[2][0];
		break;
	case NEGATIVE_Z:
		vec[0] = -boltMatrix.matrix[0][2];
		vec[1] = -boltMatrix.matrix[1][2];
		vec[2] = -boltMatrix.matrix[2][2];
		break;
	default: VectorClear(vec); break;
	}
}

void G2API_CollisionDetect(CCollisionRecord* collRecMap, CGhoul2Info_v& ghoul2, const vec3_t angles,
						   const vec3_t position, int64_t frameNumber, int entNum, vec3_t rayStart, vec3_t rayEnd,
						   vec3_t scale, void*, EG2_Collision eG2TraceType, int useLod, float fRadius)
{
	if (!collRecMap || !ghoul2.IsValid() || eG2TraceType == G2_NOCOLLIDE)
		return;

	const dfo_anim::Mat3x4 world = WorldMatrixFromAnglesPosScale(angles, position, scale);
	dfo_anim::Mat3x4 worldInv;
	if (!Invert3x4(world, worldInv))
		return;

	float localStart[3], localEnd[3];
	TransformPoint(worldInv, rayStart, localStart);
	TransformPoint(worldInv, rayEnd, localEnd);

	vec3_t rayVec;
	VectorSubtract(rayEnd, rayStart, rayVec);
	const float rayLen = VectorLength(rayVec);

	int recIdx = 0;
	for (int i = 0; i < ghoul2.size() && recIdx < MAX_G2_COLLISIONS; ++i)
	{
		CGhoul2Info& g2 = ghoul2[i];
		if (!g2.mValid || (g2.mFlags & (GHOUL2_NOCOLLIDE | GHOUL2_NOMODEL)) != 0)
			continue;
		DfoG2Instance* inst = EnsureInstance(&g2);
		if (!inst)
			continue;
		UpdateInstancePoseAtTime(inst, frameNumber);

		dfo_rt::TraceHit hit;
		if (inst->rt.TraceRay(localStart, localEnd, fRadius, hit, (uint32_t)std::max(0, useLod)) && hit.hit)
		{
			CCollisionRecord& rec = collRecMap[recIdx++];
			rec.mEntityNum = entNum;
			rec.mModelIndex = i;
			rec.mSurfaceIndex = (int)hit.meshSlot;
			rec.mPolyIndex = (int)hit.triIndex;
			rec.mDistance = hit.fraction * rayLen;
			TransformPoint(world, hit.point, rec.mCollisionPosition);
			TransformDir(world, hit.normal, rec.mCollisionNormal);
			VectorNormalize(rec.mCollisionNormal);
			rec.mFlags = G2_FRONTFACE;
			rec.mMaterial = 0;
			rec.mLocation = 0;
			rec.mBarycentricI = 0.333f;
			rec.mBarycentricJ = 0.333f;
			if (eG2TraceType == G2_RETURNONHIT)
				break;
		}
	}
}

void G2API_AddSkinGore(CGhoul2Info_v& ghoul2, SSkinGoreData& gore)
{
	if (!ghoul2.IsValid() || ghoul2.size() <= 0)
		return;
	const int modelIdx = (gore.firstModel >= 0 && gore.firstModel < ghoul2.size()) ? gore.firstModel : 0;
	DfoG2Instance* inst = EnsureInstance(&ghoul2[modelIdx]);
	if (!inst)
		return;

	if (gore.currentTime > 0)
		UpdateInstancePoseAtTime(inst, gore.currentTime, false);

	dfo_anim::Mat3x4 world = WorldMatrixFromAnglesPosScale(gore.angles, gore.position, gore.scale);
	if (modelIdx == 0 && inst->hasRenderTransform)
	{
		const float dx = inst->renderOrigin[0] - gore.position[0];
		const float dy = inst->renderOrigin[1] - gore.position[1];
		const float dz = inst->renderOrigin[2] - gore.position[2];
		if (dx * dx + dy * dy + dz * dz < 64.0f * 64.0f)
		{
			const float sx = (gore.scale[0] > 1e-4f) ? gore.scale[0] : 1.0f;
			const float sy = (gore.scale[1] > 1e-4f) ? gore.scale[1] : 1.0f;
			const float sz = (gore.scale[2] > 1e-4f) ? gore.scale[2] : 1.0f;
			world.m[0] = inst->renderAxis[0] * sx;
			world.m[1] = inst->renderAxis[3] * sy;
			world.m[2] = inst->renderAxis[6] * sz;
			world.m[3] = inst->renderOrigin[0];
			world.m[4] = inst->renderAxis[1] * sx;
			world.m[5] = inst->renderAxis[4] * sy;
			world.m[6] = inst->renderAxis[7] * sz;
			world.m[7] = inst->renderOrigin[1];
			world.m[8] = inst->renderAxis[2] * sx;
			world.m[9] = inst->renderAxis[5] * sy;
			world.m[10] = inst->renderAxis[8] * sz;
			world.m[11] = inst->renderOrigin[2];
		}
	}

	dfo_anim::Mat3x4 worldInv;
	if (!Invert3x4(world, worldInv))
		return;

	dfo_rt::SkinGoreDesc desc;
	TransformPoint(worldInv, gore.hitLocation, desc.hitLoc);
	TransformDir(worldInv, gore.rayDirection, desc.rayDir);
	TransformDir(worldInv, gore.uaxis, desc.uaxis);

	if (gore.useTheta)
	{
		float w[3] = { desc.rayDir[0], desc.rayDir[1], desc.rayDir[2] };
		const float wl = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
		if (wl > 1e-6f)
		{
			w[0] /= wl;
			w[1] /= wl;
			w[2] /= wl;
			const float ref[3] = { (std::fabs(w[0]) < 0.9f) ? 1.0f : 0.0f,
								   (std::fabs(w[0]) < 0.9f) ? 0.0f : 1.0f, 0.0f };
			float u0[3] = {
				ref[1] * w[2] - ref[2] * w[1],
				ref[2] * w[0] - ref[0] * w[2],
				ref[0] * w[1] - ref[1] * w[0],
			};
			const float u0l = std::sqrt(u0[0] * u0[0] + u0[1] * u0[1] + u0[2] * u0[2]);
			if (u0l > 1e-6f)
			{
				u0[0] /= u0l;
				u0[1] /= u0l;
				u0[2] /= u0l;
				const float v0[3] = {
					w[1] * u0[2] - w[2] * u0[1],
					w[2] * u0[0] - w[0] * u0[2],
					w[0] * u0[1] - w[1] * u0[0],
				};
				const float c = std::cos(gore.theta);
				const float s = std::sin(gore.theta);
				desc.uaxis[0] = u0[0] * c + v0[0] * s;
				desc.uaxis[1] = u0[1] * c + v0[1] * s;
				desc.uaxis[2] = u0[2] * c + v0[2] * s;
			}
		}
	}

	const float sizeU = (gore.SSize > 0.0f) ? gore.SSize : 8.0f;
	const float sizeV = (gore.TSize > 0.0f) ? gore.TSize : sizeU;
	const float depthSpan = std::fabs(gore.depthEnd - gore.depthStart);
	desc.sizeU = sizeU;
	desc.sizeV = sizeV;
	desc.depth = (depthSpan > 1e-3f && depthSpan < 100.0f) ? depthSpan : 18.0f;
	desc.traceRadius = 0.5f;
	desc.shaderHandle = gore.shader;
	desc.curTimeSec = DF3_UsToSecF(gore.currentTime);
	desc.fadeTimeSec = DF3_UsToSecF(gore.fadeOutTime);
	desc.deleteTimeSec = (gore.lifeTime > 0) ? (desc.curTimeSec + DF3_UsToSecF(gore.lifeTime)) : 0.0f;
	desc.rgbFade = gore.fadeRGB;
	desc.backFaces = gore.backFaces;
	desc.lod = 0;

	if (gore.tint[0] > 0.0f || gore.tint[1] > 0.0f || gore.tint[2] > 0.0f || gore.tint[3] > 0.0f)
	{
		desc.rgba[0] = gore.tint[0];
		desc.rgba[1] = gore.tint[1];
		desc.rgba[2] = gore.tint[2];
		desc.rgba[3] = gore.tint[3];
	}

	inst->rt.AddSkinGore(desc);
}

void G2API_ClearSkinGore(CGhoul2Info_v& ghoul2)
{
	if (!ghoul2.IsValid())
		return;
	for (int i = 0; i < ghoul2.size(); ++i)
	{
		if (DfoG2Instance* inst = GetInstance(&ghoul2[i]))
			inst->rt.ClearSkinGore();
	}
}

void RE_AddDfoEntityScorch(const refDfoScorch_t* scorch)
{
	if (!scorch || scorch->entityKey <= 0 || scorch->hModel <= 0 || scorch->shader <= 0)
		return;
	const model_t* mod = R_GetModelByHandle(scorch->hModel);
	if (!mod || mod->type != MOD_DFO || !mod->data.dfo)
		return;
	const dfoRenderModel_t* rm = static_cast<const dfoRenderModel_t*>(mod->data.dfo);
	if (!rm->model)
		return;

	DirectDfoGoreStore& store = gDirectDfoGore[scorch->entityKey];
	if (store.hModel != scorch->hModel || store.rt.model.get() != rm->model.get())
	{
		store.hModel = scorch->hModel;
		store.rt.ClearSkinGore();
		if (!store.rt.Init(rm->model))
			return;
	}

	if (scorch->skinMatrices && scorch->numBones > 0)
	{
		const size_t nBones = std::min((size_t)scorch->numBones, rm->model->skeleton.BoneCount());
		store.rt.skinMatrices.resize(nBones);
		for (size_t b = 0; b < nBones; ++b)
			std::memcpy(store.rt.skinMatrices[b].m, scorch->skinMatrices + b * 12u, sizeof(float) * 12u);
	}
	else if (!rm->restSkinMatrices.empty())
	{
		store.rt.skinMatrices = rm->restSkinMatrices;
	}
	store.rt.collisionValid = false;
	++store.rt.poseGeneration;

	dfo_anim::Mat3x4 world{};
	world.m[0] = scorch->entAxis[0][0]; world.m[1] = scorch->entAxis[1][0]; world.m[2]  = scorch->entAxis[2][0]; world.m[3]  = scorch->entOrigin[0];
	world.m[4] = scorch->entAxis[0][1]; world.m[5] = scorch->entAxis[1][1]; world.m[6]  = scorch->entAxis[2][1]; world.m[7]  = scorch->entOrigin[1];
	world.m[8] = scorch->entAxis[0][2]; world.m[9] = scorch->entAxis[1][2]; world.m[10] = scorch->entAxis[2][2]; world.m[11] = scorch->entOrigin[2];

	dfo_anim::Mat3x4 worldInv;
	if (!Invert3x4(world, worldInv))
		return;

	dfo_rt::SkinGoreDesc desc;
	TransformPoint(worldInv, scorch->hitLocation, desc.hitLoc);
	TransformDir(worldInv, scorch->rayDirection, desc.rayDir);

	float w[3] = { desc.rayDir[0], desc.rayDir[1], desc.rayDir[2] };
	const float wl = std::sqrt(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
	if (wl < 1e-6f)
		return;
	w[0] /= wl;
	w[1] /= wl;
	w[2] /= wl;
	const float ref[3] = { (std::fabs(w[0]) < 0.9f) ? 1.0f : 0.0f,
						   (std::fabs(w[0]) < 0.9f) ? 0.0f : 1.0f, 0.0f };
	float u0[3] = {
		ref[1] * w[2] - ref[2] * w[1],
		ref[2] * w[0] - ref[0] * w[2],
		ref[0] * w[1] - ref[1] * w[0],
	};
	const float u0l = std::sqrt(u0[0] * u0[0] + u0[1] * u0[1] + u0[2] * u0[2]);
	if (u0l > 1e-6f)
	{
		u0[0] /= u0l; u0[1] /= u0l; u0[2] /= u0l;
		const float v0[3] = {
			w[1] * u0[2] - w[2] * u0[1],
			w[2] * u0[0] - w[0] * u0[2],
			w[0] * u0[1] - w[1] * u0[0],
		};
		const float c = std::cos(scorch->theta);
		const float s = std::sin(scorch->theta);
		desc.uaxis[0] = u0[0] * c + v0[0] * s;
		desc.uaxis[1] = u0[1] * c + v0[1] * s;
		desc.uaxis[2] = u0[2] * c + v0[2] * s;
	}

	desc.sizeU = (scorch->sizeU > 0.0f) ? scorch->sizeU : 10.0f;
	desc.sizeV = (scorch->sizeV > 0.0f) ? scorch->sizeV : desc.sizeU;
	desc.depth = (scorch->depth > 1e-3f) ? scorch->depth : 28.0f;
	desc.traceRadius = 1.0f;
	desc.shaderHandle = scorch->shader;
	desc.curTimeSec = (float)tr.refdef.time * 0.001f;
	desc.fadeTimeSec = (scorch->fadeOutMs > 0) ? ((float)scorch->fadeOutMs * 0.001f) : 0.0f;
	desc.deleteTimeSec = (scorch->lifeTimeMs > 0) ? (desc.curTimeSec + (float)scorch->lifeTimeMs * 0.001f) : 0.0f;
	desc.rgbFade = (scorch->fadeRGB != qfalse);
	desc.backFaces = false;
	desc.lod = 0;
	if (scorch->tint[0] > 0.0f || scorch->tint[1] > 0.0f || scorch->tint[2] > 0.0f || scorch->tint[3] > 0.0f)
	{
		desc.rgba[0] = scorch->tint[0];
		desc.rgba[1] = scorch->tint[1];
		desc.rgba[2] = scorch->tint[2];
		desc.rgba[3] = scorch->tint[3];
	}
	store.rt.AddSkinGore(desc);
}

void RE_ClearDfoEntityScorches(int entityKey)
{
	if (entityKey <= 0)
	{
		gDirectDfoGore.clear();
		return;
	}
	gDirectDfoGore.erase(entityKey);
}

void G2API_ListBones(CGhoul2Info* ghlInfo, int)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || !inst->renderModel || !inst->renderModel->model)
		return;
	const auto& nodes = inst->renderModel->model->skeleton.nodes;
	for (size_t i = 0; i < nodes.size(); ++i)
		CL_RefPrintf(PRINT_ALL, "bone %3zu: %s (parent=%d)\n", i, nodes[i].name.c_str(), nodes[i].parent);
}

void G2API_ListSurfaces(CGhoul2Info* ghlInfo)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst || !inst->renderModel || !inst->renderModel->model)
		return;
	const auto& subt = inst->renderModel->model->ext.subtree.nodes;
	for (size_t i = 0; i < subt.size(); ++i)
		CL_RefPrintf(PRINT_ALL, "surface %3zu: %s (visible=%d)\n", i, subt[i].name.c_str(),
					 inst->rt.IsSubtreeVisible((uint32_t)i) ? 1 : 0);
}

// Ragdoll & IK kinematic interface stubs (PHY-04 Jolt ragdoll replaces these after pilot).
void G2API_AnimateG2Models(CGhoul2Info_v& ghoul2, int64_t currentTime, CRagDollUpdateParams*)
{
	if (!ghoul2.IsValid())
		return;
	for (int i = 0; i < ghoul2.size(); ++i)
	{
		if (DfoG2Instance* inst = EnsureInstance(&ghoul2[i]))
			UpdateInstancePoseAtTime(inst, currentTime);
	}
}

qboolean DFO_RagdollGetPose(CGhoul2Info_v& ghoul2, const void** outSkeleton, const void** outWorldMatrices)
{
	if (!ghoul2.IsValid() || ghoul2.size() <= 0)
		return qfalse;
	DfoG2Instance* inst = EnsureInstance(&ghoul2[0]);
	if (!inst || !inst->renderModel || !inst->renderModel->model)
		return qfalse;
	if (outSkeleton)
		*outSkeleton = &inst->renderModel->model->skeleton;
	if (outWorldMatrices)
		*outWorldMatrices = &inst->rt.worldMatrices;
	return qtrue;
}

qboolean DFO_RagdollApplyPose(CGhoul2Info_v& ghoul2, const void* worldMatrices, size_t count)
{
	if (!ghoul2.IsValid() || ghoul2.size() <= 0 || !worldMatrices)
		return qfalse;
	DfoG2Instance* inst = EnsureInstance(&ghoul2[0]);
	if (!inst)
		return qfalse;
	inst->ragdollActive = true;
	return inst->rt.ApplyWorldBoneMatrices(static_cast<const dfo_anim::Mat3x4*>(worldMatrices), count) ? qtrue : qfalse;
}

void DFO_RagdollClear(CGhoul2Info_v& ghoul2)
{
	if (!ghoul2.IsValid() || ghoul2.size() <= 0)
		return;
	if (DfoG2Instance* inst = GetInstance(&ghoul2[0]))
	{
		inst->ragdollActive = false;
		inst->rt.ClearExternalPose();
	}
}

void G2API_SetRagDoll(CGhoul2Info_v& ghoul2, CRagDollParams* parms)
{
	if (!ghoul2.IsValid() || !parms)
		return;
	parms->CallRagDollBegin = false;
	VectorClear(parms->pelvisAnglesOffset);
	VectorClear(parms->pelvisPositionOffset);
	if (ghoul2.size() > 0)
	{
		if (DfoG2Instance* inst = GetInstance(&ghoul2[0]))
			inst->ragdollActive = (parms->RagPhase == CRagDollParams::RP_START_DEATH_ANIM);
	}
}

qboolean G2API_RagPCJConstraint(CGhoul2Info_v&, const char*, vec3_t, vec3_t) { return qtrue; }
qboolean G2API_RagPCJGradientSpeed(CGhoul2Info_v&, const char*, const float) { return qtrue; }
qboolean G2API_RagEffectorGoal(CGhoul2Info_v&, const char*, vec3_t) { return qtrue; }
qboolean G2API_RagEffectorKick(CGhoul2Info_v&, const char*, vec3_t) { return qtrue; }
qboolean G2API_RagForceSolve(CGhoul2Info_v&, qboolean) { return qtrue; }
qboolean G2API_SetBoneIKState(CGhoul2Info_v&, int64_t, const char*, int, sharedSetBoneIKStateParams_t*) { return qtrue; }
qboolean G2API_IKMove(CGhoul2Info_v&, int64_t, sharedIKMoveParams_t*) { return qtrue; }

void G2API_SetFacialState(CGhoul2Info* ghlInfo, int viseme, float visemeWeight, int emotion, float emotionWeight, float blinkWeight)
{
	DfoG2Instance* inst = EnsureInstance(ghlInfo);
	if (!inst)
		return;
	inst->rt.SetFacialState(viseme, visemeWeight, emotion, emotionWeight, blinkWeight);
}

// ---------------------------------------------------------------------------
// Savegame serialization for .dfo model instances (DF3_SAVE_FORMAT_VERSION 29)

void G2API_SaveGhoul2Models(CGhoul2Info_v& ghoul2)
{
	df3::SavedGameHelper saved_game(&df3::SavedGame::get_instance());
	const int32_t modelCount = (!ghoul2.IsValid()) ? 0 : (int32_t)ghoul2.size();
	saved_game.write<int32_t>(modelCount);

	for (int32_t i = 0; i < modelCount; ++i)
	{
		const CGhoul2Info& g2 = ghoul2[i];
		saved_game.write<int32_t>(g2.mModelindex);
		saved_game.write<int32_t>(g2.animModelIndexOffset);
		saved_game.write<int32_t>(g2.mCustomShader);
		saved_game.write<int32_t>(g2.mCustomSkin);
		saved_game.write<int32_t>(g2.mModelBoltLink);
		saved_game.write<int32_t>(g2.mSurfaceRoot);
		saved_game.write<int32_t>(g2.mLodBias);
		saved_game.write<int32_t>(g2.mNewOrigin);
		saved_game.write<int32_t>(g2.mFlags);
		saved_game.write<int8_t>(g2.mValid ? 1 : 0);
		saved_game.write<int8_t>(g2.mFileName);

		std::vector<uint8_t> rtState;
		DfoG2Instance* inst =
			(g2.mInstanceId >= 0 && (size_t)g2.mInstanceId < gInstances.size()) ? gInstances[(size_t)g2.mInstanceId].get() : nullptr;
		if (inst)
			inst->rt.SerializeState(rtState);

		const uint32_t rtLen = (uint32_t)rtState.size();
		saved_game.write<uint32_t>(rtLen);
		if (rtLen > 0)
			saved_game.write<uint8_t>(rtState.data(), (int)rtLen);

		// Save active bone animation track parameters.
		const uint32_t animCount = inst ? (uint32_t)inst->boneAnims.size() : 0u;
		saved_game.write<uint32_t>(animCount);
		if (inst)
		{
			for (const BoneAnimTrackState& ba : inst->boneAnims)
			{
				saved_game.write<int32_t>(ba.boneIndex);
				saved_game.write<int32_t>(ba.startFrame);
				saved_game.write<int32_t>(ba.endFrame);
				saved_game.write<int32_t>(ba.flags);
				saved_game.write<float>(ba.animSpeed);
				saved_game.write<int64_t>(ba.startTimeUs);
				saved_game.write<int64_t>(ba.pauseTimeUs);
				saved_game.write<float>(ba.currentFrame);
				saved_game.write<int64_t>(ba.blendTimeUs);
			}
		}

		// Save active bolts by name.
		const uint32_t boltCount = inst ? (uint32_t)inst->bolts.size() : 0u;
		saved_game.write<uint32_t>(boltCount);
		if (inst)
		{
			for (const BoltSlot& bs : inst->bolts)
			{
				char bname[MAX_QPATH] = {};
				Q_strncpyz(bname, bs.name.c_str(), sizeof(bname));
				saved_game.write<int8_t>(bs.active ? 1 : 0);
				saved_game.write<int8_t>(bname);
			}
		}
	}
}

void G2API_LoadGhoul2Models(CGhoul2Info_v& ghoul2, char*)
{
	// EvaluateFields(GENT) overwrote ghoul2.mItem with raw bytes from the save file;
	// zero it without freeing the stale handle before allocating fresh entries.
	ghoul2.kill();
	df3::SavedGameHelper saved_game(&df3::SavedGame::get_instance());

	int32_t modelCount = 0;
	saved_game.read<int32_t>(modelCount);
	if (modelCount < 0 || modelCount > 64)
		Com_Error(ERR_DROP, "G2API_LoadGhoul2Models: invalid model count %d", modelCount);

	for (int32_t i = 0; i < modelCount; ++i)
	{
		CGhoul2Info g2;
		int8_t validByte = 0;
		saved_game.read<int32_t>(g2.mModelindex);
		saved_game.read<int32_t>(g2.animModelIndexOffset);
		saved_game.read<int32_t>(g2.mCustomShader);
		saved_game.read<int32_t>(g2.mCustomSkin);
		saved_game.read<int32_t>(g2.mModelBoltLink);
		saved_game.read<int32_t>(g2.mSurfaceRoot);
		saved_game.read<int32_t>(g2.mLodBias);
		saved_game.read<int32_t>(g2.mNewOrigin);
		saved_game.read<int32_t>(g2.mFlags);
		saved_game.read<int8_t>(validByte);
		g2.mValid = (validByte != 0);
		saved_game.read<int8_t>(g2.mFileName);
		g2.mFileName[MAX_QPATH - 1] = '\0';

		uint32_t rtLen = 0;
		saved_game.read<uint32_t>(rtLen);
		if (rtLen > 1024u * 1024u)
			Com_Error(ERR_DROP, "G2API_LoadGhoul2Models: oversized runtime state (%u)", rtLen);
		std::vector<uint8_t> rtState(rtLen);
		if (rtLen > 0)
			saved_game.read<uint8_t>(rtState.data(), (int)rtLen);

		uint32_t animCount = 0;
		saved_game.read<uint32_t>(animCount);
		if (animCount > 128u)
			Com_Error(ERR_DROP, "G2API_LoadGhoul2Models: too many bone anims (%u)", animCount);
		std::vector<BoneAnimTrackState> savedAnims(animCount);
		for (uint32_t a = 0; a < animCount; ++a)
		{
			auto& ba = savedAnims[a];
			saved_game.read<int32_t>(ba.boneIndex);
			saved_game.read<int32_t>(ba.startFrame);
			saved_game.read<int32_t>(ba.endFrame);
			saved_game.read<int32_t>(ba.flags);
			saved_game.read<float>(ba.animSpeed);
			saved_game.read<int64_t>(ba.startTimeUs);
			saved_game.read<int64_t>(ba.pauseTimeUs);
			saved_game.read<float>(ba.currentFrame);
			saved_game.read<int64_t>(ba.blendTimeUs);
		}

		uint32_t boltCount = 0;
		saved_game.read<uint32_t>(boltCount);
		if (boltCount > 256u)
			Com_Error(ERR_DROP, "G2API_LoadGhoul2Models: too many bolts (%u)", boltCount);
		std::vector<std::pair<bool, std::string>> savedBolts;
		savedBolts.reserve(boltCount);
		for (uint32_t b = 0; b < boltCount; ++b)
		{
			int8_t act = 0;
			char bname[MAX_QPATH] = {};
			saved_game.read<int8_t>(act);
			saved_game.read<int8_t>(bname);
			bname[MAX_QPATH - 1] = '\0';
			savedBolts.emplace_back(act != 0, std::string(bname));
		}

		if (g2.mValid && g2.mFileName[0])
		{
			if (DfoG2Instance* inst = EnsureInstance(&g2))
			{
				if (rtLen > 0)
				{
					std::string err;
					if (!inst->rt.DeserializeState(rtState.data(), rtState.size(), err))
						Com_Error(ERR_DROP, "G2API_LoadGhoul2Models: corrupt state for '%s': %s", g2.mFileName,
								  err.c_str());
				}
				for (const auto& ba : savedAnims)
				{
					// ba.startTimeUs was already saved in its backdated form; pass setFrame = -1
					// so G2API_SetBoneAnimIndex does not backdate startTimeUs a second time.
					G2API_SetBoneAnimIndex(&g2, ba.boneIndex, ba.startFrame, ba.endFrame, ba.flags, ba.animSpeed,
										   ba.startTimeUs, -1.0f, ba.blendTimeUs);
					for (BoneAnimTrackState& live : inst->boneAnims)
					{
						if (live.boneIndex == ba.boneIndex)
						{
							live.currentFrame = ba.currentFrame;
							break;
						}
					}
					if (ba.pauseTimeUs != 0)
						G2API_PauseBoneAnimIndex(&g2, ba.boneIndex, ba.pauseTimeUs);
				}
				for (const auto& sb : savedBolts)
				{
					const int bi = G2API_AddBolt(&g2, sb.second.c_str());
					if (bi >= 0 && !sb.first)
						G2API_RemoveBolt(&g2, bi);
				}
			}
		}
		ghoul2.push_back(g2);
	}
	saved_game.ensure_all_data_read();
}

void G2API_LoadSaveCodeDestructGhoul2Info(CGhoul2Info_v& ghoul2)
{
	G2API_CleanGhoul2Models(ghoul2);
}
