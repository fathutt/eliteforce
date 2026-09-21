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
WHERE A FILE IS, AS A VALUE - LOAD-15.

Reading a file out of a pack is three things and only one of them costs:
measured on the card, 19 ms of disk, 17 of crc32 and 151 of inflate. The inflate
is pure arithmetic over two buffers - no search paths, no handle table, no
globals of any kind - so it can happen on the worker that is going to use the
bytes. The search cannot: it walks fs_searchpaths, takes a slot in fsh[], and
hands out a zip handle that carries one position.

So a read splits in two, and this is the thing that passes between the halves.

  FS_LocateFile      answers where a file is. Main thread. Touches nothing
                     afterwards, and may DECLINE - it returns qfalse for
                     anything it will not promise, and the caller then uses
                     FS_ReadFile exactly as before.
  FS_FetchLocated    moves the bytes. Any thread, through a zip handle of that
                     thread's own.

The struct lives here because it crosses the line between the engine and the
renderer, and both sides have to agree on it. A second copy in the renderer's
own view of the engine's interface is how those two disagree.

It is in src/core and not in src/engine/api, and the difference is not
filing. src/engine/api is the engine-to-GAME contract and tools/ci/check_interface.py
keeps a ceiling on how many lines of it the game can reach - putting this there
raised that number by 51 for something the game never sees, and the check said
so on the first run. Engine to renderer is a different line.

A located file is valid only until the search paths change: generation counts
those, FS_FetchLocated refuses an older one, and a thread closes its handles
when it notices the count has moved.
*/

struct pack_s;

typedef struct {
	struct pack_s	*pack;			// NULL means the loose file below
	unsigned long	pos;			// entry offset inside the pack
	int				len;			// uncompressed length
	int				generation;		// which set of search paths this belongs to
	char			osPath[MAX_OSPATH];
} df3FileLoc_t;
