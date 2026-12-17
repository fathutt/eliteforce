/*
===========================================================================
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// The run-length coding a savegame chunk is stored in.

#include <stddef.h>

// Decode srcLen bytes into exactly dstLen bytes. Answers false when the input
// runs out, when it asks to write more than dstLen, or when it contains a zero
// count - in which case dst holds whatever was decoded before that point and
// nothing outside it has been touched.
bool RLE_Decode( const unsigned char *src, size_t srcLen,
	unsigned char *dst, size_t dstLen );

// The largest an encoding of srcLen bytes can be, which is what the encoder's
// output buffer has to be sized to.
size_t RLE_MaxEncodedSize( size_t srcLen );

// Encode srcLen bytes. Answers the number of bytes written, or 0 when dstLen is
// smaller than RLE_MaxEncodedSize( srcLen ).
size_t RLE_Encode( const unsigned char *src, size_t srcLen,
	unsigned char *dst, size_t dstLen );
