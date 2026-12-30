/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef HZ_SERVER_ANIM_RUNTIME_H
#define HZ_SERVER_ANIM_RUNTIME_H

// Game-host animation runtime boundary (POD-only interface for cgame).
// ZERO src/asset/*.h includes so cgame never transitively includes asset headers.

#include "src/server/hz_asset_bridge.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hz_sv
{

class HazardServer;

struct AnimFiredMarker
{
	float timeSec = 0.0f;
	std::string name;
	bool isNote = false;
	bool fromTorso = false;
};

struct AnimFootIkInput
{
	bool enabled = false;
	bool hasGround[2] = { false, false };
	float groundOffsetZ[2] = { 0.0f, 0.0f };
	float groundNormalModel[2][3] = { { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f } };
};

struct AnimFacialMorphWeights
{
	float blinkL = 0.0f;
	float blinkR = 0.0f;
	float eyeLookL = 0.0f;
	float eyeLookR = 0.0f;
	float eyeLookU = 0.0f;
	float eyeLookD = 0.0f;
	float browUp = 0.0f;
	float browDownL = 0.0f;
	float browDownR = 0.0f;
	float smile = 0.0f;
	float frown = 0.0f;
	float sneerL = 0.0f;
	float sneerR = 0.0f;
	float angry = 0.0f;
	float pain = 0.0f;
	float surprise = 0.0f;
	float jawWide = 0.0f;
};

// Values match dfo_anim::FacialEmotion in src/asset/dfo_facial.h.
enum class AnimFacialEmotion : int
{
	Neutral = 0,
	Angry = 1,
	Focused = 2,
	Surprised = 3,
	Pain = 4,
	Smile = 5,
	Dead = 6,
	Sad = 7,
	Fear = 8,
	Disgust = 9,
};

struct AnimEvalInput
{
	int stateKey = 0;
	int modelIndex = 0;
	bool isViewmodel = false;
	int rawLegsAnim = 0;
	int rawLegsFrame = 0;
	int rawTorsoAnim = 0;
	int rawTorsoFrame = 0;
	float playbackRate = 1.0f;
	float entityScale = 1.0f;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	float aimPitchDeg = 0.0f;
	bool applyAimPitch = false;
	bool hasLookAt = false;
	float lookAtWorld[3] = { 0.0f, 0.0f, 0.0f };
	int health = -1;
	bool dead = false;
	const BoneOverrideDesc* overrides = nullptr;
	int numOverrides = 0;
	int facialViseme = 0;
	float facialVisemeWeight = 0.0f;
	int facialEmotion = 0;
	float facialEmotionWeight = 0.0f;
	float facialVoiceEnergy = 0.0f;
	uint32_t facialProfileFlags = 0;
	int actingPose = 0;
	bool hasHandIk = false;
	int handIkSide = 1;
	float handIkWorldPos[3] = { 0.0f, 0.0f, 0.0f };
	float handIkWorldNormal[3] = { 0.0f, 0.0f, 1.0f };
	float lcarsTapRateHz = 0.0f;
	AnimFootIkInput footIk{};
};

struct AnimEvalOutput
{
	std::vector<float> worldBones;    // numBones * 12 floats (row-major 3x4)
	std::vector<float> skinMatrices;  // numBones * 12 floats (row-major 3x4)
	int numBones = 0;
	float legsTimeSec = 0.0f;
	float torsoTimeSec = 0.0f;
	int resolvedLegsFrame = 0;
	int resolvedTorsoFrame = 0;
	float blinkWeight = 0.0f;
	bool lcarsTapFired = false;
	AnimFacialMorphWeights facialMorphs{};
	std::vector<AnimFiredMarker> firedMarkers;
};

enum class AnimBoneSubset : int
{
	All = 0,
	FirstPersonBodyOnly = 1,      // Legs + pelvis + spine; zeros head/neck/clavicle/arm/hand bones
	FirstPersonBodyWithLeftArm = 2, // Body + left arm (for 1st-person interaction IK)
	FirstPersonLeftArmOnly = 3,   // Left clavicle/arm/hand/fingers only (RF_DEPTHHACK overlay)
};

void AnimRuntime_Init();
void AnimRuntime_Shutdown();
void AnimRuntime_BeginFrame(float dtSec, int64_t timeUs);
void AnimRuntime_TriggerHitFlinch(int stateKey, float intensity = 1.0f, float dirSign = 1.0f);
void AnimRuntime_TriggerViewmodelRecoil(float strength = 1.0f, bool altFire = false);
bool AnimRuntime_GetFootProbeXY(const HazardServer& sv, int stateKey, int modelIndex, float outModelXY[2][2]);
bool AnimRuntime_EvaluateEntity(const HazardServer& sv, const AnimEvalInput& in, AnimEvalOutput& out);
bool AnimRuntime_MaskSkinMatrices(const HazardServer& sv,
								  int modelIndex,
								  AnimBoneSubset subset,
								  const float* fullSkinMatrices,
								  int numBones,
								  std::vector<float>& outMaskedSkin);
void AnimRuntime_ApplyFacialAndLipsyncMorphs(const HazardServer& sv,
											 int modelIndex,
											 const AnimFacialMorphWeights& face,
											 int viseme,
											 float visemeWeight,
											 int prevViseme,
											 float prevVisemeWeight,
											 std::vector<float>& weights,
											 bool& anyNonZero);

} // namespace hz_sv

#endif // HZ_SERVER_ANIM_RUNTIME_H
