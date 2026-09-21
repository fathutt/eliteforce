/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_FORCE_FLOOR_H
#define DF3_FORCE_FLOOR_H

/*
THE CAMPAIGN'S FORCE LOADOUT AS A FLOOR RATHER THAN AS AN ASSIGNMENT.

Outcast never lets a person spend a point. Every map's start script stamps the
WHOLE loadout - all eight powers at once - and it does so on every map: measured
on the retail scripts, twenty-seven single-player files named start,
player_setup, initplayer or force-weapons_<level>, at about one call per power
per map. So the script is not "you have earned Pull", it is "this is your
loadout for Bespin", and anything a person put in for themselves would be
written over at the next loading screen.

With g_forceManual on, the script's number becomes a MINIMUM for the player. The
campaign stays winnable - every puzzle still gets the power it was built around -
and what a person adds on top survives the map change.

THE RULE IS HERE AND NOT IN THE ENGINE because the engine half cannot be checked
on this bench: it takes retail scripts to observe, and the bench has none. The
DECISION can be checked, on every combination of its four inputs, and that is
what tests/force_floor_test.cpp does. The wiring is one call.
*/

/*
What level to store, given what the script asked for and what is already there.

  wanted    the level the script named
  current   the level the character already has
  manual    g_forceManual
  isPlayer  entity 0 and nobody else

NOUGHT IS NOT RAISED, and the guard is not decoration: setting a power to nought
is how a cutscene takes the saber and the powers away, and a maximum applied
there would leave the player armed through a scene written for somebody who is
not.

AN NPC IS NEVER RAISED EITHER. Its levels are its character sheet - a reborn set
to Push 1 is a weaker reborn on purpose - and lifting it to whatever the last one
had would be a different fight.
*/
static int DF3_ForceFloorLevel( int wanted, int current, int manual, int isPlayer )
{
	if ( !manual || !isPlayer ) {
		return wanted;
	}
	if ( wanted <= 0 ) {
		return wanted;
	}
	// `>` and not `>=`, and the two are the SAME FUNCTION - at equality both
	// branches return the same number. Said here because a mutation swapping
	// them is green and that is not a hole: it is the one change to this file
	// that cannot be observed, and a reader who spots it deserves to know it
	// was looked at rather than missed.
	if ( current > wanted ) {
		return current;
	}
	return wanted;
}

#endif
