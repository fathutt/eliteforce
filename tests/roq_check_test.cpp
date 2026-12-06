/*
The .roq player's fixed buffers against the numbers the file gives it.

Half of this file is about the videos that HAVE to keep playing. A check that
refuses everything makes the check pass and the cutscenes stop, and that is
worse than the defect: the engine's own videos are 512x512, 512x256, 320x240 and
256x256, and every one of them is asserted here to still fit.

WHAT WAS MEASURED on the shipped player:

    RoQFrameSize 65536
        heap-buffer-overflow, WRITE of size 65544, 0 bytes after a
        65536-byte region. The guard is `> 65536`; the read asks for
        RoQFrameSize + 8. Wrong by exactly the chunk header.

    quad info 1024x1024
        READ of size 4194304 after a 2097152-byte region

    quad info 65535x65535
        READ of size 17179344900

and the cell list one step earlier: at 1024x1024 setupQuad writes its
end-of-quad markers 49216 pointers past the end of byte *qStatus[2][32768].

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>

#include "../src/core/roq_check.h"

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

/* The engine's own declarations, which is where the limits come from. */
#define CIN_WIDTH_DEF		512
#define CIN_HEIGHT_DEF		512
#define LINBUF_BYTES		( (unsigned long long)CIN_WIDTH_DEF * CIN_HEIGHT_DEF * 4 * 2 )
#define FILE_BYTES			65536ULL
#define QSTATUS_SLOTS		32768ULL
#define SPP					4ULL		/* cinTable[].samplesPerPixel = 4 */

/*
THE PLAYER'S OWN ARITHMETIC, in 64 bits, so that "does it fit" is answered by
the numbers the player will actually use rather than by this file's opinion.
*/
static unsigned long long ScreenDelta( unsigned x, unsigned y, unsigned long long spp )
{
	return (unsigned long long)y * (unsigned long long)x * spp;
}

static unsigned long long QuadCells( unsigned x, unsigned y )
{
	unsigned long long c = ( (unsigned long long)x * y ) / 16ULL;
	c += c / 4ULL;
	c += 64ULL;
	return c;
}

