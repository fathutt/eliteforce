/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Q_strncpyz, and the one case the engine asks for that the C library will not
// promise: a buffer copied onto itself.
//
// This file is compiled with AddressSanitizer, and that is the whole point.
// strncpy is declared with restrict on both pointers, so "strncpy(x, x, n)" is
// undefined - and ASan does not let it pass quietly, it stops with
// "strncpy-param-overlap". So the mutation for this check is not a number to
// eyeball: take the dest == src guard out of Q_strncpyz and this test ABORTS.
// Measured before it was written down.
//
// The other claims are here so that the guard cannot be a behaviour change
// wearing a bug fix. What Q_strncpyz produced before, it must produce now, tail
// padding included - strncpy zero-fills the rest of the buffer and callers have
// been getting that for twenty years.

#include "../shared/qcommon/q_string.h"

#include <cstdio>
#include <cstring>

namespace
{

int g_failures = 0;
int g_checks = 0;

void check( bool condition, const char *what )
{
	g_checks++;
	if ( !condition ) {
		g_failures++;
		printf( "  FAIL: %s\n", what );
	}
}

// A destination filled with a marker first, so that padding is visible: if the
// function fails to zero the tail, the marker is still there and the memcmp
// below says so.
void fill( char *buf, int size )
{
	memset( buf, '@', (size_t)size );
}

void testOrdinaryCopy()
{
	char dest[16];

	fill( dest, sizeof( dest ) );
	Q_strncpyz( dest, "music", (int)sizeof( dest ) );
	check( strcmp( dest, "music" ) == 0, "a short string arrives whole" );

	// strncpy pads the rest of the destination with zeroes, and so must we.
	char expected[16];
	memset( expected, 0, sizeof( expected ) );
	memcpy( expected, "music", 5 );
	check( memcmp( dest, expected, sizeof( dest ) ) == 0,
		"the tail after a short string is zeroed, as strncpy leaves it" );
}

void testTruncation()
{
	char dest[8];

	fill( dest, sizeof( dest ) );
	Q_strncpyz( dest, "music/kejim/explore", (int)sizeof( dest ) );
	check( strcmp( dest, "music/k" ) == 0,
		"a long string is cut at destsize-1" );
	check( dest[7] == '\0', "and the last byte of the buffer is the terminator" );
}

// THE ONE THIS FILE EXISTS FOR.
//
// Without the dest == src guard in Q_strncpyz this function does not return -
// AddressSanitizer stops the process at the strncpy interceptor. With it, the
// buffer must be exactly what it already was.
void testSelfCopy()
{
	char buf[32];

	fill( buf, sizeof( buf ) );
	Q_strncpyz( buf, "music/kejim/explore", (int)sizeof( buf ) );

	char before[32];
	memcpy( before, buf, sizeof( before ) );

	Q_strncpyz( buf, buf, (int)sizeof( buf ) );

	check( memcmp( buf, before, sizeof( buf ) ) == 0,
		"copying a buffer onto itself leaves every byte of it alone" );
	check( strcmp( buf, "music/kejim/explore" ) == 0,
		"and the string in it is still the string" );
}

// Self-copy where the string fills the buffer: the terminator is at the very
// last byte and there is no padding to speak of, which is the awkward end of
// the loop.
void testSelfCopyAtTheBrim()
{
	char buf[8];

	fill( buf, sizeof( buf ) );
	Q_strncpyz( buf, "abcdefghij", (int)sizeof( buf ) );
	check( strcmp( buf, "abcdefg" ) == 0, "the brim case starts where it should" );

	Q_strncpyz( buf, buf, (int)sizeof( buf ) );
	check( strcmp( buf, "abcdefg" ) == 0,
		"a full buffer copied onto itself is unchanged" );
	check( buf[7] == '\0', "and is still terminated inside itself" );
}

// A one-byte destination has room for the terminator and nothing else, in both
// directions.
void testSingleByte()
{
	char buf[1];

	buf[0] = '@';
	Q_strncpyz( buf, "anything", 1 );
	check( buf[0] == '\0', "a one-byte destination gets the terminator" );

	Q_strncpyz( buf, buf, 1 );
	check( buf[0] == '\0', "and survives being copied onto itself" );
}

}	// namespace


int main( void )
{
	testOrdinaryCopy();
	testTruncation();
	testSelfCopy();
	testSelfCopyAtTheBrim();
	testSingleByte();

	printf( "qstring: %i check(s), %i failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
