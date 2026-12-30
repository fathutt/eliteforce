/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_EF2_CGAME_CG_CAMERA_H
#define DF3_EF2_CGAME_CG_CAMERA_H

// Quake 4-tier camera & first-person viewmodel motion module (CAM-01).
// Pure camera math helpers live inline in df3::camera for direct unit testing.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hz_sv
{
struct PlayerSnapshot;
}

namespace df3::camera
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

inline float WrapAngle180(float deg)
{
    if (!std::isfinite(deg)) {
        return 0.0f;
    }
    float a = std::fmod(deg + 180.0f, 360.0f);
    if (a < 0.0f) {
        a += 360.0f;
    }
    return a - 180.0f;
}

inline float AngleDeltaDeg(float targetDeg, float fromDeg)
{
    return WrapAngle180(targetDeg - fromDeg);
}

inline float SmoothStep01(float t)
{
    if (!std::isfinite(t)) {
        return 0.0f;
    }
    const float u = std::clamp(t, 0.0f, 1.0f);
    return u * u * (3.0f - 2.0f * u);
}

inline float ExpSmoothingAlpha(float dtSec, float tauSec)
{
    if (!std::isfinite(dtSec) || !(dtSec > 0.0f)) {
        return 0.0f;
    }
    if (!std::isfinite(tauSec) || tauSec <= 1e-5f) {
        return 1.0f;
    }
    return 1.0f - std::exp(-dtSec / tauSec);
}

// Smooth sudden stair-step eye Z deltas (<= 18 units) while decaying exponentially (~0.10-0.14s).
inline float DecayStairStepOffset(float currentOffset, float prevOriginZ, float curOriginZ, float horizDist, float velZ,
                                  bool teleported, float dtSec, float tauSec = 0.12f)
{
    if (!std::isfinite(currentOffset) || !std::isfinite(prevOriginZ) || !std::isfinite(curOriginZ) ||
        !std::isfinite(horizDist) || !std::isfinite(velZ) || teleported || horizDist > 64.0f) {
        return 0.0f;
    }

    float offset = currentOffset;
    const float dz = curOriginZ - prevOriginZ;
    const float absDz = std::fabs(dz);
    if (absDz > 0.5f && absDz <= 18.5f && std::fabs(velZ) < 140.0f) {
        offset = std::clamp(offset - dz, -18.0f, 18.0f);
    }

    if (std::isfinite(dtSec) && dtSec > 0.0f) {
        const float safeTau = (std::isfinite(tauSec) && tauSec > 1e-4f) ? tauSec : 0.12f;
        offset *= std::exp(-dtSec / safeTau);
    }
    if (std::fabs(offset) < 1e-3f) {
        offset = 0.0f;
    }
    return offset;
}

// Smooth crouch/uncrouch viewheight transitions (~0.15s) instead of snapping.
inline float StepCrouchHeight(float currentViewheight, float targetViewheight, bool snap, float dtSec,
                              float tauSec = 0.055f)
{
    if (!std::isfinite(targetViewheight)) {
        return std::isfinite(currentViewheight) ? currentViewheight : 85.0f;
    }
    if (snap || !std::isfinite(currentViewheight)) {
        return targetViewheight;
    }
    const float alpha = ExpSmoothingAlpha(dtSec, tauSec);
    const float next = currentViewheight + (targetViewheight - currentViewheight) * alpha;
    if (std::fabs(targetViewheight - next) < 1e-3f) {
        return targetViewheight;
    }
    return next;
}

