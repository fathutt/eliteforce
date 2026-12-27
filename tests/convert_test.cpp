/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/asset/dfw.h"
#include "src/asset/normal_weld.h"
#include "tools/convert/glb_io.h"
#include "tools/convert/level_compile.h"
#include "tools/convert/level_src.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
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

float Dot3(const float* a, const float* b)
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

df3convert::SceneMesh MakeQuadMesh(const std::string& name,
								   const std::string& mat,
								   const float p0[3],
								   const float p1[3],
								   const float p2[3],
								   const float p3[3],
								   const float n[3],
								   uint32_t modelIdx = 0)
{
	df3convert::SceneMesh m;
	m.name = name;
	m.material = mat;
	m.modelIdx = modelIdx;
	const float* pts[4] = { p0, p1, p2, p3 };
	const float uvs[4][2] = { { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 1.0f, 1.0f }, { 0.0f, 1.0f } };
	for (int i = 0; i < 4; ++i)
	{
		m.positions.insert(m.positions.end(), { pts[i][0], pts[i][1], pts[i][2] });
		m.normals.insert(m.normals.end(), { n[0], n[1], n[2] });
		m.uv0.insert(m.uv0.end(), { uvs[i][0], uvs[i][1] });
	}
	m.indices = { 0, 1, 2, 0, 2, 3 };
	return m;
}

void TestNormalWeldSpatialAndAngles()
{
	// Invalid angles refused loudly.
	float p0[3] = { 0, 0, 0 };
	float n0[3] = { 0, 0, 1 };
	df3asset::WeldVertex one{ p0, n0 };
	Check(df3asset::WeldVertexNormals(&one, 1, 0.0f, 0.01f) == -1, "weld rejects 0 deg");
	Check(df3asset::WeldVertexNormals(&one, 1, -10.0f, 0.01f) == -1, "weld rejects negative deg");
	Check(df3asset::WeldVertexNormals(&one, 1, 180.0f, 0.01f) == -1, "weld rejects 180 deg");

	// Pair separated by 0.005u (within eps=0.01u) with 30 deg normal angle -> must weld at 45 deg.
	// Third vertex at same point with 90 deg normal -> must stay sharp at 45 deg.
	// Fourth vertex 0.05u away (> eps) with 30 deg normal -> must NOT weld.
	const float rad30 = 30.0f * 3.14159265358979323846f / 180.0f;
	float pos[4][3] = {
		{ 10.0f, 20.0f, 30.0f },
		{ 10.005f, 20.0f, 30.0f },
		{ 10.0f, 20.003f, 30.0f },
		{ 10.05f, 20.0f, 30.0f },
	};
	float nrm[4][3] = {
		{ 0.0f, 0.0f, 1.0f },
		{ std::sin(rad30), 0.0f, std::cos(rad30) },
		{ 1.0f, 0.0f, 0.0f },
		{ std::sin(rad30), 0.0f, std::cos(rad30) },
	};
	df3asset::WeldVertex verts[4] = {
		{ pos[0], nrm[0] },
		{ pos[1], nrm[1] },
		{ pos[2], nrm[2] },
		{ pos[3], nrm[3] },
	};

	const int changed = df3asset::WeldVertexNormals(verts, 4, 45.0f, 0.01f);
	Check(changed == 2, "spatial weld changes exactly the 30-deg pair within epsilon");
	Check(Dot3(nrm[0], nrm[1]) > 0.9999f, "30-deg pair within epsilon welded to same normal");
	Check(std::fabs(nrm[2][0] - 1.0f) < 1e-5f && std::fabs(nrm[2][2]) < 1e-5f,
		  "90-deg corner preserved sharp at 45-deg threshold");
	Check(std::fabs(nrm[3][0] - std::sin(rad30)) < 1e-5f && std::fabs(nrm[3][2] - std::cos(rad30)) < 1e-5f,
		  "vertex outside epsilon untouched");

	// Order independence: reverse order produces identical normals.
	float nrmRev[4][3] = {
		{ std::sin(rad30), 0.0f, std::cos(rad30) },
		{ 1.0f, 0.0f, 0.0f },
		{ std::sin(rad30), 0.0f, std::cos(rad30) },
		{ 0.0f, 0.0f, 1.0f },
	};
	df3asset::WeldVertex rev[4] = {
		{ pos[3], nrmRev[0] },
		{ pos[2], nrmRev[1] },
		{ pos[1], nrmRev[2] },
		{ pos[0], nrmRev[3] },
	};
	Check(df3asset::WeldVertexNormals(rev, 4, 45.0f, 0.01f) == 2, "reverse order changes 2");
	Check(Dot3(nrmRev[3], nrm[0]) > 0.99999f, "spatial weld is order-independent");
}

