// RATL-10: a pool slot lost for good, once per duplicate insert.
//
// set_base::insert calls alloc_key, which TAKES A POOL SLOT, and then
// insert_alloced_key -> insert_internal. On an exact match insert_internal
// returns without linking anything, so the slot stayed marked used, absent
// from the tree, counted by size(), and reclaimable by nothing short of
// clear(). A container that is inserted into repeatedly with keys it already
// holds fills up and then fails to allocate, while a walk of it sees only the
// handful of elements it really has.
//
// BUILT WITH NDEBUG ON PURPOSE, and that is not a way of dodging a check.
// 13d1c40 made the duplicate-key assert live for the first time, so in a
// Debug build a duplicate insert now stops the process before this path is
// ever reached. The assert is a development signal; the leak is what happens
// in the build people run, where NDEBUG removes the assert and the insert
// proceeds. This test measures that build.
//
// SEEN RED against the header as it was: size grows from 2 to 7 across five
// duplicate inserts of one key, while the walk still sees 2.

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

#include "../src/core/ratl/map_vs.h"

static int failures = 0;

static void check( bool ok, const char *what )
{
	if ( !ok ) { printf( "FAIL: %s\n", what ); failures++; }
}

static int walk( ratl::set_vs<int, 16> &s )
{
	int n = 0;
	for ( ratl::set_vs<int, 16>::iterator i = s.begin(); i != s.end(); ++i )
	{
		n++;
		if ( n > 64 ) { break; }		// a runaway is a failure too
	}
	return n;
}

int main( void )
{
	// Unbuffered: an assert inside the library aborts the process, and a
	// buffered stdout loses every FAIL printed before it - which is exactly
	// the output that says how far the run got.
	setvbuf( stdout, NULL, _IONBF, 0 );

	ratl::set_vs<int, 16>	s;

	s.insert( 10 );
	s.insert( 20 );
	check( s.size() == 2, "two distinct keys are two elements" );
	check( walk( s ) == 2, "and the walk agrees" );

	// Five more of a key the set already holds. Capacity is 16, so the old
	// behaviour spends five of it on nothing.
	for ( int i = 0; i < 5; i++ )
	{
		s.insert( 10 );
	}

	check( s.size() == 2, "a duplicate insert costs no slot" );
	check( walk( s ) == 2, "and changes nothing about the contents" );

	// The set still works afterwards: the freed slots are usable again.
	for ( int i = 0; i < 14; i++ )
	{
		s.insert( 100 + i );
	}
	check( s.size() == 16, "the pool is full of real elements, not ghosts" );
	check( walk( s ) == 16, "and every one of them is in the tree" );

	if ( failures )
	{
		printf( "map_duplicate_slot_test: %d failure(s)\n", failures );
		return 1;
	}
	printf( "map_duplicate_slot_test: ok\n" );
	return 0;
}
