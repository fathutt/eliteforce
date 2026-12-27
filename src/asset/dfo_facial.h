/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFO_FACIAL_H
#define DF3_ASSET_DFO_FACIAL_H

// Additive/masked facial animation layer over .dfo 2.0 skeletons (MDL-1).
//
// Targets the 37 FaceRoot bones defined in MDL-15 (df3_humanoid) and degrades
// gracefully to Jaw / face on legacy skeletons without a full facial rig.
// Strictly client-side cosmetic evaluation (never serialized into savegames).
// Never overwrites Eye_L / Eye_R so procedural gaze overrides remain intact.

#include "dfo_anim.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <vector>

namespace dfo_anim
{

enum class FacialEmotion : uint8_t
{
	Neutral = 0,
	Angry = 1,
	Focused = 2,
	Surprised = 3,
	Pain = 4,
	Smile = 5,
	Dead = 6,
	Sad = 7,
	Fear = 8,
	Disgust = 9,
	Count = 10
};

// Parse script SET_EMOTION string names (case-insensitive) into FacialEmotion (P5-3).
inline FacialEmotion ParseFacialEmotionName(const char* name)
{
	if (!name || !name[0])
		return FacialEmotion::Neutral;
	auto ieq = [](const char* a, const char* b) -> bool {
		while (*a && *b)
		{
			if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b)))
				return false;
			++a;
			++b;
		}
		return *a == '\0' && *b == '\0';
	};
	if (ieq(name, "angry") || ieq(name, "frown") || ieq(name, "mad"))
		return FacialEmotion::Angry;
	if (ieq(name, "focused") || ieq(name, "alert") || ieq(name, "determined"))
		return FacialEmotion::Focused;
	if (ieq(name, "surprised") || ieq(name, "shock") || ieq(name, "shocked"))
		return FacialEmotion::Surprised;
	if (ieq(name, "pain") || ieq(name, "wince") || ieq(name, "hurt"))
		return FacialEmotion::Pain;
	if (ieq(name, "smile") || ieq(name, "happy") || ieq(name, "amused"))
		return FacialEmotion::Smile;
	if (ieq(name, "dead"))
		return FacialEmotion::Dead;
	if (ieq(name, "sad") || ieq(name, "sorrow") || ieq(name, "grief"))
		return FacialEmotion::Sad;
	if (ieq(name, "fear") || ieq(name, "afraid") || ieq(name, "scared"))
		return FacialEmotion::Fear;
	if (ieq(name, "disgust") || ieq(name, "disgusted") || ieq(name, "sneer"))
		return FacialEmotion::Disgust;
	return FacialEmotion::Neutral;
}

// Local-space additive delta applied on top of a bone's evaluated BonePose.
struct BonePoseDelta
{
	float dt[3] = { 0.0f, 0.0f, 0.0f };    // translation offset in DF3 units
	float drRad[3] = { 0.0f, 0.0f, 0.0f }; // intrinsic XYZ Euler rotation delta (radians)
};

