/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "asset/dfo.h"
#include "asset/dfo_anim.h"
#include "asset/dfo_df3.h"
#include "asset/dfo_facial.h"
#include "asset/dfo_runtime.h"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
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

std::shared_ptr<dfo_rt::DfoModel> BuildFaceRigModel()
{
	auto m = std::make_shared<dfo_rt::DfoModel>();
	dfo_df3::InitModelDefaults(m->dfo);

	auto addNode = [&](const char* name, int parent, float x, float y, float z) {
		Df2DfoNode n;
		n.name = name;
		n.parent = parent;
		n.t[0] = x;
		n.t[1] = y;
		n.t[2] = z;
		n.q[3] = 1.0f;
		const int idx = (int)m->dfo.nodes.size();
		m->dfo.nodes.push_back(n);
		return idx;
	};

	const int head = addNode("Head", -1, 0, 0, 64);
	const int face = addNode("FaceRoot", head, 3, 0, 2);
	const int jaw = addNode("Jaw", face, 1, 0, -2);
	addNode("Chin", jaw, 2, 0, -2);
	addNode("Tongue1", jaw, 1, 0, 0);
	addNode("Tongue2", jaw, 2, 0, 0);
	addNode("Eye_L", face, 2, 1.5f, 1.5f);
	addNode("Eye_R", face, 2, -1.5f, 1.5f);
	addNode("EyelidUpper_L", face, 2.2f, 1.5f, 1.9f);
	addNode("EyelidUpper_R", face, 2.2f, -1.5f, 1.9f);
	addNode("EyelidLower_L", face, 2.2f, 1.5f, 1.1f);
	addNode("EyelidLower_R", face, 2.2f, -1.5f, 1.1f);
	addNode("BrowInner_L", face, 2.4f, 0.8f, 2.6f);
	addNode("BrowInner_R", face, 2.4f, -0.8f, 2.6f);
	addNode("BrowMid_L", face, 2.3f, 1.6f, 2.7f);
	addNode("BrowMid_R", face, 2.3f, -1.6f, 2.7f);
	addNode("BrowOuter_L", face, 2.0f, 2.3f, 2.5f);
	addNode("BrowOuter_R", face, 2.0f, -2.3f, 2.5f);
	addNode("Nostril_L", face, 3.0f, 0.5f, 0.2f);
	addNode("Nostril_R", face, 3.0f, -0.5f, 0.2f);
	addNode("CheekUpper_L", face, 2.0f, 2.0f, 0.5f);
	addNode("CheekUpper_R", face, 2.0f, -2.0f, 0.5f);
	addNode("CheekLower_L", face, 1.8f, 2.0f, -1.0f);
	addNode("CheekLower_R", face, 1.8f, -2.0f, -1.0f);
	addNode("LipUpperCenter", face, 3.1f, 0.0f, -0.6f);
	addNode("LipUpperInner_L", face, 3.0f, 0.6f, -0.6f);
	addNode("LipUpperInner_R", face, 3.0f, -0.6f, -0.6f);
	addNode("LipCorner_L", face, 2.5f, 1.4f, -0.9f);
	addNode("LipCorner_R", face, 2.5f, -1.4f, -0.9f);
	addNode("LipLowerCenter", jaw, 2.1f, 0.0f, 0.8f);
	addNode("LipLowerInner_L", jaw, 2.0f, 0.6f, 0.8f);
	addNode("LipLowerInner_R", jaw, 2.0f, -0.6f, 0.8f);

	std::string err;
	CHECK(dfo_anim::Skeleton::FromDfo(m->dfo, m->ext, m->skeleton, err));
	return m;
}

