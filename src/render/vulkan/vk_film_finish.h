/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// P4-2 (ENG-33): Pure C++20 35mm film-finish parameter packing and invariants
// (Kodak 5247 halation + 1/4 Pro-Mist, 24Hz dual-scale grain, neutral-black
// film grade, ultrawide-safe elliptical vignette, periphery-only chromatic
// aberration). Zero Vulkan dependencies (unit-tested in vk_film_finish_test.cpp).

#ifndef DF3_RENDER_VULKAN_VK_FILM_FINISH_H
#define DF3_RENDER_VULKAN_VK_FILM_FINISH_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3::film {

struct FilmFinishInput {
	int mode = 1;               // 0 = off, 1 = subtle (default), 2 = cinema
	float halation = 0.35f;     // 0..1.5
	float grain = 0.24f;        // 0..1.0
	float grade = 0.35f;        // 0..1.0
	float vignette = 0.18f;     // 0..1.0
	float chromatic = 0.12f;    // 0..1.0
	int width = 1280;
	int height = 720;
	float timeSec = 0.0f;
	float exposure = 1.0f;
	bool laGoggles = false;
	bool hasBloom = false;
	bool toneMapActive = true;
	bool debugViewActive = false;
	// ENG-55: 3D .cube LUT color grading (0 = off / identity bypass).
	float lutIntensity = 0.0f;
	float lutBlend = 0.0f;
	float lutSizeA = 16.0f;
	float lutSizeB = 16.0f;
	// ENG-59: Ordered dithering mode (0 = off, 1 = subtle anti-banding, 2 = Bayer 7-bit, 3 = Bayer 6-bit).
	int ditherMode = 0;
};

// Matches the 80-byte push constant block in assets/shaders/glsl/tonemap.frag.
struct alignas( 16 ) TonemapPushConstants {
	float tonemap[4] = { 1.0f, 0.0f, 0.0f, 0.0f }; // exposure, laGoggles, laTime, hasBloom
	float filmA[4]   = { 0.0f, 0.0f, 0.0f, 0.0f }; // halation, grain, grade, vignette
	float filmB[4]   = { 0.0f, 1.0f, 0.0f, 0.0f }; // chromatic, vigXScale, invW, invH
	float filmC[4]   = { 0.0f, 0.0f, 1.0f, 0.0f }; // filmMaster, grainFrame, aspect, lutIntensity
	float filmD[4]   = { 0.0f, 16.0f, 16.0f, 0.0f }; // lutBlend, lutSizeA, lutSizeB, ditherMode
};
static_assert( sizeof( TonemapPushConstants ) == 80, "TonemapPushConstants must be 80 bytes" );

inline float Smoothstep( float edge0, float edge1, float x ) noexcept {
	const float denom = edge1 - edge0;
	if ( std::fabs( denom ) < 1e-6f ) {
		return ( x >= edge1 ) ? 1.0f : 0.0f;
	}
	const float t = std::clamp( ( x - edge0 ) / denom, 0.0f, 1.0f );
	return t * t * ( 3.0f - 2.0f * t );
}

// Keep standard elliptical vignette on <= 16:9 displays, and gently compress the
// horizontal radius on 21:9 / 32:9 ultrawides so side edges never tunnel to black.
inline float ComputeUltrawideVignetteXScale( float aspect ) noexcept {
	constexpr float kBaseAspect = 1.85f;
	if ( aspect <= kBaseAspect ) {
		return 1.0f;
	}
	return std::sqrt( kBaseAspect / aspect );
}

