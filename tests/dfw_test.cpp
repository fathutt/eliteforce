/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/asset/dfl.h"
#include "src/asset/dfw.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <string>
#include <vector>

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

dfw::World MakeSampleWorld()
{
	dfw::World w;
	w.info.sourceHash = 0x123456789ABCDEF0ull;
	w.info.navChecksum = 0xCAFEBABEu;
	w.info.boundsMin[0] = -256.0f;
	w.info.boundsMin[1] = -256.0f;
	w.info.boundsMin[2] = -64.0f;
	w.info.boundsMax[0] = 256.0f;
	w.info.boundsMax[1] = 256.0f;
	w.info.boundsMax[2] = 256.0f;
	w.info.distanceCull = 6000.0f;

	w.materials.push_back({ "textures/yavin/stone", 0x10u, 0x01u });
	w.materials.push_back({ "textures/yavin/door", 0x20u, 0x01u });

	dfw::Model mWorld;
	mWorld.mins[0] = -256.0f;
	mWorld.mins[1] = -256.0f;
	mWorld.mins[2] = -64.0f;
	mWorld.maxs[0] = 256.0f;
	mWorld.maxs[1] = 256.0f;
	mWorld.maxs[2] = 256.0f;
	mWorld.firstCluster = 0;
	mWorld.clusterCount = 1;
	mWorld.firstBrush = 0;
	mWorld.brushCount = 1;
	mWorld.firstColMesh = 0;
	mWorld.colMeshCount = 1;
	mWorld.contents = 1u;
	w.models.push_back(mWorld);

	dfw::Model mDoor;
	mDoor.mins[0] = -16.0f;
	mDoor.mins[1] = -4.0f;
	mDoor.mins[2] = 0.0f;
	mDoor.maxs[0] = 16.0f;
	mDoor.maxs[1] = 4.0f;
	mDoor.maxs[2] = 96.0f;
	mDoor.firstCluster = 1;
	mDoor.clusterCount = 1;
	mDoor.firstBrush = 1;
	mDoor.brushCount = 1;
	mDoor.contents = 1u;
	w.models.push_back(mDoor);

	dfw::Region reg;
	reg.name = "main";
	std::memcpy(reg.mins, mWorld.mins, sizeof(reg.mins));
	std::memcpy(reg.maxs, mWorld.maxs, sizeof(reg.maxs));
	reg.firstCluster = 0;
	reg.clusterCount = 2;
	reg.firstArea = 0;
	reg.areaCount = 2;
	w.regions.push_back(reg);

	w.areas.areaCount = 2;
	w.areas.cells.push_back({ { -256.0f, -256.0f, -64.0f }, { 0.0f, 256.0f, 256.0f }, 0, 0 });
	w.areas.cells.push_back({ { 0.0f, -256.0f, -64.0f }, { 256.0f, 256.0f, 256.0f }, 1, 1 });
	std::vector<dfw::BvhItemBounds> areaItems;
	for (uint32_t i = 0; i < w.areas.cells.size(); ++i)
	{
		dfw::BvhItemBounds b;
		std::memcpy(b.mins, w.areas.cells[i].mins, sizeof(b.mins));
		std::memcpy(b.maxs, w.areas.cells[i].maxs, sizeof(b.maxs));
		b.itemIndex = i;
		areaItems.push_back(b);
	}
	dfw::BuildBvh(areaItems, w.areas.bvh, w.areas.cellOrder, 1);

	w.vis.numClusters = 2;
	w.vis.rowBytes = 1;
	w.vis.bits = { 0x03u, 0x03u };

	// Cluster 0: world quad with UV0, UV1, UV2, color, tangent, and 2 LODs.
	{
		dfw::Cluster c;
		c.regionIdx = 0;
		c.modelIdx = 0;
		c.materialIdx = 0;
		c.attrBits = dfw::kAttrUv1 | dfw::kAttrUv2 | dfw::kAttrColor | dfw::kAttrTangent;
		c.surfaceFlags = 0x10u;
		c.fogNum = 0;
		c.lightmapNum = 0;
		c.mins[0] = -100.0f;
		c.mins[1] = -100.0f;
		c.mins[2] = 0.0f;
		c.maxs[0] = 100.0f;
		c.maxs[1] = 100.0f;
		c.maxs[2] = 0.0f;
		c.positions = { -100, -100, 0, 100, -100, 0, 100, 100, 0, -100, 100, 0 };
		c.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1 };
		c.uv0 = { 0, 0, 4, 0, 4, 4, 0, 4 };
		c.uv1 = { 0.1f, 0.1f, 0.4f, 0.1f, 0.4f, 0.4f, 0.1f, 0.4f };
		c.uv2 = { 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f };
		c.colors = { 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255, 255 };
		c.tangents = { 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1, 1, 0, 0, 1 };
		c.lods.push_back({ 0.0f, { 0, 1, 2, 0, 2, 3 } });
		c.lods.push_back({ 2.5f, { 0, 1, 2 } });
		w.clusters.push_back(std::move(c));
	}
	// Cluster 1: submodel door (UV0 only, no UV2 -> 0 extra bytes).
	{
		dfw::Cluster c;
		c.regionIdx = 0;
		c.modelIdx = 1;
		c.materialIdx = 1;
		c.attrBits = 0;
		c.mins[0] = -16.0f;
		c.mins[1] = -4.0f;
		c.mins[2] = 0.0f;
		c.maxs[0] = 16.0f;
		c.maxs[1] = 4.0f;
		c.maxs[2] = 96.0f;
		c.positions = { -16, 0, 0, 16, 0, 0, 16, 0, 96 };
		c.normals = { 0, 1, 0, 0, 1, 0, 0, 1, 0 };
		c.uv0 = { 0, 0, 1, 0, 1, 1 };
		c.lods.push_back({ 0.0f, { 0, 1, 2 } });
		w.clusters.push_back(std::move(c));
	}

	std::vector<dfw::BvhItemBounds> clstItems;
	dfw::BvhItemBounds cb;
	std::memcpy(cb.mins, w.clusters[0].mins, sizeof(cb.mins));
	std::memcpy(cb.maxs, w.clusters[0].maxs, sizeof(cb.maxs));
	cb.itemIndex = 0;
	clstItems.push_back(cb);
	dfw::BuildBvh(clstItems, w.clusterBvh, w.clusterOrder, 2);

	// Collision: 6 planes for a simple box brush (world floor) + 1 door brush + 1 colMesh.
	w.collision.planes = {
		{ { 1, 0, 0 }, 100.0f },  { { -1, 0, 0 }, 100.0f },
		{ { 0, 1, 0 }, 100.0f },  { { 0, -1, 0 }, 100.0f },
		{ { 0, 0, 1 }, 0.0f },    { { 0, 0, -1 }, 64.0f },
	};
	for (uint32_t i = 0; i < 6; ++i)
		w.collision.brushSides.push_back({ i, 0x10u, 0u });
	w.collision.brushes.push_back({ 0, 6, 1u, { -100, -100, -64 }, { 100, 100, 0 } });
	w.collision.brushes.push_back({ 0, 6, 1u, { -16, -4, 0 }, { 16, 4, 96 } });

	dfw::ColMesh cm;
	cm.mins[0] = -10.0f;
	cm.mins[1] = -10.0f;
	cm.mins[2] = 0.0f;
	cm.maxs[0] = 10.0f;
	cm.maxs[1] = 10.0f;
	cm.maxs[2] = 10.0f;
	cm.contentFlags = 1u;
	cm.surfaceFlags = 0x10u;
	cm.materialIdx = 0u;
	cm.vertices = { -10, -10, 0, 10, -10, 0, 0, 10, 10 };
	cm.indices = { 0, 1, 2 };
	std::vector<dfw::BvhItemBounds> triItems = { { { -10, -10, 0 }, { 10, 10, 10 }, 0 } };
	dfw::BuildBvh(triItems, cm.triBvh, cm.triOrder, 2);
	w.collision.meshes.push_back(std::move(cm));

	dfw::BuildBvh({ { { -100, -100, -64 }, { 100, 100, 0 }, 0 } }, w.collision.brushBvh, w.collision.brushOrder, 2);
	dfw::BuildBvh({ { { -10, -10, 0 }, { 10, 10, 10 }, 0 } }, w.collision.meshBvh, w.collision.meshOrder, 2);

	w.hasSky = true;
	w.sky.skyMaterial = "skies/yavin";
	w.sky.cubemap = "sky/yavin_day";
	w.sky.sunDir[0] = 0.4f;
	w.sky.sunDir[1] = 0.3f;
	w.sky.sunDir[2] = 0.86f;
	w.sky.horizonLayers.push_back({ "horizon/yavin_trees_near", "", 400.0f, -10.0f, 0.15f, 1.0f });

	w.globalFog = -1;
	w.fogs.push_back({ "fogs/river", { -50, -50, -32 }, { 50, 50, 0 }, true, { 0, 0, 1, 0 }, { 0.1f, 0.2f, 0.15f }, 512.0f });

	w.entities = "{\n\"classname\" \"worldspawn\"\n\"message\" \"Test\"\n}\n";
	w.flares.push_back({ 0u, { 0, 0, 64 }, { 0, 0, -1 }, { 1, 0.9f, 0.8f }, -1 });

	dfw::Light sun;
	sun.name = "yavin_sun";
	sun.type = dfw::LightType::Directional;
	sun.direction[0] = -0.4f;
	sun.direction[1] = -0.3f;
	sun.direction[2] = -0.866f;
	sun.color[0] = 1.0f;
	sun.color[1] = 0.94f;
	sun.color[2] = 0.82f;
	sun.intensity = 3.2f;
	w.lights.push_back(sun);

	w.unknown.push_back({ dfw::FourCC('T', 'S', 'T', 'X'), { 0xDE, 0xAD, 0xBE, 0xEF, 0x42 } });

	w.info.geometryHash = dfw::ComputeGeometryHash(w);
	return w;
}

