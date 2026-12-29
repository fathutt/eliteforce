/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for shared .dfo 2.0 container (src/asset/dfo.{h,cpp}) and DF3
// profile ("DF3"\x01) extension chunks (src/asset/dfo_df3.{h,cpp}), MDL-13.

#include "src/asset/dfo.h"
#include "src/asset/dfo_df3.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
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

DfoAsset MakeSampleModel()
{
	DfoAsset d;
	dfo_df3::InitModelDefaults(d);
	d.compilerVersion = 3;
	d.sourceHash = 0x1122334455667788ULL;
	d.radius = 42.0f;
	d.insertOffset[0] = 0.0f;
	d.insertOffset[1] = 0.0f;
	d.insertOffset[2] = 0.0f;
	d.materials = { "models/players/kyle/torso", "models/players/kyle/head" };

	DfoNode root;
	root.name = "Hips";
	root.parent = -1;
	root.t[2] = 36.0f;

	DfoNode spine;
	spine.name = "Spine";
	spine.parent = 0;
	spine.t[2] = 12.0f;
	// 90 deg around Z
	spine.q[2] = 0.70710678f;
	spine.q[3] = 0.70710678f;
	spine.bFrame = true;
	spine.ft[1] = 1.5f;
	spine.pivot[2] = 2.0f;

	DfoNode arm;
	arm.name = "RightArm";
	arm.parent = 1;
	arm.t[0] = 8.0f;

	d.nodes = { root, spine, arm };

	DfoMesh m0;
	m0.name = "torso";
	m0.node = 1;
	m0.radius = 20.0f;
	m0.positions = { 0.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 0.0f, 10.0f, 5.0f };
	m0.normals = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f };
	m0.uvs = { 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f };
	DfoSurface s0;
	s0.material = 0;
	s0.indices = { 0, 1, 2 };
	m0.surfaces.push_back(s0);

	DfoMesh m1;
	m1.name = "head";
	m1.node = 1;
	m1.radius = 8.0f;
	m1.positions = { 0.0f, 0.0f, 12.0f, 4.0f, 0.0f, 12.0f, 0.0f, 4.0f, 16.0f };
	m1.normals = { 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 0.0f };
	m1.uvs = { 0.0f, 0.0f, 0.5f, 0.0f, 0.0f, 0.5f };
	DfoSurface s1;
	s1.material = 1;
	s1.indices = { 0, 1, 2 };
	m1.surfaces.push_back(s1);

	d.geosets.push_back({ m0, m1 });

	DfoPoint pt;
	pt.name = "*r_hand";
	pt.node = 2;
	pt.t[0] = 12.0f;
	d.points.push_back(pt);

	return d;
}

dfo_df3::Extension MakeSampleModelExt(const DfoAsset& d)
{
	dfo_df3::Extension ext;

	// Identity IBMs for all 3 nodes.
	ext.skin.inverseBindMatrices.assign(d.nodes.size() * 16, 0.0f);
	for (size_t n = 0; n < d.nodes.size(); ++n)
	{
		ext.skin.inverseBindMatrices[n * 16 + 0] = 1.0f;
		ext.skin.inverseBindMatrices[n * 16 + 5] = 1.0f;
		ext.skin.inverseBindMatrices[n * 16 + 10] = 1.0f;
		ext.skin.inverseBindMatrices[n * 16 + 15] = 1.0f;
	}
	dfo_df3::MeshSkin ms0;
	ms0.weightCount = 2;
	ms0.joints = { 0, 1, 1, 2, 0, 2 };
	ms0.weights = { 0.75f, 0.25f, 0.6f, 0.4f, 0.5f, 0.5f };

	dfo_df3::MeshSkin ms1;
	ms1.weightCount = 0; // unskinned / rigid head

	ext.skin.geosets.push_back({ ms0, ms1 });

	// Tangents on mesh 0, omitted on mesh 1.
	std::vector<float> t0 = {
		1.0f, 0.0f, 0.0f, 1.0f,
		1.0f, 0.0f, 0.0f, -1.0f,
		0.0f, 1.0f, 0.0f, 1.0f
	};
	ext.tangents.geosets.push_back({ t0, {} });

	// Submesh dismemberment hierarchy.
	dfo_df3::SubtreeNode subTorso;
	subTorso.name = "torso";
	subTorso.parent = -1;
	subTorso.flags = 0;
	subTorso.dominantNode = 1;

	dfo_df3::SubtreeNode subHead;
	subHead.name = "head";
	subHead.parent = 0;
	subHead.flags = dfo_df3::kSubtDefaultOff | dfo_df3::kSubtNoDescendants;
	subHead.dominantNode = 1;

	ext.subtree.nodes = { subTorso, subHead };

	ext.skeleton.name = "models/players/_humanoid";
	ext.skeleton.scale = 0.8f;

	return ext;
}

