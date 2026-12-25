/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "core/q_shared.h"
#include "engine/api/anim_names.h"

// EF2/EF1 animations live in per-model .dfscript definitions, not legacy JA tables.
static stringID_table_t s_emptyAnimTable[] = {
	{ nullptr, -1 }
};

stringID_table_t *Anim_Table( void )
{
	return s_emptyAnimTable;
}

int Anim_Count( void )
{
	return 0;
}
