/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// ASan/UBSan unit tests for CAM-01 (Quake 4-tier camera & viewmodel feel):
//   1. Stair-step decay & crouch height smoothing.
//   2. Hor+ FOV scaling & focal-plane zoom sensitivity.
//   3. Critically-damped spring convergence & framerate invariance.
//   4. -180/180 Catmull-Rom angle wrapping.
//   5. NaN / zero dtSec guards across helpers and frame evaluation.
//   6. Teleport + cutscene entry/exit hardCut & blend transitions.
//   7. Clock-consistent weapon kicks (snapshot ammo fire vs marker trigger).

#include "src/game/ef2_cgame/cg_camera.h"
#include "src/server/ef2_server.h"

#include <cmath>
#include <cstdio>
#include <limits>

namespace
{

int gFails = 0;

void Check(bool cond, const char* expr, int line)
{
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
        ++gFails;
    }
}

#define CHECK(x) Check((x), #x, __LINE__)

bool Near(float a, float b, float eps = 1e-3f)
{
    return std::fabs(a - b) <= eps;
}

void TestStairStepAndCrouchLerp()
{
    // Sudden +16u stair step while walking -> initial negative eye offset ~ -16u, decaying smoothly.
    float off = df3::camera::DecayStairStepOffset(0.0f, 0.0f, 16.0f, 6.0f, 0.0f, false, 0.0f);
    CHECK(Near(off, -16.0f, 1e-3f));

    for (int i = 0; i < 12; ++i) {
        off = df3::camera::DecayStairStepOffset(off, 16.0f, 16.0f, 6.0f, 0.0f, false, 0.01f);
    }
    // 0.12s = 1 tau -> e^-1 ~ 0.368 * -16 ~ -5.88u.
    CHECK(off < -4.0f && off > -8.0f);

    for (int i = 0; i < 90; ++i) {
        off = df3::camera::DecayStairStepOffset(off, 16.0f, 16.0f, 6.0f, 0.0f, false, 0.01f);
    }
    CHECK(Near(off, 0.0f, 1e-2f));

    // Teleport resets step offset immediately.
    CHECK(Near(df3::camera::DecayStairStepOffset(-10.0f, 0.0f, 16.0f, 6.0f, 0.0f, true, 0.016f), 0.0f, 1e-5f));

    // Crouch height interpolation.
    float vh = 68.0f;
    vh = df3::camera::StepCrouchHeight(vh, 36.0f, false, 0.055f);
    CHECK(vh < 68.0f && vh > 36.0f);
    for (int i = 0; i < 30; ++i) {
        vh = df3::camera::StepCrouchHeight(vh, 36.0f, false, 0.016f);
    }
    CHECK(Near(vh, 36.0f, 1e-2f));
    CHECK(Near(df3::camera::StepCrouchHeight(68.0f, 36.0f, true, 0.0f), 36.0f, 1e-5f));
}

void TestHorPlusFovAndZoomSensitivity()
{
    float fx43 = 0.0f, fy43 = 0.0f;
    float fx169 = 0.0f, fy169 = 0.0f;
    float fx329 = 0.0f, fy329 = 0.0f;
    df3::camera::ComputeHorPlusFov(90.0f, 1024, 768, true, fx43, fy43);
    df3::camera::ComputeHorPlusFov(90.0f, 1920, 1080, true, fx169, fy169);
    df3::camera::ComputeHorPlusFov(90.0f, 3840, 1080, true, fx329, fy329);

    CHECK(Near(fx43, 90.0f, 1e-2f));
    CHECK(Near(fy169, fy43, 1e-2f));
    CHECK(Near(fy329, fy43, 1e-2f));
    CHECK(fx169 > fx43 + 10.0f);
    CHECK(fx329 > fx169 + 15.0f);

    float fxNoAdj = 0.0f, fyNoAdj = 0.0f;
    df3::camera::ComputeHorPlusFov(90.0f, 1920, 1080, false, fxNoAdj, fyNoAdj);
    CHECK(Near(fxNoAdj, 90.0f, 1e-2f));
    CHECK(fyNoAdj < fy43 - 10.0f);

    const float sensZoom = df3::camera::ComputeZoomSensitivityScale(35.0f, 90.0f);
    const float sensNorm = df3::camera::ComputeZoomSensitivityScale(90.0f, 90.0f);
    CHECK(Near(sensNorm, 1.0f, 1e-4f));
    CHECK(sensZoom > 0.25f && sensZoom < 0.40f);
}

