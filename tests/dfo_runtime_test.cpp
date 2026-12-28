/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ASan/UBSan unit tests for MDL-05 core runtime (src/asset/dfo_runtime.{h,cpp}):
//   - G2-03: Engine-side bone cache (no redundant recomputation when stationary)
//   - G2-04: Cached skinned collision trace (zero vertex re-skinning across
//            repeated traces while skeleton is unchanged; rebuilds on move)
//   - G2-01: Skin gore decal clipping against 6 planes (uaxis basis + depth
//            clipping + non-zero trace radius + UV in [0,1] + expiry pruning)
//   - G2-02: DfoInstanceList::AddModel refuses null/invalid model without
//            growing or leaving an empty slot
//   - SUBT visibility (default-off, no-descendants), VARS material overrides,
//     PNTS attachment socket evaluation, and strict state serialization.

#include "src/asset/dfo.h"
#include "src/asset/dfo_anim.h"
#include "src/asset/dfo_df3.h"
#include "src/asset/dfo_runtime.h"
#include "src/render/vulkan/tr_dfo_pose_batch.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <memory>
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

Df2DfoNode MakeNode(const char* name, int32_t parent, float tx, float ty, float tz)
{
	Df2DfoNode n;
	n.name = name;
	n.parent = parent;
	n.t[0] = tx;
	n.t[1] = ty;
	n.t[2] = tz;
	return n;
}

Df2DfoPoint MakePoint(const char* name, int32_t node, float tx, float ty, float tz)
{
	Df2DfoPoint p;
	p.name = name;
	p.node = node;
	p.t[0] = tx;
	p.t[1] = ty;
	p.t[2] = tz;
	return p;
}

std::shared_ptr<const dfo_rt::DfoModel> BuildQuadModel()
{
	// 2-bone model with a 20x20 quad on plane X=0 facing +X (CW in DF3:
	// (0,-10,-10), (0,-10,10), (0,10,10), (0,10,-10)).
	Df2Dfo dfo;
	dfo_df3::InitModelDefaults(dfo);
	dfo.materials = { "models/players/kyle/torso", "models/players/kyle/torso_blue" };
	dfo.nodes.push_back(MakeNode("Hips", -1, 0, 0, 0));
	dfo.nodes.push_back(MakeNode("Spine", 0, 0, 0, 10));
	dfo.points.push_back(MakePoint("*r_hand", 1, 5, 0, 2));

	Df2DfoMesh m0;
	m0.name = "torso";
	m0.node = 0;
	m0.positions = {
		0, -10, -10,
		0, -10,  10,
		0,  10,  10,
		0,  10, -10,
	};
	m0.normals = {
		1, 0, 0,
		1, 0, 0,
		1, 0, 0,
		1, 0, 0,
	};
	m0.uvs = { 0, 0, 0, 1, 1, 1, 1, 0 };
	Df2DfoSurface s0;
	s0.material = 0;
	s0.indices = { 0, 1, 2, 0, 2, 3 };
	m0.surfaces.push_back(s0);

	Df2DfoMesh m1 = m0;
	m1.name = "l_arm";
	dfo.geosets = { { m0, m1 } };

	dfo_df3::Extension ext;
	// IBMs for rest pose: Hips=I, Spine=T(0,0,-10)
	ext.skin.inverseBindMatrices = {
		1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0,   0, 1,
		1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, -10, 1,
	};
	dfo_df3::MeshSkin ms;
	ms.weightCount = 1;
	ms.joints = { 1, 1, 1, 1 };
	ms.weights = { 1, 1, 1, 1 };
	ext.skin.geosets = { { ms, ms } };
	ext.subtree.nodes = {
		{ "torso", -1, 0, 1 },
		{ "l_arm", 0, 0, 1 },
	};
	dfo_df3::VariantDef vdef;
	vdef.name = "blue";
	vdef.materials.push_back({ 0, 0, 1 });
	vdef.hiddenSubtrees.push_back(1);
	ext.variants.variants.push_back(vdef);

	std::vector<uint8_t> bytes;
	std::string err;
	Check(dfo_df3::Write(dfo, ext, bytes, err), "test model writes");

	auto model = std::make_shared<dfo_rt::DfoModel>();
	std::vector<std::string> warnings;
	Check(dfo_rt::DfoModel::LoadFromBytes(bytes.data(), bytes.size(), *model, warnings, err, "quad.dfo"),
		  "DfoModel::LoadFromBytes succeeds");
	return model;
}

void TestG202FailedCreationNoEmptySlot()
{
	dfo_rt::DfoInstanceList list;
	Check(list.AddModel(nullptr) == -1 && list.Size() == 0, "G2-02: failed AddModel leaves list size 0");

	auto model = BuildQuadModel();
	const int slot = list.AddModel(model);
	Check(slot == 0 && list.Size() == 1 && list.IsValid(0), "valid model added at slot 0");
	Check(list.AddModel(nullptr) == -1 && list.Size() == 1, "G2-02: failed second AddModel does not grow list");
	Check(list.RemoveModel(0) && list.Size() == 0, "RemoveModel shrinks trailing empty slots");
}

