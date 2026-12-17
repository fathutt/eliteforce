/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// UI-69: Pure-math Dual Kawase (Marius Bjorge, SIGGRAPH 2015) backdrop blur
// pyramid arithmetic and upper chain-length clamp for high-resolution (4K+)
// viewports. Zero Vulkan dependencies so tests/backdrop_blur_test.cpp can
// verify chain dimensions, half-pixel offsets, and 4K VRAM bounds directly.

#ifndef DF3_VK_BACKDROP_BLUR_H
#define DF3_VK_BACKDROP_BLUR_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3::backdrop_blur {

constexpr uint32_t kMaxLevels = 5u;
constexpr uint32_t kBytesPerPixelRgba8 = 4u;

struct Level {
	uint32_t width = 0;
	uint32_t height = 0;
	float    invWidth = 0.0f;
	float    invHeight = 0.0f;
};

struct Chain {
	uint32_t levelCount = 0;
	uint32_t downsamplePasses = 0;
	uint32_t upsamplePasses = 0;
	float    offset = 1.0f;
	uint64_t approxVramBytes = 0;
	Level    levels[kMaxLevels] = {};
};

// Compute the Dual Kawase downsample/upsample pyramid for a viewport of size
// (srcWidth, srcHeight). Level 0 is half-res (floor(w/2), floor(h/2)) and each
// subsequent level halves both dimensions, clamped at kMaxLevels so 4K
// (3840x2160) stays bounded in both pass count and VRAM (~10.6 MB in RGBA8).
inline Chain ComputeChain(
	uint32_t srcWidth,
	uint32_t srcHeight,
	float strength,
	uint32_t maxLevels = kMaxLevels ) noexcept
{
	Chain out{};
	if ( srcWidth < 2u || srcHeight < 2u || strength <= 0.0f || maxLevels == 0u ) {
		return out;
	}

	const uint32_t cap = std::min( maxLevels, kMaxLevels );
	const float clampedStrength = std::clamp( strength, 0.0f, 2.0f );

	// Target levels scale mildly with vertical resolution so 720p..4K feel
	// visually consistent while staying strictly <= cap (4K clamp).
	uint32_t desired = 3u;
	if ( srcHeight >= 1080u ) {
		desired = 4u;
	}
	if ( srcHeight >= 2000u ) {
		desired = 5u;
	}
	desired = std::min( desired, cap );

	uint32_t w = srcWidth;
	uint32_t h = srcHeight;
	uint64_t bytes = 0;

	for ( uint32_t i = 0; i < desired; ++i ) {
		const uint32_t nw = std::max( 1u, w / 2u );
		const uint32_t nh = std::max( 1u, h / 2u );
		if ( i > 0u && nw < 2u && nh < 2u ) {
			break;
		}
		w = nw;
		h = nh;
		out.levels[out.levelCount].width = w;
		out.levels[out.levelCount].height = h;
		out.levels[out.levelCount].invWidth = 1.0f / static_cast<float>( w );
		out.levels[out.levelCount].invHeight = 1.0f / static_cast<float>( h );
		bytes += static_cast<uint64_t>( w ) * static_cast<uint64_t>( h ) * kBytesPerPixelRgba8;
		out.levelCount++;
		if ( w <= 2u && h <= 2u ) {
			break;
		}
	}

	out.downsamplePasses = out.levelCount;
	// (levelCount - 1) internal upsamples back to level 0, plus 1 final composite to full-res.
	out.upsamplePasses = out.levelCount;
	out.offset = 0.5f + 0.75f * clampedStrength;
	out.approxVramBytes = bytes;
	return out;
}

} // namespace df3::backdrop_blur

#endif // DF3_VK_BACKDROP_BLUR_H
