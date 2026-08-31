/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The bookkeeping half of the frame profile. The arithmetic - percentiles and
// the summary of one zone - lives in jkx_profile.h, where a test can reach it
// without an engine. See the note at the top of that file for why this exists.

#include "q_shared.h"
#include "qcommon.h"
#include "jkx_profile.h"
#include "../../shared/sys/sys_public.h"

// WHY A FILE-SCOPE OBJECT AND NOT AN ALLOCATION. It is 288 kilobytes of zeroes
// in the executable's uninitialised data, it exists before the first cvar is
// read, and nothing about it can fail. A profiler that has to be switched on
// before it can be switched on is a profiler nobody uses.
static jkxProfile_t	prof;

// Read on every zone boundary, so it is a plain integer and not a cvar lookup.
// Cvar_Get hashes a string; that is not a thing to do sixteen times a frame,
// and it is certainly not a thing to do inside a loop over surfaces.
int					prof_active = 0;

static cvar_t		*com_profile;

// The write position, which is deliberately NOT in jkxProfile_t: nothing that
// reads the ring needs it - a percentile does not care what order its samples
// arrived in - and putting it in the structure would invite a reader to use it.
static int			prof_at = 0;


jkxProfile_t *Prof_Data( void )
{
	return &prof;
}


void Prof_Reset( void )
{
	int i;

	prof.written = 0;
	prof_at = 0;

	for ( i = 0; i < JP_COUNT; i++ ) {
		prof.open[i] = 0;
		prof.depth[i] = 0;
		prof.accum[i] = 0;
	}
}


// NESTING IS COUNTED, NOT FORBIDDEN.
//
// A view drawn through a portal runs the whole scene walk again inside the
// first one, and a zone that simply overwrote its start time would report the
// inner view's cost as the outer view's total. Counting the depth and taking
// the clock only on the outermost entry gives the honest answer: the wall time
// the frame spent anywhere inside that zone, counted once.
void Prof_Enter( int zone )
{
	if ( !prof_active || zone < 0 || zone >= JP_COUNT ) {
		return;
	}

	if ( prof.depth[zone] == 0 ) {
		prof.open[zone] = Sys_Nanoseconds();
	}

	prof.depth[zone]++;
}


void Prof_Leave( int zone )
{
	if ( !prof_active || zone < 0 || zone >= JP_COUNT ) {
		return;
	}

	// A leave with no matching enter. It happens the moment the profiler is
	// switched on mid-frame, and the honest response is to drop it rather than
	// to accumulate a duration measured from nought - which would be the whole
	// uptime of the process and would make one frame in the ring larger than
	// every other by six orders of magnitude.
	if ( prof.depth[zone] <= 0 ) {
		prof.depth[zone] = 0;
		return;
	}

	prof.depth[zone]--;

	if ( prof.depth[zone] == 0 ) {
		prof.accum[zone] += Sys_Nanoseconds() - prof.open[zone];
	}
}


void Prof_BeginFrame( void )
{
	int i;

	// READ ONCE A FRAME, and this is the only place the cvar is looked at.
	// Switching it on halfway through a frame would leave the zones already
	// entered without a matching enter; switching it off halfway would leave
	// them without a leave. At the frame boundary neither can happen because
	// nothing is open.
	prof_active = ( com_profile != NULL && com_profile->integer ) ? 1 : 0;

	if ( !prof_active ) {
		return;
	}

	for ( i = 0; i < JP_COUNT; i++ ) {
		prof.accum[i] = 0;
		prof.depth[i] = 0;
		prof.open[i] = 0;
	}
}


void Prof_EndFrame( void )
{
	int i;

	if ( !prof_active ) {
		return;
	}

	for ( i = 0; i < JP_COUNT; i++ ) {
		prof.zone[prof_at][i] = prof.accum[i];
	}

	prof_at = ( prof_at + 1 ) % JKX_PROFILE_FRAMES;

	// Saturated rather than wrapped: written is only ever compared against the
	// ring size, and an int that wraps after two billion frames would compare
	// as negative and report nothing at all.
	if ( prof.written < JKX_PROFILE_FRAMES ) {
		prof.written++;
	}
}


static const char *prof_names[JP_COUNT] = {
#define JKX_PROFILE_NAME(id, name) name,
	JKX_PROFILE_ZONES( JKX_PROFILE_NAME )
#undef JKX_PROFILE_NAME
};


// Milliseconds with three decimals, out of an integer count of nanoseconds.
//
// Printed rather than returned as a float, because the whole point of holding
// the measurement in integer nanoseconds is that nothing rounds until it is
// read - and a table of numbers is what a person compares.
static void Prof_FormatMs( int64_t ns, char *out, int size )
{
	const int64_t us = ns / 1000;

	Com_sprintf( out, size, "%i.%03i",
		(int)( us / 1000 ), (int)( us % 1000 ) );
}


static void Prof_Dump_f( void )
{
	static int64_t		scratch[JKX_PROFILE_FRAMES];
	jkxProfileStat_t	st;
	char				a[32], b[32], c[32], d[32], e[32];
	int					i;

	if ( prof.written == 0 ) {
		Com_Printf( "no frames recorded. Set com_profile 1 and play for a "
			"while; profiledump prints what it collected.\n" );
		return;
	}

	Com_Printf( "frames: %i (ring holds %i)\n",
		prof.written, JKX_PROFILE_FRAMES );
	Com_Printf( "%-12s %9s %9s %9s %9s %9s\n",
		"zone", "p50", "p95", "p99", "worst", "mean" );

	for ( i = 0; i < JP_COUNT; i++ ) {
		Prof_Stat( &prof, i, scratch, &st );

		if ( st.frames == 0 ) {
			continue;
		}

		Prof_FormatMs( st.p50, a, sizeof( a ) );
		Prof_FormatMs( st.p95, b, sizeof( b ) );
		Prof_FormatMs( st.p99, c, sizeof( c ) );
		Prof_FormatMs( st.worst, d, sizeof( d ) );
		Prof_FormatMs( st.total / st.frames, e, sizeof( e ) );

		Com_Printf( "%-12s %9s %9s %9s %9s %9s\n",
			prof_names[i], a, b, c, d, e );
	}

	Com_Printf( "all in milliseconds. The mean is last on purpose: it is the "
		"number that hides a stutter.\n" );
}


static void Prof_Clear_f( void )
{
	Prof_Reset();
	Com_Printf( "profile cleared\n" );
}


void Prof_Init( void )
{
	com_profile = Cvar_Get( "com_profile", "0", CVAR_TEMP,
		"time the parts of a frame and keep the last few thousand; profiledump prints them" );

	Cmd_AddCommand( "profiledump", Prof_Dump_f );
	Cmd_AddCommand( "profileclear", Prof_Clear_f );

	Prof_Reset();
}
