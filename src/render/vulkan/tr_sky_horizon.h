/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// SKY-10: 2.5D cylindrical distant horizon rings (Scaled Parallax, aerial
// perspective, Mie forward-scattering rim, ground skirt fade, optional emissive).
// Pure C++20 math header with zero Vulkan dependencies (unit-tested in
// tests/sky_horizon_test.cpp).

#ifndef DF3_RENDER_VULKAN_TR_SKY_HORIZON_H
#define DF3_RENDER_VULKAN_TR_SKY_HORIZON_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace df3::sky_horizon {

inline constexpr float kTwoPi = 6.28318530717958647692f;
inline constexpr float kMaxParallaxOffsetRatio = 0.85f;
inline constexpr float kBaseAerialExtinction = 0.00018f;

struct RingSortKey {
	float radius = 0.0f;
	uint32_t sourceIndex = 0;
};

// Back-to-front painter's order: largest radius first (farthest silhouettes
// behind closer ridges/skylines), deterministic tie-break by sourceIndex.
inline void SortRingsBackToFront( std::vector<RingSortKey> &rings ) noexcept {
	std::stable_sort( rings.begin(), rings.end(), []( const RingSortKey &a, const RingSortKey &b ) {
		if ( a.radius != b.radius ) {
			return a.radius > b.radius;
		}
		return a.sourceIndex < b.sourceIndex;
	} );
}

// Compute cylindrical aspect-matched band height so a 4096x1024 (4:1) or
// 4096x512 (8:1) panorama maps with 1:1 texel aspect around 2*pi*radius.
inline float ComputeBandHeight( float radius, int texWidth, int texHeight ) noexcept {
	const float safeR = std::max( radius, 64.0f );
	float aspect = 0.25f; // default 4:1 (4096x1024)
	if ( texWidth > 0 && texHeight > 0 ) {
		aspect = static_cast<float>( texHeight ) / static_cast<float>( texWidth );
	}
	const float raw = kTwoPi * safeR * aspect;
	return std::clamp( raw, safeR * 0.15f, safeR * 4.0f );
}

// Scaled Parallax without inflating zFar: camera movement shifts inside the
// virtual cylinder by parallaxFactor, clamped strictly inside 0.85 * radius so
// every horizontal ray always hits the cylinder wall cleanly.
inline void ComputeScaledOrigin(
	const float camOrigin[3],
	float parallaxFactor,
	float radius,
	float outOrigin[3] ) noexcept
{
	const float pf = std::clamp( parallaxFactor, 0.0f, 1.0f );
	float ox = camOrigin[0] * pf;
	float oy = camOrigin[1] * pf;
	const float oz = camOrigin[2] * pf;

	const float maxXY = std::max( radius, 64.0f ) * kMaxParallaxOffsetRatio;
	const float distXY = std::sqrt( ox * ox + oy * oy );
	if ( distXY > maxXY && distXY > 1e-5f ) {
		const float s = maxXY / distXY;
		ox *= s;
		oy *= s;
	}

	outOrigin[0] = ox;
	outOrigin[1] = oy;
	outOrigin[2] = oz;
}

// Analytic ray-cylinder intersection matching skyhorizon.frag:
//   P(t) = O + t * D,  Px^2 + Py^2 = R^2,  t > 0.
// Returns false if ray is nearly vertical or misses vertical band [0, 1].
inline bool SolveRayCylinder(
	const float scaledOrigin[3],
	const float rayDir[3],
	float radius,
	float heightOffset,
	float bandHeight,
	float &outU,
	float &outV,
	float &outDist ) noexcept
{
	if ( radius <= 0.0f || bandHeight <= 1e-4f ) {
		return false;
	}

	const float dLen = std::sqrt( rayDir[0] * rayDir[0] + rayDir[1] * rayDir[1] + rayDir[2] * rayDir[2] );
	if ( dLen < 1e-6f ) {
		return false;
	}
	const float dx = rayDir[0] / dLen;
	const float dy = rayDir[1] / dLen;
	const float dz = rayDir[2] / dLen;

	const float a = dx * dx + dy * dy;
	if ( a < 1e-6f ) {
		return false;
	}

	const float ox = scaledOrigin[0];
	const float oy = scaledOrigin[1];
	const float oz = scaledOrigin[2];

	const float b = ox * dx + oy * dy;
	const float c = ox * ox + oy * oy - radius * radius;
	const float disc = b * b - a * c;
	if ( disc <= 0.0f ) {
		return false;
	}

	const float t = ( -b + std::sqrt( disc ) ) / a;
	if ( t <= 0.0f ) {
		return false;
	}

	const float hx = ox + t * dx;
	const float hy = oy + t * dy;
	const float hz = oz + t * dz;

	const float v = 0.5f - ( hz - heightOffset ) / bandHeight;
	if ( v < 0.0f || v > 1.0f ) {
		return false;
	}

	float u = std::atan2( hy, hx ) / kTwoPi + 0.5f;
	u = u - std::floor( u );

	outU = u;
	outV = v;
	outDist = t;
	return true;
}

// Aerial perspective haze blend factor in [0, 1).
inline float EvalAerialBlend( float dist, float fogDensityScale ) noexcept {
	if ( dist <= 0.0f || fogDensityScale <= 0.0f ) {
		return 0.0f;
	}
	return 1.0f - std::exp( -dist * kBaseAerialExtinction * fogDensityScale );
}

// Henyey-Greenstein forward-scattering Mie rim intensity around the sun.
inline float EvalMieRim( float cosSun, float g, float mieStrength ) noexcept {
	if ( mieStrength <= 0.0f ) {
		return 0.0f;
	}
	const float g2 = g * g;
	const float denom = std::max( 1.0f + g2 - 2.0f * g * cosSun, 0.08f );
	const float hg = ( 1.0f - g2 ) / ( denom * std::sqrt( denom ) );
	return std::clamp( hg * 0.085f * mieStrength, 0.0f, 1.8f );
}

} // namespace df3::sky_horizon

#endif // DF3_RENDER_VULKAN_TR_SKY_HORIZON_H
