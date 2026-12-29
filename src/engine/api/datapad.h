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

// Raised when a field's MEANING changes, not when one is added.
#define DATAPAD_VERSION			3

// Caps, and each is the game's own limit rounded up rather than a guess. The
// count that comes back is what to read; the cap is only how much room there is.
#define DATAPAD_MAX_OBJECTIVES	32
#define DATAPAD_MAX_WEAPONS		16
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

// One selectable entry on the weapons or inventory grid.
typedef struct {
	int		index;					// the game's own number for it
	int		level;
	int		ammo;					// rounds left, or -1 where the idea does not apply
	qboolean	enabled;
	char	icon[MAX_QPATH];
	char	key[DATAPAD_KEY_LEN];	// string-table key for the description
} datapadEntry_t;

typedef struct {
	int		totalBudgetMW;
	int		alloc[4];				// Forcefields, Gravity, LightingSensors, TurretsMedbays
	int		blackoutActive;
} datapadEps_t;

typedef struct {
	int		techData;
	int		bioData;
	int		tactData;
	unsigned int unlockedModulesMask;
	unsigned int equippedModulesMask;
	unsigned int perksMask;
	unsigned int squadPerksMask;
} datapadProg_t;

typedef struct {
	int		active;
	char	speaker[32];
	char	prompt[256];
	int		choiceCount;
	char	choices[4][96];
} datapadDialog_t;

typedef struct {
	int		version;

	int		health, maxHealth;
	int		armor;

	int		objectiveCount;
	datapadObjective_t	objectives[DATAPAD_MAX_OBJECTIVES];

	int		weaponCount;
	datapadEntry_t		weapons[DATAPAD_MAX_WEAPONS];

	int		inventoryCount;
	datapadEntry_t		inventory[DATAPAD_MAX_INVENTORY];

	int		objectivesDropped;

	datapadEps_t	eps;
	datapadProg_t	prog;
	datapadDialog_t	dialog;
} datapadState_t;
