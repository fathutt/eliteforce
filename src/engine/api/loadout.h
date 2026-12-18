/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// WHAT THE PLAYER KNOWS AND CARRIES, as data.
//
// A pull/push POD contract so UI screens (Force allocation, equipment) do not
// reach directly into g_entities[0].client->ps. Because playerStateFields[]
// does not delta-encode forcePowersKnown/forcePowerLevel[], this call queries
// and applies the game's live player state cleanly (FIX-21).

#pragma once

#include "../../core/rpg_rules.h"

// Bumps when the struct layout below changes.
#define LOADOUT_VERSION		3

typedef struct {
	int		version;

	// FORCE (sized by engine enum so additions cannot truncate silently).
	int		powersKnown;						// one bit per power
	int		powersAllowed;						// one bit per power allowed in this game (FRC-03)
	int		powerLevel[NUM_FORCE_POWERS];
	int		powerMax;							// how much Force there is to spend

	// EQUIPMENT.
	int		weapons;							// stats[STAT_WEAPONS], one bit each
	int		weapon;								// the one in hand
	int		ammo[MAX_AMMO];
	int		inventory[MAX_INVENTORY];

	// RPG-LAYER (FRC-10, FRC-11).
	df3RpgState_t rpg;
	qboolean	inCombat;
	qboolean	saberBranchUnlocked;
	qboolean	ngPlusUnlocked;
} loadout_t;
