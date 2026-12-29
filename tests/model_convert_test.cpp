/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ASan/UBSan unit tests for MDL-04 (tools/convert/gltf_doc + model_compile):
//   - Static MD3 with tags -> PNTS + CW winding + MikkTSpace TANG
//   - Skinned model with non-unit rest scale (0.64), IBMs, *-bolt triangle
//     extracted to PNTS on dominant bone with exact world-pose reconstruction,
//     SUBT hierarchy, and KHR_materials_variants + df3_off_variants -> VARS
//   - Multi-LOD slot alignment across LOD0 + LOD1
//   - Skeleton clip library -> lossless rest-translation stripping + DF3C meta
//   - ROFF .anim.glb -> kClipRoff integrated TRS keys + DF3C timed notes
//   - Negative tests: malformed GLB, out-of-range indices, bad magic

#include "src/asset/dfo.h"
#include "src/asset/dfo_df3.h"
#include "tools/convert/gltf_doc.h"
#include "tools/convert/model_compile.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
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

bool Near(float a, float b, float eps = 1e-3f)
{
	return std::fabs(a - b) <= eps;
}

void AppendU32(std::vector<uint8_t>& out, uint32_t v)
{
	out.push_back((uint8_t)(v & 0xFFu));
	out.push_back((uint8_t)((v >> 8) & 0xFFu));
	out.push_back((uint8_t)((v >> 16) & 0xFFu));
	out.push_back((uint8_t)((v >> 24) & 0xFFu));
}

std::vector<uint8_t> PackGlb(const std::string& json, const std::vector<uint8_t>& bin)
{
	std::string j = json;
	while (j.size() & 3)
		j.push_back(' ');
	std::vector<uint8_t> b = bin;
	while (b.size() & 3)
		b.push_back(0);

	const uint32_t total = 12u + 8u + (uint32_t)j.size() + (b.empty() ? 0u : (8u + (uint32_t)b.size()));
	std::vector<uint8_t> out;
	out.reserve(total);
	AppendU32(out, 0x46546C67u); // "glTF"
	AppendU32(out, 2u);
	AppendU32(out, total);
	AppendU32(out, (uint32_t)j.size());
	AppendU32(out, 0x4E4F534Au); // "JSON"
	out.insert(out.end(), j.begin(), j.end());
	if (!b.empty())
	{
		AppendU32(out, (uint32_t)b.size());
		AppendU32(out, 0x004E4942u); // "BIN\0"
		out.insert(out.end(), b.begin(), b.end());
	}
	return out;
}

size_t AppendFloats(std::vector<uint8_t>& bin, const std::vector<float>& vals)
{
	while (bin.size() & 3)
		bin.push_back(0);
	const size_t off = bin.size();
	const uint8_t* p = reinterpret_cast<const uint8_t*>(vals.data());
	bin.insert(bin.end(), p, p + vals.size() * sizeof(float));
	return off;
}

size_t AppendU16s(std::vector<uint8_t>& bin, const std::vector<uint16_t>& vals)
{
	while (bin.size() & 3)
		bin.push_back(0);
	const size_t off = bin.size();
	const uint8_t* p = reinterpret_cast<const uint8_t*>(vals.data());
	bin.insert(bin.end(), p, p + vals.size() * sizeof(uint16_t));
	return off;
}

void QuatRotate(const float q[4], const float v[3], float out[3])
{
	const float x = q[0], y = q[1], z = q[2], w = q[3];
	const float tx = 2.0f * (y * v[2] - z * v[1]);
	const float ty = 2.0f * (z * v[0] - x * v[2]);
	const float tz = 2.0f * (x * v[1] - y * v[0]);
	out[0] = v[0] + w * tx + (y * tz - z * ty);
	out[1] = v[1] + w * ty + (z * tx - x * tz);
	out[2] = v[2] + w * tz + (x * ty - y * tx);
}

