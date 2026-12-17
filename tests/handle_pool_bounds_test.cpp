// RATL-03: the mask that is wider than the array it indexes.
//
// ratl::handle_pool_base packs an index and a salt into one int. The
// constructor builds the index mask by rounding CAPACITY-1 UP to a power of
// two minus one:
//
//     int value = CAPACITY-1;
//     while (value) { value >>= 1; mMASK_HANDLE_TO_INDEX = (mask<<1)|1; ... }
//
// while the table it indexes is declared mHandles[CAPACITY]. The two agree
// only when CAPACITY is a power of two, and neither pool in this engine is:
// MAX_OPEN_FILES is 20 and the mask is 31, MAX_TROOPS is 100 and the mask is
// 127. So is_used() on a handle that did not come from the pool read
// mHandles up to twenty-seven ints past its end.
//
// Reachable by any handle from outside: a stale one, one from another pool of
// a different size, or a plain integer. This test hands it exactly those and
// is built under the address sanitiser, which is what turns a read past the
// end into a failure rather than into an answer.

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

#include "../src/core/ratl/handle_pool_vs.h"

// HandleSaltValue is declared extern in ratl_common.h and defined in
// src/core/ratl/ratl.cpp, which drags in the whole engine. The test supplies its
// own, the same way it supplies the two string functions above, and starts it
// where ratl.cpp does.
namespace ratl { int HandleSaltValue = 1027; }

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

	// 100, the Hazard Trooper pool's capacity, and not a power of two: the
	// mask is 127 and the table has 100 entries.
	ratl::handle_pool_vs<int, 100> pool;

	const int h = pool.alloc();
	pool[h] = 7;
	check( pool.is_used( h ), "a handle from this pool is in use" );
	check( pool[h] == 7, "and reads back what was written" );

	// Every masked index from CAPACITY to the mask is outside the table. Each
	// of these used to read mHandles past its end; none of them is a handle
	// this pool ever issued.
	for ( int index = 100; index <= 127; index++ )
	{
		check( !pool.is_used( index ), "an index past the end is not in use" );
	}

	// A handle from a pool of a different size, which is the ordinary way one
	// of these arrives from outside.
	ratl::handle_pool_vs<int, 256> other;
	const int foreign = other.alloc();
	other[foreign] = 9;
	(void)pool.is_used( foreign );		// must not read out of bounds

	// AND FROM A POOL OF THE SAME SIZE, which is the harder case and the
	// second half of RATL-03. The salt is what separates them, and it used to
	// exist only under _DEBUG - so in the build people run, two pools of one
	// capacity handed out byte-identical handles and each took the other's for
	// its own.
	ratl::handle_pool_vs<int, 100> twin;
	const int twinHandle = twin.alloc();
	twin[twinHandle] = 11;
	check( twin.is_used( twinHandle ), "the twin pool knows its own handle" );
	check( !pool.is_used( twinHandle ),
		"and a handle from a pool of the SAME size is not ours" );
	check( !twin.is_used( h ), "nor is ours theirs" );

	// And the degenerate ones.
	(void)pool.is_used( 0 );
	(void)pool.is_used( -1 );
	(void)pool.is_used( 0x7fffffff );

	pool.free( h );
	check( !pool.is_used( h ), "a freed handle is stale" );

	if ( failures )
	{
		printf( "handle_pool_bounds_test: %d failure(s)\n", failures );
		return 1;
	}
	printf( "handle_pool_bounds_test: ok\n" );
	return 0;
}
