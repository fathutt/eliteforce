/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// P5-6 & P5-7 (ENG-40): Pure C++20 gameplay camera & weapon inertia math.
// Zero engine dependencies; all runtime state is strictly non-serialized.

#ifndef DF3_CG_GAMEPLAY_CAM_H
#define DF3_CG_GAMEPLAY_CAM_H

#include <algorithm>
#include <cmath>

namespace df3_gcam {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kEulerE = 2.71828182845904523536f;
inline constexpr float kDegToRad = kPi / 180.0f;
inline constexpr float kRadToDeg = 180.0f / kPi;

inline float ClampF( float v, float lo, float hi ) noexcept
{
	return ( v < lo ) ? lo : ( ( v > hi ) ? hi : v );
}

inline float SmoothStep01( float t ) noexcept
{
	t = ClampF( t, 0.0f, 1.0f );
	return t * t * ( 3.0f - 2.0f * t );
}

// Frame-rate independent exponential smoothing alpha: 1 - exp(-dt / tau).
inline float ExpBlendAlpha( float dtSec, float tauSec ) noexcept
{
	if ( dtSec <= 0.0f )
		return 0.0f;
	if ( tauSec <= 1e-5f )
		return 1.0f;
	const float dt = ClampF( dtSec, 0.0f, 0.1f );
	return 1.0f - std::exp( -dt / tauSec );
}

inline float AngleDeltaDeg( float fromDeg, float toDeg ) noexcept
{
	float d = std::fmod( toDeg - fromDeg + 180.0f, 360.0f );
	if ( d < 0.0f )
		d += 360.0f;
	return d - 180.0f;
}

inline float LerpAngleDeg( float fromDeg, float toDeg, float t ) noexcept
{
	return fromDeg + AngleDeltaDeg( fromDeg, toDeg ) * ClampF( t, 0.0f, 1.0f );
}

// Exact analytical critically damped 1D spring (frame-rate invariant, zero overshoot).
struct Spring1D {
	float pos = 0.0f;
	float vel = 0.0f;

	void Reset( float p = 0.0f ) noexcept
	{
		pos = p;
		vel = 0.0f;
	}

	void Step( float target, float omega, float dtSec ) noexcept
	{
		if ( dtSec <= 0.0f || omega <= 0.0f )
			return;
		const float dt = ClampF( dtSec, 0.0f, 0.1f );
		const float d = pos - target;
		const float e = std::exp( -omega * dt );
		const float c = vel + omega * d;
		pos = target + ( d + c * dt ) * e;
		vel = ( vel - c * omega * dt ) * e;
	}

