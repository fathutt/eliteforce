/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_COMMON_DFO_G2_TYPES_CORE_H
#define DF3_RENDER_COMMON_DFO_G2_TYPES_CORE_H

// Unified .dfo 2.0 model instance handle types and G2API facade declarations
// (MDL-05: replaces src/render/ghoul2/* and src/render/common/mdx_format.h).
//
// Zero retail .glm/.gla/.md3 format structures live here: every live model
// instance is backed by dfo_rt::DfoModelInstance + dfo_anim::Clip inside
// src/render/vulkan/tr_dfo.cpp.

#include "core/q_shared.h"

#include <cassert>
#include <cstring>
#include <vector>

class CMiniHeap;
struct model_s;

// ---------------------------------------------------------------------------
// Time clocks & bit packing for model/bolt attachment handles

#define G2T_SV_TIME (0)
#define G2T_CG_TIME (1)
#define NUM_G2T_TIME (2)

#define ENTITY_WIDTH 12
#define MODEL_WIDTH 10
#define BOLT_WIDTH 10

#define MODEL_AND ((1 << MODEL_WIDTH) - 1)
#define BOLT_AND ((1 << BOLT_WIDTH) - 1)
#define ENTITY_AND ((1 << ENTITY_WIDTH) - 1)

#define BOLT_SHIFT 0
#define MODEL_SHIFT (BOLT_SHIFT + BOLT_WIDTH)
#define ENTITY_SHIFT (MODEL_SHIFT + MODEL_WIDTH)

// ---------------------------------------------------------------------------
// Surface, bone animation, bone angle, and model flags

#define G2SURFACEFLAG_ISBOLT 0x00000001
#define G2SURFACEFLAG_OFF 0x00000002
#define G2SURFACEFLAG_NODESCENDANTS 0x00000004
#define G2SURFACEFLAG_GENERATED 0x00000008

#define BONE_ANGLES_PREMULT 0x0001
#define BONE_ANGLES_POSTMULT 0x0002
#define BONE_ANGLES_REPLACE 0x0004
#define BONE_ANGLES_RAGDOLL 0x2000
#define BONE_ANGLES_IK 0x4000
#define BONE_ANGLES_TOTAL (BONE_ANGLES_PREMULT | BONE_ANGLES_POSTMULT | BONE_ANGLES_REPLACE)

#define BONE_ANIM_OVERRIDE 0x0008
#define BONE_ANIM_OVERRIDE_LOOP 0x0010
#define BONE_ANIM_OVERRIDE_FREEZE (0x0040 + BONE_ANIM_OVERRIDE)
#define BONE_ANIM_BLEND 0x0080
#define BONE_ANIM_NO_LERP 0x1000
#define BONE_ANIM_TOTAL \
	(BONE_ANIM_NO_LERP | BONE_ANIM_OVERRIDE | BONE_ANIM_OVERRIDE_LOOP | BONE_ANIM_OVERRIDE_FREEZE | BONE_ANIM_BLEND)

#define BONE_INDEX_INVALID -1

#define GHOUL2_NOCOLLIDE 0x001
#define GHOUL2_NORENDER 0x002
#define GHOUL2_NOMODEL 0x004
#define GHOUL2_NEWORIGIN 0x008

#define MAX_GHOUL_COUNT_BITS 8

// Row-major 3x4 affine transform (matches dfo_anim::Mat3x4 layout).
struct mdxaBone_t
{
	float matrix[3][4];

	void sg_export(df3::SavedGameHelper& saved_game) const { saved_game.write<float>(matrix); }
	void sg_import(df3::SavedGameHelper& saved_game) { saved_game.read<float>(matrix); }
};

// ---------------------------------------------------------------------------
// Collision trace record

#define G2_FRONTFACE 1
#define G2_BACKFACE 0

class CCollisionRecord
{
public:
	float mDistance;
	int mEntityNum;
	int mModelIndex;
	int mPolyIndex;
	int mSurfaceIndex;
	vec3_t mCollisionPosition;
	vec3_t mCollisionNormal;
	int mFlags;
	int mMaterial;
	int mLocation;
	float mBarycentricI;
	float mBarycentricJ;

	CCollisionRecord() : mDistance(100000.0f), mEntityNum(-1) {}

