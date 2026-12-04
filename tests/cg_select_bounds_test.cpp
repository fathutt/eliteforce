/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "../src/game/common/cgame/cg_select_bounds.h"

#include <climits>
#include <cstdio>

static int failures = 0;

static void check( const char *name, int cond )
{
	if ( !cond ) {
		std::printf( "FAIL: %s\n", name );
		failures++;
	}
}

int main()
{
	std::printf( "cg_select_bounds_test\n" );

	// JA: MAX_SHOWPOWERS == 12, JO: MAX_SHOWPOWERS == 8.
	check( "fp_neg_rejected", !DF3_ForcePowerSelectValid( -1, 12 ) );
	check( "fp_int_min_rejected", !DF3_ForcePowerSelectValid( INT_MIN, 12 ) );
	check( "fp_zero_ok", DF3_ForcePowerSelectValid( 0, 12 ) );
	check( "fp_ja_last_ok", DF3_ForcePowerSelectValid( 11, 12 ) );
	check( "fp_ja_oob_rejected", !DF3_ForcePowerSelectValid( 12, 12 ) );
	check( "fp_jo_last_ok", DF3_ForcePowerSelectValid( 7, 8 ) );
	check( "fp_jo_oob_rejected", !DF3_ForcePowerSelectValid( 8, 8 ) );
	check( "fp_1000_rejected", !DF3_ForcePowerSelectValid( 1000, 12 ) );

	// Inventory: INV_ELECTROBINOCULARS (0) .. INV_MAX (7) - 1.
	check( "inv_neg_rejected", !DF3_InventorySelectValid( -1, 0, 7 ) );
	check( "inv_first_ok", DF3_InventorySelectValid( 0, 0, 7 ) );
	check( "inv_last_ok", DF3_InventorySelectValid( 6, 0, 7 ) );
	check( "inv_max_oob_rejected", !DF3_InventorySelectValid( 7, 0, 7 ) );
	check( "inv_999_rejected", !DF3_InventorySelectValid( 999, 0, 7 ) );
	check( "inv_nonzero_first_rejected", !DF3_InventorySelectValid( 0, 1, 7 ) );

	if ( failures != 0 ) {
		std::printf( "FAILED: %d check(s)\n", failures );
		return 1;
	}
	std::printf( "PASS\n" );
	return 0;
}
