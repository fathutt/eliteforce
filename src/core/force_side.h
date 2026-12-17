/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_FORCE_SIDE_H
#define DF3_FORCE_SIDE_H

/*
WHICH SIDE OF THE FORCE A POWER BELONGS TO.

Academy shipped this answer and never asked it. src/game/ja/game/wp_saber.cpp
carried

    int forcePowerDarkLight[NUM_FORCE_POWERS] = //0 == neutral

fully written out and correct, and NOTHING IN EITHER GAME READ IT - not one
site, measured over the whole tree. Twelve lines further down the same file
there is the other half of the story, commented out in the shipped source:

    // if (traceEnt->client->ps.forceSide == FORCE_DARKSIDE)
    //     We no longer care if the victim is dark or light

so the field, the table and a use of both are all still here, and what was taken
out is the system that would have given them meaning. Rebuilding that system is
FRC-07 and FRC-08; this file is the part of it that already existed.

AND THE TABLE HAD A LOADED GUN IN IT. Its comments ran

    0,//FP_SABERATTACK
    0,//FP_SABERDEFEND
    0,//FP_SABERTHROW

while the enum runs FP_SABERTHROW, FP_SABER_DEFENSE, FP_SABER_OFFENSE. Three
entries, named in the wrong order, and it cost nothing ONLY because all three
values are nought: the first person to give one of them a side would have given
it to a different power, with no warning from anywhere. That is why this is a
list of names rather than a list of positions - a name cannot be off by one.

TWO THINGS GUARD IT, and neither is this comment:

  the compiler   the list is counted against NUM_FORCE_POWERS with a
                 static_assert, so a power nobody classified is a hard error;
                 the switch also has no default, which makes -Wswitch say which
                 one it was;
  a gate         tools/ci/check_force_side.py reads the list here and the
                 forcePowers_t body in q_shared.h and requires the same names in
                 the same order.

INCLUDE THIS AFTER q_shared.h. The list names enumerators, so it needs them.
*/

/*
The sides, as numbers. src/game/ja/game/wp_saber.h has had these two since 2003 as
FORCE_LIGHTSIDE and FORCE_DARKSIDE, and ps.forceSide is written with them; the
call site static_asserts that these agree rather than trusting that they do.
*/
#define DF3_FORCE_NEUTRAL	0
#define DF3_FORCE_LIGHT		1
#define DF3_FORCE_DARK		2

/*
Every power, in the order of forcePowers_t, with the side Academy gave it.

The eleven of Outcast first, then Academy's five. Push and pull are NEUTRAL, and
that is Academy's answer rather than an oversight - both sides use them - which
is worth knowing because Dark Forces II classifies the same pair differently
(Throw dark, Pull neutral). When the two disagree, this table wins: these are
our powers.
*/
#define DF3_FORCE_SIDE_LIST(X) \
	X( FP_HEAL,          DF3_FORCE_LIGHT   ) \
	X( FP_LEVITATION,    DF3_FORCE_NEUTRAL ) \
	X( FP_SPEED,         DF3_FORCE_NEUTRAL ) \
	X( FP_PUSH,          DF3_FORCE_NEUTRAL ) \
	X( FP_PULL,          DF3_FORCE_NEUTRAL ) \
	X( FP_TELEPATHY,     DF3_FORCE_LIGHT   ) \
	X( FP_GRIP,          DF3_FORCE_DARK    ) \
	X( FP_LIGHTNING,     DF3_FORCE_DARK    ) \
	X( FP_SABERTHROW,    DF3_FORCE_NEUTRAL ) \
	X( FP_SABER_DEFENSE, DF3_FORCE_NEUTRAL ) \
	X( FP_SABER_OFFENSE, DF3_FORCE_NEUTRAL ) \
	X( FP_RAGE,          DF3_FORCE_DARK    ) \
	X( FP_PROTECT,       DF3_FORCE_LIGHT   ) \
	X( FP_ABSORB,        DF3_FORCE_LIGHT   ) \
	X( FP_DRAIN,         DF3_FORCE_DARK    ) \
	X( FP_SEE,           DF3_FORCE_NEUTRAL )

/*
AND THE LIST IS COMPLETE, as an error rather than as a warning.

-Wswitch below notices a power that nobody classified, but the game modules are
not built with -Werror, so on its own it is a line in a log that a build of two
thousand files walks straight past - measured, by dropping FP_SEE and watching
release go green. This counts the list against the enum instead, and a count
that does not add up is a hard error in every translation unit that includes the
file.
*/
#define DF3_FORCE_SIDE_ONE( name, side ) + 1
enum { DF3_FORCE_SIDE_LIST_COUNT = 0 DF3_FORCE_SIDE_LIST( DF3_FORCE_SIDE_ONE ) };
#undef DF3_FORCE_SIDE_ONE

static_assert( DF3_FORCE_SIDE_LIST_COUNT == (int)NUM_FORCE_POWERS,
	"DF3_FORCE_SIDE_LIST does not classify every force power" );

/*
The reader the table never had.

A switch and not an array lookup, because an array would take an index and the
whole point of the paragraph above is that an index is what went wrong. There is
no default: a power added to forcePowers_t and not to the list here does not
compile, which is the guard the array could not have.
*/
static inline int DF3_ForceSideOf( forcePowers_t power )
{
	switch ( power ) {
#define DF3_FORCE_SIDE_CASE( name, side ) case name: return side;
	DF3_FORCE_SIDE_LIST( DF3_FORCE_SIDE_CASE )
#undef DF3_FORCE_SIDE_CASE
	case NUM_FORCE_POWERS:
		break;
	}
	return DF3_FORCE_NEUTRAL;
}

/* Does this power move the person who uses it towards one side? FRC-07 reads it. */
static inline int DF3_ForceSideIsAligned( forcePowers_t power )
{
	return DF3_ForceSideOf( power ) != DF3_FORCE_NEUTRAL;
}

/* FRC-09: Outcast players may only use light and neutral Force powers (NPCs keep dark powers). */
static inline int DF3_IsPlayerForcePowerAllowed( forcePowers_t power, int isOutcast )
{
	if ( isOutcast && DF3_ForceSideOf( power ) == DF3_FORCE_DARK ) {
		return 0;
	}
	return 1;
}

#endif
