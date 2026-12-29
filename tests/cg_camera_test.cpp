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

#include "src/game/cgame/cg_camera.h"
#include "src/game/cgame/cg_fx_policy.h"
#include "src/game/cgame/cg_sound_route.h"
#include "src/server/hz_server.h"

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

void TestEf2SoundRoutingAndStitchedCulling()
{
    using namespace df3::cgame;

    // 1. Distant stitched-section AI combat bark during cutscene (e.g. idryll_overthere at 8000u,
    //    default minDist=-1) MUST be culled and MUST NOT trigger subtitles/lipsync.
    {
        SoundRouteInput in{};
        in.channel = 3; // CHAN_VOICE
        in.isDialogPath = true;
        in.hasOrigin = true;
        in.minDist = -1.0f;
        in.distToListener = 8000.0f;
        in.inCutscene = true;
        const SoundRouteResult res = RouteEf2Sound(in);
        CHECK(res.route == SoundRoute::Cull);
        CHECK(!res.allowSubtitleAndLipsync);
    }

    // 2. Nearby actor speaking in the active cutscene (< 1400u) plays crisp on LocalGlobalVoice with subtitle.
    {
        SoundRouteInput in{};
        in.channel = 6; // CHAN_DIALOG
        in.isDialogPath = true;
        in.hasOrigin = true;
        in.minDist = -1.0f;
        in.distToListener = 220.0f;
        in.inCutscene = true;
        const SoundRouteResult res = RouteEf2Sound(in);
        CHECK(res.route == SoundRoute::LocalGlobalVoice);
        CHECK(res.allowSubtitleAndLipsync);
    }

    // 3. True level-wide comlink (minDist >= 9000 or !hasOrigin) ALWAYS plays even from 9000u away.
    {
        SoundRouteInput in{};
        in.channel = 6;
        in.isDialogPath = true;
        in.hasOrigin = true;
        in.minDist = 10000.0f;
        in.distToListener = 9000.0f;
        in.inCutscene = true;
        const SoundRouteResult res = RouteEf2Sound(in);
        CHECK(res.route == SoundRoute::LocalGlobalVoice);
        CHECK(res.allowSubtitleAndLipsync);
    }

    // 4. Distant stitched-map ambient loop (> 2200u) is culled; nearby loop is kept.
    CHECK(ShouldCullLoopSound(5500.0f));
    CHECK(!ShouldCullLoopSound(350.0f));
}

