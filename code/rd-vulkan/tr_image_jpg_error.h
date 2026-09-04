/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef TR_IMAGE_JPG_ERROR_H
#define TR_IMAGE_JPG_ERROR_H

#include <setjmp.h>
#include <jpeglib.h>

/* WHAT THE HANDLER SAYS, and where it says it. The engine prints through
   Com_Printf; a test has no console and only wants to count. */
#ifndef DF3_JpegSay
#define DF3_JpegSay( text )		Com_Printf( "%s\n", (text) )
#endif

/*
IT IS IN A HEADER SO THAT A TEST CAN USE THE REAL ONE. A copy of a handler in a
test proves that the test can see the shape of the defect, not that the engine
has the fix; mutating this file has to be what turns the test red.

The two messages go through a function pointer the includer supplies, because
the engine prints through Com_Printf and a test has neither an engine nor a
console.
*/

/*
LIBJPEG HAS NO WAY OF RETURNING AN ERROR. Everything goes through
err->error_exit, and the library's own rule is that that function MUST NOT
RETURN - when it does, libjpeg carries on as though nothing had happened.

The handler here called jpeg_destroy, which frees the memory manager and every
pool with it, AND RETURNED.

MEASURED, not read. Sixty-four bytes that are not a JPEG, through the shipped
handler, under AddressSanitizer:

    Not a JPEG file: starts with 0x03 0x0a
    Unsupported marker type 0x0a
    ... thirteen more, the library entering the handler again and again ...
    Bogus marker length
    AddressSanitizer: SEGV on unknown address 0x000000000000
      #3 jpeg_consume_input
      #4 jpeg_read_header

Three places carry this handler: LoadJPG - any .jpg in any pk3 -,
LoadJPGFromBuffer - the screenshot inside a .sav, which the load menu decodes to
draw its thumbnail - and RE_SaveJPGToBuffer, which writes one.

So it longjmps, which is what the libjpeg documentation asks for and what
ioquake3 does.
*/
typedef struct {
	struct jpeg_error_mgr	pub;
	jmp_buf					jumpTo;
} df3JpegError_t;

static void R_JPGErrorExit(j_common_ptr cinfo)
{
	char			buffer[JMSG_LENGTH_MAX];
	df3JpegError_t	*err = (df3JpegError_t *)cinfo->err;

	(*cinfo->err->format_message) (cinfo, buffer);
	DF3_JpegSay( buffer );

	/* AND IT DOES NOT RETURN. It used to call jpeg_destroy - which frees the
	 * memory manager and every pool with it - and then return into a library
	 * that carries on as though nothing had happened. The caller destroys the
	 * object where this lands. */
	longjmp(err->jumpTo, 1);
}


#endif
