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

// Academy reads saberStylesKnown straight out of the cvar/session.
#define DF3_STYLES_FROM_SABER_OFFENSE( ps )	( 0 )

// Force-power HUD and datapad lists.
#define MAX_SHOWPOWERS		12
#define MAX_DPSHOWPOWERS	16

#endif // __GAME_DEFS_H__
