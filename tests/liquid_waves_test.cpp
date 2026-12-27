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

void TestChromaticDispersionAndCaustics()
{
	using namespace df3::liquid;

	// 1. Chromatic refraction offsets: zero dispersion => identical R/G/B offsets
	float offR[2]{}, offG[2]{}, offB[2]{};
	const float baseOff[2] = { 0.012f, -0.008f };
	ComputeChromaticRefractOffsets(baseOff, 40.0f, 0.0f, offR, offG, offB);
	Check(offR[0] == baseOff[0] && offG[0] == baseOff[0] && offB[0] == baseOff[0],
		  "Zero chroma leaves R/G/B refraction offsets identical");

	// 2. At zero thickness (shoreline), dispersion smoothly collapses to zero
	ComputeChromaticRefractOffsets(baseOff, 0.0f, 0.6f, offR, offG, offB);
	Check(std::fabs(offR[0] - baseOff[0]) < 1e-6f && std::fabs(offB[0] - baseOff[0]) < 1e-6f,
		  "Shoreline thickness=0 suppresses refraction dispersion");

	// 3. In clear water depth, Cauchy order holds: |R| < |G| < |B|
	ComputeChromaticRefractOffsets(baseOff, 48.0f, 0.6f, offR, offG, offB);
	const float lenR = std::sqrt(offR[0] * offR[0] + offR[1] * offR[1]);
	const float lenG = std::sqrt(offG[0] * offG[0] + offG[1] * offG[1]);
	const float lenB = std::sqrt(offB[0] * offB[0] + offB[1] * offB[1]);
	Check(lenR < lenG && lenG < lenB,
		  "Cauchy dispersion bends blue more than green and green more than red");

	// 4. Caustic depth envelope: 0 at shore, peaks in shallows, decays in deep water
	const float envShore = EvalCausticDepthEnvelope(0.0f);
	const float envShallow = EvalCausticDepthEnvelope(24.0f);
	const float envDeep = EvalCausticDepthEnvelope(400.0f);
	Check(envShore == 0.0f, "Caustic envelope is strictly zero at shoreline");
	Check(envShallow > 0.6f && envShallow <= 1.0f, "Caustic envelope is strong in shallow water");
	Check(envDeep < envShallow * 0.25f, "Caustic envelope fades smoothly in deep water");

	// 5. World dispersion spread grows with depth and clamps cleanly
	const float spreadZero = EvalCausticWorldSpread(32.0f, 0.0f);
	const float spreadShallow = EvalCausticWorldSpread(16.0f, 0.45f);
	const float spreadMid = EvalCausticWorldSpread(64.0f, 0.45f);
	const float spreadHuge = EvalCausticWorldSpread(2000.0f, 2.0f);
	Check(spreadZero == 0.0f, "Zero chroma produces zero caustic dispersion spread");
	Check(spreadMid > spreadShallow && spreadShallow > 0.0f, "Caustic dispersion spread scales with depth");
	Check(spreadHuge <= 45.0f, "Caustic dispersion spread stays bounded at extreme depth");
}

