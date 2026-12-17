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

#include <cstddef>
#include <cstdio>
#include <cstring>

// Copy src into dst, collapsing only "\n" into a real newline.
// Other backslashes (including a trailing '\') are preserved verbatim, and dst
// is always NUL-terminated when dstSize > 0.
inline size_t G_UnescapeNewlines( const char *src, char *dst, size_t dstSize )
{
	if ( !dst || dstSize == 0 ) {
		return 0;
	}
	if ( !src ) {
		dst[0] = '\0';
		return 0;
	}

	const size_t len = std::strlen( src );
	size_t out = 0;
	for ( size_t i = 0; i < len && out + 1 < dstSize; ++i ) {
		if ( src[i] == '\\' && ( i + 1 ) < len && src[i + 1] == 'n' ) {
			dst[out++] = '\n';
			++i;
		} else {
			dst[out++] = src[i];
		}
	}
	dst[out] = '\0';
	return out;
}

// Parse up to 3 floats into out, zero-initializing out first so partial or
// malformed values never leave uninitialized stack garbage in out.
inline int G_ParseVec3( const char *str, float out[3] )
{
	out[0] = 0.0f;
	out[1] = 0.0f;
	out[2] = 0.0f;
	if ( !str || !str[0] ) {
		return 0;
	}
	const int read = std::sscanf( str, "%f %f %f", &out[0], &out[1], &out[2] );
	return read > 0 ? read : 0;
}

// Parse up to 4 floats into out, zero-initializing out first.
inline int G_ParseVec4( const char *str, float out[4] )
{
	out[0] = 0.0f;
	out[1] = 0.0f;
	out[2] = 0.0f;
	out[3] = 0.0f;
	if ( !str || !str[0] ) {
		return 0;
	}
	const int read = std::sscanf( str, "%f %f %f %f", &out[0], &out[1], &out[2], &out[3] );
	return read > 0 ? read : 0;
}
