/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

/*
WHAT A DECODER SAYS WHEN IT IS NOT ALLOWED TO SPEAK - LOAD-01.

A picture decoder complains about malformed files, and Com_Printf writes into a
shared console buffer with no lock. Rare is not safe; it is only hard to
reproduce. So a worker installs one of these, decodes into it, and the main
thread replays it when it collects the picture: the messages arrive in one
piece, in the order that thread produced them, next to the file that caused
them.

NO ENGINE HEADERS ON PURPOSE. The encoding is the part with somewhere to hide -
one byte of level in front of each record, and a nought byte after the last -
and a header that includes exe_headers.h cannot be compiled by a test. This one
is string.h and nothing else, so tests/decode_sink_test.cpp asks it directly.

THE LEVEL IS STORED PLUS ONE. PRINT_ALL is nought and it is the commonest level
in the engine; stored as it comes, it would terminate the buffer in front of its
own message and every record after it would be lost. The reader subtracts.
*/

#include <string.h>

typedef struct {
	char	*buf;
	int		size;
	int		used;
	int		dropped;	// records that did not fit
} df3DecodeSink_t;

static inline void DF3_SinkBegin( df3DecodeSink_t *s, char *buf, int size )
{
	s->buf = buf;
	s->size = size;
	s->used = 0;
	s->dropped = 0;

	if ( buf != nullptr && size > 0 ) {
		buf[0] = '\0';
	}
}

// 1 if the record was stored, 0 if it did not fit. A level outside one byte is
// refused rather than truncated into somebody else's level.
static inline int DF3_SinkAdd( df3DecodeSink_t *s, int level, const char *text )
{
	int	len;

	if ( s->buf == nullptr || text == nullptr || level < 0 || level > 254 ) {
		s->dropped++;
		return 0;
	}

	len = (int)strlen( text );

	// one byte of level, the text, its terminator, and the terminator of the
	// record that would follow it.
	if ( s->used + 1 + len + 2 > s->size ) {
		s->dropped++;
		return 0;
	}

	s->buf[s->used++] = (char)( level + 1 );
	memcpy( s->buf + s->used, text, (size_t)len + 1 );
	s->used += len + 1;
	s->buf[s->used] = '\0';

	return 1;
}

// How many records were dropped, so the caller can say so once rather than
// pretend the diagnostic was complete.
//
// IT DOES NOT TERMINATE ANYTHING, and it used to. The buffer is legible after
// every single call above - Begin writes the nought and so does every Add - so
// a terminator here could not be the one that made the difference, and a line
// that cannot matter is a line the next reader has to prove cannot matter.
// Removed after a mutation run: deleting it broke no check, which is the
// evidence, not the argument.
static inline int DF3_SinkDropped( const df3DecodeSink_t *s )
{
	return s->dropped;
}

/*
Walking what was written. `p` starts at the buffer; the level of the record it
points at comes back in *level, the return is the text, and the next call takes
the value left in *next. NULL ends it.

    int level;
    const char *next;
    const char *text = DF3_SinkFirst( buf, &level, &next );
    while ( text ) { print( level, text ); text = DF3_SinkFirst( next, &level, &next ); }
*/
static inline const char *DF3_SinkFirst( const char *p, int *level, const char **next )
{
	const char	*text;

	if ( p == nullptr || *p == '\0' ) {
		*next = nullptr;
		return nullptr;
	}

	*level = (int)(unsigned char)*p - 1;
	text = p + 1;
	*next = text + strlen( text ) + 1;

	return text;
}