void TestTngCinematographyLensesFraming180RuleAndCollision()
{
    using namespace df3::camera;

    // 1. 16:9 TNG feature-film lens table (First Contact / Insurrection / Nemesis).
    {
        float fx = 0.0f, fy = 0.0f;
        TngLensFov16x9(TngShotKind::Establishing, fx, fy);
        CHECK(fy >= 36.0f && fy <= 40.0f && fx >= 60.0f && fx <= 66.0f);

        TngLensFov16x9(TngShotKind::TwoShot, fx, fy);
        CHECK(fy >= 30.0f && fy <= 33.0f && fx >= 50.0f && fx <= 55.0f);

        TngLensFov16x9(TngShotKind::Ots, fx, fy);
        CHECK(fy >= 24.0f && fy <= 28.0f && fx >= 41.0f && fx <= 47.0f);

        TngLensFov16x9(TngShotKind::Mcu, fx, fy);
        CHECK(fy >= 20.0f && fy <= 23.0f && fx >= 35.0f && fx <= 39.0f);

        TngLensFov16x9(TngShotKind::TightCu, fx, fy);
        CHECK(fy >= 16.0f && fy <= 19.0f && fx >= 28.0f && fx <= 33.0f);
    }

    // 2. 16:9 Rule-of-Thirds eye-line (34-38% from top) + lead room offset (+-14-18%).
    {
        const float camOrg[3] = { 0.0f, 0.0f, 58.0f };
        const float eyeTgt[3] = { 100.0f, 0.0f, 58.0f };
        float fx = 0.0f, fy = 0.0f;
        TngLensFov16x9(TngShotKind::Mcu, fx, fy);
        float ang[3] = {};
        ComputeTngFramedLookAngles(camOrg, eyeTgt, fx, fy, 0.36f, -0.16f, ang);

        // Project eyeTgt through camera basis built from ang to verify exact screen position.
        const float sp = std::sin(ang[0] * kDegToRad), cp = std::cos(ang[0] * kDegToRad);
        const float sy = std::sin(ang[1] * kDegToRad), cy = std::cos(ang[1] * kDegToRad);
        const float fwd[3] = { cp * cy, cp * sy, -sp };
        const float right[3] = { sy, -cy, 0.0f };
        const float up[3] = { sp * cy, sp * sy, cp };
        const float rel[3] = { eyeTgt[0] - camOrg[0], eyeTgt[1] - camOrg[1], eyeTgt[2] - camOrg[2] };
        const float zCam = rel[0] * fwd[0] + rel[1] * fwd[1] + rel[2] * fwd[2];
        const float xCam = rel[0] * right[0] + rel[1] * right[1] + rel[2] * right[2];
        const float yCam = rel[0] * up[0] + rel[1] * up[1] + rel[2] * up[2];
        const float ndcX = xCam / (zCam * std::tan(fx * 0.5f * kDegToRad));
        const float ndcY = yCam / (zCam * std::tan(fy * 0.5f * kDegToRad));
        const float fromTop = 0.5f * (1.0f - ndcY); // 0=top, 0.5=center, 1=bottom
        const float horizOffset = 0.5f * ndcX;      // -0.5=left edge, 0=center, +0.5=right edge
        CHECK(fromTop >= 0.34f && fromTop <= 0.38f);
        CHECK(horizOffset <= -0.14f && horizOffset >= -0.18f);
    }

    // 3. 180-degree rule invariant: OTS on A -> Reverse OTS on B stay strictly in the SAME half-plane.
    {
        TngDialogueDirector dir;
        TngDialogueInput in{};
        in.speakerId = 10;
        in.speakerEye[0] = 0.0f; in.speakerEye[1] = 0.0f; in.speakerEye[2] = 58.0f;
        in.speakerFwd[0] = 1.0f; in.speakerFwd[1] = 0.0f; in.speakerFwd[2] = 0.0f;
        in.listenerId = 20;
        in.listenerEye[0] = 120.0f; in.listenerEye[1] = 0.0f; in.listenerEye[2] = 58.0f;
        in.listenerFwd[0] = -1.0f; in.listenerFwd[1] = 0.0f; in.listenerFwd[2] = 0.0f;
        in.speakerTalking = true;
        in.dtSec = 0.10f;

        TngDialogueShot shotA{}, shotB{};
        // Advance past opening TwoShot (2.5s) into OTS on speaker 10.
        for (int i = 0; i < 32; ++i) {
            CHECK(dir.Evaluate(in, shotA));
        }
        CHECK(shotA.kind == TngShotKind::Ots);
        const float sideA = shotA.origin[1]; // canonical axis is +X, so Y sign is the half-plane
        CHECK(std::fabs(sideA) > 10.0f);

        // Swap speaker to 20 and hold past minHoldSec (1.8s) -> Reverse OTS MUST keep same Y sign!
        std::swap(in.speakerId, in.listenerId);
        for (int k = 0; k < 3; ++k) {
            std::swap(in.speakerEye[k], in.listenerEye[k]);
            std::swap(in.speakerFwd[k], in.listenerFwd[k]);
        }
        for (int i = 0; i < 24; ++i) {
            CHECK(dir.Evaluate(in, shotB));
        }
        CHECK(shotB.kind == TngShotKind::Ots);
        CHECK((sideA * shotB.origin[1]) > 0.0f); // strictly same side of 180-deg line!
    }

    // 4. Collision pullback: a wall blocking the OTS camera ray pulls the camera in front of the wall.
    {
        TngDialogueDirector dir;
        TngDialogueInput in{};
        in.speakerId = 10;
        in.speakerEye[0] = 0.0f; in.speakerEye[1] = 0.0f; in.speakerEye[2] = 58.0f;
        in.listenerId = 20;
        in.listenerEye[0] = 120.0f; in.listenerEye[1] = 0.0f; in.listenerEye[2] = 58.0f;
        in.speakerTalking = true;
        in.dtSec = 0.10f;
        in.traceWall = [](const float start[3], const float end[3], float& outFrac, void*) -> bool {
            (void)start;
            (void)end;
            outFrac = 0.35f; // wall 35% of the way from speaker to desired camera
            return true;
        };
        TngDialogueShot shot{};
        for (int i = 0; i < 32; ++i) {
            CHECK(dir.Evaluate(in, shot));
        }
        CHECK(shot.collidedPullback);
        const float dx = shot.origin[0] - in.speakerEye[0];
        const float dy = shot.origin[1] - in.speakerEye[1];
        const float dist = std::sqrt(dx * dx + dy * dy);
        CHECK(dist < 65.0f && dist > 12.0f);
    }

    // 5. Cutscene Hard Cut detector keeps fast flying .cam paths smooth while cutting on real shots (> 160u or > 45 deg).
    {
        CG_Camera_Init(nullptr);
        ef2_sv::PlayerSnapshot ps;
        ps.valid = true;
        ps.useCamera = true;
        ps.cinematic = true;
        ps.fov = 60.0f;
        ps.cameraOrigin[0] = 100.0f; ps.cameraOrigin[1] = 100.0f; ps.cameraOrigin[2] = 60.0f;
        ps.cameraAngles[1] = 10.0f;
        CameraFrameOutput cam{};
        CG_Camera_EvaluateFrame(ps, 1280, 720, 0.05f, 50000LL, cam);

        // Fast continuous flyby step (48u + 15 deg in 50ms) must NOT falsely hard-cut.
        ps.cameraOrigin[0] = 148.0f;
        ps.cameraAngles[1] = 25.0f;
        CG_Camera_EvaluateFrame(ps, 1280, 720, 0.05f, 100000LL, cam);
        CHECK(!cam.hardCut);

        // Real interior shot cut (> 160u or > 45 deg) triggers hardCut immediately.
        ps.cameraOrigin[0] = 340.0f;
        ps.cameraAngles[1] = 90.0f;
        CG_Camera_EvaluateFrame(ps, 1280, 720, 0.05f, 150000LL, cam);
        CHECK(cam.hardCut);
    }
}

