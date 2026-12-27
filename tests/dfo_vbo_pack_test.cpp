/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for MDL-14 .dfo GPU vertex/index packing and 256-bone UBO budget.

#include "../src/render/vulkan/tr_dfo_vbo_pack.h"
#include "../src/render/vulkan/tr_portal_policy.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

static int gFails = 0;

#define CHECK(cond, msg)                                                           \
	do                                                                             \
	{                                                                              \
		if (!(cond))                                                               \
		{                                                                          \
			std::fprintf(stderr, "FAIL (%s:%d): %s\n", __FILE__, __LINE__, (msg)); \
			++gFails;                                                              \
		}                                                                          \
	} while (0)

static void TestQuantizeWeights()
{
	uint8_t b[4] = {};
	uint8_t w[4] = {};

	// No weights -> bone 0 weight 255
	CHECK(DfoQuantizeWeights4(nullptr, nullptr, 0, 256, b, w), "empty weights ok");
	CHECK(b[0] == 0 && w[0] == 255 && w[1] == 0 && w[2] == 0 && w[3] == 0, "default bone 0 = 255");

	// 3 unnormalized weights -> exact sum 255
	const uint16_t j3[3] = { 12, 128, 255 };
	const float w3[3] = { 0.3333f, 0.3333f, 0.3333f };
	CHECK(DfoQuantizeWeights4(j3, w3, 3, 256, b, w), "3 weights up to bone 255 ok");
	CHECK(b[0] == 12 && b[1] == 128 && b[2] == 255, "bone indices preserved");
	CHECK((int)w[0] + (int)w[1] + (int)w[2] + (int)w[3] == 255, "quantized weights sum exactly to 255");

	// Joint >= maxBones rejected
	const uint16_t jBad[2] = { 0, 256 };
	const float wBad[2] = { 0.5f, 0.5f };
	CHECK(!DfoQuantizeWeights4(jBad, wBad, 2, 256, b, w), "joint 256 rejected for maxBones=256");

	// weightCount > 4 rejected
	const uint16_t j5[5] = { 0, 1, 2, 3, 4 };
	const float w5[5] = { 0.2f, 0.2f, 0.2f, 0.2f, 0.2f };
	CHECK(!DfoQuantizeWeights4(j5, w5, 5, 256, b, w), "5 weights rejected");
}

static void TestPackStaticAndSkinned()
{
	dfo_rt::DfoModel model;
	model.dfo.geosets.resize(1);
	model.dfo.geosets[0].resize(2);

	for (int m = 0; m < 2; ++m)
	{
		Df2DfoMesh& me = model.dfo.geosets[0][m];
		me.positions = { 0, 0, (float)m, 1, 0, (float)m, 0, 1, (float)m };
		me.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
		me.uvs = { 0, 0, 1, 0, 0, 1 };
		Df2DfoSurface s;
		s.indices = { 0, 1, 2 };
		me.surfaces.push_back(s);
	}

	// Static pack: 6 verts * 56 bytes, 6 indices (mesh 1 shifted by +3)
	DfoPackedGpuModel packedStatic;
	CHECK(DfoPackModelGeometry(model, 256, packedStatic), "static pack ok");
	CHECK(!packedStatic.isSkinned, "static model not flagged skinned");
	CHECK(packedStatic.totalVertices == 6, "static totalVertices == 6");
	CHECK(packedStatic.vertexBytes.size() == 6 * 56, "static VBO byte size == 6*56");
	CHECK(packedStatic.indices.size() == 6, "static IBO size == 6");
	CHECK(packedStatic.ranges[0][0][0].firstIndex == 0 && packedStatic.ranges[0][0][0].numIndexes == 3, "mesh 0 range");
	CHECK(packedStatic.ranges[0][1][0].firstIndex == 3 && packedStatic.ranges[0][1][0].numIndexes == 3, "mesh 1 range");
	CHECK(packedStatic.indices[3] == 3 && packedStatic.indices[4] == 4 && packedStatic.indices[5] == 5,
		  "mesh 1 indices offset by baseVertex");

	// Skinned pack: attach 2 weights to mesh 0, leave mesh 1 unskinned (gets bone 0 = 255)
	model.ext.skin.geosets.resize(1);
	model.ext.skin.geosets[0].resize(2);
	model.ext.skin.geosets[0][0].weightCount = 2;
	model.ext.skin.geosets[0][0].joints = { 5, 190, 5, 190, 5, 190 };
	model.ext.skin.geosets[0][0].weights = { 0.75f, 0.25f, 0.75f, 0.25f, 0.75f, 0.25f };

	DfoPackedGpuModel packedSkinned;
	CHECK(DfoPackModelGeometry(model, 256, packedSkinned), "skinned pack ok");
	CHECK(packedSkinned.isSkinned, "skinned model flagged skinned");
	CHECK(packedSkinned.vertexBytes.size() == 6 * 64, "skinned VBO byte size == 6*64");

	DfoGpuSkinnedVert v0{}, v3{};
	std::memcpy(&v0, packedSkinned.vertexBytes.data(), sizeof(v0));
	std::memcpy(&v3, packedSkinned.vertexBytes.data() + 3 * sizeof(v3), sizeof(v3));
	CHECK(v0.bones[0] == 5 && v0.bones[1] == 190, "v0 bone indices");
	CHECK((int)v0.weights[0] + (int)v0.weights[1] == 255, "v0 weight sum == 255");
	CHECK(v3.bones[0] == 0 && v3.weights[0] == 255, "unskinned slot in skinned model defaults to bone 0");
}

