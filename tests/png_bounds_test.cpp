/*
The PNG reader had no end, and its allocation was computed in thirty-two bits.

    void ReadBytes( void *dest, size_t len )
    {
        memcpy( dest, buf + offset, len );
        offset += len;
    }

That was the whole of how libpng got its bytes. PNGFileReader was constructed
FROM A POINTER AND NOTHING ELSE - LoadPNG reads the length one line above out of
FS_ReadFile and did not pass it - so how far past the end the engine reads was
decided by the four-byte chunk lengths in the file. Any .png in any pk3.

And the output was asked for as width_ * height_ * 4, all three png_uint_32.
65536 x 16384 are both powers of two, which is the only check this reader makes
on shape, both inside libpng's own limits, and four times their product is
exactly 2^32: nought bytes requested, four gigabytes written.

THE READER HERE USES THE ENGINE'S OWN BOUND, out of tr_image_png_bounds.h, and
a real libpng behind it, so that a mutation of that header turns this red.

AND THE MUTATIONS OF THE FILE HAVE THEIR CRC REPAIRED. Without that the first
run reported 40000 refused and 0 decoded: PNG has a CRC on every chunk, a raw
mutation never reaches the decoder at all, and a run that only exercised a
checksum cannot be reported as a run that exercised the reader.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>
#include <png.h>
#include <zlib.h>
#include <vector>

#include "../src/render/vulkan/tr_image_png_bounds.h"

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

/* ---------------- the bound, on its own ---------------- */

static void BoundChecks( void )
{
	/* the shape of a read that fits */
	CHECK( DF3_PngReadFits( 100, 0, 100 ), "the whole buffer did not fit" );
	CHECK( DF3_PngReadFits( 100, 100, 0 ), "nothing at the end did not fit" );
	CHECK( DF3_PngReadFits( 100, 99, 1 ), "the last byte did not fit" );
	CHECK( !DF3_PngReadFits( 100, 100, 1 ), "one byte past the end fitted" );
	CHECK( !DF3_PngReadFits( 100, 0, 101 ), "one more than the buffer fitted" );
	CHECK( !DF3_PngReadFits( 0, 0, 1 ), "a byte fitted an empty buffer" );
	CHECK( DF3_PngReadFits( 0, 0, 0 ), "nothing did not fit an empty buffer" );

	/* AND THE ADDITION THAT WOULD WRAP. offset + len in size_t is exactly the
	   arithmetic that cannot be trusted, so the question is a subtraction. */
	CHECK( !DF3_PngReadFits( 100, (size_t)-1, 2 ),
		"an offset near the top of size_t fitted" );
	CHECK( !DF3_PngReadFits( 100, 50, (size_t)-1 ),
		"a length near the top of size_t fitted" );

	/* every offset and length in a small buffer */
	for ( size_t length = 0; length <= 32; length++ ) {
		for ( size_t offset = 0; offset <= 40; offset++ ) {
			for ( size_t len = 0; len <= 40; len++ ) {
				int want = ( len <= length && offset <= length - len ) ? 1 : 0;

				CHECK( DF3_PngReadFits( length, offset, len ) == want,
					"length %zu offset %zu len %zu answered %i",
					length, offset, len, DF3_PngReadFits( length, offset, len ) );
			}
		}
	}
}