void TestFix05FxScaleHiddenSendOncePortalAndMusic()
{
    using namespace df3::cgame;

    // 1. Torpedo FX scaling: entity scale 0.25 * model scale 0.5 * child scale 0.75.
    {
        const float sphereScale = 6.5f * ComputeFxScaleFactor(0.25f, 0.5f, 0.75f);
        CHECK(Near(sphereScale, 6.5f * 0.25f * 0.5f * 0.75f, 1e-3f));
        const float flareRadius = 336.0f * ComputeFxScaleFactor(0.25f, 0.5f);
        CHECK(Near(flareRadius, 42.0f, 1e-2f));
        CHECK(Near(ComputeFxScaleFactor(0.0f, 0.0f, 0.0f), 1.0f, 1e-3f));
    }

    // 2. Hidden entity suppression: script-hidden solid model stops emitting; ghost FX keeps running.
    {
        CHECK(!ShouldStepEntityFx(/*hidden=*/true, /*dontDraw=*/true, /*solid=*/0));
        CHECK(!ShouldStepEntityFx(/*hidden=*/false, /*dontDraw=*/true, /*solid=*/2)); // $torpedoIdryll1.hide()
        CHECK(ShouldStepEntityFx(/*hidden=*/false, /*dontDraw=*/true, /*solid=*/0));  // ghost fx-sparks
        CHECK(ShouldStepEntityFx(/*hidden=*/false, /*dontDraw=*/false, /*solid=*/2)); // visible torpedo
    }

    // 3. Per-frame FX refEntity cap prevents MAX_REFENTITIES (2047) overflow.
    {
        CHECK(AllowFxRefEntity(0));
        CHECK(AllowFxRefEntity(kMaxFxRefEntitiesPerFrame - 1));
        CHECK(!AllowFxRefEntity(kMaxFxRefEntitiesPerFrame));
        CHECK(!AllowFxRefEntity(2047));
    }

    // 4. SVF_SENDONCE guard fires once per (entNum, spawnGen) and resets when slot is reused.
    {
        SendOnceGuard guard;
        CHECK(guard.TryConsume(42, 1u));
        CHECK(!guard.TryConsume(42, 1u)); // second render frame before server EV_Remove
        CHECK(guard.TryConsume(42, 2u));  // reused entity slot for a new explosion
        CHECK(!guard.TryConsume(42, 2u));
    }

    // 5. FX sound burst throttle prevents duplicate explosion clipping/evictions.
    {
        FxSoundThrottle throttle;
        CHECK(throttle.Allow(7, 1000000LL));
        CHECK(!throttle.Allow(7, 1010000LL)); // 10ms later -> throttled
        CHECK(throttle.Allow(8, 1010000LL));  // different sound -> allowed
        CHECK(throttle.Allow(7, 1050000LL));  // 50ms later -> allowed
    }

    // 6. EF2 portal_surface parameters convert roll (0..256 -> deg) and rotate flag.
    {
        const PortalRefParams p0 = BuildPortalRefParams(0, 0);
        CHECK(p0.rollDegrees == 0 && p0.rotateSpeed == 0 && p0.rotateFlag == 0);
        const PortalRefParams p1 = BuildPortalRefParams(64, 25);
        CHECK(p1.rollDegrees == 90 && p1.rotateSpeed == 25 && p1.rotateFlag == 1);
    }

    // 7. EF2 soundtrack manifests are distinguished from DF3 dynamic cue manifests.
    {
        const char* ef2Mus = "@version 1\n@kind data\nmusic {\n\tpath: sound/music/federation\n\ttracks { aux1 { file: m6l0.mp3 } }\n}\n";
        const char* df3Cue = "@version 1\n@kind music\ncue {\n\texplore: music/foo.ogg\n}\n";
        CHECK(IsEf2SoundtrackManifest(ef2Mus));
        CHECK(!IsEf2SoundtrackManifest(df3Cue));
    }

    // 8. Stitched-world distant boss actors (s4_bob / s1_picard) must not overwrite active HUD boss bar.
    {
        const float deck8Player[3] = { -7747.0f, -1691.0f, -2605.0f };
        const float bridgePicard[3] = { 1806.0f, -4425.0f, -1003.0f };
        const float extBob[3] = { -27794.0f, -978.0f, -10423.0f };
        const float extPlayer[3] = { -27457.0f, -1169.0f, -9855.0f };
        CHECK(!ShouldUpdateBossHealth(bridgePicard, deck8Player));
        CHECK(!ShouldUpdateBossHealth(extBob, deck8Player));
        CHECK(ShouldUpdateBossHealth(extBob, extPlayer));
    }

    // 9. Attached child models inherit parent scale (drull-shuttle 0.05 -> drull-shuttle-attach).
    {
        CHECK(Near(ComputeAttachedChildScale(0.05f, 1.0f), 0.05f, 1e-4f));
        CHECK(Near(ComputeAttachedChildScale(5.0f, 0.5f), 2.5f, 1e-4f));
        CHECK(Near(ComputeAttachedChildScale(0.0f, 0.0f), 1.0f, 1e-4f));
    }

    // 10. Dialog look-at skips scaled portal actors, cutscene cameras, and far speakers.
    {
        const float playerPos[3] = { 2264.0f, -5400.0f, -48.0f };
        const float krindoPos[3] = { 1952.0f, -6080.0f, -352.0f };
        const float nearNpc[3] = { 2200.0f, -5340.0f, -48.0f };
        CHECK(!ShouldApplyDialogLookAt(krindoPos, playerPos, 5.0f, false));
        CHECK(!ShouldApplyDialogLookAt(krindoPos, playerPos, 1.0f, false));
        CHECK(!ShouldApplyDialogLookAt(nearNpc, playerPos, 1.0f, true));
        CHECK(ShouldApplyDialogLookAt(nearNpc, playerPos, 1.0f, false));
    }

    // 11. FIX-06: Stitched worlds select nearest RF_SKYORIGIN and isolate skybox models per section.
    {
        const float skyOrigins[3][3] = {
            { -768.0f, -5222.0f, -1274.0f },   // s0 sky0 (space battle)
            { -5331.0f, -626.0f, -1999.0f },   // s2_sky (Deck 8)
            { -52785.0f, 32334.0f, -11951.0f } // s4_sky (exterior)
        };
        const int skySections[3] = { 0, 2, 4 };
        const float spaceCam[3] = { -4200.0f, -8900.0f, -1650.0f };
        const float deck8Cam[3] = { -7747.0f, -1691.0f, -2605.0f };
        const float extCam[3]   = { -27457.0f, -1169.0f, -9855.0f };
        CHECK(SelectNearestSkyOriginIndex(spaceCam, skyOrigins, 3, 0, skySections) == 0);
        CHECK(SelectNearestSkyOriginIndex(deck8Cam, skyOrigins, 3, 2, skySections) == 1);
        CHECK(SelectNearestSkyOriginIndex(extCam, skyOrigins, 3, 4, skySections) == 2);
        // Without section metadata, falls back cleanly to nearest Euclidean origin.
        CHECK(SelectNearestSkyOriginIndex(spaceCam, skyOrigins, 3) == 0);
        CHECK(SelectNearestSkyOriginIndex(deck8Cam, skyOrigins, 3) == 1);

        const float localBrecha[3] = { -784.0f, -5232.0f, -1280.0f }; // 19u from sky0
        const float worldBrecha[3] = { -784.0f, -8304.0f, -1280.0f }; // 3082u from sky0 (world dome)
        const float s2Stardome[3]  = { -5331.0f, -594.0f, -1975.0f }; // Deck 8 stardome (far from sky0)
        const float torpedoOrg[3]  = { -3850.0f, -8958.0f, -1625.0f }; // main space battle torpedo
        CHECK(ShouldIncludeInSkyboxPass(localBrecha, skyOrigins[0], spaceCam, "sky/sky_brecha-rift.tik", true));
        CHECK(!ShouldIncludeInSkyboxPass(s2Stardome, skyOrigins[0], spaceCam, "sky/sky_stardome-black.tik", false));
        CHECK(!ShouldIncludeInSkyboxPass(worldBrecha, skyOrigins[0], spaceCam, "sky/sky_brecha-rift.tik", true));
        CHECK(!ShouldIncludeInSkyboxPass(torpedoOrg, skyOrigins[0], spaceCam, "projectile/projectile-photonball-idryll-large-silent.tik", true));
    }

    // 12. FIX-06: Beam billboard up vector stays unit-length even on collinear viewmodel fire rays.
    {
        const float viewOrg[3] = { 0.0f, 0.0f, 0.0f };
        const float start[3]   = { 16.0f, 0.0f, 0.0f };
        const float end[3]     = { 1000.0f, 0.0f, 0.0f };
        const float camUp[3]   = { 0.0f, 0.0f, 1.0f };
        float up[3] = {};
        ComputeBeamBillboardUp(start, end, viewOrg, camUp, up);
        const float len = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
        CHECK(Near(len, 1.0f, 1e-4f));
        // Perpendicular to beam direction (+X).
        CHECK(std::fabs(up[0]) < 1e-4f);
    }

    // 13. ENG-01: 3-point PBR Cinema Hero Light Rig produces warm Key, softer cool Fill, and Rim.
    {
        const float headEye[3] = { 100.0f, 0.0f, 58.0f };
        const float camOrg[3]  = { 0.0f, 0.0f, 58.0f };
        float origins[3][3] = {}, colors[3][3] = {}, radii[3] = {};
        CHECK(CG_Camera_ComputeCutsceneHeroLights(headEye, camOrg, 0.15f, 1.0f, origins, colors, radii));
        CHECK(radii[0] > 90.0f && radii[1] > 90.0f && radii[2] > 90.0f);
        // Key is warmer (R > B) and brighter than Fill; Rim sits behind actor (x > headEye.x).
        CHECK(colors[0][0] > colors[0][2]);
        CHECK(colors[0][0] > colors[1][0]);
        CHECK(origins[2][0] > headEye[0]);
    }
}

