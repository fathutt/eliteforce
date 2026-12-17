/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-16 unit tests: 8k-16k SoA ParticlePool without MAX_EFFECTS=1200 ceiling
// or per-primitive new, unified inline EvalCurve() across all curve modes,
// BoltCache integration (1 lookup per emitter/socket per frame), and VOL-12
// fire parameter emission.

#include "dffx/dffx_curve.h"
#include "dffx/dffx_pool.h"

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

namespace {

class PoolMockHost final : public dffx::IHost {
public:
	int resolveCalls = 0;
	int billboards = 0;
	dffx::BillboardDraw lastBillboard{};

	dffx::MaterialHandle RegisterMaterial( std::string_view ) override { return 1; }
	dffx::ModelHandle RegisterModel( std::string_view ) override { return 1; }
	dffx::SoundHandle RegisterSound( std::string_view ) override { return 1; }
	bool ReadTextFile( std::string_view, std::string & ) override { return false; }

	bool ResolveSocket( int32_t ent, int32_t, int32_t, dffx::Vec3 &o, dffx::Mat3 &a ) override {
		++resolveCalls;
		o = { static_cast<float>( ent ) * 10.0f, 5.0f, 2.0f };
		a = dffx::Mat3{};
		return true;
	}
	bool GetEntityOrigin( int32_t, dffx::Vec3 &o ) override { o = {}; return true; }
	dffx::ViewState GetViewState() override { return {}; }
	void TraceWorld( const dffx::Vec3 &, const dffx::Vec3 &, const dffx::Vec3 &,
		const dffx::Vec3 &, int32_t, bool, dffx::TraceResult &out ) override { out = {}; }
	uint32_t PointContents( const dffx::Vec3 & ) override { return 0; }
	void GetWindVector( const dffx::Vec3 &, dffx::Vec3 &w ) override { w = {}; }

	void SubmitBillboard( const dffx::BillboardDraw &d ) override {
		++billboards;
		lastBillboard = d;
	}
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
	// 1. Unified EvalCurve() parity across LINEAR, NONLINEAR, WAVE, CLAMP, LINEAR|NONLINEAR, RAND.
	{
		dffx::Rng rng( 777 );
		const int64_t t0 = 1000000;
		const int64_t t1 = 2000000;
		const int64_t tMid = 1500000;

		const float wConst = dffx::EvalCurve( tMid, t0, t1, 0.0, 0u, rng );
		CHECK( std::fabs( wConst - 1.0f ) < 1e-5f );

		const float wLin = dffx::EvalCurve( tMid, t0, t1, 0.0, dffx::curve_flags::kLinear, rng );
		CHECK( std::fabs( wLin - 0.5f ) < 1e-5f );

		// Non-linear starts fading after parm (1,500,000): at tMid == parm weight is still 1.0; at 1,750,000 it is 0.5.
		const float wNlBefore = dffx::EvalCurve( tMid, t0, t1, 1500000.0, dffx::curve_flags::kNonlinear, rng );
		const float wNlAfter  = dffx::EvalCurve( 1750000, t0, t1, 1500000.0, dffx::curve_flags::kNonlinear, rng );
		CHECK( std::fabs( wNlBefore - 1.0f ) < 1e-5f );
		CHECK( std::fabs( wNlAfter - 0.5f ) < 1e-5f );

		// Linear | Nonlinear blends evenly: at 1,750,000 linear=0.25, nl=0.5 -> 0.375.
		const float wBlend = dffx::EvalCurve( 1750000, t0, t1, 1500000.0,
			dffx::curve_flags::kLinear | dffx::curve_flags::kNonlinear, rng );
		CHECK( std::fabs( wBlend - 0.375f ) < 1e-5f );

		// Clamp fades from start to parm (1,500,000): at 1,250,000 -> 0.5; at 1,600,000 -> 0.0.
		const float wClampMid  = dffx::EvalCurve( 1250000, t0, t1, 1500000.0, dffx::curve_flags::kClamp, rng );
		const float wClampPast = dffx::EvalCurve( 1600000, t0, t1, 1500000.0, dffx::curve_flags::kClamp, rng );
		CHECK( std::fabs( wClampMid - 0.5f ) < 1e-5f );
		CHECK( std::fabs( wClampPast - 0.0f ) < 1e-5f );

		// Wave modulates with cos(elapsedMs * parm).
		const float wWave = dffx::EvalCurve( t0 + 100000, t0, t1, 0.01, dffx::curve_flags::kWave, rng );
		CHECK( std::fabs( wWave - std::cos( 1.0f ) ) < 1e-4f );
	}

