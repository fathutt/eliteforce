/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The two things about the datapad that are Academy's and not Outcast's, so
// that cg_datapad.cpp itself can be one file. Outcast has a file of this name
// beside it; the include in the shared source is spelled "cgame/..." and each
// game's own directory is an include root, which is the same mechanism that
// gives each game its own cg_local.h. There is no #ifdef on the game anywhere
// in this, and that is the point - see claude/DF3-ARC03-Rule.md.

#pragma once

#include "game/objectives.h"

// The string table's prefix for weapon, inventory and force-power descriptions.
// Academy says SP_INGAME_ and Outcast says INGAME_. It is a string literal so
// that the shared source can write DF3_DATAPAD_SP_PREFIX "%s" and let the
// compiler join them, which costs nothing at run time.
#define DF3_DATAPAD_SP_PREFIX	"SP_INGAME_"

// An objective's text, addressed by the NAME of its enum entry. Outcast
// addresses the same thing by a package and an index packed into one string ID.
// Neither is something the engine could look up without carrying that game's
// table, which is why the datapad's answer carries words rather than a key -
// see code/api/datapad.h.
static void CG_DatapadObjectiveText( int objectiveIndex, char *out, int outSize )
{
	cgi_SP_GetStringTextString( va( "OBJECTIVES_%s", objectiveTable[objectiveIndex].name ),
		out, outSize );
}
