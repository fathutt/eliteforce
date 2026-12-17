#include "q_string.h"

#include <assert.h>
#include <cmath>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "q_color.h"

int Q_isprint( int c )
{
	if ( c >= 0x20 && c <= 0x7E )
		return ( 1 );
	return ( 0 );
}

int Q_isprintext( int c )
{
	if ( c >= 0x20 && c <= 0x7E )
		return (1);
	if ( c >= 0x80 && c <= 0xFE )
		return (1);
	return (0);
}

int Q_isgraph( int c )
{
	if ( c >= 0x21 && c <= 0x7E )
		return (1);
	if ( c >= 0x80 && c <= 0xFE )
		return (1);
	return (0);
}

int Q_islower( int c )
{
	if (c >= 'a' && c <= 'z')
		return ( 1 );
	return ( 0 );
}

int Q_isupper( int c )
{
	if (c >= 'A' && c <= 'Z')
		return ( 1 );
	return ( 0 );
}

int Q_isalpha( int c )
{
	if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'))
		return ( 1 );
	return ( 0 );
}

qboolean Q_isanumber( const char *s )
{
	char *p;
	double ret;

	if ( !s || *s == '\0' )
		return qfalse;

	errno = 0;
	ret = strtod( s, &p );

	if ( errno == ERANGE || !std::isfinite( ret ) )
		return qfalse;

	return (qboolean)( p != s && *p == '\0' );
}

qboolean Q_isintegral( float f )
{
	if ( !std::isfinite( f ) || f < -2147483648.0f || f >= 2147483648.0f )
		return qfalse;
	return (qboolean)( static_cast<float>( static_cast<int>( f ) ) == f );
}

char* Q_strrchr( const char* string, int c )
{
	char cc = c;
	char *s;
	char *sp=(char *)nullptr;

	s = (char*)string;

	while (*s)
	{
		if (*s == cc)
			sp = s;
		s++;
	}
	if (cc == 0)
		sp = s;

	return sp;
}

/*
=============
Q_strncpyz

Safe strncpy that ensures a trailing zero
=============
*/
void Q_strncpyz( char *dest, const char *src, int destsize ) {
	assert(src);
	assert(dest);
	assert(destsize);

	// A BUFFER COPIED ONTO ITSELF, which the engine does ask for.
	//
	// strncpy is declared with restrict on both pointers, so copying a buffer
	// onto itself is undefined - and AddressSanitizer says so out loud,
	// "strncpy-param-overlap", which is how this is checked (qstring_test).
	// snd_dma.cpp hands the same global to S_StartBackgroundTrack_Actual as
	// both the intro and the loop, and the first thing that function does is
	// copy the loop over that global.
	//
	// UPSTREAM DECIDED THIS THE OTHER WAY AND WE ARE NOT FOLLOWING THEM.
	// JACoders/OpenJK#785 has been open since January 2016 on this exact
	// question; the maintainer's answer was "Rejecting changes to Q_strncpyz.
	// It is up to the user to not use it in overlap cases... You fix all areas
	// where it happens", and ten years later #1334 is still open, fixing one
	// such area. A rule every one of several hundred call sites has to remember
	// is not a rule, it is a wait.
	//
	// The usual argument against making a primitive forgiving - that it hides
	// the caller's mistake - does not apply here. When dest and src are the
	// same buffer the answer the caller wanted IS the buffer it already has,
	// truncated and terminated; nothing is being papered over. What goes away
	// is undefined behaviour.
	//
	// Byte for byte what strncpy would have produced, padding included: copy
	// nothing, then zero from the end of the string to the end of the buffer,
	// which is what strncpy's tail fill does.
	if ( dest == src ) {
		int i = 0;
		while ( i < destsize - 1 && dest[i] != '\0' ) {
			i++;
		}
		while ( i < destsize ) {
			dest[i++] = '\0';
		}
		return;
	}

	size_t n = 0;
	const size_t limit = static_cast<size_t>( destsize - 1 );
	while ( n < limit && src[n] != '\0' ) {
		dest[n] = src[n];
		n++;
	}
	memset( dest + n, 0, static_cast<size_t>( destsize ) - n );
}

