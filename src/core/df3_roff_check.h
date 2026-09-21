/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_ROFF_CHECK_H
#define DF3_ROFF_CHECK_H

#include <string.h>

/*
FOUR NUMBERS OUT OF A MOTION FILE, NONE OF THEM COMPARED WITH ITS LENGTH.

A .rof is the motion of a scripted object - a lift, a door, a camera - and a
map's ICARUS script names it as a string, so the file arrives in a pk3 with the
map. The loader took four numbers out of its header and checked none of them
against the size of the file it had just read.

WHAT WAS MEASURED, on the shipped loader copied out verbatim:

  four bytes, "ROFF" and nothing else
      READ of size 4 past a 4-byte region - INSIDE G_ValidRoff, the function
      whose whole job is to decide whether the file is valid. The only check
      before it is `len <= 0`, and the header is twelve bytes for version 1
      and twenty for version 2.

  a version 1 header claiming 100000 frames, in a file holding one
      READ of size 12 past a 36-byte region

  the same, claiming a thousand million
      0x59682f000 presented to the allocator. Twenty-four gigabytes.
      count * sizeof(move_rotate_t) is an int multiply by a number from a file.

  version 2, one frame and a hundred note tracks with no data behind them
      READ of size 1 past a 52-byte region. The note walk is
      `strlen(ptr); ptr += strlen(ptr)+1` repeated as many times as the file
      asks for, with no boundary of any kind.

AND THE FRAME COUNT OF VERSION 1 IS A FLOAT out of the file, cast to int with
nothing asked first: a NaN or a 1e30 there is undefined before it becomes
anything else. It is range-checked here in the float domain, where NaN fails
every comparison, and only then converted.

This answers with the numbers that are actually in the file:

    dataOffset  + count * recordSize <= length
    notesOffset + notesBytes         <= length

with notesBytes the size of exactly numNotes terminated strings, walked INSIDE
the file. The multiplication is 64-bit. G_ValidRoff goes away: it checked the
magic, the version and the sign of the count, and all three are here beside the
four that were missing.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

#define DF3_ROFF_HDR1_SIZE		12		/* magic, version, count as a float */
#define DF3_ROFF_HDR2_SIZE		20		/* and frame rate, and note count */
#define DF3_ROFF_REC1_SIZE		24		/* move_rotate_t  - two vec3_t */
#define DF3_ROFF_REC2_SIZE		32		/* move_rotate2_t - and two ints */

typedef struct {
	int		version;
	int		count;			/* frames */
	int		frameRate;		/* version 2 only; 0 on version 1 */
	int		numNotes;		/* version 2 only */
	int		dataOffset;
	int		recordSize;
	int		notesOffset;	/* version 2 only; 0 when there are no notes */
	int		notesBytes;		/* exactly numNotes terminated strings */
} df3RoffInfo_t;

typedef enum {
	DF3_ROFF_OK = 0,
	DF3_ROFF_SHORT,			/* the file does not hold its own header */
	DF3_ROFF_NOT_ROFF,
	DF3_ROFF_BAD_VERSION,
	DF3_ROFF_BAD_COUNT,		/* nothing, negative, NaN, or past what an int holds */
	DF3_ROFF_SHORT_DATA,	/* the frames are not all in the file */
	DF3_ROFF_BAD_NOTES,
	DF3_ROFF_SHORT_NOTES	/* a note track runs off the end of the file */
} df3RoffResult_t;

static int DF3_RoffLE32( const unsigned char *p )
{
	return (int)( (unsigned int)p[0] | ( (unsigned int)p[1] << 8 )
		| ( (unsigned int)p[2] << 16 ) | ( (unsigned int)p[3] << 24 ) );
}

static float DF3_RoffLEFloat( const unsigned char *p )
{
	float			f;
	unsigned int	u = (unsigned int)p[0] | ( (unsigned int)p[1] << 8 )
		| ( (unsigned int)p[2] << 16 ) | ( (unsigned int)p[3] << 24 );

	memcpy( &f, &u, 4 );
	return f;
}

/*
Version 1's frame count, from a float, WITHOUT the undefined conversion.

Three tests and not two, and NaN gets its own. Written as `!( f >= 1.0f )` the
low test does reject a NaN - but so does the high one, so neither could be seen
to fail on its own and one of them was not a check. Asked as `f != f` first, all
three are: remove the NaN line and the cast below is undefined, which is what
the shipped `(int)LittleFloat( header->mCount )` was.
*/
static int DF3_RoffCountFromFloat( float f, long long *out )
{
	if ( f != f ) {
		return 0;
	}
	if ( f < 1.0f ) {
		return 0;
	}
	if ( f > 2147483000.0f ) {
		return 0;
	}
	*out = (long long)f;
	return 1;
}

