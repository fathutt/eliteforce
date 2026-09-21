/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_WAV_PARSE_H
#define DF3_WAV_PARSE_H

/*
THE .wav HEADER, WALKED WITH A BOUND, AND A SAMPLE COUNT THAT IS NOT A PROMISE.

Every sound in this game arrives inside a pk3, and the reader that took it apart
was still Quake 2's: five file-scope globals, a chunk walk whose only boundary
was "the cursor is not past the end yet", and a caller that believed the header
about how many samples were there.

WHAT WAS MEASURED on the shipped reader, copied out verbatim with its two engine
calls stubbed, on files a few dozen bytes long, in heap regions of exactly their
size so that asan is the judge and not this comment:

  "RIFF" and nothing else, 4 bytes
      heap-buffer-overflow, READ of size 1, 0 bytes after a 4-byte region, in
      GetLittleLong from FindNextChunk. The guard is `data_p >= iff_end` and the
      very next thing it does is read eight bytes.

  bits per sample = 0
      runtime error: division by zero, at `GetLittleLong() / info.width`.

  a chunk length of 0x7fffffff
      runtime error: signed integer overflow, 2147483647 + 1, in the round up to
      an even boundary `(iff_chunk_len + 1) & ~1`. The cursor afterwards points
      BELOW the buffer.

THE FOURTH NEEDS NO BROKEN FILE, only a dishonest header. The sample count was
the data chunk's declared length divided by the width and was compared with
nothing at all; ResampleSfx then reads exactly that many samples out of the file.
As with the BSP lamps, the JPEG handler and the PNG reader before it, THE BOUND
WAS ALREADY IN THE CALLER'S HAND and did not travel the one line down.

So this header takes a pointer and a length, keeps no globals, does its chunk
arithmetic in 64 bits where a 32-bit length from a file cannot overflow it, and
guarantees one thing about every file it accepts:

    0 <= dataofs && dataofs + samples * width <= length

The data chunk is CLAMPED to what the file actually holds rather than refused:
a truncated sound then plays short, which is what it is, instead of vanishing.

TWO THINGS WENT AWAY WITH THE OLD READER AND BOTH LOOKED LIKE CODE. DumpChunks,
reachable from a single commented-out line and walking the file with no bound at
all; and a loop-length check sitting below a memset of the whole struct and above
the only assignment to that field, which therefore could not fire once.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

typedef struct {
	int			format;
	int			rate;
	int			width;			/* bytes per sample, 1 or 2 */
	int			channels;
	int			samples;		/* data bytes / width, as the caller has always meant it */
	int			dataofs;		/* the data chunk's payload, from the start of the file */
} df3WavInfo_t;

typedef enum {
	DF3_WAV_OK = 0,
	DF3_WAV_NO_RIFF,			/* shorter than a RIFF header, or not one */
	DF3_WAV_NOT_WAVE,			/* a RIFF of some other form */
	DF3_WAV_NO_FMT,
	DF3_WAV_SHORT_FMT,			/* the fmt chunk does not hold its own 16 bytes */
	DF3_WAV_NOT_PCM,
	DF3_WAV_BAD_WIDTH,			/* bits per sample not 8 or 16 - and 0 divided */
	DF3_WAV_BAD_RATE,
	DF3_WAV_BAD_CHANNELS,
	DF3_WAV_NO_DATA,
	DF3_WAV_EMPTY				/* a data chunk with no whole sample in the file */
} df3WavResult_t;

/* Sixteen bits, little endian, from a place the caller has already bounded. */
static int DF3_WavLE16( const unsigned char *p )
{
	return (int)p[0] | ( (int)p[1] << 8 );
}

/*
Thirty-two bits, little endian, INTO A 64-BIT SIGNED VALUE. The shipped reader
built this in an int, so a length with the top bit set came out negative and was
rejected by a sign test; here 0xffffffff is four thousand million and is rejected
by the bound instead, which is the same answer for a better reason and leaves no
arithmetic that can overflow.
*/
static long long DF3_WavLE32( const unsigned char *p )
{
	return (long long)( (unsigned long long)p[0]
		| ( (unsigned long long)p[1] << 8 )
		| ( (unsigned long long)p[2] << 16 )
		| ( (unsigned long long)p[3] << 24 ) );
}

static int DF3_WavIs( const unsigned char *p, const char *id )
{
	return p[0] == (unsigned char)id[0] && p[1] == (unsigned char)id[1]
		&& p[2] == (unsigned char)id[2] && p[3] == (unsigned char)id[3];
}

