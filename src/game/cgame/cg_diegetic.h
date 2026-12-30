/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_EF2_CGAME_CG_DIEGETIC_H
#define DF3_EF2_CGAME_CG_DIEGETIC_H

// Diegetic Starfleet Triad UI/HUD Controller (UI-03):
//   1. Hazard Suit Curved Visor (3D camera-anchored surface with head-turn/landing
//      inertia lag, shield-hit energy ripple, and cutscene fade-down)
//   2. Weapon Barrel Charge Indicator (3D emissive segments on active viewmodel)
//   3. Tricorder 3D Scanner + .dfmap Hologram (additive floorplan wireframe & blips)
//   4. Starfleet PADD in Raised Hand (3D viewmodel + ray/UV cursor mapping + safe layout)

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace hz_sv
{
class HazardServer;
struct EntitySnapshot;
struct PlayerSnapshot;
} // namespace hz_sv

namespace df3::diegetic
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;
constexpr int kBarrelSegmentCount = 8;

inline float WrapAngle180(float deg)
{
	float a = std::fmod(deg + 180.0f, 360.0f);
	if (a < 0.0f) {
		a += 360.0f;
	}
	return a - 180.0f;
}

inline float AngleDeltaDeg(float targetDeg, float fromDeg)
{
	return WrapAngle180(targetDeg - fromDeg);
}

inline void StepSpring(float& pos, float& vel, float target, float omega, float dtSec)
{
	if (dtSec <= 0.0f || omega <= 0.0f) {
		return;
	}
	const float x0 = pos - target;
	const float v0 = vel;
	const float c2 = v0 + omega * x0;
	const float e = std::exp(-omega * dtSec);
	pos = target + (x0 + c2 * dtSec) * e;
	vel = (v0 - omega * c2 * dtSec) * e;
	if (std::fabs(pos - target) < 1e-5f && std::fabs(vel) < 1e-5f) {
		pos = target;
		vel = 0.0f;
	}
}

// ============================================================================
// 1. Hazard Suit Curved Visor
// ============================================================================

struct VisorInput
{
	float viewYawDeg = 0.0f;
	float viewPitchDeg = 0.0f;
	float velZ = 0.0f;
	int health = 100;
	int maxHealth = 100;
	int armor = 0;
	int maxArmor = 100;
	bool inCutscene = false;
	bool weaponHolstered = false;
	bool paddOpen = false;
};

struct VisorState
{
	bool initialized = false;
	float prevYawDeg = 0.0f;
	float prevPitchDeg = 0.0f;
	float prevVelZ = 0.0f;
	int prevHealth = 100;
	int prevArmor = 0;

	float lagYawDeg = 0.0f;
	float lagYawVel = 0.0f;
	float lagPitchDeg = 0.0f;
	float lagPitchVel = 0.0f;
	float lagZ = 0.0f;
	float lagZVel = 0.0f;

	float visorAlpha = 1.0f;
	float rippleIntensity = 0.0f;
	float ripplePhase = 0.0f;
	float healthFrac = 1.0f;
	float armorFrac = 0.0f;
	float lowHealthPulse = 0.0f;
};

struct VisorVertex
{
	float xyz[3] = { 0.0f, 0.0f, 0.0f };
	float uv[2] = { 0.0f, 0.0f };
	uint8_t rgba[4] = { 255, 255, 255, 255 };
};

struct VisorMesh
{
	int cols = 0;
	int rows = 0;
	std::vector<VisorVertex> verts;
};