void TestCriticallyDampedSpringsAndCatmullRomWrap()
{
    // Critically-damped spring: no overshoot past target and invariant to sub-stepping.
    float p60 = 0.0f, v60 = 50.0f;
    float p120 = 0.0f, v120 = 50.0f;
    for (int i = 0; i < 6; ++i) {
        df3::camera::StepCriticallyDampedSpring(p60, v60, 0.0f, 20.0f, 1.0f / 60.0f);
    }
    for (int i = 0; i < 12; ++i) {
        df3::camera::StepCriticallyDampedSpring(p120, v120, 0.0f, 20.0f, 1.0f / 120.0f);
    }
    CHECK(Near(p60, p120, 1e-3f));
    CHECK(p60 > 0.0f);
    for (int i = 0; i < 60; ++i) {
        df3::camera::StepCriticallyDampedSpring(p60, v60, 0.0f, 20.0f, 1.0f / 60.0f);
    }
    CHECK(Near(p60, 0.0f, 1e-4f));

    // Catmull-Rom angle wrap across +-180 deg boundary must stay near +-180, never cross 0.
    const float a0[3] = { 0.0f, 160.0f, 0.0f };
    const float a1[3] = { 0.0f, 170.0f, 0.0f };
    const float a2[3] = { 0.0f, -170.0f, 0.0f };
    const float a3[3] = { 0.0f, -160.0f, 0.0f };
    float outA[3] = {};
    df3::camera::EvalCatmullRomAngles(a0, a1, a2, a3, 0.5f, outA);
    CHECK(Near(std::fabs(outA[1]), 180.0f, 1e-2f));
}

void TestNaNAndZeroDtGuards()
{
    const float nanVal = std::numeric_limits<float>::quiet_NaN();
    CHECK(Near(df3::camera::WrapAngle180(nanVal), 0.0f, 1e-5f));
    CHECK(Near(df3::camera::SmoothStep01(nanVal), 0.0f, 1e-5f));
    CHECK(Near(df3::camera::ExpSmoothingAlpha(nanVal, 0.1f), 0.0f, 1e-5f));
    CHECK(Near(df3::camera::ExpSmoothingAlpha(0.0f, 0.1f), 0.0f, 1e-5f));
    CHECK(Near(df3::camera::DecayStairStepOffset(nanVal, 0.0f, 10.0f, 5.0f, 0.0f, false, nanVal), 0.0f, 1e-5f));
    CHECK(Near(df3::camera::StepCrouchHeight(68.0f, 36.0f, false, nanVal), 68.0f, 1e-5f));

    float pos = 2.5f, vel = -1.5f;
    df3::camera::StepCriticallyDampedSpring(pos, vel, 0.0f, 20.0f, nanVal);
    CHECK(Near(pos, 2.5f, 1e-5f) && Near(vel, -1.5f, 1e-5f));
    df3::camera::StepCriticallyDampedSpring(pos, vel, 0.0f, 20.0f, 0.0f);
    CHECK(Near(pos, 2.5f, 1e-5f) && Near(vel, -1.5f, 1e-5f));

    CG_Camera_Init(nullptr);
    ef2_sv::PlayerSnapshot ps;
    ps.valid = true;
    ps.origin[2] = 100.0f;
    ps.viewheight = 68.0f;
    CameraFrameOutput cam{};
    CG_Camera_EvaluateFrame(ps, 1280, 720, nanVal, 1000000LL, cam);
    CHECK(std::isfinite(cam.viewOrg[0]) && std::isfinite(cam.viewOrg[1]) && std::isfinite(cam.viewOrg[2]));
    CHECK(std::isfinite(cam.fovX) && std::isfinite(cam.fovY));

    const float viewAxis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    float vmOrg[3] = {};
    float vmAxis[3][3] = {};
    CG_Camera_ComputeViewmodelPose(ps, cam, viewAxis, nanVal, vmOrg, vmAxis);
    CHECK(std::isfinite(vmOrg[0]) && std::isfinite(vmOrg[1]) && std::isfinite(vmOrg[2]));
}

