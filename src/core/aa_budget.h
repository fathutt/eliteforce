/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// Anti-aliasing sample budget guard (PRF-01).
// Prevents accidentally stacking 2x2 supersampling (4x pixels) with 4x/8x MSAA
// (16x/32x total samples) in either the settings UI or renderer backend.

#include <string.h>

static constexpr int DF3_AA_MAX_EFFECTIVE_SAMPLES = 8;
static constexpr int DF3_AA_SUPERSAMPLE_FACTOR = 4; // 2x width * 2x height
static constexpr int DF3_AA_MAX_MSAA_WITH_SSAA = DF3_AA_MAX_EFFECTIVE_SAMPLES / DF3_AA_SUPERSAMPLE_FACTOR; // 2x

static inline int DF3_AA_NextPow2( int v )
{
	if ( v <= 1 ) {
		return 1;
	}
	int p = 1;
	while ( p < v && p < 64 ) {
		p <<= 1;
	}
	return p;
}

// Compute effective MSAA sample count (power of two >= 1) respecting both the
// device sample bitmask and the 8x effective-sample budget under supersampling.
static inline int DF3_AA_ClampMsaaSamples( int requestedMsaa, int supersample,
	int deviceSampleMask, int *outWasCapped )
{
	if ( outWasCapped ) {
		*outWasCapped = 0;
	}
	if ( requestedMsaa <= 1 ) {
		return 1;
	}

	int samples = DF3_AA_NextPow2( requestedMsaa );
	if ( samples < 2 ) {
		samples = 2;
	}

	if ( supersample && samples > DF3_AA_MAX_MSAA_WITH_SSAA ) {
		samples = DF3_AA_MAX_MSAA_WITH_SSAA;
		if ( outWasCapped ) {
			*outWasCapped = 1;
		}
	}

	if ( deviceSampleMask > 0 ) {
		while ( samples > 1 && !( samples & deviceSampleMask ) ) {
			samples >>= 1;
		}
	}

	return ( samples >= 1 ) ? samples : 1;
}

static inline int DF3_AA_EffectiveSamples( int msaaSamples, int supersample )
{
	const int msaa = ( msaaSamples > 1 ) ? msaaSamples : 1;
	return msaa * ( supersample ? DF3_AA_SUPERSAMPLE_FACTOR : 1 );
}

// Settings panel mutual-exclusion helper (PRF-01):
// - Turning r_ext_supersample ON while r_ext_multisample > 2 resets MSAA to 0 (pure 4x SSAA).
// - Raising r_ext_multisample > 2 while r_ext_supersample is ON disables supersampling (0).
// Returns the replacement value for the OTHER cvar, or -1 if no conflict exists.
static inline int DF3_AA_UiConflictResetValue( const char *changedCvar, int newValue, int otherValue )
{
	if ( !changedCvar ) {
		return -1;
	}
	if ( strcmp( changedCvar, "r_ext_supersample" ) == 0 ) {
		if ( newValue != 0 && otherValue > DF3_AA_MAX_MSAA_WITH_SSAA ) {
			return 0;
		}
	} else if ( strcmp( changedCvar, "r_ext_multisample" ) == 0 ) {
		if ( newValue > DF3_AA_MAX_MSAA_WITH_SSAA && otherValue != 0 ) {
			return 0;
		}
	}
	return -1;
}
