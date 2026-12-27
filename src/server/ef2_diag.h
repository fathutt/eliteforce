/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace ef2_diag
{

struct EntityAnimTrack
{
	int firstAnim = -1;
	int firstFrame = -1;
	bool everChanged = false;
	std::string modelName;
};

struct DoorTrack
{
	float startOrg[3] = { 0, 0, 0 };
	float startAng[3] = { 0, 0, 0 };
	bool moved = false;
};

struct State
{
	bool enabled = false;
	std::string mapName;
	int serverTicks = 0;
	int cgameFrames = 0;

	// Cutscene & camera telemetry
	int cutsceneFrames = 0;
	bool cutsceneEverEntered = false;
	bool cutsceneExited = false;
	bool prevInCutscene = false;
	bool hasPrevCam = false;
	float prevCamPos[3] = { 0, 0, 0 };
	double cutsceneCamTotalMove = 0.0;
	int cutsceneCamZeroFrames = 0;
	int cutsceneFadeBlackFrames = 0;
	int cutsceneConsecBlack = 0;
	int cutsceneMaxConsecBlack = 0;

	// Player physics & doors
	bool hasPlayerZ = false;
	float playerStartZ = 0.0f;
	float playerMinZ = 0.0f;
	float playerMaxZ = 0.0f;
	bool playerFellOut = false;
	std::unordered_map<int, DoorTrack> doors;

	// Animations & skeletal models
	std::unordered_map<int, EntityAnimTrack> skelEnts;
	int animOutOfRange = 0;
	std::map<std::string, int> animMisses;
	std::map<std::string, int> tagMisses;
	std::map<std::string, int> poseEvalFailed;

	// TIKI VFX & particles
	int fxEmittersCreated = 0;
	int fxSpritesSpawned = 0;
	int fxBeamsSpawned = 0;
	int fxModelParticlesSpawned = 0;
	int fxLightsSpawned = 0;
	int fxCustomShaderOverlays = 0;
	std::map<std::string, int> fxInitDropped;
	std::map<std::string, int> fxAnimDropped;
	std::map<std::string, int> fxKeywordDropped;
	std::map<std::string, int> fxMissingShaders;
	std::map<std::string, int> fxMissingModels;

	// Audio, dialog, lipsync & scripts
	int soundsPlayed = 0;
	int musicTracksStarted = 0;
	int subtitlesShown = 0;
	int lipsyncDfls = 0;
	int lipsyncProcedural = 0;
	std::map<std::string, int> missingSounds;
	std::map<std::string, int> scriptWarnings;
};

inline State& Get()
{
	static State s;
	return s;
}

inline bool Enabled() { return Get().enabled; }

inline void SetEnabled(bool on) { Get().enabled = on; }

inline void Reset(const std::string& mapName)
{
	const bool en = Get().enabled;
	Get() = State{};
	Get().enabled = en;
	Get().mapName = mapName;
}

inline void Bump(std::map<std::string, int>& m, const std::string& key, size_t maxKeys = 64)
{
	if (key.empty()) return;
	auto it = m.find(key);
	if (it != m.end())
	{
		it->second++;
		return;
	}
	if (m.size() < maxKeys)
		m.emplace(key, 1);
}

inline void RecordScriptWarning(const char* raw)
{
	State& s = Get();
	if (!s.enabled || !raw || !*raw) return;
	std::string msg(raw);
	while (!msg.empty() && (msg.back() == '\n' || msg.back() == '\r' || msg.back() == ' '))
		msg.pop_back();
	if (msg.size() > 140)
		msg.resize(140);
	Bump(s.scriptWarnings, msg, 48);
}

inline void RecordAnimMiss(const std::string& model, const char* animName)
{
	State& s = Get();
	if (!s.enabled || !animName || !*animName) return;
	Bump(s.animMisses, model + ":" + animName, 64);
}

inline void RecordTagMiss(const std::string& model, const char* tagName)
{
	State& s = Get();
	if (!s.enabled || !tagName || !*tagName) return;
	Bump(s.tagMisses, model + ":" + tagName, 64);
}

inline void RecordMissingSound(const std::string& path)
{
	State& s = Get();
	if (!s.enabled || path.empty()) return;
	Bump(s.missingSounds, path, 64);
}

inline void RecordPlayerZ(float z)
{
	State& s = Get();
	if (!s.enabled) return;
	if (!s.hasPlayerZ)
	{
		s.hasPlayerZ = true;
		s.playerStartZ = s.playerMinZ = s.playerMaxZ = z;
	}
	else
	{
		if (z < s.playerMinZ) s.playerMinZ = z;
		if (z > s.playerMaxZ) s.playerMaxZ = z;
	}
	if (z < -24576.0f)
		s.playerFellOut = true;
}

inline void RecordDoorState(int entNum, const float org[3], const float ang[3])
{
	State& s = Get();
	if (!s.enabled) return;
	auto it = s.doors.find(entNum);
	if (it == s.doors.end())
	{
		DoorTrack dt;
		for (int i = 0; i < 3; ++i) { dt.startOrg[i] = org[i]; dt.startAng[i] = ang[i]; }
		s.doors.emplace(entNum, dt);
	}
	else if (!it->second.moved)
	{
		for (int i = 0; i < 3; ++i)
		{
			if (std::fabs(org[i] - it->second.startOrg[i]) > 1.0f ||
				std::fabs(ang[i] - it->second.startAng[i]) > 1.0f)
			{
				it->second.moved = true;
				break;
			}
		}
	}
}

inline void RecordSkelEntityFrame(int entNum, const std::string& modelName, int anim, int frame)
{
	State& s = Get();
	if (!s.enabled) return;
	auto it = s.skelEnts.find(entNum);
	if (it == s.skelEnts.end())
	{
		s.skelEnts.emplace(entNum, EntityAnimTrack{ anim, frame, false, modelName });
	}
	else if (!it->second.everChanged && (it->second.firstAnim != anim || it->second.firstFrame != frame))
	{
		it->second.everChanged = true;
	}
}

inline void RecordCutsceneFrame(bool inCutscene, const float camPos[3], const float blend[4])
{
	State& s = Get();
	if (!s.enabled) return;
	s.cgameFrames++;
	if (inCutscene)
	{
		s.cutsceneEverEntered = true;
		s.cutsceneFrames++;
		if (std::fabs(camPos[0]) < 0.01f && std::fabs(camPos[1]) < 0.01f && std::fabs(camPos[2]) < 0.01f)
			s.cutsceneCamZeroFrames++;
		if (s.hasPrevCam)
		{
			const double dx = (double)camPos[0] - s.prevCamPos[0];
			const double dy = (double)camPos[1] - s.prevCamPos[1];
			const double dz = (double)camPos[2] - s.prevCamPos[2];
			s.cutsceneCamTotalMove += std::sqrt(dx * dx + dy * dy + dz * dz);
		}
		for (int i = 0; i < 3; ++i) s.prevCamPos[i] = camPos[i];
		s.hasPrevCam = true;
		const bool isBlackFade = blend[3] >= 0.95f && blend[0] < 0.05f && blend[1] < 0.05f && blend[2] < 0.05f;
		if (isBlackFade)
		{
			s.cutsceneFadeBlackFrames++;
			s.cutsceneConsecBlack++;
			if (s.cutsceneConsecBlack > s.cutsceneMaxConsecBlack)
				s.cutsceneMaxConsecBlack = s.cutsceneConsecBlack;
		}
		else
		{
			s.cutsceneConsecBlack = 0;
		}
	}
	else
	{
		if (s.prevInCutscene)
			s.cutsceneExited = true;
		s.hasPrevCam = false;
		s.cutsceneConsecBlack = 0;
	}
	s.prevInCutscene = inCutscene;
}

inline std::string JsonEsc(const std::string& in)
{
	std::string out;
	out.reserve(in.size() + 8);
	for (unsigned char c : in)
	{
		if (c == '"') out += "\\\"";
		else if (c == '\\') out += "\\\\";
		else if (c == '\n') out += "\\n";
		else if (c == '\r') out += "\\r";
		else if (c == '\t') out += "\\t";
		else if (c < 0x20 || c >= 0x7F) out += '?';
		else out.push_back((char)c);
	}
	return out;
}

inline void AppendCountMap(std::ostringstream& os, const char* name, const std::map<std::string, int>& m, bool comma)
{
	if (comma) os << ',';
	os << '"' << name << "\":{";
	bool first = true;
	for (const auto& kv : m)
	{
		if (!first) os << ',';
		first = false;
		os << '"' << JsonEsc(kv.first) << "\":" << kv.second;
	}
	os << '}';
}

inline std::string FormatJson()
{
	const State& s = Get();
	int doorsMoved = 0;
	for (const auto& kv : s.doors)
		if (kv.second.moved) ++doorsMoved;
	int skelMoving = 0;
	for (const auto& kv : s.skelEnts)
		if (kv.second.everChanged) ++skelMoving;

	std::ostringstream os;
	os << "{\"map\":\"" << JsonEsc(s.mapName) << "\""
	   << ",\"serverTicks\":" << s.serverTicks
	   << ",\"cgameFrames\":" << s.cgameFrames
	   << ",\"cutsceneFrames\":" << s.cutsceneFrames
	   << ",\"cutsceneEntered\":" << (s.cutsceneEverEntered ? "true" : "false")
	   << ",\"cutsceneExited\":" << (s.cutsceneExited ? "true" : "false")
	   << ",\"cutsceneCamMove\":" << (int)std::llround(s.cutsceneCamTotalMove)
	   << ",\"cutsceneCamZeroFrames\":" << s.cutsceneCamZeroFrames
	   << ",\"cutsceneMaxBlackFrames\":" << s.cutsceneMaxConsecBlack
	   << ",\"playerMinZ\":" << (int)std::llround(s.playerMinZ)
	   << ",\"playerMaxDropZ\":" << (int)std::llround(s.hasPlayerZ ? (s.playerStartZ - s.playerMinZ) : 0.0f)
	   << ",\"playerFellOut\":" << (s.playerFellOut ? "true" : "false")
	   << ",\"doorsTotal\":" << s.doors.size()
	   << ",\"doorsMoved\":" << doorsMoved
	   << ",\"skelSeen\":" << s.skelEnts.size()
	   << ",\"skelAnimated\":" << skelMoving
	   << ",\"animOutOfRange\":" << s.animOutOfRange
	   << ",\"fxEmitters\":" << s.fxEmittersCreated
	   << ",\"fxSprites\":" << s.fxSpritesSpawned
	   << ",\"fxBeams\":" << s.fxBeamsSpawned
	   << ",\"fxModelParticles\":" << s.fxModelParticlesSpawned
	   << ",\"fxLights\":" << s.fxLightsSpawned
	   << ",\"fxCustomOverlays\":" << s.fxCustomShaderOverlays
	   << ",\"soundsPlayed\":" << s.soundsPlayed
	   << ",\"musicStarted\":" << s.musicTracksStarted
	   << ",\"subtitlesShown\":" << s.subtitlesShown
	   << ",\"lipsyncDfls\":" << s.lipsyncDfls
	   << ",\"lipsyncProcedural\":" << s.lipsyncProcedural;
	AppendCountMap(os, "animMisses", s.animMisses, true);
	AppendCountMap(os, "tagMisses", s.tagMisses, true);
	AppendCountMap(os, "poseEvalFailed", s.poseEvalFailed, true);
	AppendCountMap(os, "fxInitDropped", s.fxInitDropped, true);
	AppendCountMap(os, "fxAnimDropped", s.fxAnimDropped, true);
	AppendCountMap(os, "fxKeywordDropped", s.fxKeywordDropped, true);
	AppendCountMap(os, "fxMissingShaders", s.fxMissingShaders, true);
	AppendCountMap(os, "fxMissingModels", s.fxMissingModels, true);
	AppendCountMap(os, "missingSounds", s.missingSounds, true);
	AppendCountMap(os, "scriptWarnings", s.scriptWarnings, true);
	os << '}';
	return os.str();
}

} // namespace ef2_diag
