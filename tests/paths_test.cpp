/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FMT-10: unit tests for install layout paths, game discovery, and write-probe.

#include "../src/core/df_paths.h"

#include <stdio.h>
#include <string.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

#ifndef _WIN32
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace {

int g_failed = 0;
int g_checked = 0;

void Check( bool cond, const char *what, int line )
{
	g_checked++;
	if ( !cond ) {
		fprintf( stderr, "FAIL (line %d): %s\n", line, what );
		g_failed++;
	}
}

#define CHECK( x ) Check( ( x ), #x, __LINE__ )

void WriteText( const std::filesystem::path &p, const char *text )
{
	std::filesystem::create_directories( p.parent_path() );
	std::ofstream ofs( p, std::ios::binary );
	ofs << text;
}

} // namespace

int main( int argc, char **argv )
{
	// 1. Canonical game directory id validation.
	{
		char out[DF3_GAME_ID_MAX];
		CHECK( DF3_CanonicalGameId( "ja", out, sizeof( out ) ) == 1 );
		CHECK( strcmp( out, "ja" ) == 0 );
		CHECK( DF3_CanonicalGameId( "JO", out, sizeof( out ) ) == 1 );
		CHECK( strcmp( out, "jo" ) == 0 );
		CHECK( DF3_CanonicalGameId( "Custom_Game-2", out, sizeof( out ) ) == 1 );
		CHECK( strcmp( out, "custom_game-2" ) == 0 );

		// Reject empty, traversal, separators, spaces, and tiny buffer.
		CHECK( DF3_CanonicalGameId( "", out, sizeof( out ) ) == 0 );
		CHECK( DF3_CanonicalGameId( nullptr, out, sizeof( out ) ) == 0 );
		CHECK( DF3_CanonicalGameId( "../evil", out, sizeof( out ) ) == 0 );
		CHECK( DF3_CanonicalGameId( "ja/sub", out, sizeof( out ) ) == 0 );
		CHECK( DF3_CanonicalGameId( "ja\\sub", out, sizeof( out ) ) == 0 );
		CHECK( DF3_CanonicalGameId( "jedi academy", out, sizeof( out ) ) == 0 );
		CHECK( DF3_CanonicalGameId( "ja", out, 2 ) == 0 );
	}

	// 2. Data root priority: explicit > env > <base>/data, stripping trailing separators.
	{
		char out[256];
		CHECK( DF3_DataRootFor( "/opt/explicit/", "/opt/env", "/opt/exe", out, sizeof( out ) ) == 1 );
		CHECK( strcmp( out, "/opt/explicit" ) == 0 );

		CHECK( DF3_DataRootFor( "", "/opt/env///", "/opt/exe", out, sizeof( out ) ) == 1 );
		CHECK( strcmp( out, "/opt/env" ) == 0 );

		CHECK( DF3_DataRootFor( nullptr, "", "/opt/exe/", out, sizeof( out ) ) == 1 );
		CHECK( strcmp( out, "/opt/exe/data" ) == 0 );

		CHECK( DF3_DataRootFor( nullptr, nullptr, "/opt/exe", out, 4 ) == 0 );
	}

	// 3. User root, per-game user dir, and pre-game logs dir.
	{
		char out[256];
		CHECK( DF3_UserRootFor( "/opt/df3/", out, sizeof( out ) ) == 1 );
		CHECK( strcmp( out, "/opt/df3/user" ) == 0 );

		CHECK( DF3_PreGameLogsDir( "/opt/df3/user/", out, sizeof( out ) ) == 1 );
		CHECK( strcmp( out, "/opt/df3/user/logs" ) == 0 );

		CHECK( DF3_UserGameDirFor( "/opt/df3/user", "ja", out, sizeof( out ) ) == 1 );
		CHECK( strcmp( out, "/opt/df3/user/ja" ) == 0 );

		CHECK( DF3_UserGameDirFor( "/opt/df3/user", "", out, sizeof( out ) ) == 1 );
		CHECK( strcmp( out, "/opt/df3/user/logs" ) == 0 );
	}

	// 4. Game discovery & write-probe on a temporary sandbox.
	namespace fs = std::filesystem;
	const fs::path tmp = fs::temp_directory_path() / "df3_paths_test_sandbox";
	std::error_code ec;
	fs::remove_all( tmp, ec );
	fs::create_directories( tmp / "data" / "shared", ec );
	fs::create_directories( tmp / "data" / "manifest", ec );
	WriteText( tmp / "data" / "jo" / "game.dfscript", "@version 1\n@kind data\n" );
	WriteText( tmp / "data" / "ja" / "game.dfscript", "@version 1\n@kind data\n" );
	WriteText( tmp / "data" / "regular_file.txt", "not a dir" );

	{
		df3GameEntry_t games[DF3_GAMES_MAX];
		char skipped[1024];
		const int n = DF3_DiscoverGames( ( tmp / "data" ).string().c_str(),
										 games, DF3_GAMES_MAX, skipped, sizeof( skipped ) );
		CHECK( n == 2 );
		// Sorted alphabetically: ja before jo.
		CHECK( strcmp( games[0].id, "ja" ) == 0 );
		CHECK( strcmp( games[1].id, "jo" ) == 0 );
		CHECK( strstr( skipped, "data/shared has no game.dfscript" ) != nullptr );
		CHECK( strstr( skipped, "data/manifest has no game.dfscript" ) != nullptr );

		// Nonexistent data root returns 0 cleanly without crashing.
		CHECK( DF3_DiscoverGames( ( tmp / "nope" ).string().c_str(),
								  games, DF3_GAMES_MAX, skipped, sizeof( skipped ) ) == 0 );
	}

	// 5. Write-probe succeeds on writable dir and removes probe file; fails on missing dir.
	{
		char err[512];
		const fs::path writable = tmp / "user";
		fs::create_directories( writable, ec );
		CHECK( DF3_CheckWritable( writable.string().c_str(), err, sizeof( err ) ) == 1 );
		CHECK( err[0] == '\0' );
		CHECK( !fs::exists( writable / ".df3_write_probe" ) );

		CHECK( DF3_CheckWritable( ( tmp / "does_not_exist" ).string().c_str(), err, sizeof( err ) ) == 0 );
		CHECK( strstr( err, "cannot write to" ) != nullptr );

		CHECK( DF3_DirExists( writable.string().c_str() ) == 1 );
		CHECK( DF3_DirExists( ( tmp / "data" / "regular_file.txt" ).string().c_str() ) == 0 );
		CHECK( DF3_DirExists( ( tmp / "does_not_exist" ).string().c_str() ) == 0 );

#ifndef _WIN32
		if ( geteuid() != 0 ) {
			const fs::path roDir = tmp / "readonly";
			fs::create_directories( roDir, ec );
			chmod( roDir.string().c_str(), 0555 );
			CHECK( DF3_CheckWritable( roDir.string().c_str(), err, sizeof( err ) ) == 0 );
			CHECK( strstr( err, "cannot write to" ) != nullptr );
			chmod( roDir.string().c_str(), 0755 );
		}
#endif
	}

	fs::remove_all( tmp, ec );

	// 6. Optional: verify repository's own games/ tree discovers ef1 and ef2.
	if ( argc > 1 && argv[1][0] ) {
		df3GameEntry_t games[DF3_GAMES_MAX];
		char skipped[1024];
		const int n = DF3_DiscoverGames( argv[1], games, DF3_GAMES_MAX, skipped, sizeof( skipped ) );
		bool foundEf1 = false, foundEf2 = false;
		for ( int i = 0; i < n; ++i ) {
			if ( strcmp( games[i].id, "ef1" ) == 0 ) foundEf1 = true;
			if ( strcmp( games[i].id, "ef2" ) == 0 ) foundEf2 = true;
		}
		CHECK( n >= 2 );
		CHECK( foundEf1 );
		CHECK( foundEf2 );
		CHECK( strstr( skipped, "data/shared has no game.dfscript" ) != nullptr );
	}

	if ( g_failed ) {
		fprintf( stderr, "paths_test: %d of %d check(s) failed\n", g_failed, g_checked );
		return 1;
	}
	printf( "paths_test: %d check(s) passed\n", g_checked );
	return 0;
}
