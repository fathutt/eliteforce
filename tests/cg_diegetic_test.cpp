/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for Diegetic Starfleet Triad math & state transitions (UI-03).

#include "src/game/ef2_cgame/cg_diegetic.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace
{

int gChecks = 0;
int gFailures = 0;

#define CHECK(cond)                                                               \
	do {                                                                          \
		++gChecks;                                                                \
		if (!(cond)) {                                                            \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
			++gFailures;                                                          \
		}                                                                         \
	} while (0)

} // namespace

int main()
{
	// 1. Hazard Suit Curved Visor: head-turn inertia lag, landing heave, shield ripple, cutscene fade.
	{
		df3::diegetic::VisorState vst;
		df3::diegetic::VisorInput vin;
		vin.viewYawDeg = 0.0f;
		vin.viewPitchDeg = 0.0f;
		vin.health = 100;
		vin.armor = 50;
		df3::diegetic::StepVisorState(vst, vin, 0.016f);
		CHECK(vst.initialized);
		CHECK(std::fabs(vst.visorAlpha - 1.0f) < 1e-4f);
		CHECK(std::fabs(vst.rippleIntensity) < 1e-4f);

		// Rapid yaw turn produces bounded lag in the opposite direction.
		vin.viewYawDeg = 12.0f;
		df3::diegetic::StepVisorState(vst, vin, 0.016f);
		df3::diegetic::StepVisorState(vst, vin, 0.016f);
		CHECK(vst.lagYawDeg < -0.05f && vst.lagYawDeg >= -4.5f);

		// Landing impact (velocity Z jumps upward from falling) induces vertical heave.
		vin.velZ = -320.0f;
		df3::diegetic::StepVisorState(vst, vin, 0.016f);
		vin.velZ = 0.0f;
		df3::diegetic::StepVisorState(vst, vin, 0.016f);
		df3::diegetic::StepVisorState(vst, vin, 0.016f);
		CHECK(vst.lagZ < -0.01f && vst.lagZ >= -1.6f);

		// Shield drop triggers energy ripple that decays cleanly over ~1s.
		vin.armor = 25;
		df3::diegetic::StepVisorState(vst, vin, 0.016f);
		const float peakRipple = vst.rippleIntensity;
		CHECK(peakRipple >= 0.35f && peakRipple <= 1.0f);
		for (int i = 0; i < 60; ++i) {
			df3::diegetic::StepVisorState(vst, vin, 0.02f);
		}
		CHECK(vst.rippleIntensity < peakRipple * 0.1f);

		// Cutscene fades visor smoothly toward 0.
		vin.inCutscene = true;
		for (int i = 0; i < 50; ++i) {
			df3::diegetic::StepVisorState(vst, vin, 0.02f);
		}
		CHECK(vst.visorAlpha < 0.02f);

		// Curved visor mesh bends forward distance back at outer edges.
		vin.inCutscene = false;
		for (int i = 0; i < 50; ++i) {
			df3::diegetic::StepVisorState(vst, vin, 0.02f);
		}
		const float camOrg[3] = { 0.0f, 0.0f, 0.0f };
		const float camAxis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
		df3::diegetic::VisorMesh mesh;
		df3::diegetic::BuildVisorCurvedMesh(vst, camOrg, camAxis, 90.0f, 16.0f / 9.0f, mesh);
		CHECK(mesh.cols == 13 && mesh.rows == 5);
		CHECK(mesh.verts.size() == 65);
		const float centerFwd = mesh.verts[2 * 13 + 6].xyz[0];
		const float edgeFwd = mesh.verts[2 * 13 + 0].xyz[0];
		CHECK(edgeFwd < centerFwd);
	}

	// 2. Weapon Barrel Charge Indicator math & segment output.
	{
		df3::diegetic::BarrelChargeState bst;
		df3::diegetic::BarrelChargeInput bin;
		bin.ammo = 80;
		bin.ammoMax = 100;
		bin.firingPrimary = true;
		df3::diegetic::StepBarrelCharge(bst, bin, 0.016f);
		CHECK(std::fabs(bst.chargeFrac - 0.8f) < 1e-4f);
		CHECK(!bst.lowAmmo);
		CHECK(bst.heatPulse > 0.3f);

		const float barrelOrg[3] = { 10.0f, 0.0f, 0.0f };
		const float barrelAxis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
		std::array<df3::diegetic::BarrelSegment, df3::diegetic::kBarrelSegmentCount> segs;
		df3::diegetic::BuildBarrelChargeSegments(bst, barrelOrg, barrelAxis, false, segs);
		int litCount = 0;
		for (const auto& s : segs) {
			if (s.lit) {
				++litCount;
			}
		}
		CHECK(litCount == 6 || litCount == 7);

		// Low ammo warning at <= 20%.
		bin.ammo = 15;
		bin.firingPrimary = false;
		for (int i = 0; i < 40; ++i) {
			df3::diegetic::StepBarrelCharge(bst, bin, 0.02f);
		}
		CHECK(bst.lowAmmo);
		CHECK(bst.heatPulse < 0.05f);
	}

	// 3. Tricorder .dfmap hologram projection & bounds.
	{
		df3::diegetic::TricorderHoloState tst;
		for (int i = 0; i < 30; ++i) {
			df3::diegetic::StepTricorderHolo(tst, true, 0.02f);
		}
		CHECK(tst.active);
		CHECK(tst.raiseFrac > 0.9f);
		CHECK(tst.scanAngleRad > 0.0f);

		// Player facing +X (yaw=0): world +X maps to +localX.
		const float playerXY[2] = { 100.0f, 200.0f };
		const float targetFwd[2] = { 400.0f, 200.0f };
		float localXY[2] = {};
		const bool inside = df3::diegetic::ProjectMapPointToHolo(targetFwd, playerXY, 0.0f, 600.0f, 3.0f, localXY);
		CHECK(inside);
		CHECK(std::fabs(localXY[0] - 1.5f) < 1e-4f);
		CHECK(std::fabs(localXY[1]) < 1e-4f);

		// Player facing +Y (yaw=90): world +Y maps to +localX.
		const float targetNorth[2] = { 100.0f, 500.0f };
		const bool insideN = df3::diegetic::ProjectMapPointToHolo(targetNorth, playerXY, 90.0f, 600.0f, 3.0f, localXY);
		CHECK(insideN);
		CHECK(std::fabs(localXY[0] - 1.5f) < 1e-4f);
		CHECK(std::fabs(localXY[1]) < 1e-4f);

		// Out-of-range point clamps onto hologram disc perimeter.
		const float farPt[2] = { 2100.0f, 200.0f };
		const bool insideFar = df3::diegetic::ProjectMapPointToHolo(farPt, playerXY, 0.0f, 600.0f, 3.0f, localXY);
		CHECK(!insideFar);
		CHECK(std::fabs(std::hypot(localXY[0], localXY[1]) - 3.0f) < 1e-3f);

		const float center[3] = { 10.0f, 5.0f, 2.0f };
		float bMin[3], bMax[3];
		df3::diegetic::ComputeHoloBounds(center, 3.0f, 1.5f, bMin, bMax);
		CHECK(std::fabs(bMin[0] - 7.0f) < 1e-4f && std::fabs(bMax[0] - 13.0f) < 1e-4f);
		CHECK(std::fabs(bMin[2] - 2.0f) < 1e-4f && std::fabs(bMax[2] - 3.5f) < 1e-4f);
	}

	// 4. Starfleet PADD ray/UV mapping, 4:3..32:9 safe layout, and tab routing.
	{
		df3::diegetic::PaddState pst;
		for (int i = 0; i < 30; ++i) {
			df3::diegetic::StepPaddState(pst, true, true, 0.02f);
		}
		CHECK(pst.open && pst.focusZoom);
		CHECK(pst.openFrac > 0.9f && pst.focusFrac > 0.9f);

		const float camOrg[3] = { 0.0f, 0.0f, 64.0f };
		const float camAxis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
		df3::diegetic::PaddScreenQuad quad;
		df3::diegetic::ComputePaddScreenQuad(camOrg, camAxis, 16.0f / 9.0f, 1.0f, 1.0f, quad);

		// Center cursor at (0.5 * W, 0.5 * H) hits center of focused PADD quad at UV ~(0.5, 0.5).
		float u = -1.0f, v = -1.0f;
		const bool hitCenter = df3::diegetic::MapScreenCursorToPaddUv(
			640.0f, 360.0f, 1280.0f, 720.0f, 90.0f, 58.7f, camOrg, camAxis, quad, u, v);
		CHECK(hitCenter);
		CHECK(std::fabs(u - 0.5f) < 0.05f);
		CHECK(std::fabs(v - 0.5f) < 0.05f);

		// Far corner cursor outside PADD screen returns false.
		const bool hitEdge = df3::diegetic::MapScreenCursorToPaddUv(
			10.0f, 10.0f, 2560.0f, 720.0f, 120.0f, 58.7f, camOrg, camAxis, quad, u, v);
		CHECK(!hitEdge);

		// Safe layout rects across 4:3, 16:9, 21:9, and 32:9 stay inside margins without clipping.
		const float widths[4] = { 640.0f, 1280.0f, 2560.0f, 5120.0f };
		const float heights[4] = { 480.0f, 720.0f, 1080.0f, 1440.0f };
		for (int i = 0; i < 4; ++i) {
			float rx = 0.0f, ry = 0.0f, rw = 0.0f, rh = 0.0f;
			df3::diegetic::ComputePaddSafeRect(widths[i], heights[i], rx, ry, rw, rh);
			CHECK(rx >= 0.0f && ry >= 0.0f);
			CHECK(rx + rw <= widths[i] + 0.1f);
			CHECK(ry + rh <= heights[i] + 0.1f);
			CHECK(std::fabs((rw / rh) - (4.0f / 3.0f)) < 0.02f);
		}

		// Tab routing across all PADD subsystems.
		CHECK(df3::diegetic::PaddTabFromAction("datapad_objectives") == df3::diegetic::PaddTab::Objectives);
		CHECK(df3::diegetic::PaddTabFromAction("datapad_map") == df3::diegetic::PaddTab::Map);
		CHECK(df3::diegetic::PaddTabFromAction("goto_turbolift") == df3::diegetic::PaddTab::Turbolift);
		CHECK(df3::diegetic::PaddTabFromAction("goto_ingame") == df3::diegetic::PaddTab::Pause);
		CHECK(df3::diegetic::PaddTabFromAction("goto_load") == df3::diegetic::PaddTab::SaveLoad);
		CHECK(df3::diegetic::PaddTabFromAction("goto_settings") == df3::diegetic::PaddTab::Settings);
		CHECK(std::strcmp(df3::diegetic::PaddTabDocument(df3::diegetic::PaddTab::Turbolift), "rml/turbolift.rml") == 0);
		CHECK(std::strcmp(df3::diegetic::PaddTabDocument(df3::diegetic::PaddTab::Settings), "rml/settings.rml") == 0);
	}

	std::printf("cg_diegetic_test: %d checks, %d failures\n", gChecks, gFailures);
	return gFailures ? 1 : 0;
}