void TestG203AndG204CachesAndSubtreeVariants()
{
	auto model = BuildQuadModel();
	dfo_rt::DfoModelInstance inst;
	Check(inst.Init(model), "instance initializes");
	const uint64_t initBoneEvals = inst.boneEvalCount;

	// G2-03: Repeated UpdatePose with same time and no active clip does NOT recompute bones.
	inst.UpdatePose(0.0f, 0.0f);
	inst.UpdatePose(0.0f, 0.0f);
	Check(inst.boneEvalCount == initBoneEvals, "G2-03: stationary model skips redundant bone eval");

	// Socket evaluation on Spine (0,0,10) + local (5,0,2) = (5,0,12).
	dfo_anim::Mat3x4 sock;
	Check(inst.EvaluateSocket("*r_hand", sock) && Near(sock.m[3], 5.0f) && Near(sock.m[11], 12.0f),
		  "PNTS socket evaluates to exact model-space position");

	// G2-04: Repeated traces do NOT rebuild collision cache while skeleton hasn't moved.
	const float start[3] = { 10.0f, 0.0f, 0.0f };
	const float end[3] = { -10.0f, 0.0f, 0.0f };
	dfo_rt::TraceHit hit;
	Check(inst.TraceRay(start, end, 0.0f, hit) && hit.hit && Near(hit.fraction, 0.5f) && Near(hit.point[0], 0.0f),
		  "ray hits quad at X=0 (fraction 0.5)");
	Check(inst.collisionRebuildCount == 1, "first trace builds collision cache once");

	Check(inst.TraceRay(start, end, 0.0f, hit) && hit.hit, "second trace hits");
	Check(inst.TraceRay(start, end, 0.5f, hit) && hit.hit, "third non-zero-radius trace hits");
	Check(inst.collisionRebuildCount == 1, "G2-04: repeated traces reuse cached vertices without re-skinning");

	// Move skeleton via clip -> bone cache and collision cache both update.
	Df2Dfo clipDfo;
	dfo_df3::InitClipDefaults(clipDfo);
	clipDfo.nodes = model->dfo.nodes;
	clipDfo.clip.name = "shift_x";
	clipDfo.clip.fps = 20.0f;
	clipDfo.clip.frames = 2;
	Df2DfoTrack tr;
	tr.node = 1; // Spine shifts +4 in X
	tr.times = { 0.0f, 0.1f };
	tr.t = { 4, 0, 10, 4, 0, 10 };
	tr.q = { 0, 0, 0, 1, 0, 0, 0, 1 };
	clipDfo.clip.tracks.push_back(tr);
	dfo_anim::Clip clip;
	std::string err;
	Check(dfo_anim::Clip::FromDfo(clipDfo, dfo_df3::Extension{}, clip, err), "shift clip builds");

	inst.SetLayerClip(0, std::make_shared<dfo_anim::Clip>(clip), -1, 1.0f, false, 0.0f);
	inst.UpdatePose(0.05f, 0.0f, true); // explicit snap to shifted pose
	Check(inst.boneEvalCount == initBoneEvals + 1, "UpdatePose recomputes bones after clip change");

	// Now quad sits at X=+4 -> ray from +10 to -10 hits at fraction = (10-4)/20 = 0.3!
	Check(inst.TraceRay(start, end, 0.0f, hit) && hit.hit && Near(hit.point[0], 4.0f) && Near(hit.fraction, 0.3f),
		  "trace after skeleton move hits shifted quad at X=4");
	Check(inst.collisionRebuildCount == 2, "G2-04: collision cache rebuilds exactly once after skeleton moves");

	// SUBT + VARS checks.
	Check(inst.IsSubtreeVisible(0) && inst.IsSubtreeVisible(1), "both subtrees visible initially");
	Check(inst.SetVariant("blue"), "SetVariant(\"blue\") succeeds");
	Check(inst.ResolveMaterial(0, 0, 0) == 1, "VARS overrides torso material 0 -> 1");
	Check(inst.IsSubtreeVisible(0) && !inst.IsSubtreeVisible(1), "VARS hides l_arm");
	Check(inst.SetVariant(""), "clearing variant restores defaults");
	Check(inst.IsSubtreeVisible(1), "l_arm visible again");

	Check(inst.SetSubtreeFlags("torso", dfo_df3::kSubtNoDescendants), "set NODESCENDANTS on torso");
	Check(inst.IsSubtreeVisible(0) && !inst.IsSubtreeVisible(1), "SUBT NODESCENDANTS hides child l_arm");

	// Strict state serialization round-trip.
	std::vector<uint8_t> state;
	inst.SerializeState(state);
	dfo_rt::DfoModelInstance restored;
	Check(restored.Init(model) && restored.DeserializeState(state.data(), state.size(), err),
		  "instance state serializes and deserializes cleanly");
	Check(!restored.IsSubtreeVisible(1), "deserialized state preserves NODESCENDANTS flag");
	// Corrupt trailing byte refused.
	state.push_back(0xAA);
	Check(!restored.DeserializeState(state.data(), state.size(), err), "state with trailing bytes refused");
}

