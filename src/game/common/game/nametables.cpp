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
// src/core/q_shared.h and are the same number in both games - the names are
// the only thing that was one-sided, and a name for an enumerator both games
// have is not per-game data by any reading.
//
// THE SAME DEBT IS STILL OPEN FOR TWO MORE. src/game/common/game/teams.h declares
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


// ARC-87: TeamTable and ClassTable, the debt this file named on the day it was
// created. teams.h declared both for both games and only Academy defined them;
// Outcast linked because nothing in Outcast said the names. It named the same
// things differently instead - plain const char * arrays TeamNames[] and
// ClassNames[] in its own NPC_stats.cpp, searched with a loop.
//
// AND THE TWO GAMES SPELL THE SAME FIELD DIFFERENTLY IN THEIR DATA. A .npc file
// in base_ja says "class CLASS_ATST"; one in base_jo says "class atst". That is
// a DATA difference, not a code one, so no data is edited to fix it: the table
// carries BOTH spellings and one parser reads either. Raven had already decided
// this for teams - TeamTable below has carried "player" and ENUM2STRING(
// TEAM_PLAYER ) side by side since 2003 - and ClassTable is now the same shape.
//
// Of the 66 classes, 65 of Outcast's names are the enumerator without CLASS_
// and in lower case. The single exception is CLASS_GALAKMECH, which base_jo
// spells "galak_mech". Both halves were generated from Academy's list and
// checked against Outcast's array before it was deleted; the static_assert
// Outcast carried for that array moves to teams.h, where the enum lives.
//
// ONE BEHAVIOUR CHANGE, and it is only reachable through broken data. Outcast's
// TranslateTeamName returned TEAM_FREE for a name it did not know, and
// TranslateClassName returned CLASS_NONE - both zero, both meaning "no team" and
// "no class". GetIDForString returns -1. So a .npc or a map entity naming a team
// that does not exist used to become "no team" silently and now becomes -1,
// which matches nothing. Academy has behaved this way for twenty years.

stringID_table_t TeamTable[] =
{
	{ "free", TEAM_FREE },			// caution, some code checks a team_t via "if (!team_t_varname)" so I guess this should stay as entry 0, great or what? -slc
	ENUM2STRING(TEAM_FREE),			// caution, some code checks a team_t via "if (!team_t_varname)" so I guess this should stay as entry 0, great or what? -slc
	{ "player", TEAM_PLAYER },
	ENUM2STRING(TEAM_PLAYER),
	{ "enemy", TEAM_ENEMY },
	ENUM2STRING(TEAM_ENEMY),
	{ "neutral", TEAM_NEUTRAL },	// most droids are team_neutral, there are some exceptions like Probe,Seeker,Interrogator
	ENUM2STRING(TEAM_NEUTRAL),	// most droids are team_neutral, there are some exceptions like Probe,Seeker,Interrogator
	{ "",	-1 }
};

