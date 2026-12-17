/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// FX-06: Spatial SMAA 1x analytical Area & Search LUT generators and quality
// presets (pure C++20, zero Vulkan dependencies, tested in smaa_lut_test).

#ifndef DF3_TR_SMAA_LUT_H
#define DF3_TR_SMAA_LUT_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3::smaa {

// 5x5 grid of 16x16 squared-distance tiles covering all crossing-edge patterns
// (e1, e2) in {0, 1, 2, 3, 4} x {0, 1, 2, 3, 4} -> 80x80 RGBA8 (RG used).
inline constexpr int kAreaTileSize = 16;
inline constexpr int kAreaGrid = 5;
inline constexpr int kAreaWidth = kAreaTileSize * kAreaGrid;   // 80
inline constexpr int kAreaHeight = kAreaTileSize * kAreaGrid;  // 80

// 16x16 RGBA8 (R used) search endpoint delta LUT indexed by 4-bit edge pair.
inline constexpr int kSearchWidth = 16;
inline constexpr int kSearchHeight = 16;

struct QualityParams {
	float threshold;       // luma edge detection threshold
	float maxSearchSteps;  // orthogonal edge trace steps
	float cornerRounding;  // 0..1 corner preservation factor
};

inline QualityParams GetQualityParams( int quality ) noexcept {
	switch ( std::clamp( quality, 0, 3 ) ) {
		case 0:  return { 0.15f,  4.0f, 0.00f }; // Low
		case 1:  return { 0.10f,  8.0f, 0.25f }; // Medium
		case 2:  return { 0.08f, 16.0f, 0.25f }; // High (default)
		default: return { 0.05f, 32.0f, 0.25f }; // Ultra
	}
}

// Analytical signed trapezoid coverage on [x, x+1] for the line joining
// (0, p1y) to (len, p2y). Positive area goes to top/left (r), negative to bottom/right (g).
inline void IntegrateTrapezoid( float x, float len, float p1y, float p2y, float &areaTop, float &areaBot ) noexcept {
	if ( len <= 1e-4f ) {
		areaTop = 0.0f;
		areaBot = 0.0f;
		return;
	}
	const float t0 = std::clamp( x / len, 0.0f, 1.0f );
	const float t1 = std::clamp( ( x + 1.0f ) / len, 0.0f, 1.0f );
	const float y0 = p1y + ( p2y - p1y ) * t0;
	const float y1 = p1y + ( p2y - p1y ) * t1;
	const float dx = ( t1 - t0 ) * len;

	if ( ( y0 >= 0.0f && y1 >= 0.0f ) || ( y0 <= 0.0f && y1 <= 0.0f ) ) {
		const float avg = 0.5f * ( y0 + y1 ) * dx;
		areaTop = ( avg > 0.0f ) ? avg : 0.0f;
		areaBot = ( avg < 0.0f ) ? -avg : 0.0f;
	} else {
		// Line crosses y = 0 inside this pixel cell: split into two triangles.
		const float frac = std::fabs( y0 ) / ( std::fabs( y0 ) + std::fabs( y1 ) );
		const float dx0 = dx * frac;
		const float dx1 = dx * ( 1.0f - frac );
		const float a0 = 0.5f * y0 * dx0;
		const float a1 = 0.5f * y1 * dx1;
		areaTop = ( a0 > 0.0f ? a0 : 0.0f ) + ( a1 > 0.0f ? a1 : 0.0f );
		areaBot = ( a0 < 0.0f ? -a0 : 0.0f ) + ( a1 < 0.0f ? -a1 : 0.0f );
	}
}

