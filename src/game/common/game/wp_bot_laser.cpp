/*
===========================================================================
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

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// Academy's copy is the base, with the owner's decision of 14 September in it:
// the damage is read from weaponData[WP_BOT_LASER] rather than written as the
// constant BRYAR_PISTOL_DAMAGE. Same number today - the table row is seeded
// from that constant - but the table follows weapons.dat and the constant does
// not.
#include "game/g_local.h"
#include "game/w_local.h"
#include "game/g_functions.h"

//	Bot Laser
//---------------------------------------------------------
void WP_BotLaser( gentity_t *ent )
//---------------------------------------------------------
{
	gentity_t	*missile = CreateMissile( muzzle, forwardVec, BRYAR_PISTOL_VEL, 10000, ent );

	missile->classname = "bryar_proj";
	missile->s.weapon = WP_BRYAR_PISTOL;

	// BRYAR_PISTOL_DAMAGE here until 14 September 2026. The number does not
	// change - g_weaponLoad.cpp seeds the WP_BOT_LASER row from that very
	// constant, so both spellings are 14 today - but the constant stops
	// following weapons.dat and the table does not. Owner's decision: take
	// Outcast's in both. Fifth time the better line has been Outcast's.
	missile->damage = weaponData[WP_BOT_LASER].damage;
	missile->dflags = DAMAGE_DEATH_KNOCKBACK;
	missile->methodOfDeath = MOD_ENERGY;
	missile->clipmask = MASK_SHOT | CONTENTS_LIGHTSABER;
}