void TestConvertWorldNormalWeldAndTangents()
{
	// Two quads with DIFFERENT materials (so they land in separate clusters of model 0)
	// meeting along x=0 with a 30-deg bevel angle, plus a 3rd quad meeting at 90 deg.
	// Pre-populate stale tangents to verify tangent recomputation after normal welding.
	const float rad30 = 30.0f * 3.14159265358979323846f / 180.0f;
	const float a0[3] = { -64.0f, 0.0f, 0.0f };
	const float a1[3] = { 0.0f, 0.0f, 0.0f };
	const float a2[3] = { 0.0f, 64.0f, 0.0f };
	const float a3[3] = { -64.0f, 64.0f, 0.0f };
	const float na[3] = { 0.0f, 0.0f, 1.0f };

	const float b0[3] = { 0.002f, 0.0f, 0.0f }; // slight 0.002u seam offset
	const float b1[3] = { 64.0f * std::cos(rad30), 0.0f, -64.0f * std::sin(rad30) };
	const float b2[3] = { 64.0f * std::cos(rad30), 64.0f, -64.0f * std::sin(rad30) };
	const float b3[3] = { 0.002f, 64.0f, 0.0f };
	const float nb[3] = { std::sin(rad30), 0.0f, std::cos(rad30) };

	const float c0[3] = { -64.0f, 0.0f, 0.0f };
	const float c1[3] = { -64.0f, 64.0f, 0.0f };
	const float c2[3] = { -64.0f, 64.0f, -64.0f };
	const float c3[3] = { -64.0f, 0.0f, -64.0f };
	const float nc[3] = { -1.0f, 0.0f, 0.0f };

	df3convert::LevelSource src;
	src.materials.push_back({ "texture/mat_a", 0u, 1u });
	src.materials.push_back({ "texture/mat_b", 0u, 1u });
	src.materials.push_back({ "texture/mat_c", 0u, 1u });
	auto ma = MakeQuadMesh("bevel_a", "texture/mat_a", a0, a1, a2, a3, na);
	auto mb = MakeQuadMesh("bevel_b", "texture/mat_b", b0, b1, b2, b3, nb);
	auto mc = MakeQuadMesh("wall_c", "texture/mat_c", c0, c1, c2, c3, nc);
	// Bogus tangents parallel to normal on ma/mb to verify invalidation & recompute.
	ma.attrBits |= dfw::kAttrTangent;
	mb.attrBits |= dfw::kAttrTangent;
	for (int i = 0; i < 4; ++i)
	{
		ma.tangents.insert(ma.tangents.end(), { 0.0f, 0.0f, 1.0f, 1.0f });
		mb.tangents.insert(mb.tangents.end(), { 0.0f, 0.0f, 1.0f, 1.0f });
	}
	src.meshes = { ma, mb, mc };

	dfw::World weldedWorld;
	df3convert::CompileOptions opt;
	opt.normalWeldAngle = 45.0f;
	df3convert::CompileStats stats;
	std::string err;
	Check(df3convert::CompileLevel(src, 1u, opt, weldedWorld, &stats, err), "CompileLevel welded succeeds");
	Check(stats.weldedNormals == 4, "exact 4 seam vertices welded across two clusters");

	// Find seam vertices at (0, 0, 0) in cluster mat_a and cluster mat_b.
	float normA[3] = { 0, 0, 0 }, normB[3] = { 0, 0, 0 }, normC[3] = { 0, 0, 0 };
	bool foundA = false, foundB = false, foundC = false;
	for (const auto& cl : weldedWorld.clusters)
	{
		const std::string& mname = weldedWorld.materials[cl.materialIdx].name;
		for (uint32_t i = 0; i < cl.VertexCount(); ++i)
		{
			const float* p = &cl.positions[(size_t)i * 3];
			const float* n = &cl.normals[(size_t)i * 3];
			if (mname == "texture/mat_a" && std::fabs(p[0]) < 0.01f && std::fabs(p[1]) < 0.01f)
			{
				std::memcpy(normA, n, sizeof(normA));
				foundA = true;
				Check((cl.attrBits & dfw::kAttrTangent) != 0 && cl.tangents.size() == (size_t)cl.VertexCount() * 4,
					  "welded cluster recomputed tangents");
				if (cl.tangents.size() == (size_t)cl.VertexCount() * 4)
				{
					const float* t = &cl.tangents[(size_t)i * 4];
					Check(std::fabs(Dot3(n, t)) < 1e-3f, "recomputed tangent is orthogonal to welded normal");
				}
			}
			if (mname == "texture/mat_b" && std::fabs(p[0]) < 0.01f && std::fabs(p[1]) < 0.01f)
			{
				std::memcpy(normB, n, sizeof(normB));
				foundB = true;
			}
			if (mname == "texture/mat_c" && std::fabs(p[0] + 64.0f) < 0.01f && std::fabs(p[1]) < 0.01f &&
				std::fabs(p[2]) < 0.01f)
			{
				std::memcpy(normC, n, sizeof(normC));
				foundC = true;
			}
		}
	}
	Check(foundA && foundB && foundC, "located all seam vertices after optimization");
	Check(Dot3(normA, normB) > 0.9999f, "cross-cluster 30-deg bevel seam welded smoothly");
	Check(std::fabs(normC[0] + 1.0f) < 1e-4f && std::fabs(normC[2]) < 1e-4f, "90-deg wall corner stayed sharp");

	// Opt-out with --weld-angle 0 leaves normals untouched.
	dfw::World unweldedWorld;
	opt.normalWeldAngle = 0.0f;
	df3convert::CompileStats statsOff;
	Check(df3convert::CompileLevel(src, 1u, opt, unweldedWorld, &statsOff, err), "CompileLevel unwelded succeeds");
	Check(statsOff.weldedNormals == 0, "weld-angle 0 disables normal welding");
}

