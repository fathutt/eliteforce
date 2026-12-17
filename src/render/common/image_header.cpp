/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "image_header.h"

#include <string.h>

static unsigned int Read16BE( const unsigned char *p )
{
	return ( (unsigned int)p[0] << 8 ) | (unsigned int)p[1];
}

static unsigned int Read16LE( const unsigned char *p )
{
	return ( (unsigned int)p[1] << 8 ) | (unsigned int)p[0];
}

static unsigned int Read32BE( const unsigned char *p )
{
	return ( (unsigned int)p[0] << 24 ) | ( (unsigned int)p[1] << 16 ) |
		( (unsigned int)p[2] << 8 ) | (unsigned int)p[3];
}

static unsigned int Read32LE( const unsigned char *p )
{
	return ( (unsigned int)p[3] << 24 ) | ( (unsigned int)p[2] << 16 ) |
		( (unsigned int)p[1] << 8 ) | (unsigned int)p[0];
}

/*
KTX2 v2.0 (AST-35). Twelve-byte identifier followed by little-endian header
fields (80 bytes total before the mip level index):
  12: vkFormat
  20: pixelWidth
  24: pixelHeight
  28: pixelDepth   (must be 0 for 2D textures)
  32: layerCount   (0 or 1 for non-array 2D)
  36: faceCount    (must be 1 for 2D; 6 is a cubemap)
*/
static const unsigned char ktx2Signature[12] = {
	0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'
};

static int Ktx2Size( const unsigned char *data, size_t len, int *width, int *height )
{
	unsigned int	vkFormat, w, h, depth, layers, faces;

	if ( len < 12 || memcmp( data, ktx2Signature, 12 ) != 0 ) {
		return 0;
	}

	if ( len < 80 ) {
		return 0;				// recognised but truncated
	}

	vkFormat = Read32LE( data + 12 );
	w        = Read32LE( data + 20 );
	h        = Read32LE( data + 24 );
	depth    = Read32LE( data + 28 );
	layers   = Read32LE( data + 32 );
	faces    = Read32LE( data + 36 );

	if ( vkFormat == 0 || w == 0 || h == 0 || w > 16384 || h > 16384 ) {
		return 0;
	}
	if ( depth != 0 || faces != 1 || layers > 1 ) {
		return 0;
	}

	*width = (int)w;
	*height = (int)h;
	return 1;
}

/*
PNG. Eight bytes of signature, then a chunk header of a four-byte length and a
four-byte type, and the first chunk is required by the format to be IHDR: width
and height as big-endian thirty-two bit numbers.
*/
static const unsigned char pngSignature[8] = {
	0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A
};

static int PngSize( const unsigned char *data, size_t len, int *width, int *height )
{
	unsigned int	w, h;

	if ( len < 8 || memcmp( data, pngSignature, 8 ) != 0 ) {
		return 0;
	}

	// 8 signature + 4 length + 4 type + 4 width + 4 height
	if ( len < 24 ) {
		return 0;				// recognised but truncated
	}

	if ( memcmp( data + 12, "IHDR", 4 ) != 0 ) {
		return 0;
	}

	w = Read32BE( data + 16 );
	h = Read32BE( data + 20 );

	// The format's own limit is 2^31-1, which no decoder here would survive.
	// Anything this large is a file that is not what it says it is.
	if ( w == 0 || h == 0 || w > 65535 || h > 65535 ) {
		return 0;
	}

	*width = (int)w;
	*height = (int)h;
	return 1;
}

/*
JPEG. A marker walk. Every marker is 0xFF followed by a code; the standalone
ones carry nothing, and the rest are followed by a big-endian length that
INCLUDES the two bytes of the length itself. The frame headers - SOF0 through
SOF15, minus the three codes in that range that are not frame headers - carry
precision, then height, then width.

Walking rather than guessing an offset, because the frame header is behind any
number of application and comment segments, and a photo's EXIF block alone can
be sixty kilobytes.
*/
static int JpegIsFrameHeader( unsigned char marker )
{
	if ( marker < 0xC0 || marker > 0xCF ) {
		return 0;
	}

	// C4 is a Huffman table, C8 is reserved, CC is an arithmetic coding table.
	// The other thirteen are frame headers, and all of them carry the size in
	// the same place.
	if ( marker == 0xC4 || marker == 0xC8 || marker == 0xCC ) {
		return 0;
	}

	return 1;
}