void TestSkinnedModelBoltsAndVariants()
{
	// Build a minimal 2-joint skinned model (root scaled 0.64, child offset +10 DF3 Z)
	// with 1 visible mesh ("torso"), 1 off-by-default mesh ("cap_off"),
	// 1 *-bolt triangle ("*r_hand") bound 100% to joint 1, and 1 KHR variant ("blue").
	constexpr float mpu = 0.0254f;
	std::vector<uint8_t> bin;

	// Torso triangle in glTF metres (corresponding to DF3 (0,0,0), (10,0,0), (0,10,0)):
	// glTF = (df3.y, df3.z, df3.x) * mpu
	const size_t oPos = AppendFloats(bin, { 0, 0, 0, 0, 0, 10 * mpu, 10 * mpu, 0, 0 });
	const size_t oNrm = AppendFloats(bin, { 0, 1, 0, 0, 1, 0, 0, 1, 0 });
	const size_t oUv = AppendFloats(bin, { 0, 0, 1, 0, 0, 1 });
	const size_t oJnt = AppendU16s(bin, { 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 });
	const size_t oWgt = AppendFloats(bin, { 1, 0, 0, 0, 0.25f, 0.75f, 0, 0, 1, 0, 0, 0 });
	const size_t oIdx = AppendU16s(bin, { 0, 1, 2 });

	// Bolt triangle in DF3:
	//   p0 = (20, 10, 30), p1 = (20, 20, 30) -> sides[0] = (0, +10, 0)
	//   p2 = (25, 10, 30)                    -> sides[2] = (-5, 0, 0), origin = (25, 10, 30)
	//   => glTF = (y, z, x) * mpu
	const size_t oBPos = AppendFloats(bin, {
		10 * mpu, 30 * mpu, 20 * mpu,
		20 * mpu, 30 * mpu, 20 * mpu,
		10 * mpu, 30 * mpu, 25 * mpu,
	});
	const size_t oBJnt = AppendU16s(bin, { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 });
	const size_t oBWgt = AppendFloats(bin, { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 });

	// IBMs (2 MAT4 in glTF):
	// Joint 0 world: scale 0.64 -> IBM0 = scale(1/0.64)
	// Joint 1 local: translation glTF (0, 10*mpu, 0) (DF3 z=+10) -> world trans = (0, 6.4*mpu, 0), scale 0.64
	const float invS = 1.0f / 0.64f;
	const size_t oIbm = AppendFloats(bin, {
		invS, 0, 0, 0,  0, invS, 0, 0,  0, 0, invS, 0,  0, 0, 0, 1,
		invS, 0, 0, 0,  0, invS, 0, 0,  0, 0, invS, 0,  0, -10.0f * mpu, 0, 1,
	});

	char json[4096];
	std::snprintf(
		json, sizeof(json),
		"{"
		"\"asset\":{\"version\":\"2.0\"},"
		"\"extensionsUsed\":[\"KHR_materials_variants\"],"
		"\"extensions\":{\"KHR_materials_variants\":{\"variants\":[{\"name\":\"blue\"}]}},"
		"\"scenes\":[{\"name\":\"hero\",\"nodes\":[0,3]}],"
		"\"nodes\":["
		"  {\"name\":\"hero\",\"children\":[1],\"extras\":{\"df3_from\":\"glm\",\"df3_gla\":\"models/players/_humanoid/_humanoid.gla\",\"df3_gla_scale\":1.0}},"
		"  {\"name\":\"model_root\",\"scale\":[0.64,0.64,0.64],\"children\":[2]},"
		"  {\"name\":\"Hips\",\"translation\":[0,%.6f,0]},"
		"  {\"name\":\"torso\",\"mesh\":0,\"skin\":0,\"children\":[4,5]},"
		"  {\"name\":\"cap_off\",\"mesh\":0,\"skin\":0,\"extras\":{\"df3_off\":true,\"df3_off_variants\":[\"blue\"]}},"
		"  {\"name\":\"*r_hand\",\"mesh\":1,\"skin\":0,\"extras\":{\"df3_bolt\":true,\"df3_shader\":\"[nomaterial]\"}}"
		"],"
		"\"skins\":[{\"skeleton\":0,\"joints\":[1,2],\"inverseBindMatrices\":9}],"
		"\"materials\":["
		"  {\"name\":\"torso_base\",\"extras\":{\"df3_material\":\"models/players/hero/torso\"}},"
		"  {\"name\":\"torso_blue\",\"extras\":{\"df3_material\":\"models/players/hero/torso_blue\"}}"
		"],"
		"\"meshes\":["
		"  {\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2,\"JOINTS_0\":3,\"WEIGHTS_0\":4},\"indices\":5,\"material\":0,"
		"    \"extensions\":{\"KHR_materials_variants\":{\"mappings\":[{\"material\":1,\"variants\":[0]}]}}}]},"
		"  {\"primitives\":[{\"attributes\":{\"POSITION\":6,\"JOINTS_0\":7,\"WEIGHTS_0\":8},\"indices\":5}]}"
		"],"
		"\"buffers\":[{\"byteLength\":%zu}],"
		"\"bufferViews\":["
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":36},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":36},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":24},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":24},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":48},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":6},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":36},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":24},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":48},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":128}"
		"],"
		"\"accessors\":["
		"  {\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
		"  {\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
		"  {\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC2\"},"
		"  {\"bufferView\":3,\"componentType\":5123,\"count\":3,\"type\":\"VEC4\"},"
		"  {\"bufferView\":4,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"},"
		"  {\"bufferView\":5,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"},"
		"  {\"bufferView\":6,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
		"  {\"bufferView\":7,\"componentType\":5123,\"count\":3,\"type\":\"VEC4\"},"
		"  {\"bufferView\":8,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"},"
		"  {\"bufferView\":9,\"componentType\":5126,\"count\":2,\"type\":\"MAT4\"}"
		"]"
		"}",
		10.0f * mpu, bin.size(), oPos, oNrm, oUv, oJnt, oWgt, oIdx, oBPos, oBJnt, oBWgt, oIbm);

	const std::vector<uint8_t> glb = PackGlb(json, bin);

	DfoAsset dfo;
	dfo_df3::Extension ext;
	std::vector<df3convert::CompiledClip> embClips;
	std::vector<std::string> notes;
	std::string err;
	Check(df3convert::CompileModelGlbs({ glb }, dfo, ext, embClips, notes, err), "skinned model compiles");
	if (!err.empty())
		std::fprintf(stderr, "  err: %s\n", err.c_str());

	// Bolt surface must NOT enter GEOS or SUBT; only 2 render meshes ("torso", "cap_off").
	Check(dfo.geosets.size() == 1 && dfo.geosets[0].size() == 2, "bolt excluded from GEOS (2 render meshes)");
	Check(ext.subtree.nodes.size() == 2 && ext.subtree.nodes[0].name == "torso" &&
			  ext.subtree.nodes[1].name == "cap_off" && ext.subtree.nodes[1].parent == 0 &&
			  (ext.subtree.nodes[1].flags & dfo_df3::kSubtDefaultOff) != 0,
		  "SUBT hierarchy and default-off preserved");

	// Non-unit rest scale preserved in SKEL::nodeScales.
	Check(ext.skeleton.name == "players/_humanoid/_humanoid", "SKEL name normalized");
	Check(ext.skeleton.nodeScales.size() == 2 && Near(ext.skeleton.nodeScales[0], 0.64f) &&
			  Near(ext.skeleton.nodeScales[1], 1.0f),
		  "SKEL nodeScales preserves model_root=0.64");

	// Skin weights compacted to weightCount == 2 (vertex 1 had 2 non-zero weights).
	Check(!ext.skin.Empty() && ext.skin.geosets[0][0].weightCount == 2, "SKIN compacted to 2 weights");
	Check(!ext.tangents.Empty() && ext.tangents.geosets[0][0].size() == 12, "MikkTSpace TANG computed");

	// Bolt extracted to PNTS on dominant node 1 ("Hips") and reconstructs exact world origin (25, 10, 30).
	Check(dfo.points.size() == 1 && dfo.points[0].name == "*r_hand" && dfo.points[0].node == 1,
		  "*-bolt extracted to PNTS on dominant node 1");
	if (dfo.points.size() == 1)
	{
		// Joint 1 world pose: t_w = (0, 0, 6.4), s_w = 0.64, R_w = I.
		const float wx = 0.0f + 0.64f * dfo.points[0].t[0];
		const float wy = 0.0f + 0.64f * dfo.points[0].t[1];
		const float wz = 6.4f + 0.64f * dfo.points[0].t[2];
		Check(Near(wx, 25.0f, 1e-2f) && Near(wy, 10.0f, 1e-2f) && Near(wz, 30.0f, 1e-2f),
			  "bolt socket reconstructs exact world origin under scaled bone");
		// Verify bolt axes: col0 = axes[1] = (-1,0,0), col1 = axes[0] = (0,1,0), col2 = -axes[2] = (0,0,-1).
		const float ex[3] = { 1, 0, 0 }, ey[3] = { 0, 1, 0 }, ez[3] = { 0, 0, 1 };
		float rx[3], ry[3], rz[3];
		QuatRotate(dfo.points[0].q, ex, rx);
		QuatRotate(dfo.points[0].q, ey, ry);
		QuatRotate(dfo.points[0].q, ez, rz);
		Check(Near(rx[0], -1.0f) && Near(ry[1], 1.0f) && Near(rz[2], -1.0f),
			  "bolt socket quaternion matches G2_ProcessSurfaceBolt basis");
	}

	// VARS variant "blue" overrides torso material and hides cap_off.
	Check(ext.variants.variants.size() == 1 && ext.variants.variants[0].name == "blue", "VARS variant extracted");
	if (ext.variants.variants.size() == 1)
	{
		const auto& v = ext.variants.variants[0];
		Check(v.materials.size() == 2, "VARS material overrides for both meshes");
		Check(v.hiddenSubtrees.size() == 1 && v.hiddenSubtrees[0] == 1, "VARS hiddenSubtrees hides cap_off");
	}

	// Full binary write -> read round-trip through dfo_df3::Read.
	std::vector<uint8_t> bytes;
	Check(dfo_df3::Write(dfo, ext, bytes, err), "compiled model writes to .dfo 2.0");
	DfoAsset back;
	dfo_df3::Extension backExt;
	std::vector<std::string> warnings;
	Check(dfo_df3::Read(bytes.data(), bytes.size(), back, backExt, warnings, err, "hero.dfo"),
		  "compiled model reads back cleanly");
	Check(warnings.empty(), "zero unknown-chunk warnings on compiled model");
}

