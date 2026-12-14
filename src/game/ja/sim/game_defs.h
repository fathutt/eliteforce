/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Per-game scalar constants for Jedi Academy. Outcast carries a file of the
// same name beside it, so the unified headers in src/game/common/ stay free of
// #ifdefs (ARC-86).

#ifndef __GAME_DEFS_H__
#define __GAME_DEFS_H__

// String-table prefix for in-game UI strings (ARC-65).
#define DF3_SP_PREFIX		"SP_INGAME_"

// Game mode flag exported by GetGameAPI.
#define DF3_IS_OUTCAST		qfalse

// Animation name table used by Anim_NameForID (ARC-03).
#define DF3_ANIM_TABLE		animTableAcademy

// Academy reads saberStylesKnown straight out of the cvar/session.
#define DF3_STYLES_FROM_SABER_OFFENSE( ps )	( 0 )

// Force-power HUD and datapad lists.
#define MAX_SHOWPOWERS		12
#define MAX_DPSHOWPOWERS	16

// Per-game world/entity content differences (ARC-03b).
#define DF3_RAIN_DEFAULT_CMD		"lightrain"
#define DF3_RAIN_CHECK_WEATHER_SCALE	0
#define DF3_ION_CANNON_SCALE		2.0f
#define DF3_PANEL_TURRET_WEAPON		WP_TIE_FIGHTER
#define DF3_PANEL_TURRET_BOLT_HALF	9
#define DF3_PANEL_TURRET_MUZZLE_Z	4
#define DF3_PANEL_TURRET_MUZZLE_FX	"ships/imp_blastermuzzleflash"
#define DF3_PANEL_TURRET_FOV		90
#define DF3_FX_CAMERA_SPARK		"sparks/spark"
#define DF3_FX_BLOOD_SPARKS		"sparks/blood_sparks2"
#define DF3_FX_SABER_CUT		"saber/saber_cut"
#define DF3_FX_GLASS_IMPACT		"misc/glass_impact"
#define DF3_FX_SPARK_EXP_NOSND		"sparks/spark_exp_nosnd"
#define DF3_FX_FORCE_TOUCH		"force/force_touch"
#define DF3_FX_PROBE_HEAD		"chunks/probehead"
#define DF3_FX_PROBE_EXPLOSION1		"explosions/probeexplosion1"
#define DF3_FX_DROID_EXPLOSION1		"explosions/droidexplosion1"
#define DF3_MEDPACK_HEAL_SOUND( n )	va( "sound/weapons/force/heal%d_%c.mp3", ( n ), g_sex->string[0] )

// Per-game weapon table mapping for WPTable (ARC-12, ARC-03e).
#define DF3_WPTABLE_BLASTER_PISTOL	WP_BLASTER_PISTOL
#define DF3_WPTABLE_BRYAR_PISTOL	WP_BRYAR_PISTOL

#endif // __GAME_DEFS_H__
