/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFO_MODEL_DEF_H
#define DF3_ASSET_DFO_MODEL_DEF_H

// Native model definition and registry over .dfo 2.0 + .dfscript (MDL-03).
// Replaces legacy TIKI runtime tables with zero engine/renderer/game headers:
// shared by server/fgame bridge, client/cgame, offline tools, and unit tests.

#include "src/asset/dfo.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_df3.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace dfo_model
{

// Frame command selectors matching EF2 TIKI_FRAME_CMD_* values.
constexpr int kFrameEvery = -1;
constexpr int kFrameExit = -2;
constexpr int kFrameEntry = -3;
constexpr int kFrameLastSpecial = -4;
constexpr int kFrameEnd = -5;

// Animation flags matching EF2 MDL_ANIM_* bits.
constexpr uint32_t kAnimDeltaDriven = 1u << 0;
constexpr uint32_t kAnimDefaultAngles = 1u << 3;
constexpr uint32_t kAnimNoTimecheck = 1u << 4;
constexpr uint32_t kAnimCrossblend = 1u << 5;

// Surface flags matching EF2 MDL_SURFACE_* bits.
constexpr uint32_t kSurfSkinOffsetBit0 = 1u << 0;
constexpr uint32_t kSurfSkinOffsetBit1 = 1u << 1;
constexpr uint32_t kSurfNoDraw = 1u << 2;
constexpr uint32_t kSurfCrossfadeSkins = 1u << 6;
constexpr uint32_t kSurfNoDamage = 1u << 7;
constexpr uint32_t kSurfNoCustomShader = 1u << 8;

struct Command
{
	int frameNum = 0; // >= 0, or kFrameEvery/kFrameExit/kFrameEntry/kFrameLastSpecial/kFrameEnd
	bool isLastFrame = false;
	std::vector<std::string> args;
};

struct AnimDef
{
	std::string alias;
	std::string clipPath; // singular stem without .dfo, empty for TAN-backed anims
	float weight = 1.0f;
	float blendTime = 0.2f;
	uint32_t flags = 0;
	int fallbackNumFrames = 1;
	float fallbackFrameTime = 0.05f;
	std::vector<Command> serverCmds;
	std::vector<Command> clientCmds;

	std::shared_ptr<const dfo_anim::Clip> clip;
	dfo_anim::ClipBinding binding;
	bool clipAttempted = false;
};

struct SurfaceDef
{
	std::string name;
	uint32_t flags = 0;
	int numSkins = 1;
};

struct MorphTargetWeight
{
	int morphIndex = -1;
	float weight = 0.0f;
};

struct ExpressionDef
{
	std::string name;
	std::vector<MorphTargetWeight> targets;
};

struct BoneMappingDef
{
	std::string boneName;
	std::string surfaceName;
	float radius = 0.0f;
};

struct TagOrientation
{
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float axis[3][3] = {
		{ 1.0f, 0.0f, 0.0f },
		{ 0.0f, 1.0f, 0.0f },
		{ 0.0f, 0.0f, 1.0f },
	};
};

struct BoneOverride
{
	int boneIndex = -1;
	float quat[4] = { 0.0f, 0.0f, 0.0f, 1.0f }; // xyzw
	float anglesDeg[3] = { 0.0f, 0.0f, 0.0f };  // EF2 model-space (pitch, yaw, roll)
	bool hasAngles = false;
};

struct AliasActorState
{
	int actorNumber = -1;
	int timesPlayed = 0;
	bool playedThisLoop = false;
	int lastTimePlayedMs = 0;
};

struct AliasEntry
{
	std::string alias;
	std::string realName;
	std::string animName;
	float weight = 1.0f;
	bool loopAnim = false;
	bool globalFlag = false;
	bool stopFlag = false;
	float timeoutSec = 0.0f;
	int maxUse = 0;

	int timesPlayed = 0;
	bool playedThisLoop = false;
	int lastTimePlayedMs = 0;
	std::vector<AliasActorState> actors;
};

// Native alias table supporting exact lookup, weighted prefix+digit random lookup,
// and per-actor/global dialog tracking (used per-model and globally).
class AliasList
{
public:
	bool Add(const std::string& alias, const std::string& realName, const std::string& params = {});
	const char* Find(const std::string& alias) const;
	// u01 in [0, 1) selects deterministically; u01 < 0 draws from internal PRNG.
	const char* FindRandom(const std::string& alias, float u01 = -1.0f) const;
	const char* FindDialog(const std::string& alias, bool random, int actorNumber, int nowMs = 0, float u01 = -1.0f);
	const char* FindSpecificAnim(const std::string& realName) const;
	bool CheckLoopAnim(const std::string& realName) const;
	void UpdateDialog(const std::string& alias, int timesPlayed, bool playedThisLoop, int lastTimePlayedMs);
	void AddActorDialog(const std::string& alias, int actorNumber, int timesPlayed, bool playedThisLoop,
						int lastTimePlayedMs);
	void Clear();
	size_t Size() const { return entries_.size(); }
	const std::vector<AliasEntry>& Entries() const { return entries_; }

private:
	std::vector<AliasEntry> entries_;
	mutable uint32_t rngState_ = 0x9E3779B9u;
	float NextUnit() const;
};

// Lossless %XX decoder paired with tools/migrate/ef2_model.cpp EscapeDfscriptArg.
std::string UnescapeDfscriptArg(const std::string& s);

// Normalize legacy EF2 or native DF3 model paths to a singular stem (e.g.
// "models/char/munro.tik" -> "model/char/munro"). Returns empty for "*N" bmodels.
std::string CanonicalModelStem(const std::string& rawPath);

struct ModelDef
{
	std::string name;      // canonical singular stem (e.g. "model/char/hazardteam_munro-voyager")
	std::string inputName; // original registration string
	float scale = 1.0f;
	float radius = 0.0f;
	float boundsMin[3] = { -16.0f, -16.0f, 0.0f };
	float boundsMax[3] = { 16.0f, 16.0f, 72.0f };
	bool hasExplicitBounds = false;

	dfo_anim::Skeleton skeleton;
	std::vector<Df2DfoPoint> points;
	std::vector<SurfaceDef> surfaces;
	std::vector<std::string> morphNames;
	std::vector<ExpressionDef> expressions;
	std::vector<BoneMappingDef> boneMappings;
	std::vector<Command> initServerCmds;
	std::vector<Command> initClientCmds;
	std::vector<AnimDef> anims;
	AliasList aliases;

	std::vector<uint8_t> torsoMask; // skeleton.BoneCount(), 1 for upper-body bones

	// Model-level queries
	int NumAnims() const { return (int)anims.size(); }
	int NumSurfaces() const { return (int)surfaces.size(); }
	int NumMorphs() const { return (int)morphNames.size(); }
	int NumTags() const;
	void CalculateBounds(float entScale, float outMins[3], float outMaxs[3]) const;

	// Animation queries
	const char* AnimNameForNum(int animNum) const;
	int AnimNumForName(const std::string& name) const;
	int AnimRandom(const std::string& name, float u01 = -1.0f) const;
	int AnimNumFrames(int animNum) const;
	float AnimTime(int animNum) const;
	uint32_t AnimFlags(int animNum) const;
	bool AnimHasCommands(int animNum, bool client = false) const;
	void AnimDelta(int animNum, float outDelta[3]) const;
	void AnimAbsoluteDelta(int animNum, float outDelta[3]) const;

	// Frame queries
	void CollectInitCommands(bool client, std::vector<const Command*>& out) const;
	void CollectFrameCommands(int animNum, int frameNum, bool client, std::vector<const Command*>& out) const;
	void FrameDelta(int animNum, int frameNum, float outDelta[3]) const;
	float FrameTime(int animNum, int frameNum) const;
	void FrameBounds(int animNum, int frameNum, float entScale, float outMins[3], float outMaxs[3]) const;

	// Surface / morph / expression queries
	int SurfaceNameToNum(const std::string& name) const;
	const char* SurfaceNumToName(int surfNum) const;
	uint32_t SurfaceFlags(int surfNum) const;
	int SurfaceNumSkins(int surfNum) const;

	int MorphNumForName(const std::string& name) const;
	const char* MorphNameForNum(int morphNum) const;
	const ExpressionDef* FindExpression(const std::string& name) const;

	// Tag & bone queries
	int TagNumForName(const std::string& name) const;
	const char* TagNameForNum(int tagNum) const;
	int BoneGetParentNum(int boneNum) const;

	// Evaluate full skeletal pose (legs + optional upper-body torso + bone overrides)
	// into world bone matrices and/or GPU skinning matrices.
	bool EvaluatePoseAndSkin(int animNum,
							 int frameNum,
							 std::vector<dfo_anim::Mat3x4>* outWorld,
							 std::vector<dfo_anim::Mat3x4>* outSkin,
							 const BoneOverride* overrides = nullptr,
							 int numOverrides = 0,
							 bool useLegs = true,
							 bool useTorso = false,
							 int torsoAnim = -1,
							 int torsoFrame = 0) const;

	// Evaluate local bone poses at continuous fractional clip times (60-144 FPS SLERP/LERP).
	bool EvaluateLocalPoseFractional(int animNum,
									 float timeSec,
									 std::vector<dfo_anim::BonePose>& outLocal,
									 bool loop = true,
									 bool useLegs = true,
									 bool useTorso = false,
									 int torsoAnim = -1,
									 float torsoTimeSec = 0.0f,
									 bool torsoLoop = true,
									 const BoneOverride* overrides = nullptr,
									 int numOverrides = 0) const;

	// Evaluate full skeletal pose at continuous fractional clip times into world/skin matrices.
	bool EvaluatePoseAndSkinFractional(int animNum,
									   float timeSec,
									   std::vector<dfo_anim::Mat3x4>* outWorld,
									   std::vector<dfo_anim::Mat3x4>* outSkin,
									   const BoneOverride* overrides = nullptr,
									   int numOverrides = 0,
									   bool useLegs = true,
									   bool useTorso = false,
									   int torsoAnim = -1,
									   float torsoTimeSec = 0.0f,
									   bool loop = true,
									   bool torsoLoop = true) const;

	// Evaluate tag/bone orientation directly from precomputed model-space world bone matrices.
	TagOrientation EvaluateTagFromWorld(int tagNum,
										float entScale,
										const std::vector<dfo_anim::Mat3x4>& worldBones) const;

	bool HasTorsoMask() const;

	TagOrientation EvaluateTagOrientation(int animNum,
										  int frameNum,
										  int tagNum,
										  float entScale,
										  const BoneOverride* overrides = nullptr,
										  int numOverrides = 0,
										  int crossblendAnim = -1,
										  int crossblendFrame = 0,
										  float crossblendLerp = 0.0f,
										  bool useLegs = true,
										  bool useTorso = false,
										  int torsoAnim = -1,
										  int torsoFrame = 0,
										  int torsoCbAnim = -1,
										  int torsoCbFrame = 0,
										  float torsoCbLerp = 0.0f) const;

	// Build internal lookup tables and upper-body mask after loading.
	void RebuildIndices();

private:
	std::vector<int> extraPoints_; // indices into points[] whose names are not skeleton nodes
	std::unordered_map<std::string, int> surfIndex_;
	std::unordered_map<std::string, int> morphIndex_;
	std::unordered_map<std::string, int> exprIndex_;
	std::unordered_map<std::string, int> tagIndex_;
	mutable uint32_t rngState_ = 0x243F6A88u;
};

using ReadBytesFn = std::function<bool(const std::string& relPath, std::vector<uint8_t>& out, std::string& err)>;

// 1-based model index registry backed by .dfo 2.0 + .dfscript and shared ClipCache.
class ModelRegistry
{
public:
	explicit ModelRegistry(ReadBytesFn reader = nullptr);

	void SetReader(ReadBytesFn reader);

	// Reserve 1..(numSubModels - 1) for inline brush models "*1".. so TIKI model
	// indices never collide with bmodels (FIX-05).
	void ReserveBrushSlots(int numSubModels);

	// Register or retrieve 1-based model index; returns 0 on failure or brush model "*N".
	int RegisterModel(const std::string& path, std::string* outErr = nullptr);
	bool IsModel(int modelIndex) const;
	const char* NameForNum(int modelIndex) const;
	ModelDef* GetModel(int modelIndex);
	const ModelDef* GetModel(int modelIndex) const;

	// Preload a clip into the shared clip cache (accepts .ska or clean stem).
	std::shared_ptr<const dfo_anim::Clip> CacheAnim(const std::string& path, std::string* outErr = nullptr);

	// Ensure a model animation's clip is loaded and bound to its skeleton.
	bool EnsureAnimClipLoaded(ModelDef& model, int animNum, std::string* outErr = nullptr);

	AliasList& GlobalAliases() { return globalAliases_; }
	const AliasList& GlobalAliases() const { return globalAliases_; }

	void Clear();
	int ModelCount() const { return (int)indexByStem_.size(); }

private:
	ReadBytesFn reader_;
	dfo_anim::ClipCache clipCache_;
	std::vector<std::unique_ptr<ModelDef>> models_; // 0-based storage for 1-based index
	std::unordered_map<std::string, int> indexByStem_;
	AliasList globalAliases_;
};

} // namespace dfo_model

#endif // DF3_ASSET_DFO_MODEL_DEF_H