void TestG201SkinGoreClipping()
{
	auto model = BuildQuadModel();
	dfo_rt::DfoModelInstance inst;
	Check(inst.Init(model), "gore test instance initializes");
	// Hide duplicate overlapping l_arm so only torso quad is tested.
	inst.SetSubtreeFlags("l_arm", dfo_df3::kSubtDefaultOff);

	// Incoming ray along -X hitting (0, 0, 0) on the 20x20 quad; decal size 6x6, depth 4.
	const float hitLoc[3] = { 0.0f, 0.0f, 0.0f };
	const float rayDir[3] = { -1.0f, 0.0f, 0.0f };
	const float uaxis[3] = { 0.0f, 1.0f, 0.0f };
	Check(inst.AddSkinGore(hitLoc, rayDir, uaxis, 6.0f, 4.0f, 0.5f, 42, 1.0f, 2.0f, 5.0f),
		  "G2-01: AddSkinGore produces clipped triangles on front-facing quad");
	Check(inst.goreDecals.size() == 1 && !inst.goreDecals[0].triangles.empty(), "gore decal carries clipped geometry");

	// Every clipped vertex must lie strictly within [-3, +3] in Y and Z (6-plane clip!) and UV in [0, 1].
	bool allInside = true;
	for (const auto& tri : inst.goreDecals[0].triangles)
	{
		for (int v = 0; v < 3; ++v)
		{
			if (std::fabs(tri.pos[v][0]) > 2.01f || std::fabs(tri.pos[v][1]) > 3.01f || std::fabs(tri.pos[v][2]) > 3.01f)
				allInside = false;
			if (tri.uv[v][0] < -0.01f || tri.uv[v][0] > 1.01f || tri.uv[v][1] < -0.01f || tri.uv[v][1] > 1.01f)
				allInside = false;
		}
	}
	Check(allInside, "G2-01: all clipped gore vertices fit inside 6 clip planes with valid [0,1] UVs");

	// Depth clipping: hit far away (X = 100) with depth 4 must produce zero triangles.
	const float farHit[3] = { 100.0f, 0.0f, 0.0f };
	Check(!inst.AddSkinGore(farHit, rayDir, uaxis, 6.0f, 4.0f, 0.5f, 42, 1.0f, 2.0f, 5.0f),
		  "G2-01: depth clip rejects geometry outside +/-depth/2");

	// Expiry pruning.
	inst.PruneExpiredGore(4.0f);
	Check(inst.goreDecals.size() == 1, "gore decal persists before deleteTime");
	inst.PruneExpiredGore(5.5f);
	Check(inst.goreDecals.empty(), "gore decal pruned after deleteTime");
}

