/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "df_paths.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

namespace {

void StripTrailingSeps( char *path )
{
	size_t len = strlen( path );
	while ( len > 1 && ( path[len - 1] == '/' || path[len - 1] == '\\' ) ) {
		// Preserve Windows drive root like "C:\".
		if ( len == 3 && path[1] == ':' ) {
			break;
		}
		path[--len] = '\0';
	}
}

void AppendLogLine( char *buf, size_t bufSize, const char *line )
{
	if ( !buf || bufSize == 0 || !line ) {
		return;
	}
	const size_t used = strlen( buf );
	if ( used + 1 >= bufSize ) {
		return;
	}
	snprintf( buf + used, bufSize - used, "%s\n", line );
}

} // namespace

int DF3_CanonicalGameId( const char *raw, char *out, size_t outSize )
{
	if ( !raw || !raw[0] || !out || outSize == 0 ) {
		if ( out && outSize > 0 ) {
			out[0] = '\0';
		}
		return 0;
	}

	const size_t len = strlen( raw );
	if ( len >= outSize || len >= DF3_GAME_ID_MAX ) {
		out[0] = '\0';
		return 0;
	}

	// Refuse path separators, traversal dots, or whitespace in a game directory id.
	for ( size_t i = 0; i < len; ++i ) {
		const unsigned char c = (unsigned char)raw[i];
		const bool ok = ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) ||
						( c >= '0' && c <= '9' ) || c == '_' || c == '-';
		if ( !ok ) {
			out[0] = '\0';
			return 0;
		}
		out[i] = (char)tolower( c );
	}
	out[len] = '\0';
	return 1;
}

int DF3_DataRootFor( const char *explicitPath, const char *envPath,
					 const char *basePath, char *out, size_t outSize )
{
	if ( !out || outSize == 0 ) {
		return 0;
	}

	int written = -1;
	if ( explicitPath && explicitPath[0] ) {
		written = snprintf( out, outSize, "%s", explicitPath );
	} else if ( envPath && envPath[0] ) {
		written = snprintf( out, outSize, "%s", envPath );
	} else if ( basePath && basePath[0] ) {
		char cleanBase[512];
		const int bw = snprintf( cleanBase, sizeof( cleanBase ), "%s", basePath );
		if ( bw < 0 || (size_t)bw >= sizeof( cleanBase ) ) {
			out[0] = '\0';
			return 0;
		}
		StripTrailingSeps( cleanBase );
		written = snprintf( out, outSize, "%s/data", cleanBase );
	} else {
		written = snprintf( out, outSize, "data" );
	}

	if ( written < 0 || (size_t)written >= outSize ) {
		out[0] = '\0';
		return 0;
	}
	StripTrailingSeps( out );
	return 1;
}

int DF3_UserRootFor( const char *exeDir, char *out, size_t outSize )
{
	if ( !out || outSize == 0 ) {
		return 0;
	}
	if ( !exeDir || !exeDir[0] ) {
		const int w = snprintf( out, outSize, "user" );
		if ( w < 0 || (size_t)w >= outSize ) {
			out[0] = '\0';
			return 0;
		}
		return 1;
	}

	char cleanExe[512];
	const int ew = snprintf( cleanExe, sizeof( cleanExe ), "%s", exeDir );
	if ( ew < 0 || (size_t)ew >= sizeof( cleanExe ) ) {
		out[0] = '\0';
		return 0;
	}
	StripTrailingSeps( cleanExe );

	const int written = snprintf( out, outSize, "%s/user", cleanExe );
	if ( written < 0 || (size_t)written >= outSize ) {
		out[0] = '\0';
		return 0;
	}
	return 1;
}

int DF3_PreGameLogsDir( const char *userRoot, char *out, size_t outSize )
{
	if ( !userRoot || !userRoot[0] || !out || outSize == 0 ) {
		if ( out && outSize > 0 ) {
			out[0] = '\0';
		}
		return 0;
	}
	char cleanRoot[512];
	const int rw = snprintf( cleanRoot, sizeof( cleanRoot ), "%s", userRoot );
	if ( rw < 0 || (size_t)rw >= sizeof( cleanRoot ) ) {
		out[0] = '\0';
		return 0;
	}
	StripTrailingSeps( cleanRoot );

	const int written = snprintf( out, outSize, "%s/logs", cleanRoot );
	if ( written < 0 || (size_t)written >= outSize ) {
		out[0] = '\0';
		return 0;
	}
	return 1;
}

