/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// MDL-17 unit tests:
//   1. MRPH chunk binary encode/decode round-trip and validation rejections.
//   2. df3convert::CompileModelGlb glTF primitives.targets + targetNames +
//      mesh.weights extraction and vertex-remap preservation through
//      OptimizeMeshBuffers().
//   3. DfoModelInstance::SetMorphWeight, automatic FACS morph hint feeding
//      from FacialLayer, and DfoEvaluateMeshMorphDeltas GPU SSBO packing.

#include "src/asset/dfo.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_df3.h"
#include "src/asset/dfo_runtime.h"
#include "src/render/vulkan/tr_dfo_vbo_pack.h"
#include "tools/convert/model_compile.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace
{

int gFails = 0;

void Check(bool cond, const char* expr, int line)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
		++gFails;
	}
}

#define CHECK(x) Check((x), #x, __LINE__)

void AppendU32(std::vector<uint8_t>& b, uint32_t v)
{
	b.push_back((uint8_t)(v & 0xFFu));
	b.push_back((uint8_t)((v >> 8) & 0xFFu));
	b.push_back((uint8_t)((v >> 16) & 0xFFu));
	b.push_back((uint8_t)((v >> 24) & 0xFFu));
}

void AppendF32(std::vector<uint8_t>& b, float v)
{
	uint32_t u = 0;
	std::memcpy(&u, &v, 4);
	AppendU32(b, u);
}

std::vector<uint8_t> PackGlb(const std::string& jsonStr, const std::vector<uint8_t>& binRaw)
{
	std::string js = jsonStr;
	while (js.size() & 3u)
		js.push_back(' ');
	std::vector<uint8_t> bin = binRaw;
	while (bin.size() & 3u)
		bin.push_back(0);

	std::vector<uint8_t> out;
	const uint32_t total = 12u + 8u + (uint32_t)js.size() + 8u + (uint32_t)bin.size();
	AppendU32(out, 0x46546C67u);
	AppendU32(out, 2u);
	AppendU32(out, total);
	AppendU32(out, (uint32_t)js.size());
	AppendU32(out, 0x4E4F534Au);
	out.insert(out.end(), js.begin(), js.end());
	AppendU32(out, (uint32_t)bin.size());
	AppendU32(out, 0x004E4942u);
	out.insert(out.end(), bin.begin(), bin.end());
	return out;
}

void TestMrphRoundtripAndValidation()
{
	Df2Dfo dfo;
	dfo_df3::InitModelDefaults(dfo);
	Df2DfoNode root;
	root.name = "root";
	root.parent = -1;
	dfo.nodes.push_back(root);

	Df2DfoMesh me;
	me.name = "head";
	me.node = 0;
	me.positions = { 0, 0, 0,  1, 0, 0,  0, 1, 0 };
	me.normals = { 0, 0, 1,  0, 0, 1,  0, 0, 1 };
	me.uvs = { 0, 0,  1, 0,  0, 1 };
	Df2DfoSurface s;
	s.material = 0;
	s.indices = { 0, 1, 2 };
	me.surfaces.push_back(s);
	dfo.materials.push_back("models/test/head");
	dfo.geosets.push_back({ me });

	dfo_df3::Extension ext;
	ext.morphs.geosets.resize(1);
	ext.morphs.geosets[0].resize(1);
	dfo_df3::MorphTarget mt;
	mt.name = "jawOpen";
	mt.defaultWeight = 0.25f;
	mt.deltas.push_back({ 0u, { 0.0f, 0.0f, -1.5f }, { 0.0f, 0.1f, 0.0f } });
	mt.deltas.push_back({ 2u, { 0.5f, 0.0f, -0.5f }, { 0.0f, 0.0f, 0.0f } });
	ext.morphs.geosets[0][0].targets.push_back(mt);

	std::vector<uint8_t> bytes;
	std::string err;
	CHECK(dfo_df3::Write(dfo, ext, bytes, err));

	Df2Dfo dfo2;
	dfo_df3::Extension ext2;
	std::vector<std::string> warnings;
	CHECK(dfo_df3::Read(bytes.data(), bytes.size(), dfo2, ext2, warnings, err, "mem"));
	CHECK(warnings.empty());
	CHECK(!ext2.morphs.Empty());
	CHECK(ext2.morphs.geosets[0][0].targets.size() == 1u);
	const auto& rt = ext2.morphs.geosets[0][0].targets[0];
	CHECK(rt.name == "jawOpen");
	CHECK(std::fabs(rt.defaultWeight - 0.25f) < 1e-6f);
	CHECK(rt.deltas.size() == 2u);
	CHECK(rt.deltas[0].vertex == 0u && std::fabs(rt.deltas[0].dp[2] + 1.5f) < 1e-6f);
	CHECK(rt.deltas[1].vertex == 2u && std::fabs(rt.deltas[1].dp[0] - 0.5f) < 1e-6f);

	// Reject out-of-range vertex index.
	auto badExt = ext;
	badExt.morphs.geosets[0][0].targets[0].deltas[1].vertex = 99u;
	CHECK(!dfo_df3::Write(dfo, badExt, bytes, err));

	// Reject duplicate target name in same mesh.
	badExt = ext;
	badExt.morphs.geosets[0][0].targets.push_back(mt);
	CHECK(!dfo_df3::Write(dfo, badExt, bytes, err));

	// Reject NaN delta.
	badExt = ext;
	badExt.morphs.geosets[0][0].targets[0].deltas[0].dp[0] = std::numeric_limits<float>::quiet_NaN();
	CHECK(!dfo_df3::Write(dfo, badExt, bytes, err));

	// Reject unsorted vertex indices.
	badExt = ext;
	std::swap(badExt.morphs.geosets[0][0].targets[0].deltas[0], badExt.morphs.geosets[0][0].targets[0].deltas[1]);
	CHECK(!dfo_df3::Write(dfo, badExt, bytes, err));
}

