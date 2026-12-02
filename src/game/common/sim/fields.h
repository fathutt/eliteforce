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

// Filename:-	fields.h
//

#ifndef FIELDS_H
#define FIELDS_H

//
// fields are needed for spawning from the entity string
// and saving / loading games
//
#define FFL_SPAWNTEMP		1
#define MAX_GHOULINST_SIZE	16384

// Shared gamecode: this header is included by BOTH games, and it is one file
// rather than two copies. See claude/DF3-ARC03-Rule.md.
//
// ARC-96. 45 disagreeing lines of 115 against 86, and none of them was a
// decision. Academy has two more field types and one more offset macro, all
// three belonging to the vehicle subsystem and the animation sets; Outcast
// keeps a dozen commented-out enumerators that Academy pruned, and those STAY,
// because a commented-out enumerator is an unfinished feature and this project
// does not delete those. The rest was the note below, which is ours.
//
// THE ENUMERATORS MAY BE RENUMBERED AND ARE. F_ANIMFILESETS lands in the middle
// of the list, which moves F_GROUP and F_IGNORE. That is safe for a reason
// worth stating rather than assuming: these values describe what a save
// CONTAINS, they do not travel in it. The four tables in g_savegame.cpp are
// read at run time by the code that writes the file; no number from this enum
// is ever written to disk. check_saveformat agrees - it hashes the archived
// fields, and not one of them is a fieldtypeSAVE_t.

#ifndef FOFS
#define	FOFS(x) offsetof(gentity_t, x)	// usually already defined in qshared.h
#endif
#define	STOFS(x) offsetof(spawn_temp_t, x)
#define	LLOFS(x) offsetof(level_locals_t, x)
#define	CLOFS(x) offsetof(gclient_t, x)
#define NPCOFS(x) offsetof(gNPC_t, x)
// Vehicle_t exists only in Academy. A macro is not type-checked until it is
// expanded, and Outcast expands neither of these, so both games can carry the
// same header while only one has the type. This is the cheap half of ARC-10;
// the expensive half is the vehicle subsystem itself.
#define VHOFS(x) offsetof(Vehicle_t, x)
//
#define strFOFS(x)	 #x,FOFS(x)
#define	strSTOFS(x)  #x,STOFS(x)
#define	strLLOFS(x)	 #x,LLOFS(x)
#define	strCLOFS(x)  #x,CLOFS(x)
#define strNPCOFS(x) #x,NPCOFS(x)
#define strVHICOFS(x) #x,VHOFS(x)

typedef enum
{
//	F_INT,
//	F_SHORT,
//	F_FLOAT,
	F_STRING,		// string
//	F_VECTOR,
//	F_ANGLEHACK,		// One var, presumed to be index 1 of vector
	F_NULL,				// A ptr to null out
	F_ITEM,				// Item pointer handling
//	F_MMOVE,			// Mmove pointer handling
//	F_OSD,				// ObjectSpawnData object handling
	F_GCLIENT,			// Client pointer handling
	F_GENTITY,			// gentity_t ptr handling
	F_BOOLPTR,			// Generic pointer that is recreated later, could be left alone, but clearer if only 0/1 rather than 0/alloc

//	F_PLAYERSTATE,

	F_BEHAVIORSET,		// special scripting string ptr array handler
	F_ALERTEVENT,		// special handler for alertevent struct in level_locals_t
	F_AIGROUPS,			// some AI grouping stuff of Mike's
	F_ANIMFILESETS,		// animfileset animevent strings

//	F_BODYQUEUE,		// special handler for dead body ptr array - MCG

/*
	F_THINK_F,			// All types of function pointers
	F_BLOCKED_F,
	F_TOUCH_F,
	F_USE_F,
	F_PLUSE_F,
	F_PAIN_F,
	F_DIE_F,
	F_RESPAWN_F,
*/
	F_GROUP,
	F_VEHINFO,
	F_IGNORE
} fieldtypeSAVE_t;

// save_field_t, and NOT field_t, which is what Outcast called it until now.
//
// g_spawn.cpp declares its OWN struct named field_t - the table Radiant reads,
// four members that happen to lay out the same way - and this header used to
// declare a second, unrelated field_t plus "extern field_t fields[]", naming
// g_spawn's array with this file's type. Two different structs of one name in
// two translation units is a one-definition-rule violation; it was dormant only
// because the layouts coincide and because nothing ever touched fields[] through
// this header. Academy's names are taken, so the two tables can no longer be
// confused for each other.
//
// The fourth member went with it. iFlags was never written by a single entry in
// any of the four save tables and never read by anything; the tables describe
// what the save contains rather than travelling in it, so dropping it moves no
// byte on disk.
typedef struct
{
	const char	*psName;
	size_t		iOffset;
	fieldtypeSAVE_t	eFieldType;
} save_field_t;


#endif	// #ifndef FIELDS_H

//////////////////////// eof //////////////////////////


