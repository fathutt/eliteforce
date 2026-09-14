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

//
// g_mem.c
//

// Shared gamecode: this file is compiled into BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// Identical in the two trees once Outcast's precompiled-header include is set
// aside - the same mechanism that freed NPC_misc.cpp and g_objectives.cpp in
// 619495d. This one was missed there, and the reason is a regex: the
// normalisation dropped the include and the comment above it, but the comment
// reads "leave this line at the top for all g_xxxx.cpp files..." and the
// pattern spelled the filename \w+, which does not match a dot. One line
// survived, the pair scored -1 instead of 0, and the file sat in the wrong
// bucket for four commits.
//
// The include is written with its directory, which is what lets one file serve
// two trees: ${JADir} and ${JODir} each come first on their own build's include
// path, so "game/g_local.h" resolves into whichever game is compiling.
#include "game/g_local.h"
#include "game/g_functions.h"


/*#define POOLSIZE	(2 * 1024 * 1024)

static char		memoryPool[POOLSIZE];
*/
static int		allocPoint;
static cvar_t	*g_debugalloc;

void *G_Alloc( int size ) {
	if ( g_debugalloc->integer ) {
		gi.Printf( "G_Alloc of %i bytes\n", size );
	}


	allocPoint += size;

	return gi.Malloc(size, TAG_G_ALLOC, qfalse);
}

void G_InitMemory( void ) {
	allocPoint = 0;
	g_debugalloc = gi.cvar ("g_debugalloc", "0", 0, 
		"print every allocation the gamecode makes" );
}

void Svcmd_GameMem_f( void ) {
	gi.Printf( "Game memory status: %i allocated\n", allocPoint );
}
