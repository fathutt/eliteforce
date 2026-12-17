/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// MIG-08 unit tests: fragment-shader RF_DISINTEGRATE1/2 dissolve curve & thresholds.

#include "src/render/vulkan/tr_dissolve.h"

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

void TestDissolveBands()
{
	using namespace df3::dissolve;

	const float origin[3] = { 0.0f, 0.0f, 0.0f };
	const float thr = ComputeThresholdSq(200); // t = 9.0, thr = 81.0
	Check(std::fabs(thr - 81.0f) < 1e-4f, "ThresholdSq matches (elapsed * 0.045)^2");

	// Mode 0 (off): never discards, colorScale = 1
	{
		const float p[3] = { 0.0f, 0.0f, 0.0f };
		const EvalResult r = EvalFragment(kModeNone, origin, thr, p);
		Check(!r.discard && r.colorScale == 1.0f, "Mode None leaves fragment untouched");
	}

	// Mode 1 (RF_DISINTEGRATE1): inside threshold -> discard; bands [thr, +60, +150, +180, >+180]
	{
		const float pIn[3]    = { 5.0f, 0.0f, 0.0f };   // sqrDist = 25 < 81 -> discard
		const float pChar[3]  = { 10.0f, 0.0f, 0.0f };  // sqrDist = 100 in [81, 141) -> 0.0
		const float pDark[3]  = { 14.0f, 0.0f, 0.0f };  // sqrDist = 196 in [141, 231) -> 0.435
		const float pEdge[3]  = { 15.6f, 0.0f, 0.0f };  // sqrDist = 243.36 in [231, 261) -> 0.686
		const float pClean[3] = { 20.0f, 0.0f, 0.0f };  // sqrDist = 400 >= 261 -> 1.0

		Check(EvalFragment(kModeBody, origin, thr, pIn).discard, "Mode 1 discards inside threshold");
		const EvalResult rChar = EvalFragment(kModeBody, origin, thr, pChar);
		Check(!rChar.discard && rChar.colorScale == 0.0f, "Mode 1 blackens char band [thr, thr+60)");
		const EvalResult rDark = EvalFragment(kModeBody, origin, thr, pDark);
		Check(!rDark.discard && std::fabs(rDark.colorScale - 0.435295f) < 1e-4f, "Mode 1 darkens mid band");
		const EvalResult rEdge = EvalFragment(kModeBody, origin, thr, pEdge);
		Check(!rEdge.discard && std::fabs(rEdge.colorScale - 0.6862745f) < 1e-4f, "Mode 1 darkens edge band");
		const EvalResult rClean = EvalFragment(kModeBody, origin, thr, pClean);
		Check(!rClean.discard && rClean.colorScale == 1.0f, "Mode 1 preserves unburnt region");
	}

	// Mode 2 (RF_DISINTEGRATE2): inside threshold -> discard; outside -> full burn (1.0)
	{
		const float pIn[3]   = { 5.0f, 0.0f, 0.0f };
		const float pBurn[3] = { 10.0f, 0.0f, 0.0f };
		Check(EvalFragment(kModeBurn, origin, thr, pIn).discard, "Mode 2 discards inside threshold");
		const EvalResult rBurn = EvalFragment(kModeBurn, origin, thr, pBurn);
		Check(!rBurn.discard && rBurn.colorScale == 1.0f, "Mode 2 keeps full burn glow outside threshold");
	}
}

} // namespace

int main()
{
	TestDissolveBands();
	if (gFail == 0)
	{
		std::printf("dissolve_test: PASS\n");
		return 0;
	}
	std::fprintf(stderr, "dissolve_test: %d failure(s)\n", gFail);
	return 1;
}