void TestDfwRoundTripAndUnknownPreservation()
{
	dfw::World src = MakeSampleWorld();
	std::vector<uint8_t> bytes;
	std::string err;
	Check(dfw::WriteBytes(src, bytes, err), "DFW WriteBytes succeeds");
	Check(bytes.size() > 64, "DFW bytes non-trivial");

	dfw::World dst;
	std::vector<std::string> warnings;
	Check(dfw::ReadBytes(bytes.data(), bytes.size(), dst, err, &warnings), "DFW ReadBytes succeeds");
	Check(warnings.size() == 1 && warnings[0].find("TSTX") != std::string::npos,
		  "DFW emits warning for unknown chunk TSTX");
	Check(dst.unknown.size() == 1 && dst.unknown[0].bytes.size() == 5 && dst.unknown[0].bytes[4] == 0x42,
		  "DFW preserves unknown chunk payload verbatim");
	Check(dst.info.geometryHash == src.info.geometryHash, "DFW geometryHash round-trip");
	Check(dst.info.navChecksum == 0xCAFEBABEu, "DFW navChecksum round-trip");
	Check(dst.materials.size() == 2 && dst.materials[0].name == "textures/yavin/stone", "DFW MATS round-trip");
	Check(dst.models.size() == 2 && dst.models[1].clusterCount == 1, "DFW MODL round-trip");
	Check(dst.regions.size() == 1 && dst.regions[0].name == "main", "DFW REGN round-trip");
	Check(dst.areas.areaCount == 2 && dst.areas.cells.size() == 2 && !dst.areas.bvh.empty(), "DFW AREA round-trip");
	Check(dst.vis.numClusters == 2 && dst.vis.bits[0] == 0x03u, "DFW VIS_ round-trip");
	Check(dst.clusters.size() == 2, "DFW cluster count round-trip");
	Check((dst.clusters[0].attrBits & dfw::kAttrUv2) != 0 && dst.clusters[0].uv2.size() == 8 &&
			  std::fabs(dst.clusters[0].uv2[2] - 1.0f) < 1e-6f,
		  "DFW UV2 (FMT-06) round-trip");
	Check((dst.clusters[1].attrBits & dfw::kAttrUv2) == 0 && dst.clusters[1].uv2.empty(),
		  "DFW omits UV2 bytes when bit is unset");
	Check(dst.clusters[0].lods.size() == 2 && dst.clusters[0].lods[1].indices.size() == 3, "DFW LODs round-trip");
	Check(dst.collision.brushes.size() == 2 && dst.collision.meshes.size() == 1, "DFW COLL round-trip");
	Check(dst.hasSky && dst.sky.horizonLayers.size() == 1 &&
			  dst.sky.horizonLayers[0].texture == "horizon/yavin_trees_near",
		  "DFW SKY_ + SKY-10 horizon layer round-trip");
	Check(dst.fogs.size() == 1 && dst.fogs[0].hasSurface, "DFW FOGS round-trip");
	Check(dst.entities == src.entities, "DFW ENTS round-trip");
	Check(dst.flares.size() == 1, "DFW FLAR round-trip");
	Check(dst.lights.size() == 1 && dst.lights[0].name == "yavin_sun" &&
			  dst.lights[0].type == dfw::LightType::Directional &&
			  std::fabs(dst.lights[0].intensity - 3.2f) < 1e-5f,
		  "DFW LITS round-trip");

	// Re-write and confirm byte-identical round-trip (including unknown chunk!).
	std::vector<uint8_t> bytes2;
	Check(dfw::WriteBytes(dst, bytes2, err), "DFW second WriteBytes succeeds");
	Check(bytes == bytes2, "DFW write->read->write is byte-identical");
}