void TestEng54SkinnedRectangularCoolingGore()
{
	auto model = BuildQuadModel();
	dfo_rt::DfoModelInstance inst;
	Check(inst.Init(model), "ENG-54: gore instance initializes");
	inst.SetSubtreeFlags("l_arm", dfo_df3::kSubtDefaultOff);

	// 1. Rectangular saber slash projection: sizeU=14 along Y, sizeV=3 along Z.
	dfo_rt::SkinGoreDesc desc;
	desc.hitLoc[0] = 0.0f;
	desc.hitLoc[1] = 0.0f;
	desc.hitLoc[2] = 0.0f;
	desc.rayDir[0] = -1.0f;
	desc.rayDir[1] = 0.0f;
	desc.rayDir[2] = 0.0f;
	desc.uaxis[0] = 0.0f;
	desc.uaxis[1] = 1.0f;
	desc.uaxis[2] = 0.0f;
	desc.sizeU = 14.0f;
	desc.sizeV = 3.0f;
	desc.depth = 6.0f;
	desc.shaderHandle = 77;
	desc.curTimeSec = 10.0f;
	desc.fadeTimeSec = 2.0f;
	desc.deleteTimeSec = 12.5f;
	desc.rgba[0] = 1.0f;
	desc.rgba[1] = 0.45f;
	desc.rgba[2] = 0.10f;
	desc.rgba[3] = 1.0f;
	desc.rgbFade = true;

	Check(inst.AddSkinGore(desc), "ENG-54: rectangular AddSkinGore(SkinGoreDesc) succeeds");
	Check(inst.goreDecals.size() == 1, "ENG-54: one gore decal stored");

	std::vector<dfo_rt::EvaluatedGoreTri> evalTris;
	inst.EvaluateGoreTriangles(inst.goreDecals[0], evalTris);
	Check(!evalTris.empty(), "ENG-54: EvaluateGoreTriangles emits rest-pose triangles");

	float maxAbsY = 0.0f;
	float maxAbsZ = 0.0f;
	for (const auto& t : evalTris)
	{
		for (int v = 0; v < 3; ++v)
		{
			maxAbsY = std::max(maxAbsY, std::fabs(t.pos[v][1]));
			maxAbsZ = std::max(maxAbsZ, std::fabs(t.pos[v][2]));
		}
	}
	Check(Near(maxAbsY, 7.0f, 0.05f), "ENG-54: rectangular slash spans full sizeU/2 along uaxis");
	Check(Near(maxAbsZ, 1.5f, 0.05f), "ENG-54: rectangular slash stays narrow (sizeV/2) across vaxis");

	// 2. Skeletal / ragdoll deformation: translate Spine (bone 1, which drives torso) by (+10, +5, -3).
	std::vector<dfo_anim::Mat3x4> ragWorld = inst.worldMatrices;
	ragWorld[1].m[3] += 10.0f;
	ragWorld[1].m[7] += 5.0f;
	ragWorld[1].m[11] -= 3.0f;
	Check(inst.ApplyWorldBoneMatrices(ragWorld.data(), ragWorld.size()),
		  "ENG-54: ApplyWorldBoneMatrices updates pose");

	std::vector<dfo_rt::EvaluatedGoreTri> movedTris;
	inst.EvaluateGoreTriangles(inst.goreDecals[0], movedTris);
	Check(movedTris.size() == evalTris.size(), "ENG-54: deformed triangle count matches");
	bool followsBone = !movedTris.empty();
	for (size_t ti = 0; ti < movedTris.size() && ti < evalTris.size(); ++ti)
	{
		for (int v = 0; v < 3; ++v)
		{
			if (!Near(movedTris[ti].pos[v][0], evalTris[ti].pos[v][0] + 10.0f, 1e-3f) ||
				!Near(movedTris[ti].pos[v][1], evalTris[ti].pos[v][1] + 5.0f, 1e-3f) ||
				!Near(movedTris[ti].pos[v][2], evalTris[ti].pos[v][2] - 3.0f, 1e-3f))
			{
				followsBone = false;
			}
		}
	}
	Check(followsBone, "ENG-54: skinned gore vertices deform rigidly with bone/ragdoll pose");

	// 3. Severed subtree hides attached gore automatically.
	inst.SetSubtreeFlags("torso", dfo_df3::kSubtDefaultOff);
	inst.EvaluateGoreTriangles(inst.goreDecals[0], movedTris);
	Check(movedTris.empty(), "ENG-54: hiding severed subtree hides its attached gore decals");
	inst.SetSubtreeFlags("torso", 0u);

	// 4. Cooling glow (rgbFade) and persistent burn color math.
	uint8_t rgba[4] = {};
	Check(dfo_rt::ComputeGoreColor(inst.goreDecals[0], 10.2f, rgba), "ENG-54: glow full bright before fade window");
	Check(rgba[0] == 255 && rgba[1] > 100 && rgba[3] == 255, "ENG-54: glow initial RGB and full alpha");
	Check(dfo_rt::ComputeGoreColor(inst.goreDecals[0], 11.5f, rgba), "ENG-54: glow halfway through cooling window");
	Check(rgba[0] > 40 && rgba[0] < 90 && rgba[3] == 255, "ENG-54: rgbFade cools quadratically while keeping alpha");
	Check(!dfo_rt::ComputeGoreColor(inst.goreDecals[0], 12.6f, rgba), "ENG-54: glow expired past deleteTimeSec");

	// Persistent burn decal (deleteTimeSec <= 0) never expires and keeps full alpha.
	// Target the shifted torso plane (X=10, Y=5, Z=-3) after ragdoll pose update.
	desc.hitLoc[0] = 10.0f;
	desc.hitLoc[1] = 5.0f;
	desc.hitLoc[2] = -3.0f;
	desc.shaderHandle = 78;
	desc.deleteTimeSec = 0.0f;
	desc.fadeTimeSec = 0.0f;
	desc.rgbFade = false;
	desc.rgba[0] = 1.0f;
	desc.rgba[1] = 1.0f;
	desc.rgba[2] = 1.0f;
	desc.rgba[3] = 0.9f;
	Check(inst.AddSkinGore(desc), "ENG-54: persistent burn decal added");
	Check(dfo_rt::ComputeGoreColor(inst.goreDecals.back(), 9999.0f, rgba), "ENG-54: persistent burn never expires");
	Check(rgba[0] == 255 && rgba[3] >= 225, "ENG-54: persistent burn preserves alpha");

	// 5. FIFO cap enforcement.
	for (size_t i = 0; i < dfo_rt::kMaxSkinGorePerInstance + 8; ++i)
	{
		desc.shaderHandle = 100 + (int)i;
		Check(inst.AddSkinGore(desc), "ENG-54: FIFO cap AddSkinGore succeeds");
	}
	Check(inst.goreDecals.size() == dfo_rt::kMaxSkinGorePerInstance,
		  "ENG-54: goreDecals stays bounded at kMaxSkinGorePerInstance");
}

