/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_TR_DISSOLVE_H
#define DF3_RENDER_VULKAN_TR_DISSOLVE_H

// MIG-08: Pure C++ mirror of the fragment-shader RF_DISINTEGRATE1/2 dissolve
// computation in assets/shaders/glsl/gen_frag.tmpl.

#include <algorithm>
#include <cstdint>

namespace df3::dissolve
{

inline constexpr int kModeNone = 0;
inline constexpr int kModeBody = 1; // RF_DISINTEGRATE1: blacken + char edge + discard
inline constexpr int kModeBurn = 2; // RF_DISINTEGRATE2: glowing burn shell + discard

struct EvalResult
{
	bool discard = false;
	float colorScale = 1.0f;
};

// Computes squared distance threshold from elapsed ms (refdef.time - ent.endTime).
inline float ComputeThresholdSq(int elapsedMs) noexcept
{
	const float t = static_cast<float>(elapsedMs) * 0.045f;
	return t * t;
}

// Mirrors assets/shaders/glsl/gen_frag.tmpl disintegrate block.
inline EvalResult EvalFragment(int mode,
							   const float origin[3],
							   float thresholdSq,
							   const float localPos[3]) noexcept
{
	EvalResult out;
	if (mode == kModeNone)
		return out;

	const float dx = origin[0] - localPos[0];
	const float dy = origin[1] - localPos[1];
	const float dz = origin[2] - localPos[2];
	const float sqrDist = dx * dx + dy * dy + dz * dz;

	if (sqrDist < thresholdSq)
	{
		out.discard = true;
		out.colorScale = 0.0f;
		return out;
	}

	if (mode == kModeBody)
	{
		if (sqrDist < thresholdSq + 60.0f)
			out.colorScale = 0.0f;
		else if (sqrDist < thresholdSq + 150.0f)
			out.colorScale = 0.435295f;
		else if (sqrDist < thresholdSq + 180.0f)
			out.colorScale = 0.6862745f;
		else
			out.colorScale = 1.0f;
	}
	return out;
}

} // namespace df3::dissolve

#endif // DF3_RENDER_VULKAN_TR_DISSOLVE_H
