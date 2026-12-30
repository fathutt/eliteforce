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

// Pure C++ weapon wheel geometry, hit-testing, and icon normalization (UI-19).
// Implements the shared DF1/DF2/DF3 specification in Shared-Weapon-Wheel.md.

#include <cmath>
#include <cstdio>

constexpr float DF3_WHEEL_DEADZONE        = 48.0f;
constexpr float DF3_WHEEL_MAX_RADIUS      = 400.0f;
constexpr float DF3_WHEEL_BACKDROP_RADIUS = 462.0f;
constexpr float DF3_WHEEL_ICON_RADIUS     = 360.0f;
constexpr int   DF3_WHEEL_ALPHA_THRESHOLD = 24;
constexpr int   DF3_WHEEL_MAX_SLOTS       = 16;

enum class df3WheelMode_t : int {
	Weapons  = 0,
	Tactical = 1
};

typedef struct df3TacticalWedge_s {
	const char	*shortLabel;
	const char	*fullLabel;
	const char	*tag;
	const char	*command;
} df3TacticalWedge_t;

inline int DF3_TacticalWedgeCount( void )
{
	return 7;
}

inline const df3TacticalWedge_t *DF3_TacticalWedgeAt( int index )
{
	static const df3TacticalWedge_t kWedges[7] = {
		{ "CHELL: EPS",    "CHELL: EPS OVERLOAD",  "ENG COMBO",   "squad_combo chell"  },
		{ "JUROT: TACH",   "JUROT: TACHYON WAVE",  "MED COMBO",   "squad_combo jurot"  },
		{ "KORBAN: SUPP",  "KORBAN: SUPPRESS",     "TAC COMBO",   "squad_combo korban" },
		{ "HOLO-DECOY",    "HOLO-DECOY",           "DECOY",       "holo_decoy"         },
		{ "AUTO-TURRET",   "BEAM AUTO-TURRET",     "TRANSPORTER", "trans_turret"       },
		{ "BEAM SUPPLY",   "BEAM SUPPLY",          "TRANSPORTER", "trans_supply"       },
		{ "BLINK",         "SITE-TO-SITE BLINK",   "TRANSPORTER", "trans_blink"        },
	};
	if ( index < 0 || index >= 7 ) {
		return nullptr;
	}
	return &kWedges[index];
}

typedef struct df3WheelSlot_s {
	int		weaponId;
	int		primaryAmmo;	// < 0 when weapon has no ammo counter (e.g. saber)
	int		secondaryAmmo;	// < 0 when weapon has no secondary ammo
	bool	enabled;
	bool	current;
	char	label[64];
	char	icon[64];
} df3WheelSlot_t;

typedef struct df3WheelState_s {
	bool	active;
	float	cursorX;
	float	cursorY;
	int		hoveredIndex;
} df3WheelState_t;

inline void DF3_WheelReset( df3WheelState_t &s )
{
	s.active = false;
	s.cursorX = 0.0f;
	s.cursorY = 0.0f;
	s.hoveredIndex = -1;
}

// Open condition is checked ONCE on press (Shared-Weapon-Wheel.md section 1).
inline bool DF3_WheelOpen( df3WheelState_t &s, bool canOpen )
{
	if ( s.active ) {
		return true;
	}
	if ( !canOpen ) {
		return false;
	}
	s.active = true;
	s.cursorX = 0.0f;
	s.cursorY = 0.0f;
	s.hoveredIndex = -1;
	return true;
}

// Raw unscaled mouse deltas clamped by vector norm (never per-axis clamp).
inline void DF3_WheelAddMouseDelta( df3WheelState_t &s, float dx, float dy )
{
	if ( !s.active ) {
		return;
	}
	s.cursorX += dx;
	s.cursorY += dy;
	const float lenSq = s.cursorX * s.cursorX + s.cursorY * s.cursorY;
	const float maxSq = DF3_WHEEL_MAX_RADIUS * DF3_WHEEL_MAX_RADIUS;
	if ( lenSq > maxSq ) {
		const float invLen = DF3_WHEEL_MAX_RADIUS / std::sqrt( lenSq );
		s.cursorX *= invLen;
		s.cursorY *= invLen;
	}
}