void TestEng02DirectPoseSkinMatricesGore()
{
	auto model = BuildQuadModel();
	dfo_rt::DfoModelInstance inst;
	Check(inst.Init(model), "ENG-02: direct-pose instance initializes");
	inst.SetSubtreeFlags("l_arm", dfo_df3::kSubtDefaultOff);

	// Prime the collision cache at rest pose first so we prove cache invalidation works.
	dfo_rt::SkinGoreDesc missCheck;
	missCheck.hitLoc[0] = 8.0f;
	missCheck.hitLoc[1] = -4.0f;
	missCheck.hitLoc[2] = 2.0f;
	missCheck.rayDir[0] = -1.0f;
	missCheck.uaxis[1] = 1.0f;
	missCheck.sizeU = 4.0f;
	missCheck.sizeV = 4.0f;
	missCheck.depth = 3.0f;
	missCheck.shaderHandle = 1;
	Check(!inst.AddSkinGore(missCheck), "ENG-02: rest-pose cache misses shifted hit point");

	// Mimic RE_AddDfoEntityScorch direct-pose injection: overwrite skinMatrices[1] with (+8, -4, +2).
	Check(inst.skinMatrices.size() >= 2, "ENG-02: model has at least 2 skin matrices");
	inst.skinMatrices[1].m[3] += 8.0f;
	inst.skinMatrices[1].m[7] -= 4.0f;
	inst.skinMatrices[1].m[11] += 2.0f;
	inst.collisionValid = false;
	++inst.poseGeneration;

	dfo_rt::SkinGoreDesc hitDesc = missCheck;
	hitDesc.shaderHandle = 91;
	hitDesc.curTimeSec = 5.0f;
	hitDesc.fadeTimeSec = 1.8f;
	hitDesc.deleteTimeSec = 6.8f;
	hitDesc.rgbFade = true;
	Check(inst.AddSkinGore(hitDesc), "ENG-02: direct-pose AddSkinGore hits shifted torso after cache invalidation");
	Check(inst.goreDecals.size() == 1, "ENG-02: one direct-pose gore decal stored");

	std::vector<dfo_rt::EvaluatedGoreTri> trisAtHit;
	inst.EvaluateGoreTriangles(inst.goreDecals[0], trisAtHit);
	Check(!trisAtHit.empty(), "ENG-02: EvaluateGoreTriangles emits triangles at hit pose");

	// Rotate bone 1 by +90 deg around Z and shift to (0, 12, -5) directly in skinMatrices.
	dfo_anim::Mat3x4 rotZ90{};
	rotZ90.m[0] = 0.0f;  rotZ90.m[1] = -1.0f; rotZ90.m[2] = 0.0f; rotZ90.m[3] = 0.0f;
	rotZ90.m[4] = 1.0f;  rotZ90.m[5] = 0.0f;  rotZ90.m[6] = 0.0f; rotZ90.m[7] = 12.0f;
	rotZ90.m[8] = 0.0f;  rotZ90.m[9] = 0.0f;  rotZ90.m[10] = 1.0f; rotZ90.m[11] = -5.0f;
	inst.skinMatrices[1] = rotZ90;
	inst.collisionValid = false;
	++inst.poseGeneration;

	std::vector<dfo_rt::EvaluatedGoreTri> trisRotated;
	inst.EvaluateGoreTriangles(inst.goreDecals[0], trisRotated);
	Check(trisRotated.size() == trisAtHit.size(), "ENG-02: rotated direct-pose triangle count matches");

	// Rest torso normal was (+1, 0, 0); after +90 deg Z rotation it must point along (+0, +1, 0),
	// and vertex positions must map from bind (0, y, z) -> (-y, 12 + 0, z - 5).
	bool rotatedOk = !trisRotated.empty();
	for (size_t ti = 0; ti < trisRotated.size() && ti < trisAtHit.size(); ++ti)
	{
		for (int v = 0; v < 3; ++v)
		{
			const float bindY = trisAtHit[ti].pos[v][1] + 4.0f;
			const float bindZ = trisAtHit[ti].pos[v][2] - 2.0f;
			const float expX = -bindY;
			const float expY = 12.0f;
			const float expZ = bindZ - 5.0f;
			if (!Near(trisRotated[ti].pos[v][0], expX, 0.1f) ||
				!Near(trisRotated[ti].pos[v][1], expY, 0.1f) ||
				!Near(trisRotated[ti].pos[v][2], expZ, 0.1f) ||
				!Near(trisRotated[ti].normal[v][0], 0.0f, 1e-2f) ||
				!Near(trisRotated[ti].normal[v][1], 1.0f, 1e-2f) ||
				!Near(trisRotated[ti].normal[v][2], 0.0f, 1e-2f))
			{
				rotatedOk = false;
			}
		}
	}
	Check(rotatedOk, "ENG-02: direct-pose gore positions and normals follow rotated skinMatrices");
}