void TestRef01SubTickFirstPersonAndCameraCutBit()
{
    CG_Camera_Init(nullptr);
    ef2_sv::PlayerSnapshot ps;
    ps.valid = true;
    ps.origin[0] = 200.0f;
    ps.origin[1] = 0.0f;
    ps.origin[2] = 0.0f;
    ps.prevOrigin[0] = 100.0f;
    ps.prevOrigin[1] = 0.0f;
    ps.prevOrigin[2] = 0.0f;
    ps.hasPrevOrigin = true;
    ps.tickAlpha = 0.5f;
    ps.viewheight = 85.0f;
    ps.viewangles[1] = 10.0f;
    ps.liveViewAngles[1] = 25.0f;
    ps.hasLiveViewAngles = true;

    CameraFrameOutput cam{};
    // Frame 0: initial spawn snaps cleanly.
    ps.origin[0] = 100.0f;
    ps.prevOrigin[0] = 100.0f;
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.016f, 16000LL, cam);

    // Frame 1: player moves 100 -> 200u; tickAlpha=0.5 interpolates halfway (150u) and uses liveViewAngles (25 deg).
    ps.prevOrigin[0] = 100.0f;
    ps.origin[0] = 200.0f;
    ps.tickAlpha = 0.5f;
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.016f, 32000LL, cam);
    CHECK(Near(cam.viewOrg[0], 150.0f, 1.0f));
    CHECK(Near(cam.viewAng[1], 25.0f, 1.0f));

    // Authoritative CF_CAMERA_CUT_BIT toggle triggers hardCut even on a small move.
    ps.useCamera = true;
    ps.cinematic = true;
    ps.cameraOrigin[0] = 10.0f;
    ps.cameraCutBit = false;
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.05f, 66000LL, cam);
    ps.cameraOrigin[0] = 20.0f;
    ps.cameraCutBit = true;
    CG_Camera_EvaluateFrame(ps, 1280, 720, 0.05f, 116000LL, cam);
    CHECK(cam.hardCut);
}