inline void StepVisorState(VisorState& st, const VisorInput& in, float dtSec)
{
	const float dt = std::clamp(dtSec, 0.0f, 0.1f);
	if (!st.initialized) {
		st.initialized = true;
		st.prevYawDeg = in.viewYawDeg;
		st.prevPitchDeg = in.viewPitchDeg;
		st.prevVelZ = in.velZ;
		st.prevHealth = in.health;
		st.prevArmor = in.armor;
		st.visorAlpha = (in.inCutscene || in.health <= 0) ? 0.0f : 1.0f;
	}

	const float invDt = (dt > 1e-4f) ? (1.0f / dt) : 60.0f;
	const float yawRate = std::clamp(AngleDeltaDeg(in.viewYawDeg, st.prevYawDeg) * invDt, -420.0f, 420.0f);
	const float pitchRate = std::clamp(AngleDeltaDeg(in.viewPitchDeg, st.prevPitchDeg) * invDt, -360.0f, 360.0f);
	st.prevYawDeg = in.viewYawDeg;
	st.prevPitchDeg = in.viewPitchDeg;

	const float targetLagYaw = std::clamp(-yawRate * 0.011f, -4.5f, 4.5f);
	const float targetLagPitch = std::clamp(-pitchRate * 0.010f, -3.5f, 3.5f);
	StepSpring(st.lagYawDeg, st.lagYawVel, targetLagYaw, 18.0f, dt);
	StepSpring(st.lagPitchDeg, st.lagPitchVel, targetLagPitch, 18.0f, dt);

	// Landing impact heave when downward speed abruptly arrests.
	const float dvz = in.velZ - st.prevVelZ;
	st.prevVelZ = in.velZ;
	if (dvz > 140.0f) {
		st.lagZVel -= std::clamp((dvz - 140.0f) * 0.032f, 0.0f, 12.0f);
	}
	StepSpring(st.lagZ, st.lagZVel, 0.0f, 16.0f, dt);
	st.lagZ = std::clamp(st.lagZ, -1.6f, 1.2f);

	// Shield/health hit triggers energy ripple along the curved visor.
	if (in.armor < st.prevArmor || in.health < st.prevHealth) {
		const float shieldLoss = (float)std::max(0, st.prevArmor - in.armor);
		const float healthLoss = (float)std::max(0, st.prevHealth - in.health);
		const float hitStrength = std::clamp((shieldLoss * 0.045f) + (healthLoss * 0.035f) + 0.35f, 0.35f, 1.0f);
		st.rippleIntensity = std::max(st.rippleIntensity, hitStrength);
	}
	st.prevArmor = in.armor;
	st.prevHealth = in.health;

	if (dt > 0.0f) {
		st.ripplePhase += dt * 26.0f;
		if (st.ripplePhase > 2.0f * kPi * 100.0f) {
			st.ripplePhase = std::fmod(st.ripplePhase, 2.0f * kPi);
		}
		st.rippleIntensity *= std::exp(-dt / 0.22f);
		if (st.rippleIntensity < 0.005f) {
			st.rippleIntensity = 0.0f;
		}
	}

	float targetAlpha = 1.0f;
	if (in.inCutscene || in.health <= 0) {
		targetAlpha = 0.0f;
	} else if (in.paddOpen) {
		targetAlpha = 0.35f;
	} else if (in.weaponHolstered) {
		targetAlpha = 0.55f;
	}

	const float fadeRate = (targetAlpha < st.visorAlpha) ? 8.0f : 5.5f;
	const float fadeStep = 1.0f - std::exp(-dt * fadeRate);
	st.visorAlpha += (targetAlpha - st.visorAlpha) * fadeStep;
	if (std::fabs(st.visorAlpha - targetAlpha) < 1e-3f) {
		st.visorAlpha = targetAlpha;
	}

	const int maxH = std::max(1, in.maxHealth);
	const int maxA = std::max(1, in.maxArmor);
	st.healthFrac = std::clamp((float)in.health / (float)maxH, 0.0f, 1.0f);
	st.armorFrac = std::clamp((float)in.armor / (float)maxA, 0.0f, 1.0f);
	if (st.healthFrac < 0.25f && in.health > 0) {
		st.lowHealthPulse = 0.5f + 0.5f * std::sin(st.ripplePhase * 0.25f);
	} else {
		st.lowHealthPulse = 0.0f;
	}
}

