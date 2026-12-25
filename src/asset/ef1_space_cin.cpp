/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "asset/ef1_space_cin.h"
#include "core/dfscript.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace df3::cin
{

namespace
{

float SmoothStep(float t)
{
	t = std::clamp(t, 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

std::string NodeText(const dfscript::Node& node)
{
	std::string joined;
	for (size_t i = 0; i < node.items.size(); ++i)
	{
		if (i > 0) joined += " ";
		joined += node.items[i].text;
	}
	if (joined.size() >= 2 && joined.front() == '"' && joined.back() == '"')
		joined = joined.substr(1, joined.size() - 2);
	return joined;
}

bool ParseVec3(const dfscript::Node& node, float out[3])
{
	if (node.items.size() == 1 && node.items[0].bVector && node.items[0].vec.size() >= 3)
	{
		out[0] = std::strtof(node.items[0].vec[0].c_str(), nullptr);
		out[1] = std::strtof(node.items[0].vec[1].c_str(), nullptr);
		out[2] = std::strtof(node.items[0].vec[2].c_str(), nullptr);
		return true;
	}
	const std::string s = NodeText(node);
	return std::sscanf(s.c_str(), "%f %f %f", &out[0], &out[1], &out[2]) == 3;
}

bool ParseFloat(const dfscript::Node& node, float& out)
{
	const std::string s = NodeText(node);
	if (s.empty()) return false;
	char* end = nullptr;
	const float v = std::strtof(s.c_str(), &end);
	if (!end || end == s.c_str()) return false;
	out = v;
	return true;
}

bool ParseI64(const dfscript::Node& node, int64_t& out)
{
	const std::string s = NodeText(node);
	if (s.empty()) return false;
	char* end = nullptr;
	const long long v = std::strtoll(s.c_str(), &end, 10);
	if (!end || end == s.c_str()) return false;
	out = (int64_t)v;
	return true;
}

} // namespace

void BuildLookAtAxis(const float eye[3], const float target[3], float axis[3][3])
{
	float fwd[3] = { target[0] - eye[0], target[1] - eye[1], target[2] - eye[2] };
	float len = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
	if (len < 1e-5f)
	{
		fwd[0] = 1.0f; fwd[1] = 0.0f; fwd[2] = 0.0f;
	}
	else
	{
		fwd[0] /= len; fwd[1] /= len; fwd[2] /= len;
	}

	// Q3/DF3 coordinate frame: axis[0] = forward, axis[1] = left, axis[2] = up.
	float worldUp[3] = { 0.0f, 0.0f, 1.0f };
	if (std::fabs(fwd[2]) > 0.99f)
	{
		worldUp[0] = 0.0f; worldUp[1] = 1.0f; worldUp[2] = 0.0f;
	}
	// left = normalize(worldUp x fwd)
	float left[3] = {
		worldUp[1] * fwd[2] - worldUp[2] * fwd[1],
		worldUp[2] * fwd[0] - worldUp[0] * fwd[2],
		worldUp[0] * fwd[1] - worldUp[1] * fwd[0]
	};
	len = std::sqrt(left[0] * left[0] + left[1] * left[1] + left[2] * left[2]);
	if (len < 1e-5f)
	{
		left[0] = 0.0f; left[1] = 1.0f; left[2] = 0.0f;
	}
	else
	{
		left[0] /= len; left[1] /= len; left[2] /= len;
	}
	// up = fwd x left
	float up[3] = {
		fwd[1] * left[2] - fwd[2] * left[1],
		fwd[2] * left[0] - fwd[0] * left[2],
		fwd[0] * left[1] - fwd[1] * left[0]
	};

	for (int i = 0; i < 3; ++i)
	{
		axis[0][i] = fwd[i];
		axis[1][i] = left[i];
		axis[2][i] = up[i];
	}
}

bool ParseSpaceScene(const char* text, const char* path, SpaceScene& out, std::string& err)
{
	out = SpaceScene{};
	err.clear();
	if (!text || !text[0])
	{
		err = "empty space cinematic script";
		return false;
	}

	dfscript::File doc;
	if (!dfscript::Parse(text, std::strlen(text), path ? path : "<space_cin>", doc, err))
		return false;

	const dfscript::Node* root = nullptr;
	for (const auto& n : doc.sections)
	{
		if (n.bBlock && n.name == "cinematic")
		{
			root = &n;
			break;
		}
	}
	if (!root)
	{
		err = "missing `cinematic { ... }` block";
		return false;
	}

	auto hasPrefix = [](const std::string& s, const char* pre) {
		return s.rfind(pre, 0) == 0;
	};

	for (const auto& child : root->kids)
	{
		if (!child.bBlock)
		{
			if (child.name == "id") out.id = NodeText(child);
			else if (child.name == "title") out.title = NodeText(child);
			else if (child.name == "audio") out.audio = NodeText(child);
			else if (child.name == "skydome") out.skydome = NodeText(child);
			else if (child.name == "duration_ms") ParseI64(child, out.durationMs);
			else if (child.name == "sky_radius") ParseFloat(child, out.skyRadius);
			continue;
		}

		if (hasPrefix(child.name, "camera_key"))
		{
			SpaceCameraKey k;
			for (const auto& f : child.kids)
			{
				if (f.name == "at_ms") ParseI64(f, k.atMs);
				else if (f.name == "pos") ParseVec3(f, k.pos);
				else if (f.name == "look_at") ParseVec3(f, k.lookAt);
				else if (f.name == "fov") ParseFloat(f, k.fov);
			}
			out.cameraKeys.push_back(k);
		}
		else if (hasPrefix(child.name, "actor"))
		{
			SpaceActor a;
			a.endMs = out.durationMs;
			for (const auto& f : child.kids)
			{
				if (f.name == "model") a.model = NodeText(f);
				else if (f.name == "start_ms") ParseI64(f, a.startMs);
				else if (f.name == "end_ms") ParseI64(f, a.endMs);
				else if (f.name == "pos0") ParseVec3(f, a.pos0);
				else if (f.name == "pos1") ParseVec3(f, a.pos1);
				else if (f.name == "angles0") ParseVec3(f, a.angles0);
				else if (f.name == "angles1") ParseVec3(f, a.angles1);
				else if (f.name == "target_radius") ParseFloat(f, a.targetRadius);
				else if (f.name == "spin_yaw") ParseFloat(f, a.spinYawDegPerSec);
			}
			if (!a.model.empty())
				out.actors.push_back(std::move(a));
		}
		else if (hasPrefix(child.name, "light"))
		{
			SpaceLight l;
			l.endMs = out.durationMs;
			for (const auto& f : child.kids)
			{
				if (f.name == "start_ms") ParseI64(f, l.startMs);
				else if (f.name == "end_ms") ParseI64(f, l.endMs);
				else if (f.name == "pos0") ParseVec3(f, l.pos0);
				else if (f.name == "pos1") ParseVec3(f, l.pos1);
				else if (f.name == "color") ParseVec3(f, l.color);
				else if (f.name == "intensity") ParseFloat(f, l.intensity);
				else if (f.name == "pulse_hz") ParseFloat(f, l.pulseHz);
			}
			out.lights.push_back(l);
		}
		else if (hasPrefix(child.name, "beam"))
		{
			SpaceBeam b;
			b.endMs = out.durationMs;
			for (const auto& f : child.kids)
			{
				if (f.name == "start_ms") ParseI64(f, b.startMs);
				else if (f.name == "end_ms") ParseI64(f, b.endMs);
				else if (f.name == "from") ParseVec3(f, b.from);
				else if (f.name == "to") ParseVec3(f, b.to);
				else if (f.name == "color") ParseVec3(f, b.color);
				else if (f.name == "radius") ParseFloat(f, b.radius);
			}
			out.beams.push_back(b);
		}
	}

	if (out.durationMs <= 0)
	{
		err = "duration_ms must be > 0";
		return false;
	}
	if (out.cameraKeys.empty())
	{
		err = "at least one camera_key block is required";
		return false;
	}
	std::stable_sort(out.cameraKeys.begin(), out.cameraKeys.end(),
					 [](const SpaceCameraKey& a, const SpaceCameraKey& b) { return a.atMs < b.atMs; });
	return true;
}

void EvaluateSpaceCamera(const SpaceScene& scene, int64_t timeMs, SpaceCameraEval& out)
{
	if (scene.cameraKeys.empty())
	{
		out = SpaceCameraEval{};
		return;
	}
	if (scene.cameraKeys.size() == 1 || timeMs <= scene.cameraKeys.front().atMs)
	{
		const auto& k = scene.cameraKeys.front();
		std::memcpy(out.pos, k.pos, sizeof(out.pos));
		BuildLookAtAxis(k.pos, k.lookAt, out.axis);
		out.fov = k.fov;
		return;
	}
	if (timeMs >= scene.cameraKeys.back().atMs)
	{
		const auto& k = scene.cameraKeys.back();
		std::memcpy(out.pos, k.pos, sizeof(out.pos));
		BuildLookAtAxis(k.pos, k.lookAt, out.axis);
		out.fov = k.fov;
		return;
	}

	size_t idx = 0;
	while (idx + 1 < scene.cameraKeys.size() && scene.cameraKeys[idx + 1].atMs < timeMs)
		++idx;

	const auto& a = scene.cameraKeys[idx];
	const auto& b = scene.cameraKeys[idx + 1];
	const float span = (float)std::max<int64_t>(1, b.atMs - a.atMs);
	const float s = SmoothStep((float)(timeMs - a.atMs) / span);

	float look[3];
	for (int i = 0; i < 3; ++i)
	{
		out.pos[i] = a.pos[i] + (b.pos[i] - a.pos[i]) * s;
		look[i] = a.lookAt[i] + (b.lookAt[i] - a.lookAt[i]) * s;
	}
	out.fov = a.fov + (b.fov - a.fov) * s;
	BuildLookAtAxis(out.pos, look, out.axis);
}

void EvaluateSpaceActor(const SpaceActor& actor, int64_t timeMs, SpaceActorEval& out)
{
	if (timeMs < actor.startMs || timeMs > actor.endMs)
	{
		out.visible = false;
		return;
	}
	out.visible = true;
	const float span = (float)std::max<int64_t>(1, actor.endMs - actor.startMs);
	const float t = SmoothStep((float)(timeMs - actor.startMs) / span);
	for (int i = 0; i < 3; ++i)
	{
		out.pos[i] = actor.pos0[i] + (actor.pos1[i] - actor.pos0[i]) * t;
		out.angles[i] = actor.angles0[i] + (actor.angles1[i] - actor.angles0[i]) * t;
	}
	if (actor.spinYawDegPerSec != 0.0f)
		out.angles[1] += actor.spinYawDegPerSec * ((float)(timeMs - actor.startMs) * 0.001f);
	out.targetRadius = actor.targetRadius;
}

} // namespace df3::cin
