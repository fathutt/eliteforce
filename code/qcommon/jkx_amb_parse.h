/*
===========================================================================
Copyright (C) 2026 the JKX contributors

This file is part of the JKX source code.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef JKX_AMB_PARSE_H
#define JKX_AMB_PARSE_H

/*
A TOKEN NEVER CROSSES THE END OF A LINE, and that one rule closes three
defects at once, because all three are the same mistake: a line ending counted
as a space.

sound/sound.txt is read with FS_ReadFile out of a pk3 and taken apart by hand
with sscanf and a cursor. WHAT WAS MEASURED, on the shipped reader copied out
of the tree verbatim with its two engine calls stubbed, on files in heap blocks
of exactly the size FS_ReadFile makes - Z_Malloc(len+1), buf[len] = 0:

  FOUR WRITE OVERFLOWS from sscanf("%s") with no field width
      a 4096-byte token       global-buffer-overflow, WRITE of size 4097,
                              0 bytes after tempBuffer[1024]
      a 2048-byte directory   stack-buffer-overflow, WRITE of size 2049 into
                              dirBuffer[512]
      a 1024-byte wave name   WRITE of size 1025 into waveBuffer[256]
      a 512-byte type         WRITE of size 513 into typeBuffer[128]

  AND THE ONE THAT NEEDS NO BROKEN BYTE AT ALL. %s does not stop at the end of
  a line. AS_GetSubWaves moved the cursor by strlen(token) + 1 and then asked
  whether the byte it had landed on was a newline - ONE SEPARATOR COUNTED AS
  ONE BYTE. On a file with LF endings the cursor steps OVER the newline and the
  test looks at the first character of the next line, so subWaves never ends.
  On this file, which is the shape sound.txt actually has:

      type ambientSet
      generalSet water
      timeBetweenWaves 1000 5000
      subWaves ambience drip1 drip2
      loopedWave ambience/hum
      volRange 10 200
      radius 400

  the shipped reader calls S_RegisterSound on eight names, of which two are
  right and six are keywords and numbers - "loopedWave", "volRange", "10",
  "200", "radius" - fills all eight subwave slots, warns twice about too many,
  and reads three bytes past the end of a 142-byte region. Every keyword after
  subWaves is eaten, so the set keeps the DEFAULTS for its loop, its volume
  range and its radius while the file plainly says otherwise.

  THE CONTROL IS THE SAME FILE WITH CRLF, and it does not do this: the cursor
  lands on the \r of the pair, the test fires, subWaves ends with two waves.
  Raven authored on Windows. The reader has been right for twenty-three years
  on the files it shipped with and wrong on any copy saved on Linux - which is
  every sound.txt a mod author writes here.

  CRLF HAS ITS OWN, SMALLER, AND ALSO MEASURED: AS_SkipLine stopped on \r and
  did parsePos++, landing ON the \n rather than past it, so every keyword line
  was parsed TWICE. Harmless for volRange and timeBetweenWaves; not harmless
  for loopedWave, which registered the same sound twice for every set in the
  game.

TWO MORE RULES, AND BOTH ARE THERE FOR A MEASURED REASON.

A token that does not fit is REFUSED, NOT TRUNCATED. Truncating turns a long
sound name into a short one that might exist, which is the silent half of the
same defect the field widths were for. And it is CONSUMED even so: a boundary
that stops a crash by not moving turns it into a hang.

NUL SEPARATES. That did not come from reading the function - it came from the
conservation claim in the test. Mutation 78 of 40000 turned a byte into 0x00,
and the token buffer's strlen stopped disagreeing with the length the reader
reports only once NUL was a separator too.

AND data[length] IS NEVER READ. That claim was unfalsifiable while every block
in the test had FS_ReadFile's trailing NUL: a reader that walked one byte too
far still stopped on it, and asan saw the read INSIDE the region. The test
allocates blocks with no terminator at all now, and the mutation that widens
the scan by one goes red.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

typedef struct {
	const char	*data;
	int			length;
	int			at;
} jkxAmbParse_t;

typedef enum {
	JKX_AMB_TOKEN = 0,		/* out holds a token */
	JKX_AMB_END_OF_LINE,	/* nothing left on this line; out is empty */
	JKX_AMB_END_OF_FILE,
	JKX_AMB_TOO_LONG		/* it did not fit; it was consumed, out is empty */
} jkxAmbTokenResult_t;

