/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// ASan/UBSan unit tests for MDL-03 (DF3C v2 + src/asset/dfo_model_def.{h,cpp}):
//   1. DF3C v1 backwards compatibility & DF3C v2 totalDelta/frameMeta round-trip
//      plus refusal of mismatched frameMeta count / NaN bounds.
//   2. Lossless %XX dfscript argument unescaping and CanonicalModelStem mapping.
//   3. ModelRegistry loading .dfscript + .dfo + shared .dfo clips:
//      init_server/init_client commands, duplicate anim aliases, AnimRandom,
//      Frame_Commands (entry/exit/first/last/every/numeric), AnimDelta,
//      AnimAbsoluteDelta, FrameDelta, FrameBounds, CalculateBounds.
//   4. Surfaces (nodraw/nocustomshader), Morphs, Expressions, Tags, Bone_GetParentNum.
//   5. EvaluateTagOrientation: rest pose, clip pose, crossblend lerp, upper-body
//      torso layering, BoneOverride quaternion, and scale propagation.
//   6. AliasList: weighted prefix+digit FindRandom, per-actor & global FindDialog
//      (loop cycle, maxuse, timeout, stop), FindSpecificAnim, CheckLoopAnim.

#include "src/asset/dfo.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_df3.h"
#include "src/asset/dfo_model_def.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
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

void QuatZ(float rad, float q[4])
{
	q[0] = 0.0f;
	q[1] = 0.0f;
	q[2] = std::sin(rad * 0.5f);
	q[3] = std::cos(rad * 0.5f);
}

std::vector<uint8_t> BuildTestModelDfo()
{
	Df2Dfo dfo;
	dfo_df3::InitModelDefaults(dfo);
	dfo.compilerVersion = 1;
	dfo.radius = 35.0f;

	// 4-bone hierarchy: origin(0) -> Bip01 Pelvis(1) -> Bip01 Spine(2) -> tag_weapon_right(3)
	Df2DfoNode n0;
	n0.name = "origin";
	n0.parent = -1;

	Df2DfoNode n1;
	n1.name = "Bip01 Pelvis";
	n1.parent = 0;
	n1.t[2] = 40.0f;

	Df2DfoNode n2;
	n2.name = "Bip01 Spine";
	n2.parent = 1;
	n2.t[2] = 10.0f;

	Df2DfoNode n3;
	n3.name = "tag_weapon_right";
	n3.parent = 2;
	n3.t[0] = 15.0f;

	dfo.nodes = { n0, n1, n2, n3 };

	Df2DfoPoint pt;
	pt.name = "tag_weapon_right";
	pt.node = 3;
	dfo.points.push_back(pt);

	// Extra socket not identical to any bone name
	Df2DfoPoint ptExtra;
	ptExtra.name = "tag_muzzle_extra";
	ptExtra.node = 3;
	ptExtra.t[0] = 5.0f;
	dfo.points.push_back(ptExtra);

	// Two meshes/surfaces + 2 morph targets on mesh 0
	dfo.geosets.resize(1);
	Df2DfoMesh m0;
	m0.name = "material1";
	m0.node = 0;
	m0.positions = { -10, -10, 0, 10, -10, 0, 0, 10, 60 };
	m0.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
	m0.uvs = { 0, 0, 1, 0, 0.5f, 1 };
	Df2DfoSurface s0;
	s0.indices = { 0, 1, 2 };
	m0.surfaces.push_back(s0);

	Df2DfoMesh m1 = m0;
	m1.name = "material5";
	dfo.geosets[0] = { m0, m1 };

	dfo_df3::Extension ext;
	ext.skeleton.scale = 1.0f;
	ext.skeleton.flags = dfo_df3::kSkelCanonicalAxes;

	dfo_df3::SubtreeNode st0;
	st0.name = "material1";
	st0.dominantNode = 0;
	dfo_df3::SubtreeNode st1;
	st1.name = "material5";
	st1.flags = dfo_df3::kSubtDefaultOff;
	st1.dominantNode = 2;
	ext.subtree.nodes = { st0, st1 };

	ext.morphs.geosets.resize(1);
	ext.morphs.geosets[0].resize(2);
	dfo_df3::MorphTarget mtSmile;
	mtSmile.name = "smile";
	mtSmile.deltas.push_back({ 0, { 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 0.0f } });
	dfo_df3::MorphTarget mtBlink;
	mtBlink.name = "blink";
	mtBlink.deltas.push_back({ 1, { 0.0f, 0.0f, -1.0f }, { 0.0f, 0.0f, 0.0f } });
	ext.morphs.geosets[0][0].targets = { mtSmile, mtBlink };

	std::vector<uint8_t> bytes;
	std::string err;
	const bool ok = dfo_df3::Write(dfo, ext, bytes, err);
	Check(ok, ("Write test model .dfo failed: " + err).c_str());
	return bytes;
}