void TestCollisionGlbAndRenderDecoupling(const std::string& tmpDir)
{
	std::filesystem::remove_all(tmpDir);

	df3convert::LevelSource src;
	src.materials.push_back({ "texture/floor", 0x10u, 1u });
	src.materials.push_back({ "texture/door", 0x20u, 1u });
	src.entities = "{ \"classname\" \"worldspawn\" }\n";

	// Render floor mesh (model 0).
	const float f0[3] = { -128, -128, 0 };
	const float f1[3] = { 128, -128, 0 };
	const float f2[3] = { 128, 128, 0 };
	const float f3[3] = { -128, 128, 0 };
	const float up[3] = { 0, 0, 1 };
	src.meshes.push_back(MakeQuadMesh("floor_vis", "texture/floor", f0, f1, f2, f3, up, 0));

	// Blender-authored collision.glb meshes:
	//   1. world (model 0) default contentFlags=0 -> falls back to material/CONTENTS_SOLID
	//   2. submodel *1 (model 1) with explicit custom contentFlags/surfaceFlags
	auto colWorld = MakeQuadMesh("col_floor", "texture/floor", f0, f1, f2, f3, up, 0);
	colWorld.contentFlags = 0u;
	auto colDoor = MakeQuadMesh("col_door", "texture/door", f0, f1, f2, f3, up, 1);
	colDoor.contentFlags = 0x10001u; // CONTENTS_SOLID | CONTENTS_PLAYERCLIP
	colDoor.surfaceFlags = 0x400u;
	src.collisionMeshes = { colWorld, colDoor };

	// Also an authored text colmesh attached to model 1 via collision.src.
	df3convert::AuthoredColMesh textCol;
	textCol.modelIdx = 1;
	textCol.contentFlags = 1u;
	textCol.surfaceFlags = 0x800u;
	textCol.materialIdx = 1;
	textCol.vertices = { 0, 0, 16, 32, 0, 16, 32, 32, 16 };
	textCol.indices = { 0, 1, 2 };
	src.extraColMeshes.push_back(textCol);

	std::string err;
	Check(df3convert::WriteLevelSourceDir(tmpDir, src, err), "WriteLevelSourceDir with collision.glb");
	Check(std::filesystem::exists(tmpDir + "/collision.glb"), "collision.glb written on disk");

	df3convert::LevelSource loaded;
	uint64_t hashA = 0;
	Check(df3convert::ReadLevelSourceDir(tmpDir, loaded, err, &hashA), "ReadLevelSourceDir loads collision.glb");
	Check(loaded.collisionMeshes.size() == 2, "round-tripped 2 collision.glb meshes");
	Check(loaded.collisionMeshes[1].modelIdx == 1 && loaded.collisionMeshes[1].contentFlags == 0x10001u &&
			  loaded.collisionMeshes[1].surfaceFlags == 0x400u,
		  "collision.glb preserves df3_model, df3_cflags, df3_sflags");
	Check(loaded.extraColMeshes.size() == 1 && loaded.extraColMeshes[0].modelIdx == 1,
		  "collision.src colmesh preserves modelIdx");

	// Compile variant A: weld off.
	dfw::World worldA;
	df3convert::CompileOptions optA;
	optA.normalWeldAngle = 0.0f;
	Check(df3convert::CompileLevel(loaded, hashA, optA, worldA, nullptr, err), "CompileLevel variant A");
	Check(worldA.models.size() == 2, "world has model 0 + submodel 1");
	Check(worldA.models[0].colMeshCount == 1, "model 0 has 1 collision.glb colMesh");
	Check(worldA.models[1].colMeshCount == 2, "model 1 has 1 collision.glb + 1 collision.src colMesh");
	Check(worldA.models[1].maxs[0] >= 127.0f && worldA.models[1].mins[0] <= -127.0f,
		  "model 1 bounds include colMeshes even with 0 render clusters");

	// Compile variant B: radically modified scene.glb (add huge visual wall across corridor)
	// + 45-deg normal welding, while COLL source is UNTOUCHED.
	df3convert::LevelSource modified = loaded;
	const float w0[3] = { 32, -128, 0 };
	const float w1[3] = { 32, 128, 0 };
	const float w2[3] = { 32, 128, 128 };
	const float w3[3] = { 32, -128, 128 };
	const float wn[3] = { -1, 0, 0 };
	modified.meshes.push_back(MakeQuadMesh("visual_blocker", "texture/floor", w0, w1, w2, w3, wn, 0));

	dfw::World worldB;
	df3convert::CompileOptions optB;
	optB.normalWeldAngle = 45.0f;
	Check(df3convert::CompileLevel(modified, hashA ^ 0x55AAu, optB, worldB, nullptr, err), "CompileLevel variant B");

	// Render geometry MUST differ, while COLL chunk MUST be 100% identical!
	Check(worldA.info.geometryHash != worldB.info.geometryHash, "render edit changes geometryHash");
	Check(worldA.clusters[0].VertexCount() != worldB.clusters[0].VertexCount(),
		  "render edit changed render cluster vertex count");

	Check(worldA.collision.planes.size() == worldB.collision.planes.size(), "COLL planes count invariant");
	Check(worldA.collision.brushes.size() == worldB.collision.brushes.size(), "COLL brushes count invariant");
	Check(worldA.collision.meshes.size() == worldB.collision.meshes.size(), "COLL colMeshes count invariant");
	Check(worldA.collision.meshBvh.size() == worldB.collision.meshBvh.size(), "COLL meshBvh invariant");
	Check(worldA.collision.meshOrder == worldB.collision.meshOrder, "COLL meshOrder invariant");
	for (size_t i = 0; i < worldA.collision.meshes.size(); ++i)
	{
		const auto& a = worldA.collision.meshes[i];
		const auto& b = worldB.collision.meshes[i];
		Check(a.contentFlags == b.contentFlags && a.surfaceFlags == b.surfaceFlags &&
				  a.materialIdx == b.materialIdx && a.vertices == b.vertices && a.indices == b.indices &&
				  a.triOrder == b.triOrder && a.triBvh.size() == b.triBvh.size(),
			  "every ColMesh in COLL is bit-identical across render/patch-mode edits");
	}

	std::filesystem::remove_all(tmpDir);
}

