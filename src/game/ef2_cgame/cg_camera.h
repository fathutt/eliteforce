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

namespace ef2_sv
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
        return std::isfinite(currentViewheight) ? currentViewheight : 68.0f;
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

} // namespace df3::camera

struct CameraFrameOutput
{
    float viewOrg[3] = {0.0f, 0.0f, 64.0f};
    float viewAng[3] = {0.0f, 0.0f, 0.0f};
    float fovX = 90.0f;
    float fovY = 58.7f;
    float baseFovDeg = 90.0f;
    float gunFovDeg = 70.0f;
    float zoomSensitivityScale = 1.0f;
    bool hardCut = false;
    bool inCutsceneBlend = false;
};

// Lifecycle & cvar registration (syscall may be null in standalone unit tests).
void CG_Camera_Init(intptr_t (*syscall)(const intptr_t*));
void CG_Camera_Reset();

// Evaluate smoothed world camera origin, angles, Hor+ FOV, zoom sensitivity, and cutscene spline/blend.
void CG_Camera_EvaluateFrame(const ef2_sv::PlayerSnapshot& ps, int viewportWidth, int viewportHeight, float dtSec,
                             int64_t timeUs, CameraFrameOutput& outCam);

// Evaluate first-person weapon viewmodel pose (inertia spring sway, Figure-8 bob, heave, kickback).
void CG_Camera_ComputeViewmodelPose(const ef2_sv::PlayerSnapshot& ps, const CameraFrameOutput& cam,
                                    const float viewAxis[3][3], float dtSec, float outOrigin[3],
                                    float outAxis[3][3]);

// Trigger weapon recoil kick or explosion trauma shake from cgame events.
void CG_Camera_TriggerWeaponKick(float strength = 1.0f);
void CG_Camera_AddTrauma(float amount);

#endif // DF3_EF2_CGAME_CG_CAMERA_H
