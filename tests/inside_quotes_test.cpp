/*
The value inside a line's quotes, and the trim that could empty the string and
carry on indexing it.

    if (psLine[0])
    {
        while ( str.c_str()[ strlen(str.c_str()) - 1 ] == ' ' || ... )
            str.erase( strlen(str.c_str()) - 1, 1 );

The bound is checked once, before the loop that erases.

MEASURED, and the measurement is what this file is really about: a value of
nothing but three spaces after the opening quote runs GREEN under
AddressSanitizer, because a string that short lives inside the std::string
object; at forty it is heap-buffer-overflow, READ of size 1 before the region.
The sanitizer that did not fire was making a statement about the length of a
string, not about the code - and stopping at the first run would have been the
wrong conclusion.

So the shipped shape is reproduced here over a heap buffer of exactly the line's
length, where the read before the start is a fault at ANY length, and the new
code is asked the same questions.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "../code/qcommon/df3_inside_quotes.h"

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
THE SHIPPED TRIM, reproduced. It is not run on the input that faults - asan is
not recoverable in this build - but it is run on everything else, and the new
code has to agree with it everywhere it is defined.
*/
static std::string ShippedInsideQuotes( const char *psLine, bool *wouldIndexBelow )
{
	std::string	str;

	*wouldIndexBelow = false;

	while ( *psLine == ' ' || *psLine == '\t' ) psLine++;
	if ( *psLine == '"' ) psLine++;

	str = psLine;

	if ( psLine[0] ) {
		while ( 1 ) {
			if ( str.empty() ) {			/* the read the shipped code does NOT guard */
				*wouldIndexBelow = true;
				return str;
			}
			if ( str[str.size() - 1] != ' ' && str[str.size() - 1] != '\t' ) break;
			str.erase( str.size() - 1, 1 );
		}
		if ( !str.empty() && str[str.size() - 1] == '"' ) {
			str.erase( str.size() - 1, 1 );
		}
	}
	return str;
}

/* Every call over a heap buffer of exactly the line's length. */
static std::string Inside( const char *line )
{
	size_t	n = strlen( line );
	char	*copy = (char *)malloc( n + 1 );
	int		start = -1, length = -1;

	memcpy( copy, line, n + 1 );
	DF3_InsideQuotes( copy, &start, &length );

	CHECK( start >= 0, "a negative start for %s", line );
	CHECK( length >= 0, "a negative length for %s", line );
	CHECK( (size_t)start + (size_t)length <= n, "%s: %i + %i is past %i",
		line, start, length, (int)n );

	std::string out( copy + start, (size_t)length );
	free( copy );
	return out;
}

int main( void )
{
	printf( "inside_quotes_test\n" );

	/* ---- the input that indexes below the string ---- */
	{
		for ( int n = 1; n <= 64; n++ ) {
			std::string	line = "\"" + std::string( n, ' ' );
			bool		below = false;

			ShippedInsideQuotes( line.c_str(), &below );
			CHECK( below, "the shipped trim did not run off the front at %i space(s)", n );
			CHECK( Inside( line.c_str() ) == "", "%i space(s) did not come back empty", n );
		}

		/* tabs, and the two mixed */
		CHECK( Inside( "\"\t\t\t" ) == "", "tabs did not come back empty" );
		CHECK( Inside( "\" \t \t" ) == "", "spaces and tabs did not come back empty" );
		CHECK( Inside( "\"" ) == "", "one quote did not come back empty" );
		CHECK( Inside( "" ) == "", "nothing did not come back empty" );
		CHECK( Inside( "   " ) == "", "three spaces and no quote did not come back empty" );

		/* AND NO LINE AT ALL. The shipped one dereferences it immediately; this
		   is asked about because a .str file that fails to open is a pointer
		   somebody eventually passes here. */
		{
			int start = -1, length = -1;
			DF3_InsideQuotes( 0, &start, &length );
			CHECK( start == 0 && length == 0, "a null line gave %i,%i", start, length );
		}
	}

	/* ---- and everything else has to read exactly as it always did ---- */
	{
		static const char *kLines[] = {
			"\"hello\"",
			"  \"hello\"  ",
			"\"hello",
			"hello\"",
			"hello",
			"\"two words\"",
			"\"trailing   \"",
			"\"x \" ",
			"\"\"",
			"\"a\"",
			"\t\"tabbed\"\t",
			"\"quote \"inside\" it\"",
			"\"   leading kept\"",
			"   ",
			"\"",
			"",
			"\"\t\"",
		};

		for ( unsigned i = 0; i < sizeof( kLines ) / sizeof( kLines[0] ); i++ ) {
			bool		below = false;
			std::string	want = ShippedInsideQuotes( kLines[i], &below );

			if ( below ) continue;			/* the shipped one has no answer here */
			CHECK( Inside( kLines[i] ) == want,
				"[%s] came back as [%s], the shipped trim says [%s]",
				kLines[i], Inside( kLines[i] ).c_str(), want.c_str() );
		}
	}

	/* ---- and on a hundred thousand generated lines ---- */
	{
		static const char *kAlpha[] = { " ", "\t", "\"", "a", "b", "" };
		unsigned	rng = 0x9e3779b9u;
		int			agreed = 0, undefined = 0;

		for ( int n = 0; n < 100000; n++ ) {
			std::string	line;
			int			len = (int)( ( rng = rng * 1664525u + 1013904223u ) % 9 );

			for ( int k = 0; k < len; k++ ) {
				rng = rng * 1664525u + 1013904223u;
				line += kAlpha[ rng % 6 ];
			}

			bool		below = false;
			std::string	want = ShippedInsideQuotes( line.c_str(), &below );
			std::string	got = Inside( line.c_str() );

			if ( below ) {
				undefined++;
				CHECK( got == "", "[%s] runs off the front and did not come back empty", line.c_str() );
			} else {
				agreed++;
				CHECK( got == want, "[%s]: [%s] against the shipped [%s]",
					line.c_str(), got.c_str(), want.c_str() );
			}
		}
		printf( "  %i line(s) agreed with the shipped trim, %i where it has no answer\n",
			agreed, undefined );
		CHECK( agreed > 0 && undefined > 0, "the sweep found only one kind of line" );
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
