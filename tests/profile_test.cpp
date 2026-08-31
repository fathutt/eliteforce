/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// The arithmetic of the frame profile, checked without an engine.
//
// What is worth checking here is exactly what the profiler CLAIMS, and the
// claim is not "it times things" - a clock cannot be tested against itself. It
// is: given a set of frame timings, the number reported as the 95th percentile
// is the one a person would find by sorting them and counting. That is where a
// profiler lies, and it lies quietly: an off-by-one in the rank is invisible on
// a thousand similar frames and wrong by a factor of ten on the tail, which is
// the only part anybody reads.

#include <cstdint>
#include <cinttypes>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "../code/qcommon/jkx_profile.h"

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
	// This asks the definition directly - the smallest rank whose share of the
	// samples is at least p per cent - and the two can only agree by being
	// right.
	//
	// It was written in floating point first and that was a mistake worth
	// recording: 0.55 * 100 is 55.00000000000001 in a double, so the ceiling of
	// it is 56, and the test failed the code for being correct at exactly one
	// percentile out of twenty-one.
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

	static jkxProfile_t prof;
	static int64_t scratch[JKX_PROFILE_FRAMES];
	jkxProfileStat_t st;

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
	for ( int i = 0; i < JKX_PROFILE_FRAMES; i++ ) {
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
	prof.written = JKX_PROFILE_FRAMES + 1000;
	Prof_Stat( &prof, JP_FRAME, scratch, &st );
	expectEq( st.frames, JKX_PROFILE_FRAMES, "a full ring reports its size" );

	// An out-of-range zone says nothing rather than reading off the row.
	Prof_Stat( &prof, JP_COUNT, scratch, &st );
	expectEq( st.frames, 0, "zone past the end" );
	Prof_Stat( &prof, -1, scratch, &st );
	expectEq( st.frames, 0, "zone before the start" );
}


static void testEveryZoneHasAName( void )
{
	printf( "  every zone in the list has a name and a slot\n" );

	static const char *names[] = {
#define JKX_PROFILE_NAME(id, name) name,
		JKX_PROFILE_ZONES( JKX_PROFILE_NAME )
#undef JKX_PROFILE_NAME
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


int main( void )
{
	srand( 20260831 );

	printf( "frame profile\n" );

	testPercentileAgainstDefinition();
	testPercentileSorts();
	testKnownTable();
	testStatOverTheRing();
	testEveryZoneHasAName();

	printf( "%i check(s), %i failure(s)\n", checks, failures );

	return failures ? 1 : 0;
}
