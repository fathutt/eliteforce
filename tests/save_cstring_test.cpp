/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "../src/core/saved_game_cstring.h"

#include <cstdio>
#include <cstring>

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
	std::printf( "save_cstring_test\n" );

	// Validation: empty / NULL / missing NUL / cap overflow / valid strings.
	check( "null_data_rejected", !DF3_SgValidateCString( nullptr, 1, 64 ) );
	check( "zero_size_rejected", !DF3_SgValidateCString( "", 0, 64 ) );
	check( "neg_size_rejected", !DF3_SgValidateCString( "a", -1, 64 ) );

	const char emptyStr[1] = { '\0' };
	check( "single_nul_valid", DF3_SgValidateCString( emptyStr, 1, 64 ) );

	const char goodStr[] = "yavin2";
	check( "normal_cstr_valid", DF3_SgValidateCString( goodStr, (int)sizeof( goodStr ), 64 ) );
	check( "exact_cap_valid", DF3_SgValidateCString( goodStr, (int)sizeof( goodStr ), (int)sizeof( goodStr ) ) );
	check( "over_cap_rejected", !DF3_SgValidateCString( goodStr, (int)sizeof( goodStr ), (int)sizeof( goodStr ) - 1 ) );
	check( "unbounded_cap_zero_valid", DF3_SgValidateCString( goodStr, (int)sizeof( goodStr ), 0 ) );

	const char noNul[4] = { 'A', 'B', 'C', 'D' };
	check( "missing_nul_rejected", !DF3_SgValidateCString( noNul, 4, 64 ) );

	// Fixed-size buffer with embedded NUL and NUL at end (COMM/MPCM/FXFN shape).
	char fixedGood[8] = { 'h', 'i', '\0', 0, 0, 0, 0, '\0' };
	char fixedBad[8] = { 'h', 'i', '\0', 0, 0, 0, 0, 'X' };
	check( "fixed_buf_nul_end_valid", DF3_SgValidateCString( fixedGood, 8, 8 ) );
	check( "fixed_buf_nonul_end_rejected", !DF3_SgValidateCString( fixedBad, 8, 8 ) );

	// Copy helper: exact size, failure clears dst, NULL dst still validates.
	char dst[8];
	std::memset( dst, 'Z', sizeof( dst ) );
	check( "copy_valid", DF3_SgCopyCString( fixedGood, 8, dst, (int)sizeof( dst ), 8 ) );
	check( "copy_content_matches", std::strcmp( dst, "hi" ) == 0 && dst[7] == '\0' );

	std::memset( dst, 'Z', sizeof( dst ) );
	check( "copy_wrong_exact_rejected", !DF3_SgCopyCString( goodStr, (int)sizeof( goodStr ), dst, (int)sizeof( dst ), 8 ) );
	check( "copy_wrong_exact_cleared", dst[0] == '\0' );

	std::memset( dst, 'Z', sizeof( dst ) );
	check( "copy_nonul_rejected", !DF3_SgCopyCString( fixedBad, 8, dst, (int)sizeof( dst ), 8 ) );
	check( "copy_nonul_cleared", dst[0] == '\0' );

	check( "copy_null_dst_valid", DF3_SgCopyCString( fixedGood, 8, nullptr, 0, 8 ) );
	check( "copy_null_dst_rejects_bad", !DF3_SgCopyCString( fixedBad, 8, nullptr, 0, 8 ) );

	if ( failures != 0 ) {
		std::printf( "FAILED: %d check(s)\n", failures );
		return 1;
	}
	std::printf( "PASS\n" );
	return 0;
}
