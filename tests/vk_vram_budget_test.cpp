/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// AST-39: Unit tests for pure C++20 VRAM budget and KTX2/BC7 mip-streaming planner.

#include "render/vulkan/vk_vram_budget.h"

#include <cstdio>
#include <vector>

namespace {

int gFailures = 0;

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++gFailures;
	}
}

void TestMipByteMath() {
	using namespace df3::vram;
	// BC7 (16 B per 4x4 block): 2048x2048 mip0 = 4 MiB; full 12-level chain = 5,592,432 B.
	const uint64_t bc7Mip0 = ComputeSingleMipBytes( df3::ktx2::kVkFormatBc7SrgbBlock, 2048, 2048 );
	Check( bc7Mip0 == 4ull * 1024ull * 1024ull, "BC7 2048x2048 mip0 == 4 MiB" );

	// Sub-4x4 mips (2x2 and 1x1) still occupy 1 block = 16 B for BC7, 8 B for BC4.
	Check( ComputeSingleMipBytes( df3::ktx2::kVkFormatBc7SrgbBlock, 2, 2 ) == 16u, "BC7 2x2 == 16 B" );
	Check( ComputeSingleMipBytes( df3::ktx2::kVkFormatBc7SrgbBlock, 1, 1 ) == 16u, "BC7 1x1 == 16 B" );
	Check( ComputeSingleMipBytes( df3::ktx2::kVkFormatBc4UnormBlock, 1, 1 ) == 8u, "BC4 1x1 == 8 B" );

	const uint64_t bc7Full = ComputeMipChainBytes( df3::ktx2::kVkFormatBc7SrgbBlock, 2048, 2048, 0, 12 );
	const uint64_t bc7Mip4 = ComputeMipChainBytes( df3::ktx2::kVkFormatBc7SrgbBlock, 2048, 2048, 4, 12 );
	// Dropping top 4 mips (2048->128) saves > 99% of VRAM.
	Check( bc7Full > 5ull * 1024ull * 1024ull, "BC7 2048 full chain > 5 MiB" );
	Check( bc7Mip4 < 30ull * 1024ull, "BC7 128 tail < 30 KiB" );
	Check( bc7Full - bc7Mip4 > 5ull * 1024ull * 1024ull, "Demoting 2048->128 frees > 5 MiB" );

	// MaxEvictMip respects minResidentDim floor.
	Check( ComputeMaxEvictMip( 2048, 2048, 0, 12, 128 ) == 4, "2048 -> 128 is mip 4" );
	Check( ComputeMaxEvictMip( 2048, 2048, 0, 12, 256 ) == 3, "2048 -> 256 is mip 3" );
	Check( ComputeMaxEvictMip( 128, 128, 0, 8, 128 ) == 0, "128 texture stays at mip 0" );
	Check( ComputeMaxEvictMip( 2048, 2048, 2, 12, 128 ) == 4, "picmip=2 still evicts down to mip 4" );
}

void TestEffectiveBudget() {
	using namespace df3::vram;
	constexpr uint64_t kMiB = 1024ull * 1024ull;
	// Auto mode uses 80% of VMA device-local budget.
	Check( ComputeEffectiveBudgetBytes( 8000ull * kMiB, 0 ) == 6400ull * kMiB, "Auto 80% of 8000 MiB == 6400 MiB" );
	// Fallback when VMA reports 0.
	Check( ComputeEffectiveBudgetBytes( 0, 0 ) == 512ull * kMiB, "Fallback when VMA budget == 0 is 512 MiB" );
	// Explicit override clamped to [32, 65536].
	Check( ComputeEffectiveBudgetBytes( 8000ull * kMiB, 256 ) == 256ull * kMiB, "Override 256 MiB" );
	Check( ComputeEffectiveBudgetBytes( 8000ull * kMiB, 8 ) == 32ull * kMiB, "Override clamps low to 32 MiB" );
}