	// Velocity impulse sized so starting from rest at 0, peak excursion equals peakDelta
	// at t = 1 / omega and settles cleanly back to 0 without overshoot.
	void ImpulsePeak( float peakDelta, float omega ) noexcept
	{
		if ( omega <= 0.0f )
			return;
		vel += peakDelta * omega * kEulerE;
	}
};

// ============================================================================
// ENG-41: Hybrid FPS/TPS Perspective Policy (DE:HR-style)
// ============================================================================

struct ViewPerspectiveInput {
	bool isSaber = false;          // WP_SABER
	bool isMelee = false;          // WP_MELEE
	bool isDead = false;           // stats[STAT_HEALTH] <= 0
	bool heldByMonster = false;    // EF_HELD_BY_SAND_CREATURE | EF_HELD_BY_RANCOR | EF_HELD_BY_WAMPA
	bool ridingVehicle = false;    // G_IsRidingVehicle() != nullptr
	bool isAtstOrRancor = false;   // CLASS_ATST | CLASS_RANCOR
	bool lockedToWeapon = false;   // EF_LOCKED_TO_WEAPON (emplaced turret)
	bool viewEntityActive = false; // remote camera/droid entity
	bool isZoomed = false;         // cg.zoomMode != 0
	bool devMode = false;          // devMode != 0 (dev inspection & smoke harnesses)
	int thirdPersonCvar = 0;       // cg_thirdPerson.integer
};

// Saber, melee, vehicles/turrets, monster grabs, and death render in third-person (unless zoomed).
// Unarmed (WP_NONE) and all ranged/explosive/stun weapons are strictly first-person in gameplay;
// in devMode 1, cg_thirdPerson != 0 remains available for character/camera inspection & smoke tests.
inline bool ResolveThirdPersonView( const ViewPerspectiveInput &in ) noexcept
{
	if ( in.isZoomed )
		return false;
	if ( in.isDead || in.heldByMonster || in.ridingVehicle || in.isAtstOrRancor
		|| in.lockedToWeapon || in.isSaber || in.isMelee )
		return true;
	if ( in.viewEntityActive && in.thirdPersonCvar != 0 )
		return true;
	if ( in.devMode && in.thirdPersonCvar != 0 )
		return true;
	return false;
}

// ============================================================================
// P5-6: Context-Aware TPS Camera (Fallen Order standard)
// ============================================================================

inline constexpr float kDefaultTpsFov = 63.0f; // ~78 deg HFOV on 16:9 with cg_fovAspectAdjust 1

enum class TpsCamMode : int {
	Exploration = 0,
	SaberCombat = 1,
	BlasterOts = 2,
	TightInterior = 3
};

struct TpsCamProfile {
	TpsCamMode mode = TpsCamMode::Exploration;
	float range = 128.0f;       // Distance behind focus target (units)
	float vertOffset = 9.0f;    // Vertical offset above eye height (units)
	float horzOffset = -10.0f;  // Offset along viewaxis[1] (left); negative = right shoulder
	float pitchOffset = 3.0f;   // Camera pitch tilt down toward horizon (deg)
	float fovDelta = 0.0f;      // Delta added to cg_thirdPersonFov (deg)
};

struct TpsCamInput {
	bool saberActive = false;       // Saber ignited or melee combat active
	bool recentCombat = false;      // Recent attack/damage window (< ~2.5s)
	bool isBlasterWeapon = false;   // Ranged non-saber/non-melee weapon equipped
	bool isAdsZoom = false;         // Secondary aim/focus active in TPS
	bool isTightInterior = false;   // Whisker probe detected corridor / low ceiling
	bool isSprinting = false;       // Shift sprint active
	float leftVel = 0.0f;           // Player velocity projected on viewaxis[1] (left)
	float yawVelDeg = 0.0f;         // Camera yaw rate in deg/sec (+ = left, - = right)
	bool vistaActive = false;       // Non-blocking vista/POI framing zone active
	float vistaRangeDelta = 0.0f;   // Extra pull-back (units)
	float vistaFovDelta = 0.0f;     // Extra FOV widening (deg)
	bool vistaHasTarget = false;    // Optional POI landmark direction
	float vistaTargetYawDelta = 0.0f;   // Shortest yaw delta from player view to POI (deg)
	float vistaTargetPitchDelta = 0.0f; // Pitch delta from player view to POI (deg)
	float vistaWeight = 0.0f;       // [0..1] gentle orientation pull weight
};

struct TpsCamOutput {
	TpsCamMode mode = TpsCamMode::Exploration;
	float range = 128.0f;
	float vertOffset = 9.0f;
	float horzOffset = -10.0f;      // Blended profile horzOffset + lateral lag
	float pitchOffset = 3.0f;
	float fovDelta = 0.0f;
	float vistaYawBias = 0.0f;      // Non-blocking visual yaw nudge toward POI (deg)
	float vistaPitchBias = 0.0f;    // Non-blocking visual pitch nudge toward POI (deg)
};

struct TpsCamState {
	bool initialized = false;
	TpsCamProfile cur;
	Spring1D lateralLag;
	Spring1D landingDip;
	float vistaYawBias = 0.0f;
	float vistaPitchBias = 0.0f;

