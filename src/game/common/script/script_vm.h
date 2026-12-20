/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_GAME_COMMON_SCRIPT_SCRIPT_VM_H
#define DF3_GAME_COMMON_SCRIPT_SCRIPT_VM_H

// Clean coroutine VM for DF3 .dfscript sequence scripts (ICA-11).
// Engine-independent: only depends on core/dfscript_code.h and C++20 stdlib.
// Time is int64 microseconds internally; script text uses seconds (Fit s27).

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "core/dfscript_code.h"

namespace df3
{
namespace script
{

using VmId = int32_t;
constexpr VmId kInvalidVmId = 0;

constexpr uint32_t kMaxStepsPerTick = 4096;
constexpr uint32_t kMaxFrameDepth = 64;
constexpr uint32_t kMaxEntities = 4096;
constexpr uint32_t kMaxSignals = 1024;
constexpr uint32_t kMaxTaskGroups = 256;
constexpr size_t kMaxSaveBytes = 16 * 1024 * 1024;

enum class LogLevel : uint8_t
{
	Error = 1,
	Warning = 2,
	Verbose = 3,
	Debug = 4
};

enum class ValueKind : uint8_t
{
	None = 0,
	Float = 1,
	String = 2,
	Vector = 3
};

struct Value
{
	ValueKind kind = ValueKind::None;
	double num = 0.0;
	std::string str;
	float vec[3] = {0.0f, 0.0f, 0.0f};

	static Value MakeNone();
	static Value MakeFloat(double v);
	static Value MakeString(std::string s);
	static Value MakeVector(float x, float y, float z);

	double AsFloat() const;
	std::string AsString() const;
	void AsVector(float out[3]) const;
	bool IsTruthy() const;
};

enum class BuiltinId : uint8_t
{
	Wait,
	WaitTask,
	StartTask,
	StartAndWaitTask,
	CancelTask,
	Flush,
	Signal,
	WaitSignal,
	Run,
	Print,
	Set,
	Use,
	Kill,
	Remove,
	Sound,
	Play,
	Move,
	Rotate,
	Declare,
	Free,
	GetFloat,
	GetString,
	GetVector,
	Random,
	TagOrigin,
	TagAngles,
	CameraEnable,
	CameraDisable,
	CameraPan,
	CameraMove,
	CameraZoom,
	CameraRoll,
	CameraFollow,
	CameraTrack,
	CameraDistance,
	CameraFade,
	CameraPath,
	CameraShake,
	CameraDof,
	CameraFocusEnt,
	DevScreenshot
};

enum class OpCode : uint8_t
{
	PushFloat,
	PushString,
	PushVector,
	MakeVector,
	LoadVar,
	StoreVar,
	DeclareLocal,
	UnaryNeg,
	UnaryNot,
	Add,
	Sub,
	Mul,
	Div,
	Mod,
	CmpEq,
	CmpNe,
	CmpLt,
	CmpGt,
	CmpLe,
	CmpGe,
	Pop,
	Jump,
	JumpIfFalse,
	JumpIfTrue,
	LoopBegin,
	DefineTask,
	AffectBegin,
	CallBuiltin,
	CallFn,
	Return
};

struct Op
{
	OpCode code = OpCode::Pop;
	uint32_t line = 0;
	uint32_t a = 0; // targetPc / bodyStartPc / argCount / flags
	uint32_t b = 0; // bodyEndPc / affectMode / hasReturnVal
	double num = 0.0;
	float vec[3] = {0.0f, 0.0f, 0.0f};
	std::string text;
};

struct PrecacheItem
{
	enum class Kind : uint8_t
	{
		Roff,
		Script,
		Sound,
		Set
	};
	Kind kind = Kind::Script;
	std::string arg1;
	std::string arg2;
};

struct SignalHandlerDef
{
	std::string signalName;
	bool once = false;
	uint32_t startPc = 0;
	uint32_t endPc = 0;
};

struct FnDef
{
	std::string name;
	std::vector<std::string> params;
	uint32_t startPc = 0;
	uint32_t endPc = 0;
};

struct Program
{
	std::string name;
	std::string sourcePath;
	std::vector<Op> ops;
	uint32_t startPc = 0;
	uint32_t startEndPc = 0;
	bool hasStart = false;
	std::map<std::string, Value> defaultState;
	std::map<std::string, Value> consts;
	std::vector<SignalHandlerDef> signalHandlers;
	std::map<std::string, FnDef> functions;
	std::vector<PrecacheItem> precache;
};

// Compile a parsed dfscript AST into VM bytecode and validate verbs/arities.
bool CompileProgram(const dfscript::Script& script, const std::string& canonicalName, Program& out, std::string& err);

// Parse + compile from raw .dfscript text.
bool CompileProgramFromText(const char* pText, size_t len, const std::string& path, const std::string& canonicalName,
                            Program& out, std::string& err);

// Engine/game callback boundary. Unit tests supply a lightweight fake host;
// game_script.cpp bridges this to CDf3GameInterface (df3_script_iface).
class ScriptHost
{
public:
	virtual ~ScriptHost() = default;