// Sector hit-test: slot i is centered at (-90 + i * sliceWidth) degrees
// (slot 0 at 12 o'clock). Returns -1 inside the deadzone or when count <= 0.
inline int DF3_WheelHitTest( float cursorX, float cursorY, int slotCount )
{
	if ( slotCount <= 0 ) {
		return -1;
	}
	const float lenSq = cursorX * cursorX + cursorY * cursorY;
	if ( lenSq < DF3_WHEEL_DEADZONE * DF3_WHEEL_DEADZONE ) {
		return -1;
	}
	if ( slotCount == 1 ) {
		return 0;
	}

	constexpr double kRadToDeg = 180.0 / 3.14159265358979323846;
	const double cursorDeg = std::atan2( (double)cursorY, (double)cursorX ) * kRadToDeg;
	const double sliceWidth = 360.0 / (double)slotCount;
	double shifted = std::fmod( cursorDeg + 90.0 + sliceWidth * 0.5, 360.0 );
	if ( shifted < 0.0 ) {
		shifted += 360.0;
	}
	int idx = (int)( shifted / sliceWidth );
	if ( idx < 0 ) {
		idx = 0;
	} else if ( idx >= slotCount ) {
		idx = slotCount - 1;
	}
	return idx;
}

inline void DF3_WheelSlotOffset( int index, int slotCount, float radius, float &outX, float &outY )
{
	if ( slotCount <= 0 ) {
		outX = 0.0f;
		outY = 0.0f;
		return;
	}
	constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
	const double angleDeg = -90.0 + (double)index * ( 360.0 / (double)slotCount );
	const double angleRad = angleDeg * kDegToRad;
	outX = (float)( std::cos( angleRad ) * (double)radius );
	outY = (float)( std::sin( angleRad ) * (double)radius );
}

// Releases the wheel and returns the weaponId of the hovered slot, or -1.
inline int DF3_WheelRelease( df3WheelState_t &s, const df3WheelSlot_t *slots, int slotCount )
{
	if ( !s.active ) {
		return -1;
	}
	const int idx = DF3_WheelHitTest( s.cursorX, s.cursorY, slotCount );
	s.active = false;
	s.cursorX = 0.0f;
	s.cursorY = 0.0f;
	s.hoveredIndex = -1;
	if ( !slots || idx < 0 || idx >= slotCount ) {
		return -1;
	}
	return slots[idx].weaponId;
}

// Computes opaque glyph bounds for an RGBA8 image using alpha threshold 24.
inline bool DF3_WheelOpaqueBounds( const unsigned char *rgba, int width, int height,
	int &outW, int &outH )
{
	outW = 0;
	outH = 0;
	if ( !rgba || width <= 0 || height <= 0 ) {
		return false;
	}
	int minX = width, minY = height, maxX = -1, maxY = -1;
	for ( int y = 0; y < height; ++y ) {
		for ( int x = 0; x < width; ++x ) {
			const unsigned char a = rgba[( y * width + x ) * 4 + 3];
			if ( a >= DF3_WHEEL_ALPHA_THRESHOLD ) {
				if ( x < minX ) minX = x;
				if ( y < minY ) minY = y;
				if ( x > maxX ) maxX = x;
				if ( y > maxY ) maxY = y;
			}
		}
	}
	if ( maxX < minX || maxY < minY ) {
		return false;
	}
	outW = maxX - minX + 1;
	outH = maxY - minY + 1;
	return true;
}

// Shared-Weapon-Wheel.md section 4: find the largest glyph in the set, map it
// to targetMaxPx (or 1.0 if smaller), and scale EVERY icon by the same common
// shrink-only factor (never enlarging small icons so relative size is preserved).
inline float DF3_WheelCommonIconScale( const int *glyphWidths, const int *glyphHeights,
	int count, float targetMaxPx )
{
	if ( !glyphWidths || !glyphHeights || count <= 0 || targetMaxPx <= 0.0f ) {
		return 1.0f;
	}
	int maxDim = 0;
	for ( int i = 0; i < count; ++i ) {
		if ( glyphWidths[i] > maxDim ) maxDim = glyphWidths[i];
		if ( glyphHeights[i] > maxDim ) maxDim = glyphHeights[i];
	}
	if ( maxDim <= 0 ) {
		return 1.0f;
	}
	const float factor = targetMaxPx / (float)maxDim;
	return ( factor < 1.0f ) ? factor : 1.0f;
}

inline void DF3_WheelFormatAmmo( int primaryAmmo, int secondaryAmmo, char *out, size_t outSize )
{
	if ( !out || outSize == 0 ) {
		return;
	}
	if ( primaryAmmo < 0 ) {
		out[0] = '\0';
		return;
	}
	if ( secondaryAmmo >= 0 ) {
		std::snprintf( out, outSize, "%d (%d)", primaryAmmo, secondaryAmmo );
	} else {
		std::snprintf( out, outSize, "%d", primaryAmmo );
	}
}
