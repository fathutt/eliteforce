/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// What the datapad shows, as data.
//
// The screen used to be drawn by the client game: five entry points -
// CG_DRAW_DATAPAD_HUD and four pages - each of which reached into the game
// module and painted a page. That works because single player keeps the client
// game and the game in one process, and it is the reason the datapad could not
// be a document like every other screen: the engine had the frame and none of
// the contents.
//
// So the contents come across as a struct, once, when the screen opens. The
// client game fills it in - it is the only side that can - and everything after
// that is layout, in RML, checkable with the same inspector commands as the
// settings screen.
//
// WHY A PULL AND NOT A PUSH. There is no state to keep in step this way: the
// client asks at the moment it needs an answer, gets the answer that is true
// then, and nothing has to be invalidated when a weapon is picked up. It also
// replaces five entry points with one.
//
// WHY STRINGS RATHER THAN INDICES. Every text on this screen is a string-table
// key derived from a table in the client game - weaponDesc[], inventoryDesc[],
// forcepowerDesc[] - and the two games disagree about all of them, down to the
// prefix: Academy says SP_INGAME_ and Outcast says INGAME_. Sending the index
// would mean mirroring three tables per game on the engine side and keeping
// them in step forever. The key is the answer; the table stays where it is.
//
// OBJECTIVES ARE THE EXCEPTION, and they carry their TEXT. There is no key to
// send: Academy addresses an objective by the name of its enum entry, Outcast
// by a number packed into a string ID, and neither is a key the engine could
// look up without carrying that game's table. The text is resolved where the
// table lives and travels as words.
//
// The same argument covers the icons. A shader name is resolved by the renderer
// for whoever asks, so the engine registers what it is told to and does not
// need to know that WP_BRYAR_PISTOL is drawn from gfx/hud/w_icon_bryar.

#pragma once

#include "../qcommon/q_shared.h"

// Raised when a field's MEANING changes, not when one is added: the two sides
// are built together, so this catches a stale game module in a mod directory
// rather than a mismatch inside one build.
#define DATAPAD_VERSION			1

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
} datapadState_t;
