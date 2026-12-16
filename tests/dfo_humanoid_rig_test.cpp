/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// MDL-15 & MDL-16 unit tests:
//   1. dfo_df3::kSkelCanonicalAxes round-trip and rejection of unknown SKEL flags.
//   2. df3convert::CompileModelGlb Empty-node bolt (*r_hand + df3_bolt) and
//      df3_canonical_axes compilation into PNTS + SKEL.flags.
//   3. Full validation of data/shared/model/players/df3_humanoid/model.dfo when
//      present (99 bones, 46 bolts, 9 submeshes, L/R mirror symmetry, standing
//      height 72u, EvaluatePoint, and MDL-14 GPU VBO/IBO packing <= 256 bones).
//   4. MDL-16 validation of retargeted .clips/*.dfo (shared + per-map cutscene)
//      against legacy _humanoid clips: exact timing/loopFrame/flags preservation,
//      zero unmatched tracks on 99-bone skeleton, kSkelCanonicalAxes, grounded
//      feet, and < 1 deg weapon blade orientation error vs rhang_tag_bone.

#include "src/asset/dfo.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_df3.h"
#include "src/asset/dfo_runtime.h"
#include "src/render/vulkan/tr_dfo_vbo_pack.h"
#include "tools/convert/model_compile.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace
{

int gFails = 0;

void Check(bool cond, const char* msg)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++gFails;
	}
}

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

void TestSkelCanonicalAxesFlag()
{
	Df2Dfo dfo;
	dfo_df3::InitModelDefaults(dfo);
	Df2DfoNode n;
	n.name = "model_root";
	n.parent = -1;
	dfo.nodes.push_back(n);

	dfo_df3::Extension ext;
	ext.skeleton.name = "players/df3_humanoid/df3_humanoid";
	ext.skeleton.scale = 1.0f;
	ext.skeleton.flags = dfo_df3::kSkelCanonicalAxes;

	std::vector<uint8_t> bytes;
	std::string err;
	Check(dfo_df3::Write(dfo, ext, bytes, err), "Write with kSkelCanonicalAxes succeeds");

	Df2Dfo dfo2;
	dfo_df3::Extension ext2;
	std::vector<std::string> warnings;
	Check(dfo_df3::Read(bytes.data(), bytes.size(), dfo2, ext2, warnings, err, "mem"),
		  "Read with kSkelCanonicalAxes succeeds");
	Check(ext2.skeleton.flags == dfo_df3::kSkelCanonicalAxes, "kSkelCanonicalAxes flag preserved on round-trip");

	// Unknown SKEL flag bit must be refused loudly.
	ext.skeleton.flags = dfo_df3::kSkelCanonicalAxes | (1u << 1);
	bytes.clear();
	Check(!dfo_df3::Write(dfo, ext, bytes, err), "Unknown SKEL flag bit rejected");
}