int main( void )
{
	printf( "roq_check_test\n" );

	/* ---- the frame size, and the eight bytes ---- */
	{
		CHECK( DF3_RoqFrameFits( 0, FILE_BYTES ), "a hang chunk of no payload was refused" );
		CHECK( DF3_RoqFrameFits( 65528, FILE_BYTES ), "65528 + 8 is exactly the buffer and was refused" );
		CHECK( !DF3_RoqFrameFits( 65529, FILE_BYTES ), "65529 + 8 is one past the buffer and was accepted" );

		/* THE MEASURED ONE. The shipped guard is `> 65536`, so this passed it. */
		CHECK( !DF3_RoqFrameFits( 65536, FILE_BYTES ), "the measured WRITE of size 65544 was accepted" );

		/* Every size across the boundary, and the boundary is where the read is. */
		for ( unsigned n = 0; n <= 70000; n++ ) {
			int fits = DF3_RoqFrameFits( n, FILE_BYTES );
			CHECK( fits == ( (unsigned long long)n + 8ULL <= FILE_BYTES ),
				"frame size %u answered %i", n, fits );
		}

		/* and the far end, where the shipped multiply would have wrapped */
		CHECK( !DF3_RoqFrameFits( 0xffffffu, FILE_BYTES ), "sixteen megabytes was accepted" );
		CHECK( !DF3_RoqFrameFits( 0xfffffffeu, FILE_BYTES ), "four thousand million was accepted" );
		CHECK( !DF3_RoqFrameFits( 0xffffffffu, FILE_BYTES ), "0xffffffff + 8 wrapped and was accepted" );
	}

	/* ---- the videos that have to keep playing ---- */
	{
		static const struct { unsigned x, y; const char *what; } kReal[] = {
			{ 512, 512, "the full size the buffers were cut for" },
			{ 512, 256, "a wide one" },
			{ 320, 240, "the small ones" },
			{ 256, 256, "a quarter" },
			{ 128, 128, "a tiny one" },
			{  16,  16, "one cell" },
		};

		for ( unsigned i = 0; i < sizeof( kReal ) / sizeof( kReal[0] ); i++ ) {
			CHECK( DF3_RoqQuadFits( kReal[i].x, kReal[i].y, SPP, LINBUF_BYTES, QSTATUS_SLOTS ),
				"%ux%u (%s) was refused", kReal[i].x, kReal[i].y, kReal[i].what );
		}
	}

	/* ---- the two measured overruns ---- */
	{
		CHECK( !DF3_RoqQuadFits( 1024, 1024, SPP, LINBUF_BYTES, QSTATUS_SLOTS ),
			"1024x1024 - the measured READ of size 4194304 - was accepted" );
		CHECK( !DF3_RoqQuadFits( 65535, 65535, SPP, LINBUF_BYTES, QSTATUS_SLOTS ),
			"65535x65535 - seventeen gigabytes - was accepted" );
		CHECK( !DF3_RoqQuadFits( 0, 0, SPP, LINBUF_BYTES, QSTATUS_SLOTS ),
			"a frame of no size was accepted" );
		CHECK( !DF3_RoqQuadFits( 512, 0, SPP, LINBUF_BYTES, QSTATUS_SLOTS ),
			"a frame of no height was accepted" );
		CHECK( !DF3_RoqQuadFits( 0, 512, SPP, LINBUF_BYTES, QSTATUS_SLOTS ),
			"a frame of no width was accepted" );

		/* And the cell count at 1024x1024 is the number that was written past
		   the end, so that the comment is not the only record of it. */
		CHECK( QuadCells( 1024, 1024 ) == 81984, "cells at 1024x1024 is %llu",
			QuadCells( 1024, 1024 ) );
		CHECK( QuadCells( 1024, 1024 ) - QSTATUS_SLOTS == 49216,
			"the overrun at 1024x1024 is %llu pointers",
			QuadCells( 1024, 1024 ) - QSTATUS_SLOTS );
	}

	/* ---- every frame size the check will ever be asked about ----

	Whatever it accepts must fit BOTH buffers, computed the player's way; and
	whatever fits both must be accepted. Sixteen-pixel steps because that is the
	cell grid, plus every size around the boundary one at a time.
	*/
	{
		unsigned accepted = 0, refused = 0;

		for ( unsigned x = 16; x <= 2048; x += 16 ) {
			for ( unsigned y = 16; y <= 2048; y += 16 ) {
				int					fits = DF3_RoqQuadFits( x, y, SPP, LINBUF_BYTES, QSTATUS_SLOTS );
				unsigned long long	delta = ScreenDelta( x, y, SPP );
				int					want = ( delta * 2ULL <= LINBUF_BYTES )
										&& ( QuadCells( x, y ) <= QSTATUS_SLOTS );

				CHECK( fits == want, "%ux%u answered %i, the player's own numbers say %i",
					x, y, fits, want );
				if ( fits ) accepted++; else refused++;
			}
		}
		printf( "  %u size(s) accepted, %u refused\n", accepted, refused );
		CHECK( accepted > 0 && refused > 0, "the sweep went only one way" );

		/* The exact edge, one pixel at a time. With the engine's numbers linbuf
		   is the one that runs out first: 4 bytes a sample, twice over, in
		   512*512*4*2 - so 512x512 fits exactly and 512x528 does not. */
		CHECK( DF3_RoqQuadFits( 512, 512, SPP, LINBUF_BYTES, QSTATUS_SLOTS ),
			"512x512 is exactly the buffer and was refused" );
		CHECK( !DF3_RoqQuadFits( 528, 512, SPP, LINBUF_BYTES, QSTATUS_SLOTS ),
			"528x512 is past the buffer and was accepted" );
		CHECK( ScreenDelta( 512, 512, SPP ) * 2ULL == LINBUF_BYTES,
			"512x512 is not exactly linbuf: %llu of %llu",
			ScreenDelta( 512, 512, SPP ) * 2ULL, LINBUF_BYTES );
	}

	/* ---- THE CELL BOUND, ASKED SOMEWHERE IT CAN ANSWER ----

	With the engine's own numbers linbuf always runs out first, so the cell
	bound in DF3_RoqQuadFits could not be seen to fail at all - which makes it
	not a check. It is asked here against a smaller qStatus, where it is the
	one that bites, AND at the size where the sixty-four end-of-quad markers
	are the whole difference:

	    400 x 131 = 52400 pixels -> 3275 cells, + 818 = 4093, which FITS 4096
	                                            + 64  = 4157, which does not

	so a bound that leaves the markers out accepts this and setupQuad writes
	sixty-one pointers past the end.
	*/
	{
		const unsigned long long	smallSlots = 4096ULL;
		const unsigned long long	bigLinbuf = 1ULL << 30;

		CHECK( QuadCells( 400, 131 ) == 4157, "400x131 is %llu cells", QuadCells( 400, 131 ) );
		CHECK( QuadCells( 400, 131 ) - 64ULL == 4093, "400x131 without the markers is %llu",
			QuadCells( 400, 131 ) - 64ULL );
		CHECK( !DF3_RoqQuadFits( 400, 131, SPP, bigLinbuf, smallSlots ),
			"400x131 fits 4096 slots only if the markers are forgotten" );
		CHECK( DF3_RoqQuadFits( 384, 128, SPP, bigLinbuf, smallSlots ),
			"384x128 is 3904 cells and was refused" );

		for ( unsigned x = 16; x <= 1024; x += 16 ) {
			for ( unsigned y = 16; y <= 1024; y += 16 ) {
				int fits = DF3_RoqQuadFits( x, y, SPP, bigLinbuf, smallSlots );
				CHECK( fits == ( QuadCells( x, y ) <= smallSlots ),
					"%ux%u against 4096 slots answered %i", x, y, fits );
			}
		}
	}

	/* ---- and with one sample per pixel, where the cell list binds instead ---- */
	{
		unsigned accepted = 0;

		for ( unsigned x = 16; x <= 2048; x += 16 ) {
			for ( unsigned y = 16; y <= 2048; y += 16 ) {
				int					fits = DF3_RoqQuadFits( x, y, 1ULL, LINBUF_BYTES, QSTATUS_SLOTS );
				int					want = ( ScreenDelta( x, y, 1ULL ) * 2ULL <= LINBUF_BYTES )
										&& ( QuadCells( x, y ) <= QSTATUS_SLOTS );
				CHECK( fits == want, "%ux%u at one sample answered %i", x, y, fits );
				if ( fits ) accepted++;
			}
		}
		CHECK( accepted > 0, "nothing fits at one sample per pixel" );
	}

	/* ---- audio chunk bounds against sbuf[32768] (FND-87) ---- */
	{
		const unsigned long long sbufShorts = 32768ULL;

		CHECK( DF3_RoqAudioFits( 0, 0, sbufShorts ), "0-byte mono audio refused" );
		CHECK( DF3_RoqAudioFits( 16384, 0, sbufShorts ), "16384-byte mono audio (exact sbuf) refused" );
		CHECK( !DF3_RoqAudioFits( 16385, 0, sbufShorts ), "16385-byte mono audio overflows sbuf" );
		CHECK( !DF3_RoqAudioFits( 20000, 0, sbufShorts ), "20000-byte mono audio overflows sbuf" );
		CHECK( !DF3_RoqAudioFits( 0xffffffffu, 0, sbufShorts ), "0xffffffff mono audio accepted" );

		CHECK( DF3_RoqAudioFits( 0, 1, sbufShorts ), "0-byte stereo audio refused" );
		CHECK( DF3_RoqAudioFits( 32768, 1, sbufShorts ), "32768-byte stereo audio (exact sbuf) refused" );
		CHECK( DF3_RoqAudioFits( 32769, 1, sbufShorts ), "32769-byte odd stereo audio decodes 32768 shorts" );
		CHECK( !DF3_RoqAudioFits( 32770, 1, sbufShorts ), "32770-byte stereo audio overflows sbuf" );
		CHECK( !DF3_RoqAudioFits( 65528, 1, sbufShorts ), "65528-byte stereo audio overflows sbuf" );
		CHECK( !DF3_RoqAudioFits( 0xffffffffu, 1, sbufShorts ), "0xffffffff stereo audio accepted" );
	}

	/* ---- codebook chunk bounds (FND-125) ---- */
	{
		/* flags == 0 -> 256 * 6 + 256 * 4 = 2560 bytes */
		CHECK( DF3_RoqCodebookFits( 0, 2560 ), "full codebook exact size refused" );
		CHECK( !DF3_RoqCodebookFits( 0, 2559 ), "truncated full codebook accepted" );
		CHECK( !DF3_RoqCodebookFits( 0, 0 ), "empty codebook accepted" );
		/* flags == 0x0203 -> 2 * 6 + 3 * 4 = 24 bytes */
		CHECK( DF3_RoqCodebookFits( 0x0203, 24 ), "small codebook exact size refused" );
		CHECK( !DF3_RoqCodebookFits( 0x0203, 23 ), "truncated small codebook accepted" );
		/* high byte == 0 with low byte != 0 -> two=256, four=1 -> 1540 bytes */
		CHECK( DF3_RoqCodebookFits( 0x0001, 1540 ), "two=256 four=1 exact size refused" );
		CHECK( !DF3_RoqCodebookFits( 0x0001, 1539 ), "two=256 four=1 truncated accepted" );
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
