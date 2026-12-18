/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The bookkeeping half of the frame profile. The arithmetic - percentiles and
// the summary of one zone - lives in profile.h, where a test can reach it
// without an engine. See the note at the top of that file for why this exists.

#include "q_shared.h"
#include "qcommon.h"
#include "profile.h"
#include "../platform/sys/sys_public.h"

#include <atomic>
#include <cstdlib>
#include <new>

// WHY A FILE-SCOPE OBJECT AND NOT AN ALLOCATION. It is 288 kilobytes of zeroes
// in the executable's uninitialised data, it exists before the first cvar is
// read, and nothing about it can fail. A profiler that has to be switched on
// before it can be switched on is a profiler nobody uses.
static df3Profile_t	prof;

// Read on every zone boundary, so it is a plain integer and not a cvar lookup.
// Cvar_Get hashes a string; that is not a thing to do sixteen times a frame,
// and it is certainly not a thing to do inside a loop over surfaces.
int					prof_active = 0;

static cvar_t		*com_profile;

// The write position, which is deliberately NOT in df3Profile_t: nothing that
// reads the ring needs it - a percentile does not care what order its samples
// arrived in - and putting it in the structure would invite a reader to use it.
static int			prof_at = 0;

// MEM-04: Thread-safe relaxed atomic accumulators drained into prof at frame end.
static std::atomic<int>		prof_allocActive{ 0 };
static std::atomic<int64_t>	prof_frameAllocCalls[JP_ALLOC_COUNT];
static std::atomic<int64_t>	prof_frameAllocBytes[JP_ALLOC_COUNT];
static std::atomic<int64_t>	prof_tagCalls[DF3_PROFILE_MAX_TAGS];
static std::atomic<int64_t>	prof_tagBytes[DF3_PROFILE_MAX_TAGS];

void Prof_RecordZAlloc( int tag, int64_t bytes )
{
	if ( !prof_allocActive.load( std::memory_order_relaxed ) || bytes < 0 ) {
		return;
	}
	prof_frameAllocCalls[JP_ALLOC_ZMALLOC].fetch_add( 1, std::memory_order_relaxed );
	prof_frameAllocBytes[JP_ALLOC_ZMALLOC].fetch_add( bytes, std::memory_order_relaxed );
	if ( tag >= 0 && tag < DF3_PROFILE_MAX_TAGS ) {
		prof_tagCalls[tag].fetch_add( 1, std::memory_order_relaxed );
		prof_tagBytes[tag].fetch_add( bytes, std::memory_order_relaxed );
	}
}

#if !defined(_WIN32) && !defined(__SANITIZE_ADDRESS__) && !defined(__SANITIZE_THREAD__)
// MEM-04: Count global C++ operator new calls/bytes when com_profile is active.
// On Linux/glibc both malloc() and posix_memalign() pointers are freed by free(),
// so all standard + aligned + sized C++17 delete overloads stay ABI-safe.
static inline void Prof_NoteCppNew( size_t bytes ) noexcept
{
	if ( prof_allocActive.load( std::memory_order_relaxed ) ) {
		prof_frameAllocCalls[JP_ALLOC_NEW].fetch_add( 1, std::memory_order_relaxed );
		prof_frameAllocBytes[JP_ALLOC_NEW].fetch_add( (int64_t)bytes, std::memory_order_relaxed );
	}
}

static void *Prof_AllocUnaligned( size_t size, bool throwOnFail )
{
	const size_t req = size ? size : 1;
	void *p = std::malloc( req );
	while ( !p ) {
		std::new_handler h = std::get_new_handler();
		if ( !h ) {
			if ( throwOnFail ) {
				throw std::bad_alloc();
			}
			return nullptr;
		}
		h();
		p = std::malloc( req );
	}
	Prof_NoteCppNew( size );
	return p;
}

static void *Prof_AllocAligned( size_t size, std::align_val_t al, bool throwOnFail )
{
	size_t alignment = static_cast<size_t>( al );
	if ( alignment < sizeof( void * ) ) {
		alignment = sizeof( void * );
	}
	const size_t req = size ? size : 1;
	void *p = nullptr;
	while ( posix_memalign( &p, alignment, req ) != 0 ) {
		std::new_handler h = std::get_new_handler();
		if ( !h ) {
			if ( throwOnFail ) {
				throw std::bad_alloc();
			}
			return nullptr;
		}
		h();
	}
	Prof_NoteCppNew( size );
	return p;
}

