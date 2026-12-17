/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// MIG-19 (+ FX-14): Procedural HDR lightsaber blade palette, single per-blade
// deterministic flicker scalar, and screen-aligned capsule quad builder.
// Pure C++20 header with zero Vulkan dependencies (unit-tested in
// tests/saber_render_test.cpp).

#ifndef DF3_TR_SABER_H
#define DF3_TR_SABER_H

#include <algorithm>
#include <cmath>

namespace df3::saber {

struct PaletteEntry {
	float auraRgb[3];   // linear saturated plasma aura color (0..1)
	float dlightRgb[3]; // dynamic light color sent to scene lighting
};

// Emissive HDR lightsaber color palette indexed by saber_colors_t (0..5).
inline PaletteEntry GetPalette( int colorIdx ) noexcept {
	switch ( colorIdx ) {
		case 0: // SABER_RED
			return { { 1.00f, 0.08f, 0.05f }, { 1.00f, 0.12f, 0.08f } };
		case 1: // SABER_ORANGE
			return { { 1.00f, 0.36f, 0.04f }, { 1.00f, 0.45f, 0.08f } };
		case 2: // SABER_YELLOW
			return { { 1.00f, 0.88f, 0.08f }, { 1.00f, 0.90f, 0.15f } };
		case 3: // SABER_GREEN
			return { { 0.10f, 1.00f, 0.22f }, { 0.15f, 1.00f, 0.25f } };
		case 4: // SABER_BLUE
			return { { 0.12f, 0.42f, 1.00f }, { 0.18f, 0.48f, 1.00f } };
		case 5: // SABER_PURPLE
			return { { 0.72f, 0.14f, 1.00f }, { 0.78f, 0.20f, 1.00f } };
		default: // Fallback blue
			return { { 0.12f, 0.42f, 1.00f }, { 0.18f, 0.48f, 1.00f } };
	}
}

// FX-14: Single deterministic flicker scalar per blade per frame in [0.92, 1.08].
// Keeps core width, HDR glow halo, and dynamic light intensity locked in phase.
inline float EvalFlicker( float timeSec, float seed ) noexcept {
	const float p1 = timeSec * 47.0f + seed * 11.3f;
	const float p2 = timeSec * 113.0f + seed * 29.7f;
	const float wave = 0.65f * std::sin( p1 ) + 0.35f * std::sin( p2 );
	return 1.0f + 0.07f * wave;
}

struct CapsuleQuad {
	float v[4][3];  // 0: hilt-left, 1: hilt-right, 2: tip-right, 3: tip-left
	float uv[4][2]; // u in [-1, 1], v in [-1, segLenNorm + 1]
	float params[4]; // x=coreRatio, y=segLenNorm, z=flicker, w=hiltFlare
};

inline bool BuildCapsuleQuad(
	const float origin[3],
	const float dirIn[3],
	float length,
	float radius,
	const float viewOrigin[3],
	float flicker,
	CapsuleQuad &out ) noexcept
{
	if ( length < 0.25f || radius <= 0.01f ) {
		return false;
	}

	const float dLen = std::sqrt( dirIn[0] * dirIn[0] + dirIn[1] * dirIn[1] + dirIn[2] * dirIn[2] );
	if ( dLen < 1e-5f ) {
		return false;
	}
	const float dir[3] = { dirIn[0] / dLen, dirIn[1] / dLen, dirIn[2] / dLen };

	const float mid[3] = {
		origin[0] + dir[0] * ( length * 0.5f ),
		origin[1] + dir[1] * ( length * 0.5f ),
		origin[2] + dir[2] * ( length * 0.5f )
	};

	const float toEye[3] = {
		viewOrigin[0] - mid[0],
		viewOrigin[1] - mid[1],
		viewOrigin[2] - mid[2]
	};

	// Side axis perpendicular to both blade axis and view direction.
	float side[3] = {
		dir[1] * toEye[2] - dir[2] * toEye[1],
		dir[2] * toEye[0] - dir[0] * toEye[2],
		dir[0] * toEye[1] - dir[1] * toEye[0]
	};
	float sLen = std::sqrt( side[0] * side[0] + side[1] * side[1] + side[2] * side[2] );

	// Degenerate view straight down the blade axis: pick a stable orthogonal axis.
	if ( sLen < 1e-4f ) {
		const bool useZ = std::fabs( dir[2] ) < 0.9f;
		const float ref[3] = { useZ ? 0.0f : 1.0f, 0.0f, useZ ? 1.0f : 0.0f };
		side[0] = dir[1] * ref[2] - dir[2] * ref[1];
		side[1] = dir[2] * ref[0] - dir[0] * ref[2];
		side[2] = dir[0] * ref[1] - dir[1] * ref[0];
		sLen = std::sqrt( side[0] * side[0] + side[1] * side[1] + side[2] * side[2] );
		if ( sLen < 1e-5f ) {
			return false;
		}
	}
	side[0] /= sLen;
	side[1] /= sLen;
	side[2] /= sLen;

	const float clampedFlicker = std::clamp( flicker, 0.80f, 1.25f );
	const float glowRadius = std::max( radius * 2.65f * clampedFlicker, 1.5f );
	const float pad = glowRadius;
	const float segLenNorm = length / glowRadius;
	const float coreRatio = std::clamp( ( radius * 0.34f ) / glowRadius, 0.08f, 0.35f );
	const float hiltFlare = std::clamp( 0.85f + 4.0f / std::max( length, 2.0f ), 0.85f, 2.2f );

	const float basePos[3] = {
		origin[0] - dir[0] * pad,
		origin[1] - dir[1] * pad,
		origin[2] - dir[2] * pad
	};
	const float tipPos[3] = {
		origin[0] + dir[0] * ( length + pad ),
		origin[1] + dir[1] * ( length + pad ),
		origin[2] + dir[2] * ( length + pad )
	};

	for ( int c = 0; c < 3; ++c ) {
		out.v[0][c] = basePos[c] - side[c] * glowRadius;
		out.v[1][c] = basePos[c] + side[c] * glowRadius;
		out.v[2][c] = tipPos[c] + side[c] * glowRadius;
		out.v[3][c] = tipPos[c] - side[c] * glowRadius;
	}

	out.uv[0][0] = -1.0f; out.uv[0][1] = -1.0f;
	out.uv[1][0] =  1.0f; out.uv[1][1] = -1.0f;
	out.uv[2][0] =  1.0f; out.uv[2][1] = segLenNorm + 1.0f;
	out.uv[3][0] = -1.0f; out.uv[3][1] = segLenNorm + 1.0f;

	out.params[0] = coreRatio;
	out.params[1] = segLenNorm;
	out.params[2] = clampedFlicker;
	out.params[3] = hiltFlare;
	return true;
}

} // namespace df3::saber

#endif // DF3_TR_SABER_H