void TestLiquidOfflineSubdivision()
{
	df3convert::LevelSource src;
	dfw::Material solidMat;
	solidMat.name = "texture/stone";
	solidMat.contentFlags = 0x01u; // CONTENTS_SOLID
	dfw::Material waterMat;
	waterMat.name = "texture/water";
	waterMat.contentFlags = 0x04u; // CONTENTS_WATER
	src.materials.push_back(solidMat);
	src.materials.push_back(waterMat);
	df3convert::ModelBrushRange m0;
	src.models.push_back(m0);

	// Giant 1024x512 planar water quad and identical-size solid floor quad.
	const float p0[3] = { 0, 0, 0 };
	const float p1[3] = { 1024, 0, 0 };
	const float p2[3] = { 1024, 512, 0 };
	const float p3[3] = { 0, 512, 0 };
	const float up[3] = { 0, 0, 1 };
	src.meshes.push_back(MakeQuadMesh("floor", "texture/stone", p0, p1, p2, p3, up, 0));
	src.meshes.push_back(MakeQuadMesh("lake", "texture/water", p0, p1, p2, p3, up, 0));

	df3convert::CompileOptions opt;
	opt.liquidSubdivideStep = 64.0f;
	opt.liquidMaxCellsPerMesh = 8192u;
	opt.lodLevels = 3u;

	dfw::World world;
	df3convert::CompileStats stats;
	std::string err;
	Check(df3convert::CompileLevel(src, 123u, opt, world, &stats, err), "VOL-06 CompileLevel succeeds");
	Check(stats.subdividedLiquidTris > 100u, "VOL-06 subdivided large liquid quad");

	// Verify solid cluster stayed 2 triangles while water cluster got dense & kept 1 LOD (uncollapsed).
	uint32_t solidTris = 0, waterTris = 0, waterLods = 0;
	float maxWaterEdge = 0.0f;
	for (const auto& c : world.clusters)
	{
		const std::string& mname = world.materials[c.materialIdx].name;
		const uint32_t tris = c.lods.empty() ? 0u : (uint32_t)(c.lods[0].indices.size() / 3);
		if (mname == "texture/stone")
		{
			solidTris = tris;
		}
		else if (mname == "texture/water")
		{
			waterTris = tris;
			waterLods = (uint32_t)c.lods.size();
			const auto& idx = c.lods[0].indices;
			for (size_t i = 0; i + 2 < idx.size(); i += 3)
			{
				const uint32_t v[3] = { idx[i], idx[i + 1], idx[i + 2] };
				for (int e = 0; e < 3; ++e)
				{
					const uint32_t a = v[e], b = v[(e + 1) % 3];
					const float dx = c.positions[(size_t)a * 3 + 0] - c.positions[(size_t)b * 3 + 0];
					const float dy = c.positions[(size_t)a * 3 + 1] - c.positions[(size_t)b * 3 + 1];
					const float dz = c.positions[(size_t)a * 3 + 2] - c.positions[(size_t)b * 3 + 2];
					const float len = std::sqrt(dx * dx + dy * dy + dz * dz);
					if (len > maxWaterEdge)
						maxWaterEdge = len;
				}
			}
		}
	}

	Check(solidTris == 2u, "VOL-06 non-liquid quad stays 2 triangles");
	Check(waterTris >= 256u, "VOL-06 1024x512 water quad subdivided into >=256 triangles");
	Check(waterLods == 1u, "VOL-06 liquid cluster skips LOD simplification");
	Check(maxWaterEdge <= 64.0f * 1.25f, "VOL-06 every water triangle edge <= 1.25 * step");
}

