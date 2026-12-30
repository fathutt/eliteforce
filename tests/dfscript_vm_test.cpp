/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for the clean coroutine dfscript VM (ICA-11):
// wait in int64 us with remainder carry, task/start/wait_task/start_and_wait,
// cancel child task while parent stays alive (BEN-82), signal/wait_signal/on signal,
// affect insert vs flush, flush(), rotate/free (ARC-13), limits/errors with file:line,
// deferred reaping, and deterministic save/load round-trip.

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "tools/migrate/script_vm.h"

namespace
{

int g_passed = 0;
int g_failed = 0;

void Check(bool cond, const char* expr, int line)
{
	if (cond)
	{
		++g_passed;
	}
	else
	{
		++g_failed;
		std::fprintf(stderr, "FAIL line %d: %s\n", line, expr);
	}
}

#define CHECK(x) Check((x), #x, __LINE__)

struct FakeHost final : public df3::script::ScriptHost
{
	df3::script::Vm* vm = nullptr;
	int64_t nowUs = 0;
	std::map<std::string, std::string> scripts;
	std::map<std::string, int> namedEntities;
	std::map<int, df3::script::VmId> entityVms;
	std::map<int, bool> frozen;
	std::map<std::string, float> floatVars;
	std::map<std::string, std::string> stringVars;
	std::map<std::string, std::vector<float>> vecVars;

	std::vector<std::string> prints;
	std::vector<std::string> logs;
	std::vector<std::string> errors;
	std::vector<std::string> events;
	std::vector<int32_t> deferredTaskIds;
	std::vector<std::pair<int, df3::script::VmId>> linked;
	bool deferMove = false;
	bool deferRotate = false;
	bool deferVoice = false;
	bool destroySelfOnRemove = false;
	float fixedRandom = 0.75f;
	int randomCalls = 0;

	float lastRotateAng[3] = {0.0f, 0.0f, 0.0f};
	float lastRotateMs = 0.0f;
	bool cameraEnabled = false;

	bool LoadScriptText(const std::string& name, std::string& outPath, std::string& outText) override
	{
		auto it = scripts.find(name);
		if (it == scripts.end())
			return false;
		outPath = "script/" + name + ".dfscript";
		outText = it->second;
		return true;
	}

	int64_t GetTimeUs() override { return nowUs; }

	void Log(df3::script::LogLevel level, int entityId, const std::string& msg) override
	{
		(void)entityId;
		logs.push_back(msg);
		if (level == df3::script::LogLevel::Error || level == df3::script::LogLevel::Warning)
			errors.push_back(msg);
	}

	void CenterPrint(const std::string& text) override { prints.push_back(text); }
	bool IsFrozen(int entityId) override { return frozen[entityId]; }

	int FindEntityByName(const std::string& name) override
	{
		auto it = namedEntities.find(name);
		return (it != namedEntities.end()) ? it->second : -1;
	}

	df3::script::VmId EnsureEntityVm(int entityId) override
	{
		auto it = entityVms.find(entityId);
		if (it != entityVms.end() && it->second != df3::script::kInvalidVmId)
			return it->second;
		df3::script::VmId id = vm->CreateEntity(entityId);
		entityVms[entityId] = id;
		return id;
	}

	float Random(float minVal, float maxVal) override
	{
		++randomCalls;
		return minVal + (maxVal - minVal) * fixedRandom;
	}

	bool GetFloat(int, const std::string& name, float& outVal) override
	{
		auto it = floatVars.find(name);
		if (it == floatVars.end())
			return false;
		outVal = it->second;
		return true;
	}

	bool GetString(int, const std::string& name, std::string& outVal) override
	{
		auto it = stringVars.find(name);
		if (it == stringVars.end())
			return false;
		outVal = it->second;
		return true;
	}

	bool GetVector(int, const std::string& name, float outVec[3]) override
	{
		auto it = vecVars.find(name);
		if (it == vecVars.end() || it->second.size() != 3)
			return false;
		outVec[0] = it->second[0];
		outVec[1] = it->second[1];
		outVec[2] = it->second[2];
		return true;
	}

