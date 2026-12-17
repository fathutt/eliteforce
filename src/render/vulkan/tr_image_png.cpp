/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2005 - 2015, ioquake3 contributors
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#include "../../server/exe_headers.h"

#include "tr_common.h"
#include <png.h>
#include "tr_image_png_bounds.h"

void user_write_data( png_structp png_ptr, png_bytep data, png_size_t length ) {
	fileHandle_t fp = *(fileHandle_t*)png_get_io_ptr( png_ptr );
	FS_Write( data, length, fp );
}
void user_flush_data( png_structp png_ptr ) {
	//TODO: ri->FS_Flush?
}

int RE_SavePNG( const char *filename, byte *buf, size_t width, size_t height, int byteDepth ) {
	fileHandle_t fp;
	png_structp png_ptr = nullptr;
	png_infop info_ptr = nullptr;
	unsigned int x, y;
	png_byte ** volatile row_pointers = nullptr;
	/* "status" contains the return value of this function. At first
	it is set to a value which means 'failure'. When the routine
	has finished its work, it is set to a value which means
	'success'. */
	volatile int status = -1;
	int depth = 8;

	if ( !buf || width == 0 || height == 0 || ( byteDepth != 3 && byteDepth != 4 ) ) {
		return -1;
	}

	fp = FS_FOpenFileWrite( filename, qtrue );
	if ( !fp ) {
		goto fopen_failed;
	}

	png_ptr = png_create_write_struct (PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
	if (png_ptr == nullptr) {
		goto png_create_write_struct_failed;
	}

	info_ptr = png_create_info_struct (png_ptr);
	if (info_ptr == nullptr) {
		goto png_create_info_struct_failed;
	}

	/* Set up error handling. */

	if (setjmp (png_jmpbuf (png_ptr))) {
		goto png_failure;
	}

	/* Set image attributes. */

	png_set_IHDR (png_ptr,
		info_ptr,
		width,
		height,
		depth,
		PNG_COLOR_TYPE_RGB,
		PNG_INTERLACE_NONE,
		PNG_COMPRESSION_TYPE_DEFAULT,
		PNG_FILTER_TYPE_DEFAULT);

	/* Initialize rows of PNG (always 3 bytes/pixel for PNG_COLOR_TYPE_RGB). */

	row_pointers = (png_byte **)png_malloc (png_ptr, height * sizeof (png_byte *));
	Com_Memset ( (void *)row_pointers, 0, height * sizeof (png_byte *) );
	for ( y=0; y<height; ++y ) {
		png_byte *row = (png_byte *)png_malloc (png_ptr, sizeof (uint8_t) * width * 3);
		row_pointers[height-y-1] = row;
		for (x = 0; x < width; ++x) {
			byte *px = buf + (width * y + x) * (size_t)byteDepth;
			*row++ = px[0];
			*row++ = px[1];
			*row++ = px[2];
		}
	}

	/* Write the image data to "fp". */

//	png_init_io (png_ptr, fp);
	png_set_write_fn( png_ptr, (png_voidp)&fp, user_write_data, user_flush_data );
	png_set_rows (png_ptr, info_ptr, (png_bytepp)row_pointers);
	png_write_png (png_ptr, info_ptr, PNG_TRANSFORM_IDENTITY, nullptr);

	/* The routine has successfully written the file, so we set
	"status" to a value which indicates success. */

	status = 0;

png_failure:
	if ( row_pointers != nullptr ) {
		for (y = 0; y < height; y++) {
			if ( row_pointers[y] != nullptr ) {
				png_free (png_ptr, row_pointers[y]);
			}
		}
		png_free (png_ptr, (png_voidp)row_pointers);
	}
png_create_info_struct_failed:
	png_destroy_write_struct (&png_ptr, &info_ptr);
png_create_write_struct_failed:
	FS_FCloseFile( fp );
fopen_failed:
	return status;
}

void user_read_data( png_structp png_ptr, png_bytep data, png_size_t length );
// LIBPNG CALLS THESE TWO, from inside the decode, which is why they go to the
// sink like everything else in the read path - see tr_image_decode.cpp. The
// write path installs no error handlers at all and does not reach them.
void png_print_error ( png_structp png_ptr, png_const_charp err )
{
	R_ImageDecodePrintf (PRINT_ERROR, "%s\n", err);
}

void png_print_warning ( png_structp png_ptr, png_const_charp warning )
{
	R_ImageDecodePrintf (PRINT_WARNING, "%s\n", warning);
}

bool IsPowerOfTwo ( int i ) { return (i & (i - 1)) == 0; }

struct PNGFileReader
{
	/*
	THE LENGTH IS PASSED IN NOW, AND IT ALWAYS EXISTED.

	This was `PNGFileReader ( char *buf )`. LoadPNG reads the length one line
	above, out of FS_ReadFile, and did not hand it over - so ReadBytes below was
	a memcpy with nothing to stop it, and how far past the end of the buffer the
	engine reads was decided by the four-byte chunk lengths in the file. A read
	past the heap from any .png in any pk3.
	*/
	PNGFileReader ( char *buf, size_t length )
		: buf(buf), length(length), offset(0), png_ptr(nullptr), info_ptr(nullptr) {}
	/*
	IT DOES NOT FREE THE BUFFER ANY MORE, and that is the whole of LOAD-01's
	first casualty.

	This destructor used to call FS_FreeFile on the buffer it was handed, so
	the reader owned memory it did not allocate. That was survivable while one
	function did both halves. The moment reading and decoding were separated -
	so that decoding can one day happen on a worker thread with a buffer that
	did not come from the filesystem at all - the caller freed it too, and four
	lanes went red on a double free.

	Whoever reads owns. The reader borrows.
	*/
	~PNGFileReader()
	{
		// ONE CALL FOR BOTH. png_destroy_info_struct, which used to be called
		// here when an info struct existed, frees the info struct and nothing
		// else - the read struct, and the row buffers png_read_update_info and
		// png_read_row hang on it, leaked once per PNG decoded (FND-111).
		if ( png_ptr != nullptr )
		{
			png_destroy_read_struct (&png_ptr, info_ptr != nullptr ? &info_ptr : nullptr, nullptr);
		}
	}

	int Read ( byte **data, int *width, int *height )
	{
		// Setup the pointers
		*data = nullptr;
		*width = 0;
		*height = 0;

		// Make sure we're actually reading PNG data.
		const int SIGNATURE_LEN = 8;

		// AND THAT THERE ARE EIGHT BYTES TO READ. The same shape in miniature:
		// eight bytes were copied and compared before anybody asked whether the
		// file had eight.
		if ( length < (size_t)SIGNATURE_LEN )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "PNG file is shorter than a PNG signature.\n");
			return 0;
		}

		byte ident[SIGNATURE_LEN];
		memcpy (ident, buf, SIGNATURE_LEN);

		if ( !png_check_sig (ident, SIGNATURE_LEN) )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "PNG signature not found in given image.");
			return 0;
		}

		png_ptr = png_create_read_struct (PNG_LIBPNG_VER_STRING, nullptr, png_print_error, png_print_warning);
		if ( png_ptr == nullptr )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "Could not allocate enough memory to load the image.");
			return 0;
		}

		info_ptr = png_create_info_struct (png_ptr);
		if ( info_ptr == nullptr )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "Could not allocate PNG info struct.\n");
			return 0;
		}

		if ( setjmp (png_jmpbuf (png_ptr)) )
		{
			return 0;
		}

		// We've read the signature
		offset += SIGNATURE_LEN;

		// Setup reading information, and read header
		png_set_read_fn (png_ptr, (png_voidp)this, &user_read_data);
