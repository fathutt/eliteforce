/*
The saved-game chunk header, which is somebody else's and was never looked at.

SavedGame::read_chunk takes two 32-bit lengths out of a .sav and hands BOTH to
std::vector::resize before a byte of payload has been read: twenty-four bytes of
file ask for four gigabytes, twice. A .sav is a file players send each other.

The bound existed the whole time and was thrown away in one line -
FS_FOpenFileRead returns the length and the result was cast to void.

THE SIGN IS READ FROM A BIT. The shipped writing, -static_cast<int32_t>(size),
is signed overflow for 0x80000000: undefined, and this test stops on it.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>

#include "../code/qcommon/df3_saved_game_chunk.h"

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
THE SHIPPED WRITING, and it is run only where it has behaviour. For
0x80000000 it is signed overflow, and this build stops on that - which is the
whole reason the new one reads a bit instead.
*/
static uint32_t ShippedDataSize( uint32_t declared )
{
	if ( (int32_t)declared < 0 ) {
		return (uint32_t)( -(int32_t)declared );
	}
	return declared;
}

static unsigned rng = 0x2545f491u;
static unsigned Rnd( void ) { rng = rng * 1664525u + 1013904223u; return rng; }

int main( void )
{
	printf( "saved_game_chunk_test\n" );

	/* ---- the bit, and agreement with the shipped writing where it is defined ---- */
	{
		CHECK( DF3_SgChunkIsCompressed( 0x80000000u ), "the top bit is not compression" );
		CHECK( !DF3_SgChunkIsCompressed( 0x7fffffffu ), "0x7fffffff was read as compressed" );
		CHECK( !DF3_SgChunkIsCompressed( 0 ), "nought was read as compressed" );

		CHECK( DF3_SgChunkDataSize( 0x80000000u ) == 0x80000000u,
			"0x80000000 gave %u", DF3_SgChunkDataSize( 0x80000000u ) );
		CHECK( DF3_SgChunkDataSize( 0xffffffffu ) == 1,
			"0xffffffff gave %u", DF3_SgChunkDataSize( 0xffffffffu ) );
		CHECK( DF3_SgChunkDataSize( 100 ) == 100, "a plain size changed" );

		/* every low and high word, and two hundred thousand at random */
		int compared = 0;
		for ( unsigned n = 0; n < 65536; n++ ) {
			uint32_t low = n, high = n << 16;

			for ( int k = 0; k < 2; k++ ) {
				uint32_t v = k ? high : low;
				if ( v == 0x80000000u ) continue;		/* the shipped one has no behaviour here */
				compared++;
				CHECK( DF3_SgChunkDataSize( v ) == ShippedDataSize( v ),
					"0x%08x: %u against the shipped %u", v,
					DF3_SgChunkDataSize( v ), ShippedDataSize( v ) );
			}
		}
		for ( int n = 0; n < 200000; n++ ) {
			uint32_t v = Rnd();
			if ( v == 0x80000000u ) continue;
			compared++;
			CHECK( DF3_SgChunkDataSize( v ) == ShippedDataSize( v ),
				"0x%08x: %u against the shipped %u", v,
				DF3_SgChunkDataSize( v ), ShippedDataSize( v ) );
		}
		printf( "  %i declared size(s) agreed with the shipped writing\n", compared );
	}

	/* ---- the byte total, against a chunk counted field by field ---- */
	{
		for ( int outcast = 0; outcast <= 1; outcast++ ) {
			/* uncompressed: id + size [+ checksum] + data + (magic|checksum) */
			long long want = 4 + 4 + ( outcast ? 4 : 0 ) + 1000 + 4;
			CHECK( DF3_SgChunkBytes( outcast, 0, 1000, 0 ) == want,
				"outcast %i uncompressed: %lld, wanted %lld",
				outcast, DF3_SgChunkBytes( outcast, 0, 1000, 0 ), want );

			/* compressed: and the stream length as well */
			want = 4 + 4 + ( outcast ? 4 : 0 ) + 4 + 500 + 4;
			CHECK( DF3_SgChunkBytes( outcast, 1, 1000, 500 ) == want,
				"outcast %i compressed: %lld, wanted %lld",
				outcast, DF3_SgChunkBytes( outcast, 1, 1000, 500 ), want );
		}

		/* THE TOTAL IS 64-BIT. The shipped count was an int. */
		CHECK( DF3_SgChunkBytes( 1, 0, 0xffffffffu, 0 ) == 4294967311LL,
			"a four-gigabyte chunk totals %lld", DF3_SgChunkBytes( 1, 0, 0xffffffffu, 0 ) );
	}

	/* ---- the boundary, one byte either side, in every shape ---- */
	{
		for ( int outcast = 0; outcast <= 1; outcast++ ) {
			for ( int compressed = 0; compressed <= 1; compressed++ ) {
				uint32_t	data = compressed ? 100u : 1000u;
				uint32_t	stream = compressed ? 200u : 0u;
				long long	need = DF3_SgChunkBytes( outcast, compressed, data, stream );

				CHECK( DF3_SgChunkFits( outcast, compressed, data, stream, need ),
					"a chunk needing %lld did not fit exactly %lld", need, need );
				CHECK( !DF3_SgChunkFits( outcast, compressed, data, stream, need - 1 ),
					"a chunk needing %lld fitted %lld", need, need - 1 );
				CHECK( DF3_SgChunkFits( outcast, compressed, data, stream, need + 1 ),
					"a chunk needing %lld did not fit %lld", need, need + 1 );
				CHECK( !DF3_SgChunkFits( outcast, compressed, data, stream, -1 ),
					"a chunk fitted a negative remainder" );
			}
		}

		/* THE TWENTY-FOUR BYTE FILE THAT ASKS FOR FOUR GIGABYTES */
		CHECK( !DF3_SgChunkFits( 1, 0, 0xffffffffu, 0, 24 ),
			"a four-gigabyte chunk fitted a 24-byte file" );
		CHECK( !DF3_SgChunkFits( 1, 1, 0xffffffffu, 0xffffffffu, 24 ),
			"a four-gigabyte compressed chunk fitted a 24-byte file" );
	}

	/* ---- and the decoded size against what the stream can yield ---- */
	{
		CHECK( DF3_RleMaxDecodedSize( 0 ) == 0, "no stream decodes to something" );
		CHECK( DF3_RleMaxDecodedSize( 1 ) == 0, "one byte of stream is not a run" );
		CHECK( DF3_RleMaxDecodedSize( 2 ) == 127, "two bytes of stream gave %lld",
			DF3_RleMaxDecodedSize( 2 ) );
		CHECK( DF3_RleMaxDecodedSize( 3 ) == 127, "three bytes of stream gave %lld",
			DF3_RleMaxDecodedSize( 3 ) );
		CHECK( DF3_RleMaxDecodedSize( 200 ) == 12700, "200 bytes of stream gave %lld",
			DF3_RleMaxDecodedSize( 200 ) );
		CHECK( DF3_RleMaxDecodedSize( -1 ) == 0, "a negative stream decodes to something" );

		/* EIGHT BYTES OF STREAM CANNOT BECOME FOUR THOUSAND, however much room
		   the file has. This is the check the file length alone does not give. */
		CHECK( !DF3_SgChunkFits( 0, 1, 4000, 8, 1000000 ),
			"eight bytes of stream were allowed to become four thousand" );
		CHECK( DF3_SgChunkFits( 0, 1, 508, 8, 1000000 ),
			"eight bytes of stream were not allowed their own ceiling of 508" );
		CHECK( !DF3_SgChunkFits( 0, 1, 509, 8, 1000000 ),
			"eight bytes of stream were allowed one more than their ceiling" );

		/* the ceiling on every stream length, one either side */
		for ( long long n = 0; n <= 400; n++ ) {
			long long ceiling = DF3_RleMaxDecodedSize( n );

			CHECK( DF3_SgChunkFits( 0, 1, (uint32_t)ceiling, (uint32_t)n, 1000000 )
				|| ceiling == 0,
				"a stream of %lld was refused its own ceiling of %lld", n, ceiling );
			CHECK( !DF3_SgChunkFits( 0, 1, (uint32_t)( ceiling + 1 ), (uint32_t)n, 1000000 ),
				"a stream of %lld was allowed %lld", n, ceiling + 1 );
		}
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
