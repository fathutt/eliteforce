/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_CGAME_CG_FIRSTPERSON_BODY_H
#define HZ_CGAME_CG_FIRSTPERSON_BODY_H

// ANIM-04: Hybrid Full Body Awareness (visible legs/torso + full shadow + Zero-G wall/ceiling
// orientation) and 1st-person left-hand procedural interaction gesture controller (drives the
// native 2-bone ACT-01 Arm IK on the player's own skeleton so sleeves/gloves match the uniform).

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace hz_fba
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

inline float WrapAngle180(float deg)
{
	float a = std::fmod(deg + 180.0f, 360.0f);
	if (a < 0.0f)
		a += 360.0f;
	return a - 180.0f;
}

inline float SmoothStep01(float t)
{
	const float u = std::clamp(t, 0.0f, 1.0f);
	return u * u * (3.0f - 2.0f * u);
}

inline void NormalizeVec3(float v[3], const float fallback[3])
{
	const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
	if (std::isfinite(len) && len > 1e-5f)
	{
		const float inv = 1.0f / len;
		v[0] *= inv;
		v[1] *= inv;
		v[2] *= inv;
	}
	else
	{
		v[0] = fallback[0];
		v[1] = fallback[1];
		v[2] = fallback[2];
	}
}

inline void CrossVec3(const float a[3], const float b[3], float out[3])
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

// ============================================================================
// 1. Hybrid Full Body Awareness (legs + pelvis + torso, Zero-G mag-walk aware)
// ============================================================================

struct FirstPersonBodyInput
{
	bool enabled = true;
	bool inCutscene = false;
	bool inThirdPerson = false;
	bool alive = true;
	bool magLocked = false;
	bool sliding = false;
	bool crouched = false;
	bool swimming = false;
	bool onLadder = false;
	float slideFrac = 0.0f;
	float playerOrigin[3] = { 0.0f, 0.0f, 0.0f };
	float velocity[3] = { 0.0f, 0.0f, 0.0f };
	float viewPitchDeg = 0.0f; // positive = looking down in Quake/EF2 convention
	float viewYawDeg = 0.0f;
	float viewForward[3] = { 1.0f, 0.0f, 0.0f };
	float magNormal[3] = { 0.0f, 0.0f, 1.0f };
};

struct FirstPersonBodyPose
{
	bool active = false;
	float bodyYawDeg = 0.0f;
	float torsoTwistDeg = 0.0f;
	float backOffsetUnits = 0.0f;
	float slidePitchOffsetDeg = 0.0f;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	// Unshifted world-space shadow/mirror pose (no 1st-person pullback or fake slide recline).
	float shadowOrigin[3] = { 0.0f, 0.0f, 0.0f };
	float shadowAngles[3] = { 0.0f, 0.0f, 0.0f };
	float shadowAxis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
};

class FirstPersonBodyController
{
public:
	static constexpr float kTurnThresholdDeg = 52.0f;
	static constexpr float kMoveSpeedThreshold = 12.0f;
	static constexpr float kBackOffsetLevel = 10.5f;
	static constexpr float kBackOffsetLookDown = 4.5f;
	static constexpr float kBackOffsetCrouchLevel = 8.5f;
	static constexpr float kBackOffsetCrouchLookDown = 7.2f;

	void Reset()
	{
		initialized_ = false;
		bodyYawDeg_ = 0.0f;
		turningInPlace_ = false;
	}

