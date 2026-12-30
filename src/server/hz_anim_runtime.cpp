/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "src/server/hz_anim_core.h"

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

inline char LowerAsciiChar(char c)
{
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool StartsWithIcaseAscii(const char* hay, const char* prefix)
{
    if (!hay || !prefix) {
        return false;
    }
    while (*prefix) {
        if (LowerAsciiChar(*hay++) != LowerAsciiChar(*prefix++)) {
            return false;
        }
    }
    return true;
}

bool ContainsIcaseAscii(const char* hay, const char* needle)
{
    if (!hay || !needle) {
        return false;
    }
    if (!*needle) {
        return true;
    }
    for (const char* p = hay; *p; ++p) {
        const char* h = p;
        const char* n = needle;
        while (*h && *n && LowerAsciiChar(*h) == LowerAsciiChar(*n)) {
            ++h;
            ++n;
        }
        if (!*n) {
            return true;
        }
    }
    return false;
}

bool ContainsAnyIcaseAscii(const char* hay, std::initializer_list<const char*> needles)
{
    for (const char* n : needles) {
        if (ContainsIcaseAscii(hay, n)) {
            return true;
        }
    }
    return false;
}

bool IsOneShotClipName(const char* name)
{
    if (!name || !*name) {
        return false;
    }
    return StartsWithIcaseAscii(name, "death") || StartsWithIcaseAscii(name, "dead") ||
           StartsWithIcaseAscii(name, "pain") || StartsWithIcaseAscii(name, "raise") ||
           StartsWithIcaseAscii(name, "putaway") || StartsWithIcaseAscii(name, "reload") ||
           StartsWithIcaseAscii(name, "draw") || StartsWithIcaseAscii(name, "holster") ||
           StartsWithIcaseAscii(name, "land") || StartsWithIcaseAscii(name, "jump") ||
           StartsWithIcaseAscii(name, "twitch") || StartsWithIcaseAscii(name, "flinch") ||
           StartsWithIcaseAscii(name, "stun");
}

bool IsPainAnimName(const char* name)
{
    return StartsWithIcaseAscii(name, "pain") || StartsWithIcaseAscii(name, "flinch") ||
           StartsWithIcaseAscii(name, "hit");
}

bool IsIdleAnimName(const char* name)
{
    if (!name || !*name || StartsWithIcaseAscii(name, "death") || StartsWithIcaseAscii(name, "dead")) {
        return false;
    }
    return ContainsAnyIcaseAscii(name, { "idle", "stand", "calm", "wait", "breathe", "talk", "alert" });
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

float VecDot3(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void VecCross3(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

float VecLen3(const float v[3])
{
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

bool VecNorm3(float v[3])
{
    const float len = VecLen3(v);
    if (len > 1e-6f) {
        const float inv = 1.0f / len;
        v[0] *= inv;
        v[1] *= inv;
        v[2] *= inv;
        return true;
    }
    return false;
}

void RotateVecByQuat(const float q[4], const float v[3], float out[3])
{
    const float qv[3] = { q[0], q[1], q[2] };
    float t[3], c[3];
    VecCross3(qv, v, t);
    t[0] *= 2.0f;
    t[1] *= 2.0f;
    t[2] *= 2.0f;
    VecCross3(qv, t, c);
    out[0] = v[0] + q[3] * t[0] + c[0];
    out[1] = v[1] + q[3] * t[1] + c[1];
    out[2] = v[2] + q[3] * t[2] + c[2];
}

void AxisAngleQuat(const float axis[3], float angleRad, float out[4])
{
    const float half = angleRad * 0.5f;
    const float s = std::sin(half);
    out[0] = axis[0] * s;
    out[1] = axis[1] * s;
    out[2] = axis[2] * s;
    out[3] = std::cos(half);
    NormQuat(out);
}

void ShortestArcQuat(const float fromUnit[3], const float toUnit[3], float out[4])
{
    const float dot = std::clamp(VecDot3(fromUnit, toUnit), -1.0f, 1.0f);
    if (dot > 0.99999f) {
        out[0] = out[1] = out[2] = 0.0f;
        out[3] = 1.0f;
        return;
    }
    if (dot < -0.99999f) {
        float ortho[3] = { 0.0f, 1.0f, 0.0f };
        if (std::fabs(fromUnit[1]) > 0.9f) {
            ortho[0] = 1.0f;
            ortho[1] = 0.0f;
        }
        float axis[3];
        VecCross3(fromUnit, ortho, axis);
        if (!VecNorm3(axis)) {
            axis[0] = 0.0f;
            axis[1] = 1.0f;
            axis[2] = 0.0f;
        }
        AxisAngleQuat(axis, kPi, out);
        return;
    }
    float axis[3];
    VecCross3(fromUnit, toUnit, axis);
    out[0] = axis[0];
    out[1] = axis[1];
    out[2] = axis[2];
    out[3] = 1.0f + dot;
    NormQuat(out);
}

void SlerpQuat(const float a[4], const float b[4], float t, float out[4])
{
    const float u = std::clamp(t, 0.0f, 1.0f);
    float b2[4] = { b[0], b[1], b[2], b[3] };
    float dot = a[0] * b2[0] + a[1] * b2[1] + a[2] * b2[2] + a[3] * b2[3];
    if (dot < 0.0f) {
        dot = -dot;
        for (int i = 0; i < 4; ++i) {
            b2[i] = -b2[i];
        }
    }
    if (dot > 0.9995f) {
        for (int i = 0; i < 4; ++i) {
            out[i] = a[i] + (b2[i] - a[i]) * u;
        }
        NormQuat(out);
        return;
    }
    const float theta0 = std::acos(std::clamp(dot, -1.0f, 1.0f));
    const float sin0 = std::sin(theta0);
    const float s0 = std::sin((1.0f - u) * theta0) / sin0;
    const float s1 = std::sin(u * theta0) / sin0;
    for (int i = 0; i < 4; ++i) {
        out[i] = a[i] * s0 + b2[i] * s1;
    }
    NormQuat(out);
}

bool IsBoneAncestor(const dfo_anim::Skeleton& skel, int ancestor, int desc)
{
    if (ancestor < 0 || desc < 0 || ancestor == desc) {
        return false;
    }
    int cur = desc;
    for (int hop = 0; hop < 32 && cur >= 0 && static_cast<size_t>(cur) < skel.nodes.size(); ++hop) {
        const int par = skel.nodes[static_cast<size_t>(cur)].parent;
        if (par == ancestor) {
            return true;
        }
        cur = par;
    }
    return false;
}

void RecomputeWorldQuats(const dfo_anim::Skeleton& skel,
                         const std::vector<dfo_anim::BonePose>& localPoses,
                         std::vector<float>& outWorldQuats);

void ApplyModelQuatDeltaToBone(const dfo_anim::Skeleton& skel,
                               int boneIdx,
                               const float qDeltaModel[4],
                               std::vector<dfo_anim::BonePose>& localPoses,
                               std::vector<float>& worldQuats)
{
    if (boneIdx < 0 || static_cast<size_t>(boneIdx) >= localPoses.size()) {
        return;
    }
    const int par = skel.nodes[static_cast<size_t>(boneIdx)].parent;
    const float identity[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    const float* qParent =
        (par >= 0 && static_cast<size_t>(par) < skel.nodes.size()) ? &worldQuats[static_cast<size_t>(par) * 4u]
                                                                    : identity;
    float qCurWorld[4], qNewWorld[4], qParentInv[4];
    MulQuat(qParent, localPoses[static_cast<size_t>(boneIdx)].q, qCurWorld);
    MulQuat(qDeltaModel, qCurWorld, qNewWorld);
    ConjQuat(qParent, qParentInv);
    MulQuat(qParentInv, qNewWorld, localPoses[static_cast<size_t>(boneIdx)].q);
    RecomputeWorldQuats(skel, localPoses, worldQuats);
}

void SetBoneModelWorldQuat(const dfo_anim::Skeleton& skel,
                           int boneIdx,
                           const float qTargetWorld[4],
                           std::vector<dfo_anim::BonePose>& localPoses,
                           std::vector<float>& worldQuats)
{
    if (boneIdx < 0 || static_cast<size_t>(boneIdx) >= localPoses.size()) {
        return;
    }
    const int par = skel.nodes[static_cast<size_t>(boneIdx)].parent;
    const float identity[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    const float* qParent =
        (par >= 0 && static_cast<size_t>(par) < skel.nodes.size()) ? &worldQuats[static_cast<size_t>(par) * 4u]
                                                                    : identity;
    float qParentInv[4];
    ConjQuat(qParent, qParentInv);
    MulQuat(qParentInv, qTargetWorld, localPoses[static_cast<size_t>(boneIdx)].q);
    RecomputeWorldQuats(skel, localPoses, worldQuats);
}

void ClampFloorNormalModel(const float inNormal[3], float maxTiltDeg, float outNormal[3])
{
    outNormal[0] = std::isfinite(inNormal[0]) ? inNormal[0] : 0.0f;
    outNormal[1] = std::isfinite(inNormal[1]) ? inNormal[1] : 0.0f;
    outNormal[2] = std::isfinite(inNormal[2]) ? inNormal[2] : 1.0f;
    if (!VecNorm3(outNormal) || outNormal[2] <= 0.1f) {
        outNormal[0] = 0.0f;
        outNormal[1] = 0.0f;
        outNormal[2] = 1.0f;
        return;
    }
    const float maxRad = maxTiltDeg * kDegToRad;
    const float cosMax = std::cos(maxRad);
    if (outNormal[2] >= cosMax) {
        return;
    }
    const float horizLen = std::hypot(outNormal[0], outNormal[1]);
    if (horizLen < 1e-5f) {
        outNormal[0] = 0.0f;
        outNormal[1] = 0.0f;
        outNormal[2] = 1.0f;
        return;
    }
    const float sinMax = std::sin(maxRad);
    outNormal[0] = (outNormal[0] / horizLen) * sinMax;
    outNormal[1] = (outNormal[1] / horizLen) * sinMax;
    outNormal[2] = cosMax;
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
    const char* aliasStr = animDef.alias.c_str();

    bool loop = true;
    if (animDef.clip && animDef.clip->IsLooping()) {
        loop = true;
    } else if (explicitFrame || IsOneShotClipName(aliasStr)) {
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

            if (IsPainAnimName(aliasStr)) {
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
            std::vector<const DfoMarker*> markers;
            std::vector<const dfo_df3::ClipNote*> notes;
            dfo_anim::CollectEvents(clip, tr.prevEventTimeSec, evalT, wrapped, markers, notes);
            for (const DfoMarker* m : markers) {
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

void BlinkState::TriggerImmediate()
{
    if (!blinking) {
        blinking = true;
        blinkElapsedSec = 0.0f;
        timerSec = 0.0f;
    }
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
    forearm[0] = FindFirstBone(skel, { "Bip01 L Forearm", "LeftForeArm", "mixamorig:LeftForeArm", "lradius" });
    forearm[1] = FindFirstBone(skel, { "Bip01 R Forearm", "RightForeArm", "mixamorig:RightForeArm", "rradius" });
    hand[0] = FindFirstBone(skel, { "Bip01 L Hand", "LeftHand", "mixamorig:LeftHand", "lhand" });
    hand[1] = FindFirstBone(skel, { "Bip01 R Hand", "RightHand", "mixamorig:RightHand", "rhand" });
    hasArmIkRig[0] = (upperArmL >= 0 && forearm[0] >= 0 && hand[0] >= 0 &&
                      IsBoneAncestor(skel, upperArmL, forearm[0]) && IsBoneAncestor(skel, forearm[0], hand[0]));
    hasArmIkRig[1] = (upperArmR >= 0 && forearm[1] >= 0 && hand[1] >= 0 &&
                      IsBoneAncestor(skel, upperArmR, forearm[1]) && IsBoneAncestor(skel, forearm[1], hand[1]));
    thigh[0] = FindFirstBone(skel, { "Bip01 L Thigh", "LeftUpLeg", "mixamorig:LeftUpLeg", "lfemuryz", "lfemur" });
    thigh[1] = FindFirstBone(skel, { "Bip01 R Thigh", "RightUpLeg", "mixamorig:RightUpLeg", "rfemuryz", "rfemur" });
    calf[0] = FindFirstBone(skel, { "Bip01 L Calf", "LeftLeg", "mixamorig:LeftLeg", "ltibia" });
    calf[1] = FindFirstBone(skel, { "Bip01 R Calf", "RightLeg", "mixamorig:RightLeg", "rtibia" });
    foot[0] = FindFirstBone(skel, { "Bip01 L Foot", "LeftFoot", "mixamorig:LeftFoot", "ltalus", "ltarsal" });
    foot[1] = FindFirstBone(skel, { "Bip01 R Foot", "RightFoot", "mixamorig:RightFoot", "rtalus", "rtarsal" });
    toe[0] = FindFirstBone(skel, { "Bip01 L Toe0", "LeftToeBase", "mixamorig:LeftToeBase", "ltoe" });
    toe[1] = FindFirstBone(skel, { "Bip01 R Toe0", "RightToeBase", "mixamorig:RightToeBase", "rtoe" });

    hasFootIkRig = (pelvis >= 0 &&
                    thigh[0] >= 0 && calf[0] >= 0 && foot[0] >= 0 &&
                    thigh[1] >= 0 && calf[1] >= 0 && foot[1] >= 0 &&
                    IsBoneAncestor(skel, thigh[0], calf[0]) && IsBoneAncestor(skel, calf[0], foot[0]) &&
                    IsBoneAncestor(skel, thigh[1], calf[1]) && IsBoneAncestor(skel, calf[1], foot[1]));

    footRestZ[0] = footRestZ[1] = 4.0f;
    footRestXY[0][0] = 0.0f;
    footRestXY[0][1] = 5.0f;
    footRestXY[1][0] = 0.0f;
    footRestXY[1][1] = -5.0f;
    if (hasFootIkRig) {
        std::vector<dfo_anim::BonePose> restLocal;
        std::vector<dfo_anim::Mat3x4> restWorld;
        dfo_anim::FillRestPose(skel, restLocal);
        dfo_anim::ComputeWorldMatrices(skel, restLocal, restWorld);
        for (int s = 0; s < 2; ++s) {
            const dfo_anim::Mat3x4& fm = restWorld[static_cast<size_t>(foot[s])];
            footRestXY[s][0] = fm.m[3];
            footRestXY[s][1] = fm.m[7];
            footRestZ[s] = std::clamp(fm.m[11], -4.0f, 18.0f);
        }
    }

    rootBones.clear();
    for (size_t i = 0; i < skel.nodes.size(); ++i) {
        if (skel.nodes[i].parent < 0) {
            rootBones.push_back(static_cast<int>(i));
        }
    }
}

void FootIkState::Reset()
{
    smoothPelvisDropZ = 0.0f;
    smoothFootOffsetZ[0] = smoothFootOffsetZ[1] = 0.0f;
    smoothNormal[0][0] = smoothNormal[0][1] = 0.0f;
    smoothNormal[0][2] = 1.0f;
    smoothNormal[1][0] = smoothNormal[1][1] = 0.0f;
    smoothNormal[1][2] = 1.0f;
    lastFootModelXY[0][0] = 0.0f;
    lastFootModelXY[0][1] = 5.0f;
    lastFootModelXY[1][0] = 0.0f;
    lastFootModelXY[1][1] = -5.0f;
    hasLastFootXY = false;
}

bool SolveTwoBoneFootIK(const dfo_anim::Skeleton& skel,
                        const RigBoneCache& bones,
                        const FootIkInput& in,
                        FootIkState& st,
                        float dtSec,
                        bool firstSpawn,
                        std::vector<dfo_anim::BonePose>& localPoses)
{
    if (!bones.hasFootIkRig || localPoses.size() != skel.nodes.size()) {
        return false;
    }

    constexpr float kMaxOffsetZ = 18.0f;
    constexpr float kMaxTiltDeg = 35.0f;
    constexpr float kLiftLo = 2.5f;
    constexpr float kLiftHi = 14.0f;

    std::vector<dfo_anim::Mat3x4> modelBones;
    dfo_anim::ComputeWorldMatrices(skel, localPoses, modelBones);

    std::vector<float> worldQuats;
    RecomputeWorldQuats(skel, localPoses, worldQuats);

    float animFootQuat[2][4];
    float stanceW[2] = { 0.0f, 0.0f };
    float targetOffsetZ[2] = { 0.0f, 0.0f };
    float targetNormal[2][3] = { { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f } };

    for (int s = 0; s < 2; ++s) {
        const size_t fi = static_cast<size_t>(bones.foot[s]);
        std::memcpy(animFootQuat[s], &worldQuats[fi * 4u], sizeof(float) * 4u);
        st.lastFootModelXY[s][0] = modelBones[fi].m[3];
        st.lastFootModelXY[s][1] = modelBones[fi].m[7];

        const float lift = modelBones[fi].m[11] - bones.footRestZ[s];
        const float u = std::clamp((lift - kLiftLo) / (kLiftHi - kLiftLo), 0.0f, 1.0f);
        stanceW[s] = 1.0f - (u * u * (3.0f - 2.0f * u));

        if (in.enabled && in.hasGround[s] && std::isfinite(in.groundOffsetZ[s])) {
            const float clampedZ = std::clamp(in.groundOffsetZ[s], -kMaxOffsetZ, kMaxOffsetZ);
            targetOffsetZ[s] = clampedZ * stanceW[s];

            float clampedN[3];
            ClampFloorNormalModel(in.groundNormalModel[s], kMaxTiltDeg, clampedN);
            targetNormal[s][0] = clampedN[0] * stanceW[s];
            targetNormal[s][1] = clampedN[1] * stanceW[s];
            targetNormal[s][2] = 1.0f + (clampedN[2] - 1.0f) * stanceW[s];
            if (!VecNorm3(targetNormal[s])) {
                targetNormal[s][0] = 0.0f;
                targetNormal[s][1] = 0.0f;
                targetNormal[s][2] = 1.0f;
            }
        }
    }
    st.hasLastFootXY = true;

    const float footAlpha = firstSpawn ? 1.0f : ExpAlpha(dtSec, 0.055f);
    const float pelvisAlpha = firstSpawn ? 1.0f : ExpAlpha(dtSec, 0.060f);
    for (int s = 0; s < 2; ++s) {
        st.smoothFootOffsetZ[s] += (targetOffsetZ[s] - st.smoothFootOffsetZ[s]) * footAlpha;
        for (int k = 0; k < 3; ++k) {
            st.smoothNormal[s][k] += (targetNormal[s][k] - st.smoothNormal[s][k]) * footAlpha;
        }
        if (!VecNorm3(st.smoothNormal[s])) {
            st.smoothNormal[s][0] = 0.0f;
            st.smoothNormal[s][1] = 0.0f;
            st.smoothNormal[s][2] = 1.0f;
        }
    }

    const float targetPelvisDrop =
        std::clamp(std::min(0.0f, std::min(st.smoothFootOffsetZ[0], st.smoothFootOffsetZ[1])), -kMaxOffsetZ, 0.0f);
    st.smoothPelvisDropZ += (targetPelvisDrop - st.smoothPelvisDropZ) * pelvisAlpha;

    const bool anyActive =
        std::fabs(st.smoothPelvisDropZ) > 0.02f ||
        std::fabs(st.smoothFootOffsetZ[0]) > 0.02f ||
        std::fabs(st.smoothFootOffsetZ[1]) > 0.02f ||
        st.smoothNormal[0][2] < 0.9998f ||
        st.smoothNormal[1][2] < 0.9998f;
    if (!anyActive) {
        return false;
    }

    // 1. Apply pelvis drop vertically in model space (mapped cleanly into pelvis parent space).
    if (std::fabs(st.smoothPelvisDropZ) > 1e-4f) {
        const size_t pi = static_cast<size_t>(bones.pelvis);
        const int par = skel.nodes[pi].parent;
        if (par >= 0 && static_cast<size_t>(par) < modelBones.size()) {
            const dfo_anim::Mat3x4& pm = modelBones[static_cast<size_t>(par)];
            const float s2 = pm.m[8] * pm.m[8] + pm.m[9] * pm.m[9] + pm.m[10] * pm.m[10];
            if (s2 > 1e-6f) {
                const float invS2 = st.smoothPelvisDropZ / s2;
                localPoses[pi].t[0] += pm.m[8] * invS2;
                localPoses[pi].t[1] += pm.m[9] * invS2;
                localPoses[pi].t[2] += pm.m[10] * invS2;
            }
        } else {
            localPoses[pi].t[2] += st.smoothPelvisDropZ;
        }
        dfo_anim::ComputeWorldMatrices(skel, localPoses, modelBones);
    }

    // 2. Analytic 2-bone Law-of-Cosines solve for each leg + floor-normal ankle tilt.
    for (int s = 0; s < 2; ++s) {
        const int hipIdx = bones.thigh[s];
        const int kneeIdx = bones.calf[s];
        const int footIdx = bones.foot[s];
        const float deltaZ = st.smoothFootOffsetZ[s] - st.smoothPelvisDropZ;

        if (std::fabs(deltaZ) > 0.02f) {
            const float H[3] = {
                modelBones[static_cast<size_t>(hipIdx)].m[3],
                modelBones[static_cast<size_t>(hipIdx)].m[7],
                modelBones[static_cast<size_t>(hipIdx)].m[11],
            };
            const float K[3] = {
                modelBones[static_cast<size_t>(kneeIdx)].m[3],
                modelBones[static_cast<size_t>(kneeIdx)].m[7],
                modelBones[static_cast<size_t>(kneeIdx)].m[11],
            };
            const float A[3] = {
                modelBones[static_cast<size_t>(footIdx)].m[3],
                modelBones[static_cast<size_t>(footIdx)].m[7],
                modelBones[static_cast<size_t>(footIdx)].m[11],
            };

            const float u[3] = { K[0] - H[0], K[1] - H[1], K[2] - H[2] };
            const float v[3] = { A[0] - K[0], A[1] - K[1], A[2] - K[2] };
            const float l1 = VecLen3(u);
            const float l2 = VecLen3(v);
            if (l1 > 1.0f && l2 > 1.0f) {
                const float T[3] = { A[0], A[1], A[2] + deltaZ };
                float dVec[3] = { T[0] - H[0], T[1] - H[1], T[2] - H[2] };
                float d = VecLen3(dVec);
                const float minD = std::fabs(l1 - l2) + 0.5f;
                const float maxD = (l1 + l2) * 0.995f;
                if (d > 1e-4f) {
                    const float clampedD = std::clamp(d, minD, maxD);
                    const float targetDir[3] = { dVec[0] / d, dVec[1] / d, dVec[2] / d };
                    d = clampedD;

                    const float uUnit[3] = { u[0] / l1, u[1] / l1, u[2] / l1 };
                    const float vUnit[3] = { v[0] / l2, v[1] / l2, v[2] / l2 };
                    const float curBend = std::acos(std::clamp(VecDot3(uUnit, vUnit), -1.0f, 1.0f));
                    const float cosInt = std::clamp((l1 * l1 + l2 * l2 - d * d) / (2.0f * l1 * l2), -1.0f, 1.0f);
                    const float desiredBend = kPi - std::acos(cosInt);

                    float bendAxis[3];
                    VecCross3(uUnit, vUnit, bendAxis);
                    if (VecLen3(bendAxis) < 0.02f) {
                        bendAxis[0] = 0.0f;
                        bendAxis[1] = 1.0f;
                        bendAxis[2] = 0.0f;
                    } else {
                        VecNorm3(bendAxis);
                    }

                    float qKnee[4];
                    AxisAngleQuat(bendAxis, desiredBend - curBend, qKnee);

                    float vRot[3];
                    RotateVecByQuat(qKnee, v, vRot);
                    float aMid[3] = { u[0] + vRot[0], u[1] + vRot[1], u[2] + vRot[2] };
                    if (VecNorm3(aMid)) {
                        float qHip[4];
                        ShortestArcQuat(aMid, targetDir, qHip);
                        ApplyModelQuatDeltaToBone(skel, kneeIdx, qKnee, localPoses, worldQuats);
                        ApplyModelQuatDeltaToBone(skel, hipIdx, qHip, localPoses, worldQuats);
                    }
                }
            }
        }

        // Align planted foot sole to the floor normal (and cancel shin bend tilt on flat steps).
        if (stanceW[s] > 0.01f) {
            const float up[3] = { 0.0f, 0.0f, 1.0f };
            float qTilt[4];
            ShortestArcQuat(up, st.smoothNormal[s], qTilt);
            float qFootTarget[4];
            MulQuat(qTilt, animFootQuat[s], qFootTarget);

            const float* qFootInherited = &worldQuats[static_cast<size_t>(footIdx) * 4u];
            float qFootFinal[4];
            SlerpQuat(qFootInherited, qFootTarget, stanceW[s], qFootFinal);
            SetBoneModelWorldQuat(skel, footIdx, qFootFinal, localPoses, worldQuats);
        }
    }

    return true;
}

void ArmIkState::Reset()
{
    smoothWeight[0] = smoothWeight[1] = 0.0f;
    tapTimerSec = 0.0f;
    lastTapCycle = -1;
}

void ApplyActingPoseLayer(const dfo_anim::Skeleton& skel,
                          const RigBoneCache& bones,
                          int actingPose,
                          float actingTimeSec,
                          float voiceEnergy,
                          const dfo_model::BoneOverride* overrides,
                          int numOverrides,
                          std::vector<dfo_anim::BonePose>& localPoses,
                          std::vector<float>& worldQuats)
{
    if (actingPose <= 0 || localPoses.size() != skel.nodes.size()) {
        return;
    }
    auto applySafe = [&](int bi, float p, float y, float r) {
        if (bi >= 0 && !HasActiveServerOverride(overrides, numOverrides, bi)) {
            ApplyModelDeltaToBone(skel, bi, p, y, r, localPoses, worldQuats);
        }
    };
    const float t = std::isfinite(actingTimeSec) ? actingTimeSec : 0.0f;
    const float ve = std::clamp(std::isfinite(voiceEnergy) ? voiceEnergy : 0.0f, 0.0f, 1.0f);

    switch (actingPose) {
    case 1: { // ConsoleWork: subtle forward lean + arms raised over inclined LCARS panel.
        const float sway = std::sin(t * 1.1f) * 2.5f;
        applySafe(bones.spine[1], 5.0f, sway * 0.4f, 0.0f);
        applySafe(bones.spine[2], 7.0f, sway * 0.6f, 0.0f);
        applySafe(bones.upperArmL, -22.0f, 10.0f, -8.0f);
        applySafe(bones.upperArmR, -24.0f, -10.0f, 8.0f);
        applySafe(bones.forearm[0], -28.0f, 12.0f, 0.0f);
        applySafe(bones.forearm[1], -30.0f, -12.0f, 0.0f);
        break;
    }
    case 2: { // PaddHold: left hand holds PADD at chest height, right hand poised to tap.
        const float nod = std::sin(t * 0.85f) * 2.0f;
        applySafe(bones.spine[2], 3.5f, 0.0f, 0.0f);
        applySafe(bones.neck, 6.0f + nod, 0.0f, 0.0f);
        applySafe(bones.upperArmL, -26.0f, 18.0f, -12.0f);
        applySafe(bones.forearm[0], -42.0f, 22.0f, 14.0f);
        applySafe(bones.upperArmR, -16.0f, -12.0f, 6.0f);
        applySafe(bones.forearm[1], -28.0f, -18.0f, 0.0f);
        break;
    }
    case 3: { // AtEase: Starfleet parade rest / relaxed shoulders.
        applySafe(bones.spine[2], -2.5f, 0.0f, 0.0f);
        applySafe(bones.clavicleL, -3.0f, -4.0f, 0.0f);
        applySafe(bones.clavicleR, -3.0f, 4.0f, 0.0f);
        applySafe(bones.upperArmL, 12.0f, -10.0f, -6.0f);
        applySafe(bones.upperArmR, 12.0f, 10.0f, 6.0f);
        applySafe(bones.forearm[0], -18.0f, -16.0f, 0.0f);
        applySafe(bones.forearm[1], -18.0f, 16.0f, 0.0f);
        break;
    }
    case 4: { // ArmsCrossed: squared shoulders, forearms folded across chest.
        applySafe(bones.spine[2], -1.5f, 0.0f, 0.0f);
        applySafe(bones.upperArmL, -18.0f, 26.0f, -16.0f);
        applySafe(bones.upperArmR, -18.0f, -26.0f, 16.0f);
        applySafe(bones.forearm[0], -34.0f, 42.0f, 10.0f);
        applySafe(bones.forearm[1], -34.0f, -42.0f, -10.0f);
        break;
    }
    case 5: { // TricorderScan: left hand steady tricorder, slow scanning yaw.
        const float scanYaw = std::sin(t * 0.95f) * 14.0f;
        applySafe(bones.spine[1], 2.0f, scanYaw * 0.35f, 0.0f);
        applySafe(bones.spine[2], 3.0f, scanYaw * 0.65f, 0.0f);
        applySafe(bones.upperArmL, -30.0f, 16.0f, -8.0f);
        applySafe(bones.forearm[0], -44.0f, 18.0f, 10.0f);
        applySafe(bones.upperArmR, -20.0f, -14.0f, 6.0f);
        applySafe(bones.forearm[1], -32.0f, -18.0f, 0.0f);
        break;
    }
    case 6: { // BriefingGesture: voice-energy driven conversational open-hand gesturing.
        const float g = 0.25f + 0.75f * ve;
        const float waveA = std::sin(t * 2.8f) * g;
        const float waveB = std::cos(t * 2.1f) * g;
        applySafe(bones.spine[2], 2.0f * g, waveA * 4.0f, 0.0f);
        applySafe(bones.upperArmR, -20.0f * g - waveA * 8.0f, -12.0f * g, 6.0f * g);
        applySafe(bones.forearm[1], -32.0f * g - waveB * 12.0f, -14.0f * g, 0.0f);
        applySafe(bones.upperArmL, -10.0f * g + waveB * 5.0f, 8.0f * g, -4.0f * g);
        applySafe(bones.forearm[0], -18.0f * g, 10.0f * g, 0.0f);
        break;
    }
    default:
        break;
    }
}

bool SolveTwoBoneArmIK(const dfo_anim::Skeleton& skel,
                       const RigBoneCache& bones,
                       const ArmIkInput& in,
                       ArmIkState& st,
                       float dtSec,
                       bool firstSpawn,
                       std::vector<dfo_anim::BonePose>& localPoses,
                       bool* outTapFired)
{
    if (outTapFired) {
        *outTapFired = false;
    }
    if (localPoses.size() != skel.nodes.size()) {
        return false;
    }

    const float blendA = firstSpawn ? 1.0f : ExpAlpha(dtSec, 0.08f);
    const float wTarget = (in.enabled && std::isfinite(in.weight)) ? std::clamp(in.weight, 0.0f, 1.0f) : 0.0f;
    for (int s = 0; s < 2; ++s) {
        const bool sideWanted = in.enabled && bones.hasArmIkRig[s] && (in.side == s || in.side == 2);
        const float tgt = sideWanted ? wTarget : 0.0f;
        st.smoothWeight[s] += (tgt - st.smoothWeight[s]) * blendA;
        if (st.smoothWeight[s] < 1e-3f) {
            st.smoothWeight[s] = 0.0f;
        }
    }
    if (st.smoothWeight[0] <= 0.0f && st.smoothWeight[1] <= 0.0f) {
        return false;
    }

    if (std::isfinite(dtSec) && dtSec > 0.0f) {
        st.tapTimerSec += dtSec;
    }

    float panelN[3] = { in.targetModelNormal[0], in.targetModelNormal[1], in.targetModelNormal[2] };
    if (!VecNorm3(panelN)) {
        panelN[0] = 0.0f;
        panelN[1] = 0.0f;
        panelN[2] = 1.0f;
    }
    // Build orthonormal tangent basis across the inclined LCARS panel for finger patrol.
    float refAxis[3] = { 0.0f, 1.0f, 0.0f };
    if (std::fabs(VecDot3(panelN, refAxis)) > 0.9f) {
        refAxis[0] = 1.0f;
        refAxis[1] = 0.0f;
        refAxis[2] = 0.0f;
    }
    float tanU[3], tanV[3];
    VecCross3(refAxis, panelN, tanU);
    VecNorm3(tanU);
    VecCross3(panelN, tanU, tanV);
    VecNorm3(tanV);

    const float tapHz = (std::isfinite(in.tapRateHz) && in.tapRateHz > 0.05f) ? std::clamp(in.tapRateHz, 0.2f, 6.0f) : 0.0f;
    const float tapPhase = (tapHz > 0.0f) ? (st.tapTimerSec * tapHz * 2.0f * kPi) : 0.0f;
    if (tapHz > 0.0f) {
        const int curCycle = static_cast<int>(std::floor(st.tapTimerSec * tapHz));
        if (st.lastTapCycle >= 0 && curCycle > st.lastTapCycle && outTapFired) {
            *outTapFired = true;
        }
        st.lastTapCycle = curCycle;
    }

    std::vector<dfo_anim::Mat3x4> modelBones;
    dfo_anim::ComputeWorldMatrices(skel, localPoses, modelBones);
    std::vector<float> worldQuats;
    RecomputeWorldQuats(skel, localPoses, worldQuats);

    bool solvedAny = false;
    for (int s = 0; s < 2; ++s) {
        const float w = st.smoothWeight[s];
        if (w <= 1e-3f || !bones.hasArmIkRig[s]) {
            continue;
        }
        const int shIdx = (s == 0) ? bones.upperArmL : bones.upperArmR;
        const int elIdx = bones.forearm[s];
        const int wrIdx = bones.hand[s];

        const float S[3] = {
            modelBones[static_cast<size_t>(shIdx)].m[3],
            modelBones[static_cast<size_t>(shIdx)].m[7],
            modelBones[static_cast<size_t>(shIdx)].m[11],
        };
        const float E[3] = {
            modelBones[static_cast<size_t>(elIdx)].m[3],
            modelBones[static_cast<size_t>(elIdx)].m[7],
            modelBones[static_cast<size_t>(elIdx)].m[11],
        };
        const float W[3] = {
            modelBones[static_cast<size_t>(wrIdx)].m[3],
            modelBones[static_cast<size_t>(wrIdx)].m[7],
            modelBones[static_cast<size_t>(wrIdx)].m[11],
        };

        const float u[3] = { E[0] - S[0], E[1] - S[1], E[2] - S[2] };
        const float v[3] = { W[0] - E[0], W[1] - E[1], W[2] - E[2] };
        const float l1 = VecLen3(u);
        const float l2 = VecLen3(v);
        if (l1 <= 1.0f || l2 <= 1.0f) {
            continue;
        }

        // Offset target slightly per hand and apply procedural LCARS tap oscillation.
        const float sideSign = (s == 0) ? 1.0f : -1.0f;
        const float phaseOff = (s == 0) ? 0.0f : kPi;
        const float tapLift = (tapHz > 0.0f) ? (std::max(0.0f, std::sin(tapPhase + phaseOff)) * 2.2f) : 0.0f;
        const float patrolU = (tapHz > 0.0f) ? (std::sin(st.tapTimerSec * 0.7f + phaseOff) * 3.8f) : 0.0f;
        const float patrolV = (in.side == 2)
            ? (sideSign * 5.5f)
            : ((tapHz > 0.0f) ? (std::cos(st.tapTimerSec * 0.5f) * 2.4f) : 0.0f);

        float T[3];
        for (int k = 0; k < 3; ++k) {
            const float rawT = in.targetModelPos[k] + tanU[k] * patrolU + tanV[k] * patrolV + panelN[k] * tapLift;
            T[k] = W[k] + (rawT - W[k]) * w;
        }

        float dVec[3] = { T[0] - S[0], T[1] - S[1], T[2] - S[2] };
        float d = VecLen3(dVec);
        if (d < 1e-4f) {
            continue;
        }
        const float minD = std::fabs(l1 - l2) + 0.5f;
        const float maxD = (l1 + l2) * 0.992f;
        const float targetDir[3] = { dVec[0] / d, dVec[1] / d, dVec[2] / d };
        d = std::clamp(d, minD, maxD);

        const float uUnit[3] = { u[0] / l1, u[1] / l1, u[2] / l1 };
        const float vUnit[3] = { v[0] / l2, v[1] / l2, v[2] / l2 };
        const float curBend = std::acos(std::clamp(VecDot3(uUnit, vUnit), -1.0f, 1.0f));
        const float cosInt = std::clamp((l1 * l1 + l2 * l2 - d * d) / (2.0f * l1 * l2), -1.0f, 1.0f);
        const float desiredBend = kPi - std::acos(cosInt);

        // Outward & downward natural elbow pole so elbows never invert upward through chest.
        float bendAxis[3];
        VecCross3(uUnit, vUnit, bendAxis);
        if (VecLen3(bendAxis) < 0.04f) {
            const float pole[3] = { -0.25f, sideSign * 0.65f, -0.72f };
            VecCross3(targetDir, pole, bendAxis);
            if (!VecNorm3(bendAxis)) {
                bendAxis[0] = 0.0f;
                bendAxis[1] = sideSign;
                bendAxis[2] = 0.0f;
            }
        } else {
            VecNorm3(bendAxis);
        }

        float qElbow[4];
        AxisAngleQuat(bendAxis, desiredBend - curBend, qElbow);

        float vRot[3];
        RotateVecByQuat(qElbow, v, vRot);
        float aMid[3] = { u[0] + vRot[0], u[1] + vRot[1], u[2] + vRot[2] };
        if (VecNorm3(aMid)) {
            float qShoulder[4];
            ShortestArcQuat(aMid, targetDir, qShoulder);
            ApplyModelQuatDeltaToBone(skel, elIdx, qElbow, localPoses, worldQuats);
            ApplyModelQuatDeltaToBone(skel, shIdx, qShoulder, localPoses, worldQuats);

            // Subtle wrist alignment toward the inclined LCARS panel surface normal.
            const float palmUp[3] = { 0.0f, 0.0f, 1.0f };
            float qPanel[4];
            ShortestArcQuat(palmUp, panelN, qPanel);
            const float* qCurHand = &worldQuats[static_cast<size_t>(wrIdx) * 4u];
            float qHandTarget[4], qHandFinal[4];
            MulQuat(qPanel, qCurHand, qHandTarget);
            SlerpQuat(qCurHand, qHandTarget, 0.45f * w, qHandFinal);
            SetBoneModelWorldQuat(skel, wrIdx, qHandFinal, localPoses, worldQuats);
            solvedAny = true;
        }
    }
    return solvedAny;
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

bool AnimSystem::GetFootProbeXY(int stateKey, const dfo_model::ModelDef& md, float outModelXY[2][2]) const
{
    auto it = entities_.find(stateKey);
    if (it != entities_.end() && it->second.boneCount == md.skeleton.BoneCount()) {
        if (!it->second.bones.hasFootIkRig) {
            return false;
        }
        if (it->second.footIk.hasLastFootXY) {
            std::memcpy(outModelXY, it->second.footIk.lastFootModelXY, sizeof(float) * 4u);
        } else {
            std::memcpy(outModelXY, it->second.bones.footRestXY, sizeof(float) * 4u);
        }
        return true;
    }
    if (md.skeleton.BoneCount() < 6) {
        return false;
    }
    RigBoneCache tmp;
    tmp.Init(md.skeleton);
    if (!tmp.hasFootIkRig) {
        return false;
    }
    std::memcpy(outModelXY, tmp.footRestXY, sizeof(float) * 4u);
    return true;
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
        st.footIk.Reset();
        st.armIk.Reset();
        st.idleTimeSec = 0.0f;
        st.actingTimeSec = 0.0f;
        st.smoothAimPitchDeg = 0.0f;
        st.smoothLookYawDeg = 0.0f;
        st.smoothLookPitchDeg = 0.0f;
        st.lastTargetLookYawDeg = 0.0f;
        st.hadLookTarget = false;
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

    // CharacterPoseStack Stages 2..5: Acting -> Procedural Body -> Server Overrides -> Gaze/Head.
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

        // Stage 2 (ACT-01): Procedural upper-body Starfleet acting poses.
        st.actingTimeSec += dtSec_;
        if (in.actingPose > 0) {
            ApplyActingPoseLayer(md.skeleton, st.bones, in.actingPose, st.actingTimeSec,
                                 in.facialVoiceEnergy, in.overrides, in.numOverrides,
                                 st.scratchLocal, st.scratchWorldQuats);
        }

        // Stage 3a: 0.25 Hz subtle idle breathing on spine & clavicles.
        st.idleTimeSec += dtSec_;
        bool idleActive = false;
        if (st.legs.initialized && st.legs.animIdx >= 0 && st.legs.animIdx < md.NumAnims()) {
            idleActive = IsIdleAnimName(md.anims[static_cast<size_t>(st.legs.animIdx)].alias.c_str());
        }
        if (!idleActive && hasTorso && st.torso.initialized && st.torso.animIdx >= 0 &&
            st.torso.animIdx < md.NumAnims()) {
            idleActive = IsIdleAnimName(md.anims[static_cast<size_t>(st.torso.animIdx)].alias.c_str());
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
        const float rawTotalScale = in.entityScale * md.scale;
        const float totalScale = std::isfinite(rawTotalScale) ? std::max(0.01f, rawTotalScale) : 1.0f;
        float targetLookYaw = 0.0f;
        float targetLookPitch = 0.0f;
        if (in.hasLookAt && std::isfinite(in.lookAtWorld[0]) && std::isfinite(in.lookAtWorld[1]) &&
            std::isfinite(in.lookAtWorld[2]) && std::isfinite(in.origin[0]) && std::isfinite(in.origin[1]) &&
            std::isfinite(in.origin[2])) {
            float eyeOffsetZ = 85.0f;
            if (st.bones.head >= 0 && static_cast<size_t>(st.bones.head) < md.skeleton.nodes.size() &&
                st.scratchWorldQuats.size() >= md.skeleton.nodes.size() * 4u) {
                float hz = 0.0f;
                int cur = st.bones.head;
                int guard = 0;
                while (cur >= 0 && static_cast<size_t>(cur) < md.skeleton.nodes.size() && guard++ < 64) {
                    const int par = md.skeleton.nodes[static_cast<size_t>(cur)].parent;
                    const float* qPar = (par >= 0 && static_cast<size_t>(par) < md.skeleton.nodes.size())
                        ? &st.scratchWorldQuats[static_cast<size_t>(par) * 4u]
                        : nullptr;
                    const float* lt = st.scratchLocal[static_cast<size_t>(cur)].t;
                    if (qPar) {
                        const float qx = qPar[0], qy = qPar[1], qz = qPar[2], qw = qPar[3];
                        const float tx = 2.0f * (qy * lt[2] - qz * lt[1]);
                        const float ty = 2.0f * (qz * lt[0] - qx * lt[2]);
                        const float tz = 2.0f * (qx * lt[1] - qy * lt[0]);
                        hz += lt[2] + qw * tz + (qx * ty - qy * tx);
                    } else {
                        hz += lt[2];
                    }
                    cur = par;
                }
                const float worldHz = hz * totalScale;
                if (std::isfinite(worldHz) && worldHz > 20.0f) {
                    eyeOffsetZ = worldHz;
                }
            }
            const float entEyeZ = in.origin[2] + eyeOffsetZ;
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
        // ACT-01 3-Point Gaze Director: trigger natural blink on large gaze shifts (> 22 deg)
        // and add subtle voice-energy conversational head nods while speaking.
        if (hasValidLookTarget && st.hadLookTarget &&
            std::fabs(targetLookYaw - st.lastTargetLookYawDeg) > 22.0f) {
            st.blink.TriggerImmediate();
            out.blinkWeight = std::max(out.blinkWeight, 0.25f);
        }
        st.lastTargetLookYawDeg = targetLookYaw;
        st.hadLookTarget = hasValidLookTarget;

        const float voiceNodPitch = (in.facialVoiceEnergy > 0.12f)
            ? (std::sin(st.actingTimeSec * 4.2f) * 3.2f * std::clamp(in.facialVoiceEnergy, 0.0f, 1.0f))
            : 0.0f;

        if (firstSpawn) {
            st.smoothLookYawDeg = targetLookYaw;
            st.smoothLookPitchDeg = targetLookPitch;
        } else {
            const float lookAlpha = ExpAlpha(dtSec_, 0.11f);
            st.smoothLookYawDeg += (targetLookYaw - st.smoothLookYawDeg) * lookAlpha;
            st.smoothLookPitchDeg += (targetLookPitch - st.smoothLookPitchDeg) * lookAlpha;
        }
        const float effLookPitch = st.smoothLookPitchDeg + voiceNodPitch;
        if (std::fabs(st.smoothLookYawDeg) > 0.05f || std::fabs(effLookPitch) > 0.05f) {
            if (st.bones.spine[2] >= 0 && !HasActiveServerOverride(in.overrides, in.numOverrides, st.bones.spine[2])) {
                ApplyModelDeltaToBone(md.skeleton, st.bones.spine[2], effLookPitch * 0.12f,
                                      st.smoothLookYawDeg * 0.15f, 0.0f, st.scratchLocal, st.scratchWorldQuats);
            }
            if (st.bones.neck >= 0 && !HasActiveServerOverride(in.overrides, in.numOverrides, st.bones.neck)) {
                ApplyModelDeltaToBone(md.skeleton, st.bones.neck, effLookPitch * 0.38f,
                                      st.smoothLookYawDeg * 0.35f, 0.0f, st.scratchLocal, st.scratchWorldQuats);
            }
            if (st.bones.head >= 0 && !HasActiveServerOverride(in.overrides, in.numOverrides, st.bones.head)) {
                ApplyModelDeltaToBone(md.skeleton, st.bones.head, effLookPitch * 0.50f,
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

            // Subtle eyelid follow when looking down (e.g. reading LCARS console or PADD).
            tgt.blinkL = std::max(tgt.blinkL, tgt.eyeLookD * 0.28f);
            tgt.blinkR = std::max(tgt.blinkR, tgt.eyeLookD * 0.28f);

            // Speech prosody & voice-energy FACS microexpressions (ACT-01).
            const float voiceE = std::clamp(std::isfinite(in.facialVoiceEnergy) ? in.facialVoiceEnergy : 0.0f, 0.0f, 1.0f);
            const float speechAmp = std::max((in.facialViseme > 0 ? in.facialVisemeWeight : 0.0f), voiceE);
            if (speechAmp > 0.05f) {
                st.speechCadenceSec += dtSec_;
                const float pulse = 0.5f + 0.5f * std::sin(st.speechCadenceSec * 5.2f);
                tgt.browUp = std::clamp((0.14f + 0.24f * pulse) * speechAmp, 0.0f, 0.52f);
                tgt.jawWide = std::max(tgt.jawWide, voiceE * 0.26f);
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

            // ACT-01 Species facial profile: canonical asymmetric Vulcan brow & stoic restraint.
            if ((in.facialProfileFlags & 1u) != 0u) {
                const float curiosity = std::clamp(
                    std::max({ tgt.browUp, tgt.surprise * 0.8f, voiceE * 0.65f, 0.28f }), 0.0f, 0.85f);
                tgt.browUp = std::max(tgt.browUp, curiosity);
                if (bias >= 0.0f) {
                    tgt.browDownL = std::max(tgt.browDownL, curiosity * 0.55f);
                    tgt.browDownR *= 0.20f;
                } else {
                    tgt.browDownR = std::max(tgt.browDownR, curiosity * 0.55f);
                    tgt.browDownL *= 0.20f;
                }
                tgt.smile *= 0.25f;
                tgt.angry *= 0.60f;
            }
            if ((in.facialProfileFlags & 2u) != 0u) {
                tgt.browDownL = std::max(tgt.browDownL, 0.25f);
                tgt.browDownR = std::max(tgt.browDownR, 0.25f);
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

    // Stage 6 (ANIM-03 / ACT-01): 2-bone analytic Foot IK + LCARS/PADD Arm/Hand IK.
    if (!in.isViewmodel && !in.dead && st.bones.hasFootIkRig && in.footIk.enabled) {
        SolveTwoBoneFootIK(md.skeleton, st.bones, in.footIk, st.footIk, dtSec_, firstSpawn, st.scratchLocal);
    } else if (in.dead) {
        st.footIk.Reset();
    }

    if (!in.isViewmodel && !in.dead && in.hasHandIk && (st.bones.hasArmIkRig[0] || st.bones.hasArmIkRig[1])) {
        // Enter unscaled .dfo skeleton space by dividing world offset by entityScale * md.scale.
        const float rawIkScale = in.entityScale * md.scale;
        const float totalScale = std::isfinite(rawIkScale) ? std::max(0.01f, rawIkScale) : 1.0f;
        const float invScale = 1.0f / totalScale;
        const float relW[3] = {
            (in.handIkWorldPos[0] - in.origin[0]) * invScale,
            (in.handIkWorldPos[1] - in.origin[1]) * invScale,
            (in.handIkWorldPos[2] - in.origin[2]) * invScale,
        };
        ArmIkInput armIn{};
        armIn.enabled = true;
        armIn.side = std::clamp(in.handIkSide, 0, 2);
        armIn.targetModelPos[0] = relW[0] * in.axis[0][0] + relW[1] * in.axis[0][1] + relW[2] * in.axis[0][2];
        armIn.targetModelPos[1] = relW[0] * in.axis[1][0] + relW[1] * in.axis[1][1] + relW[2] * in.axis[1][2];
        armIn.targetModelPos[2] = relW[0] * in.axis[2][0] + relW[1] * in.axis[2][1] + relW[2] * in.axis[2][2];
        armIn.targetModelNormal[0] =
            in.handIkWorldNormal[0] * in.axis[0][0] + in.handIkWorldNormal[1] * in.axis[0][1] + in.handIkWorldNormal[2] * in.axis[0][2];
        armIn.targetModelNormal[1] =
            in.handIkWorldNormal[0] * in.axis[1][0] + in.handIkWorldNormal[1] * in.axis[1][1] + in.handIkWorldNormal[2] * in.axis[1][2];
        armIn.targetModelNormal[2] =
            in.handIkWorldNormal[0] * in.axis[2][0] + in.handIkWorldNormal[1] * in.axis[2][1] + in.handIkWorldNormal[2] * in.axis[2][2];
        armIn.tapRateHz = in.lcarsTapRateHz;
        armIn.weight = 1.0f;
        SolveTwoBoneArmIK(md.skeleton, st.bones, armIn, st.armIk, dtSec_, firstSpawn, st.scratchLocal, &out.lcarsTapFired);
    } else if (in.dead) {
        st.armIk.Reset();
    } else if (!in.isViewmodel && (st.armIk.smoothWeight[0] > 0.0f || st.armIk.smoothWeight[1] > 0.0f)) {
        ArmIkInput armOff{};
        armOff.enabled = false;
        SolveTwoBoneArmIK(md.skeleton, st.bones, armOff, st.armIk, dtSec_, firstSpawn, st.scratchLocal, nullptr);
    }

    // Stage 8: Compute world matrices, step cosmetic spring bones, and build skin matrices.
    dfo_anim::ComputeWorldMatrices(md.skeleton, st.scratchLocal, out.worldBones);
    if (st.springSolver.HasChains() && !in.isViewmodel) {
        float axisFlat[9];
        std::memcpy(axisFlat, in.axis, sizeof(axisFlat));
        st.springSolver.Step(md.skeleton, out.worldBones, dtSec_, in.origin, axisFlat, firstSpawn);
    }
    dfo_anim::ComputeSkinMatrices(md.skeleton, out.worldBones, out.skinMatrices);
    return true;
}

AnimSystem& SharedAnimSystem()
{
    static AnimSystem s_system;
    return s_system;
}

} // namespace df3::anim

namespace df3_cam
{
namespace
{

void RoffNormQuat(float q[4])
{
    const float len = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (len > 1e-7f) {
        const float inv = 1.0f / len;
        for (int i = 0; i < 4; ++i) q[i] *= inv;
    } else {
        q[0] = q[1] = q[2] = 0.0f;
        q[3] = 1.0f;
    }
}

void RoffQuatSlerp(const float a[4], const float b[4], float t, float out[4])
{
    const float u = std::clamp(t, 0.0f, 1.0f);
    float bx = b[0], by = b[1], bz = b[2], bw = b[3];
    float dot = a[0] * bx + a[1] * by + a[2] * bz + a[3] * bw;
    if (dot < 0.0f) {
        dot = -dot;
        bx = -bx; by = -by; bz = -bz; bw = -bw;
    }
    if (dot > 0.9995f) {
        for (int i = 0; i < 4; ++i) {
            const float bv = (i == 0) ? bx : (i == 1 ? by : (i == 2 ? bz : bw));
            out[i] = a[i] + (bv - a[i]) * u;
        }
        RoffNormQuat(out);
        return;
    }
    const float theta = std::acos(std::clamp(dot, -1.0f, 1.0f));
    const float sinTheta = std::sin(theta);
    const float w0 = std::sin((1.0f - u) * theta) / sinTheta;
    const float w1 = std::sin(u * theta) / sinTheta;
    out[0] = a[0] * w0 + bx * w1;
    out[1] = a[1] * w0 + by * w1;
    out[2] = a[2] * w0 + bz * w1;
    out[3] = a[3] * w0 + bw * w1;
    RoffNormQuat(out);
}

void RoffQuatToEulerDeg(const float q[4], float outEulerDeg[3])
{
    const float x = q[0], y = q[1], z = q[2], w = q[3];
    const float r00 = 1.0f - 2.0f * (y * y + z * z);
    const float r01 = 2.0f * (x * y - w * z);
    const float r10 = 2.0f * (x * y + w * z);
    const float r11 = 1.0f - 2.0f * (x * x + z * z);
    const float r20 = 2.0f * (x * z - w * y);
    const float r21 = 2.0f * (y * z + w * x);
    const float r22 = 1.0f - 2.0f * (x * x + y * y);
    const float sp = std::clamp(-r20, -1.0f, 1.0f);
    const float pitch = std::asin(sp);
    if (std::fabs(std::cos(pitch)) > 1e-5f) {
        outEulerDeg[0] = pitch * df3::anim::kRadToDeg;
        outEulerDeg[1] = std::atan2(r10, r00) * df3::anim::kRadToDeg;
        outEulerDeg[2] = std::atan2(r21, r22) * df3::anim::kRadToDeg;
    } else {
        outEulerDeg[0] = pitch * df3::anim::kRadToDeg;
        outEulerDeg[1] = std::atan2(-r01, r11) * df3::anim::kRadToDeg;
        outEulerDeg[2] = 0.0f;
    }
}

float RoffAngleDeltaDeg(float fromDeg, float toDeg)
{
    float a = std::fmod((toDeg - fromDeg) + 180.0f, 360.0f);
    if (a < 0.0f) a += 360.0f;
    return a - 180.0f;
}

void RoffCatmullRom(const float p0[3], const float p1[3], const float p2[3], const float p3[3], float u, float out[3])
{
    const float x = std::clamp(u, 0.0f, 1.0f);
    const float x2 = x * x;
    const float x3 = x2 * x;
    for (int i = 0; i < 3; ++i) {
        out[i] = 0.5f * ((2.0f * p1[i]) + (-p0[i] + p2[i]) * x +
                         (2.0f * p0[i] - 5.0f * p1[i] + 4.0f * p2[i] - p3[i]) * x2 +
                         (-p0[i] + 3.0f * p1[i] - 3.0f * p2[i] + p3[i]) * x3);
    }
}

void RoffCatmullRomDeriv(const float p0[3], const float p1[3], const float p2[3], const float p3[3], float u, float out[3])
{
    const float u2 = u * u;
    for (int i = 0; i < 3; ++i) {
        const float a = -p0[i] + p2[i];
        const float b = 2.0f * (2.0f * p0[i] - 5.0f * p1[i] + 4.0f * p2[i] - p3[i]);
        const float c = 3.0f * (-p0[i] + 3.0f * p1[i] - 3.0f * p2[i] + p3[i]);
        out[i] = 0.5f * (a + b * u + c * u2);
    }
}

} // namespace

bool SampleRoffClip(const dfo_anim::Clip& clip, float timeSec, RoffSample& out)
{
    if (clip.tracks.empty()) return false;
    const DfoTrack& tr = clip.tracks[0];
    const size_t nKeys = tr.times.size();
    if (nKeys < 2) return false;

    const float tStart = tr.times.front();
    const float tEnd = tr.times.back();
    const float duration = std::max(0.0f, (clip.duration > 0.0f) ? clip.duration : (tEnd - tStart));
    out.durationSec = duration;
    out.finished = (timeSec >= duration);

    const float clampedRel = std::clamp(timeSec, 0.0f, std::max(0.0f, tEnd - tStart));
    const float sampleT = tStart + clampedRel;

    size_t k1 = 0;
    if (sampleT >= tEnd) {
        k1 = nKeys - 2;
    } else if (sampleT > tStart) {
        auto it = std::upper_bound(tr.times.begin(), tr.times.end(), sampleT);
        k1 = (it == tr.times.begin()) ? 0 : static_cast<size_t>((it - tr.times.begin()) - 1);
        if (k1 >= nKeys - 1) k1 = nKeys - 2;
    }
    const size_t k2 = k1 + 1;
    const size_t k0 = (k1 > 0) ? (k1 - 1) : 0;
    const size_t k3 = (k2 + 1 < nKeys) ? (k2 + 1) : (nKeys - 1);

    const float segDt = tr.times[k2] - tr.times[k1];
    const float u = (segDt > 1e-6f) ? std::clamp((sampleT - tr.times[k1]) / segDt, 0.0f, 1.0f) : 0.0f;

    const bool hasT = (tr.t.size() >= nKeys * 3);
    const bool hasQ = (tr.q.size() >= nKeys * 4);

    if (hasT) {
        const float* baseT = &tr.t[0];
        float pos[3] = {};
        float deriv[3] = {};
        if (nKeys >= 3) {
            float p0[3], p3[3];
            for (int i = 0; i < 3; ++i) {
                p0[i] = (k1 > 0) ? tr.t[k0 * 3 + i] : (2.0f * tr.t[k1 * 3 + i] - tr.t[k2 * 3 + i]);
                p3[i] = (k2 + 1 < nKeys) ? tr.t[k3 * 3 + i] : (2.0f * tr.t[k2 * 3 + i] - tr.t[k1 * 3 + i]);
            }
            RoffCatmullRom(p0, &tr.t[k1 * 3], &tr.t[k2 * 3], p3, u, pos);
            RoffCatmullRomDeriv(p0, &tr.t[k1 * 3], &tr.t[k2 * 3], p3, u, deriv);
        } else {
            for (int i = 0; i < 3; ++i) {
                pos[i] = tr.t[k1 * 3 + i] + (tr.t[k2 * 3 + i] - tr.t[k1 * 3 + i]) * u;
                deriv[i] = tr.t[k2 * 3 + i] - tr.t[k1 * 3 + i];
            }
        }
        const float invDt = (segDt > 1e-6f) ? (1.0f / segDt) : 0.0f;
        for (int i = 0; i < 3; ++i) {
            out.posDelta[i] = pos[i] - baseT[i];
            out.vel[i] = out.finished ? 0.0f : (deriv[i] * invDt);
        }
    } else {
        out.posDelta[0] = out.posDelta[1] = out.posDelta[2] = 0.0f;
        out.vel[0] = out.vel[1] = out.vel[2] = 0.0f;
    }

    if (hasQ) {
        const float* qBase = &tr.q[0];
        float qCur[4] = {};
        RoffQuatSlerp(&tr.q[k1 * 4], &tr.q[k2 * 4], u, qCur);

        const float qBaseInv[4] = { -qBase[0], -qBase[1], -qBase[2], qBase[3] };
        float qRel[4] = {
            qCur[3] * qBaseInv[0] + qCur[0] * qBaseInv[3] + qCur[1] * qBaseInv[2] - qCur[2] * qBaseInv[1],
            qCur[3] * qBaseInv[1] - qCur[0] * qBaseInv[2] + qCur[1] * qBaseInv[3] + qCur[2] * qBaseInv[0],
            qCur[3] * qBaseInv[2] + qCur[0] * qBaseInv[1] - qCur[1] * qBaseInv[0] + qCur[2] * qBaseInv[3],
            qCur[3] * qBaseInv[3] - qCur[0] * qBaseInv[0] - qCur[1] * qBaseInv[1] - qCur[2] * qBaseInv[2]
        };
        RoffNormQuat(qRel);
        for (int i = 0; i < 4; ++i) out.quat[i] = qRel[i];

        float eBase[3] = {}, eCur[3] = {}, eK1[3] = {}, eK2[3] = {};
        RoffQuatToEulerDeg(qBase, eBase);
        RoffQuatToEulerDeg(qCur, eCur);
        RoffQuatToEulerDeg(&tr.q[k1 * 4], eK1);
        RoffQuatToEulerDeg(&tr.q[k2 * 4], eK2);
        const float invDt = (segDt > 1e-6f) ? (1.0f / segDt) : 0.0f;
        for (int i = 0; i < 3; ++i) {
            out.rotDelta[i] = RoffAngleDeltaDeg(eBase[i], eCur[i]);
            out.angVel[i] = out.finished ? 0.0f : (RoffAngleDeltaDeg(eK1[i], eK2[i]) * invDt);
        }
    } else {
        out.quat[0] = out.quat[1] = out.quat[2] = 0.0f;
        out.quat[3] = 1.0f;
        out.rotDelta[0] = out.rotDelta[1] = out.rotDelta[2] = 0.0f;
        out.angVel[0] = out.angVel[1] = out.angVel[2] = 0.0f;
    }
    return true;
}

void CollectRoffNotesInWindow(const dfo_anim::Clip& clip, float prevTimeSec, float curTimeSec,
                              std::vector<const char*>& outNotes)
{
    for (const auto& ev : clip.notes) {
        if (ev.text.empty()) continue;
        const bool afterPrev = (prevTimeSec < 0.0f) ? (ev.time >= 0.0f) : (ev.time > prevTimeSec);
        if (afterPrev && ev.time <= curTimeSec) {
            outNotes.push_back(ev.text.c_str());
        }
    }
}

} // namespace df3_cam