void TestRnd01BeamSlideLight()
{
    const float start[3] = { 0.0f, 0.0f, 0.0f };
    const float end[3] = { 400.0f, 0.0f, 0.0f };
    const float viewNearMid[3] = { 200.0f, 40.0f, 0.0f };
    const float color[3] = { 1.0f, 0.6f, 0.15f };

    const df3::cgame::BeamSlideLight mid = df3::cgame::ComputeBeamSlideLight(start, end, viewNearMid, 3.0f, color, 1.0f);
    CHECK(mid.valid);
    CHECK(Near(mid.origin[0], 200.0f, 1.0f));
    CHECK(Near(mid.origin[1], 0.0f, 0.1f));
    CHECK(mid.radius >= 64.0f && mid.radius <= 180.0f);
    CHECK(mid.rgb[0] > mid.rgb[2]);

    // Clamped to [0.15, 0.85] so muzzle/impact stay well-lit without stacking at start.
    const float viewBehind[3] = { -100.0f, 0.0f, 0.0f };
    const df3::cgame::BeamSlideLight clamped = df3::cgame::ComputeBeamSlideLight(start, end, viewBehind, 2.0f, color, 0.8f);
    CHECK(clamped.valid);
    CHECK(Near(clamped.origin[0], 60.0f, 1.0f));

    // Degenerate zero-length or invisible beam produces invalid light.
    const df3::cgame::BeamSlideLight degen = df3::cgame::ComputeBeamSlideLight(start, start, viewNearMid, 2.0f, color, 1.0f);
    CHECK(!degen.valid);
    const df3::cgame::BeamSlideLight faded = df3::cgame::ComputeBeamSlideLight(start, end, viewNearMid, 2.0f, color, 0.01f);
    CHECK(!faded.valid);
}

