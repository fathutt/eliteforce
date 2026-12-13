/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "script/game_script.h"

#include <cctype>
#include <cstring>
#include <memory>

#include "core/saved_game_helper.h"
#include "sim/Q3_Interface.h"
#include "sim/g_local.h"

namespace df3
{
namespace script
{
namespace
{

std::unique_ptr<GameScriptHost> g_scriptHost;
std::unique_ptr<Vm> g_scriptVm;

bool EntityHoldsTaskId(int entityId, int32_t taskId)
{
	if (entityId < 0 || entityId >= MAX_GENTITIES || taskId < 0)
		return false;
	const gentity_t& ent = g_entities[entityId];
	for (int i = 0; i < NUM_TIDS; ++i)
	{
		if (ent.taskID[i] == taskId)
			return true;
	}
	return false;
}

IGameInterface::e_DebugPrintLevel ToDebugLevel(LogLevel level)
{
	switch (level)
	{
		case LogLevel::Error: return IGameInterface::WL_ERROR;
		case LogLevel::Warning: return IGameInterface::WL_WARNING;
		case LogLevel::Verbose: return IGameInterface::WL_VERBOSE;
		case LogLevel::Debug: return IGameInterface::WL_DEBUG;
	}
	return IGameInterface::WL_WARNING;
}

int ToDeclareTypeId(const std::string& typeName)
{
	if (!Q_stricmp(typeName.c_str(), "string") || !Q_stricmp(typeName.c_str(), "tk_string"))
		return TK_STRING;
	if (!Q_stricmp(typeName.c_str(), "float") || !Q_stricmp(typeName.c_str(), "tk_float") ||
	    !Q_stricmp(typeName.c_str(), "int"))
		return TK_FLOAT;
	if (!Q_stricmp(typeName.c_str(), "vector") || !Q_stricmp(typeName.c_str(), "tk_vector"))
		return TK_VECTOR;
	return 0;
}

} // namespace

std::string NormalizeScriptName(const char* rawName)
{
	if (!rawName || rawName[0] == '\0')
		return {};
	if (!Q_stricmp(rawName, "NULL") || !Q_stricmp(rawName, "default"))
		return {};

	std::string s(rawName);
	for (char& c : s)
	{
		if (c == '\\')
			c = '/';
	}
	while (!s.empty() && s.front() == '/')
		s.erase(s.begin());

	if (s.size() > 8 && !Q_stricmpn(s.c_str(), "scripts/", 8))
		s.erase(0, 8);
	else if (s.size() > 7 && !Q_stricmpn(s.c_str(), "script/", 7))
		s.erase(0, 7);

	if (s.size() > 9 && !Q_stricmp(s.c_str() + s.size() - 9, ".dfscript"))
		s.resize(s.size() - 9);
	else if (s.size() > 4 && !Q_stricmp(s.c_str() + s.size() - 4, ".ibi"))
		s.resize(s.size() - 4);

	for (char& c : s)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

	return s;
}

bool GameScriptHost::LoadScriptText(const std::string& name, std::string& outPath, std::string& outText)
{
	std::string stem = NormalizeScriptName(name.c_str());
	if (stem.empty())
		return false;

	// DF3 data/ singular layout first ("script/<stem>.dfscript"), then "scripts/<stem>.dfscript".
	const std::string candidates[2] = {
		"script/" + stem + ".dfscript",
		"scripts/" + stem + ".dfscript"
	};

	for (const std::string& candidate : candidates)
	{
		char* pBuf = nullptr;
		int len = gi.FS_ReadFile(candidate.c_str(), reinterpret_cast<void**>(&pBuf));
		if (len > 0 && pBuf != nullptr)
		{
			outPath = candidate;
			outText.assign(pBuf, static_cast<size_t>(len));
			gi.FS_FreeFile(pBuf);
			return true;
		}
		if (pBuf != nullptr)
			gi.FS_FreeFile(pBuf);
	}
	return false;
}

int64_t GameScriptHost::GetTimeUs()
{
	return static_cast<int64_t>(level.time) * 1000LL;
}

void GameScriptHost::Log(LogLevel level, int entityId, const std::string& msg)
{
	(void)entityId;
	Df3Game()->DebugPrint(ToDebugLevel(level), "%s\n", msg.c_str());
}

void GameScriptHost::CenterPrint(const std::string& text)
{
	Df3Game()->CenterPrint("%s", text.c_str());
}

bool GameScriptHost::IsFrozen(int entityId)
{
	return Df3Game()->IsFrozen(entityId) > 0;
}

int GameScriptHost::FindEntityByName(const std::string& name)
{
	return Df3Game()->GetByName(name.c_str());
}

VmId GameScriptHost::EnsureEntityVm(int entityId)
{
	if (entityId < 0 || entityId >= MAX_GENTITIES)
		return kInvalidVmId;
	gentity_t* pEnt = &g_entities[entityId];
	if (pEnt->m_iIcarusID == kInvalidVmId)
	{
		if (Vm* vm = GetVm(true))
			pEnt->m_iIcarusID = vm->CreateEntity(entityId);
	}
	return pEnt->m_iIcarusID;
}

float GameScriptHost::Random(float minVal, float maxVal)
{
	return Df3Game()->Random(minVal, maxVal);
}

bool GameScriptHost::GetFloat(int entityId, const std::string& name, float& outVal)
{
	return Df3Game()->GetFloat(entityId, name.c_str(), &outVal) != 0;
}

bool GameScriptHost::GetString(int entityId, const std::string& name, std::string& outVal)
{
	char* pVal = nullptr;
	if (Df3Game()->GetString(entityId, name.c_str(), &pVal) && pVal != nullptr)
	{
		outVal = pVal;
		return true;
	}
	return false;
}

bool GameScriptHost::GetVector(int entityId, const std::string& name, float outVec[3])
{
	vec3_t v = {0.0f, 0.0f, 0.0f};
	if (Df3Game()->GetVector(entityId, name.c_str(), v))
	{
		outVec[0] = v[0];
		outVec[1] = v[1];
		outVec[2] = v[2];
		return true;
	}
	return false;
}

bool GameScriptHost::GetTag(int entityId, const std::string& name, bool isAngles, float outVec[3])
{
	vec3_t v = {0.0f, 0.0f, 0.0f};
	int lookup = isAngles ? TYPE_ANGLES : TYPE_ORIGIN;
	if (Df3Game()->GetTag(entityId, name.c_str(), lookup, v))
	{
		outVec[0] = v[0];
		outVec[1] = v[1];
		outVec[2] = v[2];
		return true;
	}
	return false;
}

bool GameScriptHost::Set(int32_t taskId, int entityId, const std::string& key, const std::string& val)
{
	Df3Game()->Set(taskId, entityId, key.c_str(), val.c_str());
	return !EntityHoldsTaskId(entityId, taskId);
}

bool GameScriptHost::PlaySound(int32_t taskId, int entityId, const std::string& channel, const std::string& path)
{
	int immediate = Df3Game()->PlayIcarusSound(taskId, entityId, path.c_str(), channel.c_str());
	return immediate != 0 || !EntityHoldsTaskId(entityId, taskId);
}

bool GameScriptHost::Move(int32_t taskId, int entityId, const float origin[3], bool hasAngles, const float angles[3],
                          float durationMs)
{
	vec3_t org = {origin[0], origin[1], origin[2]};
	vec3_t ang = {angles[0], angles[1], angles[2]};
	Df3Game()->Lerp2Pos(taskId, entityId, org, hasAngles ? ang : nullptr, durationMs);
	return !EntityHoldsTaskId(entityId, taskId);
}

bool GameScriptHost::Rotate(int32_t taskId, int entityId, const float angles[3], float durationMs)
{
	vec3_t ang = {angles[0], angles[1], angles[2]};
	Df3Game()->Lerp2Angles(taskId, entityId, ang, durationMs);
	return !EntityHoldsTaskId(entityId, taskId);
}

bool GameScriptHost::Play(int32_t taskId, int entityId, const std::string& type, const std::string& name)
{
	Df3Game()->Play(taskId, entityId, type.c_str(), name.c_str());
	return !EntityHoldsTaskId(entityId, taskId);
}

void GameScriptHost::Use(int entityId, const std::string& name)
{
	Df3Game()->Use(entityId, name.c_str());
}

void GameScriptHost::Kill(int entityId, const std::string& name)
{
	Df3Game()->Kill(entityId, name.c_str());
}

void GameScriptHost::Remove(int entityId, const std::string& name)
{
	Df3Game()->Remove(entityId, name.c_str());
}

void GameScriptHost::DeclareVar(const std::string& typeName, const std::string& name)
{
	int typeId = ToDeclareTypeId(typeName);
	if (typeId != 0)
		Df3Game()->DeclareVariable(typeId, name.c_str());
}

void GameScriptHost::FreeVar(const std::string& name)
{
	Df3Game()->FreeVariable(name.c_str());
}

void GameScriptHost::CameraEnable()
{
	Df3Game()->CameraEnable();
}

void GameScriptHost::CameraDisable()
{
	Df3Game()->CameraDisable();
}

void GameScriptHost::CameraPan(const float angles[3], const float dir[3], float durationMs)
{
	vec3_t a = {angles[0], angles[1], angles[2]};
	vec3_t d = {dir[0], dir[1], dir[2]};
	Df3Game()->CameraPan(a, d, durationMs);
}

void GameScriptHost::CameraMove(const float origin[3], float durationMs)
{
	vec3_t o = {origin[0], origin[1], origin[2]};
	Df3Game()->CameraMove(o, durationMs);
}

void GameScriptHost::CameraZoom(float fov, float durationMs)
{
	Df3Game()->CameraZoom(fov, durationMs);
}

void GameScriptHost::CameraRoll(float angle, float durationMs)
{
	Df3Game()->CameraRoll(angle, durationMs);
}

void GameScriptHost::CameraFollow(const std::string& name, float speed, float initLerp)
{
	Df3Game()->CameraFollow(name.c_str(), speed, initLerp);
}

void GameScriptHost::CameraTrack(const std::string& name, float speed, float initLerp)
{
	Df3Game()->CameraTrack(name.c_str(), speed, initLerp);
}

void GameScriptHost::CameraDistance(float dist, float initLerp)
{
	Df3Game()->CameraDistance(dist, initLerp);
}

void GameScriptHost::CameraFade(const float srcRgb[3], float srcA, const float dstRgb[3], float dstA, float durationMs)
{
	Df3Game()->CameraFade(srcRgb[0], srcRgb[1], srcRgb[2], srcA, dstRgb[0], dstRgb[1], dstRgb[2], dstA, durationMs);
}

void GameScriptHost::CameraPath(const std::string& name)
{
	Df3Game()->CameraPath(name.c_str());
}

void GameScriptHost::CameraShake(float intensity, int durationMs)
{
	Df3Game()->CameraShake(intensity, durationMs);
}

void GameScriptHost::PrecacheRoff(const std::string& name)
{
	Df3Game()->PrecacheRoff(name.c_str());
}

void GameScriptHost::PrecacheSound(const std::string& name)
{
	Df3Game()->PrecacheSound(name.c_str());
}

void GameScriptHost::PrecacheFromSet(const std::string& key, const std::string& val)
{
	Df3Game()->PrecacheFromSet(key.c_str(), val.c_str());
}

void GameScriptHost::LinkEntity(int entityId, VmId vmId)
{
	Df3Game()->LinkGame(entityId, vmId);
}

Vm* GetVm(bool constructIfNecessary)
{
	if (!g_scriptVm && constructIfNecessary)
	{
		g_scriptHost = std::make_unique<GameScriptHost>();
		g_scriptVm = std::make_unique<Vm>(g_scriptHost.get());
	}
	return g_scriptVm.get();
}

void ResetVm()
{
	if (g_scriptVm)
		g_scriptVm->Reset();
}

void ShutdownVm()
{
	g_scriptVm.reset();
	g_scriptHost.reset();
}

bool SaveVmState(ISavedGame* savedGame)
{
	if (!savedGame)
		return false;
	Vm* vm = GetVm(true);
	std::vector<uint8_t> bytes;
	if (!vm || !vm->Serialize(bytes))
		return false;

	SavedGameHelper sg(savedGame);
	int32_t byteCount = static_cast<int32_t>(bytes.size());
	sg.write_chunk<int32_t>(INT_ID('D', 'F', 'S', 'L'), byteCount);
	if (byteCount > 0)
		sg.write_chunk(INT_ID('D', 'F', 'S', 'V'), bytes.data(), byteCount);
	return true;
}

bool LoadVmState(ISavedGame* savedGame)
{
	if (!savedGame)
		return false;
	Vm* vm = GetVm(true);
	if (!vm)
		return false;

	SavedGameHelper sg(savedGame);
	int32_t byteCount = 0;
	sg.read_chunk<int32_t>(INT_ID('D', 'F', 'S', 'L'), byteCount);
	if (byteCount < 0 || static_cast<size_t>(byteCount) > kMaxSaveBytes)
		return false;

	std::vector<uint8_t> bytes(static_cast<size_t>(byteCount));
	if (byteCount > 0)
		sg.read_chunk(INT_ID('D', 'F', 'S', 'V'), bytes.data(), byteCount);

	std::string err;
	if (!vm->Deserialize(bytes.data(), bytes.size(), err))
	{
		Df3Game()->DebugPrint(IGameInterface::WL_ERROR, "LoadVmState failed: %s\n", err.c_str());
		return false;
	}
	return true;
}

} // namespace script
} // namespace df3