DfoAsset MakeSampleClip()
{
	DfoAsset d;
	dfo_df3::InitClipDefaults(d);
	d.compilerVersion = 5;
	d.sourceHash = 0xCAFEBABE12345678ULL;

	DfoNode root;
	root.name = "Hips";
	root.parent = -1;
	DfoNode arm;
	arm.name = "RightArm";
	arm.parent = 0;
	arm.t[0] = 8.0f;
	d.nodes = { root, arm };

	d.clip.name = "both_attack1";
	d.clip.fps = 20.0f;
	d.clip.frames = 3;
	d.clip.joints = 2;
	d.clip.markers.push_back({ 0.05f, "blade_damage_on" });

	DfoTrack tr;
	tr.node = 1;
	tr.times = { 0.0f, 0.05f, 0.10f };
	tr.t = { 8.0f, 0.0f, 0.0f, 9.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f };
	tr.q = { 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.70710678f, 0.70710678f, 0.0f, 0.0f, 1.0f, 0.0f };
	tr.scales = { 1.0f, 1.25f, 1.5f };
	d.clip.tracks.push_back(tr);

	return d;
}

void TestBaseContainer()
{
	const DfoAsset model = MakeSampleModel();
	std::vector<uint8_t> bytes;
	std::string err;
	Check(df2Dfo_Write(model, bytes, err), "base model writes");
	Check(bytes.size() >= 16 && bytes[0] == 'D' && bytes[1] == 'F' && bytes[2] == 'O' && bytes[3] == 0,
		  "magic is DFO\\0");
	Check((bytes[4] | (bytes[5] << 8)) == DF2DFO_MAJOR && (bytes[6] | (bytes[7] << 8)) == DF2DFO_MINOR,
		  "version is 2.0");
	Check(bytes[12] == 'D' && bytes[13] == 'F' && bytes[14] == '3' && bytes[15] == 1,
		  "header bytes 12..15 carry DF3\\x01");

	DfoAsset back;
	Check(df2Dfo_Read(bytes.data(), bytes.size(), back, err, DF2DFO_PROFILE_DF3, DF2DFO_PROFILE_REV),
		  "base model reads with DF3 profile filter");
	std::vector<uint8_t> again;
	Check(df2Dfo_Write(back, again, err) && again == bytes, "round-trip is byte-identical");

	// Fast INFO check.
	uint32_t ver = 0;
	uint64_t hash = 0;
	Check(dfo_df3::ReadInfo(bytes.data(), bytes.size(), ver, hash) && ver == 3 && hash == 0x1122334455667788ULL,
		  "ReadInfo reads compilerVersion and sourceHash");
	Check(!df2Dfo_ReadInfo(bytes.data(), bytes.size(), ver, hash, DF2DFO_PROFILE_DF2, 1),
		  "ReadInfo refuses mismatched profile");

	// Every truncated prefix is refused.
	int cutsRead = 0;
	for (size_t n = 0; n < bytes.size(); ++n)
	{
		DfoAsset cut;
		if (df2Dfo_Read(bytes.data(), n, cut, err))
			++cutsRead;
	}
	Check(cutsRead == 0, "no truncated prefix of .dfo reads");

	// 1.x version refused with recompile message.
	std::vector<uint8_t> v1 = bytes;
	v1[4] = 1;
	v1[5] = 0;
	v1[6] = 2;
	v1[7] = 0;
	Check(!df2Dfo_Read(v1.data(), v1.size(), back, err) && err.find("recompile") != std::string::npos,
		  "1.x .dfo refused with recompile error");

	// Future major version refused.
	std::vector<uint8_t> v3 = bytes;
	v3[4] = 3;
	Check(!df2Dfo_Read(v3.data(), v3.size(), back, err), "major 3 refused");

	// Zeroed profile refused.
	std::vector<uint8_t> zeroProf = bytes;
	zeroProf[12] = zeroProf[13] = zeroProf[14] = zeroProf[15] = 0;
	Check(!df2Dfo_Read(zeroProf.data(), zeroProf.size(), back, err) && err.find("profile") != std::string::npos,
		  "zero profile refused");

	// Foreign profile ("DF2") reads without filter, refused by DF3 loader.
	DfoAsset df2 = model;
	df2.profile = DF2DFO_PROFILE_DF2;
	df2.profileRev = 1;
	std::vector<uint8_t> df2Bytes;
	Check(df2Dfo_Write(df2, df2Bytes, err), "DF2 profile writes via base writer");
	Check(df2Dfo_Read(df2Bytes.data(), df2Bytes.size(), back, err) && back.profile == "DF2",
		  "generic reader parses DF2 profile");
	dfo_df3::Extension ext;
	std::vector<std::string> warnings;
	Check(!dfo_df3::Read(df2Bytes.data(), df2Bytes.size(), back, ext, warnings, err) &&
			  err.find("DF2") != std::string::npos,
		  "dfo_df3::Read refuses DF2 profile loudly");

	// Newer DF3 profile revision refused.
	DfoAsset rev2 = model;
	rev2.profileRev = 2;
	std::vector<uint8_t> rev2Bytes;
	Check(df2Dfo_Write(rev2, rev2Bytes, err), "rev 2 writes via base writer");
	Check(!dfo_df3::Read(rev2Bytes.data(), rev2Bytes.size(), back, ext, warnings, err) &&
			  err.find("newer") != std::string::npos,
		  "dfo_df3::Read refuses newer profile rev");

	// Tampered INFO AABB refused (FMT-92).
	size_t infoOff = 0;
	const uint32_t numChunks = (uint32_t)bytes[8] | ((uint32_t)bytes[9] << 8);
	for (uint32_t i = 0; i < numChunks; ++i)
	{
		if (std::memcmp(&bytes[16 + 12 * i], "INFO", 4) == 0)
			std::memcpy(&infoOff, &bytes[16 + 12 * i + 4], 4);
	}
	std::vector<uint8_t> badBox = bytes;
	float f = 0.0f;
	std::memcpy(&f, &badBox[infoOff + 36], 4);
	f += 1.0f;
	std::memcpy(&badBox[infoOff + 36], &f, 4);
	Check(infoOff > 0 && !df2Dfo_Read(badBox.data(), badBox.size(), back, err) &&
			  err.find("INFO box") != std::string::npos,
		  "tampered INFO box refused");

	// u32 indices and > 65535 vertices (NO-95).
	DfoAsset big = model;
	DfoMesh& bm = big.geosets[0][0];
	const size_t kVerts = 70000;
	bm.positions.assign(kVerts * 3, 0.0f);
	bm.normals.assign(kVerts * 3, 0.0f);
	bm.uvs.assign(kVerts * 2, 0.0f);
	for (size_t v = 0; v < kVerts; ++v)
	{
		bm.positions[v * 3] = (float)v * 0.01f;
		bm.normals[v * 3 + 2] = 1.0f;
	}
	bm.surfaces[0].indices = { (uint32_t)(kVerts - 3), (uint32_t)(kVerts - 2), (uint32_t)(kVerts - 1) };
	std::vector<uint8_t> bigBytes;
	Check(df2Dfo_Write(big, bigBytes, err), "70000-vertex mesh writes with u32 indices");
	Check(df2Dfo_Read(bigBytes.data(), bigBytes.size(), back, err, DF2DFO_PROFILE_DF3, 1) &&
			  back.geosets[0][0].VertexCount() == kVerts &&
			  back.geosets[0][0].surfaces[0].indices[2] == kVerts - 1,
		  "70000-vertex mesh reads back intact");

	// Above NO-95 ceiling refused.
	DfoAsset over = model;
	const size_t kOver = (size_t)DF2DFO_MAX_VERTICES + 1;
	over.geosets[0][0].positions.assign(kOver * 3, 0.0f);
	over.geosets[0][0].normals.assign(kOver * 3, 0.0f);
	over.geosets[0][0].uvs.assign(kOver * 2, 0.0f);
	std::vector<uint8_t> outOver;
	Check(!df2Dfo_Write(over, outOver, err) && err.find("ceiling") != std::string::npos,
		  "vertex count above NO-95 ceiling refused");

	// Node cycle refused.
	DfoAsset cyc = model;
	cyc.nodes[0].parent = 2;
	Check(!df2Dfo_Write(cyc, outOver, err), "node hierarchy cycle refused");
}

