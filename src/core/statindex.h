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
// code/game anyway; src/game/jo had a second copy of it, identical but for a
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
	// STAT_HUD_VEHICLE and STAT_HUD_VEHICLE_AMMO carry what a RIDER needs and
	// nobody else does: how fast he is going, whether his boost has recharged,
	// and how much is left in the vehicle's two guns. Academy only - Outcast
	// has no ridden vehicles - and -1 in either means "not riding".
	//
	// TWO SLOTS FOR FOUR NUMBERS, packed a byte each, and the packing is not
	// cleverness for its own sake: every one of the four is a PERCENTAGE, which
	// is what a byte holds exactly, and the retail display drew all four as
	// five-tic bars, so a percentage is what they always were. Four separate
	// slots would have taken this array to fifteen of its sixteen for one
	// screen's benefit.
	STAT_HUD_MODE,
	STAT_HUD_AMMO,
	STAT_HUD_VALUE,
	STAT_HUD_VEHICLE,
	STAT_HUD_VEHICLE_AMMO,

	// WHICH ITEM THE SELECTION OVERLAY IS SITTING ON, and it is here for the
	// same reason as everything above it: the client draws the overlay and
	// cannot work the answer out.
	//
	// The cursor is not the weapon in hand. ps->weapon is what the player is
	// holding; this is what he is scrolling PAST on his way to choosing, and
	// until he commits nothing about the world has changed. It lives in the
	// cgame as cg.weaponSelect, cg.forcepowerSelect and cg.inventorySelect,
	// and it has never crossed to the server, because until now nobody outside
	// the cgame drew it.
	//
	// WHY IT CROSSES NOW. The three overlays move to RmlUi (UI-89), which is
	// drawn by the client from the player state - exactly as hud.rml is. The
	// alternative was a syscall per overlay, and that would have made UI-90
	// stop being a deletion: three calls removed and three added is not a
	// smaller boundary, it is the same boundary rearranged.
	//
	// HOW IT GETS HERE, since the cgame cannot write the player state. The
	// cgame keeps every condition it already has - zoom mode, a sabre in
	// flight, being in a camera, a dead player - decides the new cursor, and
	// sends one client command. The game stores it and publishes it here. No
	// new syscall in either direction: cgi_SendClientCommand and ClientCommand
	// have both been there since 1999.
	//
	// PACKED, on the precedent two slots above: the kind in the high byte and
	// the item in the low one. Both fit a byte - the weapon and inventory
	// enumerations are nowhere near 255 and the force powers are eighteen - and
	// a whole word of zero means no overlay is up, which is also what a
	// freshly cleared player state says. That last part is deliberate: a zeroed
	// state must read as "nothing to show" rather than as "the cursor is on
	// item zero", which is the mistake HUDMODE_FOOT made and was fixed for.
	STAT_HUD_SELECT
} statIndex_t;


// The packing, defined once so that the game and the client cannot disagree
// about it. Low byte first, and a whole word of -1 means "nothing to show" -
// which is why the pack refuses to build one out of two valid halves.
#define HUD_PACK2( lo, hi )		( ( ( (hi) & 0xff ) << 8 ) | ( (lo) & 0xff ) )
#define HUD_UNPACK_LO( w )		( (w) & 0xff )
#define HUD_UNPACK_HI( w )		( ( (w) >> 8 ) & 0xff )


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


// The kinds STAT_HUD_SELECT can be carrying, in its high byte.
//
// HUDSEL_NONE is zero so that a cleared player state means no overlay. The
// item in the low byte is meaningless when the kind is none, and the client
// must not read it.
typedef enum {
	HUDSEL_NONE = 0,
	HUDSEL_WEAPON,
	HUDSEL_FORCE,
	HUDSEL_INVENTORY
} hudSelectKind_t;

// How long an overlay stays up after the last time the cursor moved. The
// cgame's own WEAPON_SELECT_TIME, which both games define as 1400 and which
// the client cannot see - it is in cg_local.h. The GAME clears the slot when
// this expires, so the client needs no timer and no second command arrives to
// say "now hide it".
#define HUD_SELECT_TIME		1400



#endif	// #ifndef STATINDEX_H


/////////////////////// eof /////////////////////