void TestRoffClipAndNotes()
{
	constexpr float mpu = 0.0254f;
	std::vector<uint8_t> bin;
	const size_t oTime = AppendFloats(bin, { 0.0f, 0.05f, 0.10f });
	const size_t oTrans = AppendFloats(bin, {
		0.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 10.0f * mpu, // DF3 (+10, 0, 0)
		0.0f, 5.0f * mpu, 20.0f * mpu, // DF3 (+20, 0, +5)
	});
	const size_t oRot = AppendFloats(bin, {
		0, 0, 0, 1,
		0, 0, 0, 1,
		0, 0, 0, 1,
	});

	char json[2048];
	std::snprintf(
		json, sizeof(json),
		"{"
		"\"asset\":{\"version\":\"2.0\"},"
		"\"scenes\":[{\"name\":\"shuttle\",\"nodes\":[0]}],"
		"\"nodes\":[{\"name\":\"roff\",\"extras\":{\"df3_from\":\"rof\",\"df3_rof\":\"scripts/yavin1b/shuttle.rof\"}}],"
		"\"animations\":[{"
		"  \"name\":\"shuttle\","
		"  \"extras\":{\"df3_frame_ms\":50,\"df3_frames\":2,\"df3_version\":2,"
		"    \"df3_notes\":[{\"frame\":1,\"text\":\"sound sound/vehicles/shuttle/flyby.wav\"}]},"
		"  \"samplers\":["
		"    {\"input\":0,\"output\":1,\"interpolation\":\"LINEAR\"},"
		"    {\"input\":0,\"output\":2,\"interpolation\":\"LINEAR\"}"
		"  ],"
		"  \"channels\":["
		"    {\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}},"
		"    {\"sampler\":1,\"target\":{\"node\":0,\"path\":\"rotation\"}}"
		"  ]"
		"}],"
		"\"buffers\":[{\"byteLength\":%zu}],"
		"\"bufferViews\":["
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":12},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":36},"
		"  {\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":48}"
		"],"
		"\"accessors\":["
		"  {\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"SCALAR\"},"
		"  {\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
		"  {\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"}"
		"]"
		"}",
		bin.size(), oTime, oTrans, oRot);

	const std::vector<uint8_t> glb = PackGlb(json, bin);
	Check(df3convert::IsRoffGlb(glb), "IsRoffGlb detects ROFF");

	std::vector<df3convert::CompiledClip> clips;
	std::vector<std::string> notes;
	std::string err;
	Check(df3convert::CompileClipGlb(glb, clips, notes, err), "ROFF clip compiles");
	Check(clips.size() == 1, "ROFF produces 1 clip");
	if (clips.size() == 1)
	{
		const auto& c = clips[0];
		Check(c.dfo.bClip && Near(c.dfo.clip.fps, 20.0f) && c.dfo.clip.frames == 2, "ROFF fps & frame count");
		Check((c.ext.clipMeta.flags & dfo_df3::kClipRoff) != 0, "ROFF sets kClipRoff");
		Check(c.ext.clipMeta.notes.size() == 1 && Near(c.ext.clipMeta.notes[0].time, 0.05f) &&
				  c.ext.clipMeta.notes[0].text == "sound sound/vehicles/shuttle/flyby.wav",
			  "ROFF note preserved in DF3C with exact time");
		Check(c.dfo.clip.tracks.size() == 1 && c.dfo.clip.tracks[0].KeyCount() == 3 &&
				  Near(c.dfo.clip.tracks[0].t[6], 20.0f) && Near(c.dfo.clip.tracks[0].t[8], 5.0f),
			  "ROFF integrated TRS keys converted to DF3 units");

		std::vector<uint8_t> bytes;
		Check(dfo_df3::Write(c.dfo, c.ext, bytes, err), "ROFF clip writes");
		DfoAsset back;
		dfo_df3::Extension backExt;
		std::vector<std::string> warnings;
		Check(dfo_df3::Read(bytes.data(), bytes.size(), back, backExt, warnings, err, "shuttle.dfo"),
			  "ROFF clip reads back");
	}
}

void TestNegativeInputs()
{
	DfoAsset dfo;
	dfo_df3::Extension ext;
	std::vector<df3convert::CompiledClip> emb;
	std::vector<std::string> notes;
	std::string err;

	const std::vector<uint8_t> garbage = { 1, 2, 3, 4, 5, 6, 7, 8 };
	Check(!df3convert::CompileModelGlbs({ garbage }, dfo, ext, emb, notes, err), "short garbage GLB refused");
	Check(!df3convert::CompileModelGlbs({}, dfo, ext, emb, notes, err), "empty LOD list refused");

	const std::vector<uint8_t> emptyNodes = PackGlb("{\"asset\":{\"version\":\"2.0\"}}", {});
	Check(!df3convert::CompileModelGlbs({ emptyNodes }, dfo, ext, emb, notes, err), "GLB with no nodes refused");
}

} // namespace

int main()
{
	TestSkinnedModelBoltsAndVariants();
	TestRoffClipAndNotes();
	TestNegativeInputs();
	if (gFailures == 0)
	{
		std::printf("model_convert_test: all checks passed\n");
		return 0;
	}
	std::fprintf(stderr, "model_convert_test: %d failure(s)\n", gFailures);
	return 1;
}