	// 2. SoA ParticlePool handles 12,000 simultaneous particles (far past legacy MAX_EFFECTS=1200)
	//    with growth from 8,192 -> 16,384, accurate Census, and O(1) swap-remove expiration.
	{
		dffx::ParticlePool pool;
		CHECK( pool.Capacity() == dffx::kDefaultParticleCapacity );

		for ( int i = 0; i < 12000; ++i ) {
			dffx::ParticleSpawn sp{};
			sp.type = dffx::PrimType::Particle;
			sp.fxId = ( i % 5 ) + 1;
			sp.startTimeUs = 1000000;
			sp.lifeUs = ( i < 4000 ) ? 500000 : 2000000;
			sp.sizeStart = 4.0f;
			sp.sizeEnd = 12.0f;
			sp.flags = dffx::curve_flags::kLinear << dffx::prim_flags::kSizeShift;
			sp.material = 1;
			pool.Spawn( sp );
		}
		CHECK( pool.Count() == 12000 );
		CHECK( pool.Capacity() == dffx::kMaxParticleCapacity );

		int counts[8] = {};
		const int total = pool.Census( counts, 8 );
		CHECK( total == 12000 );
		CHECK( counts[1] == 2400 && counts[5] == 2400 );

		PoolMockHost host;
		dffx::BoltCache boltCache;
		dffx::Rng rng( 42 );
		boltCache.BeginFrame( 1 );

		// Step at t = 1,800,000: first 4,000 expire, 8,000 remain & submit.
		const uint32_t drawn = pool.StepAndEmit( 1800000, 16000, false, host, boltCache, rng );
		CHECK( drawn == 8000 );
		CHECK( pool.Count() == 8000 );
		CHECK( host.billboards == 8000 );
	}

	// 3. Bolt-attached particles reuse BoltCache (1 socket resolve for 100 particles) + VOL-12 HDR fire.
	{
		dffx::ParticlePool pool( 256, 512 );
		for ( int i = 0; i < 100; ++i ) {
			dffx::ParticleSpawn sp{};
			sp.type = dffx::PrimType::Particle;
			sp.flags = dffx::prim_flags::kRelative | dffx::prim_flags::kUseAlpha;
			sp.startTimeUs = 1000000;
			sp.lifeUs = 1000000;
			sp.entityId = 3;
			sp.modelSlot = 0;
			sp.socketId = 2;
			sp.flipbookCols = 4;
			sp.flipbookRows = 4;
			sp.flipbookFps = 16.0f;
			sp.erosionStart = 0.1f;
			sp.erosionEnd = 0.9f;
			sp.distortion = 0.08f;
			sp.emissive = 4.0f;
			sp.softDistance = 24.0f;
			pool.Spawn( sp );
		}

		PoolMockHost host;
		dffx::BoltCache boltCache;
		dffx::Rng rng( 99 );
		boltCache.BeginFrame( 1 );

		const uint32_t drawn = pool.StepAndEmit( 1500000, 16000, false, host, boltCache, rng );
		CHECK( drawn == 100 );
		CHECK( host.resolveCalls == 1 );
		CHECK( std::fabs( host.lastBillboard.origin.x - 30.0f ) < 1e-4f );
		CHECK( host.lastBillboard.color.r > 3.5f ); // HDR emissive > 1.0 for CoD:AW bloom
		CHECK( host.lastBillboard.flipbookCols == 4 && host.lastBillboard.flipbookRows == 4 );
		CHECK( std::fabs( host.lastBillboard.flipbookFrame - 8.0f ) < 1e-3f );
		CHECK( std::fabs( host.lastBillboard.erosion - 0.5f ) < 1e-3f );
		CHECK( std::fabs( host.lastBillboard.distortion - 0.08f ) < 1e-4f );
		CHECK( std::fabs( host.lastBillboard.softDistance - 24.0f ) < 1e-4f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "dffx_pool_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
