/*
===========================================================================
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026, DF3 Engine contributors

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

namespace dfo_anim { struct Clip; }


// ROFF Defines (loaded directly as .dfo kClipRoff animation clips, MDL-05 / MDL-07)
//-------------------
#define MAX_ROFFS			128
#define ROFF_SAMPLE_RATE	20

// a precached ROFF clip entry
//-------------------------
typedef struct roff_list_s
{
	int					type;			// always 2 (.dfo kClipRoff)
	char				*fileName;		// roff key
	int					frames;			// key segment count (for debug / save compat)
	dfo_anim::Clip		*clip;			// owned single-node clip sampled continuously (MDL-07)
	int64_t				mFrameTime;		// nominal frame time in us
	int64_t				mDurationUs;	// total clip duration in us
	float				mLerp;			// nominal FPS
} roff_list_t;

extern roff_list_t roffs[];
extern int num_roffs;

// Function prototypes
//-------------------------
int		G_LoadRoff( const char *fileName );
void	G_Roff( gentity_t *ent );
void	G_FreeRoffs( void );

#endif
