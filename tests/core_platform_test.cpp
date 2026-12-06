/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for FND-124 platform helpers: 64-bit affinity mask parsing and
// >=32-core bit checks (no signed shift UB), Windows basename/dirname with both
// slash types, sv_fps clamping, and the Windows UTF-8 activeCodePage manifest.

#include "sys_util.h"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>

static int g_fails = 0;

#define CHECK(cond, msg) do { \
	if ( !(cond) ) { \
		std::fprintf( stderr, "FAIL: %s (line %d)\n", (msg), __LINE__ ); \
		g_fails++; \
	} \
} while ( 0 )

static void TestAffinity( void ) {
	CHECK( DF3_ParseAffinityMask( nullptr ) == 1, "null affinity defaults to 1" );
	CHECK( DF3_ParseAffinityMask( "" ) == 1, "empty affinity defaults to 1" );
	CHECK( DF3_ParseAffinityMask( "xyz" ) == 1, "garbage affinity defaults to 1" );
	CHECK( DF3_ParseAffinityMask( "-1" ) == 1, "negative affinity defaults to 1" );
	CHECK( DF3_ParseAffinityMask( "0" ) == 0, "0 means all cores" );
	CHECK( DF3_ParseAffinityMask( "FF" ) == 0xFFu, "hex byte mask" );
	CHECK( DF3_ParseAffinityMask( "100000001" ) == UINT64_C( 0x100000001 ), "64-bit mask preserves upper bits" );

	// 0 = all cores, including >= 32 and >= 64 without shift UB
	for ( int cpu = 0; cpu < 128; cpu++ ) {
		CHECK( DF3_AffinityIncludesCpu( 0, cpu ), "mask 0 includes every cpu" );
	}
	CHECK( !DF3_AffinityIncludesCpu( 0, -1 ), "negative cpu excluded" );

	// Explicit 64-bit mask covering bit 0 and bit 32 (would UB with 1 << 32)
	const uint64_t highMask = UINT64_C( 1 ) | ( UINT64_C( 1 ) << 32 ) | ( UINT64_C( 1 ) << 63 );
	CHECK( DF3_AffinityIncludesCpu( highMask, 0 ), "bit 0 set" );
	CHECK( !DF3_AffinityIncludesCpu( highMask, 1 ), "bit 1 clear" );
	CHECK( DF3_AffinityIncludesCpu( highMask, 32 ), "bit 32 set" );
	CHECK( DF3_AffinityIncludesCpu( highMask, 63 ), "bit 63 set" );
	CHECK( !DF3_AffinityIncludesCpu( highMask, 64 ), "bit 64 out of explicit 64-bit mask" );
}

static void TestWinPaths( void ) {
	char buf[64];

	DF3_WinBasename( "", buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "" ) == 0, "basename empty" );
	DF3_WinBasename( "C:\\df3\\df3.exe", buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "df3.exe" ) == 0, "basename backslash" );
	DF3_WinBasename( "C:/df3/df3.exe", buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "df3.exe" ) == 0, "basename forward slash" );
	DF3_WinBasename( "C:/df3/sub///", buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "sub" ) == 0, "basename strips trailing forward slashes" );
	DF3_WinBasename( "df3.exe", buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "df3.exe" ) == 0, "basename bare name" );

	DF3_WinDirname( "", buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "" ) == 0, "dirname empty" );
	DF3_WinDirname( "C:\\df3\\df3.exe", buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "C:\\df3" ) == 0, "dirname backslash" );
	DF3_WinDirname( "C:/df3/df3.exe", buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "C:/df3" ) == 0, "dirname forward slash" );
	DF3_WinDirname( "C:/df3\\sub/df3.exe", buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "C:/df3\\sub" ) == 0, "dirname mixed slashes" );
	DF3_WinDirname( "df3.exe", buf, sizeof( buf ) );
	CHECK( std::strcmp( buf, "" ) == 0, "dirname bare name" );
}

static void TestSvFps( void ) {
	CHECK( DF3_ClampSvFps( -10 ) == 10, "negative sv_fps resets to 10" );
	CHECK( DF3_ClampSvFps( 0 ) == 10, "zero sv_fps resets to 10" );
	CHECK( DF3_ClampSvFps( 1 ) == 1, "sv_fps 1 valid" );
	CHECK( DF3_ClampSvFps( 20 ) == 20, "sv_fps 20 valid" );
	CHECK( DF3_ClampSvFps( 1000 ) == 1000, "sv_fps 1000 valid" );
	CHECK( DF3_ClampSvFps( 1001 ) == 1000, "sv_fps 1001 clamped to 1000" );
	CHECK( DF3_ClampSvFps( 2000 ) == 1000, "sv_fps 2000 clamped to 1000" );
	CHECK( DF3_ClampSvFps( std::numeric_limits<int>::max() ) == 1000, "sv_fps INT_MAX clamped" );
	CHECK( 1000 / DF3_ClampSvFps( 2000 ) >= 1, "frameMsec always >= 1" );
}

static void TestManifestUtf8( const char *manifestPath ) {
	std::ifstream in( manifestPath );
	CHECK( in.good(), "win_manifest.manifest readable" );
	if ( !in.good() ) {
		return;
	}
	std::ostringstream ss;
	ss << in.rdbuf();
	const std::string xml = ss.str();
	CHECK( xml.find( "activeCodePage" ) != std::string::npos, "manifest declares activeCodePage" );
	CHECK( xml.find( ">UTF-8</activeCodePage>" ) != std::string::npos, "manifest sets activeCodePage to UTF-8" );
}

int main( int argc, char **argv ) {
	TestAffinity();
	TestWinPaths();
	TestSvFps();
	CHECK( argc >= 2, "manifest path argument provided" );
	if ( argc >= 2 ) {
		TestManifestUtf8( argv[1] );
	}
	if ( g_fails ) {
		std::fprintf( stderr, "core_platform_test: %d failure(s)\n", g_fails );
		return 1;
	}
	std::printf( "core_platform_test: ok\n" );
	return 0;
}
