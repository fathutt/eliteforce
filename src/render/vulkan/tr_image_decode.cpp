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


// COMPLAINTS FROM A THREAD THAT MUST NOT PRINT.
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
