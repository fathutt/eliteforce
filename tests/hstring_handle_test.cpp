// RATL-01: a string that lands in hash slot zero used to be silently empty.

#include <cstdio>
#include <cstring>

#ifdef _MSC_VER
static int  Q_stricmp( const char *a, const char *b ) { return _stricmp( a, b ); }
#else
#include <strings.h>
static int  Q_stricmp( const char *a, const char *b ) { return strcasecmp( a, b ); }
#endif
static void Q_strncpyz( char *d, const char *s, int n )
{
	if ( n < 1 ) { return; }
	int i = 0;
	for ( ; i < n - 1 && s[i]; ++i ) { d[i] = s[i]; }
	d[i] = '\0';
}

#include "../src/core/ratl/hash_pool_vs.h"

// The parameters rufl/hstring.cpp actually instantiates.
typedef ratl::hash_pool<200000, 16384> TStrPool;
static TStrPool pool;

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

	// A handle of zero is reserved for "no string" and must never be handed
	// out. Walk aaa..zzz - the defect was measured over exactly this space -
	// and look for the one that lands in slot zero.
	char		buf[8];
	char		slot_zero[8];
	bool		found = false;

	for ( int a = 'a'; a <= 'z' && !found; a++ )
	for ( int b = 'a'; b <= 'z' && !found; b++ )
	for ( int c = 'a'; c <= 'z' && !found; c++ )
	{
		buf[0] = (char)a; buf[1] = (char)b; buf[2] = (char)c; buf[3] = '\0';

		const int handle = pool.get_handle( buf, (int)strlen( buf ) + 1 );

		// The claim, for every string and not only the interesting one.
		if ( handle == 0 )
		{
			printf( "FAIL: \"%s\" was given handle 0, which means 'no string'\n", buf );
			failures++;
			found = true;
			Q_strncpyz( slot_zero, buf, (int)sizeof( slot_zero ) );
			break;
		}

		// handle 1 is slot 0 under one-based handles: the string the old code
		// would have answered 0 for.
		if ( handle == 1 && !found )
		{
			found = true;
			Q_strncpyz( slot_zero, buf, (int)sizeof( slot_zero ) );
		}
	}

	check( found, "a three-letter string lands in hash slot zero" );

	if ( found && !failures )
	{
		printf( "slot-zero string is \"%s\"\n", slot_zero );

		const int handle = pool.get_handle( slot_zero, (int)strlen( slot_zero ) + 1 );
		check( handle != 0, "its handle is not the one that means 'no string'" );
		check( strcmp( (const char *)pool[handle], slot_zero ) == 0,
			"and it reads back as itself" );

		// Asking twice gives the same handle - the pool finds the existing
		// copy rather than storing a second one.
		const int again = pool.get_handle( slot_zero, (int)strlen( slot_zero ) + 1 );
		check( again == handle, "asking twice gives the same handle" );

		// And a different string does not collide into it.
		const int other = pool.get_handle( "zzzz", 5 );
		check( other != handle, "a different string gets a different handle" );
		check( strcmp( (const char *)pool[other], "zzzz" ) == 0,
			"and reads back as itself too" );
	}

	if ( failures )
	{
		printf( "hstring_handle_test: %d failure(s)\n", failures );
		return 1;
	}
	printf( "hstring_handle_test: ok\n" );
	return 0;
}
