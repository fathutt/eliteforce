/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The arithmetic of the frame profile, checked without an engine.

#include <cstdint>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../src/core/profile.h"

static int checks = 0;
static int failures = 0;

static void expect( bool ok, const char *what, int64_t got, int64_t want )
{
	checks++;

	if ( !ok ) {
		failures++;
		printf( "  FAIL %s: got %" PRId64 ", wanted %" PRId64 "\n",
			what, (int64_t)got, (int64_t)want );
	}
}

static void expectEq( int64_t got, int64_t want, const char *what )
{
	expect( got == want, what, got, want );
}


// THE DEFINITION, SPELLED OUT A SECOND WAY, and that is the whole point of this
// function: the test must not compute the answer with the code under test.
//
// Nearest rank on a sorted copy: position ceil( p/100 * n ), one-based.
static int64_t naivePercentile( std::vector<int64_t> v, int percent )
{
	int n = (int)v.size();
	int rank;

	if ( n == 0 ) {
		return 0;
	}

	for ( int i = 1; i < n; i++ ) {
		int64_t x = v[i];
		int j = i - 1;
		while ( j >= 0 && v[j] > x ) { v[j + 1] = v[j]; j--; }
		v[j + 1] = x;
	}

	// FOUND BY SEARCHING, not by a formula, and that is the point of it: the
	// code under test computes ceil( p*n/100 ) with an integer trick, and a
	// second copy of the same trick would agree with it however wrong it was.
	rank = 1;
	while ( rank < n && (int64_t)rank * 100 < (int64_t)percent * (int64_t)n ) {
		rank++;
	}
	if ( percent <= 0 ) rank = 1;
	if ( rank < 1 ) rank = 1;
	if ( rank > n ) rank = n;

	return v[rank - 1];
}


static void testPercentileAgainstDefinition( void )
{
	printf( "  percentile against its definition\n" );

	// Sizes chosen to land on and off the boundary: 100 makes every percentile
	// an exact rank, 3 and 7 make none of them, and 1 is the case where every
	// percentile is the same number.
	static const int sizes[] = { 1, 2, 3, 7, 10, 33, 100, 101, 999 };

	for ( size_t s = 0; s < sizeof( sizes ) / sizeof( sizes[0] ); s++ ) {
		const int n = sizes[s];

		for ( int trial = 0; trial < 20; trial++ ) {
			std::vector<int64_t> v;

			for ( int i = 0; i < n; i++ ) {
				// A spread wide enough that a rank off by one is a different
				// number. Equal values would hide exactly the defect this is
				// for.
				v.push_back( (int64_t)( rand() % 1000000 ) * 1000 + i );
			}

			for ( int p = 0; p <= 100; p += 5 ) {
				std::vector<int64_t> mine = v;
				char what[128];

				const int64_t got = Prof_Percentile( &mine[0], n, p );
				const int64_t want = naivePercentile( v, p );

				snprintf( what, sizeof( what ),
					"n %i percentile %i", n, p );
				expectEq( got, want, what );
			}
		}
	}
}


static void testPercentileSorts( void )
{
	printf( "  the array comes back sorted, as the header says\n" );

	std::vector<int64_t> v;

	for ( int i = 0; i < 200; i++ ) {
		v.push_back( (int64_t)( rand() % 10000 ) );
	}

	Prof_Percentile( &v[0], (int)v.size(), 50 );

	for ( size_t i = 1; i < v.size(); i++ ) {
		expect( v[i - 1] <= v[i], "ascending", (int64_t)i, -1 );
	}
}


static void testKnownTable( void )
{
	printf( "  a table written out by hand\n" );

	// Ten frames, one of them a stutter. This is the shape the whole profiler
	// exists for, and the numbers are the ones a person gets by counting on
	// their fingers: sorted, the tenth value is the stutter, so p99 and p100
	// are it and p50 is the fifth.
	int64_t v[10] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 1000 };
	int64_t w[10];

	memcpy( w, v, sizeof( v ) );
	expectEq( Prof_Percentile( w, 10, 50 ), 5, "p50 of ten" );

	memcpy( w, v, sizeof( v ) );
	expectEq( Prof_Percentile( w, 10, 95 ), 1000, "p95 of ten is the stutter" );

	memcpy( w, v, sizeof( v ) );
	expectEq( Prof_Percentile( w, 10, 90 ), 9, "p90 of ten is not" );

	memcpy( w, v, sizeof( v ) );
	expectEq( Prof_Percentile( w, 10, 100 ), 1000, "p100 is the worst" );

	memcpy( w, v, sizeof( v ) );
	expectEq( Prof_Percentile( w, 10, 0 ), 1, "p0 is the best" );

	// AND THE MEAN OF THE SAME TABLE, which is 104.5 - larger than nine of the
	// ten frames. Written down here rather than left implicit, because it is
	// the argument for the whole file: an average of these ten frames describes
	// none of them.
	{
		int64_t total = 0;
		for ( int i = 0; i < 10; i++ ) total += v[i];
		expectEq( total / 10, 104, "the mean describes no frame in the table" );
	}
}


