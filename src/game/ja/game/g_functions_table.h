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

// ACADEMY'S DISPATCH CASES. ARC-95.
//
// The shared src/game/common/game/g_functions.cpp carries every case both games
// have; this file carries the ones only Academy can link. Almost all of them
// belong to things Academy added and Outcast never had: the TIE bomber, the
// e-web, the Noghri gas cloud, the Rancor, the Wampa, the sand creature, the
// mission beacon and misc_weapon_shooter.
//
// Each macro is expanded inside the matching switch, after the shared cases,
// with the CASE macro of that switch already defined.

#define DF3_THINK_CASES_EXTRA \
	THINKCASE( fx_rain_think ) \
	THINKCASE( TieBomberThink ) \
	THINKCASE( NoghriGasCloudThink ) \
	THINKCASE( misc_weapon_shooter_aim ) \
	THINKCASE( misc_weapon_shooter_fire ) \
	THINKCASE( beacon_think )

#define DF3_TOUCH_CASES_EXTRA \
	TOUCHCASE( TouchTieBomb )

#define DF3_USE_CASES_EXTRA \
	USECASE( bomb_planted_use ) \
	USECASE( beacon_use ) \
	USECASE( NPC_VehicleSpawnUse ) \
	USECASE( misc_weapon_shooter_use ) \
	USECASE( eweb_use ) \
	USECASE( TieFighterUse )

#define DF3_PAIN_CASES_EXTRA \
	PAINCASE( NPC_Rancor_Pain ) \
	PAINCASE( NPC_Wampa_Pain ) \
	PAINCASE( NPC_SandCreature_Pain ) \
	PAINCASE( eweb_pain )

#define DF3_DIE_CASES_EXTRA \
	DIECASE( eweb_die )
