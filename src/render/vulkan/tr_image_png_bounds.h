/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef TR_IMAGE_PNG_BOUNDS_H
#define TR_IMAGE_PNG_BOUNDS_H

#include <stddef.h>

/*
THE TWO DECISIONS THE PNG READER HAD TO MAKE AND DID NOT.

    void ReadBytes( void *dest, size_t len )
    {
        memcpy( dest, buf + offset, len );
        offset += len;
    }

That was the whole of how libpng got its bytes, and there is nothing in it to
stop. PNGFileReader was constructed FROM A POINTER AND NOTHING ELSE: LoadPNG
reads the length one line above out of FS_ReadFile and did not pass it. How far
past the end of the buffer the engine reads is decided by the four-byte chunk
lengths in the file - a read past the heap from any .png in any pk3.

AND THE ALLOCATION OVERFLOWED. The output was asked for as
width_ * height_ * 4, all three png_uint_32, so the product is computed in
thirty-two bits. 65536 x 16384 are BOTH POWERS OF TWO - which is the only check
this reader makes on shape - both inside libpng's own limits, and four times
their product is exactly 2^32. Nought bytes are requested and png_read_image
writes four gigabytes into them.

They are here rather than in the .cpp so that the test can ask the same two
functions the engine asks, instead of a copy of them.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

/* The most pixels either image reader will accept. The JPEG loader's number,
   so that the two refuse the same pictures. */
#define DF3_PNG_MAX_PIXELS		0x1FFFFFFFull

/* Maximum width or height accepted by libpng user limits (FND-122). */
#define DF3_PNG_MAX_DIM			16384u

/*
Can len bytes be handed out from offset, in a buffer of length? Every term is
size_t, and `offset + len` would wrap - so the question is asked as a
subtraction that cannot.
*/
static int DF3_PngReadFits( size_t length, size_t offset, size_t len )
{
	if ( len > length ) {
		return 0;
	}
	if ( offset > length - len ) {
		return 0;
	}
	return 1;
}

/* An image of this many pixels, allocated at four bytes each, in 64 bits. */
static int DF3_PngSizeFits( unsigned int width, unsigned int height )
{
	unsigned long long	pixels = (unsigned long long)width * (unsigned long long)height;

	if ( pixels == 0 ) {
		return 0;
	}
	if ( pixels > DF3_PNG_MAX_PIXELS ) {
		return 0;
	}
	return 1;
}

/* After libpng transforms (strip_16 + RGB->RGBA), every decoded row must fit
   exactly width * 4 bytes (FND-122). */
static int DF3_PngRowMatches( size_t rowbytes, unsigned int width )
{
	return ( width > 0u && rowbytes == (size_t)width * 4u ) ? 1 : 0;
}

#endif