	void Reset() noexcept
	{
		initialized = false;
		cur = TpsCamProfile{};
		lateralLag.Reset();
		landingDip.Reset();
		vistaYawBias = 0.0f;
		vistaPitchBias = 0.0f;
	}
};

inline TpsCamProfile SelectTpsProfile( const TpsCamInput &in ) noexcept
{
	TpsCamProfile p;

	if ( in.isBlasterWeapon ) {
		p.mode = TpsCamMode::BlasterOts;
		if ( in.isAdsZoom ) {
			p.range = 76.0f;
			p.vertOffset = 6.0f;
			p.horzOffset = -18.0f;
			p.pitchOffset = 1.0f;
			p.fovDelta = -12.0f;
		} else {
			p.range = in.isTightInterior ? 86.0f : 92.0f;
			p.vertOffset = 7.0f;
			p.horzOffset = -16.0f;
			p.pitchOffset = 1.0f;
			p.fovDelta = -4.0f;
		}
	} else if ( in.saberActive || in.recentCombat ) {
		p.mode = TpsCamMode::SaberCombat;
		if ( in.isTightInterior ) {
			p.range = 105.0f;
			p.vertOffset = 8.0f;
			p.horzOffset = -2.0f;
			p.pitchOffset = 3.0f;
			p.fovDelta = 0.0f;
		} else {
			p.range = 144.0f;
			p.vertOffset = 11.0f;
			p.horzOffset = 0.0f;
			p.pitchOffset = 5.0f;
			p.fovDelta = 4.0f;
		}
	} else if ( in.isTightInterior ) {
		p.mode = TpsCamMode::TightInterior;
		p.range = 95.0f;
		p.vertOffset = 6.0f;
		p.horzOffset = -12.0f;
		p.pitchOffset = 2.0f;
		p.fovDelta = -4.0f;
	} else {
		p.mode = TpsCamMode::Exploration;
		p.range = 128.0f;
		p.vertOffset = 9.0f;
		p.horzOffset = -10.0f;
		p.pitchOffset = 3.0f;
		p.fovDelta = 0.0f;
	}

	if ( in.isSprinting && !in.isAdsZoom ) {
		p.fovDelta += 4.0f;
		p.range += in.isTightInterior ? 4.0f : 10.0f;
	}

	if ( in.vistaActive ) {
		p.range += ClampF( in.vistaRangeDelta, -40.0f, 120.0f );
		p.fovDelta += ClampF( in.vistaFovDelta, -15.0f, 20.0f );
	}

	p.range = ClampF( p.range, 48.0f, 260.0f );
	p.fovDelta = ClampF( p.fovDelta, -18.0f, 24.0f );
	return p;
}

inline void TriggerTpsLanding( TpsCamState &st, float landChange ) noexcept
{
	if ( landChange >= -0.1f )
		return;
	// Map legacy landChange (-8 / -16 / -24) into a crisp -3..-5 u spring dip (~220ms return).
	const float dip = ClampF( landChange * 0.22f, -5.0f, -2.5f );
	st.landingDip.ImpulsePeak( dip, 18.0f );
}

inline TpsCamOutput StepTpsCamera( TpsCamState &st, const TpsCamInput &in, float dtSec ) noexcept
{
	const TpsCamProfile target = SelectTpsProfile( in );
	if ( !st.initialized ) {
		st.cur = target;
		st.initialized = true;
	} else {
		// tau = 0.14s -> 95% settled in ~0.42s (matches 0.35-0.45s blend spec).
		const float alpha = ExpBlendAlpha( dtSec, 0.14f );
		st.cur.mode = target.mode;
		st.cur.range += ( target.range - st.cur.range ) * alpha;
		st.cur.vertOffset += ( target.vertOffset - st.cur.vertOffset ) * alpha;
		st.cur.horzOffset += ( target.horzOffset - st.cur.horzOffset ) * alpha;
		st.cur.pitchOffset += ( target.pitchOffset - st.cur.pitchOffset ) * alpha;
		st.cur.fovDelta += ( target.fovDelta - st.cur.fovDelta ) * alpha;
	}

	// Subtle lateral strafe weight (<= +/-2.8 u); mouse yaw turning is already
	// damped by CG_UpdateThirdPersonCameraDamp, so skip turnLag to avoid double-lag (BUG-8).
	const float strafeLag = ClampF( -in.leftVel * 0.011f, -2.8f, 2.8f );
	st.lateralLag.Step( strafeLag, 11.0f, dtSec );

	// Critically damped landing dip (~220 ms settle).
	st.landingDip.Step( 0.0f, 18.0f, dtSec );

	// Non-blocking vista/POI visual nudge (yields whenever player turns camera actively).
	float targetYawBias = 0.0f;
	float targetPitchBias = 0.0f;
	if ( in.vistaActive && in.vistaHasTarget && in.vistaWeight > 0.001f ) {
		const float w = ClampF( in.vistaWeight, 0.0f, 1.0f );
		const float userYield = 1.0f / ( 1.0f + std::fabs( in.yawVelDeg ) * 0.03f );
		const float effW = w * userYield;
		targetYawBias = ClampF( in.vistaTargetYawDelta * 0.35f * effW, -14.0f, 14.0f );
		targetPitchBias = ClampF( in.vistaTargetPitchDelta * 0.25f * effW, -7.0f, 7.0f );
	}
	const float vistaAlpha = ExpBlendAlpha( dtSec, 0.28f );
	st.vistaYawBias += ( targetYawBias - st.vistaYawBias ) * vistaAlpha;
	st.vistaPitchBias += ( targetPitchBias - st.vistaPitchBias ) * vistaAlpha;

	TpsCamOutput out;
	out.mode = st.cur.mode;
	out.range = st.cur.range;
	out.vertOffset = st.cur.vertOffset + st.landingDip.pos;
	out.horzOffset = st.cur.horzOffset + st.lateralLag.pos;
	out.pitchOffset = st.cur.pitchOffset;
	out.fovDelta = st.cur.fovDelta;
	out.vistaYawBias = st.vistaYawBias;
	out.vistaPitchBias = st.vistaPitchBias;
	return out;
}

// Hysteresis filter for tight corridor / low ceiling detection (prevents doorway chatter).
struct TpsInteriorState {
	bool active = false;
	float timerSec = 0.0f;

