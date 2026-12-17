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

#include <cstdio>
#include <filesystem>
#include <string>

namespace df3 {

// Atomic file write via <path>.tmp + flush + close + rename (FND-81).
// Removes the temporary file on any write/rename failure so the target file is
// never left truncated or half-written.
inline bool vk_write_file_atomic( const std::string &path, const void *data, size_t size )
{
	if ( path.empty() || ( size > 0 && !data ) ) {
		return false;
	}

	const std::string tmpPath = path + ".tmp";
	std::error_code ec;
	const std::filesystem::path parent = std::filesystem::path( path ).parent_path();
	if ( !parent.empty() ) {
		std::filesystem::create_directories( parent, ec );
	}

	std::FILE *f = std::fopen( tmpPath.c_str(), "wb" );
	if ( !f ) {
		return false;
	}

	bool ok = true;
	if ( size > 0 && std::fwrite( data, 1, size, f ) != size ) {
		ok = false;
	}
	if ( ok && std::fflush( f ) != 0 ) {
		ok = false;
	}
	if ( std::ferror( f ) != 0 ) {
		ok = false;
	}
	if ( std::fclose( f ) != 0 ) {
		ok = false;
	}

	if ( !ok ) {
		std::filesystem::remove( tmpPath, ec );
		return false;
	}

	std::filesystem::rename( tmpPath, path, ec );
	if ( ec ) {
		std::error_code rmEc;
		std::filesystem::remove( tmpPath, rmEc );
		return false;
	}

	return true;
}

// Compute a safe [firstDrawSurf, clampedEnd) slice inside drawSurfs[maxDrawSurfs]
// without wrapping or passing a negative count to R_SortDrawSurfs (FND-82).
// Returns true iff outCount > 0.
inline bool vk_clamp_drawsurf_range( int firstDrawSurf, int numDrawSurfs, int maxDrawSurfs, int &outCount )
{
	outCount = 0;
	if ( maxDrawSurfs <= 0 || firstDrawSurf < 0 || firstDrawSurf >= maxDrawSurfs ) {
		return false;
	}
	if ( numDrawSurfs > maxDrawSurfs ) {
		numDrawSurfs = maxDrawSurfs;
	}
	if ( numDrawSurfs <= firstDrawSurf ) {
		return false;
	}
	outCount = numDrawSurfs - firstDrawSurf;
	return true;
}

} // namespace df3
