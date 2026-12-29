/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// GAME-09: Red-to-green acceptance tests for deterministic PCG32 PRNG,
// cross-level state isolation, and Archiver mid-run save/reload equivalence.

#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>

#include "_pch_cpp.h"
#include "archive.h"
#include "g_utils.h"
#include "gamecvars.h"
#include "level.h"

namespace {

int gFailures = 0;

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFailures;
	}
}

struct MemFileEntry {
	std::vector<uint8_t> data;
	size_t cursor = 0;
};

struct MemVfsState {
	std::unordered_map<std::string, std::vector<uint8_t>> files;
	std::unordered_map<fileHandle_t, std::pair<std::string, MemFileEntry>> openWrites;
	fileHandle_t nextHandle = 1;
	std::unordered_map<std::string, cvar_t> cvars;
};

MemVfsState gMemVfs;

void *StubMalloc( int size ) {
	return std::malloc( size > 0 ? static_cast<size_t>( size ) : 1u );
}

void StubFree( void *ptr ) {
	std::free( ptr );
}

void StubPrintf( const char * /*fmt*/, ... ) {}

void StubError( int /*level*/, const char *fmt, ... ) {
	va_list ap;
	char buf[ 1024 ];
	va_start( ap, fmt );
	std::vsnprintf( buf, sizeof( buf ), fmt, ap );
	va_end( ap );
	std::fprintf( stderr, "StubError: %s\n", buf );
}

cvar_t *StubCvar( const char *name, const char *value, int /*flags*/ ) {
	const std::string key = name ? name : "";
	auto &cv = gMemVfs.cvars[ key ];
	if ( value ) {
		cv.integer = std::atoi( value );
		cv.value = static_cast<float>( std::atof( value ) );
	}
	return &cv;
}

void StubSetConfigstring( int /*index*/, const char * /*val*/ ) {}

void StubLoadLevelStrings( const char * /*levelName*/ ) {}

void StubGetLevelDefs( const char * /*name*/,
	const char **environmentName,
	const char **levelName,
	const char **sublevelName ) {
	if ( environmentName ) {
		*environmentName = "";
	}
	if ( levelName ) {
		*levelName = "";
	}
	if ( sublevelName ) {
		*sublevelName = "";
	}
}

fileHandle_t StubFSOpenWrite( const char *qpath ) {
	if ( !qpath ) {
		return 0;
	}
	const fileHandle_t h = gMemVfs.nextHandle++;
	gMemVfs.openWrites[ h ] = { qpath, MemFileEntry{} };
	return h;
}

int StubFSWrite( const void *buffer, int len, fileHandle_t f ) {
	auto it = gMemVfs.openWrites.find( f );
	if ( it == gMemVfs.openWrites.end() || len < 0 ) {
		return 0;
	}
	MemFileEntry &entry = it->second.second;
	const size_t ulen = static_cast<size_t>( len );
	if ( entry.cursor + ulen > entry.data.size() ) {
		entry.data.resize( entry.cursor + ulen );
	}
	if ( ulen > 0 ) {
		std::memcpy( entry.data.data() + entry.cursor, buffer, ulen );
		entry.cursor += ulen;
	}
	return len;
}

int StubFSTell( fileHandle_t f ) {
	auto it = gMemVfs.openWrites.find( f );
	if ( it == gMemVfs.openWrites.end() ) {
		return 0;
	}
	return static_cast<int>( it->second.second.cursor );
}

int StubFSSeek( fileHandle_t f, long offset, int origin ) {
	auto it = gMemVfs.openWrites.find( f );
	if ( it == gMemVfs.openWrites.end() ) {
		return -1;
	}
	MemFileEntry &entry = it->second.second;
	long base = 0;
	if ( origin == FS_SEEK_CUR ) {
		base = static_cast<long>( entry.cursor );
	} else if ( origin == FS_SEEK_END ) {
		base = static_cast<long>( entry.data.size() );
	}
	const long target = base + offset;
	if ( target < 0 ) {
		return -1;
	}
	entry.cursor = static_cast<size_t>( target );
	if ( entry.cursor > entry.data.size() ) {
		entry.data.resize( entry.cursor, 0 );
	}
	return 0;
}