static df3RoffResult_t DF3_RoffParse( const unsigned char *data, int length, df3RoffInfo_t *out )
{
	long long	len = (long long)length;
	long long	count = 0;
	long long	dataOffset, recordSize, after;
	int			version;

	memset( out, 0, sizeof( *out ) );

	/* The magic, the version and the count are the first twelve bytes of both
	   versions, and the shipped reader read all three with nothing but a
	   `len <= 0` behind it. */
	if ( data == 0 || len < DF3_ROFF_HDR1_SIZE ) {
		return DF3_ROFF_SHORT;
	}
	if ( data[0] != 'R' || data[1] != 'O' || data[2] != 'F' || data[3] != 'F' ) {
		return DF3_ROFF_NOT_ROFF;
	}

	version = DF3_RoffLE32( data + 4 );

	if ( version == 1 ) {
		if ( !DF3_RoffCountFromFloat( DF3_RoffLEFloat( data + 8 ), &count ) ) {
			return DF3_ROFF_BAD_COUNT;
		}
		dataOffset = DF3_ROFF_HDR1_SIZE;
		recordSize = DF3_ROFF_REC1_SIZE;
	} else if ( version == 2 ) {
		if ( len < DF3_ROFF_HDR2_SIZE ) {
			return DF3_ROFF_SHORT;
		}
		count = (long long)DF3_RoffLE32( data + 8 );
		if ( count < 1 ) {
			return DF3_ROFF_BAD_COUNT;
		}
		dataOffset = DF3_ROFF_HDR2_SIZE;
		recordSize = DF3_ROFF_REC2_SIZE;
	} else {
		return DF3_ROFF_BAD_VERSION;
	}

	/* THE MULTIPLY, IN SIXTY-FOUR BITS. In the loader it was an int times a
	   number out of the file, and a thousand million frames came out as
	   twenty-four gigabytes asked of the allocator. */
	after = dataOffset + count * recordSize;
	if ( after > len ) {
		return DF3_ROFF_SHORT_DATA;
	}

	out->version = version;
	out->count = (int)count;
	out->dataOffset = (int)dataOffset;
	out->recordSize = (int)recordSize;

	if ( version == 2 ) {
		int			numNotes = DF3_RoffLE32( data + 16 );
		long long	at = after;
		int			n;

		out->frameRate = DF3_RoffLE32( data + 12 );
		out->numNotes = numNotes;

		if ( numNotes < 0 ) {
			return DF3_ROFF_BAD_NOTES;
		}
		if ( numNotes > 0 ) {
			out->notesOffset = (int)after;

			/* EXACTLY numNotes TERMINATED STRINGS, EACH ONE INSIDE THE FILE.
			   The loader walked with strlen and no boundary at all, so a note
			   count with no note data behind it read to the end of the heap. */
			for ( n = 0; n < numNotes; n++ ) {
				long long start = at;

				while ( at < len && data[at] != 0 ) {
					at++;
				}
				if ( at >= len ) {
					return DF3_ROFF_SHORT_NOTES;
				}
				at++;						/* the terminator */
				(void)start;
			}
			out->notesBytes = (int)( at - after );
		}
	}

	return DF3_ROFF_OK;
}

/*
WHY A FILE WAS REFUSED. The loader said "Invalid .ROF format" for all of it, and
the reasons are not the same kind of thing: a file that is not a ROFF at all is
somebody naming the wrong script, and a file whose note tracks run off the end
is a truncated pk3.
*/
static const char *DF3_RoffReason( df3RoffResult_t r )
{
	switch ( r ) {
		case DF3_ROFF_OK:			return "it is a motion file";
		case DF3_ROFF_SHORT:		return "it is shorter than its own header";
		case DF3_ROFF_NOT_ROFF:		return "it does not begin with ROFF";
		case DF3_ROFF_BAD_VERSION:	return "its version is neither 1 nor 2";
		case DF3_ROFF_BAD_COUNT:	return "its frame count is nothing, negative, or not a number";
		case DF3_ROFF_SHORT_DATA:	return "it declares more frames than the file holds";
		case DF3_ROFF_BAD_NOTES:	return "its note track count is negative";
		case DF3_ROFF_SHORT_NOTES:	return "a note track runs off the end of the file";
	}
	return "it was refused for a reason this list does not have a name for";
}

#endif
