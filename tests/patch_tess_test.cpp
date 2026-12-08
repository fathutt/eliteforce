/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/glb_io.h"
#include "tools/convert/level_compile.h"
#include "tools/convert/level_src.h"
#include "tools/convert/mesh_opt.h"
#include "tools/migrate/patch_tess.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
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

df3convert::PatchInput MakeArchPatch(float xOffset)
{
	df3convert::PatchInput p;
	p.width = 3;
	p.height = 3;
	p.regionIdx = 0;
	p.modelIdx = 0;
	p.materialIdx = 0;
	p.attrBits = dfw::kAttrUv1 | dfw::kAttrUv2 | dfw::kAttrColor;
	p.contentFlags = 1u; // solid
	p.lightmapNum = 0;
	p.ctrl.resize(9);

	// 3x3 curved quadratic Bezier dome (128x128 units, arch height 48 units).
	const float xs[3] = { xOffset, xOffset + 64.0f, xOffset + 128.0f };
	const float ys[3] = { 0.0f, 64.0f, 128.0f };
	for (uint32_t y = 0; y < 3; ++y)
	{
		for (uint32_t x = 0; x < 3; ++x)
		{
			auto& v = p.ctrl[y * 3 + x];
			v.pos[0] = xs[x];
			v.pos[1] = ys[y];
			v.pos[2] = (x == 1 ? 48.0f : 0.0f) + (y == 1 ? 32.0f : 0.0f);
			v.uv0[0] = (float)x;
			v.uv0[1] = (float)y;
			v.uv1[0] = 0.1f + 0.3f * (float)x;
			v.uv1[1] = 0.1f + 0.3f * (float)y;
			v.uv2[0] = 0.5f * (float)x;
			v.uv2[1] = 0.5f * (float)y;
		}
	}
	return p;
}

void TestPatchTessellationAndSeamWeld()
{
	// Two adjacent arch patches meeting along x = 128 with a tiny 0.05-unit perturbation
	// on one side to prove offline boundary seam stitching welds them cleanly.
	std::vector<df3convert::PatchInput> patches = { MakeArchPatch(0.0f), MakeArchPatch(128.0f) };
	patches[1].ctrl[0].pos[0] += 0.05f;
	patches[1].ctrl[3].pos[0] -= 0.04f;
	patches[1].ctrl[6].pos[0] += 0.03f;

	df3convert::TessOptions opt;
	opt.mode = df3convert::PatchMode::Compat;
	opt.subdivisions = 4.0f;
	opt.weldSeams = true;

	std::vector<df3convert::TessMesh> meshes;
	std::string err;
	Check(df3convert::TessellatePatches(patches, opt, meshes, err), "Compat patch tessellation succeeds");
	Check(meshes.size() == 2, "Produces 2 tessellated meshes");
	Check(meshes[0].indices.size() >= 24, "Curved patch subdivided into > 8 triangles");

	// Adaptive mode should subdivide at least as finely as Compat.
	opt.mode = df3convert::PatchMode::Adaptive;
	std::vector<df3convert::TessMesh> adaptMeshes;
	Check(df3convert::TessellatePatches(patches, opt, adaptMeshes, err), "Adaptive patch tessellation succeeds");
	Check(adaptMeshes[0].indices.size() >= meshes[0].indices.size(),
		  "Adaptive patch tessellation is at least as detailed as Compat");

	// Verify seam along x ~ 128 is welded (max distance between matching boundary verts == 0).
	float maxSeamGap = 0.0f;
	const auto& m0 = meshes[0];
	const auto& m1 = meshes[1];
	const size_t vc0 = m0.positions.size() / 3;
	const size_t vc1 = m1.positions.size() / 3;
	for (size_t i = 0; i < vc0; ++i)
	{
		if (std::fabs(m0.positions[i * 3 + 0] - 128.0f) > 0.25f)
			continue;
		float best = 1e9f;
		for (size_t j = 0; j < vc1; ++j)
		{
			const float dx = m0.positions[i * 3 + 0] - m1.positions[j * 3 + 0];
			const float dy = m0.positions[i * 3 + 1] - m1.positions[j * 3 + 1];
			const float dz = m0.positions[i * 3 + 2] - m1.positions[j * 3 + 2];
			best = std::min(best, std::sqrt(dx * dx + dy * dy + dz * dz));
		}
		maxSeamGap = std::max(maxSeamGap, best);
	}
	Check(maxSeamGap < 1e-4f, "Adjacent patch seam welded offline with zero gap");
}

