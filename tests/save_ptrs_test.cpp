/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "../src/game/common/sim/g_save_ptrs.h"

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
	std::printf( "save_ptrs_test\n" );

	// Generic table index validation (entity, group, item, vehicleInfo).
	check( "null_sentinel_ok", DF3_SavePtrIndexValid( -1, 1024 ) );
	check( "null_sentinel_zero_table_ok", DF3_SavePtrIndexValid( -1, 0 ) );
	check( "zero_index_ok", DF3_SavePtrIndexValid( 0, 16 ) ); // FND-14 vehicleInfo off-by-one
	check( "last_index_ok", DF3_SavePtrIndexValid( 15, 16 ) );
	check( "at_count_rejected", !DF3_SavePtrIndexValid( 16, 16 ) );
	check( "large_oob_rejected", !DF3_SavePtrIndexValid( 5000, 1024 ) );
	check( "neg2_rejected", !DF3_SavePtrIndexValid( -2, 1024 ) );
	check( "int_min_rejected", !DF3_SavePtrIndexValid( INT_MIN, 1024 ) );
	check( "zero_count_rejects_zero", !DF3_SavePtrIndexValid( 0, 0 ) );

	// Client index validation (player vs NPC sentinel -2).
	check( "client_null_ok", DF3_SaveClientIndexValid( -1, 1, 0 ) );
	check( "client_0_ok", DF3_SaveClientIndexValid( 0, 1, 0 ) );
	check( "client_1_oob", !DF3_SaveClientIndexValid( 1, 1, 0 ) );
	check( "client_npc_sentinel_allowed", DF3_SaveClientIndexValid( -2, 1, 1 ) );
	check( "client_npc_sentinel_disallowed", !DF3_SaveClientIndexValid( -2, 1, 0 ) );
	check( "client_neg3_rejected", !DF3_SaveClientIndexValid( -3, 1, 1 ) );

	if ( failures != 0 ) {
		std::printf( "FAILED: %d check(s)\n", failures );
		return 1;
	}
	std::printf( "PASS\n" );
	return 0;
}