namespace facial_detail
{

inline void EulerXYZToQuat(float rx, float ry, float rz, float out[4])
{
	const float hx = rx * 0.5f;
	const float hy = ry * 0.5f;
	const float hz = rz * 0.5f;
	const float cx = std::cos(hx), sx = std::sin(hx);
	const float cy = std::cos(hy), sy = std::sin(hy);
	const float cz = std::cos(hz), sz = std::sin(hz);
	// Q = Qz * Qy * Qx
	out[0] = sx * cy * cz - cx * sy * sz;
	out[1] = cx * sy * cz + sx * cy * sz;
	out[2] = cx * cy * sz - sx * sy * cz;
	out[3] = cx * cy * cz + sx * sy * sz;
	const float len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
	if (len > 1e-8f)
	{
		for (int i = 0; i < 4; ++i)
			out[i] /= len;
	}
	else
	{
		out[0] = out[1] = out[2] = 0.0f;
		out[3] = 1.0f;
	}
}

inline void QuatMulNorm(const float a[4], const float b[4], float out[4])
{
	const float ax = a[0], ay = a[1], az = a[2], aw = a[3];
	const float bx = b[0], by = b[1], bz = b[2], bw = b[3];
	out[0] = aw * bx + ax * bw + ay * bz - az * by;
	out[1] = aw * by - ax * bz + ay * bw + az * bx;
	out[2] = aw * bz + ax * by - ay * bx + az * bw;
	out[3] = aw * bw - ax * bx - ay * by - az * bz;
	const float len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
	if (len > 1e-8f)
	{
		for (int i = 0; i < 4; ++i)
			out[i] /= len;
	}
}

inline void ApplySingleDelta(BonePose& pose, const BonePoseDelta& d, float weight)
{
	if (weight <= 1e-5f)
		return;
	pose.t[0] += d.dt[0] * weight;
	pose.t[1] += d.dt[1] * weight;
	pose.t[2] += d.dt[2] * weight;
	const float rx = d.drRad[0] * weight;
	const float ry = d.drRad[1] * weight;
	const float rz = d.drRad[2] * weight;
	if (std::fabs(rx) > 1e-6f || std::fabs(ry) > 1e-6f || std::fabs(rz) > 1e-6f)
	{
		float dq[4];
		EulerXYZToQuat(rx, ry, rz, dq);
		float combined[4];
		QuatMulNorm(pose.q, dq, combined);
		std::memcpy(pose.q, combined, 16);
	}
}

} // namespace facial_detail

// Generic additive/masked pose overlay: layers `deltas` onto `baseLocal` scaled by
// `weight` in [0, 1], restricting writes to bones where `boneMask[b] != 0` (if non-null).
inline void ApplyAdditivePose(std::vector<BonePose>& baseLocal,
							  const std::vector<BonePoseDelta>& deltas,
							  float weight,
							  const std::vector<uint8_t>* boneMask = nullptr)
{
	const float w = std::clamp(weight, 0.0f, 1.0f);
	if (w <= 1e-5f)
		return;
	const size_t n = std::min(baseLocal.size(), deltas.size());
	for (size_t i = 0; i < n; ++i)
	{
		if (boneMask && i < boneMask->size() && (*boneMask)[i] == 0u)
			continue;
		facial_detail::ApplySingleDelta(baseLocal[i], deltas[i], w);
	}
}

// Corrective FACS morph weight hints computed alongside skeletal facial animation
// for MDL-17 blendshape targets when a model carries MRPH targets.
struct FacialMorphHints
{
	float jawOpen = 0.0f;
	float mouthFunnel = 0.0f;
	float mouthSmile = 0.0f;
	float browDown = 0.0f;
	float browUp = 0.0f;
	float eyeBlink = 0.0f;
	float noseSneer = 0.0f;
};

// Stateful client-side additive facial rig driving the 37 FaceRoot bones of
// df3_humanoid (MDL-15) with Preston Blair visemes (MDL-09), emotions, and blink.
struct FacialLayer
{
	enum Slot : int
	{
		FaceRoot = 0,
		Jaw,
		Chin,
		Tongue1,
		Tongue2,
		EyelidUpperL,
		EyelidUpperR,
		EyelidLowerL,
		EyelidLowerR,
		BrowInnerL,
		BrowInnerR,
		BrowMidL,
		BrowMidR,
		BrowOuterL,
		BrowOuterR,
		NoseBridge,
		NoseTip,
		NostrilL,
		NostrilR,
		CheekUpperL,
		CheekUpperR,
		CheekLowerL,
		CheekLowerR,
		LipUpperCenter,
		LipUpperInnerL,
		LipUpperInnerR,
		LipUpperOuterL,
		LipUpperOuterR,
		LipCornerL,
		LipCornerR,
		LipLowerCenter,
		LipLowerInnerL,
		LipLowerInnerR,
		LipLowerOuterL,
		LipLowerOuterR,
		SlotCount
	};

	std::array<int, SlotCount> bones{};
	bool hasRig = false;
	bool hasFullFace = false;

