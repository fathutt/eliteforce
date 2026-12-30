/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ANIM-04 unit tests: hybrid Full Body Awareness (turn-in-place, pitch pullback,
// Zero-G wall/ceiling orthonormal basis) and 1st-person hand interaction gesture.

#include "src/game/cgame/cg_firstperson_body.h"

#include <cmath>
#include <cstdio>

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

void TestTurnInPlaceAndPitchPullback()
{
	hz_fba::FirstPersonBodyController ctrl;
	hz_fba::FirstPersonBodyInput in{};
	in.playerOrigin[0] = 100.0f;
	in.playerOrigin[1] = 200.0f;
	in.playerOrigin[2] = 0.0f;
	in.viewYawDeg = 0.0f;
	in.viewPitchDeg = 0.0f;

	auto p0 = ctrl.Update(in, 0.016f);
	CHECK(p0.active);
	CHECK(std::fabs(p0.bodyYawDeg) < 0.01f);
	CHECK(p0.backOffsetUnits > 10.0f);
	CHECK(p0.origin[0] < 91.0f); // pulled back along -X

	// Small head turn (35 deg < 52 deg threshold) keeps feet planted.
	in.viewYawDeg = 35.0f;
	for (int i = 0; i < 10; ++i)
		p0 = ctrl.Update(in, 0.02f);
	CHECK(std::fabs(p0.bodyYawDeg) < 0.5f);
	CHECK(std::fabs(p0.torsoTwistDeg - 35.0f) < 0.5f);

	// Large head turn (80 deg > 52 deg threshold) triggers smooth turn-in-place.
	in.viewYawDeg = 80.0f;
	for (int i = 0; i < 40; ++i)
		p0 = ctrl.Update(in, 0.02f);
	CHECK(p0.bodyYawDeg > 75.0f);

	// Looking down pulls body closer so boots/legs are clearly framed.
	in.viewPitchDeg = 65.0f;
	auto pDown = ctrl.Update(in, 0.016f);
	CHECK(pDown.backOffsetUnits < 5.0f);

	// Disabled during cutscene, third-person, or death.
	in.inCutscene = true;
	CHECK(!ctrl.Update(in, 0.016f).active);
	in.inCutscene = false;
	in.inThirdPerson = true;
	CHECK(!ctrl.Update(in, 0.016f).active);
	in.inThirdPerson = false;
	in.alive = false;
	CHECK(!ctrl.Update(in, 0.016f).active);
}

void TestZeroGWallAndCeilingBasis()
{
	hz_fba::FirstPersonBodyController ctrl;
	hz_fba::FirstPersonBodyInput in{};
	in.magLocked = true;
	// Inverted ceiling walk (180-deg magNormal = (0, 0, -1))
	in.magNormal[0] = 0.0f;
	in.magNormal[1] = 0.0f;
	in.magNormal[2] = -1.0f;
	in.viewForward[0] = 1.0f;
	in.viewForward[1] = 0.0f;
	in.viewForward[2] = 0.0f;

	auto p = ctrl.Update(in, 0.016f);
	CHECK(p.active);
	CHECK(std::isfinite(p.axis[0][0]) && std::isfinite(p.axis[1][1]) && std::isfinite(p.axis[2][2]));
	CHECK(p.axis[2][2] < -0.99f);
	// Check basis orthonormality: dot(fwd, up) == 0, dot(left, up) == 0, |fwd| == 1
	const float dFU = p.axis[0][0] * p.axis[2][0] + p.axis[0][1] * p.axis[2][1] + p.axis[0][2] * p.axis[2][2];
	const float dLU = p.axis[1][0] * p.axis[2][0] + p.axis[1][1] * p.axis[2][1] + p.axis[1][2] * p.axis[2][2];
	const float lenF = std::sqrt(p.axis[0][0] * p.axis[0][0] + p.axis[0][1] * p.axis[0][1] + p.axis[0][2] * p.axis[0][2]);
	CHECK(std::fabs(dFU) < 1e-4f);
	CHECK(std::fabs(dLU) < 1e-4f);
	CHECK(std::fabs(lenF - 1.0f) < 1e-4f);

	// Vertical wall walk: magNormal = (1, 0, 0), camera looking straight at wall (degenerate forward)
	in.magNormal[0] = 1.0f;
	in.magNormal[1] = 0.0f;
	in.magNormal[2] = 0.0f;
	in.viewForward[0] = -1.0f;
	in.viewForward[1] = 0.0f;
	in.viewForward[2] = 0.0f;
	p = ctrl.Update(in, 0.016f);
	CHECK(p.active);
	CHECK(std::isfinite(p.axis[0][0]) && std::isfinite(p.axis[0][1]) && std::isfinite(p.axis[0][2]));
	CHECK(p.axis[2][0] > 0.99f);
}

void TestFirstPersonInteractGesture()
{
	hz_fba::FirstPersonInteractController ic;
	const float eye[3] = { 0.0f, 0.0f, 85.0f };
	const float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	const float panelPos[3] = { 36.0f, 2.0f, 82.0f };

	// Idle initially.
	CHECK(!ic.Step(0.016f, true, eye, axis).active);

	// Server rising-edge +use on an LCARS panel triggers PanelTap.
	ic.ObserveServerInteract(1, 8, true, panelPos);
	hz_fba::FirstPersonInteractPose mid{};
	for (int i = 0; i < 10; ++i)
		mid = ic.Step(0.02f, true, eye, axis);
	CHECK(mid.active);
	CHECK(mid.kind == hz_fba::FirstPersonInteractKind::PanelTap);
	CHECK(mid.blend > 0.9f);
	CHECK(mid.viewmodelDipDown > 3.0f);
	CHECK(mid.viewmodelDipRight > 2.0f);
	CHECK(mid.cameraNodPitchDeg > 0.2f);
	CHECK(mid.lcarsTapRateHz > 2.0f);
	// Hand reaches forward toward the console.
	CHECK(mid.handTargetWorld[0] > 28.0f && mid.handTargetWorld[0] < 42.0f);

	// Same sequence number does not re-trigger.
	ic.ObserveServerInteract(1, 8, true, panelPos);
	hz_fba::FirstPersonInteractPose end{};
	for (int i = 0; i < 15; ++i)
		end = ic.Step(0.02f, true, eye, axis);
	CHECK(!end.active);

	// Repair focus classifies as RepairHold with longer duration (0.58s).
	ic.ObserveServerInteract(2, 11, true, panelPos);
	hz_fba::FirstPersonInteractPose rep{};
	for (int i = 0; i < 25; ++i)
		rep = ic.Step(0.02f, true, eye, axis);
	CHECK(rep.active);
	CHECK(rep.kind == hz_fba::FirstPersonInteractKind::RepairHold);
}

} // namespace

int main()
{
	TestTurnInPlaceAndPitchPullback();
	TestZeroGWallAndCeilingBasis();
	TestFirstPersonInteractGesture();
	if (gFails)
	{
		std::fprintf(stderr, "anim04_fba_test: %d of %d checks failed\n", gFails, gChecks);
		return 1;
	}
	std::printf("anim04_fba_test: %d checks passed\n", gChecks);
	return 0;
}