// Evaluates SMAA orthogonal edge coverage (areaTop, areaBot) for crossing-edge
// codes (e1, e2) in {0..4} at distances (left, right) from the edge endpoints.
// Code map per Jimenez et al.:
//   0 = no crossing, 1 = bottom crossing, 3 = top crossing, 4 = both crossings.
inline void EvalOrthoArea( int e1, int e2, float left, float right, float &outTop, float &outBot ) noexcept {
	const float len = left + right + 1.0f;
	outTop = 0.0f;
	outBot = 0.0f;

	// Helper: single half-ramp from y = sign*0.5 at distance 0 to y = 0 at half-span.
	auto evalHalf = [&]( float d, float span, float signY ) {
		float t = 0.0f, b = 0.0f;
		IntegrateTrapezoid( d, span, signY * 0.5f, 0.0f, t, b );
		outTop += t;
		outBot += b;
	};

	if ( e1 == 0 && e2 == 0 ) {
		return; // Straight uncrossed edge -> zero subpixel blend.
	}

	// Symmetric Z-shapes (one top crossing, one bottom crossing): full span linear ramp.
	if ( e1 == 1 && e2 == 3 ) {
		IntegrateTrapezoid( left, len, -0.5f, 0.5f, outTop, outBot );
		return;
	}
	if ( e1 == 3 && e2 == 1 ) {
		IntegrateTrapezoid( left, len, 0.5f, -0.5f, outTop, outBot );
		return;
	}

	// Single-sided L-shapes: linear ramp from 0.5 at the crossing end to 0 at midpoint.
	if ( e1 == 1 && e2 == 0 ) {
		evalHalf( left, len * 0.5f + 0.5f, -1.0f );
		return;
	}
	if ( e1 == 3 && e2 == 0 ) {
		evalHalf( left, len * 0.5f + 0.5f, 1.0f );
		return;
	}
	if ( e1 == 0 && e2 == 1 ) {
		evalHalf( right, len * 0.5f + 0.5f, -1.0f );
		return;
	}
	if ( e1 == 0 && e2 == 3 ) {
		evalHalf( right, len * 0.5f + 0.5f, 1.0f );
		return;
	}

	// U-shapes (same-side crossings at both ends): two half-span ramps meeting at center.
	if ( e1 == 1 && e2 == 1 ) {
		const float half = std::max( len * 0.5f, 1.0f );
		if ( left < right ) {
			evalHalf( left, half, -1.0f );
		} else {
			evalHalf( right, half, -1.0f );
		}
		return;
	}
	if ( e1 == 3 && e2 == 3 ) {
		const float half = std::max( len * 0.5f, 1.0f );
		if ( left < right ) {
			evalHalf( left, half, 1.0f );
		} else {
			evalHalf( right, half, 1.0f );
		}
		return;
	}

	// T-junction / dual crossings (code 4): conservative half-weight blend on the non-4 side.
	if ( e1 == 4 && e2 == 1 ) {
		evalHalf( right, len * 0.5f + 0.5f, -0.5f );
	} else if ( e1 == 4 && e2 == 3 ) {
		evalHalf( right, len * 0.5f + 0.5f, 0.5f );
	} else if ( e2 == 4 && e1 == 1 ) {
		evalHalf( left, len * 0.5f + 0.5f, -0.5f );
	} else if ( e2 == 4 && e1 == 3 ) {
		evalHalf( left, len * 0.5f + 0.5f, 0.5f );
	}
}

// Fills an 80x80 RGBA8 buffer with the analytical SMAA Area LUT (R = top/left, G = bottom/right).
inline void BuildAreaLutRgba8( uint8_t outRgba[kAreaWidth * kAreaHeight * 4] ) noexcept {
	for ( int e2 = 0; e2 < kAreaGrid; ++e2 ) {
		for ( int e1 = 0; e1 < kAreaGrid; ++e1 ) {
			for ( int y = 0; y < kAreaTileSize; ++y ) {
				const float right = static_cast<float>( y * y );
				for ( int x = 0; x < kAreaTileSize; ++x ) {
					const float left = static_cast<float>( x * x );
					float aTop = 0.0f, aBot = 0.0f;
					EvalOrthoArea( e1, e2, left, right, aTop, aBot );

					const int px = e1 * kAreaTileSize + x;
					const int py = e2 * kAreaTileSize + y;
					const int idx = ( py * kAreaWidth + px ) * 4;
					outRgba[idx + 0] = static_cast<uint8_t>( std::clamp( aTop, 0.0f, 1.0f ) * 255.0f + 0.5f );
					outRgba[idx + 1] = static_cast<uint8_t>( std::clamp( aBot, 0.0f, 1.0f ) * 255.0f + 0.5f );
					outRgba[idx + 2] = 0;
					outRgba[idx + 3] = 255;
				}
			}
		}
	}
}

// Fills a 16x16 RGBA8 Search LUT mapping (activeLeft4, activeRight4) endpoint bits to span delta (0..2).
inline void BuildSearchLutRgba8( uint8_t outRgba[kSearchWidth * kSearchHeight * 4] ) noexcept {
	for ( int y = 0; y < kSearchHeight; ++y ) {
		for ( int x = 0; x < kSearchWidth; ++x ) {
			// Bit 0: inner edge active, bit 1: outer edge active.
			uint8_t delta = 0;
			if ( ( x & 1 ) != 0 ) {
				delta = ( ( x & 2 ) != 0 && ( y & 1 ) == 0 ) ? 2 : 1;
			}
			const int idx = ( y * kSearchWidth + x ) * 4;
			outRgba[idx + 0] = delta;
			outRgba[idx + 1] = 0;
			outRgba[idx + 2] = 0;
			outRgba[idx + 3] = 255;
		}
	}
}

} // namespace df3::smaa

#endif // DF3_TR_SMAA_LUT_H
