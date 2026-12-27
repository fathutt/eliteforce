/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "asset/space_cin.h"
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

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegToRad = kPi / 180.0f;

float SmoothStep(float t)
{
	t = std::clamp(t, 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

float CatmullRomScalar(float p0, float p1, float p2, float p3, float t)
{
	const float t2 = t * t;
	const float t3 = t2 * t;
	return 0.5f * ((2.0f * p1) +
				   (-p0 + p2) * t +
				   (2.0f * p0 - 5.0f * p1 + 4.0f * p2 - p3) * t2 +
				   (-p0 + 3.0f * p1 - 3.0f * p2 + p3) * t3);
}

void ApplySmallAngularDrift(float axis[3][3], float yawDeg, float pitchDeg)
{
	if (std::fabs(yawDeg) < 1e-5f && std::fabs(pitchDeg) < 1e-5f)
		return;

	const float yaw = yawDeg * kDegToRad;
	const float pitch = pitchDeg * kDegToRad;
	float fwd[3];
	for (int i = 0; i < 3; ++i)
		fwd[i] = axis[0][i] + axis[1][i] * std::sin(yaw) + axis[2][i] * std::sin(pitch);

	float len = std::sqrt(fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2]);
	if (len < 1e-5f)
		return;
	for (int i = 0; i < 3; ++i)
		fwd[i] /= len;

	// Re-orthogonalize against previous up vector so roll stays locked.
	float left[3] = {
		axis[2][1] * fwd[2] - axis[2][2] * fwd[1],
		axis[2][2] * fwd[0] - axis[2][0] * fwd[2],
		axis[2][0] * fwd[1] - axis[2][1] * fwd[0]
	};
	len = std::sqrt(left[0] * left[0] + left[1] * left[1] + left[2] * left[2]);
	if (len < 1e-5f)
		return;
	for (int i = 0; i < 3; ++i)
		left[i] /= len;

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

std::string NodeText(const dfscript::Node& node)
{
	std::string joined;
	for (size_t i = 0; i < node.items.size(); ++i)
	{
		if (i > 0)
		{
			// dfscript splits quoted text on commas; restore thousands vs prose commas.
			const std::string& prev = node.items[i - 1].text;
			const std::string& cur = node.items[i].text;
			const bool isDigitPrev = !prev.empty() && prev.back() >= '0' && prev.back() <= '9';
			const bool isDigitCur = !cur.empty() && cur.front() >= '0' && cur.front() <= '9';
			joined += (isDigitPrev && isDigitCur) ? "," : ", ";
		}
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

bool ParseBool(const dfscript::Node& node, bool& out)
{
	const std::string s = NodeText(node);
	if (s == "yes" || s == "true" || s == "1")
	{
		out = true;
		return true;
	}
	if (s == "no" || s == "false" || s == "0")
	{
		out = false;
		return true;
	}
	return false;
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
			else if (child.name == "next_scene") out.nextScene = NodeText(child);
			else if (child.name == "duration_ms") ParseI64(child, out.durationMs);
			else if (child.name == "sky_radius") ParseFloat(child, out.skyRadius);
			else if (child.name == "camera_drift_deg") ParseFloat(child, out.cameraDriftDeg);
			else if (child.name == "camera_spline") ParseBool(child, out.splineCamera);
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
				else if (f.name == "cut") ParseBool(f, k.hardCut);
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
				else if (f.name == "scale") ParseFloat(f, a.scale);
				else if (f.name == "spin_yaw") ParseFloat(f, a.spinYawDegPerSec);
				else if (f.name == "bob_amp") ParseFloat(f, a.bobAmp);
				else if (f.name == "bob_hz") ParseFloat(f, a.bobHz);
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
		else if (hasPrefix(child.name, "shot"))
		{
			SpaceShot s;
			s.endMs = out.durationMs;
			for (const auto& f : child.kids)
			{
				if (f.name == "id") s.id = NodeText(f);
				else if (f.name == "start_ms") ParseI64(f, s.startMs);
				else if (f.name == "end_ms") ParseI64(f, s.endMs);
				else if (f.name == "skydome") s.skydome = NodeText(f);
				else if (f.name == "sky_radius") ParseFloat(f, s.skyRadius);
				else if (f.name == "title") s.title = NodeText(f);
				else if (f.name == "caption") s.caption = NodeText(f);
			}
			out.shots.push_back(std::move(s));
		}
		else if (hasPrefix(child.name, "voice") || hasPrefix(child.name, "cue"))
		{
			SpaceVoiceCue v;
			for (const auto& f : child.kids)
			{
				if (f.name == "at_ms") ParseI64(f, v.atMs);
				else if (f.name == "end_ms") ParseI64(f, v.endMs);
				else if (f.name == "audio") v.audio = NodeText(f);
				else if (f.name == "speaker") v.speaker = NodeText(f);
				else if (f.name == "text") v.text = NodeText(f);
			}
			if (v.endMs <= v.atMs)
				v.endMs = v.atMs + 4500;
			out.voiceCues.push_back(std::move(v));
		}
		else if (hasPrefix(child.name, "credit"))
		{
			SpaceCreditCard c;
			c.endMs = out.durationMs;
			for (const auto& f : child.kids)
			{
				if (f.name == "start_ms") ParseI64(f, c.startMs);
				else if (f.name == "end_ms") ParseI64(f, c.endMs);
				else if (f.name == "title") c.title = NodeText(f);
				else if (f.name == "subtitle") c.subtitle = NodeText(f);
				else if (f.name == "role") c.role = NodeText(f);
				else if (f.name == "style") c.style = NodeText(f);
				else if (f.name == "align") c.align = NodeText(f);
			}
			if (!c.title.empty() || !c.subtitle.empty() || !c.role.empty())
				out.credits.push_back(std::move(c));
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
	std::stable_sort(out.shots.begin(), out.shots.end(),
					 [](const SpaceShot& a, const SpaceShot& b) { return a.startMs < b.startMs; });
	std::stable_sort(out.voiceCues.begin(), out.voiceCues.end(),
					 [](const SpaceVoiceCue& a, const SpaceVoiceCue& b) { return a.atMs < b.atMs; });
	std::stable_sort(out.credits.begin(), out.credits.end(),
					 [](const SpaceCreditCard& a, const SpaceCreditCard& b) { return a.startMs < b.startMs; });
	return true;
}

void EvaluateSpaceCamera(const SpaceScene& scene, int64_t timeMs, SpaceCameraEval& out)
{
	if (scene.cameraKeys.empty())
	{
		out = SpaceCameraEval{};
		return;
	}

	const auto& keys = scene.cameraKeys;
	float look[3] = { 0.0f, 0.0f, 0.0f };

	if (keys.size() == 1 || timeMs <= keys.front().atMs)
	{
		const auto& k = keys.front();
		std::memcpy(out.pos, k.pos, sizeof(out.pos));
		std::memcpy(look, k.lookAt, sizeof(look));
		out.fov = k.fov;
	}
	else if (timeMs >= keys.back().atMs)
	{
		const auto& k = keys.back();
		std::memcpy(out.pos, k.pos, sizeof(out.pos));
		std::memcpy(look, k.lookAt, sizeof(look));
		out.fov = k.fov;
	}
	else
	{
		// Find the active keyframe index without crossing a hardCut boundary.
		size_t idx = 0;
		while (idx + 1 < keys.size() && keys[idx + 1].atMs <= timeMs)
			++idx;

		if (idx + 1 < keys.size() && keys[idx + 1].hardCut && timeMs >= keys[idx + 1].atMs)
			++idx;

		// Identify contiguous spline segment [segStart .. segEnd] around idx.
		size_t segStart = idx;
		while (segStart > 0 && !keys[segStart].hardCut)
			--segStart;
		size_t segEnd = idx;
		while (segEnd + 1 < keys.size() && !keys[segEnd + 1].hardCut)
			++segEnd;

		if (idx >= segEnd)
		{
			const auto& k = keys[idx];
			std::memcpy(out.pos, k.pos, sizeof(out.pos));
			std::memcpy(look, k.lookAt, sizeof(look));
			out.fov = k.fov;
		}
		else
		{
			const auto& k1 = keys[idx];
			const auto& k2 = keys[idx + 1];
			const float span = (float)std::max<int64_t>(1, k2.atMs - k1.atMs);
			const float u = std::clamp((float)(timeMs - k1.atMs) / span, 0.0f, 1.0f);

			if (scene.splineCamera)
			{
				SpaceCameraKey phantom0;
				SpaceCameraKey phantom3;
				const SpaceCameraKey* p0 = (idx > segStart) ? &keys[idx - 1] : &phantom0;
				const SpaceCameraKey* p3 = (idx + 2 <= segEnd) ? &keys[idx + 2] : &phantom3;

				if (idx == segStart)
				{
					for (int i = 0; i < 3; ++i)
					{
						phantom0.pos[i] = 2.0f * k1.pos[i] - k2.pos[i];
						phantom0.lookAt[i] = 2.0f * k1.lookAt[i] - k2.lookAt[i];
					}
					phantom0.fov = 2.0f * k1.fov - k2.fov;
				}
				if (idx + 2 > segEnd)
				{
					for (int i = 0; i < 3; ++i)
					{
						phantom3.pos[i] = 2.0f * k2.pos[i] - k1.pos[i];
						phantom3.lookAt[i] = 2.0f * k2.lookAt[i] - k1.lookAt[i];
					}
					phantom3.fov = 2.0f * k2.fov - k1.fov;
				}

				for (int i = 0; i < 3; ++i)
				{
					out.pos[i] = CatmullRomScalar(p0->pos[i], k1.pos[i], k2.pos[i], p3->pos[i], u);
					look[i] = CatmullRomScalar(p0->lookAt[i], k1.lookAt[i], k2.lookAt[i], p3->lookAt[i], u);
				}
				out.fov = std::clamp(CatmullRomScalar(p0->fov, k1.fov, k2.fov, p3->fov, u), 20.0f, 120.0f);
			}
			else
			{
				const float s = SmoothStep(u);
				for (int i = 0; i < 3; ++i)
				{
					out.pos[i] = k1.pos[i] + (k2.pos[i] - k1.pos[i]) * s;
					look[i] = k1.lookAt[i] + (k2.lookAt[i] - k1.lookAt[i]) * s;
				}
				out.fov = k1.fov + (k2.fov - k1.fov) * s;
			}
		}
	}

	BuildLookAtAxis(out.pos, look, out.axis);

	if (scene.cameraDriftDeg > 0.0f)
	{
		const float sec = (float)timeMs * 0.001f;
		const float amp = std::min(scene.cameraDriftDeg, 0.5f);
		const float yawDrift = amp * (0.65f * std::sin(sec * 0.85f) + 0.35f * std::sin(sec * 1.93f + 1.1f));
		const float pitchDrift = amp * 0.55f * (0.70f * std::cos(sec * 0.72f) + 0.30f * std::sin(sec * 1.51f + 0.4f));
		ApplySmallAngularDrift(out.axis, yawDrift, pitchDrift);
	}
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
	const float elapsedSec = (float)(timeMs - actor.startMs) * 0.001f;
	if (actor.spinYawDegPerSec != 0.0f)
		out.angles[1] += actor.spinYawDegPerSec * elapsedSec;
	if (actor.bobAmp != 0.0f && actor.bobHz > 0.0f)
		out.pos[2] += actor.bobAmp * std::sin(elapsedSec * actor.bobHz * 2.0f * kPi);
	out.targetRadius = actor.targetRadius;
	out.scale = actor.scale;
}

const SpaceShot* EvaluateSpaceShot(const SpaceScene& scene, int64_t timeMs)
{
	for (const auto& shot : scene.shots)
	{
		if (timeMs >= shot.startMs && timeMs <= shot.endMs)
			return &shot;
	}
	return nullptr;
}

void EvaluateSpaceCredits(const SpaceScene& scene, int64_t timeMs, std::vector<SpaceCreditEval>& out)
{
	out.clear();
	constexpr int64_t kFadeMs = 450;
	for (const auto& card : scene.credits)
	{
		if (timeMs < card.startMs || timeMs > card.endMs)
			continue;
		const int64_t dur = std::max<int64_t>(1, card.endMs - card.startMs);
		const int64_t fade = std::min(kFadeMs, dur / 3);
		float alpha = 1.0f;
		if (fade > 0)
		{
			if (timeMs - card.startMs < fade)
				alpha = SmoothStep((float)(timeMs - card.startMs) / (float)fade);
			else if (card.endMs - timeMs < fade)
				alpha = SmoothStep((float)(card.endMs - timeMs) / (float)fade);
		}
		out.push_back(SpaceCreditEval{ &card, alpha });
	}
}

const SpaceVoiceCue* EvaluateActiveSubtitleCue(const SpaceScene& scene, int64_t timeMs)
{
	for (const auto& cue : scene.voiceCues)
	{
		if (!cue.text.empty() && timeMs >= cue.atMs && timeMs <= cue.endMs)
			return &cue;
	}
	return nullptr;
}

void CollectTriggeredVoiceCues(const SpaceScene& scene, int64_t prevTimeMs, int64_t curTimeMs,
							   std::vector<const SpaceVoiceCue*>& out)
{
	out.clear();
	if (curTimeMs < prevTimeMs)
		return;
	for (const auto& cue : scene.voiceCues)
	{
		if (cue.audio.empty())
			continue;
		const bool firedAtStart = (prevTimeMs == 0 && curTimeMs >= 0 && cue.atMs == 0);
		if (firedAtStart || (cue.atMs > prevTimeMs && cue.atMs <= curTimeMs))
			out.push_back(&cue);
	}
}

} // namespace df3::cin