void TestDfwRefusals()
{
	dfw::World src = MakeSampleWorld();
	std::vector<uint8_t> base;
	std::string err;
	Check(dfw::WriteBytes(src, base, err), "DFW refusal fixture writes");

	auto expectFail = [&](const std::vector<uint8_t>& mutated, const char* label) {
		dfw::World w;
		std::string e;
		const bool ok = dfw::ReadBytes(mutated.data(), mutated.size(), w, e);
		Check(!ok && !e.empty(), label);
	};

	// 1. Bad magic
	{
		auto b = base;
		b[0] = 'X';
		expectFail(b, "DFW refuses bad magic");
	}
	// 2. Wrong profile ("DF2\x01")
	{
		auto b = base;
		b[14] = '2';
		expectFail(b, "DFW refuses wrong profile DF2");
	}
	// 3. Wrong profile revision ("DF3\x02")
	{
		auto b = base;
		b[15] = 2;
		expectFail(b, "DFW refuses wrong profile rev");
	}
	// 4. Unsupported major version (2)
	{
		auto b = base;
		b[4] = 2;
		b[5] = 0;
		expectFail(b, "DFW refuses unsupported major version 2");
	}
	// 5. Truncated header
	{
		std::vector<uint8_t> b(base.begin(), base.begin() + 10);
		expectFail(b, "DFW refuses truncated header");
	}
	// 6. Truncated payload
	{
		std::vector<uint8_t> b(base.begin(), base.begin() + base.size() / 2);
		expectFail(b, "DFW refuses truncated payload");
	}
	// 7. Unaligned chunk offset
	{
		auto b = base;
		// First chunk offset sits at bytes 20..23
		b[20] |= 1u;
		expectFail(b, "DFW refuses unaligned chunk offset");
	}
	// 8. Overlapping chunks (point chunk 1 to chunk 0's offset)
	{
		auto b = base;
		std::memcpy(&b[16 + 12 + 4], &b[16 + 4], 4);
		expectFail(b, "DFW refuses overlapping chunks");
	}
	// 9. Unknown attrBits on write
	{
		dfw::World bad = src;
		bad.clusters[0].attrBits |= (1u << 20);
		std::vector<uint8_t> out;
		std::string e;
		Check(!dfw::WriteBytes(bad, out, e), "DFW WriteBytes refuses unknown attrBits");
	}
	// 10. Out-of-bounds vertex index on write
	{
		dfw::World bad = src;
		bad.clusters[0].lods[0].indices[0] = 9999;
		std::vector<uint8_t> out;
		std::string e;
		Check(!dfw::WriteBytes(bad, out, e), "DFW WriteBytes refuses OOB vertex index");
	}
	// 11. Geometry hash sensitivity
	{
		dfw::World mod = src;
		mod.clusters[0].uv2[0] += 0.05f;
		Check(dfw::ComputeGeometryHash(mod) != src.info.geometryHash,
			  "DFW geometry hash changes when UV2 changes");
	}
}