void TestAdditivePoseMasking()
{
	std::vector<dfo_anim::BonePose> pose(3);
	std::vector<dfo_anim::BonePoseDelta> deltas(3);
	for (int i = 0; i < 3; ++i)
		deltas[(size_t)i].dt[2] = 2.0f;
	std::vector<uint8_t> mask = { 0, 1, 0 };

	dfo_anim::ApplyAdditivePose(pose, deltas, 0.5f, &mask);
	CHECK(std::fabs(pose[0].t[2]) < 1e-6f);
	CHECK(std::fabs(pose[1].t[2] - 1.0f) < 1e-5f);
	CHECK(std::fabs(pose[2].t[2]) < 1e-6f);
}

void TestVisemesEmotionsBlinkAndEyePreservation()
{
	auto model = BuildFaceRigModel();
	dfo_rt::DfoModelInstance inst;
	CHECK(inst.Init(model));
	CHECK(inst.facialLayer.hasRig);
	CHECK(inst.facialLayer.hasFullFace);

	const int jawIdx = model->FindBone("Jaw");
	const int eyeLIdx = model->FindBone("Eye_L");
	const int eyelidUL = model->FindBone("EyelidUpper_L");
	const int lipCornerL = model->FindBone("LipCorner_L");
	const int browInnerL = model->FindBone("BrowInner_L");
	CHECK(jawIdx >= 0 && eyeLIdx >= 0 && eyelidUL >= 0 && lipCornerL >= 0 && browInnerL >= 0);

	// Set a procedural eye gaze override on Eye_L and verify FacialLayer never clobbers it.
	const float eyeQ[4] = { 0.0f, 0.0f, 0.258819f, 0.965926f }; // ~30 deg Z
	CHECK(inst.SetBoneAngleOverride(eyeLIdx, eyeQ, dfo_rt::kAngleOverrideReplace));

	// Snap to viseme D (wide open) + Smile + full blink.
	inst.SetFacialState(4 /*D*/, 1.0f, (int)dfo_anim::FacialEmotion::Smile, 1.0f, 1.0f);
	inst.UpdatePose(0.1f, 0.016f, true);

	// Jaw should have rotated (non-identity quat).
	CHECK(std::fabs(inst.localPoses[(size_t)jawIdx].q[1]) > 0.1f);
	// LipCorner_L raised for smile.
	CHECK(inst.localPoses[(size_t)lipCornerL].t[2] > model->skeleton.nodes[(size_t)lipCornerL].t[2] + 0.1f);
	// EyelidUpper_L lowered for blink.
	CHECK(inst.localPoses[(size_t)eyelidUL].t[2] < model->skeleton.nodes[(size_t)eyelidUL].t[2] - 0.2f);
	// Eye_L gaze override strictly preserved.
	CHECK(std::fabs(inst.localPoses[(size_t)eyeLIdx].q[2] - eyeQ[2]) < 1e-5f);
	CHECK(std::fabs(inst.localPoses[(size_t)eyeLIdx].q[3] - eyeQ[3]) < 1e-5f);

	// Morph hints should reflect wide open + smile + blink.
	const auto hints = inst.facialLayer.ComputeMorphHints();
	CHECK(hints.jawOpen > 0.9f);
	CHECK(hints.mouthSmile > 0.9f);
	CHECK(hints.eyeBlink > 0.9f);

	// Switch to Angry without blink, step smoothly across multiple frames.
	inst.SetFacialState(0 /*X*/, 0.0f, (int)dfo_anim::FacialEmotion::Angry, 1.0f, 0.0f);
	for (int f = 1; f <= 30; ++f)
		inst.UpdatePose(0.1f + (float)f * 0.016f, 0.016f, false);
	CHECK(inst.localPoses[(size_t)browInnerL].t[2] < model->skeleton.nodes[(size_t)browInnerL].t[2] - 0.15f);
	CHECK(inst.facialLayer.smoothBlink < 0.05f);

	// Verify state serialization stays strictly unaffected by client-only facial state.
	std::vector<uint8_t> s1, s2;
	inst.SerializeState(s1);
	inst.SetFacialState(8 /*H*/, 1.0f, (int)dfo_anim::FacialEmotion::Surprised, 1.0f, 0.8f);
	inst.SerializeState(s2);
	CHECK(s1 == s2);

	// P5-3 (ENG-37): Extended emotions Sad, Fear, Disgust + ParseFacialEmotionName().
	CHECK(dfo_anim::ParseFacialEmotionName("sad") == dfo_anim::FacialEmotion::Sad);
	CHECK(dfo_anim::ParseFacialEmotionName("FEAR") == dfo_anim::FacialEmotion::Fear);
	CHECK(dfo_anim::ParseFacialEmotionName("disgust") == dfo_anim::FacialEmotion::Disgust);
	CHECK(dfo_anim::ParseFacialEmotionName("angry") == dfo_anim::FacialEmotion::Angry);
	CHECK(dfo_anim::ParseFacialEmotionName("neutral") == dfo_anim::FacialEmotion::Neutral);

	// Sad raises inner brows and lowers lip corners.
	inst.SetFacialState(0, 0.0f, (int)dfo_anim::FacialEmotion::Sad, 1.0f, 0.0f);
	inst.UpdatePose(0.5f, 0.016f, true);
	CHECK(inst.localPoses[(size_t)browInnerL].t[2] > model->skeleton.nodes[(size_t)browInnerL].t[2] + 0.08f);
	CHECK(inst.localPoses[(size_t)lipCornerL].t[2] < model->skeleton.nodes[(size_t)lipCornerL].t[2] - 0.10f);

	// Fear opens jaw and raises brows + upper eyelids.
	inst.SetFacialState(0, 0.0f, (int)dfo_anim::FacialEmotion::Fear, 1.0f, 0.0f);
	inst.UpdatePose(0.6f, 0.016f, true);
	CHECK(inst.localPoses[(size_t)eyelidUL].t[2] > model->skeleton.nodes[(size_t)eyelidUL].t[2] + 0.08f);
	CHECK(std::fabs(inst.localPoses[(size_t)jawIdx].q[1]) > 0.05f);

	// Disgust produces strong noseSneer morph hint and lowers brows.
	inst.SetFacialState(0, 0.0f, (int)dfo_anim::FacialEmotion::Disgust, 1.0f, 0.0f);
	inst.UpdatePose(0.7f, 0.016f, true);
	const auto disgustHints = inst.facialLayer.ComputeMorphHints();
	CHECK(disgustHints.noseSneer > 0.70f);
	CHECK(inst.localPoses[(size_t)browInnerL].t[2] < model->skeleton.nodes[(size_t)browInnerL].t[2] - 0.08f);
}

