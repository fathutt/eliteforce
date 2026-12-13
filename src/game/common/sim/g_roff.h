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

#ifndef __G_ROFF_H__
#define __G_ROFF_H__


#include "core/q_shared.h"


// ROFF Defines (loaded from .dfo kClipRoff animation clips, MDL-05)
//-------------------
#define MAX_ROFFS			128
#define ROFF_SAMPLE_RATE	20

typedef struct move_rotate2_s
{
	vec3_t	origin_delta;
	vec3_t	rotate_delta;
	int		mStartNote, mNumNotes;		// note track info
} move_rotate2_t;

// a precached ROFF list
//-------------------------
typedef struct roff_list_s
{
	int		type;			// always 2 (.dfo kClipRoff)
	char	*fileName;		// roff key
	int		frames;			// number of roff entries
	void	*data;			// move_rotate2_t list
	int64_t	mFrameTime;		// frame time in us
	float	mLerp;			// Lerp rate (FPS)
	int		mNumNoteTracks;
	char	**mNoteTrackIndexes;
} roff_list_t;

extern roff_list_t roffs[];
extern int num_roffs;

// Function prototypes
//-------------------------
int		G_LoadRoff( const char *fileName );
void	G_Roff( gentity_t *ent );

#endif
