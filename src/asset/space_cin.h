/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// CIN-02: Data-driven real-time 3D engine space cutscene & opening-credits
// scenes (.dfscript) with Catmull-Rom camera splines, multi-shot montage cuts,
// timed voice/subtitle cues, and RmlUi vector credit cards.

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
	bool hardCut = false;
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
	float scale = 0.0f; // >0 overrides targetRadius normalization for multi-part ships.
	float spinYawDegPerSec = 0.0f;
	float bobAmp = 0.0f;
	float bobHz = 0.0f;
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

struct SpaceShot
{
	std::string id;
	int64_t startMs = 0;
	int64_t endMs = 0;
	std::string skydome;
	float skyRadius = 0.0f;
	std::string title;
	std::string caption;
};

struct SpaceVoiceCue
{
	int64_t atMs = 0;
	int64_t endMs = 0;
	std::string audio;
	std::string speaker;
	std::string text;
};

struct SpaceCreditCard
{
	int64_t startMs = 0;
	int64_t endMs = 0;
	std::string title;
	std::string subtitle;
	std::string role;
	std::string style = "starring";
	std::string align = "bottom-left";
};

struct SpaceScene
{
	std::string id;
	std::string title;
	int64_t durationMs = 5000;
	std::string audio;
	std::string skydome;
	float skyRadius = 4000.0f;
	float cameraDriftDeg = 0.18f;
	bool splineCamera = true;
	std::string nextScene;
	std::vector<SpaceCameraKey> cameraKeys;
	std::vector<SpaceActor> actors;
	std::vector<SpaceLight> lights;
	std::vector<SpaceBeam> beams;
	std::vector<SpaceShot> shots;
	std::vector<SpaceVoiceCue> voiceCues;
	std::vector<SpaceCreditCard> credits;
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
	float scale = 0.0f;
};

struct SpaceCreditEval
{
	const SpaceCreditCard* card = nullptr;
	float opacity = 0.0f;
};

bool ParseSpaceScene(const char* text, const char* path, SpaceScene& out, std::string& err);
void EvaluateSpaceCamera(const SpaceScene& scene, int64_t timeMs, SpaceCameraEval& out);
void EvaluateSpaceActor(const SpaceActor& actor, int64_t timeMs, SpaceActorEval& out);
const SpaceShot* EvaluateSpaceShot(const SpaceScene& scene, int64_t timeMs);
void EvaluateSpaceCredits(const SpaceScene& scene, int64_t timeMs, std::vector<SpaceCreditEval>& out);
const SpaceVoiceCue* EvaluateActiveSubtitleCue(const SpaceScene& scene, int64_t timeMs);
void CollectTriggeredVoiceCues(const SpaceScene& scene, int64_t prevTimeMs, int64_t curTimeMs,
							   std::vector<const SpaceVoiceCue*>& out);
void BuildLookAtAxis(const float eye[3], const float target[3], float axis[3][3]);

} // namespace df3::cin
