/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// MAP-01c unit tests: .dfw INST chunk serialization/round-trip/backwards-compat
// + CPU BVH/frustum/distance culling, LOD selection, and 2-pass counting-sort
// batching over 30,000 instances.

#include "src/asset/dfw.h"
#include "src/render/vulkan/tr_dfw_instancing.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{

int gFail = 0;

void Check(bool cond, const char* msg)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++gFail;
	}
}

dfw::Instance MakeInstance(uint32_t modelIdx, float x, float y, float z, float scale, float radius, float maxDist = 0.0f)
{
	dfw::Instance inst;
	inst.modelIdx = modelIdx;
	inst.transform[0] = scale; inst.transform[1] = 0.0f;  inst.transform[2] = 0.0f;  inst.transform[3] = x;
	inst.transform[4] = 0.0f;  inst.transform[5] = scale; inst.transform[6] = 0.0f;  inst.transform[7] = y;
	inst.transform[8] = 0.0f;  inst.transform[9] = 0.0f;  inst.transform[10] = scale; inst.transform[11] = z;
	inst.color[0] = 0.9f; inst.color[1] = 0.8f; inst.color[2] = 0.7f; inst.color[3] = 1.0f;
	inst.cullRadius = radius;
	inst.maxDist = maxDist;
	inst.flags = 0;
	return inst;
}

void BuildInstanceBvh(dfw::InstanceData& data)
{
	std::vector<dfw::BvhItemBounds> bounds;
	bounds.reserve(data.instances.size());
	for (uint32_t i = 0; i < (uint32_t)data.instances.size(); ++i)
	{
		const auto& inst = data.instances[i];
		const float r = (inst.cullRadius > 0.0f) ? inst.cullRadius : 32.0f;
		dfw::BvhItemBounds b;
		b.mins[0] = inst.transform[3] - r;
		b.mins[1] = inst.transform[7] - r;
		b.mins[2] = inst.transform[11] - r;
		b.maxs[0] = inst.transform[3] + r;
		b.maxs[1] = inst.transform[7] + r;
		b.maxs[2] = inst.transform[11] + r;
		b.itemIndex = i;
		bounds.push_back(b);
	}
	dfw::BuildBvh(bounds, data.bvh, data.instanceOrder, 16);
}

