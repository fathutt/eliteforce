/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Runtime per-game constants for the unified df3game library (ARC-83).
// Game identity comes from gi.GameDesc()->id (1 = Jedi Outcast, 0 = Jedi Academy)
// rather than separate jagame/jogame builds.

#ifndef __GAME_DEFS_H__
#define __GAME_DEFS_H__

#include "core/q_shared.h"

qboolean G_IsOutcastGame( void );

// String-table prefix for in-game UI strings (ARC-65, ARC-83).
#define DF3_SP_PREFIX				( G_IsOutcastGame() ? "INGAME_" : "SP_INGAME_" )
#define DF3_SP_KEY( k )				va( "%s%s", DF3_SP_PREFIX, ( k ) )
#define DF3_AT_SP_KEY( k )			va( "@%s%s", DF3_SP_PREFIX, ( k ) )
#define DF3_CP_SP_KEY( k )			va( "cp @%s%s", DF3_SP_PREFIX, ( k ) )

// Animation name table used by Anim_NameForID (ARC-03, ARC-83).
#define DF3_ANIM_TABLE				( G_IsOutcastGame() ? animTableOutcast : animTableAcademy )

// Outcast derives saberStylesKnown from FP_SABER_OFFENSE level; Academy reads it from cvar/session.
#define DF3_STYLES_FROM_SABER_OFFENSE( ps ) \
	( G_IsOutcastGame() ? WP_SaberStylesFromSaberOffense( ps ) : 0 )

// Force-power HUD and datapad list lengths (compile-time maxima + runtime active counts).
// JO excludes dark powers (FRC-09) and opens Protect/Absorb/See (FRC-05).
#define DF3_MAX_SHOWPOWERS_JA		12
#define DF3_MAX_SHOWPOWERS_JO		8
#define DF3_MAX_DPSHOWPOWERS_JA		16
#define DF3_MAX_DPSHOWPOWERS_JO		12
#define MAX_SHOWPOWERS				( G_IsOutcastGame() ? DF3_MAX_SHOWPOWERS_JO : DF3_MAX_SHOWPOWERS_JA )
#define MAX_DPSHOWPOWERS			( G_IsOutcastGame() ? DF3_MAX_DPSHOWPOWERS_JO : DF3_MAX_DPSHOWPOWERS_JA )

// Per-game world/entity content differences (ARC-03b, ARC-83).
#define DF3_RAIN_DEFAULT_CMD		( G_IsOutcastGame() ? "rain" : "lightrain" )
#define DF3_RAIN_CHECK_WEATHER_SCALE	( G_IsOutcastGame() ? 1 : 0 )
#define DF3_ION_CANNON_SCALE		( G_IsOutcastGame() ? 1.0f : 2.0f )
#define DF3_PANEL_TURRET_WEAPON		( G_IsOutcastGame() ? WP_EMPLACED_GUN : WP_TIE_FIGHTER )
#define DF3_PANEL_TURRET_BOLT_HALF	( G_IsOutcastGame() ? 7 : 9 )
#define DF3_PANEL_TURRET_MUZZLE_Z	( G_IsOutcastGame() ? 5 : 4 )
#define DF3_PANEL_TURRET_MUZZLE_FX	( G_IsOutcastGame() ? "emplaced/muzzle_flash" : "ships/imp_blastermuzzleflash" )
#define DF3_PANEL_TURRET_FOV		( G_IsOutcastGame() ? 50 : 90 )
#define DF3_FX_CAMERA_SPARK			( (char *)( G_IsOutcastGame() ? "spark" : "sparks/spark" ) )
#define DF3_MEDPACK_HEAL_SOUND( n ) \
	( G_IsOutcastGame() \
		? va( "sound/weapons/force/heal%d.mp3", ( n ) ) \
		: va( "sound/weapons/force/heal%d_%c.mp3", ( n ), g_sex->string[0] ) )

#endif // __GAME_DEFS_H__