void *operator new( size_t size ) { return Prof_AllocUnaligned( size, true ); }
void *operator new[]( size_t size ) { return Prof_AllocUnaligned( size, true ); }
void *operator new( size_t size, const std::nothrow_t & ) noexcept { return Prof_AllocUnaligned( size, false ); }
void *operator new[]( size_t size, const std::nothrow_t & ) noexcept { return Prof_AllocUnaligned( size, false ); }
void *operator new( size_t size, std::align_val_t al ) { return Prof_AllocAligned( size, al, true ); }
void *operator new[]( size_t size, std::align_val_t al ) { return Prof_AllocAligned( size, al, true ); }
void *operator new( size_t size, std::align_val_t al, const std::nothrow_t & ) noexcept { return Prof_AllocAligned( size, al, false ); }
void *operator new[]( size_t size, std::align_val_t al, const std::nothrow_t & ) noexcept { return Prof_AllocAligned( size, al, false ); }

void operator delete( void *p ) noexcept { std::free( p ); }
void operator delete[]( void *p ) noexcept { std::free( p ); }
void operator delete( void *p, size_t ) noexcept { std::free( p ); }
void operator delete[]( void *p, size_t ) noexcept { std::free( p ); }
void operator delete( void *p, const std::nothrow_t & ) noexcept { std::free( p ); }
void operator delete[]( void *p, const std::nothrow_t & ) noexcept { std::free( p ); }
void operator delete( void *p, std::align_val_t ) noexcept { std::free( p ); }
void operator delete[]( void *p, std::align_val_t ) noexcept { std::free( p ); }
void operator delete( void *p, size_t, std::align_val_t ) noexcept { std::free( p ); }
void operator delete[]( void *p, size_t, std::align_val_t ) noexcept { std::free( p ); }
void operator delete( void *p, std::align_val_t, const std::nothrow_t & ) noexcept { std::free( p ); }
void operator delete[]( void *p, std::align_val_t, const std::nothrow_t & ) noexcept { std::free( p ); }
#endif


df3Profile_t *Prof_Data( void )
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
	for ( i = 0; i < JP_ALLOC_COUNT; i++ ) {
		prof.accumAllocCalls[i] = 0;
		prof.accumAllocBytes[i] = 0;
		prof_frameAllocCalls[i].store( 0, std::memory_order_relaxed );
		prof_frameAllocBytes[i].store( 0, std::memory_order_relaxed );
	}
	for ( i = 0; i < DF3_PROFILE_MAX_TAGS; i++ ) {
		prof.tagAllocCalls[i] = 0;
		prof.tagAllocBytes[i] = 0;
		prof_tagCalls[i].store( 0, std::memory_order_relaxed );
		prof_tagBytes[i].store( 0, std::memory_order_relaxed );
	}
}


// The clock, and nothing else. The rules live in profile.h where a test can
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
	prof_active = ( com_profile != nullptr && com_profile->integer ) ? 1 : 0;
	prof_allocActive.store( prof_active, std::memory_order_relaxed );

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
	for ( i = 0; i < JP_ALLOC_COUNT; i++ ) {
		prof.accumAllocCalls[i] = 0;
		prof.accumAllocBytes[i] = 0;
		prof_frameAllocCalls[i].store( 0, std::memory_order_relaxed );
		prof_frameAllocBytes[i].store( 0, std::memory_order_relaxed );
	}
}


void Prof_EndFrame( void )
{
	int i;

	if ( !prof_active ) {
		return;
	}

	for ( i = 0; i < JP_ALLOC_COUNT; i++ ) {
		prof.accumAllocCalls[i] = (int32_t)prof_frameAllocCalls[i].exchange( 0, std::memory_order_relaxed );
		prof.accumAllocBytes[i] = prof_frameAllocBytes[i].exchange( 0, std::memory_order_relaxed );
	}
	for ( i = 0; i < DF3_PROFILE_MAX_TAGS; i++ ) {
		prof.tagAllocCalls[i] += prof_tagCalls[i].exchange( 0, std::memory_order_relaxed );
		prof.tagAllocBytes[i] += prof_tagBytes[i].exchange( 0, std::memory_order_relaxed );
	}

	Prof_CommitFrame( &prof, prof_at );

	prof_at = ( prof_at + 1 ) % DF3_PROFILE_FRAMES;
}


