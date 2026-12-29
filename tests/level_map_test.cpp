/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for MAP-04 level map projection, pan/zoom, line-quad extrusion, and fog-of-war.

#include "ui/rml/rml_level_map.h"
#include "core/saved_game_migration.h"

#include <cmath>
#include <cstdio>
#include <vector>

static int g_failures = 0;

#define CHECK( cond, msg ) \
	do { \
		if ( !( cond ) ) { \
			std::fprintf( stderr, "FAIL: %s (line %d)\n", msg, __LINE__ ); \
			++g_failures; \
		} \
	} while ( 0 )

int main()
{
	// 1. World-to-screen projection (+X right, +Y north/up => -Y screen).
	df3MapView_t v;
	v.centerX = 100.0f;
	v.centerY = 200.0f;
	v.zoom = 0.5f;

	float sx = 0.0f, sy = 0.0f;
	DF3_MapWorldToScreen( v, 10.0f, 20.0f, 400.0f, 200.0f, 100.0f, 200.0f, sx, sy );
	CHECK( std::fabs( sx - 210.0f ) < 0.01f && std::fabs( sy - 120.0f ) < 0.01f,
		"center world point maps to center of box" );

	DF3_MapWorldToScreen( v, 10.0f, 20.0f, 400.0f, 200.0f, 140.0f, 260.0f, sx, sy );
	CHECK( std::fabs( sx - 230.0f ) < 0.01f && std::fabs( sy - 90.0f ) < 0.01f,
		"+X goes right, +Y goes up (smaller screen Y)" );

	// 2. Panning and zoom clamping.
	DF3_MapPanByScreenDelta( v, 20.0f, -10.0f );
	CHECK( !v.followPlayer, "pan disables followPlayer" );
	CHECK( std::fabs( v.centerX - 60.0f ) < 0.01f && std::fabs( v.centerY - 180.0f ) < 0.01f,
		"screen pan updates world center accurately" );

	DF3_MapAdjustZoom( v, 100.0f );
	CHECK( std::fabs( v.zoom - DF3_MAP_MAX_ZOOM ) < 0.001f, "zoom clamps to max" );
	DF3_MapAdjustZoom( v, 0.0001f );
	CHECK( std::fabs( v.zoom - DF3_MAP_MIN_ZOOM ) < 0.001f, "zoom clamps to min" );

	// 3. Line quad extrusion.
	float q[4][2];
	CHECK( !DF3_MapLineQuad( 5.0f, 5.0f, 5.0f, 5.0f, 1.0f, q ), "degenerate segment rejected" );
	CHECK( DF3_MapLineQuad( 0.0f, 0.0f, 10.0f, 0.0f, 2.0f, q ), "horizontal segment extruded" );
	CHECK( std::fabs( q[0][1] - 2.0f ) < 0.01f && std::fabs( q[3][1] + 2.0f ) < 0.01f,
		"extruded width is 2*halfWidth" );

	// 4. Cluster-based fog-of-war.
	Df3FogOfWar fog;
	fog.Reset( 20 );
	CHECK( fog.RevealedCount() == 0, "fresh fog starts unrevealed" );
	CHECK( !fog.IsRevealed( 5, false ), "cluster 5 hidden initially" );
	CHECK( fog.IsRevealed( 5, true ), "revealAll overrides fog" );
	CHECK( fog.IsRevealed( -1, false ), "cluster -1 fallback always visible" );

	const uint8_t pvs[3] = { 0x05u, 0x02u, 0x00u }; // clusters 0, 2, 9
	fog.RevealFromPvs( 5, pvs, 20 );
	CHECK( fog.IsRevealed( 5, false ), "player cluster revealed" );
	CHECK( fog.IsRevealed( 0, false ) && fog.IsRevealed( 2, false ) && fog.IsRevealed( 9, false ),
		"PVS-visible clusters revealed" );
	CHECK( !fog.IsRevealed( 1, false ) && !fog.IsRevealed( 10, false ),
		"non-PVS clusters remain hidden" );
	CHECK( fog.RevealedCount() == 4, "exact 4 clusters revealed" );

	// 5. SAV-22: Fog-of-war serialization round-trip through FOWM codec.
	std::vector<uint8_t> fowmBytes;
	df3::save_migration::EncodeFogOfWar(
		static_cast<uint32_t>( fog.numClusters ), fog.bits.data(), fog.bits.size(), fowmBytes );
	uint32_t decClusters = 0;
	std::vector<uint8_t> decBits;
	CHECK( df3::save_migration::DecodeFogOfWar( fowmBytes.data(), fowmBytes.size(), decClusters, decBits ),
		"FOWM decode succeeds for Df3FogOfWar" );
	Df3FogOfWar restored;
	restored.Reset( static_cast<int>( decClusters ) );
	for ( int c = 0; c < restored.numClusters; ++c ) {
		if ( ( decBits[static_cast<size_t>( c >> 3 )] & ( 1u << ( c & 7 ) ) ) != 0 ) {
			restored.RevealCluster( c );
		}
	}
	CHECK( restored.RevealedCount() == fog.RevealedCount(), "restored fog preserves revealed count" );
	CHECK( restored.IsRevealed( 5, false ) && restored.IsRevealed( 0, false ) &&
	       restored.IsRevealed( 2, false ) && restored.IsRevealed( 9, false ) &&
	       !restored.IsRevealed( 1, false ),
		"restored fog matches exact cluster mask" );

	// Reset clears previous map's fog.
	fog.Reset( 10 );
	CHECK( fog.RevealedCount() == 0, "reset clears fog on map change" );

	// 6. HUB-02: 3D isometric ship projection & orbit controls.
	df3MapView_t v3;
	v3.mode3D = true;
	v3.centerX = 100.0f;
	v3.centerY = 200.0f;
	v3.centerZ = 0.0f;
	v3.zoom = 0.5f;
	v3.yawDeg = 0.0f;
	v3.pitchDeg = 90.0f;
	float sx3 = 0.0f, sy3 = 0.0f;
	DF3_MapWorld3DToScreen( v3, 10.0f, 20.0f, 400.0f, 200.0f, 140.0f, 260.0f, 500.0f, sx3, sy3 );
	CHECK( std::fabs( sx3 - 230.0f ) < 0.01f && std::fabs( sy3 - 90.0f ) < 0.01f,
		"3D projection at yaw=0 pitch=90 matches 2D top-down projection" );

	v3.yawDeg = 35.0f;
	v3.pitchDeg = 32.0f;
	float upperX = 0.0f, upperY = 0.0f, lowerX = 0.0f, lowerY = 0.0f;
	DF3_MapWorld3DToScreen( v3, 0.0f, 0.0f, 400.0f, 400.0f, 100.0f, 200.0f, 216.0f, upperX, upperY );
	DF3_MapWorld3DToScreen( v3, 0.0f, 0.0f, 400.0f, 400.0f, 100.0f, 200.0f, -216.0f, lowerX, lowerY );
	CHECK( upperY < lowerY, "3D isometric projects higher Z deck above lower Z deck" );

	DF3_MapAdjustOrbit( v3, -45.0f, 100.0f );
	CHECK( v3.yawDeg >= 0.0f && v3.yawDeg < 360.0f && std::fabs( v3.pitchDeg - 89.0f ) < 0.01f,
		"orbit wraps yaw and clamps pitch to [10, 89]" );
	DF3_MapAdjustOrbit( v3, 0.0f, -200.0f );
	CHECK( std::fabs( v3.pitchDeg - 10.0f ) < 0.01f, "orbit clamps min pitch to 10 deg" );

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "level_map_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "level_map_test: all checks passed\n" );
	return 0;
}
