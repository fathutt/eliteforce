/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// tr_image_decode.cpp - what a picture decoder is allowed to touch - LOAD-01.
//
// The measurement that produced this file: a retail load spends 3578 ms
// decoding 708 pictures on one thread, which is 37% of the whole load - tga 625
// over 159 files, jpg 2464 over 491, png 407 over 58. Spread across three
// formats and seven hundred files, so the answer is more than one at a time,
// not one faster decoder.
//
// The seam was cut first: LoadTGAFromBuffer, LoadPNGFromBuffer and
// LoadJPGFromBuffer decode a buffer somebody else read, because the filesystem
// in this engine is not thread-safe and reading has to stay on the main thread.
// Then the decoders still could not move, for two reasons that are both here:
//
//   THE ALLOCATOR. Every one of them took its output from R_Malloc, which is
//   CL_Malloc, which is the zone - a single global free list with no lock. Two
//   decoders on two threads is a corrupted heap, and not immediately: the
//   damage shows up in whatever allocates next.
//
//   THE CONSOLE. A malformed file makes a decoder print, and Com_Printf writes
//   into a shared console buffer with no lock either. Rare is not safe; it is
//   just hard to reproduce.
//
// So: pixels come from plain malloc, and complaints go into a buffer the thread
// that started the decode owns, replayed on the main thread when it collects
// the result. Nothing a decoder does now reaches a global.
//
// WHY NOT A LOCKED ZONE. Because the zone is not only the pictures - it is
// every allocation the engine makes, and a lock around all of it to let three
// decoders run is a lock the whole engine then waits on. malloc is already
// thread-safe on every platform this builds for, and a decoded picture lives
// for a few milliseconds between the decoder and the upload, which is exactly
// what malloc is for and exactly what a tagged zone is not.

#include "../../server/exe_headers.h"

#include "tr_common.h"

#include "decode_sink.h"

#include <stdlib.h>
#include <stdarg.h>

#include <atomic>

// How many bytes of decoded picture are outstanding. Not a debug counter: a
// decode that is never collected leaks the whole picture, and a picture is
// megabytes. R_ImagePixelBytes is what a test asserts on.
static std::atomic<long long>	tr_pixelBytes( 0 );
static std::atomic<int>			tr_pixelBlocks( 0 );

// The size is kept in front of the block so the counter can be decremented
// without the caller having to remember how big it was. Sixteen bytes rather
// than eight so that the pixels stay sixteen-aligned, which the resamplers and
// anything the compiler vectorises would rather have.
#define	DF3_PIXEL_PREFIX	16

void *R_ImageAllocPixels( size_t bytes )
{
	byte	*block;

	if ( bytes == 0 || bytes > 0x7fffffffull ) {
		return nullptr;
	}

	block = (byte *)malloc( bytes + DF3_PIXEL_PREFIX );
	if ( block == nullptr ) {
		return nullptr;
	}

	*(long long *)block = (long long)bytes;

	tr_pixelBytes += (long long)bytes;
	tr_pixelBlocks += 1;

	return block + DF3_PIXEL_PREFIX;
}

void R_ImageFreePixels( void *p )
{
	byte	*block;

	if ( p == nullptr ) {
		return;
	}

	block = (byte *)p - DF3_PIXEL_PREFIX;

	tr_pixelBytes -= *(long long *)block;
	tr_pixelBlocks -= 1;

	free( block );
}

long long R_ImagePixelBytes( void )
{
	return tr_pixelBytes.load();
}

int R_ImagePixelBlocks( void )
{
	return tr_pixelBlocks.load();
}


/*
COMPLAINTS FROM A THREAD THAT MUST NOT PRINT.

A sink is installed by whoever runs a decode off the main thread, and removed
before that thread does anything else. With no sink installed this is
CL_RefPrintf and nothing has changed, which is what keeps the single-threaded
path exactly as it was.

Each record is one byte of print level PLUS ONE, followed by a NUL-terminated
string, so a warning stays a warning when it is replayed. Plus one because
PRINT_ALL is nought: stored as it comes, the commonest level in the engine would
terminate the buffer in front of its own message and every record after it would
be lost. A message that does not fit is dropped and the sink says so once - a
diagnostic that silently truncates is worse than one that admits it ran out of
room.
*/
static thread_local df3DecodeSink_t	tr_sink;

void R_ImageDecodeSinkBegin( char *buf, int size )
{
	DF3_SinkBegin( &tr_sink, buf, size );
}

void R_ImageDecodeSinkEnd( void )
{
	const int	dropped = DF3_SinkDropped( &tr_sink );

	// Said once, in the buffer itself, so that it arrives with the messages it
	// is about rather than on its own at some later moment. If even this does
	// not fit there is nothing honest left to do.
	if ( dropped > 0 ) {
		char	note[64];

		Com_sprintf( note, sizeof( note ), "(%i decoder message(s) did not fit)\n", dropped );
		DF3_SinkAdd( &tr_sink, PRINT_ALL, note );
	}

	tr_sink.buf = nullptr;
	tr_sink.size = 0;
	tr_sink.used = 0;
	tr_sink.dropped = 0;
}

void QDECL R_ImageDecodePrintf( int level, const char *fmt, ... )
{
	va_list	argptr;
	char	text[1024];

	va_start( argptr, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );

	if ( tr_sink.buf == nullptr ) {
		CL_RefPrintf( level, "%s", text );
		return;
	}

	DF3_SinkAdd( &tr_sink, level, text );
}

void R_ImageDecodeSinkReplay( const char *buf )
{
	const char	*next;
	int			level = PRINT_ALL;
	const char	*text = DF3_SinkFirst( buf, &level, &next );

	while ( text != nullptr ) {
		CL_RefPrintf( level, "%s", text );
		text = DF3_SinkFirst( next, &level, &next );
	}
}
