/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// What the player can do, and the animation that shows it.

#pragma once

#include "core/q_shared.h"

// One frame range out of an animation.cfg.
typedef struct {
	int		firstFrame;
	int		numFrames;
	int		loopFrames;		// -1 for a move that ends rather than repeats
	int		frameLerp;		// milliseconds per frame
} clAnimation_t;

// The frame range a named animation has on a given skeleton.
//
// The name is the .cfg's own - "BOTH_FORCEJUMP1" - and the skeleton is the GLA
// path a Ghoul2 instance answers with. False when the file is not there or the
// name is not in it, which is a mod's model as much as a broken install.
qboolean	CL_AnimForName( const char *glaName, const char *animName,
				clAnimation_t *out );

// The six groups, and the moves in them.
int			CL_MoveGroupCount( void );
const char	*CL_MoveGroupTitle( int group );	// a string-table key
const char	*CL_MoveGroupAnim( int group );		// the stance the group is shown in

int			CL_MoveCount( int group );
const char	*CL_MoveTitle( int group, int move );	// a string-table key
const char	*CL_MoveDesc( int group, int move );	// a string-table key
const char	*CL_MoveAnim( int group, int move );
const char	*CL_MoveSound( int group, int move );	// a sound path, "" for none; a sabre move picks one of six
