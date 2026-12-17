/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-18 unit tests: standalone dffx core (zero engine/cgame/Q3/Ghoul2 links),
// dynamic EffectLibrary (> 150 effects, > 24 primitives), dynamic
// LoopedEffectTable (> 32 loops + binary round-trip), BoltCache (1 socket
// evaluation per emitter/bolt per frame), and isolated DffxRng.

#include "dffx/dffx_bolt_cache.h"
#include "dffx/dffx_host.h"
#include "dffx/dffx_registry.h"
#include "dffx/dffx_types.h"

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

class MockHost final : public dffx::IHost {
public:
	int resolveCalls = 0;
	int billboardCalls = 0;

	dffx::MaterialHandle RegisterMaterial( std::string_view ) override { return 1; }
	dffx::ModelHandle RegisterModel( std::string_view ) override { return 1; }
	dffx::SoundHandle RegisterSound( std::string_view ) override { return 1; }
	bool ReadTextFile( std::string_view, std::string & ) override { return false; }

	bool ResolveSocket( int32_t entityId, int32_t modelSlot, int32_t socketId,
		dffx::Vec3 &outOrigin, dffx::Mat3 &outAxis ) override
	{
		++resolveCalls;
		outOrigin = { static_cast<float>( entityId ), static_cast<float>( modelSlot ), static_cast<float>( socketId ) };
		outAxis = dffx::Mat3{};
		return entityId >= 0;
	}

	bool GetEntityOrigin( int32_t, dffx::Vec3 &outOrigin ) override {
		outOrigin = {};
		return true;
	}
	dffx::ViewState GetViewState() override { return {}; }
	void TraceWorld( const dffx::Vec3 &, const dffx::Vec3 &, const dffx::Vec3 &,
		const dffx::Vec3 &, int32_t, bool, dffx::TraceResult &out ) override { out = {}; }
	uint32_t PointContents( const dffx::Vec3 & ) override { return 0; }
	void GetWindVector( const dffx::Vec3 &, dffx::Vec3 &outWind ) override { outWind = {}; }

	void SubmitBillboard( const dffx::BillboardDraw & ) override { ++billboardCalls; }
	void SubmitOrientedQuad( const dffx::OrientedQuadDraw & ) override {}
	void SubmitLine( const dffx::LineDraw & ) override {}
	void SubmitCylinder( const dffx::CylinderDraw & ) override {}
	void SubmitElectricity( const dffx::ElectricityDraw & ) override {}
	void SubmitRibbonQuad( const dffx::RibbonQuadDraw & ) override {}
	void SubmitModel( const dffx::ModelDraw & ) override {}
	void SubmitLight( const dffx::LightDraw & ) override {}
	void SubmitDecal( const dffx::DecalDraw & ) override {}
	void PlaySound( const dffx::Vec3 &, int32_t, int32_t, dffx::SoundHandle, bool ) override {}
	void PlayLocalSound( dffx::SoundHandle, int32_t ) override {}
	void CameraShake( const dffx::Vec3 &, float, int32_t, int64_t ) override {}
};

} // namespace

