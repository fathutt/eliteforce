/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// Reading a Targa, with the file's length in hand.

#include <stddef.h>

// The header is 18 bytes and nothing shorter is a Targa.
#define TGA_HEADER_BYTES	18

typedef struct {
	int		width, height;
	int		planes;			// bits per pixel in the file: 8, 24 or 32
	int		imageType;		// 2 = truecolour, 3 = greyscale, 10 = RLE truecolour
	int		scanOrder;		// the direction bits, masked: 0x00, 0x10, 0x20 or 0x30
	size_t	pixelOffset;	// first byte of pixel data, past the header and the id field
	size_t	outBytes;		// width * height * 4, what TGA_Decode writes
} tgaImage_t;

// Read and check the header. Answers NULL when the file can be decoded, or a
// message saying why not. Nothing is written to data.
const char *TGA_ReadHeader( const unsigned char *data, size_t len, tgaImage_t *out );

// Decode into out, which must be info->outBytes long, from the same data and
// len the header was read from. Answers NULL, or a message.
const char *TGA_Decode( const unsigned char *data, size_t len,
	const tgaImage_t *info, unsigned char *out );