void TestMeshOptimizerLodsAndTangents()
{
	// Tessellate a curved patch and optimize with 3 LOD levels.
	std::vector<df3convert::PatchInput> patches = { MakeArchPatch(0.0f) };
	df3convert::TessOptions opt;
	opt.mode = df3convert::PatchMode::Adaptive;
	opt.subdivisions = 1.0f;
	opt.lodLevels = 3;

	std::vector<df3convert::TessMesh> meshes;
	std::string err;
	Check(df3convert::TessellatePatches(patches, opt, meshes, err), "High-detail patch tessellates");

	dfw::Cluster c;
	c.attrBits = dfw::kAttrUv1 | dfw::kAttrUv2 | dfw::kAttrColor;
	c.positions = meshes[0].positions;
	c.normals = meshes[0].normals;
	c.uv0 = meshes[0].uv0;
	c.uv1 = meshes[0].uv1;
	c.uv2 = meshes[0].uv2;
	c.colors = meshes[0].colors;
	c.lods.push_back({ 0.0f, meshes[0].indices });

	df3convert::OptimizeCluster(c, 3, true);
	Check((c.attrBits & dfw::kAttrTangent) != 0 && c.tangents.size() == (size_t)c.VertexCount() * 4,
		  "MikkTSpace tangents generated");
	Check(c.lods.size() >= 2 && c.lods[1].indices.size() < c.lods[0].indices.size(),
		  "meshopt_simplify produces coarser discrete LOD");

	// Verify all tangents are unit length and finite.
	bool allUnit = true;
	for (uint32_t i = 0; i < c.VertexCount(); ++i)
	{
		const float* t = &c.tangents[(size_t)i * 4];
		const float len = std::sqrt(t[0] * t[0] + t[1] * t[1] + t[2] * t[2]);
		if (!std::isfinite(len) || std::fabs(len - 1.0f) > 0.02f || (t[3] != 1.0f && t[3] != -1.0f))
			allUnit = false;
	}
	Check(allUnit, "All generated MikkTSpace tangents are finite unit vectors");
}