std::vector<uint8_t> BuildTestClipDfo(const std::string& name,
									  float pelvisShiftX,
									  float spineYawRad,
									  float deltaXPerFrame,
									  bool withFrameMeta)
{
	Df2Dfo dfo;
	dfo_df3::InitClipDefaults(dfo);
	dfo.compilerVersion = 1;
	dfo.clip.name = name;
	dfo.clip.fps = 20.0f;
	dfo.clip.frames = 3;
	dfo.clip.joints = 2;

	Df2DfoNode bn0;
	bn0.name = "Bip01 Pelvis";
	bn0.parent = -1;
	Df2DfoNode bn1;
	bn1.name = "Bip01 Spine";
	bn1.parent = -1;
	dfo.nodes = { bn0, bn1 };

	Df2DfoTrack tr0;
	tr0.node = 0;
	tr0.times = { 0.0f, 0.05f, 0.10f };
	tr0.t = { pelvisShiftX, 0.0f, 40.0f, pelvisShiftX + 2.0f, 0.0f, 40.0f, pelvisShiftX + 4.0f, 0.0f, 40.0f };
	tr0.q = { 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1 };

	float qYaw[4];
	QuatZ(spineYawRad, qYaw);
	Df2DfoTrack tr1;
	tr1.node = 1;
	tr1.times = { 0.0f, 0.05f, 0.10f };
	tr1.t = { 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 10.0f, 0.0f, 0.0f, 10.0f };
	tr1.q = { qYaw[0], qYaw[1], qYaw[2], qYaw[3], qYaw[0], qYaw[1], qYaw[2], qYaw[3],
			  qYaw[0], qYaw[1], qYaw[2], qYaw[3] };

	dfo.clip.tracks = { tr0, tr1 };

	dfo_df3::Extension ext;
	ext.skeleton.scale = 1.0f;
	ext.skeleton.flags = dfo_df3::kSkelCanonicalAxes;
	if (withFrameMeta)
	{
		ext.clipMeta.hasTotalDelta = true;
		ext.clipMeta.totalDelta[0] = deltaXPerFrame * 3.0f;
		ext.clipMeta.frameMeta.resize(3);
		for (int f = 0; f < 3; ++f)
		{
			auto& fm = ext.clipMeta.frameMeta[(size_t)f];
			fm.boundsMin[0] = -12.0f;
			fm.boundsMin[1] = -12.0f;
			fm.boundsMin[2] = 0.0f;
			fm.boundsMax[0] = 12.0f;
			fm.boundsMax[1] = 12.0f;
			fm.boundsMax[2] = 70.0f + (float)f;
			fm.radius = 40.0f;
			fm.delta[0] = (f == 1) ? -deltaXPerFrame : deltaXPerFrame;
		}
	}
	else
	{
		ext.clipMeta.notes.push_back({ 0.0f, "v1_note" });
	}

	std::vector<uint8_t> bytes;
	std::string err;
	const bool ok = dfo_df3::Write(dfo, ext, bytes, err);
	Check(ok, ("Write test clip .dfo failed: " + err).c_str());
	return bytes;
}

