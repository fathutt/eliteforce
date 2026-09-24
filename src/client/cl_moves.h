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
//
// The datapad's moves page: six groups - acrobatics and one per sabre style -
// each with up to sixteen moves, each a name, a description and an animation
// the preview plays. All three are what the retail screen had, ported as they
// were; the arrangement is a decision for later and is not this file's.
//
// TWO THINGS LIVE HERE AND THEY ARE DIFFERENT KINDS. The table is data that was
// hard-coded in ui_main.cpp with a comment saying it should be a file one day -
// it still is not, and moving it without changing it is the point. The
// animation reader beside it is the other half: an animation NAME means nothing
// to the renderer, and turning it into a frame range means reading the
// character's own animation.cfg, which the old interface did for itself because
// it could be up with no game module loaded. So can we.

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
