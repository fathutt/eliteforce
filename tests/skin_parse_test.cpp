/*
The .skin reader's arithmetic: a suffix test written as an index, and a name
split into three with no size anywhere.

    &surfName[ strlen(surfName) - 4 ]   compared with "_off"
    surfName[ strlen(surfName) - 4 ] = 0
    name + strlen( name ) - 5           compared with ".skin"

strlen is size_t, so for a name shorter than the suffix the subtraction wraps.
MEASURED under ubsan on a name of one character:

    index 18446744073709551613 out of bounds for type 'char [64]'

and RE_SplitSkins, whose output is LONGER than the input it was measured
against and whose three destinations have no size at all: asan,
stack-buffer-overflow, WRITE of size 6.

THE OLD WRITING IS REPRODUCED HERE ON PURPOSE, and it is why this file appears
in the strlen-subtraction baseline that tools/ci/check_strings.py keeps. It is
never run on a name short enough to wrap - that would end the test at the first
one - but it is run on every name long enough to be defined, and the new code
has to agree with it there.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "../src/render/vulkan/tr_skin_parse.h"
#include "../src/render/ghoul2/g2_skin_resolve.h"

#define MAX_QPATH 64

static int checks = 0;
static int failures = 0;

#define CHECK( cond, ... ) do { \
	checks++; \
	if ( !(cond) ) { \
		failures++; \
		printf( "FAIL %s:%d: ", __FILE__, __LINE__ ); \
		printf( __VA_ARGS__ ); \
		printf( "\n" ); \
		if ( failures > 40 ) { printf( "too many failures\n" ); exit( 1 ); } \
	} \
} while ( 0 )

/* A bounded copy into a fixed array; see the note beside its first use. */
static void Put( char ( &dst )[MAX_QPATH], const char *src )
{
	size_t n = strlen( src );

	if ( n + 1 > sizeof( dst ) ) {
		printf( "the fixture [%s] does not fit\n", src );
		exit( 1 );
	}
	memcpy( dst, src, n + 1 );
}

/* The shipped suffix test. Defined only when the name is at least as long. */
static int ShippedHasSuffix( const char *s, const char *suffix )
{
	return strcmp( &s[strlen( s ) - strlen( suffix )], suffix ) == 0;
}

/* Every call over a heap buffer of exactly the name's length plus terminator. */
static int HasSuffix( const std::string &name, const char *suffix )
{
	char	*copy = (char *)malloc( name.size() + 1 );
	int		r;

	memcpy( copy, name.c_str(), name.size() + 1 );
	r = DF3_SkinHasSuffix( copy, suffix );
	free( copy );
	return r;
}

static unsigned rng = 0x1234567u;
static unsigned Rnd( void ) { rng = rng * 1664525u + 1013904223u; return rng; }

