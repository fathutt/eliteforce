/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// MEM-01: verify Z_Malloc honours alignment, validates tags/sizes, and is
// thread-safe under concurrent Z_Malloc / Z_IsFromZone / Z_Size / Z_Free.

#include "core/q_shared.h"
#include "core/qcommon.h"
#include "render/common/tr_public.h"

#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

// Minimal engine stubs required to link src/core/z_memman_pc.cpp standalone.
refexport_t re = {};
qboolean gbInsideLoadSound = qfalse;

extern "C" void Z_SetRawAllocForTest( void *(*fn)( size_t bytes, bool zero ) );
extern "C" void Z_SetWorkerOomForTest( void (*fn)( int64_t bytes, int tag ) );

static std::atomic<int> g_cmDeleteCalls{ 0 };
static std::atomic<int> g_sndLevelEndCalls{ 0 };
static std::atomic<int> g_sndFreeOldestCalls{ 0 };
static std::atomic<int> g_workerOomCalls{ 0 };
static std::atomic<bool> g_failNextRawAlloc{ false };

static void *TestRawAlloc( size_t bytes, bool zero )
{
	if ( g_failNextRawAlloc.exchange( false, std::memory_order_acq_rel ) ) {
		return nullptr;
	}
	return zero ? std::calloc( bytes, 1 ) : std::malloc( bytes );
}

static void TestWorkerOom( int64_t bytes, int tag )
{
	(void)bytes;
	(void)tag;
	g_workerOomCalls.fetch_add( 1, std::memory_order_relaxed );
}

static cvar_t g_validateCvar = {};

void QDECL Com_Printf( const char *fmt, ... )
{
	(void)fmt;
}

void QDECL Com_Error( int code, const char *fmt, ... )
{
	(void)code;
	va_list ap;
	va_start( ap, fmt );
	std::vfprintf( stderr, fmt, ap );
	va_end( ap );
	std::fputc( '\n', stderr );
	std::abort();
}

cvar_t *Cvar_Get( const char *var_name, const char *var_value, int flags, const char *var_desc )
{
	(void)var_name; (void)var_value; (void)flags; (void)var_desc;
	return &g_validateCvar;
}

void Cmd_AddCommand( const char *cmd_name, xcommand_t function )
{
	(void)cmd_name; (void)function;
}

void Cmd_RemoveCommand( const char *cmd_name ) { (void)cmd_name; }
void Cmd_Shutdown( void ) {}
int Cmd_Argc( void ) { return 0; }
char *Cmd_Argv( int arg ) { (void)arg; static char empty[] = ""; return empty; }

qboolean CM_DeleteCachedMap( qboolean bGuaranteedOkToDelete )
{
	(void)bGuaranteedOkToDelete;
	const int n = g_cmDeleteCalls.fetch_add( 1, std::memory_order_relaxed );
	return ( n == 0 ) ? qtrue : qfalse;
}

qboolean SND_RegisterAudio_LevelLoadEnd( qboolean bDeleteEverythingNotUsedThisLevel )
{
	(void)bDeleteEverythingNotUsedThisLevel;
	g_sndLevelEndCalls.fetch_add( 1, std::memory_order_relaxed );
	return qfalse;
}

int SND_FreeOldestSound( void )
{
	g_sndFreeOldestCalls.fetch_add( 1, std::memory_order_relaxed );
	return 0;
}

namespace
{
std::atomic<int> g_failures{ 0 };

void check( bool ok, const char *what )
{
	if ( !ok ) {
		std::fprintf( stderr, "FAIL: %s\n", what );
		g_failures.fetch_add( 1, std::memory_order_relaxed );
	}
}
} // namespace