static void testStatOverTheRing( void )
{
	printf( "  the summary of one zone over the ring\n" );

	static df3Profile_t prof;
	static int64_t scratch[DF3_PROFILE_FRAMES];
	df3ProfileStat_t st;

	memset( &prof, 0, sizeof( prof ) );

	// An empty ring says nothing rather than dividing by nothing.
	Prof_Stat( &prof, JP_FRAME, scratch, &st );
	expectEq( st.frames, 0, "empty ring reports no frames" );
	expectEq( st.p50, 0, "empty ring reports no median" );

	// A zone that never ran, beside one that did, in the same ring. This is the
	// case the renderer produces on its first day: half the zones are wired and
	// half are not, and a summary that reported a plausible number for an
	// unwired zone would be the worst possible outcome.
	for ( int i = 0; i < 500; i++ ) {
		prof.zone[i][JP_FRAME] = 16000000 + i;
		prof.zone[i][JP_SORT] = 0;
	}
	prof.written = 500;

	Prof_Stat( &prof, JP_FRAME, scratch, &st );
	expectEq( st.frames, 500, "frames counted" );
	expectEq( st.worst, 16000499, "worst is the largest" );
	expectEq( st.p50, 16000249, "median of a ramp" );
	expectEq( st.total, 500LL * 16000000LL + ( 499LL * 500LL ) / 2, "total" );

	Prof_Stat( &prof, JP_SORT, scratch, &st );
	expectEq( st.frames, 500, "a zone that never ran still has frames" );
	expectEq( st.worst, 0, "and no time in any of them" );

	// AND THE RING IS ONLY READ AS FAR AS IT WAS WRITTEN. Rows past `written`
	// hold whatever was there before; a summary that read all of them would
	// report a median of nought on a session eight frames long.
	memset( &prof, 0, sizeof( prof ) );
	for ( int i = 0; i < DF3_PROFILE_FRAMES; i++ ) {
		prof.zone[i][JP_FRAME] = 7;
	}
	for ( int i = 0; i < 8; i++ ) {
		prof.zone[i][JP_FRAME] = 100 + i;
	}
	prof.written = 8;

	Prof_Stat( &prof, JP_FRAME, scratch, &st );
	expectEq( st.frames, 8, "only the written frames" );
	expectEq( st.p50, 103, "median of the eight, not of the ring" );
	expectEq( st.worst, 107, "worst of the eight" );

	// A count larger than the ring is clamped rather than read past the end.
	prof.written = DF3_PROFILE_FRAMES + 1000;
	Prof_Stat( &prof, JP_FRAME, scratch, &st );
	expectEq( st.frames, DF3_PROFILE_FRAMES, "a full ring reports its size" );

	// AND THE CALL COUNTS, which are the other half of the table and the half
	// this project's open question actually needs. A zone entered forty times a
	// frame for a hundredth of a millisecond each and one entered once for four
	// tenths report the same duration and mean opposite things.
	memset( &prof, 0, sizeof( prof ) );
	for ( int i = 0; i < 100; i++ ) {
		prof.zone[i][JP_TRACE_SKIN] = 400000;
		// A ramp so the median is a number the test can name, and one frame
		// with a burst in it so the median is not simply the maximum.
		prof.count[i][JP_TRACE_SKIN] = ( i == 99 ) ? 900 : ( i + 1 );
		prof.count[i][JP_FRAME] = 1;
	}
	prof.written = 100;

	Prof_Stat( &prof, JP_TRACE_SKIN, scratch, &st );
	expectEq( st.calls, 50, "median calls of a ramp of a hundred" );
	expectEq( st.callsTotal, ( 99LL * 100LL ) / 2 + 900LL, "calls summed" );
	expectEq( st.p50, 400000, "and the durations are still there afterwards" );

	Prof_Stat( &prof, JP_FRAME, scratch, &st );
	expectEq( st.calls, 1, "the frame zone is entered once per frame" );
	expectEq( st.callsTotal, 100, "once each, a hundred times" );

	// A zone that never ran has no calls, which is what separates "it is cheap"
	// from "it did not happen".
	Prof_Stat( &prof, JP_SORT, scratch, &st );
	expectEq( st.calls, 0, "a zone that never ran was entered no times" );
	expectEq( st.callsTotal, 0, "and not once over the whole ring" );

	// An out-of-range zone says nothing rather than reading off the row.
	Prof_Stat( &prof, JP_COUNT, scratch, &st );
	expectEq( st.frames, 0, "zone past the end" );
	Prof_Stat( &prof, -1, scratch, &st );
	expectEq( st.frames, 0, "zone before the start" );
}


