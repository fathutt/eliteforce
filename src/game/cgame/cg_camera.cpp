/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "cg_camera.h"

#include "cg_gameplay_cam.h"
#include "cin_shot_solver.h"
#include "core/q_shared.h"
#include "engine/api/cg_public.h"
#include "src/server/hz_server.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <deque>
#include <string>

namespace
{

constexpr uint32_t kPmFlagDucked = 1u << 0;
constexpr uint32_t kPmFlagTimeTeleport = 1u << 4;
constexpr uint32_t kPmFlagNoGravity = 1u << 13;
constexpr uint32_t kPmFlagZoom = 1u << 23;
constexpr uint32_t kPmFlagDamageFront = 1u << 28;
constexpr uint32_t kPmFlagDamageBack = 1u << 29;
constexpr uint32_t kPmFlagDamageLeft = 1u << 30;
constexpr uint32_t kPmFlagDamageRight = 1u << 31;
constexpr uint32_t kPmFlagDamageMask =
    kPmFlagDamageFront | kPmFlagDamageBack | kPmFlagDamageLeft | kPmFlagDamageRight;

using SyscallFn = intptr_t (*)(const intptr_t*);
SyscallFn gCamSyscall = nullptr;

vmCvar_t gCvarFov{};
vmCvar_t gCvarGunFov{};
vmCvar_t gCvarZoomFov{};
vmCvar_t gCvarCameraShake{};
vmCvar_t gCvarFovAspectAdjust{};
vmCvar_t gCvarCinematicDirector{};
vmCvar_t gCvarFirstPersonModern{};
vmCvar_t gCvarFovViewmodel{};
vmCvar_t gCvarThirdPerson{};
vmCvar_t gCvarThirdPersonFov{};
vmCvar_t gCvarThirdPersonDynamic{};
vmCvar_t gCvarThirdPersonAutoAlpha{};
bool gCvarsRegistered = false;

intptr_t CamTrap(intptr_t cmd, intptr_t a1 = 0, intptr_t a2 = 0, intptr_t a3 = 0, intptr_t a4 = 0, intptr_t a5 = 0)
{
    if (!gCamSyscall) {
        return 0;
    }
    const intptr_t args[6] = {cmd, a1, a2, a3, a4, a5};
    return gCamSyscall(args);
}

struct CamSample
{
    float org[3] = {0.0f, 0.0f, 0.0f};
    float ang[3] = {0.0f, 0.0f, 0.0f};
};

struct CameraRuntimeState
{
    bool hasPrevPs = false;
    float prevOrigin[3] = {0.0f, 0.0f, 0.0f};
    float prevVelZ = 0.0f;
    float prevViewAngles[3] = {0.0f, 0.0f, 0.0f};
    int prevHealth = 100;
    uint32_t prevPmFlags = 0;
    int prevShotsLeft = 0;
    int prevClipAmmo = 0;
    int prevAmmo = -1;
    std::string prevWeaponName;
    float lastKickTimeSec = -1.0f;

    // Stair & crouch smoothing.
    float stepOffset = 0.0f;
    float smoothViewheight = 68.0f;

    // Movement feel (bob, strafe roll, landing, MOV-01 tactical slide).
    float bobPhase = 0.0f;
    float bobAmpSmooth = 0.0f;
    float groundedFactor = 1.0f;
    float strafeRoll = 0.0f;
    bool slideActive = false;
    float slideFrac = 0.0f;
    float slideRollSign = 1.0f;
    bool wasAirborne = false;
    float airTimeSec = 0.0f;
    float landDipPos = 0.0f;
    float landDipVel = 0.0f;
    float landPitchPos = 0.0f;
    float landPitchVel = 0.0f;

    // Weapon kick & viewmodel springs.
    float camKickPitchPos = 0.0f;
    float camKickPitchVel = 0.0f;
    float camKickYawPos = 0.0f;
    float camKickYawVel = 0.0f;
    float vmKickBackPos = 0.0f;
    float vmKickBackVel = 0.0f;
    float vmKickPitchPos = 0.0f;
    float vmKickPitchVel = 0.0f;
    float vmHeaveZPos = 0.0f;
    float vmHeaveZVel = 0.0f;
    float vmHeavePitchPos = 0.0f;
    float vmHeavePitchVel = 0.0f;
    float vmSwayYawPos = 0.0f;
    float vmSwayYawVel = 0.0f;
    float vmSwayPitchPos = 0.0f;
    float vmSwayPitchVel = 0.0f;
    float kickJitterSign = 1.0f;

    // Hit flinch & trauma shake.
    float flinchPitchPos = 0.0f;
    float flinchPitchVel = 0.0f;
    float flinchRollPos = 0.0f;
    float flinchRollVel = 0.0f;
    float flinchSign = 1.0f;
    float trauma = 0.0f;
    float accumTimeSec = 0.0f;

    // FOV smoothing.
    float smoothFov = 90.0f;

    // Cutscene spline & exit blend.
    bool wasUseCamera = false;
    bool hasRawCam = false;
    bool lastCameraCutBit = false;
    float lastRawCamOrg[3] = {0.0f, 0.0f, 0.0f};
    float lastRawCamAng[3] = {0.0f, 0.0f, 0.0f};
    float timeSinceSampleChange = 0.0f;
    float tickIntervalEst = 0.05f;
    bool sentHoldSample = false;
    bool hasPrevPopped = false;
    CamSample prevPopped{};
    std::deque<CamSample> splineQueue;
    float splineT = 0.0f;

    float lastOutputOrg[3] = {0.0f, 0.0f, 64.0f};
    float lastOutputAng[3] = {0.0f, 0.0f, 0.0f};
    float lastOutputFov = 90.0f;
    float exitBlendRemain = 0.0f;
    float exitBlendDuration = 0.35f;

    // CAM-02: TNG feature-film cutscene shot timer, Frakes dolly-push, and procedural director.
    float cutsceneShotTimeSec = 0.0f;
    float cutsceneDollyPushDeg = 0.0f;
    float lastScriptFov = 0.0f;
    df3::camera::TngDialogueDirector dialogueDirector{};
    float exitStartOrg[3] = {0.0f, 0.0f, 64.0f};
    float exitStartAng[3] = {0.0f, 0.0f, 0.0f};
    float exitStartFov = 90.0f;

    // ZEROG-02: Smooth quaternion up-alignment for arbitrary-normal wall & ceiling mag-boot walking.
    float magUpQuat[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    // ENG-40 / ENG-42: DF3 tactile FPS weapon inertia + context-aware TPS camera state.
    df3_gcam::FpsCamState fpsRig{};
    df3_gcam::FpsWeaponOutput fpsWeapOut{};
    bool fpsRigActive = false;
    df3_gcam::TpsCamState tpsCam{};
    df3_gcam::TpsInteriorState tpsInterior{};
    df3_gcam::TpsCollisionState tpsCollision{};
    df3_gcam::ViewModeBlendState viewModeBlend{};
    bool wasThirdPerson = false;
    bool tpsHasFocus = false;
    float tpsCurFocus[3] = {0.0f, 0.0f, 64.0f};
};

CameraRuntimeState gCam;

void CamAnglesToAxis(const float angles[3], float axis[3][3])
{
    const float yaw = angles[1] * df3::camera::kDegToRad;
    const float pitch = angles[0] * df3::camera::kDegToRad;
    const float roll = angles[2] * df3::camera::kDegToRad;

    const float sy = std::sin(yaw);
    const float cy = std::cos(yaw);
    const float sp = std::sin(pitch);
    const float cp = std::cos(pitch);
    const float sr = std::sin(roll);
    const float cr = std::cos(roll);

    // forward = axis[0], left = -right = axis[1], up = axis[2] (matches q_math.cpp AnglesToAxis).
    axis[0][0] = cp * cy;
    axis[0][1] = cp * sy;
    axis[0][2] = -sp;

    axis[1][0] = -((-1.0f * sr * sp * cy) + (-1.0f * cr * -sy));
    axis[1][1] = -((-1.0f * sr * sp * sy) + (-1.0f * cr * cy));
    axis[1][2] = -(-1.0f * sr * cp);

    axis[2][0] = (cr * sp * cy) + (-sr * -sy);
    axis[2][1] = (cr * sp * sy) + (-sr * cy);
    axis[2][2] = cr * cp;
}

void CamMulAxis3x3(const float a[3][3], const float b[3][3], float out[3][3])
{
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 3; ++c) {
            out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c];
        }
    }
}