int main()
{
	Com_InitZoneMemory();
	Com_InitZoneMemoryVars();

	// 1. Requested alignments are honoured for odd sizes.
	const int aligns[] = { 4, 16, 32, 64, 128, 256, 4096 };
	const int sizes[]  = { 1, 3, 13, 17, 63, 100, 513 };
	for ( int align : aligns ) {
		for ( int sz : sizes ) {
			void *p = Z_Malloc( sz, TAG_SMALL, qtrue, align );
			check( p != nullptr, "Z_Malloc returned non-null" );
			const uintptr_t addr = reinterpret_cast<uintptr_t>( p );
			check( ( addr % static_cast<uintptr_t>( align ) ) == 0,
				"Z_Malloc returned pointer aligned to requested boundary" );
			check( Z_Size( p ) == sz, "Z_Size matches requested size" );
			check( Z_IsFromZone( p, TAG_SMALL ) == qtrue, "Z_IsFromZone finds allocated block" );

			// Verify zero-fill and write full byte range (tail canary intact on free).
			unsigned char *bytes = static_cast<unsigned char *>( p );
			bool allZero = true;
			for ( int i = 0; i < sz; ++i ) {
				if ( bytes[i] != 0 ) { allZero = false; break; }
				bytes[i] = static_cast<unsigned char>( ( i ^ align ) & 0xff );
			}
			check( allZero, "Z_Malloc(bZeroit=qtrue) zeroes entire block" );

			Z_MorphMallocTag( p, TAG_TEMP_WORKSPACE );
			check( Z_IsFromZone( p, TAG_TEMP_WORKSPACE ) == qtrue, "Z_MorphMallocTag updates tag" );
			check( Z_Free( p ) == sz, "Z_Free returns original size" );
		}
	}

	// Zero-size and static CopyString paths still work.
	{
		void *z = Z_Malloc( 0, TAG_SMALL, qfalse, 64 );
		check( z != nullptr, "Z_Malloc(0) returns static sentinel" );
		check( Z_Free( z ) == 0, "Z_Free on zero-size static sentinel returns 0" );

		char *s0 = CopyString( "" );
		char *s5 = CopyString( "5" );
		char *sLong = CopyString( "hello-zone" );
		check( std::strcmp( s0, "" ) == 0 && std::strcmp( s5, "5" ) == 0 &&
			std::strcmp( sLong, "hello-zone" ) == 0, "CopyString works for static and heap strings" );
		Z_Free( s0 );
		Z_Free( s5 );
		Z_Free( sLong );
	}

	// 2. Concurrent allocations and frees across threads (no list/stat corruption).
	constexpr int kThreads = 4;
	constexpr int kIters = 400;
	std::vector<std::thread> workers;
	workers.reserve( kThreads );
	for ( int t = 0; t < kThreads; ++t ) {
		workers.emplace_back( [t]() {
			for ( int i = 0; i < kIters; ++i ) {
				const int align = 16 << ( ( t + i ) % 5 ); // 16..256
				const int sz = 1 + ( ( t * 37 + i * 13 ) % 199 );
				void *p = Z_Malloc( sz, TAG_TEMP_WORKSPACE, qtrue, align );
				check( ( reinterpret_cast<uintptr_t>( p ) % static_cast<uintptr_t>( align ) ) == 0,
					"concurrent aligned Z_Malloc" );
				std::memset( p, static_cast<int>( ( t + i ) & 0x7f ), static_cast<size_t>( sz ) );
				check( Z_Size( p ) == sz, "concurrent Z_Size" );
				if ( ( i & 15 ) == 0 ) {
					check( Z_IsFromZone( p, TAG_TEMP_WORKSPACE ) == qtrue, "concurrent Z_IsFromZone" );
				}
				check( Z_Free( p ) == sz, "concurrent Z_Free" );
			}
		} );
	}
	for ( auto &th : workers ) {
		th.join();
	}

	// 3. MEM-08: Worker-thread OOM must NEVER invoke main-thread eviction callbacks.
	{
		g_cmDeleteCalls.store( 0, std::memory_order_relaxed );
		g_sndLevelEndCalls.store( 0, std::memory_order_relaxed );
		g_sndFreeOldestCalls.store( 0, std::memory_order_relaxed );
		g_workerOomCalls.store( 0, std::memory_order_relaxed );
		Z_SetRawAllocForTest( TestRawAlloc );
		Z_SetWorkerOomForTest( TestWorkerOom );

		void *workerPtr = reinterpret_cast<void *>( 0x1 );
		std::thread oomWorker( [&]() {
			g_failNextRawAlloc.store( true, std::memory_order_release );
			workerPtr = Z_Malloc( 64, TAG_TEMP_WORKSPACE, qfalse, 16 );
		} );
		oomWorker.join();

		check( workerPtr == nullptr, "worker OOM returns via worker hook instead of evicting" );
		check( g_workerOomCalls.load() == 1, "worker OOM handler invoked exactly once" );
		check( g_cmDeleteCalls.load() == 0, "worker OOM never calls CM_DeleteCachedMap" );
		check( g_sndLevelEndCalls.load() == 0, "worker OOM never calls SND_RegisterAudio_LevelLoadEnd" );
		check( g_sndFreeOldestCalls.load() == 0, "worker OOM never calls SND_FreeOldestSound" );

		// Overflow guard on worker thread also trips cleanly without calling Com_Error.
		std::thread overflowWorker( [&]() {
			workerPtr = Z_Malloc( INT64_MAX, TAG_TEMP_WORKSPACE, qfalse, 16 );
		} );
		overflowWorker.join();
		check( workerPtr == nullptr && g_workerOomCalls.load() == 2,
			"64-bit size overflow rejected safely on worker thread" );

		// Main-thread OOM DOES run reclaim callback and retries cleanly.
		g_failNextRawAlloc.store( true, std::memory_order_release );
		void *mainPtr = Z_Malloc( 64, TAG_TEMP_WORKSPACE, qtrue, 16 );
		check( mainPtr != nullptr, "main-thread OOM reclaims and retries allocation" );
		check( g_cmDeleteCalls.load() == 1, "main-thread OOM invoked CM_DeleteCachedMap" );
		check( Z_Free( mainPtr ) == 64, "Z_Free returns 64-bit size after OOM retry" );

		Z_SetRawAllocForTest( nullptr );
		Z_SetWorkerOomForTest( nullptr );
	}

	g_validateCvar.integer = 1;
	Z_Validate();
	check( Z_MemSize( TAG_TEMP_WORKSPACE ) == 0, "no leaked bytes after concurrent stress" );

	Com_ShutdownZoneMemory();

	if ( g_failures.load() != 0 ) {
		std::printf( "zone_mem_test: %d failure(s)\n", g_failures.load() );
		return 1;
	}
	std::printf( "zone_mem_test: ok\n" );
	return 0;
}
