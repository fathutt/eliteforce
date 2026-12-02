/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Temporary bridge from shared src/game/common/cgame/ into the not-yet-unified
// src/game/jo/game/ files (ARC-03a). Each stub disappears as ARC-03b..f unify
// the corresponding game/*.cpp modules.

#include "cgame/cg_local.h"
#include "game/g_local.h"
#include "game/b_local.h"

// Temporary cvars until cg_main.cpp is unified in Wave 3 of ARC-03a.
vmCvar_t cg_roffdebug;
vmCvar_t cg_roffval1;
vmCvar_t cg_roffval2;
vmCvar_t cg_roffval3;
vmCvar_t cg_roffval4;
vmCvar_t cg_debugHealthBars;
vmCvar_t cg_smoothCamera;
vmCvar_t cg_scaleVehicleSensitivity;

void CG_DrawMiscEnts( void )
{
}

// Defined in src/game/ja/game/g_utils.cpp; unified in ARC-03b.
qboolean CanUseInfrontOf( gentity_t *ent )
{
	(void)ent;
	return qfalse;
}
