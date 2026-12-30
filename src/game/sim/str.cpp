//-----------------------------------------------------------------------------
//
//  $Logfile:: /EF2/Code/DLLs/game/str.cpp                                   $
// $Revision:: 9                                                              $
//   $Author:: Singlis                                                        $
//     $Date:: 9/26/03 4:08p                                                  $
//
// Copyright (C) 1997 by Ritual Entertainment, Inc.
// All rights reserved.
//
// This source is may not be distributed and/or modified without
// expressly written permission by Ritual Entertainment, Inc.
//
//
// DESCRIPTION:
// Simple, DLL portable string class
//
// WARNING: This file is shared between game, cgame and possibly the user interface.
// It is instanced in each one of these directories because of the way that SourceSafe works.
//

#include "str.h"
#include <stdlib.h>
#include <ctype.h>
#include <stdio.h>
#include <stdarg.h>
#include "sim_legacy_types.h"

#ifdef _WIN32
#pragma warning(disable : 4244)     // 'conversion' conversion from 'type1' to 'type2', possible loss of data
#pragma warning(disable : 4710)     // function 'blah' not inlined
#endif

#include "sim_local.h"
#define STR_Error gi.Error

static const int STR_ALLOC_GRAN = 20;

char *str::tolower( char *s1 )
{
	char *s;
	
	s = s1;
	while( *s )
	{
		*s = ::tolower( *s );
		s++;
	   }
	
	return s1;
}

char *str::toupper( char *s1 )
{
	char *s;
	
	s = s1;
	while( *s )
	{
		*s = ::toupper( *s );
		s++;
	   }
	
	return s1;
}

int str::icmpn( const char *s1, const char *s2, int n )
{
	int c1;
	int c2;
	
	do
	{
		c1 = *s1++;
		c2 = *s2++;
		
		if ( !n-- )
		{
			// strings are equal until end point
			return 0;
		}
		
		if ( c1 != c2 )
		{
			if ( c1 >= 'a' && c1 <= 'z' )
            {
				c1 -= ( 'a' - 'A' );
			}
			
			if ( c2 >= 'a' && c2 <= 'z' )
            {
				c2 -= ( 'a' - 'A' );
			}
			
			if ( c1 < c2 )
            {
				// strings less than
				return -1;
			}
			else if ( c1 > c2 )
            {
				// strings greater than
				return 1;
            }
		}
	   }
	while( c1 );
	
	// strings are equal
	return 0;
}

int str::icmp( const char *s1, const char *s2 )
{
	int c1;
	int c2;
	
	do
	{
		c1 = *s1++;
		c2 = *s2++;
		
		if ( c1 != c2 )
		{
			if ( c1 >= 'a' && c1 <= 'z' )
            {
				c1 -= ( 'a' - 'A' );
			}
			
			if ( c2 >= 'a' && c2 <= 'z' )
            {
				c2 -= ( 'a' - 'A' );
			}
			
			if ( c1 < c2 )
            {
				// strings less than
				return -1;
			}
			else if ( c1 > c2 )
            {
				// strings greater than
				return 1;
            }
		}
	   }
	while( c1 );
	
	// strings are equal
	return 0;
}

int str::cmpn( const char *s1, const char *s2, int n )
{
	int c1;
	int c2;
	
	do
	{
		c1 = *s1++;
		c2 = *s2++;
		
		if ( !n-- )
		{
			// strings are equal until end point
			return 0;
		}
		
		if ( c1 < c2 )
		{
			// strings less than
			return -1;
		}
		else if ( c1 > c2 )
		{
			// strings greater than
			return 1;
		}
	   }
	while( c1 );
	
	// strings are equal
	return 0;
}

int str::cmp( const char *s1, const char *s2 )
{
	int c1;
	int c2;
	
	do
	{
		c1 = *s1++;
		c2 = *s2++;
		
		if ( c1 < c2 )
		{
			// strings less than
			return -1;
		}
		else if ( c1 > c2 )
		{
			// strings greater than
			return 1;
		}
	   }
	while( c1 );
	
	// strings are equal
	return 0;
}

