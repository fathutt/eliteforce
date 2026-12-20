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
#include "sim/df3_script_iface.h"
#include "sim/g_local.h"
#include "sim/g_roff.h"
#include "cgame/cg_camera.h"

extern cvar_t *com_buildScript;
extern qboolean player_locked;
extern stringID_table_t BSTable[];
extern stringID_table_t WPTable[];
extern stringID_table_t setTable[];

namespace df3
{
namespace script
{
namespace
{

std::unique_ptr<GameScriptHost> g_scriptHost;
std::unique_ptr<Vm> g_scriptVm;
std::string g_lastScriptName;
int g_lastScriptEnt = -1;
std::string g_lastCinematicScript;
int g_lastCinematicEnt = -1;
int64_t g_cinematicStartTimeUs = -1;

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

IGameInterface::e_DebugPrintLevel ToDebugLevel(LogLevel logLevel)
{
	switch (logLevel)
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
	return level.time;
}

void GameScriptHost::Log(LogLevel logLevel, int entityId, const std::string& msg)
{
	if (logLevel == LogLevel::Debug)
		Df3Game()->DebugPrint(IGameInterface::WL_DEBUG, "%4d %s", entityId, msg.c_str());
	else
		Df3Game()->DebugPrint(ToDebugLevel(logLevel), "%s\n", msg.c_str());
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
	MarkCinematicStartNow();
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

void GameScriptHost::CameraDof(float focusDist, float focusRange, float aperture, float maxBlur, float durationMs)
{
	Df3Game()->CameraDof(focusDist, focusRange, aperture, maxBlur, durationMs);
}

void GameScriptHost::CameraFocusEnt(const std::string& targetName, const std::string& boneName,
                                    float focusRange, float aperture, float maxBlur, float lerpMs)
{
	Df3Game()->CameraFocusEnt(targetName.c_str(), boneName.c_str(), focusRange, aperture, maxBlur, lerpMs);
}

void GameScriptHost::DevScreenshot(const std::string& name)
{
	Df3Game()->DevScreenshot(name.c_str());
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

void NoteScriptRun(int entNum, const std::string& stem)
{
	g_lastScriptName = stem;
	g_lastScriptEnt = entNum;
	if (stem.find("cinematic") != std::string::npos)
	{
		g_lastCinematicScript = stem;
		g_lastCinematicEnt = entNum;
	}
}

void ResetVm()
{
	if (g_scriptVm)
		g_scriptVm->Reset();
	g_lastScriptName.clear();
	g_lastScriptEnt = -1;
	g_lastCinematicScript.clear();
	g_lastCinematicEnt = -1;
	g_cinematicStartTimeUs = -1;
}

void MarkCinematicStartNow()
{
	g_cinematicStartTimeUs = level.time;
	gi.cvar_set("sv_cinStartMs", va("%lld", static_cast<long long>(DF3_UsToMs(level.time))));
	const std::string active = !g_lastCinematicScript.empty() ? g_lastCinematicScript : g_lastScriptName;
	if (!active.empty())
	{
		gi.cvar_set("sv_cinScript", active.c_str());
	}
}

void GetCinematicStatus(std::string& outScriptName, int64_t& outElapsedMs)
{
	outScriptName = !g_lastCinematicScript.empty() ? g_lastCinematicScript : g_lastScriptName;
	if (g_cinematicStartTimeUs >= 0 && level.time >= g_cinematicStartTimeUs)
	{
		outElapsedMs = DF3_UsToMs(level.time - g_cinematicStartTimeUs);
	}
	else
	{
		outElapsedMs = 0;
	}
}

bool DevHotReloadScript(const char* scriptPath)
{
	if (!scriptPath || !scriptPath[0])
		return false;

	const std::string stem = NormalizeScriptName(scriptPath);
	if (stem.empty())
		return false;

	Vm* vm = GetVm(true);
	if (!vm)
		return false;

	vm->ClearProgramCache();

	const std::string activeScript = !g_lastCinematicScript.empty() ? g_lastCinematicScript : g_lastScriptName;
	if (in_camera && !activeScript.empty() && activeScript == stem)
	{
		Com_Printf("HotReload: .dfscript '%s' changed -> restarting active cinematic\n", stem.c_str());
		return RestartLastCinematic();
	}

	Com_Printf("HotReload: .dfscript '%s' cache invalidated\n", stem.c_str());
	return true;
}

void ShutdownVm()
{
	g_scriptVm.reset();
	g_scriptHost.reset();
	g_lastScriptName.clear();
	g_lastScriptEnt = -1;
	g_lastCinematicScript.clear();
	g_lastCinematicEnt = -1;
	g_cinematicStartTimeUs = -1;
}

bool DevRunScript(const char* scriptName, const char* targetName)
{
	if (!scriptName || !scriptName[0])
		return false;

	const std::string stem = NormalizeScriptName(scriptName);
	if (stem.empty())
		return false;

	Vm* vm = GetVm(true);
	if (!vm)
		return false;

	gentity_t* target = nullptr;
	if (targetName && targetName[0])
	{
		target = G_Find(nullptr, FOFS(script_targetname), targetName);
		if (!target)
			target = G_Find(nullptr, FOFS(targetname), targetName);
	}
	if (!target)
	{
		if (g_lastScriptEnt >= 0 && g_lastScriptEnt < MAX_GENTITIES && g_entities[g_lastScriptEnt].inuse)
			target = &g_entities[g_lastScriptEnt];
		else
			target = &g_entities[0];
	}

	vm->ClearProgramCache();
	if (target->m_iIcarusID != kInvalidVmId)
	{
		vm->DestroyEntity(target->m_iIcarusID);
	}
	target->m_iIcarusID = vm->CreateEntity(target->s.number);
	if (!vm->RunScript(target->m_iIcarusID, stem))
	{
		Com_Printf(S_COLOR_YELLOW "dev_runscript: failed to load or compile '%s'\n", stem.c_str());
		return false;
	}

	g_lastScriptName = stem;
	g_lastScriptEnt = target->s.number;
	if (stem.find("cinematic") != std::string::npos)
	{
		g_lastCinematicScript = stem;
		g_lastCinematicEnt = target->s.number;
		MarkCinematicStartNow();
	}
	Com_Printf("dev_runscript: reloaded and started '%s' on ent %d (%s)\n",
		stem.c_str(), target->s.number, target->classname ? target->classname : "?");
	return true;
}

bool RestartLastCinematic()
{
	const std::string script = !g_lastCinematicScript.empty() ? g_lastCinematicScript : g_lastScriptName;
	const int entNum = !g_lastCinematicScript.empty() ? g_lastCinematicEnt : g_lastScriptEnt;
	if (script.empty())
	{
		Com_Printf(S_COLOR_YELLOW "restart_cinematic: no script recorded yet in this level\n");
		return false;
	}

	Vm* vm = GetVm(true);
	if (!vm)
		return false;

	Df3Game()->CameraDisable();
	vm->ClearProgramCache();

	// Stop all active entity VMs so actors from the interrupted cutscene cleanly reset.
	for (int i = 0; i < MAX_GENTITIES; ++i)
	{
		if (g_entities[i].inuse && g_entities[i].m_iIcarusID != kInvalidVmId)
		{
			vm->DestroyEntity(g_entities[i].m_iIcarusID);
		}
	}

	gentity_t* target = (entNum >= 0 && entNum < MAX_GENTITIES && g_entities[entNum].inuse)
		? &g_entities[entNum]
		: &g_entities[0];
	target->m_iIcarusID = vm->CreateEntity(target->s.number);
	if (!vm->RunScript(target->m_iIcarusID, script))
	{
		Com_Printf(S_COLOR_YELLOW "restart_cinematic: failed to reload '%s'\n", script.c_str());
		return false;
	}

	MarkCinematicStartNow();
	Com_Printf("restart_cinematic: reloaded and restarted '%s' on ent %d\n", script.c_str(), target->s.number);
	return true;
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

// ---------------------------------------------------------------------------
// Unified CDf3GameInterface runtime methods (JA + JO, ICA-09)
// ---------------------------------------------------------------------------

int CDf3GameInterface::VariableDeclared( const char *name )
{
	if ( m_varStrings.find( name ) != m_varStrings.end() )
		return VTYPE_STRING;
	if ( m_varFloats.find( name ) != m_varFloats.end() )
		return VTYPE_FLOAT;
	if ( m_varVectors.find( name ) != m_varVectors.end() )
		return VTYPE_VECTOR;
	return VTYPE_NONE;
}

int CDf3GameInterface::GetFloatVariable( const char *name, float *value )
{
	auto it = m_varFloats.find( name );
	if ( it != m_varFloats.end() )
	{
		*value = it->second;
		return true;
	}
	return false;
}

int CDf3GameInterface::GetStringVariable( const char *name, const char **value )
{
	auto it = m_varStrings.find( name );
	if ( it != m_varStrings.end() )
	{
		*value = it->second.c_str();
		return true;
	}
	return false;
}

int CDf3GameInterface::GetVectorVariable( const char *name, vec3_t value )
{
	auto it = m_varVectors.find( name );
	if ( it != m_varVectors.end() )
	{
		sscanf( it->second.c_str(), "%f %f %f", &value[0], &value[1], &value[2] );
		return true;
	}
	return false;
}

void CDf3GameInterface::InitVariables( void )
{
	m_varStrings.clear();
	m_varFloats.clear();
	m_varVectors.clear();
	if ( m_numVariables > 0 )
		DebugPrint( WL_WARNING, "%d residual variables found!\n", m_numVariables );
	m_numVariables = 0;
}

int CDf3GameInterface::SetFloatVariable( const char *name, float value )
{
	auto it = m_varFloats.find( name );
	if ( it == m_varFloats.end() )
		return false;
	it->second = value;
	return true;
}

int CDf3GameInterface::SetStringVariable( const char *name, const char *value )
{
	auto it = m_varStrings.find( name );
	if ( it == m_varStrings.end() )
		return false;
	it->second = value;
	return true;
}

int CDf3GameInterface::SetVectorVariable( const char *name, const char *value )
{
	auto it = m_varVectors.find( name );
	if ( it == m_varVectors.end() )
		return false;
	it->second = value;
	return true;
}

void CDf3GameInterface::VariableSaveFloats( varFloat_m &fmap )
{
	int32_t numFloats = static_cast<int32_t>( fmap.size() );
	df3::SavedGameHelper saved_game( ::gi.saved_game );
	saved_game.write_chunk<int32_t>( INT_ID('F', 'V', 'A', 'R'), numFloats );
	for ( const auto &kv : fmap )
	{
		int32_t idSize = static_cast<int32_t>( kv.first.size() );
		saved_game.write_chunk<int32_t>( INT_ID('F', 'I', 'D', 'L'), idSize );
		saved_game.write_chunk( INT_ID('F', 'I', 'D', 'S'), kv.first.c_str(), idSize );
		saved_game.write_chunk<float>( INT_ID('F', 'V', 'A', 'L'), kv.second );
	}
}

void CDf3GameInterface::VariableSaveStrings( varString_m &smap )
{
	int32_t numStrings = static_cast<int32_t>( smap.size() );
	df3::SavedGameHelper saved_game( ::gi.saved_game );
	saved_game.write_chunk<int32_t>( INT_ID('S', 'V', 'A', 'R'), numStrings );
	for ( const auto &kv : smap )
	{
		int32_t idSize = static_cast<int32_t>( kv.first.size() );
		saved_game.write_chunk<int32_t>( INT_ID('S', 'I', 'D', 'L'), idSize );
		saved_game.write_chunk( INT_ID('S', 'I', 'D', 'S'), kv.first.c_str(), idSize );
		int32_t valSize = static_cast<int32_t>( kv.second.size() );
		saved_game.write_chunk<int32_t>( INT_ID('S', 'V', 'S', 'Z'), valSize );
		saved_game.write_chunk( INT_ID('S', 'V', 'A', 'L'), kv.second.c_str(), valSize );
	}
}

int CDf3GameInterface::VariableSave( void )
{
	VariableSaveFloats( m_varFloats );
	VariableSaveStrings( m_varStrings );
	VariableSaveStrings( m_varVectors );
	return qtrue;
}

void CDf3GameInterface::VariableLoadFloats( varFloat_m &fmap )
{
	(void)fmap;
	int32_t numFloats = 0;
	char tempBuffer[1024];
	df3::SavedGameHelper saved_game( ::gi.saved_game );
	saved_game.read_chunk<int32_t>( INT_ID('F', 'V', 'A', 'R'), numFloats );
	for ( int32_t i = 0; i < numFloats; ++i )
	{
		int32_t idSize = 0;
		saved_game.read_chunk<int32_t>( INT_ID('F', 'I', 'D', 'L'), idSize );
		if ( idSize < 0 || static_cast<size_t>( idSize ) >= sizeof( tempBuffer ) )
			::G_Error( "invalid length for FIDS string in save game: %d bytes\n", idSize );
		saved_game.read_chunk( INT_ID('F', 'I', 'D', 'S'), tempBuffer, idSize );
		tempBuffer[idSize] = 0;
		float val = 0.0f;
		saved_game.read_chunk<float>( INT_ID('F', 'V', 'A', 'L'), val );
		DeclareVariable( TK_FLOAT, tempBuffer );
		SetFloatVariable( tempBuffer, val );
	}
}

void CDf3GameInterface::VariableLoadStrings( int type, varString_m &fmap )
{
	(void)fmap;
	int32_t numStrings = 0;
	char tempBuffer[1024];
	char tempBuffer2[1024];
	df3::SavedGameHelper saved_game( ::gi.saved_game );
	saved_game.read_chunk<int32_t>( INT_ID('S', 'V', 'A', 'R'), numStrings );
	for ( int32_t i = 0; i < numStrings; ++i )
	{
		int32_t idSize = 0;
		saved_game.read_chunk<int32_t>( INT_ID('S', 'I', 'D', 'L'), idSize );
		if ( idSize < 0 || static_cast<size_t>( idSize ) >= sizeof( tempBuffer ) )
			::G_Error( "invalid length for SIDS string in save game: %d bytes\n", idSize );
		saved_game.read_chunk( INT_ID('S', 'I', 'D', 'S'), tempBuffer, idSize );
		tempBuffer[idSize] = 0;

		saved_game.read_chunk<int32_t>( INT_ID('S', 'V', 'S', 'Z'), idSize );
		if ( idSize < 0 || static_cast<size_t>( idSize ) >= sizeof( tempBuffer2 ) )
			::G_Error( "invalid length for SVAL string in save game: %d bytes\n", idSize );
		saved_game.read_chunk( INT_ID('S', 'V', 'A', 'L'), tempBuffer2, idSize );
		tempBuffer2[idSize] = 0;

		if ( type == TK_STRING )
		{
			DeclareVariable( TK_STRING, tempBuffer );
			SetStringVariable( tempBuffer, tempBuffer2 );
		}
		else if ( type == TK_VECTOR )
		{
			DeclareVariable( TK_VECTOR, tempBuffer );
			SetVectorVariable( tempBuffer, tempBuffer2 );
		}
	}
}

int CDf3GameInterface::VariableLoad( void )
{
	InitVariables();
	VariableLoadFloats( m_varFloats );
	VariableLoadStrings( TK_STRING, m_varStrings );
	VariableLoadStrings( TK_VECTOR, m_varVectors );
	return qfalse;
}

void CDf3GameInterface::DeclareVariable( int type, const char *name )
{
	if ( VariableDeclared( name ) != VTYPE_NONE )
		return;
	if ( m_numVariables > MAX_VARIABLES )
	{
		DebugPrint( WL_ERROR, "too many variables already declared, maximum is %d\n", MAX_VARIABLES );
		return;
	}
	switch ( type )
	{
	case TK_FLOAT:
		m_varFloats[name] = 0.0f;
		break;
	case TK_STRING:
		m_varStrings[name] = "NULL";
		break;
	case TK_VECTOR:
		m_varVectors[name] = "0.0 0.0 0.0";
		break;
	default:
		DebugPrint( WL_ERROR, "unknown type for declare() function!\n" );
		return;
	}
	m_numVariables++;
}

void CDf3GameInterface::FreeVariable( const char *name )
{
	if ( m_varStrings.erase( name ) > 0 || m_varFloats.erase( name ) > 0 || m_varVectors.erase( name ) > 0 )
		m_numVariables--;
}

CDf3GameInterface::CDf3GameInterface()
{
	m_EntityList.clear();
	m_cvars.clear();
	m_numVariables = 0;
	m_entFilter = -1;
	player_locked = qfalse;
}

CDf3GameInterface::~CDf3GameInterface()
{
	gentity_t *ent = &g_entities[0];
	for ( int i = 0; i < globals.num_entities; i++, ent++ )
	{
		if ( !ent->inuse )
			continue;
		FreeEntity( ent );
	}
	m_EntityList.clear();
	m_cvars.clear();
}

int CDf3GameInterface::GetEntFilter( void ) const
{
	return m_entFilter;
}

char *CDf3GameInterface::CopyCvarValue( const char *cvar_name )
{
	std::array<char, MAX_STRING_CHARS> &buf = m_cvars[cvar_name];
	gi.Cvar_VariableStringBuffer( cvar_name, buf.data(), (int)buf.size() );
	return buf.data();
}

void CDf3GameInterface::ClearEntityList( void )
{
	m_EntityList.clear();
}

bool CDf3GameInterface::InitEntity( gentity_t *pEntity )
{
	if ( pEntity->m_iIcarusID != df3::script::kInvalidVmId )
		return false;

	pEntity->m_iIcarusID = df3::script::GetVm( true )->CreateEntity( pEntity->s.number );
	memset( &pEntity->taskID, -1, sizeof( pEntity->taskID ) );
	AssociateEntity( pEntity );
	PrecacheEntity( pEntity );
	return true;
}

void CDf3GameInterface::FreeEntity( gentity_t *pEntity )
{
	if ( pEntity->m_iIcarusID == df3::script::kInvalidVmId )
		return;

	if ( VALIDSTRING( pEntity->script_targetname ) )
	{
		char temp[1024];
		Q_strncpyz( temp, pEntity->script_targetname, sizeof( temp ) );
		auto it = m_EntityList.find( Q_strupr( temp ) );
		if ( it != m_EntityList.end() && it->second == pEntity->s.number )
			m_EntityList.erase( it );
	}

	if ( df3::script::Vm *vm = df3::script::GetVm( false ) )
		vm->DestroyEntity( pEntity->m_iIcarusID );
	else
		pEntity->m_iIcarusID = df3::script::kInvalidVmId;
}

void CDf3GameInterface::AssociateEntity( gentity_t *pEntity )
{
	if ( !VALIDSTRING( pEntity->script_targetname ) )
		return;
	char temp[1024];
	Q_strncpyz( temp, pEntity->script_targetname, sizeof( temp ) );
	m_EntityList[Q_strupr( temp )] = pEntity->s.number;
}

int CDf3GameInterface::PrecacheEntity( gentity_t *pEntity )
{
	for ( int i = 0; i < NUM_BSETS; i++ )
	{
		if ( pEntity->behaviorSet[i] == nullptr )
			continue;
		if ( GetIDForString( BSTable, pEntity->behaviorSet[i] ) == -1 )
			PrecacheScript( pEntity->behaviorSet[i] );
	}
	return 0;
}

void CDf3GameInterface::RunScript( const gentity_t *pEntity, const char *strScriptName )
{
	if ( !pEntity || !strScriptName || !strScriptName[0] )
		return;
	std::string stem = df3::script::NormalizeScriptName( strScriptName );
	if ( stem.empty() )
		return;
	df3::script::Vm *vm = df3::script::GetVm( true );
	if ( !vm || !vm->RunScript( pEntity->m_iIcarusID, stem ) )
	{
		DebugPrint( WL_ERROR, "RunScript: Script was not found and could not be loaded!!! %s\n", strScriptName );
		return;
	}
	df3::script::NoteScriptRun( pEntity->s.number, stem );
	DebugPrint( WL_VERBOSE, "%d Script %s executed by %s %s\n", DF3_UsToMs( level.time ), strScriptName, pEntity->classname, pEntity->targetname );
}

void CDf3GameInterface::Svcmd( void )
{
	char *cmd = gi.argv( 1 );
	if ( Q_stricmp( cmd, "log" ) == 0 )
	{
		g_ICARUSDebug->integer = WL_DEBUG;
		if ( VALIDSTRING( gi.argv( 2 ) ) )
		{
			gentity_t *ent = G_Find( nullptr, FOFS( script_targetname ), gi.argv( 2 ) );
			if ( ent == nullptr )
			{
				Com_Printf( "Entity \"%s\" not found!\n", gi.argv( 2 ) );
				return;
			}
			Com_Printf( "Logging script info for entity %s\n", gi.argv( 2 ) );
			m_entFilter = ( ent->s.number == m_entFilter ) ? -1 : ent->s.number;
			return;
		}
		Com_Printf( "Logging script info for all entities\n" );
	}
}

int CDf3GameInterface::LinkGame( int entID, int icarusID )
{
	if ( entID < 0 || entID >= MAX_GENTITIES )
		return false;
	gentity_t *pEntity = &g_entities[entID];
	pEntity->m_iIcarusID = icarusID;
	AssociateEntity( pEntity );
	return true;
}

int CDf3GameInterface::CreateIcarus( int entID )
{
	if ( entID < 0 || entID >= MAX_GENTITIES )
		return df3::script::kInvalidVmId;
	gentity_t *pEntity = &g_entities[entID];
	if ( pEntity->m_iIcarusID == df3::script::kInvalidVmId )
		pEntity->m_iIcarusID = df3::script::GetVm( true )->CreateEntity( entID );
	return pEntity->m_iIcarusID;
}

int CDf3GameInterface::GetByName( const char *name )
{
	if ( name == nullptr || name[0] == '\0' )
		return -1;
	char temp[1024];
	Q_strncpyz( temp, name, sizeof( temp ) );
	auto ei = m_EntityList.find( Q_strupr( temp ) );
	if ( ei == m_EntityList.end() )
		return -1;
	return g_entities[ei->second].s.number;
}

void CDf3GameInterface::PrecacheRoff( const char *name )
{
	G_LoadRoff( name );
}

void CDf3GameInterface::PrecacheScript( const char *name )
{
	std::string stem = df3::script::NormalizeScriptName( name );
	if ( stem.empty() )
		return;
	if ( df3::script::Vm *vm = df3::script::GetVm( true ) )
		vm->PrecacheScript( stem );
}

void CDf3GameInterface::PrecacheSound( const char *name )
{
	char finalName[MAX_QPATH];
	Q_strncpyz( finalName, name, MAX_QPATH );
	Q_strlwr( finalName );
	G_SoundIndex( finalName );
}

void CDf3GameInterface::PrecacheFromSet( const char *setname, const char *filename )
{
	switch ( GetIDForString( setTable, setname ) )
	{
	case SET_SPAWNSCRIPT:
	case SET_USESCRIPT:
	case SET_AWAKESCRIPT:
	case SET_ANGERSCRIPT:
	case SET_ATTACKSCRIPT:
	case SET_VICTORYSCRIPT:
	case SET_LOSTENEMYSCRIPT:
	case SET_PAINSCRIPT:
	case SET_FLEESCRIPT:
	case SET_DEATHSCRIPT:
	case SET_DELAYEDSCRIPT:
	case SET_BLOCKEDSCRIPT:
	case SET_FFIRESCRIPT:
	case SET_FFDEATHSCRIPT:
	case SET_MINDTRICKSCRIPT:
	case SET_CINEMATIC_SKIPSCRIPT:
		PrecacheScript( filename );
		break;
	case SET_LOOPSOUND:
		G_SoundIndex( filename );
		break;
	case SET_VIDEO_PLAY:
		if ( com_buildScript && com_buildScript->integer )
		{
			fileHandle_t file;
			char name[MAX_OSPATH];
			if ( strstr( filename, "/" ) == nullptr && strstr( filename, "\\" ) == nullptr )
				Com_sprintf( name, sizeof( name ), "video/%s", filename );
			else
				Com_sprintf( name, sizeof( name ), "%s", filename );
			COM_StripExtension( name, name, sizeof( name ) );
			COM_DefaultExtension( name, sizeof( name ), ".webm" );
			gi.FS_FOpenFile( name, &file, FS_READ );
			if ( file )
				gi.FS_FCloseFile( file );
		}
		break;
	case SET_ADDRHANDBOLT_MODEL:
	case SET_ADDLHANDBOLT_MODEL:
		gi.G2API_PrecacheGhoul2Model( filename );
		break;
	case SET_WEAPON:
	{
		const int wp = GetIDForString( WPTable, filename );
		if ( wp > 0 )
		{
			gitem_t *item = FindItemForWeapon( static_cast<weapon_t>( wp ) );
			RegisterItem( item );
		}
		break;
	}
	default:
		break;
	}
}

void Svcmd_ICARUS_f( void )
{
	Df3Game()->Svcmd();
}