	void sg_export(df3::SavedGameHelper& saved_game) const
	{
		saved_game.write<float>(mDistance);
		saved_game.write<int32_t>(mEntityNum);
		saved_game.write<int32_t>(mModelIndex);
		saved_game.write<int32_t>(mPolyIndex);
		saved_game.write<int32_t>(mSurfaceIndex);
		saved_game.write<float>(mCollisionPosition);
		saved_game.write<float>(mCollisionNormal);
		saved_game.write<int32_t>(mFlags);
		saved_game.write<int32_t>(mMaterial);
		saved_game.write<int32_t>(mLocation);
		saved_game.write<float>(mBarycentricI);
		saved_game.write<float>(mBarycentricJ);
	}

	void sg_import(df3::SavedGameHelper& saved_game)
	{
		saved_game.read<float>(mDistance);
		saved_game.read<int32_t>(mEntityNum);
		saved_game.read<int32_t>(mModelIndex);
		saved_game.read<int32_t>(mPolyIndex);
		saved_game.read<int32_t>(mSurfaceIndex);
		saved_game.read<float>(mCollisionPosition);
		saved_game.read<float>(mCollisionNormal);
		saved_game.read<int32_t>(mFlags);
		saved_game.read<int32_t>(mMaterial);
		saved_game.read<int32_t>(mLocation);
		saved_game.read<float>(mBarycentricI);
		saved_game.read<float>(mBarycentricJ);
	}
};

enum EG2_Collision
{
	G2_NOCOLLIDE,
	G2_COLLIDE,
	G2_RETURNONHIT
};

// ---------------------------------------------------------------------------
// Lightweight .dfo model instance descriptor (backed by dfo_rt::DfoModelInstance)

class CGhoul2Info
{
public:
	int mModelindex = -1;
	int animModelIndexOffset = 0;
	qhandle_t mCustomShader = 0;
	qhandle_t mCustomSkin = 0; // CS_CHARSKINS configstring index (serialized in saves)
	qhandle_t mSkin = 0;       // Resolved renderer gSkins[] handle (set by G2API_SetSkin / G2API_SetGhoul2ModelIndexes)
	int mModelBoltLink = -1;
	int mSurfaceRoot = 0;
	int mLodBias = 0;
	int mNewOrigin = -1;
	qhandle_t mModel = 0;
	char mFileName[MAX_QPATH] = {};
	int mFlags = 0;
	bool mValid = false;

	// Handle into the engine-side dfo_rt::DfoModelInstance pool in tr_dfo.cpp.
	int mInstanceId = -1;
	// Lightweight counters mirrored from the engine instance for game checks.
	int mBoltCount = 0;
	int mGenSurfCount = 0;

	CGhoul2Info() = default;
};

class IGhoul2InfoArray
{
public:
	virtual ~IGhoul2InfoArray() = default;
	virtual int New() = 0;
	virtual void Delete(int handle) = 0;
	virtual bool IsValid(int handle) const = 0;
	virtual std::vector<CGhoul2Info>& Get(int handle) = 0;
	virtual const std::vector<CGhoul2Info>& Get(int handle) const = 0;
};

#ifdef RENDERER
IGhoul2InfoArray& TheGhoul2InfoArray();
#elif defined(DF3_ENGINE)
IGhoul2InfoArray& _TheGhoul2InfoArray();
#else
IGhoul2InfoArray& TheGameGhoul2InfoArray();
#endif

class CGhoul2Info_v
{
	int mItem = 0;

	IGhoul2InfoArray& InfoArray() const
	{
#ifdef RENDERER
		return TheGhoul2InfoArray();
#elif defined(DF3_ENGINE)
		return _TheGhoul2InfoArray();
#else
		return TheGameGhoul2InfoArray();
#endif
	}

	void Alloc()
	{
		assert(!mItem);
		mItem = InfoArray().New();
		assert(InfoArray().IsValid(mItem));
	}

	void Free()
	{
		if (mItem)
		{
			assert(InfoArray().IsValid(mItem));
			InfoArray().Delete(mItem);
			mItem = 0;
		}
	}

	std::vector<CGhoul2Info>& Array()
	{
		assert(InfoArray().IsValid(mItem));
		return InfoArray().Get(mItem);
	}

	const std::vector<CGhoul2Info>& Array() const
	{
		assert(InfoArray().IsValid(mItem));
		return InfoArray().Get(mItem);
	}

public:
	CGhoul2Info_v() = default;
	~CGhoul2Info_v() { Free(); }

	void operator=(const CGhoul2Info_v& other) { mItem = other.mItem; }