inline void BuildVisorCurvedMesh(const VisorState& st, const float camOrg[3], const float camAxis[3][3],
								 float fovXDeg, float aspect, VisorMesh& out)
{
	constexpr int kCols = 13;
	constexpr int kRows = 5;
	out.cols = kCols;
	out.rows = kRows;
	out.verts.resize((size_t)kCols * (size_t)kRows);

	const float halfFovX = std::clamp(fovXDeg, 45.0f, 135.0f) * 0.5f * kDegToRad;
	const float safeAspect = std::clamp(aspect, 1.0f, 4.0f);
	const float halfArcH = std::min(halfFovX * 0.88f, 0.62f);
	const float halfArcV = std::clamp(halfArcH / safeAspect, 0.16f, 0.42f);

	constexpr float kVisorDist = 14.5f;
	constexpr float kCurvature = 0.14f;
	const float lagYawRad = st.lagYawDeg * kDegToRad;
	const float lagPitchRad = st.lagPitchDeg * kDegToRad;

	for (int r = 0; r < kRows; ++r) {
		const float v = (float)r / (float)(kRows - 1); // 0 top .. 1 bottom
		const float phi = (0.5f - v) * 2.0f * halfArcV + lagPitchRad;
		for (int c = 0; c < kCols; ++c) {
			const float u = (float)c / (float)(kCols - 1); // 0 left .. 1 right
			const float theta = (0.5f - u) * 2.0f * halfArcH + lagYawRad;

			// Cylindrical/spherical visor shell curving back toward temples.
			const float edgePull = kVisorDist * kCurvature * (theta * theta + phi * phi * 0.65f);
			const float fwd = kVisorDist - edgePull;
			const float left = kVisorDist * std::tan(theta);
			const float up = kVisorDist * std::tan(phi) + st.lagZ * 0.45f;

			VisorVertex& dst = out.verts[(size_t)r * (size_t)kCols + (size_t)c];
			for (int k = 0; k < 3; ++k) {
				dst.xyz[k] = camOrg[k] + camAxis[0][k] * fwd + camAxis[1][k] * left + camAxis[2][k] * up;
			}
			dst.uv[0] = u;
			dst.uv[1] = v;

			// Edge vignette + shield energy ripple modulation.
			const float edgeU = std::fabs(u - 0.5f) * 2.0f;
			const float edgeV = std::fabs(v - 0.5f) * 2.0f;
			const float rim = std::clamp(std::max(edgeU, edgeV), 0.0f, 1.0f);
			const float wave = 0.5f + 0.5f * std::sin(u * 14.0f - st.ripplePhase + v * 4.0f);
			const float ripple = st.rippleIntensity * (0.35f + 0.65f * wave);
			const float alphaF = st.visorAlpha * (0.04f + 0.14f * rim * rim + 0.42f * ripple);

			const float red = 0.12f + 0.68f * st.lowHealthPulse + 0.25f * ripple;
			const float green = 0.52f * (1.0f - 0.5f * st.lowHealthPulse) + 0.35f * ripple;
			const float blue = 0.92f - 0.35f * st.lowHealthPulse + 0.08f * ripple;
			dst.rgba[0] = (uint8_t)std::clamp((int)(red * 255.0f), 0, 255);
			dst.rgba[1] = (uint8_t)std::clamp((int)(green * 255.0f), 0, 255);
			dst.rgba[2] = (uint8_t)std::clamp((int)(blue * 255.0f), 0, 255);
			dst.rgba[3] = (uint8_t)std::clamp((int)(alphaF * 255.0f), 0, 255);
		}
	}
}

// ============================================================================
// 2. Weapon Barrel Charge / Ammo Indicator
// ============================================================================

struct BarrelChargeInput
{
	int ammo = -1;
	int ammoMax = 0;
	int altAmmo = -1;
	int altAmmoMax = 0;
	bool firingPrimary = false;
	bool firingAlt = false;
	bool reloading = false;
	float weaponHeat = 0.0f;
	bool weaponOverheated = false;
	int weaponOverheatState = 0;
};

struct BarrelChargeState
{
	float chargeFrac = 1.0f;
	float altFrac = 0.0f;
	float heatPulse = 0.0f;
	float reloadPhase = 0.0f;
	float weaponHeat = 0.0f;
	bool weaponOverheated = false;
	bool lowAmmo = false;
	bool empty = false;
};

struct BarrelSegment
{
	float center[3] = { 0.0f, 0.0f, 0.0f };
	bool lit = false;
	uint8_t rgba[4] = { 0, 0, 0, 0 };
};