	// Target inputs (set by cgame via G2API_SetFacialState).
	uint8_t targetViseme = 0; // 0=X, 1..8=A..H
	float targetVisemeWeight = 0.0f;
	FacialEmotion targetEmotion = FacialEmotion::Neutral;
	float targetEmotionWeight = 0.0f;
	float targetBlink = 0.0f;

	// Smoothed live weights (dt-compensated 1 - exp(-k * dt)).
	std::array<float, 9> visemeWeights{};
	std::array<float, (size_t)FacialEmotion::Count> emotionWeights{};
	float smoothBlink = 0.0f;

	float visemeRateK = 26.0f;
	float emotionRateK = 10.0f;
	float blinkRateK = 35.0f;

	void Init(const Skeleton& skel)
	{
		static constexpr const char* kNames[SlotCount] = {
			"FaceRoot",       "Jaw",            "Chin",           "Tongue1",        "Tongue2",
			"EyelidUpper_L",  "EyelidUpper_R",  "EyelidLower_L",  "EyelidLower_R",  "BrowInner_L",
			"BrowInner_R",    "BrowMid_L",      "BrowMid_R",      "BrowOuter_L",    "BrowOuter_R",
			"NoseBridge",     "NoseTip",        "Nostril_L",      "Nostril_R",      "CheekUpper_L",
			"CheekUpper_R",   "CheekLower_L",   "CheekLower_R",   "LipUpperCenter", "LipUpperInner_L",
			"LipUpperInner_R","LipUpperOuter_L","LipUpperOuter_R","LipCorner_L",    "LipCorner_R",
			"LipLowerCenter", "LipLowerInner_L","LipLowerInner_R","LipLowerOuter_L","LipLowerOuter_R",
		};
		bones.fill(-1);
		int found = 0;
		for (int i = 0; i < SlotCount; ++i)
		{
			bones[(size_t)i] = skel.FindBone(kNames[i]);
			if (bones[(size_t)i] >= 0)
				++found;
		}
		// Graceful fallback for legacy or Bip01 skeletons with partial facial bones.
		auto tryFallback = [&](Slot slot, std::initializer_list<const char*> aliases) {
			if (bones[(size_t)slot] >= 0)
				return;
			for (const char* a : aliases)
			{
				const int idx = skel.FindBone(a);
				if (idx >= 0)
				{
					bones[(size_t)slot] = idx;
					++found;
					return;
				}
			}
		};
		tryFallback(Jaw, { "jaw", "bip01 jaw", "bip01 head jaw" });
		tryFallback(EyelidUpperL, { "eyelid_l", "lid_l", "bip01 l eyelid" });
		tryFallback(EyelidUpperR, { "eyelid_r", "lid_r", "bip01 r eyelid" });
		tryFallback(BrowInnerL, { "brow_l", "bip01 l brow" });
		tryFallback(BrowInnerR, { "brow_r", "bip01 r brow" });
		tryFallback(LipCornerL, { "lip_l", "bip01 l lip" });
		tryFallback(LipCornerR, { "lip_r", "bip01 r lip" });
		hasRig = (found > 0);
		hasFullFace = (bones[FaceRoot] >= 0 && bones[Jaw] >= 0 && bones[LipUpperCenter] >= 0);
		ResetState();
	}

	void ResetState()
	{
		targetViseme = 0;
		targetVisemeWeight = 0.0f;
		targetEmotion = FacialEmotion::Neutral;
		targetEmotionWeight = 0.0f;
		targetBlink = 0.0f;
		visemeWeights.fill(0.0f);
		emotionWeights.fill(0.0f);
		smoothBlink = 0.0f;
	}

	bool SetTarget(int viseme, float visemeWeight, int emotion, float emotionWeight, float blinkWeight)
	{
		const uint8_t v = (viseme >= 0 && viseme < 9) ? (uint8_t)viseme : 0u;
		const float vw = std::clamp(visemeWeight, 0.0f, 1.0f);
		const FacialEmotion e = (emotion >= 0 && emotion < (int)FacialEmotion::Count)
			? (FacialEmotion)emotion
			: FacialEmotion::Neutral;
		const float ew = std::clamp(emotionWeight, 0.0f, 1.0f);
		const float bw = std::clamp(blinkWeight, 0.0f, 1.0f);

		const bool changed = (v != targetViseme) || (std::fabs(vw - targetVisemeWeight) > 1e-4f) ||
							 (e != targetEmotion) || (std::fabs(ew - targetEmotionWeight) > 1e-4f) ||
							 (std::fabs(bw - targetBlink) > 1e-4f);
		targetViseme = v;
		targetVisemeWeight = vw;
		targetEmotion = e;
		targetEmotionWeight = ew;
		targetBlink = bw;
		return changed;
	}