void TestDf3cVersionsAndValidation()
{
	// 1. v1 clip round-trip (no frameMeta / no totalDelta)
	const auto v1Bytes = BuildTestClipDfo("model/test/v1", 0.0f, 0.0f, 0.0f, false);
	dfo_anim::Clip c1;
	std::vector<std::string> w1;
	std::string err;
	Check(dfo_anim::Clip::FromBytes(v1Bytes.data(), v1Bytes.size(), c1, w1, err, "v1"), "DF3C v1 decode");
	Check(!c1.hasTotalDelta && c1.frameMeta.empty() && c1.notes.size() == 1, "DF3C v1 keeps v1 fields");

	// 2. v2 clip round-trip (totalDelta + frameMeta)
	const auto v2Bytes = BuildTestClipDfo("model/test/v2", 1.0f, 0.0f, 4.0f, true);
	dfo_anim::Clip c2;
	std::vector<std::string> w2;
	Check(dfo_anim::Clip::FromBytes(v2Bytes.data(), v2Bytes.size(), c2, w2, err, "v2"), "DF3C v2 decode");
	Check(c2.hasTotalDelta && Near(c2.totalDelta[0], 12.0f), "DF3C v2 totalDelta");
	Check(c2.frameMeta.size() == 3 && Near(c2.frameMeta[2].boundsMax[2], 72.0f) && Near(c2.frameMeta[1].delta[0], -4.0f),
		  "DF3C v2 frameMeta");

	// 3. Reject mismatched frameMeta count
	Df2Dfo badDfo;
	dfo_df3::InitClipDefaults(badDfo);
	badDfo.clip.frames = 3;
	dfo_df3::Extension badExt;
	badExt.clipMeta.frameMeta.resize(2);
	std::vector<uint8_t> badBytes;
	Check(!dfo_df3::Write(badDfo, badExt, badBytes, err), "DF3C v2 refuses mismatched frameMeta count");

	// 4. Reject NaN in frameMeta
	badExt.clipMeta.frameMeta.resize(3);
	badExt.clipMeta.frameMeta[0].delta[0] = std::nanf("");
	Check(!dfo_df3::Write(badDfo, badExt, badBytes, err), "DF3C v2 refuses NaN frame delta");
}

void TestArgUnescapeAndPaths()
{
	Check(dfo_model::UnescapeDfscriptArg("%00").empty(), "Unescape %00 -> empty");
	Check(dfo_model::UnescapeDfscriptArg("-3 0 4.85") == "-3 0 4.85", "Unescape preserves spaces");
	Check(dfo_model::UnescapeDfscriptArg("a%2Cb%3Bc%28d%29e%23f%7Bg%7Dh%25") == "a,b;c(d)e#f{g}h%",
		  "Unescape decodes all reserved chars");

	Check(dfo_model::CanonicalModelStem("models/char/HazardTeam_Munro.tik") == "model/char/hazardteam_munro",
		  "CanonicalModelStem maps models/*.tik");
	Check(dfo_model::CanonicalModelStem("char/hazardteam_munro.tik") == "model/char/hazardteam_munro",
		  "CanonicalModelStem prepends model/");
	Check(dfo_model::CanonicalModelStem("model/char/hazardteam_munro") == "model/char/hazardteam_munro",
		  "CanonicalModelStem keeps clean stem");
	Check(dfo_model::CanonicalModelStem("*14").empty(), "CanonicalModelStem rejects inline brush model *14");
}

