/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// Pure C++ HUD / zoom overlay helpers (UI-72, UI-22) shared by cl_rml_hud.cpp
// and unit tests without RmlUi or engine dependencies.

#include <algorithm>
#include <cmath>
#include <cstdio>

inline int DF3_HudBatteryPercent( int charge, int maxCharge )
{
	if ( maxCharge <= 0 || charge <= 0 ) {
		return 0;
	}
	if ( charge >= maxCharge ) {
		return 100;
	}
	return ( charge * 100 ) / maxCharge;
}

inline bool DF3_HudBatteryLow( int charge, int maxCharge )
{
	if ( maxCharge <= 0 ) {
		return false;
	}
	// Matches ITM-02 activation floor (DF3_BATTERY_MIN_ENABLE = 20%).
	return ( charge * 5 ) < maxCharge;
}

inline const char *DF3_HudZoomModeName( int zoomMode )
{
	switch ( zoomMode ) {
	case 1: return "binoculars";
	case 2: return "disruptor";
	case 3: return "nvg";
	case 4: return "thermal";
	default: return nullptr;
	}
}

inline int DF3_HudNormalizeYaw( int yawDeg )
{
	int norm = yawDeg % 360;
	if ( norm < 0 ) {
		norm += 360;
	}
	return norm;
}

inline const char *DF3_HudCompassCardinal( int yawDeg )
{
	static const char *const kDirs[8] = {
		"E", "NE", "N", "NW", "W", "SW", "S", "SE"
	};
	const int norm = DF3_HudNormalizeYaw( yawDeg );
	const int idx = ( ( norm + 22 ) / 45 ) & 7;
	return kDirs[idx];
}

inline void DF3_HudFormatMagnification( int zoomFov, char *out, size_t outSize )
{
	if ( !out || outSize == 0 ) {
		return;
	}
	int clamped = zoomFov;
	if ( clamped < 5 ) {
		clamped = 5;
	} else if ( clamped > 80 ) {
		clamped = 80;
	}
	const float mag = 80.0f / (float)clamped;
	std::snprintf( out, outSize, "%.1fx", mag );
}

// Right-side monocle visor safe-zone inset (UI-04): keeps the optical HUD inside
// the centered 16:9 field of view on 21:9 / 32:9 ultrawides while staying neatly
// anchored at marginPct of screen width on 4:3..16:9 displays.
inline float DF3_HudRightVisorSafeRightDp( float spaceW, float spaceH, float marginPct )
{
	const float w = std::max( 320.0f, spaceW );
	const float h = std::max( 240.0f, spaceH );
	const float safeW = std::min( w, h * ( 16.0f / 9.0f ) );
	const float ultrawidePad = 0.5f * ( w - safeW );
	return ultrawidePad + safeW * std::clamp( marginPct, 0.0f, 0.25f );
}

// Clamps head-turn / landing visor micro-parallax in design dp.
inline float DF3_HudVisorParallaxDp( float lagDeg, float maxShiftDp )
{
	if ( !std::isfinite( lagDeg ) || maxShiftDp <= 0.0f ) {
		return 0.0f;
	}
	return std::clamp( lagDeg * 1.45f, -maxShiftDp, maxShiftDp );
}

// Converts shield/health hit intensity [0..1] to lens periphery CA boost [0..0.38].
inline float DF3_HudVisorHitChromatic( float hitIntensity, bool enabled )
{
	if ( !enabled || !std::isfinite( hitIntensity ) || hitIntensity <= 0.001f ) {
		return 0.0f;
	}
	return std::clamp( hitIntensity, 0.0f, 1.0f ) * 0.38f;
}

inline int DF3_HudClampPct( int pct )
{
	if ( pct < 0 ) {
		return 0;
	}
	if ( pct > 100 ) {
		return 100;
	}
	return pct;
}

inline const char *DF3_HudWeaponModeLabel( int mode )
{
	switch ( mode ) {
	case 0: return "STUN";
	case 1: return "KILL";
	case 2: return "WIDE";
	case 3: return "OVERLOAD";
	default: return "STD";
	}
}

inline const char *DF3_HudThermalStateLabel( int overheatState, int heatPct )
{
	if ( overheatState == 2 ) {
		return "VENT LOCK";
	}
	if ( overheatState == 1 ) {
		return "ACTIVE COOL";
	}
	if ( heatPct >= 75 ) {
		return "HIGH HEAT";
	}
	return "NOMINAL";
}

