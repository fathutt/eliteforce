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

#include <stddef.h>

/*
THE SIZE OF A PICTURE WITHOUT DECODING IT - LOAD-01.

Measured on a 3070, a retail map, with DEP-13 and LOAD-06 already in: decoding is
880 ms of a 2700 ms load, and between the decodes there is 1628 ms of other work,
in pieces of half a millisecond to five. So there is twice as much room as there
is decoding to hide, and the shape of the answer is a pipeline: hand the pixels
to a worker and carry on.

WHAT STOPS THAT IS THE SIZE. R_FindImageFile needs the dimensions the moment the
file is read - it refuses anything that is not a power of two, and
vk_create_image is built from them - while the PIXELS are not needed until the
upload. A header is a hundred bytes and a decode is five milliseconds, so
reading the first and deferring the second is the whole change.

WHICH MAKES THIS FILE THE RISK. If it ever disagrees with the decoder, a texture
is created at one size and filled from another, silently. So:

  - it works on bytes and knows nothing about the renderer, which is what lets a
    test hand it a file it wrote itself, truncated, lying, or not a picture at
    all;
  - it says WHICH format it recognised, so a caller can tell "I do not know" from
    "I know, and it is this";
  - and the engine checks it against every decode the bench performs - see
    R_ImageHeaderNoteRead in tr_image_load.cpp. A reader that is only exercised
    by its own test is a reader that agrees with itself.

TARGA HAS NO MAGIC NUMBER. It is eighteen bytes of fields that could be
anything, so it is recognised LAST and only when the fields are ones a Targa
could actually hold. That is a guess, and it is why the format is returned
rather than a bare "yes": a caller that guessed wrong finds out from the check
rather than from a corrupt texture.
*/

typedef enum {
	DF3_IMGHDR_NONE = 0,	// not recognised - ask the decoder
	DF3_IMGHDR_TGA,
	DF3_IMGHDR_JPG,
	DF3_IMGHDR_PNG,
	DF3_IMGHDR_KTX2
} df3ImageHeaderFormat_t;

/*
Reads the pixel dimensions out of a picture file's header.

Returns the format recognised, or DF3_IMGHDR_NONE. *width and *height are
written only when the answer is not NONE, and are left alone otherwise.

A file that is recognised but TRUNCATED before its dimensions is NONE: a partial
answer is worse than no answer, because the caller would act on it.
*/
df3ImageHeaderFormat_t DF3_ImageHeaderSize(
	const unsigned char *data, size_t len, int *width, int *height );