void TestG2BoneAnglesToQuatParity()
{
	dfo_anim::Skeleton skel;
	Df2DfoNode root{};
	root.name = "lower_lumbar";
	root.parent = -1;
	skel.nodes.push_back(root);
	skel.topoOrder = { 0 };

	auto evalQuatToMat = [&](const float q[4]) -> dfo_anim::Mat3x4 {
		std::vector<dfo_anim::BonePose> poses(1);
		std::memcpy(poses[0].q, q, 16);
		std::vector<dfo_anim::Mat3x4> world;
		dfo_anim::ComputeWorldMatrices(skel, poses, world);
		return world[0];
	};
	auto checkMatNear = [](const dfo_anim::Mat3x4& a, const float exp3x3[3][3], const char* msg) {
		float maxErr = 0.0f;
		for (int r = 0; r < 3; ++r)
			for (int c = 0; c < 3; ++c)
				maxErr = std::max(maxErr, std::fabs(a.m[r * 4 + c] - exp3x3[r][c]));
		Check(maxErr < 1e-4f, msg);
	};

	// Humanoid lumbar/neck/head aim convention: (POSITIVE_X, NEGATIVE_Y, NEGATIVE_Z), POSTMULT.
	// Migrated .dfo skeletons carry the G2->DF3 +90 deg Z basis change P ((-y, x, z)),
	// so bone-space rotations are conjugated by P: R_df3 = P * R_g2 * P^T.
	// Verify on a real humanoid Spine1 rest frame (+X=(0,-1,0), +Y=(0,0,1), +Z=(-1,0,0)):
	//   YAW +30   -> pure world +Z rotation (+30 deg)
	//   PITCH +30 -> pure world +Y rotation (+30 deg)
	//   ROLL +20  -> pure world -X rotation (+20 deg)
	{
		const float wRot[3][3] = {
			{ 0.0f, 0.0f, -1.0f },
			{ -1.0f, 0.0f, 0.0f },
			{ 0.0f, 1.0f, 0.0f },
		};
		auto worldDeltaForAngles = [&](const float ang[3]) -> dfo_anim::Mat3x4 {
			float q[4];
			dfo_rt::G2BoneAnglesToQuat(ang, dfo_rt::BoneOrient::PosX, dfo_rt::BoneOrient::NegY, dfo_rt::BoneOrient::NegZ,
									   true, q);
			const dfo_anim::Mat3x4 r = evalQuatToMat(q);
			// W_rot * R * W_rot^T
			float wr[3][3] = {};
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j)
					for (int k = 0; k < 3; ++k)
						wr[i][j] += wRot[i][k] * r.m[k * 4 + j];
			dfo_anim::Mat3x4 out;
			std::memset(out.m, 0, sizeof(out.m));
			for (int i = 0; i < 3; ++i)
				for (int j = 0; j < 3; ++j)
					for (int k = 0; k < 3; ++k)
						out.m[i * 4 + j] += wr[i][k] * wRot[j][k];
			return out;
		};

		const float c30 = std::cos(30.0f * 3.14159265358979323846f / 180.0f);
		const float s30 = 0.5f;
		// Pure YAW +30 around world +Z.
		{
			const float ang[3] = { 0.0f, 30.0f, 0.0f };
			const float exp[3][3] = {
				{ c30, -s30, 0.0f },
				{ s30, c30, 0.0f },
				{ 0.0f, 0.0f, 1.0f },
			};
			checkMatNear(worldDeltaForAngles(ang), exp, "Spine1 YAW +30 rotates purely around world +Z");
		}
		// Pure PITCH +30 around world +Y.
		{
			const float ang[3] = { 30.0f, 0.0f, 0.0f };
			const float exp[3][3] = {
				{ c30, 0.0f, s30 },
				{ 0.0f, 1.0f, 0.0f },
				{ -s30, 0.0f, c30 },
			};
			checkMatNear(worldDeltaForAngles(ang), exp, "Spine1 PITCH +30 rotates purely around world +Y");
		}
		// Pure ROLL +20 around world -X.
		{
			const float ang[3] = { 0.0f, 0.0f, 20.0f };
			const float c20 = std::cos(20.0f * 3.14159265358979323846f / 180.0f);
			const float s20 = std::sin(20.0f * 3.14159265358979323846f / 180.0f);
			const float exp[3][3] = {
				{ 1.0f, 0.0f, 0.0f },
				{ 0.0f, c20, s20 },
				{ 0.0f, -s20, c20 },
			};
			checkMatNear(worldDeltaForAngles(ang), exp, "Spine1 ROLL +20 rotates purely around world -X");
		}
	}

	// Combined (pitch=15, yaw=35, roll=10) verifies exact P * R_g2(Z*Y*X) * P^T parity.
	{
		const float ang[3] = { 15.0f, 35.0f, 10.0f };
		float q[4];
		dfo_rt::G2BoneAnglesToQuat(ang, dfo_rt::BoneOrient::PosX, dfo_rt::BoneOrient::NegY, dfo_rt::BoneOrient::NegZ,
								   true, q);
		const dfo_anim::Mat3x4 m = evalQuatToMat(q);
		const float exp[3][3] = {
			{ 0.832486f, -0.167731f, 0.528047f },
			{ -0.003953f, 0.951251f, 0.308392f },
			{ -0.554032f, -0.258819f, 0.791240f },
		};
		checkMatNear(m, exp, "G2BoneAnglesToQuat combined (15,35,10) matches P * R_g2 * P^T");
	}
}