float Dist3(const float a[3], const float b[3])
{
    const float dx = a[0] - b[0];
    const float dy = a[1] - b[1];
    const float dz = a[2] - b[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

df3_gcam::FpsWeaponClass ClassifyEf2Weapon(const std::string& name)
{
    std::string low;
    low.reserve(name.size());
    for (char c : name) {
        low.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    if (low.find("photon") != std::string::npos || low.find("grenade") != std::string::npos ||
        low.find("launcher") != std::string::npos || low.find("quantum") != std::string::npos) {
        return df3_gcam::FpsWeaponClass::Launcher;
    }
    if (low.find("sniper") != std::string::npos || low.find("tetryon") != std::string::npos ||
        low.find("imod") != std::string::npos || low.find("arc") != std::string::npos ||
        low.find("drull") != std::string::npos) {
        return df3_gcam::FpsWeaponClass::HeavyEnergy;
    }
    if (low.find("assault") != std::string::npos || low.find("attrexian") != std::string::npos ||
        low.find("romulan") != std::string::npos || low.find("disruptor") != std::string::npos) {
        return df3_gcam::FpsWeaponClass::Repeater;
    }
    if (low.find("compression") != std::string::npos || low.find("rifle") != std::string::npos ||
        low.find("shotgun") != std::string::npos) {
        return df3_gcam::FpsWeaponClass::BlasterRifle;
    }
    if (low.find("batleth") != std::string::npos || low.find("tricorder") != std::string::npos) {
        return df3_gcam::FpsWeaponClass::Melee;
    }
    return df3_gcam::FpsWeaponClass::LightPistol;
}

void ReadCvars(float& fovDeg, float& gunFovDeg, float& zoomFovDeg, float& shakeScale, bool& aspectAdjust,
               bool& fpsModern)
{
    if (!gCamSyscall || !gCvarsRegistered) {
        fovDeg = 90.0f;
        gunFovDeg = df3_gcam::kDefaultViewmodelFov;
        zoomFovDeg = 35.0f;
        shakeScale = 1.0f;
        aspectAdjust = true;
        fpsModern = true;
        return;
    }

    CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarFov));
    CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarGunFov));
    CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarZoomFov));
    CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarCameraShake));
    CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarFovAspectAdjust));
    CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarFirstPersonModern));
    CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarFovViewmodel));

    fovDeg = std::clamp(gCvarFov.value > 1.0f ? gCvarFov.value : 90.0f, 50.0f, 130.0f);
    fpsModern = (gCvarFirstPersonModern.integer != 0);
    const float rawGunFov = fpsModern
                                ? (gCvarFovViewmodel.value > 1.0f ? gCvarFovViewmodel.value : df3_gcam::kDefaultViewmodelFov)
                                : (gCvarGunFov.value > 1.0f ? gCvarGunFov.value : 70.0f);
    gunFovDeg = std::clamp(rawGunFov, 40.0f, 120.0f);
    zoomFovDeg = std::clamp(gCvarZoomFov.value, 0.0f, 90.0f);
    shakeScale = std::clamp(gCvarCameraShake.value, 0.0f, 3.0f);
    aspectAdjust = (gCvarFovAspectAdjust.integer != 0);
}

void TriggerWeaponKickInternal(float strength)
{
    if (!std::isfinite(strength)) {
        return;
    }
    if (gCam.lastKickTimeSec >= 0.0f && (gCam.accumTimeSec - gCam.lastKickTimeSec) < 0.040f) {
        return;
    }
    gCam.lastKickTimeSec = gCam.accumTimeSec;
    const float s = std::clamp(strength, 0.1f, 2.5f);

    gCam.kickJitterSign = -gCam.kickJitterSign;
    gCam.camKickPitchVel -= 14.0f * s;
    gCam.camKickYawVel += 4.5f * s * gCam.kickJitterSign;
    gCam.vmKickBackVel += 28.0f * s;
    gCam.vmKickPitchVel -= 55.0f * s;
    df3_gcam::TriggerFpsRecoil(gCam.fpsRig, ClassifyEf2Weapon(gCam.prevWeaponName), s > 1.05f, gCam.kickJitterSign);
}

float ComputeTargetFov(const hz_sv::PlayerSnapshot& ps, float cvarFov, float cvarZoomFov)
{
    if (!ps.valid) {
        return cvarFov;
    }
    if (ps.useCamera || ps.cinematic) {
        return std::clamp(ps.fov, 20.0f, 130.0f);
    }
    const bool zoomed = (static_cast<uint32_t>(ps.pmFlags) & kPmFlagZoom) != 0;
    if (zoomed) {
        if (cvarZoomFov >= 10.0f) {
            return (ps.fov < 79.0f) ? std::clamp(std::min(ps.fov, cvarZoomFov), 10.0f, 85.0f)
                                    : std::clamp(cvarZoomFov, 10.0f, 85.0f);
        }
        return std::clamp(ps.fov, 10.0f, 90.0f);
    }
    if (std::fabs(ps.fov - 80.0f) > 0.5f) {
        return std::clamp(ps.fov, 20.0f, 130.0f);
    }
    return cvarFov;
}

void ResetCutsceneSpline()
{
    gCam.hasRawCam = false;
    gCam.timeSinceSampleChange = 0.0f;
    gCam.tickIntervalEst = 0.05f;
    gCam.sentHoldSample = false;
    gCam.hasPrevPopped = false;
    gCam.splineQueue.clear();
    gCam.splineT = 0.0f;
}

void EvaluateCutsceneSpline(const hz_sv::PlayerSnapshot& ps, float dtSec, float outOrg[3], float outAng[3],
                            bool& outHardCut)
{
    const float* rawOrg = ps.cameraOrigin;
    const float* rawAng = ps.cameraAngles;

    bool changed = !gCam.hasRawCam;
    if (!changed) {
        for (int i = 0; i < 3; ++i) {
            if (std::fabs(rawOrg[i] - gCam.lastRawCamOrg[i]) > 1e-3f ||
                std::fabs(df3::camera::AngleDeltaDeg(rawAng[i], gCam.lastRawCamAng[i])) > 1e-3f) {
                changed = true;
                break;
            }
        }
    }

    const bool serverHardCut = gCam.hasRawCam && (ps.cameraCutBit != gCam.lastCameraCutBit);
    if (serverHardCut) {
        changed = true;
    }

    if (changed) {
        // FIX-08 / REF-01: Honor server CF_CAMERA_CUT_BIT immediately while allowing fast
        // continuous EF2 camera splines (up to ~160u or 45 deg per 50ms tick).
        const bool jumpDist = gCam.hasRawCam && Dist3(rawOrg, gCam.lastRawCamOrg) > 160.0f;
        float maxAngDelta = 0.0f;
        if (gCam.hasRawCam) {
            for (int i = 0; i < 3; ++i) {
                maxAngDelta = std::max(maxAngDelta,
                                       std::fabs(df3::camera::AngleDeltaDeg(rawAng[i], gCam.lastRawCamAng[i])));
            }
        }
        if (serverHardCut || jumpDist || maxAngDelta > 45.0f) {
            ResetCutsceneSpline();
            gCam.cutsceneShotTimeSec = 0.0f;
            gCam.cutsceneDollyPushDeg = 0.0f;
            outHardCut = true;
        }
        gCam.lastCameraCutBit = ps.cameraCutBit;

        if (gCam.hasRawCam && !outHardCut && gCam.timeSinceSampleChange >= 0.02f &&
            gCam.timeSinceSampleChange <= 0.15f) {
            gCam.tickIntervalEst =
                gCam.tickIntervalEst + (gCam.timeSinceSampleChange - gCam.tickIntervalEst) * 0.35f;
        }

        CamSample sample;
        for (int i = 0; i < 3; ++i) {
            sample.org[i] = rawOrg[i];
            if (!gCam.splineQueue.empty()) {
                const float prevA = gCam.splineQueue.back().ang[i];
                sample.ang[i] = prevA + df3::camera::AngleDeltaDeg(rawAng[i], prevA);
            } else {
                sample.ang[i] = df3::camera::WrapAngle180(rawAng[i]);
            }
            gCam.lastRawCamOrg[i] = rawOrg[i];
            gCam.lastRawCamAng[i] = rawAng[i];
        }
        gCam.splineQueue.push_back(sample);
        while (gCam.splineQueue.size() > 8) {
            gCam.prevPopped = gCam.splineQueue.front();
            gCam.hasPrevPopped = true;
            gCam.splineQueue.pop_front();
        }
        gCam.hasRawCam = true;
        gCam.timeSinceSampleChange = 0.0f;
        gCam.sentHoldSample = false;
    } else {
        gCam.timeSinceSampleChange += dtSec;
        if (!gCam.sentHoldSample && gCam.splineQueue.size() >= 1 &&
            gCam.timeSinceSampleChange >= gCam.tickIntervalEst * 1.35f) {
            gCam.splineQueue.push_back(gCam.splineQueue.back());
            gCam.sentHoldSample = true;
        }
    }

    if (gCam.splineQueue.size() >= 2) {
        const int extra = std::max(0, static_cast<int>(gCam.splineQueue.size()) - 2);
        const float rate = (1.0f + 0.30f * static_cast<float>(extra)) / std::max(0.02f, gCam.tickIntervalEst);
        gCam.splineT += dtSec * rate;
        while (gCam.splineT >= 1.0f && gCam.splineQueue.size() > 2) {
            gCam.prevPopped = gCam.splineQueue.front();
            gCam.hasPrevPopped = true;
            gCam.splineQueue.pop_front();
            gCam.splineT -= 1.0f;
        }
        if (gCam.splineQueue.size() <= 2 && gCam.splineT > 1.0f) {
            gCam.splineT = 1.0f;
        }
    } else {
        gCam.splineT = 0.0f;
    }

    if (gCam.splineQueue.empty()) {
        for (int i = 0; i < 3; ++i) {
            outOrg[i] = rawOrg[i];
            outAng[i] = rawAng[i];
        }
        return;
    }

    if (gCam.splineQueue.size() == 1) {
        for (int i = 0; i < 3; ++i) {
            outOrg[i] = gCam.splineQueue[0].org[i];
            outAng[i] = df3::camera::WrapAngle180(gCam.splineQueue[0].ang[i]);
        }
        return;
    }

    const CamSample& p1 = gCam.splineQueue[0];
    const CamSample& p2 = gCam.splineQueue[1];
    const CamSample& p0 = gCam.hasPrevPopped ? gCam.prevPopped : p1;
    const CamSample& p3 = (gCam.splineQueue.size() >= 3) ? gCam.splineQueue[2] : p2;

    df3::camera::EvalCatmullRomVec3(p0.org, p1.org, p2.org, p3.org, gCam.splineT, outOrg);
    df3::camera::EvalCatmullRomAngles(p0.ang, p1.ang, p2.ang, p3.ang, gCam.splineT, outAng);
}