// Hor+ FOV anchored to EF2's 4:3 horizontal baseline so widescreen/ultrawide expands horizontally.
inline void ComputeHorPlusFov(float baseFov43Deg, int width, int height, bool aspectAdjust, float& outFovX,
                              float& outFovY)
{
    const float safeBase = std::isfinite(baseFov43Deg) ? baseFov43Deg : 90.0f;
    const float clampedBase = std::clamp(safeBase, 20.0f, 130.0f);
    const float aspect = (float)std::max(1, width) / (float)std::max(1, height);
    constexpr float kBaseAspect = 4.0f / 3.0f;

    if (!aspectAdjust) {
        const float radX = clampedBase * kDegToRad;
        const float radY = 2.0f * std::atan(std::tan(radX * 0.5f) / aspect);
        outFovX = std::clamp(radX * kRadToDeg, 20.0f, 150.0f);
        outFovY = std::clamp(radY * kRadToDeg, 15.0f, 120.0f);
        return;
    }

    const float baseRadX = clampedBase * kDegToRad;
    const float radY = 2.0f * std::atan(std::tan(baseRadX * 0.5f) / kBaseAspect);
    const float radX = 2.0f * std::atan(std::tan(radY * 0.5f) * aspect);
    outFovX = std::clamp(radX * kRadToDeg, 20.0f, 150.0f);
    outFovY = std::clamp(radY * kRadToDeg, 15.0f, 120.0f);
}

// Focal-plane zoom sensitivity ratio: tan(curFov/2) / tan(baseFov/2).
inline float ComputeZoomSensitivityScale(float curFovDeg, float baseFovDeg)
{
    const float safeCur = std::isfinite(curFovDeg) ? curFovDeg : 90.0f;
    const float safeBase = std::isfinite(baseFovDeg) ? baseFovDeg : 90.0f;
    const float curHalf = std::clamp(safeCur, 10.0f, 140.0f) * 0.5f * kDegToRad;
    const float baseHalf = std::clamp(safeBase, 20.0f, 140.0f) * 0.5f * kDegToRad;
    const float denom = std::max(1e-4f, std::tan(baseHalf));
    return std::clamp(std::tan(curHalf) / denom, 0.10f, 1.50f);
}

// Forward viewmodel compensation preserving orthonormal axes when cg_fov widens past cg_gun_fov.
inline float ComputeGunFovForwardOffset(float worldFov43Deg, float gunFov43Deg)
{
    const float safeW = std::isfinite(worldFov43Deg) ? worldFov43Deg : 90.0f;
    const float safeG = std::isfinite(gunFov43Deg) ? gunFov43Deg : 70.0f;
    const float wHalf = std::clamp(safeW, 30.0f, 130.0f) * 0.5f * kDegToRad;
    const float gHalf = std::clamp(safeG, 30.0f, 120.0f) * 0.5f * kDegToRad;
    const float ratio = std::tan(gHalf) / std::max(1e-4f, std::tan(wHalf));
    constexpr float kRefBarrelDist = 12.0f;
    return std::clamp(kRefBarrelDist * (ratio - 1.0f), -3.5f, 4.0f);
}

// Exact analytical critically-damped harmonic spring (unconditionally stable for any dtSec > 0).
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