	virtual bool LoadScriptText(const std::string& name, std::string& outPath, std::string& outText) = 0;
	virtual int64_t GetTimeUs() = 0;
	virtual void Log(LogLevel level, int entityId, const std::string& msg) = 0;
	virtual void CenterPrint(const std::string& text) = 0;
	virtual bool IsFrozen(int entityId) = 0;
	virtual int FindEntityByName(const std::string& name) = 0;
	virtual VmId EnsureEntityVm(int entityId) = 0;
	virtual float Random(float minVal, float maxVal) = 0;

	virtual bool GetFloat(int entityId, const std::string& name, float& outVal) = 0;
	virtual bool GetString(int entityId, const std::string& name, std::string& outVal) = 0;
	virtual bool GetVector(int entityId, const std::string& name, float outVec[3]) = 0;
	virtual bool GetTag(int entityId, const std::string& name, bool isAngles, float outVec[3]) = 0;

	// Return true if the engine completed this task synchronously.
	virtual bool Set(int32_t taskId, int entityId, const std::string& key, const std::string& val) = 0;
	virtual bool PlaySound(int32_t taskId, int entityId, const std::string& channel, const std::string& path) = 0;
	virtual bool Move(int32_t taskId, int entityId, const float origin[3], bool hasAngles, const float angles[3],
	                  float durationMs) = 0;
	virtual bool Rotate(int32_t taskId, int entityId, const float angles[3], float durationMs) = 0;
	virtual bool Play(int32_t taskId, int entityId, const std::string& type, const std::string& name) = 0;

	virtual void Use(int entityId, const std::string& name) = 0;
	virtual void Kill(int entityId, const std::string& name) = 0;
	virtual void Remove(int entityId, const std::string& name) = 0;
	virtual void DeclareVar(const std::string& typeName, const std::string& name) = 0;
	virtual void FreeVar(const std::string& name) = 0;

	virtual void CameraEnable() = 0;
	virtual void CameraDisable() = 0;
	virtual void CameraPan(const float angles[3], const float dir[3], float durationMs) = 0;
	virtual void CameraMove(const float origin[3], float durationMs) = 0;
	virtual void CameraZoom(float fov, float durationMs) = 0;
	virtual void CameraRoll(float angle, float durationMs) = 0;
	virtual void CameraFollow(const std::string& name, float speed, float initLerp) = 0;
	virtual void CameraTrack(const std::string& name, float speed, float initLerp) = 0;
	virtual void CameraDistance(float dist, float initLerp) = 0;
	virtual void CameraFade(const float srcRgb[3], float srcA, const float dstRgb[3], float dstA, float durationMs) = 0;
	virtual void CameraPath(const std::string& name) = 0;
	virtual void CameraShake(float intensity, int durationMs) = 0;
	virtual void CameraDof(float focusDist, float focusRange, float aperture, float maxBlur, float durationMs) { (void)focusDist; (void)focusRange; (void)aperture; (void)maxBlur; (void)durationMs; }
	virtual void CameraFocusEnt(const std::string& targetName, const std::string& boneName,
	                            float focusRange, float aperture, float maxBlur, float lerpMs)
	{
		(void)targetName; (void)boneName; (void)focusRange; (void)aperture; (void)maxBlur; (void)lerpMs;
	}
	virtual void DevScreenshot(const std::string& name) { (void)name; }