void TestDuplicateMaterialNodrawAndVertexLitProp()
{
	df3convert::LevelSource src;
	src.info.metresPerUnit = 1.0f;
	// EF2 BSPs emit duplicate LUMP_SHADERS entries sharing a name where the first
	// entry carries SURF_NODRAW (e.g. shadow/clip brush) and a later entry is visible.
	src.materials.push_back({ "texture/starfleet/sfint2", dfw::kSurfNoDraw | dfw::kSurfNoMarks, dfw::kContentSolid });
	src.materials.push_back({ "texture/starfleet/sfint2", 0u, dfw::kContentSolid });
	src.materials.push_back({ "model/enviro/enterprise/seats/officechair", 0u, dfw::kContentSolid });

	const float p0[3] = { 0, 0, 0 };
	const float p1[3] = { 64, 0, 0 };
	const float p2[3] = { 64, 64, 0 };
	const float p3[3] = { 0, 64, 0 };
	const float up[3] = { 0, 0, 1 };

	auto wall = MakeQuadMesh("wall", "texture/starfleet/sfint2", p0, p1, p2, p3, up, 0);
	wall.surfaceFlags = 0u;
	wall.lightmapNum = 0;
	wall.attrBits = dfw::kAttrUv1;
	wall.uv1 = { 0, 0, 1, 0, 1, 1, 0, 1 };
	src.meshes.push_back(wall);

	// Baked BSP static prop (MST_TRIANGLE_SOUP): no lightmap, explicit baked vertex colors.
	auto chair = MakeQuadMesh("chair", "model/enviro/enterprise/seats/officechair", p0, p1, p2, p3, up, 0);
	chair.lightmapNum = dfw::kLightmapNone;
	chair.attrBits = dfw::kAttrColor;
	chair.uv1.clear();
	chair.colors = {
		214, 228, 255, 255,
		40, 44, 50, 255,
		60, 64, 72, 255,
		150, 160, 180, 255,
	};
	src.meshes.push_back(chair);

	df3convert::CompileOptions opt;
	opt.autoPackLightmapUv1 = true;

	dfw::World world;
	std::string err;
	Check(df3convert::CompileLevel(src, 456u, opt, world, nullptr, err), "CompileLevel succeeds");

	bool sawWall = false;
	bool sawChair = false;
	int16_t chairLm = 0;
	for (const auto& c : world.clusters)
	{
		const auto& mat = world.materials[c.materialIdx];
		if (mat.name == "texture/starfleet/sfint2")
		{
			sawWall = true;
			Check((c.surfaceFlags & dfw::kSurfNoDraw) == 0u, "visible wall cluster has no kSurfNoDraw");
			Check((mat.surfaceFlags & dfw::kSurfNoDraw) == 0u, "visible wall material slot has no kSurfNoDraw");
		}
		else if (mat.name == "model/enviro/enterprise/seats/officechair")
		{
			sawChair = true;
			chairLm = c.lightmapNum;
		}
	}
	Check(sawWall, "visible mesh sharing name with earlier SURF_NODRAW entry is preserved");
	Check(sawChair, "vertex-lit baked prop cluster is preserved");
	Check(chairLm == dfw::kLightmapNone, "vertex-lit baked prop keeps kLightmapNone instead of subpixel PackUnmappedTriangles");
}