void TestEnv01ExplosionDebrisPolicy()
{
    using df3::cgame::ClassifyExplosionDebris;
    using df3::cgame::ExplosionDebrisSpec;

    const ExplosionDebrisSpec med = ClassifyExplosionDebris("models/fx/fx-explosion-medium.dfo");
    CHECK(med.spawn);
    CHECK(med.metal);
    CHECK(med.hotEmbers);
    CHECK(med.pieceCount >= 8 && med.pieceCount <= 24);

    const ExplosionDebrisSpec big = ClassifyExplosionDebris("fx/fx-photon-torpedo-explosion-large.dffx");
    CHECK(big.spawn);
    CHECK(big.radius > med.radius);
    CHECK(big.pieceCount > med.pieceCount);

    const ExplosionDebrisSpec rock = ClassifyExplosionDebris("fx/rock_wall_shatter_blast");
    CHECK(rock.spawn);
    CHECK(!rock.metal);

    // Non-explosion FX (trails, muzzle flashes, beams, ambient steam) must not emit shrapnel.
    CHECK(!ClassifyExplosionDebris("fx/fx-photon-trail").spawn);
    CHECK(!ClassifyExplosionDebris("fx/fx-phaser-muzzle-flash").spawn);
    CHECK(!ClassifyExplosionDebris("fx/fx-steam-vent").spawn);
    CHECK(!ClassifyExplosionDebris("fx/fx-torpedo-fly-beam").spawn);
    CHECK(!ClassifyExplosionDebris("").spawn);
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
    TestEf2SoundRoutingAndStitchedCulling();
    TestTngCinematographyLensesFraming180RuleAndCollision();
    TestFix05FxScaleHiddenSendOncePortalAndMusic();
    TestRef01SubTickFirstPersonAndCameraCutBit();
    TestRnd01BeamSlideLight();
    TestEnv01ExplosionDebrisPolicy();
    if (gFails != 0) {
        std::fprintf(stderr, "cg_camera_test: %d failure(s)\n", gFails);
        return 1;
    }
    std::puts("cg_camera_test: PASS");
    return 0;
}