void TestDfwInstRoundTripAndCompat()
{
	// Minimal valid DFW without INST (backwards compat)
	dfw::World w;
	w.materials.push_back({ "textures/system/caulk", 0, 0 });
	dfw::Model m0;
	m0.firstCluster = 0; m0.clusterCount = 1;
	w.models.push_back(m0);
	dfw::Cluster cl;
	cl.positions = { 0, 0, 0, 10, 0, 0, 0, 10, 0 };
	cl.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
	cl.uv0 = { 0, 0, 1, 0, 0, 1 };
	cl.lods.push_back({ 0.0f, { 0, 1, 2 } });
	w.clusters.push_back(cl);
	const uint64_t baseHash = dfw::ComputeGeometryHash(w);
	w.info.geometryHash = baseHash;

	std::vector<uint8_t> bytesNoInst;
	std::string err;
	std::vector<std::string> warns;
	Check(dfw::WriteBytes(w, bytesNoInst, err), "WriteBytes without INST succeeds");
	dfw::World readNoInst;
	Check(dfw::ReadBytes(bytesNoInst.data(), bytesNoInst.size(), readNoInst, err, &warns),
		  "ReadBytes without INST succeeds");
	Check(warns.empty(), "No warnings on DFW without INST");
	Check(readNoInst.instances.models.empty() && readNoInst.instances.instances.empty(),
		  "Empty INST stays empty on read");

	// Now populate INST chunk and verify geometryHash does NOT change
	dfw::InstanceModel im0;
	im0.path = "models/foliage/fern_a.dfo";
	im0.lodDistances[0] = 512.0f;
	im0.lodDistances[1] = 1024.0f;
	im0.lodDistances[2] = 2048.0f;
	im0.lodDistances[3] = 4096.0f;
	im0.boundsMin[0] = -16.0f; im0.boundsMin[1] = -16.0f; im0.boundsMin[2] = 0.0f;
	im0.boundsMax[0] = 16.0f;  im0.boundsMax[1] = 16.0f;  im0.boundsMax[2] = 48.0f;
	w.instances.models.push_back(im0);
	w.instances.instances.push_back(MakeInstance(0, 100.0f, 200.0f, 10.0f, 1.25f, 32.0f, 3000.0f));
	w.instances.instances.push_back(MakeInstance(0, -150.0f, 50.0f, 0.0f, 0.75f, 24.0f, 0.0f));
	BuildInstanceBvh(w.instances);

	Check(dfw::ComputeGeometryHash(w) == baseHash, "Adding INST chunk preserves ComputeGeometryHash for .dfl");

	std::vector<uint8_t> bytesWithInst;
	Check(dfw::WriteBytes(w, bytesWithInst, err), "WriteBytes with INST succeeds");
	dfw::World readWithInst;
	warns.clear();
	Check(dfw::ReadBytes(bytesWithInst.data(), bytesWithInst.size(), readWithInst, err, &warns),
		  "ReadBytes with INST succeeds");
	Check(warns.empty(), "No unknown-chunk warnings when reading INST");
	Check(readWithInst.instances.models.size() == 1, "INST model palette round-tripped");
	Check(readWithInst.instances.models[0].path == "model/foliage/fern_a.dfo", "INST model path canonicalized");
	Check(std::fabs(readWithInst.instances.models[0].lodDistances[1] - 1024.0f) < 1e-4f, "INST lodDistances preserved");
	Check(readWithInst.instances.instances.size() == 2, "INST instance list round-tripped");
	Check(std::fabs(readWithInst.instances.instances[0].transform[3] - 100.0f) < 1e-4f, "INST tx preserved");
	Check(std::fabs(readWithInst.instances.instances[0].maxDist - 3000.0f) < 1e-4f, "INST maxDist preserved");
	Check(!readWithInst.instances.bvh.empty() && readWithInst.instances.instanceOrder.size() == 2,
		  "INST BVH round-tripped");

	// Reject out-of-bounds modelIdx
	dfw::World bad = w;
	bad.instances.instances[0].modelIdx = 99;
	std::vector<uint8_t> badBytes;
	Check(!dfw::WriteBytes(bad, badBytes, err), "WriteBytes rejects OOB instance modelIdx");
}