static void TestVboAttributeOffsets()
{
	uint32_t offsets[12] = {};
	DfoFillVboAttributeOffsets(true, offsets);
	CHECK(offsets[0] == offsetof(DfoGpuSkinnedVert, pos), "loc 0 = pos");
	CHECK(offsets[2] == offsetof(DfoGpuSkinnedVert, uv), "loc 2 = uv0");
	CHECK(offsets[3] == offsetof(DfoGpuSkinnedVert, uv), "loc 3 = uv1 (2-stage skins must not read pos.xy)");
	CHECK(offsets[4] == offsetof(DfoGpuSkinnedVert, uv), "loc 4 = uv2");
	CHECK(offsets[5] == offsetof(DfoGpuSkinnedVert, normal), "loc 5 = normal");
	CHECK(offsets[8] == offsetof(DfoGpuSkinnedVert, tangent), "loc 8 = tangent");
	CHECK(offsets[10] == offsetof(DfoGpuSkinnedVert, bones), "loc 10 = bones");
	CHECK(offsets[11] == offsetof(DfoGpuSkinnedVert, weights), "loc 11 = weights");

	DfoFillVboAttributeOffsets(false, offsets);
	CHECK(offsets[3] == offsetof(DfoGpuStaticVert, uv), "static loc 3 = uv1");
	CHECK(offsets[10] == 0 && offsets[11] == 0, "static model leaves bone bindings 0");
}

static void TestFix05MorphCacheAndPortalPolicy()
{
	// 1. DfoMorphSlotCache must reuse upload + bonesOffset across shadow/prepass/main
	//    on the same (lod, meshSlot, frame, cmd), and reject stale frames/cmds.
	DfoMorphSlotCache cache;
	const int dummyCmdA = 1;
	const int dummyCmdB = 2;
	DfoMorphSlotCacheEntry e{};
	e.key = DfoMorphSlotCache::MakeKey(0u, 5u);
	e.frame = 42u;
	e.cmd = &dummyCmdA;
	e.uploaded = true;
	e.firstDelta = 1385u;
	e.numVerts = 1385u;
	e.bonesOffset = 24576u;
	e.bonesValid = true;
	cache.Store(e);

	const DfoMorphSlotCacheEntry* hit = cache.Find(0u, 5u, 42u, &dummyCmdA);
	CHECK(hit != nullptr && hit->uploaded && hit->firstDelta == 1385u && hit->bonesValid && hit->bonesOffset == 24576u,
		  "morph cache hits across passes on same frame/cmd");
	CHECK(cache.Find(0u, 5u, 43u, &dummyCmdA) == nullptr, "morph cache misses on new frame");
	CHECK(cache.Find(0u, 5u, 42u, &dummyCmdB) == nullptr, "morph cache misses on different cmd");

	// Failed upload must also be cached so prepass and main pass stay consistent.
	DfoMorphSlotCacheEntry failE{};
	failE.key = DfoMorphSlotCache::MakeKey(0u, 7u);
	failE.frame = 42u;
	failE.cmd = &dummyCmdA;
	failE.uploaded = false;
	cache.Store(failE);
	const DfoMorphSlotCacheEntry* failHit = cache.Find(0u, 7u, 42u, &dummyCmdA);
	CHECK(failHit != nullptr && !failHit->uploaded, "morph cache records failed upload to prevent prepass/main split");

	// 2. Portal range culling: portalRange == 0 (texture/common/portal.dfm) must NOT cull.
	CHECK(!df3::portal::ShouldCullPortalByRange(40000.0f, 0.0f), "portalRange==0 must not cull viewscreen portal");
	CHECK(!df3::portal::ShouldCullPortalByRange(40000.0f, 256.0f), "within portalRange not culled");
	CHECK(df3::portal::ShouldCullPortalByRange(90000.0f, 256.0f), "beyond portalRange culled");

	// 3. Portal surface basis: +Y facing bridge viewscreen must keep axis2 pointing +Z (up).
	const float bridgeNormal[3] = { 0.0f, 1.0f, 0.0f };
	float ax1[3] = {}, ax2[3] = {};
	df3::portal::BuildPortalSurfaceBasis(bridgeNormal, ax1, ax2);
	CHECK(ax2[2] > 0.99f, "+Y viewscreen portal basis keeps axis2 pointing +Z (right-side-up)");
	CHECK(ax1[0] < -0.99f, "+Y viewscreen portal basis sets axis1 = (-1,0,0) matching viewer right");

	// 4. Portal plane alignment: flipped winding normal must align to front-facing vertex normal.
	float pNorm[3] = { 0.0f, -1.0f, 0.0f };
	float pDist = 5669.0f;
	const float vNorm[3] = { 0.0f, 1.0f, 0.0f };
	df3::portal::AlignPortalPlaneToNormal(pNorm, pDist, vNorm);
	CHECK(pNorm[1] > 0.99f && pDist < -5668.0f, "flipped portal plane aligns to front-facing vertex normal");
}

int main()
{
	TestQuantizeWeights();
	TestPackStaticAndSkinned();
	TestVboAttributeOffsets();
	TestFix05MorphCacheAndPortalPolicy();
	if (gFails > 0)
	{
		std::fprintf(stderr, "dfo_vbo_pack_test: %d failure(s)\n", gFails);
		return 1;
	}
	std::printf("dfo_vbo_pack_test: PASS\n");
	return 0;
}