static const char *prof_names[JP_COUNT] = {
#define DF3_PROFILE_NAME(id, name) name,
	DF3_PROFILE_ZONES( DF3_PROFILE_NAME )
#undef DF3_PROFILE_NAME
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
	static int64_t		scratch[DF3_PROFILE_FRAMES];
	df3ProfileStat_t	st;
	char				a[32], b[32], c[32], d[32], e[32];
	int					i;

	if ( prof.written == 0 ) {
		Com_Printf( "no frames recorded. Set com_profile 1 and play for a "
			"while; profiledump prints what it collected.\n" );
		return;
	}

	Com_Printf( "frames: %i (ring holds %i)\n",
		prof.written, DF3_PROFILE_FRAMES );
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

	// MEM-04: Per-frame allocation breakdown (Z_Malloc + C++ operator new).
	{
		static const char *allocNames[JP_ALLOC_COUNT] = { "z_malloc", "cpp_new" };
		df3ProfileStat_t cSt, bSt;
		Com_Printf( "\nallocations per frame (MEM-04):\n" );
		Com_Printf( "%-12s %8s %8s %8s %8s %8s   %10s %10s\n",
			"allocator", "p50", "p95", "p99", "worst", "mean", "p50 KB", "worst KB" );
		for ( i = 0; i < JP_ALLOC_COUNT; i++ ) {
			Prof_AllocStat( &prof, i, scratch, &cSt, &bSt );
			if ( cSt.frames == 0 ) {
				continue;
			}
			const int64_t meanCalls = ( cSt.total + cSt.frames / 2 ) / cSt.frames;
			Com_Printf( "%-12s %8i %8i %8i %8i %8i   %7i.%02i %7i.%02i\n",
				allocNames[i],
				(int)cSt.p50, (int)cSt.p95, (int)cSt.p99, (int)cSt.worst, (int)meanCalls,
				(int)( bSt.p50 / 1024 ), (int)( ( ( bSt.p50 % 1024 ) * 100 ) / 1024 ),
				(int)( bSt.worst / 1024 ), (int)( ( ( bSt.worst % 1024 ) * 100 ) / 1024 ) );
		}

		// Top Z_Malloc tags across the profiled frames.
		int order[DF3_PROFILE_MAX_TAGS];
		int tagCount = 0;
		for ( i = 0; i < DF3_PROFILE_MAX_TAGS; i++ ) {
			if ( prof.tagAllocCalls[i] > 0 ) {
				order[tagCount++] = i;
			}
		}
		for ( i = 1; i < tagCount; i++ ) {
			const int cur = order[i];
			int j = i - 1;
			while ( j >= 0 && prof.tagAllocCalls[order[j]] < prof.tagAllocCalls[cur] ) {
				order[j + 1] = order[j];
				j--;
			}
			order[j + 1] = cur;
		}
		if ( tagCount > 0 ) {
			Com_Printf( "z_malloc tags over %i frame(s):\n", prof.written );
			const int show = tagCount < 10 ? tagCount : 10;
			for ( i = 0; i < show; i++ ) {
				const int t = order[i];
				const int64_t calls = prof.tagAllocCalls[t];
				const int64_t bytes = prof.tagAllocBytes[t];
				const int64_t perFrm100 = ( prof.written > 0 )
					? ( calls * 100 + prof.written / 2 ) / prof.written : 0;
				Com_Printf( "  %-20s %9i calls (%4i.%02i/frm) %9i KB\n",
					Z_TagName( t ), (int)calls,
					(int)( perFrm100 / 100 ), (int)( perFrm100 % 100 ),
					(int)( bytes / 1024 ) );
			}
		}
	}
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

	Z_SetAllocHook( Prof_RecordZAlloc );

	Prof_Reset();
}
