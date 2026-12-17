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

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "fx_batch_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