int Q_stricmpn (const char *s1, const char *s2, int n) {
	int		c1, c2;

	if ( s1 == nullptr ) {
		if ( s2 == nullptr )
			return 0;
		else
			return -1;
	}
	else if ( s2==nullptr )
		return 1;

	do {
		c1 = *s1++;
		c2 = *s2++;

		if (!n--) {
			return 0;		// strings are equal until end point
		}

		if (c1 != c2) {
			if (c1 >= 'a' && c1 <= 'z') {
				c1 -= ('a' - 'A');
			}
			if (c2 >= 'a' && c2 <= 'z') {
				c2 -= ('a' - 'A');
			}
			if (c1 != c2) {
				return c1 < c2 ? -1 : 1;
			}
		}
	} while (c1);

	return 0;		// strings are equal
}

int Q_stricmp (const char *s1, const char *s2) {
	return (s1 && s2) ? Q_stricmpn (s1, s2, 99999) : -1;
}

int Q_strncmp (const char *s1, const char *s2, int n) {
	int		c1, c2;

	do {
		c1 = *s1++;
		c2 = *s2++;

		if (!n--) {
			return 0;		// strings are equal until end point
		}

		if (c1 != c2) {
			return c1 < c2 ? -1 : 1;
		}
	} while (c1);

	return 0;		// strings are equal
}

char *Q_strlwr( char *s1 ) {
	char	*s;

	s = s1;
	while ( *s ) {
		*s = tolower(*s);
		s++;
	}
	return s1;
}

char *Q_strupr( char *s1 ) {
	char	*s;

	s = s1;
	while ( *s ) {
		*s = toupper(*s);
		s++;
	}
	return s1;
}

// never goes past bounds or leaves without a terminating 0
void Q_strcat( char *dest, int size, const char *src ) {
	if ( !dest || !src || size <= 0 ) {
		fprintf( stderr, "WARNING: Q_strcat: invalid destination or non-positive size (%d)\n", size );
		return;
	}

	const size_t l1 = strlen( dest );
	if ( l1 >= static_cast<size_t>( size ) ) {
		fprintf( stderr, "WARNING: Q_strcat: buffer already overflowed (len=%zu, size=%d)\n", l1, size );
		return;
	}
	const size_t srcLen = strlen( src );
	if ( srcLen + 1 > static_cast<size_t>( size ) - l1 ) {
		fprintf( stderr, "WARNING: Q_strcat: overflow appending %zu bytes to %zu/%d\n", srcLen, l1, size );
		return;
	}
	Q_strncpyz( dest + l1, src, size - static_cast<int>( l1 ) );
}

/*
* Find the first occurrence of find in s.
*/
const char *Q_stristr( const char *s, const char *find )
{
	char c, sc;
	size_t len;

	if ((c = *find++) != 0)
	{
		if (c >= 'a' && c <= 'z')
		{
			c -= ('a' - 'A');
		}
		len = strlen(find);
		do
		{
			do
			{
				if ((sc = *s++) == 0)
					return nullptr;
				if (sc >= 'a' && sc <= 'z')
				{
					sc -= ('a' - 'A');
				}
			} while (sc != c);
		} while (Q_stricmpn(s, find, len) != 0);
		s--;
	}
	return s;
}

int Q_PrintStrlen( const char *string ) {
	int			len;
	const char	*p;

	if( !string ) {
		return 0;
	}

	len = 0;
	p = string;
	while( *p ) {
		if( Q_IsColorString( p ) ) {
			p += 2;
			continue;
		}
		p++;
		len++;
	}

	return len;
}

int Q_PrintStrLenTo(const char *str, int chars, char *color) {
	int		offset = 0;
	char	lastColor = 0;
	int		i;

	for (i = 0; i < chars && str[i]; i++) {
		if (Q_IsColorString(&str[i])) {
			i++;
			lastColor = str[i];
		} else {
			offset++;
		}
	}

	if (color) {
		*color = lastColor;
	}

	return offset;
}