stringID_table_t ClassTable[] =
{
	ENUM2STRING(CLASS_NONE),				// hopefully this will never be used by an npc), just covering all bases
	ENUM2STRING(CLASS_ATST),				// technically droid...
	{ "atst", CLASS_ATST },
	ENUM2STRING(CLASS_BARTENDER),
	{ "bartender", CLASS_BARTENDER },
	ENUM2STRING(CLASS_BESPIN_COP),
	{ "bespin_cop", CLASS_BESPIN_COP },
	ENUM2STRING(CLASS_CLAW),
	{ "claw", CLASS_CLAW },
	ENUM2STRING(CLASS_COMMANDO),
	{ "commando", CLASS_COMMANDO },
	ENUM2STRING(CLASS_DESANN),
	{ "desann", CLASS_DESANN },
	ENUM2STRING(CLASS_FISH),
	{ "fish", CLASS_FISH },
	ENUM2STRING(CLASS_FLIER2),
	{ "flier2", CLASS_FLIER2 },
	ENUM2STRING(CLASS_GALAK),
	{ "galak", CLASS_GALAK },
	ENUM2STRING(CLASS_GLIDER),
	{ "glider", CLASS_GLIDER },
	ENUM2STRING(CLASS_GONK),				// droid
	{ "gonk", CLASS_GONK },
	ENUM2STRING(CLASS_GRAN),
	{ "gran", CLASS_GRAN },
	ENUM2STRING(CLASS_HOWLER),
	{ "howler", CLASS_HOWLER },
	ENUM2STRING(CLASS_RANCOR),
	{ "rancor", CLASS_RANCOR },
	ENUM2STRING(CLASS_SAND_CREATURE),
	{ "sand_creature", CLASS_SAND_CREATURE },
	ENUM2STRING(CLASS_WAMPA),
	{ "wampa", CLASS_WAMPA },
	ENUM2STRING(CLASS_IMPERIAL),
	{ "imperial", CLASS_IMPERIAL },
	ENUM2STRING(CLASS_IMPWORKER),
	{ "impworker", CLASS_IMPWORKER },
	ENUM2STRING(CLASS_INTERROGATOR),		// droid
	{ "interrogator", CLASS_INTERROGATOR },
	ENUM2STRING(CLASS_JAN),
	{ "jan", CLASS_JAN },
	ENUM2STRING(CLASS_JEDI),
	{ "jedi", CLASS_JEDI },
	ENUM2STRING(CLASS_KYLE),
	{ "kyle", CLASS_KYLE },
	ENUM2STRING(CLASS_LANDO),
	{ "lando", CLASS_LANDO },
	ENUM2STRING(CLASS_LIZARD),
	{ "lizard", CLASS_LIZARD },
	ENUM2STRING(CLASS_LUKE),
	{ "luke", CLASS_LUKE },
	ENUM2STRING(CLASS_MARK1),			// droid
	{ "mark1", CLASS_MARK1 },
	ENUM2STRING(CLASS_MARK2),			// droid
	{ "mark2", CLASS_MARK2 },
	ENUM2STRING(CLASS_GALAKMECH),		// droid
	{ "galak_mech", CLASS_GALAKMECH },
	ENUM2STRING(CLASS_MINEMONSTER),
	{ "minemonster", CLASS_MINEMONSTER },
	ENUM2STRING(CLASS_MONMOTHMA),
	{ "monmotha", CLASS_MONMOTHMA },	// Outcast's NPCs.cfg spells it so; kept for it
	ENUM2STRING(CLASS_MORGANKATARN),
	{ "morgankatarn", CLASS_MORGANKATARN },
	ENUM2STRING(CLASS_MOUSE),			// droid
	{ "mouse", CLASS_MOUSE },
	ENUM2STRING(CLASS_MURJJ),
	{ "murjj", CLASS_MURJJ },
	ENUM2STRING(CLASS_PRISONER),
	{ "prisoner", CLASS_PRISONER },
	ENUM2STRING(CLASS_PROBE),			// droid
	{ "probe", CLASS_PROBE },
	ENUM2STRING(CLASS_PROTOCOL),			// droid
	{ "protocol", CLASS_PROTOCOL },
	ENUM2STRING(CLASS_R2D2),				// droid
	{ "r2d2", CLASS_R2D2 },
	ENUM2STRING(CLASS_R5D2),				// droid
	{ "r5d2", CLASS_R5D2 },
	ENUM2STRING(CLASS_REBEL),
	{ "rebel", CLASS_REBEL },
	ENUM2STRING(CLASS_REBORN),
	{ "reborn", CLASS_REBORN },
	ENUM2STRING(CLASS_REELO),
	{ "reelo", CLASS_REELO },
	ENUM2STRING(CLASS_REMOTE),
	{ "remote", CLASS_REMOTE },
	ENUM2STRING(CLASS_RODIAN),
	{ "rodian", CLASS_RODIAN },
	ENUM2STRING(CLASS_SEEKER),			// droid
	{ "seeker", CLASS_SEEKER },
	ENUM2STRING(CLASS_SENTRY),
	{ "sentry", CLASS_SENTRY },
	ENUM2STRING(CLASS_SHADOWTROOPER),
	{ "shadowtrooper", CLASS_SHADOWTROOPER },
	ENUM2STRING(CLASS_SABOTEUR),
	{ "saboteur", CLASS_SABOTEUR },
	ENUM2STRING(CLASS_STORMTROOPER),
	{ "stormtrooper", CLASS_STORMTROOPER },
	ENUM2STRING(CLASS_SWAMP),
	{ "swamp", CLASS_SWAMP },
	ENUM2STRING(CLASS_SWAMPTROOPER),
	{ "swamptrooper", CLASS_SWAMPTROOPER },
	ENUM2STRING(CLASS_NOGHRI),
	{ "noghri", CLASS_NOGHRI },
	ENUM2STRING(CLASS_TAVION),
	{ "tavion", CLASS_TAVION },
	ENUM2STRING(CLASS_ALORA),
	{ "alora", CLASS_ALORA },
	ENUM2STRING(CLASS_TRANDOSHAN),
	{ "trandoshan", CLASS_TRANDOSHAN },
	ENUM2STRING(CLASS_UGNAUGHT),
	{ "ugnaught", CLASS_UGNAUGHT },
	ENUM2STRING(CLASS_JAWA),
	{ "jawa", CLASS_JAWA },
	ENUM2STRING(CLASS_WEEQUAY),
	{ "weequay", CLASS_WEEQUAY },
	ENUM2STRING(CLASS_TUSKEN),
	{ "tusken", CLASS_TUSKEN },
	ENUM2STRING(CLASS_BOBAFETT),
	{ "bobafett", CLASS_BOBAFETT },
	ENUM2STRING(CLASS_ROCKETTROOPER),
	{ "rockettrooper", CLASS_ROCKETTROOPER },
	ENUM2STRING(CLASS_SABER_DROID),
	{ "saber_droid", CLASS_SABER_DROID },
	ENUM2STRING(CLASS_PLAYER),
	{ "player", CLASS_PLAYER },
	ENUM2STRING(CLASS_ASSASSIN_DROID),
	{ "assassin_droid", CLASS_ASSASSIN_DROID },
	ENUM2STRING(CLASS_HAZARD_TROOPER),
	{ "hazard_trooper", CLASS_HAZARD_TROOPER },
	ENUM2STRING(CLASS_VEHICLE),
	{ "vehicle", CLASS_VEHICLE },
	// TWO SPELLINGS ACADEMY'S OWN DATA USES AND THE ENUM DOES NOT. Academy
	// ships galak_mech.npc and morgankatarn.npc with these; they matched
	// nothing, so both NPCs spawned with no class (FND-08 made that a
	// warning). Its third, CLASS_MONMOTHMA, was right and the enum wrong, so
	// the enum was renamed instead. No retail map or script of either game
	// spawns the three; a console spawn or a mod does, and now gets the class
	// the file meant - the mech's armour and AI, and the neutral handling of
	// the other two (FND-120).
	{ "CLASS_GALAK_MECH", CLASS_GALAKMECH },
	{ "CLASS_MORGAN", CLASS_MORGANKATARN },
	{ "morgan", CLASS_MORGANKATARN },	// Outcast NPCs.cfg spells MorganKatarn's class "morgan"
	{ "",	-1 }
};