static void SizeChecks( void )
{
	CHECK( DF3_PngSizeFits( 1, 1 ), "one pixel was refused" );
	CHECK( DF3_PngSizeFits( 1024, 1024 ), "a megapixel was refused" );
	CHECK( !DF3_PngSizeFits( 0, 1024 ), "no width was accepted" );
	CHECK( !DF3_PngSizeFits( 1024, 0 ), "no height was accepted" );

	/* THE MEASURED ONE: both powers of two, both inside libpng's limits, and
	   four times the product is exactly 2^32. */
	CHECK( (unsigned long long)65536 * 16384 * 4 == 4294967296ull,
		"65536 x 16384 x 4 is not 2^32" );
	CHECK( !DF3_PngSizeFits( 65536, 16384 ), "65536x16384 was accepted" );
	CHECK( !DF3_PngSizeFits( 65535, 65535 ), "65535x65535 was accepted" );

	/* AND THE PAIR THAT ONLY A 64-BIT PRODUCT REFUSES. 65536 x 65537 is
	   4295032832 pixels; in thirty-two bits it is 65536, which is a perfectly
	   ordinary picture. A ceiling applied to a wrapped product is not a
	   ceiling. */
	CHECK( (unsigned long long)65536 * 65537 == 4295032832ull,
		"65536 x 65537 is not 4295032832" );
	CHECK( (unsigned int)( 65536u * 65537u ) == 65536u,
		"65536 x 65537 does not wrap to 65536 in thirty-two bits" );
	CHECK( !DF3_PngSizeFits( 65536, 65537 ), "65536x65537 was accepted" );

	/* the boundary, one pixel either side */
	CHECK( DF3_PngSizeFits( (unsigned int)DF3_PNG_MAX_PIXELS, 1 ),
		"the ceiling itself was refused" );
	CHECK( !DF3_PngSizeFits( (unsigned int)DF3_PNG_MAX_PIXELS + 1, 1 ),
		"one past the ceiling was accepted" );

	/* FND-122 row stride verification (catches unstripped 16-bit 8 bpp rows) */
	CHECK( DF3_PngRowMatches( 128, 32 ), "32px RGBA8 row stride (128 bytes) rejected" );
	CHECK( !DF3_PngRowMatches( 256, 32 ), "32px 16-bit row stride (256 bytes) accepted as 8-bit" );
	CHECK( !DF3_PngRowMatches( 96, 32 ), "32px RGB8 row stride (96 bytes) accepted as RGBA8" );
	CHECK( !DF3_PngRowMatches( 0, 0 ), "zero width row accepted" );
}

/* ---------------- a real PNG, through a real libpng ---------------- */

struct Reader {
	const unsigned char	*buf;
	size_t				length;
	size_t				offset;
};

static void ReadFn( png_structp png, png_bytep dest, png_size_t len )
{
	Reader *r = (Reader *)png_get_io_ptr( png );

	/* THE ENGINE'S OWN BOUND. */
	if ( !DF3_PngReadFits( r->length, r->offset, (size_t)len ) ) {
		png_error( png, "PNG chunk asks for more than the file holds" );
		return;
	}
	memcpy( dest, r->buf + r->offset, (size_t)len );
	r->offset += (size_t)len;
}

static void Quiet( png_structp png, png_const_charp msg )
{
	(void)png; (void)msg;
}

static std::vector<unsigned char> g_out;

static void WriteFn( png_structp png, png_bytep data, png_size_t len )
{
	(void)png;
	g_out.insert( g_out.end(), data, data + len );
}

static void FlushFn( png_structp png ) { (void)png; }

static std::vector<unsigned char> MakePng( int w, int h )
{
	png_structp	png = png_create_write_struct( PNG_LIBPNG_VER_STRING, 0, 0, 0 );
	png_infop	info = png_create_info_struct( png );
	std::vector<unsigned char>	row( (size_t)w * 4 );

	g_out.clear();
	png_set_write_fn( png, 0, WriteFn, FlushFn );
	png_set_IHDR( png, info, w, h, 8, PNG_COLOR_TYPE_RGBA,
		PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT );
	png_write_info( png, info );
	for ( int y = 0; y < h; y++ ) {
		for ( int x = 0; x < w; x++ ) {
			row[(size_t)x * 4 + 0] = (unsigned char)( x * 3 );
			row[(size_t)x * 4 + 1] = (unsigned char)( y * 5 );
			row[(size_t)x * 4 + 2] = (unsigned char)( x ^ y );
			row[(size_t)x * 4 + 3] = 255;
		}
		png_write_row( png, row.data() );
	}
	png_write_end( png, info );
	png_destroy_write_struct( &png, &info );
	return g_out;
}