char *Q_CleanStr( char *string ) {
	char*	d;
	char*	s;
	int		c;

	s = string;
	d = string;
	while ((c = *s) != 0 ) {
		if ( Q_IsColorString( s ) ) {
			s++;
		}
		else if ( c >= 0x20 && c <= 0x7E ) {
			*d++ = c;
		}
		s++;
	}
	*d = '\0';

	return string;
}

/*
==================
Q_StripColor

Strips coloured strings in-place using multiple passes: "fgs^^56fds" -> "fgs^6fds" -> "fgsfds"

This function modifies INPUT (is mutable)

(Also strips ^8 and ^9)
==================
*/
void Q_StripColor(char *text)
{
	qboolean doPass = qtrue;
	char *read;
	char *write;

	while ( doPass )
	{
		doPass = qfalse;
		read = write = text;
		while ( *read )
		{
			if ( Q_IsColorStringExt(read) )
			{
				doPass = qtrue;
				read += 2;
			}
			else
			{
				// Avoid writing the same data over itself
				if (write != read)
				{
					*write = *read;
				}
				write++;
				read++;
			}
		}
		if ( write < read )
		{
			// Add trailing NUL byte if string has shortened
			*write = '\0';
		}
	}
}

/*
Q_strstrip

Description:	Replace strip[x] in string with repl[x] or remove characters entirely
Mutates:		string
Return:			--

Examples:		Q_strstrip( "Bo\nb is h\rairy!!", "\n\r!", "123" );	// "Bo1b is h2airy33"
Q_strstrip( "Bo\nb is h\rairy!!", "\n\r!", "12" );	// "Bo1b is h2airy"
Q_strstrip( "Bo\nb is h\rairy!!", "\n\r!", NULL );	// "Bob is hairy"
*/

void Q_strstrip( char *string, const char *strip, const char *repl )
{
	char		*out=string, *p=string, c;
	const char	*s=strip;
	int			replaceLen = repl?strlen( repl ):0, offset=0;
	qboolean	recordChar = qtrue;

	while ( (c = *p++) != '\0' )
	{
		recordChar = qtrue;
		for ( s=strip; *s; s++ )
		{
			offset = s-strip;
			if ( c == *s )
			{
				if ( !repl || offset >= replaceLen )
					recordChar = qfalse;
				else
					c = repl[offset];
				break;
			}
		}
		if ( recordChar )
			*out++ = c;
	}
	*out = '\0';
}

/*
Q_strchrs

Description:	Find any characters in a string. Think of it as a shorthand strchr loop.
Mutates:		--
Return:			first instance of any characters found
otherwise NULL
*/

const char *Q_strchrs( const char *string, const char *search )
{
	const char *p = string, *s = search;

	while ( *p != '\0' )
	{
		for ( s=search; *s; s++ )
		{
			if ( *p == *s )
				return p;
		}
		p++;
	}

	return nullptr;
}

#if defined(_MSC_VER)
/*
=============
Q_vsnprintf

Special wrapper function for Microsoft's broken _vsnprintf() function.
MinGW comes with its own snprintf() which is not broken.
=============
*/

int Q_vsnprintf(char *str, size_t size, const char *format, va_list ap)
{
	int retval;

	retval = _vsnprintf(str, size, format, ap);

	if(retval < 0 || retval == size)
	{
		// Microsoft doesn't adhere to the C99 standard of vsnprintf,
		// which states that the return value must be the number of
		// bytes written if the output string had sufficient length.
		//
		// Obviously we cannot determine that value from Microsoft's
		// implementation, so we have no choice but to return size.

		str[size - 1] = '\0';
		return size;
	}

	return retval;
}
#endif

float Q_atof( const char *str )
{
	const float f = (float)strtod( str, nullptr );

	// The comparison is the test: a NaN is not equal to itself, and neither
	// infinity is less than the largest float. Written this way rather than
	// with isfinite() so that it needs no header this file does not already
	// have, and behaves the same under -ffast-math, where isfinite() is allowed
	// to answer whatever it likes.
	if ( !( f > -3.402823466e+38f && f < 3.402823466e+38f ) ) {
		return 0.0f;
	}

	return f;
}