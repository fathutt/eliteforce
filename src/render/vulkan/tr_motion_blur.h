/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// FX-04: Cheap camera-only motion blur via Reversed-Z depth reprojection
// (currInvViewProj * prevViewProj, zero per-object velocity buffer).
// Pure C++20 header with zero Vulkan dependencies (tested in motion_blur_test).

#ifndef DF3_TR_MOTION_BLUR_H
#define DF3_TR_MOTION_BLUR_H

#include <algorithm>
#include <cmath>
#include <cstring>

namespace df3::motion_blur {

// 80-byte fragment push-constant block (fits inside 128B Vulkan minimum).
struct PushData {
	float currToPrev[16]; // column-major: prevViewProj * inverse(currViewProj)
	float strength;       // user intensity scalar (e.g. 0.5 default when enabled)
	float maxRadiusUV;    // clamped maximum blur radius in UV units
	float sampleCount;    // gather tap count (8.0)
	float minVelUV;       // deadzone below which static frames stay untouched
};

static_assert( sizeof( PushData ) == 80, "MotionBlur PushData must be 80 bytes" );

struct History {
	float prevViewProj[16] = {};
	bool valid = false;

	void Reset() noexcept {
		valid = false;
	}
};

// Column-major 4x4 matrix multiply: out = a * b (matches GLSL mat4 * mat4).
inline void MultiplyMat4( const float a[16], const float b[16], float out[16] ) noexcept {
	float tmp[16];
	for ( int col = 0; col < 4; ++col ) {
		for ( int row = 0; row < 4; ++row ) {
			tmp[col * 4 + row] =
				a[0 * 4 + row] * b[col * 4 + 0] +
				a[1 * 4 + row] * b[col * 4 + 1] +
				a[2 * 4 + row] * b[col * 4 + 2] +
				a[3 * 4 + row] * b[col * 4 + 3];
		}
	}
	std::memcpy( out, tmp, sizeof( tmp ) );
}

// Column-major 4x4 matrix inversion (exact cofactor expansion).
inline bool InvertMat4( const float m[16], float invOut[16] ) noexcept {
	double inv[16];
	double dm[16];
	for ( int i = 0; i < 16; ++i ) {
		dm[i] = static_cast<double>( m[i] );
	}

	inv[0] = dm[5]  * dm[10] * dm[15] - dm[5]  * dm[11] * dm[14] - dm[9]  * dm[6]  * dm[15] +
	         dm[9]  * dm[7]  * dm[14] + dm[13] * dm[6]  * dm[11] - dm[13] * dm[7]  * dm[10];
	inv[4] = -dm[4] * dm[10] * dm[15] + dm[4]  * dm[11] * dm[14] + dm[8]  * dm[6]  * dm[15] -
	         dm[8]  * dm[7]  * dm[14] - dm[12] * dm[6]  * dm[11] + dm[12] * dm[7]  * dm[10];
	inv[8] = dm[4]  * dm[9]  * dm[15] - dm[4]  * dm[11] * dm[13] - dm[8]  * dm[5]  * dm[15] +
	         dm[8]  * dm[7]  * dm[13] + dm[12] * dm[5]  * dm[11] - dm[12] * dm[7]  * dm[9];
	inv[12] = -dm[4]* dm[9]  * dm[14] + dm[4]  * dm[10] * dm[13] + dm[8]  * dm[5]  * dm[14] -
	         dm[8]  * dm[6]  * dm[13] - dm[12] * dm[5]  * dm[10] + dm[12] * dm[6]  * dm[9];

	inv[1] = -dm[1] * dm[10] * dm[15] + dm[1]  * dm[11] * dm[14] + dm[9]  * dm[2]  * dm[15] -
	         dm[9]  * dm[3]  * dm[14] - dm[13] * dm[2]  * dm[11] + dm[13] * dm[3]  * dm[10];
	inv[5] = dm[0]  * dm[10] * dm[15] - dm[0]  * dm[11] * dm[14] - dm[8]  * dm[2]  * dm[15] +
	         dm[8]  * dm[3]  * dm[14] + dm[12] * dm[2]  * dm[11] - dm[12] * dm[3]  * dm[10];
	inv[9] = -dm[0] * dm[9]  * dm[15] + dm[0]  * dm[11] * dm[13] + dm[8]  * dm[1]  * dm[15] -
	         dm[8]  * dm[3]  * dm[13] - dm[12] * dm[1]  * dm[11] + dm[12] * dm[3]  * dm[9];
	inv[13] = dm[0] * dm[9]  * dm[14] - dm[0]  * dm[10] * dm[13] - dm[8]  * dm[1]  * dm[14] +
	         dm[8]  * dm[2]  * dm[13] + dm[12] * dm[1]  * dm[10] - dm[12] * dm[2]  * dm[9];

	inv[2] = dm[1]  * dm[6]  * dm[15] - dm[1]  * dm[7]  * dm[14] - dm[5]  * dm[2]  * dm[15] +
	         dm[5]  * dm[3]  * dm[14] + dm[13] * dm[2]  * dm[7]  - dm[13] * dm[3]  * dm[6];
	inv[6] = -dm[0] * dm[6]  * dm[15] + dm[0]  * dm[7]  * dm[14] + dm[4]  * dm[2]  * dm[15] -
	         dm[4]  * dm[3]  * dm[14] - dm[12] * dm[2]  * dm[7]  + dm[12] * dm[3]  * dm[6];
	inv[10] = dm[0] * dm[5]  * dm[15] - dm[0]  * dm[7]  * dm[13] - dm[4]  * dm[1]  * dm[15] +
	         dm[4]  * dm[3]  * dm[13] + dm[12] * dm[1]  * dm[7]  - dm[12] * dm[3]  * dm[5];
	inv[14] = -dm[0]* dm[5]  * dm[14] + dm[0]  * dm[6]  * dm[13] + dm[4]  * dm[1]  * dm[14] -
	         dm[4]  * dm[2]  * dm[13] - dm[12] * dm[1]  * dm[6]  + dm[12] * dm[2]  * dm[5];

	inv[3] = -dm[1] * dm[6]  * dm[11] + dm[1]  * dm[7]  * dm[10] + dm[5]  * dm[2]  * dm[11] -
	         dm[5]  * dm[3]  * dm[10] - dm[9]  * dm[2]  * dm[7]  + dm[9]  * dm[3]  * dm[6];
	inv[7] = dm[0]  * dm[6]  * dm[11] - dm[0]  * dm[7]  * dm[10] - dm[4]  * dm[2]  * dm[11] +
	         dm[4]  * dm[3]  * dm[10] + dm[8]  * dm[2]  * dm[7]  - dm[8]  * dm[3]  * dm[6];
	inv[11] = -dm[0]* dm[5]  * dm[11] + dm[0]  * dm[7]  * dm[9]  + dm[4]  * dm[1]  * dm[11] -
	         dm[4]  * dm[3]  * dm[9]  - dm[8]  * dm[1]  * dm[7]  + dm[8]  * dm[3]  * dm[5];
	inv[15] = dm[0] * dm[5]  * dm[10] - dm[0]  * dm[6]  * dm[9]  - dm[4]  * dm[1]  * dm[10] +
	         dm[4]  * dm[2]  * dm[9]  + dm[8]  * dm[1]  * dm[6]  - dm[8]  * dm[2]  * dm[5];

	const double det = dm[0] * inv[0] + dm[1] * inv[4] + dm[2] * inv[8] + dm[3] * inv[12];
	if ( std::fabs( det ) < 1e-12 || !std::isfinite( det ) ) {
		return false;
	}

	const double invDet = 1.0 / det;
	for ( int i = 0; i < 16; ++i ) {
		invOut[i] = static_cast<float>( inv[i] * invDet );
	}
	return true;
}

// Updates camera history and builds the 80-byte reprojection push constant.
// Returns false on first frame, camera cut, singular matrix, or disabled strength.
inline bool BuildPushData(
	const float currViewProj[16],
	History &hist,
	bool resetCut,
	float strength,
	PushData &out ) noexcept
{
	if ( resetCut || !hist.valid ) {
		std::memcpy( hist.prevViewProj, currViewProj, sizeof( hist.prevViewProj ) );
		hist.valid = true;
		return false;
	}

	float currInv[16];
	const bool ok = InvertMat4( currViewProj, currInv );
	float reproject[16];
	if ( ok ) {
		MultiplyMat4( hist.prevViewProj, currInv, reproject );
	}

	std::memcpy( hist.prevViewProj, currViewProj, sizeof( hist.prevViewProj ) );

	if ( !ok || strength <= 0.001f ) {
		return false;
	}

	std::memcpy( out.currToPrev, reproject, sizeof( out.currToPrev ) );
	out.strength = std::clamp( strength, 0.0f, 1.5f ) * 0.5f;
	out.maxRadiusUV = 0.025f;
	out.sampleCount = 8.0f;
	out.minVelUV = 0.0004f;
	return true;
}

} // namespace df3::motion_blur

#endif // DF3_TR_MOTION_BLUR_H