int DF3_UserGameDirFor( const char *userRoot, const char *gameId, char *out, size_t outSize )
{
	if ( !gameId || !gameId[0] ) {
		return DF3_PreGameLogsDir( userRoot, out, outSize );
	}
	if ( !userRoot || !userRoot[0] || !out || outSize == 0 ) {
		if ( out && outSize > 0 ) {
			out[0] = '\0';
		}
		return 0;
	}

	char cleanRoot[512];
	const int rw = snprintf( cleanRoot, sizeof( cleanRoot ), "%s", userRoot );
	if ( rw < 0 || (size_t)rw >= sizeof( cleanRoot ) ) {
		out[0] = '\0';
		return 0;
	}
	StripTrailingSeps( cleanRoot );

	const int written = snprintf( out, outSize, "%s/%s", cleanRoot, gameId );
	if ( written < 0 || (size_t)written >= outSize ) {
		out[0] = '\0';
		return 0;
	}
	return 1;
}

int DF3_DiscoverGames( const char *dataRoot, df3GameEntry_t *out, int maxGames,
					   char *skippedLog, size_t skippedLogSize )
{
	if ( skippedLog && skippedLogSize > 0 ) {
		skippedLog[0] = '\0';
	}
	if ( !dataRoot || !dataRoot[0] || !out || maxGames <= 0 ) {
		return 0;
	}

	std::vector<std::string> dirs;
	{
		std::error_code ec;
		std::filesystem::directory_iterator it( dataRoot, ec );
		const std::filesystem::directory_iterator end;
		for ( ; !ec && it != end; it.increment( ec ) ) {
			std::error_code ecDir;
			if ( it->is_directory( ecDir ) ) {
				dirs.push_back( it->path().filename().string() );
			}
		}
	}
	std::sort( dirs.begin(), dirs.end() );

	int count = 0;
	for ( const std::string &dir : dirs ) {
		char probePath[512];
		const int w = snprintf( probePath, sizeof( probePath ), "%s/%s/game.dfscript",
								dataRoot, dir.c_str() );
		if ( w < 0 || (size_t)w >= sizeof( probePath ) || dir.size() >= DF3_GAME_ID_MAX ) {
			continue;
		}
		FILE *f = fopen( probePath, "rb" );
		if ( !f ) {
			char msg[256];
			snprintf( msg, sizeof( msg ),
					  "DF3: data/%s has no game.dfscript, so it is not a game",
					  dir.c_str() );
			AppendLogLine( skippedLog, skippedLogSize, msg );
			continue;
		}
		fclose( f );

		if ( count < maxGames ) {
			snprintf( out[count].id, sizeof( out[count].id ), "%s", dir.c_str() );
			snprintf( out[count].scriptPath, sizeof( out[count].scriptPath ), "%s", probePath );
			count++;
		}
	}
	return count;
}

int DF3_CheckWritable( const char *dir, char *err, size_t errSize )
{
	if ( err && errSize > 0 ) {
		err[0] = '\0';
	}
	if ( !dir || !dir[0] ) {
		if ( err && errSize > 0 ) {
			snprintf( err, errSize, "user data directory path is empty" );
		}
		return 0;
	}

	char probe[1024];
	const int w = snprintf( probe, sizeof( probe ), "%s/.df3_write_probe", dir );
	if ( w < 0 || (size_t)w >= sizeof( probe ) ) {
		if ( err && errSize > 0 ) {
			snprintf( err, errSize, "the user data path %s is too long", dir );
		}
		return 0;
	}

	// Real write+remove probe rather than access(): read-only mounts and ACLs
	// only answer honestly to creating a file.
	FILE *f = fopen( probe, "wb" );
	if ( !f ) {
		if ( err && errSize > 0 ) {
			snprintf( err, errSize,
					  "cannot write to %s -- saves, settings and logs go there; "
					  "unpack the engine in a writable folder or pass +set fs_homepath <writable dir>",
					  dir );
		}
		return 0;
	}
	fclose( f );
	remove( probe );
	return 1;
}

int DF3_DirExists( const char *path )
{
	if ( !path || !path[0] ) {
		return 0;
	}
	std::error_code ec;
	return std::filesystem::is_directory( path, ec ) ? 1 : 0;
}