void TestTeleportAndCutsceneHardCutAndBlend()
{
    CG_Camera_Init(nullptr);
    ef2_sv::PlayerSnapshot ps;
    ps.valid = true;
    ps.origin[0] = 10.0f;
    ps.origin[1] = 20.0f;
    ps.origin[2] = 50.0f;
    ps.viewheight = 68.0f;
    ps.fov = 80.0f;
    ps.health = 100;

    CameraFrameOutput cam{};
    // Frame 1: initial spawn sets hardCut.
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.016f, 16000LL, cam);
    CHECK(cam.hardCut);

    // Frame 2: small walk step -> hardCut false.
    ps.origin[0] += 4.0f;
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.016f, 32000LL, cam);
    CHECK(!cam.hardCut);

    // Frame 3: mid-game teleport (>128u) -> hardCut must be true!
    ps.origin[0] += 500.0f;
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.016f, 48000LL, cam);
    CHECK(cam.hardCut);

    // Frame 4: steady gameplay -> hardCut false.
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.016f, 64000LL, cam);
    CHECK(!cam.hardCut);

    // Frame 5: cutscene entry jump (>128u from player eye) -> hardCut must be true!
    ps.useCamera = true;
    ps.cameraOrigin[0] = 2000.0f;
    ps.cameraOrigin[1] = 300.0f;
    ps.cameraOrigin[2] = 180.0f;
    ps.cameraAngles[1] = 90.0f;
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.016f, 80000LL, cam);
    CHECK(cam.hardCut);

    // Frame 6: close cutscene exit -> smoothly blends back to player eyes (no hardCut).
    ps.cameraOrigin[0] = ps.origin[0] - 40.0f;
    ps.cameraOrigin[1] = ps.origin[1];
    ps.cameraOrigin[2] = ps.origin[2] + ps.viewheight;
    ps.cameraAngles[1] = 0.0f;
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.016f, 96000LL, cam);
    ps.useCamera = false;
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.05f, 146000LL, cam);
    CHECK(!cam.hardCut);
    CHECK(cam.inCutsceneBlend);
}

void TestClockConsistentWeaponKicks()
{
    CG_Camera_Init(nullptr);
    ef2_sv::PlayerSnapshot ps;
    ps.valid = true;
    ps.weaponName = "Phaser";
    ps.maxShotsLeft = 100;
    ps.shotsLeft = 100;
    ps.health = 100;

    CameraFrameOutput cam{};
    // Simulate a long map session (large serverTimeUs = 50,000,000 us) with a snapshot ammo shot.
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.016f, 50000000LL, cam);
    ps.shotsLeft = 99;
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.016f, 50050000LL, cam);

    // Advance >= 45ms and settle springs, then trigger kick explicitly via CG_Camera_TriggerWeaponKick.
    for (int i = 0; i < 40; ++i) {
        CG_Camera_EvaluateFrame(ps, 1280, 720, 0.02f, 50100000LL + i * 20000LL, cam);
    }

    const float viewAxis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    float baseOrg[3] = {}, kickedOrg[3] = {}, vmAxis[3][3] = {};
    CG_Camera_ComputeViewmodelPose(ps, cam, viewAxis, 0.016f, baseOrg, vmAxis);

    // Explicit trigger MUST NOT be dropped despite large previous serverTimeUs.
    CG_Camera_TriggerWeaponKick(1.0f);
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.02f, 51000000LL, cam);
    CG_Camera_ComputeViewmodelPose(ps, cam, viewAxis, 0.02f, kickedOrg, vmAxis);
    CHECK(kickedOrg[0] < baseOrg[0] - 0.05f);
}

} // namespace

int main()
{
    TestStairStepAndCrouchLerp();
    TestHorPlusFovAndZoomSensitivity();
    TestCriticallyDampedSpringsAndCatmullRomWrap();
    TestNaNAndZeroDtGuards();
    TestTeleportAndCutsceneHardCutAndBlend();
    TestClockConsistentWeaponKicks();
    if (gFails != 0) {
        std::fprintf(stderr, "cg_camera_test: %d failure(s)\n", gFails);
        return 1;
    }
    std::puts("cg_camera_test: PASS");
    return 0;
}