	FirstPersonBodyPose Update(const FirstPersonBodyInput& in, float dtSec)
	{
		FirstPersonBodyPose out{};
		if (!in.enabled || in.inCutscene || in.inThirdPerson || !in.alive || in.swimming || in.onLadder)
		{
			initialized_ = false;
			turningInPlace_ = false;
			return out;
		}

		const float dt = std::clamp(std::isfinite(dtSec) ? dtSec : 0.0f, 0.0f, 0.1f);
		if (!initialized_)
		{
			initialized_ = true;
			bodyYawDeg_ = WrapAngle180(in.viewYawDeg);
			turningInPlace_ = false;
		}

		// Surface normal: world +Z normally, arbitrary magNormal when wall/ceiling walking (ZEROG-02).
		float up[3] = { 0.0f, 0.0f, 1.0f };
		if (in.magLocked)
		{
			up[0] = in.magNormal[0];
			up[1] = in.magNormal[1];
			up[2] = in.magNormal[2];
			const float defUp[3] = { 0.0f, 0.0f, 1.0f };
			NormalizeVec3(up, defUp);
		}

		// Tangential velocity along surface plane determines moving vs standing turn-in-place.
		const float vn = in.velocity[0] * up[0] + in.velocity[1] * up[1] + in.velocity[2] * up[2];
		const float vt[3] = {
			in.velocity[0] - up[0] * vn,
			in.velocity[1] - up[1] * vn,
			in.velocity[2] - up[2] * vn
		};
		const float horizSpeed = std::sqrt(vt[0] * vt[0] + vt[1] * vt[1] + vt[2] * vt[2]);

		const float yawDelta = WrapAngle180(in.viewYawDeg - bodyYawDeg_);
		if (horizSpeed > kMoveSpeedThreshold)
		{
			turningInPlace_ = false;
			const float alpha = 1.0f - std::exp(-12.0f * dt);
			bodyYawDeg_ = WrapAngle180(bodyYawDeg_ + yawDelta * alpha);
		}
		else
		{
			if (std::fabs(yawDelta) > kTurnThresholdDeg)
				turningInPlace_ = true;
			if (turningInPlace_)
			{
				const float alpha = 1.0f - std::exp(-7.5f * dt);
				bodyYawDeg_ = WrapAngle180(bodyYawDeg_ + yawDelta * alpha);
				if (std::fabs(WrapAngle180(in.viewYawDeg - bodyYawDeg_)) < 3.0f)
					turningInPlace_ = false;
			}
		}

		// Dynamic backward pull keeps collar/chest clear at eye level while letting legs/boots
		// read naturally when looking down. Crouching slightly trims level pullback while holding
		// chest clear on pitch-down; tactical slide shifts body forward & reclines torso.
		const float lookDownFrac = SmoothStep01((in.viewPitchDeg - 15.0f) / 45.0f);
		const float levelOffset = in.crouched ? kBackOffsetCrouchLevel : kBackOffsetLevel;
		const float lookDownOffset = in.crouched ? kBackOffsetCrouchLookDown : kBackOffsetLookDown;
		float backOffset = levelOffset + (lookDownOffset - levelOffset) * lookDownFrac;
		const float rawSlide = std::isfinite(in.slideFrac) && in.slideFrac > 0.0f
			? in.slideFrac
			: (in.sliding ? 1.0f : 0.0f);
		const float slideBlend = SmoothStep01(rawSlide);
		if (slideBlend > 1e-4f)
		{
			const float slideBack = 1.5f + (-2.0f - 1.5f) * lookDownFrac;
			backOffset = backOffset + (slideBack - backOffset) * slideBlend;
		}

		// Build orthonormal body basis aligned to surface normal (supports 180-deg ceiling walk).
		float fwd[3] = {};
		if (in.magLocked && up[2] < 0.995f)
		{
			// Project camera forward onto the magnetic surface plane; fall back when looking along normal.
			const float fn = in.viewForward[0] * up[0] + in.viewForward[1] * up[1] + in.viewForward[2] * up[2];
			fwd[0] = in.viewForward[0] - up[0] * fn;
			fwd[1] = in.viewForward[1] - up[1] * fn;
			fwd[2] = in.viewForward[2] - up[2] * fn;
			const float fLen = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
			if (fLen < 1e-3f)
			{
				const float ref[3] = { (std::fabs(up[0]) < 0.9f) ? 1.0f : 0.0f,
									   (std::fabs(up[0]) < 0.9f) ? 0.0f : 1.0f,
									   0.0f };
				CrossVec3(up, ref, fwd);
			}
			const float defFwd[3] = { 1.0f, 0.0f, 0.0f };
			NormalizeVec3(fwd, defFwd);
		}
		else
		{
			const float rad = bodyYawDeg_ * kDegToRad;
			fwd[0] = std::cos(rad);
			fwd[1] = std::sin(rad);
			fwd[2] = 0.0f;
		}

		// Quake/EF2 convention: axis[0]=forward, axis[1]=left, axis[2]=up.
		float left[3] = {};
		CrossVec3(up, fwd, left);
		const float defLeft[3] = { 0.0f, 1.0f, 0.0f };
		NormalizeVec3(left, defLeft);
		CrossVec3(left, up, fwd);
		const float defFwd[3] = { 1.0f, 0.0f, 0.0f };
		NormalizeVec3(fwd, defFwd);

		out.active = true;
		out.bodyYawDeg = bodyYawDeg_;
		out.torsoTwistDeg = std::clamp(WrapAngle180(in.viewYawDeg - bodyYawDeg_), -kTurnThresholdDeg, kTurnThresholdDeg);
		out.backOffsetUnits = backOffset;
		out.slidePitchOffsetDeg = -28.0f * slideBlend;
		out.shadowAngles[0] = 0.0f;
		out.shadowAngles[1] = bodyYawDeg_;
		out.shadowAngles[2] = 0.0f;
		for (int i = 0; i < 3; ++i)
		{
			out.shadowOrigin[i] = in.playerOrigin[i];
			out.shadowAxis[0][i] = fwd[i];
			out.shadowAxis[1][i] = left[i];
			out.shadowAxis[2][i] = up[i];
			out.origin[i] = in.playerOrigin[i] - fwd[i] * backOffset;
		}

		// Recline upper body during tactical slide so outstretched legs/boots enter lower frame.
		if (slideBlend > 1e-4f)
		{
			const float tiltRad = out.slidePitchOffsetDeg * kDegToRad;
			const float ct = std::cos(tiltRad);
			const float st = std::sin(tiltRad);
			float newFwd[3] = {};
			float newUp[3] = {};
			for (int i = 0; i < 3; ++i)
			{
				newFwd[i] = fwd[i] * ct - up[i] * st;
				newUp[i] = fwd[i] * st + up[i] * ct;
			}
			const float defUp[3] = { 0.0f, 0.0f, 1.0f };
			NormalizeVec3(newFwd, defFwd);
			NormalizeVec3(newUp, defUp);
			for (int i = 0; i < 3; ++i)
			{
				fwd[i] = newFwd[i];
				up[i] = newUp[i];
			}
		}

		for (int i = 0; i < 3; ++i)
		{
			out.axis[0][i] = fwd[i];
			out.axis[1][i] = left[i];
			out.axis[2][i] = up[i];
		}
		return out;
	}

private:
	bool initialized_ = false;
	float bodyYawDeg_ = 0.0f;
	bool turningInPlace_ = false;
};

