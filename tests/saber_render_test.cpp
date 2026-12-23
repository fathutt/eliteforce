/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// MIG-19 (+ FX-14, ENG-31) unit tests: HDR lightsaber palette, single-scalar
// flicker, and monolithic seamless 3D capsule mesh geometry.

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
	CHECK( GetPalette( 0 ).auraRgb[0] > GetPalette( 0 ).auraRgb[2] * 5.0f );
	CHECK( GetPalette( 4 ).auraRgb[2] > GetPalette( 4 ).auraRgb[0] * 5.0f );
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

	// 3. Slim blade radii proportions (no oversized 7.4u glow log).
	{
		const BladeShellRadii r = ComputeBladeRadii( 2.6f, 1.0f );
		CHECK( r.coreRadius > 0.7f && r.coreRadius < 1.2f );
		CHECK( r.sheathRadius > r.coreRadius * 1.4f && r.sheathRadius < r.coreRadius * 2.2f );
		CHECK( r.haloRadius > r.sheathRadius && r.haloRadius < 3.6f );
	}

	// 4. Monolithic 3D capsule mesh: single continuous indexed surface, valid unit
	//    outward normals, C1-smooth rounded tip, non-flat 3D cross-section end-on.
	{
		const float origin[3] = { 10.0f, -5.0f, 2.0f };
		const float dir[3]    = { 0.0f, 0.0f, 1.0f };
		const float length    = 40.0f;
		const float radius    = 0.95f;

		CapsuleMesh m{};
		CHECK( !BuildCapsuleMesh( origin, dir, 0.1f, radius, m ) );
		CHECK( !BuildCapsuleMesh( origin, dir, length, 0.0f, m ) );
		CHECK( BuildCapsuleMesh( origin, dir, length, radius, m ) );
		CHECK( m.numVerts == kCapsuleMaxVerts );
		CHECK( m.numIndices == kCapsuleMaxIndices );
		CHECK( ( m.numIndices % 3 ) == 0 );

		// All triangle indices must be strictly in-bounds and non-degenerate.
		for ( int i = 0; i < m.numIndices; i += 3 ) {
			const uint32_t i0 = m.indices[i];
			const uint32_t i1 = m.indices[i + 1];
			const uint32_t i2 = m.indices[i + 2];
			CHECK( i0 < (uint32_t)m.numVerts && i1 < (uint32_t)m.numVerts && i2 < (uint32_t)m.numVerts );
			CHECK( i0 != i1 && i1 != i2 && i0 != i2 );
		}

		// Every vertex must have a unit-length outward normal and finite coordinates.
		float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f, minZ = 1e9f, maxZ = -1e9f;
		for ( int v = 0; v < m.numVerts; ++v ) {
			const float nx = m.normal[v][0], ny = m.normal[v][1], nz = m.normal[v][2];
			const float nLen = std::sqrt( nx * nx + ny * ny + nz * nz );
			CHECK( std::fabs( nLen - 1.0f ) < 1e-3f );
			CHECK( m.axialT[v] >= 0.0f && m.axialT[v] <= 1.0f );
			if ( m.pos[v][0] < minX ) minX = m.pos[v][0];
			if ( m.pos[v][0] > maxX ) maxX = m.pos[v][0];
			if ( m.pos[v][1] < minY ) minY = m.pos[v][1];
			if ( m.pos[v][1] > maxY ) maxY = m.pos[v][1];
			if ( m.pos[v][2] < minZ ) minZ = m.pos[v][2];
			if ( m.pos[v][2] > maxZ ) maxZ = m.pos[v][2];
		}

		// True 3D cross-section: full ~2*radius width in BOTH X and Y (never flat end-on!).
		CHECK( std::fabs( ( maxX - minX ) - 2.0f * radius ) < 0.08f );
		CHECK( std::fabs( ( maxY - minY ) - 2.0f * radius ) < 0.08f );
		CHECK( std::fabs( maxZ - ( origin[2] + length ) ) < 0.02f );
		CHECK( minZ < origin[2] );

		// Tip pole sits at exact tip with normal aligned to +dir; emitter pole aligned to -dir.
		const int tipPole = m.numVerts - 1;
		CHECK( std::fabs( m.pos[tipPole][2] - ( origin[2] + length ) ) < 1e-3f );
		CHECK( m.normal[tipPole][2] > 0.999f );
		CHECK( m.normal[0][2] < -0.999f );

		// Monolithic continuity: ring radii along tip smoothly shrink monotonically to 0
		// with no abrupt step discontinuity (no "bolted-on" cap).
		float prevR = radius * 1.1f;
		for ( int r = 2; r < kCapsuleRings; ++r ) {
			const int v = 1 + r * kCapsuleSlices;
			const float dx = m.pos[v][0] - origin[0];
			const float dy = m.pos[v][1] - origin[1];
			const float ringR = std::sqrt( dx * dx + dy * dy );
			CHECK( ringR <= prevR + 1e-4f );
			CHECK( ringR > 0.01f );
			prevR = ringR;
		}
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "saber_render_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "saber_render_test: PASS\n" );
	return 0;
}