/*
Find a chunk by name in [start, length). Returns the offset of its PAYLOAD and
writes the declared payload length, or -1.

A chunk header is eight bytes, so the walk stops when eight bytes do not remain;
that single condition is what the shipped `data_p >= iff_end` was trying to be
and was short by seven. The step to the next chunk is done in 64 bits, so a
length of 0xffffffff walks off the end of the file and ends the loop instead of
wrapping the cursor below the buffer.

The payload of a chunk that is STEPPED OVER is deliberately not required to be
inside the file: only the chunk that is returned is used, and the caller bounds
what it reads out of that.
*/
static long long DF3_WavFindChunk( const unsigned char *wav, long long length,
	long long start, const char *id, long long *payloadLen )
{
	long long at = start;

	while ( at + 8 <= length ) {
		long long len = DF3_WavLE32( wav + at + 4 );

		if ( DF3_WavIs( wav + at, id ) ) {
			*payloadLen = len;
			return at + 8;
		}

		at += 8 + ( ( len + 1 ) & ~(long long)1 );
	}

	return -1;
}

static df3WavResult_t DF3_WavParse( const unsigned char *wav, int length, df3WavInfo_t *out )
{
	long long		len = (long long)length;
	long long		fmtAt, fmtLen, dataAt, dataLen, avail;
	int				bits;

	out->format = 0;
	out->rate = 0;
	out->width = 0;
	out->channels = 0;
	out->samples = 0;
	out->dataofs = 0;

	if ( wav == 0 || len < 12 || !DF3_WavIs( wav, "RIFF" ) ) {
		return DF3_WAV_NO_RIFF;
	}
	if ( !DF3_WavIs( wav + 8, "WAVE" ) ) {
		return DF3_WAV_NOT_WAVE;
	}

	fmtAt = DF3_WavFindChunk( wav, len, 12, "fmt ", &fmtLen );
	if ( fmtAt < 0 ) {
		return DF3_WAV_NO_FMT;
	}
	/* Sixteen bytes are read out of it below, so sixteen bytes have to be both
	   declared and present. A file that declares them and then ends is the
	   truncation the old reader read past. */
	if ( fmtLen < 16 || fmtAt + 16 > len ) {
		return DF3_WAV_SHORT_FMT;
	}

	out->format = DF3_WavLE16( wav + fmtAt );
	out->channels = DF3_WavLE16( wav + fmtAt + 2 );
	out->rate = (int)DF3_WavLE32( wav + fmtAt + 4 );
	bits = DF3_WavLE16( wav + fmtAt + 14 );
	out->width = bits / 8;

	if ( out->format != 1 ) {
		return DF3_WAV_NOT_PCM;
	}
	if ( bits != 8 && bits != 16 ) {
		return DF3_WAV_BAD_WIDTH;
	}
	if ( out->rate <= 0 ) {
		return DF3_WAV_BAD_RATE;
	}
	if ( out->channels < 1 ) {
		return DF3_WAV_BAD_CHANNELS;
	}

	dataAt = DF3_WavFindChunk( wav, len, 12, "data", &dataLen );
	if ( dataAt < 0 ) {
		return DF3_WAV_NO_DATA;
	}

	/* THE ONE THAT WAS NEVER ASKED. What the header says the data chunk holds,
	   against what is actually left of the file behind it. */
	avail = len - dataAt;
	if ( dataLen > avail ) {
		dataLen = avail;
	}

	out->samples = (int)( dataLen / out->width );
	out->dataofs = (int)dataAt;

	if ( out->samples < 1 ) {
		return DF3_WAV_EMPTY;
	}

	return DF3_WAV_OK;
}

/*
WHY A FILE WAS REFUSED, in words, because "Missing fmt chunk" was the whole of
what the old reader said about six different failures and four of them were not
that.
*/
static const char *DF3_WavReason( df3WavResult_t r )
{
	switch ( r ) {
		case DF3_WAV_OK:			return "it is a sound";
		case DF3_WAV_NO_RIFF:		return "it is not a RIFF file, or is shorter than a RIFF header";
		case DF3_WAV_NOT_WAVE:		return "it is a RIFF file but not a WAVE one";
		case DF3_WAV_NO_FMT:		return "it has no fmt chunk";
		case DF3_WAV_SHORT_FMT:		return "its fmt chunk does not hold the sixteen bytes it is read for";
		case DF3_WAV_NOT_PCM:		return "it is not Microsoft PCM";
		case DF3_WAV_BAD_WIDTH:		return "it is not 8 or 16 bits per sample";
		case DF3_WAV_BAD_RATE:		return "its sample rate is nought";
		case DF3_WAV_BAD_CHANNELS:	return "it has no channels";
		case DF3_WAV_NO_DATA:		return "it has no data chunk";
		case DF3_WAV_EMPTY:			return "its data chunk holds no whole sample";
	}
	return "it was refused for a reason this list does not have a name for";
}

#endif
