/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "sim/g_spawn_parse.h"
#include "sim/g_timer_reclaim.h"

#include <cmath>
#include <cstdio>
#include <cstring>

static int g_failures = 0;

static void check( const char *name, bool cond )
{
	if ( !cond ) {
		std::printf( "FAIL: %s\n", name );
		++g_failures;
	}
}

static void test_unescape_newlines()
{
	char buf[64];

	// Standard \n collapse.
	std::memset( buf, 0xCC, sizeof( buf ) );
	check( "unescape_newline_len", G_UnescapeNewlines( "a\\nb", buf, sizeof( buf ) ) == 3 );
	check( "unescape_newline_val", std::strcmp( buf, "a\nb" ) == 0 );

	// Non-newline backslash must preserve both '\\' and the following char (FND-101).
	std::memset( buf, 0xCC, sizeof( buf ) );
	check( "unescape_backslash_char_len", G_UnescapeNewlines( "a\\b", buf, sizeof( buf ) ) == 3 );
	check( "unescape_backslash_char_val", std::strcmp( buf, "a\\b" ) == 0 );

	// Trailing backslash must NOT eat NUL or omit terminator (FND-101).
	std::memset( buf, 0xCC, sizeof( buf ) );
	check( "unescape_trailing_bs_len", G_UnescapeNewlines( "x\\", buf, sizeof( buf ) ) == 2 );
	check( "unescape_trailing_bs_val", std::strcmp( buf, "x\\" ) == 0 );
	check( "unescape_trailing_bs_nul", buf[2] == '\0' );

	// Windows-style asset path with multiple backslashes and trailing backslash.
	std::memset( buf, 0xCC, sizeof( buf ) );
	G_UnescapeNewlines( "models\\players\\kyle\\", buf, sizeof( buf ) );
	check( "unescape_path", std::strcmp( buf, "models\\players\\kyle\\" ) == 0 );

	// Exact buffer boundary (dstSize == strlen + 1) with trailing backslash.
	char tight[3] = { 0x55, 0x55, 0x55 };
	check( "unescape_tight_len", G_UnescapeNewlines( "x\\", tight, sizeof( tight ) ) == 2 );
	check( "unescape_tight_val", std::strcmp( tight, "x\\" ) == 0 );

	// Empty and null.
	buf[0] = 'Z';
	check( "unescape_null", G_UnescapeNewlines( nullptr, buf, sizeof( buf ) ) == 0 && buf[0] == '\0' );
}

static void test_parse_vectors()
{
	// Pre-fill with sentinel garbage to ensure zero-initialization before sscanf (FND-106).
	float v3[3] = { 999.0f, -888.0f, 777.0f };
	check( "vec3_partial_1_count", G_ParseVec3( "42.5", v3 ) == 1 );
	check( "vec3_partial_1_vals", v3[0] == 42.5f && v3[1] == 0.0f && v3[2] == 0.0f );

	v3[0] = 1.0f; v3[1] = 2.0f; v3[2] = 3.0f;
	check( "vec3_bad_count", G_ParseVec3( "not_a_number", v3 ) == 0 );
	check( "vec3_bad_vals", v3[0] == 0.0f && v3[1] == 0.0f && v3[2] == 0.0f );

	v3[0] = 9.0f; v3[1] = 9.0f; v3[2] = 9.0f;
	check( "vec3_full_count", G_ParseVec3( "1 -2.5 3.25", v3 ) == 3 );
	check( "vec3_full_vals", v3[0] == 1.0f && v3[1] == -2.5f && v3[2] == 3.25f );

	float v4[4] = { 11.0f, 22.0f, 33.0f, 44.0f };
	check( "vec4_partial_2_count", G_ParseVec4( "0.5 1.5", v4 ) == 2 );
	check( "vec4_partial_2_vals", v4[0] == 0.5f && v4[1] == 1.5f && v4[2] == 0.0f && v4[3] == 0.0f );

	v4[0] = 1.0f; v4[1] = 2.0f; v4[2] = 3.0f; v4[3] = 4.0f;
	check( "vec4_empty_count", G_ParseVec4( "", v4 ) == 0 );
	check( "vec4_empty_vals", v4[0] == 0.0f && v4[1] == 0.0f && v4[2] == 0.0f && v4[3] == 0.0f );
}

namespace {
struct TestTimer {
	int id = 0;
	int64_t time = 0;
	TestTimer *next = nullptr;
};
} // namespace

static void test_timer_reclaim()
{
	constexpr int kEnts = 4;
	constexpr int kPool = 6;
	TestTimer pool[kPool];
	TestTimer *lists[kEnts] = {};
	bool inUse[kEnts] = { true, false, true, true };
	TestTimer *freeList = nullptr;

	// Attach all 6 pool nodes so freeList is empty:
	// ent 0 (live):  t=50 (expired), t=200 (active)
	// ent 1 (dead):  t=300 (active time, but dead entity!)
	// ent 2 (live):  t=10 (expired), t=100 (boundary: not < 100)
	// ent 3 (live):  t=500 (active)
	pool[0] = { 0, 50, nullptr };
	pool[1] = { 1, 200, &pool[0] };
	lists[0] = &pool[1];

	pool[2] = { 2, 300, nullptr };
	lists[1] = &pool[2];

	pool[3] = { 3, 10, nullptr };
	pool[4] = { 4, 100, &pool[3] };
	lists[2] = &pool[4];

	pool[5] = { 5, 500, nullptr };
	lists[3] = &pool[5];

	const int64_t now = 100;

	// First call: pass 1 reclaims only dead entity 1, leaving live entities' expired timers untouched.
	int r1 = G_TimerReclaimPool( lists, kEnts, freeList, now, [&]( int i ) { return inUse[i]; } );
	check( "timer_pass1_reclaimed", r1 == 1 );
	check( "timer_pass1_dead_cleared", lists[1] == nullptr );
	check( "timer_pass1_freelist_nonnull", freeList == &pool[2] && freeList->next == nullptr );

	// Consume the reclaimed node so freeList is empty again.
	freeList = nullptr;

	// Second call: no dead entities left, pass 2 reclaims expired (time < 100) on live entities: pool[0] (50) and pool[3] (10).
	int r2 = G_TimerReclaimPool( lists, kEnts, freeList, now, [&]( int i ) { return inUse[i]; } );
	check( "timer_pass2_reclaimed", r2 == 2 );
	check( "timer_pass2_ent0_remaining", lists[0] == &pool[1] && lists[0]->next == nullptr );
	check( "timer_pass2_ent2_boundary_kept", lists[2] == &pool[4] && lists[2]->next == nullptr );
	check( "timer_pass2_ent3_active_kept", lists[3] == &pool[5] && lists[3]->next == nullptr );

	// Count freeList nodes.
	int freeCount = 0;
	for ( TestTimer *p = freeList; p; p = p->next ) {
		++freeCount;
	}
	check( "timer_pass2_freelist_count", freeCount == 2 );

	// Third call: nothing dead and nothing expired -> returns 0 so caller raises G_Error.
	freeList = nullptr;
	int r3 = G_TimerReclaimPool( lists, kEnts, freeList, now, [&]( int i ) { return inUse[i]; } );
	check( "timer_pass3_exhausted", r3 == 0 && freeList == nullptr );
}

int main()
{
	std::printf( "g_spawn_timer_test\n" );
	test_unescape_newlines();
	test_parse_vectors();
	test_timer_reclaim();

	if ( g_failures != 0 ) {
		std::printf( "FAILED: %d check(s)\n", g_failures );
		return 1;
	}
	std::printf( "PASS\n" );
	return 0;
}
