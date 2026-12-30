/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef HZ_SERVER_ASSET_BRIDGE_H
#define HZ_SERVER_ASSET_BRIDGE_H

// Game-host bridge shielding gamecode (fgame / cgame) from src/asset/*.h,
// src/core/dfscript.h, and src/physics/{ragdoll_system,debris_pool}.h.
// ZERO asset/physics/render includes here so game layers never transitively
// see asset or render headers.

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hz_sv
{

class HazardServer;

struct ScriptHeaderInfo
{
	bool hasHeader = false;
	bool ok = true;
	bool isScript = false;
	size_t bodyOffset = 0;
	int bodyLine = 1;
	std::string error;
};

ScriptHeaderInfo ParseScriptHeader(const char* data, size_t len, const char* filename);

struct DataItem
{
	bool isVector = false;
	std::string text;
	std::vector<std::string> vec;
};

struct DataNode
{
	std::string name;
	bool isBlock = false;
	std::vector<DataItem> items;
	std::vector<DataNode> kids;

	const DataNode* Kid(std::string_view key) const;
};

struct DataTree
{
	bool ok = false;
	bool isData = false;
	std::vector<DataNode> sections;
	std::string error;
};

bool ParseDataTree(const char* data, size_t len, const char* filename, DataTree& out);

struct FloorplanVertex
{
	float x = 0.0f;
	float y = 0.0f;
};

struct FloorplanEdge
{
	int floorIdx = 0;
	uint32_t v0 = 0;
	uint32_t v1 = 0;
};

struct FloorplanMarker
{
	int floorIdx = 0;
	float x = 0.0f;
	float y = 0.0f;
	bool isExit = false;
};

struct FloorplanFloor
{
	float minZ = 0.0f;
	float maxZ = 0.0f;
	float meanZ = 0.0f;
};

struct FloorplanView
{
	std::vector<FloorplanVertex> verts;
	std::vector<FloorplanEdge> edges;
	std::vector<FloorplanMarker> markers;
	std::vector<FloorplanFloor> floors;

	int FloorForZ(float z) const;
};

bool LoadFloorplanView(HazardServer& sv, const std::string& mapName, FloorplanView& out);

struct LipsyncSample
{
	int viseme = 0;
	int prevViseme = 0;
	float weight = 0.0f;
	float openness = 0.0f;
};

void Lipsync_Start(HazardServer& sv, int entityNum, const char* soundPath, int64_t nowUs);
void Lipsync_Stop(int entityNum);
bool Lipsync_Sample(int entityNum, int64_t nowUs, LipsyncSample& outSample);
void Lipsync_Clear();

struct BoneOverrideDesc
{
	int boneIndex = -1;
	float quat[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	float anglesDeg[3] = { 0.0f, 0.0f, 0.0f };
	bool hasAngles = false;
};

const char* ModelName(const HazardServer& sv, int modelIndex);
float ModelScale(const HazardServer& sv, int modelIndex);
bool ModelStaticBounds(const HazardServer& sv, int modelIndex, float outMins[3], float outMaxs[3]);
bool ModelBoundsForScale(const HazardServer& sv, int modelIndex, float scale, float outMins[3], float outMaxs[3]);
int ModelBoneCount(const HazardServer& sv, int modelIndex);
int ModelNumAnims(const HazardServer& sv, int modelIndex);
int ModelAnimNumFrames(const HazardServer& sv, int modelIndex, int animIdx);
float ModelFrameTime(const HazardServer& sv, int modelIndex, int animIdx, int frame);
const char* ModelAnimName(const HazardServer& sv, int modelIndex, int animIdx);
const char* ModelAnimAlias(const HazardServer& sv, int modelIndex, int animIdx);
int ModelMorphCount(const HazardServer& sv, int modelIndex);
uint64_t ModelNoCustomShaderMask(const HazardServer& sv, int modelIndex);
const char* ResolveModelSoundAlias(const HazardServer& sv, int modelIndex, const char* alias);
const char* ResolveGlobalSoundAlias(const HazardServer& sv, const char* alias);

bool EvaluateModelTagAny(const HazardServer& sv,
						 int modelIndex,
						 int anim,
						 int frame,
						 const char* const* tagNames,
						 int numTagNames,
						 float outOrigin[3],
						 float outAxis[3][3]);

bool EvaluateModelTagByIndex(const HazardServer& sv,
							 int modelIndex,
							 int anim,
							 int frame,
							 int tagIdx,
							 float scale,
							 const BoneOverrideDesc* overrides,
							 int numOverrides,
							 bool useTorso,
							 int torsoAnim,
							 int torsoFrame,
							 const float* worldBones,
							 int numWorldBones,
							 float outOrigin[3],
							 float outAxis[3][3]);

bool EvaluateModelTagByName(const HazardServer& sv,
							int modelIndex,
							int anim,
							int frame,
							const char* tagName,
							float scale,
							bool useTorso,
							int torsoAnim,
							int torsoFrame,
							float outOrigin[3],
							float outAxis[3][3]);

struct RagdollSpawnRequest
{
	int entityNum = -1;
	int modelIndex = 0;
	float entityOrigin[3] = { 0.0f, 0.0f, 0.0f };
	float entityAxis[9] = { 1, 0, 0,  0, 1, 0,  0, 0, 1 };
	float entityScale[3] = { 1.0f, 1.0f, 1.0f };
	float initialVelocity[3] = { 0.0f, 0.0f, 0.0f };
	float deathImpulse[3] = { 0.0f, 0.0f, 0.0f };
	const float* animWorldBones = nullptr;
	int numWorldBones = 0;
	float fallbackHeight = 68.0f;
	float fallbackRadius = 14.0f;
};

struct DebrisRenderQuad
{
	float posRadius[4] = {};
	float axisOrEnd[4] = {};
	float color[4] = {};
	float fxParams[4] = {};
	float fireParams[4] = {};
};

void RagdollHost_Init(const char* mapName, uint32_t maxRagdolls, uint32_t maxDebrisPieces, uint32_t maxDebrisParticles);
void RagdollHost_Shutdown();
void RagdollHost_Step(float dtSec, bool ragdollEnabled, bool debrisEnabled);
void RagdollHost_ClearRagdolls();
void RagdollHost_DestroyRagdoll(int entityNum);
bool RagdollHost_SpawnOrFallback(const HazardServer& sv, const RagdollSpawnRequest& req);
bool RagdollHost_HasRagdoll(int entityNum);
bool RagdollHost_HasFallbackBody(int entityNum);
bool RagdollHost_ReadFallbackTransform(int entityNum, float outOrigin[3], float outAxis[9]);
bool RagdollHost_ReadSkinMatrices(const HazardServer& sv,
								  int entityNum,
								  int modelIndex,
								  const float entityOrigin[3],
								  const float entityAxis[9],
								  float entityScale,
								  std::vector<float>& outSkinMatrices,
								  int& outNumBones);

// Unified Jolt world step & single shared DebrisPool helpers (ARCH-04).
void Physics_StepWorld(float dtSec, bool ragdollEnabled = true, bool debrisEnabled = true);
void Physics_SpawnPanelCascadeDebris(const float origin[3], const float normal[3], float radius, bool inVacuum);

void DebrisHost_SpawnExplosion(const float origin[3],
							   const float normal[3],
							   float radius,
							   float intensity,
							   bool metal,
							   bool hotEmbers,
							   int pieceCount);
void DebrisHost_SpawnBreakableChunks(const float origin[3], const float dir[3], int count, bool inVacuum);
void DebrisHost_SpawnGlassShatter(const float origin[3], const float normal[3], float radius);
void DebrisHost_SpawnHullSectionPiece(const float origin[3], const float velocity[3], float scale);
void DebrisHost_SetZeroG(bool inZeroG);
void DebrisHost_CollectRenderQuads(const float viewOrg[3],
								   std::vector<DebrisRenderQuad>& outAlpha,
								   std::vector<DebrisRenderQuad>& outAdditive);

} // namespace hz_sv

#endif // HZ_SERVER_ASSET_BRIDGE_H
