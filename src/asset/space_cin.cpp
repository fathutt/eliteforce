/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as published
by the Free Software Foundation -- version 2 only, not "or any later version".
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
constexpr float kRadToDeg = 180.0f / kPi;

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

void AnglesToBasis(const float anglesDeg[3], float axis[3][3])
{
	const float pitch = anglesDeg[0] * kDegToRad;
	const float yaw   = anglesDeg[1] * kDegToRad;
	const float roll  = anglesDeg[2] * kDegToRad;

	const float sp = std::sin(pitch), cp = std::cos(pitch);
	const float sy = std::sin(yaw),   cy = std::cos(yaw);
	const float sr = std::sin(roll),  cr = std::cos(roll);

	// Standard Q3/Hazard forward / left / up basis.
	axis[0][0] = cp * cy;
	axis[0][1] = cp * sy;
	axis[0][2] = -sp;

	axis[1][0] = sr * sp * cy - cr * sy;
	axis[1][1] = sr * sp * sy + cr * cy;
	axis[1][2] = sr * cp;

	axis[2][0] = cr * sp * cy + sr * sy;
	axis[2][1] = cr * sp * sy - sr * cy;
	axis[2][2] = cr * cp;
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

bool ParseInt(const dfscript::Node& node, int& out)
{
	const std::string s = NodeText(node);
	if (s.empty()) return false;
	char* end = nullptr;
	const long v = std::strtol(s.c_str(), &end, 10);
	if (!end || end == s.c_str()) return false;
	out = static_cast<int>(v);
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

bool ParseLightRigField(const dfscript::Node& f, SpaceLightRig& rig)
{
	if (f.name == "key_dir")
	{
		if (ParseVec3(f, rig.keyDir)) rig.enabled = true;
		return true;
	}
	if (f.name == "key_color")
	{
		if (ParseVec3(f, rig.keyColor)) rig.enabled = true;
		return true;
	}
	if (f.name == "fill_color")
	{
		if (ParseVec3(f, rig.fillColor)) rig.enabled = true;
		return true;
	}
	if (f.name == "rim_color")
	{
		if (ParseVec3(f, rig.rimColor)) rig.enabled = true;
		return true;
	}
	return false;
}

void SampleActorPath(const std::vector<SpacePathKey>& path, int64_t timeMs,
					 float outPos[3], float& outRollDeg, float& outThrottle)
{
	if (path.empty())
	{
		outPos[0] = outPos[1] = outPos[2] = 0.0f;
		outRollDeg = 0.0f;
		outThrottle = 1.0f;
		return;
	}
	if (path.size() == 1 || timeMs <= path.front().atMs)
	{
		std::memcpy(outPos, path.front().pos, sizeof(float) * 3);
		outRollDeg = path.front().rollDeg;
		outThrottle = path.front().throttle;
		return;
	}
	if (timeMs >= path.back().atMs)
	{
		std::memcpy(outPos, path.back().pos, sizeof(float) * 3);
		outRollDeg = path.back().rollDeg;
		outThrottle = path.back().throttle;
		return;
	}

	size_t idx = 0;
	while (idx + 1 < path.size() && path[idx + 1].atMs <= timeMs)
		++idx;
	if (idx + 1 >= path.size())
		idx = path.size() - 2;

	const SpacePathKey& k1 = path[idx];
	const SpacePathKey& k2 = path[idx + 1];
	const float span = (float)std::max<int64_t>(1, k2.atMs - k1.atMs);
	const float u = std::clamp((float)(timeMs - k1.atMs) / span, 0.0f, 1.0f);

	SpacePathKey ph0{}, ph3{};
	const SpacePathKey* p0 = (idx > 0) ? &path[idx - 1] : &ph0;
	const SpacePathKey* p3 = (idx + 2 < path.size()) ? &path[idx + 2] : &ph3;
	if (idx == 0)
	{
		for (int i = 0; i < 3; ++i) ph0.pos[i] = 2.0f * k1.pos[i] - k2.pos[i];
		ph0.rollDeg = 2.0f * k1.rollDeg - k2.rollDeg;
		ph0.throttle = 2.0f * k1.throttle - k2.throttle;
	}
	if (idx + 2 >= path.size())
	{
		for (int i = 0; i < 3; ++i) ph3.pos[i] = 2.0f * k2.pos[i] - k1.pos[i];
		ph3.rollDeg = 2.0f * k2.rollDeg - k1.rollDeg;
		ph3.throttle = 2.0f * k2.throttle - k1.throttle;
	}

	for (int i = 0; i < 3; ++i)
		outPos[i] = CatmullRomScalar(p0->pos[i], k1.pos[i], k2.pos[i], p3->pos[i], u);
	outRollDeg = CatmullRomScalar(p0->rollDeg, k1.rollDeg, k2.rollDeg, p3->rollDeg, u);
	outThrottle = std::clamp(CatmullRomScalar(p0->throttle, k1.throttle, k2.throttle, p3->throttle, u), 0.1f, 2.0f);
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
			else ParseLightRigField(child, out.defaultLightRig);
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
				else if (f.name == "mode") k.mode = NodeText(f);
				else if (f.name == "target_actor") k.targetActor = NodeText(f);
				else if (f.name == "secondary_actor") k.secondaryActor = NodeText(f);
				else if (f.name == "local_offset") ParseVec3(f, k.localOffset);
				else if (f.name == "shake_amp") ParseFloat(f, k.shakeAmp);
				else if (f.name == "dof_actor") k.dofActor = NodeText(f);
				else if (f.name == "dof_aperture") ParseFloat(f, k.dofAperture);
			}
			out.cameraKeys.push_back(std::move(k));
		}
		else if (hasPrefix(child.name, "actor"))
		{
			SpaceActor a;
			a.endMs = out.durationMs;
			for (const auto& f : child.kids)
			{
				if (f.bBlock && hasPrefix(f.name, "path"))
				{
					SpacePathKey pk;
					for (const auto& pf : f.kids)
					{
						if (pf.name == "at_ms") ParseI64(pf, pk.atMs);
						else if (pf.name == "pos") ParseVec3(pf, pk.pos);
						else if (pf.name == "roll_deg") ParseFloat(pf, pk.rollDeg);
						else if (pf.name == "throttle") ParseFloat(pf, pk.throttle);
					}
					a.path.push_back(pk);
					continue;
				}
				if (f.name == "id") a.id = NodeText(f);
				else if (f.name == "model") a.model = NodeText(f);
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
				else if (f.name == "auto_bank") ParseBool(f, a.autoBank);
				else if (f.name == "bank_scale") ParseFloat(f, a.bankScale);
				else if (f.name == "max_bank_deg") ParseFloat(f, a.maxBankDeg);
				else if (f.name == "thrusters") ParseBool(f, a.thrusters);
				else if (f.name == "thruster_style") ParseInt(f, a.thrusterStyle);
			}
			std::stable_sort(a.path.begin(), a.path.end(),
							 [](const SpacePathKey& x, const SpacePathKey& y) { return x.atMs < y.atMs; });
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
				else if (f.name == "from_actor") b.fromActor = NodeText(f);
				else if (f.name == "from_tag") b.fromTag = NodeText(f);
				else if (f.name == "from_offset") ParseVec3(f, b.fromOffset);
				else if (f.name == "to_actor") b.toActor = NodeText(f);
				else if (f.name == "to_tag") b.toTag = NodeText(f);
				else if (f.name == "to_offset") ParseVec3(f, b.toOffset);
				else if (f.name == "to_offset1") { if (ParseVec3(f, b.toOffset1)) b.hasSweep = true; }
				else if (f.name == "style") ParseInt(f, b.style);
			}
			out.beams.push_back(std::move(b));
		}
		else if (hasPrefix(child.name, "torpedo"))
		{
			SpaceTorpedo t;
			t.endMs = out.durationMs;
			for (const auto& f : child.kids)
			{
				if (f.name == "start_ms") ParseI64(f, t.startMs);
				else if (f.name == "end_ms") ParseI64(f, t.endMs);
				else if (f.name == "impact_duration_ms") ParseI64(f, t.impactDurationMs);
				else if (f.name == "from_actor") t.fromActor = NodeText(f);
				else if (f.name == "from_tag") t.fromTag = NodeText(f);
				else if (f.name == "from") ParseVec3(f, t.from);
				else if (f.name == "to_actor") t.toActor = NodeText(f);
				else if (f.name == "to_tag") t.toTag = NodeText(f);
				else if (f.name == "to") ParseVec3(f, t.to);
				else if (f.name == "arc_height") ParseFloat(f, t.arcHeight);
				else if (f.name == "color") ParseVec3(f, t.color);
				else if (f.name == "radius") ParseFloat(f, t.radius);
				else if (f.name == "impact_radius") ParseFloat(f, t.impactRadius);
				else if (f.name == "shield_hit") ParseBool(f, t.triggerShieldHit);
				else if (f.name == "shield_color") ParseVec3(f, t.shieldColor);
			}
			out.torpedoes.push_back(std::move(t));
		}
		else if (hasPrefix(child.name, "shield_hit"))
		{
			SpaceShieldHit sh;
			for (const auto& f : child.kids)
			{
				if (f.name == "actor") sh.actor = NodeText(f);
				else if (f.name == "at_ms") ParseI64(f, sh.atMs);
				else if (f.name == "duration_ms") ParseI64(f, sh.durationMs);
				else if (f.name == "hit_local") ParseVec3(f, sh.hitLocal);
				else if (f.name == "color") ParseVec3(f, sh.color);
				else if (f.name == "spread") ParseFloat(f, sh.spread);
			}
			out.shieldHits.push_back(std::move(sh));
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
				else ParseLightRigField(f, s.lightRig);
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
				else if (f.name == "icon") c.icon = NodeText(f);
				else if (f.name == "style") c.style = NodeText(f);
				else if (f.name == "align") c.align = NodeText(f);
			}
			if (!c.title.empty() || !c.subtitle.empty() || !c.role.empty() || !c.icon.empty())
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

