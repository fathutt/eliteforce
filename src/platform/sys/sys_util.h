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

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

// Pure platform helpers (FND-124) kept header-only so both platform code
// (sys_win32.cpp / sys_unix.cpp / sv_main.cpp) and host unit tests exercise
// the exact same logic without needing Windows or multi-socket hardware.

static inline bool DF3_WinIsPathSep( char c ) {
	return c == '\\' || c == '/';
}

static inline void DF3_WinBasename( const char *path, char *out, size_t outSize ) {
	if ( !out || outSize == 0 ) {
		return;
	}
	if ( !path || !path[0] ) {
		out[0] = '\0';
		return;
	}

	size_t end = std::strlen( path );
	while ( end > 1 && DF3_WinIsPathSep( path[end - 1] ) ) {
		end--;
	}
	size_t start = end;
	while ( start > 0 && !DF3_WinIsPathSep( path[start - 1] ) ) {
		start--;
	}
	size_t copyLen = end - start;
	if ( copyLen >= outSize ) {
		copyLen = outSize - 1;
	}
	std::memcpy( out, path + start, copyLen );
	out[copyLen] = '\0';
}

static inline void DF3_WinDirname( const char *path, char *out, size_t outSize ) {
	if ( !out || outSize == 0 ) {
		return;
	}
	if ( !path || !path[0] ) {
		out[0] = '\0';
		return;
	}

	size_t len = std::strlen( path );
	if ( len >= outSize ) {
		len = outSize - 1;
	}
	std::memcpy( out, path, len );
	out[len] = '\0';

	size_t idx = len - 1;
	while ( idx > 0 && !DF3_WinIsPathSep( out[idx] ) ) {
		idx--;
	}
	out[idx] = '\0';
}

// Parse hex CPU affinity mask (0 = all cores; invalid/empty = core 0 only).
static inline uint64_t DF3_ParseAffinityMask( const char *str ) {
	if ( !str ) {
		return 1;
	}
	const unsigned char *p = reinterpret_cast<const unsigned char *>( str );
	while ( *p && std::isspace( *p ) ) {
		p++;
	}
	if ( !*p || *p == '-' || *p == '+' ) {
		return 1;
	}
	char *end = nullptr;
	const unsigned long long parsed = std::strtoull( reinterpret_cast<const char *>( p ), &end, 16 );
	if ( end == reinterpret_cast<const char *>( p ) ) {
		return 1;
	}
	return static_cast<uint64_t>( parsed );
}

// Safe against >= 32-core signed shift UB (1 << numCores / 1 << i).
static inline bool DF3_AffinityIncludesCpu( uint64_t mask, int cpuIndex ) {
	if ( cpuIndex < 0 ) {
		return false;
	}
	if ( mask == 0 ) {
		return true; // 0 means all online cores
	}
	if ( cpuIndex >= 64 ) {
		return false;
	}
	return ( mask & ( UINT64_C( 1 ) << cpuIndex ) ) != 0;
}

static inline int DF3_ClampSvFps( int fps ) {
	if ( fps < 1 ) {
		return 10;
	}
	if ( fps > 1000 ) {
		return 1000;
	}
	return fps;
}
