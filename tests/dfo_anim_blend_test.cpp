/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// ASan/UBSan unit tests for ANIM-01 (Quake 4-grade animation system):
//   1. Sub-tick fractional DF3C v2 interpolation (SLERP rotation + LERP pos).
//   2. 0.18s crossfade midpoint SLERP & upper/lower body split (Bip01 *).
//   3. Procedural aim pitch (Spine/Spine1/Spine2), head/neck look-at, 0.25 Hz
//      idle breathing, additive hit flinch (~0.18s decay), critically-damped
//      viewmodel recoil decay, and Bip01 * SpringBoneSolver capsule colliders.
//   4. Procedural eye blink curve (~3-5s interval, 0.12s close/open) + facial
//      bone fallback.
//   5. Deterministic single-fire Df2DfoMarker / ClipNote crossing at 60/90/144 FPS.

#include "src/asset/dfo.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_df3.h"
#include "src/asset/dfo_facial.h"
#include "src/asset/dfo_model_def.h"
#include "src/asset/dfo_spring.h"
#include "src/game/ef2_cgame/cg_anim.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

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

void QuatZ(float deg, float q[4])
{
    const float rad = deg * df3::anim::kDegToRad;
    q[0] = 0.0f;
    q[1] = 0.0f;
    q[2] = std::sin(rad * 0.5f);
    q[3] = std::cos(rad * 0.5f);
}

Df2DfoNode MakeNode(const char* name, int32_t parent, float x, float y, float z)
{
    Df2DfoNode n;
    n.name = name;
    n.parent = parent;
    n.t[0] = x;
    n.t[1] = y;
    n.t[2] = z;
    n.q[3] = 1.0f;
    return n;
}

std::shared_ptr<dfo_anim::Clip> MakeTwoKeyYawClip(const char* name, const char* boneName, float deg0, float deg1,
                                                    float posX0, float posX1, float frameDur = 0.05f)
{
    auto clip = std::make_shared<dfo_anim::Clip>();
    clip->name = name;
    clip->fps = 1.0f / frameDur;
    clip->frames = 2;
    clip->duration = frameDur;
    clip->flags = dfo_df3::kClipLoop;
    clip->sourceNodes.push_back(MakeNode(boneName, -1, 0.0f, 0.0f, 0.0f));
    clip->sourceRestScales.push_back(1.0f);

    Df2DfoTrack tr;
    tr.node = 0;
    tr.times = { 0.0f, frameDur };
    tr.t = { posX0, 0.0f, 0.0f, posX1, 0.0f, 0.0f };
    float q0[4], q1[4];
    QuatZ(deg0, q0);
    QuatZ(deg1, q1);
    tr.q = { q0[0], q0[1], q0[2], q0[3], q1[0], q1[1], q1[2], q1[3] };
    clip->tracks.push_back(tr);
    return clip;
}

