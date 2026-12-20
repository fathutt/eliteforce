/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_GAME_COMMON_SCRIPT_GAME_SCRIPT_H
#define DF3_GAME_COMMON_SCRIPT_GAME_SCRIPT_H

// Bridge connecting the engine-independent dfscript VM (script_vm.h) to
// DF3's game simulation and df3_script_iface (ICA-11 / ICA-09).

#include "script/script_vm.h"

namespace df3
{
class ISavedGame;

namespace script
{

class GameScriptHost final : public ScriptHost
{
public:
	bool LoadScriptText(const std::string& name, std::string& outPath, std::string& outText) override;
	int64_t GetTimeUs() override;
	void Log(LogLevel level, int entityId, const std::string& msg) override;
	void CenterPrint(const std::string& text) override;
	bool IsFrozen(int entityId) override;
	int FindEntityByName(const std::string& name) override;
	VmId EnsureEntityVm(int entityId) override;
	float Random(float minVal, float maxVal) override;

	bool GetFloat(int entityId, const std::string& name, float& outVal) override;
	bool GetString(int entityId, const std::string& name, std::string& outVal) override;
	bool GetVector(int entityId, const std::string& name, float outVec[3]) override;
	bool GetTag(int entityId, const std::string& name, bool isAngles, float outVec[3]) override;

	bool Set(int32_t taskId, int entityId, const std::string& key, const std::string& val) override;
	bool PlaySound(int32_t taskId, int entityId, const std::string& channel, const std::string& path) override;
	bool Move(int32_t taskId, int entityId, const float origin[3], bool hasAngles, const float angles[3],
	          float durationMs) override;
	bool Rotate(int32_t taskId, int entityId, const float angles[3], float durationMs) override;
	bool Play(int32_t taskId, int entityId, const std::string& type, const std::string& name) override;

	void Use(int entityId, const std::string& name) override;
	void Kill(int entityId, const std::string& name) override;
	void Remove(int entityId, const std::string& name) override;
	void DeclareVar(const std::string& typeName, const std::string& name) override;
	void FreeVar(const std::string& name) override;

	void CameraEnable() override;
	void CameraDisable() override;
	void CameraPan(const float angles[3], const float dir[3], float durationMs) override;
	void CameraMove(const float origin[3], float durationMs) override;
	void CameraZoom(float fov, float durationMs) override;
	void CameraRoll(float angle, float durationMs) override;
	void CameraFollow(const std::string& name, float speed, float initLerp) override;
	void CameraTrack(const std::string& name, float speed, float initLerp) override;
	void CameraDistance(float dist, float initLerp) override;
	void CameraFade(const float srcRgb[3], float srcA, const float dstRgb[3], float dstA, float durationMs) override;
	void CameraPath(const std::string& name) override;
	void CameraShake(float intensity, int durationMs) override;
	void CameraDof(float focusDist, float focusRange, float aperture, float maxBlur, float durationMs) override;
	void CameraFocusEnt(const std::string& targetName, const std::string& boneName,
	                    float focusRange, float aperture, float maxBlur, float lerpMs) override;
	void DevScreenshot(const std::string& name) override;

	void PrecacheRoff(const std::string& name) override;
	void PrecacheSound(const std::string& name) override;
	void PrecacheFromSet(const std::string& key, const std::string& val) override;
	void LinkEntity(int entityId, VmId vmId) override;
};

// Normalize a script reference (strips leading script[s]/ and .dfscript/.ibi).
std::string NormalizeScriptName(const char* rawName);

// Per-level VM runtime singleton owned by the game module.
Vm* GetVm(bool constructIfNecessary = true);
void ResetVm();
void ShutdownVm();

// Dev-only manual script reload & cinematic restart (ENG-20 / ENG-21, devMode 1).
bool DevRunScript(const char* scriptName, const char* targetName = nullptr);
bool DevHotReloadScript(const char* scriptPath);
bool RestartLastCinematic();

// Telemetry for frame inspector & cinematic transport (ENG-22 / CIN-18).
void GetCinematicStatus(std::string& outScriptName, int64_t& outElapsedMs);
void MarkCinematicStartNow();

// Save/load VM state into the game save stream (DFSV chunk).
bool SaveVmState(ISavedGame* savedGame);
bool LoadVmState(ISavedGame* savedGame);

} // namespace script
} // namespace df3

#endif // DF3_GAME_COMMON_SCRIPT_GAME_SCRIPT_H