// The zone rules, driven by a clock the test invents. This is the half that
// could not be checked while it lived beside the real clock, and it is where
// two of the three rules with any judgement in them are.
static void testZoneBookkeeping( void )
{
	printf( "  entering and leaving, on an invented clock\n" );

	static df3Profile_t prof;
	static int64_t scratch[DF3_PROFILE_FRAMES];
	df3ProfileStat_t st;

	memset( &prof, 0, sizeof( prof ) );

	// A plain pair: one entry, one exit, and the duration between them.
	Prof_EnterAt( &prof, JP_CULL, 1000 );
	Prof_LeaveAt( &prof, JP_CULL, 1700 );
	Prof_CommitFrame( &prof, 0 );

	Prof_Stat( &prof, JP_CULL, scratch, &st );
	expectEq( st.p50, 700, "a plain pair reports the span between them" );
	expectEq( st.calls, 1, "and one entry" );

	// NESTED: a view drawn inside a view. The zone was entered twice, but the
	// frame went into it ONCE and spent the whole outer span there. Counting
	// the inner span as well would double what the frame actually cost; taking
	// the inner clock as the start would report the inner view only.
	memset( &prof, 0, sizeof( prof ) );
	Prof_EnterAt( &prof, JP_SCENE, 100 );
	Prof_EnterAt( &prof, JP_SCENE, 200 );
	Prof_LeaveAt( &prof, JP_SCENE, 300 );
	Prof_LeaveAt( &prof, JP_SCENE, 900 );
	Prof_CommitFrame( &prof, 0 );

	Prof_Stat( &prof, JP_SCENE, scratch, &st );
	expectEq( st.p50, 800, "nesting reports the outermost span, once" );
	expectEq( st.calls, 1, "and counts one entry, not two" );

	// TWO SEPARATE VISITS in one frame add up and count twice. This is the case
	// the collision-trace zone will be in on a real map, and it is the one the
	// whole call-count column exists for.
	memset( &prof, 0, sizeof( prof ) );
	Prof_EnterAt( &prof, JP_TRACE_SKIN, 0 );
	Prof_LeaveAt( &prof, JP_TRACE_SKIN, 50 );
	Prof_EnterAt( &prof, JP_TRACE_SKIN, 100 );
	Prof_LeaveAt( &prof, JP_TRACE_SKIN, 130 );
	Prof_CommitFrame( &prof, 0 );

	Prof_Stat( &prof, JP_TRACE_SKIN, scratch, &st );
	expectEq( st.p50, 80, "two visits add up" );
	expectEq( st.calls, 2, "and count twice" );

	// A LEAVE WITH NO ENTER, which is what switching the profiler on halfway
	// through a frame produces. Accumulated, it would record the whole uptime
	// of the process as one frame.
	memset( &prof, 0, sizeof( prof ) );
	Prof_LeaveAt( &prof, JP_SORT, 999999999 );
	Prof_CommitFrame( &prof, 0 );

	Prof_Stat( &prof, JP_SORT, scratch, &st );
	expectEq( st.p50, 0, "an unmatched leave records nothing" );
	expectEq( st.calls, 0, "and is not an entry" );

	// AND IT DOES NOT POISON THE NEXT PAIR, which is the part that matters and
	// the part that "records nothing" does not cover. Without the clamp the
	// depth goes to minus one, the following enter brings it back to nought
	// without taking a clock, and the following leave reports nothing - so one
	// stray leave silently switches the zone off for the rest of the session.
	memset( &prof, 0, sizeof( prof ) );
	Prof_LeaveAt( &prof, JP_SORT, 5 );
	Prof_EnterAt( &prof, JP_SORT, 10 );
	Prof_LeaveAt( &prof, JP_SORT, 60 );
	Prof_CommitFrame( &prof, 0 );

	Prof_Stat( &prof, JP_SORT, scratch, &st );
	expectEq( st.p50, 50, "a stray leave does not switch the zone off" );
	expectEq( st.calls, 1, "and the pair after it still counts" );

	// AND THE COMMIT CLEARS. The frame after this one must not inherit it.
	memset( &prof, 0, sizeof( prof ) );
	Prof_EnterAt( &prof, JP_SKIN, 0 );
	Prof_LeaveAt( &prof, JP_SKIN, 500 );
	Prof_CommitFrame( &prof, 0 );
	Prof_CommitFrame( &prof, 1 );

	expectEq( prof.zone[1][JP_SKIN], 0, "the next frame starts empty" );
	expectEq( prof.count[1][JP_SKIN], 0, "and with no calls" );
	expectEq( prof.written, 2, "two frames written" );

	// A zone left OPEN across the commit is closed by it rather than carried:
	// a depth that survived would make every later leave in the session
	// unmatched.
	memset( &prof, 0, sizeof( prof ) );
	Prof_EnterAt( &prof, JP_RECORD, 10 );
	Prof_CommitFrame( &prof, 0 );
	expectEq( prof.depth[JP_RECORD], 0, "the commit closes what was open" );
}


