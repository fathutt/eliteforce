/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_SAVED_GAME_CHUNK_H
#define DF3_SAVED_GAME_CHUNK_H

#include <stdint.h>

/*
THE CHUNK HEADER IS SOMEBODY ELSE'S, AND NOTHING LOOKED AT IT.

SavedGame::read_chunk takes two 32-bit lengths out of a .sav and hands BOTH to
std::vector::resize before a single byte of payload has been read. Twenty-four
bytes of file ask for four gigabytes, twice, and neither number is compared
with anything at all. A .sav is a file players send each other.

THE BOUND EXISTED THE WHOLE TIME AND WAS THROWN AWAY IN ONE LINE. In open():

    static_cast<void>(::FS_FOpenFileRead( path, &file_handle_, qtrue ));

FS_FOpenFileRead returns the length of the file.

THREE THINGS, and none of them changes what a correct file does.

  * The length is kept, and a chunk that declares more than the file holds is
    an error message rather than an allocation.

  * A COMPRESSED CHUNK NAMES ITS DECODED SIZE SEPARATELY FROM ITS STREAM, so
    "it fits in the file" is not enough: eight bytes of stream cannot become
    four thousand. DF3_RleMaxDecodedSize is the ceiling of the coding itself -
    a run costs two bytes of stream and yields at most 127 - and it is
    REACHABLE, which is why it is a measurement and not a guess: a stream of
    nothing but maximum runs decodes to exactly that.

  * The sign of the declared size is read FROM ITS BIT, not from a signed
    negation. The old writing, -static_cast<int32_t>(size), is signed overflow
    for 0x80000000 - no behaviour at all. Not a theory: putting that line back
    stops the test with "negation of -2147483648 cannot be represented".

The byte total below is the same expression read_chunk has always compared its
own count of bytes read against, so the bound and the check are said in one
place instead of two.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

/* THE TOP BIT SAYS COMPRESSED. Read as a bit; the shipped code negated it. */
#define DF3_SG_COMPRESSED_BIT	0x80000000u

static int DF3_SgChunkIsCompressed( uint32_t declared )
{
	return ( declared & DF3_SG_COMPRESSED_BIT ) != 0;
}

/*
The declared size of the DATA, with the compression bit taken off.

Two's complement negation of a value with only the top bit set is the same
value, so this is what the shipped `-static_cast<int32_t>(size)` computed for
every input where it computed anything at all - and it computes it for
0x80000000 as well, where that expression has no behaviour.
*/
static uint32_t DF3_SgChunkDataSize( uint32_t declared )
{
	if ( !DF3_SgChunkIsCompressed( declared ) ) {
		return declared;
	}
	return (uint32_t)( 0u - declared );
}

/*
The most a run-length stream of this many bytes can decode to.

A run is two bytes of stream - a count and a value - and the count is at most
127. Reachable exactly: a stream of nothing but maximum runs.
*/
static long long DF3_RleMaxDecodedSize( long long streamBytes )
{
	if ( streamBytes < 0 ) {
		return 0;
	}
	return ( streamBytes / 2 ) * 127;
}

/*
How many bytes of file read_chunk consumes for a chunk of this shape. In 64
bits: every term is a number out of the file, and the shipped total was an int.

    id + declared size                                  8
    compressed only: the stream length                  4
    the payload                             stream or data
    the checksum of the payload                         4

One framing for both games since format 17. Before it an Outcast chunk
carried its checksum ahead of the payload and Raven's 0x1234ABCD after it.
*/
static long long DF3_SgChunkBytes( int isCompressed,
	uint32_t dataSize, uint32_t compressedSize )
{
	long long	total = 8;

	if ( isCompressed ) {
		total += 4;
		total += (long long)compressedSize;
	} else {
		total += (long long)dataSize;
	}
	total += 4;
	return total;
}

/*
Can a chunk of this shape be in a file with this many bytes left?

bytesLeft counts from the START of the chunk header, which is where read_chunk
is when it asks.
*/
static int DF3_SgChunkFits( int isCompressed,
	uint32_t dataSize, uint32_t compressedSize, long long bytesLeft )
{
	if ( bytesLeft < 0 ) {
		return 0;
	}
	if ( DF3_SgChunkBytes( isCompressed, dataSize, compressedSize ) > bytesLeft ) {
		return 0;
	}
	/* AND THE DECODED SIZE AGAINST WHAT THE STREAM CAN POSSIBLY YIELD. */
	if ( isCompressed
		&& (long long)dataSize > DF3_RleMaxDecodedSize( (long long)compressedSize ) ) {
		return 0;
	}
	return 1;
}

#endif