// ============================================================================
// 2. First-Person Hand Interaction Gesture Controller (LCARS / doors / pickups)
// ============================================================================

enum class FirstPersonInteractKind : int
{
	None = 0,
	PanelTap = 1,   // LCARS consoles, doors, turbolift, EPS panels, health/energy stations
	GrabPickup = 2, // Items, pattern enhancers, supplies
	RepairHold = 3, // Hull breach / console repair & hack
	PushLever = 4,  // Heavy switches, Borg alcoves, breach seals
};

inline FirstPersonInteractKind ClassifyInteractFromFocus(int focusInteractKind)
{
	// Matches hz_sim::FocusInteractKind values (1..15).
	switch (focusInteractKind)
	{
	case 2:  // SquadHackRepair
	case 3:  // SquadSealBreach
	case 11: // TricorderRepair
	case 12: // TricorderHack
	case 14: // PhaserWeld
		return FirstPersonInteractKind::RepairHold;
	case 6:  // SquadBreachDoor
	case 13: // PhaserCut
		return FirstPersonInteractKind::PushLever;
	case 7:  // SquadPlaceEnhancer
	case 1:  // SquadRevive
		return FirstPersonInteractKind::GrabPickup;
	case 8:  // Use
	case 9:  // Talk
	case 10: // TricorderScan
	default:
		return FirstPersonInteractKind::PanelTap;
	}
}

