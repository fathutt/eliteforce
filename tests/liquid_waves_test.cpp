/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// VOL-04 + VOL-21 unit tests: Gerstner vertex waves + 16-ripple analytical ring buffer.

#include "src/render/vulkan/tr_liquid_waves.h"

#include <cmath>
#include <cstdio>

namespace
{

int gFail = 0;

void Check(bool cond, const char* msg)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++gFail;
	}
}

void TestGerstnerWaves()
{
	using namespace df3::liquid;

	// 1. Waterfall (abs(normal.z) <= 0.7) must NOT displace at all
	const float fallPos[3] = { 128.0f, 64.0f, 32.0f };
	const float fallNorm[3] = { 1.0f, 0.0f, 0.0f };
	const GerstnerResult fallRes = EvalGerstner(fallPos, fallNorm, 5.0f, 96.0f, 1.0f, 1.0f, false, false);
	Check(fallRes.pos[0] == fallPos[0] && fallRes.pos[1] == fallPos[1] && fallRes.pos[2] == fallPos[2],
		  "Vertical waterfall has zero Gerstner displacement");

	// 2. Explicit fall flag suppresses displacement even on horizontal face
	const float flatNorm[3] = { 0.0f, 0.0f, 1.0f };
	const GerstnerResult explicitFall = EvalGerstner(fallPos, flatNorm, 5.0f, 96.0f, 1.0f, 1.0f, true, false);
	Check(explicitFall.pos[2] == fallPos[2], "Explicit fall flag disables Gerstner displacement");

	// 3. normalScale == 0 disables displacement (flat reference shot)
	const GerstnerResult flatRes = EvalGerstner(fallPos, flatNorm, 5.0f, 96.0f, 1.0f, 0.0f, false, false);
	Check(flatRes.pos[0] == fallPos[0] && flatRes.pos[2] == fallPos[2],
		  "normalScale 0 produces zero Gerstner displacement");

	// 4. Horizontal water animates in time, stays bounded, and never flips normal downward
	float minZ = 1e9f, maxZ = -1e9f;
	for (int s = 0; s < 40; ++s)
	{
		const float p[3] = { (float)(s * 32), (float)(s * 19), 0.0f };
		const GerstnerResult r = EvalGerstner(p, flatNorm, (float)s * 0.25f, 96.0f, 1.0f, 1.0f, false, false);
		if (r.pos[2] < minZ) minZ = r.pos[2];
		if (r.pos[2] > maxZ) maxZ = r.pos[2];
		Check(r.normal[2] > 0.85f, "Gerstner wave normal stays upward (no self-intersection)");
		const float nlen = std::sqrt(r.normal[0] * r.normal[0] + r.normal[1] * r.normal[1] + r.normal[2] * r.normal[2]);
		Check(std::fabs(nlen - 1.0f) < 1e-4f, "Gerstner normal is unit length");
	}
	Check(maxZ - minZ > 1.5f && maxZ < 3.5f && minZ > -3.5f,
		  "Gerstner vertical swell is visible and bounded");

	// 5. speed == 0 freezes deterministically across different clock times (smokewater invariant)
	const GerstnerResult frozenA = EvalGerstner(fallPos, flatNorm, 1.0f, 96.0f, 0.0f, 1.0f, false, false);
	const GerstnerResult frozenB = EvalGerstner(fallPos, flatNorm, 99.0f, 96.0f, 0.0f, 1.0f, false, false);
	Check(frozenA.pos[2] == frozenB.pos[2] && frozenA.normal[0] == frozenB.normal[0],
		  "waveSpeed 0 freezes Gerstner height and normal across clock time");

	// 6. Tilted pool preserves its base tilt rather than snapping to (0,0,1)
	const float tiltNorm[3] = { 0.31225f, 0.0f, 0.95f };
	const GerstnerResult tiltRes = EvalGerstner(fallPos, tiltNorm, 2.0f, 96.0f, 1.0f, 1.0f, false, false);
	const float dotTilt = tiltRes.normal[0] * tiltNorm[0] + tiltRes.normal[1] * tiltNorm[1] + tiltRes.normal[2] * tiltNorm[2];
	Check(dotTilt > 0.99f && tiltRes.normal[0] > 0.20f,
		  "Tilted water surface preserves base normal tilt under Gerstner waves");
}

void TestWaterRippleRingBuffer()
{
	using namespace df3::liquid;

	RippleRingBuffer rb;
	rb.Clear();

	// 1. Add and deduplicate rapid same-spot ripples
	Check(rb.Add(100.0f, 200.0f, 16.0f, 10.0f), "First ripple inserted");
	Check(!rb.Add(102.0f, 201.0f, 16.0f, 10.02f), "Nearby rapid duplicate suppressed");
	Check(rb.Add(102.0f, 201.0f, 16.0f, 10.20f), "Same spot after dedup window accepted");

	// 2. Ring wraparound across > 16 ripples keeps latest 16
	rb.Clear();
	for (uint32_t i = 0; i < 24; ++i)
		Check(rb.Add((float)(i * 32), 0.0f, 0.0f, 10.0f + (float)i * 0.1f), "Distinct ripple added");

	float ubo[kMaxWaterRipples][4]{};
	const uint32_t active = rb.FillUniform(ubo, 12.5f);
	Check(active == kMaxWaterRipples, "Ring holds 16 active ripples after wraparound");

	// 3. Expanding ring wavefront has strong slope at r = speed * age, tiny slope far away or expired
	rb.Clear();
	rb.Add(0.0f, 0.0f, 0.0f, 1.0f);
	float slopeOnFront[2]{}, slopeFar[2]{}, slopeOtherFloor[2]{}, slopeExpired[2]{};
	// At t = 2.0s -> age = 1.0s -> front = 96u
	rb.EvalSlope(96.0f, 0.0f, 0.0f, 2.0f, slopeOnFront);
	rb.EvalSlope(400.0f, 0.0f, 0.0f, 2.0f, slopeFar);
	rb.EvalSlope(96.0f, 0.0f, 100.0f, 2.0f, slopeOtherFloor);
	rb.EvalSlope(96.0f, 0.0f, 0.0f, 6.0f, slopeExpired);

	Check(std::fabs(slopeOnFront[0]) > 0.05f, "Strong radial slope at expanding wavefront");
	Check(std::fabs(slopeFar[0]) < 1e-4f, "Negligible slope far outside ring");
	Check(slopeOtherFloor[0] == 0.0f && slopeOtherFloor[1] == 0.0f,
		  "Ripples do not leak across floors >48u away in Z");
	Check(slopeExpired[0] == 0.0f && slopeExpired[1] == 0.0f,
		  "Expired ripples contribute zero slope");
	Check(rb.FillUniform(ubo, 6.0f) == 0u, "Expired ripples zeroed out of UBO");
}

} // namespace

int main()
{
	TestGerstnerWaves();
	TestWaterRippleRingBuffer();
	if (gFail == 0)
	{
		std::printf("liquid_waves_test: PASS\n");
		return 0;
	}
	std::fprintf(stderr, "liquid_waves_test: %d failure(s)\n", gFail);
	return 1;
}