inline void StepBarrelCharge(BarrelChargeState& st, const BarrelChargeInput& in, float dtSec)
{
	const float dt = std::clamp(dtSec, 0.0f, 0.1f);
	if (in.ammo < 0) {
		st.chargeFrac = 1.0f;
		st.empty = false;
		st.lowAmmo = false;
	} else {
		const int denom = std::max(1, in.ammoMax > 0 ? in.ammoMax : 100);
		st.chargeFrac = std::clamp((float)in.ammo / (float)denom, 0.0f, 1.0f);
		st.empty = (in.ammo == 0);
		st.lowAmmo = (st.chargeFrac <= 0.20f);
	}

	if (in.altAmmo >= 0 && in.altAmmoMax > 0) {
		st.altFrac = std::clamp((float)in.altAmmo / (float)in.altAmmoMax, 0.0f, 1.0f);
	} else {
		st.altFrac = 0.0f;
	}

	st.weaponHeat = std::clamp(in.weaponHeat, 0.0f, 1.0f);
	st.weaponOverheated = in.weaponOverheated || (in.weaponOverheatState != 0);
	if (st.weaponHeat > 0.01f) {
		st.heatPulse = std::max(st.heatPulse, st.weaponHeat);
	}
	if (in.firingPrimary || in.firingAlt) {
		st.heatPulse = std::min(1.0f, st.heatPulse + (in.firingAlt ? 0.85f : 0.48f));
	}
	if (dt > 0.0f) {
		st.heatPulse *= std::exp(-dt / 0.18f);
		if (st.weaponHeat > 0.01f) {
			st.heatPulse = std::max(st.heatPulse, st.weaponHeat);
		}
		if (st.heatPulse < 0.005f) {
			st.heatPulse = 0.0f;
		}
		if (in.reloading || st.lowAmmo || st.weaponOverheated) {
			st.reloadPhase = std::fmod(st.reloadPhase + dt * 6.5f, 2.0f * kPi);
		} else {
			st.reloadPhase = 0.0f;
		}
	}
}

inline void BuildBarrelChargeSegments(const BarrelChargeState& st,
									  const float barrelOrigin[3],
									  const float barrelAxis[3][3],
									  bool reloading,
									  std::array<BarrelSegment, kBarrelSegmentCount>& out)
{
	const float litExact = st.chargeFrac * (float)kBarrelSegmentCount;
	const float pulse = 0.65f + 0.35f * std::sin(st.reloadPhase);

	for (int i = 0; i < kBarrelSegmentCount; ++i) {
		const float t = ((float)i - (float)(kBarrelSegmentCount - 1) * 0.5f) * 0.36f;
		BarrelSegment& seg = out[(size_t)i];
		for (int k = 0; k < 3; ++k) {
			seg.center[k] = barrelOrigin[k] + barrelAxis[0][k] * t + barrelAxis[2][k] * 0.42f;
		}
		const float threshold = (float)i + 0.05f;
		seg.lit = !st.empty && (litExact > threshold);

		if (reloading || st.weaponOverheated) {
			const float waveIdx = (0.5f + 0.5f * std::sin(st.reloadPhase - (float)i * 0.7f));
			seg.rgba[0] = (uint8_t)std::clamp((int)(255.0f * waveIdx), 48, 255);
			seg.rgba[1] = (uint8_t)std::clamp((int)((st.weaponOverheated ? 120.0f : 180.0f) * waveIdx), 30, 255);
			seg.rgba[2] = st.weaponOverheated ? 28 : 64;
			seg.rgba[3] = (uint8_t)std::clamp((int)(225.0f * waveIdx), 60, 255);
		} else if (seg.lit) {
			const float h = std::max(st.heatPulse, st.weaponHeat);
			const float r = st.lowAmmo ? (0.95f * pulse) : (0.15f + 0.85f * h);
			const float g = st.lowAmmo ? 0.28f : (0.86f - 0.36f * h);
			const float b = st.lowAmmo ? 0.18f : (1.00f - 0.85f * h);
			seg.rgba[0] = (uint8_t)std::clamp((int)(r * 255.0f), 0, 255);
			seg.rgba[1] = (uint8_t)std::clamp((int)(g * 255.0f), 0, 255);
			seg.rgba[2] = (uint8_t)std::clamp((int)(b * 255.0f), 0, 255);
			seg.rgba[3] = 235;
		} else {
			seg.rgba[0] = st.empty ? (uint8_t)(190.0f * pulse) : 28;
			seg.rgba[1] = 48;
			seg.rgba[2] = 72;
			seg.rgba[3] = 90;
		}
	}
}

// ============================================================================
// 3. Tricorder 3D Scanner + .dfmap Hologram
// ============================================================================

struct TricorderHoloState
{
	bool active = false;
	float raiseFrac = 0.0f;
	float scanAngleRad = 0.0f;
	float pulsePhase = 0.0f;
};

