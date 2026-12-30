/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef HZ_SERVER_ANIM_CORE_H
#define HZ_SERVER_ANIM_CORE_H

// Internal asset-backed animation & ROFF evaluation core in game_host layer
// (used by hz_anim_runtime.cpp and unit test dfo_anim_blend_test.cpp).
// cgame must include hz_anim_runtime.h / cg_anim.h, NEVER this header.

#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_facial.h"
#include "src/asset/dfo_model_def.h"
#include "src/asset/dfo_spring.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace df3::anim
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

constexpr float kMinCrossfadeSec = 0.15f;
constexpr float kMaxCrossfadeSec = 0.25f;
constexpr float kDefaultCrossfadeSec = 0.18f;
constexpr float kBlinkDurationSec = 0.12f;
constexpr float kBlinkIntervalMinSec = 3.0f;
constexpr float kBlinkIntervalMaxSec = 5.0f;
constexpr float kFlinchDecayTauSec = 0.055f;
constexpr int kHzAnimBlendBit = (1 << 10);

inline int ResolveHzTorsoAnim(int rawEf2TorsoAnim)
{
    return (rawEf2TorsoAnim & kHzAnimBlendBit) ? rawEf2TorsoAnim : 0;
}

inline float ExpAlpha(float dtSec, float tauSec)
{
    if (!std::isfinite(dtSec) || !(dtSec > 0.0f)) {
        return 0.0f;
    }
    if (!std::isfinite(tauSec) || tauSec <= 1e-5f) {
        return 1.0f;
    }
    return 1.0f - std::exp(-dtSec / tauSec);
}

inline void StepCriticallyDampedSpring(float& pos, float& vel, float target, float omega, float dtSec)
{
    if (!std::isfinite(dtSec) || !(dtSec > 0.0f) || !std::isfinite(omega) || omega <= 0.0f ||
        !std::isfinite(target)) {
        return;
    }
    if (!std::isfinite(pos)) {
        pos = target;
    }
    if (!std::isfinite(vel)) {
        vel = 0.0f;
    }
    const float x0 = pos - target;
    const float v0 = vel;
    const float c2 = v0 + omega * x0;
    const float e = std::exp(-omega * dtSec);
    pos = target + (x0 + c2 * dtSec) * e;
    vel = (v0 - omega * c2 * dtSec) * e;
    if (std::fabs(pos - target) < 1e-5f && std::fabs(vel) < 1e-5f) {
        pos = target;
        vel = 0.0f;
    }
}

inline float EvalBlinkCurve(float elapsedInBlinkSec)
{
    if (!std::isfinite(elapsedInBlinkSec) || elapsedInBlinkSec <= 0.0f || elapsedInBlinkSec >= kBlinkDurationSec) {
        return 0.0f;
    }
    const float closeEnd = 0.045f;
    const float holdEnd = 0.060f;
    if (elapsedInBlinkSec < closeEnd) {
        const float u = elapsedInBlinkSec / closeEnd;
        return std::sin(u * (kPi * 0.5f));
    }
    if (elapsedInBlinkSec <= holdEnd) {
        return 1.0f;
    }
    const float u = (elapsedInBlinkSec - holdEnd) / (kBlinkDurationSec - holdEnd);
    return std::cos(std::clamp(u, 0.0f, 1.0f) * (kPi * 0.5f));
}

inline float EvalIdleBreathingPitchDeg(float timeSec)
{
    if (!std::isfinite(timeSec)) {
        return 0.0f;
    }
    return 0.85f * std::sin(2.0f * kPi * 0.25f * timeSec);
}

struct BlinkState
{
    uint32_t rngState = 0x9E3779B9u;
    float timerSec = 0.0f;
    float nextIntervalSec = 3.8f;
    float blinkElapsedSec = 0.0f;
    bool blinking = false;
    float weight = 0.0f;

    void Seed(int key);
    void TriggerImmediate();
    float Step(float dtSec, bool dead);
};

struct EyeSaccadeState
{
    uint32_t rngState = 0x243F6A88u;
    float timerSec = 0.0f;
    float nextIntervalSec = 1.4f;
    float targetOffsetX = 0.0f;
    float targetOffsetY = 0.0f;
    float smoothGazeX = 0.0f;
    float smoothGazeY = 0.0f;
    float browBiasSign = 1.0f;

    void Seed(int key);
    void Step(float dtSec, float targetGazeX, float targetGazeY, bool dead);
};

struct FacialMorphWeights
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

