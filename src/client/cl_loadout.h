/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The client's side of src/engine/api/loadout.h.
//
// Two calls and a console command. What they exist for is the Force screen and
// the equipment screen, neither of which is written yet - and the command is
// not a placeholder for them: a contract that can only be exercised by a screen
// cannot be checked until the screen exists, and the screen is the harder half.

#pragma once

#include "engine/api/loadout.h"

// FALSE when there is no game running, no game module, or a module answering a
// different contract. Every caller has to survive that: the front end has no
// player and the screens are reachable from it.
qboolean	CL_LoadoutGet( loadout_t *out );
void		CL_LoadoutSet( const loadout_t *in );

void		CL_InitLoadout( void );