static void JKX_AmbInit( jkxAmbParse_t *p, const char *data, int length )
{
	p->data = data;
	p->length = ( data != 0 && length > 0 ) ? length : 0;
	p->at = 0;
}

static int JKX_AmbIsLineEnd( char c )
{
	return c == '\n' || c == '\r';
}

/* Space, tab, and anything else below a space that is not a line end. NUL is
   a separator; see the note above - it is the only reason a mutation of the
   scan could be seen at all. */
static int JKX_AmbIsSpace( char c )
{
	return c == ' ' || c == '\t' || c == '\f' || c == '\v' || c == '\0';
}

static int JKX_AmbAtEnd( const jkxAmbParse_t *p )
{
	return p->at >= p->length;
}

/*
Past the end of the current line, INCLUDING a CRLF pair as one ending.

The shipped AS_SkipLine stopped on the \r and stepped one byte, landing on the
\n, so the next line began with a line ending and was parsed a second time.
*/
static void JKX_AmbSkipLine( jkxAmbParse_t *p )
{
	while ( p->at < p->length && !JKX_AmbIsLineEnd( p->data[p->at] ) ) {
		p->at++;
	}
	if ( p->at < p->length && p->data[p->at] == '\r' ) {
		p->at++;
		if ( p->at < p->length && p->data[p->at] == '\n' ) {
			p->at++;
		}
		return;
	}
	if ( p->at < p->length && p->data[p->at] == '\n' ) {
		p->at++;
	}
}

/*
The next token ON THIS LINE. The cursor is left on the first byte the caller
has not been given: after a token, after the whitespace before it, and never
past a line ending.
*/
static jkxAmbTokenResult_t JKX_AmbToken( jkxAmbParse_t *p, char *out, int outSize )
{
	int		start, n;

	if ( outSize > 0 ) {
		out[0] = 0;
	}

	while ( p->at < p->length && JKX_AmbIsSpace( p->data[p->at] ) ) {
		p->at++;
	}

	if ( p->at >= p->length ) {
		return JKX_AMB_END_OF_FILE;
	}
	if ( JKX_AmbIsLineEnd( p->data[p->at] ) ) {
		return JKX_AMB_END_OF_LINE;
	}

	start = p->at;
	while ( p->at < p->length
		&& !JKX_AmbIsSpace( p->data[p->at] )
		&& !JKX_AmbIsLineEnd( p->data[p->at] ) ) {
		p->at++;
	}

	n = p->at - start;

	/* Consumed either way: a refusal that does not move the cursor is a hang. */
	if ( outSize < 1 || n >= outSize ) {
		return JKX_AMB_TOO_LONG;
	}

	{
		int i;
		for ( i = 0; i < n; i++ ) {
			out[i] = p->data[start + i];
		}
		out[n] = 0;
	}
	return JKX_AMB_TOKEN;
}

/*
DOES THE LINE AT THE CURSOR OPEN A SET CALLED name?

Two defects, both measured through the engine's own sink, both silent:

  "  generalSet water"   ZERO sets and ZERO warnings. Every keyword INSIDE a
                         set always tolerated an indent, because sscanf skips
                         whitespace; the line that OPENS a set was compared
                         from the first byte of the line. So an indented set
                         did not match, the line was skipped as ordinary text,
                         and the whole set went with it without a word - on a
                         file where nothing looks wrong.

  "generalSetwater"      A SET NAMED water. Ten bytes were compared and the
                         eleventh was never asked about.

So the comparison skips the indent, and the name has to END: whitespace, a line
ending, or the end of the file.

Returns the offset of the first byte after the name, or -1.
*/
static int JKX_AmbLineOpensSet( const jkxAmbParse_t *p, const char *name )
{
	int		at = p->at, i = 0;

	while ( at < p->length && JKX_AmbIsSpace( p->data[at] ) ) {
		at++;
	}

	while ( name[i] != 0 ) {
		if ( at + i >= p->length || p->data[at + i] != name[i] ) {
			return -1;
		}
		i++;
	}

	if ( at + i < p->length
		&& !JKX_AmbIsSpace( p->data[at + i] )
		&& !JKX_AmbIsLineEnd( p->data[at + i] ) ) {
		return -1;
	}

	return at + i;
}

#endif
