/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The one include at the top of every effects source, so that those sources
// can each be one file. Academy has a file of this name beside it; the shared
// source spells the include "cgame/common_headers.h" and each game's own
// directory is an include root, which is the same mechanism that gives each
// game its own cg_local.h. There is no #ifdef on the game anywhere in this,
// and that is the point - see claude/DF3-ARC03-Rule.md.
//
// Academy reaches these four through a cg_headers.h that Outcast has no
// equivalent of. Rather than invent one for a single caller, Outcast's copy
// names them directly; if Outcast ever grows a cg_headers.h the indirection
// can come back and nothing that includes THIS file will notice.
//
// Raven's own copy explains itself as "a dummy header file that takes the
// place of the PCH files in SoF2", so that effect sources could be carried
// between SoF2, CHC and the effects editor without touching their includes.
// Twenty years later it is doing that same job between two games.

#pragma once

#include "cg_local.h"
#include "../game/g_local.h"
#include "../game/g_functions.h"
#include "../game/b_local.h"
