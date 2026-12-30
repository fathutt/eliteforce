/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// UX-01 regression tests:
//  1) FirstPersonBodyController crouch pullback, swim/ladder suppression, and
//     unshifted shadow origin/angles (no -10.5u pullback or -28 deg fake slide pitch).
//  2) CG_Diegetic ComputeEpsConduitColor distinct colors for all 5 EpsConduitLinkKind values.
//  3) RmlUi HUD / weapon wheel MagLeap [SPACE] prompt and tactical wheel wedges.

#include "src/game/cgame/cg_diegetic.h"
#include "src/game/cgame/cg_firstperson_body.h"
#include "src/ui/rml/rml_hud_logic.h"
#include "src/ui/rml/rml_weapon_wheel.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{

int gChecks = 0;
int gFails = 0;

#define CHECK(cond)                                                                           \
	do                                                                                        \
	{                                                                                         \
		++gChecks;                                                                            \
		if (!(cond))                                                                          \
		{                                                                                     \
			++gFails;                                                                         \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
		}                                                                                     \
	} while (0)

float Vec3Dist(const float a[3], const float b[3])
{
	const float dx = a[0] - b[0];
	const float dy = a[1] - b[1];
	const float dz = a[2] - b[2];
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

void TestFirstPersonBodyControls()
{
	hz_fba::FirstPersonBodyController ctrl;
	hz_fba::FirstPersonBodyInput in{};
	in.playerOrigin[0] = 120.0f;
	in.playerOrigin[1] = -40.0f;
	in.playerOrigin[2] = 24.0f;
	in.viewYawDeg = 30.0f;
	in.viewPitchDeg = 0.0f;

	// Standing level: 1st-person body pulls back, shadow origin/angles remain unshifted.
	const auto pStandLevel = ctrl.Update(in, 0.016f);
	CHECK(pStandLevel.active);
	CHECK(pStandLevel.backOffsetUnits > 10.0f);
	CHECK(Vec3Dist(pStandLevel.origin, in.playerOrigin) > 10.0f);
	CHECK(Vec3Dist(pStandLevel.shadowOrigin, in.playerOrigin) < 1e-3f);
	CHECK(std::fabs(pStandLevel.shadowAngles[0]) < 1e-3f);
	CHECK(std::fabs(hz_fba::WrapAngle180(pStandLevel.shadowAngles[1] - pStandLevel.bodyYawDeg)) < 1e-3f);
	CHECK(std::fabs(pStandLevel.shadowAngles[2]) < 1e-3f);
	CHECK(pStandLevel.shadowAxis[2][2] > 0.99f);

	// Looking down while crouched must keep higher pullback than standing to avoid chest clip.
	in.viewPitchDeg = 65.0f;
	in.crouched = false;
	const auto pStandDown = ctrl.Update(in, 0.016f);
	CHECK(pStandDown.active);
	CHECK(pStandDown.backOffsetUnits < 5.0f);

	in.crouched = true;
	const auto pCrouchDown = ctrl.Update(in, 0.016f);
	CHECK(pCrouchDown.active);
	CHECK(pCrouchDown.backOffsetUnits > pStandDown.backOffsetUnits + 2.0f);
	CHECK(pCrouchDown.backOffsetUnits >= 7.0f);
	CHECK(Vec3Dist(pCrouchDown.shadowOrigin, in.playerOrigin) < 1e-3f);
	in.crouched = false;

	// Tactical slide reclines 1st-person body (-28 deg) but leaves shadow origin & pitch unshifted.
	in.viewPitchDeg = 10.0f;
	in.sliding = true;
	in.slideFrac = 1.0f;
	const auto pSlide = ctrl.Update(in, 0.016f);
	CHECK(pSlide.active);
	CHECK(pSlide.slidePitchOffsetDeg < -20.0f);
	CHECK(Vec3Dist(pSlide.shadowOrigin, in.playerOrigin) < 1e-3f);
	CHECK(std::fabs(pSlide.shadowAngles[0]) < 1e-3f);
	CHECK(pSlide.shadowAxis[2][2] > 0.99f);
	in.sliding = false;
	in.slideFrac = 0.0f;

	// Swimming and ladder climbing cleanly disable the 1st-person body mesh.
	in.swimming = true;
	CHECK(!ctrl.Update(in, 0.016f).active);
	in.swimming = false;

	in.onLadder = true;
	CHECK(!ctrl.Update(in, 0.016f).active);
	in.onLadder = false;

	// Resumes cleanly once back on normal ground.
	CHECK(ctrl.Update(in, 0.016f).active);
}

void TestEpsConduitColors()
{
	CHECK(df3::diegetic::EPS_CONDUIT_POWER == 0);
	CHECK(df3::diegetic::EPS_CONDUIT_FORCEFIELD == 1);
	CHECK(df3::diegetic::EPS_CONDUIT_LIGHTING == 2);
	CHECK(df3::diegetic::EPS_CONDUIT_GRAVITY == 3);
	CHECK(df3::diegetic::EPS_CONDUIT_TURRET == 4);

	float colors[5][4]{};
	for (int k = 0; k < 5; ++k)
	{
		df3::diegetic::ComputeEpsConduitColor(true, k, colors[k]);
		for (int c = 0; c < 4; ++c)
		{
			CHECK(std::isfinite(colors[k][c]) && colors[k][c] >= 0.0f && colors[k][c] <= 1.0f);
		}
		CHECK(colors[k][3] > 0.7f);
	}

	// All 5 EPS conduit kinds (0..4) must map to pairwise distinct RGB colors.
	for (int i = 0; i < 5; ++i)
	{
		for (int j = i + 1; j < 5; ++j)
		{
			const float rgbDist = Vec3Dist(colors[i], colors[j]);
			CHECK(rgbDist > 0.25f);
		}
	}

	// Explicitly verify lighting (2) and turret (4) never collide.
	CHECK(Vec3Dist(colors[df3::diegetic::EPS_CONDUIT_LIGHTING],
				   colors[df3::diegetic::EPS_CONDUIT_TURRET]) > 0.5f);

	// Unpowered conduits dim cleanly relative to powered state.
	float unpowered[4]{};
	df3::diegetic::ComputeEpsConduitColor(false, df3::diegetic::EPS_CONDUIT_POWER, unpowered);
	const float powLuma = colors[0][0] + colors[0][1] + colors[0][2];
	const float unpLuma = unpowered[0] + unpowered[1] + unpowered[2];
	CHECK(unpLuma < powLuma * 0.6f);
	CHECK(unpowered[3] < colors[0][3]);
}

void TestMagLeapAndWeaponWheelPrompts()
{
	const char *magLabel = DF3_HudContextMarkerLabel(15);
	const char *magKey = DF3_HudContextMarkerKey(15);
	CHECK(magLabel != nullptr && std::strcmp(magLabel, "MAG-LEAP") == 0);
	CHECK(magKey != nullptr && std::strcmp(magKey, "SPACE") == 0);
	CHECK(magKey != nullptr && std::strcmp(magKey, "E") != 0);

	char promptBuf[64]{};
	DF3_HudFormatUsePrompt(magKey, magLabel, promptBuf, sizeof(promptBuf));
	CHECK(std::strcmp(promptBuf, "[SPACE] MAG-LEAP") == 0);

	// Standard Use / Talk prompts match unified F keybind.
	CHECK(std::strcmp(DF3_HudContextMarkerKey(8), "F") == 0);
	CHECK(std::strcmp(DF3_HudContextMarkerKey(9), "F") == 0);

	// Tactical wheel exposes all 7 squad/gadget wedges cleanly.
	const int wedgeCount = DF3_TacticalWedgeCount();
	CHECK(wedgeCount == 7);
	for (int i = 0; i < wedgeCount; ++i)
	{
		const df3TacticalWedge_t *w = DF3_TacticalWedgeAt(i);
		CHECK(w != nullptr);
		CHECK(w->shortLabel != nullptr && w->shortLabel[0] != '\0');
		CHECK(w->fullLabel != nullptr && w->fullLabel[0] != '\0');
		CHECK(w->command != nullptr && w->command[0] != '\0');
	}
	CHECK(DF3_TacticalWedgeAt(-1) == nullptr);
	CHECK(DF3_TacticalWedgeAt(wedgeCount) == nullptr);
}

} // namespace

int main()
{
	TestFirstPersonBodyControls();
	TestEpsConduitColors();
	TestMagLeapAndWeaponWheelPrompts();
	if (gFails > 0)
	{
		std::fprintf(stderr, "ux01_visual_controls_test: %d of %d checks failed\n", gFails, gChecks);
		return 1;
	}
	std::printf("ux01_visual_controls_test: %d checks passed\n", gChecks);
	return 0;
}
