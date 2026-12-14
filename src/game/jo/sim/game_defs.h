/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Per-game scalar constants for Jedi Outcast. Academy carries a file of the
// same name beside it, so the unified headers in src/game/common/ stay free of
// #ifdefs (ARC-86).

#ifndef __GAME_DEFS_H__
#define __GAME_DEFS_H__

// String-table prefix for in-game UI strings (ARC-65).
#define DF3_SP_PREFIX		"INGAME_"

// Game mode flag exported by GetGameAPI.
#define DF3_IS_OUTCAST		qtrue

// Animation name table used by Anim_NameForID (ARC-03).
#define DF3_ANIM_TABLE		animTableOutcast

// Outcast derives saberStylesKnown from FP_SABER_OFFENSE level.
#define DF3_STYLES_FROM_SABER_OFFENSE( ps )	WP_SaberStylesFromSaberOffense( ps )

// Force-power HUD and datapad lists.
#define MAX_SHOWPOWERS		7
#define MAX_DPSHOWPOWERS	11

// Per-game world/entity content differences (ARC-03b).
#define DF3_RAIN_DEFAULT_CMD		"rain"
#define DF3_RAIN_CHECK_WEATHER_SCALE	1
#define DF3_ION_CANNON_SCALE		1.0f
#define DF3_PANEL_TURRET_WEAPON		WP_EMPLACED_GUN
#define DF3_PANEL_TURRET_BOLT_HALF	7
#define DF3_PANEL_TURRET_MUZZLE_Z	5
#define DF3_PANEL_TURRET_MUZZLE_FX	"emplaced/muzzle_flash"
#define DF3_PANEL_TURRET_FOV		50
#define DF3_FX_CAMERA_SPARK		"spark"
// TODO(MIG-*/AMG-03): JO retail ships these effects at effects/ root rather than subfolders.
#define DF3_FX_BLOOD_SPARKS		"blood_sparks"
#define DF3_FX_SABER_CUT		"saber_cut"
#define DF3_FX_GLASS_IMPACT		"glass_impact"
#define DF3_FX_SPARK_EXP_NOSND		"spark_exp_nosnd"
#define DF3_FX_FORCE_TOUCH		"force_touch"
#define DF3_FX_PROBE_HEAD		"probehead"
#define DF3_FX_PROBE_EXPLOSION1		"probeexplosion1"
#define DF3_FX_DROID_EXPLOSION1		"droidexplosion1"
#define DF3_MEDPACK_HEAL_SOUND( n )	va( "sound/weapons/force/heal%d.mp3", ( n ) )

// TODO(MIG-*/ARC-12): JO retail scripts and NPCs.cfg swap WP_BRYAR_PISTOL /
// WP_BLASTER_PISTOL relative to Academy's enum values (see weapons.h).
#define DF3_WPTABLE_BLASTER_PISTOL	WP_BRYAR_PISTOL
#define DF3_WPTABLE_BRYAR_PISTOL	WP_BLASTER_PISTOL

#endif // __GAME_DEFS_H__