inline float EvalCatmullRomScalar(float p0, float p1, float p2, float p3, float t)
{
    if (!std::isfinite(t)) {
        return p1;
    }
    const float u = std::clamp(t, 0.0f, 1.0f);
    const float u2 = u * u;
    const float u3 = u2 * u;
    return 0.5f * ((2.0f * p1) + (-p0 + p2) * u + (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * u2 +
                   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * u3);
}

inline void EvalCatmullRomVec3(const float p0[3], const float p1[3], const float p2[3], const float p3[3], float t,
                               float out[3])
{
    for (int i = 0; i < 3; ++i) {
        out[i] = EvalCatmullRomScalar(p0[i], p1[i], p2[i], p3[i], t);
    }
}

inline void EvalCatmullRomAngles(const float p0[3], const float p1[3], const float p2[3], const float p3[3], float t,
                                 float out[3])
{
    for (int i = 0; i < 3; ++i) {
        const float a1 = p1[i];
        const float a0 = a1 + AngleDeltaDeg(p0[i], a1);
        const float a2 = a1 + AngleDeltaDeg(p2[i], a1);
        const float a3 = a2 + AngleDeltaDeg(p3[i], a2);
        out[i] = WrapAngle180(EvalCatmullRomScalar(a0, a1, a2, a3, t));
    }
}

inline void BlendCameraTransform(const float aOrg[3], const float aAng[3], float aFov, const float bOrg[3],
                                 const float bAng[3], float bFov, float rawAlpha, float outOrg[3], float outAng[3],
                                 float& outFov)
{
    const float s = SmoothStep01(rawAlpha);
    for (int i = 0; i < 3; ++i) {
        outOrg[i] = aOrg[i] + (bOrg[i] - aOrg[i]) * s;
        outAng[i] = WrapAngle180(aAng[i] + AngleDeltaDeg(bAng[i], aAng[i]) * s);
    }
    outFov = aFov + (bFov - aFov) * s;
}

// ---------------------------------------------------------------------------
// TNG Feature-Film Cinematography & Procedural Dialogue Director (CAM-02)
// See docs/EF-Cinematography-TNG.md (First Contact / Insurrection / Nemesis).

enum class TngShotKind
{
    Establishing,
    TwoShot,
    Ots,
    Mcu,
    TightCu,
};

struct TngDialogueInput
{
    int speakerId = -1;
    float speakerEye[3] = {0.0f, 0.0f, 85.0f};
    float speakerFwd[3] = {1.0f, 0.0f, 0.0f};
    int listenerId = -1;
    float listenerEye[3] = {120.0f, 0.0f, 85.0f};
    float listenerFwd[3] = {-1.0f, 0.0f, 0.0f};
    bool speakerTalking = false;
    float dtSec = 0.016f;
    // Optional collision trace: returns true if hit and writes hit fraction in [0, 1].
    bool (*traceWall)(const float start[3], const float end[3], float& outFrac, void* user) = nullptr;
    void* traceUser = nullptr;
};

struct TngDialogueShot
{
    TngShotKind kind = TngShotKind::TwoShot;
    float origin[3] = {0.0f, 0.0f, 64.0f};
    float angles[3] = {0.0f, 0.0f, 0.0f};
    float fovX16x9 = 52.8f;
    float fovY = 31.5f;
    float base43Fov = 41.2f;
    bool hardCut = false;
    bool collidedPullback = false;
};

// TNG 16:9 lens table (First Contact / Insurrection / Nemesis anamorphic adapted to 16:9).
inline void TngLensFov16x9(TngShotKind kind, float& outFovX16x9, float& outFovY)
{
    constexpr float kAspect16x9 = 16.0f / 9.0f;
    switch (kind) {
    case TngShotKind::Establishing: outFovY = 38.0f; break; // ~30mm -> hFOV 62.6
    case TngShotKind::TwoShot:      outFovY = 31.5f; break; // ~40mm -> hFOV 52.8
    case TngShotKind::Ots:          outFovY = 26.0f; break; // ~55mm -> hFOV 44.2
    case TngShotKind::Mcu:          outFovY = 21.5f; break; // ~75mm -> hFOV 36.9
    case TngShotKind::TightCu:      outFovY = 17.5f; break; // ~90mm -> hFOV 30.3
    }
    const float radY = outFovY * kDegToRad;
    outFovX16x9 = 2.0f * std::atan(std::tan(radY * 0.5f) * kAspect16x9) * kRadToDeg;
}

inline float TngLensBase43Fov(TngShotKind kind)
{
    constexpr float kAspect4x3 = 4.0f / 3.0f;
    float fx169 = 0.0f, fy = 31.5f;
    TngLensFov16x9(kind, fx169, fy);
    return 2.0f * std::atan(std::tan(fy * 0.5f * kDegToRad) * kAspect4x3) * kRadToDeg;
}

// Compute camera angles so eyeTarget projects onto 16:9 eyeLineFromTopFrac (0.34..0.38)
// and horizontal leadScreenOffsetFrac (-0.18..+0.18; negative = left third, look right).
inline void ComputeTngFramedLookAngles(const float camOrg[3], const float eyeTarget[3], float fovXDeg, float fovYDeg,
                                       float eyeLineFromTopFrac, float leadScreenOffsetFrac, float outAng[3])
{
    const float dx = eyeTarget[0] - camOrg[0];
    const float dy = eyeTarget[1] - camOrg[1];
    const float dz = eyeTarget[2] - camOrg[2];
    const float horiz = std::sqrt(dx * dx + dy * dy);
    if (horiz < 1e-4f && std::fabs(dz) < 1e-4f) {
        outAng[0] = outAng[1] = outAng[2] = 0.0f;
        return;
    }
    const float baseYaw = std::atan2(dy, dx) * kRadToDeg;
    const float basePitch = -std::atan2(dz, horiz) * kRadToDeg;

    const float clampedTop = std::clamp(eyeLineFromTopFrac, 0.25f, 0.50f);
    const float clampedLead = std::clamp(leadScreenOffsetFrac, -0.25f, 0.25f);
    const float ndcY = 1.0f - 2.0f * clampedTop;
    const float ndcX = 2.0f * clampedLead;

    const float tanHalfX = std::tan(std::clamp(fovXDeg, 15.0f, 130.0f) * 0.5f * kDegToRad);
    const float tanHalfY = std::tan(std::clamp(fovYDeg, 10.0f, 110.0f) * 0.5f * kDegToRad);
    const float deltaPitchDeg = std::atan(ndcY * tanHalfY) * kRadToDeg;
    const float deltaYawDeg = std::atan(ndcX * tanHalfX) * kRadToDeg;

    outAng[0] = std::clamp(basePitch + deltaPitchDeg, -85.0f, 85.0f);
    outAng[1] = WrapAngle180(baseYaw + deltaYawDeg);
    outAng[2] = 0.0f;
}

class TngDialogueDirector
{
public:
    static constexpr float kMinShotHoldSec = 1.8f;
    static constexpr float kOpeningTwoShotSec = 2.5f;
    static constexpr float kMcuPushDelaySec = 4.0f;
    static constexpr float kWallMarginUnits = 10.0f;

    void Reset()
    {
        active_ = false;
        anchorA_ = -1;
        anchorB_ = -1;
        axisSideSign_ = 1.0f;
        sceneElapsed_ = 0.0f;
        shotElapsed_ = 0.0f;
        talkElapsed_ = 0.0f;
        activeSpeakerId_ = -1;
        currentKind_ = TngShotKind::TwoShot;
    }

    bool Evaluate(const TngDialogueInput& in, TngDialogueShot& out)
    {
        out = TngDialogueShot{};
        if (in.speakerId < 0 || in.listenerId < 0 || in.speakerId == in.listenerId) {
            return false;
        }
        const float dt = (std::isfinite(in.dtSec) && in.dtSec > 0.0f) ? std::min(in.dtSec, 0.25f) : 0.0f;
        const int pairLo = std::min(in.speakerId, in.listenerId);
        const int pairHi = std::max(in.speakerId, in.listenerId);

        if (!active_ || anchorA_ != pairLo || anchorB_ != pairHi) {
            Reset();
            active_ = true;
            anchorA_ = pairLo;
            anchorB_ = pairHi;
            axisSideSign_ = 1.0f;
            activeSpeakerId_ = in.speakerId;
            currentKind_ = TngShotKind::TwoShot;
            out.hardCut = true;
        }

        sceneElapsed_ += dt;
        shotElapsed_ += dt;
        if (in.speakerTalking) {
            talkElapsed_ += dt;
        } else {
            talkElapsed_ = std::max(0.0f, talkElapsed_ - dt * 0.5f);
        }

        // Shot transitions strictly honoring 1.8s minimum hold to avoid frantic cutting.
        if (currentKind_ == TngShotKind::TwoShot && sceneElapsed_ >= kOpeningTwoShotSec) {
            currentKind_ = TngShotKind::Ots;
            activeSpeakerId_ = in.speakerId;
            shotElapsed_ = 0.0f;
            talkElapsed_ = 0.0f;
            out.hardCut = true;
        } else if (currentKind_ != TngShotKind::TwoShot) {
            if (in.speakerId != activeSpeakerId_ && shotElapsed_ >= kMinShotHoldSec) {
                activeSpeakerId_ = in.speakerId;
                currentKind_ = TngShotKind::Ots;
                shotElapsed_ = 0.0f;
                talkElapsed_ = 0.0f;
                out.hardCut = true;
            } else if (currentKind_ == TngShotKind::Ots && talkElapsed_ >= kMcuPushDelaySec &&
                       shotElapsed_ >= kMinShotHoldSec) {
                currentKind_ = TngShotKind::Mcu;
                shotElapsed_ = 0.0f;
                out.hardCut = true;
            }
        }

        // Canonical 180-degree axis ordered by (anchorA -> anchorB) so the camera half-plane
        // NEVER flips when speaker & listener trade lines.
        const float* posA = (in.speakerId == anchorA_) ? in.speakerEye : in.listenerEye;
        const float* posB = (in.speakerId == anchorA_) ? in.listenerEye : in.speakerEye;
        float axisX = posB[0] - posA[0];
        float axisY = posB[1] - posA[1];
        float pairDist = std::sqrt(axisX * axisX + axisY * axisY);
        if (pairDist < 1.0f) {
            axisX = 1.0f;
            axisY = 0.0f;
            pairDist = 64.0f;
        } else {
            axisX /= pairDist;
            axisY /= pairDist;
        }

        // Vector from active speaker toward listener in XY.
        float toListX = in.listenerEye[0] - in.speakerEye[0];
        float toListY = in.listenerEye[1] - in.speakerEye[1];
        const float toListLen = std::sqrt(toListX * toListX + toListY * toListY);
        if (toListLen > 1e-3f) {
            toListX /= toListLen;
            toListY /= toListLen;
        } else {
            toListX = axisX;
            toListY = axisY;
        }

        float desiredOrg[3] = {};
        float focusEye[3] = {};
        float leadOffset = 0.0f;
        const float dollyPush = std::min(16.0f, shotElapsed_ * 2.5f);
        const float orbitRad = std::clamp(shotElapsed_ * 1.2f, 0.0f, 8.0f) * kDegToRad;

        auto computeDesired = [&](float sign, float outOrg[3], float& outLead) {
            const float sX = -axisY * sign;
            const float sY = axisX * sign;
            if (currentKind_ == TngShotKind::TwoShot) {
                for (int k = 0; k < 3; ++k) {
                    focusEye[k] = 0.5f * (in.speakerEye[k] + in.listenerEye[k]);
                }
                const float dist = std::clamp(pairDist * 0.92f, 82.0f, 155.0f) - dollyPush * 0.5f;
                outOrg[0] = focusEye[0] + sX * dist;
                outOrg[1] = focusEye[1] + sY * dist;
                outOrg[2] = focusEye[2] + 3.0f;
                outLead = 0.0f;
            } else {
                for (int k = 0; k < 3; ++k) {
                    focusEye[k] = in.speakerEye[k];
                }
                const float alongDist = (currentKind_ == TngShotKind::Ots)
                                            ? std::clamp(pairDist + 22.0f - dollyPush, 68.0f, 150.0f)
                                            : std::clamp(pairDist * 0.58f - dollyPush * 0.6f, 44.0f, 86.0f);
                const float sideOffset = (currentKind_ == TngShotKind::Ots)
                                             ? (30.0f + std::sin(orbitRad) * 8.0f)
                                             : (18.0f + std::sin(orbitRad) * 5.0f);
                outOrg[0] = focusEye[0] + toListX * alongDist + sX * sideOffset;
                outOrg[1] = focusEye[1] + toListY * alongDist + sY * sideOffset;
                outOrg[2] = focusEye[2] + ((currentKind_ == TngShotKind::Ots) ? 2.5f : 1.0f);

                // Place speaker on opposite third from listener so gaze crosses the open frame.
                const float crossZ = toListX * sY - toListY * sX;
                outLead = (crossZ >= 0.0f) ? -0.155f : 0.155f;
            }
        };

        computeDesired(axisSideSign_, desiredOrg, leadOffset);

        TngShotKind finalKind = currentKind_;
        if (in.traceWall) {
            float hitFrac = 1.0f;
            const bool hit = in.traceWall(focusEye, desiredOrg, hitFrac, in.traceUser);
            if (!hit) {
                hitFrac = 1.0f;
            }
            if (hit && hitFrac < 0.5f) {
                // Current half-plane is blocked by a close wall; probe the opposite side before pulling in.
                float altOrg[3] = {};
                float altLead = 0.0f;
                computeDesired(-axisSideSign_, altOrg, altLead);
                float altFrac = 1.0f;
                const bool altHit = in.traceWall(focusEye, altOrg, altFrac, in.traceUser);
                const float effAltFrac = altHit ? altFrac : 1.0f;
                if (effAltFrac > hitFrac + 0.1f) {
                    axisSideSign_ = -axisSideSign_;
                    for (int k = 0; k < 3; ++k) {
                        desiredOrg[k] = altOrg[k];
                    }
                    leadOffset = altLead;
                    hitFrac = effAltFrac;
                }
            }
            if (hitFrac < 0.99f) {
                const float rx = desiredOrg[0] - focusEye[0];
                const float ry = desiredOrg[1] - focusEye[1];
                const float rz = desiredOrg[2] - focusEye[2];
                const float rayLen = std::sqrt(rx * rx + ry * ry + rz * rz);
                const float safeDist = std::max(0.0f, rayLen * std::clamp(hitFrac, 0.0f, 1.0f) - kWallMarginUnits);
                const float scale = (rayLen > 1e-3f) ? std::min(1.0f, safeDist / rayLen) : 1.0f;
                desiredOrg[0] = focusEye[0] + rx * scale;
                desiredOrg[1] = focusEye[1] + ry * scale;
                desiredOrg[2] = focusEye[2] + rz * scale;
                out.collidedPullback = true;
                if (finalKind == TngShotKind::Ots && safeDist < 42.0f) {
                    finalKind = TngShotKind::Mcu;
                }
            }
        }

        out.kind = finalKind;
        TngLensFov16x9(finalKind, out.fovX16x9, out.fovY);
        out.base43Fov = TngLensBase43Fov(finalKind);
        for (int k = 0; k < 3; ++k) {
            out.origin[k] = desiredOrg[k];
        }
        ComputeTngFramedLookAngles(out.origin, focusEye, out.fovX16x9, out.fovY, 0.36f, leadOffset, out.angles);
        return true;
    }

    float AxisSideSign() const { return axisSideSign_; }

private:
    bool active_ = false;
    int anchorA_ = -1;
    int anchorB_ = -1;
    float axisSideSign_ = 1.0f;
    float sceneElapsed_ = 0.0f;
    float shotElapsed_ = 0.0f;
    float talkElapsed_ = 0.0f;
    int activeSpeakerId_ = -1;
    TngShotKind currentKind_ = TngShotKind::TwoShot;
};

// ZEROG-02: Shortest-arc quaternion (x,y,z,w) rotating world +Z onto targetUp,
// with clean antipodal 180-deg roll for inverted ceiling mag-boot walking.
inline void BuildUpAlignmentQuatXYZW(const float targetUp[3], float outQuat[4])
{
    if (!outQuat) {
        return;
    }
    float nx = 0.0f, ny = 0.0f, nz = 1.0f;
    if (targetUp) {
        const float len = std::sqrt(targetUp[0] * targetUp[0] + targetUp[1] * targetUp[1] + targetUp[2] * targetUp[2]);
        if (std::isfinite(len) && len > 1e-4f) {
            nx = targetUp[0] / len;
            ny = targetUp[1] / len;
            nz = targetUp[2] / len;
        }
    }
    if (nz > 0.9999f) {
        outQuat[0] = 0.0f;
        outQuat[1] = 0.0f;
        outQuat[2] = 0.0f;
        outQuat[3] = 1.0f;
        return;
    }
    if (nz < -0.9999f) {
        outQuat[0] = 1.0f;
        outQuat[1] = 0.0f;
        outQuat[2] = 0.0f;
        outQuat[3] = 0.0f;
        return;
    }
    const float qx = -ny;
    const float qy = nx;
    const float qz = 0.0f;
    const float qw = 1.0f + nz;
    const float qLen = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
    outQuat[0] = qx / qLen;
    outQuat[1] = qy / qLen;
    outQuat[2] = qz / qLen;
    outQuat[3] = qw / qLen;
}

inline void RotateVecByQuatXYZW(const float q[4], const float v[3], float out[3])
{
    const float tx = 2.0f * (q[1] * v[2] - q[2] * v[1]);
    const float ty = 2.0f * (q[2] * v[0] - q[0] * v[2]);
    const float tz = 2.0f * (q[0] * v[1] - q[1] * v[0]);
    out[0] = v[0] + q[3] * tx + (q[1] * tz - q[2] * ty);
    out[1] = v[1] + q[3] * ty + (q[2] * tx - q[0] * tz);
    out[2] = v[2] + q[3] * tz + (q[0] * ty - q[1] * tx);
}

// ZEROG-02: Parallel-transport curQuat from its current up vector onto targetUp without
// hitting the world-Z antipodal twist singularity on wall-to-ceiling mag-boot walks.
inline void TransportUpQuatXYZW(const float curQuat[4], const float targetUp[3], float outQuat[4])
{
    if (!outQuat) {
        return;
    }
    if (!curQuat) {
        BuildUpAlignmentQuatXYZW(targetUp, outQuat);
        return;
    }
    float nx = 0.0f, ny = 0.0f, nz = 1.0f;
    if (targetUp) {
        const float len = std::sqrt(targetUp[0] * targetUp[0] + targetUp[1] * targetUp[1] + targetUp[2] * targetUp[2]);
        if (std::isfinite(len) && len > 1e-4f) {
            nx = targetUp[0] / len;
            ny = targetUp[1] / len;
            nz = targetUp[2] / len;
        }
    }
    constexpr float kWorldUp[3] = {0.0f, 0.0f, 1.0f};
    float curUp[3];
    RotateVecByQuatXYZW(curQuat, kWorldUp, curUp);
    const float dot = std::clamp(curUp[0] * nx + curUp[1] * ny + curUp[2] * nz, -1.0f, 1.0f);
    if (dot > 0.99995f) {
        for (int k = 0; k < 4; ++k) {
            outQuat[k] = curQuat[k];
        }
        return;
    }
    float dq[4];
    if (dot < -0.99995f) {
        constexpr float kWorldFwd[3] = {1.0f, 0.0f, 0.0f};
        float curFwd[3];
        RotateVecByQuatXYZW(curQuat, kWorldFwd, curFwd);
        dq[0] = curFwd[0];
        dq[1] = curFwd[1];
        dq[2] = curFwd[2];
        dq[3] = 0.0f;
    } else {
        const float cx = curUp[1] * nz - curUp[2] * ny;
        const float cy = curUp[2] * nx - curUp[0] * nz;
        const float cz = curUp[0] * ny - curUp[1] * nx;
        const float qw = 1.0f + dot;
        const float dLen = std::sqrt(cx * cx + cy * cy + cz * cz + qw * qw);
        dq[0] = cx / dLen;
        dq[1] = cy / dLen;
        dq[2] = cz / dLen;
        dq[3] = qw / dLen;
    }
    // outQuat = dq * curQuat
    const float rx = dq[3] * curQuat[0] + dq[0] * curQuat[3] + dq[1] * curQuat[2] - dq[2] * curQuat[1];
    const float ry = dq[3] * curQuat[1] - dq[0] * curQuat[2] + dq[1] * curQuat[3] + dq[2] * curQuat[0];
    const float rz = dq[3] * curQuat[2] + dq[0] * curQuat[1] - dq[1] * curQuat[0] + dq[2] * curQuat[3];
    const float rw = dq[3] * curQuat[3] - dq[0] * curQuat[0] - dq[1] * curQuat[1] - dq[2] * curQuat[2];
    const float rLen = std::sqrt(rx * rx + ry * ry + rz * rz + rw * rw);
    if (rLen > 1e-6f) {
        outQuat[0] = rx / rLen;
        outQuat[1] = ry / rLen;
        outQuat[2] = rz / rLen;
        outQuat[3] = rw / rLen;
    } else {
        BuildUpAlignmentQuatXYZW(targetUp, outQuat);
    }
}

inline void QuatToViewAxisXYZW(const float q[4], float outAxis[3][3])
{
    constexpr float kFwd[3] = {1.0f, 0.0f, 0.0f};
    constexpr float kLeft[3] = {0.0f, 1.0f, 0.0f};
    constexpr float kUp[3] = {0.0f, 0.0f, 1.0f};
    RotateVecByQuatXYZW(q, kFwd, outAxis[0]);
    RotateVecByQuatXYZW(q, kLeft, outAxis[1]);
    RotateVecByQuatXYZW(q, kUp, outAxis[2]);
}

} // namespace df3::camera

