/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// MIG-19 (+ FX-14) unit tests: HDR lightsaber palette, single-scalar flicker,
// and capsule quad geometry builder.

#include "render/vulkan/tr_saber.h"

#include <cmath>
#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL line %d: %s\n", __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

int main() {
	using namespace df3::saber;

	// 1. All 6 canonical saber colors have positive, distinct linear RGB entries.
	for ( int c = 0; c < 6; ++c ) {
		const PaletteEntry p = GetPalette( c );
		CHECK( p.auraRgb[0] >= 0.0f && p.auraRgb[1] >= 0.0f && p.auraRgb[2] >= 0.0f );
		CHECK( p.auraRgb[0] + p.auraRgb[1] + p.auraRgb[2] > 0.8f );
		CHECK( p.dlightRgb[0] + p.dlightRgb[1] + p.dlightRgb[2] > 0.8f );
	}
	// Red vs Blue dominance sanity.
	CHECK( GetPalette( 0 ).auraRgb[0] > GetPalette( 0 ).auraRgb[2] * 5.0f );
	CHECK( GetPalette( 4 ).auraRgb[2] > GetPalette( 4 ).auraRgb[0] * 5.0f );
	// Green dominance sanity.
	CHECK( GetPalette( 3 ).auraRgb[1] > GetPalette( 3 ).auraRgb[0] * 5.0f );

	// 2. Single deterministic flicker scalar stays tightly bounded and deterministic.
	{
		const float fA = EvalFlicker( 12.345f, 2.0f );
		const float fB = EvalFlicker( 12.345f, 2.0f );
		CHECK( fA == fB );
		float minF = 10.0f, maxF = -10.0f;
		for ( int i = 0; i < 1000; ++i ) {
			const float f = EvalFlicker( i * 0.013f, 1.5f );
			if ( f < minF ) minF = f;
			if ( f > maxF ) maxF = f;
		}
		CHECK( minF >= 0.90f && maxF <= 1.10f );
		CHECK( maxF - minF > 0.05f );
	}

	// 3. Capsule quad geometry: normal view, degenerate head-on view, and short blade rejection.
	{
		const float origin[3] = { 0.0f, 0.0f, 0.0f };
		const float dir[3] = { 0.0f, 0.0f, 1.0f };
		const float eyeSide[3] = { 100.0f, 0.0f, 20.0f };
		const float eyeHeadOn[3] = { 0.0f, 0.0f, 100.0f };

		CapsuleQuad q{};
		CHECK( !BuildCapsuleQuad( origin, dir, 0.1f, 2.5f, eyeSide, 1.0f, q ) );
		CHECK( BuildCapsuleQuad( origin, dir, 40.0f, 2.5f, eyeSide, 1.02f, q ) );
		CHECK( q.params[0] > 0.08f && q.params[0] < 0.35f );
		CHECK( q.params[1] > 4.0f );
		CHECK( q.uv[0][0] == -1.0f && q.uv[1][0] == 1.0f );
		CHECK( q.uv[2][1] > q.params[1] );

		// Width across hilt must be strictly positive (~2 * glowRadius).
		const float dx = q.v[1][0] - q.v[0][0];
		const float dy = q.v[1][1] - q.v[0][1];
		const float dz = q.v[1][2] - q.v[0][2];
		const float width = std::sqrt( dx * dx + dy * dy + dz * dz );
		CHECK( width > 10.0f && width < 20.0f );

		// Degenerate view directly along blade axis still produces finite non-zero quad.
		CapsuleQuad qDeg{};
		CHECK( BuildCapsuleQuad( origin, dir, 40.0f, 2.5f, eyeHeadOn, 1.0f, qDeg ) );
		const float ddx = qDeg.v[1][0] - qDeg.v[0][0];
		const float ddy = qDeg.v[1][1] - qDeg.v[0][1];
		const float ddz = qDeg.v[1][2] - qDeg.v[0][2];
		CHECK( std::sqrt( ddx * ddx + ddy * ddy + ddz * ddz ) > 10.0f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "saber_render_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
