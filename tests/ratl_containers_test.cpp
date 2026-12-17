// RATL's never-instantiated members, and the ones that did not compile.

#include <cstdio>
#include <cstring>
#include <cstdlib>

#ifdef _MSC_VER
static int  Q_stricmp( const char *a, const char *b ) { return _stricmp( a, b ); }
#else
#include <strings.h>
static int  Q_stricmp( const char *a, const char *b ) { return strcasecmp( a, b ); }
#endif
static void Q_strncpyz( char *dest, const char *src, int destsize )
{
	if ( destsize < 1 ) { return; }
	int i = 0;
	for ( ; i < destsize - 1 && src[i]; ++i ) { dest[i] = src[i]; }
	dest[i] = '\0';
}

#include "../src/core/ratl/map_vs.h"

static int failures = 0;

static void check( bool ok, const char *what )
{
	if ( !ok ) { printf( "FAIL: %s\n", what ); failures++; }
}

int main( void )
{
	// Unbuffered: an assert inside the library aborts the process, and a
	// buffered stdout loses every FAIL printed before it - which is exactly
	// the output that says how far the run got.
	setvbuf( stdout, NULL, _IONBF, 0 );

	// ---- map_vs: previous(), reached through operator-- --------------------
	{
		ratl::set_vs<int, 16> s;
		s.insert( 10 );
		s.insert( 20 );
		s.insert( 30 );
		check( s.size() == 3, "set size" );

		// Forward first, so a failure here is not blamed on the backward walk.
		int forward[3] = { 0, 0, 0 };
		int n = 0;
		for ( ratl::set_vs<int, 16>::iterator i = s.begin(); i != s.end() && n < 3; ++i )
		{
			forward[n++] = *i;
		}
		check( n == 3, "forward walk sees three" );
		check( forward[0] == 10 && forward[1] == 20 && forward[2] == 30,
			"forward walk is in order" );

		// And backward, which is what previous() is for. This is the member
		// that did not compile.
		ratl::set_vs<int, 16>::iterator last = s.begin();
		++last; ++last;
		check( *last == 30, "third element reached by ++" );
		--last;
		check( *last == 20, "operator-- steps back to the second" );
		--last;
		check( *last == 10, "operator-- steps back to the first" );
	}

	if ( failures )
	{
		printf( "ratl_containers_test: %d failure(s)\n", failures );
		return 1;
	}
	printf( "ratl_containers_test: ok\n" );
	return 0;
}