void TestDf3ModelExtensions()
{
	DfoAsset model = MakeSampleModel();
	// Also attach a foreign chunk (DF1M) to verify cross-project unknown preservation + warning.
	model.unknown.emplace_back(DF2DFO_ID('D', 'F', '1', 'M'), std::vector<uint8_t>{ 10, 20, 30, 40, 50 });

	const dfo_df3::Extension ext = MakeSampleModelExt(model);
	std::vector<uint8_t> bytes;
	std::string err;
	Check(dfo_df3::Write(model, ext, bytes, err), "dfo_df3::Write succeeds with SKIN+TANG+SUBT+SKEL+foreign");

	// Generic DF2 reader sees all 5 extra chunks in `unknown` and preserves them byte-for-byte.
	DfoAsset generic;
	Check(df2Dfo_Read(bytes.data(), bytes.size(), generic, err), "base df2Dfo_Read reads DF3 file");
	Check(generic.unknown.size() == 5, "base df2Dfo_Read preserves DF1M + SKIN + TANG + SUBT + SKEL in unknown");
	std::vector<uint8_t> genericAgain;
	Check(df2Dfo_Write(generic, genericAgain, err) && genericAgain == bytes,
		  "DF2/DF1 round-trip preserves all DF3 chunks byte-for-byte");

	// DF3 reader decodes all DF3 chunks, keeps only DF1M in unknown, and warns with filename + chunk id.
	DfoAsset back;
	dfo_df3::Extension backExt;
	std::vector<std::string> warnings;
	Check(dfo_df3::Read(bytes.data(), bytes.size(), back, backExt, warnings, err, "models/kyle.dfo"),
		  "dfo_df3::Read succeeds");
	Check(back.unknown.size() == 1 && back.unknown[0].first == DF2DFO_ID('D', 'F', '1', 'M') &&
			  back.unknown[0].second.size() == 5 && back.unknown[0].second[4] == 50,
		  "foreign chunk preserved intact after dfo_df3::Read");
	Check(warnings.size() == 1 && warnings[0].find("models/kyle.dfo") != std::string::npos &&
			  warnings[0].find("DF1M") != std::string::npos,
		  "unknown chunk emits warning with filename and FourCC");

	// Verify decoded SKIN.
	Check(backExt.skin.inverseBindMatrices == ext.skin.inverseBindMatrices, "SKIN IBMs match");
	Check(backExt.skin.geosets.size() == 1 && backExt.skin.geosets[0].size() == 2, "SKIN geoset/mesh counts match");
	Check(backExt.skin.geosets[0][0].weightCount == 2 &&
			  backExt.skin.geosets[0][0].joints == ext.skin.geosets[0][0].joints &&
			  backExt.skin.geosets[0][0].weights == ext.skin.geosets[0][0].weights,
		  "SKIN 2-weight mesh matches");
	Check(backExt.skin.geosets[0][1].weightCount == 0 && backExt.skin.geosets[0][1].joints.empty(),
		  "SKIN rigid mesh has weightCount 0");

	// Verify decoded TANG.
	Check(backExt.tangents.geosets.size() == 1 && backExt.tangents.geosets[0].size() == 2, "TANG counts match");
	Check(backExt.tangents.geosets[0][0] == ext.tangents.geosets[0][0] && backExt.tangents.geosets[0][1].empty(),
		  "TANG mesh 0 matches and mesh 1 empty");

	// Verify decoded SUBT.
	Check(backExt.subtree.nodes.size() == 2 && backExt.subtree.nodes[0].name == "torso" &&
			  backExt.subtree.nodes[1].parent == 0 &&
			  backExt.subtree.nodes[1].flags == (dfo_df3::kSubtDefaultOff | dfo_df3::kSubtNoDescendants) &&
			  backExt.subtree.nodes[1].dominantNode == 1,
		  "SUBT hierarchy matches");

	// Verify decoded SKEL.
	Check(backExt.skeleton.name == "models/players/_humanoid" &&
			  std::fabs(backExt.skeleton.scale - 0.8f) < 1e-6f,
		  "SKEL ref matches");

	// Re-writing decoded model + ext produces byte-identical output.
	std::vector<uint8_t> bytes2;
	Check(dfo_df3::Write(back, backExt, bytes2, err) && bytes2 == bytes,
		  "dfo_df3 round-trip is byte-identical");

	// Negative validation cases for DF3 extensions.
	std::vector<uint8_t> dummy;

	// Bad SKIN weightCount = 3
	{
		dfo_df3::Extension bad = ext;
		bad.skin.geosets[0][0].weightCount = 3;
		Check(!dfo_df3::Write(model, bad, dummy, err), "SKIN weightCount=3 refused");
	}
	// SKIN weights not summing to 1.0
	{
		dfo_df3::Extension bad = ext;
		bad.skin.geosets[0][0].weights[0] = 0.1f;
		bad.skin.geosets[0][0].weights[1] = 0.1f;
		Check(!dfo_df3::Write(model, bad, dummy, err), "SKIN weights sum != 1 refused");
	}
	// SKIN joint out of range
	{
		dfo_df3::Extension bad = ext;
		bad.skin.geosets[0][0].joints[0] = 99;
		Check(!dfo_df3::Write(model, bad, dummy, err), "SKIN joint out of NODE range refused");
	}
	// SKIN IBM count mismatch
	{
		dfo_df3::Extension bad = ext;
		bad.skin.inverseBindMatrices.resize(16);
		Check(!dfo_df3::Write(model, bad, dummy, err), "SKIN IBM count mismatch refused");
	}
	// TANG bad handedness sign
	{
		dfo_df3::Extension bad = ext;
		bad.tangents.geosets[0][0][3] = 0.5f;
		Check(!dfo_df3::Write(model, bad, dummy, err), "TANG invalid handedness refused");
	}
	// SUBT cycle
	{
		dfo_df3::Extension bad = ext;
		bad.subtree.nodes[0].parent = 1;
		Check(!dfo_df3::Write(model, bad, dummy, err), "SUBT cycle refused");
	}
	// SUBT unknown flag bit
	{
		dfo_df3::Extension bad = ext;
		bad.subtree.nodes[0].flags = 0x80u;
		Check(!dfo_df3::Write(model, bad, dummy, err) && err.find("0x80") != std::string::npos,
			  "SUBT unknown flag bit refused by name");
	}
	// SKEL scale <= 0
	{
		dfo_df3::Extension bad = ext;
		bad.skeleton.scale = 0.0f;
		Check(!dfo_df3::Write(model, bad, dummy, err), "SKEL zero scale refused");
	}
	// DF3C in a model refused
	{
		dfo_df3::Extension bad = ext;
		bad.clipMeta.loopFrame = 0;
		Check(!dfo_df3::Write(model, bad, dummy, err), "DF3C in model refused");
	}
	// Duplicate SKIN chunk refused on read
	{
		DfoAsset dup = generic;
		for (const auto& u : generic.unknown)
		{
			if (u.first == dfo_df3::kChunkSkin)
			{
				dup.unknown.push_back(u);
				break;
			}
		}
		std::vector<uint8_t> dupBytes;
		Check(df2Dfo_Write(dup, dupBytes, err), "duplicate-SKIN test blob writes via base writer");
		Check(!dfo_df3::Read(dupBytes.data(), dupBytes.size(), back, backExt, warnings, err) &&
				  err.find("duplicate SKIN") != std::string::npos,
			  "duplicate SKIN chunk refused");
	}
	// Truncated SKIN chunk payload refused
	{
		DfoAsset trunc = generic;
		for (auto& u : trunc.unknown)
		{
			if (u.first == dfo_df3::kChunkSkin && u.second.size() > 8)
				u.second.resize(u.second.size() - 4);
		}
		std::vector<uint8_t> truncBytes;
		Check(df2Dfo_Write(trunc, truncBytes, err), "truncated-SKIN test blob writes via base writer");
		Check(!dfo_df3::Read(truncBytes.data(), truncBytes.size(), back, backExt, warnings, err),
			  "truncated SKIN chunk refused");
	}
	// Unsupported SKIN version refused
	{
		DfoAsset badVer = generic;
		for (auto& u : badVer.unknown)
		{
			if (u.first == dfo_df3::kChunkSkin && u.second.size() >= 4)
				u.second[0] = 99;
		}
		std::vector<uint8_t> badVerBytes;
		Check(df2Dfo_Write(badVer, badVerBytes, err), "bad-version-SKIN test blob writes");
		Check(!dfo_df3::Read(badVerBytes.data(), badVerBytes.size(), back, backExt, warnings, err) &&
				  err.find("version") != std::string::npos,
			  "unsupported SKIN chunk version refused");
	}
}

