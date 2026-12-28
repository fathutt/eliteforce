/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// MIG-02: ASan/UBSan unit tests for renderer decal ring pool (tr_decal_pool.h).

#include "src/render/vulkan/tr_decal_pool.h"

#include <cstdio>

namespace
{

int gFailures = 0;

void Check(bool cond, const char* msg)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++gFailures;
	}
}

void MakeQuad(df3::decals::DecalVert outV[4], uint32_t outI[6], float x)
{
	outV[0] = { { x, 0.0f, 0.0f }, { 0.0f, 0.0f } };
	outV[1] = { { x + 1.0f, 0.0f, 0.0f }, { 1.0f, 0.0f } };
	outV[2] = { { x + 1.0f, 1.0f, 0.0f }, { 1.0f, 1.0f } };
	outV[3] = { { x, 1.0f, 0.0f }, { 0.0f, 1.0f } };
	outI[0] = 0;
	outI[1] = 1;
	outI[2] = 2;
	outI[3] = 0;
	outI[4] = 2;
	outI[5] = 3;
}

void TestCapacityAndFifoEviction()
{
	df3::decals::DecalPool pool;
	df3::decals::DecalVert v[4];
	uint32_t idx[6];

	// Fill past 2048 slots to verify ring-buffer wraparound and FIFO eviction.
	const uint32_t total = df3::decals::kMaxRenderDecals + 300;
	for (uint32_t i = 0; i < total; ++i)
	{
		MakeQuad(v, idx, (float)i);
		df3::decals::DecalMeta m;
		m.shaderHandle = (int32_t)(i + 1);
		m.spawnTimeMs = (int32_t)(i * 10);
		m.durationMs = 100000;
		const uint32_t slot = pool.Allocate(m, v, 4, idx, 6);
		Check(slot != UINT32_MAX, "Allocate succeeds under ring wraparound");
	}

	Check(pool.ActiveCount() == df3::decals::kMaxRenderDecals, "pool caps at kMaxRenderDecals (2048)");
	Check(pool.VertUsed() == df3::decals::kMaxRenderDecals * 4u, "vertex usage accounting matches 2048 quads");
	Check(pool.IndexUsed() == df3::decals::kMaxRenderDecals * 6u, "index usage accounting matches 2048 quads");

	// Oldest surviving decal should be #300 (0..299 evicted FIFO).
	const auto& oldest = pool.Slot(pool.Tail());
	Check(oldest.meta.shaderHandle == 301, "FIFO eviction removed decals 0..299");
}

void TestFadeAndOutOfOrderExpiry()
{
	df3::decals::DecalPool pool;
	df3::decals::DecalVert v[4];
	uint32_t idx[6];
	MakeQuad(v, idx, 0.0f);

	// Burn decal (10s, alphaFade) followed by saber glow (1.5s, rgbFade).
	df3::decals::DecalMeta burn;
	burn.shaderHandle = 1;
	burn.spawnTimeMs = 10000;
	burn.durationMs = 10000;
	burn.fadeMs = 1000;
	burn.alphaFade = true;
	burn.baseColor[0] = 200;
	burn.baseColor[1] = 180;
	burn.baseColor[2] = 160;
	burn.baseColor[3] = 240;

	df3::decals::DecalMeta glow = burn;
	glow.shaderHandle = 2;
	glow.spawnTimeMs = 1500; // aged by 8500ms -> expires at t=11500ms
	glow.alphaFade = false;

	const uint32_t sBurn = pool.Allocate(burn, v, 4, idx, 6);
	const uint32_t sGlow = pool.Allocate(glow, v, 4, idx, 6);

	uint8_t rgba[4] = {};
	// At t=11000ms: glow is halfway through its 1000ms RGB fade (remaining=500ms).
	Check(df3::decals::DecalPool::ComputeModulate(pool.Slot(sGlow), 11000, rgba), "glow alive at 11000ms");
	Check(rgba[0] == 100 && rgba[1] == 90 && rgba[2] == 80 && rgba[3] == 240, "rgbFade halves RGB and keeps alpha");

	// At t=12000ms: glow expires while older burn stays alive.
	pool.Expire(12000);
	Check(pool.LiveCount() == 1, "short-lived glow expired while older burn stays live");
	Check(pool.Slot(sGlow).expired && !pool.Slot(sBurn).expired, "out-of-order expiry flags set accurately");

	// At t=19500ms: burn is halfway through its 1000ms alphaFade.
	Check(df3::decals::DecalPool::ComputeModulate(pool.Slot(sBurn), 19500, rgba), "burn alive at 19500ms");
	Check(rgba[0] == 200 && rgba[3] == 120, "alphaFade halves alpha and preserves RGB");

	// At t=20500ms: both expired and reclaimed completely.
	pool.Expire(20500);
	Check(pool.ActiveCount() == 0 && pool.VertUsed() == 0 && pool.IndexUsed() == 0,
		  "all expired slots and arena space reclaimed");
}