struct FirstPersonInteractPose
{
	bool active = false;
	FirstPersonInteractKind kind = FirstPersonInteractKind::None;
	float blend = 0.0f;             // 0..1 overall reach weight
	float handTargetWorld[3] = { 0.0f, 0.0f, 0.0f };
	float handNormalWorld[3] = { -1.0f, 0.0f, 0.0f };
	float lcarsTapRateHz = 0.0f;
	float viewmodelDipRight = 0.0f; // +right offset to clear room for left hand
	float viewmodelDipDown = 0.0f;  // +down offset
	float viewmodelRollDeg = 0.0f;
	float cameraNodPitchDeg = 0.0f; // subtle tactile nod at contact apex
};

class FirstPersonInteractController
{
public:
	void Reset()
	{
		active_ = false;
		elapsedSec_ = 0.0f;
		durationSec_ = 0.44f;
		kind_ = FirstPersonInteractKind::None;
		hasWorldTarget_ = false;
		lastSeq_ = 0;
	}

	void Trigger(FirstPersonInteractKind kind, bool hasWorldTarget, const float worldTarget[3])
	{
		if (kind == FirstPersonInteractKind::None)
			kind = FirstPersonInteractKind::PanelTap;
		active_ = true;
		elapsedSec_ = 0.0f;
		kind_ = kind;
		hasWorldTarget_ = hasWorldTarget && worldTarget != nullptr;
		if (hasWorldTarget_)
		{
			worldTarget_[0] = worldTarget[0];
			worldTarget_[1] = worldTarget[1];
			worldTarget_[2] = worldTarget[2];
		}
		switch (kind)
		{
		case FirstPersonInteractKind::RepairHold: durationSec_ = 0.58f; break;
		case FirstPersonInteractKind::PushLever:  durationSec_ = 0.48f; break;
		case FirstPersonInteractKind::GrabPickup: durationSec_ = 0.46f; break;
		case FirstPersonInteractKind::PanelTap:
		default:                                  durationSec_ = 0.42f; break;
		}
	}

	void ObserveServerInteract(int seq, int focusInteractKind, bool hasTargetPos, const float targetPos[3])
	{
		if (seq <= 0)
		{
			lastSeq_ = 0;
			return;
		}
		if (seq != lastSeq_)
		{
			lastSeq_ = seq;
			Trigger(ClassifyInteractFromFocus(focusInteractKind), hasTargetPos, targetPos);
		}
	}