	bool HasActiveState() const
	{
		if (!hasRig)
			return false;
		if (targetVisemeWeight > 1e-4f || targetEmotionWeight > 1e-4f || targetBlink > 1e-4f || smoothBlink > 1e-4f)
			return true;
		for (float w : visemeWeights)
			if (w > 1e-4f)
				return true;
		for (float w : emotionWeights)
			if (w > 1e-4f)
				return true;
		return false;
	}

	void StepWeights(float dtSec, bool snap)
	{
		const float aVis = snap ? 1.0f : BlendAlpha(visemeRateK, dtSec);
		const float aEmo = snap ? 1.0f : BlendAlpha(emotionRateK, dtSec);
		const float aBlk = snap ? 1.0f : BlendAlpha(blinkRateK, dtSec);

		for (size_t i = 0; i < visemeWeights.size(); ++i)
		{
			const float want = (i == (size_t)targetViseme && targetViseme != 0u) ? targetVisemeWeight : 0.0f;
			visemeWeights[i] += (want - visemeWeights[i]) * aVis;
			if (visemeWeights[i] < 1e-4f && want == 0.0f)
				visemeWeights[i] = 0.0f;
		}
		for (size_t i = 0; i < emotionWeights.size(); ++i)
		{
			const float want = (i == (size_t)targetEmotion && targetEmotion != FacialEmotion::Neutral)
				? targetEmotionWeight
				: 0.0f;
			emotionWeights[i] += (want - emotionWeights[i]) * aEmo;
			if (emotionWeights[i] < 1e-4f && want == 0.0f)
				emotionWeights[i] = 0.0f;
		}
		const float wantBlink = std::max(targetBlink, emotionWeights[(size_t)FacialEmotion::Dead]);
		smoothBlink += (wantBlink - smoothBlink) * aBlk;
		if (smoothBlink < 1e-4f && wantBlink == 0.0f)
			smoothBlink = 0.0f;
	}

	FacialMorphHints ComputeMorphHints() const
	{
		FacialMorphHints h{};
		h.jawOpen = std::clamp(
			visemeWeights[2] * 0.25f + visemeWeights[3] * 0.65f + visemeWeights[4] * 1.0f +
			visemeWeights[5] * 0.55f + visemeWeights[7] * 0.35f + visemeWeights[8] * 0.30f +
			emotionWeights[(size_t)FacialEmotion::Surprised] * 0.40f +
			emotionWeights[(size_t)FacialEmotion::Pain] * 0.50f +
			emotionWeights[(size_t)FacialEmotion::Fear] * 0.45f,
			0.0f, 1.0f);
		h.mouthFunnel = std::clamp(visemeWeights[5] * 0.65f + visemeWeights[8] * 1.0f, 0.0f, 1.0f);
		h.mouthSmile = std::clamp(emotionWeights[(size_t)FacialEmotion::Smile], 0.0f, 1.0f);
		h.browDown = std::clamp(
			emotionWeights[(size_t)FacialEmotion::Angry] * 0.90f +
			emotionWeights[(size_t)FacialEmotion::Focused] * 0.55f +
			emotionWeights[(size_t)FacialEmotion::Pain] * 0.70f +
			emotionWeights[(size_t)FacialEmotion::Disgust] * 0.75f,
			0.0f, 1.0f);
		h.browUp = std::clamp(
			emotionWeights[(size_t)FacialEmotion::Surprised] +
			emotionWeights[(size_t)FacialEmotion::Fear] * 0.85f +
			emotionWeights[(size_t)FacialEmotion::Sad] * 0.50f,
			0.0f, 1.0f);
		h.eyeBlink = std::clamp(smoothBlink, 0.0f, 1.0f);
		h.noseSneer = std::clamp(
			emotionWeights[(size_t)FacialEmotion::Angry] * 0.55f +
			emotionWeights[(size_t)FacialEmotion::Pain] * 0.65f +
			emotionWeights[(size_t)FacialEmotion::Disgust] * 0.95f,
			0.0f, 1.0f);
		return h;
	}

