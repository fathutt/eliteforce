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

#define MAX_ANIM_SOUNDS 69

#ifndef CG_PLAYERS_CPP

#else

// <"animTableOutcast" moved to cgame/animtable.h for PCH reasons>

#endif// #ifndef CG_PLAYER_CPP

// G_Error DECLARED HERE, not assumed. This header is compiled into the client
// game as well as the game module - cgame/animtable.cpp includes it for the
// enumerators - and the gamecode's own g_local.h, where G_Error is declared, is
// not in that translation unit. The range check below is the only thing in this
// file that needs it.
void QDECL G_Error( const char *fmt, ... );

// !!!!!!!!!!!! LOADSAVE-affecting structure !!!!!!!!!!!!
class animFileSet_t
{
public:
	char			filename[MAX_QPATH];

	// HOW MANY OF animations[] THIS SET ACTUALLY DEFINES - one past the
	// highest index its animation.cfg named. The array is still addressed by
	// the animation enumerator and no read of it changes; this only says where
	// the meaningful part ends, so the save can stop there.
	//
	// Measured over the shipped data before this was added: Outcast has 16
	// animation sets defining 1129 animations between them, in arrays of 1202
	// each - 19 232 slots for 1129 facts, 94% of it nothing. Academy is worse,
	// 59 sets and 2194 definitions in arrays of 1535, 97.6%. And the empty part
	// is not zeroes: the parser fills every slot with {0, 0, -1, 100, 100}
	// first, and a byte-wise run coder cannot collapse a repeating five-field
	// pattern, which is the measurement LIM-15 already paid for.
	int				numAnimations;

	animation_t		animations[MAX_ANIMATIONS];
	animsounds_t	torsoAnimSnds[MAX_ANIM_SOUNDS];
	animsounds_t	legsAnimSnds[MAX_ANIM_SOUNDS];
	qboolean		soundsCached;


	void sg_export(
		df3::SavedGameHelper& saved_game) const
	{
		saved_game.write<int8_t>(filename);

		// The same move LIM-15 made one level up, where level_locals_t stopped
		// writing the unused tail of knownAnimFileSets. The count goes first so
		// the reader knows how many follow.
		saved_game.write<int32_t>(numAnimations);
		saved_game.write<>(animations, numAnimations);
		saved_game.write<>(torsoAnimSnds);
		saved_game.write<>(legsAnimSnds);
		saved_game.write<int32_t>(soundsCached);
	}

	void sg_import(
		df3::SavedGameHelper& saved_game)
	{
		saved_game.read<int8_t>(filename);

		// The count comes off the file and is then used as a length, so it is
		// range-checked before use - a count out of range would walk the reader
		// off the end of the array. Same reasoning as LIM-15's own check.
		saved_game.read<int32_t>(numAnimations);

		if ( numAnimations < 0 || numAnimations > MAX_ANIMATIONS )
		{
			G_Error( "animFileSet_t: numAnimations is %d, which is outside "
				"0..%d", numAnimations, MAX_ANIMATIONS );
		}

		saved_game.read<>(animations, numAnimations);

		// AND THE REST TO WHAT THE PARSER WOULD HAVE LEFT THERE. A loaded game
		// has to behave as though the .cfg had just been read, and the parser
		// starts by filling every slot with these five values before it reads a
		// token. Without this the tail would be whatever the last level left.
		for ( int i = numAnimations; i < MAX_ANIMATIONS; i++ )
		{
			animations[i].firstFrame = 0;
			animations[i].numFrames = 0;
			animations[i].loopFrames = -1;
			animations[i].frameLerp = 100;
			animations[i].initialLerp = 100;
		}

		saved_game.read<>(torsoAnimSnds);
		saved_game.read<>(legsAnimSnds);
		saved_game.read<int32_t>(soundsCached);
	}
}; // animFileSet_t
#define MAX_ANIM_FILES	64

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

