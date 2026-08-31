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
		prof.accumCount[i] = 0;
	}
}


// The clock, and nothing else. The rules live in jkx_profile.h where a test can
// drive them with a clock it invents.
void Prof_Enter( int zone )
{
	if ( !prof_active ) {
		return;
	}

	Prof_EnterAt( &prof, zone, Sys_Nanoseconds() );
}


void Prof_Leave( int zone )
{
	if ( !prof_active ) {
		return;
	}

	Prof_LeaveAt( &prof, zone, Sys_Nanoseconds() );
}


void Prof_Add( int zone, int64_t nanoseconds )
{
	if ( !prof_active || zone < 0 || zone >= JP_COUNT ) {
		return;
	}

	// A negative duration is a clock that went backwards, which is a defect in
	// the caller and not a measurement. Dropped rather than accumulated: one
	// negative sample makes a total smaller than its own parts and a mean that
	// is nonsense.
	if ( nanoseconds < 0 ) {
		return;
	}

	prof.accum[zone] += nanoseconds;
	prof.accumCount[zone]++;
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

	// Cleared here as well as in Prof_CommitFrame, and the two are not
	// redundant: a frame that ended in an error never reached the commit, and
	// the frame after it would otherwise open with the failed frame's part-
	// accumulated time and its zones still marked open.
	for ( i = 0; i < JP_COUNT; i++ ) {
		prof.accum[i] = 0;
		prof.accumCount[i] = 0;
		prof.depth[i] = 0;
		prof.open[i] = 0;
	}
}


void Prof_EndFrame( void )
{
	if ( !prof_active ) {
		return;
	}

	Prof_CommitFrame( &prof, prof_at );

	prof_at = ( prof_at + 1 ) % JKX_PROFILE_FRAMES;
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
	Com_Printf( "%-12s %9s %9s %9s %9s %9s %7s %8s\n",
		"zone", "p50", "p95", "p99", "worst", "mean", "calls", "per frm" );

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

		// THE RATE AS WELL AS THE MEDIAN, and the measurement asked for it.
		//
		// A zone that fires on a minority of frames has a MEDIAN call count of
		// nought - which is true and says nothing. The collision trace on a
		// retail map came back with a median of nought calls, a 95th percentile
		// of a third of a millisecond and a worst frame of 1.2: plainly it
		// happens, and the column that was meant to say how often said nought.
		//
		// Printed as hundredths in an integer rather than as a float, so the
		// whole table stays free of floating point on its way to the console.
		{
			const int64_t per = ( st.frames > 0 )
				? ( st.callsTotal * 100 + st.frames / 2 ) / st.frames : 0;

			Com_Printf( "%-12s %9s %9s %9s %9s %9s %7i %5i.%02i\n",
				prof_names[i], a, b, c, d, e, (int)st.calls,
				(int)( per / 100 ), (int)( per % 100 ) );
		}
	}

	Com_Printf( "all in milliseconds. The mean is last on purpose: it is the "
		"number that hides a stutter. calls is the median number of entries in "
		"one frame and per frm is the average - they differ, and the difference "
		"is the whole story, for anything that happens on some frames and not "
		"others.\n" );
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