// The data spellings above, counted so the size check below still means
// "every class has both of its own spellings".
static const int CLASS_DATA_ALIASES = 3;

// WHAT THE TWO ASSERTIONS BELOW ACTUALLY CHECK, and what they do not.
//
// Every team and every class carries TWO entries - the lower-case spelling
// base_jo uses and the ENUM2STRING spelling base_ja uses - except CLASS_NONE,
// which has one, because its lower-case name would be the empty string and an
// empty name is how GetIDForString knows the table has ended. The terminator
// makes that one back up, so ClassTable is exactly twice CLASS_NUM_CLASSES;
// TeamTable keeps both spellings for TEAM_FREE as well, so it is twice
// TEAM_NUM_TEAMS plus its terminator.
//
// This catches an entry ADDED to the enum and forgotten here, which is the way
// this drifts in practice. It does NOT catch an entry pointed at the wrong
// enumerator - a size is not an order. That is what the enum's own comment
// asks for and no compiler can check.
static_assert( sizeof( ClassTable ) / sizeof( ClassTable[0] ) == CLASS_NUM_CLASSES * 2 + CLASS_DATA_ALIASES,
	"ClassTable and class_t have drifted apart: every class needs both spellings, "
	"CLASS_NONE has one, and the terminator makes up the difference" );

static_assert( sizeof( TeamTable ) / sizeof( TeamTable[0] ) == TEAM_NUM_TEAMS * 2 + 1,
	"TeamTable and team_t have drifted apart: every team needs both spellings, "
	"plus the terminator" );
