/*
===========================================================================
Copyright (C) 2026 the JKX contributors

This file is part of the JKX source code.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef JKX_SP_PARSE_H
#define JKX_SP_PARSE_H

#include <stddef.h>

/*
THE READER OF .sp FILES, LIFTED OUT SO THAT SOMETHING CAN ASK IT QUESTIONS.

The .sp files of a retail install are the only copy of Outcast's English text
anybody has, and a mod can put its own beside them - so every byte this sees
came from outside. It had no test and COULD NOT HAVE ONE: it was a static
function inside a file that includes server.h.

It is moved byte for byte, on the pattern tr_sky_projection.h set: a header with
no engine in it, a test that compiles as one file, and not a line of CMake.

WHAT THE TEST FOUND, and it was the harness rather than the reader:

  * A mutation that writes the terminator one byte past the buffer -
    `n < wordSize` instead of `n < wordSize - 1` - CAME BACK GREEN under asan,
    because the harness handed it &std::string[0] and a std::string of size n
    owns n+1 bytes for its own terminator. The write past the end landed inside
    the string. With allocations of exactly the right size the same mutation is
    heap-buffer-overflow WRITE of size 1 on that line.

    A SANITIZER THAT CANNOT SEE THE FAULT IT IS SWITCHED ON FOR IS WORSE THAN
    NONE: the run is green either way.

  * Two expectations written down BEFORE the run were wrong - eight characters
    in an eight-byte buffer where `n < wordSize - 1` gives seven, and seventeen
    lines in a fixture that has sixteen. Writing the number first is the only
    order in which that can happen at all.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

// One line of the file, with the token word split off the front and the quoted
// remainder, if any, unquoted.
//
// The text is quoted and may contain escaped quotes; everything else on a line
// is a bare word. Returns false at the end of the buffer.
static bool JKX_SpReadLine( const char *&pos, const char *end,
	char *word, size_t wordSize, char *rest, size_t restSize )
{
	word[0] = '\0';
	rest[0] = '\0';

	while ( pos < end && ( *pos == '\n' || *pos == '\r' || *pos == ' ' || *pos == '\t' ) ) {
		pos++;
	}

	if ( pos >= end ) {
		return false;
	}

	size_t n = 0;
	while ( pos < end && *pos != '\n' && *pos != '\r' && *pos != ' ' && *pos != '\t' ) {
		if ( n < wordSize - 1 ) {
			word[n++] = *pos;
		}
		pos++;
	}
	word[n] = '\0';

	while ( pos < end && ( *pos == ' ' || *pos == '\t' ) ) {
		pos++;
	}

	if ( pos < end && *pos == '"' ) {
		pos++;
		n = 0;

		while ( pos < end && *pos != '"' ) {
			// Two characters in the file, one in the string. The old reader did
			// the same and it matters for apostrophes in the English text.
			if ( *pos == '\\' && pos + 1 < end ) {
				pos++;

				switch ( *pos ) {
				case 'n':	if ( n < restSize - 1 ) rest[n++] = '\n';	break;
				case 't':	if ( n < restSize - 1 ) rest[n++] = '\t';	break;
				default:	if ( n < restSize - 1 ) rest[n++] = *pos;	break;
				}

				pos++;
				continue;
			}

			if ( n < restSize - 1 ) {
				rest[n++] = *pos;
			}
			pos++;
		}

		if ( pos < end ) {
			pos++;		// the closing quote
		}

		rest[n] = '\0';
		return true;
	}

	// Not quoted: the rest of the line as one word, which is what ID, COUNT and
	// INDEX have.
	n = 0;
	while ( pos < end && *pos != '\n' && *pos != '\r' ) {
		if ( n < restSize - 1 ) {
			rest[n++] = *pos;
		}
		pos++;
	}
	rest[n] = '\0';

	// Trailing space off the end of an unquoted value, because "COUNT 47 " and
	// "COUNT 47" are the same line and atoi does not care but a comparison
	// would.
	while ( n > 0 && ( rest[n - 1] == ' ' || rest[n - 1] == '\t' ) ) {
		rest[--n] = '\0';
	}

	return true;
}

#endif