void TestBvhExactness()
{
	std::vector<dfw::BvhItemBounds> items;
	for (uint32_t i = 0; i < 64; ++i)
	{
		const float x = (float)((i % 8) * 32);
		const float y = (float)(((i / 8) % 8) * 32);
		items.push_back({ { x, y, 0.0f }, { x + 20.0f, y + 20.0f, 16.0f }, i });
	}
	std::vector<dfw::BvhNode> nodes;
	std::vector<uint32_t> order;
	dfw::BuildBvh(items, nodes, order, 2);
	Check(!nodes.empty() && order.size() == items.size(), "BVH builds all 64 items");

	const float qMin[3] = { 40.0f, 40.0f, -5.0f };
	const float qMax[3] = { 110.0f, 110.0f, 20.0f };
	std::vector<uint32_t> hits;
	dfw::QueryBvhBox(nodes, order, qMin, qMax, hits);
	std::set<uint32_t> hitSet(hits.begin(), hits.end());

	std::set<uint32_t> brute;
	for (const auto& it : items)
	{
		if (it.mins[0] <= qMax[0] && it.maxs[0] >= qMin[0] && it.mins[1] <= qMax[1] && it.maxs[1] >= qMin[1] &&
			it.mins[2] <= qMax[2] && it.maxs[2] >= qMin[2])
		{
			brute.insert(it.itemIndex);
		}
	}
	for (uint32_t id : brute)
		Check(hitSet.count(id) == 1, "BVH query returns every overlapping item");
}