struct CameraFrameOutput
{
    float viewOrg[3] = {0.0f, 0.0f, 64.0f};
    float viewAng[3] = {0.0f, 0.0f, 0.0f};
    float viewAxis[3][3] = {{1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
    bool hasViewAxis = false;
    float magUp[3] = {0.0f, 0.0f, 1.0f};
    float fovX = 90.0f;
    float fovY = 58.7f;
    float baseFovDeg = 90.0f;
    float gunFovDeg = 70.0f;
    float zoomSensitivityScale = 1.0f;
    bool hardCut = false;
    bool inCutsceneBlend = false;
    bool inThirdPerson = false;
    float playerAutoAlpha = 1.0f;
    bool isSliding = false;
    float slideFrac = 0.0f;
};

using CameraWallTraceFn = bool (*)(const float start[3], const float end[3], float& outFrac, void* user);

// Lifecycle & cvar registration (syscall may be null in standalone unit tests).
void CG_Camera_Init(intptr_t (*syscall)(const intptr_t*));
void CG_Camera_Reset();

// Evaluate smoothed world camera origin, angles, Hor+ FOV, zoom sensitivity, and cutscene spline/blend.
void CG_Camera_EvaluateFrame(const hz_sv::PlayerSnapshot& ps, int viewportWidth, int viewportHeight, float dtSec,
                             int64_t timeUs, CameraFrameOutput& outCam);

// Optional P5-6 / ENG-40 third-person gameplay camera override (active when cg_thirdperson != 0).
bool CG_Camera_ApplyThirdPerson(const hz_sv::PlayerSnapshot& ps, CameraWallTraceFn traceWall, void* traceUser,
                                int viewportWidth, int viewportHeight, float dtSec, CameraFrameOutput& ioCam);

// Optional CAM-02 / CAM-03 procedural TNG dialogue director override for cutscenes & briefings.
bool CG_Camera_ShouldOverrideDialogueCam(const hz_sv::PlayerSnapshot& ps, const float speakerPos[3]);
bool CG_Camera_ApplyDialogueDirector(const df3::camera::TngDialogueInput& in, int viewportWidth, int viewportHeight,
                                     CameraFrameOutput& ioCam);
void CG_Camera_ResetDialogueDirector();

// P5-1 / ENG-37 camera-relative 3-point PBR Cinema Hero Light Rig for cutscene speakers.
bool CG_Camera_ComputeCutsceneHeroLights(const float headEyePos[3], const float camOrigin[3], float localRoomLuma,
                                         float fadeWeight, float outOrigins[3][3], float outColors[3][3],
                                         float outRadii[3]);

// Evaluate first-person weapon viewmodel pose (inertia spring sway, Figure-8 bob, heave, kickback).
void CG_Camera_ComputeViewmodelPose(const hz_sv::PlayerSnapshot& ps, const CameraFrameOutput& cam,
                                    const float viewAxis[3][3], float dtSec, float outOrigin[3],
                                    float outAxis[3][3]);

// Trigger weapon recoil kick or explosion trauma shake from cgame events.
void CG_Camera_TriggerWeaponKick(float strength = 1.0f);
void CG_Camera_AddTrauma(float amount);

#endif // DF3_EF2_CGAME_CG_CAMERA_H
