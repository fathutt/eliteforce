/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Which animation name table the engine is looking at.
//
// The tables themselves are games/<game>/cgame/animtable.cpp, one per game, and
// this binary links both: the menu code turns animation names from .menu files
// into ids with no game module loaded, so the question "which game" is answered
// at runtime and not by a define.
//
// The count is cached per table rather than globally, because com_game is fixed
// before the first menu is parsed but a cached count keyed on nothing at all is
// the kind of thing that survives a design change badly.

#include "core/q_shared.h"
#include "core/game_desc.h"
#include "engine/api/anim_names.h"

static bool Anim_UseLegacyTable( void )
{
	const df3GameDesc_t *desc = DF3_GameDesc();
	return desc && desc->loaded && desc->legacyAnimTable;
}

stringID_table_t *Anim_Table( void )
{
	return Anim_UseLegacyTable() ? animTableOutcast : animTableAcademy;
}

int Anim_Count( void )
{
	static int defaultCount = -1;
	static int legacyCount = -1;

	int *cached = Anim_UseLegacyTable() ? &legacyCount : &defaultCount;

	if ( *cached < 0 ) {
		const stringID_table_t *table = Anim_Table();
		int count = 0;

		while ( table[count].name ) {
			count++;
		}

		*cached = count;
	}

	return *cached;
}
