/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_TR_DEPTH_PROJ_H
#define DF3_RENDER_VULKAN_TR_DEPTH_PROJ_H

// RG-30: Reversed-Z (float32, 1.0 at zNear -> 0.0 at zFar) projection and
// depth linearization helpers shared by tr_main.cpp and unit tests.

#include <algorithm>
#include <cmath>

namespace df3::depth
{

// Minimum far-plane ceiling for large stitched M10 levels and space scenes
// (ship at 10u + planet at 50000u). On smaller rooms zFar still hugs the
// visible world bounds; on huge vistas D32_SFLOAT reversed-Z preserves
// sub-unit precision all the way to 65536u+ without near-plane loss.
constexpr float kMinFarClip = 2048.0f;
constexpr float kLargeWorldFarCeiling = 65536.0f;

// Populates column-major projection entries m[10] and m[14] for Vulkan
// Reversed-Z [1..0] with right-handed camera looking down -Z (m[11] = -1).
inline void BuildReversedZProjection(float zNear, float zFar, float& outM10, float& outM14)
{
	const float safeNear = (zNear > 1e-4f) ? zNear : 1e-4f;
	const float safeFar = (zFar > safeNear + 1.0f) ? zFar : (safeNear + 1.0f);
	const float depth = safeFar - safeNear;
	outM10 = safeNear / depth;
	outM14 = (safeFar * safeNear) / depth;
}

// Evaluates NDC depth for a camera-space distance dist > 0 (z_eye = -dist).
inline float ProjectReversedZ(float dist, float m10, float m14)
{
	return (-dist * m10 + m14) / dist;
}

// Extracts shader linearization coefficients (b, c) from a projection matrix
// such that view-space distance = c / (rawDepth + b).
inline void ExtractViewDepthParams(const float proj[16], float& outB, float& outC)
{
	if (proj[11] != 0.0f)
	{
		outB = -proj[10] / proj[11];
		outC = -proj[14] / proj[11];
	}
	else
	{
		outB = 0.0f;
		outC = 0.0f;
	}
}

// Linearizes a Reversed-Z depth sample (1 = near, 0 = far/sky).
// Cleared sky depth is exact 0.0; keep threshold at 0.0 so distant objects at
// 50000u (rawD ~ 1.9e-5 in float32) are not misclassified as sky.
inline float LinearizeReversedZ(float rawD, float b, float c, float fallbackFar = 100000.0f)
{
	if (rawD <= 0.0f || c == 0.0f)
		return fallbackFar;
	const float denom = std::max(std::fabs(rawD + b), 1e-7f);
	return std::fabs(c / denom);
}

// Picks zFar from farthest visible corner distance and map distanceCull while
// permitting large stitched levels / space vistas up to kLargeWorldFarCeiling.
inline float SelectFarClip(float farthestCornerDist, float distanceCull)
{
	const float ceiling = std::max(distanceCull * 1.732f, kLargeWorldFarCeiling);
	return std::clamp(farthestCornerDist, kMinFarClip, ceiling);
}

} // namespace df3::depth

#endif // DF3_RENDER_VULKAN_TR_DEPTH_PROJ_H
