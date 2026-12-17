// RATL-06: a grid whose row step used the wrong dimension, and a bounds
// truncation that was computed and thrown away.
//
// Both defects sit in members of grid2_vs that nothing has ever called, so
// nothing has ever compiled them - the same shape as RATL-04. This file calls
// them.
//
//   offsetRows(n) stepped mLoc by YSIZE_MAX*n while the layout is
//   x + y*XSIZE_MAX. rawGet says so, and is_first_column and get_position
//   three lines away both divide by XSIZE_MAX. On a square grid the two agree,
//   which is how a disagreement survives.
//
//   rangeBegin(range, float, float) copied the coordinates into a local array
//   BEFORE calling truncate_position_to_bounds on them, then indexed from the
//   copy. A position outside the grid produced an index outside the grid.
//
// The grid here is deliberately NOT square - 8 by 5 - because a square one
// cannot tell the two dimensions apart, and that is exactly the reason the row
// step was able to be wrong for twenty years.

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

#include "../src/core/ratl/grid_vs.h"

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

	ratl::grid2_vs<int, 8, 5>	grid;

	// Fill every cell with a number that says where it is.
	for ( int y = 0; y < 5; y++ )
	{
		for ( int x = 0; x < 8; x++ )
		{
			grid.get( x, y ) = y * 100 + x;
		}
	}
	check( grid.get( 3, 2 ) == 203, "the grid stores what it was given" );

	// A row step has to land on the same column one row down. With YSIZE_MAX
	// as the stride this lands five elements along instead of eight, which on
	// this grid is the wrong row AND the wrong column.
	ratl::grid2_vs<int, 8, 5>::iterator it = grid.begin( 3, 1 );
	check( *it == 103, "the iterator starts where it was asked to" );

	it.offsetRows( 1 );
	check( *it == 203, "one row down is the same column, one row on" );

	it.offsetRows( -1 );
	check( *it == 103, "and back again" );

	it.offsetCols( 2 );
	check( *it == 105, "a column step moves one element" );

	// The range iterator from a real position. The grid learns its world box
	// from the points it is shown, which is how graph_vs builds one.
	grid.expand_bounds( 0.0f, 0.0f );
	grid.expand_bounds( 80.0f, 50.0f );

	// Well outside on both axes. Before the repair the truncation was
	// discarded and the index came from the raw coordinate, so this asked for
	// a cell that does not exist.
	ratl::grid2_vs<int, 8, 5>::riterator r = grid.rangeBegin( 1, 500.0f, 500.0f );
	int visited = 0;
	for ( ; !r.at_end(); r++ )
	{
		(void)(*r);
		visited++;
		if ( visited > 64 ) { break; }		// a runaway is a failure too
	}
	check( visited > 0 && visited <= 9, "a position outside the grid clamps into it" );

	// And far outside the other way.
	r = grid.rangeBegin( 1, -500.0f, -500.0f );
	visited = 0;
	for ( ; !r.at_end(); r++ )
	{
		(void)(*r);
		visited++;
		if ( visited > 64 ) { break; }
	}
	check( visited > 0 && visited <= 9, "and so does one outside the other way" );

	// BEN-107: degenerate 1D bounds (all points share X=0, as in a straight
	// waypoint chain) leave mScale[0] == 0.0f. Lookups, cell coords and ranged
	// iteration must not divide by zero or assert out.
	{
		ratl::grid2_vs<int, 8, 5> line;
		for ( int y = 0; y < 5; y++ )
		{
			for ( int x = 0; x < 8; x++ )
			{
				line.get( x, y ) = y * 100 + x;
			}
		}
		line.expand_bounds( 0.0f, -150.0f );
		line.expand_bounds( 0.0f,  200.0f );

		int gx = -1, gy = -1;
		line.get_cell_coords( 0.0f, -150.0f, gx, gy );
		check( gx == 0 && gy == 0, "1D grid start maps to cell (0,0)" );
		line.get_cell_coords( 0.0f, 200.0f, gx, gy );
		check( gx == 0 && gy >= 0 && gy < 5, "1D grid end stays inside bounds" );
		check( line.get( 0.0f, 0.0f ) >= 0, "1D grid get(float,float) succeeds" );

		ratl::grid2_vs<int, 8, 5>::iterator lit = line.begin( 0.0f, 0.0f );
		check( *lit >= 0, "1D grid begin(float,float) succeeds" );

		ratl::grid2_vs<int, 8, 5>::riterator lr = line.rangeBegin( 1, 0.0f, 0.0f );
		int lvis = 0;
		for ( ; !lr.at_end(); lr++ )
		{
			(void)(*lr);
			lvis++;
			if ( lvis > 64 ) { break; }
		}
		check( lvis > 0 && lvis <= 9, "1D grid rangeBegin stays in bounds" );
	}

	if ( failures )
	{
		printf( "grid_bounds_test: %d failure(s)\n", failures );
		return 1;
	}
	printf( "grid_bounds_test: ok\n" );
	return 0;
}