	bool GetTag(int, const std::string& name, bool isAngles, float outVec[3]) override
	{
		outVec[0] = isAngles ? 0.0f : 100.0f;
		outVec[1] = isAngles ? 90.0f : 200.0f;
		outVec[2] = isAngles ? 0.0f : 300.0f;
		events.push_back(std::string(isAngles ? "tag_ang:" : "tag_org:") + name);
		return true;
	}

	bool Set(int32_t, int, const std::string& key, const std::string& val) override
	{
		events.push_back("set:" + key + "=" + val);
		return true;
	}

	bool PlaySound(int32_t taskId, int, const std::string& channel, const std::string& path) override
	{
		events.push_back("sound:" + channel + ":" + path);
		if (deferVoice && channel == "CHAN_VOICE")
		{
			deferredTaskIds.push_back(taskId);
			return false;
		}
		return true;
	}

	bool Move(int32_t taskId, int, const float origin[3], bool, const float[3], float durationMs) override
	{
		events.push_back("move:" + std::to_string(static_cast<int>(origin[0])) + "," +
		                 std::to_string(static_cast<int>(durationMs)));
		if (deferMove)
		{
			deferredTaskIds.push_back(taskId);
			return false;
		}
		return true;
	}

	bool Rotate(int32_t taskId, int, const float angles[3], float durationMs) override
	{
		lastRotateAng[0] = angles[0];
		lastRotateAng[1] = angles[1];
		lastRotateAng[2] = angles[2];
		lastRotateMs = durationMs;
		events.push_back("rotate");
		if (deferRotate)
		{
			deferredTaskIds.push_back(taskId);
			return false;
		}
		return true;
	}

	bool Play(int32_t, int, const std::string& type, const std::string& name) override
	{
		events.push_back("play:" + type + ":" + name);
		return true;
	}

	void Use(int, const std::string& name) override { events.push_back("use:" + name); }
	void Kill(int, const std::string& name) override { events.push_back("kill:" + name); }

	void Remove(int entityId, const std::string& name) override
	{
		events.push_back("remove:" + name);
		if (destroySelfOnRemove && vm)
		{
			auto it = entityVms.find(entityId);
			if (it != entityVms.end())
				vm->DestroyEntity(it->second);
		}
	}

	void DeclareVar(const std::string& typeName, const std::string& name) override
	{
		events.push_back("declare:" + typeName + ":" + name);
	}

	void FreeVar(const std::string& name) override { events.push_back("free:" + name); }

	void CameraFocusEnt(const std::string& targetName, const std::string& boneName,
	                    float focusRange, float aperture, float maxBlur, float lerpMs) override
	{
		char buf[192];
		std::snprintf(buf, sizeof(buf), "cam_focus:%s:%s:%.1f:%.1f:%.1f:%.0f",
		              targetName.c_str(), boneName.c_str(),
		              static_cast<double>(focusRange), static_cast<double>(aperture),
		              static_cast<double>(maxBlur), static_cast<double>(lerpMs));
		events.push_back(buf);
	}
	void DevScreenshot(const std::string& name) override { events.push_back("dev_shot:" + name); }
	void CameraEnable() override
	{
		cameraEnabled = true;
		events.push_back("cam_enable");
	}
	void CameraDisable() override
	{
		cameraEnabled = false;
		events.push_back("cam_disable");
	}
	void CameraPan(const float[3], const float[3], float) override { events.push_back("cam_pan"); }
	void CameraMove(const float[3], float) override { events.push_back("cam_move"); }
	void CameraZoom(float, float) override { events.push_back("cam_zoom"); }
	void CameraRoll(float, float) override { events.push_back("cam_roll"); }
	void CameraFollow(const std::string&, float, float) override { events.push_back("cam_follow"); }
	void CameraTrack(const std::string&, float, float) override { events.push_back("cam_track"); }
	void CameraDistance(float, float) override { events.push_back("cam_dist"); }
	void CameraFade(const float[3], float, const float[3], float, float) override { events.push_back("cam_fade"); }
	void CameraPath(const std::string& name) override { events.push_back("cam_path:" + name); }
	void CameraShake(float, int) override { events.push_back("cam_shake"); }