int FindSpaceActorIndex(const SpaceScene& scene, const std::string& id)
{
	if (id.empty())
		return -1;
	for (size_t i = 0; i < scene.actors.size(); ++i)
	{
		if (scene.actors[i].id == id)
			return static_cast<int>(i);
	}
	return -1;
}

void EvaluateSpaceCamera(const SpaceScene& scene, int64_t timeMs, SpaceCameraEval& out)
{
	static const std::vector<SpaceActorEval> kEmptyActors;
	EvaluateSpaceCameraWithActors(scene, timeMs, kEmptyActors, out);
}

void EvaluateSpaceCameraWithActors(const SpaceScene& scene, int64_t timeMs,
								   const std::vector<SpaceActorEval>& actorEvals,
								   SpaceCameraEval& out)
{
	out = SpaceCameraEval{};
	if (scene.cameraKeys.empty())
		return;

	const auto& keys = scene.cameraKeys;
	float look[3] = { 0.0f, 0.0f, 0.0f };
	size_t activeKeyIdx = 0;

	if (keys.size() == 1 || timeMs <= keys.front().atMs)
	{
		const auto& k = keys.front();
		std::memcpy(out.pos, k.pos, sizeof(out.pos));
		std::memcpy(look, k.lookAt, sizeof(look));
		out.fov = k.fov;
		activeKeyIdx = 0;
	}
	else if (timeMs >= keys.back().atMs)
	{
		const auto& k = keys.back();
		std::memcpy(out.pos, k.pos, sizeof(out.pos));
		std::memcpy(look, k.lookAt, sizeof(look));
		out.fov = k.fov;
		activeKeyIdx = keys.size() - 1;
	}
	else
	{
		size_t idx = 0;
		while (idx + 1 < keys.size() && keys[idx + 1].atMs <= timeMs)
			++idx;

		if (idx + 1 < keys.size() && keys[idx + 1].hardCut && timeMs >= keys[idx + 1].atMs)
			++idx;

		activeKeyIdx = idx;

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

	const SpaceCameraKey& ak = keys[activeKeyIdx];
	out.hardCut = ak.hardCut && std::llabs(timeMs - ak.atMs) <= 40;

	auto getActor = [&](const std::string& id) -> const SpaceActorEval* {
		const int ai = FindSpaceActorIndex(scene, id);
		if (ai >= 0 && static_cast<size_t>(ai) < actorEvals.size() && actorEvals[static_cast<size_t>(ai)].visible)
			return &actorEvals[static_cast<size_t>(ai)];
		return nullptr;
	};

	float extraShakeDeg = 0.0f;
	if (!ak.mode.empty() && ak.mode != "free")
	{
		const SpaceActorEval* target = getActor(ak.targetActor);
		if (target)
		{
			if (ak.mode == "attach")
			{
				float basis[3][3];
				AnglesToBasis(target->angles, basis);
				for (int c = 0; c < 3; ++c)
				{
					out.pos[c] = target->pos[c]
						+ basis[0][c] * ak.localOffset[0]
						+ basis[1][c] * ak.localOffset[1]
						+ basis[2][c] * ak.localOffset[2];
				}
				const SpaceActorEval* sec = getActor(ak.secondaryActor);
				if (sec)
				{
					std::memcpy(look, sec->pos, sizeof(look));
				}
				else
				{
					for (int c = 0; c < 3; ++c)
						look[c] = target->pos[c] + basis[0][c] * 200.0f;
				}
			}
			else if (ak.mode == "track")
			{
				std::memcpy(look, target->pos, sizeof(look));
			}
			else if (ak.mode == "track_pair")
			{
				const SpaceActorEval* sec = getActor(ak.secondaryActor);
				if (sec)
				{
					for (int c = 0; c < 3; ++c)
						look[c] = target->pos[c] * 0.55f + sec->pos[c] * 0.45f;
				}
				else
				{
					std::memcpy(look, target->pos, sizeof(look));
				}
			}
			else if (ak.mode == "flyby")
			{
				std::memcpy(look, target->pos, sizeof(look));
				const float dx = target->pos[0] - out.pos[0];
				const float dy = target->pos[1] - out.pos[1];
				const float dz = target->pos[2] - out.pos[2];
				const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
				const float prox = 1.0f - SmoothStep((dist - 60.0f) / 280.0f);
				extraShakeDeg = (ak.shakeAmp > 0.0f ? ak.shakeAmp : 0.85f) * prox;
			}
		}
	}

	if (ak.shakeAmp > 0.0f && ak.mode != "flyby")
		extraShakeDeg = std::max(extraShakeDeg, ak.shakeAmp);

	BuildLookAtAxis(out.pos, look, out.axis);

	if (!ak.dofActor.empty() && ak.dofAperture > 0.1f)
	{
		if (const SpaceActorEval* dofTgt = getActor(ak.dofActor))
		{
			const float dx = dofTgt->pos[0] - out.pos[0];
			const float dy = dofTgt->pos[1] - out.pos[1];
			const float dz = dofTgt->pos[2] - out.pos[2];
			out.dofEnable = true;
			out.dofFocusDist = std::max(16.0f, std::sqrt(dx * dx + dy * dy + dz * dz));
			out.dofAperture = ak.dofAperture;
		}
	}

	const float sec = (float)timeMs * 0.001f;
	if (scene.cameraDriftDeg > 0.0f || extraShakeDeg > 0.0f)
	{
		const float amp = std::min(scene.cameraDriftDeg, 0.5f);
		float yawDrift = amp * (0.65f * std::sin(sec * 0.85f) + 0.35f * std::sin(sec * 1.93f + 1.1f));
		float pitchDrift = amp * 0.55f * (0.70f * std::cos(sec * 0.72f) + 0.30f * std::sin(sec * 1.51f + 0.4f));
		if (extraShakeDeg > 0.0f)
		{
			yawDrift += extraShakeDeg * std::sin(sec * 31.7f) * std::cos(sec * 17.3f);
			pitchDrift += extraShakeDeg * 0.85f * std::cos(sec * 27.1f + 0.6f);
		}
		ApplySmallAngularDrift(out.axis, yawDrift, pitchDrift);
	}
}

void EvaluateSpaceActor(const SpaceActor& actor, int64_t timeMs, SpaceActorEval& out)
{
	out = SpaceActorEval{};
	if (timeMs < actor.startMs || timeMs > actor.endMs)
	{
		out.visible = false;
		return;
	}
	out.visible = true;
	out.targetRadius = actor.targetRadius;
	out.scale = actor.scale;

	if (actor.path.size() >= 2)
	{
		float rollKey = 0.0f;
		float throttleKey = 1.0f;
		SampleActorPath(actor.path, timeMs, out.pos, rollKey, throttleKey);

		// Central finite difference (+/- 40 ms) gives smooth analytical velocity & lateral curvature.
		constexpr int64_t kDtMs = 40;
		const float dtSec = (float)kDtMs * 0.001f;
		const int64_t tPrev = std::max(actor.path.front().atMs, timeMs - kDtMs);
		const int64_t tNext = std::min(actor.path.back().atMs, timeMs + kDtMs);
		float pPrev[3], pNext[3];
		float dRoll = 0.0f, dThr = 1.0f;
		SampleActorPath(actor.path, tPrev, pPrev, dRoll, dThr);
		SampleActorPath(actor.path, tNext, pNext, dRoll, dThr);

		const float invSpan = 1.0f / std::max((float)(tNext - tPrev) * 0.001f, 0.005f);
		for (int c = 0; c < 3; ++c)
			out.velocity[c] = (pNext[c] - pPrev[c]) * invSpan;

		const float speedXY = std::hypot(out.velocity[0], out.velocity[1]);
		const float speed3D = std::sqrt(out.velocity[0] * out.velocity[0] +
										out.velocity[1] * out.velocity[1] +
										out.velocity[2] * out.velocity[2]);
		if (speed3D > 1e-3f)
		{
			out.angles[0] = -std::atan2(out.velocity[2], std::max(speedXY, 1e-4f)) * kRadToDeg;
			out.angles[1] = std::atan2(out.velocity[1], out.velocity[0]) * kRadToDeg;
		}
		else
		{
			out.angles[0] = actor.angles0[0];
			out.angles[1] = actor.angles0[1];
		}

		float bankDeg = 0.0f;
		if (actor.autoBank && tPrev < timeMs && tNext > timeMs && speedXY > 1.0f)
		{
			const float invDt2 = 1.0f / (dtSec * dtSec);
			const float accX = (pNext[0] - 2.0f * out.pos[0] + pPrev[0]) * invDt2;
			const float accY = (pNext[1] - 2.0f * out.pos[1] + pPrev[1]) * invDt2;
			const float leftX = -out.velocity[1] / speedXY;
			const float leftY =  out.velocity[0] / speedXY;
			const float latAcc = accX * leftX + accY * leftY;
			const float curvature = latAcc / std::max(speedXY, 15.0f);
			bankDeg = std::clamp(-curvature * 42.0f * actor.bankScale, -actor.maxBankDeg, actor.maxBankDeg);
		}
		out.angles[2] = std::clamp(rollKey + bankDeg, -85.0f, 85.0f);

		const float speedBoost = std::clamp(speed3D / 120.0f, 0.35f, 1.5f);
		out.throttle = std::clamp(throttleKey * (0.65f + 0.35f * speedBoost), 0.15f, 2.0f);
	}
	else
	{
		const float span = (float)std::max<int64_t>(1, actor.endMs - actor.startMs);
		const float t = SmoothStep((float)(timeMs - actor.startMs) / span);
		for (int i = 0; i < 3; ++i)
		{
			out.pos[i] = actor.pos0[i] + (actor.pos1[i] - actor.pos0[i]) * t;
			out.angles[i] = actor.angles0[i] + (actor.angles1[i] - actor.angles0[i]) * t;
			out.velocity[i] = (actor.pos1[i] - actor.pos0[i]) / std::max(span * 0.001f, 0.01f);
		}
		out.throttle = 1.0f;
	}

	const float elapsedSec = (float)(timeMs - actor.startMs) * 0.001f;
	if (actor.spinYawDegPerSec != 0.0f)
		out.angles[1] += actor.spinYawDegPerSec * elapsedSec;
	if (actor.bobAmp != 0.0f && actor.bobHz > 0.0f)
		out.pos[2] += actor.bobAmp * std::sin(elapsedSec * actor.bobHz * 2.0f * kPi);
}

void EvaluateSpaceTorpedo(const SpaceTorpedo& torp, const float fromPos[3], const float toPos[3],
						  int64_t timeMs, SpaceTorpedoEval& out)
{
	out = SpaceTorpedoEval{};
	if (timeMs < torp.startMs)
		return;

	const int64_t flightSpan = std::max<int64_t>(1, torp.endMs - torp.startMs);
	if (timeMs <= torp.endMs)
	{
		out.flying = true;
		auto evalAt = [&](float u, float dst[3]) {
			const float s = std::clamp(u, 0.0f, 1.0f);
			for (int c = 0; c < 3; ++c)
				dst[c] = fromPos[c] + (toPos[c] - fromPos[c]) * s;
			// Parabolic curved tactical homing arc above chord line.
			dst[2] += 4.0f * s * (1.0f - s) * torp.arcHeight;
		};
		const float u = (float)(timeMs - torp.startMs) / (float)flightSpan;
		evalAt(u, out.pos);
		evalAt(std::max(0.0f, u - 0.06f), out.prevPos);
		return;
	}

	const int64_t impSpan = std::max<int64_t>(1, torp.impactDurationMs);
	if (timeMs <= torp.endMs + impSpan)
	{
		out.impacting = true;
		out.impactFrac = std::clamp((float)(timeMs - torp.endMs) / (float)impSpan, 0.0f, 1.0f);
		std::memcpy(out.pos, toPos, sizeof(out.pos));
		std::memcpy(out.prevPos, toPos, sizeof(out.prevPos));
	}
}

void EvaluateSpaceShieldHit(const SpaceShieldHit& hit, int64_t timeMs, SpaceShieldHitEval& out)
{
	out = SpaceShieldHitEval{};
	const int64_t dur = std::max<int64_t>(1, hit.durationMs);
	if (timeMs < hit.atMs || timeMs > hit.atMs + dur)
		return;

	const float frac = std::clamp((float)(timeMs - hit.atMs) / (float)dur, 0.0f, 1.0f);
	out.active = true;
	out.phase = frac;
	// Sharp impact snap in first 4% (~35ms), smooth exponential ripple decay over remaining 96%.
	const float attack = SmoothStep(frac / 0.04f);
	const float decay = std::pow(1.0f - frac, 1.45f);
	out.intensity = std::clamp(attack * decay, 0.0f, 1.0f);

	float hLen = std::sqrt(hit.hitLocal[0] * hit.hitLocal[0] +
						   hit.hitLocal[1] * hit.hitLocal[1] +
						   hit.hitLocal[2] * hit.hitLocal[2]);
	if (hLen > 1e-4f)
	{
		out.hitDirLocal[0] = hit.hitLocal[0] / hLen;
		out.hitDirLocal[1] = hit.hitLocal[1] / hLen;
		out.hitDirLocal[2] = hit.hitLocal[2] / hLen;
	}
	else
	{
		out.hitDirLocal[0] = 1.0f; out.hitDirLocal[1] = 0.0f; out.hitDirLocal[2] = 0.0f;
	}
	std::memcpy(out.color, hit.color, sizeof(out.color));
	out.spread = std::clamp(hit.spread, 0.2f, 1.25f);
}

SpaceLightRig EvaluateActiveSpaceLightRig(const SpaceScene& scene, int64_t timeMs)
{
	if (const SpaceShot* shot = EvaluateSpaceShot(scene, timeMs))
	{
		if (shot->lightRig.enabled)
			return shot->lightRig;
	}
	if (scene.defaultLightRig.enabled)
		return scene.defaultLightRig;

	SpaceLightRig fallback{};
	fallback.enabled = true;
	return fallback;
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

std::string FormatCameraKeySnippet(int64_t atMs, const float pos[3], const float axis[3][3], float fov)
{
	const float look[3] = {
		pos[0] + axis[0][0] * 200.0f,
		pos[1] + axis[0][1] * 200.0f,
		pos[2] + axis[0][2] * 200.0f
	};
	char buf[384];
	std::snprintf(buf, sizeof(buf),
				  "camera_key_X {\n"
				  "  at_ms: %lld\n"
				  "  pos: (%.2f, %.2f, %.2f)\n"
				  "  look_at: (%.2f, %.2f, %.2f)\n"
				  "  fov: %.1f\n"
				  "}\n",
				  (long long)atMs,
				  pos[0], pos[1], pos[2],
				  look[0], look[1], look[2],
				  fov);
	return std::string(buf);
}

} // namespace df3::cin