void TestClipsAndDf3ClipMeta()
{
	const DfoAsset clip = MakeSampleClip();
	dfo_df3::Extension ext;
	ext.skeleton.name = "models/players/_humanoid";
	ext.clipMeta.loopFrame = 1;
	ext.clipMeta.flags = dfo_df3::kClipLoop | dfo_df3::kClipRoff;
	ext.clipMeta.notes = {
		{ 0.0f, "sound sound/movers/door_start.wav" },
		{ 0.1f, "effect explosions/small" }
	};

	std::vector<uint8_t> bytes;
	std::string err;
	Check(dfo_df3::Write(clip, ext, bytes, err), "clip + DF3C writes");

	DfoAsset back;
	dfo_df3::Extension backExt;
	std::vector<std::string> warnings;
	Check(dfo_df3::Read(bytes.data(), bytes.size(), back, backExt, warnings, err, "clips/attack1.dfo"),
		  "clip + DF3C reads");
	Check(warnings.empty(), "no unknown-chunk warnings on clean clip");
	Check(back.bClip && back.clip.name == "both_attack1" && back.clip.markers.size() == 1 &&
			  back.clip.markers[0].name == "blade_damage_on",
		  "CLIP header and marker preserved");
	Check(back.clip.tracks.size() == 1 && back.clip.tracks[0].scales == clip.clip.tracks[0].scales,
		  "CLIP track scales preserved");
	Check(backExt.clipMeta.loopFrame == 1 &&
			  backExt.clipMeta.flags == (dfo_df3::kClipLoop | dfo_df3::kClipRoff) &&
			  backExt.clipMeta.notes.size() == 2 &&
			  backExt.clipMeta.notes[0].text == "sound sound/movers/door_start.wav" &&
			  backExt.clipMeta.notes[1].text == "effect explosions/small",
		  "DF3C loopFrame, flags, and ROFF notes preserved");

	// All-1 scales are stripped on write.
	DfoAsset unitScales = clip;
	unitScales.clip.tracks[0].scales = { 1.0f, 1.0f, 1.0f };
	std::vector<uint8_t> bUnit;
	Check(df2Dfo_Write(unitScales, bUnit, err), "unit-scales clip writes");
	DfoAsset noScales = clip;
	noScales.clip.tracks[0].scales.clear();
	std::vector<uint8_t> bNo;
	Check(df2Dfo_Write(noScales, bNo, err) && bUnit == bNo, "all-1 scales dropped identically");

	// Bad marker event name refused.
	DfoAsset badMarker = clip;
	badMarker.clip.markers[0].name = "Bad Event";
	std::vector<uint8_t> dummy;
	Check(!df2Dfo_Write(badMarker, dummy, err), "uppercase/space marker event name refused");

	// Non-positive scale refused.
	DfoAsset badScale = clip;
	badScale.clip.tracks[0].scales[1] = 0.0f;
	Check(!df2Dfo_Write(badScale, dummy, err), "zero track scale refused");

	// Non-rising times refused.
	DfoAsset badTime = clip;
	badTime.clip.tracks[0].times[2] = badTime.clip.tracks[0].times[1];
	Check(!df2Dfo_Write(badTime, dummy, err), "non-rising key times refused");

	// SKIN in clip refused.
	dfo_df3::Extension badSkin;
	badSkin.skin.inverseBindMatrices.assign(clip.nodes.size() * 16, 0.0f);
	Check(!dfo_df3::Write(clip, badSkin, dummy, err), "SKIN in clip refused");

	// DF3C unknown flag refused.
	dfo_df3::Extension badFlags = ext;
	badFlags.clipMeta.flags = 0x40u;
	Check(!dfo_df3::Write(clip, badFlags, dummy, err) && err.find("0x40") != std::string::npos,
		  "DF3C unknown flag refused");

	// DF3C negative note time refused.
	dfo_df3::Extension badNote = ext;
	badNote.clipMeta.notes[0].time = -0.1f;
	Check(!dfo_df3::Write(clip, badNote, dummy, err), "DF3C negative note time refused");

	// SKEL nodeScales + VARS round-trip & validation.
	{
		DfoAsset model = MakeSampleModel();
		model.materials.push_back("models/players/kyle/torso_alt");
		dfo_df3::Extension mext;
		mext.skeleton.name = "players/_humanoid/_humanoid";
		mext.skeleton.scale = 1.0f;
		mext.skeleton.nodeScales.assign(model.nodes.size(), 1.0f);
		mext.skeleton.nodeScales[0] = 0.64f;
		mext.subtree.nodes = { { "body", -1, 0, 0 } };
		dfo_df3::VariantDef vdef;
		vdef.name = "blue";
		vdef.materials.push_back({ 0, 0, 1 });
		vdef.hiddenSubtrees.push_back(0);
		mext.variants.variants.push_back(vdef);

		std::vector<uint8_t> mb;
		Check(dfo_df3::Write(model, mext, mb, err), "model with SKEL nodeScales + VARS writes");
		DfoAsset mback;
		dfo_df3::Extension mbackExt;
		Check(dfo_df3::Read(mb.data(), mb.size(), mback, mbackExt, warnings, err, "model_vars.dfo"),
			  "model with SKEL nodeScales + VARS reads");
		Check(warnings.empty(), "no warnings on VARS + nodeScales");
		Check(mbackExt.skeleton.nodeScales.size() == model.nodes.size() &&
				  std::fabs(mbackExt.skeleton.nodeScales[0] - 0.64f) < 1e-6f &&
				  std::fabs(mbackExt.skeleton.nodeScales[1] - 1.0f) < 1e-6f,
			  "SKEL nodeScales preserved");
		Check(mbackExt.variants.variants.size() == 1 && mbackExt.variants.variants[0].name == "blue" &&
				  mbackExt.variants.variants[0].materials.size() == 1 &&
				  mbackExt.variants.variants[0].materials[0].material == 1 &&
				  mbackExt.variants.variants[0].hiddenSubtrees.size() == 1 &&
				  mbackExt.variants.variants[0].hiddenSubtrees[0] == 0,
			  "VARS variant material overrides and hidden subtrees preserved");

		// Negative checks: wrong nodeScales count, zero scale, duplicate variant name, OOB subtree, VARS in clip.
		dfo_df3::Extension badNs = mext;
		badNs.skeleton.nodeScales.push_back(1.0f);
		Check(!dfo_df3::Write(model, badNs, dummy, err), "mismatched SKEL nodeScales count refused");

		dfo_df3::Extension zeroNs = mext;
		zeroNs.skeleton.nodeScales[0] = 0.0f;
		Check(!dfo_df3::Write(model, zeroNs, dummy, err), "zero SKEL nodeScale refused");

		dfo_df3::Extension dupVar = mext;
		dupVar.variants.variants.push_back(vdef);
		Check(!dfo_df3::Write(model, dupVar, dummy, err), "duplicate VARS variant name refused");

		dfo_df3::Extension oobSub = mext;
		oobSub.variants.variants[0].hiddenSubtrees[0] = 9;
		Check(!dfo_df3::Write(model, oobSub, dummy, err), "OOB VARS hiddenSubtree refused");

		dfo_df3::Extension varsInClip;
		varsInClip.variants.variants.push_back({ "blue", {}, {} });
		Check(!dfo_df3::Write(clip, varsInClip, dummy, err), "VARS in clip refused");
	}
}

} // namespace

int main()
{
	TestBaseContainer();
	TestDf3ModelExtensions();
	TestClipsAndDf3ClipMeta();
	if (gFailures == 0)
	{
		std::printf("dfo_test: all checks passed\n");
		return 0;
	}
	std::fprintf(stderr, "dfo_test: %d failure(s)\n", gFailures);
	return 1;
}
