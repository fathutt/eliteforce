/*
libjpeg has no way of returning an error, and the handler in this tree returned.

Everything libjpeg refuses goes through err->error_exit, and the library's own
rule is that that function MUST NOT RETURN - when it does, libjpeg carries on as
though nothing had happened. The shipped handler called jpeg_destroy, which
frees the memory manager and every pool with it, and then returned.

MEASURED, on sixty-four bytes that are not a JPEG, under AddressSanitizer:

    Not a JPEG file: starts with 0x03 0x0a
    Unsupported marker type 0x0a
    ... thirteen more, the library entering the handler again and again ...
    Bogus marker length
    AddressSanitizer: SEGV on unknown address 0x000000000000
      #3 jpeg_consume_input
      #4 jpeg_read_header

THIS TEST USES THE ENGINE'S OWN HANDLER, out of tr_image_jpg_error.h, and not a
copy of it: a copy proves the test can see the shape of the defect, not that the
engine has the fix. Putting the return back in that header is what turns this
red, and it turns it red with the same SEGV.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

static int said = 0;
#define DF3_JpegSay( text )		do { (void)(text); said++; } while ( 0 )

#include "../src/render/vulkan/tr_image_jpg_error.h"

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

static void Quiet( j_common_ptr cinfo ) { (void)cinfo; }

/* A real, small JPEG, made by the same library that will read it back. */
static std::vector<unsigned char> MakeJpeg( int w, int h )
{
	struct jpeg_compress_struct	cinfo;
	struct jpeg_error_mgr		jerr;
	unsigned char				*out = 0;
	unsigned long				outSize = 0;
	std::vector<unsigned char>	row( (size_t)w * 3 );
	std::vector<unsigned char>	result;

	cinfo.err = jpeg_std_error( &jerr );
	jpeg_create_compress( &cinfo );
	jpeg_mem_dest( &cinfo, &out, &outSize );
	cinfo.image_width = w;
	cinfo.image_height = h;
	cinfo.input_components = 3;
	cinfo.in_color_space = JCS_RGB;
	jpeg_set_defaults( &cinfo );
	jpeg_start_compress( &cinfo, TRUE );

	for ( int y = 0; y < h; y++ ) {
		for ( int x = 0; x < w; x++ ) {
			row[(size_t)x * 3 + 0] = (unsigned char)( x * 7 );
			row[(size_t)x * 3 + 1] = (unsigned char)( y * 5 );
			row[(size_t)x * 3 + 2] = (unsigned char)( x + y );
		}
		JSAMPROW p = row.data();
		jpeg_write_scanlines( &cinfo, &p, 1 );
	}

	jpeg_finish_compress( &cinfo );
	jpeg_destroy_compress( &cinfo );
	result.assign( out, out + outSize );
	free( out );
	return result;
}

/*
THE ENGINE'S SHAPE: set the handler, create, setjmp, read the header, decode.
Answers 1 when the picture came out, 0 when the library refused it - and the
whole point is that it ANSWERS rather than crashing.
*/
static int TryDecode( const unsigned char *data, int len, int *wOut, int *hOut )
{
	struct jpeg_decompress_struct	cinfo = { };
	df3JpegError_t					jerr;
	unsigned char					* volatile copy = 0;
	unsigned char					* volatile scan = 0;
	volatile int					ok = 0;

	/* EXACTLY THE FILE'S LENGTH, on the heap, so a read past the end is a fault. */
	copy = (unsigned char *)malloc( len > 0 ? (size_t)len : 1 );
	if ( len > 0 ) memcpy( copy, data, (size_t)len );

	cinfo.err = jpeg_std_error( &jerr.pub );
	cinfo.err->error_exit = R_JPGErrorExit;
	cinfo.err->output_message = Quiet;
	jpeg_create_decompress( &cinfo );

	/* NO C++ OBJECT LIVES ACROSS THIS. longjmp does not run destructors, and a
	   std::vector declared after it leaks every time the library refuses a
	   picture - which asan reported the first time this was written. */
	if ( setjmp( jerr.jumpTo ) ) {
		jpeg_destroy_decompress( &cinfo );
		free( scan );
		free( copy );
		return 0;
	}

	jpeg_mem_src( &cinfo, copy, len );
	(void)jpeg_read_header( &cinfo, TRUE );
	cinfo.out_color_space = JCS_RGB;
	(void)jpeg_start_decompress( &cinfo );

	if ( cinfo.output_width > 0 && cinfo.output_height > 0
		&& cinfo.output_components == 3
		&& cinfo.output_width < 4096 && cinfo.output_height < 4096 ) {
		scan = (unsigned char *)malloc( (size_t)cinfo.output_width * 3 );

		while ( cinfo.output_scanline < cinfo.output_height ) {
			JSAMPROW p = (JSAMPROW)scan;
			jpeg_read_scanlines( &cinfo, &p, 1 );
		}
		*wOut = (int)cinfo.output_width;
		*hOut = (int)cinfo.output_height;
		ok = 1;
		jpeg_finish_decompress( &cinfo );
	}

	jpeg_destroy_decompress( &cinfo );
	free( scan );
	free( copy );
	return ok;
}