void TestOversizedBlenderUv1MeshSplitsAcrossLightmapPages()
{
	// Simulate an oversized deck wall mesh (4x4 grid of 1024x1024u quads spanning 6000x6000u)
	// arriving from Blender with one shared [0,1] UV1 sheet. Packing it onto a single 128x128
	// page yields >40 units/texel giant blocks; CompileLevel must split UV1 islands spatially
	// across multiple lightmap pages and bound cluster AABB sizes.
	df3convert::LevelSource src;
	src.materials.push_back({ "texture/enterprise/deck8_wall", 0u, dfw::kContentSolid });

	df3convert::SceneMesh giant;
	giant.name = "p2_m0_giant_wall";
	giant.material = "texture/enterprise/deck8_wall";
	giant.modelIdx = 0;
	giant.lightmapNum = dfw::kLightmapNone;
	giant.attrBits = dfw::kAttrUv1;

	const int grid = 4;
	const float cell = 1024.0f;
	const float step = 1500.0f;
	for (int gy = 0; gy < grid; ++gy)
	{
		for (int gx = 0; gx < grid; ++gx)
		{
			const float x0 = gx * step;
			const float y0 = gy * step;
			const float u0 = (float)gx / (float)grid + 0.01f;
			const float v0 = (float)gy / (float)grid + 0.01f;
			const float u1 = (float)(gx + 1) / (float)grid - 0.01f;
			const float v1 = (float)(gy + 1) / (float)grid - 0.01f;
			const uint32_t base = (uint32_t)(giant.positions.size() / 3u);
			const float pts[4][3] = {
				{ x0, y0, 0.0f },
				{ x0 + cell, y0, 0.0f },
				{ x0 + cell, y0 + cell, 0.0f },
				{ x0, y0 + cell, 0.0f },
			};
			const float uv1s[4][2] = { { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 } };
			for (int k = 0; k < 4; ++k)
			{
				giant.positions.insert(giant.positions.end(), { pts[k][0], pts[k][1], pts[k][2] });
				giant.normals.insert(giant.normals.end(), { 0.0f, 0.0f, 1.0f });
				giant.uv0.insert(giant.uv0.end(), { (k == 1 || k == 2) ? 4.0f : 0.0f, (k >= 2) ? 4.0f : 0.0f });
				giant.uv1.insert(giant.uv1.end(), { uv1s[k][0], uv1s[k][1] });
			}
			giant.indices.insert(giant.indices.end(), { base + 0, base + 1, base + 2, base + 0, base + 2, base + 3 });
		}
	}
	src.meshes.push_back(giant);

	df3convert::CompileOptions opt;
	opt.autoPackLightmapUv1 = true;
	opt.lightmapUnitsPerTexel = 18.0f;
	opt.lightmapPagePixels = 128u;

	dfw::World world;
	std::string err;
	Check(df3convert::CompileLevel(src, 789u, opt, world, nullptr, err), "CompileLevel succeeds on giant UV1 mesh");

	std::vector<int16_t> pages;
	float maxExtent = 0.0f;
	for (const auto& cl : world.clusters)
	{
		if (cl.lightmapNum >= 0 &&
			std::find(pages.begin(), pages.end(), cl.lightmapNum) == pages.end())
		{
			pages.push_back(cl.lightmapNum);
		}
		for (int a = 0; a < 3; ++a)
			maxExtent = std::max(maxExtent, cl.maxs[a] - cl.mins[a]);
	}
	Check(pages.size() >= 3u, "FIX-06: oversized UV1 mesh splits across >= 3 lightmap pages");
	Check(maxExtent <= 2600.0f, "FIX-06: split clusters have bounded spatial AABB extent");

	// Low-fill Blender Smart-UV sheet (~0.09 fill, like curved Deck 8 wall) must get a much
	// larger atlas allocation than a 0.90-fill sheet of identical 3D area.
	auto compileFilledQuad = [&](float uvSide) {
		df3convert::LevelSource s;
		s.materials.push_back({ "texture/enterprise/base3", 0u, dfw::kContentSolid });
		df3convert::SceneMesh m;
		m.name = "low_fill_wall";
		m.material = "texture/enterprise/base3";
		m.modelIdx = 0;
		m.lightmapNum = dfw::kLightmapNone;
		m.attrBits = dfw::kAttrUv1;
		m.positions = { 0, 0, 0, 512, 0, 0, 512, 512, 0, 0, 512, 0 };
		m.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 1 };
		m.uv0 = { 0, 0, 4, 0, 4, 4, 0, 4 };
		// Two corners spanning [0,1]x[0,1] while triangle area is uvSide^2
		m.uv1 = { 0.0f, 0.0f, uvSide, 0.0f, uvSide, uvSide, 0.0f, uvSide };
		m.indices = { 0, 1, 2, 0, 2, 3 };
		// Add a tiny degenerate-area marker triangle at (1,1) so spanU=spanV=1
		m.positions.insert(m.positions.end(), { 512, 512, 0, 513, 512, 0, 512, 513, 0 });
		m.normals.insert(m.normals.end(), { 0, 0, 1, 0, 0, 1, 0, 0, 1 });
		m.uv0.insert(m.uv0.end(), { 0, 0, 0.01f, 0, 0, 0.01f });
		m.uv1.insert(m.uv1.end(), { 0.99f, 0.99f, 1.0f, 0.99f, 0.99f, 1.0f });
		m.indices.insert(m.indices.end(), { 4, 5, 6 });
		s.meshes.push_back(std::move(m));
		dfw::World w;
		std::string e;
		Check(df3convert::CompileLevel(s, 790u, opt, w, nullptr, e), "CompileLevel succeeds on fill test");
		float umin = 1.0f, umax = 0.0f;
		for (size_t i = 0; i + 1 < w.clusters[0].uv1.size(); i += 2)
		{
			umin = std::min(umin, w.clusters[0].uv1[i]);
			umax = std::max(umax, w.clusters[0].uv1[i]);
		}
		return umax - umin;
	};
	const float spanHighFill = compileFilledQuad(0.95f);
	const float spanLowFill = compileFilledQuad(0.30f);
	Check(spanLowFill > spanHighFill * 1.8f, "FIX-06: sparse UV1 fill allocates proportionally more atlas pixels");
}