struct HitFlinchState
{
    float amplitude = 0.0f;
    float dirSign = 1.0f;

    void Trigger(float intensity, float sign);
    void Step(float dtSec);
};

struct ViewmodelRecoilSpring
{
    float kickBackPos = 0.0f;
    float kickBackVel = 0.0f;
    float kickPitchPos = 0.0f;
    float kickPitchVel = 0.0f;
    float kickRollPos = 0.0f;
    float kickRollVel = 0.0f;
    float jitterSign = 1.0f;

    void Reset();
    void Trigger(float strength, bool altFire);
    void Step(float dtSec);
};

struct RigBoneCache
{
    int pelvis = -1;
    int spine[3] = { -1, -1, -1 };
    int neck = -1;
    int head = -1;
    int clavicleL = -1;
    int clavicleR = -1;
    int upperArmL = -1;
    int upperArmR = -1;
    int forearm[2] = { -1, -1 }; // 0=L, 1=R
    int hand[2] = { -1, -1 };    // 0=L, 1=R
    bool hasArmIkRig[2] = { false, false };
    int thigh[2] = { -1, -1 };
    int calf[2] = { -1, -1 };
    int foot[2] = { -1, -1 };
    int toe[2] = { -1, -1 };
    float footRestZ[2] = { 4.0f, 4.0f };
    float footRestXY[2][2] = { { 0.0f, 5.0f }, { 0.0f, -5.0f } };
    bool hasFootIkRig = false;
    std::vector<int> rootBones;

    void Init(const dfo_anim::Skeleton& skel);
};

struct FootIkInput
{
    bool enabled = false;
    bool hasGround[2] = { false, false };
    float groundOffsetZ[2] = { 0.0f, 0.0f };
    float groundNormalModel[2][3] = { { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f } };
};

struct FootIkState
{
    float smoothPelvisDropZ = 0.0f;
    float smoothFootOffsetZ[2] = { 0.0f, 0.0f };
    float smoothNormal[2][3] = { { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f } };
    float lastFootModelXY[2][2] = { { 0.0f, 5.0f }, { 0.0f, -5.0f } };
    bool hasLastFootXY = false;

    void Reset();
};

struct ArmIkInput
{
    bool enabled = false;
    int side = 1; // 0=L, 1=R, 2=both
    float targetModelPos[3] = { 0.0f, 0.0f, 0.0f };
    float targetModelNormal[3] = { 0.0f, 0.0f, 1.0f };
    float tapRateHz = 2.4f;
    float weight = 1.0f;
};

struct ArmIkState
{
    float smoothWeight[2] = { 0.0f, 0.0f };
    float tapTimerSec = 0.0f;
    int lastTapCycle = -1;

    void Reset();
};

struct TrackState
{
    bool initialized = false;
    int animIdx = -1;
    int animKey = -1;
    float timeSec = 0.0f;
    bool loop = true;
    int lastServerFrame = 0;
    float prevEventTimeSec = -1.0f;

    int prevAnimIdx = -1;
    float prevTimeSec = 0.0f;
    bool prevLoop = true;
    bool prevPoseCaptured = false;
    std::vector<dfo_anim::BonePose> prevPose;
    float blendElapsed = 0.0f;
    float blendDuration = 0.0f;

    void Reset();
};

struct EntityAnimInput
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
    const dfo_model::BoneOverride* overrides = nullptr;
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
    FootIkInput footIk{};
};

struct FiredMarker
{
    float timeSec = 0.0f;
    std::string name;
    bool isNote = false;
    bool fromTorso = false;
};

struct EntityAnimOutput
{
    std::vector<dfo_anim::Mat3x4> worldBones;
    std::vector<dfo_anim::Mat3x4> skinMatrices;
    float legsTimeSec = 0.0f;
    float torsoTimeSec = 0.0f;
    int resolvedLegsFrame = 0;
    int resolvedTorsoFrame = 0;
    float blinkWeight = 0.0f;
    bool lcarsTapFired = false;
    dfo_anim::FacialMorphHints facialMorphHints{};
    FacialMorphWeights facialMorphs{};
    std::vector<FiredMarker> firedMarkers;
};

void ApplyFacialStateToMorphs(const dfo_model::ModelDef& md,
                              const FacialMorphWeights& face,
                              int viseme,
                              float visemeWeight,
                              int prevViseme,
                              float prevVisemeWeight,
                              std::vector<float>& weights,
                              bool& anyNonZero);

