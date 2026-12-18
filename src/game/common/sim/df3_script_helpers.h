/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_SCRIPT_HELPERS_H
#define DF3_SCRIPT_HELPERS_H

#include <stddef.h>
#include <stdlib.h>

// Parses "+N" / "-N" relative numeric adjustments used by script float getters/setters.
inline float DF3_CheckStringCounterIncrement( const char *string )
{
	if ( !string )
	{
		return 0.0f;
	}
	if ( string[0] == '+' && string[1] )
	{
		return static_cast<float>( strtod( &string[1], nullptr ) );
	}
	if ( string[0] == '-' && string[1] )
	{
		return static_cast<float>( -strtod( &string[1], nullptr ) );
	}
	return 0.0f;
}

// Sanitizes a dev_screenshot name to [A-Za-z0-9_-] to prevent command injection / traversal.
inline size_t DF3_SanitizeScreenshotName( const char *name, char *outBuf, size_t outSize )
{
	if ( !outBuf || outSize == 0 )
	{
		return 0;
	}
	outBuf[0] = '\0';
	if ( !name || !name[0] )
	{
		return 0;
	}
	size_t out = 0;
	for ( const char *p = name; *p && out + 1 < outSize; ++p )
	{
		const unsigned char c = static_cast<unsigned char>( *p );
		if ( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) ||
			 ( c >= '0' && c <= '9' ) || c == '_' || c == '-' )
		{
			outBuf[out++] = static_cast<char>( c );
		}
	}
	outBuf[out] = '\0';
	return out;
}

#endif // DF3_SCRIPT_HELPERS_H