std::shared_ptr<dfo_anim::Clip> MakeMarkerLoopClip()
{
    auto clip = std::make_shared<dfo_anim::Clip>();
    clip->name = "walk_markers";
    clip->fps = 20.0f;
    clip->frames = 9;
    clip->duration = 0.40f;
    clip->flags = dfo_df3::kClipLoop;
    clip->sourceNodes.push_back(MakeNode("Bip01 Pelvis", -1, 0.0f, 0.0f, 36.0f));
    clip->sourceRestScales.push_back(1.0f);

    Df2DfoTrack tr;
    tr.node = 0;
    tr.times = { 0.0f, 0.20f, 0.40f };
    tr.t = { 0.0f, 0.0f, 36.0f, 0.0f, 0.0f, 37.0f, 0.0f, 0.0f, 36.0f };
    tr.q = { 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    clip->tracks.push_back(tr);

    clip->markers.push_back(Df2DfoMarker{ 0.00f, "footstep_left" });
    clip->markers.push_back(Df2DfoMarker{ 0.22f, "footstep_right" });
    clip->markers.push_back(Df2DfoMarker{ 0.40f, "snd_step_end" });
    clip->notes.push_back(dfo_df3::ClipNote{ 0.11f, "fx muzzle" });
    return clip;
}

dfo_model::ModelDef BuildTestBip01Model()
{
    dfo_model::ModelDef md;
    md.name = "model/char/test_bip01";

    Df2Dfo dfo;
    dfo_df3::InitModelDefaults(dfo);
    dfo.nodes.push_back(MakeNode("origin", -1, 0.0f, 0.0f, 0.0f));               // 0
    dfo.nodes.push_back(MakeNode("Bip01 Pelvis", 0, 0.0f, 0.0f, 36.0f));         // 1
    dfo.nodes.push_back(MakeNode("Bip01 Spine", 1, 0.0f, 0.0f, 6.0f));           // 2
    dfo.nodes.push_back(MakeNode("Bip01 Spine1", 2, 0.0f, 0.0f, 6.0f));          // 3
    dfo.nodes.push_back(MakeNode("Bip01 Spine2", 3, 0.0f, 0.0f, 8.0f));          // 4
    dfo.nodes.push_back(MakeNode("Bip01 Neck", 4, 0.0f, 0.0f, 4.0f));            // 5
    dfo.nodes.push_back(MakeNode("Bip01 Head", 5, 0.0f, 0.0f, 6.0f));            // 6
    dfo.nodes.push_back(MakeNode("Bip01 L Clavicle", 4, 0.0f, 4.0f, 2.0f));      // 7
    dfo.nodes.push_back(MakeNode("Bip01 R Clavicle", 4, 0.0f, -4.0f, 2.0f));     // 8
    dfo.nodes.push_back(MakeNode("Bip01 L Thigh", 1, 0.0f, 4.5f, -2.0f));        // 9
    dfo.nodes.push_back(MakeNode("Bip01 L Calf", 9, 0.0f, 0.0f, -16.0f));        // 10
    dfo.nodes.push_back(MakeNode("Bip01 R Thigh", 1, 0.0f, -4.5f, -2.0f));       // 11
    dfo.nodes.push_back(MakeNode("Bip01 R Calf", 11, 0.0f, 0.0f, -16.0f));       // 12
    dfo.nodes.push_back(MakeNode("Bip01 Tail", 1, -4.0f, 0.0f, -2.0f));          // 13
    dfo.nodes.push_back(MakeNode("Bip01 Tail1", 13, -6.0f, 0.0f, -8.0f));        // 14
    dfo.nodes.push_back(MakeNode("FaceRoot", 6, 3.0f, 0.0f, 2.0f));              // 15
    dfo.nodes.push_back(MakeNode("EyelidUpper_L", 15, 2.0f, 1.5f, 2.0f));        // 16
    dfo.nodes.push_back(MakeNode("EyelidUpper_R", 15, 2.0f, -1.5f, 2.0f));       // 17
    dfo.nodes.push_back(MakeNode("tag_weapon_right", 4, 10.0f, -4.0f, 0.0f));    // 18

    dfo_df3::Extension ext;
    std::string err;
    CHECK(dfo_anim::Skeleton::FromDfo(dfo, ext, md.skeleton, err));

    // Anim 0: idle (0 deg spine2, 0 pelvX)
    dfo_model::AnimDef a0;
    a0.alias = "idle";
    a0.blendTime = 0.18f;
    a0.clip = MakeTwoKeyYawClip("idle", "Bip01 Spine2", 0.0f, 0.0f, 0.0f, 0.0f, 0.05f);
    a0.binding = dfo_anim::ClipBinding::Bind(*a0.clip, md.skeleton);
    md.anims.push_back(a0);

    // Anim 1: turn_90 (90 deg spine2, blendTime 0.18s)
    dfo_model::AnimDef a1;
    a1.alias = "aim_turn";
    a1.blendTime = 0.18f;
    a1.clip = MakeTwoKeyYawClip("aim_turn", "Bip01 Spine2", 90.0f, 90.0f, 0.0f, 0.0f, 0.05f);
    a1.binding = dfo_anim::ClipBinding::Bind(*a1.clip, md.skeleton);
    md.anims.push_back(a1);

    // Anim 2: subtick_sweep (0 -> 90 deg yaw and 0 -> 10 posX over 1 frame = 0.05s)
    dfo_model::AnimDef a2;
    a2.alias = "sweep";
    a2.blendTime = 0.18f;
    a2.clip = MakeTwoKeyYawClip("sweep", "Bip01 Pelvis", 0.0f, 90.0f, 0.0f, 10.0f, 0.05f);
    a2.binding = dfo_anim::ClipBinding::Bind(*a2.clip, md.skeleton);
    md.anims.push_back(a2);

    // Anim 3: marker loop clip
    dfo_model::AnimDef a3;
    a3.alias = "walk";
    a3.blendTime = 0.18f;
    a3.clip = MakeMarkerLoopClip();
    a3.binding = dfo_anim::ClipBinding::Bind(*a3.clip, md.skeleton);
    md.anims.push_back(a3);

    md.RebuildIndices();
    return md;
}

void TestSubTickFractionalInterpolation()
{
    dfo_model::ModelDef md = BuildTestBip01Model();
    const int pelvis = md.skeleton.FindBone("Bip01 Pelvis");
    CHECK(pelvis == 1);

    std::vector<dfo_anim::Mat3x4> world;
    std::vector<dfo_anim::Mat3x4> skin;

    // Sample halfway between frame 0 (t=0.00, x=0, yaw=0) and frame 1 (t=0.05, x=10, yaw=90).
    CHECK(md.EvaluatePoseAndSkinFractional(2, 0.025f, &world, &skin, nullptr, 0, true, false, -1, 0.0f, false));
    CHECK(world.size() == md.skeleton.BoneCount());
    CHECK(Near(world[(size_t)pelvis].m[3], 5.0f, 1e-3f));

    // At 45 deg Z rotation: forward column (m[0], m[4], m[8]) = (cos 45, sin 45, 0).
    const float cos45 = std::cos(45.0f * df3::anim::kDegToRad);
    const float sin45 = std::sin(45.0f * df3::anim::kDegToRad);
    CHECK(Near(world[(size_t)pelvis].m[0], cos45, 1e-3f));
    CHECK(Near(world[(size_t)pelvis].m[4], sin45, 1e-3f));

    // Also verify AnimSystem advances smoothly at 120 Hz between 20 Hz ticks.
    df3::anim::AnimSystem sys;
    df3::anim::EntityAnimInput in;
    in.stateKey = 1;
    in.modelIndex = 1;
    in.rawLegsAnim = 2;
    df3::anim::EntityAnimOutput out;

    sys.BeginFrame(1.0f / 120.0f, 0);
    CHECK(sys.EvaluateEntity(md, in, out)); // frame 0 -> t = 0
    CHECK(Near(out.worldBones[(size_t)pelvis].m[3], 0.0f, 1e-3f));

    for (int i = 1; i <= 3; ++i) {
        sys.BeginFrame(1.0f / 120.0f, i * 8333LL);
        CHECK(sys.EvaluateEntity(md, in, out));
    }
    // 3 * (1/120) = 0.025s -> halfway to frame 1!
    CHECK(Near(out.legsTimeSec, 0.025f, 1e-4f));
    CHECK(Near(out.worldBones[(size_t)pelvis].m[3], 5.0f, 1e-2f));
    CHECK(Near(out.worldBones[(size_t)pelvis].m[0], cos45, 1e-2f));
}

void TestCrossfadeMidpointAndUpperLowerSplit()
{
    dfo_model::ModelDef md = BuildTestBip01Model();
    const int pelvis = md.skeleton.FindBone("Bip01 Pelvis");
    const int spine2 = md.skeleton.FindBone("Bip01 Spine2");
    CHECK(pelvis >= 0 && spine2 >= 0);

    df3::anim::AnimSystem sys;
    df3::anim::EntityAnimInput in;
    in.stateKey = 2;
    in.modelIndex = 1;
    in.rawLegsAnim = 0; // idle (0 deg Spine2)
    df3::anim::EntityAnimOutput out;

    // Spawn on idle.
    sys.BeginFrame(0.01f, 0);
    CHECK(sys.EvaluateEntity(md, in, out));
    CHECK(Near(out.worldBones[(size_t)spine2].m[0], 1.0f, 1e-3f));

    // Switch to anim 1 (aim_turn: 90 deg Spine2, blendTime = 0.18s).
    in.rawLegsAnim = 1;
    sys.BeginFrame(0.0f, 10000);
    CHECK(sys.EvaluateEntity(md, in, out));

    // Step 0.09s (9 * 0.01s) -> exact 0.18s crossfade midpoint => ~45 deg SLERP!
    for (int i = 1; i <= 9; ++i) {
        sys.BeginFrame(0.01f, 10000 + i * 10000LL);
        CHECK(sys.EvaluateEntity(md, in, out));
    }
    const float cos45 = std::cos(45.0f * df3::anim::kDegToRad);
    const float sin45 = std::sin(45.0f * df3::anim::kDegToRad);
    CHECK(Near(out.worldBones[(size_t)spine2].m[0], cos45, 2e-2f));
    CHECK(Near(out.worldBones[(size_t)spine2].m[4], sin45, 2e-2f));

    // Step remaining 0.09s -> reaches full 90 deg target.
    for (int i = 1; i <= 9; ++i) {
        sys.BeginFrame(0.01f, 100000 + i * 10000LL);
        CHECK(sys.EvaluateEntity(md, in, out));
    }
    CHECK(Near(out.worldBones[(size_t)spine2].m[0], 0.0f, 1e-2f));
    CHECK(Near(out.worldBones[(size_t)spine2].m[4], 1.0f, 1e-2f));

    // Upper/lower body split: legs = sweep (moves pelvis X=10 at t=0.05), torso = aim_turn (90 deg Spine2).
    df3::anim::AnimSystem splitSys;
    df3::anim::EntityAnimInput sin;
    sin.stateKey = 3;
    sin.modelIndex = 1;
    sin.rawLegsAnim = 2;
    sin.rawLegsFrame = (1 << 13) | 1; // FRAME_EXPLICIT frame 1 -> Pelvis X = 10, yaw = 90
    sin.rawTorsoAnim = 1;             // aim_turn (90 deg Spine2)
    splitSys.BeginFrame(0.016f, 0);
    CHECK(splitSys.EvaluateEntity(md, sin, out));
    CHECK(Near(out.worldBones[(size_t)pelvis].m[3], 10.0f, 1e-2f));
    // Spine2 local 90 deg composes with Pelvis 90 deg -> total 180 deg (-1, 0, 0)!
    CHECK(Near(out.worldBones[(size_t)spine2].m[0], -1.0f, 1e-2f));
    CHECK(Near(out.worldBones[(size_t)spine2].m[4], 0.0f, 1e-2f));
}

void TestProceduralLayersFlinchRecoilAndSpring()
{
    dfo_model::ModelDef md = BuildTestBip01Model();
    const int spine2 = md.skeleton.FindBone("Bip01 Spine2");
    const int head = md.skeleton.FindBone("Bip01 Head");
    const int tail1 = md.skeleton.FindBone("Bip01 Tail1");
    CHECK(spine2 >= 0 && head >= 0 && tail1 >= 0);

    // 1. Aim pitch (+30 deg clamped, distributed across Spine/Spine1/Spine2).
    {
        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = 10;
        in.modelIndex = 1;
        in.rawLegsAnim = 0;
        in.applyAimPitch = true;
        in.aimPitchDeg = 30.0f;
        df3::anim::EntityAnimOutput out;
        sys.BeginFrame(0.016f, 0);
        CHECK(sys.EvaluateEntity(md, in, out));
        // Positive pitch rotates forward (+X) downward (-Z): m[8] = -sin(30) = -0.5.
        CHECK(Near(out.worldBones[(size_t)spine2].m[8], -std::sin(30.0f * df3::anim::kDegToRad), 2e-2f));
    }

    // 2. Head/neck look-at toward +Y target.
    {
        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = 11;
        in.modelIndex = 1;
        in.rawLegsAnim = 0;
        in.hasLookAt = true;
        in.lookAtWorld[0] = 100.0f;
        in.lookAtWorld[1] = 100.0f; // +45 deg left
        in.lookAtWorld[2] = 58.0f;
        df3::anim::EntityAnimOutput out;
        sys.BeginFrame(0.016f, 0);
        CHECK(sys.EvaluateEntity(md, in, out));
        // Head forward should yaw toward +Y (m[4] > 0.5).
        CHECK(out.worldBones[(size_t)head].m[4] > 0.5f);
    }

    // 3. Idle breathing (0.25 Hz): peak at 1.0s vs trough at 3.0s.
    CHECK(Near(df3::anim::EvalIdleBreathingPitchDeg(1.0f), 0.85f, 1e-4f));
    CHECK(Near(df3::anim::EvalIdleBreathingPitchDeg(3.0f), -0.85f, 1e-4f));

    // 4. Additive hit flinch decay (~0.18s) on health drop.
    {
        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = 12;
        in.modelIndex = 1;
        in.rawLegsAnim = 0;
        in.health = 100;
        df3::anim::EntityAnimOutput out;
        sys.BeginFrame(0.016f, 0);
        CHECK(sys.EvaluateEntity(md, in, out));
        CHECK(Near(sys.EntityFlinchAmplitude(12), 0.0f, 1e-5f));

        // Health drops 100 -> 70 -> triggers flinch.
        in.health = 70;
        sys.BeginFrame(0.0f, 16000);
        CHECK(sys.EvaluateEntity(md, in, out));
        const float peakFlinch = sys.EntityFlinchAmplitude(12);
        CHECK(peakFlinch > 0.8f);
        CHECK(out.worldBones[(size_t)spine2].m[8] > 0.10f); // pitched back (+Z)

        // Advance 0.18s in 18 steps -> decays to < 5% of peak.
        for (int i = 1; i <= 18; ++i) {
            sys.BeginFrame(0.01f, 16000 + i * 10000LL);
            CHECK(sys.EvaluateEntity(md, in, out));
        }
        CHECK(sys.EntityFlinchAmplitude(12) < peakFlinch * 0.05f);
    }

    // 5. Critically-damped spring viewmodel recoil decay.
    {
        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = -1;
        in.modelIndex = 2;
        in.isViewmodel = true;
        in.rawLegsAnim = 0;
        df3::anim::EntityAnimOutput out;

        sys.BeginFrame(0.016f, 0);
        CHECK(sys.EvaluateEntity(md, in, out));
        const float baseX = out.worldBones[0].m[3];

        sys.TriggerViewmodelRecoil(1.0f, false);
        sys.BeginFrame(0.02f, 20000);
        CHECK(sys.EvaluateEntity(md, in, out));
        const float kickedX = out.worldBones[0].m[3];
        CHECK(kickedX < baseX - 0.10f); // kicked backward (-X)
        CHECK(sys.ViewmodelRecoil().kickPitchPos < -0.2f);

        for (int i = 0; i < 40; ++i) {
            sys.BeginFrame(0.02f, 40000 + i * 20000LL);
            CHECK(sys.EvaluateEntity(md, in, out));
        }
        CHECK(Near(out.worldBones[0].m[3], baseX, 1e-2f));
        CHECK(Near(sys.ViewmodelRecoil().kickBackPos, 0.0f, 1e-2f));
    }

    // 6. Bip01 * SpringBoneSolver capsule colliders & tail trail.
    {
        dfo_anim::SpringBoneSolver solver;
        solver.Init(md.skeleton);
        CHECK(solver.HasChains());
        CHECK(solver.ChainCount() == 1);
        CHECK(solver.ColliderCount() == 4); // Bip01 Pelvis-Spine2, L/R Thigh-Calf, Head

        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = 13;
        in.modelIndex = 1;
        in.rawLegsAnim = 0;
        df3::anim::EntityAnimOutput out;

        sys.BeginFrame(1.0f / 60.0f, 0);
        CHECK(sys.EvaluateEntity(md, in, out));
        const float restTailX = out.worldBones[(size_t)tail1].m[3];

        for (int i = 1; i <= 20; ++i) {
            in.origin[0] += 4.0f;
            sys.BeginFrame(1.0f / 60.0f, i * 16667LL);
            CHECK(sys.EvaluateEntity(md, in, out));
        }
        CHECK(out.worldBones[(size_t)tail1].m[3] < restTailX - 1.0f);
    }
}

void TestProceduralBlinkCurveAndFacialFallback()
{
    CHECK(Near(df3::anim::EvalBlinkCurve(0.0f), 0.0f, 1e-5f));
    CHECK(Near(df3::anim::EvalBlinkCurve(0.05f), 1.0f, 1e-3f));
    CHECK(Near(df3::anim::EvalBlinkCurve(0.12f), 0.0f, 1e-5f));

    dfo_model::ModelDef md = BuildTestBip01Model();
    const int lidL = md.skeleton.FindBone("EyelidUpper_L");
    CHECK(lidL >= 0);

    df3::anim::AnimSystem sys;
    df3::anim::EntityAnimInput in;
    in.stateKey = 20;
    in.modelIndex = 1;
    in.rawLegsAnim = 0;
    df3::anim::EntityAnimOutput out;

    const float restLidZ = md.skeleton.nodes[(size_t)lidL].t[2];
    int blinkPeaks = 0;
    bool wasBlinking = false;
    // Step 10 seconds at 100 Hz -> should observe 2..3 natural blink cycles (~3-5s interval).
    for (int i = 0; i < 1000; ++i) {
        sys.BeginFrame(0.01f, i * 10000LL);
        CHECK(sys.EvaluateEntity(md, in, out));
        const bool isHigh = (out.blinkWeight > 0.7f);
        if (isHigh && !wasBlinking) {
            ++blinkPeaks;
            // Verify eyelid bone moved downward in FacialLayer fallback.
            CHECK(out.facialMorphHints.eyeBlink > 0.6f);
            CHECK(out.worldBones[(size_t)lidL].m[11] < md.skeleton.nodes[(size_t)lidL].t[2] + 66.0f);
            (void)restLidZ;
        }
        wasBlinking = isHigh;
    }
    CHECK(blinkPeaks >= 1 && blinkPeaks <= 4);
}

void TestDeterministicSingleFireMarkers()
{
    dfo_model::ModelDef md = BuildTestBip01Model();

    auto runAtHz = [&](int hz) {
        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = 30;
        in.modelIndex = 1;
        in.rawLegsAnim = 3; // walk_markers: loopSpan = 0.40 + 0.05 = 0.45s
        df3::anim::EntityAnimOutput out;

        int leftCount = 0;
        int rightCount = 0;
        int endCount = 0;
        int noteCount = 0;

        // Run slightly under 3.0 full cycles (3 * 0.45s = 1.35s; stop at 1.34s so cycle 4 doesn't start at t=0).
        const float dt = 1.0f / static_cast<float>(hz);
        const int totalSteps = static_cast<int>(std::floor(1.34f / dt));
        for (int s = 0; s < totalSteps; ++s) {
            sys.BeginFrame(dt, static_cast<int64_t>(s) * static_cast<int64_t>(dt * 1e6f));
            CHECK(sys.EvaluateEntity(md, in, out));
            for (const auto& m : out.firedMarkers) {
                if (m.name == "footstep_left") {
                    ++leftCount;
                } else if (m.name == "footstep_right") {
                    ++rightCount;
                } else if (m.name == "snd_step_end") {
                    ++endCount;
                } else if (m.name == "fx muzzle" && m.isNote) {
                    ++noteCount;
                }
            }
        }
        CHECK(leftCount == 3);
        CHECK(rightCount == 3);
        CHECK(endCount == 3);
        CHECK(noteCount == 3);
    };

    runAtHz(60);
    runAtHz(90);
    runAtHz(144);
}

void TestTorsoInterruptAndFadeOutPreserveLowerBody()
{
    dfo_model::ModelDef md = BuildTestBip01Model();
    md.torsoMask.assign(md.skeleton.BoneCount(), 0);
    for (const char* bname : { "Bip01 Spine", "Bip01 Spine1", "Bip01 Spine2", "Bip01 Neck", "Bip01 Head" }) {
        const int bi = md.skeleton.FindBone(bname);
        if (bi >= 0) {
            md.torsoMask[static_cast<size_t>(bi)] = 1;
        }
    }

    // Add a looping lower-body leg-sweep clip and two upper-body torso clips.
    dfo_model::AnimDef legWalk;
    legWalk.alias = "leg_sweep";
    legWalk.blendTime = 0.18f;
    {
        auto c = std::make_shared<dfo_anim::Clip>(*MakeTwoKeyYawClip("leg_sweep", "Bip01 L Thigh", 0.0f, 60.0f, 0.0f, 0.0f, 0.40f));
        legWalk.clip = c;
    }
    legWalk.binding = dfo_anim::ClipBinding::Bind(*legWalk.clip, md.skeleton);
    const int legAnimIdx = md.NumAnims();
    md.anims.push_back(legWalk);

    dfo_model::AnimDef torsoB;
    torsoB.alias = "torso_b";
    torsoB.blendTime = 0.18f;
    torsoB.clip = MakeTwoKeyYawClip("torso_b", "Bip01 Spine2", 45.0f, 45.0f, 0.0f, 0.0f, 0.40f);
    torsoB.binding = dfo_anim::ClipBinding::Bind(*torsoB.clip, md.skeleton);
    const int torsoBIdx = md.NumAnims();
    md.anims.push_back(torsoB);

    dfo_model::AnimDef torsoC;
    torsoC.alias = "torso_c";
    torsoC.blendTime = 0.18f;
    torsoC.clip = MakeTwoKeyYawClip("torso_c", "Bip01 Spine2", -45.0f, -45.0f, 0.0f, 0.0f, 0.40f);
    torsoC.binding = dfo_anim::ClipBinding::Bind(*torsoC.clip, md.skeleton);
    const int torsoCIdx = md.NumAnims();
    md.anims.push_back(torsoC);
    md.RebuildIndices();

    const int lThigh = md.skeleton.FindBone("Bip01 L Thigh");
    CHECK(lThigh >= 0);

    // 1. Mid-crossfade torso interrupt must NOT freeze lower-body legs.
    {
        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = 40;
        in.modelIndex = 1;
        in.rawLegsAnim = legAnimIdx;
        in.rawTorsoAnim = 1; // aim_turn
        df3::anim::EntityAnimOutput out;

        sys.BeginFrame(0.016f, 0);
        CHECK(sys.EvaluateEntity(md, in, out));
        in.rawTorsoAnim = torsoBIdx;
        sys.BeginFrame(0.01f, 16000);
        CHECK(sys.EvaluateEntity(md, in, out));
        in.rawTorsoAnim = torsoCIdx; // interrupt mid-crossfade
        sys.BeginFrame(0.01f, 26000);
        CHECK(sys.EvaluateEntity(md, in, out));
        const float thighAtInterrupt = out.worldBones[static_cast<size_t>(lThigh)].m[4];

        for (int i = 0; i < 8; ++i) {
            sys.BeginFrame(0.01f, 36000 + i * 10000LL);
            CHECK(sys.EvaluateEntity(md, in, out));
        }
        const float thighAfter = out.worldBones[static_cast<size_t>(lThigh)].m[4];
        CHECK(std::fabs(thighAfter - thighAtInterrupt) > 0.05f);
    }

    // 2. Torso fade-out (rawTorsoAnim -> 0) must NOT freeze lower-body legs.
    {
        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = 41;
        in.modelIndex = 1;
        in.rawLegsAnim = legAnimIdx;
        in.rawTorsoAnim = 1;
        df3::anim::EntityAnimOutput out;

        sys.BeginFrame(0.016f, 0);
        CHECK(sys.EvaluateEntity(md, in, out));
        in.rawTorsoAnim = 0; // fade-out torso back to legs
        sys.BeginFrame(0.01f, 16000);
        CHECK(sys.EvaluateEntity(md, in, out));
        const float thighAtFadeStart = out.worldBones[static_cast<size_t>(lThigh)].m[4];

        for (int i = 0; i < 8; ++i) {
            sys.BeginFrame(0.01f, 26000 + i * 10000LL);
            CHECK(sys.EvaluateEntity(md, in, out));
        }
        const float thighAfter = out.worldBones[static_cast<size_t>(lThigh)].m[4];
        CHECK(std::fabs(thighAfter - thighAtFadeStart) > 0.05f);
    }
}

void TestLoopFramePreLoopMarkerFiresOnce()
{
    dfo_model::ModelDef md = BuildTestBip01Model();
    auto clip = std::make_shared<dfo_anim::Clip>(*MakeMarkerLoopClip());
    clip->loopFrame = 2; // loopStart = 0.10s at 20 fps
    clip->markers.clear();
    clip->notes.clear();
    clip->markers.push_back(Df2DfoMarker{ 0.05f, "preloop_intro" });
    clip->markers.push_back(Df2DfoMarker{ 0.25f, "step_mid" });

    dfo_model::AnimDef a;
    a.alias = "run_loopframe";
    a.blendTime = 0.18f;
    a.clip = clip;
    a.binding = dfo_anim::ClipBinding::Bind(*a.clip, md.skeleton);
    const int animIdx = md.NumAnims();
    md.anims.push_back(a);
    md.RebuildIndices();

    df3::anim::AnimSystem sys;
    df3::anim::EntityAnimInput in;
    in.stateKey = 42;
    in.modelIndex = 1;
    in.rawLegsAnim = animIdx;
    df3::anim::EntityAnimOutput out;

    int preCount = 0;
    int midCount = 0;
    const float dt = 1.0f / 144.0f;
    for (int i = 0; i < 150; ++i) {
        sys.BeginFrame(dt, static_cast<int64_t>(i) * 6944LL);
        CHECK(sys.EvaluateEntity(md, in, out));
        for (const auto& m : out.firedMarkers) {
            if (m.name == "preloop_intro") {
                ++preCount;
            } else if (m.name == "step_mid") {
                ++midCount;
            }
        }
    }
    CHECK(preCount == 1);
    CHECK(midCount == 3);
}

void TestFace01GazeSaccadesBrowsEmotionsAndMorphs()
{
    dfo_model::ModelDef md = BuildTestBip01Model();
    static constexpr const char* kMorphNames[] = {
        "MORPH_M-B-P", "MORPH_C-T", "MORPH_E", "MORPH_A-I", "MORPH_O",
        "MORPH_F-V", "MORPH_L-Th", "MORPH_Q-W", "MORPH_U",
        "MORPH_LID-LSHUT", "MORPH_LID-RSHUT",
        "MORPH_EYE_LOOK_L", "MORPH_EYE_LOOK_R", "MORPH_EYE_LOOK_U", "MORPH_EYE_LOOK_D",
        "MORPH_BROWS-UP", "MORPH_BROW-LDN", "MORPH_BROW-RDN",
        "MORPH_FROWN", "MORPH_SNEER-L", "MORPH_SNEER-R",
        "MORPH_SMILE", "MORPH_PAIN", "MORPH_SURPRISE", "MORPH_ANGRY", "MORPH_JAW_WIDE"
    };
    md.morphNames.assign(std::begin(kMorphNames), std::end(kMorphNames));
    md.RebuildIndices();

    // 1. Eye gaze leads target to the left/up and triggers micro-saccades over time.
    {
        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = 701;
        in.modelIndex = 1;
        in.rawLegsAnim = 0;
        in.hasLookAt = true;
        in.lookAtWorld[0] = 90.0f;
        in.lookAtWorld[1] = 65.0f;  // left of actor (+Y)
        in.lookAtWorld[2] = 92.0f;  // above eye height (58)
        df3::anim::EntityAnimOutput out;

        for (int i = 0; i < 12; ++i) {
            sys.BeginFrame(0.016f, static_cast<int64_t>(i) * 16000LL);
            CHECK(sys.EvaluateEntity(md, in, out));
        }
        CHECK(out.facialMorphs.eyeLookL > 0.15f);
        CHECK(out.facialMorphs.eyeLookR < 0.05f);
        CHECK(out.facialMorphs.eyeLookU > 0.10f);

        // Step over 3 seconds with fixed straight-ahead lookAt -> micro-saccades must move gaze slightly.
        in.lookAtWorld[0] = 120.0f;
        in.lookAtWorld[1] = 0.0f;
        in.lookAtWorld[2] = 58.0f;
        float minGaze = 1.0f;
        float maxGaze = -1.0f;
        for (int i = 0; i < 200; ++i) {
            sys.BeginFrame(0.016f, (12 + i) * 16000LL);
            CHECK(sys.EvaluateEntity(md, in, out));
            const float gx = out.facialMorphs.eyeLookL - out.facialMorphs.eyeLookR;
            minGaze = std::min(minGaze, gx);
            maxGaze = std::max(maxGaze, gx);
        }
        CHECK((maxGaze - minGaze) > 0.05f);
    }

    // 2. Speaking drives brow emphasis with subtle natural L/R asymmetry; Angry/Smile/Pain drive FACS morphs.
    {
        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = 702;
        in.modelIndex = 1;
        in.rawLegsAnim = 0;
        in.facialViseme = 4; // D (wide open)
        in.facialVisemeWeight = 0.9f;
        in.facialEmotion = static_cast<int>(dfo_anim::FacialEmotion::Angry);
        in.facialEmotionWeight = 0.85f;
        df3::anim::EntityAnimOutput out;

        for (int i = 0; i < 20; ++i) {
            sys.BeginFrame(0.016f, static_cast<int64_t>(i) * 16000LL);
            CHECK(sys.EvaluateEntity(md, in, out));
        }
        CHECK(out.facialMorphs.angry > 0.50f);
        CHECK(out.facialMorphs.browDownL > 0.25f);
        CHECK(out.facialMorphs.browDownR > 0.25f);
        CHECK(std::fabs(out.facialMorphs.browDownL - out.facialMorphs.browDownR) > 0.01f);

        std::vector<float> weights(static_cast<size_t>(md.NumMorphs()), 0.0f);
        bool anyNonZero = false;
        df3::anim::ApplyFacialStateToMorphs(md, out.facialMorphs, 4, 0.9f, 5, 0.1f, weights, anyNonZero);
        CHECK(anyNonZero);
        CHECK(weights[static_cast<size_t>(md.MorphNumForName("MORPH_A-I"))] > 0.80f);
        CHECK(weights[static_cast<size_t>(md.MorphNumForName("MORPH_ANGRY"))] > 0.50f);
        CHECK(weights[static_cast<size_t>(md.MorphNumForName("MORPH_BROW-LDN"))] > 0.25f);
        CHECK(weights[static_cast<size_t>(md.MorphNumForName("MORPH_BROW-RDN"))] > 0.25f);

        // Dead state closes lids smoothly and clears angry expression.
        in.dead = true;
        in.facialViseme = 0;
        in.facialVisemeWeight = 0.0f;
        for (int i = 0; i < 40; ++i) {
            sys.BeginFrame(0.016f, (20 + i) * 16000LL);
            CHECK(sys.EvaluateEntity(md, in, out));
        }
        CHECK(out.facialMorphs.blinkL > 0.75f);
        CHECK(out.facialMorphs.blinkR > 0.75f);
        CHECK(out.facialMorphs.angry < 0.05f);
        CHECK(out.facialMorphs.eyeLookL < 0.02f && out.facialMorphs.eyeLookR < 0.02f);

        // 3. FIX-04 lip-sync refinement:
        //    (a) Reduced-morph models (only MORPH_O + MORPH_JAW_WIDE, e.g. Dorchev) MUST keep
        //        lips closed on bilabial M-B-P (viseme 1), not pop open into MORPH_O.
        //    (b) Open vowel A-I (viseme 4) drives subtle jaw synergy (MORPH_JAW_WIDE) for clear speech.
        dfo_model::ModelDef reducedMd = BuildTestBip01Model();
        reducedMd.morphNames = { "MORPH_O", "MORPH_JAW_WIDE" };
        reducedMd.RebuildIndices();
        std::vector<float> rw(2, 0.0f);
        bool rAny = false;
        df3::anim::FacialMorphWeights neutral{};
        df3::anim::ApplyFacialStateToMorphs(reducedMd, neutral, 1 /*M-B-P*/, 0.9f, 0, 0.0f, rw, rAny);
        CHECK(rw[0] < 0.01f); // MORPH_O must stay closed on M-B-P

        std::vector<float> fw(static_cast<size_t>(md.NumMorphs()), 0.0f);
        bool fAny = false;
        df3::anim::ApplyFacialStateToMorphs(md, neutral, 4 /*A-I*/, 0.75f, 0, 0.0f, fw, fAny);
        CHECK(fw[static_cast<size_t>(md.MorphNumForName("MORPH_JAW_WIDE"))] > 0.18f);
    }
}

void TestServerBoneOverrideModelSpaceAndEf2TorsoBlendBit()
{
    // 1. Bip01 Head rotated 90 deg in local rest space (3ds Max Bip01 convention where
    //    local +X points up along the neck): a model-space +35 deg yaw HeadWatch override
    //    MUST turn the face horizontally (+Y left), NEVER pitch it back at the ceiling (+Z).
    {
        dfo_model::ModelDef md = BuildTestBip01Model();
        const int headIdx = md.skeleton.FindBone("Bip01 Head");
        CHECK(headIdx >= 0);

        // Rotate Bip01 Head rest frame -90 deg around model Y so local +X points +Z (up),
        // matching real 3ds Max Bip01 Head bone orientation in EF2 .dfo skeletons.
        const float half = -90.0f * (3.14159265f / 180.0f) * 0.5f;
        md.skeleton.nodes[static_cast<size_t>(headIdx)].q[0] = 0.0f;
        md.skeleton.nodes[static_cast<size_t>(headIdx)].q[1] = std::sin(half);
        md.skeleton.nodes[static_cast<size_t>(headIdx)].q[2] = 0.0f;
        md.skeleton.nodes[static_cast<size_t>(headIdx)].q[3] = std::cos(half);

        // Forward nose point in head-local space: since local +X is +Z, local -Z is +X (forward).
        const float noseLocal[3] = { 0.0f, 0.0f, -10.0f };
        auto transformPt = [](const dfo_anim::Mat3x4& m, const float p[3], float out[3]) {
            out[0] = m.m[0] * p[0] + m.m[1] * p[1] + m.m[2] * p[2] + m.m[3];
            out[1] = m.m[4] * p[0] + m.m[5] * p[1] + m.m[6] * p[2] + m.m[7];
            out[2] = m.m[8] * p[0] + m.m[9] * p[1] + m.m[10] * p[2] + m.m[11];
        };

        df3::anim::AnimSystem sys;
        df3::anim::EntityAnimInput in;
        in.stateKey = 801;
        in.modelIndex = 1;
        in.rawLegsAnim = 0;

        df3::anim::EntityAnimOutput outBase;
        sys.BeginFrame(0.016f, 0);
        CHECK(sys.EvaluateEntity(md, in, outBase));
        float noseBase[3] = {};
        transformPt(outBase.worldBones[static_cast<size_t>(headIdx)], noseLocal, noseBase);

        dfo_model::BoneOverride ov{};
        ov.boneIndex = headIdx;
        // Quake EulerToQuat for +35 deg yaw around +Z: (0, 0, sin(17.5), cos(17.5)).
        const float yh = 35.0f * (3.14159265f / 180.0f) * 0.5f;
        ov.quat[0] = 0.0f;
        ov.quat[1] = 0.0f;
        ov.quat[2] = std::sin(yh);
        ov.quat[3] = std::cos(yh);
        ov.anglesDeg[0] = 0.0f;
        ov.anglesDeg[1] = 35.0f;
        ov.anglesDeg[2] = 0.0f;
        ov.hasAngles = true;
        in.overrides = &ov;
        in.numOverrides = 1;

        df3::anim::EntityAnimOutput outTurn;
        sys.BeginFrame(0.016f, 16000);
        CHECK(sys.EvaluateEntity(md, in, outTurn));
        float noseTurn[3] = {};
        transformPt(outTurn.worldBones[static_cast<size_t>(headIdx)], noseLocal, noseTurn);

        const float dY = noseTurn[1] - noseBase[1];
        const float dZ = std::fabs(noseTurn[2] - noseBase[2]);
        // Pure yaw turn MUST swing nose strongly toward +Y (~5.7u) with near-zero vertical Z drift.
        CHECK(dY > 4.0f);
        CHECK(dZ < 0.8f);
    }

    // 2. EF2 ClearTorsoAnim clears only ANIM_BLEND (1<<10), leaving old index bits intact.
    {
        const int staleWeaponTorso = 17; // ANIM_BLEND bit cleared -> must resolve to 0
        const int activeWeaponTorso = 17 | df3::anim::kEf2AnimBlendBit;
        CHECK(df3::anim::ResolveEf2TorsoAnim(staleWeaponTorso) == 0);
        CHECK(df3::anim::ResolveEf2TorsoAnim(activeWeaponTorso) == activeWeaponTorso);
    }
}

void TestLoopToggleBitPreservesWalkPhase()
{
    dfo_model::ModelDef md = BuildTestBip01Model();
    df3::anim::AnimSystem sys;
    df3::anim::EntityAnimInput in;
    in.stateKey = 901;
    in.modelIndex = 1;
    in.rawLegsAnim = 3; // looping "walk" (duration 0.40s)
    df3::anim::EntityAnimOutput out;

    sys.BeginFrame(0.05f, 0);
    CHECK(sys.EvaluateEntity(md, in, out));
    sys.BeginFrame(0.05f, 50000);
    CHECK(sys.EvaluateEntity(md, in, out));
    sys.BeginFrame(0.05f, 100000);
    CHECK(sys.EvaluateEntity(md, in, out));
    const float phaseBeforeToggle = out.legsTimeSec;
    CHECK(phaseBeforeToggle >= 0.09f && phaseBeforeToggle <= 0.11f);

    // Server flips ANIM_TOGGLEBIT (0x2000) when restarting the same looping walk clip:
    // phase must continue smoothly without resetting to 0 or self-crossfading.
    in.rawLegsAnim = 3 | 0x2000;
    sys.BeginFrame(0.05f, 150000);
    CHECK(sys.EvaluateEntity(md, in, out));
    CHECK(out.legsTimeSec > phaseBeforeToggle + 0.03f);
}

void TestRef01SpringBonePreservesInertiaAt240Fps()
{
    dfo_model::ModelDef md = BuildTestBip01Model();
    dfo_anim::SpringBoneSolver solver;
    solver.Init(md.skeleton);

    std::vector<dfo_anim::Mat3x4> world;
    std::vector<dfo_anim::Mat3x4> skin;
    CHECK(md.EvaluatePoseAndSkinFractional(0, 0.0f, &world, &skin, nullptr, 0, true, false, -1, 0.0f, false));

    const float axis[9] = { 1, 0, 0, 0, 1, 0, 0, 0, 1 };
    float org[3] = { 0.0f, 0.0f, 0.0f };
    solver.Step(md.skeleton, world, 1.0f / 240.0f, org, axis);

    // Move entity on a substeps==0 frame (dt = 1/240 < 1/120), then step to trigger a substep.
    org[0] = 20.0f;
    solver.Step(md.skeleton, world, 1.0f / 240.0f, org, axis);
    std::vector<dfo_anim::Mat3x4> worldMoved = world;
    solver.Step(md.skeleton, worldMoved, 1.0f / 240.0f, org, axis);

    const int tail1 = md.skeleton.FindBone("Bip01 Tail1");
    CHECK(tail1 >= 0);
    // Tail bone should have deflected backward (rotated from rest) instead of discarding inertia.
    const float dotFwd = world[(size_t)tail1].m[0] * worldMoved[(size_t)tail1].m[0] +
                         world[(size_t)tail1].m[4] * worldMoved[(size_t)tail1].m[4] +
                         world[(size_t)tail1].m[8] * worldMoved[(size_t)tail1].m[8];
    CHECK(dotFwd < 0.9999f);
}

void TestAnim03TwoBoneFootIkAndSlopeTilt()
{
    // Build a clean bipedal leg rig: Pelvis (z=36) -> L/R Thigh (z=34) -> Calf (z=18) -> Foot (z=4).
    dfo_anim::Skeleton skel;
    skel.name = "foot_ik_rig";
    skel.nodes.push_back(MakeNode("Bip01 Pelvis", -1, 0.0f, 0.0f, 36.0f)); // 0
    skel.nodes.push_back(MakeNode("Bip01 L Thigh", 0, 0.0f, 6.0f, -2.0f)); // 1 (world z=34)
    skel.nodes.push_back(MakeNode("Bip01 L Calf", 1, 1.0f, 0.0f, -16.0f)); // 2 (world z=18)
    skel.nodes.push_back(MakeNode("Bip01 L Foot", 2, -1.0f, 0.0f, -14.0f)); // 3 (world z=4)
    skel.nodes.push_back(MakeNode("Bip01 R Thigh", 0, 0.0f, -6.0f, -2.0f)); // 4 (world z=34)
    skel.nodes.push_back(MakeNode("Bip01 R Calf", 4, 1.0f, 0.0f, -16.0f)); // 5 (world z=18)
    skel.nodes.push_back(MakeNode("Bip01 R Foot", 5, -1.0f, 0.0f, -14.0f)); // 6 (world z=4)
    skel.restScales.assign(skel.nodes.size(), 1.0f);
    skel.topoOrder = { 0, 1, 2, 3, 4, 5, 6 };
    // Populate lookup indices via FromDfo-equivalent ModelDef rebuild.
    dfo_model::ModelDef md;
    md.skeleton = skel;
    // Build exact index lookup by round-tripping through Df2Dfo.
    Df2Dfo raw{};
    raw.nodes = skel.nodes;
    dfo_df3::Extension ext{};
    std::string err;
    CHECK(dfo_anim::Skeleton::FromDfo(raw, ext, md.skeleton, err));

    df3::anim::RigBoneCache bones;
    bones.Init(md.skeleton);
    CHECK(bones.hasFootIkRig);
    CHECK(Near(bones.footRestZ[0], 4.0f, 0.05f));
    CHECK(Near(bones.footRestZ[1], 4.0f, 0.05f));

    // 1. Step-up on left foot (+8u), right foot flat (0u): left ankle rises to z=12u, knee bends forward.
    {
        std::vector<dfo_anim::BonePose> local;
        dfo_anim::FillRestPose(md.skeleton, local);
        df3::anim::FootIkInput in{};
        in.enabled = true;
        in.hasGround[0] = true;
        in.groundOffsetZ[0] = 8.0f;
        in.hasGround[1] = true;
        in.groundOffsetZ[1] = 0.0f;
        df3::anim::FootIkState st{};
        CHECK(df3::anim::SolveTwoBoneFootIK(md.skeleton, bones, in, st, 0.016f, true, local));
        std::vector<dfo_anim::Mat3x4> world;
        dfo_anim::ComputeWorldMatrices(md.skeleton, local, world);
        CHECK(Near(world[3].m[11], 12.0f, 0.25f)); // left foot reaches +8u step
        CHECK(Near(world[6].m[11], 4.0f, 0.25f));  // right foot stays planted
        CHECK(world[2].m[3] > 2.5f);               // left knee bent forward (+X)
        // Flat step: foot local Z axis stays vertical (+Z ~ 1.0) despite shin bend.
        CHECK(world[3].m[10] > 0.99f);
    }

    // 2. Step-down on right foot (-8u), left foot flat (0u): pelvis drops -8u and both feet match terrain.
    {
        std::vector<dfo_anim::BonePose> local;
        dfo_anim::FillRestPose(md.skeleton, local);
        df3::anim::FootIkInput in{};
        in.enabled = true;
        in.hasGround[0] = true;
        in.groundOffsetZ[0] = 0.0f;
        in.hasGround[1] = true;
        in.groundOffsetZ[1] = -8.0f;
        df3::anim::FootIkState st{};
        CHECK(df3::anim::SolveTwoBoneFootIK(md.skeleton, bones, in, st, 0.016f, true, local));
        std::vector<dfo_anim::Mat3x4> world;
        dfo_anim::ComputeWorldMatrices(md.skeleton, local, world);
        CHECK(Near(world[0].m[11], 28.0f, 0.25f)); // pelvis dropped -8u
        CHECK(Near(world[3].m[11], 4.0f, 0.25f));  // left foot remains planted at 0u floor
        CHECK(Near(world[6].m[11], -4.0f, 0.25f)); // right foot reaches -8u lower step
    }

    // 3. Lifted swing foot (z=20u, lift=16u > 14u) gets stanceWeight == 0 and is NOT snapped down.
    {
        std::vector<dfo_anim::BonePose> local;
        dfo_anim::FillRestPose(md.skeleton, local);
        // Lift left foot up by shifting thigh/foot so ankle is at z=20u.
        local[1].t[2] += 16.0f;
        df3::anim::FootIkInput in{};
        in.enabled = true;
        in.hasGround[0] = true;
        in.groundOffsetZ[0] = -10.0f;
        in.hasGround[1] = true;
        in.groundOffsetZ[1] = 0.0f;
        df3::anim::FootIkState st{};
        df3::anim::SolveTwoBoneFootIK(md.skeleton, bones, in, st, 0.016f, true, local);
        std::vector<dfo_anim::Mat3x4> world;
        dfo_anim::ComputeWorldMatrices(md.skeleton, local, world);
        CHECK(Near(world[3].m[11], 20.0f, 0.25f)); // swinging foot untouched
    }

    // 4. Sloped ramp (20 deg) tilts ankle to match floor normal; steep 70 deg slope clamps to 35 deg.
    {
        std::vector<dfo_anim::BonePose> local;
        dfo_anim::FillRestPose(md.skeleton, local);
        df3::anim::FootIkInput in{};
        in.enabled = true;
        in.hasGround[0] = true;
        in.groundOffsetZ[0] = 0.0f;
        in.groundNormalModel[0][0] = std::sin(20.0f * df3::anim::kDegToRad);
        in.groundNormalModel[0][1] = 0.0f;
        in.groundNormalModel[0][2] = std::cos(20.0f * df3::anim::kDegToRad);
        in.hasGround[1] = true;
        in.groundOffsetZ[1] = 0.0f;
        in.groundNormalModel[1][0] = std::sin(70.0f * df3::anim::kDegToRad);
        in.groundNormalModel[1][1] = 0.0f;
        in.groundNormalModel[1][2] = std::cos(70.0f * df3::anim::kDegToRad);
        df3::anim::FootIkState st{};
        CHECK(df3::anim::SolveTwoBoneFootIK(md.skeleton, bones, in, st, 0.016f, true, local));
        std::vector<dfo_anim::Mat3x4> world;
        dfo_anim::ComputeWorldMatrices(md.skeleton, local, world);
        // Column 2 of foot world matrix (m[2], m[6], m[10]) is the rotated +Z up vector.
        CHECK(Near(world[3].m[10], std::cos(20.0f * df3::anim::kDegToRad), 0.02f));
        CHECK(Near(world[6].m[10], std::cos(35.0f * df3::anim::kDegToRad), 0.02f));
    }
}

} // namespace

int main()
{
    TestSubTickFractionalInterpolation();
    TestCrossfadeMidpointAndUpperLowerSplit();
    TestProceduralLayersFlinchRecoilAndSpring();
    TestProceduralBlinkCurveAndFacialFallback();
    TestDeterministicSingleFireMarkers();
    TestTorsoInterruptAndFadeOutPreserveLowerBody();
    TestLoopFramePreLoopMarkerFiresOnce();
    TestFace01GazeSaccadesBrowsEmotionsAndMorphs();
    TestServerBoneOverrideModelSpaceAndEf2TorsoBlendBit();
    TestLoopToggleBitPreservesWalkPhase();
    TestRef01SpringBonePreservesInertiaAt240Fps();
    TestAnim03TwoBoneFootIkAndSlopeTilt();
    if (gFails != 0) {
        std::fprintf(stderr, "dfo_anim_blend_test: %d failure(s)\n", gFails);
        return 1;
    }
    std::puts("dfo_anim_blend_test: PASS");
    return 0;
}
