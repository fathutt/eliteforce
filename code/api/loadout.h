/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// WHAT THE PLAYER KNOWS AND CARRIES, as data.
//
// Two screens in the old interface edit this: Force allocation and the mission
// briefing's equipment. They do it by reaching into the game's own memory -
//
//     client_t *cl = &svs.clients[0];
//     pState = cl->gentity->client;
//     pState->forcePowerLevel[power]++;
//
// - ten times over in ui_main.cpp, and the equipment screen does the same to
// stats[STAT_WEAPONS], ammo[] and inventory[]. That is the interface writing
// into the game's player, from the other side of an interface that exists so
// that it does not have to.
//
// It is also the second thing to depend on a hole in the network layer, and the
// first is the head-up display. playerState_t declares forcePowersKnown and
// forcePowerLevel[] and playerStateFields[] does not carry either, so they are
// never delta-encoded and never arrive in a snapshot - which is why every
// reader of them reaches for g_entities[0] instead. FIX-21. This does not close
// that hole; it stops two screens depending on it.
//
// A PULL AND A PUSH, not a shared structure. The game fills one of these when
// asked and applies one when given one, and in between it is the engine's own
// memory laid out by the engine's own compiler. Nothing here is a pointer, so
// there is nothing for the two sides to disagree about but the numbers.

#pragma once

// Moves when the shape below changes. A module built against an older contract
// answers its own number and the screen says so rather than showing a player
// who owns nothing.
#define LOADOUT_VERSION		1

typedef struct {
	int		version;

	// FORCE. The array is sized by the engine's own enum rather than by a cap
	// of its own, which is the opposite of what datapad.h does and deliberate:
	// this one mirrors playerState_t field for field, and a cap that fell
	// behind the enum would truncate a power silently instead of failing to
	// build.
	int		powersKnown;						// one bit per power
	int		powerLevel[NUM_FORCE_POWERS];
	int		powerMax;							// how much Force there is to spend

	// EQUIPMENT.
	int		weapons;							// stats[STAT_WEAPONS], one bit each
	int		weapon;								// the one in hand
	int		ammo[MAX_AMMO];
	int		inventory[MAX_INVENTORY];
} loadout_t;