void TestModelRegistryAndQueries()
{
	const float kHalfPi = 1.57079632679f;
	std::map<std::string, std::vector<uint8_t>> files;
	files["model/char/munro.dfo"] = BuildTestModelDfo();
	files["model/char/anim_idle.dfo"] = BuildTestClipDfo("model/char/anim_idle", 0.0f, 0.0f, 4.0f, true);
	files["model/char/anim_aim.dfo"] = BuildTestClipDfo("model/char/anim_aim", 10.0f, kHalfPi, 2.0f, true);

	const std::string dfscriptText =
		"@version 1\n"
		"@kind data\n\n"
		"model {\n"
		"\tmesh: model/char/munro\n"
		"\tscale: 2.0\n"
		"\tradius: 35\n"
		"\thidden_surfaces: material5\n"
		"\tsurface_flags {\n"
		"\t\tmaterial1: nocustomshader\n"
		"\t}\n"
		"\tinit_server {\n"
		"\t\tc0: classname, Actor\n"
		"\t\tc1: attachmodel, char/monocle.tik, tag_head, -3 0 4.85, %00\n"
		"\t}\n"
		"\tinit_client {\n"
		"\t\tc0: cache, sound/munro/fire1.wav\n"
		"\t}\n"
		"\taliases {\n"
		"\t\ta0 {\n"
		"\t\t\talias: snd_attack1\n"
		"\t\t\treal: sound/munro/atk1.wav\n"
		"\t\t\tparams: weight 1\n"
		"\t\t}\n"
		"\t\ta1 {\n"
		"\t\t\talias: snd_attack2\n"
		"\t\t\treal: sound/munro/atk2.wav\n"
		"\t\t\tparams: weight 3\n"
		"\t\t}\n"
		"\t}\n"
		"\tanimations {\n"
		"\t\ta0 {\n"
		"\t\t\talias: idle\n"
		"\t\t\tclip: model/char/anim_idle\n"
		"\t\t\tweight: 1\n"
		"\t\t\tflags: deltadriven, crossblend\n"
		"\t\t\tserver {\n"
		"\t\t\t\tc0: entry, shoot, MODE1\n"
		"\t\t\t\tc1: first, startfx\n"
		"\t\t\t\tc2: last, finishedfiring, 1\n"
		"\t\t\t\tc3: exit, cleanup\n"
		"\t\t\t\tc4: every, tick_cmd\n"
		"\t\t\t}\n"
		"\t\t\tclient {\n"
		"\t\t\t\tc0: 1, tagspawn, tag_barrel, %28, count, 1, %29\n"
		"\t\t\t}\n"
		"\t\t}\n"
		"\t\ta1 {\n"
		"\t\t\talias: pain\n"
		"\t\t\tclip: model/char/anim_idle\n"
		"\t\t\tweight: 1\n"
		"\t\t}\n"
		"\t\ta2 {\n"
		"\t\t\talias: pain\n"
		"\t\t\tclip: model/char/anim_aim\n"
		"\t\t\tweight: 3\n"
		"\t\t}\n"
		"\t\ta3 {\n"
		"\t\t\talias: aim_upper\n"
		"\t\t\tclip: model/char/anim_aim\n"
		"\t\t}\n"
		"\t}\n"
		"\texpressions {\n"
		"\t\thappy {\n"
		"\t\t\tsmile: 0.75\n"
		"\t\t\tblink: 0.25\n"
		"\t\t}\n"
		"\t}\n"
		"}\n";
	files["model/char/munro.dfscript"].assign(dfscriptText.begin(), dfscriptText.end());

	dfo_model::ModelRegistry reg(
		[&](const std::string& relPath, std::vector<uint8_t>& out, std::string& err) -> bool {
			auto it = files.find(relPath);
			if (it == files.end())
			{
				err = "not found: " + relPath;
				return false;
			}
			out = it->second;
			return true;
		});

	std::string err;
	Check(reg.RegisterModel("*3", &err) == 0, "Brush model *3 does not register as TIKI model");
	const int idx = reg.RegisterModel("models/char/Munro.tik", &err);
	Check(idx == 1, ("RegisterModel failed: " + err).c_str());
	Check(reg.RegisterModel("model/char/munro") == 1, "RegisterModel deduplicates canonical stem");
	Check(reg.IsModel(1) && !reg.IsModel(0) && !reg.IsModel(2), "IsModel 1-based bounds");
	Check(std::string(reg.NameForNum(1)) == "model/char/munro", "NameForNum returns canonical stem");

	const dfo_model::ModelDef* m = reg.GetModel(idx);
	Check(m != nullptr, "GetModel non-null");
	if (!m)
		return;

	// Init commands
	std::vector<const dfo_model::Command*> cmds;
	m->CollectInitCommands(false, cmds);
	Check(cmds.size() == 2 && cmds[1]->args.size() == 5 && cmds[1]->args[3] == "-3 0 4.85" && cmds[1]->args[4].empty(),
		  "Init server commands preserve quoted spaces and empty args");
	m->CollectInitCommands(true, cmds);
	Check(cmds.size() == 1 && cmds[0]->args[0] == "cache", "Init client commands");

	// Animations & duplicate alias preservation + AnimRandom weights
	Check(m->NumAnims() == 4, "All 4 animations loaded including duplicate 'pain'");
	Check(m->AnimNumForName("idle") == 0, "AnimNumForName idle");
	Check((m->AnimFlags(0) & (dfo_model::kAnimDeltaDriven | dfo_model::kAnimCrossblend)) ==
			  (dfo_model::kAnimDeltaDriven | dfo_model::kAnimCrossblend),
		  "AnimFlags parsed");
	Check(m->AnimRandom("pain", 0.10f) == 1 && m->AnimRandom("pain", 0.50f) == 2,
		  "AnimRandom weighted pick across duplicate aliases");
	Check(m->AnimNumFrames(0) == 3 && Near(m->AnimTime(0), 0.15f), "AnimNumFrames and AnimTime");

	// Brush-model slot reservation prevents *1..*(numSubModels-1) from colliding with TIKI models (FIX-05).
	{
		dfo_model::ModelRegistry breg(
			[&](const std::string& relPath, std::vector<uint8_t>& out, std::string& rerr) -> bool {
				auto it = files.find(relPath);
				if (it == files.end())
				{
					rerr = "not found: " + relPath;
					return false;
				}
				out = it->second;
				return true;
			});
		breg.ReserveBrushSlots(16); // worldspawn (0) + *1..*15
		for (int bm = 1; bm <= 15; ++bm)
		{
			Check(!breg.IsModel(bm), "Reserved brush slot must not report IsModel");
			Check(breg.GetModel(bm) == nullptr, "Reserved brush slot must return null GetModel");
			Check(breg.NameForNum(bm) == nullptr, "Reserved brush slot must return null NameForNum");
		}
		std::string berr;
		const int tikiIdx = breg.RegisterModel("models/char/Munro.tik", &berr);
		Check(tikiIdx == 16, "First TIKI model after ReserveBrushSlots(16) gets index 16");
		Check(breg.IsModel(16) && breg.GetModel(16) != nullptr, "TIKI model at index 16 resolves");
		Check(breg.ModelCount() == 1, "ModelCount counts registered TIKI models, not empty brush slots");
	}

	// Frame commands (entry, exit, first=0, last=2, every, client parens)
	m->CollectFrameCommands(0, dfo_model::kFrameEntry, false, cmds);
	Check(cmds.size() == 1 && cmds[0]->args[0] == "shoot" && cmds[0]->args[1] == "MODE1", "Frame entry command");
	m->CollectFrameCommands(0, dfo_model::kFrameExit, false, cmds);
	Check(cmds.size() == 1 && cmds[0]->args[0] == "cleanup", "Frame exit command");
	m->CollectFrameCommands(0, 0, false, cmds);
	Check(cmds.size() == 2 && cmds[0]->args[0] == "startfx" && cmds[1]->args[0] == "tick_cmd",
		  "Frame 0 gets first + every");
	m->CollectFrameCommands(0, 2, false, cmds);
	Check(cmds.size() == 2 && cmds[0]->args[0] == "finishedfiring" && cmds[1]->args[0] == "tick_cmd",
		  "Last frame gets last + every");
	m->CollectFrameCommands(0, 1, true, cmds);
	Check(cmds.size() == 1 && cmds[0]->args.size() == 6 && cmds[0]->args[2] == "(" && cmds[0]->args[5] == ")",
		  "Client frame command decodes paren tokens");

	// Delta & Bounds (scale = 2.0)
	float d[3], mn[3], mx[3];
	m->AnimDelta(0, d);
	Check(Near(d[0], 24.0f), "AnimDelta scaled by model scale 2.0");
	m->AnimAbsoluteDelta(0, d);
	Check(Near(d[0], 24.0f), "AnimAbsoluteDelta sums abs frame deltas");
	m->FrameDelta(0, 1, d);
	Check(Near(d[0], -8.0f), "FrameDelta frame 1");
	m->FrameBounds(0, 2, 1.5f, mn, mx);
	Check(Near(mn[0], -36.0f) && Near(mx[2], 216.0f), "FrameBounds applies entScale * model.scale");

	// Surfaces, Morphs, Expressions, Tags, Bones
	Check(m->NumSurfaces() == 2, "NumSurfaces");
	Check((m->SurfaceFlags(m->SurfaceNameToNum("material5")) & dfo_model::kSurfNoDraw) != 0, "Surface nodraw flag");
	Check((m->SurfaceFlags(m->SurfaceNameToNum("material1")) & dfo_model::kSurfNoCustomShader) != 0,
		  "Surface nocustomshader flag");
	Check(m->NumMorphs() == 2 && m->MorphNumForName("smile") == 0 && m->MorphNumForName("blink") == 1,
		  "Morph lookup");
	const auto* expr = m->FindExpression("happy");
	Check(expr != nullptr && expr->targets.size() == 2 && expr->targets[0].morphIndex == 0 &&
			  Near(expr->targets[0].weight, 0.75f),
		  "Expression resolves morph indices and weights");

	const int tagRight = m->TagNumForName("tag_weapon_right");
	const int tagExtra = m->TagNumForName("tag_muzzle_extra");
	Check(tagRight == 3 && tagExtra == 4 && m->NumTags() == 5, "Tag indices cover skeleton nodes and extra points");
	Check(m->BoneGetParentNum(tagRight) == 2 && m->BoneGetParentNum(tagExtra) == 3, "BoneGetParentNum");

	// Tag_Orientation: idle frame 2 => pelvis.x = 4, spine=(0,0,10), tag=(15,0,0) => (19, 0, 50) * scale(2) = (38,0,100)
	const auto oIdle = m->EvaluateTagOrientation(0, 2, tagRight, 1.0f);
	Check(Near(oIdle.origin[0], 38.0f) && Near(oIdle.origin[1], 0.0f) && Near(oIdle.origin[2], 100.0f),
		  "Tag_Orientation idle frame 2 origin");
	Check(Near(oIdle.axis[0][0], 1.0f) && Near(oIdle.axis[1][1], 1.0f) && Near(oIdle.axis[2][2], 1.0f),
		  "Tag_Orientation idle identity axis");

	// Extra point offset (+5 along +X) => (24, 0, 50) * 2 = (48, 0, 100)
	const auto oExtra = m->EvaluateTagOrientation(0, 2, tagExtra, 1.0f);
	Check(Near(oExtra.origin[0], 48.0f) && Near(oExtra.origin[2], 100.0f), "Tag_Orientation extra point");

	// Torso layering: legs=idle(frame 0, pelvis.x=0), torso=aim_upper(frame 0, spine yaw=+90deg Z)
	// => tag_weapon_right (+15,0,0) rotated +90deg Z = (0, +15, 0) => world (0, 15, 50) * scale(2) = (0, 30, 100)
	const auto oTorso = m->EvaluateTagOrientation(0, 0, tagRight, 1.0f, nullptr, 0, -1, 0, 0.0f, true, true, 3, 0);
	Check(Near(oTorso.origin[0], 0.0f) && Near(oTorso.origin[1], 30.0f) && Near(oTorso.origin[2], 100.0f),
		  "Tag_OrientationEx upper-body torso mask rotates tag while preserving legs pelvis");
	Check(Near(oTorso.axis[0][1], 1.0f) && Near(oTorso.axis[1][0], -1.0f),
		  "Tag_OrientationEx torso +90deg Z axis");

	// BoneOverride: rotate spine(2) by +90deg Z on idle frame 0 => same (0, 30, 100)
	dfo_model::BoneOverride bo;
	bo.boneIndex = 2;
	QuatZ(kHalfPi, bo.quat);
	const auto oOver = m->EvaluateTagOrientation(0, 0, tagRight, 1.0f, &bo, 1);
	Check(Near(oOver.origin[0], 0.0f) && Near(oOver.origin[1], 30.0f) && Near(oOver.origin[2], 100.0f),
		  "Tag_Orientation BoneOverride rotates child tag");

	// Model aliases loaded from .dfscript
	Check(std::string(m->aliases.FindRandom("snd_attack", 0.1f)) == "sound/munro/atk1.wav",
		  "Model AliasList weighted prefix pick 1");
	Check(std::string(m->aliases.FindRandom("snd_attack", 0.6f)) == "sound/munro/atk2.wav",
		  "Model AliasList weighted prefix pick 2");
}