void TestRealDf3HumanoidRigIfPresent()
{
	const std::filesystem::path p = "/home/ivan/df3/repo/data/shared/model/players/df3_humanoid/model.dfo";
	if (!std::filesystem::is_regular_file(p))
		return;
	std::ifstream ifs(p, std::ios::binary);
	std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
	auto m = std::make_shared<dfo_rt::DfoModel>();
	std::vector<std::string> warnings;
	std::string err;
	const std::string pStr = p.string();
	CHECK(dfo_rt::DfoModel::LoadFromBytes(bytes.data(), bytes.size(), *m, warnings, err, pStr.c_str()));

	dfo_rt::DfoModelInstance inst;
	CHECK(inst.Init(m));
	CHECK(inst.facialLayer.hasFullFace);
	// All 35 driven facial slots (37 FaceRoot bones minus Eye_L/Eye_R gaze bones) must bind on df3_humanoid.
	int bound = 0;
	for (int b : inst.facialLayer.bones)
		if (b >= 0)
			++bound;
	CHECK(bound == (int)dfo_anim::FacialLayer::SlotCount);
}

} // namespace

int main()
{
	TestAdditivePoseMasking();
	TestVisemesEmotionsBlinkAndEyePreservation();
	TestRealDf3HumanoidRigIfPresent();
	if (gFails != 0)
		return 1;
	std::puts("dfo_facial_test: PASS");
	return 0;
}
