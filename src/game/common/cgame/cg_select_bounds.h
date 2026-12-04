/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_CG_SELECT_BOUNDS_H
#define DF3_CG_SELECT_BOUNDS_H

static inline int DF3_ForcePowerSelectValid( int index, int maxShowPowers )
{
	return index >= 0 && index < maxShowPowers;
}

static inline int DF3_InventorySelectValid( int index, int invFirst, int invMax )
{
	return index >= invFirst && index < invMax;
}

#endif /* DF3_CG_SELECT_BOUNDS_H */
