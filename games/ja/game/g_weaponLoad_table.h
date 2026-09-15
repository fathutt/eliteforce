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

// ACADEMY'S HALF OF THE WEAPON TABLE LOADER. ARC-99.

// Academy's weapons.dat names every slot by this enumeration's own name, so
// there is nothing to translate and everything falls through to the shared
// list. Outcast's copy of this file is where the interesting half is.
static qboolean G_WeaponNumForPerGameName( const char *tokenStr, int *weaponNum )
{
	(void)tokenStr;
	(void)weaponNum;
	return qfalse;
}

// Concussion rifle, Tusken rifle, Noghri stick - three projectile effects that
// exist only in Academy's cgame, so only Academy's table can name them.
void FX_ConcProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );
void FX_TuskenShotProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );
void FX_NoghriShotProjectileThink( centity_t *cent, const struct weaponInfo_s *weapon );

#define DF3_WEAPON_FX_FUNCS_EXTRA \
	{"conc_func",			FX_ConcProjectileThink}, \
	{"tusk_shot_func",		FX_TuskenShotProjectileThink}, \
	{"noghri_shot_func",	FX_NoghriShotProjectileThink},

// See the note in Outcast's copy: this is the RETAIL name, on purpose.
#define DF3_RETAIL_GAME_NAME	"Jedi Academy"