void TestAliasListDialogAndGlobal()
{
	dfo_model::AliasList al;
	al.Add("dlg_greet1", "sound/dlg/g1.wav", "weight 1 anim talk_a loop");
	al.Add("dlg_greet2", "sound/dlg/g2.wav", "weight 1 maxuse 1");
	al.Add("dlg_once", "sound/dlg/once.wav", "stop global");
	al.Add("dlg_cool", "sound/dlg/cool.wav", "timeout 5.0");

	Check(std::string(al.Find("DLG_GREET1")) == "sound/dlg/g1.wav", "AliasList::Find case-insensitive");
	Check(std::string(al.FindSpecificAnim("sound/dlg/g1.wav")) == "talk_a", "AliasList::FindSpecificAnim");
	Check(al.CheckLoopAnim("sound/dlg/g1.wav") && !al.CheckLoopAnim("sound/dlg/g2.wav"), "AliasList::CheckLoopAnim");

	// Actor 7 plays greet1 then greet2, then loop resets and only greet1 remains (greet2 hit maxuse 1)
	const char* r1 = al.FindDialog("dlg_greet", false, 7, 1000);
	const char* r2 = al.FindDialog("dlg_greet", false, 7, 2000);
	const char* r3 = al.FindDialog("dlg_greet", false, 7, 3000);
	Check(r1 && std::string(r1) == "sound/dlg/g1.wav", "FindDialog 1st play");
	Check(r2 && std::string(r2) == "sound/dlg/g2.wav", "FindDialog 2nd play");
	Check(r3 && std::string(r3) == "sound/dlg/g1.wav", "FindDialog respects maxuse=1 on 2nd cycle");

	// Global stop flag blocks subsequent plays across all actors
	Check(al.FindDialog("dlg_once", false, 1, 1000) != nullptr, "FindDialog stop first play succeeds");
	Check(al.FindDialog("dlg_once", false, 2, 2000) == nullptr, "FindDialog global stop blocks second play");

	// Timeout blocks within 5s and allows after 5s
	Check(al.FindDialog("dlg_cool", false, 3, 1000) != nullptr, "FindDialog timeout first play");
	Check(al.FindDialog("dlg_cool", false, 3, 3000) == nullptr, "FindDialog timeout blocks before 5s");
	Check(al.FindDialog("dlg_cool", false, 3, 7000) != nullptr, "FindDialog timeout allows after 5s");
}

