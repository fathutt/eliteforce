/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// PRF-01: unit tests for anti-aliasing sample budget guard (prevent 32x SSAA+MSAA).

#include "core/aa_budget.h"
#include <stdio.h>

static int g_checks = 0;
static int g_failures = 0;

static void check( bool ok, const char *what )
{
	g_checks++;
	if ( !ok ) {
		fprintf( stderr, "FAIL: %s\n", what );
		g_failures++;
	}
}

int main( void )
{
	const int maskAll = 1 | 2 | 4 | 8;
	int capped = 0;

	// Without supersampling, MSAA follows requested power-of-two up to device mask.
	check( DF3_AA_ClampMsaaSamples( 0, 0, maskAll, &capped ) == 1 && !capped, "msaa 0 ssaa 0 -> 1x" );
	check( DF3_AA_ClampMsaaSamples( 2, 0, maskAll, &capped ) == 2 && !capped, "msaa 2 ssaa 0 -> 2x" );
	check( DF3_AA_ClampMsaaSamples( 3, 0, maskAll, &capped ) == 4 && !capped, "msaa 3 rounds up to 4x" );
	check( DF3_AA_ClampMsaaSamples( 4, 0, maskAll, &capped ) == 4 && !capped, "msaa 4 ssaa 0 -> 4x" );
	check( DF3_AA_ClampMsaaSamples( 8, 0, maskAll, &capped ) == 8 && !capped, "msaa 8 ssaa 0 -> 8x" );
	check( DF3_AA_ClampMsaaSamples( 8, 0, 1 | 2 | 4, &capped ) == 4 && !capped, "msaa 8 respects 4x device mask" );

	// With supersampling (4x pixels), MSAA is capped at 2x (max 8x effective samples).
	check( DF3_AA_ClampMsaaSamples( 0, 1, maskAll, &capped ) == 1 && !capped, "msaa 0 ssaa 1 -> 1x (4x eff)" );
	check( DF3_AA_ClampMsaaSamples( 2, 1, maskAll, &capped ) == 2 && !capped, "msaa 2 ssaa 1 -> 2x (8x eff)" );
	check( DF3_AA_ClampMsaaSamples( 4, 1, maskAll, &capped ) == 2 && capped, "msaa 4 ssaa 1 -> capped to 2x" );
	check( DF3_AA_ClampMsaaSamples( 8, 1, maskAll, &capped ) == 2 && capped, "msaa 8 ssaa 1 -> capped to 2x (never 32x)" );
	check( DF3_AA_ClampMsaaSamples( 16, 1, 1 | 2 | 4 | 8 | 16, &capped ) == 2 && capped, "msaa 16 ssaa 1 -> capped to 2x" );

	// Device without 2x bit falls down safely to 1x under SSAA.
	check( DF3_AA_ClampMsaaSamples( 8, 1, 1 | 4 | 8, &capped ) == 1 && capped, "no 2x support under SSAA falls to 1x" );

	// Exhaustive effective-sample invariant: never exceeds 8x under SSAA.
	for ( int req = 0; req <= 16; req++ ) {
		const int s = DF3_AA_ClampMsaaSamples( req, 1, 1 | 2 | 4 | 8 | 16, nullptr );
		check( DF3_AA_EffectiveSamples( s, 1 ) <= DF3_AA_MAX_EFFECTIVE_SAMPLES,
			"SSAA effective samples never exceed 8x" );
	}

	// UI conflict resolution.
	check( DF3_AA_UiConflictResetValue( "r_ext_supersample", 1, 8 ) == 0, "UI SSAA on with MSAA 8 resets MSAA to 0" );
	check( DF3_AA_UiConflictResetValue( "r_ext_supersample", 1, 4 ) == 0, "UI SSAA on with MSAA 4 resets MSAA to 0" );
	check( DF3_AA_UiConflictResetValue( "r_ext_supersample", 1, 2 ) == -1, "UI SSAA on with MSAA 2 allowed (8x)" );
	check( DF3_AA_UiConflictResetValue( "r_ext_supersample", 0, 8 ) == -1, "UI SSAA off with MSAA 8 no conflict" );
	check( DF3_AA_UiConflictResetValue( "r_ext_multisample", 8, 1 ) == 0, "UI MSAA 8 with SSAA on disables SSAA" );
	check( DF3_AA_UiConflictResetValue( "r_ext_multisample", 4, 1 ) == 0, "UI MSAA 4 with SSAA on disables SSAA" );
	check( DF3_AA_UiConflictResetValue( "r_ext_multisample", 2, 1 ) == -1, "UI MSAA 2 with SSAA on allowed (8x)" );
	check( DF3_AA_UiConflictResetValue( "r_bloom", 1, 1 ) == -1, "unrelated cvar has no conflict" );

	printf( "aa_budget: %i check(s), %i failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
