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

#include "sim/objectives.h"

// The string table's prefix used to be declared here, under a second name, for
// the datapad alone. The same difference turned up in thirty more files, so the
// macro moved to game/bg_public.h as DF3_SP_PREFIX and this one is gone
// (ARC-65). cg_local.h reaches bg_public.h through g_shared.h.

// An objective's text, addressed by the name of its enum entry in native
// text/<lang>/objectives.def (matching Academy's objective lookup).
static void CG_DatapadObjectiveText( int objectiveIndex, char *out, int outSize )
{
	cgi_SP_GetStringTextString( va( "OBJECTIVES_%s", objectiveTable[objectiveIndex].name ),
		out, outSize );
}