void TestOrbitalPlanetSunLevelSrc(const std::string& baseTmpDir)
{
	const std::string tmpDir = baseTmpDir + "_p58";
	std::error_code ec;
	std::filesystem::remove_all(tmpDir, ec);

	df3convert::LevelSource src;
	dfw::Material mat;
	mat.name = "texture/stone";
	mat.contentFlags = 1u;
	src.materials.push_back(mat);
	src.models.push_back(df3convert::ModelBrushRange{});
	const float p0[3] = { -64, -64, 0 }, p1[3] = { 64, -64, 0 }, p2[3] = { 64, 64, 0 }, p3[3] = { -64, 64, 0 };
	const float up[3] = { 0, 0, 1 };
	src.meshes.push_back(MakeQuadMesh("floor", "texture/stone", p0, p1, p2, p3, up, 0));

	src.hasSky = true;
	src.sky.flags = dfw::kSkyFlagOrbitalPlanet;
	src.sky.skyMaterial = "textures/skies/yavin_nodraw";
	src.sky.sunDir[0] = 0.42f; src.sky.sunDir[1] = 0.72f; src.sky.sunDir[2] = 0.50f;
	src.sky.sunColor[0] = 1.05f; src.sky.sunColor[1] = 0.72f; src.sky.sunColor[2] = 0.42f;
	src.sky.orbital.dir[0] = 0.42f; src.sky.orbital.dir[1] = 0.72f; src.sky.orbital.dir[2] = 0.50f;
	src.sky.orbital.angularRadiusDeg = 16.5f;
	src.sky.orbital.sunDir[0] = 0.68f;
	src.sky.orbital.sunDir[1] = -0.60f;
	src.sky.orbital.sunDir[2] = -0.42f;

	std::string err;
	Check(df3convert::WriteLevelSourceDir(tmpDir, src, err), "P5-8 WriteLevelSourceDir succeeds");

	df3convert::LevelSource loaded;
	Check(df3convert::ReadLevelSourceDir(tmpDir, loaded, err), "P5-8 ReadLevelSourceDir succeeds");
	Check(loaded.hasSky && (loaded.sky.flags & dfw::kSkyFlagOrbitalPlanet) != 0u, "P5-8 orbital flag preserved");
	Check(std::fabs(loaded.sky.orbital.sunDir[0] - 0.68f) < 1e-4f &&
			  std::fabs(loaded.sky.orbital.sunDir[1] - (-0.60f)) < 1e-4f &&
			  std::fabs(loaded.sky.orbital.sunDir[2] - (-0.42f)) < 1e-4f,
		  "P5-8 sky_planet_sun round-trips through level.src");

	std::filesystem::remove_all(tmpDir, ec);
}

} // namespace

int main(int argc, char** argv)
{
	const std::string tmpDir = (argc > 1 && argv[1][0]) ? std::string(argv[1]) : std::string("convert_test_tmp");
	TestNormalWeldSpatialAndAngles();
	TestConvertWorldNormalWeldAndTangents();
	TestCollisionGlbAndRenderDecoupling(tmpDir);
	TestLiquidOfflineSubdivision();
	TestDuplicateMaterialNodrawAndVertexLitProp();
	TestOversizedBlenderUv1MeshSplitsAcrossLightmapPages();
	TestOrbitalPlanetSunLevelSrc(tmpDir);

	if (gFailures != 0)
	{
		std::fprintf(stderr, "convert_test: %d failure(s)\n", gFailures);
		return 1;
	}
	std::printf("convert_test: ok\n");
	return 0;
}