void Test30kCullingLodAndBatching()
{
	using namespace df3::instancing;

	dfw::InstanceData data;
	for (uint32_t m = 0; m < 4; ++m)
	{
		dfw::InstanceModel model;
		model.path = "models/foliage/prop_" + std::to_string(m) + ".dfo";
		model.lodDistances[0] = 500.0f;
		model.lodDistances[1] = 1200.0f;
		model.lodDistances[2] = 2200.0f;
		model.lodDistances[3] = 3500.0f;
		data.models.push_back(model);
	}

	// 30,000 instances spread on a 200 x 150 grid centered around origin:
	// X in [-4000, +4000], Y in [-3000, +3000], Z = 0.
	data.instances.reserve(30000);
	for (uint32_t iy = 0; iy < 150; ++iy)
	{
		for (uint32_t ix = 0; ix < 200; ++ix)
		{
			const float x = -4000.0f + (float)ix * 40.2f;
			const float y = -3000.0f + (float)iy * 40.2f;
			const uint32_t modelIdx = (ix + iy * 3u) & 3u;
			data.instances.push_back(MakeInstance(modelIdx, x, y, 0.0f, 1.0f, 16.0f));
		}
	}
	BuildInstanceBvh(data);

	// Camera at origin looking down +X with 90-deg horizontal/vertical frustum:
	// left:  (x + y) / sqrt2 >= 0
	// right: (x - y) / sqrt2 >= 0
	// near:  x >= 4
	// far:   -x >= -2600 (i.e. x <= 2600)
	const float invSqrt2 = 0.70710678f;
	const FrustumPlane planes[4] = {
		{ { invSqrt2,  invSqrt2, 0.0f }, 0.0f },
		{ { invSqrt2, -invSqrt2, 0.0f }, 0.0f },
		{ { 1.0f,      0.0f,     0.0f }, 4.0f },
		{ { -1.0f,     0.0f,     0.0f }, -2600.0f }
	};

	const uint32_t availLods[4] = { 4, 3, 2, 1 };
	CullView view;
	view.viewOrigin[0] = 0.0f; view.viewOrigin[1] = 0.0f; view.viewOrigin[2] = 0.0f;
	view.planes = planes;
	view.planeCount = 4;
	view.maxViewDist = 2800.0f;
	view.lodBias = 1.0f;
	view.maxGpuInstances = kDefaultMaxGpuInstances;
	view.modelAvailableLods = availLods;
	view.modelAvailableLodsCount = 4;

	CullScratch scratch;
	std::vector<GpuInstanceData> gpu;
	std::vector<InstanceBatch> batches;
	CullStats stats;
	CullAndBatchInstances(data, view, scratch, gpu, batches, &stats);

	Check(stats.totalInstances == 30000u, "30k total instances accounted for");
	Check(stats.bvhNodesCulled > 0u, "BVH culled large chunks of the 30k field");
	Check(stats.visibleInstances > 1000u && stats.visibleInstances < 8000u,
		  "Frustum + distance culling reduced 30k field to expected wedge");
	Check(gpu.size() == stats.visibleInstances, "GPU output matches visible count");

	// Verify exact agreement between BVH pass and linear pass (no false negatives in BVH!)
	dfw::InstanceData linearData = data;
	linearData.bvh.clear();
	linearData.instanceOrder.clear();
	std::vector<GpuInstanceData> gpuLinear;
	std::vector<InstanceBatch> batchesLinear;
	CullStats statsLinear;
	CullAndBatchInstances(linearData, view, scratch, gpuLinear, batchesLinear, &statsLinear);
	Check(stats.visibleInstances == statsLinear.visibleInstances,
		  "BVH cull produces exact same visible count as linear scan");
	Check(batches.size() == batchesLinear.size(),
		  "BVH cull produces exact same batch table size as linear scan");

	// Verify batch contiguity, LOD clamping, and LOD distance invariant per batch
	uint32_t expectedFirst = 0;
	bool sawLod0 = false, sawLod1 = false, sawLod2 = false, sawLod3 = false;
	for (const auto& b : batches)
	{
		Check(b.firstInstance == expectedFirst, "Batch firstInstance is contiguous");
		Check(b.instanceCount > 0u, "Batch is non-empty");
		Check(b.lod < availLods[b.modelIdx], "Batch LOD respects modelAvailableLods");
		if (b.lod == 0) sawLod0 = true;
		if (b.lod == 1) sawLod1 = true;
		if (b.lod == 2) sawLod2 = true;
		if (b.lod == 3) sawLod3 = true;

		for (uint32_t k = 0; k < b.instanceCount; ++k)
		{
			const GpuInstanceData& g = gpu[b.firstInstance + k];
			const float d = std::sqrt(g.row0[3] * g.row0[3] + g.row1[3] * g.row1[3] + g.row2[3] * g.row2[3]);
			// Every surviving instance must satisfy maxViewDist + radius and selected LOD range
			Check(d <= view.maxViewDist + 16.01f, "Surviving instance within maxViewDist");
			if (b.modelIdx == 0)
			{
				if (b.lod == 0) Check(d < 500.01f, "LOD 0 instance within 500u");
				if (b.lod == 1) Check(d >= 499.99f && d < 1200.01f, "LOD 1 instance within [500, 1200)");
				if (b.lod == 2) Check(d >= 1199.99f && d < 2200.01f, "LOD 2 instance within [1200, 2200)");
				if (b.lod == 3) Check(d >= 2199.99f, "LOD 3 instance >= 2200u");
			}
		}
		expectedFirst += b.instanceCount;
	}
	Check(expectedFirst == gpu.size(), "Sum of batch counts equals gpu buffer size");
	Check(sawLod0 && sawLod1 && sawLod2 && sawLod3, "All 4 LOD levels populated across 30k field");

	// Verify maxGpuInstances cap is respected cleanly
	view.maxGpuInstances = 128;
	CullAndBatchInstances(data, view, scratch, gpu, batches, &stats);
	Check(gpu.size() == 128u && stats.capDropped > 0u, "maxGpuInstances cap enforced without overflow");
}