void ApplyCinematicDrift(float shotTimeSec, float fovXDeg, float trauma, float outAng[3])
{
    // CAM-02: TNG Steadicam breathing (0.14 Hz + 0.27 Hz), damped 0.4x on tight close-ups
    // and attenuated during explosion trauma shake.
    const float tightScale = (fovXDeg < 42.0f) ? 0.40f : 1.0f;
    const float traumaScale = std::clamp(1.0f - trauma * 1.4f, 0.0f, 1.0f);
    const float scale = tightScale * traumaScale;
    constexpr float kW1 = 2.0f * df3::camera::kPi * 0.14f;
    constexpr float kW2 = 2.0f * df3::camera::kPi * 0.27f;
    const float dPitch = (0.12f * std::sin(shotTimeSec * kW1) + 0.06f * std::sin(shotTimeSec * kW2 + 0.7f)) * scale;
    const float dYaw = (0.16f * std::cos(shotTimeSec * kW1 + 0.4f) + 0.08f * std::sin(shotTimeSec * kW2)) * scale;
    const float dRoll = (0.07f * std::sin(shotTimeSec * kW1 * 0.85f) + 0.03f * std::cos(shotTimeSec * kW2)) * scale;
    outAng[0] = df3::camera::WrapAngle180(outAng[0] + dPitch);
    outAng[1] = df3::camera::WrapAngle180(outAng[1] + dYaw);
    outAng[2] = df3::camera::WrapAngle180(outAng[2] + dRoll);
}

} // namespace

