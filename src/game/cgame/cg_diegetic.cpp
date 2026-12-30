/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Diegetic Starfleet Triad runtime controller (UI-03):
//   - Hazard Suit Curved Visor (3D inertia, shield ripple, cutscene fade)
//   - Weapon Barrel Charge Indicator (3D emissive segments on viewmodel)
//   - Tricorder 3D Scanner + .dfmap Hologram (wireframe + entity scan pulses)
//   - Starfleet PADD in Raised Hand (3D viewmodel + screen quad + UV cursor ray)

#include "src/game/cgame/cg_diegetic.h"

#include "core/q_shared.h"
#include "engine/api/cg_public.h"
#include "core/render_types.h"
#include "src/server/hz_asset_bridge.h"
#include "src/server/hz_server.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace
{

using SyscallFn = intptr_t (QDECL *)(const intptr_t* args);
SyscallFn sSyscall = nullptr;
int sWhiteShader = 0;
int sHoloShader = 0;
int sVisorScreenShader = 0;
int sPaddScreenShader = 0;
qhandle_t sPaddModel = 0;
bool sPaddModelAttempted = false;

df3::diegetic::VisorState sVisor;
df3::diegetic::BarrelChargeState sBarrel;
df3::diegetic::TricorderHoloState sTricorder;
df3::diegetic::PaddState sPadd;
df3::diegetic::VisorMesh sVisorMesh;
df3::diegetic::PaddScreenQuad sLastPaddQuad;
bool sHasLastPaddQuad = false;

std::string sCachedDfmapName;
bool sDfmapLoaded = false;
hz_sv::FloorplanView sFloorplan;

intptr_t DiegeticTrap(intptr_t cmd, intptr_t a1 = 0, intptr_t a2 = 0, intptr_t a3 = 0,
					  intptr_t a4 = 0, intptr_t a5 = 0, intptr_t a6 = 0)
{
	if (!sSyscall) {
		return 0;
	}
	const intptr_t args[7] = { cmd, a1, a2, a3, a4, a5, a6 };
	return sSyscall(args);
}

intptr_t FloatBits(float f)
{
	int32_t i = 0;
	std::memcpy(&i, &f, sizeof(i));
	return static_cast<intptr_t>(i);
}

std::string LowerCopy(std::string_view s)
{
	std::string out(s);
	for (char& c : out) {
		c = (c == '\\') ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return out;
}

bool ContainsCi(std::string_view hay, std::string_view needle)
{
	if (hay.empty() || needle.empty()) {
		return false;
	}
	const std::string h = LowerCopy(hay);
	return h.find(needle) != std::string::npos;
}

void SubmitQuad3D(int shader,
				  const float p0[3], const float p1[3], const float p2[3], const float p3[3],
				  const float uv0[2], const float uv1[2], const float uv2[2], const float uv3[2],
				  uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
	if (shader <= 0 || a == 0) {
		return;
	}
	polyVert_t verts[4];
	auto setV = [&](int idx, const float p[3], const float uv[2]) {
		VectorCopy(p, verts[idx].xyz);
		verts[idx].st[0] = uv[0];
		verts[idx].st[1] = uv[1];
		verts[idx].modulate[0] = r;
		verts[idx].modulate[1] = g;
		verts[idx].modulate[2] = b;
		verts[idx].modulate[3] = a;
	};
	setV(0, p0, uv0);
	setV(1, p1, uv1);
	setV(2, p2, uv2);
	setV(3, p3, uv3);
	DiegeticTrap(CG_R_ADDPOLYTOSCENE, static_cast<intptr_t>(shader), 4, reinterpret_cast<intptr_t>(verts));
}

void SubmitLineRibbon3D(int shader,
						const float a[3], const float b[3],
						const float upAxis[3], float halfWidth,
						uint8_t r, uint8_t g, uint8_t bl, uint8_t alpha)
{
	if (shader <= 0 || alpha == 0) {
		return;
	}
	float dir[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	const float len2 = dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2];
	if (len2 < 1e-6f) {
		return;
	}
	float side[3];
	CrossProduct(dir, upAxis, side);
	const float sideLen = std::sqrt(side[0] * side[0] + side[1] * side[1] + side[2] * side[2]);
	if (sideLen < 1e-5f) {
		return;
	}
	const float s = halfWidth / sideLen;
	side[0] *= s;
	side[1] *= s;
	side[2] *= s;

	const float p0[3] = { a[0] + side[0], a[1] + side[1], a[2] + side[2] };
	const float p1[3] = { a[0] - side[0], a[1] - side[1], a[2] - side[2] };
	const float p2[3] = { b[0] - side[0], b[1] - side[1], b[2] - side[2] };
	const float p3[3] = { b[0] + side[0], b[1] + side[1], b[2] + side[2] };
	const float uv0[2] = { 0.0f, 0.0f };
	const float uv1[2] = { 0.0f, 1.0f };
	const float uv2[2] = { 1.0f, 1.0f };
	const float uv3[2] = { 1.0f, 0.0f };
	SubmitQuad3D(shader, p0, p1, p2, p3, uv0, uv1, uv2, uv3, r, g, bl, alpha);
}

void EnsureDfmapLoaded(hz_sv::HazardServer* sv)
{
	if (!sv || !sv->IsMapLoaded()) {
		return;
	}
	const std::string mapName = LowerCopy(sv->GetStats().mapName);
	if (mapName.empty() || mapName == sCachedDfmapName) {
		return;
	}
	sCachedDfmapName = mapName;
	sFloorplan = hz_sv::FloorplanView{};
	sDfmapLoaded = hz_sv::LoadFloorplanView(*sv, mapName, sFloorplan);
}

void EnsurePaddModelLoaded()
{
	if (sPaddModelAttempted || !sSyscall) {
		return;
	}
	sPaddModelAttempted = true;
	static constexpr const char* kCandidates[] = {
		"model/weapons/viewmodel-rom-datapad.dfo",
		"model/actorweapons/fed-datapad.dfo",
		"model/mapobjects/cargo/padd.dfo",
	};
	for (const char* path : kCandidates) {
		const qhandle_t h = static_cast<qhandle_t>(
			DiegeticTrap(CG_R_REGISTERMODEL, reinterpret_cast<intptr_t>(path)));
		if (h > 0) {
			sPaddModel = h;
			break;
		}
	}
}

bool ComputeBarrelAnchor(const hz_sv::HazardServer* sv,
						 int vmModelIndex,
						 int anim,
						 int frame,
						 const float vmOrigin[3],
						 const float vmAxis[3][3],
						 float outOrigin[3],
						 float outAxis[3][3])
{
	if (sv && vmModelIndex > 0) {
		static constexpr const char* kTagNames[3] = { "tag_barrel", "tag_muzzle", "tag_flash" };
		float tagOrg[3];
		float tagAxis[3][3];
		if (hz_sv::EvaluateModelTagAny(*sv, vmModelIndex, anim, frame, kTagNames, 3, tagOrg, tagAxis)) {
			for (int c = 0; c < 3; ++c) {
				outOrigin[c] = vmOrigin[c] +
					tagOrg[0] * vmAxis[0][c] +
					tagOrg[1] * vmAxis[1][c] +
					tagOrg[2] * vmAxis[2][c];
			}
			for (int r = 0; r < 3; ++r) {
				for (int c = 0; c < 3; ++c) {
					outAxis[r][c] =
						tagAxis[r][0] * vmAxis[0][c] +
						tagAxis[r][1] * vmAxis[1][c] +
						tagAxis[r][2] * vmAxis[2][c];
				}
			}
			return true;
		}
	}

	// Safe viewmodel-local fallback slightly behind muzzle along weapon rail.
	for (int c = 0; c < 3; ++c) {
		outOrigin[c] = vmOrigin[c] + vmAxis[0][c] * 11.0f - vmAxis[1][c] * 2.4f - vmAxis[2][c] * 1.8f;
		for (int r = 0; r < 3; ++r) {
			outAxis[r][c] = vmAxis[r][c];
		}
	}
	return false;
}

} // namespace

void CG_Diegetic_Init(intptr_t (*syscall)(const intptr_t*), int whiteShader)
{
	sSyscall = syscall;
	sWhiteShader = whiteShader;
	sHoloShader = whiteShader;
	if (sSyscall) {
		const int holo = static_cast<int>(
			DiegeticTrap(CG_R_REGISTERSHADER, reinterpret_cast<intptr_t>("*df3_diegetic_holo")));
		if (holo > 0) {
			sHoloShader = holo;
		}
	}
	CG_Diegetic_Reset();
}

void CG_Diegetic_Shutdown()
{
	CG_Diegetic_Reset();
	sSyscall = nullptr;
	sWhiteShader = 0;
	sHoloShader = 0;
	sVisorScreenShader = 0;
	sPaddScreenShader = 0;
	sPaddModel = 0;
	sPaddModelAttempted = false;
}

void CG_Diegetic_Reset()
{
	sVisor = df3::diegetic::VisorState{};
	sBarrel = df3::diegetic::BarrelChargeState{};
	sTricorder = df3::diegetic::TricorderHoloState{};
	sPadd = df3::diegetic::PaddState{};
	sVisorMesh.verts.clear();
	sHasLastPaddQuad = false;
	sCachedDfmapName.clear();
	sDfmapLoaded = false;
	sFloorplan = hz_sv::FloorplanView{};
}

void CG_Diegetic_SetPaddOpen(bool open, bool focusZoom)
{
	sPadd.open = open;
	sPadd.focusZoom = focusZoom && open;
}

bool CG_Diegetic_IsPaddOpen()
{
	return sPadd.open;
}

void CG_Diegetic_SetVisorScreenShader(int shaderHandle)
{
	sVisorScreenShader = shaderHandle;
}

void CG_Diegetic_SetPaddScreenShader(int shaderHandle)
{
	sPaddScreenShader = shaderHandle;
}

void CG_Diegetic_BeginFrame(hz_sv::HazardServer* sv,
							const hz_sv::PlayerSnapshot& ps,
							const float camOrg[3],
							const float camAxis[3][3],
							float /*fovXDeg*/,
							float /*fovYDeg*/,
							float aspect,
							float dtSec)
{
	EnsureDfmapLoaded(sv);

	df3::diegetic::VisorInput vin;
	const float* visorAng = (ps.valid && !ps.cinematic && !ps.useCamera && ps.hasLiveViewAngles)
		? ps.liveViewAngles
		: ps.viewangles;
	vin.viewYawDeg = ps.valid ? visorAng[1] : 0.0f;
	vin.viewPitchDeg = ps.valid ? visorAng[0] : 0.0f;
	vin.velZ = ps.valid ? ps.velocity[2] : 0.0f;
	vin.health = ps.valid ? ps.health : 100;
	vin.maxHealth = 100;
	vin.armor = ps.valid ? ps.armor : 0;
	vin.maxArmor = 100;
	vin.inCutscene = !ps.valid || ps.cinematic || ps.useCamera || (ps.letterbox > 0.01f);
	vin.weaponHolstered = ps.valid && ps.weaponName.empty();
	vin.paddOpen = sPadd.open;
	df3::diegetic::StepVisorState(sVisor, vin, dtSec);

	df3::diegetic::BarrelChargeInput bin;
	if (ps.valid) {
		if (ps.maxShotsLeft > 0 || ps.shotsLeft > 0) {
			bin.ammo = ps.shotsLeft;
			bin.ammoMax = (ps.maxShotsLeft > 0) ? ps.maxShotsLeft : 100;
		} else {
			bin.ammo = ps.ammo;
			bin.ammoMax = (ps.maxAmmo > 0) ? ps.maxAmmo : 100;
		}
		bin.altAmmo = ps.shotsRight;
		bin.altAmmoMax = 100;
		bin.weaponHeat = ps.weaponHeat;
		bin.weaponOverheated = ps.weaponOverheated;
		bin.weaponOverheatState = ps.weaponOverheatState;
	}
	df3::diegetic::StepBarrelCharge(sBarrel, bin, dtSec);

	const bool tricorderHeld = ps.valid && !vin.inCutscene &&
		(ContainsCi(ps.weaponName, "tricorder") || ((ps.viewModeMask & ~1u) != 0u));
	df3::diegetic::StepTricorderHolo(sTricorder, tricorderHeld, dtSec);

	df3::diegetic::StepPaddState(sPadd, sPadd.open, sPadd.focusZoom, dtSec);
	if (sPadd.open && sPaddScreenShader <= 0 && sSyscall) {
		const int h = static_cast<int>(
			DiegeticTrap(CG_R_REGISTERSHADER, reinterpret_cast<intptr_t>("*df3_padd_screen")));
		if (h > 0 && h != sWhiteShader) {
			CG_Diegetic_SetPaddScreenShader(h);
		}
	}
	if (sPadd.openFrac > 0.01f && camOrg && camAxis) {
		df3::diegetic::ComputePaddScreenQuad(camOrg, camAxis, aspect, sPadd.openFrac, sPadd.focusFrac, sLastPaddQuad);
		sHasLastPaddQuad = true;
	} else {
		sHasLastPaddQuad = false;
	}
}

void CG_Diegetic_RenderVisor(const hz_sv::PlayerSnapshot& ps,
							 const float camOrg[3],
							 const float camAxis[3][3],
							 float fovXDeg,
							 float aspect)
{
	if (!sSyscall || !ps.valid || sVisor.visorAlpha <= 0.01f || !camOrg || !camAxis) {
		return;
	}

	df3::diegetic::BuildVisorCurvedMesh(sVisor, camOrg, camAxis, fovXDeg, aspect, sVisorMesh);
	const int shader = (sVisorScreenShader > 0) ? sVisorScreenShader : sWhiteShader;
	if (shader <= 0 || sVisorMesh.cols < 2 || sVisorMesh.rows < 2) {
		return;
	}

	// Render curved visor shell surface when texture-bound or during shield ripple / low-health pulse.
	if (sVisorScreenShader > 0 || sVisor.rippleIntensity > 0.02f || sVisor.lowHealthPulse > 0.02f) {
		for (int r = 0; r < sVisorMesh.rows - 1; ++r) {
			for (int c = 0; c < sVisorMesh.cols - 1; ++c) {
				const auto& v00 = sVisorMesh.verts[static_cast<size_t>(r) * sVisorMesh.cols + c];
				const auto& v10 = sVisorMesh.verts[static_cast<size_t>(r) * sVisorMesh.cols + (c + 1)];
				const auto& v11 = sVisorMesh.verts[static_cast<size_t>(r + 1) * sVisorMesh.cols + (c + 1)];
				const auto& v01 = sVisorMesh.verts[static_cast<size_t>(r + 1) * sVisorMesh.cols + c];

				polyVert_t verts[4];
				auto copyV = [](polyVert_t& dst, const df3::diegetic::VisorVertex& src) {
					VectorCopy(src.xyz, dst.xyz);
					dst.st[0] = src.uv[0];
					dst.st[1] = src.uv[1];
					dst.modulate[0] = src.rgba[0];
					dst.modulate[1] = src.rgba[1];
					dst.modulate[2] = src.rgba[2];
					dst.modulate[3] = src.rgba[3];
				};
				copyV(verts[0], v00);
				copyV(verts[1], v10);
				copyV(verts[2], v11);
				copyV(verts[3], v01);
				DiegeticTrap(CG_R_ADDPOLYTOSCENE, static_cast<intptr_t>(shader), 4, reinterpret_cast<intptr_t>(verts));
			}
		}
	}

	// UI-04: All combat bars now project inside the right-eye RmlUi monocle visor
	// (no duplicate bilateral 3D bars overlapping the viewport or visor cluster).
}

void CG_Diegetic_RenderWeaponBarrel(const hz_sv::HazardServer* sv,
									const hz_sv::PlayerSnapshot& ps,
									int vmModelIndex,
									int anim,
									int frame,
									const float vmOrigin[3],
									const float vmAxis[3][3])
{
	if (!sSyscall || !ps.valid || ps.cinematic || ps.useCamera || sWhiteShader <= 0) {
		return;
	}
	if (ContainsCi(ps.weaponName, "tricorder") || ContainsCi(ps.weaponName, "datapad")) {
		return;
	}

	float anchorOrg[3];
	float anchorAxis[3][3];
	ComputeBarrelAnchor(sv, vmModelIndex, anim, frame, vmOrigin, vmAxis, anchorOrg, anchorAxis);

	std::array<df3::diegetic::BarrelSegment, df3::diegetic::kBarrelSegmentCount> segs;
	df3::diegetic::BuildBarrelChargeSegments(sBarrel, anchorOrg, anchorAxis, sBarrel.weaponOverheated, segs);

	const int segShader = (sHoloShader > 0) ? sHoloShader : sWhiteShader;
	const float halfLen = 0.14f;
	const float halfWid = 0.09f;

	for (const auto& seg : segs) {
		const float p0[3] = {
			seg.center[0] - anchorAxis[0][0] * halfLen + anchorAxis[1][0] * halfWid,
			seg.center[1] - anchorAxis[0][1] * halfLen + anchorAxis[1][1] * halfWid,
			seg.center[2] - anchorAxis[0][2] * halfLen + anchorAxis[1][2] * halfWid,
		};
		const float p1[3] = {
			seg.center[0] - anchorAxis[0][0] * halfLen - anchorAxis[1][0] * halfWid,
			seg.center[1] - anchorAxis[0][1] * halfLen - anchorAxis[1][1] * halfWid,
			seg.center[2] - anchorAxis[0][2] * halfLen - anchorAxis[1][2] * halfWid,
		};
		const float p2[3] = {
			seg.center[0] + anchorAxis[0][0] * halfLen - anchorAxis[1][0] * halfWid,
			seg.center[1] + anchorAxis[0][1] * halfLen - anchorAxis[1][1] * halfWid,
			seg.center[2] + anchorAxis[0][2] * halfLen - anchorAxis[1][2] * halfWid,
		};
		const float p3[3] = {
			seg.center[0] + anchorAxis[0][0] * halfLen + anchorAxis[1][0] * halfWid,
			seg.center[1] + anchorAxis[0][1] * halfLen + anchorAxis[1][1] * halfWid,
			seg.center[2] + anchorAxis[0][2] * halfLen + anchorAxis[1][2] * halfWid,
		};
		const float uv0[2] = { 0.0f, 0.0f };
		const float uv1[2] = { 0.0f, 1.0f };
		const float uv2[2] = { 1.0f, 1.0f };
		const float uv3[2] = { 1.0f, 0.0f };
		SubmitQuad3D(segShader, p0, p1, p2, p3, uv0, uv1, uv2, uv3,
					 seg.rgba[0], seg.rgba[1], seg.rgba[2], seg.rgba[3]);
	}

	const float glowLvl = std::max(sBarrel.heatPulse, ps.weaponHeat);
	if (glowLvl > 0.12f) {
		vec3_t lightOrg = { anchorOrg[0], anchorOrg[1], anchorOrg[2] };
		const float r = 0.35f + 0.65f * glowLvl;
		const float g = 0.58f * (1.0f - 0.45f * glowLvl);
		const float b = 0.90f * (1.0f - 0.85f * glowLvl);
		DiegeticTrap(CG_R_ADDLIGHTTOSCENE, reinterpret_cast<intptr_t>(lightOrg),
					 FloatBits(32.0f * glowLvl),
					 FloatBits(r), FloatBits(g), FloatBits(b));
	}
}

void CG_Diegetic_RenderTricorderHologram(hz_sv::HazardServer* sv,
										 const hz_sv::PlayerSnapshot& ps,
										 const std::vector<hz_sv::EntitySnapshot>& ents,
										 int vmModelIndex,
										 int anim,
										 int frame,
										 const float vmOrigin[3],
										 const float vmAxis[3][3])
{
	if (!sSyscall || !ps.valid || sTricorder.raiseFrac <= 0.02f) {
		return;
	}
	EnsureDfmapLoaded(sv);

	float holoAnchor[3];
	float holoAxis[3][3];
	ComputeBarrelAnchor(sv, vmModelIndex, anim, frame, vmOrigin, vmAxis, holoAnchor, holoAxis);
	// Hover hologram clearly above the raised tricorder screen.
	for (int c = 0; c < 3; ++c) {
		holoAnchor[c] += vmAxis[2][c] * (3.0f * sTricorder.raiseFrac) - vmAxis[0][c] * 1.2f;
	}

	const int shader = (sHoloShader > 0) ? sHoloShader : sWhiteShader;
	if (shader <= 0) {
		return;
	}

	const float holoRadius = 4.5f * sTricorder.raiseFrac;
	const float scanRadiusWorld = 720.0f;
	const uint8_t alphaBase = static_cast<uint8_t>(std::clamp(sTricorder.raiseFrac * 245.0f, 0.0f, 255.0f));

	// Concentric holographic scanner rings & rotating sweep beam.
	constexpr int kRingSegs = 24;
	for (int ring = 0; ring < 2; ++ring) {
		const float r = holoRadius * ((ring == 0) ? 1.0f : 0.55f);
		const float w = (ring == 0) ? 0.11f : 0.075f;
		const uint8_t a = (ring == 0) ? alphaBase : static_cast<uint8_t>(alphaBase * 0.72f);
		for (int i = 0; i < kRingSegs; ++i) {
			const float a0 = (2.0f * df3::diegetic::kPi * i) / kRingSegs;
			const float a1 = (2.0f * df3::diegetic::kPi * (i + 1)) / kRingSegs;
			float p0[3], p1[3];
			for (int c = 0; c < 3; ++c) {
				p0[c] = holoAnchor[c] + (vmAxis[0][c] * std::cos(a0) + vmAxis[1][c] * std::sin(a0)) * r;
				p1[c] = holoAnchor[c] + (vmAxis[0][c] * std::cos(a1) + vmAxis[1][c] * std::sin(a1)) * r;
			}
			SubmitLineRibbon3D(shader, p0, p1, vmAxis[2], w, 96, 228, 255, a);
		}
	}

	{
		float sweepEnd[3];
		const float cs = std::cos(sTricorder.scanAngleRad);
		const float sn = std::sin(sTricorder.scanAngleRad);
		for (int c = 0; c < 3; ++c) {
			sweepEnd[c] = holoAnchor[c] + (vmAxis[0][c] * cs + vmAxis[1][c] * sn) * holoRadius;
		}
		SubmitLineRibbon3D(shader, holoAnchor, sweepEnd, vmAxis[2], 0.14f, 165, 250, 255, alphaBase);
	}

	// Project active .dfmap floor edges around the player into the 3D hologram.
	if (sDfmapLoaded) {
		const int activeFloor = sFloorplan.FloorForZ(ps.origin[2]);
		const float playerXY[2] = { ps.origin[0], ps.origin[1] };
		const float yawDeg = ps.viewangles[1];
		int drawnEdges = 0;
		constexpr int kMaxHoloEdges = 140;

		for (const hz_sv::FloorplanEdge& e : sFloorplan.edges) {
			if (e.floorIdx != activeFloor) {
				continue;
			}
			if (e.v0 >= sFloorplan.verts.size() || e.v1 >= sFloorplan.verts.size()) {
				continue;
			}
			const hz_sv::FloorplanVertex& v0 = sFloorplan.verts[e.v0];
			const hz_sv::FloorplanVertex& v1 = sFloorplan.verts[e.v1];
			const float w0[2] = { v0.x, v0.y };
			const float w1[2] = { v1.x, v1.y };
			float l0[2], l1[2];
			const bool in0 = df3::diegetic::ProjectMapPointToHolo(w0, playerXY, yawDeg, scanRadiusWorld, holoRadius, l0);
			const bool in1 = df3::diegetic::ProjectMapPointToHolo(w1, playerXY, yawDeg, scanRadiusWorld, holoRadius, l1);
			if (!in0 && !in1) {
				continue;
			}
			float p0[3], p1[3];
			for (int c = 0; c < 3; ++c) {
				p0[c] = holoAnchor[c] + vmAxis[0][c] * l0[0] + vmAxis[1][c] * l0[1] + vmAxis[2][c] * 0.2f;
				p1[c] = holoAnchor[c] + vmAxis[0][c] * l1[0] + vmAxis[1][c] * l1[1] + vmAxis[2][c] * 0.2f;
			}
			SubmitLineRibbon3D(shader, p0, p1, vmAxis[2], 0.095f, 110, 236, 255, alphaBase);
			if (++drawnEdges >= kMaxHoloEdges) {
				break;
			}
		}

		for (const hz_sv::FloorplanMarker& m : sFloorplan.markers) {
			if (m.floorIdx != activeFloor) {
				continue;
			}
			const float mw[2] = { m.x, m.y };
			float ml[2];
			if (!df3::diegetic::ProjectMapPointToHolo(mw, playerXY, yawDeg, scanRadiusWorld, holoRadius, ml)) {
				continue;
			}
			float basePt[3], topPt[3];
			for (int c = 0; c < 3; ++c) {
				basePt[c] = holoAnchor[c] + vmAxis[0][c] * ml[0] + vmAxis[1][c] * ml[1];
				topPt[c] = basePt[c] + vmAxis[2][c] * 0.95f;
			}
			const uint8_t mr = m.isExit ? 248 : 112;
			const uint8_t mg = m.isExit ? 192 : 244;
			const uint8_t mb = m.isExit ? 72 : 148;
			SubmitLineRibbon3D(shader, basePt, topPt, vmAxis[0], 0.13f, mr, mg, mb, alphaBase);
		}
	}

	// Nearby entity / anomaly scan pulses rising vertically out of the hologram plane.
	const float pulseHeight = 0.85f + 0.35f * std::sin(sTricorder.pulsePhase);
	const float playerXY[2] = { ps.origin[0], ps.origin[1] };
	int blips = 0;
	for (const hz_sv::EntitySnapshot& ent : ents) {
		if (ent.number == 0 || ent.hidden || ent.bmodel) {
			continue;
		}
		if ((ent.affectingViewModes & (ps.viewModeMask & ~1u)) == 0 && ent.solid == 0) {
			continue;
		}
		const float ew[2] = { ent.origin[0], ent.origin[1] };
		float el[2];
		if (!df3::diegetic::ProjectMapPointToHolo(ew, playerXY, ps.viewangles[1], scanRadiusWorld, holoRadius, el)) {
			continue;
		}
		float basePt[3], topPt[3];
		for (int c = 0; c < 3; ++c) {
			basePt[c] = holoAnchor[c] + vmAxis[0][c] * el[0] + vmAxis[1][c] * el[1];
			topPt[c] = basePt[c] + vmAxis[2][c] * pulseHeight;
		}
		SubmitLineRibbon3D(shader, basePt, topPt, vmAxis[0], 0.13f, 255, 198, 72, alphaBase);
		if (++blips >= 24) {
			break;
		}
	}
}

void CG_Diegetic_RenderEpsConduits(const std::vector<df3::diegetic::EpsConduitVisual>& conduits,
								   bool tricorderScanActive,
								   float timeSec)
{
	if (!sSyscall || !tricorderScanActive || conduits.empty()) {
		return;
	}
	const int shader = (sHoloShader > 0) ? sHoloShader : sWhiteShader;
	if (shader <= 0) {
		return;
	}

	constexpr size_t kMaxConduitBeams = 128;
	std::vector<refFxInstance_t> batch;
	batch.reserve(std::min(conduits.size(), kMaxConduitBeams));

	const float pulse = 0.82f + 0.18f * std::sin(timeSec * 5.0f);
	for (const df3::diegetic::EpsConduitVisual& c : conduits) {
		if (batch.size() >= kMaxConduitBeams) {
			break;
		}
		const float dx = c.to[0] - c.from[0];
		const float dy = c.to[1] - c.from[1];
		const float dz = c.to[2] - c.from[2];
		if ((dx * dx + dy * dy + dz * dz) < 0.25f) {
			continue;
		}

		float rgba[4]{};
		df3::diegetic::ComputeEpsConduitColor(c.powered, c.kind, rgba);

		refFxInstance_t inst{};
		inst.posRadius[0] = c.from[0];
		inst.posRadius[1] = c.from[1];
		inst.posRadius[2] = c.from[2];
		inst.posRadius[3] = 2.5f;
		inst.axisOrEnd[0] = c.to[0];
		inst.axisOrEnd[1] = c.to[1];
		inst.axisOrEnd[2] = c.to[2];
		inst.axisOrEnd[3] = 2.5f;
		inst.color[0] = rgba[0];
		inst.color[1] = rgba[1];
		inst.color[2] = rgba[2];
		inst.color[3] = rgba[3] * pulse;
		inst.fxParams[0] = static_cast<float>(RFX_MODE_ENERGY_BEAM);
		inst.fxParams[1] = -1.0f;
		inst.fxParams[2] = 1.0f;
		inst.fxParams[3] = timeSec;
		inst.fireParams[0] = 0.9f;
		inst.fireParams[1] = 1.25f;
		inst.fireParams[2] = 18.0f;
		inst.fireParams[3] = 0.0f;
		batch.push_back(inst);
	}

	if (!batch.empty()) {
		DiegeticTrap(CG_R_ADDFXINSTANCES,
					 static_cast<intptr_t>(shader),
					 reinterpret_cast<intptr_t>(batch.data()),
					 static_cast<intptr_t>(batch.size()),
					 static_cast<intptr_t>(RFX_FLAG_BLEND_ADDITIVE | RFX_FLAG_DEPTH_HACK));
	}
}

void CG_Diegetic_RenderPaddHand(const float camOrg[3],
								const float camAxis[3][3],
								float aspect)
{
	if (!sSyscall || sPadd.openFrac <= 0.01f || !camOrg || !camAxis) {
		return;
	}

	EnsurePaddModelLoaded();
	df3::diegetic::PaddScreenQuad quad;
	df3::diegetic::ComputePaddScreenQuad(camOrg, camAxis, aspect, sPadd.openFrac, sPadd.focusFrac, quad);
	sLastPaddQuad = quad;
	sHasLastPaddQuad = true;

	// Render 3D PADD viewmodel behind the screen plane.
	if (sPaddModel > 0) {
		refEntity_t paddEnt{};
		paddEnt.reType = RT_MODEL;
		paddEnt.hModel = sPaddModel;
		paddEnt.renderfx = RF_DEPTHHACK | RF_FIRST_PERSON | RF_LIGHTING_ORIGIN;
		for (int c = 0; c < 3; ++c) {
			paddEnt.origin[c] = quad.center[c] - quad.normal[c] * 0.45f;
			paddEnt.oldorigin[c] = paddEnt.origin[c];
			paddEnt.lightingOrigin[c] = camOrg[c];
			paddEnt.axis[0][c] = -quad.normal[c];
			paddEnt.axis[1][c] = -quad.right[c];
			paddEnt.axis[2][c] = -quad.down[c];
		}
		paddEnt.shaderRGBA[0] = paddEnt.shaderRGBA[1] = paddEnt.shaderRGBA[2] = 255;
		paddEnt.shaderRGBA[3] = static_cast<byte>(std::clamp(sPadd.openFrac * 255.0f, 0.0f, 255.0f));
		DiegeticTrap(CG_R_ADDREFENTITYTOSCENE, reinterpret_cast<intptr_t>(&paddEnt));
	}

	// Render crisp diegetic PADD display quad (bound to offscreen RmlUi RTT shader in Pass 2).
	const int screenShader = (sPaddScreenShader > 0) ? sPaddScreenShader : sWhiteShader;
	if (screenShader > 0) {
		const float uv0[2] = { 0.0f, 0.0f };
		const float uv1[2] = { 1.0f, 0.0f };
		const float uv2[2] = { 1.0f, 1.0f };
		const float uv3[2] = { 0.0f, 1.0f };
		const uint8_t a = static_cast<uint8_t>(std::clamp(sPadd.openFrac * ((sPaddScreenShader > 0) ? 245.0f : 195.0f), 0.0f, 255.0f));
		if (sPaddScreenShader > 0) {
			SubmitQuad3D(screenShader, quad.p00, quad.p10, quad.p11, quad.p01, uv0, uv1, uv2, uv3, 255, 255, 255, a);
		} else {
			SubmitQuad3D(screenShader, quad.p00, quad.p10, quad.p11, quad.p01, uv0, uv1, uv2, uv3, 10, 22, 42, a);
		}
	}
}

bool CG_Diegetic_CursorToPaddUv(float cursorX, float cursorY,
								float spaceW, float spaceH,
								float fovXDeg, float fovYDeg,
								const float camOrg[3],
								const float camAxis[3][3],
								float& outU, float& outV)
{
	if (!sHasLastPaddQuad || sPadd.openFrac <= 0.1f) {
		return false;
	}
	return df3::diegetic::MapScreenCursorToPaddUv(
		cursorX, cursorY, spaceW, spaceH, fovXDeg, fovYDeg,
		camOrg, camAxis, sLastPaddQuad, outU, outV);
}

const df3::diegetic::VisorState& CG_Diegetic_GetVisorState() { return sVisor; }
const df3::diegetic::BarrelChargeState& CG_Diegetic_GetBarrelState() { return sBarrel; }
const df3::diegetic::TricorderHoloState& CG_Diegetic_GetTricorderState() { return sTricorder; }
const df3::diegetic::PaddState& CG_Diegetic_GetPaddState() { return sPadd; }