void TestEmptyBoltAndCanonicalAxesCompile()
{
	// Minimal skinned triangle on 2 bones (root at 0, hand at glTF (0.5, 1.0, 0.0) m)
	// with Empty bolt "*r_hand" child of hand at local glTF (0.0, 0.0, 0.1) m.
	std::vector<uint8_t> bin;
	// 0: 3 positions (36B)
	const float pos[9] = { 0.0f, 0.0f, 0.0f, 0.1f, 0.0f, 0.0f, 0.0f, 0.1f, 0.0f };
	for (float f : pos)
		AppendF32(bin, f);
	// 36: 3 normals (36B)
	const float nrm[9] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f };
	for (float f : nrm)
		AppendF32(bin, f);
	// 72: 3 uvs (24B)
	const float uv[6] = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f };
	for (float f : uv)
		AppendF32(bin, f);
	// 96: 3 JOINTS_0 u16x4 (24B) -> all joint 1
	for (int v = 0; v < 3; ++v)
	{
		uint16_t j[4] = { 1, 0, 0, 0 };
		const uint8_t* p = reinterpret_cast<const uint8_t*>(j);
		bin.insert(bin.end(), p, p + 8);
	}
	// 120: 3 WEIGHTS_0 f32x4 (48B) -> (1,0,0,0)
	for (int v = 0; v < 3; ++v)
	{
		AppendF32(bin, 1.0f);
		AppendF32(bin, 0.0f);
		AppendF32(bin, 0.0f);
		AppendF32(bin, 0.0f);
	}
	// 168: 3 indices u16 (6B + 2B pad = 8B)
	for (uint16_t idx : { (uint16_t)0, (uint16_t)1, (uint16_t)2 })
	{
		bin.push_back((uint8_t)(idx & 0xFF));
		bin.push_back((uint8_t)(idx >> 8));
	}
	bin.push_back(0);
	bin.push_back(0);

	const std::string json =
		"{"
		"\"asset\":{\"version\":\"2.0\"},"
		"\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
		"\"nodes\":["
		"  {\"name\":\"Armature\",\"children\":[1,4],\"extras\":{\"df3_gla\":\"players/df3_humanoid/df3_humanoid\",\"df3_canonical_axes\":true}},"
		"  {\"name\":\"model_root\",\"children\":[2]},"
		"  {\"name\":\"WeaponHand_R\",\"translation\":[0.5,1.0,0.0],\"children\":[3]},"
		"  {\"name\":\"*r_hand\",\"translation\":[0.0,0.0,0.254],\"extras\":{\"df3_bolt\":true}},"
		"  {\"name\":\"mesh0\",\"mesh\":0,\"skin\":0}"
		"],"
		"\"skins\":[{\"joints\":[1,2]}],"
		"\"materials\":[{\"name\":\"models/test/mat\"}],"
		"\"meshes\":[{\"name\":\"mesh0\",\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2,\"JOINTS_0\":3,\"WEIGHTS_0\":4},\"indices\":5,\"material\":0}]}],"
		"\"buffers\":[{\"byteLength\":" +
		std::to_string(bin.size()) +
		"}],"
		"\"bufferViews\":["
		"  {\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},"
		"  {\"buffer\":0,\"byteOffset\":36,\"byteLength\":36},"
		"  {\"buffer\":0,\"byteOffset\":72,\"byteLength\":24},"
		"  {\"buffer\":0,\"byteOffset\":96,\"byteLength\":24},"
		"  {\"buffer\":0,\"byteOffset\":120,\"byteLength\":48},"
		"  {\"buffer\":0,\"byteOffset\":168,\"byteLength\":6}"
		"],"
		"\"accessors\":["
		"  {\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
		"  {\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
		"  {\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC2\"},"
		"  {\"bufferView\":3,\"componentType\":5123,\"count\":3,\"type\":\"VEC4\"},"
		"  {\"bufferView\":4,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"},"
		"  {\"bufferView\":5,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}"
		"]"
		"}";

	const std::vector<uint8_t> glb = PackGlb(json, bin);
	Df2Dfo dfo;
	dfo_df3::Extension ext;
	std::vector<df3convert::CompiledClip> clips;
	std::vector<std::string> notes;
	std::string err;
	df3convert::ModelCompileOptions opt;
	opt.optimizeMeshes = false;

	Check(df3convert::CompileModelGlbs({ glb }, dfo, ext, clips, notes, err, opt),
		  "CompileModelGlbs accepts Empty bolt + df3_canonical_axes");
	Check(ext.skeleton.flags == dfo_df3::kSkelCanonicalAxes, "Compiled model sets kSkelCanonicalAxes");
	Check(ext.skeleton.name == "players/df3_humanoid/df3_humanoid", "Compiled model preserves df3_gla from Armature node");
	Check(dfo.points.size() == 1, "Empty bolt node extracted into PNTS");
	if (dfo.points.size() == 1)
	{
		Check(dfo.points[0].name == "*r_hand", "Bolt name is *r_hand");
		Check(dfo.points[0].node == 1, "Bolt attached to WeaponHand_R (joint 1)");
		// glTF local +0.254m along +Z -> DF3 +10.0u along +X forward.
		Check(std::fabs(dfo.points[0].t[0] - 10.0f) < 1e-3f && std::fabs(dfo.points[0].t[1]) < 1e-3f &&
				  std::fabs(dfo.points[0].t[2]) < 1e-3f,
			  "Empty bolt local offset converts cleanly to DF3 (+10u along +X)");
	}
}

