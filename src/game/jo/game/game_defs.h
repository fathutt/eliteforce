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

// Outcast derives saberStylesKnown from FP_SABER_OFFENSE level.
#define DF3_STYLES_FROM_SABER_OFFENSE( ps )	WP_SaberStylesFromSaberOffense( ps )

// Force-power HUD and datapad lists.
#define MAX_SHOWPOWERS		7
#define MAX_DPSHOWPOWERS	11

#endif // __GAME_DEFS_H__
