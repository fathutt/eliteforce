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
	STAT_MAX_HEALTH,				// health / armor limit, changable by handicap

	// WHAT THE HEAD-UP DISPLAY NEEDS AND CANNOT WORK OUT FOR ITSELF.
	STAT_HUD_MODE,
	STAT_HUD_AMMO,
	STAT_HUD_VALUE,
	STAT_HUD_VEHICLE,
	STAT_HUD_VEHICLE_AMMO,

	// WHICH ITEM THE SELECTION OVERLAY IS SITTING ON, and it is here for the
	// same reason as everything above it: the client draws the overlay and
	// cannot work the answer out.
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

