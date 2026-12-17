/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// MIG-01: Fullscreen underwater post-pass parameter packing (Beer-Lambert
// depth absorption, subtle dual-octave UV warp, and .dfm LiquidParams).
// Pure C++20 header with zero Vulkan dependencies (tested in underwater_test).

#ifndef DF3_TR_UNDERWATER_H
#define DF3_TR_UNDERWATER_H

#include "asset/dfm.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3::underwater {

// Matches CONTENTS_LAVA / CONTENTS_WATER / CONTENTS_SLIME in surfaceflags.h.
inline constexpr int kContentsLava  = 0x00000002;
inline constexpr int kContentsWater = 0x00000004;
inline constexpr int kContentsSlime = 0x00020000;
inline constexpr int kContentsAnyLiquid = kContentsLava | kContentsWater | kContentsSlime;

// 64-byte fragment push-constant block (fits comfortably in 128B Vulkan minimum).
struct PushData {
	float projB;
	float projC;
	float timeSec;
	float warpAmp;

	float absorbR;
	float absorbG;
	float absorbB;
	float hasDepth;

	float deepR;
	float deepG;
	float deepB;
	float emissiveStrength;

	float emisR;
	float emisG;
	float emisB;
	float pad0;
};

static_assert( sizeof( PushData ) == 64, "Underwater PushData must be 64 bytes" );

inline dfm::LiquidKind KindFromContents( int viewContents ) noexcept {
	if ( viewContents & kContentsLava ) {
		return dfm::LiquidKind::Lava;
	}
	if ( viewContents & kContentsSlime ) {
		return dfm::LiquidKind::Slime;
	}
	return dfm::LiquidKind::Water;
}

inline bool BuildPushData(
	int viewContents,
	const dfm::LiquidParams &lp,
	float timeSec,
	const float projMatrix[16],
	bool depthAvailable,
	PushData &out ) noexcept
{
	if ( ( viewContents & kContentsAnyLiquid ) == 0 ) {
		return false;
	}

	float projB = 0.0f;
	float projC = 0.0f;
	if ( projMatrix && std::fabs( projMatrix[11] ) > 1e-6f ) {
		projB = -projMatrix[10] / projMatrix[11];
		projC = -projMatrix[14] / projMatrix[11];
	} else {
		depthAvailable = false;
	}

	const float clarity = std::max( lp.clarity, 12.0f );
	const float invClarity = 1.0f / clarity;
	// Subtle screen-space UV distortion replacing the legacy +/-1 deg FOV sine warp.
	const float warpAmp = std::clamp( 0.0028f + lp.refract * 0.0022f, 0.0015f, 0.0065f );

	out.projB = projB;
	out.projC = projC;
	out.timeSec = timeSec * std::max( lp.waveSpeed, 0.25f );
	out.warpAmp = warpAmp;

	out.absorbR = std::max( lp.absorb[0], 0.0f ) * invClarity;
	out.absorbG = std::max( lp.absorb[1], 0.0f ) * invClarity;
	out.absorbB = std::max( lp.absorb[2], 0.0f ) * invClarity;
	out.hasDepth = depthAvailable ? 1.0f : 0.0f;

	out.deepR = std::max( lp.deepColor[0], 0.0f );
	out.deepG = std::max( lp.deepColor[1], 0.0f );
	out.deepB = std::max( lp.deepColor[2], 0.0f );
	out.emissiveStrength = std::max( lp.emissiveContrast, 0.0f );

	out.emisR = std::max( lp.emissive[0], 0.0f );
	out.emisG = std::max( lp.emissive[1], 0.0f );
	out.emisB = std::max( lp.emissive[2], 0.0f );
	out.pad0 = 0.0f;
	return true;
}

} // namespace df3::underwater

#endif // DF3_TR_UNDERWATER_H
