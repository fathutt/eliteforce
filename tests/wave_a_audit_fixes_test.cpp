/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FIX-09 Wave A regression suite: verifies EFX word-boundary matching, dffx
// FIFO ring eviction and int64 lifetime clamp, camera wall-clip non-penetration
// and parallel transport, and transitive WorldCollision area portals.

#include "platform/openal/al_efx.h"
#include "dffx/dffx_parser.h"
#include "dffx/dffx_pool.h"
#include "game/cgame/cg_camera.h"
#include "server/hz_world_col.h"
#include "asset/dfw.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL line %d: %s\n", __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

namespace {

void TestEfxWordBoundaries()
{
	using df3::al::InferReverbPresetFromZoneName;
	using df3::al::ReverbPreset;

	CHECK( InferReverbPresetFromZoneName( "starfleet_office" ) != ReverbPreset::Cave );
	CHECK( InferReverbPresetFromZoneName( "service_corridor" ) != ReverbPreset::Cave );
	CHECK( InferReverbPresetFromZoneName( "device_bay" ) != ReverbPreset::Cave );
	CHECK( InferReverbPresetFromZoneName( "bridge_window" ) != ReverbPreset::Outdoor );
	CHECK( InferReverbPresetFromZoneName( "ice_cavern" ) == ReverbPreset::Cave );
	CHECK( InferReverbPresetFromZoneName( "ridge_wind" ) == ReverbPreset::Outdoor );
}

void TestDffxParserInt64AndPoolFifo()
{
	const std::string fxText =
		"@version 1\n"
		"@kind data\n"
		"effect {\n"
		"  prim_0 {\n"
		"    type: particle\n"
		"    count: 1\n"
		"    life: 9999999\n"
		"    delay: 9999999\n"
		"    size {\n"
		"      start: 4\n"
		"      end: 8\n"
		"    }\n"
		"  }\n"
		"}\n";
	dffx::EffectDesc def;
	dffx::ParseCallbacks cb{};
	std::string err;
	CHECK( dffx::ParseEffectDfscript( fxText, "test_wavea.dffx", cb, def, err ) );
	CHECK( !def.primitives.empty() );
	if ( !def.primitives.empty() )
	{
		CHECK( def.primitives[0].lifeUs.maxVal > 0 );
		CHECK( def.primitives[0].spawnDelayUs.maxVal > 0 );
	}

	// FIFO ring eviction on capacity=64 pool: spawning 68 items with fxId 1..68
	// must overwrite slots 0..3 in FIFO order (leaving newest fxId 5..68 alive).
	dffx::ParticlePool pool( 64u, 64u );
	dffx::ParticleSpawn sp{};
	sp.lifeUs = 10000000;
	sp.sizeStart = 4.0f;
	sp.sizeEnd = 4.0f;
	sp.alphaStart = 1.0f;
	sp.alphaEnd = 1.0f;
	for ( int i = 1; i <= 68; ++i )
	{
		sp.fxId = static_cast<dffx::EffectId>( i );
		sp.startTimeUs = static_cast<int64_t>( i ) * 1000;
		pool.Spawn( sp );
	}
	CHECK( pool.Count() == 64u );
	int counts[72] = {};
	pool.Census( counts, 72 );
	CHECK( counts[1] == 0 );
	CHECK( counts[4] == 0 );
	CHECK( counts[65] == 1 );
	CHECK( counts[68] == 1 );
}

void TestCameraWallClipAndParallelTransport()
{
	df3::camera::TngDialogueDirector dir;
	df3::camera::TngDialogueInput in{};
	in.dtSec = 0.1f;
	in.speakerId = 0;
	in.listenerId = 1;
	in.speakerTalking = true;
	in.speakerEye[0] = 0.0f;
	in.speakerEye[1] = 0.0f;
	in.speakerEye[2] = 64.0f;
	in.listenerEye[0] = 100.0f;
	in.listenerEye[1] = 0.0f;
	in.listenerEye[2] = 64.0f;
	in.traceWall = []( const float start[3], const float end[3], float &outFrac, void * ) -> bool {
		const float dx = end[0] - start[0];
		const float dy = end[1] - start[1];
		const float dz = end[2] - start[2];
		const float len = std::sqrt( dx * dx + dy * dy + dz * dz );
		outFrac = ( len > 12.0f ) ? ( 12.0f / len ) : 1.0f;
		return outFrac < 1.0f;
	};
	df3::camera::TngDialogueShot shot{};
	CHECK( dir.Evaluate( in, shot ) );
	CHECK( shot.collidedPullback );
	const float midX = 0.5f * ( in.speakerEye[0] + in.listenerEye[0] );
	const float midY = 0.5f * ( in.speakerEye[1] + in.listenerEye[1] );
	const float midZ = 0.5f * ( in.speakerEye[2] + in.listenerEye[2] );
	const float dx = shot.origin[0] - midX;
	const float dy = shot.origin[1] - midY;
	const float dz = shot.origin[2] - midZ;
	const float distFromAnchor = std::sqrt( dx * dx + dy * dy + dz * dz );
	CHECK( distFromAnchor <= 12.1f );

	float q[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
	const float n1[3] = { 1.0f, 0.0f, 0.0f };
	const float n2[3] = { 0.0f, 0.0f, -1.0f };
	df3::camera::TransportUpQuatXYZW( q, n1, q );
	df3::camera::TransportUpQuatXYZW( q, n2, q );
	const float qLen = std::sqrt( q[0]*q[0] + q[1]*q[1] + q[2]*q[2] + q[3]*q[3] );
	CHECK( std::fabs( qLen - 1.0f ) < 1e-4f );
	const float worldUp[3] = { 0.0f, 0.0f, 1.0f };
	float transportedUp[3] = {};
	df3::camera::RotateVecByQuatXYZW( q, worldUp, transportedUp );
	CHECK( transportedUp[2] < -0.999f );
}

void TestTransitiveAreaPortals()
{
	dfw::World w;
	w.areas.areaCount = 3;
	std::vector<uint8_t> bytes;
	std::string err;
	CHECK( dfw::WriteBytes( w, bytes, err ) );
	hz_sv::WorldCollision col;
	CHECK( col.Load( bytes, nullptr, err ) );
	col.AdjustAreaPortalState( 0, 1, true );
	col.AdjustAreaPortalState( 1, 2, true );
	CHECK( col.AreasConnected( 0, 2 ) );
	col.AdjustAreaPortalState( 0, 1, false );
	CHECK( !col.AreasConnected( 0, 1 ) );
	CHECK( !col.AreasConnected( 0, 2 ) );
	CHECK( col.AreasConnected( 1, 2 ) );
	col.AdjustAreaPortalState( 0, 1, true );
	CHECK( col.AreasConnected( 0, 2 ) );
}

} // namespace

int main()
{
	TestEfxWordBoundaries();
	TestDffxParserInt64AndPoolFifo();
	TestCameraWallClipAndParallelTransport();
	TestTransitiveAreaPortals();
	if ( g_failures == 0 )
	{
		std::printf( "wave_a_audit_fixes_test: PASS\n" );
		return 0;
	}
	std::fprintf( stderr, "wave_a_audit_fixes_test: %d failure(s)\n", g_failures );
	return 1;
}
