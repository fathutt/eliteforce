/*
The ext_data concatenation - the twenty lines that six loaders in this tree each
carry their own copy of, and that measurably do not agree.

WHAT THIS FILE IS ACTUALLY ABOUT is an ORDERING, not a missing bound. The bound
was there:

    gi.FS_Read( tempReadBuffer, len, f );        <-- read the file
    tempReadBuffer[len] = 0;
    ...
    if ( totallen + len >= MAX_VEH_WEAPON_DATA_SIZE ) Com_Error( ... );

len comes back from FS_FOpenFile before a byte is read, and it was asked about
after. Measured under asan+ubsan on the shipped loop copied out verbatim, one
.vwp of n bytes read into a gi.Malloc( 0x40000 ) scratch buffer:

    n = 262143   survives                             the control
    n = 262144   one byte past the end, at tempReadBuffer[len] = 0
    n = 262145   past the end INSIDE THE READ - the file, not the terminator
    n = 1048576  the same, a megabyte past

So the claim with the force in it here is not "the buffer does not overflow". It
is the one a bound alone does not give you:

    NO FILE IS EVER READ BEFORE IT IS KNOWN TO FIT

and it is checked by running the loader's shape against a scratch buffer of
exactly the right size, for every file length either side of it, with asan as the
judge rather than this file.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "../code/qcommon/df3_ext_data.h"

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

// THE INVARIANT, asserted after every single call in this file. used must never
// reach size, because buf[used] is the terminator - the shipped loaders wrote
// that terminator at buf[len] with len allowed to equal the buffer's size.
static void Inv( const df3ExtData_t *d, const char *where )
{
	checks++;
	if ( d->used < 0 || d->used >= d->size || d->buf[d->used] != '\0' ) {
		failures++;
		printf( "FAIL invariant at %s: used %d size %d\n", where, d->used, d->size );
		exit( 1 );
	}
}

/*
The rule the copies carry, written out independently of the header so that
"the header does what the copies did" is a comparison rather than a restatement.
Returns the document the shipped loaders would have produced for these files, on
the paths where they did not die.
*/
static std::string Model( const std::vector<std::string> &files )
{
	std::string out;
	for ( size_t i = 0; i < files.size(); i++ ) {
		if ( files[i].empty() ) {
			continue;	// an empty file contributes nothing, separator included
		}
		if ( !out.empty() && out[out.size() - 1] == '}' ) {
			out += ' ';
		}
		out += files[i];
	}
	return out;
}

/*
A buffer allocated to EXACTLY size bytes, so that a write at buf[size] is off the
end of the allocation and asan is the judge. A std::vector or a static array
would have slack and the off-by-one would land inside it, unseen - which is
precisely how tempReadBuffer[len] = 0 survived twenty-three years.
*/
struct Exact {
	char	*buf;
	int	size;

	Exact( int n ) : size( n ) { buf = (char *)malloc( (size_t)( n > 0 ? n : 1 ) ); }
	~Exact() { free( buf ); }
};

/* ------------------------------------------------------------------------- */
/*
The loader's shape, with the fix in it: ask how much room there is, refuse the
file if it does not fit, and only then read it. The scratch buffer is allocated
to exactly the parms buffer's size, as gi.Malloc does in both vehicle loaders.
*/
struct LoadResult {
	std::string	doc;
	int		refused;
	int		taken;

	LoadResult() : refused( 0 ), taken( 0 ) {}
};

static LoadResult LoadLoop( int parmsSize, const std::vector<std::string> &files, bool fatalOnOverflow )
{
	Exact		parms( parmsSize );
	Exact		scratch( parmsSize );	// gi.Malloc( MAX_..._DATA_SIZE )
	df3ExtData_t	d;
	LoadResult	out;

	DF3_ExtDataInit( &d, parms.buf, parms.size );
	Inv( &d, "init" );

	for ( size_t i = 0; i < files.size(); i++ ) {
		int len = (int)files[i].size();

		// THE WHOLE FIX. The length is known before a byte is read, so it
		// is asked about before a byte is read. The shipped order read
		// first and asked second.
		if ( len > DF3_ExtDataRoom( &d ) ) {
			out.refused++;
			if ( fatalOnOverflow ) {
				break;	// Com_Error( ERR_DROP, "... are too large" )
			}
			continue;
		}

		// Only now is it safe to touch the scratch buffer at all, and this
		// is the read the shipped code did unconditionally. asan is the
		// judge that len and len+1 are both inside it.
		memcpy( scratch.buf, files[i].data(), (size_t)len );
		if ( len < scratch.size ) {
			scratch.buf[len] = '\0';
		}

		int ok = DF3_ExtDataAppend( &d, scratch.buf, len );
		Inv( &d, "append" );

		CHECK( ok, "a file that fitted was refused: %d bytes", len );
		out.taken++;
	}

	out.doc.assign( d.buf, (size_t)d.used );
	return out;
}