static std::vector<unsigned char> MakePng16( int w, int h, int colorType )
{
	png_structp	png = png_create_write_struct( PNG_LIBPNG_VER_STRING, 0, 0, 0 );
	png_infop	info = png_create_info_struct( png );
	const int	channels = ( colorType == PNG_COLOR_TYPE_RGBA ) ? 4 : 3;
	std::vector<unsigned char>	row( (size_t)w * (size_t)channels * 2 );

	g_out.clear();
	png_set_write_fn( png, 0, WriteFn, FlushFn );
	png_set_IHDR( png, info, w, h, 16, colorType,
		PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT );
	png_write_info( png, info );
	for ( int y = 0; y < h; y++ ) {
		for ( int x = 0; x < w * channels; x++ ) {
			row[(size_t)x * 2 + 0] = (unsigned char)( ( x + y ) & 0xff );
			row[(size_t)x * 2 + 1] = (unsigned char)( ( x * 3 ) & 0xff );
		}
		png_write_row( png, row.data() );
	}
	png_write_end( png, info );
	png_destroy_write_struct( &png, &info );
	return g_out;
}

/* 1 when the picture came out; 0 when libpng refused it. Never anything else. */
static int TryDecode( const unsigned char *data, size_t len, int *wOut, int *hOut )
{
	png_structp		png = 0;
	png_infop		info = 0;
	Reader			r;
	unsigned char	* volatile pixels = 0;
	png_bytep		* volatile rows = 0;
	unsigned char	* volatile copy = 0;
	volatile int	ok = 0;

	copy = (unsigned char *)malloc( len > 0 ? len : 1 );
	if ( len > 0 ) memcpy( copy, data, len );

	r.buf = copy;
	r.length = len;
	r.offset = 0;

	if ( len < 8 || png_sig_cmp( (png_const_bytep)copy, 0, 8 ) != 0 ) {
		free( copy );
		return 0;
	}

	png = png_create_read_struct( PNG_LIBPNG_VER_STRING, 0, Quiet, Quiet );
	info = png_create_info_struct( png );

	if ( setjmp( png_jmpbuf( png ) ) ) {
		png_destroy_read_struct( &png, &info, 0 );
		free( rows );
		free( pixels );
		free( copy );
		return 0;
	}

	png_set_read_fn( png, (png_voidp)&r, ReadFn );
#ifdef PNG_USER_LIMITS_SUPPORTED
	png_set_user_limits( png, DF3_PNG_MAX_DIM, DF3_PNG_MAX_DIM );
#endif
	png_read_info( png, info );

	{
		png_uint_32	w = 0, h = 0;
		int			depth = 0, colour = 0;

		png_get_IHDR( png, info, &w, &h, &depth, &colour, 0, 0, 0 );

		/* THE ENGINE'S OWN CEILING. */
		if ( !DF3_PngSizeFits( (unsigned int)w, (unsigned int)h ) ) {
			png_error( png, "too many pixels" );
		}
		if ( colour == PNG_COLOR_TYPE_RGB ) {
			png_set_add_alpha( png, 0xff, PNG_FILLER_AFTER );
		}
		if ( depth == 16 ) {
			png_set_strip_16( png );
		}
		png_read_update_info( png, info );

		if ( !DF3_PngRowMatches( png_get_rowbytes( png, info ), (unsigned int)w ) ) {
			png_error( png, "row stride mismatch" );
		}

		pixels = (unsigned char *)malloc( (size_t)w * (size_t)h * 4 );
		rows = (png_bytep *)malloc( sizeof( png_bytep ) * (size_t)h );
		for ( png_uint_32 y = 0; y < h; y++ ) {
			((png_bytep *)rows)[y] = (png_bytep)pixels + (size_t)y * (size_t)w * 4;
		}
		png_read_image( png, (png_bytepp)rows );
		png_read_end( png, 0 );

		*wOut = (int)w;
		*hOut = (int)h;
		ok = 1;
	}

	png_destroy_read_struct( &png, &info, 0 );
	free( rows );
	free( pixels );
	free( copy );
	return ok;
}

/* The CRC of the chunk that starts at `at`, put right. */
static void RepairCrc( std::vector<unsigned char> &b, size_t at )
{
	if ( at + 8 > b.size() ) return;

	size_t len = ( (size_t)b[at] << 24 ) | ( (size_t)b[at+1] << 16 )
		| ( (size_t)b[at+2] << 8 ) | (size_t)b[at+3];
	if ( at + 12 + len > b.size() ) return;

	unsigned long crc = crc32( 0, b.data() + at + 4, (unsigned)( len + 4 ) );
	b[at + 8 + len + 0] = (unsigned char)( crc >> 24 );
	b[at + 8 + len + 1] = (unsigned char)( crc >> 16 );
	b[at + 8 + len + 2] = (unsigned char)( crc >> 8 );
	b[at + 8 + len + 3] = (unsigned char)( crc );
}

