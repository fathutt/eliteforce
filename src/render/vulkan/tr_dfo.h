/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_TR_DFO_H
#define DF3_RENDER_VULKAN_TR_DFO_H

// Unified .dfo 2.0 model loader, Vulkan surface submission/rendering, VARS
// skin registry, clip registry, and engine-side G2API facade (MDL-05).

#include "tr_local.h"

struct srfDfo_t
{
	surfaceType_t surfaceType; // SF_DFO
	const void* modelPtr;      // const dfoRenderModel_t*
	uint32_t lod;
	uint32_t meshSlot;
	uint32_t surfaceIndex;
	int skinPoseIndex; // -1 = static/rest, else index into frame skinning pose buffer
	qboolean hasLocalTransform;
	float localTransform[12]; // optional row-major 3x4 (e.g. bolted child model)
	float fade;               // 0..1 alpha fade (optional)
};

struct srfDfoGore_t
{
	surfaceType_t surfaceType; // SF_DFO_GORE
	int gorePoseIndex;         // index into frame gore triangle buffer
	uint32_t firstTri;
	uint32_t numTris;
	float fade;
};

struct srfDfoInstanced_t
{
	surfaceType_t surfaceType; // SF_DFW_INSTANCES
	const void* modelPtr;      // const dfoRenderModel_t*
	uint32_t lod;
	uint32_t meshSlot;
	uint32_t surfaceIndex;
	uint32_t frameInstanceOffset; // offset in frontend frame instance buffer
	uint32_t instanceCount;
	// Backend upload cache so depth prepass + main pass and multi-surface models
	// reuse the same SSBO range without re-uploading.
	mutable const void* gpuCmd;
	mutable uint32_t gpuFirstInstance;
	mutable uint32_t gpuUploadedCount;
};

// Lifecycle hooks called by tr_init.cpp / RE_HunkClear.
void R_DfoInit(void);
void R_DfoShutdown(void);
void R_DfoBeginFrame(void);
void R_DfoClearForHunk(void);

// Model & skin registration / queries (replace tr_model.cpp, tr_mesh.cpp, tr_skin.cpp).
model_t* R_AllocModel(void);
void R_ModelInit(void);
void R_SVModelInit(void);
model_t* R_GetModelByHandle(qhandle_t hModel);
qhandle_t RE_RegisterModel(const char* name);
qhandle_t RE_RegisterServerModel(const char* name);
qboolean RE_ReloadModelByPath(const char* vfsPath);
int R_LerpTag(orientation_t* tag, qhandle_t handle, int startFrame, int endFrame, float frac, const char* tagName);
void R_ModelBounds(qhandle_t handle, vec3_t mins, vec3_t maxs);
void RE_GetModelBounds(refEntity_t* refEnt, vec3_t bounds1, vec3_t bounds2);
void R_Modellist_f(void);

void R_InitSkins(void);
qhandle_t RE_RegisterSkin(const char* name);
void R_SkinList_f(void);

// Synthesize animation table text from .dfo clips under <skel>.clips/*.dfo
// (falls back to animation.cfg only if no .dfo clips exist for that skeleton).
int RE_GetAnimationCFG(const char* psCFGFilename, char* psDest, int iDestSize);

// Unified Vulkan draw submission & backend tessellation.
void R_DfoPrepareEntityPoses(const trRefdef_t* refdef);
void R_DfoEmitAutoThrusters(const refEntity_t* ent);
void R_AddDfoSurfaces(trRefEntity_t* ent, int entityNum);
void R_AddDfoGhoulSurfaces(trRefEntity_t* ent, int entityNum);
void RB_SurfaceDfo(const srfDfo_t* surf);
void RB_SurfaceDfoGore(const srfDfoGore_t* surf);

// MAP-01c: Static .dfo instanced batch submission & backend draw.
uint32_t R_DfoGetModelLodCount(qhandle_t hModel);
void R_DfoSubmitInstancedBatch(qhandle_t hModel,
							   uint32_t lod,
							   const void* gpuInstanceData,
							   uint32_t instanceCount,
							   int fogIndex);
void RB_SurfaceDfoInstanced(const srfDfoInstanced_t* surf);

// PHY-04: Client-side cosmetic ragdoll bone accessors on DfoModelInstance.
qboolean DFO_RagdollGetPose(CGhoul2Info_v& ghoul2, const void** outSkeleton, const void** outWorldMatrices);
qboolean DFO_RagdollApplyPose(CGhoul2Info_v& ghoul2, const void* worldMatrices, size_t count);
void DFO_RagdollClear(CGhoul2Info_v& ghoul2);
// MDL-1: Client-side additive facial layer state (viseme/emotion/blink).
void G2API_SetFacialState(CGhoul2Info* ghlInfo, int viseme, float visemeWeight, int emotion, float emotionWeight, float blinkWeight);

// Ghoul2 instance array factory (replaces src/render/ghoul2/G2_API.cpp).
IGhoul2InfoArray& TheGhoul2InfoArray(void);
void G2Time_ResetTimers(void);
void G2Time_ReportTimers(void);

#endif // DF3_RENDER_VULKAN_TR_DFO_H