	void DeepCopy(const CGhoul2Info_v& other)
	{
		Free();
		if (other.mItem)
		{
			Alloc();
			Array() = other.Array();
		}
	}

	CGhoul2Info& operator[](int idx)
	{
		assert(mItem);
		assert(idx >= 0 && idx < size());
		return Array()[(size_t)idx];
	}

	const CGhoul2Info& operator[](int idx) const
	{
		assert(mItem);
		assert(idx >= 0 && idx < size());
		return Array()[(size_t)idx];
	}

	void resize(int num)
	{
		assert(num >= 0);
		if (num && !mItem)
			Alloc();
		if (mItem || num)
			Array().resize((size_t)num);
	}

	void clear() { Free(); }

	void push_back(const CGhoul2Info& model)
	{
		if (!mItem)
			Alloc();
		Array().push_back(model);
	}

	int size() const
	{
		if (!IsValid())
			return 0;
		return static_cast<int>(Array().size());
	}

	bool IsValid() const { return InfoArray().IsValid(mItem); }
	void kill() { mItem = 0; }

	void sg_export(df3::SavedGameHelper& saved_game) const { saved_game.write<int32_t>(mItem); }
	void sg_import(df3::SavedGameHelper& saved_game) { saved_game.read<int32_t>(mItem); }
};

#endif // DF3_RENDER_COMMON_DFO_G2_TYPES_CORE_H

#if defined(DF3_Q_SHARED_COMPLETE) && !defined(DF3_RENDER_COMMON_DFO_G2_TYPES_API_H)
#define DF3_RENDER_COMMON_DFO_G2_TYPES_API_H

// ---------------------------------------------------------------------------
// Ragdoll parameter structs (kept as kinematic interface until PHY-04 Jolt)

struct SRagDollEffectorCollision
{
	vec3_t effectorPosition;
	const trace_t& tr;
	bool useTracePlane;

	SRagDollEffectorCollision(const vec3_t effectorPos, const trace_t& t) : tr(t), useTracePlane(false)
	{
		VectorCopy(effectorPos, effectorPosition);
	}
};

class CRagDollUpdateParams
{
public:
	vec3_t angles;
	vec3_t position;
	vec3_t scale;
	vec3_t velocity;
	int me;
	int settleFrame;
	int groundEnt;
	qboolean CallRagDollBegin;

	virtual void EffectorCollision(const SRagDollEffectorCollision& /*data*/) { assert(0); }
	virtual void RagDollBegin() { assert(0); }
	virtual void RagDollSettled() { assert(0); }
	virtual void Collision() { assert(0); }
#ifdef _DEBUG
	virtual void DebugLine(vec3_t /*p1*/, vec3_t /*p2*/, int /*color*/, bool /*bbox*/) { assert(0); }
#endif
};

class CRagDollParams
{
public:
	enum ERagPhase
	{
		RP_START_DEATH_ANIM,
		RP_END_DEATH_ANIM,
		RP_DEATH_COLLISION,
		RP_CORPSE_SHOT,
		RP_GET_PELVIS_OFFSET,
		RP_SET_PELVIS_OFFSET,
		RP_DISABLE_EFFECTORS
	};

	vec3_t angles;
	vec3_t position;
	vec3_t scale;
	vec3_t pelvisAnglesOffset;
	vec3_t pelvisPositionOffset;

	float fImpactStrength;
	float fShotStrength;
	int me;
	int groundEnt;
	int startFrame;
	int endFrame;
	int collisionType;
	bool CallRagDollBegin;
	ERagPhase RagPhase;

	enum ERagEffector
	{
		RE_MODEL_ROOT = 0x00000001,
		RE_PELVIS = 0x00000002,
		RE_LOWER_LUMBAR = 0x00000004,
		RE_UPPER_LUMBAR = 0x00000008,
		RE_THORACIC = 0x00000010,
		RE_CRANIUM = 0x00000020,
		RE_RHUMEROUS = 0x00000040,
		RE_LHUMEROUS = 0x00000080,
		RE_RRADIUS = 0x00000100,
		RE_LRADIUS = 0x00000200,
		RE_RFEMURYZ = 0x00000400,
		RE_LFEMURYZ = 0x00000800,
		RE_RTIBIA = 0x00001000,
		RE_LTIBIA = 0x00002000,
		RE_RHAND = 0x00004000,
		RE_LHAND = 0x00008000,
		RE_RTARSAL = 0x00010000,
		RE_LTARSAL = 0x00020000,
		RE_RTALUS = 0x00040000,
		RE_LTALUS = 0x00080000,
		RE_RRADIUSX = 0x00100000,
		RE_LRADIUSX = 0x00200000,
		RE_RFEMURX = 0x00400000,
		RE_LFEMURX = 0x00800000,
		RE_CEYEBROW = 0x01000000
	};

