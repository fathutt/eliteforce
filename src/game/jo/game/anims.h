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

#ifndef __ANIMS_H__
#define __ANIMS_H__
// playerAnimations


// The animation numbers moved to src/game/common/game/anim_numbers.h at ARC-03:
// the two games' lists became one at f7d19d2, and the engine needs to see them
// without choosing a game tree. What is left in this file is what the two games
// really do disagree about.
#include "game/anim_numbers.h"


#ifndef CG_PLAYERS_CPP

#else

// <"animTableOutcast" moved to cgame/animtable.h for PCH reasons>

#endif// #ifndef CG_PLAYER_CPP


// THE ANIMATION TABLE, UNDER ONE NAME IN BOTH GAMES. Same mechanism as
// DF3_SP_PREFIX in bg_public.h (ARC-65): which of the two tables this game
// links is DATA, so it belongs in a per-game header and not in an #ifdef, and
// the code that reads it becomes one text.
//
// ALWAYS through Anim_NameForID( DF3_ANIM_TABLE, anim ), never as
// DF3_ANIM_TABLE[anim].name. Subscripting by the enumerator is correct only
// while the table is dense AND in enum order - true today, and false the day
// the two anims.h become one union. Gate CI-34 refuses it.
#define DF3_ANIM_TABLE		animTableOutcast
extern stringID_table_t animTableOutcast [MAX_ANIMATIONS+1];

#endif// #ifndef __ANIMS_H__