void TestDflAndHalf()
{
	// Float16 round-trip sanity
	const float testVals[] = { 0.0f, 0.5f, 1.0f, 2.75f, 12.5f, 100.0f, 1024.0f };
	for (float v : testVals)
	{
		const float rt = dfl::HalfToFloat(dfl::FloatToHalf(v));
		Check(std::fabs(rt - v) <= v * 0.002f + 1e-4f, "DFL FloatToHalf/HalfToFloat precision");
	}

	dfl::LightFile lf;
	lf.bakerVersion = 1;
	lf.geometryHash = 0xAABBCCDDEEFF0011ull;
	lf.lightmapFormat = dfl::LightmapFormat::Rgba16fLinear;
	lf.hasDeluxe = true;

	dfl::LightmapPage page;
	page.width = 4;
	page.height = 4;
	page.pixels.assign(4 * 4 * 8, 0x3Cu);
	page.deluxe.assign(4 * 4 * 8, 0x7Fu);
	lf.pages.push_back(std::move(page));

	lf.hasGrid = true;
	lf.grid.origin[0] = -128.0f;
	lf.grid.cellSize[0] = 64.0f;
	lf.grid.cellSize[1] = 64.0f;
	lf.grid.cellSize[2] = 128.0f;
	lf.grid.bounds[0] = 2;
	lf.grid.bounds[1] = 2;
	lf.grid.bounds[2] = 1;
	lf.grid.format = dfl::LightGridFormat::F16Hdr;
	lf.grid.indices = { 0, 1, 1, 0 };

	dfl::LightGridCell c0, c1;
	c0.styles[0] = 0;
	c0.ambient[0][0] = 1.5f;
	c0.ambient[0][1] = 2.0f;
	c0.ambient[0][2] = 0.5f;
	c0.direct[0][0] = 8.0f;
	c0.latLong[0] = 64;
	c0.latLong[1] = 128;
	c1.styles[0] = 0;
	c1.styles[1] = 3;
	c1.ambient[1][2] = 4.0f;
	lf.grid.palette = { c0, c1 };

	std::vector<uint8_t> bytes;
	std::string err;
	Check(dfl::WriteBytes(lf, bytes, err), "DFL WriteBytes succeeds");

	// Valid read with matching hash
	dfl::LightFile out;
	Check(dfl::ReadBytes(bytes.data(), bytes.size(), lf.geometryHash, out, err), "DFL ReadBytes succeeds");
	Check(out.bakerVersion == 1 && out.hasDeluxe && out.pages.size() == 1 && out.pages[0].deluxe.size() == 128,
		  "DFL LMAP+deluxe round-trip");
	Check(out.hasGrid && out.grid.palette.size() == 2 && std::fabs(out.grid.palette[0].direct[0][0] - 8.0f) < 0.02f,
		  "DFL F16_HDR 4-style lightgrid round-trip");

	// Stale geometry hash must be refused loudly!
	dfl::LightFile stale;
	Check(!dfl::ReadBytes(bytes.data(), bytes.size(), lf.geometryHash ^ 1ull, stale, err) &&
			  err.find("hash") != std::string::npos,
		  "DFL refuses stale geometry hash");

	// Bad profile
	auto badProf = bytes;
	badProf[14] = '1';
	Check(!dfl::ReadBytes(badProf.data(), badProf.size(), 0, stale, err), "DFL refuses wrong profile");
}