	ERagEffector effectorsToTurnOff;
};

// ---------------------------------------------------------------------------
// Engine-side .dfo G2API entry points (implemented in src/render/vulkan/tr_dfo.cpp)

void G2API_SetTime(int64_t currentTime, int clock);
int64_t G2API_GetTime(int64_t argTime);

qhandle_t G2API_PrecacheGhoul2Model(const char* fileName);
int G2API_InitGhoul2Model(CGhoul2Info_v& ghoul2, const char* fileName, int modelIndex,
						  qhandle_t customSkin = NULL_HANDLE, qhandle_t customShader = NULL_HANDLE,
						  int modelFlags = 0, int lodBias = 0);
qboolean G2API_SetLodBias(CGhoul2Info* ghlInfo, int lodBias);
qboolean G2API_SetSkin(CGhoul2Info* ghlInfo, qhandle_t customSkin, qhandle_t renderSkin = 0);
qboolean G2API_RemoveGhoul2Model(CGhoul2Info_v& ghlInfo, const int modelIndex);
qboolean G2API_SetSurfaceOnOff(CGhoul2Info* ghlInfo, const char* surfaceName, const int flags);
qboolean G2API_SetRootSurface(CGhoul2Info_v& ghlInfo, const int modelIndex, const char* surfaceName);
qboolean G2API_RemoveSurface(CGhoul2Info* ghlInfo, const int index);
int G2API_AddSurface(CGhoul2Info* ghlInfo, int surfaceNumber, int polyNumber, float BarycentricI, float BarycentricJ,
					 int lod);
qboolean G2API_SetBoneAnim(CGhoul2Info* ghlInfo, const char* boneName, const int startFrame, const int endFrame,
						   const int flags, const float animSpeed, const int64_t currentTime, const float setFrame = -1,
						   const int64_t blendTime = -1);
qboolean G2API_SetBoneAnimIndex(CGhoul2Info* ghlInfo, const int index, const int startFrame, const int endFrame,
								const int flags, const float animSpeed, const int64_t currentTime, const float setFrame,
								const int64_t blendTime);
qboolean G2API_GetBoneAnim(CGhoul2Info* ghlInfo, const char* boneName, const int64_t currentTime, float* currentFrame,
						   int* startFrame, int* endFrame, int* flags, float* animSpeed, qhandle_t* modelList);
qboolean G2API_GetBoneAnimIndex(CGhoul2Info* ghlInfo, const int iBoneIndex, const int64_t currentTime, float* currentFrame,
								int* startFrame, int* endFrame, int* flags, float* animSpeed, qhandle_t* modelList);
qboolean G2API_GetAnimRangeIndex(CGhoul2Info* ghlInfo, const int boneIndex, int* startFrame, int* endFrame);
qboolean G2API_PauseBoneAnim(CGhoul2Info* ghlInfo, const char* boneName, const int64_t currentTime);
qboolean G2API_PauseBoneAnimIndex(CGhoul2Info* ghlInfo, const int boneIndex, const int64_t currentTime);
qboolean G2API_StopBoneAnim(CGhoul2Info* ghlInfo, const char* boneName);
qboolean G2API_StopBoneAnimIndex(CGhoul2Info* ghlInfo, const int index);
qboolean G2API_SetBoneAngles(CGhoul2Info* ghlInfo, const char* boneName, const vec3_t angles, const int flags,
							 const Eorientations up, const Eorientations right, const Eorientations forward,
							 qhandle_t* modelList, int64_t blendTime = 0, int64_t currentTime = 0);
qboolean G2API_SetBoneAnglesIndex(CGhoul2Info* ghlInfo, const int index, const vec3_t angles, const int flags,
								  const Eorientations yaw, const Eorientations pitch, const Eorientations roll,
								  qhandle_t* modelList, int64_t blendTime, int64_t currentTime);