	void PrecacheRoff(const std::string& name) override { events.push_back("pre_roff:" + name); }
	void PrecacheSound(const std::string& name) override { events.push_back("pre_sound:" + name); }
	void PrecacheFromSet(const std::string& key, const std::string& val) override
	{
		events.push_back("pre_set:" + key + "=" + val);
		if (key == "SET_USESCRIPT" && vm)
			vm->PrecacheScript(val);
	}

	void LinkEntity(int entityId, df3::script::VmId vmId) override
	{
		entityVms[entityId] = vmId;
		linked.emplace_back(entityId, vmId);
	}
};

void TestWaitRemainderCarry()
{
	FakeHost host;
	df3::script::Vm vm(&host);
	host.vm = &vm;
	host.scripts["wait_carry"] =
		"@version 1\n"
		"@kind script\n"
		"wait_carry {\n"
		"    on start {\n"
		"        wait(0.03);\n"
		"        print(\"A\");\n"
		"        wait(0.03);\n"
		"        print(\"B\");\n"
		"    }\n"
		"}\n";

	df3::script::VmId id = host.EnsureEntityVm(1);
	CHECK(vm.RunScript(id, "wait_carry"));

	host.nowUs = 0;
	vm.UpdateEntity(id);
	CHECK(host.prints.empty());

	host.nowUs = 25000;
	vm.UpdateEntity(id);
	CHECK(host.prints.empty());

	// 20ms overshoot past 30ms: prints A and schedules B for 30+30=60ms (not 50+30=80ms).
	host.nowUs = 50000;
	vm.UpdateEntity(id);
	CHECK(host.prints.size() == 1 && host.prints[0] == "A");

	host.nowUs = 75000;
	vm.UpdateEntity(id);
	CHECK(host.prints.size() == 2 && host.prints[1] == "B");
	CHECK(!vm.IsRunning(id));
}

void TestTaskStartWaitAndDowait()
{
	FakeHost host;
	df3::script::Vm vm(&host);
	host.vm = &vm;
	host.deferMove = true;
	host.deferVoice = true;
	host.scripts["task_demo"] =
		"@version 1\n"
		"@kind script\n"
		"task_demo {\n"
		"    on start {\n"
		"        task step1 {\n"
		"            move((10, 20, 30), 1.0);\n"
		"            sound(\"CHAN_VOICE\", \"sound/test.wav\");\n"
		"        }\n"
		"        start(step1);\n"
		"        wait_task(step1);\n"
		"        print(\"AFTER_STEP1\");\n"
		"        start_and_wait(step1);\n"
		"        print(\"AFTER_DOWAIT\");\n"
		"    }\n"
		"}\n";

	df3::script::VmId id = host.EnsureEntityVm(2);
	CHECK(vm.RunScript(id, "task_demo"));
	vm.UpdateEntity(id);
	CHECK(host.prints.empty());
	CHECK(host.deferredTaskIds.size() == 2);

	// Complete only the first deferred task: still blocked.
	vm.CompleteTask(id, host.deferredTaskIds[0]);
	vm.UpdateEntity(id);
	CHECK(host.prints.empty());

	// Complete the second deferred task: prints AFTER_STEP1 and starts dowait.
	vm.CompleteTask(id, host.deferredTaskIds[1]);
	vm.UpdateEntity(id);
	CHECK(host.prints.size() == 1 && host.prints[0] == "AFTER_STEP1");
	CHECK(host.deferredTaskIds.size() == 4);

	vm.CompleteTask(id, host.deferredTaskIds[2]);
	vm.CompleteTask(id, host.deferredTaskIds[3]);
	vm.UpdateEntity(id);
	CHECK(host.prints.size() == 2 && host.prints[1] == "AFTER_DOWAIT");
	CHECK(!vm.IsRunning(id));
}

void TestCancelChildTaskWhileParentAlive()
{
	// Covers BEN-82 / ICA-11: cancelling a nested child task unwinds only the
	// child and its inner loop, keeping the parent frame alive and resumable.
	FakeHost host;
	df3::script::Vm vm(&host);
	host.vm = &vm;
	host.namedEntities["actor"] = 10;
	host.namedEntities["director"] = 11;

	host.scripts["actor_script"] =
		"@version 1\n"
		"@kind script\n"
		"actor_script {\n"
		"    on start {\n"
		"        task child_loop {\n"
		"            loop {\n"
		"                print(\"CHILD_TICK\");\n"
		"                wait(1.0);\n"
		"            }\n"
		"        }\n"
		"        start(child_loop);\n"
		"        print(\"PARENT_RESUMED\");\n"
		"    }\n"
		"}\n";

	host.scripts["director_script"] =
		"@version 1\n"
		"@kind script\n"
		"director_script {\n"
		"    on start {\n"
		"        wait(0.5);\n"
		"        affect \"actor\" (insert) {\n"
		"            cancel(child_loop);\n"
		"        }\n"
		"    }\n"
		"}\n";

	df3::script::VmId actorId = host.EnsureEntityVm(10);
	df3::script::VmId dirId = host.EnsureEntityVm(11);
	CHECK(vm.RunScript(actorId, "actor_script"));
	CHECK(vm.RunScript(dirId, "director_script"));

	host.nowUs = 0;
	vm.UpdateEntity(actorId);
	vm.UpdateEntity(dirId);
	CHECK(host.prints.size() == 1 && host.prints[0] == "CHILD_TICK");
	CHECK(vm.FrameDepth(actorId) == 3); // Root -> Task(child_loop) -> Loop

	host.nowUs = 500000;
	vm.UpdateEntity(dirId);
	vm.UpdateEntity(actorId);
	// Director inserted affect that cancelled child_loop; actor's parent frame resumes!
	CHECK(host.prints.size() == 2 && host.prints[1] == "PARENT_RESUMED");
	CHECK(!vm.IsRunning(actorId));
	CHECK(vm.FrameDepth(actorId) == 0);
}

void TestSignalsAndOnSignalOnce()
{
	FakeHost host;
	df3::script::Vm vm(&host);
	host.vm = &vm;
	host.scripts["sig_test"] =
		"@version 1\n"
		"@kind script\n"
		"sig_test {\n"
		"    on start {\n"
		"        signal(\"pre_latched\");\n"
		"        wait_signal(\"pre_latched\");\n"
		"        print(\"LATCH_OK\");\n"
		"        wait_signal(\"gate\");\n"
		"        print(\"GATE_OK\");\n"
		"    }\n"
		"    on signal door_open once {\n"
		"        print(\"ONCE_FIRED\");\n"
		"    }\n"
		"}\n";

	df3::script::VmId id = host.EnsureEntityVm(3);
	CHECK(vm.RunScript(id, "sig_test"));
	vm.UpdateEntity(id);
	CHECK(host.prints.size() == 1 && host.prints[0] == "LATCH_OK");
	CHECK(vm.IsRunning(id));

	vm.EmitSignal("door_open");
	vm.EmitSignal("door_open");
	vm.UpdateEntity(id);
	CHECK(host.prints.size() == 2 && host.prints[1] == "ONCE_FIRED");

	vm.EmitSignal("gate");
	vm.UpdateEntity(id);
	CHECK(host.prints.size() == 3 && host.prints[2] == "GATE_OK");
	CHECK(!vm.IsRunning(id));
}

void TestAffectInsertFlushAndRotateFree()
{
	// Covers ARC-13 / ICA-11: affect insert vs flush, flush() breaking loop,
	// rotate() vector/duration delivery, and declare/free.
	FakeHost host;
	df3::script::Vm vm(&host);
	host.vm = &vm;
	host.deferRotate = true;
	host.namedEntities["target"] = 20;

	host.scripts["driver"] =
		"@version 1\n"
		"@kind script\n"
		"driver {\n"
		"    on start {\n"
		"        declare(\"float\", \"tmp_v\");\n"
		"        free(\"tmp_v\");\n"
		"        affect \"target\" (insert) {\n"
		"            wait(1.0);\n"
		"            print(\"STILL_QUEUED\");\n"
		"        }\n"
		"        affect \"target\" (flush) {\n"
		"            task rot {\n"
		"                rotate((0, 45, 0), 1.0);\n"
		"            }\n"
		"            start_and_wait(rot);\n"
		"            print(\"AFTER_FLUSH\");\n"
		"        }\n"
		"    }\n"
		"}\n";

	df3::script::VmId drv = host.EnsureEntityVm(21);
	df3::script::VmId tgt = host.EnsureEntityVm(20);
	CHECK(vm.RunScript(drv, "driver"));

	host.nowUs = 0;
	vm.UpdateEntity(drv);
	vm.UpdateEntity(tgt);
	CHECK(std::fabs(host.lastRotateAng[1] - 45.0f) < 1e-4f);
	CHECK(std::fabs(host.lastRotateMs - 1000.0f) < 1e-3f);
	CHECK(host.deferredTaskIds.size() == 1);

	host.nowUs = 2000000;
	vm.UpdateEntity(tgt);
	CHECK(host.prints.empty()); // STILL_QUEUED flushed; waiting for rotate completion.

	vm.CompleteTask(tgt, host.deferredTaskIds[0]);
	vm.UpdateEntity(tgt);
	CHECK(host.prints.size() == 1 && host.prints[0] == "AFTER_FLUSH");

	// flush() breaks out of an infinite loop cleanly.
	host.prints.clear();
	host.scripts["flush_loop"] =
		"@version 1\n"
		"@kind script\n"
		"flush_loop {\n"
		"    on start {\n"
		"        loop {\n"
		"            print(\"ONE\");\n"
		"            flush();\n"
		"        }\n"
		"        print(\"UNREACHABLE_AFTER_FLUSH\");\n"
		"    }\n"
		"}\n";
	df3::script::VmId fl = host.EnsureEntityVm(22);
	CHECK(vm.RunScript(fl, "flush_loop"));
	vm.UpdateEntity(fl);
	CHECK(host.prints.size() == 1 && host.prints[0] == "ONE");
	CHECK(!vm.IsRunning(fl));
}

void TestExpressionsControlFlowAndRandomOnce()
{
	FakeHost host;
	df3::script::Vm vm(&host);
	host.vm = &vm;
	host.floatVars["SET_SKILL"] = 2.0f;
	host.scripts["expr_test"] =
		"@version 1\n"
		"@kind script\n"
		"expr_test {\n"
		"    state total: float = 0;\n"
		"    fn add2(a: float, b: float) -> float {\n"
		"        return a + b;\n"
		"    }\n"
		"    on start {\n"
		"        if (\"Alpha\" == \"alpha\" && get_float(\"SET_SKILL\") == 2) {\n"
		"            local x = add2(3, 4);\n"
		"            total = x;\n"
		"        } else {\n"
		"            total = -1;\n"
		"        }\n"
		"        loop (3) {\n"
		"            print(\"L\");\n"
		"        }\n"
		"        wait(random(0.5, 1.5));\n"
		"        print(total);\n"
		"    }\n"
		"}\n";

	df3::script::VmId id = host.EnsureEntityVm(30);
	CHECK(vm.RunScript(id, "expr_test"));

	host.nowUs = 0;
	vm.UpdateEntity(id);
	// fixedRandom=0.75 => 0.5 + 1.0*0.75 = 1.25s = 1250000us, rolled ONCE.
	CHECK(host.randomCalls == 1);
	CHECK(host.prints.size() == 3);

	host.nowUs = 1000000;
	vm.UpdateEntity(id);
	CHECK(host.randomCalls == 1);
	CHECK(host.prints.size() == 3);

	host.nowUs = 1250000;
	vm.UpdateEntity(id);
	CHECK(host.randomCalls == 1);
	CHECK(host.prints.size() == 4 && host.prints[3] == "7.000000");
}

void TestErrorsLimitsAndDeferredReaping()
{
	// 1. Compile-time errors carry file:line.
	df3::script::Program prog;
	std::string err;
	const char* badVerb =
		"@version 1\n"
		"@kind script\n"
		"bad {\n"
		"    on start {\n"
		"        totally_unknown_verb(1);\n"
		"    }\n"
		"}\n";
	CHECK(!df3::script::CompileProgramFromText(badVerb, std::char_traits<char>::length(badVerb),
	                                           "script/bad.dfscript", "bad", prog, err));
	CHECK(err.find("script/bad.dfscript:5:") != std::string::npos);

	// 2. Self-recursive run hits call depth cap cleanly (FND-32).
	FakeHost host;
	df3::script::Vm vm(&host);
	host.vm = &vm;
	host.scripts["self_run"] =
		"@version 1\n"
		"@kind script\n"
		"self_run {\n"
		"    on start {\n"
		"        run(\"self_run\");\n"
		"    }\n"
		"}\n";
	df3::script::VmId id = host.EnsureEntityVm(40);
	CHECK(vm.RunScript(id, "self_run"));
	vm.UpdateEntity(id);
	bool sawDepth = false;
	for (const std::string& e : host.errors)
	{
		if (e.find("script/self_run.dfscript:5:") != std::string::npos && e.find("depth limit") != std::string::npos)
			sawDepth = true;
	}
	CHECK(sawDepth);

	// 3. Undeclared wait_task logs exact message and does not hang forever.
	host.errors.clear();
	host.scripts["bad_wait"] =
		"@version 1\n"
		"@kind script\n"
		"bad_wait {\n"
		"    on start {\n"
		"        wait_task(\"df3_no_such_group\");\n"
		"        print(\"RECOVERED\");\n"
		"    }\n"
		"}\n";
	df3::script::VmId bw = host.EnsureEntityVm(41);
	CHECK(vm.RunScript(bw, "bad_wait"));
	vm.UpdateEntity(bw);
	bool sawMissing = false;
	for (const std::string& e : host.errors)
	{
		if (e.find("waited on task group \"df3_no_such_group\", which was never declared") != std::string::npos)
			sawMissing = true;
	}
	CHECK(sawMissing);
	CHECK(host.prints.size() == 1 && host.prints[0] == "RECOVERED");

	// 4. Deferred reaping: DestroyEntity during UpdateEntity does not UAF (FND-35).
	host.destroySelfOnRemove = true;
	host.scripts["self_rm"] =
		"@version 1\n"
		"@kind script\n"
		"self_rm {\n"
		"    on start {\n"
		"        remove(\"self\");\n"
		"        print(\"SHOULD_NOT_RUN\");\n"
		"    }\n"
		"}\n";
	df3::script::VmId sr = host.EnsureEntityVm(42);
	CHECK(vm.RunScript(sr, "self_rm"));
	vm.UpdateEntity(sr);
	CHECK(!vm.HasEntity(sr));
	CHECK(host.prints.size() == 1); // SHOULD_NOT_RUN did not execute
}

void TestSaveLoadDeterminismAndValidation()
{
	FakeHost host1;
	df3::script::Vm vm1(&host1);
	host1.vm = &vm1;
	const std::string scriptText =
		"@version 1\n"
		"@kind script\n"
		"save_test {\n"
		"    state count: float = 41;\n"
		"    on start {\n"
		"        count = count + 1;\n"
		"        print(\"BEFORE\");\n"
		"        wait(10.0);\n"
		"        print(count);\n"
		"        print(\"AFTER\");\n"
		"    }\n"
		"}\n";
	host1.scripts["save_test"] = scriptText;

	df3::script::VmId id = host1.EnsureEntityVm(50);
	CHECK(vm1.RunScript(id, "save_test"));
	vm1.EmitSignal("persisted_sig");

	host1.nowUs = 1000000;
	vm1.UpdateEntity(id);
	CHECK(host1.prints.size() == 1 && host1.prints[0] == "BEFORE");

	std::vector<uint8_t> bytesA;
	std::vector<uint8_t> bytesB;
	CHECK(vm1.Serialize(bytesA));
	CHECK(vm1.Serialize(bytesB));
	CHECK(bytesA == bytesB);

	// Load into a completely fresh VM + host.
	FakeHost host2;
	df3::script::Vm vm2(&host2);
	host2.vm = &vm2;
	host2.scripts["save_test"] = scriptText;

	std::string err;
	CHECK(vm2.Deserialize(bytesA.data(), bytesA.size(), err));
	CHECK(vm2.HasSignal("persisted_sig"));
	CHECK(host2.linked.size() == 1 && host2.linked[0].first == 50 && host2.linked[0].second == id);

	host2.nowUs = 10500000;
	vm2.UpdateEntity(id);
	CHECK(host2.prints.empty());

	host2.nowUs = 11000000;
	vm2.UpdateEntity(id);
	CHECK(host2.prints.size() == 2 && host2.prints[0] == "42.000000" && host2.prints[1] == "AFTER");
	CHECK(!vm2.IsRunning(id));

	// Corrupt/truncated save rejected cleanly.
	CHECK(!vm2.Deserialize(bytesA.data(), 8, err));
	std::vector<uint8_t> badMagic = bytesA;
	badMagic[0] = 'X';
	CHECK(!vm2.Deserialize(badMagic.data(), badMagic.size(), err));
}

void TestPrecacheCycleSafe()
{
	FakeHost host;
	df3::script::Vm vm(&host);
	host.vm = &vm;
	host.scripts["a"] =
		"@version 1\n"
		"@kind script\n"
		"a {\n"
		"    on start {\n"
		"        sound(\"CHAN_AUTO\", \"sound/a.wav\");\n"
		"        play(\"PLAY_ROFF\", \"my_roff\");\n"
		"        run(\"b\");\n"
		"    }\n"
		"}\n";
	host.scripts["b"] =
		"@version 1\n"
		"@kind script\n"
		"b {\n"
		"    on start {\n"
		"        set(\"SET_WEAPON\", \"WP_SABER\");\n"
		"        set(\"SET_USESCRIPT\", \"a\");\n"
		"        run(\"a\");\n"
		"    }\n"
		"}\n";

	CHECK(vm.PrecacheScript("a"));
	CHECK(host.events.size() == 4);
	CHECK(host.events[0] == "pre_sound:sound/a.wav");
	CHECK(host.events[1] == "pre_roff:my_roff");
	CHECK(host.events[2] == "pre_set:SET_WEAPON=WP_SABER");
	CHECK(host.events[3] == "pre_set:SET_USESCRIPT=a");
}

void TestDevScreenshotBuiltin()
{
	FakeHost host;
	df3::script::Vm vm(&host);
	host.vm = &vm;
	host.scripts["shot_test"] =
		"@version 1\n"
		"@kind script\n"
		"shot_test {\n"
		"    on start {\n"
		"        dev_screenshot(\"cor_01_master\");\n"
		"        wait(0.25);\n"
		"        dev_screenshot(\"cor_02_ots\");\n"
		"    }\n"
		"}\n";

	const df3::script::VmId id = vm.CreateEntity(7);
	CHECK(vm.RunScript(id, "shot_test"));
	host.nowUs = 1000000;
	vm.UpdateEntity(id);
	CHECK(host.events.size() == 1 && host.events[0] == "dev_shot:cor_01_master");

	host.nowUs = 1250000;
	vm.UpdateEntity(id);
	CHECK(host.events.size() == 2 && host.events[1] == "dev_shot:cor_02_ots");
	CHECK(!vm.IsRunning(id));
}

void TestCameraFocusEntBuiltin()
{
	FakeHost host;
	df3::script::Vm vm(&host);
	host.vm = &vm;
	host.scripts["focus_test"] =
		"@version 1\n"
		"@kind script\n"
		"focus_test {\n"
		"    on start {\n"
		"        camera_focus_ent(\"npc_kyle\", \"head\", 30.0, 2.0, 7.5, 0.4);\n"
		"        camera_focus_ent(\"off\");\n"
		"    }\n"
		"}\n";

	const df3::script::VmId id = vm.CreateEntity(8);
	CHECK(vm.RunScript(id, "focus_test"));
	host.nowUs = 1000000;
	vm.UpdateEntity(id);
	CHECK(host.events.size() == 2);
	CHECK(host.events[0] == "cam_focus:npc_kyle:head:30.0:2.0:7.5:400");
	CHECK(host.events[1] == "cam_focus:off::24.0:2.8:6.0:350");
	CHECK(!vm.IsRunning(id));
}

} // namespace

int main()
{
	TestWaitRemainderCarry();
	TestTaskStartWaitAndDowait();
	TestCancelChildTaskWhileParentAlive();
	TestSignalsAndOnSignalOnce();
	TestAffectInsertFlushAndRotateFree();
	TestExpressionsControlFlowAndRandomOnce();
	TestErrorsLimitsAndDeferredReaping();
	TestSaveLoadDeterminismAndValidation();
	TestPrecacheCycleSafe();
	TestDevScreenshotBuiltin();
	TestCameraFocusEntBuiltin();

	std::printf("dfscript_vm_test: %d passed, %d failed\n", g_passed, g_failed);
	return (g_failed == 0) ? 0 : 1;
}