	void Reset() noexcept
	{
		active = false;
		timerSec = 0.0f;
	}
};

inline bool UpdateTightInterior( TpsInteriorState &st, float corridorHalfWidth, float ceilClear, float dtSec ) noexcept
{
	const float dt = ClampF( dtSec, 0.0f, 0.1f );
	// Require BOTH a real indoor ceiling AND narrow side walls so outdoor cliffs,
	// boulders, and trees under open sky never pump zoom/FOV (BUG-8).
	const bool tightNow = ( ceilClear < 120.0f ) && ( corridorHalfWidth < 80.0f );
	const bool openNow = ( ceilClear > 136.0f ) || ( corridorHalfWidth > 96.0f );

	if ( !st.active ) {
		if ( tightNow ) {
			st.timerSec += dt;
			if ( st.timerSec >= 0.12f ) {
				st.active = true;
				st.timerSec = 0.0f;
			}
		} else {
			st.timerSec = 0.0f;
		}
	} else {
		if ( openNow ) {
			st.timerSec += dt;
			if ( st.timerSec >= 0.25f ) {
				st.active = false;
				st.timerSec = 0.0f;
			}
		} else {
			st.timerSec = 0.0f;
		}
	}
	return st.active;
}

// Pure TPS camera exponential damping step + non-mutating lateral shoulder offset (BUG-8).
// Keeps persistent curLoc strictly centered on idealLoc so effHorzOffset never accumulates
// across frames at high FPS.
inline void StepCameraDampToward( float curLoc[3], const float idealLoc[3],
	float dampFactor, float scaledDtMs, float intervalMs ) noexcept
{
	if ( dampFactor >= 1.0f ) {
		curLoc[0] = idealLoc[0];
		curLoc[1] = idealLoc[1];
		curLoc[2] = idealLoc[2];
		return;
	}
	if ( dampFactor < 0.0f || intervalMs <= 0.0f ) {
		return;
	}
	const float keep = 1.0f - dampFactor;
	const float dtime = std::max( scaledDtMs, 0.0f ) / intervalMs;
	const float ratio = std::pow( keep, dtime );
	for ( int i = 0; i < 3; ++i ) {
		const float diff = idealLoc[i] - curLoc[i];
		curLoc[i] = idealLoc[i] - ratio * diff;
	}
}

inline void ComputeLateralOffsetPos( const float baseLoc[3], const float leftAxis[3],
	float horzOffset, float outViewOrg[3] ) noexcept
{
	outViewOrg[0] = baseLoc[0] + leftAxis[0] * horzOffset;
	outViewOrg[1] = baseLoc[1] + leftAxis[1] * horzOffset;
	outViewOrg[2] = baseLoc[2] + leftAxis[2] * horzOffset;
}

// Asymmetric wall collision filter: instant compression (0 clipping), smooth ease-out recovery (~0.45s).
struct TpsCollisionState {
	bool initialized = false;
	float curDist = 128.0f;
	bool wallCompressed = false;

	void Reset() noexcept
	{
		initialized = false;
		curDist = 128.0f;
		wallCompressed = false;
	}
};

inline float StepAsymmetricCollision( TpsCollisionState &col, float desiredDist,
	float traceHitDist, bool hitWall, float dtSec ) noexcept
{
	desiredDist = std::max( desiredDist, 0.0f );
	const float allowedDist = hitWall ? std::min( desiredDist, std::max( traceHitDist, 0.0f ) ) : desiredDist;

	if ( !col.initialized ) {
		col.curDist = allowedDist;
		col.initialized = true;
	} else if ( allowedDist <= col.curDist ) {
		// Instant inward compression so camera never clips through geometry.
		col.curDist = allowedDist;
	} else {
		// Smooth ease-out recovery (~0.45s to 95%, tau = 0.15s) to prevent pumping past trees/pillars.
		const float alpha = ExpBlendAlpha( dtSec, 0.15f );
		col.curDist += ( allowedDist - col.curDist ) * alpha;
		if ( col.curDist > allowedDist )
			col.curDist = allowedDist;
	}

	col.wallCompressed = hitWall && ( col.curDist < desiredDist - 2.0f );
	return col.curDist;
}

// Auto-alpha fade when wall compresses camera closer than 45 u.
inline float EvalAutoAlpha( float curDist, bool wallCompressed, bool enabled ) noexcept
{
	if ( !enabled || !wallCompressed || curDist >= 45.0f )
		return 1.0f;
	const float t = SmoothStep01( ( curDist - 16.0f ) / ( 45.0f - 16.0f ) );
	return 0.15f + 0.85f * t;
}

// Smooth FPS <-> TPS transition blend (~0.28s pose + FOV blend).
struct ViewModeBlendState {
	bool active = false;
	float elapsedSec = 0.0f;
	float durationSec = 0.28f;
	float fromOrg[3] = { 0.0f, 0.0f, 0.0f };
	float fromAng[3] = { 0.0f, 0.0f, 0.0f };
	float fromFov = 80.0f;

	void Reset() noexcept
	{
		active = false;
		elapsedSec = 0.0f;
	}

	void Start( const float org[3], const float ang[3], float fov, float durSec = 0.28f ) noexcept
	{
		for ( int i = 0; i < 3; ++i ) {
			fromOrg[i] = org[i];
			fromAng[i] = ang[i];
		}
		fromFov = fov;
		elapsedSec = 0.0f;
		durationSec = ClampF( durSec, 0.05f, 1.0f );
		active = true;
	}

