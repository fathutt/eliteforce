/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "src/game/ef2_cgame/cg_anim.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <initializer_list>

namespace df3::anim
{
namespace
{

constexpr int kAnimIndexMask = 0x1FF;
constexpr int kAnimToggleBit = 1 << 9;
constexpr int kFrameExplicitBit = 1 << 13;
constexpr int kFrameMask = 0x1FFF;
constexpr double kStaleEntityTimeSec = 5.0;

std::string ToLowerAscii(const char* s)
{
    if (!s) {
        return {};
    }
    std::string out(s);
    for (char& c : out) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

bool StartsWith(const std::string& s, const char* prefix)
{
    const size_t n = std::strlen(prefix);
    return s.size() >= n && s.compare(0, n, prefix) == 0;
}

bool ContainsAny(const std::string& s, std::initializer_list<const char*> needles)
{
    for (const char* n : needles) {
        if (s.find(n) != std::string::npos) {
            return true;
        }
    }
    return false;
}

bool IsOneShotClipName(const std::string& low)
{
    if (low.empty()) {
        return false;
    }
    return StartsWith(low, "death") || StartsWith(low, "dead") || StartsWith(low, "pain") ||
           StartsWith(low, "raise") || StartsWith(low, "putaway") || StartsWith(low, "reload") ||
           StartsWith(low, "draw") || StartsWith(low, "holster") || StartsWith(low, "land") ||
           StartsWith(low, "jump") || StartsWith(low, "twitch") || StartsWith(low, "flinch") ||
           StartsWith(low, "stun");
}

bool IsPainAnimName(const std::string& low)
{
    return StartsWith(low, "pain") || StartsWith(low, "flinch") || StartsWith(low, "hit");
}

bool IsIdleAnimName(const std::string& low)
{
    if (low.empty() || StartsWith(low, "death") || StartsWith(low, "dead")) {
        return false;
    }
    return ContainsAny(low, { "idle", "stand", "calm", "wait", "breathe", "talk", "alert" });
}

uint32_t NextXorshift32(uint32_t& state)
{
    uint32_t x = state ? state : 0x9E3779B9u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    state = x;
    return x;
}

float XorshiftUnit(uint32_t& state)
{
    return static_cast<float>(NextXorshift32(state) & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
}

void NormQuat(float q[4])
{
    const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (len > 1e-8f) {
        const float inv = 1.0f / len;
        for (int i = 0; i < 4; ++i) {
            q[i] *= inv;
        }
    } else {
        q[0] = q[1] = q[2] = 0.0f;
        q[3] = 1.0f;
    }
}

void MulQuat(const float a[4], const float b[4], float out[4])
{
    const float ax = a[0], ay = a[1], az = a[2], aw = a[3];
    const float bx = b[0], by = b[1], bz = b[2], bw = b[3];
    out[0] = aw * bx + ax * bw + ay * bz - az * by;
    out[1] = aw * by - ax * bz + ay * bw + az * bx;
    out[2] = aw * bz + ax * by - ay * bx + az * bw;
    out[3] = aw * bw - ax * bx - ay * by - az * bz;
    NormQuat(out);
}

void ConjQuat(const float q[4], float out[4])
{
    out[0] = -q[0];
    out[1] = -q[1];
    out[2] = -q[2];
    out[3] = q[3];
}

// Construct quaternion in canonical DF3 model space (+X fwd, +Y left, +Z up):
// pitchDeg rotates around +Y, yawDeg around +Z, rollDeg around +X (Rz * Ry * Rx).
void ModelEulerDegToQuat(float pitchDeg, float yawDeg, float rollDeg, float out[4])
{
    const float hx = rollDeg * kDegToRad * 0.5f;
    const float hy = pitchDeg * kDegToRad * 0.5f;
    const float hz = yawDeg * kDegToRad * 0.5f;
    const float cx = std::cos(hx), sx = std::sin(hx);
    const float cy = std::cos(hy), sy = std::sin(hy);
    const float cz = std::cos(hz), sz = std::sin(hz);
    out[0] = sx * cy * cz - cx * sy * sz;
    out[1] = cx * sy * cz + sx * cy * sz;
    out[2] = cx * cy * sz - sx * sy * cz;
    out[3] = cx * cy * cz + sx * sy * sz;
    NormQuat(out);
}

void RecomputeWorldQuats(const dfo_anim::Skeleton& skel,
                         const std::vector<dfo_anim::BonePose>& localPoses,
                         std::vector<float>& outWorldQuats)
{
    const size_t n = skel.nodes.size();
    outWorldQuats.resize(n * 4u);
    for (int idx : skel.topoOrder) {
        const size_t i = static_cast<size_t>(idx);
        const int par = skel.nodes[i].parent;
        if (par >= 0 && static_cast<size_t>(par) < n) {
            MulQuat(&outWorldQuats[static_cast<size_t>(par) * 4u], localPoses[i].q, &outWorldQuats[i * 4u]);
        } else {
            std::memcpy(&outWorldQuats[i * 4u], localPoses[i].q, sizeof(float) * 4u);
            NormQuat(&outWorldQuats[i * 4u]);
        }
    }
}

void ApplyModelDeltaToBone(const dfo_anim::Skeleton& skel,
                           int boneIdx,
                           float pitchDeg,
                           float yawDeg,
                           float rollDeg,
                           std::vector<dfo_anim::BonePose>& localPoses,
                           std::vector<float>& worldQuats)
{
    if (boneIdx < 0 || static_cast<size_t>(boneIdx) >= localPoses.size()) {
        return;
    }
    if (std::fabs(pitchDeg) < 1e-4f && std::fabs(yawDeg) < 1e-4f && std::fabs(rollDeg) < 1e-4f) {
        return;
    }
    float qDelta[4];
    ModelEulerDegToQuat(pitchDeg, yawDeg, rollDeg, qDelta);

    const int par = skel.nodes[static_cast<size_t>(boneIdx)].parent;
    const float identity[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    const float* qParent =
        (par >= 0 && static_cast<size_t>(par) < skel.nodes.size()) ? &worldQuats[static_cast<size_t>(par) * 4u]
                                                                    : identity;
    float qCurWorld[4];
    MulQuat(qParent, localPoses[static_cast<size_t>(boneIdx)].q, qCurWorld);
    float qNewWorld[4];
    MulQuat(qDelta, qCurWorld, qNewWorld);
    float qParentInv[4];
    ConjQuat(qParent, qParentInv);
    MulQuat(qParentInv, qNewWorld, localPoses[static_cast<size_t>(boneIdx)].q);
    RecomputeWorldQuats(skel, localPoses, worldQuats);
}

bool HasActiveServerOverride(const dfo_model::BoneOverride* overrides, int numOverrides, int boneIdx)
{
    if (!overrides || numOverrides <= 0 || boneIdx < 0) {
        return false;
    }
    for (int i = 0; i < numOverrides; ++i) {
        if (overrides[i].boneIndex == boneIdx) {
            if (overrides[i].hasAngles) {
                const float mag = std::fabs(overrides[i].anglesDeg[0]) +
                                  std::fabs(overrides[i].anglesDeg[1]) +
                                  std::fabs(overrides[i].anglesDeg[2]);
                if (mag > 0.1f) {
                    return true;
                }
            }
            const float w = std::fabs(overrides[i].quat[3]);
            if (w < 0.9998f) {
                return true;
            }
        }
    }
    return false;
}

int FindFirstBone(const dfo_anim::Skeleton& skel, std::initializer_list<const char*> names)
{
    for (const char* name : names) {
        const int idx = skel.FindBone(name);
        if (idx >= 0) {
            return idx;
        }
    }
    return -1;
}

float ComputeLoopSpan(const dfo_anim::Clip& clip)
{
    if (clip.duration <= 0.0f) {
        return 0.0f;
    }
    const float frameDur = (clip.fps > 1e-4f) ? (1.0f / clip.fps) : 0.05f;
    return std::max(0.0f, (clip.duration - clip.LoopStartTime()) + frameDur);
}

void CopyMaskedPose(const std::vector<dfo_anim::BonePose>& src,
                    std::vector<dfo_anim::BonePose>& dst,
                    const std::vector<uint8_t>* mask)
{
    const size_t n = src.size();
    if (dst.size() != n) {
        dst = src;
        return;
    }
    if (!mask) {
        dst = src;
        return;
    }
    for (size_t i = 0; i < n; ++i) {
        if (i < mask->size() && (*mask)[i] != 0u) {
            dst[i] = src[i];
        }
    }
}

void AdvanceTrackTimeAndMarkers(const dfo_model::ModelDef& md,
                                TrackState& tr,
                                int rawAnim,
                                int rawFrame,
                                float dtSec,
                                float playbackRate,
                                bool firstSpawn,
                                const std::vector<dfo_anim::BonePose>* currentBlendedPose,
                                bool& outTriggeredPain,
                                std::vector<FiredMarker>& outMarkers,
                                bool fromTorso)
{
    outTriggeredPain = false;
    const int animIdx = rawAnim & kAnimIndexMask;
    const int animKey = rawAnim & (kAnimIndexMask | kAnimToggleBit);
    const bool explicitFrame = (rawFrame & kFrameExplicitBit) != 0;
    const int frameIdx = rawFrame & kFrameMask;
    if (animIdx < 0 || animIdx >= md.NumAnims()) {
        tr.Reset();
        return;
    }

    const dfo_model::AnimDef& animDef = md.anims[static_cast<size_t>(animIdx)];
    const float frameTime = std::max(0.005f, md.FrameTime(animIdx, 0));
    const int numFrames = std::max(1, md.AnimNumFrames(animIdx));
    const std::string lowAlias = ToLowerAscii(animDef.alias.c_str());

    bool loop = true;
    if (animDef.clip && animDef.clip->IsLooping()) {
        loop = true;
    } else if (explicitFrame || IsOneShotClipName(lowAlias)) {
        loop = false;
    }

    const bool safeDt = std::isfinite(dtSec) && (dtSec > 0.0f);
    const float stepDt = safeDt ? dtSec : 0.0f;
    // FIX-08: EF2's Animate::NewAnim flips ANIM_TOGGLEBIT every time a looping
    // locomotion clip restarts on EV_AnimDone; ignore pure toggle-bit restarts on
    // looping clips so walking/running NPCs never hitch or crossfade over themselves.
    const bool sameLoopingToggle =
        tr.initialized && (animIdx == tr.animIdx) && loop && !explicitFrame && (animKey != tr.animKey);
    if (sameLoopingToggle) {
        tr.animKey = animKey;
    }
    const bool changed = !tr.initialized || (animKey != tr.animKey);
    if (changed) {
        if (tr.initialized && !firstSpawn) {
            if (tr.blendDuration > 0.0f && tr.blendElapsed < tr.blendDuration && currentBlendedPose &&
                !currentBlendedPose->empty()) {
                // Capture current blended pose when interrupting an in-flight crossfade.
                tr.prevPose = *currentBlendedPose;
                tr.prevPoseCaptured = true;
                tr.prevAnimIdx = -1;
            } else {
                tr.prevAnimIdx = tr.animIdx;
                tr.prevTimeSec = tr.timeSec;
                tr.prevLoop = tr.loop;
                tr.prevPoseCaptured = false;
                tr.prevPose.clear();
            }
            const float rawBlend = (animDef.blendTime > 0.0f) ? animDef.blendTime : kDefaultCrossfadeSec;
            tr.blendDuration = std::clamp(rawBlend, kMinCrossfadeSec, kMaxCrossfadeSec);
            tr.blendElapsed = 0.0f;

            if (IsPainAnimName(lowAlias)) {
                outTriggeredPain = true;
            }
        } else {
            tr.prevAnimIdx = -1;
            tr.prevPoseCaptured = false;
            tr.prevPose.clear();
            tr.blendDuration = 0.0f;
            tr.blendElapsed = 0.0f;
        }

        tr.initialized = true;
        tr.animIdx = animIdx;
        tr.animKey = animKey;
        tr.loop = loop;
        tr.timeSec = explicitFrame ? static_cast<float>(std::clamp(frameIdx, 0, numFrames - 1)) * frameTime : 0.0f;
        tr.prevEventTimeSec = -1.0f;
        tr.lastServerFrame = frameIdx;
    } else {
        tr.loop = loop;
        const float rate = (std::isfinite(playbackRate) && playbackRate > 0.0f) ? playbackRate : 0.0f;
        if (tr.blendDuration > 0.0f && tr.blendElapsed < tr.blendDuration && safeDt) {
            tr.blendElapsed = std::min(tr.blendDuration, tr.blendElapsed + stepDt);
            if (!tr.prevPoseCaptured && tr.prevAnimIdx >= 0) {
                tr.prevTimeSec += stepDt * rate;
            }
        }

        if (explicitFrame) {
            const float targetT = static_cast<float>(std::clamp(frameIdx, 0, numFrames - 1)) * frameTime;
            if (frameIdx != tr.lastServerFrame) {
                if (std::abs(frameIdx - tr.lastServerFrame) <= 2 && safeDt) {
                    tr.timeSec += (targetT - tr.timeSec) * ExpAlpha(stepDt, 0.025f);
                } else {
                    tr.timeSec = targetT;
                }
                tr.lastServerFrame = frameIdx;
            } else if (safeDt) {
                tr.timeSec += (targetT - tr.timeSec) * ExpAlpha(stepDt, 0.025f);
            }
        } else {
            tr.timeSec += stepDt * rate;
            // Gently resync if server actively steps frameIdx > 0 without FRAME_EXPLICIT.
            if (frameIdx > 0 && frameIdx != tr.lastServerFrame) {
                const float srvT = static_cast<float>(std::clamp(frameIdx, 0, numFrames - 1)) * frameTime;
                const float span = (animDef.clip && animDef.clip->duration > 0.0f)
                                       ? animDef.clip->duration
                                       : static_cast<float>(numFrames) * frameTime;
                if (span > frameTime * 3.0f && std::fabs(tr.timeSec - srvT) > frameTime * 3.0f) {
                    tr.timeSec += (srvT - tr.timeSec) * 0.25f;
                }
                tr.lastServerFrame = frameIdx;
            }
        }
    }

    if (animDef.clip) {
        const dfo_anim::Clip& clip = *animDef.clip;
        const float loopStart = clip.LoopStartTime();
        const float loopSpan = ComputeLoopSpan(clip);
        bool wrapped = false;
        float evalT = tr.timeSec;

        if (clip.duration <= 0.0f) {
            evalT = 0.0f;
            tr.timeSec = 0.0f;
        } else if (tr.loop && loopSpan > 1e-6f) {
            if (tr.timeSec >= loopStart + loopSpan) {
                wrapped = true;
                evalT = loopStart + std::fmod(tr.timeSec - loopStart, loopSpan);
                tr.timeSec = evalT;
            }
        } else {
            evalT = std::clamp(tr.timeSec, 0.0f, clip.duration);
            tr.timeSec = evalT;
        }

        if (safeDt || tr.prevEventTimeSec < 0.0f) {
            std::vector<const Df2DfoMarker*> markers;
            std::vector<const dfo_df3::ClipNote*> notes;
            dfo_anim::CollectEvents(clip, tr.prevEventTimeSec, evalT, wrapped, markers, notes);
            for (const Df2DfoMarker* m : markers) {
                if (m && !m->name.empty()) {
                    outMarkers.push_back(FiredMarker{ m->time, m->name, false, fromTorso });
                }
            }
            for (const dfo_df3::ClipNote* n : notes) {
                if (n && !n->text.empty()) {
                    outMarkers.push_back(FiredMarker{ n->time, n->text, true, fromTorso });
                }
            }
            tr.prevEventTimeSec = evalT;
        }
    }
}

void SampleTrackInto(const dfo_model::ModelDef& md,
                     const TrackState& tr,
                     std::vector<dfo_anim::BonePose>& basePose,
                     std::vector<dfo_anim::BonePose>& scratchTarget,
                     std::vector<dfo_anim::BonePose>& scratchPrev,
                     const std::vector<uint8_t>* mask)
{
    if (!tr.initialized || tr.animIdx < 0 || tr.animIdx >= md.NumAnims()) {
        return;
    }
    const dfo_model::AnimDef& curDef = md.anims[static_cast<size_t>(tr.animIdx)];
    if (!curDef.clip) {
        return;
    }

    const bool blending = (tr.blendDuration > 0.0f && tr.blendElapsed < tr.blendDuration);
    if (!blending) {
        dfo_anim::SampleClip(*curDef.clip, curDef.binding, md.skeleton, tr.timeSec, basePose, tr.loop, mask);
        return;
    }

    const float alpha = std::clamp(tr.blendElapsed / tr.blendDuration, 0.0f, 1.0f);
    scratchTarget = basePose;
    dfo_anim::SampleClip(*curDef.clip, curDef.binding, md.skeleton, tr.timeSec, scratchTarget, tr.loop, mask);

    if (tr.prevPoseCaptured && tr.prevPose.size() == basePose.size()) {
        dfo_anim::BlendPoses(tr.prevPose, scratchTarget, alpha, basePose, mask);
        return;
    }

    if (tr.prevAnimIdx >= 0 && tr.prevAnimIdx < md.NumAnims() && md.anims[static_cast<size_t>(tr.prevAnimIdx)].clip) {
        const dfo_model::AnimDef& prevDef = md.anims[static_cast<size_t>(tr.prevAnimIdx)];
        scratchPrev = basePose;
        dfo_anim::SampleClip(*prevDef.clip, prevDef.binding, md.skeleton, tr.prevTimeSec, scratchPrev, tr.prevLoop, mask);
        dfo_anim::BlendPoses(scratchPrev, scratchTarget, alpha, basePose, mask);
        return;
    }

    CopyMaskedPose(scratchTarget, basePose, mask);
}

} // namespace

// ---------------------------------------------------------------------------
// State helpers

void BlinkState::Seed(int key)
{
    const uint32_t k = static_cast<uint32_t>(key) ^ 0x85EBCA6Bu;
    rngState = (k != 0u) ? (k * 0x9E3779B1u) : 0x9E3779B9u;
    if (rngState == 0u) {
        rngState = 0x9E3779B9u;
    }
    const float u0 = XorshiftUnit(rngState);
    const float u1 = XorshiftUnit(rngState);
    nextIntervalSec = kBlinkIntervalMinSec + u0 * (kBlinkIntervalMaxSec - kBlinkIntervalMinSec);
    timerSec = u1 * (nextIntervalSec * 0.75f);
    blinkElapsedSec = 0.0f;
    blinking = false;
    weight = 0.0f;
}

float BlinkState::Step(float dtSec, bool dead)
{
    if (dead) {
        blinking = false;
        weight = 1.0f;
        return weight;
    }
    if (!std::isfinite(dtSec) || !(dtSec > 0.0f)) {
        return weight;
    }
    if (!blinking) {
        timerSec += dtSec;
        if (timerSec >= nextIntervalSec) {
            blinking = true;
            blinkElapsedSec = timerSec - nextIntervalSec;
        }
    } else {
        blinkElapsedSec += dtSec;
    }

    if (blinking) {
        if (blinkElapsedSec >= kBlinkDurationSec) {
            blinking = false;
            blinkElapsedSec = 0.0f;
            timerSec = 0.0f;
            nextIntervalSec =
                kBlinkIntervalMinSec + XorshiftUnit(rngState) * (kBlinkIntervalMaxSec - kBlinkIntervalMinSec);
            weight = 0.0f;
        } else {
            weight = EvalBlinkCurve(blinkElapsedSec);
        }
    } else {
        weight = 0.0f;
    }
    return weight;
}

void EyeSaccadeState::Seed(int key)
{
    const uint32_t k = static_cast<uint32_t>(key) ^ 0x517CC1B7u;
    rngState = (k != 0u) ? (k * 0x9E3779B1u) : 0x243F6A88u;
    if (rngState == 0u) {
        rngState = 0x243F6A88u;
    }
    const float u0 = XorshiftUnit(rngState);
    const float u1 = XorshiftUnit(rngState);
    nextIntervalSec = 0.9f + u0 * 1.5f;
    timerSec = u1 * (nextIntervalSec * 0.6f);
    targetOffsetX = (XorshiftUnit(rngState) * 2.0f - 1.0f) * 0.14f;
    targetOffsetY = (XorshiftUnit(rngState) * 2.0f - 1.0f) * 0.08f;
    smoothGazeX = 0.0f;
    smoothGazeY = 0.0f;
    browBiasSign = (XorshiftUnit(rngState) >= 0.5f) ? 1.0f : -1.0f;
}

void EyeSaccadeState::Step(float dtSec, float targetGazeX, float targetGazeY, bool dead)
{
    if (dead) {
        targetOffsetX = 0.0f;
        targetOffsetY = 0.0f;
        const float a = ExpAlpha(dtSec, 0.08f);
        smoothGazeX += (0.0f - smoothGazeX) * a;
        smoothGazeY += (0.0f - smoothGazeY) * a;
        return;
    }
    if (!std::isfinite(dtSec) || !(dtSec > 0.0f)) {
        return;
    }
    timerSec += dtSec;
    if (timerSec >= nextIntervalSec) {
        timerSec = 0.0f;
        nextIntervalSec = 0.85f + XorshiftUnit(rngState) * 1.55f;
        // Organic ocular micro-saccade around primary fixation point.
        targetOffsetX = (XorshiftUnit(rngState) * 2.0f - 1.0f) * 0.16f;
        targetOffsetY = (XorshiftUnit(rngState) * 2.0f - 1.0f) * 0.09f;
    }
    const float gx = std::clamp(targetGazeX + targetOffsetX, -1.0f, 1.0f);
    const float gy = std::clamp(targetGazeY + targetOffsetY, -1.0f, 1.0f);
    const float a = ExpAlpha(dtSec, 0.032f);
    smoothGazeX += (gx - smoothGazeX) * a;
    smoothGazeY += (gy - smoothGazeY) * a;
}

void ApplyFacialStateToMorphs(const dfo_model::ModelDef& md,
                              const FacialMorphWeights& face,
                              int viseme,
                              float visemeWeight,
                              int prevViseme,
                              float prevVisemeWeight,
                              std::vector<float>& weights,
                              bool& anyNonZero)
{
    const int numMorphs = md.NumMorphs();
    if (numMorphs <= 0) {
        return;
    }
    if (static_cast<int>(weights.size()) < numMorphs) {
        weights.resize(static_cast<size_t>(numMorphs), 0.0f);
    }

    auto setMax = [&](const char* name, float w) -> bool {
        if (!name || !(w > 1e-4f)) {
            return false;
        }
        const int idx = md.MorphNumForName(name);
        if (idx < 0 || idx >= numMorphs) {
            return false;
        }
        const float c = std::clamp(w, 0.0f, 1.0f);
        if (c > weights[static_cast<size_t>(idx)]) {
            weights[static_cast<size_t>(idx)] = c;
        }
        anyNonZero = true;
        return true;
    };

    // 1. Eyelids (independent L/R with fallback for legacy single-blink morphs).
    const bool hitL = setMax("MORPH_LID-LSHUT", face.blinkL);
    const bool hitR = setMax("MORPH_LID-RSHUT", face.blinkR);
    if (!hitL && !hitR) {
        const float b = std::max(face.blinkL, face.blinkR);
        setMax("morph_eyeshut", b) || setMax("blink", b) || setMax("eyeblink", b) || setMax("eyes_blink", b);
    }

    // 2. 3D eyeball gaze + eyelid follow morphs (FACE-01).
    const bool hitEyeL = setMax("MORPH_EYE_LOOK_L", face.eyeLookL);
    const bool hitEyeR = setMax("MORPH_EYE_LOOK_R", face.eyeLookR);
    const bool hitEyeU = setMax("MORPH_EYE_LOOK_U", face.eyeLookU);
    const bool hitEyeD = setMax("MORPH_EYE_LOOK_D", face.eyeLookD);
    if (!hitEyeL && !hitEyeR) {
        setMax("MORPH_EYES_HORIZ", std::max(face.eyeLookL, face.eyeLookR));
    }
    if (!hitEyeU && !hitEyeD) {
        setMax("MORPH_EYES_VERT", std::max(face.eyeLookU, face.eyeLookD));
    }

    // 3. Brows & emotions (24 FACS standard with graceful degradation to 19 Ritual morphs).
    setMax("MORPH_BROWS-UP", face.browUp);
    setMax("MORPH_BROW-LDN", face.browDownL);
    setMax("MORPH_BROW-RDN", face.browDownR);
    setMax("MORPH_FROWN", face.frown);
    setMax("MORPH_SNEER-L", face.sneerL);
    setMax("MORPH_SNEER-R", face.sneerR);
    if (!setMax("MORPH_SMILE", face.smile) && face.smile > 1e-4f) {
        setMax("MORPH_E", face.smile * 0.25f);
    }
    if (!setMax("MORPH_ANGRY", face.angry) && face.angry > 1e-4f) {
        setMax("MORPH_BROW-LDN", face.angry * 0.70f);
        setMax("MORPH_BROW-RDN", face.angry * 0.70f);
        setMax("MORPH_FROWN", face.angry * 0.45f);
    }
    if (!setMax("MORPH_PAIN", face.pain) && face.pain > 1e-4f) {
        setMax("MORPH_FROWN", face.pain * 0.55f);
        setMax("MORPH_LID-LSHUT", face.pain * 0.45f);
        setMax("MORPH_LID-RSHUT", face.pain * 0.45f);
    }
    if (!setMax("MORPH_SURPRISE", face.surprise) && face.surprise > 1e-4f) {
        setMax("MORPH_BROWS-UP", face.surprise * 0.85f);
        setMax("MORPH_O", face.surprise * 0.35f);
    }
    if (!setMax("MORPH_JAW_WIDE", face.jawWide) && face.jawWide > 1e-4f) {
        setMax("MORPH_A-I", face.jawWide * 0.70f);
    }

    // 4. Lip-sync visemes (Preston Blair 1..8 -> Ritual MORPH_*).
    auto visemeName = [](int v) -> const char* {
        switch (v) {
        case 1: return "MORPH_M-B-P";
        case 2: return "MORPH_C-T";
        case 3: return "MORPH_E";
        case 4: return "MORPH_A-I";
        case 5: return "MORPH_O";
        case 6: return "MORPH_F-V";
        case 7: return "MORPH_L-Th";
        case 8: return "MORPH_Q-W";
        default: return nullptr;
        }
    };
    auto applyVis = [&](int v, float w) {
        const char* nm = visemeName(v);
        if (!nm || !(w > 0.01f)) {
            return;
        }
        // FIX-04: Give open vowels expressive articulation + subtle jaw synergy so speech
        // reads crisply in close-ups; keep bilabial M-B-P closed on reduced-morph heads.
        const bool isOpenVowel = (v == 3 || v == 4 || v == 5);
        const float boosted = std::clamp(w * (isOpenVowel ? 1.22f : 1.08f), 0.0f, 1.0f);
        const bool hitExact = setMax(nm, boosted);
        if (isOpenVowel) {
            const float jawGain = (v == 4) ? 0.34f : ((v == 5) ? 0.28f : 0.16f);
            setMax("MORPH_JAW_WIDE", boosted * jawGain);
        }
        if (hitExact) {
            return;
        }
        if (v == 1) {
            // Bilabial M-B-P closes the lips; never fall back to open-mouth MORPH_O.
            return;
        }
        if (v == 2 && setMax("MORPH_E", boosted * 0.75f)) {
            return;
        }
        if (v == 8 && setMax("MORPH_U", boosted)) {
            return;
        }
        const float fallbackScale = isOpenVowel ? 0.90f : 0.45f;
        setMax("MORPH_O", boosted * fallbackScale);
    };
    applyVis(viseme, visemeWeight);
    if (prevViseme != viseme && prevViseme > 0) {
        applyVis(prevViseme, prevVisemeWeight);
    }
}

void HitFlinchState::Trigger(float intensity, float sign)
{
    if (!std::isfinite(intensity)) {
        return;
    }
    amplitude = std::clamp(std::max(amplitude, intensity), 0.0f, 1.5f);
    dirSign = (std::isfinite(sign) && sign < 0.0f) ? -1.0f : 1.0f;
}

void HitFlinchState::Step(float dtSec)
{
    if (!std::isfinite(dtSec) || !(dtSec > 0.0f) || amplitude <= 0.0f) {
        return;
    }
    amplitude *= std::exp(-dtSec / kFlinchDecayTauSec);
    if (amplitude < 0.01f) {
        amplitude = 0.0f;
    }
}

void ViewmodelRecoilSpring::Reset()
{
    kickBackPos = kickBackVel = 0.0f;
    kickPitchPos = kickPitchVel = 0.0f;
    kickRollPos = kickRollVel = 0.0f;
    jitterSign = 1.0f;
}

void ViewmodelRecoilSpring::Trigger(float strength, bool altFire)
{
    if (!std::isfinite(strength)) {
        return;
    }
    const float s = std::clamp(strength, 0.1f, 2.5f) * (altFire ? 1.25f : 1.0f);
    jitterSign = -jitterSign;
    kickBackVel += 22.0f * s;
    kickPitchVel -= 48.0f * s;
    kickRollVel += 16.0f * s * jitterSign;
}

void ViewmodelRecoilSpring::Step(float dtSec)
{
    StepCriticallyDampedSpring(kickBackPos, kickBackVel, 0.0f, 26.0f, dtSec);
    StepCriticallyDampedSpring(kickPitchPos, kickPitchVel, 0.0f, 24.0f, dtSec);
    StepCriticallyDampedSpring(kickRollPos, kickRollVel, 0.0f, 22.0f, dtSec);
}

void RigBoneCache::Init(const dfo_anim::Skeleton& skel)
{
    pelvis = FindFirstBone(skel, { "Bip01 Pelvis", "Hips", "pelvis", "mixamorig:Hips" });
    spine[0] = FindFirstBone(skel, { "Bip01 Spine", "Spine", "mixamorig:Spine", "lower_lumbar" });
    spine[1] = FindFirstBone(skel, { "Bip01 Spine1", "Spine1", "mixamorig:Spine1", "upper_lumbar" });
    spine[2] = FindFirstBone(skel, { "Bip01 Spine2", "Spine2", "mixamorig:Spine2", "thoracic" });
    neck = FindFirstBone(skel, { "Bip01 Neck", "Neck", "mixamorig:Neck", "cervical" });
    head = FindFirstBone(skel, { "Bip01 Head", "Head", "mixamorig:Head", "cranium" });
    clavicleL = FindFirstBone(skel, { "Bip01 L Clavicle", "LeftShoulder", "mixamorig:LeftShoulder" });
    clavicleR = FindFirstBone(skel, { "Bip01 R Clavicle", "RightShoulder", "mixamorig:RightShoulder" });
    upperArmL = FindFirstBone(skel, { "Bip01 L UpperArm", "LeftArm", "mixamorig:LeftArm" });
    upperArmR = FindFirstBone(skel, { "Bip01 R UpperArm", "RightArm", "mixamorig:RightArm" });
    rootBones.clear();
    for (size_t i = 0; i < skel.nodes.size(); ++i) {
        if (skel.nodes[i].parent < 0) {
            rootBones.push_back(static_cast<int>(i));
        }
    }
}

void TrackState::Reset()
{
    initialized = false;
    animIdx = -1;
    animKey = -1;
    timeSec = 0.0f;
    loop = true;
    lastServerFrame = 0;
    prevEventTimeSec = -1.0f;
    prevAnimIdx = -1;
    prevTimeSec = 0.0f;
    prevLoop = true;
    prevPoseCaptured = false;
    prevPose.clear();
    blendElapsed = 0.0f;
    blendDuration = 0.0f;
}

// ---------------------------------------------------------------------------
// AnimSystem

void AnimSystem::Reset()
{
    dtSec_ = 0.016f;
    elapsedTimeSec_ = 0.0;
    timeUs_ = 0;
    frameSeq_ = 0;
    lastVmStepFrame_ = 0;
    vmRecoil_.Reset();
    entities_.clear();
}

void AnimSystem::BeginFrame(float dtSec, int64_t timeUs)
{
    dtSec_ = (std::isfinite(dtSec) && dtSec > 0.0f) ? std::min(dtSec, 0.1f) : 0.0f;
    elapsedTimeSec_ += dtSec_;
    timeUs_ = timeUs;
    ++frameSeq_;

    for (auto it = entities_.begin(); it != entities_.end();) {
        if (elapsedTimeSec_ - it->second.lastSeenTimeSec > kStaleEntityTimeSec) {
            it = entities_.erase(it);
        } else {
            ++it;
        }
    }
}

void AnimSystem::TriggerHitFlinch(int stateKey, float intensity, float dirSign)
{
    auto it = entities_.find(stateKey);
    if (it != entities_.end()) {
        it->second.flinch.Trigger(intensity, dirSign);
    } else {
        EntityAnimState& st = entities_[stateKey];
        st.lastSeenTimeSec = elapsedTimeSec_;
        st.flinch.Trigger(intensity, dirSign);
    }
}

void AnimSystem::TriggerViewmodelRecoil(float strength, bool altFire)
{
    vmRecoil_.Trigger(strength, altFire);
}

float AnimSystem::EntityFlinchAmplitude(int stateKey) const
{
    auto it = entities_.find(stateKey);
    return (it != entities_.end()) ? it->second.flinch.amplitude : 0.0f;
}

float AnimSystem::EntityBlinkWeight(int stateKey) const
{
    auto it = entities_.find(stateKey);
    return (it != entities_.end()) ? it->second.blink.weight : 0.0f;
}

bool AnimSystem::EvaluateEntity(const dfo_model::ModelDef& md, const EntityAnimInput& in, EntityAnimOutput& out)
{
    out.worldBones.clear();
    out.skinMatrices.clear();
    out.firedMarkers.clear();
    out.legsTimeSec = 0.0f;
    out.torsoTimeSec = 0.0f;
    out.resolvedLegsFrame = 0;
    out.resolvedTorsoFrame = 0;
    out.blinkWeight = 0.0f;
    out.facialMorphHints = dfo_anim::FacialMorphHints{};
    out.facialMorphs = FacialMorphWeights{};

    EntityAnimState& st = entities_[in.stateKey];
    st.lastSeenTimeSec = elapsedTimeSec_;

    if (st.modelIndex != in.modelIndex || st.boneCount != md.skeleton.BoneCount()) {
        st.modelIndex = in.modelIndex;
        st.boneCount = md.skeleton.BoneCount();
        st.hasSpawned = false;
        st.lastHealth = in.health;
        st.legs.Reset();
        st.torso.Reset();
        st.torsoFadeOut = false;
        st.blender.current.clear();
        st.bones.Init(md.skeleton);
        st.springSolver.Init(md.skeleton);
        st.facialLayer.Init(md.skeleton);
        st.facialLayer.blinkRateK = 120.0f;
        st.blink.Seed(in.stateKey);
        st.eyeGaze.Seed(in.stateKey);
        st.smoothFace = FacialMorphWeights{};
        st.speechCadenceSec = 0.0f;
        st.flinch = HitFlinchState{};
        st.idleTimeSec = 0.0f;
        st.smoothAimPitchDeg = 0.0f;
        st.smoothLookYawDeg = 0.0f;
        st.smoothLookPitchDeg = 0.0f;
    }

    const bool firstSpawn = !st.hasSpawned;
    st.hasSpawned = true;

    // Health-drop hit flinch detection.
    if (in.health >= 0) {
        if (!firstSpawn && st.lastHealth >= 0 && in.health < st.lastHealth && !in.dead) {
            const float dmg = static_cast<float>(st.lastHealth - in.health);
            st.flinch.Trigger(std::clamp(dmg / 25.0f, 0.35f, 1.0f), 1.0f);
        }
        st.lastHealth = in.health;
    }
    st.flinch.Step(dtSec_);

    // Step blink even for morph-only heads without skeletons.
    out.blinkWeight = st.blink.Step(dtSec_, in.dead);

    if (md.skeleton.nodes.empty()) {
        out.facialMorphHints.eyeBlink = out.blinkWeight;
        return false;
    }

    // 1. Advance legs & torso sub-tick clip times and collect deterministic markers.
    const std::vector<dfo_anim::BonePose>* cachedPose =
        (st.blender.current.size() == md.skeleton.BoneCount()) ? &st.blender.current : nullptr;

    bool legsPain = false;
    AdvanceTrackTimeAndMarkers(md, st.legs, in.rawLegsAnim, in.rawLegsFrame, dtSec_, in.playbackRate, firstSpawn,
                               cachedPose, legsPain, out.firedMarkers, false);

    const int torsoIdx = in.rawTorsoAnim & kAnimIndexMask;
    const bool hasTorso = (torsoIdx > 0 && torsoIdx < md.NumAnims());
    bool torsoPain = false;
    if (hasTorso) {
        st.torsoFadeOut = false;
        AdvanceTrackTimeAndMarkers(md, st.torso, in.rawTorsoAnim, in.rawTorsoFrame, dtSec_, in.playbackRate,
                                   firstSpawn, cachedPose, torsoPain, out.firedMarkers, true);
    } else if (st.torso.initialized) {
        if (!firstSpawn && cachedPose) {
            st.torso.prevPose = *cachedPose;
            st.torso.prevPoseCaptured = true;
            st.torso.blendDuration = kDefaultCrossfadeSec;
            st.torso.blendElapsed = 0.0f;
            st.torsoFadeOut = true;
        }
        st.torso.initialized = false;
        st.torso.animIdx = -1;
        st.torso.animKey = -1;
    } else if (st.torsoFadeOut) {
        st.torso.blendElapsed = std::min(st.torso.blendDuration, st.torso.blendElapsed + dtSec_);
        if (st.torso.blendElapsed >= st.torso.blendDuration) {
            st.torsoFadeOut = false;
            st.torso.prevPose.clear();
            st.torso.prevPoseCaptured = false;
        }
    }

    if ((legsPain || torsoPain) && !in.dead) {
        st.flinch.Trigger(0.85f, torsoPain ? -1.0f : 1.0f);
    }

    out.legsTimeSec = st.legs.timeSec;
    out.torsoTimeSec = hasTorso ? st.torso.timeSec : 0.0f;
    if (st.legs.initialized && st.legs.animIdx >= 0) {
        const float ft = std::max(0.005f, md.FrameTime(st.legs.animIdx, 0));
        const int maxF = std::max(0, md.AnimNumFrames(st.legs.animIdx) - 1);
        out.resolvedLegsFrame = std::clamp(static_cast<int>(std::floor(st.legs.timeSec / ft + 1e-4f)), 0, maxF);
    }
    if (hasTorso && st.torso.initialized && st.torso.animIdx >= 0) {
        const float ft = std::max(0.005f, md.FrameTime(st.torso.animIdx, 0));
        const int maxF = std::max(0, md.AnimNumFrames(st.torso.animIdx) - 1);
        out.resolvedTorsoFrame = std::clamp(static_cast<int>(std::floor(st.torso.timeSec / ft + 1e-4f)), 0, maxF);
    }

    // 2. Sample & crossfade lower + upper body poses.
    dfo_anim::FillRestPose(md.skeleton, st.scratchLocal);
    if (st.legs.initialized) {
        SampleTrackInto(md, st.legs, st.scratchLocal, st.scratchTarget, st.scratchPrev, nullptr);
    }

    const std::vector<uint8_t>* torsoMask = md.HasTorsoMask() ? &md.torsoMask : nullptr;
    if (hasTorso && st.torso.initialized) {
        SampleTrackInto(md, st.torso, st.scratchLocal, st.scratchTarget, st.scratchPrev, torsoMask);
    } else if (st.torsoFadeOut && st.torso.prevPoseCaptured &&
               st.torso.prevPose.size() == st.scratchLocal.size() && st.torso.blendDuration > 0.0f) {
        const float alpha = std::clamp(st.torso.blendElapsed / st.torso.blendDuration, 0.0f, 1.0f);
        st.scratchTarget = st.scratchLocal;
        dfo_anim::BlendPoses(st.torso.prevPose, st.scratchTarget, alpha, st.scratchLocal, torsoMask);
    }

    // Cache pre-procedural pose in PoseBlender for smooth interrupt crossfading.
    st.blender.current = st.scratchLocal;

    // 3. Apply procedural upper-body layers (or viewmodel recoil spring).
    float rawTargetLookYaw = 0.0f;
    float rawTargetLookPitch = 0.0f;
    bool hasValidLookTarget = false;
    if (in.isViewmodel) {
        if (lastVmStepFrame_ != frameSeq_) {
            lastVmStepFrame_ = frameSeq_;
            vmRecoil_.Step(dtSec_);
        }
        if (std::fabs(vmRecoil_.kickBackPos) > 1e-4f || std::fabs(vmRecoil_.kickPitchPos) > 1e-4f ||
            std::fabs(vmRecoil_.kickRollPos) > 1e-4f) {
            float qRec[4];
            ModelEulerDegToQuat(vmRecoil_.kickPitchPos, 0.0f, vmRecoil_.kickRollPos, qRec);
            for (int rb : st.bones.rootBones) {
                if (rb < 0 || static_cast<size_t>(rb) >= st.scratchLocal.size()) {
                    continue;
                }
                st.scratchLocal[static_cast<size_t>(rb)].t[0] -= vmRecoil_.kickBackPos;
                st.scratchLocal[static_cast<size_t>(rb)].t[2] += vmRecoil_.kickBackPos * 0.15f;
                float combined[4];
                MulQuat(qRec, st.scratchLocal[static_cast<size_t>(rb)].q, combined);
                std::memcpy(st.scratchLocal[static_cast<size_t>(rb)].q, combined, sizeof(combined));
            }
        }
    } else if (!in.dead) {
        RecomputeWorldQuats(md.skeleton, st.scratchLocal, st.scratchWorldQuats);

        // 3a. 0.25 Hz subtle idle breathing on spine & clavicles.
        st.idleTimeSec += dtSec_;
        bool idleActive = false;
        if (st.legs.initialized && st.legs.animIdx >= 0 && st.legs.animIdx < md.NumAnims()) {
            idleActive = IsIdleAnimName(ToLowerAscii(md.anims[static_cast<size_t>(st.legs.animIdx)].alias.c_str()));
        }
        if (!idleActive && hasTorso && st.torso.initialized && st.torso.animIdx >= 0 &&
            st.torso.animIdx < md.NumAnims()) {
            idleActive = IsIdleAnimName(ToLowerAscii(md.anims[static_cast<size_t>(st.torso.animIdx)].alias.c_str()));
        }
        if (idleActive) {
            const float breathDeg = EvalIdleBreathingPitchDeg(st.idleTimeSec);
            ApplyModelDeltaToBone(md.skeleton, st.bones.spine[1], -breathDeg * 0.45f, 0.0f, 0.0f,
                                  st.scratchLocal, st.scratchWorldQuats);
            ApplyModelDeltaToBone(md.skeleton, st.bones.spine[2], -breathDeg * 0.55f, 0.0f, 0.0f,
                                  st.scratchLocal, st.scratchWorldQuats);
            ApplyModelDeltaToBone(md.skeleton, st.bones.clavicleL, -breathDeg * 0.30f, 0.0f, 0.0f,
                                  st.scratchLocal, st.scratchWorldQuats);
            ApplyModelDeltaToBone(md.skeleton, st.bones.clavicleR, -breathDeg * 0.30f, 0.0f, 0.0f,
                                  st.scratchLocal, st.scratchWorldQuats);
        }

        // 3b. Clamped aim pitch distributed ~30%/35%/35% across Spine/Spine1/Spine2.
        const float rawAimPitch = (in.applyAimPitch && std::isfinite(in.aimPitchDeg)) ? in.aimPitchDeg : 0.0f;
        const float targetAimPitch = in.applyAimPitch ? std::clamp(rawAimPitch, -45.0f, 45.0f) : 0.0f;
        if (firstSpawn) {
            st.smoothAimPitchDeg = targetAimPitch;
        } else {
            st.smoothAimPitchDeg += (targetAimPitch - st.smoothAimPitchDeg) * ExpAlpha(dtSec_, 0.045f);
        }
        if (std::fabs(st.smoothAimPitchDeg) > 0.05f) {
            constexpr float kWeights[3] = { 0.30f, 0.35f, 0.35f };
            for (int s = 0; s < 3; ++s) {
                const int bi = st.bones.spine[s];
                if (bi >= 0 && !HasActiveServerOverride(in.overrides, in.numOverrides, bi)) {
                    ApplyModelDeltaToBone(md.skeleton, bi, st.smoothAimPitchDeg * kWeights[s], 0.0f, 0.0f,
                                          st.scratchLocal, st.scratchWorldQuats);
                }
            }
        }

        // 3c. Smooth head/torso look-at tracking toward active speaker / target / player.
        float targetLookYaw = 0.0f;
        float targetLookPitch = 0.0f;
        if (in.hasLookAt && std::isfinite(in.lookAtWorld[0]) && std::isfinite(in.lookAtWorld[1]) &&
            std::isfinite(in.lookAtWorld[2]) && std::isfinite(in.origin[0]) && std::isfinite(in.origin[1]) &&
            std::isfinite(in.origin[2])) {
            const float entEyeZ = in.origin[2] + 58.0f;
            const float dWorld[3] = {
                in.lookAtWorld[0] - in.origin[0],
                in.lookAtWorld[1] - in.origin[1],
                in.lookAtWorld[2] - entEyeZ,
            };
            const float fwd = dWorld[0] * in.axis[0][0] + dWorld[1] * in.axis[0][1] + dWorld[2] * in.axis[0][2];
            const float left = dWorld[0] * in.axis[1][0] + dWorld[1] * in.axis[1][1] + dWorld[2] * in.axis[1][2];
            const float up = dWorld[0] * in.axis[2][0] + dWorld[1] * in.axis[2][1] + dWorld[2] * in.axis[2][2];
            const float horiz = std::hypot(fwd, left);
            if (fwd > 4.0f && horiz > 1e-3f) {
                const float rawYaw = std::atan2(left, fwd) * kRadToDeg;
                if (std::fabs(rawYaw) <= 78.0f) {
                    targetLookYaw = std::clamp(rawYaw, -55.0f, 55.0f);
                    targetLookPitch = std::clamp(-std::atan2(up, horiz) * kRadToDeg, -30.0f, 30.0f);
                    rawTargetLookYaw = targetLookYaw;
                    rawTargetLookPitch = targetLookPitch;
                    hasValidLookTarget = true;
                }
            }
        }
        if (firstSpawn) {
            st.smoothLookYawDeg = targetLookYaw;
            st.smoothLookPitchDeg = targetLookPitch;
        } else {
            const float lookAlpha = ExpAlpha(dtSec_, 0.09f);
            st.smoothLookYawDeg += (targetLookYaw - st.smoothLookYawDeg) * lookAlpha;
            st.smoothLookPitchDeg += (targetLookPitch - st.smoothLookPitchDeg) * lookAlpha;
        }
        if (std::fabs(st.smoothLookYawDeg) > 0.05f || std::fabs(st.smoothLookPitchDeg) > 0.05f) {
            if (st.bones.spine[2] >= 0 && !HasActiveServerOverride(in.overrides, in.numOverrides, st.bones.spine[2])) {
                ApplyModelDeltaToBone(md.skeleton, st.bones.spine[2], st.smoothLookPitchDeg * 0.12f,
                                      st.smoothLookYawDeg * 0.15f, 0.0f, st.scratchLocal, st.scratchWorldQuats);
            }
            if (st.bones.neck >= 0 && !HasActiveServerOverride(in.overrides, in.numOverrides, st.bones.neck)) {
                ApplyModelDeltaToBone(md.skeleton, st.bones.neck, st.smoothLookPitchDeg * 0.38f,
                                      st.smoothLookYawDeg * 0.35f, 0.0f, st.scratchLocal, st.scratchWorldQuats);
            }
            if (st.bones.head >= 0 && !HasActiveServerOverride(in.overrides, in.numOverrides, st.bones.head)) {
                ApplyModelDeltaToBone(md.skeleton, st.bones.head, st.smoothLookPitchDeg * 0.50f,
                                      st.smoothLookYawDeg * 0.50f, 0.0f, st.scratchLocal, st.scratchWorldQuats);
            }
        }

        // 3d. Additive damped hit flinch on spine/shoulders (~0.18s decay).
        if (st.flinch.amplitude > 1e-4f) {
            const float amp = st.flinch.amplitude;
            const float sgn = st.flinch.dirSign;
            ApplyModelDeltaToBone(md.skeleton, st.bones.spine[1], -7.0f * amp, 0.0f, 2.5f * amp * sgn,
                                  st.scratchLocal, st.scratchWorldQuats);
            ApplyModelDeltaToBone(md.skeleton, st.bones.spine[2], -9.0f * amp, 3.0f * amp * sgn, 4.5f * amp * sgn,
                                  st.scratchLocal, st.scratchWorldQuats);
            const int armL = (st.bones.clavicleL >= 0) ? st.bones.clavicleL : st.bones.upperArmL;
            const int armR = (st.bones.clavicleR >= 0) ? st.bones.clavicleR : st.bones.upperArmR;
            ApplyModelDeltaToBone(md.skeleton, armL, -4.0f * amp, 0.0f, -3.5f * amp, st.scratchLocal,
                                  st.scratchWorldQuats);
            ApplyModelDeltaToBone(md.skeleton, armR, -4.0f * amp, 0.0f, 3.5f * amp, st.scratchLocal,
                                  st.scratchWorldQuats);
        }
    }

    // 4. Server bone overrides applied in DF3 model space (FIX-03).
    // EF2 HeadWatch / TorsoAim compute controller angles in Quake model space; multiplying
    // directly in Bip01 bone-local space twisted 3ds Max heads 90 deg back at the ceiling.
    bool hasServerHeadAngles = false;
    float serverHeadYawDeg = 0.0f;
    float serverHeadPitchDeg = 0.0f;
    if (in.overrides && in.numOverrides > 0) {
        RecomputeWorldQuats(md.skeleton, st.scratchLocal, st.scratchWorldQuats);
        for (int i = 0; i < in.numOverrides; ++i) {
            const auto& ov = in.overrides[i];
            const int bi = ov.boneIndex;
            if (bi < 0 || static_cast<size_t>(bi) >= st.scratchLocal.size()) {
                continue;
            }
            if (ov.hasAngles) {
                float pitch = std::isfinite(ov.anglesDeg[0]) ? ov.anglesDeg[0] : 0.0f;
                float yaw = std::isfinite(ov.anglesDeg[1]) ? ov.anglesDeg[1] : 0.0f;
                float roll = std::isfinite(ov.anglesDeg[2]) ? ov.anglesDeg[2] : 0.0f;
                if (std::fabs(pitch) < 1e-3f && std::fabs(yaw) < 1e-3f && std::fabs(roll) < 1e-3f) {
                    continue;
                }
                if (bi == st.bones.head) {
                    pitch = std::clamp(pitch, -42.0f, 42.0f);
                    yaw = std::clamp(yaw, -72.0f, 72.0f);
                    roll = std::clamp(roll, -22.0f, 22.0f);
                    hasServerHeadAngles = true;
                    serverHeadYawDeg = yaw;
                    serverHeadPitchDeg = pitch;
                    if (st.bones.neck >= 0 && !HasActiveServerOverride(in.overrides, in.numOverrides, st.bones.neck)) {
                        ApplyModelDeltaToBone(md.skeleton, st.bones.neck, pitch * 0.35f, yaw * 0.35f, roll * 0.25f,
                                              st.scratchLocal, st.scratchWorldQuats);
                        ApplyModelDeltaToBone(md.skeleton, bi, pitch * 0.65f, yaw * 0.65f, roll * 0.75f,
                                              st.scratchLocal, st.scratchWorldQuats);
                    } else {
                        ApplyModelDeltaToBone(md.skeleton, bi, pitch, yaw, roll, st.scratchLocal, st.scratchWorldQuats);
                    }
                } else {
                    ApplyModelDeltaToBone(md.skeleton, bi, pitch, yaw, roll, st.scratchLocal, st.scratchWorldQuats);
                }
            } else {
                float qOver[4] = { ov.quat[0], ov.quat[1], ov.quat[2], ov.quat[3] };
                NormQuat(qOver);
                if (std::fabs(qOver[3]) >= 0.99995f) {
                    continue;
                }
                const int par = md.skeleton.nodes[static_cast<size_t>(bi)].parent;
                const float identity[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
                const float* qParent =
                    (par >= 0 && static_cast<size_t>(par) < md.skeleton.nodes.size())
                        ? &st.scratchWorldQuats[static_cast<size_t>(par) * 4u]
                        : identity;
                float qCurWorld[4], qNewWorld[4], qParentInv[4];
                MulQuat(qParent, st.scratchLocal[static_cast<size_t>(bi)].q, qCurWorld);
                MulQuat(qOver, qCurWorld, qNewWorld);
                ConjQuat(qParent, qParentInv);
                MulQuat(qParentInv, qNewWorld, st.scratchLocal[static_cast<size_t>(bi)].q);
                RecomputeWorldQuats(md.skeleton, st.scratchLocal, st.scratchWorldQuats);
            }
        }
    }

    // 5. Facial lip-sync bone fallback + FACE-01 gaze/saccade/brow/emotion morph controller.
    if (st.facialLayer.hasRig) {
        const int emo = in.dead ? static_cast<int>(dfo_anim::FacialEmotion::Dead) : in.facialEmotion;
        const float emoW = in.dead ? 1.0f : in.facialEmotionWeight;
        st.facialLayer.SetTarget(in.facialViseme, in.facialVisemeWeight, emo, emoW, out.blinkWeight);
        st.facialLayer.Apply(md.skeleton, st.scratchLocal, dtSec_, firstSpawn);
        out.facialMorphHints = st.facialLayer.ComputeMorphHints();
    } else {
        out.facialMorphHints.eyeBlink = out.blinkWeight;
    }

    if (!in.isViewmodel) {
        // Eyes lead the head rotation slightly and settle with micro-saccades.
        float targetGazeX = 0.0f;
        float targetGazeY = 0.0f;
        if (hasValidLookTarget && !in.dead) {
            const float eyeYawDeg = rawTargetLookYaw - st.smoothLookYawDeg * 0.55f;
            const float eyeUpDeg = -rawTargetLookPitch + st.smoothLookPitchDeg * 0.55f;
            targetGazeX = std::clamp(eyeYawDeg / 22.0f, -1.0f, 1.0f);
            targetGazeY = std::clamp(eyeUpDeg / 16.0f, -1.0f, 1.0f);
        } else if (hasServerHeadAngles && !in.dead) {
            targetGazeX = std::clamp(serverHeadYawDeg * 0.35f / 22.0f, -0.75f, 0.75f);
            targetGazeY = std::clamp(-serverHeadPitchDeg * 0.35f / 16.0f, -0.65f, 0.65f);
        }
        st.eyeGaze.Step(dtSec_, targetGazeX, targetGazeY, in.dead);

        FacialMorphWeights tgt{};
        const float bias = st.eyeGaze.browBiasSign;
        if (in.dead) {
            tgt.blinkL = 0.90f;
            tgt.blinkR = 0.90f;
            tgt.jawWide = 0.10f;
        } else {
            tgt.blinkL = std::clamp(out.blinkWeight, 0.0f, 1.0f);
            tgt.blinkR = std::clamp(out.blinkWeight * (bias > 0.0f ? 0.97f : 1.0f), 0.0f, 1.0f);
            tgt.eyeLookL = std::max(0.0f, st.eyeGaze.smoothGazeX);
            tgt.eyeLookR = std::max(0.0f, -st.eyeGaze.smoothGazeX);
            tgt.eyeLookU = std::max(0.0f, st.eyeGaze.smoothGazeY);
            tgt.eyeLookD = std::max(0.0f, -st.eyeGaze.smoothGazeY);

            // Subtle eyelid follow when looking down.
            tgt.blinkL = std::max(tgt.blinkL, tgt.eyeLookD * 0.22f);
            tgt.blinkR = std::max(tgt.blinkR, tgt.eyeLookD * 0.22f);

            // Speech prosody gently lifts brows with natural per-actor asymmetry.
            if (in.facialViseme > 0 && in.facialVisemeWeight > 0.05f) {
                st.speechCadenceSec += dtSec_;
                const float pulse = 0.5f + 0.5f * std::sin(st.speechCadenceSec * 5.2f);
                tgt.browUp = std::clamp((0.14f + 0.20f * pulse) * in.facialVisemeWeight, 0.0f, 0.45f);
            }
            tgt.browUp = std::max(tgt.browUp, tgt.eyeLookU * 0.18f);

            // Contextual FacialEmotion -> 24 FACS targets (asymmetric L/R so faces never look mirrored).
            const float emoW = std::clamp(in.facialEmotionWeight, 0.0f, 1.0f);
            const auto emo = static_cast<dfo_anim::FacialEmotion>(
                std::clamp(in.facialEmotion, 0, static_cast<int>(dfo_anim::FacialEmotion::Count) - 1));
            const float asymL = (bias > 0.0f) ? 1.08f : 0.92f;
            const float asymR = (bias > 0.0f) ? 0.92f : 1.08f;
            switch (emo) {
            case dfo_anim::FacialEmotion::Angry:
                tgt.angry = emoW;
                tgt.browDownL = std::clamp(emoW * 0.72f * asymL, 0.0f, 1.0f);
                tgt.browDownR = std::clamp(emoW * 0.72f * asymR, 0.0f, 1.0f);
                tgt.frown = emoW * 0.45f;
                if (bias > 0.0f) {
                    tgt.sneerL = emoW * 0.30f;
                } else {
                    tgt.sneerR = emoW * 0.30f;
                }
                break;
            case dfo_anim::FacialEmotion::Focused:
                tgt.browDownL = std::clamp(emoW * 0.36f * asymL, 0.0f, 1.0f);
                tgt.browDownR = std::clamp(emoW * 0.36f * asymR, 0.0f, 1.0f);
                tgt.blinkL = std::max(tgt.blinkL, emoW * 0.10f);
                tgt.blinkR = std::max(tgt.blinkR, emoW * 0.10f);
                break;
            case dfo_anim::FacialEmotion::Surprised:
                tgt.surprise = emoW;
                tgt.browUp = std::max(tgt.browUp, emoW * 0.85f);
                tgt.jawWide = emoW * 0.45f;
                break;
            case dfo_anim::FacialEmotion::Pain:
                tgt.pain = emoW;
                tgt.browDownL = std::clamp(emoW * 0.58f * asymL, 0.0f, 1.0f);
                tgt.browDownR = std::clamp(emoW * 0.58f * asymR, 0.0f, 1.0f);
                tgt.frown = emoW * 0.52f;
                tgt.blinkL = std::max(tgt.blinkL, emoW * 0.48f);
                tgt.blinkR = std::max(tgt.blinkR, emoW * 0.48f);
                break;
            case dfo_anim::FacialEmotion::Smile:
                tgt.smile = emoW;
                tgt.blinkL = std::max(tgt.blinkL, emoW * 0.14f);
                tgt.blinkR = std::max(tgt.blinkR, emoW * 0.14f);
                tgt.browUp = std::max(tgt.browUp, emoW * 0.14f);
                break;
            case dfo_anim::FacialEmotion::Sad:
                tgt.frown = emoW * 0.65f;
                tgt.browUp = std::max(tgt.browUp, emoW * 0.45f);
                tgt.blinkL = std::max(tgt.blinkL, emoW * 0.18f);
                tgt.blinkR = std::max(tgt.blinkR, emoW * 0.18f);
                break;
            case dfo_anim::FacialEmotion::Fear:
                tgt.surprise = emoW * 0.70f;
                tgt.browUp = std::max(tgt.browUp, emoW * 0.80f);
                tgt.frown = emoW * 0.35f;
                tgt.jawWide = emoW * 0.35f;
                break;
            case dfo_anim::FacialEmotion::Disgust:
                tgt.browDownL = std::clamp(emoW * 0.68f * asymL, 0.0f, 1.0f);
                tgt.browDownR = std::clamp(emoW * 0.68f * asymR, 0.0f, 1.0f);
                tgt.frown = emoW * 0.55f;
                tgt.sneerL = std::clamp(emoW * 0.85f * asymL, 0.0f, 1.0f);
                tgt.sneerR = std::clamp(emoW * 0.65f * asymR, 0.0f, 1.0f);
                break;
            default:
                break;
            }

            // Automatic pain wince during additive hit-flinch.
            if (st.flinch.amplitude > 0.05f) {
                const float pw = std::clamp(st.flinch.amplitude * 0.85f, 0.0f, 1.0f);
                tgt.pain = std::max(tgt.pain, pw);
                tgt.browDownL = std::max(tgt.browDownL, pw * 0.60f * asymL);
                tgt.browDownR = std::max(tgt.browDownR, pw * 0.60f * asymR);
                tgt.blinkL = std::max(tgt.blinkL, pw * 0.55f);
                tgt.blinkR = std::max(tgt.blinkR, pw * 0.55f);
            }
        }

        const float fastA = firstSpawn ? 1.0f : ExpAlpha(dtSec_, 0.025f);
        const float exprA = firstSpawn ? 1.0f : ExpAlpha(dtSec_, 0.085f);
        auto damp = [](float& cur, float target, float a) { cur += (target - cur) * a; };
        damp(st.smoothFace.blinkL, tgt.blinkL, fastA);
        damp(st.smoothFace.blinkR, tgt.blinkR, fastA);
        damp(st.smoothFace.eyeLookL, tgt.eyeLookL, fastA);
        damp(st.smoothFace.eyeLookR, tgt.eyeLookR, fastA);
        damp(st.smoothFace.eyeLookU, tgt.eyeLookU, fastA);
        damp(st.smoothFace.eyeLookD, tgt.eyeLookD, fastA);
        damp(st.smoothFace.browUp, tgt.browUp, exprA);
        damp(st.smoothFace.browDownL, tgt.browDownL, exprA);
        damp(st.smoothFace.browDownR, tgt.browDownR, exprA);
        damp(st.smoothFace.smile, tgt.smile, exprA);
        damp(st.smoothFace.frown, tgt.frown, exprA);
        damp(st.smoothFace.sneerL, tgt.sneerL, exprA);
        damp(st.smoothFace.sneerR, tgt.sneerR, exprA);
        damp(st.smoothFace.angry, tgt.angry, exprA);
        damp(st.smoothFace.pain, tgt.pain, exprA);
        damp(st.smoothFace.surprise, tgt.surprise, exprA);
        damp(st.smoothFace.jawWide, tgt.jawWide, exprA);
        out.facialMorphs = st.smoothFace;
    }

    // 6. Compute world matrices, step cosmetic spring bones, and build skin matrices.
    dfo_anim::ComputeWorldMatrices(md.skeleton, st.scratchLocal, out.worldBones);
    if (st.springSolver.HasChains() && !in.isViewmodel) {
        float axisFlat[9];
        std::memcpy(axisFlat, in.axis, sizeof(axisFlat));
        st.springSolver.Step(md.skeleton, out.worldBones, dtSec_, in.origin, axisFlat, firstSpawn);
    }
    dfo_anim::ComputeSkinMatrices(md.skeleton, out.worldBones, out.skinMatrices);
    return true;
}

} // namespace df3::anim

// ---------------------------------------------------------------------------
// Global cgame entrypoints

namespace
{
df3::anim::AnimSystem gAnimSystem;
} // namespace

void CG_Anim_Init()
{
    gAnimSystem.Reset();
}

void CG_Anim_Shutdown()
{
    gAnimSystem.Reset();
}

void CG_Anim_BeginFrame(float dtSec, int64_t timeUs)
{
    gAnimSystem.BeginFrame(dtSec, timeUs);
}

void CG_Anim_TriggerHitFlinch(int stateKey, float intensity, float dirSign)
{
    gAnimSystem.TriggerHitFlinch(stateKey, intensity, dirSign);
}

void CG_Anim_TriggerViewmodelRecoil(float strength, bool altFire)
{
    gAnimSystem.TriggerViewmodelRecoil(strength, altFire);
}

bool CG_Anim_EvaluateEntity(const dfo_model::ModelDef& md,
                            const df3::anim::EntityAnimInput& in,
                            df3::anim::EntityAnimOutput& out)
{
    return gAnimSystem.EvaluateEntity(md, in, out);
}
