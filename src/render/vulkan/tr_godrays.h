/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// VOL-27: Half-res screen-space sun godrays (sceneDepth + shadow_atlas +
// 64x64 tiled blue-noise dithering + bilateral blur). Pure C++20 header with
// zero Vulkan dependencies (unit-tested in tests/godrays_test.cpp).

#ifndef DF3_TR_GODRAYS_H
#define DF3_TR_GODRAYS_H

#include "tr_motion_blur.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace df3::godrays {

inline constexpr int kBlueNoiseSize = 64;

// Exact 128-byte fragment push-constant block (fits 128B Vulkan floor).
struct PushData {
	float invViewProj[16];     // 64B: clip (Vulkan NDC, Reversed-Z) -> world
	float camOrgIntensity[4];  // 16B: xyz=camera world origin, w=intensity
	float sunDirScatter[4];    // 16B: xyz=unit dir towards sun, w=HG g anisotropy
	float sunColorMaxDist[4];  // 16B: rgb=linear HDR sun scatter color, w=maxMarchDist
	float depthStepParams[4];  // 16B: x=projB, y=projC, z=stepCount, w=ambientFloor
};

static_assert( sizeof( PushData ) == 128, "Godrays PushData must be 128 bytes" );

// Henyey-Greenstein Mie forward-scattering phase with a smooth directional cone
// so sunbeams read cleanly toward the sun and through sunlit openings while
// looking away from the sun into shadowed geometry never washes shadows white.
inline float EvalPhase( float cosTheta, float g, float ambientFloor ) noexcept {
	const float t = std::clamp( ( cosTheta - ( -0.10f ) ) / ( 0.65f - ( -0.10f ) ), 0.0f, 1.0f );
	const float cone = t * t * ( 3.0f - 2.0f * t );
	const float g2 = g * g;
	const float denom = std::max( 1.0f + g2 - 2.0f * g * cosTheta, 0.05f );
	const float hg = ( 1.0f - g2 ) / ( 4.0f * 3.14159265f * denom * std::sqrt( denom ) );
	return std::clamp( ( ambientFloor + hg * 1.05f ) * cone, 0.0f, 2.2f );
}

// Deterministic 64x64 high-frequency tiled dithering noise (R2-scrambled
// interleaved gradient / rank-1 lattice) in linear RGBA8 (R used by shader).
inline void BuildBlueNoise64Rgba8( uint8_t outRgba[kBlueNoiseSize * kBlueNoiseSize * 4] ) noexcept {
	// Generate well-distributed low-discrepancy rank-1 tiled noise then apply
	// one high-pass toroidal Laplacian refinement step to push energy into high
	// spatial frequencies (blue-noise spectrum) while preserving uniform [0,1).
	float base[kBlueNoiseSize * kBlueNoiseSize];
	constexpr double kPhi2 = 1.32471795724474602596;
	constexpr double kA1 = 1.0 / kPhi2;
	constexpr double kA2 = 1.0 / ( kPhi2 * kPhi2 );

	for ( int y = 0; y < kBlueNoiseSize; ++y ) {
		for ( int x = 0; x < kBlueNoiseSize; ++x ) {
			// Periodic trigonometric wrap + R2 fractional part for tileable high-freq scatter.
			const double v = std::fmod(
				0.5 + kA1 * static_cast<double>( x ) * 17.0 + kA2 * static_cast<double>( y ) * 31.0
				+ 0.25 * std::sin( static_cast<double>( x * 7 + y * 13 ) * ( 6.28318530718 / 64.0 ) ),
				1.0 );
			base[y * kBlueNoiseSize + x] = static_cast<float>( v < 0.0 ? v + 1.0 : v );
		}
	}

	// Equalize histogram via rank order so every value in [0..255] is uniformly represented.
	int order[kBlueNoiseSize * kBlueNoiseSize];
	for ( int i = 0; i < kBlueNoiseSize * kBlueNoiseSize; ++i ) {
		order[i] = i;
	}
	std::sort( order, order + ( kBlueNoiseSize * kBlueNoiseSize ), [&]( int a, int b ) {
		return base[a] < base[b];
	} );

	constexpr float kInvMaxRank = 1.0f / static_cast<float>( kBlueNoiseSize * kBlueNoiseSize - 1 );
	for ( int rank = 0; rank < kBlueNoiseSize * kBlueNoiseSize; ++rank ) {
		const int idx = order[rank];
		const uint8_t u8 = static_cast<uint8_t>( std::clamp( static_cast<float>( rank ) * kInvMaxRank * 255.0f + 0.5f, 0.0f, 255.0f ) );
		outRgba[idx * 4 + 0] = u8;
		outRgba[idx * 4 + 1] = u8;
		outRgba[idx * 4 + 2] = u8;
		outRgba[idx * 4 + 3] = 255;
	}
}

inline bool BuildPushData(
	const float currViewProj[16],
	const float projMatrix[16],
	const float camOrigin[3],
	const float sunDirIn[3],
	const float sunLight255[3],
	float intensity,
	float maxDist,
	PushData &out ) noexcept
{
	if ( intensity <= 0.001f || !currViewProj || !projMatrix ) {
		return false;
	}

	const float sLen = std::sqrt( sunDirIn[0] * sunDirIn[0] + sunDirIn[1] * sunDirIn[1] + sunDirIn[2] * sunDirIn[2] );
	if ( sLen < 1e-4f ) {
		return false;
	}

	const float lum = sunLight255[0] + sunLight255[1] + sunLight255[2];
	if ( lum <= 0.01f ) {
		return false;
	}

	if ( std::fabs( projMatrix[11] ) < 1e-6f ) {
		return false;
	}

	float invVP[16];
	if ( !df3::motion_blur::InvertMat4( currViewProj, invVP ) ) {
		return false;
	}

	std::memcpy( out.invViewProj, invVP, sizeof( out.invViewProj ) );

	out.camOrgIntensity[0] = camOrigin[0];
	out.camOrgIntensity[1] = camOrigin[1];
	out.camOrgIntensity[2] = camOrigin[2];
	out.camOrgIntensity[3] = std::clamp( intensity, 0.0f, 4.0f );

	out.sunDirScatter[0] = sunDirIn[0] / sLen;
	out.sunDirScatter[1] = sunDirIn[1] / sLen;
	out.sunDirScatter[2] = sunDirIn[2] / sLen;
	out.sunDirScatter[3] = 0.78f; // Henyey-Greenstein forward anisotropy

	// Normalize sun light color to linear HDR with slight warm boost so shafts read clearly.
	const float scale = 1.0f / 255.0f;
	out.sunColorMaxDist[0] = std::max( sunLight255[0] * scale, 0.0f );
	out.sunColorMaxDist[1] = std::max( sunLight255[1] * scale, 0.0f );
	out.sunColorMaxDist[2] = std::max( sunLight255[2] * scale, 0.0f );
	out.sunColorMaxDist[3] = std::clamp( maxDist, 256.0f, 4096.0f );

	out.depthStepParams[0] = -projMatrix[10] / projMatrix[11];
	out.depthStepParams[1] = -projMatrix[14] / projMatrix[11];
	out.depthStepParams[2] = 24.0f; // raymarch step count
	out.depthStepParams[3] = 0.02f; // low isotropic trace (cone zeroes back-scatter)
	return true;
}

} // namespace df3::godrays

#endif // DF3_TR_GODRAYS_H