void TestGlbAndLevelCompileRoundTrip(const std::string& tmpDir)
{
	df3convert::LevelSource src;
	src.info.distanceCull = 4096.0f;
	src.materials.push_back({ "textures/yavin/floor", 0x10u, 1u });
	src.models.push_back({ { -128, -128, -16 }, { 128, 128, 128 }, 0, 1, 1u });
	src.areaCount = 1;
	src.areaCells.push_back({ { -128, -128, -16 }, { 128, 128, 128 }, 0, 0 });
	src.vis.numClusters = 1;
	src.vis.rowBytes = 1;
	src.vis.bits = { 1u };
	src.entities = "{\n\"classname\" \"worldspawn\"\n}\n";

	// Planar floor mesh in scene.glb carrying UV0, UV1, AND UV2 (FMT-06!).
	df3convert::SceneMesh floor;
	floor.name = "floor_0";
	floor.material = "textures/yavin/floor";
	floor.attrBits = dfw::kAttrUv1 | dfw::kAttrUv2 | dfw::kAttrColor;
	floor.lightmapNum = 0;
	floor.positions = { -128, -128, 0, 128, -128, 0, 128, 128, 0, -128, 128, 0 };
	floor.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1 };
	floor.uv0 = { 0, 0, 8, 0, 8, 8, 0, 8 };
	floor.uv1 = { 0.05f, 0.05f, 0.45f, 0.05f, 0.45f, 0.45f, 0.05f, 0.45f };
	floor.uv2 = { 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f };
	floor.colors.assign(16, 255);
	floor.indices = { 0, 1, 2, 0, 2, 3 };
	src.meshes.push_back(std::move(floor));

	// Second Blender-style mesh WITHOUT UV1 or df3_lm (tests auto UV1 packing!).
	df3convert::SceneMesh wall;
	wall.name = "blender_wall";
	wall.material = "textures/yavin/floor";
	wall.attrBits = 0;
	wall.lightmapNum = dfw::kLightmapNone;
	wall.positions = { -64, 128, 0, 64, 128, 0, 64, 128, 96, -64, 128, 96 };
	wall.normals = { 0, -1, 0, 0, -1, 0, 0, -1, 0, 0, -1, 0 };
	wall.uv0 = { 0, 0, 2, 0, 2, 2, 0, 2 };
	wall.indices = { 0, 1, 2, 0, 2, 3 };
	src.meshes.push_back(std::move(wall));

	// Blender KHR_lights_punctual sun + point light in scene.glb!
	dfw::Light sun;
	sun.name = "Sun";
	sun.type = dfw::LightType::Directional;
	sun.direction[0] = -0.3f;
	sun.direction[1] = -0.4f;
	sun.direction[2] = -0.8660254f;
	sun.color[0] = 1.0f;
	sun.color[1] = 0.94f;
	sun.color[2] = 0.80f;
	sun.intensity = 3.5f;
	src.lights.push_back(sun);

	dfw::Light lamp;
	lamp.name = "Torch";
	lamp.type = dfw::LightType::Point;
	lamp.position[0] = 32.0f;
	lamp.position[1] = -16.0f;
	lamp.position[2] = 64.0f;
	lamp.color[0] = 1.0f;
	lamp.color[1] = 0.6f;
	lamp.color[2] = 0.2f;
	lamp.intensity = 250.0f;
	lamp.range = 256.0f;
	src.lights.push_back(lamp);

	// Add a collision box brush.
	src.planes = {
		{ { 1, 0, 0 }, 128.0f },  { { -1, 0, 0 }, 128.0f },
		{ { 0, 1, 0 }, 128.0f },  { { 0, -1, 0 }, 128.0f },
		{ { 0, 0, 1 }, 0.0f },    { { 0, 0, -1 }, 16.0f },
	};
	for (uint32_t i = 0; i < 6; ++i)
		src.brushSides.push_back({ i, 0x10u, 0u });
	src.brushes.push_back({ 0, 6, 1u, { -128, -128, -16 }, { 128, 128, 0 } });

	std::string err;
	Check(df3convert::WriteLevelSourceDir(tmpDir, src, err), "WriteLevelSourceDir writes scene.glb + .src files");

	df3convert::LevelSource reloaded;
	uint64_t srcHash = 0;
	Check(df3convert::ReadLevelSourceDir(tmpDir, reloaded, err, &srcHash), "ReadLevelSourceDir reloads scene.glb + .src");
	Check(srcHash != 0, "Source hash is non-zero");
	Check(reloaded.meshes.size() == 2 && (reloaded.meshes[0].attrBits & dfw::kAttrUv2) != 0,
		  "scene.glb preserves TEXCOORD_2 (UV2, FMT-06)");
	Check(std::fabs(reloaded.meshes[0].positions[0] - (-128.0f)) < 1e-2f,
		  "scene.glb metres <-> DF3 units coordinate round-trip");
	Check(reloaded.lights.size() == 2 && reloaded.lights[0].type == dfw::LightType::Directional &&
			  std::fabs(reloaded.lights[0].direction[2] - (-0.8660254f)) < 1e-3f &&
			  reloaded.lights[1].type == dfw::LightType::Point &&
			  std::fabs(reloaded.lights[1].position[0] - 32.0f) < 1e-2f &&
			  std::fabs(reloaded.lights[1].range - 256.0f) < 1e-1f,
		  "scene.glb KHR_lights_punctual round-trip preserves sun & point light");

	df3convert::CompileOptions opt;
	opt.lodLevels = 2;
	dfw::World world;
	df3convert::CompileStats stats;
	Check(df3convert::CompileLevel(reloaded, srcHash, opt, world, &stats, err), "CompileLevel succeeds");
	Check(stats.outputClusters == 2, "Explicit lm=0 mesh + auto-packed lm=1 mesh produce 2 clusters");
	Check(stats.autoPackedPages >= 1, "Unmapped Blender mesh auto-packed onto a lightmap page");
	const dfw::Cluster* floorCl = nullptr;
	const dfw::Cluster* wallCl = nullptr;
	for (const auto& c : world.clusters)
	{
		if (c.lightmapNum == 0)
			floorCl = &c;
		else if (c.lightmapNum >= 1)
			wallCl = &c;
	}
	Check(wallCl != nullptr && (wallCl->attrBits & dfw::kAttrUv1) != 0 && !wallCl->uv1.empty(),
		  "Auto-packed cluster carries valid UV1 and page index");
	Check(world.lights.size() == 2 && std::fabs(world.sky.sunDir[2] - 0.8660254f) < 1e-3f,
		  "Compiled .dfw carries KHR lights and syncs sky sunDir");
	Check(stats.outputColBrushes == 1, "Collision chunk carries brush hull");
	Check(floorCl != nullptr && (floorCl->attrBits & dfw::kAttrUv2) != 0 && !floorCl->uv2.empty(),
		  "Compiled .dfw cluster carries UV2");
	Check(!world.clusterBvh.empty() && !world.collision.brushBvh.empty(),
		  "Compiled .dfw builds spatial BVHs");

	// Write & read back .dfw file.
	const std::string dfwPath = tmpDir + "/out.dfw";
	Check(dfw::WriteFile(dfwPath, world, err), "Compiled world writes to .dfw");
	dfw::World loadedWorld;
	Check(dfw::ReadFile(dfwPath, loadedWorld, err), "Compiled .dfw reads back cleanly");
	Check(loadedWorld.info.geometryHash == world.info.geometryHash, "Compiled .dfw geometryHash verified");
}

} // namespace

int main(int argc, char** argv)
{
	const std::string tmpDir = (argc > 1 && argv[1][0]) ? std::string(argv[1]) : "/tmp/df3_patch_tess_test";
	std::error_code ec;
	std::filesystem::remove_all(tmpDir, ec);

	TestPatchTessellationAndSeamWeld();
	TestMeshOptimizerLodsAndTangents();
	TestGlbAndLevelCompileRoundTrip(tmpDir);

	std::filesystem::remove_all(tmpDir, ec);

	if (gFailures != 0)
	{
		std::fprintf(stderr, "patch_tess_test: %d failure(s)\n", gFailures);
		return 1;
	}
	std::printf("patch_tess_test: PASS\n");
	return 0;
}
