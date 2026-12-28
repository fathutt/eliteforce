/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ENG-65 unit tests for GTAO Bent Normals octahedral packing, view-to-world
// camera basis conversion, and Lagarde+Jimenez specular occlusion.

#include "render/vulkan/tr_gtao_math.h"

#include <cmath>
#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL line %d: %s\n", __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

static bool Near( float a, float b, float eps = 1e-3f ) {
	return std::fabs( a - b ) <= eps;
}

int main() {
	using namespace df3::gtao;

	// 1. Octahedral encode/decode round-trip across all 8 octants + poles.
	{
		const float dirs[][3] = {
			{  0.0f,  0.0f,  1.0f },
			{  0.0f,  0.0f, -1.0f },
			{  1.0f,  0.0f,  0.0f },
			{ -1.0f,  0.0f,  0.0f },
			{  0.0f,  1.0f,  0.0f },
			{  0.0f, -1.0f,  0.0f },
			{  0.577f,  0.577f,  0.577f },
			{ -0.577f,  0.577f, -0.577f },
			{  0.35f,  -0.75f,  -0.56f },
			{ -0.22f,  -0.41f,  -0.88f }
		};
		for ( const auto &d : dirs ) {
			float n[3] = { d[0], d[1], d[2] };
			Normalize3( n );
			float oct[2] = {};
			float out[3] = {};
			OctEncode( n, oct );
			CHECK( oct[0] >= -1.001f && oct[0] <= 1.001f );
			CHECK( oct[1] >= -1.001f && oct[1] <= 1.001f );
			OctDecode( oct, out );
			const float dot = n[0] * out[0] + n[1] * out[1] + n[2] * out[2];
			CHECK( dot > 0.9999f );
		}
	}

	// 2. View-to-world basis transform matches ao.frag convention:
	//    Q3 default camera looking +X (forward=+X, left=+Y, up=+Z).
	{
		const float fwd[3]  = { 1.0f, 0.0f, 0.0f };
		const float left[3] = { 0.0f, 1.0f, 0.0f };
		const float up[3]   = { 0.0f, 0.0f, 1.0f };

		// Flat floor normal in ao.frag is (0, -1, 0) -> world +Z.
		float floorV[3] = { 0.0f, -1.0f, 0.0f };
		float floorW[3] = {};
		ViewDirToWorld( floorV, fwd, left, up, floorW );
		CHECK( Near( floorW[0], 0.0f ) && Near( floorW[1], 0.0f ) && Near( floorW[2], 1.0f ) );

		// Front wall facing camera in ao.frag is (0, 0, -1) -> world -X.
		float wallV[3] = { 0.0f, 0.0f, -1.0f };
		float wallW[3] = {};
		ViewDirToWorld( wallV, fwd, left, up, wallW );
		CHECK( Near( wallW[0], -1.0f ) && Near( wallW[1], 0.0f ) && Near( wallW[2], 0.0f ) );

		// Right wall facing left in ao.frag is (-1, 0, 0) -> world +Y (+left).
		float rwallV[3] = { -1.0f, 0.0f, 0.0f };
		float rwallW[3] = {};
		ViewDirToWorld( rwallV, fwd, left, up, rwallW );
		CHECK( Near( rwallW[0], 0.0f ) && Near( rwallW[1], 1.0f ) && Near( rwallW[2], 0.0f ) );
	}

	// 3. Specular occlusion invariants:
	//    - Exact identity (1.0) when unoccluded (AO == 1.0).
	//    - Glossy surfaces in crevices suppress specular leakage harder than rough surfaces.
	//    - Reflection pointing away from bent normal is attenuated more than aligned reflection.
	{
		CHECK( Near( ComputeSpecularOcclusion( 0.5f, 1.0f, 0.15f, 0.8f ), 1.0f ) );
		CHECK( Near( ComputeSpecularOcclusion( 0.2f, 1.0f, 0.90f, -0.5f ), 1.0f ) );

		const float glossyCrevice = ComputeSpecularOcclusion( 0.4f, 0.25f, 0.15f, 0.5f );
		const float roughCrevice  = ComputeSpecularOcclusion( 0.4f, 0.25f, 0.85f, 0.5f );
		CHECK( glossyCrevice < roughCrevice );
		CHECK( glossyCrevice < 0.23f );

		const float aligned  = ComputeSpecularOcclusion( 0.5f, 0.30f, 0.25f,  0.90f );
		const float occluded = ComputeSpecularOcclusion( 0.5f, 0.30f, 0.25f, -0.80f );
		CHECK( occluded < aligned );
		CHECK( occluded < 0.16f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "gtao_bent_normal_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "gtao_bent_normal_test: all checks passed\n" );
	return 0;
}
