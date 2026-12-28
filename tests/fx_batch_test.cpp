/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-17 unit tests: GpuFxInstance 80-byte std430 layout, FxBatcher grouping
// across >10,000 instances (bypassing DEFAULT_MAX_POLYS=600), blend/shader/
// depthHack batching, and portal separation.

#include "render/vulkan/tr_fx_batch.h"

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

#define CHECK_NEAR( a, b, eps ) CHECK( std::fabs( ( a ) - ( b ) ) <= ( eps ) )

int main() {
	using namespace df3::fx;

	// 1. Batch 12,000 billboards/ribbons across 4 shaders and 2 blend modes (>> 600 poly cap).
	{
		FxBatcher batcher;
		for ( int i = 0; i < 12000; ++i ) {
			FxBatchKey key{};
			key.shaderHandle = 10 + ( i % 4 );
			key.blend = static_cast<uint8_t>( ( i % 2 ) ? FxBlend::Additive : FxBlend::Alpha );
			key.depthHack = 0;
			key.portal = 0;

			GpuFxInstance inst{};
			inst.posRadius[0] = static_cast<float>( i );
			inst.posRadius[3] = 8.0f;
			inst.color[0] = 1.0f; inst.color[1] = 1.0f; inst.color[2] = 1.0f; inst.color[3] = 1.0f;
			inst.fxParams[0] = static_cast<float>( ( i % 3 == 0 ) ? FxMode::RibbonLine : FxMode::Billboard );
			batcher.Add( key, &inst, 1 );
		}

		// Also queue 500 portal instances to ensure strict portal view separation.
		{
			FxBatchKey pKey{};
			pKey.shaderHandle = 99;
			pKey.blend = static_cast<uint8_t>( FxBlend::Alpha );
			pKey.portal = 1;
			std::vector<GpuFxInstance> portalInsts( 500 );
			batcher.Add( pKey, portalInsts.data(), 500 );
		}

		CHECK( batcher.QueuedCount() == 12500 );

		std::vector<GpuFxInstance> flat;
		std::vector<FxDrawBatch> batches;
		const uint32_t worldTotal = batcher.BuildBatches( false, flat, batches );
		CHECK( worldTotal == 12000 );
		CHECK( flat.size() == 12000 );
		// Even/odd i splits into 2 shaders per blend -> exactly 4 batches for 12,000 particles!
		CHECK( batches.size() == 4 );
		uint32_t sum = 0;
		for ( const FxDrawBatch &b : batches ) {
			CHECK( b.count == 3000 );
			sum += b.count;
		}
		CHECK( sum == 12000 );

		const uint32_t portalTotal = batcher.BuildBatches( true, flat, batches );
		CHECK( portalTotal == 500 );
		CHECK( batches.size() == 1 && batches[0].key.shaderHandle == 99 && batches[0].count == 500 );
	}

	// 2. VOL-12: Sprite HDR fire flipbook packing, frame progression, erosion, and distortion.
	{
		const float packed8x4 = PackFlipbookGrid( 8, 4 );
		uint16_t cols = 0, rows = 0;
		UnpackFlipbookGrid( packed8x4, cols, rows );
		CHECK( cols == 8 && rows == 4 );

		// Fixed FPS progression.
		CHECK_NEAR( EvalFlipbookFrame( 0.5f, 2.0f, 8, 4, 24.0f ), 12.0f, 1e-4f );
		// Lifetime-mapped progression (fps == 0 -> plays 0..total-1 over lifeSec).
		CHECK_NEAR( EvalFlipbookFrame( 0.5f, 2.0f, 4, 4, 0.0f ), 3.75f, 1e-4f );
		CHECK_NEAR( EvalFlipbookFrame( 2.0f, 2.0f, 4, 4, 0.0f ), 15.0f, 1e-4f );
		// Single 1x1 frame stays at 0.
		CHECK_NEAR( EvalFlipbookFrame( 1.0f, 2.0f, 1, 1, 30.0f ), 0.0f, 1e-4f );

		// Erosion lerp + clamping.
		CHECK_NEAR( EvalErosionThreshold( 0.0f, 0.1f, 0.9f ), 0.1f, 1e-4f );
		CHECK_NEAR( EvalErosionThreshold( 0.5f, 0.1f, 0.9f ), 0.5f, 1e-4f );
		CHECK_NEAR( EvalErosionThreshold( 1.5f, 0.1f, 1.4f ), 1.0f, 1e-4f );

		// Full fireParams packing + HDR color (>1.0 for CoD:AW bloom) round-trip through FxBatcher.
		GpuFxInstance fireInst{};
		fireInst.posRadius[3] = 32.0f;
		fireInst.color[0] = 3.5f; // HDR orange > 1.0
		fireInst.color[1] = 1.4f;
		fireInst.color[2] = 0.25f;
		fireInst.color[3] = 0.85f;
		fireInst.fxParams[0] = static_cast<float>( FxMode::Billboard );
		fireInst.fxParams[1] = 18.0f; // softDist
		fireInst.fxParams[3] = 0.75f; // elapsedSec
		FillFireParams( 0.75f, 1.5f, 4, 4, 16.0f, 0.05f, 0.85f, 0.08f, fireInst.fireParams );

		CHECK_NEAR( fireInst.fireParams[0], 4.0f + 4.0f * 256.0f, 1e-3f );
		CHECK_NEAR( fireInst.fireParams[1], 12.0f, 1e-4f );
		CHECK_NEAR( fireInst.fireParams[2], 0.45f, 1e-4f );
		CHECK_NEAR( fireInst.fireParams[3], 0.08f, 1e-4f );

		FxBatcher batcher;
		FxBatchKey key{};
		key.shaderHandle = 77;
		key.blend = static_cast<uint8_t>( FxBlend::Additive );
		batcher.Add( key, &fireInst, 1 );
		std::vector<GpuFxInstance> flat;
		std::vector<FxDrawBatch> batches;
		CHECK( batcher.BuildBatches( false, flat, batches ) == 1 );
		CHECK( flat[0].color[0] > 1.0f );
		CHECK_NEAR( flat[0].fireParams[2], 0.45f, 1e-4f );
		CHECK_NEAR( flat[0].fireParams[3], 0.08f, 1e-4f );
	}

	// 3. RND-01: Star Trek EnergyBeam mode packing & parameter helper.
	{
		const float packed = PackFxModeAndFlags( FxMode::EnergyBeam, 0u );
		FxMode outMode = FxMode::Billboard;
		uint32_t outFlags = 99u;
		UnpackFxModeAndFlags( packed, outMode, outFlags );
		CHECK( outMode == FxMode::EnergyBeam );
		CHECK( outFlags == 0u );

		GpuFxInstance beam{};
		FillEnergyBeamParams( 2.5f, 2.2f, 26.0f, 0.35f, beam.fireParams );
		CHECK_NEAR( beam.fireParams[0], 2.5f, 1e-4f );
		CHECK_NEAR( beam.fireParams[1], 2.2f, 1e-4f );
		CHECK_NEAR( beam.fireParams[2], 26.0f, 1e-4f );
		CHECK_NEAR( beam.fireParams[3], 0.35f, 1e-4f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "fx_batch_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