bool SolveTwoBoneFootIK(const dfo_anim::Skeleton& skel,
                        const RigBoneCache& bones,
                        const FootIkInput& in,
                        FootIkState& st,
                        float dtSec,
                        bool firstSpawn,
                        std::vector<dfo_anim::BonePose>& localPoses);

bool SolveTwoBoneArmIK(const dfo_anim::Skeleton& skel,
                       const RigBoneCache& bones,
                       const ArmIkInput& in,
                       ArmIkState& st,
                       float dtSec,
                       bool firstSpawn,
                       std::vector<dfo_anim::BonePose>& localPoses,
                       bool* outTapFired = nullptr);

void ApplyActingPoseLayer(const dfo_anim::Skeleton& skel,
                          const RigBoneCache& bones,
                          int actingPose,
                          float actingTimeSec,
                          float voiceEnergy,
                          const dfo_model::BoneOverride* overrides,
                          int numOverrides,
                          std::vector<dfo_anim::BonePose>& localPoses,
                          std::vector<float>& worldQuats);

class AnimSystem
{
public:
    void Reset();
    void BeginFrame(float dtSec, int64_t timeUs);
    void TriggerHitFlinch(int stateKey, float intensity = 1.0f, float dirSign = 1.0f);
    void TriggerViewmodelRecoil(float strength = 1.0f, bool altFire = false);
    bool GetFootProbeXY(int stateKey, const dfo_model::ModelDef& md, float outModelXY[2][2]) const;
    bool EvaluateEntity(const dfo_model::ModelDef& md, const EntityAnimInput& in, EntityAnimOutput& out);

    const ViewmodelRecoilSpring& ViewmodelRecoil() const { return vmRecoil_; }
    float EntityFlinchAmplitude(int stateKey) const;
    float EntityBlinkWeight(int stateKey) const;

private:
    struct EntityAnimState
    {
        int modelIndex = -1;
        size_t boneCount = 0;
        bool hasSpawned = false;
        double lastSeenTimeSec = 0.0;
        int lastHealth = -1;

        TrackState legs;
        TrackState torso;
        bool torsoFadeOut = false;
        dfo_anim::PoseBlender blender;

        RigBoneCache bones;
        dfo_anim::SpringBoneSolver springSolver;
        dfo_anim::FacialLayer facialLayer;
        BlinkState blink;
        EyeSaccadeState eyeGaze;
        FacialMorphWeights smoothFace;
        HitFlinchState flinch;
        FootIkState footIk;
        ArmIkState armIk;

        float idleTimeSec = 0.0f;
        float actingTimeSec = 0.0f;
        float speechCadenceSec = 0.0f;
        float smoothAimPitchDeg = 0.0f;
        float smoothLookYawDeg = 0.0f;
        float smoothLookPitchDeg = 0.0f;
        float lastTargetLookYawDeg = 0.0f;
        bool hadLookTarget = false;

        std::vector<dfo_anim::BonePose> scratchLocal;
        std::vector<dfo_anim::BonePose> scratchTarget;
        std::vector<dfo_anim::BonePose> scratchPrev;
        std::vector<float> scratchWorldQuats;
    };

    float dtSec_ = 0.016f;
    double elapsedTimeSec_ = 0.0;
    int64_t timeUs_ = 0;
    uint64_t frameSeq_ = 0;
    uint64_t lastVmStepFrame_ = 0;
    ViewmodelRecoilSpring vmRecoil_;
    std::unordered_map<int, EntityAnimState> entities_;
};

AnimSystem& SharedAnimSystem();

} // namespace df3::anim

namespace df3_cam
{

struct RoffSample
{
	float posDelta[3] = { 0.0f, 0.0f, 0.0f };
	float vel[3]      = { 0.0f, 0.0f, 0.0f };
	float rotDelta[3] = { 0.0f, 0.0f, 0.0f };
	float angVel[3]   = { 0.0f, 0.0f, 0.0f };
	float quat[4]     = { 0.0f, 0.0f, 0.0f, 1.0f };
	float durationSec = 0.0f;
	bool  finished    = false;
};

bool SampleRoffClip(const dfo_anim::Clip& clip, float timeSec, RoffSample& out);
void CollectRoffNotesInWindow(const dfo_anim::Clip& clip,
                              float prevTimeSec,
                              float curTimeSec,
                              std::vector<const char*>& outNotes);

} // namespace df3_cam

#endif // HZ_SERVER_ANIM_CORE_H