void TestInstanceLightGridPayload()
{
	using namespace df3::instancing;
	Check(sizeof(GpuInstanceData) == 112u, "ENG-45 GpuInstanceData is 112 bytes (7 vec4 std430)");

	dfw::InstanceData data;
	dfw::InstanceModel m;
	m.path = "models/map_objects/yavin/tree09_b.dfo";
	data.models.push_back(m);
	data.instances.push_back(MakeInstance(0, 100.0f, 0.0f, 0.0f, 1.0f, 64.0f));
	data.instances.push_back(MakeInstance(0, 200.0f, 0.0f, 0.0f, 1.0f, 64.0f));

	CullView view;
	view.noCull = true;
	CullScratch scratch;
	std::vector<GpuInstanceData> gpu;
	std::vector<InstanceBatch> batches;

	// Without precomputed lightgrid cache: ambientLight.w == 0.0 (clean fallback to u_entity).
	CullAndBatchInstances(data, view, scratch, gpu, batches);
	Check(gpu.size() == 2u && gpu[0].ambientLight[3] == 0.0f && gpu[1].ambientLight[3] == 0.0f,
		  "ENG-45 unlit fallback leaves ambientLight.w == 0");

	// With precomputed lightgrid cache: each visible instance receives its own radiance & lightDir.
	std::vector<InstanceLight> lights(2);
	lights[0].ambientLight[0] = 0.02f; lights[0].ambientLight[1] = 0.03f; lights[0].ambientLight[2] = 0.05f; lights[0].ambientLight[3] = 1.0f;
	lights[0].directedLight[0] = 0.01f; lights[0].directedLight[1] = 0.01f; lights[0].directedLight[2] = 0.02f;
	lights[0].lightDir[0] = 0.0f; lights[0].lightDir[1] = 0.0f; lights[0].lightDir[2] = 1.0f;
	lights[1].ambientLight[0] = 0.25f; lights[1].ambientLight[1] = 0.28f; lights[1].ambientLight[2] = 0.35f; lights[1].ambientLight[3] = 1.0f;
	lights[1].directedLight[0] = 0.80f; lights[1].directedLight[1] = 0.85f; lights[1].directedLight[2] = 0.95f;
	lights[1].lightDir[0] = 0.35f; lights[1].lightDir[1] = -0.45f; lights[1].lightDir[2] = 0.82f;

	view.instanceLights = lights.data();
	view.instanceLightsCount = static_cast<uint32_t>(lights.size());
	CullAndBatchInstances(data, view, scratch, gpu, batches);
	Check(gpu.size() == 2u, "ENG-45 both lit instances emitted");
	Check(std::fabs(gpu[0].ambientLight[3] - 1.0f) < 1e-5f && std::fabs(gpu[0].directedLight[0] - 0.01f) < 1e-5f,
		  "ENG-45 shadowed tree instance preserves low lightgrid radiance");
	Check(std::fabs(gpu[1].ambientLight[3] - 1.0f) < 1e-5f && std::fabs(gpu[1].directedLight[2] - 0.95f) < 1e-5f &&
		  std::fabs(gpu[1].lightDir[0] - 0.35f) < 1e-5f,
		  "ENG-45 sunlit tree instance preserves HDR lightgrid radiance and direction");
}

} // namespace

int main()
{
	TestDfwInstRoundTripAndCompat();
	Test30kCullingLodAndBatching();
	TestInstanceLightGridPayload();
	if (gFail == 0)
	{
		std::printf("dfw_instancing_test: PASS\n");
		return 0;
	}
	std::fprintf(stderr, "dfw_instancing_test: %d failure(s)\n", gFail);
	return 1;
}
