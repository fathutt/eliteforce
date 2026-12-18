/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// LOAD-08: Unit tests for df3::PreloadCache and df3::ParseNextMapCommand.

#include "src/core/preload_cache.h"

#include <cstdio>
#include <string>
#include <vector>

namespace
{

int g_checks = 0;
int g_failures = 0;

#define CHECK( cond )                                                                 \
	do {                                                                              \
		++g_checks;                                                                   \
		if ( !( cond ) ) {                                                            \
			std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond );    \
			++g_failures;                                                             \
		}                                                                             \
	} while ( 0 )

void TestParseNextMap()
{
	CHECK( df3::ParseNextMapCommand( "map kejim" ) == "kejim" );
	CHECK( df3::ParseNextMapCommand( "  devmap yavin1b  " ) == "yavin1b" );
	CHECK( df3::ParseNextMapCommand( "maptransition kor2 spawn_entry" ) == "kor2" );
	CHECK( df3::ParseNextMapCommand( "MAP \"artus.dfw\"; wait" ) == "artus" );
	CHECK( df3::ParseNextMapCommand( "disconnect" ).empty() );
	CHECK( df3::ParseNextMapCommand( "cinematic end" ).empty() );
	CHECK( df3::ParseNextMapCommand( "" ).empty() );
	CHECK( df3::ParseNextMapCommand( nullptr ).empty() );
}

void TestPreloadCache()
{
	df3::PreloadCache cache( 1024 );

	// Retained entry (.dfw read multiple times during map load).
	const std::vector<uint8_t> dfw( 400, 0x11 );
	const std::vector<uint8_t> dfl( 300, 0x22 );
	CHECK( cache.Put( "level/yavin1b.dfw", 1, dfw, true ) );
	CHECK( cache.Put( "light/yavin1b.dfl", 1, dfl, false ) );
	CHECK( cache.UsedBytes() == 700 );
	CHECK( cache.EntryCount() == 2 );

	// Case-insensitive & slash-normalized hit on retained entry twice.
	std::vector<uint8_t> out;
	CHECK( cache.Take( "LEVEL\\YAVIN1B.DFW", 1, out ) && out == dfw );
	CHECK( cache.Take( "/level/yavin1b.dfw", 1, out ) && out == dfw );
	CHECK( cache.EntryCount() == 2 );

	// Single-use entry (.dfl) evicted on first consume.
	CHECK( cache.Take( "light/yavin1b.dfl", 1, out ) && out == dfl );
	CHECK( !cache.Take( "light/yavin1b.dfl", 1, out ) );
	CHECK( cache.UsedBytes() == 400 );

	// Stale VFS generation refused.
	CHECK( !cache.Take( "level/yavin1b.dfw", 2, out ) );

	// Byte-cap eviction: adding 700B evicts oldest 400B so total stays <= 1024.
	const std::vector<uint8_t> big( 700, 0x33 );
	CHECK( cache.Put( "level/kejim.dfw", 1, big, true ) );
	CHECK( cache.UsedBytes() == 700 );
	CHECK( !cache.Take( "level/yavin1b.dfw", 1, out ) );
	CHECK( cache.Take( "level/kejim.dfw", 1, out ) && out == big );

	// Oversized single entry refused cleanly.
	CHECK( !cache.Put( "level/huge.dfw", 1, std::vector<uint8_t>( 2048, 0 ), true ) );

	// Generation bump clears old entries.
	CHECK( cache.Put( "level/coruscant.dfw", 2, std::vector<uint8_t>( 128, 0x44 ), true ) );
	CHECK( cache.EntryCount() == 1 && cache.UsedBytes() == 128 );
	CHECK( cache.HitCount() == 4 );

	// ClearRetained drops retained .dfw while preserving single-use .dfmap.
	const std::vector<uint8_t> dfmap( 96, 0x55 );
	CHECK( cache.Put( "level/coruscant.dfmap", 2, dfmap, false ) );
	CHECK( cache.EntryCount() == 2 && cache.UsedBytes() == 224 );
	cache.ClearRetained();
	CHECK( cache.EntryCount() == 1 && cache.UsedBytes() == 96 );
	CHECK( !cache.Take( "level/coruscant.dfw", 2, out ) );
	CHECK( cache.Take( "level/coruscant.dfmap", 2, out ) && out == dfmap );
	CHECK( cache.EntryCount() == 0 && cache.UsedBytes() == 0 );

	cache.Clear();
	CHECK( cache.EntryCount() == 0 && cache.UsedBytes() == 0 );
}

} // namespace

int main()
{
	TestParseNextMap();
	TestPreloadCache();

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "preload_cache_test: %d of %d checks failed\n", g_failures, g_checks );
		return 1;
	}
	std::printf( "preload_cache_test: %d check(s) passed\n", g_checks );
	return 0;
}