	bool Eval( const float toOrg[3], const float toAng[3], float toFov, float dtSec,
		float outOrg[3], float outAng[3], float &outFov ) noexcept
	{
		if ( !active )
			return false;
		elapsedSec += ClampF( dtSec, 0.0f, 0.1f );
		if ( elapsedSec >= durationSec ) {
			active = false;
			return false;
		}
		const float s = SmoothStep01( elapsedSec / durationSec );
		for ( int i = 0; i < 3; ++i ) {
			outOrg[i] = fromOrg[i] + ( toOrg[i] - fromOrg[i] ) * s;
			outAng[i] = LerpAngleDeg( fromAng[i], toAng[i], s );
		}
		outFov = fromFov + ( toFov - fromFov ) * s;
		return true;
	}
};

// Advance TPS camera center-ray start to the depth plane of refPlanePoint along camFwd
// so walls/pillars behind the player's shoulder cannot hijack the crosshair aim trace.
inline void AdvanceCameraAimRayStart( const float camOrg[3], const float camFwd[3],
	const float refPlanePoint[3], float outStart[3] ) noexcept
{
	const float dx = refPlanePoint[0] - camOrg[0];
	const float dy = refPlanePoint[1] - camOrg[1];
	const float dz = refPlanePoint[2] - camOrg[2];
	const float proj = dx * camFwd[0] + dy * camFwd[1] + dz * camFwd[2];
	const float advance = ( proj > 0.0f ) ? proj : 0.0f;
	outStart[0] = camOrg[0] + camFwd[0] * advance;
	outStart[1] = camOrg[1] + camFwd[1] * advance;
	outStart[2] = camOrg[2] + camFwd[2] * advance;
}

// Compute parallax-free muzzle-to-crosshair direction for TPS Blaster OTS (2-6 m and beyond).
inline bool ComputeOtsAimDirection( const float camFwd[3], const float muzzleOrg[3],
	const float camHitPos[3], bool camHitValid, float minFwdDist, float maxAngleDeg,
	float outDir[3] ) noexcept
{
	if ( !camHitValid )
		return false;
	const float tx = camHitPos[0] - muzzleOrg[0];
	const float ty = camHitPos[1] - muzzleOrg[1];
	const float tz = camHitPos[2] - muzzleOrg[2];
	const float fwdDist = tx * camFwd[0] + ty * camFwd[1] + tz * camFwd[2];
	if ( fwdDist < minFwdDist )
		return false;
	const float len = std::sqrt( tx * tx + ty * ty + tz * tz );
	if ( len < 1e-4f )
		return false;
	const float invLen = 1.0f / len;
	const float dx = tx * invLen;
	const float dy = ty * invLen;
	const float dz = tz * invLen;
	const float cosAng = dx * camFwd[0] + dy * camFwd[1] + dz * camFwd[2];
	const float minCos = std::cos( ClampF( maxAngleDeg, 1.0f, 89.0f ) * kDegToRad );
	if ( cosAng < minCos )
		return false;
	outDir[0] = dx;
	outDir[1] = dy;
	outDir[2] = dz;
	return true;
}

// ============================================================================
// P5-7: Tactile FPS Camera & Weapon Inertia
// ============================================================================

inline constexpr float kDefaultViewmodelFov = 65.0f;

enum class FpsWeaponClass : int {
	LightPistol = 0,
	BlasterRifle = 1,
	Repeater = 2,
	Bowcaster = 3,
	HeavyEnergy = 4,
	Launcher = 5,
	Melee = 6
};

struct FpsRecoilSpec {
	float camPitchDeg = -0.8f;  // Negative = kick UP in Quake/DF3 Euler pitch
	float camYawDeg = 0.25f;    // Lateral kick magnitude
	float gunBackUnits = -1.6f; // Kickback along viewaxis[0] (negative = backward)
	float gunPitchDeg = -2.4f;  // Negative = muzzle rise UP
};

inline FpsRecoilSpec GetWeaponRecoilSpec( FpsWeaponClass cls, bool altFire ) noexcept
{
	FpsRecoilSpec r;
	switch ( cls ) {
	case FpsWeaponClass::LightPistol:
		r = { -0.75f, 0.22f, -1.4f, -2.2f };
		if ( altFire ) { r.camPitchDeg *= 1.6f; r.gunBackUnits *= 1.4f; r.gunPitchDeg *= 1.5f; }
		break;
	case FpsWeaponClass::BlasterRifle:
		r = { -0.90f, 0.32f, -1.8f, -2.6f };
		break;
	case FpsWeaponClass::Repeater:
		r = { -0.45f, 0.28f, -1.1f, -1.4f };
		if ( altFire ) { r = { -2.6f, 0.45f, -3.4f, -5.0f }; }
		break;
	case FpsWeaponClass::Bowcaster:
		r = { -1.80f, 0.35f, -2.8f, -4.0f };
		break;
	case FpsWeaponClass::HeavyEnergy:
		r = { -2.10f, 0.40f, -3.1f, -4.4f };
		break;
	case FpsWeaponClass::Launcher:
		r = { -3.50f, 0.50f, -4.0f, -5.8f };
		break;
	case FpsWeaponClass::Melee:
	default:
		r = { -0.35f, 0.15f, -0.6f, -1.0f };
		break;
	}
	return r;
}

struct FpsCamInput {
	float lookYawDeltaDeg = 0.0f;    // Frame-to-frame view yaw delta (+ = left)
	float lookPitchDeltaDeg = 0.0f;  // Frame-to-frame view pitch delta (+ = down)
	float xyspeed = 0.0f;            // Horizontal movement speed (u/s)
	float leftVel = 0.0f;            // Player velocity projected on viewaxis[1] (left)
	float bobfracsin = 0.0f;         // Engine bob sine [0..1]
	int bobcycle = 0;                // Engine bob step parity
	bool onGround = true;            // Grounded (not airborne)
	bool isSprinting = false;        // Shift sprint active
	bool isZoomed = false;           // Binocs / disruptor ADS zoom active
	bool isFiring = false;           // Currently firing or within fire-hold window
	bool swayDisabled = false;       // ui_disableWeaponSway != 0
	float bobPitchCvar = 0.002f;     // Respect cg_bobpitch == 0 in smoke/user configs
	float bobRollCvar = 0.002f;      // Respect cg_bobroll == 0 in smoke/user configs
	float bobUpCvar = 0.005f;        // Respect cg_bobup == 0 in smoke/user configs
	float runRollCvar = 0.005f;      // Respect cg_runroll == 0 in smoke/user configs
};

struct FpsCamOutput {
	float pitchDelta = 0.0f;
	float yawDelta = 0.0f;
	float rollDelta = 0.0f;
	float viewOrgZDelta = 0.0f;
	float fovDelta = 0.0f;
};

struct FpsWeaponOutput {
	float pitchDelta = 0.0f;
	float yawDelta = 0.0f;
	float rollDelta = 0.0f;
	float fwdOffset = 0.0f;   // Along viewaxis[0]
	float leftOffset = 0.0f;  // Along viewaxis[1]
	float upOffset = 0.0f;    // Along viewaxis[2]
};

struct FpsCamState {
	bool initialized = false;
	Spring1D swayYaw;
	Spring1D swayPitch;
	Spring1D swayLeft;
	Spring1D swayUp;
	Spring1D recoilCamPitch;
	Spring1D recoilCamYaw;
	Spring1D recoilGunBack;
	Spring1D recoilGunPitch;
	Spring1D recoilGunRoll;
	Spring1D landCamDip;
	Spring1D landGunDip;
	float strafeRoll = 0.0f;
	float sprintFov = 0.0f;
	float sprintTuck = 0.0f;
	float fireHoldSec = 0.0f;
	float walkPhase = 0.0f;
	float walkAmp = 0.0f;
	float idlePhase = 0.0f;

