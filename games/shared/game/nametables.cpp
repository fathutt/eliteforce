/*
===========================================================================
Copyright (C) 2026 the DF3 Engine contributors

This program is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published by
the Free Software Foundation.

This program is distributed in the hope that it will be useful, but WITHOUT
ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
FITNESS FOR A PARTICULAR PURPOSE.  See the GNU General Public License for
more details.

You should have received a copy of the GNU General Public License along
with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// Shared gamecode: the tables that turn a name in a data file into an
// enumerator. One definition for both games.
//
// FPTable came here at ARC-86, when wp_saberLoad.cpp became shared: that file
// parses "forceRestrict" out of a .sab and needs the force-power names. It used
// to sit in Academy's NPC_stats.cpp, and Outcast had no copy at all.
//
// THE ENUM IS ALREADY SHARED. NUM_FORCE_POWERS and every FP_ enumerator live in
// code/qcommon/q_shared.h and are the same number in both games - the names are
// the only thing that was one-sided, and a name for an enumerator both games
// have is not per-game data by any reading.
//
// THE SAME DEBT IS STILL OPEN FOR TWO MORE. games/shared/game/teams.h declares
// TeamTable and ClassTable for both games, and ONLY ACADEMY DEFINES THEM -
// Outcast links because nothing in Outcast names them. That is not a pattern to
// copy, it is the same hole one step from being fallen into: the first shared
// file that parses a team or a class name out of a data file will not link for
// Outcast. They belong here, next to this one, and moving them is its own step
// because Academy's definitions sit in a file that is still a pair.
#include "game/g_local.h"

stringID_table_t FPTable[] =
{
	ENUM2STRING(FP_HEAL),
	ENUM2STRING(FP_LEVITATION),
	ENUM2STRING(FP_SPEED),
	ENUM2STRING(FP_PUSH),
	ENUM2STRING(FP_PULL),
	ENUM2STRING(FP_TELEPATHY),
	ENUM2STRING(FP_GRIP),
	ENUM2STRING(FP_LIGHTNING),
	ENUM2STRING(FP_SABERTHROW),
	ENUM2STRING(FP_SABER_DEFENSE),
	ENUM2STRING(FP_SABER_OFFENSE),
	//new Jedi Academy powers
	ENUM2STRING(FP_RAGE),
	ENUM2STRING(FP_PROTECT),
	ENUM2STRING(FP_ABSORB),
	ENUM2STRING(FP_DRAIN),
	ENUM2STRING(FP_SEE),
	{ "",	-1 }
};