void TestRealMigratedCorpusIfPresent()
{
	const char* dataRoot = std::getenv("EF2_TEST_DATA_DIR");
	if (!dataRoot || !*dataRoot)
		return;
	namespace fs = std::filesystem;
	const fs::path root(dataRoot);
	if (!fs::is_directory(root / "model"))
		return;

	dfo_model::ModelRegistry reg(
		[root](const std::string& relPath, std::vector<uint8_t>& out, std::string& err) -> bool {
			std::ifstream f(root / relPath, std::ios::binary | std::ios::ate);
			if (!f)
			{
				err = "missing: " + relPath;
				return false;
			}
			const auto sz = f.tellg();
			f.seekg(0, std::ios::beg);
			out.resize((size_t)sz);
			if (sz > 0 && !f.read(reinterpret_cast<char*>(out.data()), sz))
			{
				err = "read failed: " + relPath;
				return false;
			}
			return true;
		});

	// 1. Verify key hero/weapon/duplicate-alias models in detail.
	std::string err;
	const int munroIdx = reg.RegisterModel("models/char/hazardteam_munro-voyager.tik", &err);
	Check(munroIdx > 0, ("Real Munro load failed: " + err).c_str());
	if (const auto* m = reg.GetModel(munroIdx))
	{
		Check(m->NumAnims() > 50, "Real Munro has >50 animations");
		Check(m->NumMorphs() > 0 && m->FindExpression("exp_anger") != nullptr, "Real Munro morphs & expressions");
		const int headTag = m->TagNumForName("tag_head");
		const int idleAnim = m->AnimNumForName("idle");
		Check(headTag >= 0 && idleAnim >= 0, "Real Munro tag_head and idle anim");
		const auto orn = m->EvaluateTagOrientation(idleAnim, 0, headTag, 1.0f);
		Check(std::isfinite(orn.origin[0]) && std::isfinite(orn.origin[2]) && orn.origin[2] > 20.0f,
			  "Real Munro tag_head orientation Z > 20");
		float mn[3], mx[3];
		m->FrameBounds(idleAnim, 0, 1.0f, mn, mx);
		Check(mx[2] > mn[2] && std::isfinite(mx[2]), "Real Munro DF3C v2 frame bounds");
	}

	const int glIdx = reg.RegisterModel("models/actorweapons/andorian-grenadelauncher.tik", &err);
	Check(glIdx > 0, ("Real Andorian GL load failed: " + err).c_str());
	if (const auto* m = reg.GetModel(glIdx))
	{
		const int fireAnim = m->AnimNumForName("fire");
		Check(fireAnim >= 0, "Real Andorian GL fire anim");
		std::vector<const dfo_model::Command*> clCmds;
		m->CollectFrameCommands(fireAnim, 0, true, clCmds);
		Check(clCmds.size() >= 2 && clCmds[0]->args[0] == "tagspawn", "Real Andorian GL every tagspawn client cmds");
	}

	const int turretIdx = reg.RegisterModel("models/char/alien-type2b-cruiser-turret.tik", &err);
	Check(turretIdx > 0, ("Real Cruiser Turret load failed: " + err).c_str());
	if (const auto* m = reg.GetModel(turretIdx))
	{
		int dupCount = 0;
		for (int i = 0; i < m->NumAnims(); ++i)
			if (std::string(m->AnimNameForNum(i)) == "pain_hanging_full")
				++dupCount;
		Check(dupCount == 4, "Real Cruiser Turret preserves all 4 duplicate pain_hanging_full anims");
	}

	// 2. Sweep every migrated .dfscript model in data/ef2/model.
	int loaded = 0;
	int failed = 0;
	for (const auto& entry : fs::recursive_directory_iterator(root / "model"))
	{
		if (!entry.is_regular_file() || entry.path().extension() != ".dfscript")
			continue;
		const std::string rel = fs::relative(entry.path(), root).generic_string();
		std::string lerr;
		if (reg.RegisterModel(rel, &lerr) > 0)
			++loaded;
		else
		{
			++failed;
			std::fprintf(stderr, "REAL_CORPUS_FAIL: %s -> %s\n", rel.c_str(), lerr.c_str());
		}
	}
	std::printf("dfo_model_def_test real corpus: loaded=%d failed=%d totalRegistered=%d\n", loaded, failed,
				reg.ModelCount());
	Check(loaded >= 1700 && failed == 0, "Real EF2 corpus: all migrated models load with 0 errors");
}

} // namespace

int main()
{
	TestDf3cVersionsAndValidation();
	TestArgUnescapeAndPaths();
	TestModelRegistryAndQueries();
	TestAliasListDialogAndGlobal();
	TestRealMigratedCorpusIfPresent();
	if (gFailures)
	{
		std::fprintf(stderr, "dfo_model_def_test: %d failure(s)\n", gFailures);
		return 1;
	}
	std::printf("dfo_model_def_test: OK\n");
	return 0;
}
