/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_CORE_FS_LOOSE_PATH_H
#define DF3_CORE_FS_LOOSE_PATH_H

// FND-69: Canonical relative path normalization for the loose-file index
// (lowercase, '\\' -> '/', collapse repeated '/', strip leading '/' and './'
// segments). Returns false if the output buffer is too small.

#include <stddef.h>

static inline bool FS_LooseNormalizePath( const char *in, char *out, size_t outSize )
{
	if ( !in || !out || outSize == 0 )
		return false;

	size_t w = 0;
	const char *p = in;

	while ( *p )
	{
		// Skip leading or repeated slashes.
		while ( *p == '/' || *p == '\\' )
			++p;
		if ( !*p )
			break;

		// Measure next path segment.
		const char *segStart = p;
		while ( *p && *p != '/' && *p != '\\' )
			++p;
		const size_t segLen = static_cast<size_t>( p - segStart );

		// Drop redundant "." segments.
		if ( segLen == 1 && segStart[0] == '.' )
			continue;

		if ( w > 0 )
		{
			if ( w + 1 >= outSize )
			{
				out[0] = '\0';
				return false;
			}
			out[w++] = '/';
		}

		if ( w + segLen >= outSize )
		{
			out[0] = '\0';
			return false;
		}
		for ( size_t i = 0; i < segLen; ++i )
		{
			char c = segStart[i];
			if ( c >= 'A' && c <= 'Z' )
				c = static_cast<char>( c - 'A' + 'a' );
			out[w++] = c;
		}
	}

	out[w] = '\0';
	return true;
}

#endif // DF3_CORE_FS_LOOSE_PATH_H