void TestCrossfadePreservedOnSameTickAndLoopWrapSlerp()
{
	const auto model = BuildQuadModel();
	dfo_rt::DfoModelInstance inst;
	Check(inst.Init(model), "crossfade/wrap model initializes");

	// Build a 2-keyframe clip at 20 fps (t = 0.0 -> X=0, t = 0.05 -> X=10, duration = 0.05s).
	Df2Dfo clipDfo;
	dfo_df3::InitClipDefaults(clipDfo);
	clipDfo.nodes = model->dfo.nodes;
	clipDfo.clip.name = "loop_x";
	clipDfo.clip.fps = 20.0f;
	clipDfo.clip.frames = 2;
	Df2DfoTrack tr;
	tr.node = 1; // Spine
	tr.times = { 0.0f, 0.05f };
	tr.t = { 0.0f, 0.0f, 10.0f, 10.0f, 0.0f, 10.0f };
	tr.q = { 0, 0, 0, 1, 0, 0, 0, 1 };
	clipDfo.clip.tracks.push_back(tr);

	dfo_anim::Clip clip;
	std::string err;
	Check(dfo_anim::Clip::FromDfo(clipDfo, dfo_df3::Extension{}, clip, err), "loop clip builds");
	auto clipPtr = std::make_shared<dfo_anim::Clip>(clip);

	// 1. Wrap seam interpolation: at t = 0.075s (halfway from last key 0.05s back to key 0 at 0.10s),
	//    SampleClip with loop=true must interpolate to X=5.0f (not clamp or jump to X=0).
	dfo_anim::ClipBinding bind = dfo_anim::ClipBinding::Bind(*clipPtr, model->skeleton);
	std::vector<dfo_anim::BonePose> sampled;
	dfo_anim::SampleClip(*clipPtr, bind, model->skeleton, 0.075f, sampled, true);
	Check(Near(sampled[1].t[0], 5.0f, 1e-3f), "SampleClip loop wrap seam interpolates from last key back to key 0");

	// 2. Crossfade preservation: repeated same-tick UpdatePose(t, 0.0f) with rateK > 0
	//    must NOT snap blender.current to target.
	inst.blender.rateK = 10.0f;
	inst.SetLayerClip(0, clipPtr, -1, 0.0f, false, 0.0f);
	inst.UpdatePose(0.0f, 0.0f, true); // initial snap at X=0
	Check(Near(inst.localPoses[1].t[0], 0.0f, 1e-4f), "initial pose snapped at X=0");

	inst.layers[0].timeSec = 0.05f; // jump target to X=10
	inst.MarkPoseDirty();
	inst.UpdatePose(0.0f, 0.0f); // same-tick re-eval (dtSec == 0) must keep X=0
	Check(Near(inst.localPoses[1].t[0], 0.0f, 1e-4f),
		  "same-tick UpdatePose(dt=0) preserves active crossfade instead of snapping");

	inst.MarkPoseDirty();
	inst.UpdatePose(0.05f, 0.05f); // advance dt=0.05s -> moves smoothly part-way toward X=10
	const float midX = inst.localPoses[1].t[0];
	Check(midX > 2.0f && midX < 8.0f, "advancing dt steps crossfade smoothly toward target");

	inst.MarkPoseDirty();
	inst.UpdatePose(0.05f, 0.0f); // another same-tick re-eval must hold midX
	Check(Near(inst.localPoses[1].t[0], midX, 1e-4f),
		  "second same-tick UpdatePose(dt=0) holds mid-blend pose");
}