inline void StepTricorderHolo(TricorderHoloState& st, bool active, float dtSec)
{
	const float dt = std::clamp(dtSec, 0.0f, 0.1f);
	st.active = active;
	const float target = active ? 1.0f : 0.0f;
	const float step = 1.0f - std::exp(-dt * (active ? 10.0f : 12.0f));
	st.raiseFrac += (target - st.raiseFrac) * step;
	if (std::fabs(st.raiseFrac - target) < 1e-3f) {
		st.raiseFrac = target;
	}
	if (dt > 0.0f && st.raiseFrac > 0.01f) {
		st.scanAngleRad = std::fmod(st.scanAngleRad + dt * 2.4f, 2.0f * kPi);
		st.pulsePhase = std::fmod(st.pulsePhase + dt * 5.2f, 2.0f * kPi);
	}
}

// Projects a world XY point into the tricorder holographic disc aligned to player yaw.
// +localX points away from the player (forward on the tricorder projection),
// +localY points to the player's left.
inline bool ProjectMapPointToHolo(const float worldXY[2],
								  const float playerXY[2],
								  float playerYawDeg,
								  float scanRadiusWorld,
								  float holoRadius,
								  float outLocalXY[2])
{
	const float safeScanR = std::max(32.0f, scanRadiusWorld);
	const float dx = worldXY[0] - playerXY[0];
	const float dy = worldXY[1] - playerXY[1];
	const float yawRad = playerYawDeg * kDegToRad;
	const float c = std::cos(yawRad);
	const float s = std::sin(yawRad);

	// Forward = (c, s), Left = (-s, c).
	const float fwdWorld = dx * c + dy * s;
	const float leftWorld = -dx * s + dy * c;
	const float scale = holoRadius / safeScanR;
	const float lx = fwdWorld * scale;
	const float ly = leftWorld * scale;
	const float r2 = lx * lx + ly * ly;
	const bool inside = (r2 <= holoRadius * holoRadius + 1e-4f);
	if (!inside && r2 > 1e-6f) {
		const float clampScale = holoRadius / std::sqrt(r2);
		outLocalXY[0] = lx * clampScale;
		outLocalXY[1] = ly * clampScale;
	} else {
		outLocalXY[0] = lx;
		outLocalXY[1] = ly;
	}
	return inside;
}

inline void ComputeHoloBounds(const float holoCenter[3],
							  float holoRadius,
							  float holoHeight,
							  float outMin[3],
							  float outMax[3])
{
	const float r = std::max(0.1f, holoRadius);
	const float h = std::max(0.1f, holoHeight);
	outMin[0] = holoCenter[0] - r;
	outMin[1] = holoCenter[1] - r;
	outMin[2] = holoCenter[2];
	outMax[0] = holoCenter[0] + r;
	outMax[1] = holoCenter[1] + r;
	outMax[2] = holoCenter[2] + h;
}

// ============================================================================
// 3b. 3D EPS Conduit Visualization in Tricorder Tactical Scan (TACT-01)
// ============================================================================

enum EpsConduitKind : int
{
	EPS_CONDUIT_POWER = 0,
	EPS_CONDUIT_FORCEFIELD = 1,
	EPS_CONDUIT_LIGHTING = 2,
	EPS_CONDUIT_GRAVITY = 3,
	EPS_CONDUIT_TURRET = 4,
	// Legacy aliases retained for older test references.
	EPS_CONDUIT_OVERLOADABLE = EPS_CONDUIT_FORCEFIELD,
	EPS_CONDUIT_HACKED_TURRET = EPS_CONDUIT_TURRET,
};

struct EpsConduitVisual
{
	float from[3]{};
	float to[3]{};
	bool powered = true;
	int kind = 0;
};

inline void ComputeEpsConduitColor(bool powered, int kind, float outRGBA[4])
{
	if (!outRGBA) {
		return;
	}
	// Matches SIM-01 ShipDeckGraph EpsConduitLinkKind (0..4).
	switch (kind) {
	case EPS_CONDUIT_FORCEFIELD:
		// Cyan-blue for forcefield emitter conduits.
		outRGBA[0] = 0.14f;
		outRGBA[1] = 0.84f;
		outRGBA[2] = 1.00f;
		outRGBA[3] = 0.90f;
		break;
	case EPS_CONDUIT_LIGHTING:
		// Warm yellow-white for deck lighting conduits.
		outRGBA[0] = 1.00f;
		outRGBA[1] = 0.94f;
		outRGBA[2] = 0.72f;
		outRGBA[3] = 0.86f;
		break;
	case EPS_CONDUIT_GRAVITY:
		// Violet-blue for grav-plating conduits.
		outRGBA[0] = 0.56f;
		outRGBA[1] = 0.42f;
		outRGBA[2] = 1.00f;
		outRGBA[3] = 0.90f;
		break;
	case EPS_CONDUIT_TURRET:
		// Bright red-orange for automated turret power feeds.
		outRGBA[0] = 1.00f;
		outRGBA[1] = 0.28f;
		outRGBA[2] = 0.12f;
		outRGBA[3] = 0.92f;
		break;
	case EPS_CONDUIT_POWER:
	default:
		// Amber-gold for primary EPS power bus conduits.
		outRGBA[0] = 1.00f;
		outRGBA[1] = 0.74f;
		outRGBA[2] = 0.14f;
		outRGBA[3] = 0.90f;
		break;
	}
	if (!powered) {
		outRGBA[0] *= 0.42f;
		outRGBA[1] *= 0.42f;
		outRGBA[2] *= 0.42f;
		outRGBA[3] = 0.48f;
	}
}