/*
============
IsNumeric

Checks a string to see if it contains only numerical values.
============
*/
bool str::isNumeric( const char *str )
{
	size_t len;
	size_t i;
	bool dot;
	
	if ( *str == '-' )
	{
		str++;
	}
	
	dot = false;
	len = strlen( str );
	for( i = 0; i < len; i++ )
	{
		if ( !isdigit( str[ i ] ) )
		{
			if ( ( str[ i ] == '.' ) && !dot )
			{
				dot = true;
				continue;
			}
			return false;
		}
	}
	
	return true;
}

str operator+( const str& a, const float b )
{
	char text[ 64 ];
	
	str result( a );
	
	snprintf( text, sizeof( text ), "%f", b );
	result.append( text );
	
	return result;
}

str operator+( const str& a, const int b )
{
	char text[ 32 ];
	
	str result( a );
	
	snprintf( text, sizeof( text ), "%d", b );
	result.append( text );
	
	return result;
}

str operator+( const str& a, const unsigned b )
{
	char text[ 32 ];
	
	str result( a );
	
	snprintf( text, sizeof( text ), "%u", b );
	result.append( text );
	
	return result;
}

str& str::operator+=( const float a )
{
	char text[ 64 ];
	
	snprintf( text, sizeof( text ), "%f", a );
	append( text );
	
	return *this;
}

str& str::operator+=( const int a )
{
	char text[ 32 ];
	
	snprintf( text, sizeof( text ), "%d", a );
	append( text );
	
	return *this;
}

str& str::operator+=( const unsigned a )
{
	char text[ 32 ];
	
	snprintf( text, sizeof( text ), "%u", a );
	append( text );
	
	return *this;
}

void str::CapLength( int newlen )
{
	assert ( data );

	if ( newlen < 0 )
		newlen = 0;

	if ( length() <= newlen )
		return;
	
	data[newlen] = 0;
	len = newlen;
}

void str::EnsureAlloced( int amount, bool keepold )
{
	if ( !data )
		data = buffer;
	
	char *newbuffer;
	bool wasalloced = ( alloced != 0 );
	int old_size;
	
	// See if enough already allocated
	
	if ( amount <= alloced )
		return;
	
	old_size = alloced;
	
	assert ( amount );
	
	// Calculate new alloc size
	
	int newsize, mod;
	
	mod = amount % STR_ALLOC_GRAN;
	
	if ( !mod )
		newsize = amount;
	else
		newsize = amount + STR_ALLOC_GRAN - mod;
	
	alloced = newsize;
	
	// Allocate the new buffer
	
	newbuffer = new char[ alloced ];
	
	if ( !newbuffer )
		STR_Error( ERR_FATAL, "Str: failed on allocation of %i bytes", alloced );
	
	if ( wasalloced && keepold )
	{
		const int copyLen = ( len >= 0 && len < old_size ) ? ( len + 1 ) : old_size;
		memcpy( newbuffer, data, static_cast<size_t>( copyLen ) );
		newbuffer[ copyLen - 1 ] = '\0';
	}
	
	// Delete old buffer if necessary
	
	if ( data != buffer )
	{
		delete [] data;
	}
	
	data = newbuffer;
}

void str::BackSlashesToSlashes( void )
{
	int i;
	
	for ( i = 0 ; i < len ; i++ )
	{
		if ( data[i] == '\\' )
			data[i] = '/';
	}
}

void str::snprintf( char *dst, int size, const char *fmt, ... )
{
	va_list		argptr;

	if ( !dst || size <= 0 )
	{
		return;
	}

	va_start (argptr,fmt);
	const int len = vsnprintf (dst, static_cast<size_t>( size ), fmt, argptr);
	va_end (argptr);

	if ( len < 0 )
	{
		dst[0] = '\0';
	}
	dst[size - 1] = '\0';
}
