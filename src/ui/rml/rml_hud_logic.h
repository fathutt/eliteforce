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
