/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for MDL-07 (continuous ROFF clip sampling), CAM-01 (Catmull-Rom
// spline smoothness + quaternion slerp + easing), CAM-03 (dt-independent shake,
// breathing, damped look-at), CIN-02 (16:9 refdef narrowing), and UI-08
// (subtitle speaker extraction + word wrapping).

#include "game/common/cgame/cam_spline.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace
{

int g_failures = 0;

#define CHECK(cond, msg)                                                              \
	do                                                                                \
	{                                                                                 \
		if (!(cond))                                                                  \
		{                                                                             \
			std::fprintf(stderr, "FAIL (%s:%d): %s\n", __FILE__, __LINE__, (msg));    \
			++g_failures;                                                             \
		}                                                                             \
	} while (0)

bool Near(float a, float b, float eps = 1e-3f)
{
	return std::fabs(a - b) <= eps;
}

dfo_anim::Clip MakeCurvedRoffClip()
{
	// 5 keys at 10 Hz (0.0 .. 0.4 s) along a quarter-circle arc in XY with smooth yaw rotation.
	dfo_anim::Clip clip;
	clip.name = "test_arc";
	clip.fps = 10.0f;
	clip.frames = 4;
	clip.duration = 0.4f;
	clip.flags = dfo_df3::kClipRoff;

	Df2DfoTrack tr;
	tr.node = 0;
	const int N = 5;
	constexpr float kPi = 3.14159265358979323846f;
	for (int i = 0; i < N; ++i)
	{
		const float t = i * 0.1f;
		const float ang = (i / float(N - 1)) * (kPi * 0.5f);
		tr.times.push_back(t);
		tr.t.push_back(100.0f * std::cos(ang));
		tr.t.push_back(100.0f * std::sin(ang));
		tr.t.push_back(10.0f * float(i));

		float eul[3] = { 0.0f, 90.0f * (i / float(N - 1)), 0.0f };
		float q[4];
		df3_cam::QuakeEulerDegToQuat(eul, q);
		for (int k = 0; k < 4; ++k)
			tr.q.push_back(q[k]);
	}
	clip.tracks.push_back(tr);

	dfo_df3::ClipNote n0; n0.time = 0.0f;  n0.text = "fov 50";
	dfo_df3::ClipNote n1; n1.time = 0.15f; n1.text = "sound test.wav";
	dfo_df3::ClipNote n2; n2.time = 0.4f;  n2.text = "cut";
	clip.notes.push_back(n0);
	clip.notes.push_back(n1);
	clip.notes.push_back(n2);
	return clip;
}

void TestEaseAndAngles()
{
	CHECK(Near(df3_cam::EaseInOut(0.0f), 0.0f), "EaseInOut(0) == 0");
	CHECK(Near(df3_cam::EaseInOut(0.5f), 0.5f), "EaseInOut(0.5) == 0.5");
	CHECK(Near(df3_cam::EaseInOut(1.0f), 1.0f), "EaseInOut(1) == 1");
	// Ease-in starts slower than linear (u(0.1) < 0.1) and finishes slower than linear (u(0.9) > 0.9)
	CHECK(df3_cam::EaseInOut(0.1f) < 0.05f, "EaseInOut(0.1) eases in smoothly");
	CHECK(df3_cam::EaseInOut(0.9f) > 0.95f, "EaseInOut(0.9) eases out smoothly");

	// Shortest-path angle wrap: 350 deg -> 10 deg must cross 0 deg (+20 deg), NOT -340 deg!
	CHECK(Near(df3_cam::AngleDeltaDeg(350.0f, 10.0f), 20.0f), "AngleDelta 350->10 == +20");
	CHECK(Near(df3_cam::AngleDeltaDeg(10.0f, 350.0f), -20.0f), "AngleDelta 10->350 == -20");

	// Pure yaw wrap across 350 -> 10 deg via quaternion slerp must cross 0 deg exactly
	float ya[3] = { 0.0f, 350.0f, 0.0f };
	float yb[3] = { 0.0f,  10.0f, 0.0f };
	float ymid[3] = {};
	df3_cam::EvalQuatSlerpEuler(ya, yb, 0.5f, ymid);
	CHECK(Near(df3_cam::NormalizeAngle180(ymid[1]), 0.0f, 1e-3f), "QuatSlerp pure yaw 350->10 midpoint == 0");

	// Combined 3-axis slerp stays smooth & close to midpoint (accounting for SO(3) non-commutativity)
	float a[3] = { -15.0f, 350.0f, 5.0f };
	float b[3] = {  15.0f,  10.0f, -5.0f };
	float mid[3] = {};
	df3_cam::EvalQuatSlerpEuler(a, b, 0.5f, mid);
	CHECK(Near(mid[0], 0.0f, 3.0f), "QuatSlerp 3-axis midpoint pitch near 0");
	CHECK(Near(df3_cam::NormalizeAngle180(mid[1]), 0.0f, 3.0f), "QuatSlerp 3-axis shortest yaw across 360->0");
	CHECK(Near(mid[2], 0.0f, 3.0f), "QuatSlerp 3-axis midpoint roll near 0");
}

void TestRoffContinuousAndSecondDerivative()
{
	const dfo_anim::Clip clip = MakeCurvedRoffClip();
	df3_cam::RoffSample s0{}, sMid{}, sEnd{};
	CHECK(df3_cam::SampleRoffClip(clip, 0.0f, s0), "SampleRoffClip at t=0 succeeds");
	CHECK(Near(s0.posDelta[0], 0.0f) && Near(s0.posDelta[1], 0.0f) && Near(s0.posDelta[2], 0.0f),
	      "t=0 posDelta is zero");
	CHECK(!s0.finished, "t=0 not finished");

	CHECK(df3_cam::SampleRoffClip(clip, 0.2f, sMid), "SampleRoffClip at t=0.2 succeeds");
	// Key 2 is at ang=pi/4 -> (70.71, 70.71, 20) relative to key 0 (100, 0, 0) -> (-29.29, +70.71, +20)
	CHECK(Near(sMid.posDelta[0], 100.0f * std::cos(0.78539816f) - 100.0f, 0.1f), "t=0.2 passes through key 2 X");
	CHECK(Near(sMid.posDelta[1], 100.0f * std::sin(0.78539816f), 0.1f), "t=0.2 passes through key 2 Y");
	CHECK(Near(sMid.rotDelta[1], 45.0f, 0.5f), "t=0.2 yaw delta == 45 deg");

	CHECK(df3_cam::SampleRoffClip(clip, 0.45f, sEnd), "SampleRoffClip past end clamps cleanly");
	CHECK(sEnd.finished, "past duration marks finished");
	CHECK(Near(sEnd.posDelta[0], -100.0f, 0.1f) && Near(sEnd.posDelta[1], 100.0f, 0.1f),
	      "end delta matches final key");

	// CAM-01 acceptance criterion: compare peak second derivative at 100 Hz (dt=0.01s)
	// between continuous Catmull-Rom sampling and piecewise-linear keyframe stepping.
	const int steps = 40; // 0.00 .. 0.40 s in 0.01 s steps
	std::vector<float> sx(steps + 1), sy(steps + 1), lx(steps + 1), ly(steps + 1);
	for (int i = 0; i <= steps; ++i)
	{
		const float t = i * 0.01f;
		df3_cam::RoffSample s{};
		df3_cam::SampleRoffClip(clip, t, s);
		sx[i] = s.posDelta[0];
		sy[i] = s.posDelta[1];

		// Reference piecewise-linear evaluation between 10 Hz keys
		const int k = std::min(3, i / 10);
		const float u = (t - k * 0.1f) / 0.1f;
		const auto& tr = clip.tracks[0];
		lx[i] = (tr.t[k * 3 + 0] + (tr.t[(k + 1) * 3 + 0] - tr.t[k * 3 + 0]) * u) - tr.t[0];
		ly[i] = (tr.t[k * 3 + 1] + (tr.t[(k + 1) * 3 + 1] - tr.t[k * 3 + 1]) * u) - tr.t[1];
	}
	float maxSplineD2 = 0.0f, maxLinearD2 = 0.0f;
	for (int i = 1; i < steps; ++i)
	{
		const float sd2 = std::hypot(sx[i + 1] - 2.0f * sx[i] + sx[i - 1],
		                             sy[i + 1] - 2.0f * sy[i] + sy[i - 1]);
		const float ld2 = std::hypot(lx[i + 1] - 2.0f * lx[i] + lx[i - 1],
		                             ly[i + 1] - 2.0f * ly[i] + ly[i - 1]);
		if (sd2 > maxSplineD2) maxSplineD2 = sd2;
		if (ld2 > maxLinearD2) maxLinearD2 = ld2;
	}
	CHECK(maxSplineD2 < maxLinearD2 * 0.35f,
	      "Catmull-Rom peak 2nd derivative is dramatically lower than piecewise-linear key spikes");

	// Notetrack windowing: collect without duplicates or misses across arbitrary dt steps
	std::vector<const char*> notes;
	df3_cam::CollectRoffNotesInWindow(clip, -1.0f, 0.05f, notes);
	CHECK(notes.size() == 1 && std::strcmp(notes[0], "fov 50") == 0, "Note at t=0 fires on first step");
	notes.clear();
	df3_cam::CollectRoffNotesInWindow(clip, 0.05f, 0.20f, notes);
	CHECK(notes.size() == 1 && std::strcmp(notes[0], "sound test.wav") == 0, "Note at t=0.15 fires once");
	notes.clear();
	df3_cam::CollectRoffNotesInWindow(clip, 0.20f, 0.45f, notes);
	CHECK(notes.size() == 1 && std::strcmp(notes[0], "cut") == 0, "Note at t=0.40 fires on final step");
}

void TestCameraLayers()
{
	// Shake: deterministic at same elapsedSec, decays to 0 at end, non-zero in middle
	float p1[3], a1[3], p2[3], a2[3], pEnd[3], aEnd[3];
	df3_cam::EvalShakeOffset(0.25f, 1.0f, 4.0f, 60.0f, p1, a1);
	df3_cam::EvalShakeOffset(0.25f, 1.0f, 4.0f, 60.0f, p2, a2);
	CHECK(Near(p1[0], p2[0], 1e-6f) && Near(a1[1], a2[1], 1e-6f), "Shake is deterministic for same time");
	CHECK(std::fabs(p1[0]) + std::fabs(p1[1]) + std::fabs(p1[2]) > 0.05f, "Shake produces non-zero displacement");
	df3_cam::EvalShakeOffset(1.05f, 1.0f, 4.0f, 60.0f, pEnd, aEnd);
	CHECK(Near(pEnd[0], 0.0f) && Near(aEnd[0], 0.0f), "Shake returns cleanly to zero past duration");

	// Breathing: zero on wide architectural lens (FOV >= 65), subtle non-zero on close-up (FOV 32)
	float bpW[3], baW[3], bpC[3], baC[3];
	df3_cam::EvalBreathOffset(1.7f, 68.0f, 1.0f, bpW, baW);
	CHECK(Near(bpW[0], 0.0f) && Near(baW[0], 0.0f) && Near(baW[1], 0.0f), "Breathing is zero on wide lens");
	df3_cam::EvalBreathOffset(1.7f, 32.0f, 1.0f, bpC, baC);
	const float magAng = std::fabs(baC[0]) + std::fabs(baC[1]);
	CHECK(magAng > 0.005f && magAng < 0.25f, "Breathing on close-up is subtle and sub-degree");

	// Damped look-at: dt-invariant! 1 step of 0.1s must equal 10 steps of 0.01s.
	const float startDeg[3] = { 0.0f, 350.0f, 0.0f };
	const float targetDeg[3] = { 10.0f, 30.0f, 0.0f };
	float oneStep[3] = {};
	df3_cam::EvalLookAtDamped(startDeg, targetDeg, 5.0f, 0.1f, oneStep);

	float cur[3] = { startDeg[0], startDeg[1], startDeg[2] };
	for (int i = 0; i < 10; ++i)
	{
		float next[3] = {};
		df3_cam::EvalLookAtDamped(cur, targetDeg, 5.0f, 0.01f, next);
		cur[0] = next[0]; cur[1] = next[1]; cur[2] = next[2];
	}
	CHECK(Near(oneStep[0], cur[0], 0.05f) && Near(df3_cam::AngleDeltaDeg(oneStep[1], cur[1]), 0.0f, 0.05f),
	      "EvalLookAtDamped is framerate-independent (1x0.1s == 10x0.01s)");
}

void TestLetterboxViewport()
{
	// Ultrawide 21:9 (2560x1080) narrows refdef to 1920x1080 centered at x=320
	const auto uw = df3_cam::ComputeLetterboxViewport(2560, 1080, 1.0f);
	CHECK(uw.sideBars, "2560x1080 uses sidebars");
	CHECK(uw.width == 1920 && uw.height == 1080 && uw.x == 320 && uw.y == 0,
	      "2560x1080 narrows refdef strictly to 16:9 (1920x1080 @ x=320)");

	// Half progress on 21:9 smoothly narrows halfway
	const auto uwHalf = df3_cam::ComputeLetterboxViewport(2560, 1080, 0.5f);
	CHECK(uwHalf.width == 2240 && uwHalf.x == 160, "50% progress narrows 21:9 halfway");

	// Native 16:9 (1920x1080) keeps full width and uses top/bottom bars
	const auto hd = df3_cam::ComputeLetterboxViewport(1920, 1080, 1.0f);
	CHECK(!hd.sideBars && hd.width == 1920 && hd.x == 0, "1920x1080 keeps full width");

	// Super-ultrawide 32:9 (5120x1440) narrows refdef to 2560x1440 @ x=1280
	const auto suw = df3_cam::ComputeLetterboxViewport(5120, 1440, 1.0f);
	CHECK(suw.sideBars && suw.width == 2560 && suw.height == 1440 && suw.x == 1280 && suw.y == 0,
	      "5120x1440 narrows refdef strictly to 16:9 (2560x1440 @ x=1280)");

	// Virtual-space margin rects for 5120x1440 (virtualWidth=1706.6667, height=480)
	const float vW = 480.0f * (5120.0f / 1440.0f);
	const auto margins = df3_cam::ComputeViewportMarginRects(5120, 1440, suw.x, suw.y, suw.width, suw.height, vW, 480.0f);
	CHECK(margins.size() == 2, "32:9 pillarbox yields exactly 2 side margin rects");
	if (margins.size() == 2)
	{
		const float expectedBar = vW * 0.25f;
		CHECK(Near(margins[0].x, 0.0f, 1e-3f) && Near(margins[0].width, expectedBar, 1e-2f) && Near(margins[0].height, 480.0f, 1e-3f),
		      "Left margin covers [0, 25%] in virtual screen space without entering 3D viewport");
		CHECK(Near(margins[1].x, vW * 0.75f, 1e-2f) && Near(margins[1].width, expectedBar, 1e-2f) && Near(margins[1].height, 480.0f, 1e-3f),
		      "Right margin covers [75%, 100%] in virtual screen space without entering 3D viewport");
	}

	// uiScale=1.5 scales virtual screen space proportionally
	const auto marginsScaled = df3_cam::ComputeViewportMarginRects(5120, 1440, suw.x, suw.y, suw.width, suw.height, vW / 1.5f, 480.0f / 1.5f);
	CHECK(marginsScaled.size() == 2 && Near(marginsScaled[0].width, (vW / 1.5f) * 0.25f, 1e-2f) && Near(marginsScaled[1].x, (vW / 1.5f) * 0.75f, 1e-2f),
	      "Margins scale cleanly with r_uiScale");

	// Fullscreen refdef (no narrowing) emits zero margin rects
	const auto none = df3_cam::ComputeViewportMarginRects(5120, 1440, 0, 0, 5120, 1440, vW, 480.0f);
	CHECK(none.empty(), "Full-viewport refdef emits zero margin rects");
}

void TestSubtitles()
{
	// Speaker inferred from audio path + clean word wrap
	const auto s1 = df3_cam::FormatSubtitle(
		"The Imperial Remnant has been moving stolen crystals from the Valley of the Jedi to an outpost on Kejim.",
		"sound/chars/mothma/03mom001.wav", 42);
	CHECK(s1.speaker == "Mon Mothma", "Speaker extracted from sound/chars/mothma/ path");
	CHECK(s1.lines.size() >= 2 && s1.lines.size() <= 4, "Long sentence wrapped into clean lines");
	for (const auto& ln : s1.lines)
		CHECK((int)ln.size() <= 42, "Every wrapped line fits maxLineChars without breaking words");

	// Explicit speaker prefix overrides audio path
	const auto s2 = df3_cam::FormatSubtitle("Kyle Katarn: That doesn't sound like a routine recon.", "sound/chars/other/foo.wav", 56);
	CHECK(s2.speaker == "Kyle Katarn", "Explicit speaker prefix parsed");
	CHECK(s2.text == "That doesn't sound like a routine recon.", "Prefix stripped cleanly from body text");
}

void TestOpticalDofCoC()
{
	// Inside sharp focal band [110 - 40, 110 + 40] = [70, 150], CoC must be strictly zero
	CHECK(Near(df3_cam::EvalOpticalCoC(110.0f, 110.0f, 80.0f, 2.8f), 0.0f), "CoC at focus plane is 0");
	CHECK(Near(df3_cam::EvalOpticalCoC(75.0f, 110.0f, 80.0f, 2.8f), 0.0f), "CoC inside near focal band is 0");
	CHECK(Near(df3_cam::EvalOpticalCoC(148.0f, 110.0f, 80.0f, 2.8f), 0.0f), "CoC inside far focal band is 0");

	// Midground (dist=200) must stay gentle (< 0.45), not slam to 1.0 like the old linear formula
	const float mid = df3_cam::EvalOpticalCoC(200.0f, 110.0f, 80.0f, 2.8f);
	CHECK(mid > 0.1f && mid < 0.45f, "Midground CoC is gentle (no nearsighted soup)");

	// Far background softens smoothly, near foreground is negative
	const float farBg = df3_cam::EvalOpticalCoC(4000.0f, 110.0f, 80.0f, 2.8f);
	const float nearFg = df3_cam::EvalOpticalCoC(40.0f, 110.0f, 80.0f, 2.8f);
	CHECK(farBg > mid && farBg <= 1.0f, "Far background CoC grows smoothly");
	CHECK(nearFg < -0.1f && nearFg >= -1.0f, "Near foreground CoC is negative");

	// Smaller aperture (larger f-stop f/5.6) reduces CoC monotonically
	const float midF56 = df3_cam::EvalOpticalCoC(200.0f, 110.0f, 80.0f, 5.6f);
	CHECK(midF56 > 0.0f && midF56 < mid * 0.6f, "Larger f-stop narrows CoC");
}

void TestAutoFocusRackFocus()
{
	// Zero lerp snaps immediately and clamps minimum focus distance to 1.0
	CHECK(Near(df3_cam::EvalFocusDistanceDamped(50.0f, 240.0f, 0.0f, 0.016f), 240.0f), "Zero lerp snaps to target");
	CHECK(Near(df3_cam::EvalFocusDistanceDamped(50.0f, -10.0f, 0.0f, 0.016f), 1.0f), "Negative target clamped to 1.0");

	// Frame-rate invariance: 10 steps of 30ms == 30 steps of 10ms over 300ms rack-focus
	float dist30 = 80.0f;
	for (int i = 0; i < 10; ++i)
		dist30 = df3_cam::EvalFocusDistanceDamped(dist30, 280.0f, 300.0f, 0.030f);

	float dist100 = 80.0f;
	for (int i = 0; i < 30; ++i)
		dist100 = df3_cam::EvalFocusDistanceDamped(dist100, 280.0f, 300.0f, 0.010f);

	CHECK(Near(dist30, dist100, 1e-2f), "Rack-focus damping is frame-rate invariant");
	// After 1 * lerpMs (3 tau), should have covered ~95% of the 200u jump (80 + 190 = 270)
	CHECK(dist30 > 268.0f && dist30 < 273.0f, "Rack-focus covers ~95% of distance within lerpMs");
}

} // namespace

int main()
{
	TestEaseAndAngles();
	TestRoffContinuousAndSecondDerivative();
	TestCameraLayers();
	TestLetterboxViewport();
	TestSubtitles();
	TestOpticalDofCoC();
	TestAutoFocusRackFocus();

	if (g_failures > 0)
	{
		std::fprintf(stderr, "cam_spline_test: %d FAILURE(S)\n", g_failures);
		return 1;
	}
	std::printf("cam_spline_test: ALL PASS\n");
	return 0;
}