void TestCompiledDf3HumanoidDfo(const char* path)
{
	std::ifstream f(path, std::ios::binary);
	if (!f)
		return; // data/ is outside git; skip cleanly on data-less checkouts.

	const std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	dfo_rt::DfoModel model;
	std::vector<std::string> warnings;
	std::string err;
	Check(dfo_rt::DfoModel::LoadFromBytes(bytes.data(), bytes.size(), model, warnings, err, path),
		  "df3_humanoid/model.dfo loads cleanly");
	Check(warnings.empty(), "df3_humanoid/model.dfo loads with 0 warnings");
	Check(model.dfo.nodes.size() == 99, "df3_humanoid has exactly 99 bones");
	Check(model.dfo.points.size() == 46, "df3_humanoid has exactly 46 bolts");
	Check(model.ext.subtree.nodes.size() == 9, "df3_humanoid has 9 canonical dismemberment submeshes");
	Check(model.ext.skeleton.name == "players/df3_humanoid/df3_humanoid", "df3_humanoid skeleton name matches");
	Check((model.ext.skeleton.flags & dfo_df3::kSkelCanonicalAxes) != 0, "df3_humanoid carries kSkelCanonicalAxes");

	// Root & Motion must carry exact identity quaternion (0, 0, 0, 1) in DF3 space.
	Check(model.dfo.nodes[0].name == "model_root" &&
			  std::fabs(model.dfo.nodes[0].q[0]) < 1e-4f && std::fabs(model.dfo.nodes[0].q[1]) < 1e-4f &&
			  std::fabs(model.dfo.nodes[0].q[2]) < 1e-4f && std::fabs(std::fabs(model.dfo.nodes[0].q[3]) - 1.0f) < 1e-4f,
		  "model_root has exact identity quaternion in DF3 space");
	Check(model.dfo.nodes[1].name == "Motion" &&
			  std::fabs(model.dfo.nodes[1].q[0]) < 1e-4f && std::fabs(model.dfo.nodes[1].q[1]) < 1e-4f &&
			  std::fabs(model.dfo.nodes[1].q[2]) < 1e-4f && std::fabs(std::fabs(model.dfo.nodes[1].q[3]) - 1.0f) < 1e-4f,
		  "Motion has exact identity quaternion in DF3 space");

	// Parent-before-child topological ordering check.
	bool topoOk = true;
	for (size_t i = 0; i < model.dfo.nodes.size(); ++i)
	{
		if (model.dfo.nodes[i].parent >= (int32_t)i)
			topoOk = false;
	}
	Check(topoOk, "All 99 bones are parent-before-child ordered");

	// Rest pose world coordinates & L/R symmetry check in DF3 (+X fwd, +Y left, +Z up).
	std::vector<dfo_anim::BonePose> local;
	std::vector<dfo_anim::Mat3x4> world;
	dfo_anim::FillRestPose(model.skeleton, local);
	dfo_anim::ComputeWorldMatrices(model.skeleton, local, world);

	std::map<std::string, size_t> byName;
	for (size_t i = 0; i < model.dfo.nodes.size(); ++i)
		byName[model.dfo.nodes[i].name] = i;

	// Verify exact L/R symmetry (x_L == x_R, y_L == -y_R, z_L == z_R in DF3 space).
	int symPairs = 0;
	for (const auto& kv : byName)
	{
		std::string rName;
		if (kv.first.rfind("Left", 0) == 0)
			rName = "Right" + kv.first.substr(4);
		else if (kv.first.size() > 2 && kv.first.compare(kv.first.size() - 2, 2, "_L") == 0)
			rName = kv.first.substr(0, kv.first.size() - 2) + "_R";
		else
			continue;
		auto rit = byName.find(rName);
		Check(rit != byName.end(), ("Missing mirror bone for " + kv.first).c_str());
		if (rit == byName.end())
			continue;
		const auto& wl = world[kv.second];
		const auto& wr = world[rit->second];
		const float dx = std::fabs(wl.m[3] - wr.m[3]);
		const float dy = std::fabs(wl.m[7] + wr.m[7]);
		const float dz = std::fabs(wl.m[11] - wr.m[11]);
		Check(dx < 0.05f && dy < 0.05f && dz < 0.05f, ("L/R symmetry on " + kv.first).c_str());
		++symPairs;
	}
	Check(symPairs == 41, "All 41 L/R bone pairs verified symmetric");

	// Standing height ~72u (Z in [0..73u]).
	Check(model.dfo.boundsMin[2] >= -1.0f && model.dfo.boundsMin[2] <= 2.0f, "Feet rest at Z ~ 0");
	Check(model.dfo.boundsMax[2] >= 70.0f && model.dfo.boundsMax[2] <= 74.0f, "Standing height ~72u (1.83m)");

	// Key bolt evaluation in DF3 canonical space.
	const Df2DfoPoint* headEyes = nullptr;
	const Df2DfoPoint* rHand = nullptr;
	for (const auto& pt : model.dfo.points)
	{
		if (pt.name == "*head_eyes")
			headEyes = &pt;
		else if (pt.name == "*r_hand")
			rHand = &pt;
	}
	Check(headEyes != nullptr && rHand != nullptr, "Key bolts *head_eyes and *r_hand present");
	if (headEyes)
	{
		dfo_anim::Mat3x4 m;
		dfo_anim::EvaluatePoint(*headEyes, world, m);
		// Eyes must be forward (+X > 3u), centered (|Y| < 0.5u), and at ~67u height.
		Check(m.m[3] > 3.0f && std::fabs(m.m[7]) < 0.5f && m.m[11] > 65.0f && m.m[11] < 69.0f,
			  "*head_eyes evaluates to canonical DF3 (+X forward, ~67u height)");
	}
	if (rHand)
	{
		dfo_anim::Mat3x4 m;
		dfo_anim::EvaluatePoint(*rHand, world, m);
		// Right hand in A-pose sits on -Y side (y < -20u) and waist/hip height (~40..45u).
		Check(m.m[7] < -20.0f && m.m[11] > 38.0f && m.m[11] < 48.0f,
			  "*r_hand evaluates to canonical DF3 right A-pose palm");
	}

	// Verify MDL-14 GPU VBO/IBO packer succeeds with maxBones = 256.
	DfoPackedGpuModel packed;
	Check(DfoPackModelGeometry(model, 256u, packed), "DfoPackModelGeometry packs df3_humanoid cleanly");
	Check(packed.isSkinned && packed.totalVertices > 3000 && !packed.indices.empty(),
		  "Packed df3_humanoid VBO/IBO non-empty and skinned");
}

