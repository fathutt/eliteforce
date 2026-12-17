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

#include "tr_image_tga_decode.h"

// Reading the file, and nothing else.
//
// Everything that used to be here - the header struct cast over the buffer, the
// scan-order switch, the two pixel loops - is in tr_image_tga_decode.cpp now,
// which takes a pointer and a length and can therefore be handed a malformed
// file by a test. It could not be, before: the parsing was wrapped around
// FS_ReadFile at one end and Com_Error at the other, so the only way to ask
// what it did with a bad Targa was to run the game with one. See that file for
// what it did.
//
// A malformed image is a warning and no picture, not a dropped level. The
// caller already handles no picture - that is what a missing file gives it -
// and every caller of R_LoadImage checks. Com_Error( ERR_DROP ) here meant one
// bad texture in one pk3 threw the player back to the menu, with the file named
// in a message the level load had already scrolled past.

/*
THE DECODE, WITH THE FILE ALREADY IN MEMORY - LOAD-01.

Split out so that reading and decoding can happen in different places. Measured
on a retail load: 708 pictures, 3578 ms, and it is spread evenly across the three
formats rather than sitting in one slow decoder - tga 625 ms over 159 files, jpg
2464 over 491, png 407 over 58. So the answer is to decode more than one at a
time, and the first thing in the way of that is a decoder that opens its own
file: the filesystem in this engine is not thread-safe.

Reading stays where it always was, on the caller's thread. Only this half can
move, and it does not move yet - this is the seam, not the threading.

WHAT USED TO HOLD IT BACK, and no longer does: R_Malloc here was the zone
allocator, which is one global free list with no lock, and CL_RefPrintf writes
into a shared console buffer with no lock either. Both are gone - the pixels
come from R_ImageAllocPixels and the complaints go to R_ImageDecodePrintf, which
is CL_RefPrintf until a worker installs a sink. Nothing below reaches a global
any more, which is what makes this function callable from a thread.
*/
void LoadTGAFromBuffer( const char *name, byte *buffer, long len, byte **pic, int *width, int *height )
{
	tgaImage_t	info;
	const char	*bad;

	*pic = nullptr;

	if ( !buffer || len < 0 ) {
		return;
	}

	bad = TGA_ReadHeader( (const unsigned char *)buffer, (size_t)len, &info );
	if ( bad ) {
		R_ImageDecodePrintf( PRINT_ALL, S_COLOR_YELLOW "LoadTGA: %s: %s\n", name, bad );
		return;
	}

	byte *pRGBA = (byte *)R_ImageAllocPixels( info.outBytes );
	if ( pRGBA == nullptr ) {
		R_ImageDecodePrintf( PRINT_ALL, S_COLOR_YELLOW "LoadTGA: %s: out of memory for %u bytes\n",
			name, (unsigned int)info.outBytes );
		return;
	}

	bad = TGA_Decode( (const unsigned char *)buffer, (size_t)len, &info, (unsigned char *)pRGBA );
	if ( bad ) {
		// The picture is kept. A file that ends early has decoded as much as it
		// carried and the rest is transparent black, which is a better answer
		// than no texture at all for the one case this is likely to be: a
		// download or an archive that lost its tail.
		R_ImageDecodePrintf( PRINT_ALL, S_COLOR_YELLOW "LoadTGA: %s: %s\n", name, bad );
	}

	if ( width ) {
		*width = info.width;
	}
	if ( height ) {
		*height = info.height;
	}
	*pic = pRGBA;
}

void LoadTGA ( const char *name, byte **pic, int *width, int *height)
{
	byte	*buffer = nullptr;
	long	len;

	*pic = nullptr;

	len = R_ImageReadFile( name, (void **)&buffer );
	if ( !buffer ) {
		return;
	}

	LoadTGAFromBuffer( name, buffer, len, pic, width, height );

	FS_FreeFile( buffer );
}
