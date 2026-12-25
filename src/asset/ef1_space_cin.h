/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// CIN-01: Data-driven real-time 3D engine space cutscene scenes (.dfscript)
// replacing EF1's 512x384 pre-rendered Bink movies with native Vulkan 1.3
// ship/space rendering + original extracted audio tracks.

#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace df3::cin
{

struct SpaceCameraKey
{
	int64_t atMs = 0;
	float pos[3] = { -200.0f, 0.0f, 40.0f };
	float lookAt[3] = { 0.0f, 0.0f, 0.0f };
	float fov = 56.0f;
};

struct SpaceActor
{
	std::string model;
	int64_t startMs = 0;
	int64_t endMs = 60000;
	float pos0[3] = { 0.0f, 0.0f, 0.0f };
	float pos1[3] = { 0.0f, 0.0f, 0.0f };
	float angles0[3] = { 0.0f, 0.0f, 0.0f };
	float angles1[3] = { 0.0f, 0.0f, 0.0f };
	float targetRadius = 100.0f;
	float spinYawDegPerSec = 0.0f;
};

struct SpaceLight
{
	int64_t startMs = 0;
	int64_t endMs = 60000;
	float pos0[3] = { 200.0f, -200.0f, 200.0f };
	float pos1[3] = { 200.0f, -200.0f, 200.0f };
	float color[3] = { 1.0f, 0.95f, 0.9f };
	float intensity = 600.0f;
	float pulseHz = 0.0f;
};

struct SpaceBeam
{
	int64_t startMs = 0;
	int64_t endMs = 0;
	float from[3] = { 0.0f, 0.0f, 0.0f };
	float to[3] = { 0.0f, 0.0f, 0.0f };
	float color[3] = { 0.25f, 0.95f, 1.0f };
	float radius = 4.0f;
};

struct SpaceScene
{
	std::string id;
	std::string title;
	int64_t durationMs = 5000;
	std::string audio;
	std::string skydome;
	float skyRadius = 4000.0f;
	std::vector<SpaceCameraKey> cameraKeys;
	std::vector<SpaceActor> actors;
	std::vector<SpaceLight> lights;
	std::vector<SpaceBeam> beams;
};

struct SpaceCameraEval
{
	float pos[3] = { 0.0f, 0.0f, 0.0f };
	float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	float fov = 56.0f;
};

struct SpaceActorEval
{
	bool visible = false;
	float pos[3] = { 0.0f, 0.0f, 0.0f };
	float angles[3] = { 0.0f, 0.0f, 0.0f };
	float targetRadius = 100.0f;
};

bool ParseSpaceScene(const char* text, const char* path, SpaceScene& out, std::string& err);
void EvaluateSpaceCamera(const SpaceScene& scene, int64_t timeMs, SpaceCameraEval& out);
void EvaluateSpaceActor(const SpaceActor& actor, int64_t timeMs, SpaceActorEval& out);
void BuildLookAtAxis(const float eye[3], const float target[3], float axis[3][3]);

} // namespace df3::cin