void StubFSClose( fileHandle_t f ) {
	auto it = gMemVfs.openWrites.find( f );
	if ( it == gMemVfs.openWrites.end() ) {
		return;
	}
	gMemVfs.files[ it->second.first ] = std::move( it->second.second.data );
	gMemVfs.openWrites.erase( it );
}

int StubFSReadFile( const char *name, void **buf, qboolean /*quiet*/ ) {
	if ( !name || !buf ) {
		return -1;
	}
	auto it = gMemVfs.files.find( name );
	if ( it == gMemVfs.files.end() ) {
		*buf = nullptr;
		return -1;
	}
	const size_t sz = it->second.size();
	void *copy = std::malloc( sz > 0 ? sz : 1u );
	if ( sz > 0 ) {
		std::memcpy( copy, it->second.data(), sz );
	}
	*buf = copy;
	return static_cast<int>( sz );
}

void StubFSFreeFile( void *buf ) {
	std::free( buf );
}

void InitGameImportStubs() {
	gMemVfs.files.clear();
	gMemVfs.openWrites.clear();
	gMemVfs.cvars.clear();
	gMemVfs.nextHandle = 1;

	gi.Malloc = StubMalloc;
	gi.Free = StubFree;
	gi.Printf = StubPrintf;
	gi.DPrintf = StubPrintf;
	gi.WPrintf = StubPrintf;
	gi.WDPrintf = StubPrintf;
	gi.DebugPrintf = StubPrintf;
	gi.Error = StubError;
	gi.cvar = StubCvar;
	gi.setConfigstring = StubSetConfigstring;
	gi.SR_LoadLevelStrings = StubLoadLevelStrings;
	gi.GetLevelDefs = StubGetLevelDefs;

	gi.FS_FOpenFileWrite = StubFSOpenWrite;
	gi.FS_Write = StubFSWrite;
	gi.FS_FTell = StubFSTell;
	gi.FS_FSeek = StubFSSeek;
	gi.FS_FCloseFile = StubFSClose;
	gi.FS_ReadFile = StubFSReadFile;
	gi.FS_FreeFile = StubFSFreeFile;

	sv_fps = StubCvar( "sv_fps", "20", 0 );
	dedicated = StubCvar( "dedicated", "0", 0 );
}

uint64_t Fnv1aMixBytes( uint64_t hash, const void *data, size_t len ) {
	const auto *bytes = static_cast<const uint8_t *>( data );
	for ( size_t i = 0; i < len; ++i ) {
		hash ^= bytes[ i ];
		hash *= 1099511628211ULL;
	}
	return hash;
}

uint64_t Fnv1aMixFloat( uint64_t hash, float v ) {
	uint32_t bits = 0;
	std::memcpy( &bits, &v, sizeof( bits ) );
	return Fnv1aMixBytes( hash, &bits, sizeof( bits ) );
}

uint64_t Fnv1aMixInt( uint64_t hash, int v ) {
	return Fnv1aMixBytes( hash, &v, sizeof( v ) );
}

uint64_t RunSimulationSteps( int startTick, int numTicks ) {
	uint64_t hash = 14695981039346656037ULL;
	for ( int t = startTick; t < startTick + numTicks; ++t ) {
		level.update( 100 + t * 50, 50 );
		const float r0 = G_Random();
		const float r1 = G_Random( 100.0f );
		const float c0 = G_CRandom();
		const float c1 = G_CRandom( 25.0f );
		hash = Fnv1aMixInt( hash, level.inttime );
		hash = Fnv1aMixFloat( hash, level.time );
		hash = Fnv1aMixFloat( hash, level.frametime );
		hash = Fnv1aMixFloat( hash, r0 );
		hash = Fnv1aMixFloat( hash, r1 );
		hash = Fnv1aMixFloat( hash, c0 );
		hash = Fnv1aMixFloat( hash, c1 );
	}
	return hash;
}

void TestDeterministicPrngAndCrtIsolation() {
	level.Init();
	const uint64_t hashA = RunSimulationSteps( 0, 200 );

	// Pollute CRT rand()/srand() between runs: fgame PCG32 must be completely immune.
	level.Init();
	std::srand( 0xDEADBEEFu );
	for ( int i = 0; i < 23; ++i ) {
		(void)std::rand();
	}
	const uint64_t hashB = RunSimulationSteps( 0, 200 );

	Check( hashA == hashB,
		"200-tick fgame RNG hash is reproducible and isolated from CRT rand()/srand()" );
}

