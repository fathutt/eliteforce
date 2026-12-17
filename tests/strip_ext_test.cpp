/*
"Chop the extension" - four places in the two games, and it wrote off both ends
of the buffer.

    len = strlen( ent->model ) - 4;
    strncpy( damageModel, ent->model, len );
    damageModel[len] = 0;

MEASURED UNDER AddressSanitizer on buffers of exactly MAX_QPATH, with the
shipped forms reproduced below rather than described:

    model ""              4 bytes BEFORE a 64-byte region, at damageModel[-4]
    model "a"             3 bytes before
    a 199-character name  131 bytes AFTER it
    the Outcast form      negative-size-param: (size=-4) inside strncpy

The assert beside one of the four is not a guard: NDEBUG is defined in every
configuration but Debug, so it is not compiled into anything anybody plays.

THE SHIPPED FORMS ARE NOT RUN HERE ON THE INPUTS THAT FAULT. Running them would
end the test at the first one - asan is not recoverable in this build, which is
the point of -fno-sanitize-recover. They are reproduced so that the arithmetic
is on the page, and the cases that fault are asserted about the NEW code, in
heap buffers of exactly MAX_QPATH, where a write one byte either side is a
fault.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "../src/core/strip_ext.h"

#define MAX_QPATH 256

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

/*
THE SHIPPED ARITHMETIC, so that what it computes is visible rather than
asserted about. It is not executed - it says what index the store would land
on, which is the whole finding.
*/
static int ShippedChopIndex( const char *model )
{
	return (int)strlen( model ) - 4;		/* damageModel[ this ] = 0 */
}

/*
Every call in this file goes through a heap buffer of EXACTLY MAX_QPATH, so
that asan is the judge of "did it stay inside" rather than this file.
*/
static int Strip( const char *src, std::string *out )
{
	char	*dst = (char *)malloc( MAX_QPATH );
	int		r;

	memset( dst, 0x7f, MAX_QPATH );
	r = DF3_StripExtension( src, dst, MAX_QPATH );
	/* the answer has to be a string whatever the verdict was */
	CHECK( memchr( dst, 0, MAX_QPATH ) != 0, "the buffer was left unterminated" );
	if ( out ) *out = dst;
	free( dst );
	return r;
}

