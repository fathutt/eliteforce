/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_TR_FLARE_MATH_H
#define DF3_RENDER_VULKAN_TR_FLARE_MATH_H

// VOL-32: Pure C++ flare projection, Reversed-Z clip culling, KOTOR-style
// screen-edge fade, normal facing fade, and billboard sizing.
// Zero engine/Vulkan dependencies so flare_math_test runs standalone.

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3::flare
{

struct FlareInput
{
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float normal[3] = { 0.0f, 0.0f, 0.0f };
	float color[3] = { 1.0f, 1.0f, 1.0f };
	float baseSize = 30.0f; // world radius at 512u reference distance
};

struct ProjectedFlare
{
	float worldOrigin[3] = { 0.0f, 0.0f, 0.0f };
	float screenUV[2] = { 0.5f, 0.5f };
	float clipZ = 0.0f;          // Vulkan Reversed-Z [0..1] (near=1, far=0)
	float probeRadiusUV = 0.0f;  // 5-tap depth probe UV radius (0 = probe disabled)
	float radius = 0.0f;         // billboard half-extent in world units
	float intensity = 0.0f;      // facing * edgeFade in [0..1]
	uint8_t rgba[4] = { 0, 0, 0, 255 };
};

inline void MulMat4Vec4(const float m[16], const float v[4], float out[4]) noexcept
{
	out[0] = m[0] * v[0] + m[4] * v[1] + m[8]  * v[2] + m[12] * v[3];
	out[1] = m[1] * v[0] + m[5] * v[1] + m[9]  * v[2] + m[13] * v[3];
	out[2] = m[2] * v[0] + m[6] * v[1] + m[10] * v[2] + m[14] * v[3];
	out[3] = m[3] * v[0] + m[7] * v[1] + m[11] * v[2] + m[15] * v[3];
}

// Projects a flare into Vulkan Reversed-Z clip space and computes KOTOR-style
// smooth screen-edge fade, surface normal facing fade, billboard radius, and
// depth-probe parameters. Returns false if culled (behind camera / off screen / zero intensity).
inline bool ProjectFlare(const FlareInput& in,
						 const float viewOrigin[3],
						 const float modelView[16],
						 const float projection[16],
						 bool enableDepthProbe,
						 ProjectedFlare& out) noexcept
{
	const float nLenSq = in.normal[0] * in.normal[0] + in.normal[1] * in.normal[1] + in.normal[2] * in.normal[2];
	const bool hasNormal = (nLenSq > 0.01f);
	float nx = 0.0f, ny = 0.0f, nz = 0.0f;
	if (hasNormal)
	{
		const float invN = 1.0f / std::sqrt(nLenSq);
		nx = in.normal[0] * invN;
		ny = in.normal[1] * invN;
		nz = in.normal[2] * invN;
	}

	// Check normal facing against the un-offset origin so pulling 3u along the
	// normal does not create a false non-zero dot product on perpendicular lights.
	const float rawVx = in.origin[0] - viewOrigin[0];
	const float rawVy = in.origin[1] - viewOrigin[1];
	const float rawVz = in.origin[2] - viewOrigin[2];
	const float rawDist = std::sqrt(rawVx * rawVx + rawVy * rawVy + rawVz * rawVz);
	if (rawDist < 1.0f)
		return false;

	float facing = 1.0f;
	if (hasNormal)
	{
		const float invD = 1.0f / rawDist;
		const float d = std::fabs((rawVx * nx + rawVy * ny + rawVz * nz) * invD);
		if (d < 0.01f)
			return false;
		facing = d;
	}

	// Pull slightly off host surface along normal so depth probe clears the wall face.
	out.worldOrigin[0] = in.origin[0] + nx * 3.0f;
	out.worldOrigin[1] = in.origin[1] + ny * 3.0f;
	out.worldOrigin[2] = in.origin[2] + nz * 3.0f;

	const float vx = out.worldOrigin[0] - viewOrigin[0];
	const float vy = out.worldOrigin[1] - viewOrigin[1];
	const float vz = out.worldOrigin[2] - viewOrigin[2];
	const float dist = std::sqrt(vx * vx + vy * vy + vz * vz);
	if (dist < 1.0f)
		return false;

	const float p4[4] = { out.worldOrigin[0], out.worldOrigin[1], out.worldOrigin[2], 1.0f };
	float eye[4]{}, clip[4]{};
	MulMat4Vec4(modelView, p4, eye);
	MulMat4Vec4(projection, eye, clip);

	// Vulkan Reversed-Z: valid clip depth satisfies w > 0 and 0 < z < w.
	if (clip[3] <= 0.0f || clip[2] <= 0.0f || clip[2] >= clip[3])
		return false;

	const float invW = 1.0f / clip[3];
	const float ndcX = clip[0] * invW;
	const float ndcY = clip[1] * invW;
	const float maxNdc = std::max(std::fabs(ndcX), std::fabs(ndcY));
	if (maxNdc >= 1.25f)
		return false;

	// KOTOR-style smooth screen-edge fade over [0.90 .. 1.25] NDC.
	const float edgeFade = std::clamp((1.25f - maxNdc) / 0.35f, 0.0f, 1.0f);
	const float intensity = facing * edgeFade;
	if (intensity <= 0.004f)
		return false;

	out.screenUV[0] = ndcX * 0.5f + 0.5f;
	out.screenUV[1] = ndcY * 0.5f + 0.5f;
	out.clipZ = clip[2] * invW;
	out.probeRadiusUV = enableDepthProbe
		? std::clamp(0.006f * (256.0f / std::max(dist, 64.0f)), 0.002f, 0.012f)
		: 0.0f;

	const float baseSize = (in.baseSize > 0.0f) ? in.baseSize : 30.0f;
	float radius = baseSize;
	if (dist < 512.0f)
		radius = radius * (dist / 512.0f);
	if (radius < 5.0f)
		radius = 5.0f;
	out.radius = radius;
	out.intensity = intensity;

	for (int c = 0; c < 3; ++c)
	{
		const float v = std::clamp(in.color[c] * intensity, 0.0f, 1.0f);
		out.rgba[c] = static_cast<uint8_t>(v * 255.0f + 0.5f);
	}
	out.rgba[3] = 255u;
	return true;
}

} // namespace df3::flare

#endif // DF3_RENDER_VULKAN_TR_FLARE_MATH_H
