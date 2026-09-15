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

#pragma once

// OUTCAST'S HALF OF THE WEAPON TABLE LOADER. ARC-99.

// The name Outcast's data uses for a slot is not always the name this
// enumeration uses for it. ext_data/weapons.dat under base_jo is JK2's file,
// and JK2 calls the player's starting gun the Bryar pistol - which is the slot
// weapon_t now calls WP_BLASTER_PISTOL, because ARC-12 made one enumeration for
// both games and Academy's names won. The translation is deliberate, it fills
// BOTH slots, and Outcast's file carries a block for each.
//
// Returning qtrue means "this name is answered here, stop looking". Everything
// else falls through to the shared list.
static qboolean G_WeaponNumForPerGameName( const char *tokenStr, int *weaponNum )
{
	if ( !Q_stricmp( tokenStr, "WP_BRYAR_PISTOL" ) )
	{	// JK2's name for what this enumeration calls WP_BLASTER_PISTOL
		*weaponNum = WP_BLASTER_PISTOL;
		return qtrue;
	}

	if ( !Q_stricmp( tokenStr, "WP_BLASTER_PISTOL" ) )
	{	// and the other way round, for the same reason
		*weaponNum = WP_BRYAR_PISTOL;
		return qtrue;
	}

	return qfalse;
}

// Outcast has none of Academy's three projectile effects.
#define DF3_WEAPON_FX_FUNCS_EXTRA

// The retail installation the player should check for a missing weapons.dat.
// This is the RETAIL name on purpose, not DF3_TITLE_OUTCAST - it names a folder
// on their disk. See code/qcommon/df3_titles.h.
#define DF3_RETAIL_GAME_NAME	"Jedi Outcast"
