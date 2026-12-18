/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// What the datapad shows, as data.

#pragma once

#include "../../core/q_shared.h"
#include "../../core/rpg_rules.h"

// Raised when a field's MEANING changes, not when one is added: the two sides
// are built together, so this catches a stale game module in a mod directory
// rather than a mismatch inside one build.
#define DATAPAD_VERSION			2

// Caps, and each is the game's own limit rounded up rather than a guess. The
// count that comes back is what to read; the cap is only how much room there is.
#define DATAPAD_MAX_OBJECTIVES	32
#define DATAPAD_MAX_WEAPONS		16
#define DATAPAD_MAX_FORCE		20
#define DATAPAD_MAX_INVENTORY	16

// A string-table key. The longest in either game is 32 characters; this is
// double, so a new one cannot silently truncate.
#define DATAPAD_KEY_LEN			64

// An objective's text, already looked up. Retail objectives run to two or three
// lines; this holds about six, and the filling side is expected to say so
// rather than cut one off in the middle.
#define DATAPAD_TEXT_LEN		384

typedef enum {
	DATAPAD_OBJ_PENDING,
	DATAPAD_OBJ_SUCCEEDED,
	DATAPAD_OBJ_FAILED
} datapadObjectiveStatus_t;

typedef struct {
	int		status;					// datapadObjectiveStatus_t
	char	text[DATAPAD_TEXT_LEN];	// already looked up; see the note above
} datapadObjective_t;

// One selectable thing on one of the three grids.
//
// "level" carries the only number the three pages disagree about: for a force
// power it is 1 to 3, for an item it is how many the player is carrying, and
// for a weapon it is 1. Named for the force power because that is the one where
// zero and one are different states rather than a count.
typedef struct {
	int		index;					// the game's own number for it
	int		level;
	int		ammo;					// rounds left, or -1 where the idea does not apply
	qboolean	enabled;			// selectable: has ammo, or is a power that is known
	char	icon[MAX_QPATH];
	char	key[DATAPAD_KEY_LEN];	// string-table key for the description

	// A SECOND key, and only the force page has one. A power's description is
	// two entries in the table - what the power is, and what this level of it
	// does - and the old screen printed them one after the other. Two keys
	// rather than one string because the level changes and the power does not,
	// and because a screen that wants to lay them out differently should not
	// have to take them apart again.
	char	keyLevel[DATAPAD_KEY_LEN];
} datapadEntry_t;

typedef struct {
	int		version;

	// The head-up display page, which is the same numbers the head-up display
	// itself draws. Armour is here for both games although Academy's datapad
	// does not draw it today - that is a defect in the old screen rather than a
	// difference worth carrying forward.
	int		health, maxHealth;
	int		armor;
	int		force, maxForce;

	int		objectiveCount;
	datapadObjective_t	objectives[DATAPAD_MAX_OBJECTIVES];

	int		weaponCount;
	datapadEntry_t		weapons[DATAPAD_MAX_WEAPONS];

	int		forceCount;
	datapadEntry_t		force_powers[DATAPAD_MAX_FORCE];

	int		inventoryCount;
	datapadEntry_t		inventory[DATAPAD_MAX_INVENTORY];

	// More objectives than there was room for. Said rather than dropped
	// silently: a screen quietly missing the objective the player is looking
	// for is worse than one that says it cannot show it.
	int		objectivesDropped;

	// RPG-LAYER (FRC-10, FRC-11).
	qboolean		inCombat;
	qboolean		saberBranchUnlocked;
	qboolean		workbenchUnlocked;
	qboolean		ngPlusUnlocked;
	df3RpgState_t	rpg;
	int				xpCurLevel;
	int				xpNextLevel;
	int				secretsFound;
	int				totalSecrets;
} datapadState_t;
