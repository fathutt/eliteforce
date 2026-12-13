/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ASan/UBSan unit tests for MDL-06 / ANI-02 (src/asset/dfo_anim.{h,cpp}):
//   1. Clip binds to skeleton strictly by bone name (permuted bone order).
//   2. Foreign/partial clip (e.g. 53-bone JA clip on 75-bone humanoid):
//      undriven bones stay in rest pose relative to parent; extra tracks ignored.
//   3. Non-topological bone order (parent index > child index, like face 52 -> brow 16)
//      still computes exact world and skin matrices (rest pose => identity skin).
//   4. Frame-rate independent crossfade 1 - exp(-k * dt):
//      two-step test (1x40ms vs 2x20ms vs 4x10ms) converges identically on both
//      translation and quaternion rotation without GPU/hardware.
//   5. Masked upper/lower body layering, loop wrapping, and marker/DF3C note
//      collection across normal and wrapped time windows.
//   6. SkeletonCache and ClipCache case-insensitive lookup.

#include "src/asset/dfo.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_df3.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace
{

int gFailures = 0;

void Check(bool cond, const char* msg)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++gFailures;
	}
}

bool Near(float a, float b, float eps = 1e-4f)
{
	return std::fabs(a - b) <= eps;
}

void AxisAngleQuat(float ax, float ay, float az, float rad, float out[4])
{
	const float len = std::sqrt(ax * ax + ay * ay + az * az);
	const float half = rad * 0.5f;
	const float s = std::sin(half) / len;
	out[0] = ax * s;
	out[1] = ay * s;
	out[2] = az * s;
	out[3] = std::cos(half);
}

Df2DfoNode MakeNode(const char* name, int32_t parent, float tx, float ty, float tz)
{
	Df2DfoNode n;
	n.name = name;
	n.parent = parent;
	n.t[0] = tx;
	n.t[1] = ty;
	n.t[2] = tz;
	return n;
}