void TestNightWaterLighting()
{
	using namespace df3::liquid;

	// 1. Real linear HDR moon/planet sun radiance is preserved (no 1.5/maxC blow-up).
	float sunOut[3]{};
	const float moonDfw[3] = { 0.045f, 0.058f, 0.088f };
	const float zero3[3] = { 0.0f, 0.0f, 0.0f };
	ComputeLiquidSunColor(true, true, zero3, moonDfw, true, sunOut);
	Check(sunOut[0] < 0.10f && sunOut[2] < 0.12f && sunOut[2] > sunOut[0],
		  "DFW night moon preserves dim cool radiance instead of normalizing to 1.5");

	const float yavinPrime[3] = { 1.05f, 0.72f, 0.42f };
	ComputeLiquidSunColor(true, true, zero3, yavinPrime, true, sunOut);
	Check(std::fabs(sunOut[0] - 1.05f) < 1e-4f && sunOut[0] > sunOut[1] && sunOut[1] > sunOut[2],
		  "DFW Yavin Prime preserves warm amber HDR radiance");

	const float dimSun255[3] = { 15.0f, 20.0f, 30.0f };
	ComputeLiquidSunColor(false, true, dimSun255, zero3, true, sunOut);
	Check(sunOut[2] < 0.15f && sunOut[2] > sunOut[0],
		  "Legacy 0..255 dim moon scales linearly without blowing up to 1.5");

	const float extremeSun[3] = { 10.0f, 8.0f, 6.0f };
	ComputeLiquidSunColor(true, true, zero3, extremeSun, true, sunOut);
	Check(sunOut[0] <= 2.501f && sunOut[2] <= 2.501f,
		  "Extreme HDR sun color is softly capped for shader stability");

	ComputeLiquidSunColor(false, false, zero3, zero3, false, sunOut);
	Check(std::fabs(sunOut[0] - 0.35f) < 1e-4f && std::fabs(sunOut[2] - 0.50f) < 1e-4f,
		  "Sky-less room without map sun keeps stable specular/caustic fallback");

	// 2. Fallback scene light when no 3D lightgrid exists tracks DFW sky day/night mood.
	float fbNight[3]{}, fbAmber[3]{}, fbDay[3]{};
	const float nightZen[3] = { 0.010f, 0.016f, 0.036f };
	const float nightHor[3] = { 0.020f, 0.030f, 0.052f };
	ComputeLiquidFallbackLight(true, nightZen, nightHor, moonDfw, false, zero3, true, fbNight);
	Check(fbNight[0] < 0.08f && fbNight[1] < 0.08f && fbNight[2] < 0.12f,
		  "Night sky fallback lighting stays dark");

	ComputeLiquidFallbackLight(true, nightZen, nightHor, yavinPrime, false, zero3, true, fbAmber);
	Check(fbAmber[0] > fbAmber[1] && fbAmber[1] > fbAmber[2] && fbAmber[0] > 0.35f,
		  "Yavin Prime sky fallback lighting carries warm amber color");

	const float dayZen[3] = { 0.25f, 0.45f, 0.85f };
	const float dayHor[3] = { 0.65f, 0.75f, 0.88f };
	const float daySun[3] = { 1.20f, 1.10f, 0.95f };
	ComputeLiquidFallbackLight(true, dayZen, dayHor, daySun, false, zero3, true, fbDay);
	Check(fbDay[0] > 0.8f && fbDay[1] > 0.8f && fbDay[2] > 0.8f,
		  "Daytime sky fallback lighting remains full daylight brightness");

	// 3. Modulated liquid deep inscatter & shore foam obey local light (BUG-15).
	const float defDeep[3] = { 0.02f, 0.09f, 0.14f };
	const float defFoam[3] = { 0.92f, 0.95f, 0.98f };
	const float pitchBlack[3] = { 0.0f, 0.0f, 0.0f };
	const float jungleShade[3] = { 0.04f, 0.04f, 0.06f };
	const float yavinOpen[3] = { 0.88f, 0.48f, 0.23f };
	const float noonLight[3] = { 1.0f, 1.0f, 1.0f };

	float deepOut[3]{}, foamOut[3]{};
	EvalLitLiquidScatterAndFoam(defDeep, defFoam, pitchBlack, false, deepOut, foamOut);
	Check(deepOut[0] == 0.0f && deepOut[1] == 0.0f && deepOut[2] == 0.0f,
		  "Pitch-black cave produces zero glowing deep water scatter");
	Check(foamOut[0] == 0.0f && foamOut[1] == 0.0f && foamOut[2] == 0.0f,
		  "Pitch-black cave produces zero glowing neon-white foam");

	EvalLitLiquidScatterAndFoam(defDeep, defFoam, jungleShade, false, deepOut, foamOut);
	Check(deepOut[2] < defDeep[2] * 0.10f && foamOut[1] < defFoam[1] * 0.10f,
		  "Night jungle shade darkens water scatter and foam by >90%");

	EvalLitLiquidScatterAndFoam(defDeep, defFoam, yavinOpen, false, deepOut, foamOut);
	Check(deepOut[2] < 0.04f && foamOut[0] > foamOut[2] * 2.5f,
		  "Open Yavin Prime lighting suppresses daytime cyan and warms foam");

	EvalLitLiquidScatterAndFoam(defDeep, defFoam, noonLight, false, deepOut, foamOut);
	Check(std::fabs(deepOut[2] - defDeep[2]) < 1e-5f && std::fabs(foamOut[0] - defFoam[0]) < 1e-5f,
		  "Noon daylight preserves full authored deep water and foam colors");

	// Opaque molten lava ignores lightgrid darkening (self-emissive crust).
	EvalLitLiquidScatterAndFoam(defDeep, defFoam, pitchBlack, true, deepOut, foamOut);
	Check(std::fabs(deepOut[2] - defDeep[2]) < 1e-5f,
		  "Opaque lava preserves self-luminous body in pitch-black rooms");
}

} // namespace

int main()
{
	TestGerstnerWaves();
	TestWaterRippleRingBuffer();
	TestChromaticDispersionAndCaustics();
	TestNightWaterLighting();
	if (gFail == 0)
	{
		std::printf("liquid_waves_test: PASS\n");
		return 0;
	}
	std::fprintf(stderr, "liquid_waves_test: %d failure(s)\n", gFail);
	return 1;
}
