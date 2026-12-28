/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for UI-72 / UI-22 HUD battery and zoom overlay helpers.

#include "ui/rml/rml_hud_logic.h"

#include <cstdio>
#include <cstring>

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
	// Battery percentage clamping and low-charge floor (20% per ITM-02).
	CHECK( DF3_HudBatteryPercent( 0, 2500 ) == 0, "zero charge is 0%" );
	CHECK( DF3_HudBatteryPercent( -50, 2500 ) == 0, "negative charge clamps to 0%" );
	CHECK( DF3_HudBatteryPercent( 500, 2500 ) == 20, "500/2500 is 20%" );
	CHECK( DF3_HudBatteryPercent( 2500, 2500 ) == 100, "full charge is 100%" );
	CHECK( DF3_HudBatteryPercent( 3000, 2500 ) == 100, "overfull clamps to 100%" );
	CHECK( DF3_HudBatteryPercent( 100, 0 ) == 0, "zero max yields 0%" );

	CHECK( DF3_HudBatteryLow( 499, 2500 ) == true, "below 20% is low" );
	CHECK( DF3_HudBatteryLow( 500, 2500 ) == false, "exact 20% is not low" );
	CHECK( DF3_HudBatteryLow( 2500, 2500 ) == false, "100% is not low" );

	// Zoom mode mapping (UI-22).
	CHECK( DF3_HudZoomModeName( 0 ) == nullptr, "zoom 0 has no mode" );
	CHECK( std::strcmp( DF3_HudZoomModeName( 1 ), "binoculars" ) == 0, "zoom 1 is binoculars" );
	CHECK( std::strcmp( DF3_HudZoomModeName( 2 ), "disruptor" ) == 0, "zoom 2 is disruptor" );
	CHECK( std::strcmp( DF3_HudZoomModeName( 3 ), "nvg" ) == 0, "zoom 3 is nvg" );
	CHECK( std::strcmp( DF3_HudZoomModeName( 4 ), "thermal" ) == 0, "zoom 4 is thermal" );
	CHECK( DF3_HudZoomModeName( 5 ) == nullptr, "unknown zoom returns null" );

	// Compass normalization & cardinal labels.
	CHECK( DF3_HudNormalizeYaw( 0 ) == 0, "yaw 0" );
	CHECK( DF3_HudNormalizeYaw( -90 ) == 270, "yaw -90 -> 270" );
	CHECK( DF3_HudNormalizeYaw( 450 ) == 90, "yaw 450 -> 90" );
	CHECK( std::strcmp( DF3_HudCompassCardinal( 0 ), "E" ) == 0, "0 deg is E" );
	CHECK( std::strcmp( DF3_HudCompassCardinal( 90 ), "N" ) == 0, "90 deg is N" );
	CHECK( std::strcmp( DF3_HudCompassCardinal( 180 ), "W" ) == 0, "180 deg is W" );
	CHECK( std::strcmp( DF3_HudCompassCardinal( 270 ), "S" ) == 0, "270 deg is S" );

	// Magnification formatting.
	char buf[16];
	DF3_HudFormatMagnification( 80, buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "1.0x" ) == 0, "fov 80 is 1.0x" );
	DF3_HudFormatMagnification( 20, buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "4.0x" ) == 0, "fov 20 is 4.0x" );
	DF3_HudFormatMagnification( 0, buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "16.0x" ) == 0, "fov 0 clamps to 5 deg (16.0x)" );

	// UI-04: Right-side monocle visor 16:9 safe-zone anchoring, parallax clamp, and CA pulse.
	{
		const float r169 = DF3_HudRightVisorSafeRightDp( 853.333f, 480.0f, 0.02f );
		const float r329 = DF3_HudRightVisorSafeRightDp( 1706.667f, 480.0f, 0.02f );
		CHECK( r169 > 15.0f && r169 < 20.0f, "16:9 visor right inset stays near 2% edge" );
		CHECK( r329 > 440.0f && r329 < 450.0f, "32:9 visor anchors inside centered 16:9 safe-zone" );

		CHECK( DF3_HudVisorParallaxDp( 0.0f, 6.5f ) == 0.0f, "zero lag yields zero shift" );
		CHECK( DF3_HudVisorParallaxDp( 20.0f, 6.5f ) == 6.5f, "positive lag clamps to +maxShiftDp" );
		CHECK( DF3_HudVisorParallaxDp( -20.0f, 6.5f ) == -6.5f, "negative lag clamps to -maxShiftDp" );

		CHECK( DF3_HudVisorHitChromatic( 1.0f, false ) == 0.0f, "disabled visor CA yields 0" );
		CHECK( DF3_HudVisorHitChromatic( 0.0f, true ) == 0.0f, "zero hit yields 0 CA boost" );
		const float caFull = DF3_HudVisorHitChromatic( 1.0f, true );
		CHECK( caFull > 0.35f && caFull <= 0.40f, "full shield hit produces bounded CA pulse" );
	}

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "hud_overlay_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "hud_overlay_test: all checks passed\n" );
	return 0;
}
