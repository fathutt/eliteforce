/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef TR_SKIN_PARSE_H
#define TR_SKIN_PARSE_H

/*
ARITHMETIC OVER SOMEBODY ELSE'S BYTES, WITH NO BOUND OF ITS OWN.

Three places in tr_skin.cpp write a suffix test as an index:

    &surfName[ strlen(surfName) - 4 ]   compared with "_off"
    surfName[ strlen(surfName) - 4 ] = 0
    name + strlen( name ) - 5           compared with ".skin"

strlen is size_t. For a name shorter than the suffix the subtraction WRAPS, and
the index is four thousand million million. MEASURED under ubsan on a name of
one character:

    index 18446744073709551613 out of bounds for type 'char [64]'

Both inputs arrive from a pk3: surfName is a token out of a .skin file, and
name is whatever asked for a skin.

AND RE_SplitSkins HAS THREE OUTPUT BUFFERS AND NOT ONE SIZE. It copies the
input with strcpy into a MAX_QPATH local, then builds each output as base +
part + ".skin" - which is LONGER than the input it was measured against.
MEASURED under asan: stack-buffer-overflow, WRITE of size 6.

So the arithmetic is here, with no dependencies, and every one of the three
answers rather than assumes. A name too short for the suffix does not have it;
a split that does not fit is refused rather than written.

RECOVERED 31 August from the patch series that was deleted with the project's
mbox. See claude-docs/LOST-PATCHES-31-08.md.
*/

static int DF3_SkinLen( const char *s )
{
	int n = 0;
	while ( s[n] != 0 ) {
		n++;
	}
	return n;
}

/*
Does s end with suffix? A NAME SHORTER THAN THE SUFFIX DOES NOT, which is the
whole of it: written as an index the same question wraps.
*/
static int DF3_SkinHasSuffix( const char *s, const char *suffix )
{
	int		n, m, i;

	if ( s == 0 || suffix == 0 ) {
		return 0;
	}
	n = DF3_SkinLen( s );
	m = DF3_SkinLen( suffix );
	if ( m < 1 || n < m ) {
		return 0;
	}
	for ( i = 0; i < m; i++ ) {
		if ( s[n - m + i] != suffix[i] ) {
			return 0;
		}
	}
	return 1;
}

/* Takes the suffix off if it is there. Answers whether it was. */
static int DF3_SkinStripSuffix( char *s, const char *suffix )
{
	if ( !DF3_SkinHasSuffix( s, suffix ) ) {
		return 0;
	}
	s[ DF3_SkinLen( s ) - DF3_SkinLen( suffix ) ] = 0;
	return 1;
}

/* Appends, and says whether it fitted. Nothing is written when it does not. */
static int DF3_SkinAppend( char *dst, int dstSize, const char *src )
{
	int		n = DF3_SkinLen( dst );
	int		m = DF3_SkinLen( src );
	int		i;

	if ( n + m + 1 > dstSize ) {
		return 0;
	}
	for ( i = 0; i < m; i++ ) {
		dst[n + i] = src[i];
	}
	dst[n + m] = 0;
	return 1;
}

/*
"models/players/jedi_tf/|head01_skin1|torso01|lower01" into three qualified
names. Every buffer is the same size and the size is passed in; a name that
would not fit is refused with all three buffers left empty, rather than written
past.
*/
static int DF3_SplitSkins( const char *inName, char *head, char *torso,
	char *lower, int size )
{
	const char	*bar1, *bar2, *bar3;
	int			baseLen, i;

	if ( size > 0 ) {
		head[0] = torso[0] = lower[0] = 0;
	}
	if ( inName == 0 || size < 1 ) {
		return 0;
	}

	bar1 = inName;
	while ( *bar1 != 0 && *bar1 != '|' ) bar1++;
	if ( *bar1 != '|' ) return 0;

	bar2 = bar1 + 1;
	while ( *bar2 != 0 && *bar2 != '|' ) bar2++;
	if ( *bar2 != '|' ) return 0;

	bar3 = bar2 + 1;
	while ( *bar3 != 0 && *bar3 != '|' ) bar3++;
	if ( *bar3 != '|' ) return 0;

	baseLen = (int)( bar1 - inName );
	if ( baseLen + 1 > size ) {
		return 0;
	}

	for ( i = 0; i < baseLen; i++ ) {
		head[i] = torso[i] = lower[i] = inName[i];
	}
	head[baseLen] = torso[baseLen] = lower[baseLen] = 0;

	{
		char		part[1024];
		const char	*from[3];
		const char	*to[3];
		char		*out[3];
		int			k;

		from[0] = bar1 + 1; to[0] = bar2;
		from[1] = bar2 + 1; to[1] = bar3;
		from[2] = bar3 + 1; to[2] = bar3 + 1 + DF3_SkinLen( bar3 + 1 );
		out[0] = head; out[1] = torso; out[2] = lower;

		for ( k = 0; k < 3; k++ ) {
			int n = (int)( to[k] - from[k] );

			if ( n + 1 > (int)sizeof( part ) ) {
				head[0] = torso[0] = lower[0] = 0;
				return 0;
			}
			for ( i = 0; i < n; i++ ) {
				part[i] = from[k][i];
			}
			part[n] = 0;

			if ( !DF3_SkinAppend( out[k], size, part )
				|| !DF3_SkinAppend( out[k], size, ".skin" ) ) {
				head[0] = torso[0] = lower[0] = 0;
				return 0;
			}
		}
	}

	return 1;
}

#endif
