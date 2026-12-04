/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "../src/render/ghoul2/g2_save_bounds.h"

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
	std::printf( "g2_save_bounds_test\n" );

	// Count bounds: negative, zero, exact fit, over-budget, huge/INT_MAX.
	check( "neg_count_rejected", !DF3_G2CountFits( -1, 1024, DF3_G2_MIN_MODEL_BYTES ) );
	check( "int_min_count_rejected", !DF3_G2CountFits( INT_MIN, 1024, DF3_G2_MIN_MODEL_BYTES ) );
	check( "neg_remaining_rejected", !DF3_G2CountFits( 0, -1, DF3_G2_MIN_MODEL_BYTES ) );
	check( "zero_record_size_rejected", !DF3_G2CountFits( 1, 1024, 0 ) );
	check( "zero_count_zero_remaining_ok", DF3_G2CountFits( 0, 0, DF3_G2_MIN_MODEL_BYTES ) );
	check( "one_model_exact_ok", DF3_G2CountFits( 1, DF3_G2_MIN_MODEL_BYTES, DF3_G2_MIN_MODEL_BYTES ) );
	check( "one_model_short_by_one", !DF3_G2CountFits( 1, DF3_G2_MIN_MODEL_BYTES - 1, DF3_G2_MIN_MODEL_BYTES ) );
	check( "huge_count_rejected", !DF3_G2CountFits( 50000000, 4096, DF3_G2_MIN_SURFACE_BYTES ) );
	check( "int_max_count_no_overflow", !DF3_G2CountFits( INT_MAX, INT_MAX, DF3_G2_MIN_BOLT_BYTES ) );
	check( "four_surfaces_exact", DF3_G2CountFits( 4, 4 * DF3_G2_MIN_SURFACE_BYTES, DF3_G2_MIN_SURFACE_BYTES ) );
	check( "five_surfaces_in_four", !DF3_G2CountFits( 5, 4 * DF3_G2_MIN_SURFACE_BYTES, DF3_G2_MIN_SURFACE_BYTES ) );

	// String NUL checks.
	char terminated[8] = { 'a', 'b', '\0', 'x', 'x', 'x', 'x', 'x' };
	char unterminated[8] = { 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h' };
	check( "nul_terminated_ok", DF3_G2StringHasNul( terminated, sizeof( terminated ) ) );
	check( "unterminated_rejected", !DF3_G2StringHasNul( unterminated, sizeof( unterminated ) ) );
	check( "null_ptr_rejected", !DF3_G2StringHasNul( nullptr, 8 ) );
	check( "zero_cap_rejected", !DF3_G2StringHasNul( terminated, 0 ) );

	// Bone index checks.
	check( "bone_unused_ok", DF3_G2BoneIndexValid( -1, 50 ) );
	check( "bone_neg2_rejected", !DF3_G2BoneIndexValid( -2, 50 ) );
	check( "bone_zero_ok", DF3_G2BoneIndexValid( 0, 50 ) );
	check( "bone_last_ok", DF3_G2BoneIndexValid( 49, 50 ) );
	check( "bone_oob_rejected", !DF3_G2BoneIndexValid( 50, 50 ) );
	check( "bone_unknown_skel_pos_ok", DF3_G2BoneIndexValid( 7, -1 ) );
	check( "bone_unknown_skel_neg2_rejected", !DF3_G2BoneIndexValid( -2, -1 ) );

	// Bolt surface checks.
	const int kGenFlag = 0x200;
	check( "bolt_surf_unused_ok", DF3_G2BoltSurfaceValid( -1, 0, 12, kGenFlag ) );
	check( "bolt_surf_neg2_rejected", !DF3_G2BoltSurfaceValid( -2, 0, 12, kGenFlag ) );
	check( "bolt_surf_orig_ok", DF3_G2BoltSurfaceValid( 11, 0, 12, kGenFlag ) );
	check( "bolt_surf_orig_oob_rejected", !DF3_G2BoltSurfaceValid( 12, 0, 12, kGenFlag ) );
	check( "bolt_surf_gen_large_ok", DF3_G2BoltSurfaceValid( 999, kGenFlag, 12, kGenFlag ) );
	check( "bolt_surf_gen_neg2_rejected", !DF3_G2BoltSurfaceValid( -2, kGenFlag, 12, kGenFlag ) );

	if ( failures != 0 ) {
		std::printf( "FAILED: %d check(s)\n", failures );
		return 1;
	}
	std::printf( "PASS\n" );
	return 0;
}