void TestFogVolumeDirectParams()
{
	// VOL-28: native FogVolume with depthForOpaque > 0 overrides legacy shader fallback
	dfw::FogVolume nativeFog;
	nativeFog.color[0] = 0.45f;
	nativeFog.color[1] = 0.58f;
	nativeFog.color[2] = 0.72f;
	nativeFog.depthForOpaque = 2400.0f;
	const float legacyCol[3] = { 0.10f, 0.20f, 0.30f };
	float outCol[3] = { 0.0f, 0.0f, 0.0f };
	float outDepth = 0.0f;

	const bool usedNative = dfw::ResolveFogVolumeParams(nativeFog, legacyCol, 512.0f, outCol, outDepth);
	Check(usedNative, "VOL-28 native FogVolume reports direct resolution");
	Check(std::fabs(outCol[0] - 0.45f) < 1e-5f &&
			  std::fabs(outCol[1] - 0.58f) < 1e-5f &&
			  std::fabs(outCol[2] - 0.72f) < 1e-5f,
		  "VOL-28 direct FogVolume uses native RGB color");
	Check(std::fabs(outDepth - 2400.0f) < 1e-3f,
		  "VOL-28 direct FogVolume uses native depthForOpaque");

	// Legacy DFW FogVolume with depthForOpaque <= 0 falls back cleanly to shader fogParms
	dfw::FogVolume legacyFog;
	legacyFog.material = "textures/legacy/fog";
	legacyFog.depthForOpaque = 0.0f;
	const bool usedNativeLegacy = dfw::ResolveFogVolumeParams(legacyFog, legacyCol, 512.0f, outCol, outDepth);
	Check(!usedNativeLegacy, "VOL-28 zero-depth FogVolume falls back to shader fogParms");
	Check(std::fabs(outCol[0] - 0.10f) < 1e-5f && std::fabs(outDepth - 512.0f) < 1e-3f,
		  "VOL-28 fallback copies shader color and depth");
}

void TestIblProbesRoundTrip()
{
	dfw::World src = MakeSampleWorld();
	src.unknown.clear();
	dfw::IblProbe p0;
	p0.name = "office";
	p0.origin[0] = 742.0f; p0.origin[1] = 30.0f; p0.origin[2] = 96.0f;
	p0.radius = 420.0f;
	dfw::IblProbe p1;
	p1.name = "balcony";
	p1.origin[0] = 1120.0f; p1.origin[1] = 30.0f; p1.origin[2] = 110.0f;
	p1.radius = 520.0f;
	src.probes = { p0, p1 };

	std::vector<uint8_t> bytes;
	std::string err;
	Check(dfw::WriteBytes(src, bytes, err), "IBL-02 WriteBytes with IBLP chunk");
	dfw::World dst;
	std::vector<std::string> warnings;
	Check(dfw::ReadBytes(bytes.data(), bytes.size(), dst, err, &warnings), "IBL-02 ReadBytes with IBLP chunk");
	Check(warnings.empty(), "IBL-02 IBLP chunk produces no unknown-chunk warnings");
	Check(dst.probes.size() == 2, "IBL-02 round-tripped 2 probes");
	if (dst.probes.size() == 2)
	{
		Check(dst.probes[0].name == "office" && std::fabs(dst.probes[0].origin[0] - 742.0f) < 1e-3f &&
				  std::fabs(dst.probes[0].radius - 420.0f) < 1e-3f,
			  "IBL-02 probe 0 matches");
		Check(dst.probes[1].name == "balcony" && std::fabs(dst.probes[1].origin[0] - 1120.0f) < 1e-3f &&
				  std::fabs(dst.probes[1].radius - 520.0f) < 1e-3f,
			  "IBL-02 probe 1 matches");
	}
}

} // namespace

int main()
{
	TestDfwRoundTripAndUnknownPreservation();
	TestDfwRefusals();
	TestBvhExactness();
	TestDflAndHalf();
	TestFogVolumeDirectParams();
	TestIblProbesRoundTrip();

	if (gFailures != 0)
	{
		std::fprintf(stderr, "dfw_test: %d failure(s)\n", gFailures);
		return 1;
	}
	std::printf("dfw_test: PASS\n");
	return 0;
}
