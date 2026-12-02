/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Common prelude for shared cgame and FX sources (ARC-03).
// Every include is directory-qualified so it resolves through the active game's
// include root before falling back to src/game/common/.

#pragma once

#include "cgame/cg_local.h"
#include "game/g_local.h"
#include "game/g_functions.h"
#include "game/b_local.h"