#ifdef PNG_USER_LIMITS_SUPPORTED
		png_set_user_limits (png_ptr, DF3_PNG_MAX_DIM, DF3_PNG_MAX_DIM);
#endif
#ifdef PNG_HANDLE_AS_UNKNOWN_SUPPORTED
		// This generic "ignore all, except required chunks" requires 1.6.0 or newer"
		png_set_keep_unknown_chunks (png_ptr, PNG_HANDLE_CHUNK_NEVER, nullptr, -1);
#endif
		png_set_sig_bytes (png_ptr, SIGNATURE_LEN);
		png_read_info (png_ptr, info_ptr);

		png_uint_32 width_;
		png_uint_32 height_;
		int depth;
		int colortype;

		png_get_IHDR (png_ptr, info_ptr, &width_, &height_, &depth, &colortype, nullptr, nullptr, nullptr);

		// While modern OpenGL can handle non-PoT textures, it's faster to handle only PoT
		// so that the graphics driver doesn't have to fiddle about with the texture when uploading.
		if ( !IsPowerOfTwo (width_) || !IsPowerOfTwo (height_) )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "Width or height is not a power-of-two.\n");
			return 0;
		}

		// This function is equivalent to using what used to be LoadPNG32. LoadPNG8 also existed,
		// but this only seemed to be used by the RMG system which does not work in JKA. If this
		// does need to be re-implemented, then colortype should be PNG_COLOR_TYPE_PALETTE or
		// PNG_COLOR_TYPE_GRAY.
		if ( colortype != PNG_COLOR_TYPE_RGB && colortype != PNG_COLOR_TYPE_RGBA )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "Image is not 24-bit or 32-bit.");
			return 0;
		}

		// Downsample 16-bit channels to 8-bit so png_read_image writes 4 bytes/pixel,
		// never 8 bytes/pixel (prevents 2x heap buffer overflow, FND-122).
		if ( depth == 16 )
		{
			png_set_strip_16 (png_ptr);
		}
		else if ( depth != 8 )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "Unsupported PNG bit depth %i.\n", depth);
			return 0;
		}

		// Read the png data
		if ( colortype == PNG_COLOR_TYPE_RGB )
		{
			// Expand RGB -> RGBA
			png_set_add_alpha (png_ptr, 0xff, PNG_FILLER_AFTER);
		}

		png_read_update_info (png_ptr, info_ptr);

		if ( !DF3_PngRowMatches( png_get_rowbytes (png_ptr, info_ptr), (unsigned int)width_ ) )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "Unexpected PNG row stride %zu for width %u.\n",
				(size_t)png_get_rowbytes (png_ptr, info_ptr), (unsigned int)width_);
			return 0;
		}

		// THE PRODUCT WAS COMPUTED IN THIRTY-TWO BITS AND OVERFLOWED. width_,
		// height_ and the 4 are all png_uint_32. 65536 x 16384 are both powers
		// of two - so they pass the only check on shape above - and both inside
		// libpng's own limits, and four times their product is EXACTLY 2^32.
		// Nought bytes are asked for and png_read_image writes four gigabytes
		// into them.
		//
		// The ceiling is the same number the JPEG loader uses, so that the two
		// readers refuse the same pictures.
		const unsigned long long pixelCount =
			(unsigned long long)width_ * (unsigned long long)height_;

		if ( !DF3_PngSizeFits( (unsigned int)width_, (unsigned int)height_ ) )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "PNG is %ux%u, which this engine will not load.\n",
				(unsigned int)width_, (unsigned int)height_);
			return 0;
		}

		// We always assume there are 4 channels. RGB channels are expanded to RGBA when read.
		// NOT THE ZONE, EITHER OF THEM - LOAD-01. R_Malloc is CL_Malloc is one
		// global free list with no lock, and this function has to be callable
		// from a worker. See tr_image_decode.cpp.
		byte *tempData = (byte *) R_ImageAllocPixels (pixelCount * 4ull);
		if ( !tempData )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "Could not allocate enough memory to load the image.");
			return 0;
		}

		// Dynamic array of row pointers, with 'height' elements, initialized to NULL.
		byte **row_pointers = (byte **) R_ImageAllocPixels (sizeof (byte *) * height_);
		if ( !row_pointers )
		{
			R_ImageDecodePrintf (PRINT_ERROR, "Could not allocate enough memory to load the image.");

			R_ImageFreePixels (tempData);

			return 0;
		}

		// Re-set the jmp so that these new memory allocations can be reclaimed
		if ( setjmp (png_jmpbuf (png_ptr)) )
		{
			R_ImageFreePixels (row_pointers);
			R_ImageFreePixels (tempData);
			return 0;
		}

		for ( unsigned int i = 0, j = 0; i < height_; i++, j += 4 )
		{
			row_pointers[i] = tempData + j * width_;
		}

		png_read_image (png_ptr, row_pointers);

		// Finish reading
		png_read_end (png_ptr, nullptr);

		R_ImageFreePixels (row_pointers);

		// Finally assign all the parameters
		*data = tempData;
		*width = width_;
		*height = height_;

		return 1;
	}

	void ReadBytes ( void *dest, size_t len )
	{
		// THE END OF THE BUFFER, THROUGH LIBPNG'S OWN ERROR PATH. png_error
		// longjmps to the setjmp this reader already had, so a truncated or
		// lying file lands where every other libpng refusal lands instead of
		// walking off the heap.
		if ( !DF3_PngReadFits( length, offset, len ) )
		{
			png_error (png_ptr, "PNG chunk asks for more than the file holds");
			return;
		}

		memcpy (dest, buf + offset, len);
		offset += len;
	}

private:
	char *buf;
	size_t length;
	size_t offset;
	png_structp png_ptr;
	png_infop info_ptr;
};

void user_read_data( png_structp png_ptr, png_bytep data, png_size_t length ) {
	png_voidp r = png_get_io_ptr (png_ptr);
	PNGFileReader *reader = (PNGFileReader *)r;
	reader->ReadBytes (data, length);
}

// Loads a PNG image from file.
// The decode, with the file already in memory - LOAD-01. See the long note in
// tr_image_tga.cpp for why the two halves are separated and what still stands
// between this one and a worker thread.
void LoadPNGFromBuffer( const char *filename, byte *buf, long len, byte **data, int *width, int *height )
{
	if ( len < 0 || buf == nullptr )
	{
		return;
	}

	PNGFileReader reader ((char *)buf, (size_t)len);
	reader.Read (data, width, height);
}

void LoadPNG ( const char *filename, byte **data, int *width, int *height )
{
	char *buf = nullptr;
	int len = (int)R_ImageReadFile (filename, (void **)&buf);
	if ( len < 0 || buf == nullptr )
	{
		return;
	}

	LoadPNGFromBuffer( filename, (byte *)buf, len, data, width, height );

	FS_FreeFile( buf );
}