// ============================================================================
// 4. Starfleet PADD in Raised Left Hand + UV Cursor Mapping
// ============================================================================

enum class PaddTab
{
	Objectives = 0,
	Weapons,
	Inventory,
	Map,
	Turbolift,
	Pause,
	SaveLoad,
	Settings,
};

inline PaddTab PaddTabFromAction(std::string_view id)
{
	if (id == "datapad_weapons") return PaddTab::Weapons;
	if (id == "datapad_inventory") return PaddTab::Inventory;
	if (id == "datapad_map") return PaddTab::Map;
	if (id == "goto_turbolift" || id == "datapad_turbolift") return PaddTab::Turbolift;
	if (id == "goto_ingame" || id == "datapad_pause") return PaddTab::Pause;
	if (id == "goto_load" || id == "goto_save" || id == "datapad_saves") return PaddTab::SaveLoad;
	if (id == "goto_settings" || id == "goto_controls" || id == "datapad_settings") return PaddTab::Settings;
	return PaddTab::Objectives;
}

inline const char* PaddTabDocument(PaddTab tab)
{
	switch (tab) {
	case PaddTab::Turbolift: return "rml/turbolift.rml";
	case PaddTab::Pause:     return "rml/ingame.rml";
	case PaddTab::SaveLoad:  return "rml/load.rml";
	case PaddTab::Settings:  return "rml/settings.rml";
	default:                 return "rml/datapad.rml";
	}
}

struct PaddState
{
	bool open = false;
	bool focusZoom = false;
	float openFrac = 0.0f;
	float focusFrac = 0.0f;
	PaddTab activeTab = PaddTab::Objectives;
};

struct PaddScreenQuad
{
	// Corners in world/camera space: top-left, top-right, bottom-right, bottom-left.
	float p00[3] = {};
	float p10[3] = {};
	float p11[3] = {};
	float p01[3] = {};
	float center[3] = {};
	float right[3] = {};
	float down[3] = {};
	float normal[3] = {};
	float width = 0.0f;
	float height = 0.0f;
};

inline void StepPaddState(PaddState& st, bool open, bool focusZoom, float dtSec)
{
	const float dt = std::clamp(dtSec, 0.0f, 0.1f);
	st.open = open;
	st.focusZoom = focusZoom && open;

	const float targetOpen = open ? 1.0f : 0.0f;
	const float openStep = 1.0f - std::exp(-dt * (open ? 11.0f : 13.0f));
	st.openFrac += (targetOpen - st.openFrac) * openStep;
	if (std::fabs(st.openFrac - targetOpen) < 1e-3f) {
		st.openFrac = targetOpen;
	}

	const float targetFocus = st.focusZoom ? 1.0f : 0.0f;
	const float focusStep = 1.0f - std::exp(-dt * 9.0f);
	st.focusFrac += (targetFocus - st.focusFrac) * focusStep;
	if (std::fabs(st.focusFrac - targetFocus) < 1e-3f) {
		st.focusFrac = targetFocus;
	}
}

// Compute safe centered layout rect in RmlUi design coordinates across 4:3..32:9.
inline void ComputePaddSafeRect(float spaceW, float spaceH, float& outX, float& outY, float& outW, float& outH)
{
	const float safeW = std::max(320.0f, spaceW);
	const float safeH = std::max(240.0f, spaceH);
	const float marginX = safeW * 0.03f;
	const float marginY = safeH * 0.04f;
	const float maxW = safeW - marginX * 2.0f;
	const float maxH = safeH - marginY * 2.0f;

	// Preserve 4:3 PADD console aspect within safe viewport margins.
	constexpr float kTargetAspect = 4.0f / 3.0f;
	outH = std::min(maxH, safeH * 0.92f);
	outW = outH * kTargetAspect;
	if (outW > maxW) {
		outW = maxW;
		outH = outW / kTargetAspect;
	}
	outX = 0.5f * (safeW - outW);
	outY = 0.5f * (safeH - outH);
}