// The card's clock, and the wrap that would otherwise own the tail.
static void testGpuTimestamps( void )
{
	printf( "  turning timestamp ticks into nanoseconds\n" );

	// A period of one nanosecond a tick: ticks and nanoseconds are the same
	// number, so any disagreement here is arithmetic and nothing else.
	expectEq( Prof_GpuNanoseconds( 1000, 3500, 1.0f, 64 ), 2500,
		"a plain delta at one nanosecond a tick" );
	expectEq( Prof_GpuNanoseconds( 1000, 1000, 1.0f, 64 ), 0,
		"no time at all" );

	// The two periods measured on real parts, to two decimals.
	expectEq( Prof_GpuNanoseconds( 0, 1000000, 0.83f, 64 ), 830000,
		"a card that ticks faster than a nanosecond" );
	expectEq( Prof_GpuNanoseconds( 0, 1000, 38.4f, 64 ), 38400,
		"and one that ticks a good deal slower" );

	// THE WRAP, which is what this function exists for. A 32-bit counter at a
	// nanosecond a tick comes round every 4.29 seconds; a frame that straddles
	// it has an end SMALLER than its beginning.
	{
		const uint64_t begin = 0xFFFFFF00ULL;   // near the top of 32 bits
		const uint64_t end   = 0x000000FFULL;   // just past the wrap
		const int64_t  want  = 0xFFULL + 0x100ULL;  // 255 + 256 ticks

		expectEq( Prof_GpuNanoseconds( begin, end, 1.0f, 32 ), want,
			"a delta that crosses a 32-bit wrap" );

		// AND THE SAME PAIR READ AS SIXTY-FOUR BITS, which is what happens when
		// validBits is ignored: an enormous number, in the 99th percentile and
		// the maximum, indistinguishable from a stutter.
		expect( Prof_GpuNanoseconds( begin, end, 1.0f, 64 ) != want,
			"ignoring the valid bits does NOT give the right answer",
			(long long)Prof_GpuNanoseconds( begin, end, 1.0f, 64 ),
			(long long)want );
	}

	// The high bits above validBits are rubbish and must be masked off both
	// ends, not just the difference.
	expectEq( Prof_GpuNanoseconds( 0xDEADBEEF00000010ULL, 0xCAFEBABE00000030ULL,
			1.0f, 32 ), 0x20,
		"rubbish above the valid bits is ignored at both ends" );

	// A device that reports nothing useful says nought rather than a number.
	expectEq( Prof_GpuNanoseconds( 0, 1000, 0.0f, 64 ), 0,
		"a period of nought is not a measurement" );
	expectEq( Prof_GpuNanoseconds( 0, 1000, -1.0f, 64 ), 0,
		"nor is a negative one" );

	// validBits outside 1..64 is a device lying about itself; treated as the
	// full width rather than shifting by something undefined.
	expectEq( Prof_GpuNanoseconds( 100, 200, 1.0f, 0 ), 100,
		"nought valid bits is read as all of them" );
	expectEq( Prof_GpuNanoseconds( 100, 200, 1.0f, 99 ), 100,
		"and so is more than there are" );
}