qboolean G2API_RemoveBolt(CGhoul2Info* ghlInfo, const int index);
int G2API_AddBolt(CGhoul2Info* ghlInfo, const char* boneName);
int G2API_AddBoltSurfNum(CGhoul2Info* ghlInfo, const int surfIndex);
qboolean G2API_AttachG2Model(CGhoul2Info* ghlInfo, CGhoul2Info* ghlInfoTo, int toBoltIndex, int toModel);
qboolean G2API_DetachG2Model(CGhoul2Info* ghlInfo);
qboolean G2API_AttachEnt(int* boltInfo, CGhoul2Info* ghlInfoTo, int toBoltIndex, int entNum, int toModelNum);
qboolean G2API_GetBoltMatrix(CGhoul2Info_v& ghoul2, const int modelIndex, const int boltIndex, mdxaBone_t* matrix,
							 const vec3_t angles, const vec3_t position, const int64_t frameNum, qhandle_t* modelList,
							 const vec3_t scale);
void G2API_ListSurfaces(CGhoul2Info* ghlInfo);
void G2API_ListBones(CGhoul2Info* ghlInfo, int frame);
qboolean G2API_HaveWeGhoul2Models(CGhoul2Info_v& ghoul2);
void G2API_SetGhoul2ModelIndexes(CGhoul2Info_v& ghoul2, qhandle_t* modelList, qhandle_t* skinList);
void G2API_CollisionDetect(CCollisionRecord* collRecMap, CGhoul2Info_v& ghoul2, const vec3_t angles,
						   const vec3_t position, int64_t frameNumber, int entNum, vec3_t rayStart, vec3_t rayEnd,
						   vec3_t scale, CMiniHeap* G2VertSpace, EG2_Collision eG2TraceType, int useLod, float fRadius);
void G2API_GiveMeVectorFromMatrix(mdxaBone_t& boltMatrix, Eorientations flags, vec3_t& vec);
void G2API_CopyGhoul2Instance(CGhoul2Info_v& Ghoul2From, CGhoul2Info_v& Ghoul2To, int modelIndex = -1);
void G2API_CleanGhoul2Models(CGhoul2Info_v& ghoul2);
char* G2API_GetSurfaceName(CGhoul2Info* ghlInfo, int surfNumber);
char* G2API_GetGLAName(CGhoul2Info* ghlInfo);
qboolean G2API_SetNewOrigin(CGhoul2Info* ghlInfo, const int boltIndex);
int G2API_GetBoneIndex(CGhoul2Info* ghlInfo, const char* boneName, qboolean bAddIfNotFound);
qboolean G2API_SetAnimIndex(CGhoul2Info* ghlInfo, const int index);
int G2API_GetAnimIndex(CGhoul2Info* ghlInfo);
void G2API_SaveGhoul2Models(CGhoul2Info_v& ghoul2);
void G2API_LoadGhoul2Models(CGhoul2Info_v& ghoul2, char* buffer);
void G2API_LoadSaveCodeDestructGhoul2Info(CGhoul2Info_v& ghoul2);
char* G2API_GetAnimFileNameIndex(qhandle_t modelIndex);
char* G2API_GetAnimFileInternalNameIndex(qhandle_t modelIndex);
int G2API_GetSurfaceRenderStatus(CGhoul2Info* ghlInfo, const char* surfaceName);
void G2API_AnimateG2Models(CGhoul2Info_v& ghoul2, int64_t currentTime, CRagDollUpdateParams* params);
void G2API_SetRagDoll(CGhoul2Info_v& ghoul2, CRagDollParams* parms);
qboolean G2API_RagPCJConstraint(CGhoul2Info_v& ghoul2, const char* boneName, vec3_t min, vec3_t max);
qboolean G2API_RagPCJGradientSpeed(CGhoul2Info_v& ghoul2, const char* boneName, const float speed);
qboolean G2API_RagEffectorGoal(CGhoul2Info_v& ghoul2, const char* boneName, vec3_t pos);
qboolean G2API_RagEffectorKick(CGhoul2Info_v& ghoul2, const char* boneName, vec3_t velocity);
qboolean G2API_RagForceSolve(CGhoul2Info_v& ghoul2, qboolean force);
qboolean G2API_SetBoneIKState(CGhoul2Info_v& ghoul2, int64_t time, const char* boneName, int ikState,
							  sharedSetBoneIKStateParams_t* params);
qboolean G2API_IKMove(CGhoul2Info_v& ghoul2, int64_t time, sharedIKMoveParams_t* params);
void G2API_AddSkinGore(CGhoul2Info_v& ghoul2, SSkinGoreData& gore);
void G2API_ClearSkinGore(CGhoul2Info_v& ghoul2);

#endif // DF3_RENDER_COMMON_DFO_G2_TYPES_API_H
