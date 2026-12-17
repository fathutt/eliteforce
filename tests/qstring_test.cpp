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

#include "../src/core/q_string.h"
#include "../src/core/q_math.h"
#include "../src/core/fs_loose_path.h"

#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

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

void testIsANumberAndIntegral()
{
	// FND-63: stale errno must not poison valid numbers.
	errno = ERANGE;
	check( Q_isanumber( "42" ) == qtrue, "Q_isanumber ignores stale errno=ERANGE" );
	check( Q_isanumber( "-3.5" ) == qtrue, "Q_isanumber accepts negative float" );
	check( Q_isanumber( "" ) == qfalse, "Q_isanumber rejects empty string" );
	check( Q_isanumber( nullptr ) == qfalse, "Q_isanumber rejects nullptr" );
	check( Q_isanumber( "nan" ) == qfalse, "Q_isanumber rejects nan" );
	check( Q_isanumber( "NaN" ) == qfalse, "Q_isanumber rejects NaN" );
	check( Q_isanumber( "inf" ) == qfalse, "Q_isanumber rejects inf" );
	check( Q_isanumber( "-inf" ) == qfalse, "Q_isanumber rejects -inf" );
	check( Q_isanumber( "1e400" ) == qfalse, "Q_isanumber rejects ERANGE overflow" );
	check( Q_isanumber( "12abc" ) == qfalse, "Q_isanumber rejects trailing junk" );

	// FND-63: Q_isintegral must not trigger float->int UB under UBSan.
	check( Q_isintegral( 0.0f ) == qtrue, "Q_isintegral(0)" );
	check( Q_isintegral( -42.0f ) == qtrue, "Q_isintegral(-42)" );
	check( Q_isintegral( 3.25f ) == qfalse, "Q_isintegral(3.25) is false" );
	check( Q_isintegral( 1e30f ) == qfalse, "Q_isintegral(1e30f) is false without UB" );
	check( Q_isintegral( -1e30f ) == qfalse, "Q_isintegral(-1e30f) is false without UB" );
	check( Q_isintegral( 2147483648.0f ) == qfalse, "Q_isintegral(2^31) is false without UB" );
	check( Q_isintegral( -2147483648.0f ) == qtrue, "Q_isintegral(-2^31) is true" );
	check( Q_isintegral( std::numeric_limits<float>::quiet_NaN() ) == qfalse, "Q_isintegral(NaN) is false" );
	check( Q_isintegral( std::numeric_limits<float>::infinity() ) == qfalse, "Q_isintegral(+inf) is false" );
}

void testStrcatBounds()
{
	char buf[8];
	Q_strncpyz( buf, "ab", sizeof( buf ) );
	Q_strcat( buf, sizeof( buf ), "cd" );
	check( strcmp( buf, "abcd" ) == 0, "Q_strcat appends within bounds" );

	// Overflow attempt leaves destination unchanged and NUL-terminated.
	Q_strcat( buf, sizeof( buf ), "efghij" );
	check( strcmp( buf, "abcd" ) == 0, "Q_strcat refuses overflow cleanly" );

	// Non-positive size is guarded without crashing.
	Q_strcat( buf, 0, "x" );
	Q_strcat( buf, -4, "x" );
	check( strcmp( buf, "abcd" ) == 0, "Q_strcat guards non-positive size" );
}

void testLoosePathNormalize()
{
	char out[64];
	check( FS_LooseNormalizePath( "Textures\\Yavin//Wall.PNG", out, sizeof( out ) ) &&
		   strcmp( out, "textures/yavin/wall.png" ) == 0,
		   "FS_LooseNormalizePath lowercases and collapses repeated slashes" );
	check( FS_LooseNormalizePath( "././level/./kejim.dfw", out, sizeof( out ) ) &&
		   strcmp( out, "level/kejim.dfw" ) == 0,
		   "FS_LooseNormalizePath strips leading and interior dot segments" );
	check( FS_LooseNormalizePath( "///A//B/./C/", out, sizeof( out ) ) &&
		   strcmp( out, "a/b/c" ) == 0,
		   "FS_LooseNormalizePath strips leading/trailing slashes" );

	char tiny[4];
	check( !FS_LooseNormalizePath( "long/path.png", tiny, sizeof( tiny ) ) && tiny[0] == '\0',
		   "FS_LooseNormalizePath returns false on overflow" );
}