inline void ComputePaddScreenQuad(const float camOrg[3],
								  const float camAxis[3][3],
								  float aspect,
								  float openFrac,
								  float focusFrac,
								  PaddScreenQuad& out)
{
	const float o = std::clamp(openFrac, 0.0f, 1.0f);
	const float f = std::clamp(focusFrac, 0.0f, 1.0f);
	const float safeAspect = std::clamp(aspect, 1.0f, 4.0f);

	// Raised left-hand position blends smoothly into centered focus view; clamp lateral
	// offset so even narrow 4:3 keeps the PADD inside the camera frustum.
	const float restLeft = std::min(4.6f, 2.8f * safeAspect);
	const float fwdDist = 14.5f - 2.5f * f + (1.0f - o) * 4.5f;
	const float leftShift = restLeft * (1.0f - f);
	const float upShift = -0.55f * (1.0f - f) - (1.0f - o) * 6.5f;

	for (int k = 0; k < 3; ++k) {
		out.center[k] = camOrg[k] + camAxis[0][k] * fwdDist + camAxis[1][k] * leftShift + camAxis[2][k] * upShift;
	}

	// PADD screen faces camera with slight ergonomic left-hand yaw/pitch tilt when not zoomed.
	const float yawTilt = 0.24f * (1.0f - f);
	const float pitchTilt = -0.14f * (1.0f - f);
	const float cy = std::cos(yawTilt);
	const float sy = std::sin(yawTilt);
	const float cp = std::cos(pitchTilt);
	const float sp = std::sin(pitchTilt);

	// Basis: normal points toward camera (-camAxis[0] rotated), right is -camAxis[1] rotated.
	for (int k = 0; k < 3; ++k) {
		const float r0 = -camAxis[1][k];
		const float u0 = camAxis[2][k];
		const float n0 = -camAxis[0][k];
		out.right[k] = r0 * cy + n0 * sy;
		const float nYaw = -r0 * sy + n0 * cy;
		out.down[k] = -(u0 * cp - nYaw * sp);
		out.normal[k] = u0 * sp + nYaw * cp;
	}

	out.width = 9.2f + 1.4f * f;
	out.height = out.width * 0.75f;
	const float hw = out.width * 0.5f;
	const float hh = out.height * 0.5f;

	for (int k = 0; k < 3; ++k) {
		out.p00[k] = out.center[k] - out.right[k] * hw - out.down[k] * hh;
		out.p10[k] = out.center[k] + out.right[k] * hw - out.down[k] * hh;
		out.p11[k] = out.center[k] + out.right[k] * hw + out.down[k] * hh;
		out.p01[k] = out.center[k] - out.right[k] * hw + out.down[k] * hh;
	}
}

inline bool IntersectRayPaddQuad(const float rayOrig[3],
								 const float rayDir[3],
								 const PaddScreenQuad& quad,
								 float& outU,
								 float& outV)
{
	const float denom = rayDir[0] * quad.normal[0] + rayDir[1] * quad.normal[1] + rayDir[2] * quad.normal[2];
	if (std::fabs(denom) < 1e-6f) {
		return false;
	}
	const float diff[3] = {
		quad.center[0] - rayOrig[0],
		quad.center[1] - rayOrig[1],
		quad.center[2] - rayOrig[2],
	};
	const float t = (diff[0] * quad.normal[0] + diff[1] * quad.normal[1] + diff[2] * quad.normal[2]) / denom;
	if (t <= 0.0f) {
		return false;
	}
	const float hit[3] = {
		rayOrig[0] + rayDir[0] * t - quad.p00[0],
		rayOrig[1] + rayDir[1] * t - quad.p00[1],
		rayOrig[2] + rayDir[2] * t - quad.p00[2],
	};
	const float hw = std::max(1e-4f, quad.width);
	const float hh = std::max(1e-4f, quad.height);
	const float u = (hit[0] * quad.right[0] + hit[1] * quad.right[1] + hit[2] * quad.right[2]) / hw;
	const float v = (hit[0] * quad.down[0] + hit[1] * quad.down[1] + hit[2] * quad.down[2]) / hh;
	if (u < 0.0f || u > 1.0f || v < 0.0f || v > 1.0f) {
		return false;
	}
	outU = u;
	outV = v;
	return true;
}