void TestLruDemotionAndHysteresis() {
	using namespace df3::vram;
	constexpr uint64_t kMiB = 1024ull * 1024ull;

	VramBudgetConfig cfg{};
	cfg.effectiveBudgetBytes = 20ull * kMiB; // high=18 MiB, low=16 MiB, promote=15 MiB
	cfg.minResidentDim = 128;
	cfg.evictGraceFrames = 60;
	cfg.maxEvictionsPerFrame = 4;

	std::vector<StreamableTextureDesc> tex = {
		// id=1: cold (used at frame 10), 2048 BC7 (~5.33 MiB)
		{ 1, 2048, 2048, df3::ktx2::kVkFormatBc7SrgbBlock, 12, 0, 0, 10, false },
		// id=2: colder (used at frame 2), 2048 BC7 (~5.33 MiB)
		{ 2, 2048, 2048, df3::ktx2::kVkFormatBc7SrgbBlock, 12, 0, 0, 2, false },
		// id=3: hot (used this frame 200), 2048 BC7
		{ 3, 2048, 2048, df3::ktx2::kVkFormatBc7SrgbBlock, 12, 0, 0, 200, false },
		// id=4: pinned cold, must never be evicted
		{ 4, 2048, 2048, df3::ktx2::kVkFormatBc7SrgbBlock, 12, 0, 0, 1, true },
	};

	// Hysteresis dead-zone (17 MiB: between 15 MiB promote and 18 MiB high) -> 0 actions.
	auto deadZone = PlanMipStreamingTick( 200, 17ull * kMiB, cfg, tex );
	Check( deadZone.empty(), "Hysteresis dead-zone schedules zero actions" );

	// Over high watermark (22 MiB -> needs >= 6 MiB freed to reach <= 16 MiB low mark):
	// Should evict id=2 (oldest cold) then id=1 (second oldest cold), skipping pinned id=4 and hot id=3.
	auto actions = PlanMipStreamingTick( 200, 22ull * kMiB, cfg, tex );
	Check( actions.size() == 2, "Over budget evicts 2 textures to cross low watermark" );
	if ( actions.size() == 2 ) {
		Check( actions[0].id == 2 && actions[0].kind == StreamActionKind::Demote && actions[0].targetMip == 4,
		       "Oldest cold texture evicted first" );
		Check( actions[1].id == 1 && actions[1].kind == StreamActionKind::Demote && actions[1].targetMip == 4,
		       "Second oldest cold texture evicted second" );
		Check( actions[0].expectedDeltaBytes < 0 && actions[1].expectedDeltaBytes < 0,
		       "Demotion delta bytes are negative" );
	}
}

void TestMruPromotionAndUploadCap() {
	using namespace df3::vram;
	constexpr uint64_t kMiB = 1024ull * 1024ull;

	VramBudgetConfig cfg{};
	cfg.effectiveBudgetBytes = 40ull * kMiB; // low=32 MiB, promote=30 MiB
	cfg.promoteWindowFrames = 4;
	cfg.maxPromotionsPerFrame = 2;
	cfg.maxUploadBytesPerFrame = 6ull * kMiB; // allows 1 full 2048 BC7 (~5.33 MiB), defers 2nd

	std::vector<StreamableTextureDesc> tex = {
		// id=10: demoted to mip 4, used at frame 500 (age 0)
		{ 10, 2048, 2048, df3::ktx2::kVkFormatBc7SrgbBlock, 12, 0, 4, 500, false },
		// id=11: demoted to mip 4, used at frame 498 (age 2)
		{ 11, 2048, 2048, df3::ktx2::kVkFormatBc7SrgbBlock, 12, 0, 4, 498, false },
		// id=12: demoted to mip 4, stale (age 50 > promoteWindowFrames)
		{ 12, 2048, 2048, df3::ktx2::kVkFormatBc7SrgbBlock, 12, 0, 4, 450, false },
	};

	auto actions = PlanMipStreamingTick( 500, 10ull * kMiB, cfg, tex );
	Check( actions.size() == 1, "Upload cap limits promotion to 1x 5.33 MiB texture per frame" );
	if ( actions.size() == 1 ) {
		Check( actions[0].id == 10 && actions[0].kind == StreamActionKind::Promote && actions[0].targetMip == 0,
		       "Most recently used demoted texture promoted back to baseMip 0" );
		Check( actions[0].expectedDeltaBytes > 0, "Promotion delta bytes are positive" );
	}

	// Raising upload cap allows both recent textures, still ignoring stale id=12.
	cfg.maxUploadBytesPerFrame = 16ull * kMiB;
	auto actions2 = PlanMipStreamingTick( 500, 10ull * kMiB, cfg, tex );
	Check( actions2.size() == 2 && actions2[0].id == 10 && actions2[1].id == 11,
	       "Higher upload cap promotes both recently used textures in MRU order" );
}

} // namespace

int main() {
	TestMipByteMath();
	TestEffectiveBudget();
	TestLruDemotionAndHysteresis();
	TestMruPromotionAndUploadCap();

	if ( gFailures != 0 ) {
		std::fprintf( stderr, "vk_vram_budget_test: %d failure(s)\n", gFailures );
		return 1;
	}
	std::printf( "vk_vram_budget_test: PASS\n" );
	return 0;
}
