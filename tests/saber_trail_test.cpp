/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// MIG-04 unit tests: client-side SaberTrailRing and SaberTrailStore.

#include "game/common/cgame/cg_saber_trail.h"

#include <cmath>
#include <cstdio>
#include <vector>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL line %d: %s\n", __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

int main() {
	using df3::SaberTrailQuad;
	using df3::SaberTrailRing;
	using df3::SaberTrailStore;

	const float rgb[3] = { 0.0f, 64.0f, 255.0f };

	// 1. 2ms cadence filter + monotonic quad emission.
	{
		SaberTrailRing ring;
		ring.Reset();

		float b0[3] = { 0.0f, 0.0f, 0.0f };
		float t0[3] = { 0.0f, 0.0f, 40.0f };
		float b1[3] = { 5.0f, 0.0f, 0.0f };
		float t1[3] = { 10.0f, 0.0f, 40.0f };
		float b2[3] = { 10.0f, 0.0f, 0.0f };
		float t2[3] = { 20.0f, 0.0f, 40.0f };

		ring.RecordPose( 100000, true, b0, t0, 40.0f, rgb, 7 );
		CHECK( ring.Count() == 1 );

		// 1ms later (< 2ms cadence): must be ignored.
		ring.RecordPose( 101000, true, b1, t1, 40.0f, rgb, 7 );
		CHECK( ring.Count() == 1 );

		// 5ms later: accepted.
		ring.RecordPose( 105000, true, b1, t1, 40.0f, rgb, 7 );
		CHECK( ring.Count() == 2 );

		// 10ms later: accepted.
		ring.RecordPose( 110000, true, b2, t2, 40.0f, rgb, 7 );
		CHECK( ring.Count() == 3 );

		std::vector<SaberTrailQuad> quads;
		const int emitted = ring.EmitQuads( 110000, [&]( const SaberTrailQuad &q ) {
			quads.push_back( q );
		} );
		CHECK( emitted == 2 );
		CHECK( quads.size() == 2 );
		// Oldest quad has larger sOld than newest quad.
		CHECK( quads[0].sOld > quads[1].sOld );
		CHECK( quads[1].sNew < 0.01f );
		CHECK( quads[1].sOld > quads[1].sNew );
		CHECK( quads[1].shaderHandle == 7 );
	}

	// 2. Ring capacity wraparound (zero overflow, bounded at kCapacity).
	{
		SaberTrailRing ring;
		ring.Reset();
		for ( int i = 0; i < 60; ++i ) {
			float b[3] = { static_cast<float>( i ), 0.0f, 0.0f };
			float t[3] = { static_cast<float>( i ), 0.0f, 40.0f };
			ring.RecordPose( 1000000 + static_cast<int64_t>( i ) * 3000, true, b, t, 200.0f, rgb, 3 );
		}
		CHECK( ring.Count() == SaberTrailRing::kCapacity );

		int n = ring.EmitQuads( 1000000 + 59 * 3000, []( const SaberTrailQuad & ) {} );
		CHECK( n == SaberTrailRing::kCapacity - 1 );
	}

	// 3. Stale gap (> 300ms) and expiry pruning.
	{
		SaberTrailRing ring;
		ring.Reset();
		float b[3] = { 0, 0, 0 }, t[3] = { 0, 0, 40 };
		ring.RecordPose( 10000, true, b, t, 40.0f, rgb, 5 );
		ring.RecordPose( 15000, true, b, t, 40.0f, rgb, 5 );
		CHECK( ring.Count() == 2 );

		// 400ms later: old samples pruned and ribbon reset cleanly to 1 anchor.
		ring.RecordPose( 415000, true, b, t, 40.0f, rgb, 5 );
		CHECK( ring.Count() == 1 );

		// Pause/clock rewind resets ribbon cleanly.
		ring.RecordPose( 420000, true, b, t, 40.0f, rgb, 5 );
		CHECK( ring.Count() == 2 );
		ring.RecordPose( 200000, true, b, t, 40.0f, rgb, 5 );
		CHECK( ring.Count() == 1 );
	}

	// 4. SaberTrailStore multi-entity lookup and LRU eviction.
	{
		SaberTrailStore store;
		store.Clear();
		SaberTrailRing &rA = store.Get( 0, 0, 0 );
		SaberTrailRing &rB = store.Get( 0, 0, 1 );
		CHECK( &rA != &rB );
		CHECK( &store.Get( 0, 0, 0 ) == &rA );
		rA.haveOldPos[0] = true;

		// Fill beyond kMaxSlots to verify LRU eviction never crashes and resets slot.
		for ( int e = 1; e <= SaberTrailStore::kMaxSlots + 4; ++e ) {
			SaberTrailRing &r = store.Get( e, 0, 0 );
			CHECK( r.Count() == 0 );
			CHECK( !r.haveOldPos[0] );
		}
		store.Clear();
		CHECK( !store.Get( 0, 0, 0 ).haveOldPos[0] );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "saber_trail_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
