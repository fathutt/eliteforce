/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_STRIP_EXT_H
#define DF3_STRIP_EXT_H

/*
"CHOP THE EXTENSION", WHICH WROTE OFF BOTH ENDS OF THE BUFFER.

Four places in the two games do the same three lines to turn "models/x/y.md3"
into "models/x/y" so that "_d1.md3" and "_c1.md3" can be pasted on:

    len = strlen( ent->model ) - 4;      // "extract the extension"
    strncpy( damageModel, ent->model, len );
    damageModel[len] = 0;

len is an int, and ent->model is F_LSTRING straight out of the map's entity
lump - the only guard anywhere on the way in checks the POINTER, not the
string. So the subtraction is done on whatever the map says.

MEASURED UNDER AddressSanitizer, on buffers of exactly MAX_QPATH:

    model ""             4 bytes BEFORE a 64-byte region, at damageModel[-4]
    model "a"            3 bytes before
    a 199-character name 131 bytes AFTER it
    the Outcast form     negative-size-param: (size=-4) inside strncpy

The assert beside one of the four is not a guard: NDEBUG is defined in every
configuration but Debug.

So the arithmetic lives here, once, and answers rather than assuming. A name
with no four-character extension keeps all of itself - which is a change, and
a deliberate one: the shipped code cut four real characters off such a name and
built "models/" out of "models/foo".

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

/*
Writes src into dst with a trailing ".xxx" removed. Returns 1 when dst holds a
name, 0 when the call was refused - AND A REFUSAL WRITES AN EMPTY STRING rather
than leaving whatever was in the buffer, so a caller that ignores the answer is
left with nothing rather than with something stale.
*/
static int DF3_StripExtension( const char *src, char *dst, int dstSize )
{
	int		len = 0, keep, i;

	if ( dst == 0 || dstSize < 1 ) {
		return 0;
	}
	dst[0] = 0;
	if ( src == 0 ) {
		return 0;
	}

	while ( src[len] != 0 ) {
		len++;
	}

	/* The four characters only come off when they ARE an extension. */
	keep = len;
	if ( len >= 4 && src[len - 4] == '.' ) {
		keep = len - 4;
	}

	/* NOTHING LEFT IS NOT A NAME. An empty model, or a model that is only an
	   extension, leaves no base to paste "_d1.md3" onto - the shipped code
	   indexed damageModel[-4] on the first of those. */
	if ( keep < 1 ) {
		return 0;
	}

	/* keep + the terminator. The shipped form had no test of any kind here,
	   which is the 131 bytes past the end. */
	if ( keep >= dstSize ) {
		return 0;
	}

	for ( i = 0; i < keep; i++ ) {
		dst[i] = src[i];
	}
	dst[keep] = 0;
	return 1;
}

#endif