int main( void )
{
	printf( "strip_ext_test\n" );

	/* ---- the four measured inputs ---- */
	{
		std::string	out;

		CHECK( ShippedChopIndex( "" ) == -4, "the empty model does not index -4" );
		CHECK( Strip( "", &out ) == 0, "the empty model was accepted" );
		CHECK( out == "", "the empty model left %s behind", out.c_str() );
		CHECK( Strip( ".md3", &out ) == 0, "a name that is only an extension was accepted" );

		CHECK( ShippedChopIndex( "a" ) == -3, "\"a\" does not index -3" );
		CHECK( Strip( "a", &out ) == 1, "\"a\" was refused" );
		CHECK( out == "a", "\"a\" came back as %s", out.c_str() );

		std::string	longName( 299, 'm' );
		longName += ".dfo";
		CHECK( ShippedChopIndex( longName.c_str() ) == 299,
			"the long name does not index 299, which is 43 past a 256-byte buffer" );
		CHECK( ShippedChopIndex( longName.c_str() ) - MAX_QPATH == 43,
			"the long name is not 43 past the end" );
		CHECK( Strip( longName.c_str(), &out ) == 0, "a 303-character name was accepted" );
		CHECK( out == "", "the long name left %s behind", out.c_str() );
	}

	/* ---- what has to keep working, which is every model in every map ---- */
	{
		static const struct { const char *in, *out; } kReal[] = {
			{ "models/map_objects/imp_detention/door.md3", "models/map_objects/imp_detention/door" },
			{ "models/chunks/rock/rock1.md3", "models/chunks/rock/rock1" },
			{ "a.md3", "a" },
			{ "models/x.MD3", "models/x" },
		};

		for ( unsigned i = 0; i < sizeof( kReal ) / sizeof( kReal[0] ); i++ ) {
			std::string out;
			CHECK( Strip( kReal[i].in, &out ) == 1, "%s was refused", kReal[i].in );
			CHECK( out == kReal[i].out, "%s came back as %s, wanted %s",
				kReal[i].in, out.c_str(), kReal[i].out );
		}
	}

	/* ---- a name with no extension keeps all of itself ----

	This is the one behaviour that changes. The shipped code cut four real
	characters off such a name and made "models/" out of "models/foo", then
	pasted "_d1.md3" onto it and asked the filesystem for a model nobody has.
	*/
	{
		std::string	out;
		CHECK( Strip( "models/foo", &out ) == 1, "a name with no extension was refused" );
		CHECK( out == "models/foo", "a name with no extension came back as %s", out.c_str() );
		CHECK( Strip( "abc", &out ) == 1, "a three-character name was refused" );
		CHECK( out == "abc", "\"abc\" came back as %s", out.c_str() );
	}

	/* ---- every length from nothing to well past the buffer ---- */
	{
		int	accepted = 0, refused = 0;

		for ( int n = 0; n <= 300; n++ ) {
			std::string	name( n, 'x' );
			std::string	out;
			int			r = Strip( name.c_str(), &out );

			if ( r ) {
				accepted++;
				CHECK( (int)out.size() < MAX_QPATH, "a name of %i survived as %i characters",
					n, (int)out.size() );
				CHECK( out == name, "a name of %i with no extension was cut", n );
				CHECK( n > 0, "a name of no length was accepted" );
			} else {
				refused++;
				CHECK( out == "", "a refusal at %i left something behind", n );
			}

			/* and with an extension on the end */
			std::string	withExt = name + ".md3";
			r = Strip( withExt.c_str(), &out );
			if ( r ) {
				CHECK( out == name, "a name of %i lost more than its extension", n );
				CHECK( (int)out.size() < MAX_QPATH, "a stripped name of %i does not fit", n );
			} else {
				CHECK( n + 1 > MAX_QPATH || n == 0, "a name of %i that fits was refused", n );
				CHECK( out == "", "a refusal at %i left something behind", n );
			}
		}
		printf( "  lengths: %i accepted, %i refused\n", accepted, refused );
		CHECK( accepted > 0 && refused > 0, "the length sweep went only one way" );
		CHECK( accepted == MAX_QPATH - 1, "%i lengths fit a %i-byte buffer", accepted, MAX_QPATH );

		/* FMT-20: realistic >80-char asset path survives MAX_QPATH=256 intact */
		std::string longOut;
		const char *longPath = "model/coruscant/senate_office/balcony/architecture/marble_pillar_ornate_highres_01.dfo";
		CHECK( strlen( longPath ) > 80, "test path exceeds old 64-byte MAX_QPATH" );
		CHECK( Strip( longPath, &longOut ) == 1, "long asset path accepted with MAX_QPATH=256" );
		CHECK( longOut == "model/coruscant/senate_office/balcony/architecture/marble_pillar_ornate_highres_01",
			"long asset path stripped cleanly without truncation" );
	}

	/* ---- a buffer with no room at all, and a name that is not there ---- */
	{
		char	one[1];
		CHECK( DF3_StripExtension( "x.md3", one, 1 ) == 0, "a one-byte buffer took a name" );
		CHECK( one[0] == 0, "a one-byte buffer was left unterminated" );
		/* A BUFFER OF NO SIZE, AT THE END OF A REAL ONE. Passing a stack array
		   and a size of nought proves nothing: dst[0] is still inside the
		   array, so a version that writes the terminator anyway comes back
		   green. Pointing one past the end of a heap allocation is what makes
		   that write a fault. */
		{
			char *four = (char *)malloc( 4 );
			memset( four, 'a', 4 );
			CHECK( DF3_StripExtension( "x.md3", four + 4, 0 ) == 0,
				"a buffer of no size was accepted" );
			free( four );
		}
		CHECK( DF3_StripExtension( 0, one, 1 ) == 0, "a null name was accepted" );
		CHECK( one[0] == 0, "a null name left something behind" );
		CHECK( DF3_StripExtension( "x.md3", 0, 64 ) == 0, "a null buffer was accepted" );
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