	void Reset() noexcept
	{
		initialized = false;
		swayYaw.Reset();
		swayPitch.Reset();
		swayLeft.Reset();
		swayUp.Reset();
		recoilCamPitch.Reset();
		recoilCamYaw.Reset();
		recoilGunBack.Reset();
		recoilGunPitch.Reset();
		recoilGunRoll.Reset();
		landCamDip.Reset();
		landGunDip.Reset();
		strafeRoll = 0.0f;
		sprintFov = 0.0f;
		sprintTuck = 0.0f;
		fireHoldSec = 0.0f;
		walkPhase = 0.0f;
		walkAmp = 0.0f;
		idlePhase = 0.0f;
	}
};

inline void TriggerFpsRecoil( FpsCamState &st, FpsWeaponClass cls, bool altFire, float yawSign ) noexcept
{
	const FpsRecoilSpec spec = GetWeaponRecoilSpec( cls, altFire );
	// omega = 24 rad/s -> peak at ~42 ms, ~90% settled by 180-220 ms.
	constexpr float kRecoilOmega = 24.0f;
	st.recoilCamPitch.ImpulsePeak( spec.camPitchDeg, kRecoilOmega );
	st.recoilCamYaw.ImpulsePeak( spec.camYawDeg * ClampF( yawSign, -1.0f, 1.0f ), kRecoilOmega );
	st.recoilGunBack.ImpulsePeak( spec.gunBackUnits, kRecoilOmega );
	st.recoilGunPitch.ImpulsePeak( spec.gunPitchDeg, kRecoilOmega );
	// ENG-60: 3-axis roll snap matching yaw kick sign for crisp boomer-shooter punch.
	const float rollKick = ClampF( ( -spec.gunBackUnits * 0.65f ) * ClampF( yawSign, -1.0f, 1.0f ), -3.2f, 3.2f );
	st.recoilGunRoll.ImpulsePeak( rollKick, kRecoilOmega );
	st.fireHoldSec = 0.30f;
}

inline void TriggerFpsLegacyKick( FpsCamState &st, float pitchDeg, float yawDeg ) noexcept
{
	constexpr float kKickOmega = 20.0f;
	st.recoilCamPitch.ImpulsePeak( ClampF( pitchDeg * 0.45f, -8.0f, 8.0f ), kKickOmega );
	st.recoilCamYaw.ImpulsePeak( ClampF( yawDeg * 0.45f, -4.0f, 4.0f ), kKickOmega );
	st.recoilGunBack.ImpulsePeak( -3.2f, kKickOmega );
	st.recoilGunPitch.ImpulsePeak( ClampF( pitchDeg * 0.55f, -9.0f, 9.0f ), kKickOmega );
	st.fireHoldSec = 0.35f;
}

inline void TriggerFpsLanding( FpsCamState &st, float landChange ) noexcept
{
	if ( landChange >= -0.1f )
		return;
	constexpr float kLandOmega = 18.0f;
	st.landCamDip.ImpulsePeak( ClampF( landChange * 0.55f, -14.0f, -3.0f ), kLandOmega );
	st.landGunDip.ImpulsePeak( ClampF( landChange * 0.14f, -3.5f, -0.8f ), kLandOmega );
}

inline void StepFpsRig( FpsCamState &st, const FpsCamInput &in, float dtSec,
	FpsCamOutput &camOut, FpsWeaponOutput &weapOut ) noexcept
{
	const float dt = ClampF( dtSec, 0.0f, 0.1f );
	st.initialized = true;

	if ( in.isFiring ) {
		st.fireHoldSec = 0.30f;
	} else if ( st.fireHoldSec > 0.0f ) {
		st.fireHoldSec = std::max( 0.0f, st.fireHoldSec - dt );
	}

	// 1. Critically damped recoil & landing springs.
	st.recoilCamPitch.Step( 0.0f, 24.0f, dt );
	st.recoilCamYaw.Step( 0.0f, 24.0f, dt );
	st.recoilGunBack.Step( 0.0f, 24.0f, dt );
	st.recoilGunPitch.Step( 0.0f, 24.0f, dt );
	st.recoilGunRoll.Step( 0.0f, 24.0f, dt );
	st.landCamDip.Step( 0.0f, 18.0f, dt );
	st.landGunDip.Step( 0.0f, 18.0f, dt );

	// 2. Smooth strafe roll: +/-0.6-0.9 deg, 1 - exp(-10 * dt), respects cg_runroll == 0.
	const float rollScale = ( in.runRollCvar > 0.0f ) ? ClampF( in.runRollCvar / 0.005f, 0.0f, 2.0f ) : 0.0f;
	const float strafeTarget = ClampF( ( -in.leftVel / 250.0f ) * 0.78f * rollScale, -0.9f, 0.9f );
	st.strafeRoll += ( strafeTarget - st.strafeRoll ) * ExpBlendAlpha( dt, 0.10f );

	// 3. Soft camera horizon bob (3x gentler than legacy; real xyspeed, no 200 floor, no 3x crouch spike).
	const float bobPitchCam = in.bobfracsin * in.bobPitchCvar * in.xyspeed * 0.33f;
	float bobRollCam = in.bobfracsin * in.bobRollCvar * in.xyspeed * 0.33f;
	if ( in.bobcycle & 1 )
		bobRollCam = -bobRollCam;
	const float bobUpCam = ClampF( in.bobfracsin * in.xyspeed * in.bobUpCvar * 0.5f, 0.0f, 3.0f );

	// 4. Sprint FOV kick (+4 deg) & diagonal tactical weapon tuck (instant snap raise on fire).
	const float fovTarget = ( in.isSprinting && !in.isZoomed ) ? 4.0f : 0.0f;
	st.sprintFov += ( fovTarget - st.sprintFov ) * ExpBlendAlpha( dt, 0.14f );

	const float tuckTarget = ( in.isSprinting && !in.isZoomed && st.fireHoldSec <= 0.0f ) ? 1.0f : 0.0f;
	const float tuckTau = ( tuckTarget < st.sprintTuck ) ? 0.035f : 0.095f;
	st.sprintTuck += ( tuckTarget - st.sprintTuck ) * ExpBlendAlpha( dt, tuckTau );

	// 5. Mouse-look & strafe spring weapon sway (clamped +/-2.5 deg, +/-1.2 u; -60% when ADS/zoomed).
	const float invDt = ( dt > 1e-4f ) ? ( 1.0f / dt ) : 0.0f;
	const float yawRate = ClampF( in.lookYawDeltaDeg * invDt, -360.0f, 360.0f );
	const float pitchRate = ClampF( in.lookPitchDeltaDeg * invDt, -360.0f, 360.0f );
	const float adsScale = in.isZoomed ? 0.40f : 1.0f;
	const float swayEnable = in.swayDisabled ? 0.0f : adsScale;

	const float swayYawTarget = ClampF( -yawRate * 0.011f, -2.5f, 2.5f ) * swayEnable;
	const float swayPitchTarget = ClampF( -pitchRate * 0.011f, -2.5f, 2.5f ) * swayEnable;
	const float swayLeftTarget = ClampF( -yawRate * 0.0045f - ( in.leftVel / 250.0f ) * 0.45f, -1.2f, 1.2f ) * swayEnable;
	const float swayUpTarget = ClampF( pitchRate * 0.0045f, -1.2f, 1.2f ) * swayEnable;

	st.swayYaw.Step( swayYawTarget, 14.0f, dt );
	st.swayPitch.Step( swayPitchTarget, 14.0f, dt );
	st.swayLeft.Step( swayLeftTarget, 14.0f, dt );
	st.swayUp.Step( swayUpTarget, 14.0f, dt );

	// 6. Tactical figure-8 weapon walk bob (proportional to real xyspeed; respects zeroed bob cvars).
	const bool bobEnabled = ( in.bobUpCvar > 0.0f || in.bobPitchCvar > 0.0f || in.bobRollCvar > 0.0f );
	const float speedNorm = ( in.onGround && bobEnabled && !in.swayDisabled )
		? ClampF( in.xyspeed / 250.0f, 0.0f, 1.35f )
		: 0.0f;
	st.walkAmp += ( speedNorm - st.walkAmp ) * ExpBlendAlpha( dt, 0.08f );
	if ( st.walkAmp > 0.001f ) {
		const float freqRad = ( in.isSprinting ? 10.5f : 7.8f ) * ClampF( 0.6f + 0.4f * st.walkAmp, 0.6f, 1.35f );
		st.walkPhase = std::fmod( st.walkPhase + dt * freqRad, 2.0f * kPi );
	}
	st.idlePhase = std::fmod( st.idlePhase + dt * 2.1f, 2.0f * kPi );

	const float weapBobScale = ( in.isZoomed ? 0.35f : 1.0f ) * st.walkAmp;
	const float fig8Left = std::sin( st.walkPhase ) * 0.55f * weapBobScale;
	const float fig8Up = -std::fabs( std::cos( st.walkPhase ) ) * 0.42f * weapBobScale;
	const float fig8Roll = std::sin( st.walkPhase ) * 0.85f * weapBobScale;
	const float fig8Yaw = std::sin( st.walkPhase ) * 0.55f * weapBobScale;
	const float fig8Pitch = std::cos( 2.0f * st.walkPhase ) * 0.35f * weapBobScale;

	const float idleScale = ( bobEnabled && !in.swayDisabled ) ? ( in.isZoomed ? 0.25f : 1.0f ) : 0.0f;
	const float idlePitch = std::sin( st.idlePhase ) * 0.14f * idleScale;
	const float idleYaw = std::cos( st.idlePhase * 0.7f ) * 0.10f * idleScale;

	// Assemble camera output.
	camOut.pitchDelta = st.recoilCamPitch.pos + bobPitchCam + ( -st.landCamDip.pos * 0.12f );
	camOut.yawDelta = st.recoilCamYaw.pos;
	camOut.rollDelta = st.strafeRoll + bobRollCam;
	camOut.viewOrgZDelta = st.landCamDip.pos + bobUpCam;
	camOut.fovDelta = st.sprintFov;

	// Assemble weapon output (clamped sway + figure-8 + sprint tuck + recoil + landing dip).
	const float t = st.sprintTuck;
	// Note: Quake pitch > 0 tilts barrel DOWN; yaw > 0 swings barrel LEFT across chest.
	weapOut.pitchDelta = ClampF( st.swayPitch.pos, -2.5f, 2.5f ) + fig8Pitch + idlePitch
		+ st.recoilGunPitch.pos + ( 12.0f * t ) + ( -st.landGunDip.pos * 0.6f );
	weapOut.yawDelta = ClampF( st.swayYaw.pos, -2.5f, 2.5f ) + fig8Yaw + idleYaw + ( 18.0f * t );
	weapOut.rollDelta = fig8Roll + st.recoilGunRoll.pos + ( st.strafeRoll * 1.4f ) + ( -10.0f * t );
	weapOut.fwdOffset = st.recoilGunBack.pos + ( -1.0f * t );
	weapOut.leftOffset = ClampF( st.swayLeft.pos, -1.2f, 1.2f ) + fig8Left + ( 1.4f * t );
	weapOut.upOffset = ClampF( st.swayUp.pos, -1.2f, 1.2f ) + fig8Up + st.landGunDip.pos + ( -1.8f * t );
}

// ============================================================================
// ENG-60: Client-Side Visual Micro-Hitstop & Impact Punch (zero pmove/server impact)
// ============================================================================

struct HitstopState {
	float remainingSec = 0.0f;
	float totalSec = 0.0f;
	float cooldownSec = 0.0f;
	float punchDeg = 0.0f;
	float rollSign = 1.0f;