	// Step weights and apply additive facial bone deltas in-place to `localPoses`.
	// Canonical DF3 face orientation: +X forward, +Y left, +Z up.
	// Positive Y-pitch rotates jaw downward (+X -> -Z).
	void Apply(const Skeleton& skel, std::vector<BonePose>& localPoses, float dtSec, bool snap = false)
	{
		(void)skel;
		if (!hasRig || localPoses.empty())
			return;
		StepWeights(dtSec, snap);
		if (!HasActiveState())
			return;

		constexpr float kDeg = 3.14159265358979323846f / 180.0f;
		std::array<BonePoseDelta, SlotCount> acc{};

		auto addSlot = [&](Slot s, float tx, float ty, float tz, float rxDeg, float ryDeg, float rzDeg, float w) {
			if (w <= 1e-5f || bones[(size_t)s] < 0)
				return;
			BonePoseDelta& d = acc[(size_t)s];
			d.dt[0] += tx * w;
			d.dt[1] += ty * w;
			d.dt[2] += tz * w;
			d.drRad[0] += (rxDeg * kDeg) * w;
			d.drRad[1] += (ryDeg * kDeg) * w;
			d.drRad[2] += (rzDeg * kDeg) * w;
		};

		// --- 1. Preston Blair Visemes (1=A .. 8=H) ---
		// A (M/B/P): lips pressed inward & slightly closed.
		if (const float w = visemeWeights[1]; w > 1e-4f)
		{
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 1.5f, 0.0f, w);
			addSlot(LipUpperCenter, -0.10f, 0.0f, -0.10f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipLowerCenter, -0.10f, 0.0f, 0.12f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerL, -0.06f, 0.05f, 0.0f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, -0.06f, -0.05f, 0.0f, 0.0f, 0.0f, 0.0f, w);
		}
		// B (K/S/T/EE): slightly open jaw, corners widened.
		if (const float w = visemeWeights[2]; w > 1e-4f)
		{
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 7.0f, 0.0f, w);
			addSlot(LipUpperCenter, 0.04f, 0.0f, 0.06f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerL, -0.08f, 0.22f, 0.02f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, -0.08f, -0.22f, 0.02f, 0.0f, 0.0f, 0.0f, w);
		}
		// C (EH/AE): medium open jaw, lips parted.
		if (const float w = visemeWeights[3]; w > 1e-4f)
		{
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 14.5f, 0.0f, w);
			addSlot(Chin, 0.0f, 0.0f, -0.08f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipUpperCenter, 0.06f, 0.0f, 0.10f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipLowerCenter, 0.04f, 0.0f, -0.10f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerL, -0.04f, 0.16f, -0.04f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, -0.04f, -0.16f, -0.04f, 0.0f, 0.0f, 0.0f, w);
		}
		// D (AA): wide open jaw & lowered tongue.
		if (const float w = visemeWeights[4]; w > 1e-4f)
		{
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 22.0f, 0.0f, w);
			addSlot(Chin, 0.0f, 0.0f, -0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(Tongue1, -0.06f, 0.0f, -0.08f, 0.0f, 6.0f, 0.0f, w);
			addSlot(LipUpperCenter, 0.08f, 0.0f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipLowerCenter, 0.05f, 0.0f, -0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(CheekLowerL, 0.0f, -0.05f, -0.10f, 0.0f, 0.0f, 0.0f, w);
			addSlot(CheekLowerR, 0.0f, 0.05f, -0.10f, 0.0f, 0.0f, 0.0f, w);
		}
		// E (AO/ER): rounded medium opening.
		if (const float w = visemeWeights[5]; w > 1e-4f)
		{
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 13.0f, 0.0f, w);
			addSlot(LipUpperCenter, 0.18f, 0.0f, 0.04f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipLowerCenter, 0.18f, 0.0f, -0.04f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerL, 0.14f, -0.20f, 0.0f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, 0.14f, 0.20f, 0.0f, 0.0f, 0.0f, 0.0f, w);
		}
		// F (F/V): lower lip tucked under upper teeth.
		if (const float w = visemeWeights[6]; w > 1e-4f)
		{
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 5.5f, 0.0f, w);
			addSlot(LipUpperCenter, 0.08f, 0.0f, 0.10f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipLowerCenter, -0.18f, 0.0f, 0.16f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipLowerInnerL, -0.14f, 0.0f, 0.12f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipLowerInnerR, -0.14f, 0.0f, 0.12f, 0.0f, 0.0f, 0.0f, w);
		}
		// G (L): tongue raised to palate.
		if (const float w = visemeWeights[7]; w > 1e-4f)
		{
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 9.5f, 0.0f, w);
			addSlot(Tongue1, 0.10f, 0.0f, 0.14f, 0.0f, -14.0f, 0.0f, w);
			addSlot(Tongue2, 0.12f, 0.0f, 0.18f, 0.0f, -18.0f, 0.0f, w);
		}
		// H (OW/UW/W): tight forward pucker.
		if (const float w = visemeWeights[8]; w > 1e-4f)
		{
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 8.0f, 0.0f, w);
			addSlot(LipUpperCenter, 0.26f, 0.0f, 0.02f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipLowerCenter, 0.26f, 0.0f, -0.02f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipUpperInnerL, 0.20f, -0.08f, 0.0f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipUpperInnerR, 0.20f, 0.08f, 0.0f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerL, 0.20f, -0.30f, 0.0f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, 0.20f, 0.30f, 0.0f, 0.0f, 0.0f, 0.0f, w);
		}

		// --- 2. Emotions ---
		if (const float w = emotionWeights[(size_t)FacialEmotion::Angry]; w > 1e-4f)
		{
			addSlot(BrowInnerL, 0.05f, -0.10f, -0.22f, -12.0f, 0.0f, 0.0f, w);
			addSlot(BrowInnerR, 0.05f, 0.10f, -0.22f, 12.0f, 0.0f, 0.0f, w);
			addSlot(BrowMidL, 0.0f, 0.0f, -0.12f, -6.0f, 0.0f, 0.0f, w);
			addSlot(BrowMidR, 0.0f, 0.0f, -0.12f, 6.0f, 0.0f, 0.0f, w);
			addSlot(NostrilL, 0.02f, 0.06f, 0.08f, 0.0f, 0.0f, 0.0f, w);
			addSlot(NostrilR, 0.02f, -0.06f, 0.08f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerL, -0.04f, -0.06f, -0.16f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, -0.04f, 0.06f, -0.16f, 0.0f, 0.0f, 0.0f, w);
		}
		if (const float w = emotionWeights[(size_t)FacialEmotion::Focused]; w > 1e-4f)
		{
			addSlot(BrowInnerL, 0.02f, -0.06f, -0.12f, -6.0f, 0.0f, 0.0f, w);
			addSlot(BrowInnerR, 0.02f, 0.06f, -0.12f, 6.0f, 0.0f, 0.0f, w);
			addSlot(EyelidLowerL, 0.0f, 0.0f, 0.08f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidLowerR, 0.0f, 0.0f, 0.08f, 0.0f, 0.0f, 0.0f, w);
		}
		if (const float w = emotionWeights[(size_t)FacialEmotion::Surprised]; w > 1e-4f)
		{
			addSlot(BrowInnerL, 0.0f, 0.0f, 0.24f, 0.0f, 0.0f, 0.0f, w);
			addSlot(BrowInnerR, 0.0f, 0.0f, 0.24f, 0.0f, 0.0f, 0.0f, w);
			addSlot(BrowMidL, 0.0f, 0.0f, 0.28f, 0.0f, 0.0f, 0.0f, w);
			addSlot(BrowMidR, 0.0f, 0.0f, 0.28f, 0.0f, 0.0f, 0.0f, w);
			addSlot(BrowOuterL, 0.0f, 0.0f, 0.16f, 0.0f, 0.0f, 0.0f, w);
			addSlot(BrowOuterR, 0.0f, 0.0f, 0.16f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidUpperL, 0.0f, 0.0f, 0.12f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidUpperR, 0.0f, 0.0f, 0.12f, 0.0f, 0.0f, 0.0f, w);
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 8.0f, 0.0f, w);
		}
		if (const float w = emotionWeights[(size_t)FacialEmotion::Pain]; w > 1e-4f)
		{
			addSlot(BrowInnerL, 0.0f, -0.08f, 0.10f, 10.0f, 0.0f, 0.0f, w);
			addSlot(BrowInnerR, 0.0f, 0.08f, 0.10f, -10.0f, 0.0f, 0.0f, w);
			addSlot(EyelidUpperL, 0.0f, 0.0f, -0.18f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidUpperR, 0.0f, 0.0f, -0.18f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidLowerL, 0.0f, 0.0f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidLowerR, 0.0f, 0.0f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(CheekUpperL, 0.0f, 0.0f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(CheekUpperR, 0.0f, 0.0f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 10.0f, 0.0f, w);
			addSlot(LipCornerL, -0.10f, 0.16f, -0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, -0.10f, -0.16f, -0.14f, 0.0f, 0.0f, 0.0f, w);
		}
		if (const float w = emotionWeights[(size_t)FacialEmotion::Smile]; w > 1e-4f)
		{
			addSlot(LipCornerL, -0.12f, 0.24f, 0.20f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, -0.12f, -0.24f, 0.20f, 0.0f, 0.0f, 0.0f, w);
			addSlot(CheekUpperL, 0.04f, 0.08f, 0.16f, 0.0f, 0.0f, 0.0f, w);
			addSlot(CheekUpperR, 0.04f, -0.08f, 0.16f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidLowerL, 0.0f, 0.0f, 0.08f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidLowerR, 0.0f, 0.0f, 0.08f, 0.0f, 0.0f, 0.0f, w);
		}
		if (const float w = emotionWeights[(size_t)FacialEmotion::Dead]; w > 1e-4f)
		{
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 5.0f, 0.0f, w);
			addSlot(BrowOuterL, 0.0f, 0.0f, -0.06f, 0.0f, 0.0f, 0.0f, w);
			addSlot(BrowOuterR, 0.0f, 0.0f, -0.06f, 0.0f, 0.0f, 0.0f, w);
		}
		if (const float w = emotionWeights[(size_t)FacialEmotion::Sad]; w > 1e-4f)
		{
			// Inner brows drawn upward & pinched, outer brows softened, lip corners down.
			addSlot(BrowInnerL, 0.02f, -0.08f, 0.18f, 12.0f, 0.0f, 0.0f, w);
			addSlot(BrowInnerR, 0.02f,  0.08f, 0.18f, -12.0f, 0.0f, 0.0f, w);
			addSlot(BrowOuterL, 0.0f, 0.0f, -0.10f, -5.0f, 0.0f, 0.0f, w);
			addSlot(BrowOuterR, 0.0f, 0.0f, -0.10f,  5.0f, 0.0f, 0.0f, w);
			addSlot(EyelidUpperL, 0.0f, 0.0f, -0.08f, 0.0f, 5.0f, 0.0f, w);
			addSlot(EyelidUpperR, 0.0f, 0.0f, -0.08f, 0.0f, 5.0f, 0.0f, w);
			addSlot(LipCornerL, -0.06f, -0.04f, -0.22f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, -0.06f,  0.04f, -0.22f, 0.0f, 0.0f, 0.0f, w);
			addSlot(Chin, 0.0f, 0.0f, 0.06f, 0.0f, 0.0f, 0.0f, w);
		}
		if (const float w = emotionWeights[(size_t)FacialEmotion::Fear]; w > 1e-4f)
		{
			// Raised pinched brows, wide upper eyelids, tense lower lids, open retracted mouth.
			addSlot(BrowInnerL, 0.0f, -0.08f, 0.24f, 8.0f, 0.0f, 0.0f, w);
			addSlot(BrowInnerR, 0.0f,  0.08f, 0.24f, -8.0f, 0.0f, 0.0f, w);
			addSlot(BrowMidL, 0.0f, 0.0f, 0.22f, 0.0f, 0.0f, 0.0f, w);
			addSlot(BrowMidR, 0.0f, 0.0f, 0.22f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidUpperL, 0.0f, 0.0f, 0.16f, 0.0f, -6.0f, 0.0f, w);
			addSlot(EyelidUpperR, 0.0f, 0.0f, 0.16f, 0.0f, -6.0f, 0.0f, w);
			addSlot(EyelidLowerL, 0.0f, 0.0f, 0.06f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidLowerR, 0.0f, 0.0f, 0.06f, 0.0f, 0.0f, 0.0f, w);
			addSlot(Jaw, 0.0f, 0.0f, 0.0f, 0.0f, 11.0f, 0.0f, w);
			addSlot(LipCornerL, -0.14f, 0.18f, -0.10f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, -0.14f, -0.18f, -0.10f, 0.0f, 0.0f, 0.0f, w);
		}
		if (const float w = emotionWeights[(size_t)FacialEmotion::Disgust]; w > 1e-4f)
		{
			// Wrinkled nose bridge/nostrils, raised upper lip, lowered inner brows, squinted lower lids.
			addSlot(BrowInnerL, 0.04f, -0.08f, -0.18f, -10.0f, 0.0f, 0.0f, w);
			addSlot(BrowInnerR, 0.04f,  0.08f, -0.18f,  10.0f, 0.0f, 0.0f, w);
			addSlot(NoseBridge, 0.02f, 0.0f, 0.10f, 0.0f, 0.0f, 0.0f, w);
			addSlot(NostrilL, 0.04f, 0.08f, 0.16f, 0.0f, 0.0f, 0.0f, w);
			addSlot(NostrilR, 0.04f, -0.08f, 0.16f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipUpperCenter, 0.06f, 0.0f, 0.16f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipUpperInnerL, 0.04f, 0.0f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipUpperInnerR, 0.04f, 0.0f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidLowerL, 0.0f, 0.0f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(EyelidLowerR, 0.0f, 0.0f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(CheekUpperL, 0.02f, 0.04f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(CheekUpperR, 0.02f, -0.04f, 0.14f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerL, -0.04f, -0.04f, -0.12f, 0.0f, 0.0f, 0.0f, w);
			addSlot(LipCornerR, -0.04f,  0.04f, -0.12f, 0.0f, 0.0f, 0.0f, w);
		}

		// --- 3. Eyelid Blink (leaves Eye_L / Eye_R untouched) ---
		if (smoothBlink > 1e-4f)
		{
			addSlot(EyelidUpperL, 0.04f, 0.0f, -0.32f, 0.0f, 18.0f, 0.0f, smoothBlink);
			addSlot(EyelidUpperR, 0.04f, 0.0f, -0.32f, 0.0f, 18.0f, 0.0f, smoothBlink);
			addSlot(EyelidLowerL, 0.02f, 0.0f, 0.10f, 0.0f, -6.0f, 0.0f, smoothBlink);
			addSlot(EyelidLowerR, 0.02f, 0.0f, 0.10f, 0.0f, -6.0f, 0.0f, smoothBlink);
		}

		// Commit accumulated slot deltas onto matching skeleton bones.
		for (int i = 0; i < SlotCount; ++i)
		{
			const int bi = bones[(size_t)i];
			if (bi < 0 || (size_t)bi >= localPoses.size())
				continue;
			facial_detail::ApplySingleDelta(localPoses[(size_t)bi], acc[(size_t)i], 1.0f);
		}
	}
};

} // namespace dfo_anim

#endif // DF3_ASSET_DFO_FACIAL_H