static void RepairAllCrcs( std::vector<unsigned char> &b )
{
	size_t at = 8;

	while ( at + 12 <= b.size() ) {
		size_t len = ( (size_t)b[at] << 24 ) | ( (size_t)b[at+1] << 16 )
			| ( (size_t)b[at+2] << 8 ) | (size_t)b[at+3];

		if ( len > b.size() || at + 12 + len > b.size() ) break;
		RepairCrc( b, at );
		at += 12 + len;
	}
}

static unsigned rng = 0xa5a5f00du;
static unsigned Rnd( void ) { rng = rng * 1664525u + 1013904223u; return rng; }

int main( void )
{
	printf( "png_bounds_test\n" );

	BoundChecks();
	SizeChecks();

	std::vector<unsigned char> good = MakePng( 32, 16 );
	CHECK( good.size() > 60, "the fixture PNG is %i bytes", (int)good.size() );

	{
		int w = 0, h = 0;
		CHECK( TryDecode( good.data(), good.size(), &w, &h ) == 1, "the fixture was refused" );
		CHECK( w == 32 && h == 16, "the fixture came back %ix%i", w, h );
	}

	/* FND-122: 16-bit RGB and RGBA PNGs must strip to 8-bit without heap overflow */
	{
		std::vector<unsigned char> rgba16 = MakePng16( 16, 16, PNG_COLOR_TYPE_RGBA );
		std::vector<unsigned char> rgb16 = MakePng16( 16, 16, PNG_COLOR_TYPE_RGB );
		int w = 0, h = 0;
		CHECK( TryDecode( rgba16.data(), rgba16.size(), &w, &h ) == 1 && w == 16 && h == 16,
			"16-bit RGBA PNG failed to decode safely" );
		w = h = 0;
		CHECK( TryDecode( rgb16.data(), rgb16.size(), &w, &h ) == 1 && w == 16 && h == 16,
			"16-bit RGB PNG failed to decode safely" );
	}

	/* ---- EVERY TRUNCATION, EACH IN A HEAP BLOCK OF EXACTLY ITS OWN LENGTH ----

	so that a reader that walks off the end walks into asan's red zone.
	*/
	{
		int accepted = 0, refused = 0;

		for ( size_t n = 0; n <= good.size(); n++ ) {
			int w = 0, h = 0;

			if ( TryDecode( good.data(), n, &w, &h ) ) accepted++; else refused++;
		}
		printf( "  truncations: %i decoded, %i refused\n", accepted, refused );
		CHECK( accepted == 1, "%i truncations decoded, and only the whole file should",
			accepted );
		CHECK( refused > 10, "only %i truncations were refused", refused );
	}

	/* ---- forty thousand mutations, WITH THE CRC PUT RIGHT AFTERWARDS ---- */
	{
		int decoded = 0, rejected = 0;

		for ( int n = 0; n < 40000; n++ ) {
			std::vector<unsigned char>	b = good;
			int							hits = 1 + (int)( Rnd() % 3 );
			int							w = 0, h = 0;

			for ( int k = 0; k < hits; k++ ) {
				b[ 8 + Rnd() % ( b.size() - 8 ) ] = (unsigned char)( Rnd() & 0xff );
			}
			RepairAllCrcs( b );

			if ( TryDecode( b.data(), b.size(), &w, &h ) ) decoded++; else rejected++;
		}
		printf( "  mutations: %i decoded, %i refused\n", decoded, rejected );
		CHECK( decoded + rejected == 40000, "a mutation gave neither answer" );
		CHECK( decoded > 100,
			"only %i mutations reached the decoder - the run measured a checksum, "
			"not a reader", decoded );
	}

	printf( "%i check(s), %i failure(s)\n", checks, failures );
	return failures ? 1 : 0;
}
