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

// ONE SPELLING FOR "LOAD THE ANIMATION SET AND TELL ME ITS INDEX". ARC-94.
//
// The two games' G_ParseAnimFileSet do not agree about anything a caller can
// see:
//
//   Outcast   qboolean G_ParseAnimFileSet( const char *filename,
//                                          const char *animCFG,
//                                          int *animFileIndex )
//   Academy   int      G_ParseAnimFileSet( const char *skeletonName,
//                                          const char *modelName = 0 )
//
// - the result is a flag on one side and the index on the other,
// - the index is an out-parameter on one side and the return on the other,
// - and the two names are in the OPPOSITE ORDER, because the games key the
//   table of known sets by different things: Outcast by the model's directory,
//   Academy by the skeleton. That last one is a real design difference and it
//   is the whole of the "animation set" lock in the ARC-03 map.
//
// THIS HEADER DOES NOT DECIDE THAT QUESTION AND IS NOT MEANT TO. It gives the
// call ONE spelling, in the order Academy uses, so that a file whose only
// dependence on the lock is the CALL can be merged today and the design
// question can be answered on its own time. Measured before writing it: of the
// sixteen remaining pairs whose diff mentions the animation set at all, exactly
// two are actually HELD by it - g_misc_model.cpp, where it is five lines of
// twenty-one, and NPC_stats.cpp, which is where the function itself lives. In
// the other fourteen it is a handful of lines among hundreds and something else
// is the lock. A name in a diff is not a lock; it has to be read.
//
// BOTH NAMES ARE REQUIRED. Academy's defaults modelName to zero and Outcast's
// has no such case; every caller this serves passes both, and inventing an
// answer for a case nobody has is the kind of crutch DF3-Claude-Rules.md names.
//
// Returns the index of the animation set, or -1 if it could not be loaded.
// Both games already answer -1 on that path - Outcast writes it into its
// out-parameter, Academy returns it - so no caller gains a new case.

int G_ParseAnimFileSet( const char *skeletonName, const char *modelName = nullptr );
int G_AnimFileSetIndex( const char *skeletonName, const char *modelName );