	void Reset() noexcept
	{
		remainingSec = 0.0f;
		totalSec = 0.0f;
		cooldownSec = 0.0f;
		punchDeg = 0.0f;
	}

	bool Trigger( float durationMs, float impactPunchDeg ) noexcept
	{
		if ( durationMs <= 0.5f || cooldownSec > 0.0f )
			return false;
		const float dur = ClampF( durationMs * 0.001f, 0.012f, 0.055f );
		remainingSec = dur;
		totalSec = dur;
		cooldownSec = 0.18f; // prevent rapid multi-hit stutter
		punchDeg = ClampF( impactPunchDeg, 0.0f, 2.2f );
		rollSign = -rollSign;
		return true;
	}

	// Advances hitstop timer; returns true while micro-freeze is active and outputs
	// visual time-damp scale (0.12 during freeze -> 1.0 normal) and micro-kick angles.
	bool Step( float dtSec, float &outVisDtScale, float &outPitchKick, float &outRollKick ) noexcept
	{
		const float dt = ClampF( dtSec, 0.0f, 0.1f );
		if ( cooldownSec > 0.0f ) {
			cooldownSec = std::max( 0.0f, cooldownSec - dt );
		}
		if ( remainingSec <= 0.0f ) {
			outVisDtScale = 1.0f;
			outPitchKick = 0.0f;
			outRollKick = 0.0f;
			return false;
		}
		const float frac = ( totalSec > 1e-4f ) ? ClampF( remainingSec / totalSec, 0.0f, 1.0f ) : 0.0f;
		const float env = std::sin( frac * ( kPi * 0.5f ) );
		outVisDtScale = 0.12f;
		outPitchKick = -punchDeg * 0.55f * env;
		outRollKick = punchDeg * 0.85f * rollSign * env;
		remainingSec = std::max( 0.0f, remainingSec - dt );
		return true;
	}
};

} // namespace df3_gcam

#endif // DF3_CG_GAMEPLAY_CAM_H