void TestArenaWrapAroundPressure()
{
	df3::decals::DecalPool pool;
	std::vector<df3::decals::DecalVert> bigV(200);
	std::vector<uint32_t> bigI(600);
	for (uint32_t i = 0; i < 200; ++i)
		bigV[i] = { { (float)i, 0, 0 }, { 0, 0 } };
	for (uint32_t i = 0; i < 600; ++i)
		bigI[i] = i % 200;

	// Push 800 x 200 = 160,000 verts (> 131,072 arena) to force arena wraparound eviction.
	for (uint32_t k = 0; k < 800; ++k)
	{
		df3::decals::DecalMeta m;
		m.shaderHandle = (int32_t)(k + 1);
		m.spawnTimeMs = (int32_t)k;
		m.durationMs = 100000;
		const uint32_t slot = pool.Allocate(m, bigV.data(), 200, bigI.data(), 600);
		Check(slot != UINT32_MAX, "large decal allocation wraps vertex/index arena cleanly");
	}
	Check(pool.VertUsed() <= df3::decals::kMaxDecalVerts, "vertex arena never overflows");
	Check(pool.IndexUsed() <= df3::decals::kMaxDecalIndices, "index arena never overflows");
	Check(pool.ActiveCount() > 300 && pool.ActiveCount() < 800, "arena eviction kept newest subset");
}

void TestPersistentDecalsAndTransientPool()
{
	df3::decals::DecalPool persistent(
		df3::decals::kMaxRenderDecals,
		df3::decals::kMaxDecalVerts,
		df3::decals::kMaxDecalIndices);
	df3::decals::DecalPool transient(
		df3::decals::kMaxTransientDecals,
		df3::decals::kMaxTransientVerts,
		df3::decals::kMaxTransientIndices);

	df3::decals::DecalVert v[4];
	uint32_t idx[6];
	MakeQuad(v, idx, 0.0f);

	df3::decals::DecalMeta burn;
	burn.shaderHandle = 7;
	burn.spawnTimeMs = 1000;
	burn.durationMs = df3::decals::kPersistentDecalDuration;
	burn.fadeMs = 0;
	burn.baseColor[0] = 255; burn.baseColor[1] = 240; burn.baseColor[2] = 220; burn.baseColor[3] = 255;

	df3::decals::DecalMeta glow;
	glow.shaderHandle = 8;
	glow.spawnTimeMs = 1000;
	glow.durationMs = 2200;
	glow.fadeMs = 1800;
	glow.alphaFade = false;

	const uint32_t sBurn = persistent.Allocate(burn, v, 4, idx, 6);
	const uint32_t sGlow = transient.Allocate(glow, v, 4, idx, 6);
	Check(sBurn != UINT32_MAX && sGlow != UINT32_MAX, "persistent and transient pools allocate independently");

	// Even 10 hours later (36,000,000 ms), persistent burn stays alive at full color,
	// while transient glow expired and reclaimed cleanly at t=4000ms.
	transient.Expire(4000);
	Check(transient.ActiveCount() == 0, "transient saber glow reclaimed immediately on expiry");

	persistent.Expire(36000000);
	Check(persistent.ActiveCount() == 1 && persistent.LiveCount() == 1, "persistent scar never expires by age");
	uint8_t rgba[4] = {};
	Check(df3::decals::DecalPool::ComputeModulate(persistent.Slot(sBurn), 36000000, rgba), "persistent scar still renders");
	Check(rgba[0] == 255 && rgba[1] == 240 && rgba[2] == 220 && rgba[3] == 255, "persistent scar keeps full color");

	// Backward time jump (level reload) still clears persistent marks safely.
	persistent.Expire(0);
	// spawnTimeMs=1000, nowMs+1000=1000 is not < 1000; test a real reload jump (spawn=50000 -> now=100).
	burn.spawnTimeMs = 50000;
	persistent.Allocate(burn, v, 4, idx, 6);
	persistent.Expire(100);
	Check(persistent.LiveCount() == 1, "backward reload jump expires future-timestamped scar safely");
}

void TestDecalFogPassAndNormalOffset()
{
	// ENG-50: Alpha-blended decals (non-depth-writing SS_DECAL such as burnmark4) must NOT
	// receive an unmasked FP_EQUAL fog pass, which overwrites transparent quad pixels with
	// a flat fog rectangle inside fog volumes like kejim_cold.
	Check(!df3::decals::DecalNeedsFogPass(true, false),
		  "alpha-blended SS_DECAL skips unmasked RB_FogPass");
	Check(df3::decals::DecalNeedsFogPass(true, true),
		  "depth-writing SS_DECAL keeps fog pass");
	Check(df3::decals::DecalNeedsFogPass(false, false),
		  "non-decal opaque/seeThrough surfaces keep fog pass");

	// ENG-50: Small normal offset prevents D32F reversed-Z + MSAA z-fighting on oblique walls.
	Check(df3::decals::kDecalNormalOffset >= 0.1f && df3::decals::kDecalNormalOffset <= 0.5f,
		  "kDecalNormalOffset sits in [0.1, 0.5] units");
}

} // namespace

int main()
{
	TestCapacityAndFifoEviction();
	TestFadeAndOutOfOrderExpiry();
	TestArenaWrapAroundPressure();
	TestPersistentDecalsAndTransientPool();
	TestDecalFogPassAndNormalOffset();
	if (gFailures == 0)
	{
		std::printf("decal_pool_test: all checks passed\n");
		return 0;
	}
	std::fprintf(stderr, "decal_pool_test: %d failure(s)\n", gFailures);
	return 1;
}