static void testEveryZoneHasAName( void )
{
	printf( "  every zone in the list has a name and a slot\n" );

	static const char *names[] = {
#define DF3_PROFILE_NAME(id, name) name,
		DF3_PROFILE_ZONES( DF3_PROFILE_NAME )
#undef DF3_PROFILE_NAME
	};

	expectEq( (int64_t)( sizeof( names ) / sizeof( names[0] ) ),
		(int64_t)JP_COUNT, "as many names as zones" );

	// And no two the same, because the dump is read by zone name and two rows
	// called "cull" would be indistinguishable in exactly the situation the
	// table is consulted for.
	for ( int i = 0; i < JP_COUNT; i++ ) {
		for ( int j = i + 1; j < JP_COUNT; j++ ) {
			expect( strcmp( names[i], names[j] ) != 0,
				"names are distinct", i, j );
		}
	}
}


static void testAllocTracking( void )
{
	printf( "  per-frame allocation tracking (MEM-04)\n" );

	static df3Profile_t p;
	static int64_t scratch[DF3_PROFILE_FRAMES];
	memset( &p, 0, sizeof( p ) );

	// Frame 0: 2 z_mallocs (tag 3: 100B, tag 5: 400B) and 1 cpp_new (1024B).
	Prof_RecordAllocAt( &p, JP_ALLOC_ZMALLOC, 3, 100 );
	Prof_RecordAllocAt( &p, JP_ALLOC_ZMALLOC, 5, 400 );
	Prof_RecordAllocAt( &p, JP_ALLOC_NEW, -1, 1024 );
	Prof_CommitFrame( &p, 0 );

	// Frame 1: 1 z_malloc (tag 3: 200B) and 4 cpp_news (512B each).
	Prof_RecordAllocAt( &p, JP_ALLOC_ZMALLOC, 3, 200 );
	for ( int i = 0; i < 4; i++ ) {
		Prof_RecordAllocAt( &p, JP_ALLOC_NEW, -1, 512 );
	}
	Prof_CommitFrame( &p, 1 );

	// Frame 2: spike frame - 10 z_mallocs (tag 5: 1000B each), 0 cpp_news.
	for ( int i = 0; i < 10; i++ ) {
		Prof_RecordAllocAt( &p, JP_ALLOC_ZMALLOC, 5, 1000 );
	}
	Prof_CommitFrame( &p, 2 );

	df3ProfileStat_t zc, zb, nc, nb;
	Prof_AllocStat( &p, JP_ALLOC_ZMALLOC, scratch, &zc, &zb );
	Prof_AllocStat( &p, JP_ALLOC_NEW, scratch, &nc, &nb );

	expectEq( zc.frames, 3, "z_malloc frames" );
	expectEq( zc.p50, 2, "z_malloc calls p50" );
	expectEq( zc.worst, 10, "z_malloc calls worst" );
	expectEq( zc.total, 13, "z_malloc calls total" );
	expectEq( zb.p50, 500, "z_malloc bytes p50" );
	expectEq( zb.worst, 10000, "z_malloc bytes worst" );
	expectEq( zb.total, 10700, "z_malloc bytes total" );

	expectEq( nc.frames, 3, "cpp_new frames" );
	expectEq( nc.p50, 1, "cpp_new calls p50" );
	expectEq( nc.worst, 4, "cpp_new calls worst" );
	expectEq( nc.total, 5, "cpp_new calls total" );
	expectEq( nb.p50, 1024, "cpp_new bytes p50" );
	expectEq( nb.worst, 2048, "cpp_new bytes worst" );

	expectEq( p.tagAllocCalls[3], 2, "tag 3 calls" );
	expectEq( p.tagAllocBytes[3], 300, "tag 3 bytes" );
	expectEq( p.tagAllocCalls[5], 11, "tag 5 calls" );
	expectEq( p.tagAllocBytes[5], 10400, "tag 5 bytes" );
}


int main( void )
{
	srand( 20260831 );

	printf( "frame profile\n" );

	testPercentileAgainstDefinition();
	testPercentileSorts();
	testKnownTable();
	testStatOverTheRing();
	testZoneBookkeeping();
	testGpuTimestamps();
	testEveryZoneHasAName();
	testAllocTracking();

	printf( "%i check(s), %i failure(s)\n", checks, failures );

	return failures ? 1 : 0;
}
