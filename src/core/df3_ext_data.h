/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_EXT_DATA_H
#define DF3_EXT_DATA_H

/*
THE ext_data CONCATENATION, AND WHY IT HAS TO BE ONE PLACE.

Six loaders in this tree read every file of one extension out of ext_data/ and
glue them end to end into one big char array, which is then handed to
COM_ParseExt as a single document:

    src/game/ja/game/bg_vehicleLoad.cpp   *.vwp  into VehWeaponParms[0x40000]
    src/game/ja/game/bg_vehicleLoad.cpp   *.veh  into VehicleParms[0x100000]
    src/game/ja/game/wp_saberLoad.cpp     *.sab  into SaberParms[0x100000]
    src/game/ja/game/NPC_stats.cpp        *.npc  into NPCParms
    src/game/jo/game/NPC_stats.cpp        *.npc  into NPCParms
    src/client/cl_saber.cpp           *.sab  into cl_saberData

They are six copies of the same twenty lines, and the copies do not agree. The
arithmetic in them is what this header replaces; how the bytes are obtained is
left to each loader, because that genuinely differs - two of them read into a
scratch buffer they allocated, the rest take a buffer the filesystem allocated.

WHAT WAS MEASURED, under asan+ubsan on the shipped code copied out verbatim with
a fake filesystem (one .vwp of n bytes, read into gi.Malloc(0x40000)):

  n = 262143   survives                        the control
  n = 262144   store one byte past the end of the 262144-byte region, at
               `tempReadBuffer[len] = 0`
  n = 262145   the store lands past the end INSIDE THE READ ITSELF - the copy
               of the file, not the terminator
  n = 1048576  the same, a megabyte past

The cause is an ordering, not a missing bound. The bound exists:

    gi.FS_Read( tempReadBuffer, len, f );        <-- the file is read first
    tempReadBuffer[len] = 0;
    ...
    if ( totallen + len >= MAX_VEH_WEAPON_DATA_SIZE ) {
        Com_Error( ERR_DROP, "... are too large" );   <-- and asked about after
    }

len is the file's length and comes back from FS_FOpenFile BEFORE a byte is read,
so it can be checked before a byte is read. Moving the question in front of the
read is behaviour-preserving to the letter: the scratch buffer and the parms
buffer are the same size, so any file big enough to overrun the scratch buffer
was already big enough to reach that Com_Error - it just reached it after
smashing the heap rather than before.

AND ONE THING THAT IS NOT THE SAME, deliberately. The shipped order wrote the
separator space into the buffer and advanced totallen BEFORE deciding the file
did not fit. On the path where it then dies that does not matter, but it makes
"did this file fit" and "what is in the buffer now" two questions with two
answers. Here a file that does not fit changes nothing at all, and the caller is
told so and gets to keep its own message.

DF3_ExtDataRoom is the whole point of the interface: it answers "how many bytes
of file could I take right now", separator included, and it is the question the
two vehicle loaders have to ask before they read rather than after.
*/

#include <string.h>

typedef struct df3ExtData_s {
	char	*buf;
	int	size;	// bytes in buf, terminator included
	int	used;	// bytes of content; buf[used] is always the terminator
} df3ExtData_t;

/*
The invariant every function below restores before it returns, and the one
tests/ext_data_test.cpp asserts after every call:

    0 <= used && used < size && buf[used] == '\0'

used is never allowed to reach size, because the terminator lives at buf[used].
*/
static inline void DF3_ExtDataInit( df3ExtData_t *d, char *buf, int size )
{
	d->buf = buf;
	d->size = ( size > 0 ) ? size : 0;
	d->used = 0;

	if ( d->size > 0 ) {
		d->buf[0] = '\0';
	}
}

/*
Does the next file need a space in front of it? The rule the copies all carry,
in the words of the one that explains itself: "don't let it end on a } because
that should be a stand-alone token". Without it "}" and the next file's first
token are read as one word.
*/
static inline int DF3_ExtDataNeedsSeparator( const df3ExtData_t *d )
{
	return ( d->used > 0 && d->buf[d->used - 1] == '}' ) ? 1 : 0;
}

/*
HOW MANY BYTES OF FILE COULD BE TAKEN RIGHT NOW, separator and terminator
included. This is the question the vehicle loaders have to ask BEFORE they read
a file into a fixed-size scratch buffer, and the question the shipped code asked
afterwards.

IT CAN BE NEGATIVE, and clamping it to zero was a defect this file had for about
ten minutes - caught by tests/ext_data_test.cpp before it went anywhere. A zero
would mean "an empty file still fits", and when the buffer is full and the last
byte is a '}' even an empty file does not: its separator has nowhere to go. The
one caller shape there is - `if ( len > DF3_ExtDataRoom( &d ) )` - is correct
against a negative and wrong against a clamped zero, so the honest number is the
one that is returned.
*/
static inline int DF3_ExtDataRoom( const df3ExtData_t *d )
{
	return d->size - 1 - d->used - DF3_ExtDataNeedsSeparator( d );
}

/*
Append one file's bytes. Returns 1 on success and 0 if it did not fit - and on 0
NOTHING HAS BEEN WRITTEN, not even the separator, so the caller can print its own
message naming its own file and die, or carry on, without the buffer being in a
state that depends on which it chose.

len is a byte count, not a string length: a file with an embedded NUL keeps its
bytes here and it is the parser above that decides what to do with them. That is
the shipped behaviour for five of the six loaders; the sixth used strncpy and
silently truncated at the first NUL while still advancing by the file's full
length, which left a hole of zero bytes in the middle of the document.
*/
static inline int DF3_ExtDataAppend( df3ExtData_t *d, const char *data, int len )
{
	int sep;

	if ( len < 0 || d->size <= 0 ) {
		return 0;
	}

	// AN EMPTY FILE CONTRIBUTES NOTHING, separator included. The shipped
	// loaders wrote the separator anyway, on the strength of what came
	// BEFORE, and then advanced by zero - so a zero-byte .veh in a pk3 spent
	// a byte of the buffer on a space nothing needed. It makes no difference
	// to the document: if a file follows, it gets its own separator from the
	// same '}', and if none does, the space was trailing. Returning early
	// here is what makes that true rather than nearly true.
	if ( len == 0 ) {
		return 1;
	}

	if ( len > DF3_ExtDataRoom( d ) ) {
		return 0;
	}

	sep = DF3_ExtDataNeedsSeparator( d );
	if ( sep ) {
		d->buf[d->used] = ' ';
		d->used++;
	}

	memcpy( d->buf + d->used, data, (size_t)len );
	d->used += len;

	d->buf[d->used] = '\0';
	return 1;
}

#endif // DF3_EXT_DATA_H
