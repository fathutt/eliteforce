/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for UI-19 weapon wheel geometry, hit-testing, and icon normalization.

#include "ui/rml/rml_weapon_wheel.h"

#include <cmath>
#include <cstdio>
#include <cstring>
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
	// 1. Open condition checked once on press; reset to center.
	df3WheelState_t s = {};
	CHECK( !DF3_WheelOpen( s, false ), "cannot open when canOpen=false" );
	CHECK( !s.active, "stays inactive" );
	CHECK( DF3_WheelOpen( s, true ), "opens when canOpen=true" );
	CHECK( s.active && s.cursorX == 0.0f && s.cursorY == 0.0f, "centered on open" );

	// 2. Vector-norm clamping (diagonal must clamp to radius 400, not (400,400)).
	DF3_WheelAddMouseDelta( s, 500.0f, 500.0f );
	const float len = std::sqrt( s.cursorX * s.cursorX + s.cursorY * s.cursorY );
	CHECK( std::fabs( len - DF3_WHEEL_MAX_RADIUS ) < 0.01f, "diagonal clamped by vector norm" );
	CHECK( std::fabs( s.cursorX - s.cursorY ) < 0.01f, "diagonal direction preserved" );

	// 3. Deadzone (< 48px) returns -1.
	CHECK( DF3_WheelHitTest( 0.0f, 0.0f, 6 ) == -1, "origin in deadzone" );
	CHECK( DF3_WheelHitTest( 30.0f, 30.0f, 6 ) == -1, "42.4px in deadzone" );
	CHECK( DF3_WheelHitTest( 0.0f, -48.0f, 6 ) == 0, "exact deadzone radius hits slot 0 (12 o'clock)" );

	// 4. Centered sector hit-test (4 slots: 0=top/-90, 1=right/0, 2=bottom/+90, 3=left/180).
	CHECK( DF3_WheelHitTest( 0.0f, -100.0f, 4 ) == 0, "12 o'clock -> slot 0" );
	CHECK( DF3_WheelHitTest( 100.0f, 0.0f, 4 ) == 1, "3 o'clock -> slot 1" );
	CHECK( DF3_WheelHitTest( 0.0f, 100.0f, 4 ) == 2, "6 o'clock -> slot 2" );
	CHECK( DF3_WheelHitTest( -100.0f, 0.0f, 4 ) == 3, "9 o'clock -> slot 3" );
	// Boundary just left of 12 o'clock (-100 deg) must still belong to slot 0, not slot 3!
	CHECK( DF3_WheelHitTest( -17.0f, -98.0f, 4 ) == 0, "just left of 12 o'clock stays in slot 0" );
	// Just past half-slice (-140 deg) switches to slot 3.
	CHECK( DF3_WheelHitTest( -77.0f, -64.0f, 4 ) == 3, "past -135 deg enters slot 3" );

	// 5. Slot positions match hit-test centers for N=1..12.
	for ( int n = 1; n <= 12; ++n ) {
		for ( int i = 0; i < n; ++i ) {
			float ox = 0.0f, oy = 0.0f;
			DF3_WheelSlotOffset( i, n, 200.0f, ox, oy );
			const int hit = DF3_WheelHitTest( ox, oy, n );
			if ( hit != i ) {
				std::fprintf( stderr, "FAIL: slot %d/%d offset (%.1f,%.1f) hit %d\n",
					i, n, ox, oy, hit );
				++g_failures;
			}
		}
	}

	// 6. Release returns hovered weaponId or -1 in deadzone.
	df3WheelSlot_t slots[3] = {};
	slots[0].weaponId = 2;
	slots[1].weaponId = 5;
	slots[2].weaponId = 9;
	DF3_WheelReset( s );
	DF3_WheelOpen( s, true );
	DF3_WheelAddMouseDelta( s, 200.0f, 80.0f ); // ~+22 deg -> slot 1 (centered at +30 deg)
	CHECK( DF3_WheelRelease( s, slots, 3 ) == 5, "release selects hovered slot 1 (weapon 5)" );
	CHECK( !s.active, "inactive after release" );

	DF3_WheelOpen( s, true );
	DF3_WheelAddMouseDelta( s, 10.0f, 10.0f ); // deadzone
	CHECK( DF3_WheelRelease( s, slots, 3 ) == -1, "release in deadzone returns -1" );

	// 7. Opaque bounds (alpha threshold 24) and shrink-only common icon scale.
	std::vector<unsigned char> img( 16 * 16 * 4, 0 );
	img[( 3 * 16 + 4 ) * 4 + 3] = 23; // below threshold, ignored
	img[( 5 * 16 + 6 ) * 4 + 3] = 24; // threshold inclusive
	img[( 10 * 16 + 13 ) * 4 + 3] = 255;
	int gw = 0, gh = 0;
	CHECK( DF3_WheelOpaqueBounds( img.data(), 16, 16, gw, gh ), "found opaque bounds" );
	CHECK( gw == 8 && gh == 6, "bounds exclude alpha<24 (6..13 => 8, 5..10 => 6)" );

	const int widths[2] = { 120, 60 };
	const int heights[2] = { 40, 30 };
	const float shrink = DF3_WheelCommonIconScale( widths, heights, 2, 60.0f );
	CHECK( std::fabs( shrink - 0.5f ) < 0.001f, "common shrink factor is 60/120 = 0.5" );
	const int smallW[1] = { 30 };
	const int smallH[1] = { 20 };
	const float noGrow = DF3_WheelCommonIconScale( smallW, smallH, 1, 60.0f );
	CHECK( std::fabs( noGrow - 1.0f ) < 0.001f, "never enlarges icons beyond 1.0" );

	// 8. Ammo formatting.
	char abuf[32];
	DF3_WheelFormatAmmo( 120, 3, abuf, sizeof( abuf ) );
	CHECK( std::strcmp( abuf, "120 (3)" ) == 0, "primary + secondary ammo format" );
	DF3_WheelFormatAmmo( 45, -1, abuf, sizeof( abuf ) );
	CHECK( std::strcmp( abuf, "45" ) == 0, "primary-only ammo format" );
	DF3_WheelFormatAmmo( -1, -1, abuf, sizeof( abuf ) );
	CHECK( abuf[0] == '\0', "no ammo produces empty string" );

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "weapon_wheel_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "weapon_wheel_test: all checks passed\n" );
	return 0;
}
