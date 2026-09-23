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
	// Measured over the shipped data before this was added: Academy has 59
	// animation sets defining 2194 animations between them, in arrays of 1535
	// each - 90 565 slots for 2194 facts, 97.6% of it nothing. Outcast is 16
	// sets and 1129 definitions in arrays of 1202, 94%.
	//
	// The BYTES differ between the games and the counts do not: Academy's
	// animation_t is eight bytes and Outcast's is twenty, so the same
	// percentage is 724 520 bytes here and 384 640 there. Quoting one game's
	// struct size for both is how the first version of this note got Academy
	// wrong by a factor of two and a half.
	//
	// And the empty part is not zeroes: a fresh table holds firstFrame 0,
	// numFrames 0, frameLerp 100, and a byte-wise run coder cannot collapse a
	// repeating multi-field pattern - the measurement LIM-15 already paid for.
	int				numAnimations;

	animation_t		animations[MAX_ANIMATIONS];
	animevent_t		torsoAnimEvents[MAX_ANIM_EVENTS];
	animevent_t		legsAnimEvents[MAX_ANIM_EVENTS];
	unsigned char	torsoAnimEventCount;
	unsigned char	legsAnimEventCount;


	void sg_export(
		df3::SavedGameHelper& saved_game) const
	{
		saved_game.write<int8_t>(filename);

		// The same move LIM-15 made one level up, where level_locals_t stopped
		// writing the unused tail of knownAnimFileSets. The count goes first so
		// the reader knows how many follow.
		saved_game.write<int32_t>(numAnimations);
		saved_game.write<>(animations, numAnimations);
		saved_game.write<>(torsoAnimEvents);
		saved_game.write<>(legsAnimEvents);
		saved_game.write<uint8_t>(torsoAnimEventCount);
		saved_game.write<uint8_t>(legsAnimEventCount);
		saved_game.skip(2);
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

		// AND THE REST TO WHAT A FRESH TABLE HOLDS. A loaded game has to behave
		// as though the .cfg had just been read; without this the tail would be
		// whatever the previous level left in the slot.
		//
		// One animation_t in both games since save format 18 - eight bytes,
		// glaIndex, and the initial lerp is abs(frameLerp) - so this block
		// is the same in both, and the fields below are exactly what the
		// table initialisers write.
		//
		// loopFrames and glaIndex are NOT written by NPC_InitAnimTable, which
		// means a freshly initialised table leaves them at whatever was in the
		// memory - a gap that predates this change. They are set here because
		// leaving them from a previous level would be worse, not because the
		// initialiser does it.
		for ( int i = numAnimations; i < MAX_ANIMATIONS; i++ )
		{
			animations[i].firstFrame = 0;
			animations[i].numFrames = 0;
			animations[i].frameLerp = 100;
			animations[i].loopFrames = -1;
			animations[i].glaIndex = 0;
		}

		saved_game.read<>(torsoAnimEvents);
		saved_game.read<>(legsAnimEvents);
		saved_game.read<uint8_t>(torsoAnimEventCount);
		saved_game.read<uint8_t>(legsAnimEventCount);
		saved_game.skip(2);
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