void testQAtofAndVectorInlines()
{
	// LDR-06: Q_atof rejects Inf/NaN/overflow cleanly.
	check( Q_atof( "3.5" ) == 3.5f, "Q_atof parses normal float" );
	check( Q_atof( "-12.25" ) == -12.25f, "Q_atof parses negative float" );
	check( Q_atof( "1e999" ) == 0.0f, "Q_atof clamps +overflow to 0" );
	check( Q_atof( "-1e999" ) == 0.0f, "Q_atof clamps -overflow to 0" );
	check( Q_atof( "nan" ) == 0.0f, "Q_atof rejects NaN" );
	check( Q_atof( "inf" ) == 0.0f, "Q_atof rejects inf" );

	// MTH-02: inline Vector* replacements evaluate arguments once and support typed arrays.
	int calls = 0;
	auto bump = [&]( vec3_t &v ) -> vec3_t & { calls++; return v; };

	vec3_t a = { 2.0f, 4.0f, 6.0f };
	vec3_t b = { 1.0f, 2.0f, 3.0f };
	vec3_t c = { 10.0f, 20.0f, 30.0f };
	vec3_t out = { 0.0f, 0.0f, 0.0f };

	VectorScaleVector( bump( a ), b, out );
	check( calls == 1 && out[0] == 2.0f && out[1] == 8.0f && out[2] == 18.0f,
		"VectorScaleVector inline evaluates argument once" );

	VectorInverseScaleVector( a, b, out );
	check( out[0] == 2.0f && out[1] == 2.0f && out[2] == 2.0f, "VectorInverseScaleVector" );

	VectorScaleVectorAdd( c, a, b, out );
	check( out[0] == 12.0f && out[1] == 28.0f && out[2] == 48.0f, "VectorScaleVectorAdd" );

	VectorAverage( a, b, out );
	check( out[0] == 1.5f && out[1] == 3.0f && out[2] == 4.5f, "VectorAverage" );

	VectorNegate( a, out );
	check( out[0] == -2.0f && out[1] == -4.0f && out[2] == -6.0f, "VectorNegate" );

	short s1[3] = { 10, -20, 30 };
	short s2[3] = { 0, 0, 0 };
	VectorCopyM( s1, s2 );
	check( s2[0] == 10 && s2[1] == -20 && s2[2] == 30, "VectorCopyM on short[3]" );
	VectorClearM( s2 );
	check( s2[0] == 0 && s2[1] == 0 && s2[2] == 0, "VectorClearM on short[3]" );

	byte rgba[4] = { 200, 100, 50, 255 };
	VectorScaleM( rgba, 0.5f, rgba );
	check( rgba[0] == 100 && rgba[1] == 50 && rgba[2] == 25 && rgba[3] == 255,
		"VectorScaleM on byte[4] scales RGB only" );

	vec2_t v2a = { 4.0f, 8.0f };
	vec2_t v2b = { 0.0f, 0.0f };
	VectorScale2M( v2a, 0.25f, v2b );
	check( v2b[0] == 1.0f && v2b[1] == 2.0f, "VectorScale2M" );
	VectorCopy2M( v2a, v2b );
	check( v2b[0] == 4.0f && v2b[1] == 8.0f, "VectorCopy2M" );
	VectorClear2M( v2b );
	check( v2b[0] == 0.0f && v2b[1] == 0.0f, "VectorClear2M" );
}

}	// namespace


int main( void )
{
	testOrdinaryCopy();
	testTruncation();
	testSelfCopy();
	testSelfCopyAtTheBrim();
	testSingleByte();
	testIsANumberAndIntegral();
	testStrcatBounds();
	testLoosePathNormalize();
	testQAtofAndVectorInlines();

	printf( "qstring: %i check(s), %i failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