void TestCrossLevelStateReset() {
	level.Init();
	const uint64_t hashMap1 = RunSimulationSteps( 0, 200 );

	// Simulate arbitrary RNG draws before transitioning to a new map.
	for ( int i = 0; i < 37; ++i ) {
		(void)G_Random();
		(void)G_CRandom();
	}

	level.Init();
	const uint64_t hashMap2 = RunSimulationSteps( 0, 200 );

	Check( hashMap1 == hashMap2,
		"Level::Init resets PRNG state deterministically with zero cross-map leak" );
}

void TestSaveReloadMidRunDeterminism() {
	level.Init();
	(void)RunSimulationSteps( 0, 100 );

	{
		Archiver saveArc;
		Check( saveArc.Create( "mem://det_midrun.arc", false ) != 0,
			"Archiver::Create succeeds for mid-run level save" );
		level.Archive( saveArc );
		saveArc.Close();
		Check( saveArc.NoErrors() != 0, "Mid-run level save completes cleanly" );
	}

	const uint64_t hashAfterSave = RunSimulationSteps( 100, 100 );

	// Advance and perturb state before reloading the saved snapshot.
	for ( int i = 0; i < 43; ++i ) {
		(void)G_Random();
	}
	std::srand( 77777u );

	{
		Archiver loadArc;
		Check( loadArc.Read( "mem://det_midrun.arc", false ) != 0,
			"Archiver::Read opens mid-run level save" );
		level.Archive( loadArc );
		loadArc.Close();
		Check( loadArc.NoErrors() != 0, "Mid-run level reload completes cleanly" );
	}

	const uint64_t hashAfterReload = RunSimulationSteps( 100, 100 );

	Check( hashAfterSave == hashAfterReload,
		"Mid-run save/reload reproduces identical 100-tick PRNG and level simulation hash" );
}

void TestRngInvariantsAndAngleVectorsLeft() {
	level.Init();
	float minR = 1.0f;
	float maxR = 0.0f;
	float minC = 1.0f;
	float maxC = -1.0f;
	bool rangeOk = true;
	for ( int i = 0; i < 1000; ++i ) {
		const float r = G_Random();
		const float c = G_CRandom();
		if ( !( r >= 0.0f && r < 1.0f ) || !( c >= -1.0f && c <= 1.0f ) ) {
			rangeOk = false;
			break;
		}
		if ( r < minR ) minR = r;
		if ( r > maxR ) maxR = r;
		if ( c < minC ) minC = c;
		if ( c > maxC ) maxC = c;
	}
	Check( rangeOk && ( maxR - minR ) > 0.5f && ( maxC - minC ) > 1.0f,
		"G_Random and G_CRandom cover expected unit intervals" );

	int s1 = 424242;
	int s2 = 424242;
	bool qrandMatch = true;
	for ( int i = 0; i < 200; ++i ) {
		const int a = Q_rand( &s1 );
		(void)G_Random();
		(void)std::rand();
		const int b = Q_rand( &s2 );
		if ( a != b ) {
			qrandMatch = false;
			break;
		}
	}
	Check( qrandMatch, "Q_rand(&seed) stream is independent of external RNG calls" );

	const vec3_t ang1 = { 0.0f, 90.0f, 0.0f };
	const vec3_t ang2 = { 0.0f, 0.0f, 0.0f };
	vec3_t fwd{}, left{}, up{};
	AngleVectorsLeft( ang1, fwd, left, up );
	AngleVectorsLeft( ang2, fwd, left, up );
	Check( std::fabs( fwd[ 0 ] - 1.0f ) < 1e-4f &&
		std::fabs( left[ 1 ] - 1.0f ) < 1e-4f &&
		std::fabs( up[ 2 ] - 1.0f ) < 1e-4f,
		"AngleVectorsLeft yields clean basis without stale static state" );
}

} // namespace

int main() {
	InitGameImportStubs();

	TestDeterministicPrngAndCrtIsolation();
	TestCrossLevelStateReset();
	TestSaveReloadMidRunDeterminism();
	TestRngInvariantsAndAngleVectorsLeft();

	if ( gFailures > 0 ) {
		std::fprintf( stderr, "fgame_determinism_test: %d failure(s)\n", gFailures );
		return 1;
	}
	std::printf( "fgame_determinism_test: PASS\n" );
	return 0;
}
