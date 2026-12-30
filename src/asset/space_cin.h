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

struct SpacePathKey
{
	int64_t atMs = 0;
	float pos[3] = { 0.0f, 0.0f, 0.0f };
	float rollDeg = 0.0f;
	float throttle = 1.0f;
};

struct SpaceLightRig
{
	bool enabled = false;
	float keyDir[3] = { 0.65f, -0.45f, 0.61f };
	float keyColor[3] = { 1.35f, 1.28f, 1.16f };
	float fillColor[3] = { 0.22f, 0.28f, 0.42f };
	float rimColor[3] = { 0.48f, 0.64f, 0.96f };
};

struct SpaceCameraKey
{
	int64_t atMs = 0;
	float pos[3] = { -200.0f, 0.0f, 40.0f };
	float lookAt[3] = { 0.0f, 0.0f, 0.0f };
	float fov = 56.0f;
	bool hardCut = false;
	// CIN-03: Space cinematography modes ("free", "attach", "track", "track_pair", "flyby").
	std::string mode;
	std::string targetActor;
	std::string secondaryActor;
	float localOffset[3] = { 0.0f, 0.0f, 0.0f };
	float shakeAmp = 0.0f;
	std::string dofActor;
	float dofAperture = 0.0f;
};

struct SpaceActor
{
	std::string id;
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
	// CIN-03: Multi-keyframe Catmull-Rom flight spline + curvature auto-banking + thrusters.
	std::vector<SpacePathKey> path;
	bool autoBank = false;
	float bankScale = 1.0f;
	float maxBankDeg = 55.0f;
	bool thrusters = false;
	int thrusterStyle = 0;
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
	// CIN-03: Optional actor/tag hardpoint attachment + beam sweep across target hull.
	std::string fromActor;
	std::string fromTag;
	float fromOffset[3] = { 0.0f, 0.0f, 0.0f };
	std::string toActor;
	std::string toTag;
	float toOffset[3] = { 0.0f, 0.0f, 0.0f };
	float toOffset1[3] = { 0.0f, 0.0f, 0.0f };
	bool hasSweep = false;
	int style = 0; // 0=phaser, 1=disruptor/plasma, 2=tractor/arc
};

struct SpaceTorpedo
{
	int64_t startMs = 0;
	int64_t endMs = 0;
	int64_t impactDurationMs = 750;
	std::string fromActor;
	std::string fromTag;
	float from[3] = { 0.0f, 0.0f, 0.0f };
	std::string toActor;
	std::string toTag;
	float to[3] = { 0.0f, 0.0f, 0.0f };
	float arcHeight = 28.0f;
	float color[3] = { 1.0f, 0.42f, 0.12f };
	float radius = 5.0f;
	float impactRadius = 26.0f;
	bool triggerShieldHit = true;
	float shieldColor[3] = { 0.22f, 0.72f, 1.0f };
};

struct SpaceShieldHit
{
	std::string actor;
	int64_t atMs = 0;
	int64_t durationMs = 900;
	float hitLocal[3] = { 1.0f, 0.0f, 0.0f };
	float color[3] = { 0.22f, 0.72f, 1.0f };
	float spread = 0.55f;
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
	SpaceLightRig lightRig;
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
	std::string icon;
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
	SpaceLightRig defaultLightRig;
	std::vector<SpaceCameraKey> cameraKeys;
	std::vector<SpaceActor> actors;
	std::vector<SpaceLight> lights;
	std::vector<SpaceBeam> beams;
	std::vector<SpaceTorpedo> torpedoes;
	std::vector<SpaceShieldHit> shieldHits;
	std::vector<SpaceShot> shots;
	std::vector<SpaceVoiceCue> voiceCues;
	std::vector<SpaceCreditCard> credits;
};

struct SpaceCameraEval
{
	float pos[3] = { 0.0f, 0.0f, 0.0f };
	float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	float fov = 56.0f;
	bool hardCut = false;
	bool dofEnable = false;
	float dofFocusDist = 0.0f;
	float dofAperture = 0.0f;
};

struct SpaceActorEval
{
	bool visible = false;
	float pos[3] = { 0.0f, 0.0f, 0.0f };
	float angles[3] = { 0.0f, 0.0f, 0.0f };
	float velocity[3] = { 0.0f, 0.0f, 0.0f };
	float targetRadius = 100.0f;
	float scale = 0.0f;
	float throttle = 1.0f;
};

struct SpaceTorpedoEval
{
	bool flying = false;
	bool impacting = false;
	float pos[3] = { 0.0f, 0.0f, 0.0f };
	float prevPos[3] = { 0.0f, 0.0f, 0.0f };
	float impactFrac = 0.0f;
};

struct SpaceShieldHitEval
{
	bool active = false;
	float intensity = 0.0f;
	float phase = 0.0f;
	float hitDirLocal[3] = { 1.0f, 0.0f, 0.0f };
	float color[3] = { 0.22f, 0.72f, 1.0f };
	float spread = 0.55f;
};

struct SpaceCreditEval
{
	const SpaceCreditCard* card = nullptr;
	float opacity = 0.0f;
};

bool ParseSpaceScene(const char* text, const char* path, SpaceScene& out, std::string& err);
int FindSpaceActorIndex(const SpaceScene& scene, const std::string& id);
void EvaluateSpaceCamera(const SpaceScene& scene, int64_t timeMs, SpaceCameraEval& out);
void EvaluateSpaceCameraWithActors(const SpaceScene& scene, int64_t timeMs,
								   const std::vector<SpaceActorEval>& actorEvals,
								   SpaceCameraEval& out);
void EvaluateSpaceActor(const SpaceActor& actor, int64_t timeMs, SpaceActorEval& out);
void EvaluateSpaceTorpedo(const SpaceTorpedo& torp, const float fromPos[3], const float toPos[3],
						  int64_t timeMs, SpaceTorpedoEval& out);
void EvaluateSpaceShieldHit(const SpaceShieldHit& hit, int64_t timeMs, SpaceShieldHitEval& out);
SpaceLightRig EvaluateActiveSpaceLightRig(const SpaceScene& scene, int64_t timeMs);
const SpaceShot* EvaluateSpaceShot(const SpaceScene& scene, int64_t timeMs);
void EvaluateSpaceCredits(const SpaceScene& scene, int64_t timeMs, std::vector<SpaceCreditEval>& out);
const SpaceVoiceCue* EvaluateActiveSubtitleCue(const SpaceScene& scene, int64_t timeMs);
void CollectTriggeredVoiceCues(const SpaceScene& scene, int64_t prevTimeMs, int64_t curTimeMs,
							   std::vector<const SpaceVoiceCue*>& out);
void BuildLookAtAxis(const float eye[3], const float target[3], float axis[3][3]);
std::string FormatCameraKeySnippet(int64_t atMs, const float pos[3], const float axis[3][3], float fov);

} // namespace df3::cin
