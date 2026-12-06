/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_ROQ_CHECK_H
#define DF3_ROQ_CHECK_H

/*
THE .roq PLAYER'S THREE FIXED BUFFERS, AND THE FILE THAT SIZED THEM.

The cinematic player keeps a whole video in three arrays of fixed size, and
every number deciding how much of each to use arrives from the file. A .roq
comes in a pk3, or is named by a COG script through SET_VIDEO_PLAY, so it is
content like any other.

WHAT WAS MEASURED, on the shipped player with the file handle stubbed:

  a frame size of 65536
      heap-buffer-overflow, WRITE of size 65544, 0 bytes after a 65536-byte
      region. FS_Read is asked for RoQFrameSize + 8 into byte file[65536] and
      the guard above it is `> 65536`. Wrong by exactly the chunk header.

  quad info of 1024x1024
      READ of size 4194304 after a 2097152-byte region, in the first frame's
      Com_Memcpy: samplesPerLine * ysize out of linbuf and the same again in,
      at screenDelta, and linbuf is 512*512*4*2.

  quad info of 65535x65535
      READ of size 17179344900. Seventeen gigabytes.

AND THE ONE THAT NEEDS NO ARITHMETIC AT ALL. RoQ_init does have a check -
`RoQFrameSize > 65536 || !RoQFrameSize` - and answers it with a BARE RETURN,
while CIN_PlayCinematic one line later sets FMV_PLAY regardless. So the first
chunk to claim sixteen megabytes reached the read with nothing in its way. The
eight-byte miss is the smaller half of this.

The cell list goes the same way one step earlier: setupQuad computes
xsize*ysize/16 * 1.25 + 64 and writes the last sixty-four of them into
byte *qStatus[2][32768]. At 1024x1024 that is 81984 slots - a write 49216
pointers past the end.

THE LIMITS ARE PASSED IN, NOT WRITTEN DOWN HERE, and the caller takes them with
sizeof from the declarations themselves: change linbuf and the check changes
with it.

TWO MUTATIONS OF THIS FILE ARE GREEN AND ARE WRITTEN DOWN RATHER THAN HIDDEN.
Narrowing either the cell count or the screen delta to thirty-two bits changes
no answer this code can be asked for. Both sizes come out of sixteen-bit fields,
so the largest product is 65535*65535, which is inside a thirty-two bit unsigned
by a hundred and thirty thousand; and for the verdict to be "it fits" at all the
picture has to be under half a million pixels, which is four thousand times
below anything that could wrap. The width is kept because it costs nothing and
because DF3_RoqQuadCells reports a number as well as deciding one - the 81984
in the comment above is a value this file hands back - but it is not a check and
it is not counted as one.

ZERO IS A LEGAL FRAME SIZE ON PURPOSE. ROQ_QUAD_HANG is defined as a chunk with
no payload and the player writes RoQFrameSize = 0 for it itself.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

/*
Can RoQFrameSize + 8 bytes be read into a buffer of fileBufBytes?

The + 8 is the chunk header the read carries with it, and it is the whole
defect: the shipped guard asked about the payload and the read asked for the
payload and the header.
*/
static int DF3_RoqFrameFits( unsigned int frameSize, unsigned long long fileBufBytes )
{
	return (unsigned long long)frameSize + 8ULL <= fileBufBytes;
}

/*
The number of cell slots setupQuad will touch for a frame of this size. It is
setupQuad's own arithmetic, in 64 bits, INCLUDING THE SIXTY-FOUR IT WRITES PAST
THE END OF THE PICTURE'S OWN CELLS - those are the end-of-quad markers, they are
written unconditionally, and a bound that leaves them out is short by exactly
the amount that is always used.
*/
static unsigned long long DF3_RoqQuadCells( unsigned int xsize, unsigned int ysize )
{
	unsigned long long	cells = ( (unsigned long long)xsize * (unsigned long long)ysize ) / 16ULL;

	cells += cells / 4ULL;
	cells += 64ULL;
	return cells;
}

/*
Does a frame of this size fit the player's two picture buffers?

linbuf holds the frame TWICE - the decoder writes at linbuf and again at
linbuf + screenDelta, and the inter-frame copy moves one onto the other - so the
bound is two frames and not one.
*/
static int DF3_RoqQuadFits( unsigned int xsize, unsigned int ysize,
	unsigned long long samplesPerPixel,
	unsigned long long linbufBytes, unsigned long long qStatusSlots )
{
	unsigned long long	samplesPerLine, screenDelta;

	if ( xsize == 0 || ysize == 0 ) {
		return 0;
	}

	samplesPerLine = (unsigned long long)xsize * samplesPerPixel;
	screenDelta = (unsigned long long)ysize * samplesPerLine;

	if ( screenDelta > linbufBytes / 2ULL ) {
		return 0;
	}
	if ( DF3_RoqQuadCells( xsize, ysize ) > qStatusSlots ) {
		return 0;
	}

	return 1;
}

/*
Does a RoQ audio chunk fit into sbuf[sbufShorts]?

ZA_SOUND_MONO decodes each input byte into 2 shorts (stereo L+R), so it needs
2 * frameSize shorts (max 16384 input bytes for sbuf[32768]).
ZA_SOUND_STEREO decodes pairs of input bytes into pairs of shorts, so it needs
(frameSize & ~1u) shorts (max 32768 input bytes for sbuf[32768]).
*/
static int DF3_RoqAudioFits( unsigned int frameSize, int isStereo, unsigned long long sbufShorts )
{
	unsigned long long needed = isStereo
		? (unsigned long long)( frameSize & ~1u )
		: (unsigned long long)frameSize * 2ULL;

	return needed <= sbufShorts;
}

/*
Does a ROQ_CODEBOOK chunk have enough bytes for the 2x2 and 4x4 entries its
roq_flags header declares? (FND-125)
*/
static int DF3_RoqCodebookFits( unsigned short roq_flags, unsigned int inputLen )
{
	unsigned long long two, four, needed;

	if ( !roq_flags ) {
		two = 256ULL;
		four = 256ULL;
	} else {
		two = (unsigned long long)( roq_flags >> 8 );
		if ( !two ) {
			two = 256ULL;
		}
		four = (unsigned long long)( roq_flags & 0xffU );
	}

	/* Each 2x2 entry consumes 6 bytes; each 4x4 entry consumes 4 bytes (2 * 2). */
	needed = two * 6ULL + four * 4ULL;
	return needed <= (unsigned long long)inputLen;
}

#endif