inline void DF3_HudClampSweetSpot( int startPct, int endPct, int &outLeftPct, int &outWidthPct )
{
	const int s = DF3_HudClampPct( startPct );
	const int e = std::max( s, DF3_HudClampPct( endPct ) );
	outLeftPct = s;
	outWidthPct = std::max( 2, e - s );
}

inline const char *DF3_HudZeroGModeLabel( int zeroGMode )
{
	switch ( zeroGMode ) {
	case 1: return "MAG-LOCK";
	case 2: return "EVA";
	default: return nullptr;
	}
}

inline void DF3_HudFormatO2( int o2Pct, char *out, size_t outSize )
{
	if ( !out || outSize == 0 ) {
		return;
	}
	std::snprintf( out, outSize, "O2 %d%%", DF3_HudClampPct( o2Pct ) );
}

inline const char *DF3_HudSquadStanceLabel( int stance )
{
	switch ( stance ) {
	case 0: return "FORM UP";
	case 1: return "SEARCH";
	case 2: return "SECURE";
	case 3: return "RECALL";
	default: return "FORM UP";
	}
}

inline const char *DF3_HudSquadRoleTag( int role )
{
	switch ( role ) {
	case 0: return "ENG";
	case 1: return "MED";
	default: return "TAC";
	}
}

inline const char *DF3_HudSquadStatusLabel( int status )
{
	switch ( status ) {
	case 1: return "INJ";
	case 2: return "DOWN";
	case 3: return "KIA";
	case 4: return "BUSY";
	case 5: return "MED";
	default: return "RDY";
	}
}

inline const char *DF3_HudContextMarkerLabel( int kind )
{
	switch ( kind ) {
	case 1: return "REVIVE ALLY";
	case 2: return "REPAIR / HACK";
	case 3: return "SEAL BREACH";
	case 4: return "ENGAGE TARGET";
	case 5: return "HOLD POSITION";
	case 6: return "BREACH DOOR";
	case 7: return "PLACE ENHANCER";
	case 8: return "USE";
	case 9: return "TALK";
	case 10: return "TRICORDER SCAN";
	case 11: return "TRICORDER REPAIR";
	case 12: return "TRICORDER HACK";
	case 13: return "PHASER CUT";
	case 14: return "PHASER WELD";
	case 15: return "MAG-LEAP";
	default: return nullptr;
	}
}

inline const char *DF3_HudContextMarkerKey( int kind )
{
	if ( kind >= 1 && kind <= 7 ) {
		return "F/V";
	}
	if ( kind == 15 ) {
		return "SPACE";
	}
	if ( kind == 8 || kind == 9 ) {
		return "F";
	}
	if ( kind >= 10 && kind <= 14 ) {
		return "LMB";
	}
	return "F";
}

inline void DF3_HudFormatUsePrompt( const char *keyName, const char *prompt, char *out, size_t outSize )
{
	if ( !out || outSize == 0 ) {
		return;
	}
	const char *k = ( keyName && keyName[0] ) ? keyName : "F";
	if ( prompt && prompt[0] ) {
		std::snprintf( out, outSize, "[%s] %s", k, prompt );
	} else {
		std::snprintf( out, outSize, "[%s] USE", k );
	}
}

inline const char *DF3_HudDeckAlertLabel( int level )
{
	switch ( level ) {
	case 1: return "YELLOW ALERT";
	case 2: return "RED ALERT";
	case 3: return "BLACKOUT";
	case 4: return "BLUE ALERT";
	default: return nullptr;
	}
}

inline const char *DF3_HudDeckAlertClass( int level )
{
	switch ( level ) {
	case 1: return "alert-yellow";
	case 2: return "alert-red";
	case 3: return "alert-blackout";
	case 4: return "alert-blue";
	default: return nullptr;
	}
}

inline void DF3_HudClampMarkerScreen( float nx, float ny, float &outLeftPct, float &outTopPct )
{
	const float cx = std::isfinite( nx ) ? std::clamp( nx, 0.05f, 0.95f ) : 0.5f;
	const float cy = std::isfinite( ny ) ? std::clamp( ny, 0.08f, 0.92f ) : 0.5f;
	outLeftPct = cx * 100.0f;
	outTopPct = cy * 100.0f;
}
