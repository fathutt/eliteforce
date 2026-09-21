/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The two things about the datapad that are Outcast's and not Academy's, so
// that cg_datapad.cpp itself can be one file. Academy has a file of this name
// beside it; the include in the shared source is spelled "cgame/..." and each
// game's own directory is an include root, which is the same mechanism that
// gives each game its own cg_local.h. There is no #ifdef on the game anywhere
// in this, and that is the point - see claude/DF3-ARC03-Rule.md.

#pragma once

// Both, and for different halves of the file: strip_objectives.h carries
// PACKAGE_OBJECTIVES, which is how Outcast addresses the text, and
// game/objectives.h carries MAX_OBJECTIVES and the OBJECTIVE_STAT_ values,
// which the shared source needs whichever game it is.
#include "strip_objectives.h"
#include "game/objectives.h"

// The string table's prefix used to be declared here, under a second name, for
// the datapad alone. The same difference turned up in thirty more files, so the
// macro moved to game/bg_public.h as DF3_SP_PREFIX and this one is gone
// (ARC-65). cg_local.h reaches bg_public.h through g_shared.h.

// An objective's text, and this is the half of the two games that has no key at
// all: the text is addressed as a package and an index packed into one string
// ID. Academy addresses the same thing by the name of the enum entry. Neither
// is something the engine could look up without carrying that game's table,
// which is why the datapad's answer carries words rather than a key - see
// src/engine/api/datapad.h.
static void CG_DatapadObjectiveText( int objectiveIndex, char *out, int outSize )
{
	cgi_SP_GetStringText( PACKAGE_OBJECTIVES << 8 | objectiveIndex, out, outSize );
}