	FirstPersonInteractPose Step(float dtSec,
								 bool enabled,
								 const float eyePos[3],
								 const float viewAxis[3][3])
	{
		FirstPersonInteractPose out{};
		if (!enabled || !active_)
		{
			if (!enabled)
				active_ = false;
			return out;
		}

		const float dt = std::clamp(std::isfinite(dtSec) ? dtSec : 0.0f, 0.0f, 0.1f);
		elapsedSec_ += dt;
		if (elapsedSec_ >= durationSec_)
		{
			active_ = false;
			return out;
		}

		const float u = std::clamp(elapsedSec_ / std::max(0.05f, durationSec_), 0.0f, 1.0f);
		// Reach out smoothly (0..0.35), press/contact dwell (0.35..0.68), return smoothly (0.68..1.0).
		float blend = 1.0f;
		if (u < 0.35f)
			blend = SmoothStep01(u / 0.35f);
		else if (u > 0.68f)
			blend = 1.0f - SmoothStep01((u - 0.68f) / 0.32f);

		// Tactile contact pulse peaking near u = 0.50.
		const float contactPhase = std::clamp((u - 0.32f) / 0.36f, 0.0f, 1.0f);
		const float pressPulse = std::sin(contactPhase * kPi);

		// viewAxis convention: [0]=forward, [1]=left, [2]=up.
		const float fwd[3]  = { viewAxis[0][0], viewAxis[0][1], viewAxis[0][2] };
		const float left[3] = { viewAxis[1][0], viewAxis[1][1], viewAxis[1][2] };
		const float up[3]   = { viewAxis[2][0], viewAxis[2][1], viewAxis[2][2] };

		// Compute ideal reach point in front of camera (biased slightly left for left hand).
		float reachFwd = 22.0f + 14.0f * blend + 2.4f * pressPulse;
		float reachLeft = 10.0f - 5.5f * blend;
		float reachUp = -10.0f + 4.5f * blend;
		if (kind_ == FirstPersonInteractKind::GrabPickup)
		{
			reachUp = -12.0f + 3.0f * blend - 2.5f * pressPulse;
		}
		else if (kind_ == FirstPersonInteractKind::PushLever)
		{
			reachFwd += 2.5f * pressPulse;
			reachUp -= 3.5f * pressPulse;
		}

		float defaultTarget[3] = {
			eyePos[0] + fwd[0] * reachFwd + left[0] * reachLeft + up[0] * reachUp,
			eyePos[1] + fwd[1] * reachFwd + left[1] * reachLeft + up[1] * reachUp,
			eyePos[2] + fwd[2] * reachFwd + left[2] * reachLeft + up[2] * reachUp
		};

		// Blend toward real world interactable when it lies comfortably within arm reach in front.
		float target[3] = { defaultTarget[0], defaultTarget[1], defaultTarget[2] };
		if (hasWorldTarget_)
		{
			const float dx = worldTarget_[0] - eyePos[0];
			const float dy = worldTarget_[1] - eyePos[1];
			const float dz = worldTarget_[2] - eyePos[2];
			const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
			const float fwdDot = (dist > 1e-3f) ? ((dx * fwd[0] + dy * fwd[1] + dz * fwd[2]) / dist) : 0.0f;
			if (dist >= 12.0f && dist <= 78.0f && fwdDot > 0.55f)
			{
				// Clamp world target distance to arm length (~40u) so IK never hyper-extends.
				const float clampedDist = std::min(dist, 40.0f);
				const float scale = clampedDist / dist;
				const float realPt[3] = {
					eyePos[0] + dx * scale - fwd[0] * (2.0f * (1.0f - pressPulse)),
					eyePos[1] + dy * scale - fwd[1] * (2.0f * (1.0f - pressPulse)),
					eyePos[2] + dz * scale - fwd[2] * (2.0f * (1.0f - pressPulse))
				};
				const float w = 0.75f * blend;
				for (int i = 0; i < 3; ++i)
					target[i] = defaultTarget[i] * (1.0f - w) + realPt[i] * w;
			}
		}

		out.active = true;
		out.kind = kind_;
		out.blend = blend;
		for (int i = 0; i < 3; ++i)
		{
			out.handTargetWorld[i] = target[i];
			out.handNormalWorld[i] = -fwd[i];
		}
		out.lcarsTapRateHz = (kind_ == FirstPersonInteractKind::PanelTap || kind_ == FirstPersonInteractKind::RepairHold)
			? 3.8f : 0.0f;
		out.viewmodelDipRight = 2.6f * blend;
		out.viewmodelDipDown = 4.2f * blend;
		out.viewmodelRollDeg = -8.5f * blend;
		out.cameraNodPitchDeg = ((kind_ == FirstPersonInteractKind::PushLever) ? 0.85f : 0.45f) * pressPulse;
		return out;
	}

	bool IsActive() const { return active_; }

private:
	bool active_ = false;
	float elapsedSec_ = 0.0f;
	float durationSec_ = 0.44f;
	FirstPersonInteractKind kind_ = FirstPersonInteractKind::None;
	bool hasWorldTarget_ = false;
	float worldTarget_[3] = { 0.0f, 0.0f, 0.0f };
	int lastSeq_ = 0;
};

} // namespace hz_fba

#endif // HZ_CGAME_CG_FIRSTPERSON_BODY_H
