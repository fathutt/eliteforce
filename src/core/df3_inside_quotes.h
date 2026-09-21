/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_INSIDE_QUOTES_H
#define DF3_INSIDE_QUOTES_H

/*
THE VALUE INSIDE A LINE'S QUOTES, AND THE LOOP THAT COULD EMPTY THE STRING AND
CARRY ON INDEXING IT.

CStringEdPackage::InsideQuotes reads a line of a .str or .sp file - retail's or
a mod's - skips leading whitespace and one opening quote, then trims trailing
whitespace and one closing quote. The trim was:

    if (psLine[0])
    {
        while ( str.c_str()[ strlen(str.c_str()) - 1 ] == ' ' || ... '\t' )
        {
            str.erase( strlen(str.c_str()) - 1, 1 );
        }
        ...
    }

The bound is checked ONCE, before the loop that erases. A value of nothing but
spaces after the opening quote, with no closing one, is emptied by the loop and
then indexed at minus one.

AND THE MEASUREMENT IS THE PART WORTH KEEPING. On three spaces the run is GREEN
under AddressSanitizer, because a string that short lives inside the
std::string object rather than on the heap. On forty it is
heap-buffer-overflow, READ of size 1 before the region. A sanitizer that did
not fire is a statement about the length of a string, not about the code - and
"we ran it under asan and it was fine" would have been the wrong conclusion
from the first of those two runs.

The arithmetic is here, over a plain pointer, so it can be asked about without
a std::string, a filesystem or an engine. The caller assigns the span.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

/*
Writes the offset and length of the value inside line's quotes. Both are always
written, and a line with nothing in it gives a length of nought rather than an
index of minus one.

The order is the shipped one and is kept deliberately: trailing whitespace
comes off FIRST and then one closing quote, so `"x " "` keeps the space that
sits before the quote it drops.
*/
static void DF3_InsideQuotes( const char *line, int *startOut, int *lengthOut )
{
	int		start = 0, end;

	*startOut = 0;
	*lengthOut = 0;
	if ( line == 0 ) {
		return;
	}

	while ( line[start] == ' ' || line[start] == '\t' ) {
		start++;
	}
	if ( line[start] == '"' ) {
		start++;
	}

	end = start;
	while ( line[end] != 0 ) {
		end++;
	}

	/* THE EMPTINESS IS ASKED ABOUT ON EVERY PASS, not once before the first. */
	while ( end > start && ( line[end - 1] == ' ' || line[end - 1] == '\t' ) ) {
		end--;
	}
	if ( end > start && line[end - 1] == '"' ) {
		end--;
	}

	*startOut = start;
	*lengthOut = end - start;
}

#endif
