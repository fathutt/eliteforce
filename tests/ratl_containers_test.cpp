// RATL's never-instantiated members, and the four of them that do not compile.
//
// Every container in code/ratl is a template, and a member of a class template
// is not compiled until somebody instantiates it. Ten members in list_vs and
// map_vs have never been instantiated in twenty years, so ten members have
// never been compiled - and four of them cannot be:
//
//     list_vs.h  insert(), insert_after(), push_front(), push_back()
//                all four "return mPool[mNew];" where the local is nNew
//     map_vs.h   previous() reads kAt where it means nAt and passes nAt
//                where it means kAt - it is the mirror of next(), which is
//                four lines above it and correct
//
// This file exists to instantiate them. A build cannot prove a fix to a
// template nobody names, so the fix needed a namer first; that is the whole
// argument for the file, and it is why it asserts so little. The compiler is
// the assertion for half of it.
//
// RATL needs two string functions and nothing else from the engine, so they
// are provided here rather than dragging q_shared.h and its world in.

#include <cstdio>
#include <cstring>
#include <cstdlib>

static int  Q_stricmp( const char *a, const char *b ) { return strcasecmp( a, b ); }
static void Q_strncpyz( char *dest, const char *src, int destsize )
{
	if ( destsize < 1 ) { return; }
	strncpy( dest, src, (size_t)destsize - 1 );
	dest[destsize - 1] = '\0';
}

#include "../code/ratl/list_vs.h"
#include "../code/ratl/map_vs.h"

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

	// ---- list_vs: the four members that returned the wrong variable --------
	{
		ratl::list_vs<int, 8> l;

		int &a = l.push_back();
		a = 11;
		int &b = l.push_front();
		b = 22;

		check( l.size() == 2, "list size after push_back + push_front" );
		check( *l.begin() == 22, "push_front put its element at the front" );

		// The reference each of these hands back has to name the element that
		// was just linked in, which is the thing "return mPool[mNew]" got
		// wrong by naming a variable that does not exist.
		ratl::list_vs<int, 8>::iterator it = l.begin();
		int &c = l.insert( it );
		c = 33;
		check( l.size() == 3, "list size after insert" );
		check( *l.begin() == 33, "insert(begin) put its element at the front" );

		ratl::list_vs<int, 8>::iterator it2 = l.begin();
		int &d = l.insert_after( it2 );
		d = 44;
		check( l.size() == 4, "list size after insert_after" );

		int seen = 0;
		for ( ratl::list_vs<int, 8>::iterator i = l.begin(); i != l.end(); ++i )
		{
			seen++;
		}
		check( seen == 4, "walking the list visits every element once" );
	}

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