inline bool MapScreenCursorToPaddUv(float cursorX,
									float cursorY,
									float spaceW,
									float spaceH,
									float fovXDeg,
									float fovYDeg,
									const float camOrg[3],
									const float camAxis[3][3],
									const PaddScreenQuad& quad,
									float& outU,
									float& outV)
{
	if (spaceW <= 1.0f || spaceH <= 1.0f) {
		return false;
	}
	const float ndcX = (cursorX / spaceW) * 2.0f - 1.0f;
	const float ndcY = 1.0f - (cursorY / spaceH) * 2.0f;
	const float tanHalfX = std::tan(std::clamp(fovXDeg, 20.0f, 150.0f) * 0.5f * kDegToRad);
	const float tanHalfY = std::tan(std::clamp(fovYDeg, 15.0f, 120.0f) * 0.5f * kDegToRad);

	float dir[3];
	for (int k = 0; k < 3; ++k) {
		dir[k] = camAxis[0][k] - camAxis[1][k] * (ndcX * tanHalfX) + camAxis[2][k] * (ndcY * tanHalfY);
	}
	const float len = std::sqrt(dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2]);
	if (len < 1e-6f) {
		return false;
	}
	dir[0] /= len;
	dir[1] /= len;
	dir[2] /= len;
	return IntersectRayPaddQuad(camOrg, dir, quad, outU, outV);
}

} // namespace df3::diegetic

// ============================================================================
// Runtime Controller API (ef2_cgame)
// ============================================================================

void CG_Diegetic_Init(intptr_t (*syscall)(const intptr_t*), int whiteShader);
void CG_Diegetic_Shutdown();
void CG_Diegetic_Reset();

void CG_Diegetic_SetPaddOpen(bool open, bool focusZoom = false);
bool CG_Diegetic_IsPaddOpen();

// Optional RmlUi offscreen texture shader bindings (wired in Pass 2).
void CG_Diegetic_SetVisorScreenShader(int shaderHandle);
void CG_Diegetic_SetPaddScreenShader(int shaderHandle);

void CG_Diegetic_BeginFrame(hz_sv::HazardServer* sv,
							const hz_sv::PlayerSnapshot& ps,
							const float camOrg[3],
							const float camAxis[3][3],
							float fovXDeg,
							float fovYDeg,
							float aspect,
							float dtSec);

void CG_Diegetic_RenderVisor(const hz_sv::PlayerSnapshot& ps,
							 const float camOrg[3],
							 const float camAxis[3][3],
							 float fovXDeg,
							 float aspect);

void CG_Diegetic_RenderWeaponBarrel(const hz_sv::HazardServer* sv,
									const hz_sv::PlayerSnapshot& ps,
									int vmModelIndex,
									int anim,
									int frame,
									const float vmOrigin[3],
									const float vmAxis[3][3]);

void CG_Diegetic_RenderTricorderHologram(hz_sv::HazardServer* sv,
										 const hz_sv::PlayerSnapshot& ps,
										 const std::vector<hz_sv::EntitySnapshot>& ents,
										 int vmModelIndex,
										 int anim,
										 int frame,
										 const float vmOrigin[3],
										 const float vmAxis[3][3]);

void CG_Diegetic_RenderEpsConduits(const std::vector<df3::diegetic::EpsConduitVisual>& conduits,
								   bool tricorderScanActive,
								   float timeSec);

void CG_Diegetic_RenderPaddHand(const float camOrg[3],
								const float camAxis[3][3],
								float aspect);

bool CG_Diegetic_CursorToPaddUv(float cursorX, float cursorY,
								float spaceW, float spaceH,
								float fovXDeg, float fovYDeg,
								const float camOrg[3],
								const float camAxis[3][3],
								float& outU, float& outV);

const df3::diegetic::VisorState& CG_Diegetic_GetVisorState();
const df3::diegetic::BarrelChargeState& CG_Diegetic_GetBarrelState();
const df3::diegetic::TricorderHoloState& CG_Diegetic_GetTricorderState();
const df3::diegetic::PaddState& CG_Diegetic_GetPaddState();

#endif // DF3_EF2_CGAME_CG_DIEGETIC_H