int main( void )
{
	// -------------------------------------------------------------------
	// 1. The document, spelled out by hand. If this is wrong every other
	//    claim goes with it.
	{
		Exact e( 256 );
		df3ExtData_t d;

		DF3_ExtDataInit( &d, e.buf, e.size );
		Inv( &d, "1" );
		CHECK( d.used == 0 && d.buf[0] == '\0', "an empty document is empty and terminated" );

		CHECK( DF3_ExtDataAppend( &d, "alpha {a}", 9 ), "first file" );
		Inv( &d, "1a" );
		CHECK( DF3_ExtDataAppend( &d, "beta {b}", 8 ), "second file" );
		Inv( &d, "1b" );

		// THE SEPARATOR. Without it "}beta" is one token and the second
		// file's first definition is lost.
		CHECK( std::string( d.buf ) == "alpha {a} beta {b}",
			"got \"%s\"", d.buf );
	}

	// -------------------------------------------------------------------
	// 2. The separator goes in when the previous byte is '}' AND NOT
	//    OTHERWISE. A space between every pair would also pass claim 1.
	{
		struct { const char *a; const char *b; const char *want; } cases[] = {
			{ "x}",  "y",  "x} y" },
			{ "x",   "y",  "xy" },
			{ "x ",  "y",  "x y" },
			{ "x\n", "y",  "x\ny" },
			{ "}",   "}",  "} }" },
			{ "",    "y",  "y" },
			// AN EMPTY FILE CONTRIBUTES NOTHING, separator included. The
			// shipped loaders left a space here on the strength of the '}'
			// before it and then advanced by zero.
			{ "x}",  "",   "x}" },
		};

		for ( size_t i = 0; i < sizeof( cases ) / sizeof( cases[0] ); i++ ) {
			Exact e( 64 );
			df3ExtData_t d;

			DF3_ExtDataInit( &d, e.buf, e.size );
			DF3_ExtDataAppend( &d, cases[i].a, (int)strlen( cases[i].a ) );
			Inv( &d, "2a" );
			DF3_ExtDataAppend( &d, cases[i].b, (int)strlen( cases[i].b ) );
			Inv( &d, "2b" );

			CHECK( std::string( d.buf ) == cases[i].want,
				"\"%s\" + \"%s\": want \"%s\" got \"%s\"",
				cases[i].a, cases[i].b, cases[i].want, d.buf );
		}
	}

	// -------------------------------------------------------------------
	// 3. ROOM IS EXACT, both sides of it. A bound that is one byte generous
	//    is the defect being fixed and a bound that is one byte mean refuses
	//    a file the game has always loaded.
	{
		for ( int size = 2; size <= 40; size++ ) {
			for ( int pre = 0; pre <= 3; pre++ ) {
				Exact e( size );
				df3ExtData_t d;

				DF3_ExtDataInit( &d, e.buf, e.size );
				if ( pre ) {
					std::string head( (size_t)pre - 1, 'h' );
					head += '}';	// so the separator is in play too
					if ( (int)head.size() > DF3_ExtDataRoom( &d ) ) {
						continue;
					}
					DF3_ExtDataAppend( &d, head.data(), (int)head.size() );
					Inv( &d, "3pre" );
				}

				int room = DF3_ExtDataRoom( &d );
				int usedBefore = d.used;
				std::string before( d.buf, (size_t)d.used );

				// ROOM IS ALLOWED TO BE NEGATIVE, and that is the whole
				// reason this loop runs down to a two-byte buffer. A full
				// buffer whose last byte is '}' has room for MINUS ONE
				// bytes: even an empty file does not fit, because its
				// separator has nowhere to go. Clamping that to zero is a
				// defect this test caught in the header ten minutes after
				// it was written - asan, WRITE of size 1 zero bytes after
				// a two-byte region.
				if ( room < 0 ) {
					CHECK( DF3_ExtDataAppend( &d, "", 0 ),
						"size %d pre %d: an empty file is accepted, it just does nothing", size, pre );
					CHECK( !DF3_ExtDataAppend( &d, "x", 1 ),
						"size %d pre %d: room %d, and one byte does not fit", size, pre, room );
					Inv( &d, "3neg" );
					CHECK( d.used == usedBefore, "size %d pre %d: and nothing moved", size, pre );
					continue;
				}

				// One byte too many: refused, AND NOTHING WRITTEN. The
				// shipped code had already put the separator in and
				// advanced totallen before it decided to die.
				{
					std::string big( (size_t)room + 1, 'x' );
					CHECK( !DF3_ExtDataAppend( &d, big.data(), (int)big.size() ),
						"size %d pre %d: room+1 must be refused", size, pre );
					Inv( &d, "3over" );
					CHECK( d.used == usedBefore && std::string( d.buf, (size_t)d.used ) == before,
						"size %d pre %d: a refusal left the buffer changed", size, pre );
				}

				if ( room == 0 ) {
					// Nothing more can go in. The refusal above already
					// proved it; there is no "exactly room" file to try
					// but the empty one, which changes nothing.
					CHECK( DF3_ExtDataAppend( &d, "", 0 ), "size %d pre %d: the empty file", size, pre );
					Inv( &d, "3zero" );
					CHECK( d.used == usedBefore, "size %d pre %d: and nothing moved", size, pre );
					continue;
				}

				// And exactly room fits, terminator included.
				{
					std::string fit( (size_t)room, 'x' );
					CHECK( DF3_ExtDataAppend( &d, fit.data(), (int)fit.size() ),
						"size %d pre %d: exactly room (%d) must fit", size, pre, room );
					Inv( &d, "3fit" );
					CHECK( d.used == d.size - 1,
						"size %d pre %d: a full buffer is used == size-1, got %d",
						size, pre, d.used );
				}
			}
		}
	}

	// -------------------------------------------------------------------
	// 4. THE CLAIM THE SHIPPED LOADERS FAILED. Every file length either side
	//    of the buffer, through the loader's shape, with the scratch buffer
	//    allocated to exactly the size gi.Malloc gives it. A file that does
	//    not fit is refused BEFORE it is read; asan is the judge that no read
	//    ever leaves the scratch buffer.
	//
	//    On the shipped code this range is where the measurements were taken:
	//    at size the terminator went one past, at size+1 the read itself did.
	{
		const int size = 64;

		for ( int len = 0; len <= size + 8; len++ ) {
			std::vector<std::string> files;
			files.push_back( std::string( (size_t)len, 'v' ) );

			LoadResult r = LoadLoop( size, files, true );

			if ( len <= size - 1 ) {
				CHECK( r.taken == 1 && (int)r.doc.size() == len,
					"len %d of %d must be taken whole", len, size );
			} else {
				CHECK( r.taken == 0 && r.refused == 1,
					"len %d of %d must be refused before it is read", len, size );
			}
		}
	}

	// -------------------------------------------------------------------
	// 5. Many files, and the document must equal the model - the rule written
	//    out separately at the top of this file. This is the claim that a
	//    refusal cannot make true by refusing everything, because the model
	//    is computed from the files that were taken.
	{
		unsigned int seed = 20260831u;
		int documents = 0;

		for ( int trial = 0; trial < 20000; trial++ ) {
			std::vector<std::string> files;
			std::vector<std::string> taken;
			int size;

			seed = seed * 1103515245u + 12345u;
			size = 8 + (int)( ( seed >> 16 ) % 120 );

			seed = seed * 1103515245u + 12345u;
			int n = 1 + (int)( ( seed >> 16 ) % 6 );

			for ( int i = 0; i < n; i++ ) {
				seed = seed * 1103515245u + 12345u;
				int len = (int)( ( seed >> 16 ) % 40 );
				std::string f( (size_t)len, 'a' + ( i % 26 ) );

				// End some of them on '}', which is the only byte the
				// separator rule looks at.
				seed = seed * 1103515245u + 12345u;
				if ( len && ( ( seed >> 16 ) & 1 ) ) {
					f[f.size() - 1] = '}';
				}
				files.push_back( f );
			}

			// The model has to make the same refusals to be comparable, so
			// it is built by the same rule rather than assumed: take a file
			// if the document it would make still fits.
			{
				std::string doc;
				for ( size_t i = 0; i < files.size(); i++ ) {
					if ( files[i].empty() ) {
						taken.push_back( files[i] );
						continue;
					}
					std::string next = doc;
					if ( !next.empty() && next[next.size() - 1] == '}' ) {
						next += ' ';
					}
					next += files[i];
					if ( (int)next.size() > size - 1 ) {
						break;	// fatalOnOverflow: the loader stops here
					}
					doc = next;
					taken.push_back( files[i] );
				}
			}

			LoadResult r = LoadLoop( size, files, true );

			checks++;
			if ( r.doc != Model( taken ) ) {
				failures++;
				printf( "FAIL trial %d, buffer %d: document differs\n", trial, size );
				printf( "  want \"%s\"\n  got  \"%s\"\n", Model( taken ).c_str(), r.doc.c_str() );
				exit( 1 );
			}
			documents++;
		}

		printf( "  %d documents, every one equal to the rule written out separately\n", documents );
	}

	// -------------------------------------------------------------------
	// 6. A file with an embedded NUL keeps its bytes. Five of the six
	//    loaders memcpy a byte count and this is their behaviour; the sixth
	//    used strncpy, which stops at the NUL, and then advanced its cursor
	//    by the FILE'S length anyway - so the document got a hole of zero
	//    bytes in the middle and every later file was placed after the hole.
	{
		Exact e( 64 );
		df3ExtData_t d;
		const char raw[] = { 'a', '\0', 'b', '}' };

		DF3_ExtDataInit( &d, e.buf, e.size );
		CHECK( DF3_ExtDataAppend( &d, raw, 4 ), "a file with a NUL in it is still four bytes" );
		Inv( &d, "6" );
		CHECK( d.used == 4, "used is the byte count, not the string length: %d", d.used );
		CHECK( d.buf[1] == '\0' && d.buf[3] == '}', "and the bytes are the file's" );

		// And the separator still sees the last BYTE, not the last
		// character of a C string.
		CHECK( DF3_ExtDataAppend( &d, "z", 1 ), "second file" );
		Inv( &d, "6b" );
		CHECK( d.used == 6 && d.buf[4] == ' ', "the '}' was seen: used %d", d.used );
	}

	// -------------------------------------------------------------------
	// 7. Degenerate sizes. A one-byte buffer holds the terminator and nothing
	//    else; a zero or negative one holds nothing and must not be written
	//    to at all, which is what an int that came from a long too big to fit
	//    arrives as.
	{
		{
			Exact e( 1 );
			df3ExtData_t d;
			DF3_ExtDataInit( &d, e.buf, e.size );
			Inv( &d, "7a" );
			CHECK( DF3_ExtDataRoom( &d ) == 0, "a one-byte buffer has no room" );
			CHECK( !DF3_ExtDataAppend( &d, "x", 1 ), "and takes nothing" );
			CHECK( DF3_ExtDataAppend( &d, "", 0 ), "an empty file is not a failure" );
			Inv( &d, "7b" );
		}
		{
			char probe[4] = { 'A', 'B', 'C', 'D' };
			df3ExtData_t d;
			DF3_ExtDataInit( &d, probe, 0 );
			CHECK( d.size == 0 && d.used == 0, "a zero-size buffer is zero" );
			CHECK( probe[0] == 'A', "and was not written to" );
			// MINUS ONE, not zero: there is not even room for the
			// terminator, and a zero here would read as "an empty file
			// fits" - which is the clamp this header had for ten minutes.
			CHECK( DF3_ExtDataRoom( &d ) == -1, "room is -1, got %d", DF3_ExtDataRoom( &d ) );
			CHECK( !DF3_ExtDataAppend( &d, "x", 1 ), "and it takes nothing" );
			CHECK( !DF3_ExtDataAppend( &d, "", 0 ), "not even nothing, because there is no terminator to write" );
			CHECK( probe[0] == 'A' && probe[1] == 'B', "still not written to" );

			DF3_ExtDataInit( &d, probe, -17 );
			CHECK( d.size == 0, "a negative size becomes zero, not a bound nothing tests" );
			CHECK( probe[0] == 'A', "and still nothing was written" );
		}
	}

	// -------------------------------------------------------------------
	// 8. A negative length is refused rather than handed to memcpy as a very
	//    large size_t. FS_FOpenFile returns -1 for "not there", and most of
	//    the loaders test for exactly -1 - so any other negative walked
	//    straight through.
	{
		Exact e( 64 );
		df3ExtData_t d;

		DF3_ExtDataInit( &d, e.buf, e.size );
		DF3_ExtDataAppend( &d, "ab", 2 );
		CHECK( !DF3_ExtDataAppend( &d, "x", -1 ), "-1 is refused" );
		CHECK( !DF3_ExtDataAppend( &d, "x", -2147483647 - 1 ), "and so is INT_MIN" );
		Inv( &d, "8" );
		CHECK( d.used == 2, "and neither changed the buffer" );
	}

	printf( "%s: %d checks, %d failures\n", "ext_data_test", checks, failures );
	return failures ? 1 : 0;
}