void TestGltfMorphCompileAndRemap()
{
	// Build a GLB with 4 vertices where vertex 0 is unused/unreferenced so
	// OptimizeMeshBuffers() remaps vertex indices [1,2,3] -> [0,1,2].
	std::vector<uint8_t> bin;
	// 0: 4 positions (48B) in glTF metres
	const float pos[12] = {
		9.0f, 9.0f, 9.0f, // unused v0
		0.0f, 0.0f, 0.0f, // v1
		0.1f, 0.0f, 0.0f, // v2
		0.0f, 0.1f, 0.0f  // v3
	};
	for (float f : pos)
		AppendF32(bin, f);
	// 48: 4 normals (48B)
	const float nrm[12] = { 0, 1, 0,  0, 1, 0,  0, 1, 0,  0, 1, 0 };
	for (float f : nrm)
		AppendF32(bin, f);
	// 96: 4 uvs (32B)
	const float uv[8] = { 0, 0,  0, 0,  1, 0,  0, 1 };
	for (float f : uv)
		AppendF32(bin, f);
	// 128: 3 indices (12B): triangle on v1, v2, v3 (v0 unused)
	AppendU32(bin, 1u);
	AppendU32(bin, 2u);
	AppendU32(bin, 3u);
	// 140: morph target 0 ("jawOpen") POSITION deltas (48B): +0.0254 m (+1.0 DF3 unit) on glTF +Y -> DF3 +Z at v2 only
	const float dp0[12] = {
		0.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 0.0f,
		0.0f, 0.0254f, 0.0f, // v2
		0.0f, 0.0f, 0.0f
	};
	for (float f : dp0)
		AppendF32(bin, f);
	// 188: morph target 0 NORMAL deltas (48B): at v2
	const float dn0[12] = {
		0.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 0.25f, // v2
		0.0f, 0.0f, 0.0f
	};
	for (float f : dn0)
		AppendF32(bin, f);

	const std::string json =
		"{"
		"\"asset\":{\"version\":\"2.0\"},"
		"\"scene\":0,"
		"\"scenes\":[{\"nodes\":[0]}],"
		"\"nodes\":[{\"name\":\"FaceMesh\",\"mesh\":0}],"
		"\"meshes\":[{"
		"  \"name\":\"FaceMesh\","
		"  \"weights\":[0.5],"
		"  \"extras\":{\"targetNames\":[\"jawOpen\"]},"
		"  \"primitives\":[{"
		"    \"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},"
		"    \"indices\":3,"
		"    \"targets\":[{\"POSITION\":4,\"NORMAL\":5}]"
		"  }]"
		"}],"
		"\"buffers\":[{\"byteLength\":" + std::to_string(bin.size()) + "}],"
		"\"bufferViews\":["
		"  {\"buffer\":0,\"byteOffset\":0,\"byteLength\":48},"
		"  {\"buffer\":0,\"byteOffset\":48,\"byteLength\":48},"
		"  {\"buffer\":0,\"byteOffset\":96,\"byteLength\":32},"
		"  {\"buffer\":0,\"byteOffset\":128,\"byteLength\":12},"
		"  {\"buffer\":0,\"byteOffset\":140,\"byteLength\":48},"
		"  {\"buffer\":0,\"byteOffset\":188,\"byteLength\":48}"
		"],"
		"\"accessors\":["
		"  {\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
		"  {\"bufferView\":1,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
		"  {\"bufferView\":2,\"componentType\":5126,\"count\":4,\"type\":\"VEC2\"},"
		"  {\"bufferView\":3,\"componentType\":5125,\"count\":3,\"type\":\"SCALAR\"},"
		"  {\"bufferView\":4,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"},"
		"  {\"bufferView\":5,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\"}"
		"]"
		"}";

	const std::vector<uint8_t> glb = PackGlb(json, bin);
	const std::vector<std::vector<uint8_t>> inputs = { glb };

	Df2Dfo outDfo;
	dfo_df3::Extension outExt;
	std::vector<df3convert::CompiledClip> clips;
	std::vector<std::string> notes;
	std::string err;
	df3convert::ModelCompileOptions opt;
	opt.optimizeMeshes = true;

	CHECK(df3convert::CompileModelGlbs(inputs, outDfo, outExt, clips, notes, err, opt));
	CHECK(!outExt.morphs.Empty());
	CHECK(outDfo.geosets[0][0].VertexCount() == 3u); // unused v0 stripped by meshoptimizer
	CHECK(outExt.morphs.geosets[0][0].targets.size() == 1u);
	const auto& mt = outExt.morphs.geosets[0][0].targets[0];
	CHECK(mt.name == "jawOpen");
	CHECK(std::fabs(mt.defaultWeight - 0.5f) < 1e-5f);
	CHECK(mt.deltas.size() == 1u);
	CHECK(mt.deltas[0].vertex < 3u);
	// glTF +0.0254 m on +Y maps to DF3 +1.0 unit on +Z.
	CHECK(std::fabs(mt.deltas[0].dp[2] - 1.0f) < 1e-3f);

	// Load into DfoModel + DfoModelInstance and verify GPU morph delta packing.
	std::vector<uint8_t> dfoBytes;
	CHECK(dfo_df3::Write(outDfo, outExt, dfoBytes, err));

	auto model = std::make_shared<dfo_rt::DfoModel>();
	std::vector<std::string> warnings;
	CHECK(dfo_rt::DfoModel::LoadFromBytes(dfoBytes.data(), dfoBytes.size(), *model, warnings, err, "mem"));
	CHECK(model->HasMorphTargets());
	CHECK(model->FindMorphTarget("jawOpen") == 0);
	CHECK(model->FindMorphTarget("JAWOPEN") == 0);

	dfo_rt::DfoModelInstance inst;
	CHECK(inst.Init(model));
	CHECK(inst.HasActiveMorphs()); // defaultWeight == 0.5
	CHECK(inst.SetMorphWeight("jawOpen", 0.8f));

	std::vector<DfoGpuMorphDelta> gpuDeltas;
	CHECK(DfoEvaluateMeshMorphDeltas(*model, 0, 0, inst.morphWeights, gpuDeltas));
	CHECK(gpuDeltas.size() == 3u);
	const uint32_t mv = mt.deltas[0].vertex;
	CHECK(std::fabs(gpuDeltas[mv].dp[2] - 0.8f) < 1e-3f);

	DfoPackedGpuModel packed;
	CHECK(DfoPackModelGeometry(*model, 256, packed));
	CHECK(packed.ranges[0][0][0].baseVertex == 0u);
	CHECK(packed.ranges[0][0][0].numVerts == 3u);

	// Morph weights are client-only and must never alter savegame serialization.
	std::vector<uint8_t> s1, s2;
	inst.SerializeState(s1);
	inst.SetMorphWeight("jawOpen", 0.1f);
	inst.SerializeState(s2);
	CHECK(s1 == s2);
}

} // namespace

int main()
{
	TestMrphRoundtripAndValidation();
	TestGltfMorphCompileAndRemap();
	if (gFails != 0)
		return 1;
	std::puts("dfo_morph_test: PASS");
	return 0;
}