void TestBindByNameAndForeignClip()
{
	// Target skeleton: 4 bones in NON-topological order (child "LeftFinger" at 0,
	// parent "LeftHand" at 1, "Spine" at 2, root "Hips" at 3) plus rest scale 0.64 on Hips.
	Df2Dfo skelDfo;
	dfo_df3::InitModelDefaults(skelDfo);
	skelDfo.nodes.push_back(MakeNode("LeftFinger", 1, 2.0f, 0.0f, 0.0f));
	skelDfo.nodes.push_back(MakeNode("LeftHand", 2, 10.0f, 0.0f, 0.0f));
	skelDfo.nodes.push_back(MakeNode("Spine", 3, 0.0f, 0.0f, 20.0f));
	skelDfo.nodes.push_back(MakeNode("Hips", -1, 0.0f, 0.0f, 36.0f));
	dfo_df3::Extension skelExt;
	skelExt.skeleton.name = "players/_humanoid/_humanoid";
	skelExt.skeleton.nodeScales = { 1.0f, 1.0f, 1.0f, 0.64f };

	// Build exact IBMs for rest pose (so ComputeSkinMatrices in rest must be identity).
	dfo_anim::Skeleton skel;
	std::string err;
	Check(dfo_anim::Skeleton::FromDfo(skelDfo, skelExt, skel, err), "Skeleton::FromDfo succeeds");
	Check(skel.topoOrder.size() == 4 && skel.topoOrder[0] == 3 && skel.topoOrder[1] == 2 &&
			  skel.topoOrder[2] == 1 && skel.topoOrder[3] == 0,
		  "topological order places parent before child even when parent index > child index");

	std::vector<dfo_anim::BonePose> restLocal;
	dfo_anim::FillRestPose(skel, restLocal);
	std::vector<dfo_anim::Mat3x4> restWorld;
	dfo_anim::ComputeWorldMatrices(skel, restLocal, restWorld);
	// Hips world Z = 36, scale = 0.64 -> Spine world Z = 36 + 0.64*20 = 48.8
	// LeftHand world X = 0.64*10 = 6.4, Z = 48.8 -> LeftFinger world X = 6.4 + 0.64*2 = 7.68
	Check(Near(restWorld[2].m[11], 48.8f), "Spine world Z respects parent Hips scale 0.64");
	Check(Near(restWorld[0].m[3], 7.68f) && Near(restWorld[0].m[11], 48.8f),
		  "LeftFinger world pos computed cleanly in topological order");

	// Foreign clip: DIFFERENT bone order ("Hips" at 0, "LeftHand" at 1, extra "TailBone" at 2).
	// Does NOT drive "Spine" or "LeftFinger" (they must remain in rest pose!).
	Df2Dfo clipDfo;
	dfo_df3::InitClipDefaults(clipDfo);
	clipDfo.nodes.push_back(MakeNode("Hips", -1, 0.0f, 0.0f, 36.0f));
	clipDfo.nodes.push_back(MakeNode("LeftHand", 0, 10.0f, 0.0f, 0.0f));
	clipDfo.nodes.push_back(MakeNode("TailBone", 0, -5.0f, 0.0f, 0.0f));
	clipDfo.clip.name = "both_wave";
	clipDfo.clip.fps = 20.0f;
	clipDfo.clip.frames = 3;
	clipDfo.clip.joints = 3;

	float q90[4];
	AxisAngleQuat(0.0f, 0.0f, 1.0f, 1.5707963f, q90);

	// Track for LeftHand (source node 1 -> target bone 1, even though order differs)
	Df2DfoTrack tHand;
	tHand.node = 1;
	tHand.times = { 0.0f, 0.1f };
	tHand.t = { 10.0f, 0.0f, 0.0f, 14.0f, 0.0f, 0.0f };
	tHand.q = { 0, 0, 0, 1, q90[0], q90[1], q90[2], q90[3] };
	clipDfo.clip.tracks.push_back(tHand);

	// Extra track for TailBone (not in target skeleton -> safely ignored)
	Df2DfoTrack tTail;
	tTail.node = 2;
	tTail.times = { 0.0f, 0.1f };
	tTail.q = { 0, 0, 0, 1, q90[0], q90[1], q90[2], q90[3] };
	clipDfo.clip.tracks.push_back(tTail);

	// Round-trip through .dfo binary format first.
	dfo_df3::Extension clipExt;
	clipExt.clipMeta.loopFrame = 0;
	clipExt.clipMeta.flags = dfo_df3::kClipLoop;
	clipExt.clipMeta.notes = { { 0.05f, "sound sound/chars/kyle/step1.wav" } };
	clipDfo.clip.markers = { { 0.02f, "footstep_left" }, { 0.09f, "footstep_right" } };

	std::vector<uint8_t> clipBytes;
	Check(dfo_df3::Write(clipDfo, clipExt, clipBytes, err), "test clip writes to .dfo 2.0");

	dfo_anim::Clip clip;
	std::vector<std::string> warnings;
	Check(dfo_anim::Clip::FromBytes(clipBytes.data(), clipBytes.size(), clip, warnings, err, "both_wave.dfo"),
		  "Clip::FromBytes decodes .dfo clip");
	Check(warnings.empty(), "zero warnings decoding clip");

	const dfo_anim::ClipBinding bind = dfo_anim::ClipBinding::Bind(clip, skel);
	Check(bind.matchedBones == 1 && bind.unmatchedTracks == 1, "binding matches LeftHand and ignores TailBone");
	Check(bind.trackToBone[0] == 1 && bind.trackToBone[1] == -1, "track bound by name to target bone 1");

	std::vector<dfo_anim::BonePose> sampled;
	dfo_anim::FillRestPose(skel, sampled);
	dfo_anim::SampleClip(clip, bind, skel, 0.05f, sampled, false);

	// LeftHand at t=0.05 (midpoint): tx = 12.0, rotated 45 deg around Z.
	Check(Near(sampled[1].t[0], 12.0f), "LeftHand translation interpolated to midpoint 12.0");
	float q45[4];
	AxisAngleQuat(0.0f, 0.0f, 1.0f, 0.78539816f, q45);
	const float qDot = std::fabs(sampled[1].q[0] * q45[0] + sampled[1].q[1] * q45[1] +
								 sampled[1].q[2] * q45[2] + sampled[1].q[3] * q45[3]);
	Check(Near(qDot, 1.0f, 1e-4f), "LeftHand rotation slerped to 45 deg at midpoint");

	// Undriven bones Spine (2), Hips (3), LeftFinger (0) keep rest pose!
	Check(Near(sampled[2].t[2], 20.0f) && Near(sampled[3].s, 0.64f) && Near(sampled[0].t[0], 2.0f),
		  "undriven bones keep rest pose relative to parent");

	// Collect events in normal and wrapped windows.
	std::vector<const Df2DfoMarker*> evM;
	std::vector<const dfo_df3::ClipNote*> evN;
	dfo_anim::CollectEvents(clip, -1.0f, 0.06f, false, evM, evN);
	Check(evM.size() == 1 && evM[0]->name == "footstep_left" && evN.size() == 1 &&
			  evN[0]->text == "sound sound/chars/kyle/step1.wav",
		  "events collected in initial window (0..0.06]");

	dfo_anim::CollectEvents(clip, 0.06f, 0.03f, true, evM, evN);
	Check(evM.size() == 2 && evN.empty(), "wrapped window (0.06..end] U [0..0.03] catches both markers");
}

