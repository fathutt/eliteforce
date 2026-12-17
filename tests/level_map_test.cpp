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

#include <cmath>
#include <cstdio>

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

	// Reset clears previous map's fog.
	fog.Reset( 10 );
	CHECK( fog.RevealedCount() == 0, "reset clears fog on map change" );

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "level_map_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "level_map_test: all checks passed\n" );
	return 0;
}