bool ReadFileBytes(const std::filesystem::path& p, std::vector<uint8_t>& out)
{
	std::ifstream f(p, std::ios::binary);
	if (!f)
		return false;
	out.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
	return !out.empty();
}

void TestRetargetedDf3Clips(const char* modelPathStr)
{
	namespace fs = std::filesystem;
	const fs::path modelPath(modelPathStr);
	const fs::path df3ClipsDir = modelPath.parent_path() / "df3_humanoid.clips";
	const fs::path legacyClipsDir = modelPath.parent_path().parent_path() / "_humanoid" / "_humanoid.clips";
	if (!fs::is_directory(df3ClipsDir) || !fs::is_directory(legacyClipsDir))
		return; // data/ is outside git; skip cleanly if clips are not built yet.

	std::vector<uint8_t> modelBytes;
	if (!ReadFileBytes(modelPath, modelBytes))
		return;
	dfo_rt::DfoModel model;
	std::vector<std::string> warnings;
	std::string err;
	Check(dfo_rt::DfoModel::LoadFromBytes(modelBytes.data(), modelBytes.size(), model, warnings, err, modelPathStr),
		  "MDL-16: load df3_humanoid/model.dfo");

	const char* keyClips[] = {
		"both_stand1.dfo",
		"both_stand2.dfo",
		"both_run1.dfo",
		"both_runback1.dfo",
		"both_a1_t__b_.dfo",
		"both_crouch1.dfo",
		"both_death1.dfo",
	};

	const int idxRoot = model.skeleton.FindBone("model_root");
	const int idxLeftFoot = model.skeleton.FindBone("LeftFoot");
	const int idxWeaponR = model.skeleton.FindBone("WeaponHand_R");
	Check(idxRoot == 0 && idxLeftFoot >= 0 && idxWeaponR >= 0, "MDL-16: target skeleton key bones resolved");

	for (const char* fname : keyClips)
	{
		const fs::path newPath = df3ClipsDir / fname;
		const fs::path oldPath = legacyClipsDir / fname;
		if (!fs::is_regular_file(oldPath))
			continue;

		std::vector<uint8_t> newBytes, oldBytes;
		Check(ReadFileBytes(newPath, newBytes), (std::string("MDL-16: read retargeted ") + fname).c_str());
		if (newBytes.empty() || !ReadFileBytes(oldPath, oldBytes))
			continue;

		Df2Dfo newRaw, oldRaw;
		dfo_df3::Extension newExt, oldExt;
		std::vector<std::string> wNew, wOld;
		const std::string newPathStr = newPath.string();
		const std::string oldPathStr = oldPath.string();
		Check(dfo_df3::Read(newBytes.data(), newBytes.size(), newRaw, newExt, wNew, err, newPathStr.c_str()),
			  (std::string("MDL-16: dfo_df3::Read ") + fname).c_str());
		Check(wNew.empty(), (std::string("MDL-16: 0 warnings on ") + fname).c_str());
		Check(dfo_df3::Read(oldBytes.data(), oldBytes.size(), oldRaw, oldExt, wOld, err, oldPathStr.c_str()),
			  (std::string("MDL-16: read legacy ") + fname).c_str());

		// SKEL canonical axes & name.
		Check((newExt.skeleton.flags & dfo_df3::kSkelCanonicalAxes) != 0,
			  (std::string("MDL-16: kSkelCanonicalAxes set on ") + fname).c_str());
		Check(newExt.skeleton.name == "players/df3_humanoid/df3_humanoid",
			  (std::string("MDL-16: SKEL name set on ") + fname).c_str());

		dfo_anim::Clip newClip, oldClip;
		Check(dfo_anim::Clip::FromDfo(newRaw, newExt, newClip, err),
			  (std::string("MDL-16: Clip::FromDfo ") + fname).c_str());
		Check(dfo_anim::Clip::FromDfo(oldRaw, oldExt, oldClip, err),
			  (std::string("MDL-16: legacy Clip::FromDfo ") + fname).c_str());

		// Exact timing, frame count, loopFrame, backwards flag, and duration preservation.
		Check(newClip.name == oldClip.name, (std::string("MDL-16: clip name matches ") + fname).c_str());
		Check(newClip.frames == oldClip.frames, (std::string("MDL-16: frames match ") + fname).c_str());
		Check(std::fabs(newClip.fps - oldClip.fps) < 1e-4f, (std::string("MDL-16: fps matches ") + fname).c_str());
		Check(newClip.loopFrame == oldClip.loopFrame, (std::string("MDL-16: loopFrame matches ") + fname).c_str());
		Check(newClip.flags == oldClip.flags, (std::string("MDL-16: DF3C flags match ") + fname).c_str());
		Check(std::fabs(newClip.duration - oldClip.duration) < 1e-4f,
			  (std::string("MDL-16: duration matches ") + fname).c_str());

		// Bind strictly by bone name onto 99-bone df3_humanoid skeleton: zero unmatched tracks.
		const dfo_anim::ClipBinding binding = dfo_anim::ClipBinding::Bind(newClip, model.skeleton);
		Check(binding.unmatchedTracks == 0 && binding.matchedBones >= 40,
			  (std::string("MDL-16: ClipBinding clean on ") + fname).c_str());

		// Sample clip at start and mid-clip; verify finite world matrices, root Z = -24u,
		// grounded left foot in standing clips, and < 1 deg weapon blade alignment vs legacy.
		dfo_anim::Skeleton oldSkel;
		Check(dfo_anim::Skeleton::FromDfo(oldRaw, oldExt, oldSkel, err), "MDL-16: build legacy skeleton");
		const dfo_anim::ClipBinding oldBinding = dfo_anim::ClipBinding::Bind(oldClip, oldSkel);
		const int oldWeaponR = oldSkel.FindBone("rhang_tag_bone");

		const float evalT = (newClip.duration > 0.0f) ? (newClip.duration * 0.5f) : 0.0f;
		std::vector<dfo_anim::BonePose> newLocal, oldLocal;
		std::vector<dfo_anim::Mat3x4> newWorld, oldWorld;
		dfo_anim::FillRestPose(model.skeleton, newLocal);
		dfo_anim::SampleClip(newClip, binding, model.skeleton, evalT, newLocal, newClip.IsLooping());
		dfo_anim::ComputeWorldMatrices(model.skeleton, newLocal, newWorld);

		dfo_anim::FillRestPose(oldSkel, oldLocal);
		dfo_anim::SampleClip(oldClip, oldBinding, oldSkel, evalT, oldLocal, oldClip.IsLooping());
		dfo_anim::ComputeWorldMatrices(oldSkel, oldLocal, oldWorld);

		bool allFinite = true;
		for (const auto& m : newWorld)
		{
			for (float v : m.m)
			{
				if (!std::isfinite(v))
					allFinite = false;
			}
		}
		Check(allFinite, (std::string("MDL-16: all world matrices finite on ") + fname).c_str());
		Check(std::fabs(newWorld[(size_t)idxRoot].m[11] - oldWorld[0].m[11]) < 0.05f,
			  (std::string("MDL-16: model_root Z preserved on ") + fname).c_str());

		if (std::string(fname) == "both_stand1.dfo" || std::string(fname) == "both_stand2.dfo")
		{
			const float lfZ = newWorld[(size_t)idxLeftFoot].m[11];
			Check(lfZ > -21.5f && lfZ < -19.5f,
				  (std::string("MDL-16: standing LeftFoot grounded near -20.5u on ") + fname).c_str());
		}

		if (oldWeaponR >= 0 && idxWeaponR >= 0)
		{
			// Compare blade +Z axis (column 2 of world 3x4) between legacy rhang_tag_bone and WeaponHand_R.
			const auto& om = oldWorld[(size_t)oldWeaponR];
			const auto& nm = newWorld[(size_t)idxWeaponR];
			const float ox = om.m[2], oy = om.m[6], oz = om.m[10];
			const float nx = nm.m[2], ny = nm.m[6], nz = nm.m[10];
			const float ol = std::sqrt(ox * ox + oy * oy + oz * oz);
			const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
			const float dot = (ol > 1e-6f && nl > 1e-6f) ? ((ox * nx + oy * ny + oz * nz) / (ol * nl)) : 0.0f;
			Check(dot > 0.9998f, (std::string("MDL-16: WeaponHand_R blade axis < 1 deg error on ") + fname).c_str());
		}
	}

	// Verify per-map cutscene library retargeting (e.g. df3_humanoid_yavin1).
	const fs::path dataRoot = modelPath.parent_path().parent_path().parent_path().parent_path().parent_path();
	const fs::path yavinDir = dataRoot / "ja" / "model" / "players" / "df3_humanoid_yavin1" / "df3_humanoid_yavin1.clips";
	if (fs::is_directory(yavinDir))
	{
		int yavinCount = 0;
		for (const auto& entry : fs::directory_iterator(yavinDir))
		{
			if (entry.path().extension() != ".dfo")
				continue;
			++yavinCount;
			if (yavinCount == 1)
			{
				std::vector<uint8_t> cb;
				Check(ReadFileBytes(entry.path(), cb), "MDL-16: read yavin1 cutscene clip");
				dfo_anim::Clip c;
				std::vector<std::string> cw;
				const std::string clipPathStr = entry.path().string();
				Check(dfo_anim::Clip::FromBytes(cb.data(), cb.size(), c, cw, err, clipPathStr.c_str()),
					  "MDL-16: parse yavin1 cutscene clip");
				const dfo_anim::ClipBinding cbBind = dfo_anim::ClipBinding::Bind(c, model.skeleton);
				Check(cbBind.unmatchedTracks == 0 && cbBind.matchedBones >= 30,
					  "MDL-16: yavin1 cutscene clip binds cleanly to 99-bone df3_humanoid");
			}
		}
		Check(yavinCount >= 5, "MDL-16: df3_humanoid_yavin1 has retargeted cutscene clips");
	}
}

} // namespace

int main(int argc, char** argv)
{
	TestSkelCanonicalAxesFlag();
	TestEmptyBoltAndCanonicalAxesCompile();
	if (argc > 1 && argv[1] && argv[1][0])
	{
		TestCompiledDf3HumanoidDfo(argv[1]);
		TestRetargetedDf3Clips(argv[1]);
	}

	if (gFails != 0)
	{
		std::fprintf(stderr, "dfo_humanoid_rig_test: %d failure(s)\n", gFails);
		return 1;
	}
	std::printf("dfo_humanoid_rig_test: all checks passed\n");
	return 0;
}