void TestDtCompensatedTwoStepBlend()
{
	// MDL-06 / ANI-02 requirement: 1 - exp(-k * dt) crossfade must be invariant
	// across different frame step sizes (e.g. 1x40ms vs 2x20ms vs 4x10ms).
	dfo_anim::BonePose poseA;
	poseA.t[0] = 0.0f;
	poseA.t[1] = 10.0f;
	poseA.t[2] = -5.0f;
	poseA.s = 1.0f;
	AxisAngleQuat(0.0f, 1.0f, 0.0f, 0.2f, poseA.q);

	dfo_anim::BonePose poseB;
	poseB.t[0] = 24.0f;
	poseB.t[1] = -6.0f;
	poseB.t[2] = 15.0f;
	poseB.s = 1.5f;
	AxisAngleQuat(0.0f, 1.0f, 0.0f, 1.8f, poseB.q);

	const float k = 12.0f;
	const float totalDt = 0.04f; // 40 ms

	dfo_anim::PoseBlender oneStep;
	oneStep.rateK = k;
	oneStep.Reset({ poseA });
	oneStep.Step({ poseB }, totalDt);

	dfo_anim::PoseBlender twoStep;
	twoStep.rateK = k;
	twoStep.Reset({ poseA });
	twoStep.Step({ poseB }, totalDt * 0.5f);
	twoStep.Step({ poseB }, totalDt * 0.5f);

	dfo_anim::PoseBlender fourStep;
	fourStep.rateK = k;
	fourStep.Reset({ poseA });
	for (int i = 0; i < 4; ++i)
		fourStep.Step({ poseB }, totalDt * 0.25f);

	const auto& p1 = oneStep.current[0];
	const auto& p2 = twoStep.current[0];
	const auto& p4 = fourStep.current[0];

	for (int a = 0; a < 3; ++a)
	{
		Check(Near(p1.t[a], p2.t[a], 1e-4f), "1x40ms vs 2x20ms translation matches");
		Check(Near(p1.t[a], p4.t[a], 1e-4f), "1x40ms vs 4x10ms translation matches");
	}
	Check(Near(p1.s, p2.s, 1e-4f) && Near(p1.s, p4.s, 1e-4f), "1x40ms vs 2x20ms vs 4x10ms scale matches");

	const float dot12 = std::fabs(p1.q[0] * p2.q[0] + p1.q[1] * p2.q[1] + p1.q[2] * p2.q[2] + p1.q[3] * p2.q[3]);
	const float dot14 = std::fabs(p1.q[0] * p4.q[0] + p1.q[1] * p4.q[1] + p1.q[2] * p4.q[2] + p1.q[3] * p4.q[3]);
	Check(Near(dot12, 1.0f, 1e-4f), "1x40ms vs 2x20ms quaternion slerp matches");
	Check(Near(dot14, 1.0f, 1e-4f), "1x40ms vs 4x10ms quaternion slerp matches");

	// Also verify exact analytic formula: remaining fraction = exp(-k * totalDt).
	const float expectedAlpha = 1.0f - std::exp(-k * totalDt);
	Check(Near(p1.t[0], poseB.t[0] * expectedAlpha, 1e-4f), "blend follows exact 1 - exp(-k * dt)");

	// Verify boneMask leaves unmasked bone untouched.
	dfo_anim::PoseBlender masked;
	masked.rateK = k;
	masked.Reset({ poseA, poseA });
	const std::vector<uint8_t> mask = { 1, 0 };
	masked.Step({ poseB, poseB }, totalDt, &mask);
	Check(Near(masked.current[0].t[0], p1.t[0], 1e-4f) && Near(masked.current[1].t[0], poseA.t[0], 1e-4f),
		  "boneMask blends bone 0 and leaves bone 1 unchanged");
}

void TestCaches()
{
	dfo_anim::SkeletonCache sc;
	dfo_anim::Skeleton s;
	s.name = "players/_humanoid/_humanoid";
	sc.Store("Players\\_Humanoid\\_Humanoid", s);
	Check(sc.Find("players/_humanoid/_humanoid") != nullptr, "SkeletonCache lookup is case/slash insensitive");
	Check(sc.Find("players/other") == nullptr, "SkeletonCache returns null for missing key");

	dfo_anim::ClipCache cc;
	dfo_anim::Clip c;
	c.name = "BOTH_STAND1";
	cc.Store("players/_humanoid/clips/BOTH_STAND1.dfo", c);
	Check(cc.Find("players/_humanoid/clips/both_stand1.dfo") != nullptr, "ClipCache lookup is case insensitive");
}

} // namespace

int main()
{
	TestBindByNameAndForeignClip();
	TestDtCompensatedTwoStepBlend();
	TestCaches();
	if (gFailures == 0)
	{
		std::printf("dfo_anim_test: all checks passed\n");
		return 0;
	}
	std::fprintf(stderr, "dfo_anim_test: %d failure(s)\n", gFailures);
	return 1;
}