void CG_Camera_Init(intptr_t (*syscall)(const intptr_t*))
{
    gCamSyscall = syscall;
    CG_Camera_Reset();

    if (gCamSyscall) {
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarFov), reinterpret_cast<intptr_t>("cg_fov"),
                reinterpret_cast<intptr_t>("90"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("base 4:3 horizontal field of view"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarGunFov), reinterpret_cast<intptr_t>("cg_gun_fov"),
                reinterpret_cast<intptr_t>("70"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("first-person weapon viewmodel FOV"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarZoomFov), reinterpret_cast<intptr_t>("cg_zoomfov"),
                reinterpret_cast<intptr_t>("35"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("zoomed field of view override"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarCameraShake),
                reinterpret_cast<intptr_t>("cg_camerashake"), reinterpret_cast<intptr_t>("1.0"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("camera trauma shake and hit flinch scale (0 disables)"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarFovAspectAdjust),
                reinterpret_cast<intptr_t>("cg_fovAspectAdjust"), reinterpret_cast<intptr_t>("1"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("Hor+ FOV scaling across widescreen aspect ratios"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarCinematicDirector),
                reinterpret_cast<intptr_t>("cg_cinematicDirector"), reinterpret_cast<intptr_t>("2"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("TNG cutscene director (0 off, 1 unscripted only, 2 aggressive CAM-03)"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarFirstPersonModern),
                reinterpret_cast<intptr_t>("cg_firstPersonModern"), reinterpret_cast<intptr_t>("1"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("modern tactile FPS camera and weapon inertia (ENG-40)"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarFovViewmodel),
                reinterpret_cast<intptr_t>("cg_fovViewmodel"), reinterpret_cast<intptr_t>("65"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("dedicated first-person viewmodel FOV (ENG-40)"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarThirdPerson),
                reinterpret_cast<intptr_t>("cg_thirdperson"), reinterpret_cast<intptr_t>("0"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("enable context-aware third-person camera"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarThirdPersonFov),
                reinterpret_cast<intptr_t>("cg_thirdPersonFov"), reinterpret_cast<intptr_t>("63"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("third-person horizontal FOV baseline (ENG-40)"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarThirdPersonDynamic),
                reinterpret_cast<intptr_t>("cg_thirdPersonDynamic"), reinterpret_cast<intptr_t>("1"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("dynamic third-person framing and corridor probe"));
        CamTrap(CG_CVAR_REGISTER, reinterpret_cast<intptr_t>(&gCvarThirdPersonAutoAlpha),
                reinterpret_cast<intptr_t>("cg_thirdPersonAutoAlpha"), reinterpret_cast<intptr_t>("1"), CVAR_ARCHIVE,
                reinterpret_cast<intptr_t>("fade player body when third-person camera compresses"));
        gCvarsRegistered = true;
    }
}

void CG_Camera_Reset()
{
    gCam = CameraRuntimeState{};
}

void CG_Camera_ResetDialogueDirector()
{
    gCam.dialogueDirector.Reset();
}

bool CG_Camera_ShouldOverrideDialogueCam(const hz_sv::PlayerSnapshot& ps, const float speakerPos[3])
{
    if (!ps.valid || !speakerPos) {
        return false;
    }
    int mode = 2;
    if (gCvarsRegistered && gCamSyscall) {
        CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarCinematicDirector));
        mode = gCvarCinematicDirector.integer;
    }
    if (mode <= 0) {
        return false;
    }
    const bool inCut = (ps.cinematic || ps.useCamera || ps.letterbox > 0.01f);
    if (!inCut) {
        return false;
    }
    if (!ps.useCamera) {
        return true;
    }
    if (mode < 2) {
        return false;
    }
    // CAM-03: Override close/interior 4:3 retail dialogue .cam shots (<= 460u from speaker,
    // non-flyby FOV < 105 deg) while preserving wide space-ship flybys & CIN-03 space battles.
    if (ps.fov >= 105.0f) {
        return false;
    }
    const float camDist = Dist3(ps.cameraOrigin, speakerPos);
    return (camDist <= 460.0f);
}

bool CG_Camera_ApplyDialogueDirector(const df3::camera::TngDialogueInput& in, int viewportWidth, int viewportHeight,
                                     CameraFrameOutput& ioCam)
{
    bool enabled = true;
    bool aspectAdjust = true;
    if (gCvarsRegistered && gCamSyscall) {
        CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarCinematicDirector));
        CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarFovAspectAdjust));
        enabled = (gCvarCinematicDirector.integer != 0);
        aspectAdjust = (gCvarFovAspectAdjust.integer != 0);
    }
    if (!enabled) {
        gCam.dialogueDirector.Reset();
        return false;
    }
    df3::camera::TngDialogueShot shot{};
    if (!gCam.dialogueDirector.Evaluate(in, shot)) {
        return false;
    }
    for (int k = 0; k < 3; ++k) {
        ioCam.viewOrg[k] = shot.origin[k];
        ioCam.viewAng[k] = shot.angles[k];
    }
    ApplyCinematicDrift(gCam.accumTimeSec, shot.fovX16x9, gCam.trauma, ioCam.viewAng);
    ioCam.baseFovDeg = shot.base43Fov;
    df3::camera::ComputeHorPlusFov(shot.base43Fov, viewportWidth, viewportHeight, aspectAdjust, ioCam.fovX, ioCam.fovY);
    if (shot.hardCut) {
        ioCam.hardCut = true;
    }
    for (int k = 0; k < 3; ++k) {
        gCam.lastOutputOrg[k] = ioCam.viewOrg[k];
        gCam.lastOutputAng[k] = ioCam.viewAng[k];
    }
    gCam.lastOutputFov = shot.base43Fov;
    return true;
}

void CG_Camera_TriggerWeaponKick(float strength)
{
    TriggerWeaponKickInternal(strength);
}

void CG_Camera_AddTrauma(float amount)
{
    if (!std::isfinite(amount) || !(amount > 0.0f)) {
        return;
    }
    gCam.trauma = std::clamp(gCam.trauma + amount, 0.0f, 1.0f);
}

void CG_Camera_EvaluateFrame(const hz_sv::PlayerSnapshot& ps, int viewportWidth, int viewportHeight, float dtSec,
                             int64_t timeUs, CameraFrameOutput& outCam)
{
    (void)timeUs;
    outCam = CameraFrameOutput{};
    const float dt = (std::isfinite(dtSec) && dtSec > 0.0f) ? std::min(dtSec, 0.1f) : 0.0f;
    gCam.accumTimeSec += dt;

    float cvarFov = 90.0f;
    float cvarGunFov = df3_gcam::kDefaultViewmodelFov;
    float cvarZoomFov = 35.0f;
    float shakeScale = 1.0f;
    bool aspectAdjust = true;
    bool fpsModern = true;
    ReadCvars(cvarFov, cvarGunFov, cvarZoomFov, shakeScale, aspectAdjust, fpsModern);
    gCam.fpsRigActive = fpsModern;

    outCam.gunFovDeg = cvarGunFov;

    if (!ps.valid) {
        outCam.baseFovDeg = cvarFov;
        df3::camera::ComputeHorPlusFov(cvarFov, viewportWidth, viewportHeight, aspectAdjust, outCam.fovX, outCam.fovY);
        outCam.zoomSensitivityScale = 1.0f;
        return;
    }

    const uint32_t pmFlags = static_cast<uint32_t>(ps.pmFlags);
    const bool teleported = !gCam.hasPrevPs || ((pmFlags & kPmFlagTimeTeleport) != 0) ||
                            (Dist3(ps.origin, gCam.prevOrigin) > 128.0f);

    const float targetFov = ComputeTargetFov(ps, cvarFov, cvarZoomFov);
    if (!gCam.hasPrevPs) {
        gCam.smoothFov = targetFov;
        gCam.smoothViewheight = ps.viewheight;
        outCam.hardCut = true;
    } else {
        const float fovAlpha = df3::camera::ExpSmoothingAlpha(dt, 0.075f);
        gCam.smoothFov += (targetFov - gCam.smoothFov) * fovAlpha;
        if (teleported && !ps.useCamera) {
            outCam.hardCut = true;
            gCam.stepOffset = 0.0f;
            gCam.smoothViewheight = ps.viewheight;
        }
    }

    // Detect cutscene entry/exit transitions.
    if (gCam.hasPrevPs && ps.useCamera && !gCam.wasUseCamera) {
        ResetCutsceneSpline();
        gCam.cutsceneShotTimeSec = 0.0f;
        gCam.cutsceneDollyPushDeg = 0.0f;
        gCam.stepOffset = 0.0f;
        gCam.exitBlendRemain = 0.0f;
        float maxEntryAngDelta = 0.0f;
        for (int i = 0; i < 3; ++i) {
            maxEntryAngDelta = std::max(
                maxEntryAngDelta,
                std::fabs(df3::camera::AngleDeltaDeg(ps.cameraAngles[i], gCam.lastOutputAng[i])));
        }
        if (Dist3(ps.cameraOrigin, gCam.lastOutputOrg) > 32.0f || maxEntryAngDelta > 20.0f) {
            outCam.hardCut = true;
        }
    }

    if (gCam.hasPrevPs && !ps.useCamera && gCam.wasUseCamera) {
        ResetCutsceneSpline();
        gCam.cutsceneShotTimeSec = 0.0f;
        gCam.cutsceneDollyPushDeg = 0.0f;
        gCam.smoothViewheight = ps.viewheight;
        float liveEye[3] = {ps.origin[0], ps.origin[1], ps.origin[2] + ps.viewheight};
        if (!teleported && Dist3(gCam.lastOutputOrg, liveEye) <= 256.0f) {
            gCam.exitBlendDuration = 0.35f;
            gCam.exitBlendRemain = 0.35f;
            for (int i = 0; i < 3; ++i) {
                gCam.exitStartOrg[i] = gCam.lastOutputOrg[i];
                gCam.exitStartAng[i] = gCam.lastOutputAng[i];
            }
            gCam.exitStartFov = gCam.lastOutputFov;
        } else {
            gCam.exitBlendRemain = 0.0f;
            outCam.hardCut = true;
        }
    }

    // Weapon fire detection from snapshot ammo counters.
    if (gCam.hasPrevPs && !ps.useCamera && !ps.weaponName.empty() && ps.weaponName == gCam.prevWeaponName) {
        const bool firedShots = (ps.maxShotsLeft > 0 && gCam.prevShotsLeft > 0 && ps.shotsLeft < gCam.prevShotsLeft);
        const bool firedClip = (ps.maxClipAmmo > 0 && gCam.prevClipAmmo > 0 && ps.clipAmmo < gCam.prevClipAmmo);
        const bool firedAmmo =
            (ps.maxShotsLeft <= 0 && ps.maxClipAmmo <= 0 && gCam.prevAmmo > 0 && ps.ammo >= 0 && ps.ammo < gCam.prevAmmo);
        if (firedShots || firedClip || firedAmmo) {
            TriggerWeaponKickInternal(1.0f);
        }
    }

    // Damage flinch & trauma detection.
    if (gCam.hasPrevPs && !ps.useCamera && ps.health > 0) {
        const int healthLoss = gCam.prevHealth - ps.health;
        const uint32_t newDmgFlags = (pmFlags & ~gCam.prevPmFlags) & kPmFlagDamageMask;
        if (healthLoss > 0 || newDmgFlags != 0) {
            const float mag =
                (healthLoss > 0) ? std::clamp(static_cast<float>(healthLoss) / 30.0f, 0.30f, 1.0f) : 0.45f;
            const uint32_t dirMask = (newDmgFlags != 0) ? newDmgFlags : (pmFlags & kPmFlagDamageMask);

            float pitchImpulse = 0.0f;
            float rollImpulse = 0.0f;
            if (dirMask & kPmFlagDamageFront) {
                pitchImpulse -= 22.0f * mag;
            }
            if (dirMask & kPmFlagDamageBack) {
                pitchImpulse += 20.0f * mag;
            }
            if (dirMask & kPmFlagDamageLeft) {
                rollImpulse += 24.0f * mag;
            }
            if (dirMask & kPmFlagDamageRight) {
                rollImpulse -= 24.0f * mag;
            }
            if (dirMask == 0) {
                gCam.flinchSign = -gCam.flinchSign;
                pitchImpulse -= 16.0f * mag;
                rollImpulse += 14.0f * mag * gCam.flinchSign;
            }
            gCam.flinchPitchVel += pitchImpulse;
            gCam.flinchRollVel += rollImpulse;
            CG_Camera_AddTrauma(0.45f * mag);
        }
    }

    // Advance shared springs & trauma decay.
    df3::camera::StepCriticallyDampedSpring(gCam.camKickPitchPos, gCam.camKickPitchVel, 0.0f, 22.0f, dt);
    df3::camera::StepCriticallyDampedSpring(gCam.camKickYawPos, gCam.camKickYawVel, 0.0f, 22.0f, dt);
    df3::camera::StepCriticallyDampedSpring(gCam.vmKickBackPos, gCam.vmKickBackVel, 0.0f, 24.0f, dt);
    df3::camera::StepCriticallyDampedSpring(gCam.vmKickPitchPos, gCam.vmKickPitchVel, 0.0f, 24.0f, dt);
    df3::camera::StepCriticallyDampedSpring(gCam.flinchPitchPos, gCam.flinchPitchVel, 0.0f, 18.0f, dt);
    df3::camera::StepCriticallyDampedSpring(gCam.flinchRollPos, gCam.flinchRollVel, 0.0f, 18.0f, dt);
    df3::camera::StepCriticallyDampedSpring(gCam.landDipPos, gCam.landDipVel, 0.0f, 19.0f, dt);
    df3::camera::StepCriticallyDampedSpring(gCam.landPitchPos, gCam.landPitchVel, 0.0f, 19.0f, dt);
    df3::camera::StepCriticallyDampedSpring(gCam.vmHeaveZPos, gCam.vmHeaveZVel, 0.0f, 17.0f, dt);
    df3::camera::StepCriticallyDampedSpring(gCam.vmHeavePitchPos, gCam.vmHeavePitchVel, 0.0f, 17.0f, dt);
    gCam.trauma = std::max(0.0f, gCam.trauma - dt * 1.65f);

    float effectiveFov = gCam.smoothFov;
    float velAlongUp = ps.velocity[2];
    if (ps.useCamera) {
        EvaluateCutsceneSpline(ps, dt, outCam.viewOrg, outCam.viewAng, outCam.hardCut);
        if (outCam.hardCut) {
            gCam.smoothFov = targetFov;
            effectiveFov = targetFov;
            gCam.cutsceneShotTimeSec = 0.0f;
            gCam.cutsceneDollyPushDeg = 0.0f;
        }
        gCam.cutsceneShotTimeSec += dt;

        // FIX-08: Respect hand-authored EF2 .cam paths and FOV ramps (e.g. Borg Sphere
        // 90->150->175 flybys) without injecting synthetic drift or FOV push jitter.
        gCam.cutsceneDollyPushDeg = 0.0f;
        gCam.lastScriptFov = ps.fov;
        effectiveFov = std::clamp(effectiveFov, 20.0f, 170.0f);
    } else {
        // ZEROG-02: Parallel-transport magUpQuat toward ps.magNormal before computing groundedness/bob
        // so wall/ceiling mag-boot walking projects velocity onto the local surfaceUp tangent plane.
        float targetUpQuat[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        if (ps.zeroGMode != 0) {
            if (teleported || !gCam.hasPrevPs) {
                df3::camera::BuildUpAlignmentQuatXYZW(ps.magNormal, targetUpQuat);
            } else {
                df3::camera::TransportUpQuatXYZW(gCam.magUpQuat, ps.magNormal, targetUpQuat);
            }
        }
        if (teleported || !gCam.hasPrevPs) {
            for (int k = 0; k < 4; ++k) {
                gCam.magUpQuat[k] = targetUpQuat[k];
            }
        } else {
            const float upAlpha = df3::camera::ExpSmoothingAlpha(dt, 0.14f);
            float blendedUp[4];
            df3_cam::QuatSlerp(gCam.magUpQuat, targetUpQuat, upAlpha, blendedUp);
            for (int k = 0; k < 4; ++k) {
                gCam.magUpQuat[k] = blendedUp[k];
            }
        }
        const bool nonVerticalUp = (std::fabs(gCam.magUpQuat[3]) < 0.99995f);
        float magUp[3] = {0.0f, 0.0f, 1.0f};
        if (nonVerticalUp) {
            constexpr float kWorldUp[3] = {0.0f, 0.0f, 1.0f};
            df3::camera::RotateVecByQuatXYZW(gCam.magUpQuat, kWorldUp, magUp);
        }
        for (int k = 0; k < 3; ++k) {
            outCam.magUp[k] = magUp[k];
        }

        velAlongUp = ps.velocity[0] * magUp[0] + ps.velocity[1] * magUp[1] + ps.velocity[2] * magUp[2];
        const float tangVel[3] = {
            ps.velocity[0] - magUp[0] * velAlongUp,
            ps.velocity[1] - magUp[1] * velAlongUp,
            ps.velocity[2] - magUp[2] * velAlongUp,
        };

        // 1. Stair-stepping & crouch height smoothing.
        if (gCam.hasPrevPs) {
            const float dx = ps.origin[0] - gCam.prevOrigin[0];
            const float dy = ps.origin[1] - gCam.prevOrigin[1];
            const float horizDist = std::sqrt(dx * dx + dy * dy);
            gCam.stepOffset = df3::camera::DecayStairStepOffset(
                gCam.stepOffset, gCam.prevOrigin[2], ps.origin[2], horizDist, velAlongUp, teleported, dt, 0.12f);
        } else {
            gCam.stepOffset = 0.0f;
        }
        gCam.smoothViewheight =
            df3::camera::StepCrouchHeight(gCam.smoothViewheight, ps.viewheight, teleported, dt, 0.055f);

        // 2. Groundedness, jump/land dip, Figure-8 walk bob & strafe roll.
        const bool noGrav = (pmFlags & kPmFlagNoGravity) != 0;
        const bool airborneNow = !noGrav && (std::fabs(velAlongUp) > 75.0f);
        if (gCam.hasPrevPs && !teleported && !noGrav) {
            if (velAlongUp > 150.0f && gCam.prevVelZ <= 150.0f) {
                gCam.landDipVel += 7.0f;
                gCam.vmHeaveZVel -= 5.0f;
            } else if (gCam.wasAirborne && gCam.prevVelZ < -110.0f && velAlongUp >= -40.0f &&
                       gCam.airTimeSec > 0.08f) {
                const float impact = std::clamp((-gCam.prevVelZ - 110.0f) / 450.0f, 0.15f, 1.0f);
                gCam.landDipVel -= 38.0f * impact;
                gCam.landPitchVel += 12.0f * impact;
                gCam.vmHeaveZVel -= 14.0f * impact;
                gCam.vmHeavePitchVel += 18.0f * impact;
                df3_gcam::TriggerFpsLanding(gCam.fpsRig, -14.0f * impact);
                if (impact > 0.65f) {
                    CG_Camera_AddTrauma((impact - 0.65f) * 0.35f);
                }
            }
        }
        if (airborneNow) {
            gCam.wasAirborne = true;
            gCam.airTimeSec += dt;
        } else {
            gCam.wasAirborne = false;
            gCam.airTimeSec = 0.0f;
        }

        const float targetGround = (std::fabs(velAlongUp) < 65.0f && !noGrav) ? 1.0f : 0.0f;
        gCam.groundedFactor += (targetGround - gCam.groundedFactor) * df3::camera::ExpSmoothingAlpha(dt, 0.06f);

        const float horizSpeed =
            std::sqrt(tangVel[0] * tangVel[0] + tangVel[1] * tangVel[1] + tangVel[2] * tangVel[2]);
        const float speedNorm = std::clamp(horizSpeed / 300.0f, 0.0f, 1.25f);
        const float bobFreqHz = 1.75f + 0.65f * std::clamp(horizSpeed / 350.0f, 0.0f, 1.0f);
        gCam.bobPhase += dt * bobFreqHz * (2.0f * df3::camera::kPi);
        if (gCam.bobPhase > 200.0f * df3::camera::kPi) {
            gCam.bobPhase = std::fmod(gCam.bobPhase, 2.0f * df3::camera::kPi);
        }
        const float targetBobAmp = speedNorm * gCam.groundedFactor;
        gCam.bobAmpSmooth += (targetBobAmp - gCam.bobAmpSmooth) * df3::camera::ExpSmoothingAlpha(dt, 0.08f);

        // REF-01: Smooth sub-tick first-person origin + full-rate live look angles so
        // 60-240 FPS movement, look, weapon sway, and visor lag never step at 20 Hz.
        float renderOrg[3] = {ps.origin[0], ps.origin[1], ps.origin[2]};
        if (ps.hasPrevOrigin && !teleported && Dist3(ps.prevOrigin, ps.origin) <= 128.0f) {
            const float a = std::clamp(ps.tickAlpha, 0.0f, 1.0f);
            for (int i = 0; i < 3; ++i) {
                renderOrg[i] = ps.prevOrigin[i] + (ps.origin[i] - ps.prevOrigin[i]) * a;
            }
        }
        const float* activeAng = (!ps.cinematic && ps.hasLiveViewAngles) ? ps.liveViewAngles : ps.viewangles;

        float eyeAxis[3][3];
        if (nonVerticalUp) {
            float localQ[4], worldQ[4];
            df3_cam::QuakeEulerDegToQuat(activeAng, localQ);
            df3_cam::QuatMultiply(gCam.magUpQuat, localQ, worldQ);
            df3::camera::QuatToViewAxisXYZW(worldQ, eyeAxis);
        } else {
            CamAnglesToAxis(activeAng, eyeAxis);
        }
        const float rightVec[3] = {-eyeAxis[1][0], -eyeAxis[1][1], -eyeAxis[1][2]};
        const float sideVel =
            ps.velocity[0] * rightVec[0] + ps.velocity[1] * rightVec[1] + ps.velocity[2] * rightVec[2];
        const float targetStrafeRoll = std::clamp(sideVel / 320.0f, -1.0f, 1.0f) * 1.4f;
        gCam.strafeRoll += (targetStrafeRoll - gCam.strafeRoll) * df3::camera::ExpSmoothingAlpha(dt, 0.085f);

        // MOV-01: Smooth tactical slide camera drop (-18u along up) and subtle roll (~5.0 deg).
        const bool ducked = (pmFlags & kPmFlagDucked) != 0;
        const bool canSlideSurface = (ps.zeroGMode != 2) && ((ps.zeroGMode == 1) || (!noGrav && std::fabs(velAlongUp) < 65.0f));
        const float slideSpeedThresh = gCam.slideActive ? 155.0f : 220.0f;
        const bool slidingNow = ducked && canSlideSurface && !ps.cinematic && (horizSpeed >= slideSpeedThresh);
        if (slidingNow && !gCam.slideActive) {
            gCam.slideRollSign = (sideVel < -10.0f) ? -1.0f : 1.0f;
        }
        gCam.slideActive = slidingNow;
        if (teleported) {
            gCam.slideFrac = slidingNow ? 1.0f : 0.0f;
        } else {
            const float slideAlpha = df3::camera::ExpSmoothingAlpha(dt, slidingNow ? 0.065f : 0.095f);
            gCam.slideFrac += ((slidingNow ? 1.0f : 0.0f) - gCam.slideFrac) * slideAlpha;
            if (gCam.slideFrac < 1e-4f) {
                gCam.slideFrac = 0.0f;
            }
        }
        outCam.isSliding = gCam.slideActive;
        outCam.slideFrac = gCam.slideFrac;

        const bool zoomed = (pmFlags & kPmFlagZoom) != 0;
        const float bobZoomScale = (zoomed ? 0.20f : 1.0f) * (1.0f - 0.85f * gCam.slideFrac);
        const float camBobZ = std::sin(gCam.bobPhase * 2.0f) * 0.36f * gCam.bobAmpSmooth * bobZoomScale;
        const float camBobRight = std::sin(gCam.bobPhase) * 0.18f * gCam.bobAmpSmooth * bobZoomScale;
        const float slideDropZ = -18.0f * gCam.slideFrac;
        const float slideRollDeg = 5.0f * gCam.slideFrac * gCam.slideRollSign;
        const float eyeAlongUp = gCam.smoothViewheight + gCam.stepOffset + gCam.landDipPos + camBobZ + slideDropZ;

        outCam.viewOrg[0] = renderOrg[0] + rightVec[0] * camBobRight + magUp[0] * eyeAlongUp;
        outCam.viewOrg[1] = renderOrg[1] + rightVec[1] * camBobRight + magUp[1] * eyeAlongUp;
        outCam.viewOrg[2] = renderOrg[2] + rightVec[2] * camBobRight + magUp[2] * eyeAlongUp;

        // 3. Angles: strafe roll + bob cadence + landing pitch + weapon kick + flinch + trauma shake.
        const float camBobPitch = std::cos(gCam.bobPhase * 2.0f) * 0.16f * gCam.bobAmpSmooth * bobZoomScale;
        const float camBobRoll = std::sin(gCam.bobPhase) * 0.22f * gCam.bobAmpSmooth * bobZoomScale;

        float traumaPitch = 0.0f;
        float traumaYaw = 0.0f;
        float traumaRoll = 0.0f;
        float traumaOff[3] = {0.0f, 0.0f, 0.0f};
        if (shakeScale > 0.0f && gCam.trauma > 1e-4f) {
            const float shake = (gCam.trauma * gCam.trauma) * shakeScale;
            const float t = gCam.accumTimeSec;
            traumaPitch = 2.4f * shake * std::sin(t * 31.7f) * std::cos(t * 17.3f);
            traumaYaw = 2.0f * shake * std::sin(t * 47.3f + 1.1f);
            traumaRoll = 3.0f * shake * std::sin(t * 61.1f + 2.4f);
            traumaOff[0] = 0.8f * shake * std::sin(t * 53.9f);
            traumaOff[1] = 0.8f * shake * std::cos(t * 41.2f);
            traumaOff[2] = 0.9f * shake * std::sin(t * 37.6f + 0.7f);
            for (int i = 0; i < 3; ++i) {
                outCam.viewOrg[i] += traumaOff[i];
            }
        }

        const float flinchZoomDamp = (shakeScale > 0.0f) ? shakeScale : 0.0f;
        outCam.viewAng[0] = activeAng[0] + camBobPitch + gCam.landPitchPos + gCam.camKickPitchPos +
                            gCam.flinchPitchPos * flinchZoomDamp + traumaPitch;
        outCam.viewAng[1] = activeAng[1] + gCam.camKickYawPos + traumaYaw;
        outCam.viewAng[2] = activeAng[2] + gCam.strafeRoll + slideRollDeg + camBobRoll +
                            gCam.flinchRollPos * flinchZoomDamp + traumaRoll;

        // 4. Cutscene exit blend back into player eyes (0.35s EaseInOut + quaternion slerp, ENG-37).
        if (gCam.exitBlendRemain > 0.0f) {
            gCam.exitBlendRemain = std::max(0.0f, gCam.exitBlendRemain - dt);
            const float alpha = 1.0f - (gCam.exitBlendRemain / std::max(0.05f, gCam.exitBlendDuration));
            float blendedOrg[3], blendedAng[3];
            float blendedFov = effectiveFov;
            df3_cam::EvalBlendPose(gCam.exitStartOrg, gCam.exitStartAng, gCam.exitStartFov, outCam.viewOrg,
                                   outCam.viewAng, effectiveFov, alpha, blendedOrg, blendedAng, blendedFov);
            for (int i = 0; i < 3; ++i) {
                outCam.viewOrg[i] = blendedOrg[i];
                outCam.viewAng[i] = blendedAng[i];
            }
            effectiveFov = blendedFov;
            outCam.inCutsceneBlend = (gCam.exitBlendRemain > 0.0f);
        }

        if (fpsModern && !ps.cinematic) {
            df3_gcam::FpsCamInput fpsIn{};
            if (gCam.hasPrevPs && !teleported) {
                fpsIn.lookYawDeltaDeg =
                    std::clamp(df3::camera::AngleDeltaDeg(activeAng[1], gCam.prevViewAngles[1]), -18.0f, 18.0f);
                fpsIn.lookPitchDeltaDeg =
                    std::clamp(df3::camera::AngleDeltaDeg(activeAng[0], gCam.prevViewAngles[0]), -18.0f, 18.0f);
            }
            fpsIn.xyspeed = horizSpeed;
            fpsIn.leftVel =
                ps.velocity[0] * eyeAxis[1][0] + ps.velocity[1] * eyeAxis[1][1] + ps.velocity[2] * eyeAxis[1][2];
            fpsIn.bobfracsin = std::fabs(std::sin(gCam.bobPhase));
            fpsIn.bobcycle = static_cast<int>(gCam.bobPhase / df3::camera::kPi);
            fpsIn.onGround = (gCam.groundedFactor > 0.5f);
            fpsIn.isSprinting = (horizSpeed > 260.0f && fpsIn.onGround && !zoomed);
            fpsIn.isZoomed = zoomed;
            fpsIn.isFiring = (gCam.lastKickTimeSec >= 0.0f && (gCam.accumTimeSec - gCam.lastKickTimeSec) < 0.20f);
            df3_gcam::FpsCamOutput fpsCamOut{};
            df3_gcam::StepFpsRig(gCam.fpsRig, fpsIn, dt, fpsCamOut, gCam.fpsWeapOut);
            if (!outCam.inCutsceneBlend) {
                effectiveFov = std::clamp(effectiveFov + fpsCamOut.fovDelta, 20.0f, 130.0f);
            }
        } else if (teleported) {
            gCam.fpsRig.Reset();
            gCam.fpsWeapOut = df3_gcam::FpsWeaponOutput{};
        }

        if (ps.cinematic) {
            float estFx = effectiveFov, estFy = 40.0f;
            df3::camera::ComputeHorPlusFov(effectiveFov, viewportWidth, viewportHeight, aspectAdjust, estFx, estFy);
            ApplyCinematicDrift(gCam.accumTimeSec, estFx, gCam.trauma, outCam.viewAng);
        }

        // ZEROG-02: keep full orthonormal viewAxis active even during inCutsceneBlend so Zero-G never snaps upright.
        if (nonVerticalUp) {
            float localQ[4], finalQ[4];
            df3_cam::QuakeEulerDegToQuat(outCam.viewAng, localQ);
            df3_cam::QuatMultiply(gCam.magUpQuat, localQ, finalQ);
            df3::camera::QuatToViewAxisXYZW(finalQ, outCam.viewAxis);
            outCam.hasViewAxis = true;
        }
    }

    // Update viewmodel mouse-delta sway spring from full-rate live look angles.
    const float* swayAng = (!ps.cinematic && !ps.useCamera && ps.hasLiveViewAngles) ? ps.liveViewAngles : ps.viewangles;
    if (gCam.hasPrevPs && !teleported && !ps.useCamera) {
        const float dYaw = std::clamp(df3::camera::AngleDeltaDeg(swayAng[1], gCam.prevViewAngles[1]), -12.0f, 12.0f);
        const float dPitch =
            std::clamp(df3::camera::AngleDeltaDeg(swayAng[0], gCam.prevViewAngles[0]), -12.0f, 12.0f);
        gCam.vmSwayYawPos = std::clamp(gCam.vmSwayYawPos - dYaw * 0.28f, -3.5f, 3.5f);
        gCam.vmSwayPitchPos = std::clamp(gCam.vmSwayPitchPos - dPitch * 0.28f, -3.0f, 3.0f);
    } else if (teleported || ps.useCamera) {
        gCam.vmSwayYawPos = gCam.vmSwayYawVel = 0.0f;
        gCam.vmSwayPitchPos = gCam.vmSwayPitchVel = 0.0f;
    }
    df3::camera::StepCriticallyDampedSpring(gCam.vmSwayYawPos, gCam.vmSwayYawVel, 0.0f, 16.0f, dt);
    df3::camera::StepCriticallyDampedSpring(gCam.vmSwayPitchPos, gCam.vmSwayPitchVel, 0.0f, 16.0f, dt);

    // Hor+ FOV & focal-plane zoom sensitivity.
    outCam.baseFovDeg = effectiveFov;
    df3::camera::ComputeHorPlusFov(effectiveFov, viewportWidth, viewportHeight, aspectAdjust, outCam.fovX, outCam.fovY);
    outCam.zoomSensitivityScale = df3::camera::ComputeZoomSensitivityScale(effectiveFov, cvarFov);

    if (gCamSyscall) {
        int32_t sensInt = 0;
        std::memcpy(&sensInt, &outCam.zoomSensitivityScale, sizeof(sensInt));
        CamTrap(CG_SETUSERCMDVALUE, 0, static_cast<intptr_t>(sensInt), 0, 0);
    }

    // Store frame history.
    gCam.hasPrevPs = true;
    for (int i = 0; i < 3; ++i) {
        gCam.prevOrigin[i] = ps.origin[i];
        gCam.prevViewAngles[i] = swayAng[i];
        gCam.lastOutputOrg[i] = outCam.viewOrg[i];
        gCam.lastOutputAng[i] = outCam.viewAng[i];
    }
    gCam.lastOutputFov = effectiveFov;
    gCam.prevVelZ = velAlongUp;
    gCam.prevHealth = ps.health;
    gCam.prevPmFlags = pmFlags;
    gCam.prevShotsLeft = ps.shotsLeft;
    gCam.prevClipAmmo = ps.clipAmmo;
    gCam.prevAmmo = ps.ammo;
    gCam.prevWeaponName = ps.weaponName;
    gCam.wasUseCamera = ps.useCamera;
}

void CG_Camera_ComputeViewmodelPose(const hz_sv::PlayerSnapshot& ps, const CameraFrameOutput& cam,
                                    const float viewAxis[3][3], float dtSec, float outOrigin[3], float outAxis[3][3])
{
    if (!std::isfinite(dtSec)) {
        dtSec = 0.0f;
    }
    (void)dtSec;
    const float gunFovFwd = df3::camera::ComputeGunFovForwardOffset(cam.baseFovDeg, cam.gunFovDeg);

    if (gCam.fpsRigActive) {
        const auto& w = gCam.fpsWeapOut;
        const float fwdOffset = gunFovFwd + w.fwdOffset;
        const float leftOffset = w.leftOffset;
        const float upOffset = w.upOffset;
        for (int i = 0; i < 3; ++i) {
            outOrigin[i] = cam.viewOrg[i] + viewAxis[0][i] * fwdOffset + viewAxis[1][i] * leftOffset +
                           viewAxis[2][i] * upOffset;
        }
        const float localAngles[3] = {w.pitchDelta, w.yawDelta, w.rollDelta};
        float localAxis[3][3];
        CamAnglesToAxis(localAngles, localAxis);
        CamMulAxis3x3(localAxis, viewAxis, outAxis);
        return;
    }

    const bool zoomed = ps.valid && ((static_cast<uint32_t>(ps.pmFlags) & kPmFlagZoom) != 0);
    const float zoomDamp = zoomed ? 0.25f : 1.0f;

    // 1. Figure-8 walk/sprint bob + landing heave + gun FOV forward compensation + recoil kickback.
    const float bobY = std::cos(gCam.bobPhase) * 0.42f * gCam.bobAmpSmooth * zoomDamp;
    const float bobZ = std::sin(gCam.bobPhase * 2.0f) * 0.50f * gCam.bobAmpSmooth * zoomDamp;

    const float swayRight = -gCam.vmSwayYawPos * 0.28f * zoomDamp;
    const float swayUp = -gCam.vmSwayPitchPos * 0.22f * zoomDamp;
    const float fwdOffset = gunFovFwd - gCam.vmKickBackPos;
    const float leftOffset = bobY - swayRight;
    const float upOffset = bobZ + gCam.vmHeaveZPos + swayUp + gCam.vmKickBackPos * 0.18f;

    for (int i = 0; i < 3; ++i) {
        outOrigin[i] = cam.viewOrg[i] + viewAxis[0][i] * fwdOffset + viewAxis[1][i] * leftOffset +
                       viewAxis[2][i] * upOffset;
    }

    // 2. Orthonormal viewmodel orientation with spring sway, landing pitch, and muzzle climb.
    const float localAngles[3] = {
        gCam.vmSwayPitchPos * zoomDamp + gCam.vmHeavePitchPos + gCam.vmKickPitchPos,
        gCam.vmSwayYawPos * zoomDamp,
        gCam.vmSwayYawPos * 0.65f * zoomDamp + std::sin(gCam.bobPhase) * 0.60f * gCam.bobAmpSmooth * zoomDamp,
    };
    float localAxis[3][3];
    CamAnglesToAxis(localAngles, localAxis);
    CamMulAxis3x3(localAxis, viewAxis, outAxis);
}

bool CG_Camera_ApplyThirdPerson(const hz_sv::PlayerSnapshot& ps, CameraWallTraceFn traceWall, void* traceUser,
                                int viewportWidth, int viewportHeight, float dtSec, CameraFrameOutput& ioCam)
{
    bool tpsEnabled = false;
    float tpsBaseFov = df3_gcam::kDefaultTpsFov;
    bool tpsDynamic = true;
    bool tpsAutoAlpha = true;
    bool aspectAdjust = true;
    if (gCvarsRegistered && gCamSyscall) {
        CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarThirdPerson));
        CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarThirdPersonFov));
        CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarThirdPersonDynamic));
        CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarThirdPersonAutoAlpha));
        CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarFovAspectAdjust));
        tpsEnabled = (gCvarThirdPerson.integer != 0);
        tpsBaseFov = std::clamp(gCvarThirdPersonFov.value > 1.0f ? gCvarThirdPersonFov.value : df3_gcam::kDefaultTpsFov,
                                45.0f, 100.0f);
        tpsDynamic = (gCvarThirdPersonDynamic.integer != 0);
        tpsAutoAlpha = (gCvarThirdPersonAutoAlpha.integer != 0);
        aspectAdjust = (gCvarFovAspectAdjust.integer != 0);
    }

    const float dt = (std::isfinite(dtSec) && dtSec > 0.0f) ? std::min(dtSec, 0.1f) : 0.0f;
    const bool zoomed = ps.valid && ((static_cast<uint32_t>(ps.pmFlags) & kPmFlagZoom) != 0);
    const bool active = tpsEnabled && ps.valid && !ps.useCamera && !ps.cinematic && !zoomed;

    if (!active) {
        if (gCam.wasThirdPerson && ps.valid && !ps.useCamera && !ps.cinematic) {
            gCam.viewModeBlend.Start(gCam.lastOutputOrg, gCam.lastOutputAng, gCam.lastOutputFov, 0.28f);
        }
        gCam.wasThirdPerson = false;
        gCam.tpsHasFocus = false;
        gCam.tpsCollision.Reset();
        gCam.tpsInterior.Reset();
        if (gCam.viewModeBlend.active && ps.valid && !ps.useCamera && !ps.cinematic) {
            float bOrg[3], bAng[3], bFov = ioCam.baseFovDeg;
            if (gCam.viewModeBlend.Eval(ioCam.viewOrg, ioCam.viewAng, ioCam.baseFovDeg, dt, bOrg, bAng, bFov)) {
                for (int i = 0; i < 3; ++i) {
                    ioCam.viewOrg[i] = bOrg[i];
                    ioCam.viewAng[i] = bAng[i];
                }
                ioCam.baseFovDeg = bFov;
                df3::camera::ComputeHorPlusFov(bFov, viewportWidth, viewportHeight, aspectAdjust, ioCam.fovX,
                                               ioCam.fovY);
            }
        }
        return false;
    }

    if (!gCam.wasThirdPerson) {
        gCam.viewModeBlend.Start(gCam.lastOutputOrg, gCam.lastOutputAng, gCam.lastOutputFov, 0.28f);
        gCam.tpsCam.Reset();
        gCam.tpsCollision.Reset();
        gCam.tpsInterior.Reset();
        gCam.tpsHasFocus = false;
        gCam.wasThirdPerson = true;
    }

    const bool nonVerticalUp = (std::fabs(gCam.magUpQuat[3]) < 0.99995f);
    float magUp[3] = {0.0f, 0.0f, 1.0f};
    if (nonVerticalUp) {
        constexpr float kWorldUp[3] = {0.0f, 0.0f, 1.0f};
        df3::camera::RotateVecByQuatXYZW(gCam.magUpQuat, kWorldUp, magUp);
    }

    float viewAxis[3][3];
    if (nonVerticalUp) {
        float localQ[4], worldQ[4];
        df3_cam::QuakeEulerDegToQuat(ps.viewangles, localQ);
        df3_cam::QuatMultiply(gCam.magUpQuat, localQ, worldQ);
        df3::camera::QuatToViewAxisXYZW(worldQ, viewAxis);
    } else {
        CamAnglesToAxis(ps.viewangles, viewAxis);
    }
    const float focusTarget[3] = {
        ps.origin[0] + magUp[0] * gCam.smoothViewheight,
        ps.origin[1] + magUp[1] * gCam.smoothViewheight,
        ps.origin[2] + magUp[2] * gCam.smoothViewheight,
    };
    if (!gCam.tpsHasFocus || ioCam.hardCut) {
        for (int i = 0; i < 3; ++i) {
            gCam.tpsCurFocus[i] = focusTarget[i];
        }
        gCam.tpsHasFocus = true;
    } else {
        df3_gcam::StepCameraDampToward(gCam.tpsCurFocus, focusTarget, 0.50f, dt * 1000.0f, 50.0f);
    }

    bool tightInterior = false;
    if (tpsDynamic && traceWall) {
        auto probeDist = [&](const float dir[3], float maxDist) -> float {
            const float end[3] = {
                focusTarget[0] + dir[0] * maxDist,
                focusTarget[1] + dir[1] * maxDist,
                focusTarget[2] + dir[2] * maxDist,
            };
            float frac = 1.0f;
            if (traceWall(focusTarget, end, frac, traceUser)) {
                return std::clamp(frac, 0.0f, 1.0f) * maxDist;
            }
            return maxDist;
        };
        const float leftDir[3] = {viewAxis[1][0], viewAxis[1][1], viewAxis[1][2]};
        const float rightDir[3] = {-viewAxis[1][0], -viewAxis[1][1], -viewAxis[1][2]};
        const float upDir[3] = {magUp[0], magUp[1], magUp[2]};
        const float halfW = 0.5f * (probeDist(leftDir, 140.0f) + probeDist(rightDir, 140.0f));
        const float ceilClear = probeDist(upDir, 180.0f);
        tightInterior = df3_gcam::UpdateTightInterior(gCam.tpsInterior, halfW, ceilClear, dt);
    }

    const float velUp = ps.velocity[0] * magUp[0] + ps.velocity[1] * magUp[1] + ps.velocity[2] * magUp[2];
    const float tVel[3] = {
        ps.velocity[0] - magUp[0] * velUp,
        ps.velocity[1] - magUp[1] * velUp,
        ps.velocity[2] - magUp[2] * velUp,
    };
    const float horizSpeed = std::sqrt(tVel[0] * tVel[0] + tVel[1] * tVel[1] + tVel[2] * tVel[2]);
    df3_gcam::TpsCamInput tpsIn{};
    tpsIn.isBlasterWeapon = true;
    tpsIn.isTightInterior = tightInterior;
    tpsIn.isSprinting = (horizSpeed > 260.0f && gCam.groundedFactor > 0.5f);
    tpsIn.leftVel = ps.velocity[0] * viewAxis[1][0] + ps.velocity[1] * viewAxis[1][1] + ps.velocity[2] * viewAxis[1][2];
    const df3_gcam::TpsCamOutput tpsOut = df3_gcam::StepTpsCamera(gCam.tpsCam, tpsIn, dt);

    const float desiredDist = tpsDynamic ? tpsOut.range : 96.0f;
    const float effVert = tpsDynamic ? tpsOut.vertOffset : 8.0f;
    const float effHorz = tpsDynamic ? tpsOut.horzOffset : -14.0f;
    const float effPitch = tpsDynamic ? tpsOut.pitchOffset : 2.0f;

    float pivot[3] = {
        gCam.tpsCurFocus[0] + magUp[0] * effVert,
        gCam.tpsCurFocus[1] + magUp[1] * effVert,
        gCam.tpsCurFocus[2] + magUp[2] * effVert,
    };
    float idealShifted[3];
    df3_gcam::ComputeLateralOffsetPos(pivot, viewAxis[1], effHorz, idealShifted);

    const float desiredCam[3] = {
        idealShifted[0] - viewAxis[0][0] * desiredDist,
        idealShifted[1] - viewAxis[0][1] * desiredDist,
        idealShifted[2] - viewAxis[0][2] * desiredDist,
    };

    float traceHitDist = desiredDist;
    bool hitWall = false;
    if (traceWall) {
        float frac = 1.0f;
        if (traceWall(focusTarget, desiredCam, frac, traceUser) && frac < 0.995f) {
            hitWall = true;
            const float fullLen = Dist3(focusTarget, desiredCam);
            traceHitDist = std::max(0.0f, fullLen * std::clamp(frac, 0.0f, 1.0f) - 4.0f);
        }
    }

    const float curDist =
        df3_gcam::StepAsymmetricCollision(gCam.tpsCollision, desiredDist, traceHitDist, hitWall, dt);
    const float fullLen = std::max(1e-3f, Dist3(focusTarget, desiredCam));
    const float scale = std::clamp(curDist / fullLen, 0.0f, 1.0f);
    float targetOrg[3] = {
        focusTarget[0] + (desiredCam[0] - focusTarget[0]) * scale,
        focusTarget[1] + (desiredCam[1] - focusTarget[1]) * scale,
        focusTarget[2] + (desiredCam[2] - focusTarget[2]) * scale,
    };
    float targetAng[3] = {
        std::clamp(ioCam.viewAng[0] + effPitch, -85.0f, 85.0f),
        ioCam.viewAng[1],
        ioCam.viewAng[2] * 0.5f,
    };
    float targetFov = std::clamp(tpsBaseFov + (tpsDynamic ? tpsOut.fovDelta : 0.0f), 40.0f, 110.0f);

    if (gCam.viewModeBlend.active) {
        float bOrg[3], bAng[3], bFov = targetFov;
        if (gCam.viewModeBlend.Eval(targetOrg, targetAng, targetFov, dt, bOrg, bAng, bFov)) {
            for (int i = 0; i < 3; ++i) {
                targetOrg[i] = bOrg[i];
                targetAng[i] = bAng[i];
            }
            targetFov = bFov;
        }
    }

    for (int i = 0; i < 3; ++i) {
        ioCam.viewOrg[i] = targetOrg[i];
        ioCam.viewAng[i] = targetAng[i];
        gCam.lastOutputOrg[i] = targetOrg[i];
        gCam.lastOutputAng[i] = targetAng[i];
    }
    if (nonVerticalUp) {
        float localQ[4], finalQ[4];
        df3_cam::QuakeEulerDegToQuat(targetAng, localQ);
        df3_cam::QuatMultiply(gCam.magUpQuat, localQ, finalQ);
        df3::camera::QuatToViewAxisXYZW(finalQ, ioCam.viewAxis);
        ioCam.hasViewAxis = true;
    }
    ioCam.baseFovDeg = targetFov;
    gCam.lastOutputFov = targetFov;
    df3::camera::ComputeHorPlusFov(targetFov, viewportWidth, viewportHeight, aspectAdjust, ioCam.fovX, ioCam.fovY);
    ioCam.inThirdPerson = true;
    ioCam.playerAutoAlpha = df3_gcam::EvalAutoAlpha(curDist, gCam.tpsCollision.wallCompressed, tpsAutoAlpha);
    return true;
}

bool CG_Camera_ComputeCutsceneHeroLights(const float headEyePos[3], const float camOrigin[3], float localRoomLuma,
                                         float fadeWeight, float outOrigins[3][3], float outColors[3][3],
                                         float outRadii[3])
{
    if (!headEyePos || !camOrigin || !outOrigins || !outColors || !outRadii) {
        return false;
    }
    bool enabled = true;
    if (gCvarsRegistered && gCamSyscall) {
        CamTrap(CG_CVAR_UPDATE, reinterpret_cast<intptr_t>(&gCvarCinematicDirector));
        enabled = (gCvarCinematicDirector.integer != 0);
    }
    if (!enabled) {
        return false;
    }
    df3_cam::HeroLightRig rig{};
    df3_cam::ComputeHeroLightRig(headEyePos, camOrigin, localRoomLuma, fadeWeight, rig);
    for (int i = 0; i < 3; ++i) {
        for (int k = 0; k < 3; ++k) {
            outOrigins[i][k] = rig.lights[i].origin[k];
            outColors[i][k] = rig.lights[i].color[k];
        }
        outRadii[i] = rig.lights[i].radius;
    }
    return true;
}
