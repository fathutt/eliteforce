/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#ifndef DF3_SAVED_GAME_CSTRING_H
#define DF3_SAVED_GAME_CSTRING_H

#include <stddef.h>
#include <string.h>

/*
Validates a C-string payload read from a saved-game chunk:
- data must be non-NULL (rejects empty chunks whose std::vector::data() may be NULL);
- size must be >= 1;
- if maxCap > 0, size must be <= maxCap;
- the final byte data[size - 1] must be '\0' so C-string consumers never read past
  the chunk buffer or stack array.
*/
static inline int DF3_SgValidateCString( const void *data, int size, int maxCap )
{
	const char *bytes;

	if ( !data || size < 1 ) {
		return 0;
	}
	if ( maxCap > 0 && size > maxCap ) {
		return 0;
	}
	bytes = (const char *)data;
	return bytes[size - 1] == '\0';
}

/*
Validates and copies a C-string chunk payload into dst[cap].
If exactSize > 0, the chunk size must equal exactSize (fixed-size save buffers).
If dst is NULL, still validates the payload without copying.
On failure, clears dst[0] = '\0' when dst != NULL and cap > 0, and returns 0.
*/
static inline int DF3_SgCopyCString(
	const void *data, int size, char *dst, int cap, int exactSize )
{
	if ( exactSize > 0 && size != exactSize ) {
		if ( dst && cap > 0 ) {
			dst[0] = '\0';
		}
		return 0;
	}
	if ( !DF3_SgValidateCString( data, size, dst ? cap : 0 ) ) {
		if ( dst && cap > 0 ) {
			dst[0] = '\0';
		}
		return 0;
	}
	if ( dst ) {
		if ( cap < size ) {
			if ( cap > 0 ) {
				dst[0] = '\0';
			}
			return 0;
		}
		memcpy( dst, data, (size_t)size );
	}
	return 1;
}

#ifdef DF3_SAVED_GAME_HELPER_INCLUDED
namespace df3
{

inline const char* sg_checked_cstring( SavedGameHelper& sgh, int max_cap = 0 )
{
	const void* data = sgh.get_buffer_data();
	const int size = sgh.get_buffer_size();
	if ( !DF3_SgValidateCString( data, size, max_cap ) ) {
		sgh.throw_error();
		return "";
	}
	return static_cast<const char*>( data );
}

inline void sg_ensure_cstring( SavedGameHelper& sgh, const char* buf, int size )
{
	if ( !DF3_SgValidateCString( buf, size, size ) ) {
		sgh.throw_error();
	}
}

inline bool sg_try_copy_cstring(
	SavedGameHelper& sgh, char* dst, int cap, int exact_size = 0 )
{
	return DF3_SgCopyCString(
		sgh.get_buffer_data(), sgh.get_buffer_size(), dst, cap, exact_size ) != 0;
}

} // namespace df3
#endif /* DF3_SAVED_GAME_HELPER_INCLUDED */

#endif /* DF3_SAVED_GAME_CSTRING_H */
