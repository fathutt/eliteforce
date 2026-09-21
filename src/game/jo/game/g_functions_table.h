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

// OUTCAST'S DISPATCH CASES. ARC-95.
//
// The shared src/game/common/game/g_functions.cpp carries every case both games
// have; this file carries the ones only Outcast can link. There is one, and it
// is a pain handler for the Galak Mech - Academy dropped that NPC, and with it
// NPC_GM_Pain, but the enumerator painF_NPC_GM_Pain is in both enumerations
// because the two lists were made identical before this merge and the numbers
// are written into saved games.
//
// Each macro is expanded inside the matching switch, after the shared cases,
// with the CASE macro of that switch already defined. An empty one is a game
// that adds nothing to that switch, and that is most of them.

// NoghriGasCloudThink is DEFINED in Outcast as of ARC-98 - it lives in the
// shared g_missile.cpp - and nothing there can ever ask for it, because Outcast
// has no WP_NOGHRI_STICK ammunition and no Noghri to fire it. The case is here
// anyway so that the switch covers every enumerator it can be handed; a
// GEntity_ThinkFunc that can Com_Error on a value its own game defines is a
// trap waiting for whoever makes that value reachable.
#define DF3_THINK_CASES_EXTRA \
	THINKCASE( NoghriGasCloudThink )

#define DF3_TOUCH_CASES_EXTRA

#define DF3_USE_CASES_EXTRA

#define DF3_PAIN_CASES_EXTRA \
	PAINCASE( NPC_GM_Pain )

#define DF3_DIE_CASES_EXTRA