int main( void )
{
	printf( "skin_parse_test\n" );

	/* ---- the names that used to wrap ---- */
	{
		for ( int n = 0; n < 4; n++ ) {
			std::string	name( n, 'a' );
			CHECK( HasSuffix( name, "_off" ) == 0,
				"a %i-character name was said to end in _off", n );
			CHECK( HasSuffix( name, ".skin" ) == 0,
				"a %i-character name was said to end in .skin", n );
		}
		CHECK( HasSuffix( "", "_off" ) == 0, "an empty name was said to end in _off" );
		CHECK( HasSuffix( "_off", "_off" ) == 1, "\"_off\" does not end in _off" );
		CHECK( HasSuffix( "x_off", "_off" ) == 1, "\"x_off\" does not end in _off" );
		CHECK( HasSuffix( "off", "_off" ) == 0, "\"off\" was said to end in _off" );
		CHECK( HasSuffix( ".skin", ".skin" ) == 1, "\".skin\" does not end in .skin" );
		CHECK( HasSuffix( "skin", ".skin" ) == 0, "\"skin\" was said to end in .skin" );
	}

	/* ---- a hundred thousand generated names, against the shipped writing ---- */
	{
		static const char *kSuffix[] = { "_off", ".skin" };
		int	compared = 0, undefined = 0;

		for ( int n = 0; n < 100000; n++ ) {
			std::string	name;
			int			len = (int)( Rnd() % 12 );

			for ( int k = 0; k < len; k++ ) {
				static const char *kAlpha = "ab_.osfkin/";
				name += kAlpha[ Rnd() % 11 ];
			}
			const char *suffix = kSuffix[ Rnd() & 1 ];

			if ( name.size() < strlen( suffix ) ) {
				undefined++;
				CHECK( HasSuffix( name, suffix ) == 0,
					"[%s] is shorter than %s and was said to end in it",
					name.c_str(), suffix );
				continue;
			}
			compared++;
			CHECK( HasSuffix( name, suffix ) == ShippedHasSuffix( name.c_str(), suffix ),
				"[%s] against %s: %i, the shipped writing says %i",
				name.c_str(), suffix, HasSuffix( name, suffix ),
				ShippedHasSuffix( name.c_str(), suffix ) );
		}
		printf( "  %i name(s) compared with the shipped writing, %i too short for it\n",
			compared, undefined );
		CHECK( compared > 0 && undefined > 0, "the sweep went only one way" );
	}

	/* ---- taking the suffix off ----

	The names go in with a bounded copy and not with strcpy, because
	tools/ci/check_strings.py refuses strcpy outright and A TEST DOES NOT GET A
	LATITUDE THE CODE WOULD NOT GET. The gate caught these three the moment
	they were written.
	*/
	{
		char	buf[MAX_QPATH];

		Put( buf, "surface_off" );
		CHECK( DF3_SkinStripSuffix( buf, "_off" ) == 1, "_off was not taken off" );
		CHECK( strcmp( buf, "surface" ) == 0, "the name became [%s]", buf );
		CHECK( DF3_SkinStripSuffix( buf, "_off" ) == 0, "_off came off twice" );
		CHECK( strcmp( buf, "surface" ) == 0, "the name changed on a refusal: [%s]", buf );

		Put( buf, "a" );
		CHECK( DF3_SkinStripSuffix( buf, "_off" ) == 0, "a one-character name lost a suffix" );
		CHECK( strcmp( buf, "a" ) == 0, "a one-character name became [%s]", buf );

		Put( buf, "_off" );
		CHECK( DF3_SkinStripSuffix( buf, "_off" ) == 1, "\"_off\" alone was not stripped" );
		CHECK( buf[0] == 0, "\"_off\" alone left [%s]", buf );
	}

	/* ---- the three-part split, in buffers of exactly MAX_QPATH ---- */
	{
		struct Case { const char *in; int ok; const char *head; };
		static const Case kCases[] = {
			{ "models/players/jedi_tf/|head01|torso01|lower01", 1,
			  "models/players/jedi_tf/head01.skin" },
			{ "models/players/x/|a|b|c", 1, "models/players/x/a.skin" },
			{ "no bars here", 0, "" },
			{ "one|bar", 0, "" },
			{ "two|bars|only", 0, "" },
			{ "|a|b|c", 1, "a.skin" },
		};

		for ( unsigned i = 0; i < sizeof( kCases ) / sizeof( kCases[0] ); i++ ) {
			char	*head = (char *)malloc( MAX_QPATH );
			char	*torso = (char *)malloc( MAX_QPATH );
			char	*lower = (char *)malloc( MAX_QPATH );
			int		r;

			memset( head, 0x7f, MAX_QPATH );
			memset( torso, 0x7f, MAX_QPATH );
			memset( lower, 0x7f, MAX_QPATH );
			r = DF3_SplitSkins( kCases[i].in, head, torso, lower, MAX_QPATH );

			CHECK( r == kCases[i].ok, "[%s] split answered %i", kCases[i].in, r );
			CHECK( memchr( head, 0, MAX_QPATH ) != 0, "[%s] left head unterminated", kCases[i].in );
			CHECK( memchr( torso, 0, MAX_QPATH ) != 0, "[%s] left torso unterminated", kCases[i].in );
			CHECK( memchr( lower, 0, MAX_QPATH ) != 0, "[%s] left lower unterminated", kCases[i].in );
			if ( r ) {
				CHECK( strcmp( head, kCases[i].head ) == 0, "[%s] gave head [%s], wanted [%s]",
					kCases[i].in, head, kCases[i].head );
			} else {
				CHECK( head[0] == 0 && torso[0] == 0 && lower[0] == 0,
					"[%s] was refused and left something behind", kCases[i].in );
			}
			free( head ); free( torso ); free( lower );
		}
	}

	/* ---- AND THE ONE THAT USED TO WRITE PAST THE END: output longer than input ----

	The shipped code copied the input into a MAX_QPATH local with strcpy and
	then built base + part + ".skin" into destinations it had no size for. Five
	characters longer than the input, every time.
	*/
	{
		int	accepted = 0, refused = 0;

		for ( int base = 0; base <= 40; base++ ) {
			for ( int part = 0; part <= 40; part += 4 ) {
				std::string	in = std::string( base, 'b' ) + "|"
					+ std::string( part, 'p' ) + "|"
					+ std::string( part, 'q' ) + "|"
					+ std::string( part, 'r' );

				char	*head = (char *)malloc( MAX_QPATH );
				char	*torso = (char *)malloc( MAX_QPATH );
				char	*lower = (char *)malloc( MAX_QPATH );
				int		r = DF3_SplitSkins( in.c_str(), head, torso, lower, MAX_QPATH );

				if ( r ) {
					accepted++;
					CHECK( (int)strlen( head ) == base + part + 5,
						"base %i part %i gave a head of %i", base, part, (int)strlen( head ) );
					CHECK( (int)strlen( head ) < MAX_QPATH, "the head did not fit" );
				} else {
					refused++;
					CHECK( head[0] == 0, "a refusal left a head behind" );
				}
				free( head ); free( torso ); free( lower );
			}
		}
		printf( "  splits: %i accepted, %i refused\n", accepted, refused );
		CHECK( accepted > 0 && refused > 0, "the split sweep went only one way" );
	}

	/* ---- a buffer with no room, and no name ---- */
	{
		char	one[1];
		CHECK( DF3_SplitSkins( "a|b|c|d", one, one, one, 1 ) == 0, "a one-byte split was taken" );
		CHECK( one[0] == 0, "a one-byte split left something behind" );
		CHECK( DF3_SplitSkins( 0, one, one, one, 1 ) == 0, "a null name was split" );
		CHECK( DF3_SkinHasSuffix( 0, "_off" ) == 0, "a null name has a suffix" );
	}

	/* ---- UI-58: CS_CHARSKINS index vs renderer tr.skins[] handle ---- */
	{
		int skinTable[16];
		memset( skinTable, 0, sizeof( skinTable ) );
		/* Shifted mapping: configstring index 6 -> renderer handle 11 (hoth2 winter gear shape). */
		skinTable[1] = 5;
		skinTable[6] = 11;

		/* 1. Entity spawned before R_Init: mCustomSkin = 6, mSkin = 0 -> resolves to handle 11. */
		int resolved = DF3_ResolveGhoul2SkinIndex( 6, 0, skinTable, 16 );
		CHECK( resolved == 11,
			"configstring index 6 should resolve to renderer handle 11, got %i", resolved );

		/* 2. Renderer selects mSkin (11), NEVER mCustomSkin (6), even though 6 < numSkins (16). */
		int chosen = DF3_SelectGhoul2RenderSkin( 6, resolved, 0, 16 );
		CHECK( chosen == 11,
			"renderer chose %i instead of resolved handle 11 (conflated mCustomSkin=6?)", chosen );

		/* 3. Unresolved mCustomSkin (e.g. missing skin) must NOT fall back to mCustomSkin as handle. */
		int unresolved = DF3_ResolveGhoul2SkinIndex( 3, 0, skinTable, 16 );
		CHECK( unresolved == 0, "missing skin slot 3 should stay 0, got %i", unresolved );
		CHECK( DF3_SelectGhoul2RenderSkin( 3, unresolved, 0, 16 ) == 0,
			"renderer must not treat mCustomSkin=3 as tr.skins[3]" );

		/* 4. Explicit disable (-1, e.g. default saber hilt) clears mSkin and blocks entCustomSkin. */
		int disabled = DF3_ResolveGhoul2SkinIndex( -1, 7, skinTable, 16 );
		CHECK( disabled == 0, "mCustomSkin=-1 should clear mSkin, got %i", disabled );
		CHECK( DF3_SelectGhoul2RenderSkin( -1, 7, 9, 16 ) == 0,
			"mCustomSkin=-1 must disable skinning completely" );

		/* 5. Single-frame grace window: server just set mCustomSkin=7, mSkin=12 before snapshot updates skinTable[7]. */
		int inFlight = DF3_ResolveGhoul2SkinIndex( 7, 12, skinTable, 16 );
		CHECK( inFlight == 12, "in-flight mSkin=12 should survive until skinTable[7] arrives, got %i", inFlight );

		/* 6. vid_restart: skinTable[6] gets a new handle (e.g. 4); old mSkin=11 is replaced. */
		skinTable[6] = 4;
		int afterRestart = DF3_ResolveGhoul2SkinIndex( 6, 11, skinTable, 16 );
		CHECK( afterRestart == 4, "vid_restart should update mSkin from 11 to 4, got %i", afterRestart );

		/* 7. Menu / direct renderer caller: mCustomSkin=0, mSkin=8 -> selects 8 over entCustomSkin. */
		CHECK( DF3_SelectGhoul2RenderSkin( 0, 8, 5, 16 ) == 8,
			"direct mSkin=8 should take priority over entCustomSkin=5" );
		/* Fallback to entCustomSkin when mCustomSkin==0 and mSkin==0. */
		CHECK( DF3_SelectGhoul2RenderSkin( 0, 0, 5, 16 ) == 5,
			"entCustomSkin=5 should apply when mCustomSkin==0 and mSkin==0" );
		/* Out-of-range handles are rejected. */
		CHECK( DF3_SelectGhoul2RenderSkin( 0, 16, 0, 16 ) == 0,
			"out-of-range mSkin must be rejected" );
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
