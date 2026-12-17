/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Datapad objective text helper for unified df3game (ARC-83).

#pragma once

#include "sim/objectives.h"

static void CG_DatapadObjectiveText( int objectiveIndex, char *out, int outSize )
{
	cgi_SP_GetStringTextString( va( "OBJECTIVES_%s", objectiveTable[objectiveIndex].name ),
		out, outSize );
}