static unsigned rng = 0xdeadbeefu;
static unsigned Rnd( void ) { rng = rng * 1664525u + 1013904223u; return rng; }

int main( void )
{
	printf( "jpeg_handler_test\n" );

	std::vector<unsigned char> good = MakeJpeg( 32, 24 );
	CHECK( good.size() > 100, "the fixture JPEG is %i bytes", (int)good.size() );

	/* ---- a real picture still decodes, and to the right size ---- */
	{
		int w = 0, h = 0;
		CHECK( TryDecode( good.data(), (int)good.size(), &w, &h ) == 1,
			"the fixture JPEG was refused" );
		CHECK( w == 32 && h == 24, "the fixture came back %ix%i", w, h );
	}

	/* ---- THE SIXTY-FOUR BYTES THAT ARE NOT A JPEG ----

	This is the input that took the shipped handler round the loop fifteen
	times and then into a SEGV inside jpeg_read_header. It has to come back
	with an answer.
	*/
	{
		unsigned char junk[64];
		int w = 0, h = 0;

		for ( int i = 0; i < 64; i++ ) junk[i] = (unsigned char)( i * 13 + 3 );
		CHECK( TryDecode( junk, 64, &w, &h ) == 0, "sixty-four bytes of junk decoded" );
		CHECK( said > 0, "the handler said nothing about it" );
	}

	/* ---- nothing, one byte, and a truncated header ---- */
	{
		int w = 0, h = 0;

		CHECK( TryDecode( 0, 0, &w, &h ) == 0, "an empty file decoded" );
		for ( int n = 1; n <= 40 && n <= (int)good.size(); n++ ) {
			CHECK( TryDecode( good.data(), n, &w, &h ) == 0,
				"the first %i bytes of a JPEG decoded", n );
		}
	}

	/* ---- every truncation of the fixture ---- */
	{
		int accepted = 0, refused = 0;

		for ( int n = 0; n <= (int)good.size(); n++ ) {
			int w = 0, h = 0;

			if ( TryDecode( good.data(), n, &w, &h ) ) accepted++; else refused++;
		}
		printf( "  truncations: %i decoded, %i refused\n", accepted, refused );
		CHECK( refused > 0, "no truncation was refused" );
	}

	/* ---- FORTY THOUSAND MUTATIONS, and the claim is that every one ANSWERS ---- */
	{
		int decoded = 0, rejected = 0;

		for ( int n = 0; n < 40000; n++ ) {
			std::vector<unsigned char>	b = good;
			int							hits = 1 + (int)( Rnd() % 3 );
			int							w = 0, h = 0;

			for ( int k = 0; k < hits; k++ ) {
				b[ Rnd() % b.size() ] = (unsigned char)( Rnd() & 0xff );
			}
			if ( TryDecode( b.data(), (int)b.size(), &w, &h ) ) decoded++; else rejected++;
		}
		printf( "  mutations: %i decoded, %i refused\n", decoded, rejected );
		CHECK( decoded + rejected == 40000, "a mutation gave neither answer" );
		CHECK( decoded > 100 && rejected > 100,
			"the mutations went only one way: %i and %i", decoded, rejected );
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