static int JpegSize( const unsigned char *data, size_t len, int *width, int *height )
{
	size_t	at;

	if ( len < 2 || data[0] != 0xFF || data[1] != 0xD8 ) {
		return 0;
	}

	at = 2;
	while ( at + 1 < len ) {
		unsigned char	marker;
		unsigned int	segment;

		// Fill bytes: any number of 0xFF may precede a marker code.
		if ( data[at] != 0xFF ) {
			return 0;			// not where a marker should be
		}
		while ( at < len && data[at] == 0xFF ) {
			at++;
		}
		if ( at >= len ) {
			return 0;
		}

		marker = data[at];
		at++;

		// Standalone markers carry no segment: the restart markers, start of
		// image, end of image, and the one-byte TEM.
		if ( ( marker >= 0xD0 && marker <= 0xD9 ) || marker == 0x01 ) {
			continue;
		}

		if ( at + 1 >= len ) {
			return 0;
		}

		segment = Read16BE( data + at );
		// Defensive, like the bound below it, and for a reason worth recording:
		// a length under two leaves the walk standing on one of the two bytes
		// of the length itself - 0x00 or 0x01 - and neither begins a marker, so
		// the walk stops on the next turn regardless. It is a guard on intent.
		if ( segment < 2 ) {
			return 0;
		}

		if ( JpegIsFrameHeader( marker ) ) {
			unsigned int	w, h;

			// length(2) precision(1) height(2) width(2)
			if ( segment < 7 || at + 7 > len ) {
				return 0;		// recognised but truncated
			}

			h = Read16BE( data + at + 3 );
			w = Read16BE( data + at + 5 );

			if ( w == 0 || h == 0 ) {
				return 0;
			}

			*width = (int)w;
			*height = (int)h;
			return 1;
		}

		// DEFENSIVE RATHER THAN LOAD-BEARING, and it is worth saying which is
		// which. A segment that runs off the end leaves `at` past `len`, and
		// the loop condition ends the walk on its own - the mutation that
		// removes this line changes no answer the test can see. It stays
		// because the walk's correctness should not depend on a bound checked
		// somewhere else, but it is not what refuses a malformed file.
		if ( at + segment > len ) {
			return 0;
		}
		at += segment;
	}

	return 0;
}

/*
TARGA. Eighteen bytes of fields and NO magic number, so this is a guess that has
to be checked: it is tried last, and only when every field is one a Targa could
hold.

    0  id length
    1  colour map type    0 or 1
    2  image type         1,2,3 and their run-length coded twins 9,10,11
   12  width              little-endian
   14  height
   16  bits per pixel     8, 15, 16, 24, 32
   17  descriptor
*/
static int TgaSize( const unsigned char *data, size_t len, int *width, int *height )
{
	unsigned int	w, h;
	unsigned char	colourMapType, imageType, bits;

	if ( len < 18 ) {
		return 0;
	}

	colourMapType = data[1];
	imageType = data[2];
	bits = data[16];

	if ( colourMapType > 1 ) {
		return 0;
	}

	switch ( imageType ) {
		case 1: case 2: case 3:
		case 9: case 10: case 11:
			break;
		default:
			return 0;
	}

	switch ( bits ) {
		case 8: case 15: case 16: case 24: case 32:
			break;
		default:
			return 0;
	}

	w = Read16LE( data + 12 );
	h = Read16LE( data + 14 );

	if ( w == 0 || h == 0 ) {
		return 0;
	}

	*width = (int)w;
	*height = (int)h;
	return 1;
}

df3ImageHeaderFormat_t DF3_ImageHeaderSize(
	const unsigned char *data, size_t len, int *width, int *height )
{
	int	w = 0, h = 0;

	if ( data == nullptr || len == 0 || width == nullptr || height == nullptr ) {
		return DF3_IMGHDR_NONE;
	}

	// The two with a signature first, so that a Targa's field guess never gets
	// the chance to answer for a file that says what it is.
	//
	// As it happens neither a PNG nor a JPEG could pass the Targa test anyway -
	// both have a second byte far above the one a colour map type can hold - so
	// reordering these changes no answer, and the test says so. The order is
	// here for the next format that is added, not for these two.
	if ( Ktx2Size( data, len, &w, &h ) ) {
		*width = w;
		*height = h;
		return DF3_IMGHDR_KTX2;
	}

	if ( PngSize( data, len, &w, &h ) ) {
		*width = w;
		*height = h;
		return DF3_IMGHDR_PNG;
	}

	if ( JpegSize( data, len, &w, &h ) ) {
		*width = w;
		*height = h;
		return DF3_IMGHDR_JPG;
	}

	if ( TgaSize( data, len, &w, &h ) ) {
		*width = w;
		*height = h;
		return DF3_IMGHDR_TGA;
	}

	return DF3_IMGHDR_NONE;
}