int main() {
	// 1. Dynamic EffectLibrary: exceeds legacy FX_MAX_EFFECTS=150 and FX_MAX_EFFECT_COMPONENTS=24.
	{
		dffx::EffectLibrary lib;
		for ( int i = 0; i < 250; ++i ) {
			dffx::EffectDesc *desc = nullptr;
			const std::string name = "fx/test_" + std::to_string( i );
			const dffx::EffectId id = lib.Allocate( name, &desc );
			CHECK( id == i + 1 );
			CHECK( desc != nullptr );
			if ( i == 199 && desc ) {
				for ( int p = 0; p < 40; ++p ) {
					dffx::PrimitiveDesc prim;
					prim.type = dffx::PrimType::Particle;
					prim.name = "p" + std::to_string( p );
					desc->primitives.push_back( std::move( prim ) );
				}
			}
		}
		CHECK( lib.ActiveCount() == 250 );
		CHECK( lib.FindByName( "FX\\Test_199" ) == 200 );
		const dffx::EffectDesc *e200 = lib.Get( 200 );
		CHECK( e200 != nullptr && e200->primitives.size() == 40 );

		// Clone works safely even when vector grows.
		dffx::EffectDesc *cloned = nullptr;
		const dffx::EffectId cloneId = lib.Clone( 200, &cloned );
		CHECK( cloneId == 251 && cloned != nullptr && cloned->isCopy );
		CHECK( cloned && cloned->primitives.size() == 40 );

		// Clear preserving one ID.
		lib.Clear( 200 );
		CHECK( lib.ActiveCount() == 1 );
		CHECK( lib.FindByName( "fx/test_199" ) == 200 );
		CHECK( lib.Get( 1 ) == nullptr );
	}

	// 2. Dynamic LoopedEffectTable: exceeds legacy MAX_LOOPED_FX=32 and round-trips cleanly.
	{
		dffx::EffectLibrary lib;
		dffx::LoopedEffectTable loops;
		for ( int i = 0; i < 64; ++i ) {
			const std::string name = "env/loop_" + std::to_string( i );
			const dffx::EffectId id = lib.Allocate( name );
			loops.Schedule( id, 100 + i, ( i & 1 ) != 0, 1000000, 250000, 5000000, ( i & 2 ) != 0 );
		}
		CHECK( loops.Count() == 64 );

		// Re-scheduling an existing (id, boltInfo, portal) updates in place.
		const size_t updated = loops.Schedule( 1, 100, false, 2000000, 250000, 1000, false );
		CHECK( updated == 0 && loops.Count() == 64 );
		CHECK( loops.Entries()[0].stopTimeUs == 0 ); // 1ms sentinel = infinite loop

		std::vector<uint8_t> blob;
		loops.Serialize( lib, blob );
		std::vector<dffx::LoopedEffectEntry> restored;
		CHECK( loops.Deserialize( blob.data(), blob.size(), restored ) );
		CHECK( restored.size() == 64 );
		CHECK( restored[63].effectName == "env/loop_63" );
		CHECK( restored[63].boltInfo == 163 );
		CHECK( restored[63].portalEffect == true );
		CHECK( restored[63].isRelative == true );

		CHECK( loops.Stop( 1, 100, false ) );
		CHECK( !loops.Stop( 1, 100, false ) );
	}

	// 3. BoltCache: evaluates each (entity, model, socket) at most once per frame (GPU-03).
	{
		MockHost host;
		dffx::BoltCache cache;
		cache.BeginFrame( 1 );

		dffx::Vec3 org{};
		dffx::Mat3 axis{};
		for ( int i = 0; i < 50; ++i ) {
			CHECK( cache.Resolve( host, 7, 0, 3, org, axis ) );
			CHECK( std::fabs( org.x - 7.0f ) < 1e-5f && std::fabs( org.z - 3.0f ) < 1e-5f );
		}
		CHECK( host.resolveCalls == 1 );
		CHECK( cache.CachedCount() == 1 );

		// Different socket triggers one additional lookup.
		CHECK( cache.Resolve( host, 7, 0, 4, org, axis ) );
		CHECK( host.resolveCalls == 2 );

		// Next frame invalidates cache and refreshes once.
		cache.BeginFrame( 2 );
		CHECK( cache.Resolve( host, 7, 0, 3, org, axis ) );
		CHECK( host.resolveCalls == 3 );
	}

	// 4. Isolated visual-FX PRNG: deterministic and bounded.
	{
		dffx::Rng a( 12345 );
		dffx::Rng b( 12345 );
		for ( int i = 0; i < 64; ++i ) {
			const float va = a.NextFloat( -5.0f, 12.0f );
			const float vb = b.NextFloat( -5.0f, 12.0f );
			CHECK( va == vb );
			CHECK( va >= -5.0f && va <= 12.0f );
			const int32_t ia = a.NextInt( 3, 9 );
			const int32_t ib = b.NextInt( 3, 9 );
			CHECK( ia == ib && ia >= 3 && ia <= 9 );
		}
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "dffx_core_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