	virtual void PrecacheRoff(const std::string& name) = 0;
	virtual void PrecacheSound(const std::string& name) = 0;
	virtual void PrecacheFromSet(const std::string& key, const std::string& val) = 0;
	virtual void LinkEntity(int entityId, VmId vmId) = 0;
};

class Vm
{
public:
	explicit Vm(ScriptHost* host);

	void Reset();
	void ClearProgramCache();

	VmId CreateEntity(int entityId);
	void DestroyEntity(VmId& id);
	bool HasEntity(VmId id) const;

	bool RunScript(VmId id, const std::string& scriptName);
	bool PrecacheScript(const std::string& scriptName);

	void UpdateEntity(VmId id);
	bool IsRunning(VmId id) const;
	void CompleteTask(VmId id, int32_t taskId);

	// Signal API (also usable directly by tests/host).
	void EmitSignal(const std::string& name);
	bool HasSignal(const std::string& name) const;

	// Deterministic binary state serialization for savegames.
	bool Serialize(std::vector<uint8_t>& out) const;
	bool Deserialize(const uint8_t* pData, size_t size, std::string& err);

	// Introspection helpers for unit tests.
	size_t ActiveEntityCount() const;
	size_t FrameDepth(VmId id) const;

private:
	enum class FrameKind : uint8_t
	{
		Root = 0,
		Run = 1,
		Affect = 2,
		Task = 3,
		Loop = 4,
		Fn = 5,
		SignalHandler = 6
	};

	enum class WaitKind : uint8_t
	{
		None = 0,
		Time = 1,
		TaskGroup = 2,
		Signal = 3
	};

	struct Frame
	{
		FrameKind kind = FrameKind::Root;
		std::string scriptName;
		uint32_t pc = 0;
		uint32_t endPc = 0;
		uint32_t loopStartPc = 0;
		int32_t loopRemaining = 0; // -1 = infinite
		std::string taskGroup;
		WaitKind waitKind = WaitKind::None;
		int64_t wakeTimeUs = 0;
		bool hasCarriedWake = false;
		int64_t carriedWakeUs = 0;
		std::string waitName;
		bool pushReturnValue = false;
		std::vector<std::pair<std::string, Value>> locals;
		std::vector<Value> evalStack;
	};

	struct TaskDef
	{
		std::string scriptName;
		uint32_t startPc = 0;
		uint32_t endPc = 0;
	};

	struct TaskGroupState
	{
		bool declared = false;
		bool running = false;
		std::set<int32_t> pendingTasks;
	};

	struct EntityState
	{
		VmId id = kInvalidVmId;
		int entityId = -1;
		int resident = 0;
		bool doomed = false;
		std::string rootScript;
		std::vector<Frame> frames;
		std::map<std::string, TaskDef> taskDefs;
		std::map<std::string, TaskGroupState> taskGroups;
		std::map<std::string, Value> stateVars;
		std::set<std::string> onceFired;
	};

	std::shared_ptr<const Program> LoadProgram(const std::string& scriptName);
	void PrecacheRecursive(const std::string& scriptName);
	void StepEntity(EntityState& ent, int64_t nowUs);
	void ReapDoomed();
	std::string ActiveTaskGroup(const EntityState& ent) const;
	int32_t BeginEngineTask(EntityState& ent);
	void LogAt(LogLevel level, int entityId, const Program& prog, uint32_t line, const std::string& msg) const;
	bool CancelTaskOnEntity(EntityState& ent, const std::string& taskName);
	bool ExecuteBuiltin(EntityState& ent, Frame& frame, const Program& prog, const Op& op, int64_t nowUs,
	                    bool& outYield, bool& outStackMutated);
	void TriggerSignalHandlers(const std::string& sigName);

	ScriptHost* m_host = nullptr;
	VmId m_nextVmId = 1;
	int32_t m_nextTaskId = 1;
	std::map<std::string, std::shared_ptr<const Program>> m_programs;
	std::set<std::string> m_precachedScripts;
	std::map<VmId, EntityState> m_entities;
	std::set<std::string> m_signals;
};

} // namespace script
} // namespace df3

#endif // DF3_GAME_COMMON_SCRIPT_SCRIPT_VM_H