void TestJob02ParallelPoseBatch()
{
	auto model = BuildQuadModel();

	Df2Dfo clipDfo;
	dfo_df3::InitClipDefaults(clipDfo);
	clipDfo.nodes = model->dfo.nodes;
	clipDfo.clip.name = "job02_batch";
	clipDfo.clip.fps = 20.0f;
	clipDfo.clip.frames = 4;
	Df2DfoTrack tr;
	tr.node = 1;
	tr.times = { 0.0f, 0.05f, 0.10f, 0.15f };
	tr.t = {
		0.0f, 0.0f, 10.0f,
		4.0f, 1.0f, 10.0f,
		8.0f, 2.0f, 10.0f,
		12.0f, 3.0f, 10.0f,
	};
	tr.q = {
		0, 0, 0, 1,
		0, 0, 0, 1,
		0, 0, 0, 1,
		0, 0, 0, 1,
	};
	clipDfo.clip.tracks.push_back(tr);

	dfo_anim::Clip clip;
	std::string err;
	Check(dfo_anim::Clip::FromDfo(clipDfo, dfo_df3::Extension{}, clip, err), "JOB-02 clip builds");
	auto clipPtr = std::make_shared<dfo_anim::Clip>(clip);

	constexpr size_t kEntityCount = 24;
	std::vector<dfo_rt::DfoModelInstance> serial(kEntityCount);
	std::vector<dfo_rt::DfoModelInstance> parallel(kEntityCount);

	std::vector<uint64_t> evalBefore(kEntityCount, 0);
	for (size_t i = 0; i < kEntityCount; ++i)
	{
		serial[i].Init(model);
		parallel[i].Init(model);
		const float startSec = 0.005f * (float)i;
		serial[i].SetLayerClip(0, clipPtr, -1, 0.0f, true, startSec);
		parallel[i].SetLayerClip(0, clipPtr, -1, 0.0f, true, startSec);
		evalBefore[i] = parallel[i].boneEvalCount;
		serial[i].UpdatePose(0.10f, 0.05f, true);
	}

	// Include duplicate pointers and nullptrs to verify DeduplicateInstances()
	// prevents double-evaluation and data races.
	std::vector<dfo_rt::DfoModelInstance*> batch;
	batch.push_back(nullptr);
	for (size_t i = 0; i < kEntityCount; ++i)
	{
		batch.push_back(&parallel[i]);
		if ((i % 3) == 0)
			batch.push_back(&parallel[i]);
	}
	batch.push_back(nullptr);

	df3Jobs::Init(4);
	const size_t evaluated = df3::dfo_jobs::DispatchPoseBatch(
		batch,
		[](dfo_rt::DfoModelInstance* inst)
		{
			inst->UpdatePose(0.10f, 0.05f, true);
		});
	df3Jobs::Shutdown();

	Check(evaluated == kEntityCount, "JOB-02 DispatchPoseBatch deduplicates nulls and duplicate pointers");
	for (size_t i = 0; i < kEntityCount; ++i)
	{
		Check(parallel[i].boneEvalCount == evalBefore[i] + 1, "JOB-02 each unique instance evaluated exactly once");
		Check(parallel[i].skinMatrices.size() == serial[i].skinMatrices.size(),
			  "JOB-02 parallel skin matrix count matches serial");
		for (size_t b = 0; b < serial[i].skinMatrices.size(); ++b)
		{
			for (int k = 0; k < 12; ++k)
			{
				Check(Near(parallel[i].skinMatrices[b].m[k], serial[i].skinMatrices[b].m[k], 1e-5f),
					  "JOB-02 parallel skin matrix bit-matches serial reference");
			}
		}
	}

	// Verify 0-worker inline fallback still evaluates cleanly.
	std::vector<dfo_rt::DfoModelInstance*> inlineBatch = { &parallel[0], &parallel[1], &parallel[0] };
	parallel[0].MarkPoseDirty();
	parallel[1].MarkPoseDirty();
	const uint64_t b0 = parallel[0].boneEvalCount;
	const uint64_t b1 = parallel[1].boneEvalCount;
	const size_t inlineEval = df3::dfo_jobs::DispatchPoseBatch(
		inlineBatch,
		[](dfo_rt::DfoModelInstance* inst)
		{
			inst->UpdatePose(0.12f, 0.02f, false);
		});
	Check(inlineEval == 2, "JOB-02 inline fallback deduplicates and evaluates all unique instances");
	Check(parallel[0].boneEvalCount == b0 + 1 && parallel[1].boneEvalCount == b1 + 1,
		  "JOB-02 inline fallback increments boneEvalCount once per unique instance");
}

} // namespace

int main()
{
	TestG202FailedCreationNoEmptySlot();
	TestG203AndG204CachesAndSubtreeVariants();
	TestG201SkinGoreClipping();
	TestEng54SkinnedRectangularCoolingGore();
	TestEng02DirectPoseSkinMatricesGore();
	TestG2BoneAnglesToQuatParity();
	TestCrossfadePreservedOnSameTickAndLoopWrapSlerp();
	TestJob02ParallelPoseBatch();
	if (gFailures == 0)
	{
		std::printf("dfo_runtime_test: all checks passed\n");
		return 0;
	}
	std::fprintf(stderr, "dfo_runtime_test: %d failure(s)\n", gFailures);
	return 1;
}
