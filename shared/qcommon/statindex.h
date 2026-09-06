/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// Filename:	statindex.h
//
// accessed from both server and game modules - which is why it is here and not
// in the gamecode. The original comment said as much and the file sat in
// code/game anyway; games/jo had a second copy of it, identical but for a
// copyright line, and that one is gone.

#ifndef STATINDEX_H
#define STATINDEX_H


// player_state->stats[] indexes
typedef enum {
	STAT_HEALTH,
	STAT_ITEMS,
	STAT_WEAPONS,					// 16 bit fields
	STAT_ARMOR,
	STAT_DEAD_YAW,					// look this direction when dead (FIXME: get rid of?)
	STAT_CLIENTS_READY,				// bit mask of clients wishing to exit the intermission (FIXME: configstring?)
	STAT_MAX_HEALTH,				// health / armor limit, changable by handicap

	// WHAT THE HEAD-UP DISPLAY NEEDS AND CANNOT WORK OUT FOR ITSELF.
	//
	// Both are written by the game every frame and read by the client, and
	// both are here rather than as fields of their own because this array is
	// what the engine has always used for numbers the display shows -
	// STAT_HEALTH and STAT_ARMOR are the precedent. It crosses the wire whole,
	// it is saved whole, and seven of its sixteen slots were in use.
	//
	// STAT_HUD_MODE is a hudMode_t: which of the five states the display is
	// in. Two of the five are visible in eFlags, which the client receives;
	// the other two are a dflags bit and a classname on the entity being
	// looked through, and entityState_t carries neither.
	//
	// STAT_HUD_AMMO is how much ammunition the weapon in hand has. The client
	// cannot work this out either: ps.ammo[] is indexed by AMMO type, and the
	// weapon-to-ammo mapping lives in weaponData[], which is a game table.
	// Its two negative answers are named below, and they are named for a
	// reason worth reading: "a sabre is in hand" is a fact about a WEAPON
	// NUMBER, and the two games do not agree on their weapon numbers. A client
	// comparing against WP_SABER would be right in one game and wrong in the
	// other, so the game answers the question instead of exporting the enum.
	//
	// STAT_HUD_VALUE is the health of the THING THE PLAYER IS INSIDE, as a
	// percentage, and minus one when there is no such thing. Three of the five
	// modes replace the player's own numbers with one belonging to something
	// else - an emplaced gun's chair, an ATST, a panel turret - and Academy's
	// fifth adds a vehicle's hull beside them. Every one of those numbers is
	// read out of g_entities: the chair's owner, the ATST's activator, the
	// entity being looked through. None of it crosses the wire, and none of it
	// can be derived from what does.
	//
	// A PERCENTAGE RATHER THAN THE RAW HEALTH, because the retail display drew
	// each of them as a bar filled to a fraction and never showed the number.
	// There is no "out of what" to show beside it: the maxima differ per mode
	// and two of them are hard-coded fallbacks. A percentage is what the bar
	// said, in digits.
	STAT_HUD_MODE,
	STAT_HUD_AMMO,
	STAT_HUD_VALUE
} statIndex_t;


// The two things STAT_HUD_AMMO says when it is not a count.
//
// HUD_AMMO_NONE  - there is no ammunition to show: no weapon at all, or one
//                  that does not consume any, such as the stun baton. The
//                  corner stays empty.
// HUD_AMMO_SABER - a sabre is in hand, and that corner shows a FIGHTING STYLE
//                  instead of a number. It is a different answer from "none"
//                  because it asks the display for something else rather than
//                  for nothing, and the display has to be able to tell them
//                  apart without knowing what a sabre is.
//
// A weapon with zero rounds still reports 0. Zero IS the number, and a player
// needs to see it.
#define HUD_AMMO_NONE	(-1)
#define HUD_AMMO_SABER	(-2)



#endif	// #ifndef STATINDEX_H


/////////////////////// eof /////////////////////