inline TonemapPushConstants BuildTonemapPush( const FilmFinishInput &in ) noexcept {
	const int w = std::max( 1, in.width );
	const int h = std::max( 1, in.height );
	const float aspect = static_cast<float>( w ) / static_cast<float>( h );

	TonemapPushConstants out{};
	out.tonemap[0] = in.exposure;
	out.tonemap[1] = in.laGoggles ? 1.0f : 0.0f;
	out.tonemap[2] = in.timeSec;
	out.tonemap[3] = in.hasBloom ? 1.0f : 0.0f;

	out.filmB[1] = ComputeUltrawideVignetteXScale( aspect );
	out.filmB[2] = 1.0f / static_cast<float>( w );
	out.filmB[3] = 1.0f / static_cast<float>( h );
	out.filmC[2] = aspect;

	if ( in.toneMapActive && !in.debugViewActive && in.lutIntensity > 0.0001f ) {
		out.filmC[3] = std::clamp( in.lutIntensity, 0.0f, 1.0f );
		out.filmD[0] = std::clamp( in.lutBlend, 0.0f, 1.0f );
		out.filmD[1] = std::max( 2.0f, in.lutSizeA );
		out.filmD[2] = std::max( 2.0f, in.lutSizeB );
	}
	if ( in.toneMapActive && !in.debugViewActive && in.ditherMode > 0 ) {
		out.filmD[3] = static_cast<float>( std::clamp( in.ditherMode, 0, 3 ) );
	}

	if ( in.mode <= 0 || !in.toneMapActive || in.debugViewActive ) {
		out.filmC[0] = 0.0f;
		return out;
	}

	const float presetScale = ( in.mode >= 2 ) ? 1.40f : 1.0f;
	out.filmA[0] = std::clamp( in.halation * presetScale, 0.0f, 1.5f );
	out.filmA[1] = std::clamp( in.grain * presetScale, 0.0f, 1.0f );
	out.filmA[2] = std::clamp( in.grade * presetScale, 0.0f, 1.0f );
	out.filmA[3] = std::clamp( in.vignette * presetScale, 0.0f, 1.0f );
	out.filmB[0] = std::clamp( in.chromatic * presetScale, 0.0f, 1.0f );
	out.filmC[0] = 1.0f;
	out.filmC[1] = std::floor( std::max( 0.0f, in.timeSec ) * 24.0f );
	return out;
}

// Exact CPU mirror of the neutral-black film grade in tonemap.frag so unit tests
// verify the neutral black point invariant without requiring a GPU context.
inline void EvalFilmGradeNeutralCheck(
	const float rgbIn[3],
	float gradeStrength,
	float rgbOut[3] ) noexcept
{
	const float g = std::clamp( gradeStrength, 0.0f, 1.0f );
	if ( g <= 0.0f ) {
		rgbOut[0] = rgbIn[0];
		rgbOut[1] = rgbIn[1];
		rgbOut[2] = rgbIn[2];
		return;
	}

	float sh[3];
	for ( int c = 0; c < 3; ++c ) {
		const float v = std::clamp( rgbIn[c], 0.0f, 1.0f );
		const float hiEx = std::max( v - 0.65f, 0.0f );
		sh[c] = v - hiEx * hiEx * ( 0.45f * g );
	}

	const float luma = 0.2126f * sh[0] + 0.7152f * sh[1] + 0.0722f * sh[2];
	const float sat = 1.0f - 0.18f * g;
	float gr[3];
	for ( int c = 0; c < 3; ++c ) {
		gr[c] = luma + ( sh[c] - luma ) * sat;
	}

	// Strictly zero split-toning below sRGB luma 0.06 so blacks remain neutral.
	const float midW = Smoothstep( 0.06f, 0.28f, luma ) * ( 1.0f - Smoothstep( 0.48f, 0.85f, luma ) );
	const float hiW  = Smoothstep( 0.42f, 0.88f, luma );

	const float midCool[3] = { 0.975f, 0.992f, 1.022f };
	const float hiWarm[3]  = { 1.028f, 1.008f, 0.968f };
	for ( int c = 0; c < 3; ++c ) {
		float t = 1.0f + ( midCool[c] - 1.0f ) * ( midW * g );
		t = t + ( hiWarm[c] - t ) * ( hiW * g );
		rgbOut[c] = std::clamp( gr[c] * t, 0.0f, 1.0f );
	}
}

} // namespace df3::film

#endif // DF3_RENDER_VULKAN_VK_FILM_FINISH_H
