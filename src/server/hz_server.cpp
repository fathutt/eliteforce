/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "src/server/hz_server.h"
#include "src/server/hz_diag.h"
#include "src/asset/dfls.h"
#include "src/asset/dfo_model_def.h"
#include "src/core/dfscript.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <unordered_map>

// Include sim player/weapon headers (matching hazard_game's class layout) and M1/M2/M3
// managers cleanly after STL headers (sim_legacy_types.h defines min/max macros).
#ifndef HAZARD_SIM_MODULE
#define HAZARD_SIM_MODULE 1
#endif
#include "src/game/sim/player.h"
#include "src/game/sim/inventoryitem.h"
#include "src/game/sim/weapon_overheat.h"
#include "src/game/sim/phaser_modes.h"
#include "src/game/sim/borg_adapt.h"
#include "src/game/sim/zerog_system.h"
#include "src/game/sim/hull_breach.h"
#include "src/game/sim/eps_grid.h"
#include "src/game/sim/squad_command.h"
#include "src/game/sim/progression_system.h"
#include "src/game/sim/hub_dialogue.h"
#include "src/game/sim/holodeck_sim.h"
#include "src/game/sim/transporter_enhancer.h"
#include "src/game/sim/cloak_system.h"
#include "src/game/sim/dmg_cascade.h"
#include "src/game/sim/ship_deck_graph.h"
#include "src/game/sim/focus_interactable.h"
#include "src/game/sim/ai_unified.h"
#include "src/game/sim/actor_acting.h"
#include "src/game/sim/combat_hit_pipeline.h"
#undef min
#undef max

// Exported by libef2_fgame.a (src/game/ef2/game/g_main.cpp).
extern "C" game_export_t* GetGameAPI(game_import_t* import);

namespace hz_sv
{
namespace
{

namespace fs = std::filesystem;

constexpr int kMaxConfigstrings = MAX_CONFIGSTRINGS;
static_assert(MAX_GENTITIES == hz_sv::kMaxEntities, "ef2_fgame MAX_GENTITIES mismatch");
static_assert(ENTITYNUM_NONE == hz_sv::kEntityNumNone, "ef2_fgame ENTITYNUM_NONE mismatch");
static_assert(ENTITYNUM_WORLD == hz_sv::kEntityNumWorld, "ef2_fgame ENTITYNUM_WORLD mismatch");
constexpr int kMaxOpenFiles = 64;

std::string ToLower(std::string s)
{
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	return s;
}

std::string PrettyItemName(const std::string& raw)
{
	std::string out;
	out.reserve(raw.size() + 8);
	for (size_t i = 0; i < raw.size(); ++i)
	{
		const char c = raw[i];
		if (i > 0 && std::isupper((unsigned char)c) && std::islower((unsigned char)raw[i - 1]))
			out.push_back(' ');
		out.push_back(c);
	}
	return out;
}

std::string CleanRelPath(const char* raw)
{
	if (!raw || !*raw)
		return {};
	// Reject absolute paths and drive/stream prefixes immediately.
	if (raw[0] == '/' || raw[0] == '\\' || std::strchr(raw, ':') != nullptr)
		return {};

	std::string out;
	out.reserve(std::strlen(raw));
	const char* p = raw;
	while (*p)
	{
		while (*p == '/' || *p == '\\')
			++p;
		if (!*p)
			break;
		const char* segStart = p;
		while (*p && *p != '/' && *p != '\\')
			++p;
		const size_t segLen = (size_t)(p - segStart);
		if (segLen == 1 && segStart[0] == '.')
			continue;
		if (segLen == 2 && segStart[0] == '.' && segStart[1] == '.')
			return {};
		if (!out.empty())
			out.push_back('/');
		out.append(segStart, segLen);
	}
	return out;
}

// CCITT CRC-16 matching Quake3/EF2 CRC_Block.
unsigned short CalcCrc16(const unsigned char* data, int count)
{
	unsigned short crc = 0xFFFFu;
	if (!data || count <= 0)
		return crc;
	for (int i = 0; i < count; ++i)
	{
		crc ^= (unsigned short)((unsigned short)data[i] << 8);
		for (int b = 0; b < 8; ++b)
		{
			if (crc & 0x8000u)
				crc = (unsigned short)((crc << 1) ^ 0x1021u);
			else
				crc = (unsigned short)(crc << 1);
		}
	}
	return crc;
}

struct CvarSlot
{
	std::string name;
	std::string strVal;
	std::string resetStr;
	std::string latchedStr;
	cvar_t cvar{};
};

struct ObjectiveEntry
{
	std::string name;
	std::string description;
	bool show = false;
	bool complete = false;
	bool failed = false;
};

struct InfoEntry
{
	std::string name;
	std::string shader;
	std::string data;
	bool show = false;
};

struct OpenFileSlot
{
	FILE* fp = nullptr;
	std::vector<uint8_t> mem;
	size_t memPos = 0;
	bool isMem = false;
	std::string path;
};

struct StringPool
{
	std::deque<std::string> items;
	const char* Intern(std::string s)
	{
		items.push_back(std::move(s));
		return items.back().c_str();
	}
	void Clear() { items.clear(); }
};

// Active host instance pointer (EF2 game_import_t callbacks are C function pointers with no userdata).
struct HostState;
HostState* gHost = nullptr;

struct HostState
{
	HostEnv env;
	std::string dataDir;
	std::string saveDir;
	std::string mapName;
	std::string lastError;
	mutable std::string gameDirCache;

	WorldCollision world;
	dfo_model::ModelRegistry models;
	game_import_t gi{};
	game_export_t* ge = nullptr;

	// LocateGameData pointers
	gentity_t* gEnts = nullptr;
	int numGEnts = 0;
	int gEntSize = 0;
	playerState_t* clients = nullptr;
	int clientSize = 0;

	// Linked entity state + 2D XY spatial hash grid (REF-01: avoids O(MAX_GENTITIES) trace scans).
	static constexpr int kSpatialBuckets = 4096;
	static constexpr float kSpatialCellSize = 512.0f;
	static constexpr int kSpatialMaxCellsPerEnt = 16;
	struct SpatialLink
	{
		bool inGrid = false;
		bool isLarge = false;
		int minX = 0;
		int maxX = 0;
		int minY = 0;
		int maxY = 0;
	};
	std::vector<uint8_t> linkedFlags;
	std::vector<int> entArea1;
	std::vector<int> entArea2;
	std::array<std::vector<int>, kSpatialBuckets> spatialBuckets;
	std::vector<int> spatialLarge;
	std::vector<SpatialLink> spatialLinks;
	mutable std::vector<uint32_t> spatialVisited;
	mutable uint32_t spatialStamp = 0;
	float prevPlayerOrigin[3] = { 0.0f, 0.0f, 0.0f };
	bool hasPrevPlayerOrigin = false;
	float subTickAlpha = 1.0f;
	float liveViewAngles[3] = { 0.0f, 0.0f, 0.0f };
	bool hasLiveViewAngles = false;
	mutable std::vector<uint8_t> entWasInUse;
	mutable std::vector<int> entLastModelIndex;

	static int SpatialCellCoord(float v)
	{
		return (int)std::floor(v / kSpatialCellSize);
	}
	static size_t SpatialBucketIndex(int cx, int cy)
	{
		const uint32_t h = ((uint32_t)cx * 73856093u) ^ ((uint32_t)cy * 19349663u);
		return (size_t)(h & (uint32_t)(kSpatialBuckets - 1));
	}
	void SpatialClear()
	{
		for (auto& b : spatialBuckets)
			b.clear();
		spatialLarge.clear();
		spatialLinks.clear();
		spatialVisited.clear();
		spatialStamp = 0;
	}
	static void EraseEntFromBucket(std::vector<int>& bucket, int entNum)
	{
		for (size_t i = 0; i < bucket.size(); ++i)
		{
			if (bucket[i] == entNum)
			{
				bucket[i] = bucket.back();
				bucket.pop_back();
				return;
			}
		}
	}
	void SpatialUnlink(int n)
	{
		if (n < 0 || (size_t)n >= spatialLinks.size())
			return;
		SpatialLink& sl = spatialLinks[(size_t)n];
		if (!sl.inGrid)
			return;
		if (sl.isLarge)
		{
			EraseEntFromBucket(spatialLarge, n);
		}
		else
		{
			for (int cy = sl.minY; cy <= sl.maxY; ++cy)
				for (int cx = sl.minX; cx <= sl.maxX; ++cx)
					EraseEntFromBucket(spatialBuckets[SpatialBucketIndex(cx, cy)], n);
		}
		sl = SpatialLink{};
	}
	void SpatialUpdate(int n, const float absmin[3], const float absmax[3])
	{
		if (n < 0)
			return;
		if ((size_t)n >= spatialLinks.size())
			spatialLinks.resize((size_t)std::max(numGEnts, n + 1));
		const int minX = SpatialCellCoord(absmin[0]);
		const int maxX = SpatialCellCoord(absmax[0]);
		const int minY = SpatialCellCoord(absmin[1]);
		const int maxY = SpatialCellCoord(absmax[1]);
		const int64_t spanX = (int64_t)maxX - (int64_t)minX + 1;
		const int64_t spanY = (int64_t)maxY - (int64_t)minY + 1;
		const bool isLarge = (spanX <= 0 || spanY <= 0 || spanX * spanY > kSpatialMaxCellsPerEnt);
		const SpatialLink& cur = spatialLinks[(size_t)n];
		if (cur.inGrid && cur.isLarge == isLarge &&
			(isLarge || (cur.minX == minX && cur.maxX == maxX && cur.minY == minY && cur.maxY == maxY)))
		{
			return;
		}
		SpatialUnlink(n);
		SpatialLink& dst = spatialLinks[(size_t)n];
		dst.inGrid = true;
		dst.isLarge = isLarge;
		dst.minX = minX;
		dst.maxX = maxX;
		dst.minY = minY;
		dst.maxY = maxY;
		if (isLarge)
		{
			spatialLarge.push_back(n);
		}
		else
		{
			for (int cy = minY; cy <= maxY; ++cy)
				for (int cx = minX; cx <= maxX; ++cx)
					spatialBuckets[SpatialBucketIndex(cx, cy)].push_back(n);
		}
	}
	template <typename Fn>
	void SpatialQueryBox(const float qMin[3], const float qMax[3], Fn&& visit) const
	{
		if ((int)spatialVisited.size() < numGEnts)
			spatialVisited.resize((size_t)numGEnts, 0);
		if (++spatialStamp == 0)
		{
			std::fill(spatialVisited.begin(), spatialVisited.end(), 0);
			spatialStamp = 1;
		}
		const uint32_t stamp = spatialStamp;
		auto tryVisit = [&](int idx) -> bool {
			if (idx < 0 || idx >= numGEnts || (size_t)idx >= linkedFlags.size() || !linkedFlags[(size_t)idx])
				return true;
			if (spatialVisited[(size_t)idx] == stamp)
				return true;
			spatialVisited[(size_t)idx] = stamp;
			return visit(idx);
		};
		for (int idx : spatialLarge)
		{
			if (!tryVisit(idx))
				return;
		}
		const int minX = SpatialCellCoord(qMin[0]);
		const int maxX = SpatialCellCoord(qMax[0]);
		const int minY = SpatialCellCoord(qMin[1]);
		const int maxY = SpatialCellCoord(qMax[1]);
		const int64_t spanX = (int64_t)maxX - (int64_t)minX + 1;
		const int64_t spanY = (int64_t)maxY - (int64_t)minY + 1;
		if (spanX <= 0 || spanY <= 0 || spanX * spanY > 256)
		{
			// Very wide ray/query box: scan non-empty buckets directly rather than hashing thousands of cells.
			for (const auto& bucket : spatialBuckets)
			{
				for (int idx : bucket)
				{
					if (!tryVisit(idx))
						return;
				}
			}
			return;
		}
		for (int cy = minY; cy <= maxY; ++cy)
		{
			for (int cx = minX; cx <= maxX; ++cx)
			{
				for (int idx : spatialBuckets[SpatialBucketIndex(cx, cy)])
				{
					if (!tryVisit(idx))
						return;
				}
			}
		}
	}
	mutable std::vector<uint32_t> entSpawnGen;
	mutable uint32_t nextSpawnGen = 1;

	// Cvars & commands
	std::deque<CvarSlot> cvars;
	std::unordered_map<std::string, size_t> cvarByLower;
	std::vector<std::string> vmCvarNames{ "" }; // 1-based handle -> cvar name
	std::set<std::string> registeredCmds;
	std::vector<std::string> cmdArgs;
	std::string cmdArgsJoined;
	std::deque<std::string> pendingConsoleCmds;

	// Configstrings & userinfo
	std::vector<std::string> configstrings;
	std::string clientUserinfo;
	std::unordered_map<std::string, int> csIndexMaps[8]; // 0=model,1=sound,2=image,3=item,4=obj,5=arch,6=fail

	// Lighting, weather & world atmosphere
	std::unordered_map<std::string, int> lightingGroupMap;
	std::array<float, MAX_LIGHTING_GROUPS> dynamicLights{};
	std::array<float, MAX_LIGHTING_GROUPS> dynamicLightDefaults{};
	float windDirection[3] = { 0.0f, 0.0f, 0.0f };
	float windIntensity = 0.0f;
	int weatherType = 0;
	int weatherIntensity = 0;
	int farplaneDist = 0;
	bool farplaneCull = false;

	// Mission objectives & info
	std::vector<ObjectiveEntry> objectives;
	std::unordered_map<std::string, std::string> objectiveDescs;
	std::vector<InfoEntry> missionInfos;

	// Expression cache for stable dtikimorphtarget_t* returns
	std::map<std::string, std::vector<dtikimorphtarget_t>> exprCache;
	std::unordered_map<std::string, df3::dfls::Track> dflsCache;

	// Transient AliasList_t mirror for G_ArchiveLevel's ArchiveAliases(arc).
	AliasList_t aliasMirrorList{};
	std::deque<AliasListNode_t> aliasMirrorNodes;
	std::deque<AliasActorNode_t> aliasMirrorActors;

	// Open file handles (1-based)
	OpenFileSlot openFiles[kMaxOpenFiles]{};

	// Debug lines required by G_AllocDebugLines
	debugline_t* debugLinesPtr = nullptr;
	int numDebugLinesVal = 0;

	// Misc state & stats
	int levelTimeMs = 0;
	int frameCount = 0;
	int traceCount = 0;
	int navQueries = 0;
	int navHits = 0;
	int soundCalls = 0;
	bool initialized = false;
	bool mapLoaded = false;
	bool clientConnected = false;

	std::vector<SoundEvent> soundQueue;
	std::vector<HitMarkEvent> hitMarkQueue;
	std::vector<std::string> serverCmdQueue;
	uint32_t serverCmdDropCount = 0;
	uint32_t soundDropCount = 0;
	uint32_t hitMarkDropCount = 0;
	mutable std::unordered_map<std::string, float> soundLenCache;
	bool hasPendingTimeScale = false;
	float pendingTimeScale = 1.0f;
	hz_sim::BorgSyncPulse latchedSyncPulse{};
	int syncPulseExpireMs = 0;
	int adaptedWarnExpireMs = 0;
	// ANIM-04: rising-edge +use tracker for 1st-person hand interaction gestures.
	bool prevUseButtonDown = false;
	int lastInteractSeq = 0;
	int lastInteractKind = 0;

	StringPool strPool;
	std::vector<std::string> logLines;
	std::function<void(int, const std::string&)> logCb;

	HostState() : configstrings(kMaxConfigstrings) {}

	void Log(int level, const std::string& msg)
	{
		if (logLines.size() < 4096)
			logLines.push_back(msg);
		if (logCb)
			logCb(level, msg);
	}

	void WarnQueueOverflow(const char* queueName, uint32_t& dropCount, size_t cap)
	{
		++dropCount;
		if (dropCount == 1u || (dropCount % 64u) == 0u)
		{
			Log(1, std::string("WARNING: HazardServer ") + queueName + " full (" +
				std::to_string(cap) + "); dropped " + std::to_string(dropCount) + " event(s)\n");
		}
	}

	void CloseOpenFiles()
	{
		for (int i = 1; i < kMaxOpenFiles; ++i)
		{
			if (openFiles[i].fp)
			{
				std::fclose(openFiles[i].fp);
				openFiles[i].fp = nullptr;
			}
			openFiles[i].mem.clear();
			openFiles[i].memPos = 0;
			openFiles[i].isMem = false;
			openFiles[i].path.clear();
		}
	}

	bool ResolveVfsKey(const char* rawPath, std::string& outKey) const
	{
		const std::string key = CleanRelPath(rawPath);
		if (key.empty() || !env.vfs.exists)
			return false;
		auto tryKey = [&](const std::string& k) -> bool {
			if (!k.empty() && env.vfs.exists(k.c_str()))
			{
				outKey = k;
				return true;
			}
			return false;
		};
		if (tryKey(key))
			return true;
		const std::string lowKey = ToLower(key);
		if (lowKey != key && tryKey(lowKey))
			return true;

		// Transparently resolve legacy EF2/EF1 data/script extensions to canonical .dfscript / .def.
		const size_t dot = lowKey.rfind('.');
		const size_t slash = lowKey.rfind('/');
		if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
		{
			const std::string ext = lowKey.substr(dot);
			const std::string stem = lowKey.substr(0, dot);
			if (ext == ".gdb")
			{
				if (tryKey("global/gameplay_db.dfscript")) return true;
			}
			else if (ext == ".gpf")
			{
				if (tryKey("global/gameplay_formulas.dfscript")) return true;
			}
			else if (ext == ".snd" && stem.rfind("maps/", 0) == 0)
			{
				if (tryKey("sound/" + stem + ".dfscript")) return true;
			}
			else if (ext == ".scr" || ext == ".st" || ext == ".ai" || ext == ".cam" ||
					 ext == ".kfc" || ext == ".cin" || ext == ".mus" || ext == ".txt" || ext == ".cfg")
			{
				if (tryKey(stem + ".dfscript")) return true;
			}
		}
		else if (tryKey(lowKey + ".dfscript"))
		{
			return true;
		}
		return false;
	}

	bool SavePathExists(const char* rawPath, std::string& outAbsPath) const
	{
		if (saveDir.empty())
			return false;
		const std::string key = CleanRelPath(rawPath);
		if (key.empty())
			return false;
		std::error_code ec;
		const fs::path cand = fs::path(saveDir) / key;
		if (fs::is_regular_file(cand, ec))
		{
			outAbsPath = cand.string();
			return true;
		}
		const std::string lowKey = ToLower(key);
		if (lowKey != key)
		{
			const fs::path lowCand = fs::path(saveDir) / lowKey;
			if (fs::is_regular_file(lowCand, ec))
			{
				outAbsPath = lowCand.string();
				return true;
			}
		}
		return false;
	}

	bool ReadFileBytes(const std::string& relPath, std::vector<uint8_t>& out, std::string& err) const
	{
		std::string vfsKey;
		if (env.vfs.readFile && ResolveVfsKey(relPath.c_str(), vfsKey))
		{
			if (env.vfs.readFile(vfsKey.c_str(), out))
				return true;
		}
		std::string abs;
		if (SavePathExists(relPath.c_str(), abs))
		{
			std::ifstream f(abs, std::ios::binary | std::ios::ate);
			if (!f)
			{
				err = "cannot open: " + abs;
				return false;
			}
			const auto sz = f.tellg();
			f.seekg(0, std::ios::beg);
			out.resize((size_t)sz);
			if (sz > 0 && !f.read(reinterpret_cast<char*>(out.data()), sz))
			{
				err = "read error: " + abs;
				return false;
			}
			return true;
		}
		err = "missing VFS file: " + relPath;
		return false;
	}

	gentity_t* EntByNum(int num) const
	{
		if (!gEnts || gEntSize <= 0 || num < 0 || num >= numGEnts)
			return nullptr;
		return reinterpret_cast<gentity_t*>(reinterpret_cast<uint8_t*>(gEnts) + (size_t)num * (size_t)gEntSize);
	}

	void UpdateSlotValue(CvarSlot& slot, const char* val)
	{
		const std::string next = val ? val : "";
		if (slot.strVal == next)
			return;
		slot.strVal = next;
		slot.cvar.string = const_cast<char*>(slot.strVal.c_str());
		slot.cvar.value = std::strtof(slot.strVal.c_str(), nullptr);
		slot.cvar.integer = (int)std::strtol(slot.strVal.c_str(), nullptr, 10);
		slot.cvar.modified = qtrue;
		++slot.cvar.modificationCount;
	}

	cvar_t* SyncFromHostCvar(const char* name)
	{
		if (!name || !*name)
			return nullptr;
		const std::string key = ToLower(name);
		std::string hostVal;
		const bool inHost = env.cvar.get && env.cvar.get(name, hostVal);
		auto it = cvarByLower.find(key);
		if (it != cvarByLower.end())
		{
			CvarSlot& slot = cvars[it->second];
			if (inHost)
				UpdateSlotValue(slot, hostVal.c_str());
			return &slot.cvar;
		}
		if (!inHost)
			return nullptr;
		cvars.push_back(CvarSlot{});
		const size_t idx = cvars.size() - 1;
		cvarByLower[key] = idx;
		CvarSlot& slot = cvars[idx];
		slot.name = name;
		slot.strVal = hostVal;
		slot.resetStr = hostVal;
		slot.cvar.name = const_cast<char*>(slot.name.c_str());
		slot.cvar.string = const_cast<char*>(slot.strVal.c_str());
		slot.cvar.resetString = const_cast<char*>(slot.resetStr.c_str());
		slot.cvar.latchedString = nullptr;
		slot.cvar.flags = 0;
		slot.cvar.modified = qfalse;
		slot.cvar.modificationCount = 0;
		slot.cvar.value = std::strtof(slot.strVal.c_str(), nullptr);
		slot.cvar.integer = (int)std::strtol(slot.strVal.c_str(), nullptr, 10);
		return &slot.cvar;
	}

	cvar_t* GetOrCreateCvar(const char* name, const char* defVal, int flags)
	{
		if (!name || !*name)
			return nullptr;
		const std::string key = ToLower(name);
		std::string hostVal;
		const bool inHost = env.cvar.get && env.cvar.get(name, hostVal);
		auto it = cvarByLower.find(key);
		if (it != cvarByLower.end())
		{
			CvarSlot& slot = cvars[it->second];
			slot.cvar.flags |= flags;
			if (inHost)
				UpdateSlotValue(slot, hostVal.c_str());
			return &slot.cvar;
		}
		const char* initVal = inHost ? hostVal.c_str() : (defVal ? defVal : "");
		if (!inHost && env.cvar.ensure)
			env.cvar.ensure(name, initVal, 0);
		cvars.push_back(CvarSlot{});
		const size_t idx = cvars.size() - 1;
		cvarByLower[key] = idx;
		CvarSlot& slot = cvars[idx];
		slot.name = name;
		slot.strVal = initVal;
		slot.resetStr = defVal ? defVal : initVal;
		slot.cvar.name = const_cast<char*>(slot.name.c_str());
		slot.cvar.string = const_cast<char*>(slot.strVal.c_str());
		slot.cvar.resetString = const_cast<char*>(slot.resetStr.c_str());
		slot.cvar.latchedString = nullptr;
		slot.cvar.flags = flags;
		slot.cvar.modified = qfalse;
		slot.cvar.modificationCount = 0;
		slot.cvar.value = std::strtof(slot.strVal.c_str(), nullptr);
		slot.cvar.integer = (int)std::strtol(slot.strVal.c_str(), nullptr, 10);
		return &slot.cvar;
	}

	void SetCvar(const char* name, const char* val)
	{
		cvar_t* cv = GetOrCreateCvar(name, val ? val : "", 0);
		if (!cv)
			return;
		CvarSlot& slot = cvars[cvarByLower[ToLower(name)]];
		UpdateSlotValue(slot, val ? val : "");
		if (env.cvar.set)
			env.cvar.set(name, val ? val : "");
	}

	int FindOrAddIndex(int bucket, int csStart, int csMax, const char* name)
	{
		if (!name || !*name)
			return 0;
		const std::string key = ToLower(name);
		auto& mp = csIndexMaps[bucket];
		auto it = mp.find(key);
		if (it != mp.end())
			return it->second;
		const int idx = (int)mp.size() + 1;
		if (idx >= csMax)
			return 0;
		mp[key] = idx;
		if (csStart + idx < (int)configstrings.size())
			configstrings[(size_t)(csStart + idx)] = name;
		return idx;
	}
};

// ---------------------------------------------------------------------------
// gi.* C callbacks

void Gi_Printf(const char* fmt, ...)
{
	if (!gHost || !fmt) return;
	char buf[4096];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	gHost->Log(0, buf);
}

void Gi_DPrintf(const char* fmt, ...)
{
	if (!gHost || !fmt) return;
	char buf[4096];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	gHost->Log(1, buf);
}

void Gi_WPrintf(const char* fmt, ...)
{
	if (!gHost || !fmt) return;
	char buf[4096];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	hz_diag::RecordScriptWarning(buf);
	gHost->Log(2, std::string("WARN: ") + buf);
}

void Gi_WDPrintf(const char* fmt, ...)
{
	if (!gHost || !fmt) return;
	char buf[4096];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	hz_diag::RecordScriptWarning(buf);
	gHost->Log(2, std::string("WDBG: ") + buf);
}

void Gi_DebugPrintf(const char* fmt, ...)
{
	if (!gHost || !fmt) return;
	char buf[4096];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	gHost->Log(3, buf);
}

void Gi_LocalizeFilePath(const char* path, char* localizedPath)
{
	if (!localizedPath)
		return;
	if (!path || !*path)
	{
		localizedPath[0] = '\0';
		return;
	}
	if (gHost)
	{
		const std::string clean = ToLower(CleanRelPath(path));
		if (clean.empty())
		{
			localizedPath[0] = '\0';
			return;
		}
		std::vector<std::string> cands;
		// Retail EF2 scripts pass "localization/sound/dialog/..."; migrated data stores "loc/eng/sound/dialog/...".
		if (clean.rfind("localization/", 0) == 0)
			cands.push_back("loc/eng/" + clean.substr(13));
		if (clean.rfind("loc/", 0) != 0)
			cands.push_back("loc/eng/" + clean);
		cands.push_back(clean);

		auto tryWithExtSwap = [&](const std::string& p, std::string& resolved) -> bool {
			std::string key;
			if (gHost->ResolveVfsKey(p.c_str(), key))
			{
				resolved = p;
				return true;
			}
			const size_t dot = p.find_last_of('.');
			if (dot != std::string::npos)
			{
				const std::string stem = p.substr(0, dot);
				const std::string ext = p.substr(dot);
				const char* alt = (ext == ".wav") ? ".mp3" : (ext == ".mp3" ? ".wav" : nullptr);
				if (alt && gHost->ResolveVfsKey((stem + alt).c_str(), key))
				{
					resolved = stem + alt;
					return true;
				}
			}
			return false;
		};

		std::string resolved;
		for (const auto& c : cands)
		{
			if (tryWithExtSwap(c, resolved))
			{
				std::snprintf(localizedPath, MAX_QPATH, "%s", resolved.c_str());
				return;
			}
		}
		if (clean.rfind("localization/", 0) == 0)
		{
			const std::string mapped = "loc/eng/" + clean.substr(13);
			std::snprintf(localizedPath, MAX_QPATH, "%s", mapped.c_str());
			return;
		}
	}
	std::snprintf(localizedPath, MAX_QPATH, "%s", path);
}

void Gi_Error(int /*errorLevel*/, const char* fmt, ...)
{
	char buf[4096];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt ? fmt : "EF2 error", ap);
	va_end(ap);
	if (gHost)
	{
		gHost->lastError = buf;
		gHost->Log(4, std::string("ERROR: ") + buf);
	}
}

int Gi_Milliseconds(void)
{
	return gHost ? gHost->levelTimeMs : 0;
}

void* Gi_Malloc(int size)
{
	return std::calloc(1, (size_t)std::max(1, size));
}

void Gi_Free(void* block)
{
	std::free(block);
}

cvar_t* Gi_cvar(const char* name, const char* value, int flags)
{
	return gHost ? gHost->GetOrCreateCvar(name, value, flags) : nullptr;
}

cvar_t* Gi_cvar_get(const char* name)
{
	return (gHost && name) ? gHost->SyncFromHostCvar(name) : nullptr;
}

void Gi_cvar_set(const char* name, const char* value)
{
	if (gHost) gHost->SetCvar(name, value);
}

void Gi_Cvar_VariableStringBuffer(const char* name, char* buf, int bufsize)
{
	if (!buf || bufsize <= 0) return;
	cvar_t* cv = Gi_cvar_get(name);
	std::snprintf(buf, (size_t)bufsize, "%s", (cv && cv->string) ? cv->string : "");
}

void Gi_Cvar_Register(vmCvar_t* vmCvar, const char* varName, const char* defaultValue, int flags)
{
	cvar_t* cv = Gi_cvar(varName, defaultValue, flags);
	if (!vmCvar || !cv) return;
	int handle = 0;
	if (gHost && varName && *varName)
	{
		for (size_t i = 1; i < gHost->vmCvarNames.size(); ++i)
		{
			if (ToLower(gHost->vmCvarNames[i]) == ToLower(varName))
			{
				handle = (int)i;
				break;
			}
		}
		if (handle == 0)
		{
			handle = (int)gHost->vmCvarNames.size();
			gHost->vmCvarNames.emplace_back(varName);
		}
	}
	vmCvar->handle = (handle > 0) ? handle : 1;
	vmCvar->modificationCount = cv->modificationCount;
	vmCvar->value = cv->value;
	vmCvar->integer = cv->integer;
	std::snprintf(vmCvar->string, sizeof(vmCvar->string), "%s", cv->string ? cv->string : "");
}

float Gi_Cvar_VariableValue(const char* name)
{
	cvar_t* cv = Gi_cvar_get(name);
	return cv ? cv->value : 0.0f;
}

void Gi_Cvar_Update(vmCvar_t* vmCvar)
{
	if (!gHost || !vmCvar || vmCvar->handle <= 0 || vmCvar->handle >= (int)gHost->vmCvarNames.size())
		return;
	const std::string& name = gHost->vmCvarNames[(size_t)vmCvar->handle];
	cvar_t* cv = Gi_cvar_get(name.c_str());
	if (!cv)
		return;
	if (vmCvar->modificationCount != cv->modificationCount)
	{
		vmCvar->modificationCount = cv->modificationCount;
		vmCvar->value = cv->value;
		vmCvar->integer = cv->integer;
		std::snprintf(vmCvar->string, sizeof(vmCvar->string), "%s", cv->string ? cv->string : "");
	}
}

int Gi_Cvar_VariableIntegerValue(const char* name)
{
	cvar_t* cv = Gi_cvar_get(name);
	return cv ? cv->integer : 0;
}

int Gi_argc(void) { return gHost ? (int)gHost->cmdArgs.size() : 0; }
char* Gi_argv(int n)
{
	if (!gHost || n < 0 || n >= (int)gHost->cmdArgs.size())
		return const_cast<char*>("");
	return const_cast<char*>(gHost->cmdArgs[(size_t)n].c_str());
}
const char* Gi_args(void) { return gHost ? gHost->cmdArgsJoined.c_str() : ""; }
void Gi_AddCommand(const char* cmd)
{
	if (gHost && cmd && *cmd)
		gHost->registeredCmds.insert(ToLower(cmd));
}

int Gi_FS_ReadFile(const char* name, void** buf, qboolean /*quiet*/)
{
	if (!gHost || !name || !*name)
	{
		if (buf) *buf = nullptr;
		return -1;
	}
	std::vector<uint8_t> bytes;
	std::string err;
	if (!gHost->ReadFileBytes(name, bytes, err))
	{
		if (buf) *buf = nullptr;
		return -1;
	}
	if (!buf)
		return (int)bytes.size();
	char* mem = static_cast<char*>(std::malloc(bytes.size() + 1u));
	if (!mem)
	{
		*buf = nullptr;
		return -1;
	}
	if (!bytes.empty())
		std::memcpy(mem, bytes.data(), bytes.size());
	mem[bytes.size()] = '\0';
	*buf = mem;
	return (int)bytes.size();
}

qboolean Gi_FS_Exists(const char* filename)
{
	if (!gHost || !filename || !*filename) return qfalse;
	std::string key;
	if (gHost->ResolveVfsKey(filename, key))
		return qtrue;
	std::string abs;
	return gHost->SavePathExists(filename, abs) ? qtrue : qfalse;
}

void Gi_FS_FreeFile(void* buf) { std::free(buf); }

void Gi_FS_WriteFile(const char* qpath, const void* buffer, int size)
{
	if (!gHost || !qpath || !*qpath || size < 0) return;
	const std::string rel = CleanRelPath(qpath);
	if (rel.empty())
	{
		gHost->Log(1, std::string("WARNING: Gi_FS_WriteFile rejected invalid path '") + qpath + "'\n");
		return;
	}
	const fs::path dst = fs::path(gHost->saveDir.empty() ? gHost->dataDir : gHost->saveDir) / rel;
	std::error_code ec;
	if (dst.has_parent_path())
		fs::create_directories(dst.parent_path(), ec);
	FILE* fp = std::fopen(dst.string().c_str(), "wb");
	if (!fp) return;
	if (buffer && size > 0)
		std::fwrite(buffer, 1, (size_t)size, fp);
	std::fclose(fp);
}

fileHandle_t OpenHandleInternal(const char* qpath, const char* mode)
{
	if (!gHost || !qpath || !*qpath) return 0;
	const std::string rel = CleanRelPath(qpath);
	if (rel.empty())
	{
		gHost->Log(1, std::string("WARNING: OpenHandleInternal rejected invalid path '") + qpath + "'\n");
		return 0;
	}
	for (int i = 1; i < kMaxOpenFiles; ++i)
	{
		OpenFileSlot& slot = gHost->openFiles[i];
		if (!slot.fp && !slot.isMem)
		{
			if (mode[0] == 'r')
			{
				std::string vfsKey;
				if (gHost->env.vfs.readFile && gHost->ResolveVfsKey(rel.c_str(), vfsKey) &&
					gHost->env.vfs.readFile(vfsKey.c_str(), slot.mem))
				{
					slot.isMem = true;
					slot.memPos = 0;
					slot.path = vfsKey;
					return i;
				}
				std::string abs;
				if (!gHost->SavePathExists(rel.c_str(), abs))
					return 0;
				FILE* fp = std::fopen(abs.c_str(), mode);
				if (!fp) return 0;
				slot.fp = fp;
				slot.path = abs;
				return i;
			}
			const fs::path dst = fs::path(gHost->saveDir.empty() ? gHost->dataDir : gHost->saveDir) / rel;
			std::error_code ec;
			if (dst.has_parent_path())
				fs::create_directories(dst.parent_path(), ec);
			FILE* fp = std::fopen(dst.string().c_str(), mode);
			if (!fp) return 0;
			slot.fp = fp;
			slot.path = dst.string();
			return i;
		}
	}
	return 0;
}

fileHandle_t Gi_FS_FOpenFileWrite(const char* qpath) { return OpenHandleInternal(qpath, "wb"); }
fileHandle_t Gi_FS_FOpenFileAppend(const char* qpath) { return OpenHandleInternal(qpath, "ab"); }
int Gi_FS_FOpenFile(const char* qpath, fileHandle_t* file, fsMode_t mode)
{
	const char* m = (mode == FS_WRITE) ? "wb" : (mode == FS_APPEND || mode == FS_APPEND_SYNC) ? "ab" : "rb";
	const fileHandle_t h = OpenHandleInternal(qpath, m);
	if (file) *file = h;
	if (!h) return -1;
	if (m[0] == 'r')
	{
		if (gHost->openFiles[h].isMem)
			return (int)gHost->openFiles[h].mem.size();
		FILE* fp = gHost->openFiles[h].fp;
		std::fseek(fp, 0, SEEK_END);
		const long len = std::ftell(fp);
		std::fseek(fp, 0, SEEK_SET);
		return (int)len;
	}
	return 0;
}

char** Gi_FS_ListFiles(const char* path, const char* extension, int* numfiles)
{
	if (numfiles) *numfiles = 0;
	if (!gHost || !path || !gHost->env.vfs.listFiles) return nullptr;
	std::string rel;
	if (path[0] && !(path[0] == '.' && path[1] == '\0'))
	{
		rel = CleanRelPath(path);
		if (rel.empty())
			return nullptr;
	}
	std::vector<std::string> hits = gHost->env.vfs.listFiles(rel.c_str(), extension);
	std::sort(hits.begin(), hits.end());
	char** list = static_cast<char**>(std::calloc(hits.size() + 1u, sizeof(char*)));
	for (size_t i = 0; i < hits.size(); ++i)
		list[i] = const_cast<char*>(gHost->strPool.Intern(hits[i]));
	if (numfiles) *numfiles = (int)hits.size();
	return list;
}

char* Gi_FS_PrepFileWrite(const char* filename)
{
	if (!gHost || !filename || !*filename) return const_cast<char*>("");
	const std::string rel = CleanRelPath(filename);
	if (rel.empty())
	{
		gHost->Log(1, std::string("WARNING: Gi_FS_PrepFileWrite rejected invalid path '") + filename + "'\n");
		return const_cast<char*>("");
	}
	const fs::path dst = fs::path(gHost->saveDir.empty() ? gHost->dataDir : gHost->saveDir) / rel;
	std::error_code ec;
	if (dst.has_parent_path())
		fs::create_directories(dst.parent_path(), ec);
	return const_cast<char*>(gHost->strPool.Intern(dst.string()));
}

int Gi_FS_Write(const void* buffer, int len, fileHandle_t f)
{
	if (!gHost || f <= 0 || f >= kMaxOpenFiles || !gHost->openFiles[f].fp || !buffer || len <= 0)
		return 0;
	return (int)std::fwrite(buffer, 1, (size_t)len, gHost->openFiles[f].fp);
}

int Gi_FS_Read(void* buffer, int len, fileHandle_t f)
{
	if (!gHost || f <= 0 || f >= kMaxOpenFiles || !buffer || len <= 0)
		return 0;
	OpenFileSlot& slot = gHost->openFiles[f];
	if (slot.isMem)
	{
		if (slot.memPos >= slot.mem.size())
			return 0;
		const size_t avail = slot.mem.size() - slot.memPos;
		const size_t n = std::min(avail, (size_t)len);
		std::memcpy(buffer, slot.mem.data() + slot.memPos, n);
		slot.memPos += n;
		return (int)n;
	}
	if (!slot.fp)
		return 0;
	return (int)std::fread(buffer, 1, (size_t)len, slot.fp);
}

void Gi_FS_FCloseFile(fileHandle_t f)
{
	if (!gHost || f <= 0 || f >= kMaxOpenFiles)
		return;
	OpenFileSlot& slot = gHost->openFiles[f];
	if (slot.fp)
	{
		std::fclose(slot.fp);
		slot.fp = nullptr;
	}
	slot.mem.clear();
	slot.memPos = 0;
	slot.isMem = false;
	slot.path.clear();
}

int Gi_FS_FTell(fileHandle_t f)
{
	if (!gHost || f <= 0 || f >= kMaxOpenFiles) return 0;
	const OpenFileSlot& slot = gHost->openFiles[f];
	if (slot.isMem) return (int)slot.memPos;
	return slot.fp ? (int)std::ftell(slot.fp) : 0;
}

int Gi_FS_FSeek(fileHandle_t f, long offset, int origin)
{
	if (!gHost || f <= 0 || f >= kMaxOpenFiles) return -1;
	OpenFileSlot& slot = gHost->openFiles[f];
	if (slot.isMem)
	{
		long base = 0;
		if (origin == FS_SEEK_END) base = (long)slot.mem.size();
		else if (origin == FS_SEEK_CUR) base = (long)slot.memPos;
		const long next = base + offset;
		if (next < 0 || next > (long)slot.mem.size())
			return -1;
		slot.memPos = (size_t)next;
		return 0;
	}
	if (!slot.fp) return -1;
	const int whence = (origin == FS_SEEK_END) ? SEEK_END : (origin == FS_SEEK_SET) ? SEEK_SET : SEEK_CUR;
	return std::fseek(slot.fp, offset, whence);
}

void Gi_FS_Flush(fileHandle_t f)
{
	if (gHost && f > 0 && f < kMaxOpenFiles && gHost->openFiles[f].fp)
		std::fflush(gHost->openFiles[f].fp);
}

void Gi_FS_DeleteFile(const char* filename)
{
	if (!gHost || !filename || !*filename || gHost->saveDir.empty()) return;
	const std::string rel = CleanRelPath(filename);
	if (rel.empty())
	{
		gHost->Log(1, std::string("WARNING: Gi_FS_DeleteFile rejected invalid path '") + filename + "'\n");
		return;
	}
	std::error_code ec;
	fs::remove(fs::path(gHost->saveDir) / rel, ec);
}

int Gi_FS_GetFileList(const char* path, const char* ext, char* listbuf, int bufsize)
{
	if (listbuf && bufsize > 0) listbuf[0] = '\0';
	if (!gHost || !path || !listbuf || bufsize <= 0 || !gHost->env.vfs.listFiles)
		return 0;
	std::string rel;
	if (path[0] && !(path[0] == '.' && path[1] == '\0'))
	{
		rel = CleanRelPath(path);
		if (rel.empty())
			return 0;
	}
	std::vector<std::string> hits = gHost->env.vfs.listFiles(rel.c_str(), ext);
	std::sort(hits.begin(), hits.end());
	int offset = 0;
	int count = 0;
	for (const auto& name : hits)
	{
		const int need = (int)name.size() + 1;
		if (offset + need > bufsize)
			break;
		std::memcpy(listbuf + offset, name.data(), name.size());
		listbuf[offset + (int)name.size()] = '\0';
		offset += need;
		++count;
	}
	return count;
}

const char* Gi_GetArchiveFileName(const char* gameName, const char* filename, const char* extension, qboolean /*tempFile*/)
{
	if (!gHost) return "";
	std::string s = "saves/";
	if (gameName && *gameName) { s += gameName; s += "_"; }
	if (filename && *filename) s += filename;
	if (extension && *extension)
	{
		if (extension[0] != '.') s += '.';
		s += extension;
	}
	return gHost->strPool.Intern(s);
}

void Gi_SendConsoleCommand(const char* text)
{
	if (gHost && text && *text)
		gHost->pendingConsoleCmds.push_back(text);
}

void Gi_DebugGraph(float /*value*/, int /*color*/) {}

void Gi_SendServerCommand(int /*clientnum*/, const char* fmt, ...)
{
	if (!gHost || !fmt) return;
	char buf[4096];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (gHost->serverCmdQueue.size() < 256)
		gHost->serverCmdQueue.emplace_back(buf);
	else
		gHost->WarnQueueOverflow("serverCmdQueue", gHost->serverCmdDropCount, 256);
	gHost->Log(3, std::string("SVCMD: ") + buf);
}

int Gi_GetNumFreeReliableServerCommands(int /*clientNum*/) { return 64; }

void Gi_setConfigstring(int index, const char* val)
{
	if (!gHost || index < 0 || index >= (int)gHost->configstrings.size())
		return;
	gHost->configstrings[(size_t)index] = val ? val : "";
}

char* Gi_getConfigstring(int index)
{
	if (!gHost || index < 0 || index >= (int)gHost->configstrings.size())
		return const_cast<char*>("");
	return const_cast<char*>(gHost->configstrings[(size_t)index].c_str());
}

void Gi_setUserinfo(int /*index*/, const char* val)
{
	if (gHost) gHost->clientUserinfo = val ? val : "";
}

void Gi_getUserinfo(int /*index*/, char* buffer, int bufferSize)
{
	if (!buffer || bufferSize <= 0) return;
	std::snprintf(buffer, (size_t)bufferSize, "%s", gHost ? gHost->clientUserinfo.c_str() : "");
}

void Gi_SetBrushModel(gentity_t* ent, const char* name)
{
	if (!gHost || !ent || !name || name[0] != '*')
		return;
	const int idx = std::atoi(name + 1);
	float mn[3], mx[3];
	if (gHost->world.SubModelBounds(idx, mn, mx))
	{
		ent->s.modelindex = idx;
		ent->bmodel = qtrue;
		for (int a = 0; a < 3; ++a)
		{
			ent->mins[a] = mn[a];
			ent->maxs[a] = mx[a];
		}
		ent->contents = gHost->world.SubModelContents(idx);
	}
}

void CopyHitToEf2Trace(const TraceHit& hit, const float start[3], const float end[3], trace_t* out)
{
	std::memset(out, 0, sizeof(*out));
	out->allsolid = hit.allsolid ? qtrue : qfalse;
	out->startsolid = hit.startsolid ? qtrue : qfalse;
	out->fraction = hit.fraction;
	for (int a = 0; a < 3; ++a)
	{
		out->endpos[a] = start[a] + hit.fraction * (end[a] - start[a]);
		out->plane.normal[a] = hit.planeNormal[a];
	}
	out->plane.dist = hit.planeDist;
	out->plane.type = hit.planeType;
	out->plane.signbits = hit.planeSignbits;
	out->surfaceFlags = hit.surfaceFlags;
	out->contents = hit.contents;
	out->entityNum = hit.entityNum;
	out->ent = (gHost && hit.entityNum >= 0 && hit.entityNum < gHost->numGEnts) ? gHost->EntByNum(hit.entityNum) : nullptr;
}

void TraceInternal(trace_t* result,
				   const vec3_t start,
				   const vec3_t mins,
				   const vec3_t maxs,
				   const vec3_t end,
				   int passEntityNum,
				   int contentmask,
				   bool /*fullTrace*/)
{
	if (!result) return;
	static const float kZero[3] = { 0.0f, 0.0f, 0.0f };
	const float* mn = mins ? mins : kZero;
	const float* mx = maxs ? maxs : kZero;

	TraceHit hit;
	if (!gHost)
	{
		CopyHitToEf2Trace(hit, start, end, result);
		return;
	}
	++gHost->traceCount;

	// 1. World model 0
	gHost->world.TraceSubModel(start, mn, mx, end, 0, contentmask, nullptr, nullptr, hit);

	// 2. Linked entities
	float traceMin[3], traceMax[3];
	for (int a = 0; a < 3; ++a)
	{
		traceMin[a] = std::min(start[a], end[a]) + mn[a] - 1.0f;
		traceMax[a] = std::max(start[a], end[a]) + mx[a] + 1.0f;
	}

	const int passOwner = (passEntityNum >= 0 && passEntityNum < gHost->numGEnts && gHost->EntByNum(passEntityNum))
							  ? gHost->EntByNum(passEntityNum)->ownerNum
							  : ENTITYNUM_NONE;

	gHost->SpatialQueryBox(traceMin, traceMax, [&](int i) -> bool {
		if (i == passEntityNum)
			return true;
		gentity_t* ent = gHost->EntByNum(i);
		if (!ent || !ent->inuse)
			return true;
		if (passEntityNum != ENTITYNUM_NONE)
		{
			if (ent->ownerNum == passEntityNum)
				return true;
			if (passOwner != ENTITYNUM_NONE && (i == passOwner || ent->ownerNum == passOwner))
				return true;
		}
		// Always honor contentmask even on fullTrace so SOLID_TRIGGER volumes never
		// block MASK_SHOT / CombatSubsystem::_traceHitTarget sightlines (AI-01).
		if ((ent->contents & contentmask) == 0)
			return true;
		if (ent->absmin[0] > traceMax[0] || ent->absmax[0] < traceMin[0] || ent->absmin[1] > traceMax[1] ||
			ent->absmax[1] < traceMin[1] || ent->absmin[2] > traceMax[2] || ent->absmax[2] < traceMin[2])
			return true;

		if (ent->bmodel && ent->s.modelindex > 0)
		{
			const int prevEnt = hit.entityNum;
			const float prevFrac = hit.fraction;
			hit.entityNum = i;
			gHost->world.TraceSubModel(start, mn, mx, end, ent->s.modelindex, contentmask, ent->currentOrigin,
									   ent->currentAngles, hit);
			if (hit.fraction == prevFrac && !hit.allsolid && !hit.startsolid)
				hit.entityNum = prevEnt;
		}
		else if (ent->solid == SOLID_BBOX)
		{
			WorldCollision::TraceBox(start, mn, mx, end, ent->mins, ent->maxs, ent->currentOrigin, nullptr,
									 ent->contents ? ent->contents : CONTENTS_BODY, i, hit);
		}
		return !hit.allsolid;
	});

	CopyHitToEf2Trace(hit, start, end, result);
}

void Gi_trace(trace_t* result, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end,
			  int passEntityNum, int contentmask, qboolean /*cylinder*/)
{
	TraceInternal(result, start, mins, maxs, end, passEntityNum, contentmask, false);
}

void Gi_fulltrace(trace_t* result, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end,
				  int passEntityNum, int contentmask, qboolean /*cylinder*/)
{
	TraceInternal(result, start, mins, maxs, end, passEntityNum, contentmask, true);
}

int Gi_pointcontents(const vec3_t point, int passEntityNum)
{
	if (!gHost || !point) return 0;
	int mask = gHost->world.PointContents(point, 0);
	const float qMin[3] = { point[0], point[1], point[2] };
	const float qMax[3] = { point[0], point[1], point[2] };
	gHost->SpatialQueryBox(qMin, qMax, [&](int i) -> bool {
		if (i == passEntityNum)
			return true;
		gentity_t* ent = gHost->EntByNum(i);
		if (!ent || !ent->inuse)
			return true;
		if (point[0] < ent->absmin[0] || point[0] > ent->absmax[0] || point[1] < ent->absmin[1] ||
			point[1] > ent->absmax[1] || point[2] < ent->absmin[2] || point[2] > ent->absmax[2])
			return true;
		if (ent->bmodel && ent->s.modelindex > 0)
			mask |= gHost->world.PointContents(point, ent->s.modelindex, ent->currentOrigin, ent->currentAngles);
		else if (ent->contents)
			mask |= ent->contents;
		return true;
	});
	return mask;
}

int Gi_pointbrushnum(const vec3_t point, int /*passEntityNum*/)
{
	return (gHost && point) ? gHost->world.PointBrushNum(point) : -1;
}

qboolean Gi_inPVS(const vec3_t p1, const vec3_t p2)
{
	return (gHost && p1 && p2 && gHost->world.InPVS(p1, p2, false)) ? qtrue : qfalse;
}

qboolean Gi_inPVSIgnorePortals(const vec3_t p1, const vec3_t p2)
{
	return (gHost && p1 && p2 && gHost->world.InPVS(p1, p2, true)) ? qtrue : qfalse;
}

void Gi_AdjustAreaPortalState(gentity_t* ent, qboolean open)
{
	if (!gHost || !ent) return;
	const int n = ent->s.number;
	if (n < 0 || n >= (int)gHost->entArea1.size()) return;
	if (gHost->entArea1[(size_t)n] >= 0 && gHost->entArea2[(size_t)n] >= 0)
		gHost->world.AdjustAreaPortalState(gHost->entArea1[(size_t)n], gHost->entArea2[(size_t)n], open != qfalse);
}

qboolean Gi_AreasConnected(int area1, int area2)
{
	return (gHost && gHost->world.AreasConnected(area1, area2)) ? qtrue : qfalse;
}

int Gi_GetLightingGroup(const char* group_name)
{
	if (!gHost || !group_name || !*group_name)
		return -1;
	const std::string key = ToLower(group_name);
	auto it = gHost->lightingGroupMap.find(key);
	if (it != gHost->lightingGroupMap.end())
		return it->second;
	if ((int)gHost->lightingGroupMap.size() >= MAX_LIGHTING_GROUPS)
		return -1;
	const int id = (int)gHost->lightingGroupMap.size();
	gHost->lightingGroupMap.emplace(key, id);
	return id;
}

void Gi_SetDynamicLight(int dynamic_light, float intensity)
{
	if (!gHost || dynamic_light < 0 || dynamic_light >= MAX_LIGHTING_GROUPS)
		return;
	gHost->dynamicLights[(size_t)dynamic_light] = intensity;
}

void Gi_SetDynamicLightDefault(int dynamic_light, float intensity)
{
	if (!gHost || dynamic_light < 0 || dynamic_light >= MAX_LIGHTING_GROUPS)
		return;
	gHost->dynamicLightDefaults[(size_t)dynamic_light] = intensity;
}

void Gi_SetWindDirection(vec3_t direction)
{
	if (!gHost || !direction)
		return;
	gHost->windDirection[0] = direction[0];
	gHost->windDirection[1] = direction[1];
	gHost->windDirection[2] = direction[2];
}

void Gi_SetWindIntensity(float wind_intensity)
{
	if (gHost)
		gHost->windIntensity = wind_intensity;
}

void Gi_SetWeatherInfo(weather_t type, int intensity)
{
	if (!gHost)
		return;
	gHost->weatherType = (int)type;
	gHost->weatherIntensity = intensity;
}
void Gi_SetTimeScale(float time_scale)
{
	if (!gHost) return;
	gHost->pendingTimeScale = std::clamp(time_scale, 0.05f, 4.0f);
	gHost->hasPendingTimeScale = true;
}

void Gi_linkentity(gentity_t* ent)
{
	if (!gHost || !ent) return;
	const int n = ent->s.number;
	if (n < 0 || n >= gHost->numGEnts) return;
	if ((size_t)n >= gHost->linkedFlags.size())
	{
		gHost->linkedFlags.resize((size_t)gHost->numGEnts, 0);
		gHost->entArea1.resize((size_t)gHost->numGEnts, -1);
		gHost->entArea2.resize((size_t)gHost->numGEnts, -1);
	}

	const float* org = (ent->svflags & SVF_USE_CURRENT_ORIGIN) ? ent->currentOrigin : ent->s.origin;
	const bool rotated = (std::fabs(ent->currentAngles[0]) > 1e-4f ||
						  std::fabs(ent->currentAngles[1]) > 1e-4f ||
						  std::fabs(ent->currentAngles[2]) > 1e-4f);
	float maxR = 0.0f;
	if (rotated)
	{
		for (int a = 0; a < 3; ++a)
		{
			const float m = std::max(std::fabs(ent->mins[a]), std::fabs(ent->maxs[a]));
			maxR += m * m;
		}
		maxR = std::sqrt(maxR);
	}
	for (int a = 0; a < 3; ++a)
	{
		ent->currentOrigin[a] = org[a];
		if (rotated)
		{
			ent->absmin[a] = org[a] - maxR - 1.0f;
			ent->absmax[a] = org[a] + maxR + 1.0f;
		}
		else
		{
			ent->absmin[a] = org[a] + ent->mins[a] - 1.0f;
			ent->absmax[a] = org[a] + ent->maxs[a] + 1.0f;
		}
		ent->centroid[a] = 0.5f * (ent->absmin[a] + ent->absmax[a]);
	}
	const float dx = ent->absmax[0] - ent->centroid[0];
	const float dy = ent->absmax[1] - ent->centroid[1];
	const float dz = ent->absmax[2] - ent->centroid[2];
	ent->radius = std::sqrt(dx * dx + dy * dy + dz * dz);

	int a1 = -1, a2 = -1;
	gHost->world.BoxAreas(ent->absmin, ent->absmax, a1, a2);
	ent->areanum = (a1 >= 0) ? a1 : 0;
	gHost->entArea1[(size_t)n] = a1;
	gHost->entArea2[(size_t)n] = a2;
	gHost->linkedFlags[(size_t)n] = 1;
	gHost->SpatialUpdate(n, ent->absmin, ent->absmax);
	ent->linked = qtrue;
	++ent->linkcount;
}

void Gi_unlinkentity(gentity_t* ent)
{
	if (!gHost || !ent) return;
	const int n = ent->s.number;
	if (n >= 0 && n < (int)gHost->linkedFlags.size())
		gHost->linkedFlags[(size_t)n] = 0;
	gHost->SpatialUnlink(n);
	ent->linked = qfalse;
}

int Gi_AreaEntities(const vec3_t mins, const vec3_t maxs, int* list, int maxcount, qboolean /*fullTrace*/)
{
	if (!gHost || !mins || !maxs || !list || maxcount <= 0) return 0;
	int count = 0;
	gHost->SpatialQueryBox(mins, maxs, [&](int i) -> bool {
		gentity_t* ent = gHost->EntByNum(i);
		if (!ent || !ent->inuse)
			return true;
		if (ent->absmin[0] > maxs[0] || ent->absmax[0] < mins[0] || ent->absmin[1] > maxs[1] ||
			ent->absmax[1] < mins[1] || ent->absmin[2] > maxs[2] || ent->absmax[2] < mins[2])
			return true;
		list[count++] = i;
		return count < maxcount;
	});
	return count;
}

void Gi_ClipToEntity(trace_t* trace, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end,
					 int entityNum, int contentmask)
{
	if (!trace) return;
	static const float kZero[3] = { 0.0f, 0.0f, 0.0f };
	const float* mn = mins ? mins : kZero;
	const float* mx = maxs ? maxs : kZero;
	TraceHit hit;
	if (gHost)
	{
		gentity_t* ent = gHost->EntByNum(entityNum);
		if (ent && ent->inuse)
		{
			if (ent->bmodel && ent->s.modelindex > 0)
			{
				hit.entityNum = entityNum;
				gHost->world.TraceSubModel(start, mn, mx, end, ent->s.modelindex, contentmask, ent->currentOrigin,
										   ent->currentAngles, hit);
			}
			else
			{
				WorldCollision::TraceBox(start, mn, mx, end, ent->mins, ent->maxs, ent->currentOrigin, nullptr,
										 ent->contents ? ent->contents : CONTENTS_BODY, entityNum, hit);
			}
		}
	}
	CopyHitToEf2Trace(hit, start, end, trace);
}

int Gi_objectivenameindex(const char* name) { return gHost ? gHost->FindOrAddIndex(4, CS_OBJECTIVE_NAME, MAX_OBJECTIVE_NAMES, name) : 0; }
int Gi_archetypeindex(const char* name) { return gHost ? gHost->FindOrAddIndex(5, CS_ARCHETYPE, MAX_ARCHETYPES, name) : 0; }
int Gi_imageindex(const char* name) { return gHost ? gHost->FindOrAddIndex(2, CS_IMAGES, MAX_IMAGES, name) : 0; }
int Gi_failedcondition(const char* name)
{
	// CS_FAILEDREASON is a single configstring slot, not a 1-based indexed table.
	if (!gHost || !name || !*name)
		return 0;
	if (CS_FAILEDREASON < (int)gHost->configstrings.size())
		gHost->configstrings[CS_FAILEDREASON] = name;
	return 1;
}
int Gi_itemindex(const char* name) { return gHost ? gHost->FindOrAddIndex(3, CS_ITEMS, MAX_ITEMS, name) : 0; }
int Gi_soundindex(const char* name) { return gHost ? gHost->FindOrAddIndex(1, CS_SOUNDS, MAX_SOUNDS, name) : 0; }

int Gi_modelindex(const char* name)
{
	if (!gHost || !name || !*name) return 0;
	if (name[0] == '*')
		return std::atoi(name + 1);
	std::string err;
	const int idx = gHost->models.RegisterModel(name, &err);
	if (idx > 0 && idx < MAX_MODELS && (size_t)(CS_MODELS + idx) < gHost->configstrings.size())
		gHost->configstrings[(size_t)(CS_MODELS + idx)] = name;
	return idx;
}

void Gi_SetLightStyle(int i, const char* data)
{
	if (gHost && i >= 0 && i < MAX_LIGHTSTYLES && CS_LIGHTSTYLES + i < (int)gHost->configstrings.size())
		gHost->configstrings[(size_t)(CS_LIGHTSTYLES + i)] = data ? data : "";
}

const char* Gi_GameDir(void)
{
	if (!gHost)
		return "";
	std::string val;
	if (!gHost->env.cvar.get || !gHost->env.cvar.get("com_game", val) || val.empty())
		val = fs::path(gHost->dataDir).filename().string();
	gHost->gameDirCache = val;
	return gHost->gameDirCache.c_str();
}

// --- Model / TIKI / Anim / Frame / Surface / Morph / Tag / Alias callbacks ---

qboolean Gi_IsModel(int index) { return (gHost && gHost->models.IsModel(index)) ? qtrue : qfalse; }

void Gi_setmodel(gentity_t* ent, const char* name)
{
	if (!gHost || !ent) return;
	if (!name || !*name)
	{
		ent->s.modelindex = 0;
		ent->bmodel = qfalse;
		return;
	}
	if (name[0] == '*')
	{
		Gi_SetBrushModel(ent, name);
		return;
	}
	ent->bmodel = qfalse;
	ent->s.modelindex = Gi_modelindex(name);
	if (const auto* m = gHost->models.GetModel(ent->s.modelindex))
	{
		float mn[3], mx[3];
		m->CalculateBounds(ent->s.scale > 0.0f ? ent->s.scale : 1.0f, mn, mx);
		for (int a = 0; a < 3; ++a)
		{
			ent->mins[a] = mn[a];
			ent->maxs[a] = mx[a];
		}
	}
}

void Gi_setviewmodel(gentity_t* ent, const char* name)
{
	if (!gHost || !ent) return;
	ent->s.viewmodelindex = (name && *name) ? Gi_modelindex(name) : 0;
}

int Gi_NumAnims(int mi)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->NumAnims() : 0;
}
int Gi_NumSkins(int mi) { return (gHost && gHost->models.IsModel(mi)) ? 1 : 0; }
int Gi_NumSurfaces(int mi)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->NumSurfaces() : 0;
}
int Gi_NumTags(int mi)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->NumTags() : 0;
}
int Gi_NumMorphs(int mi)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->NumMorphs() : 0;
}

qboolean FillTikiCmds(const std::vector<const dfo_model::Command*>& src, tiki_cmd_t* out)
{
	if (!out) return qfalse;
	out->num_cmds = 0;
	for (const dfo_model::Command* c : src)
	{
		if (out->num_cmds >= TIKI_CMD_MAX_CMDS)
			break;
		if (!c || c->args.empty())
			continue;
		tiki_singlecmd_t& dst = out->cmds[out->num_cmds++];
		dst.num_args = std::min<int>((int)c->args.size(), TIKI_CMD_MAX_ARGS);
		for (int a = 0; a < dst.num_args; ++a)
			dst.args[a] = const_cast<char*>(c->args[(size_t)a].c_str());
	}
	return out->num_cmds > 0 ? qtrue : qfalse;
}

qboolean Gi_InitCommands(int mi, tiki_cmd_t* tiki_cmd)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	if (!m) return qfalse;
	std::vector<const dfo_model::Command*> cmds;
	m->CollectInitCommands(false, cmds);
	return FillTikiCmds(cmds, tiki_cmd);
}

void Gi_CalculateBounds(int mi, float scale, vec3_t mins, vec3_t maxs)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	if (!m)
	{
		mins[0] = mins[1] = mins[2] = -16.0f;
		maxs[0] = maxs[1] = maxs[2] = 16.0f;
		return;
	}
	m->CalculateBounds(scale, mins, maxs);
}

void Gi_TIKI_CacheAnim(const char* path)
{
	if (gHost && path && *path)
		gHost->models.CacheAnim(path);
}

const char* Gi_Anim_NameForNum(int mi, int animnum)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->AnimNameForNum(animnum) : nullptr;
}
int Gi_Anim_NumForName(int mi, const char* name)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	const int r = (m && name) ? m->AnimNumForName(name) : -1;
	if (r < 0 && m && name && *name && hz_diag::Enabled())
		hz_diag::RecordAnimMiss(m->name, name);
	return r;
}
int Gi_Anim_Random(int mi, const char* name)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	const int r = (m && name) ? m->AnimRandom(name) : -1;
	if (r < 0 && m && name && *name && hz_diag::Enabled())
		hz_diag::RecordAnimMiss(m->name, name);
	return r;
}
int Gi_Anim_NumFrames(int mi, int animnum)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->AnimNumFrames(animnum) : 0;
}
float Gi_Anim_Time(int mi, int animnum)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->AnimTime(animnum) : 0.0f;
}
void Gi_Anim_Delta(int mi, int animnum, vec3_t delta)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	if (m) m->AnimDelta(animnum, delta);
	else delta[0] = delta[1] = delta[2] = 0.0f;
}
void Gi_Anim_AbsoluteDelta(int mi, int animnum, vec3_t delta)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	if (m) m->AnimAbsoluteDelta(animnum, delta);
	else delta[0] = delta[1] = delta[2] = 0.0f;
}
int Gi_Anim_Flags(int mi, int animnum)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? (int)m->AnimFlags(animnum) : 0;
}
qboolean Gi_Anim_HasCommands(int mi, int animnum)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return (m && m->AnimHasCommands(animnum, false)) ? qtrue : qfalse;
}

qboolean Gi_Frame_Commands(int mi, int animnum, int framenum, tiki_cmd_t* tiki_cmd)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	if (!m) return qfalse;
	std::vector<const dfo_model::Command*> cmds;
	m->CollectFrameCommands(animnum, framenum, false, cmds);
	return FillTikiCmds(cmds, tiki_cmd);
}
void Gi_Frame_Delta(int mi, int animnum, int framenum, vec3_t delta)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	if (m) m->FrameDelta(animnum, framenum, delta);
	else delta[0] = delta[1] = delta[2] = 0.0f;
}
float Gi_Frame_Time(int mi, int animnum, int framenum)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->FrameTime(animnum, framenum) : 0.05f;
}
void Gi_Frame_Bounds(int mi, int animnum, int framenum, float scale, vec3_t mins, vec3_t maxs)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	if (m) m->FrameBounds(animnum, framenum, scale, mins, maxs);
	else { mins[0] = mins[1] = mins[2] = -16.0f; maxs[0] = maxs[1] = maxs[2] = 16.0f; }
}

int Gi_Surface_NameToNum(int mi, const char* name)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return (m && name) ? m->SurfaceNameToNum(name) : -1;
}
const char* Gi_Surface_NumToName(int mi, int num)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->SurfaceNumToName(num) : nullptr;
}
int Gi_Surface_Flags(int mi, int num)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? (int)m->SurfaceFlags(num) : 0;
}
int Gi_Surface_NumSkins(int mi, int num)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->SurfaceNumSkins(num) : 0;
}

int Gi_Morph_NumForName(int mi, const char* name)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return (m && name) ? m->MorphNumForName(name) : -1;
}
const char* Gi_Morph_NameForNum(int mi, int num)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->MorphNameForNum(num) : nullptr;
}

dtikimorphtarget_t* Gi_GetExpression(int mi, const char* expression_name, int* number_of_morph_targets)
{
	if (number_of_morph_targets) *number_of_morph_targets = 0;
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	if (!m || !expression_name) return nullptr;
	const auto* ex = m->FindExpression(expression_name);
	if (!ex || ex->targets.empty()) return nullptr;
	const std::string key = std::to_string(mi) + "|" + ToLower(expression_name);
	auto& vec = gHost->exprCache[key];
	if (vec.empty())
	{
		vec.resize(ex->targets.size());
		for (size_t i = 0; i < ex->targets.size(); ++i)
		{
			vec[i].morph_index = ex->targets[i].morphIndex;
			vec[i].percent = ex->targets[i].weight;
		}
	}
	if (number_of_morph_targets) *number_of_morph_targets = (int)vec.size();
	return vec.data();
}

int Gi_Tag_NumForName(int mi, const char* name)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	const int r = (m && name) ? m->TagNumForName(name) : -1;
	if (r < 0 && m && name && *name && hz_diag::Enabled())
		hz_diag::RecordTagMiss(m->name, name);
	return r;
}
const char* Gi_Tag_NameForNum(int mi, int num)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->TagNameForNum(num) : nullptr;
}

orientation_t ConvertTagOrn(const dfo_model::TagOrientation& o)
{
	orientation_t r{};
	std::memcpy(r.origin, o.origin, sizeof(r.origin));
	std::memcpy(r.axis, o.axis, sizeof(r.axis));
	return r;
}

orientation_t Gi_Tag_OrientationEx(int mi, int anim, int frame, int num, float scale, int* bone_tag, vec4_t* bone_quat,
								   int crossblend_anim, int crossblend_frame, float crossblend_lerp,
								   qboolean uselegs, qboolean usetorso, int torso_anim, int torso_frame,
								   int torso_crossblend_anim, int torso_crossblend_frame, float torso_crossblend_lerp)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	if (!m)
		return ConvertTagOrn(dfo_model::TagOrientation{});
	dfo_model::BoneOverride overs[NUM_BONE_CONTROLLERS];
	int nOver = 0;
	if (bone_tag && bone_quat)
	{
		for (int i = 0; i < NUM_BONE_CONTROLLERS; ++i)
		{
			if (bone_tag[i] >= 0)
			{
				overs[nOver].boneIndex = bone_tag[i];
				std::memcpy(overs[nOver].quat, bone_quat[i], sizeof(overs[nOver].quat));
				++nOver;
			}
		}
	}
	return ConvertTagOrn(m->EvaluateTagOrientation(anim, frame, num, scale, nOver ? overs : nullptr, nOver,
												   crossblend_anim, crossblend_frame, crossblend_lerp,
												   uselegs != qfalse, usetorso != qfalse, torso_anim, torso_frame,
												   torso_crossblend_anim, torso_crossblend_frame,
												   torso_crossblend_lerp));
}

orientation_t Gi_Tag_Orientation(int mi, int anim, int frame, int num, float scale, int* bone_tag, vec4_t* bone_quat)
{
	return Gi_Tag_OrientationEx(mi, anim, frame, num, scale, bone_tag, bone_quat, -1, 0, 0.0f, qtrue, qfalse, -1, 0,
								-1, 0, 0.0f);
}

int Gi_Bone_GetParentNum(int mi, int bonenum)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return m ? m->BoneGetParentNum(bonenum) : -1;
}

qboolean Gi_Alias_Add(int mi, const char* alias, const char* name, const char* params)
{
	auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return (m && alias && name && m->aliases.Add(alias, name, params ? params : "")) ? qtrue : qfalse;
}
const char* Gi_Alias_FindRandom(int mi, const char* alias)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return (m && alias) ? m->aliases.FindRandom(alias) : nullptr;
}
const char* Gi_Alias_Find(int mi, const char* alias)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return (m && alias) ? m->aliases.Find(alias) : nullptr;
}
void Gi_Alias_Dump(int /*mi*/) {}
void Gi_Alias_Clear(int mi)
{
	if (auto* m = gHost ? gHost->models.GetModel(mi) : nullptr) m->aliases.Clear();
}
const char* Gi_Alias_FindDialog(int mi, const char* alias, int random, int entity_number)
{
	auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return (m && alias) ? m->aliases.FindDialog(alias, random != 0, entity_number, gHost->levelTimeMs) : nullptr;
}
const char* Gi_Alias_FindSpecificAnim(int mi, const char* name)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return (m && name) ? m->aliases.FindSpecificAnim(name) : nullptr;
}
qboolean Gi_Alias_CheckLoopAnim(int mi, const char* name)
{
	const auto* m = gHost ? gHost->models.GetModel(mi) : nullptr;
	return (m && name && m->aliases.CheckLoopAnim(name)) ? qtrue : qfalse;
}
void* Gi_Alias_GetList(int mi)
{
	if (!gHost) return nullptr;
	const auto* m = gHost->models.GetModel(mi);
	if (!m || m->aliases.Entries().empty())
		return nullptr;

	// Populate transient Ritual AliasList_t mirror for ArchiveAliases() during save.
	gHost->aliasMirrorList = AliasList_t{};
	gHost->aliasMirrorNodes.clear();
	gHost->aliasMirrorActors.clear();
	std::snprintf(gHost->aliasMirrorList.name, sizeof(gHost->aliasMirrorList.name), "%s", m->name.c_str());

	AliasListNode_t** tail = &gHost->aliasMirrorList.data_list;
	for (const auto& e : m->aliases.Entries())
	{
		gHost->aliasMirrorNodes.emplace_back();
		AliasListNode_t& n = gHost->aliasMirrorNodes.back();
		std::memset(&n, 0, sizeof(n));
		std::snprintf(n.alias_name, sizeof(n.alias_name), "%s", e.alias.c_str());
		std::snprintf(n.real_name, sizeof(n.real_name), "%s", e.realName.c_str());
		std::snprintf(n.anim_name, sizeof(n.anim_name), "%s", e.animName.c_str());
		n.weight = e.weight;
		n.loop_anim = e.loopAnim ? qtrue : qfalse;
		n.global_flag = e.globalFlag ? 1 : 0;
		n.stop_flag = e.stopFlag ? 1 : 0;
		n.timeout = e.timeoutSec;
		n.maximum_use = e.maxUse;
		n.number_of_times_played = e.timesPlayed;
		n.been_played_this_loop = e.playedThisLoop ? 1 : 0;
		n.last_time_played = e.lastTimePlayedMs;

		AliasActorNode_t** actorTail = &n.actor_list;
		for (const auto& a : e.actors)
		{
			gHost->aliasMirrorActors.emplace_back();
			AliasActorNode_t& an = gHost->aliasMirrorActors.back();
			std::memset(&an, 0, sizeof(an));
			an.actor_number = a.actorNumber;
			an.number_of_times_played = a.timesPlayed;
			an.been_played_this_loop = a.playedThisLoop ? 1 : 0;
			an.last_time_played = a.lastTimePlayedMs;
			*actorTail = &an;
			actorTail = &an.next;
		}
		*tail = &n;
		tail = &n.next;
		++gHost->aliasMirrorList.num_in_list;
	}
	return &gHost->aliasMirrorList;
}
void Gi_Alias_UpdateDialog(int mi, const char* alias, int times, byte played, int lastMs)
{
	if (auto* m = gHost ? gHost->models.GetModel(mi) : nullptr; m && alias)
		m->aliases.UpdateDialog(alias, times, played != 0, lastMs);
}
void Gi_Alias_AddActorDialog(int mi, const char* alias, int actorNum, int times, byte played, int lastMs)
{
	if (auto* m = gHost ? gHost->models.GetModel(mi) : nullptr; m && alias)
		m->aliases.AddActorDialog(alias, actorNum, times, played != 0, lastMs);
}

const char* Gi_NameForNum(int mi) { return gHost ? gHost->models.NameForNum(mi) : nullptr; }

qboolean Gi_GlobalAlias_Add(const char* alias, const char* name, const char* params)
{
	return (gHost && alias && name && gHost->models.GlobalAliases().Add(alias, name, params ? params : "")) ? qtrue
																											: qfalse;
}
const char* Gi_GlobalAlias_FindRandom(const char* alias)
{
	return (gHost && alias) ? gHost->models.GlobalAliases().FindRandom(alias) : nullptr;
}
const char* Gi_GlobalAlias_Find(const char* alias)
{
	return (gHost && alias) ? gHost->models.GlobalAliases().Find(alias) : nullptr;
}
void Gi_GlobalAlias_Dump(void) {}
void Gi_GlobalAlias_Clear(void)
{
	if (gHost) gHost->models.GlobalAliases().Clear();
}

qboolean Gi_isClientActive(const gentity_t* ent)
{
	return (gHost && gHost->clientConnected && ent && ent->s.number == 0) ? qtrue : qfalse;
}

void Gi_centerprintf(const gentity_t* /*ent*/, CenterPrintImportance /*imp*/, const char* fmt, ...)
{
	if (!gHost || !fmt) return;
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	gHost->Log(2, std::string("CENTERPRINT: ") + buf);
}

void Gi_locationprintf(const gentity_t* /*ent*/, int /*x*/, int /*y*/, const char* fmt, ...)
{
	if (!gHost || !fmt) return;
	char buf[1024];
	va_list ap;
	va_start(ap, fmt);
	std::vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	gHost->Log(3, std::string("LOCPRINT: ") + buf);
}

void Gi_Sound(vec3_t* org, int entnum, int channel, const char* sound_name, float volume,
			  float attenuation, float /*pitch_modifier*/, qboolean /*onlySendToSameEntity*/)
{
	if (!gHost) return;
	++gHost->soundCalls;
	if (sound_name && *sound_name)
	{
		if (gHost->soundQueue.size() >= 256)
		{
			gHost->WarnQueueOverflow("soundQueue", gHost->soundDropCount, 256);
			return;
		}
		SoundEvent ev;
		std::string sp = sound_name;
		if (ToLower(sp).rfind("localization/", 0) == 0)
		{
			char locBuf[512] = {};
			Gi_LocalizeFilePath(sound_name, locBuf);
			if (locBuf[0]) sp = locBuf;
		}
		ev.soundPath = std::move(sp);
		if (org)
		{
			ev.hasOrigin = true;
			ev.origin[0] = (*org)[0];
			ev.origin[1] = (*org)[1];
			ev.origin[2] = (*org)[2];
		}
		else if (const gentity_t* ent = gHost->EntByNum(entnum))
		{
			ev.hasOrigin = true;
			ev.origin[0] = ent->currentOrigin[0];
			ev.origin[1] = ent->currentOrigin[1];
			ev.origin[2] = ent->currentOrigin[2];
		}
		ev.entityNum = entnum;
		ev.channel = channel;
		ev.volume = (volume > 0.0f) ? volume : 1.0f;
		ev.minDist = attenuation;
		gHost->soundQueue.push_back(std::move(ev));
	}
}
void Gi_StopSound(int entnum, int channel)
{
	if (!gHost) return;
	if (gHost->soundQueue.size() >= 256)
	{
		// Evict oldest non-stop event so stop commands are never silently lost.
		auto it = std::find_if(gHost->soundQueue.begin(), gHost->soundQueue.end(),
			[](const SoundEvent& e) { return !e.stop; });
		if (it != gHost->soundQueue.end())
			gHost->soundQueue.erase(it);
		gHost->WarnQueueOverflow("soundQueue", gHost->soundDropCount, 256);
	}
	SoundEvent ev;
	ev.stop = true;
	ev.entityNum = entnum;
	ev.channel = channel;
	gHost->soundQueue.push_back(std::move(ev));
}

void Gi_RecordHitMark(int entnum, const vec3_t hitPos, const vec3_t hitDir, float damage, int meansOfDeath)
{
	if (!gHost || entnum < 0 || !hitPos)
		return;
	if (gHost->hitMarkQueue.size() >= 64)
	{
		gHost->WarnQueueOverflow("hitMarkQueue", gHost->hitMarkDropCount, 64);
		return;
	}
	HitMarkEvent ev;
	ev.entityNum = entnum;
	ev.hitPos[0] = hitPos[0];
	ev.hitPos[1] = hitPos[1];
	ev.hitPos[2] = hitPos[2];
	if (hitDir)
	{
		ev.hitDir[0] = hitDir[0];
		ev.hitDir[1] = hitDir[1];
		ev.hitDir[2] = hitDir[2];
	}
	ev.damage = damage;
	ev.meansOfDeath = meansOfDeath;
	gHost->hitMarkQueue.push_back(ev);
}

float MeasureAudioDurationBytes(const std::vector<uint8_t>& bytes)
{
	const size_t n = bytes.size();
	if (n < 12)
		return 0.0f;

	auto rdU16 = [&](size_t o) -> uint16_t {
		return (uint16_t)bytes[o] | ((uint16_t)bytes[o + 1] << 8);
	};
	auto rdU32 = [&](size_t o) -> uint32_t {
		return (uint32_t)bytes[o] | ((uint32_t)bytes[o + 1] << 8) |
			   ((uint32_t)bytes[o + 2] << 16) | ((uint32_t)bytes[o + 3] << 24);
	};

	// RIFF/WAVE header scan.
	if (std::memcmp(bytes.data(), "RIFF", 4) == 0 && std::memcmp(bytes.data() + 8, "WAVE", 4) == 0)
	{
		uint32_t byteRate = 0, dataSize = 0;
		size_t pos = 12;
		while (pos + 8 <= n)
		{
			const uint32_t chunkSz = rdU32(pos + 4);
			const size_t body = pos + 8;
			if (body + chunkSz > n)
				break;
			if (std::memcmp(bytes.data() + pos, "fmt ", 4) == 0 && chunkSz >= 16)
			{
				const uint16_t ch = rdU16(body + 2);
				const uint32_t sr = rdU32(body + 4);
				byteRate = rdU32(body + 8);
				const uint16_t bps = rdU16(body + 14);
				if (byteRate == 0 && ch > 0 && sr > 0 && bps > 0)
					byteRate = sr * ch * (bps / 8u);
			}
			else if (std::memcmp(bytes.data() + pos, "data", 4) == 0)
			{
				dataSize = chunkSz;
			}
			pos = body + chunkSz + (chunkSz & 1u);
		}
		if (byteRate > 0 && dataSize > 0)
			return (float)dataSize / (float)byteRate;
		return 0.0f;
	}

	// MP3 frame header scan (supports CBR and VBR without decoding PCM).
	size_t pos = 0;
	if (n >= 10 && std::memcmp(bytes.data(), "ID3", 3) == 0)
	{
		const size_t tagSz = ((size_t)(bytes[6] & 0x7Fu) << 21) | ((size_t)(bytes[7] & 0x7Fu) << 14) |
							 ((size_t)(bytes[8] & 0x7Fu) << 7) | (size_t)(bytes[9] & 0x7Fu);
		pos = std::min(n, 10u + tagSz);
	}
	static constexpr int kBitrateM1L3[16] = { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 };
	static constexpr int kBitrateM2L3[16] = { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 };
	static constexpr int kBitrateM1L2[16] = { 0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 0 };
	static constexpr int kBitrateM1L1[16] = { 0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448, 0 };
	static constexpr int kBitrateM2L1[16] = { 0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256, 0 };
	static constexpr int kSampleRates[4][3] = {
		{ 11025, 12000, 8000 },  // MPEG 2.5
		{ 0, 0, 0 },             // reserved
		{ 22050, 24000, 16000 }, // MPEG 2
		{ 44100, 48000, 32000 }, // MPEG 1
	};

	double totalSec = 0.0;
	int validFrames = 0;
	while (pos + 4 <= n)
	{
		if (bytes[pos] != 0xFFu || (bytes[pos + 1] & 0xE0u) != 0xE0u)
		{
			++pos;
			continue;
		}
		const uint8_t b1 = bytes[pos + 1];
		const uint8_t b2 = bytes[pos + 2];
		const int ver = (b1 >> 3) & 3;
		const int layer = (b1 >> 1) & 3; // 1=L3, 2=L2, 3=L1
		const int brIdx = (b2 >> 4) & 15;
		const int srIdx = (b2 >> 2) & 3;
		const int pad = (b2 >> 1) & 1;
		if (ver == 1 || layer == 0 || brIdx == 0 || brIdx == 15 || srIdx == 3)
		{
			++pos;
			continue;
		}
		const int sr = kSampleRates[ver][srIdx];
		int kbps = 0;
		if (ver == 3)
			kbps = (layer == 1) ? kBitrateM1L3[brIdx] : (layer == 2 ? kBitrateM1L2[brIdx] : kBitrateM1L1[brIdx]);
		else
			kbps = (layer == 3) ? kBitrateM2L1[brIdx] : kBitrateM2L3[brIdx];
		if (sr <= 0 || kbps <= 0)
		{
			++pos;
			continue;
		}
		const int samples = (layer == 3) ? 384 : ((layer == 1 && ver != 3) ? 576 : 1152);
		const size_t frameLen = (layer == 3)
			? (size_t)((12 * kbps * 1000 / sr + pad) * 4)
			: (size_t)((samples / 8) * (kbps * 1000) / sr + pad);
		if (frameLen < 4 || pos + frameLen > n)
			break;
		totalSec += (double)samples / (double)sr;
		++validFrames;
		pos += frameLen;
	}
	return (validFrames > 0) ? (float)totalSec : 0.0f;
}

float ResolveAndMeasureSoundLength(const HostState& host, const char* path)
{
	if (!path || !*path)
		return 0.0f;
	std::string key = ToLower(CleanRelPath(path));
	if (key.empty())
		return 0.0f;
	auto it = host.soundLenCache.find(key);
	if (it != host.soundLenCache.end())
		return it->second;

	std::vector<std::string> cands;
	auto addCand = [&](const std::string& p) {
		cands.push_back(p);
		if (p.rfind("localization/", 0) == 0)
			cands.push_back("loc/eng/" + p.substr(13));
		if (p.rfind("loc/", 0) != 0)
			cands.push_back("loc/eng/" + p);
	};
	addCand(key);
	// Try swapping .wav <-> .mp3 if extension doesn't match on disk.
	const size_t dot = key.find_last_of('.');
	const std::string stem = (dot != std::string::npos) ? key.substr(0, dot) : key;
	addCand(stem + ".mp3");
	addCand(stem + ".wav");

	float dur = 0.0f;
	std::vector<uint8_t> bytes;
	std::string err;
	for (const auto& c : cands)
	{
		if (host.ReadFileBytes(c, bytes, err) && !bytes.empty())
		{
			dur = MeasureAudioDurationBytes(bytes);
			if (dur > 0.0f)
				break;
		}
	}
	if (dur <= 0.0f)
	{
		hz_diag::RecordMissingSound(key);
		dur = 1.0f; // safe fallback for missing retail sound files
	}
	host.soundLenCache[key] = dur;
	return dur;
}

float Gi_SoundLength(const char* path)
{
	if (!gHost || !path || !*path)
		return 1.0f;
	return ResolveAndMeasureSoundLength(*gHost, path);
}
char* Gi_GetNextMorphTarget(const char* name, int* index, int* number_of_amplitudes, float* amplitude)
{
	if (number_of_amplitudes) *number_of_amplitudes = 0;
	if (amplitude) *amplitude = 0.0f;
	if (!gHost || !name || !*name || !index)
	{
		if (index) *index = -1;
		return nullptr;
	}
	const std::string key = ToLower(CleanRelPath(name));
	if (key.empty())
	{
		*index = -1;
		return nullptr;
	}
	auto it = gHost->dflsCache.find(key);
	if (it == gHost->dflsCache.end())
	{
		std::string stripped = key;
		if (stripped.rfind("localization/", 0) == 0)
			stripped.erase(0, 13);
		else if (stripped.rfind("loc/eng/", 0) == 0)
			stripped.erase(0, 8);
		const std::string dflsPrimary = df3::dfls::SoundPathToLipsyncPath(stripped.c_str());
		const std::string dflsAlt = df3::dfls::SoundPathToLipsyncPath(key.c_str());
		std::vector<uint8_t> bytes;
		std::string err;
		df3::dfls::Track trk;
		if ((!dflsPrimary.empty() && gHost->ReadFileBytes(dflsPrimary, bytes, err)) ||
			(!dflsAlt.empty() && gHost->ReadFileBytes(dflsAlt, bytes, err)))
		{
			df3::dfls::Decode(bytes.data(), bytes.size(), trk, err);
		}
		it = gHost->dflsCache.emplace(key, std::move(trk)).first;
	}
	const df3::dfls::Track& trk = it->second;
	const int nextIdx = (*index < 0) ? 0 : (*index + 1);
	if (nextIdx >= (int)trk.cues.size())
	{
		*index = -1;
		return nullptr;
	}
	const df3::dfls::Cue& cue = trk.cues[(size_t)nextIdx];
	*index = nextIdx;
	if (number_of_amplitudes)
		*number_of_amplitudes = (int)std::lround(((double)cue.timeMs / 1000.0) * (double)LIP_SYNC_HZ);
	if (amplitude)
		*amplitude = (cue.viseme == df3::dfls::Viseme::X) ? 0.0f : df3::dfls::VisemeOpenness(cue.viseme);
	switch (cue.viseme)
	{
	case df3::dfls::Viseme::A: return const_cast<char*>("MORPH_M-B-P");
	case df3::dfls::Viseme::B: return const_cast<char*>("MORPH_C-T");
	case df3::dfls::Viseme::C: return const_cast<char*>("MORPH_E");
	case df3::dfls::Viseme::D: return const_cast<char*>("MORPH_A-I");
	case df3::dfls::Viseme::E: return const_cast<char*>("MORPH_O");
	case df3::dfls::Viseme::F: return const_cast<char*>("MORPH_F-V");
	case df3::dfls::Viseme::G: return const_cast<char*>("MORPH_L-Th");
	case df3::dfls::Viseme::H: return const_cast<char*>("MORPH_Q-W");
	default: return const_cast<char*>("morph_mouth_base");
	}
}

void Gi_LocateGameData(gentity_t* gEnts, int numGEntities, int sizeofGEntity_t, playerState_t* clients,
					   int sizeofGameClient)
{
	if (!gHost) return;
	gHost->gEnts = gEnts;
	gHost->numGEnts = numGEntities;
	gHost->gEntSize = sizeofGEntity_t;
	gHost->clients = clients;
	gHost->clientSize = sizeofGameClient;
	if ((int)gHost->linkedFlags.size() < numGEntities)
	{
		gHost->linkedFlags.resize((size_t)numGEntities, 0);
		gHost->entArea1.resize((size_t)numGEntities, -1);
		gHost->entArea2.resize((size_t)numGEntities, -1);
	}
}

void Gi_SetFarPlane(int farplane, qboolean farplane_cull)
{
	if (!gHost)
		return;
	gHost->farplaneDist = farplane;
	gHost->farplaneCull = (farplane_cull != qfalse);
}
void Gi_TikiReload(const char* /*modelstr*/) {}
void Gi_TikiLoadFromTS(const char* /*path*/, const char* /*tikidata*/) {}
void* Gi_ToolServerGetData(void) { return nullptr; }
void Gi_SetSkyPortal(qboolean /*skyportal*/) {}
void Gi_WidgetPrintf(const char* /*widgetName*/, const char* /*fmt*/, ...) {}
void Gi_ProcessLoadingScreen(const char* /*loadingStatus*/) {}

// --- Mission Objectives ---
ObjectiveEntry* FindObj(const char* name, bool create = false)
{
	if (!gHost || !name || !*name) return nullptr;
	const std::string q = ToLower(name);
	for (auto& o : gHost->objectives)
		if (ToLower(o.name) == q)
			return &o;
	if (!create) return nullptr;
	gHost->objectives.push_back(ObjectiveEntry{ name, "", false, false, false });
	return &gHost->objectives.back();
}

const char* Gi_MObjective_GetDescription(const char* name)
{
	auto* o = FindObj(name);
	return o ? o->description.c_str() : "";
}
void Gi_MObjective_SetDescription(const char* name, const char* desc)
{
	if (auto* o = FindObj(name, true)) o->description = desc ? desc : "";
}
qboolean Gi_MObjective_GetShowObjective(const char* name) { auto* o = FindObj(name); return (o && o->show) ? qtrue : qfalse; }
void Gi_MObjective_SetShowObjective(const char* name, qboolean show) { if (auto* o = FindObj(name, true)) o->show = show != qfalse; }
qboolean Gi_MObjective_GetObjectiveComplete(const char* name) { auto* o = FindObj(name); return (o && o->complete) ? qtrue : qfalse; }
void Gi_MObjective_SetObjectiveComplete(const char* name, qboolean c) { if (auto* o = FindObj(name, true)) o->complete = c != qfalse; }
qboolean Gi_MObjective_GetObjectiveFailed(const char* name) { auto* o = FindObj(name); return (o && o->failed) ? qtrue : qfalse; }
void Gi_MObjective_SetObjectiveFailed(const char* name, qboolean f) { if (auto* o = FindObj(name, true)) o->failed = f != qfalse; }
const char* Gi_MObjective_GetNameFromIndex(unsigned int idx)
{
	return (gHost && idx < gHost->objectives.size()) ? gHost->objectives[idx].name.c_str() : "";
}
int Gi_MObjective_GetIndexFromName(const char* name)
{
	if (!gHost || !name) return -1;
	const std::string q = ToLower(name);
	for (size_t i = 0; i < gHost->objectives.size(); ++i)
		if (ToLower(gHost->objectives[i].name) == q) return (int)i;
	return -1;
}
void Gi_MObjective_NewObjective(const char* name)
{
	ObjectiveEntry* o = FindObj(name, true);
	if (o && o->description.empty() && gHost)
	{
		auto it = gHost->objectiveDescs.find(ToLower(name));
		if (it != gHost->objectiveDescs.end())
			o->description = it->second;
	}
}
void Gi_MObjective_ClearObjectiveList(void) { if (gHost) gHost->objectives.clear(); }
void Gi_MObjective_ParseObjectiveFile(const char* levelname)
{
	if (!gHost)
		return;
	std::vector<uint8_t> buf;
	std::string err;
	if (gHost->ReadFileBytes("global/objectiveslist.dfscript", buf, err))
	{
		dfscript::File doc;
		if (dfscript::Parse(reinterpret_cast<const char*>(buf.data()), buf.size(),
							"global/objectiveslist.dfscript", doc, err) &&
			doc.kind == dfscript::Kind::Data)
		{
			for (const dfscript::Node& sec : doc.sections)
			{
				if (!sec.bBlock || sec.name != "objectives")
					continue;
				for (const dfscript::Node& kv : sec.kids)
				{
					if (!kv.bBlock && !kv.items.empty())
						gHost->objectiveDescs[ToLower(kv.name)] = kv.items[0].text;
				}
			}
		}
	}
	if (levelname && *levelname)
	{
		std::vector<uint8_t> lvlBuf;
		if (gHost->ReadFileBytes(std::string("text/en/objectives_") + CleanRelPath(levelname) + ".def", lvlBuf, err))
		{
			const std::string text(reinterpret_cast<const char*>(lvlBuf.data()), lvlBuf.size());
			size_t pos = 0;
			while (pos < text.size())
			{
				size_t nl = text.find('\n', pos);
				if (nl == std::string::npos) nl = text.size();
				const std::string line = text.substr(pos, nl - pos);
				pos = nl + 1;
				const size_t q1 = line.find('"');
				const size_t q2 = (q1 != std::string::npos) ? line.rfind('"') : std::string::npos;
				if (q1 != std::string::npos && q2 != std::string::npos && q2 > q1)
				{
					std::string k = line.substr(0, q1);
					while (!k.empty() && std::isspace((unsigned char)k.back())) k.pop_back();
					while (!k.empty() && std::isspace((unsigned char)k.front())) k.erase(0, 1);
					if (!k.empty() && k[0] != '#' && k.rfind("//", 0) != 0)
						gHost->objectiveDescs[ToLower(k)] = line.substr(q1 + 1, q2 - q1 - 1);
				}
			}
		}
	}
	for (auto& o : gHost->objectives)
	{
		if (o.description.empty())
		{
			auto it = gHost->objectiveDescs.find(ToLower(o.name));
			if (it != gHost->objectiveDescs.end())
				o.description = it->second;
		}
	}
}
void Gi_MObjective_Update(const char* /*objectivesName*/) {}
int Gi_MObjective_GetNumObjectives(void) { return gHost ? (int)gHost->objectives.size() : 0; }
int Gi_MObjective_GetNumActiveObjectives(void)
{
	if (!gHost) return 0;
	int n = 0;
	for (const auto& o : gHost->objectives) if (o.show && !o.complete && !o.failed) ++n;
	return n;
}
int Gi_MObjective_GetNumCompleteObjectives(void)
{
	if (!gHost) return 0;
	int n = 0;
	for (const auto& o : gHost->objectives) if (o.complete) ++n;
	return n;
}
int Gi_MObjective_GetNumFailedObjectives(void)
{
	if (!gHost) return 0;
	int n = 0;
	for (const auto& o : gHost->objectives) if (o.failed) ++n;
	return n;
}
int Gi_MObjective_GetNumIncompleteObjectives(void)
{
	if (!gHost) return 0;
	int n = 0;
	for (const auto& o : gHost->objectives) if (!o.complete) ++n;
	return n;
}

// --- Mission Info ---
InfoEntry* FindInfo(const char* name, bool create = false)
{
	if (!gHost || !name || !*name) return nullptr;
	const std::string q = ToLower(name);
	for (auto& o : gHost->missionInfos)
		if (ToLower(o.name) == q) return &o;
	if (!create) return nullptr;
	gHost->missionInfos.push_back(InfoEntry{ name, "", "", false });
	return &gHost->missionInfos.back();
}
const char* Gi_MI_GetShader(const char* name) { auto* o = FindInfo(name); return o ? o->shader.c_str() : ""; }
void Gi_MI_SetShader(const char* name, const char* s) { if (auto* o = FindInfo(name, true)) o->shader = s ? s : ""; }
const char* Gi_MI_GetInformationData(const char* name) { auto* o = FindInfo(name); return o ? o->data.c_str() : ""; }
void Gi_MI_SetInformationData(const char* name, const char* d) { if (auto* o = FindInfo(name, true)) o->data = d ? d : ""; }
const char* Gi_MI_GetNameFromIndex(unsigned int idx)
{
	return (gHost && idx < gHost->missionInfos.size()) ? gHost->missionInfos[idx].name.c_str() : "";
}
int Gi_MI_GetIndexFromName(const char* name)
{
	if (!gHost || !name) return -1;
	const std::string q = ToLower(name);
	for (size_t i = 0; i < gHost->missionInfos.size(); ++i)
		if (ToLower(gHost->missionInfos[i].name) == q) return (int)i;
	return -1;
}
void Gi_MI_NewInformation(const char* name) { FindInfo(name, true); }
void Gi_MI_ClearInformationList(void) { if (gHost) gHost->missionInfos.clear(); }
void Gi_MI_SetShowInformation(const char* name, qboolean show) { if (auto* o = FindInfo(name, true)) o->show = show != qfalse; }
qboolean Gi_MI_GetShowInformation(const char* name) { auto* o = FindInfo(name); return (o && o->show) ? qtrue : qfalse; }

// --- StringResource / ViewModes / LevelDefs ---
void Gi_SR_InitializeStringResource(void) {}
void Gi_SR_UninitializeStringResource(void) {}
void Gi_SR_LoadLevelStrings(const char* /*levelName*/) {}

unsigned int Gi_GetViewModeMask(const char* viewModeName)
{
	if (!viewModeName) return 0u;
	const std::string v = ToLower(viewModeName);
	if (v == "structuralintegrity") return 1u << 1;
	if (v == "tripwire") return 1u << 2;
	if (v == "nightvision") return 1u << 3;
	if (v == "forcefield") return 1u << 4;
	if (v == "alien") return 1u << 5;
	if (v == "energy") return 1u << 6;
	return 1u << 0;
}
unsigned int Gi_GetViewModeClassMask(const char* className) { return Gi_GetViewModeMask(className); }
qboolean Gi_GetViewModeSendInMode(unsigned int /*mask*/) { return qtrue; }
qboolean Gi_GetViewModeSendNotInMode(unsigned int /*mask*/) { return qfalse; }
qboolean Gi_GetViewModeScreenBlend(unsigned int mask, vec3_t color, float* alpha, qboolean* additive)
{
	if (color) { color[0] = color[1] = color[2] = 0.0f; }
	if (alpha) *alpha = 0.0f;
	if (additive) *additive = qfalse;
	if ((mask & (1u << 3)) != 0)
	{
		if (color) { color[0] = 0.15f; color[1] = 0.85f; color[2] = 0.25f; }
		if (alpha) *alpha = 0.22f;
		if (additive) *additive = qtrue;
		return qtrue;
	}
	if ((mask & (1u << 1)) != 0)
	{
		if (color) { color[0] = 0.10f; color[1] = 0.55f; color[2] = 0.95f; }
		if (alpha) *alpha = 0.16f;
		if (additive) *additive = qtrue;
		return qtrue;
	}
	if ((mask & (1u << 2)) != 0)
	{
		if (color) { color[0] = 0.95f; color[1] = 0.35f; color[2] = 0.10f; }
		if (alpha) *alpha = 0.16f;
		if (additive) *additive = qtrue;
		return qtrue;
	}
	if ((mask & (1u << 4)) != 0)
	{
		if (color) { color[0] = 0.35f; color[1] = 0.35f; color[2] = 0.95f; }
		if (alpha) *alpha = 0.16f;
		if (additive) *additive = qtrue;
		return qtrue;
	}
	if ((mask & (1u << 5)) != 0)
	{
		if (color) { color[0] = 0.65f; color[1] = 0.85f; color[2] = 0.15f; }
		if (alpha) *alpha = 0.16f;
		if (additive) *additive = qtrue;
		return qtrue;
	}
	if ((mask & (1u << 6)) != 0)
	{
		if (color) { color[0] = 0.10f; color[1] = 0.85f; color[2] = 0.85f; }
		if (alpha) *alpha = 0.16f;
		if (additive) *additive = qtrue;
		return qtrue;
	}
	return qfalse;
}

void Gi_GetLevelDefs(const char* name, const char** envName, const char** lvlName, const char** subName)
{
	const char* n = (name && *name) ? name : (gHost ? gHost->mapName.c_str() : "");
	if (envName) *envName = n;
	if (lvlName) *lvlName = n;
	if (subName) *subName = "";
}
qboolean Gi_areSublevels(const char* /*oldMap*/, const char* /*newMap*/) { return qfalse; }
const char* Gi_SurfaceTypeToName(unsigned int /*surfaceType*/) { return "default"; }

// --- Unused SP BotLib / Misc pointers populated defensively ---
char* Gi_BSPEntityData(void)
{
	return gHost ? const_cast<char*>(gHost->world.EntityString().c_str()) : const_cast<char*>("");
}
void Gi_BSPModelMinsMaxsOrigin(int modelnum, vec3_t /*angles*/, vec3_t mins, vec3_t maxs, vec3_t origin)
{
	if (origin) origin[0] = origin[1] = origin[2] = 0.0f;
	if (gHost) gHost->world.SubModelBounds(modelnum, mins, maxs);
}
int Gi_PointContentsSimple(vec3_t point) { return Gi_pointcontents(point, ENTITYNUM_NONE); }
int Gi_AvailableMemory(void) { return 64 << 20; }
void* Gi_HunkAlloc(int size) { return Gi_Malloc(size); }
void Gi_DropClient(int clientNum, const char* reason)
{
	if (!gHost)
		return;
	const std::string why = reason ? reason : "dropped";
	gHost->Log(2, "DropClient: " + why + "\n");
	if (clientNum == 0)
		gHost->clientConnected = false;
	if (gHost->serverCmdQueue.size() < 256)
		gHost->serverCmdQueue.emplace_back("disconnect \"" + why + "\"");
	else
		gHost->WarnQueueOverflow("serverCmdQueue", gHost->serverCmdDropCount, 256);
}
void Gi_SV_GetServerinfo(char* buf, int bufsize)
{
	if (buf && bufsize > 0) std::snprintf(buf, (size_t)bufsize, "\\mapname\\%s", gHost ? gHost->mapName.c_str() : "");
}

int Gi_Nav_FindPath(const vec3_t start, const vec3_t end, vec3_t* outPoints, int maxPoints)
{
	if (!gHost || !start || !end || !outPoints || maxPoints <= 0)
		return 0;
	std::vector<std::array<float, 3>> pts;
	if (!QueryActiveNavPath(start, end, pts) || pts.empty())
		return 0;
	const int count = (int)std::min<size_t>(pts.size(), (size_t)maxPoints);
	for (int i = 0; i < count; ++i)
	{
		outPoints[i][0] = pts[i][0];
		outPoints[i][1] = pts[i][1];
		outPoints[i][2] = pts[i][2];
	}
	return count;
}

int Gi_GetStitchSectionForPoint(const vec3_t point)
{
	if (!gHost || !point)
		return -1;
	return gHost->world.SectionIndexForPoint(point);
}

void DrainPendingSectionCommands(HazardServer& sv, std::deque<std::string>& pending)
{
	if (pending.empty())
		return;
	std::vector<std::string> cmds;
	std::deque<std::string> keep;
	while (!pending.empty())
	{
		std::string s = std::move(pending.front());
		pending.pop_front();
		std::string trimmed = s;
		while (!trimmed.empty() && std::isspace((unsigned char)trimmed.front()))
			trimmed.erase(trimmed.begin());
		while (!trimmed.empty() && std::isspace((unsigned char)trimmed.back()))
			trimmed.pop_back();
		if (ToLower(trimmed).rfind("setactivesection", 0) == 0)
			cmds.push_back(std::move(trimmed));
		else
			keep.push_back(std::move(s));
	}
	pending.swap(keep);
	for (const std::string& cmd : cmds)
		sv.ConsoleCommand(cmd);
}

void PopulateGameImport(HostState& h, game_import_t& gi)
{
	std::memset(&gi, 0, sizeof(gi));
	gi.Printf = Gi_Printf;
	gi.DPrintf = Gi_DPrintf;
	gi.WPrintf = Gi_WPrintf;
	gi.WDPrintf = Gi_WDPrintf;
	gi.DebugPrintf = Gi_DebugPrintf;
	gi.LocalizeFilePath = Gi_LocalizeFilePath;
	gi.Error = Gi_Error;
	gi.Milliseconds = Gi_Milliseconds;
	gi.Malloc = Gi_Malloc;
	gi.Free = Gi_Free;

	gi.cvar = Gi_cvar;
	gi.cvar_get = Gi_cvar_get;
	gi.cvar_set = Gi_cvar_set;
	gi.Cvar_VariableStringBuffer = Gi_Cvar_VariableStringBuffer;
	gi.Cvar_Register = Gi_Cvar_Register;
	gi.Cvar_VariableValue = Gi_Cvar_VariableValue;
	gi.Cvar_Update = Gi_Cvar_Update;
	gi.Cvar_VariableIntegerValue = Gi_Cvar_VariableIntegerValue;

	gi.argc = Gi_argc;
	gi.argv = Gi_argv;
	gi.args = Gi_args;
	gi.AddCommand = Gi_AddCommand;

	gi.FS_ReadFile = Gi_FS_ReadFile;
	gi.FS_Exists = Gi_FS_Exists;
	gi.FS_FreeFile = Gi_FS_FreeFile;
	gi.FS_WriteFile = Gi_FS_WriteFile;
	gi.FS_FOpenFileWrite = Gi_FS_FOpenFileWrite;
	gi.FS_FOpenFileAppend = Gi_FS_FOpenFileAppend;
	gi.FS_ListFiles = Gi_FS_ListFiles;
	gi.FS_PrepFileWrite = Gi_FS_PrepFileWrite;
	gi.FS_Write = Gi_FS_Write;
	gi.FS_Read = Gi_FS_Read;
	gi.FS_FCloseFile = Gi_FS_FCloseFile;
	gi.FS_FTell = Gi_FS_FTell;
	gi.FS_FSeek = Gi_FS_FSeek;
	gi.FS_Flush = Gi_FS_Flush;
	gi.FS_DeleteFile = Gi_FS_DeleteFile;
	gi.FS_GetFileList = Gi_FS_GetFileList;
	gi.GetArchiveFileName = Gi_GetArchiveFileName;
	gi.SendConsoleCommand = Gi_SendConsoleCommand;
	gi.DebugGraph = Gi_DebugGraph;

	gi.SendServerCommand = Gi_SendServerCommand;
	gi.GetNumFreeReliableServerCommands = Gi_GetNumFreeReliableServerCommands;
	gi.setConfigstring = Gi_setConfigstring;
	gi.getConfigstring = Gi_getConfigstring;
	gi.setUserinfo = Gi_setUserinfo;
	gi.getUserinfo = Gi_getUserinfo;

	gi.SetBrushModel = Gi_SetBrushModel;
	gi.trace = Gi_trace;
	gi.fulltrace = Gi_fulltrace;
	gi.pointcontents = Gi_pointcontents;
	gi.pointbrushnum = Gi_pointbrushnum;
	gi.inPVS = Gi_inPVS;
	gi.inPVSIgnorePortals = Gi_inPVSIgnorePortals;
	gi.AdjustAreaPortalState = Gi_AdjustAreaPortalState;
	gi.AreasConnected = Gi_AreasConnected;

	gi.GetLightingGroup = Gi_GetLightingGroup;
	gi.SetDynamicLight = Gi_SetDynamicLight;
	gi.SetDynamicLightDefault = Gi_SetDynamicLightDefault;
	gi.SetWindDirection = Gi_SetWindDirection;
	gi.SetWindIntensity = Gi_SetWindIntensity;
	gi.SetWeatherInfo = Gi_SetWeatherInfo;
	gi.SetTimeScale = Gi_SetTimeScale;

	gi.linkentity = Gi_linkentity;
	gi.unlinkentity = Gi_unlinkentity;
	gi.AreaEntities = Gi_AreaEntities;
	gi.ClipToEntity = Gi_ClipToEntity;

	gi.objectivenameindex = Gi_objectivenameindex;
	gi.archetypeindex = Gi_archetypeindex;
	gi.imageindex = Gi_imageindex;
	gi.failedcondition = Gi_failedcondition;
	gi.itemindex = Gi_itemindex;
	gi.soundindex = Gi_soundindex;
	gi.modelindex = Gi_modelindex;
	gi.SetLightStyle = Gi_SetLightStyle;
	gi.GameDir = Gi_GameDir;

	gi.IsModel = Gi_IsModel;
	gi.setmodel = Gi_setmodel;
	gi.setviewmodel = Gi_setviewmodel;
	gi.NumAnims = Gi_NumAnims;
	gi.NumSkins = Gi_NumSkins;
	gi.NumSurfaces = Gi_NumSurfaces;
	gi.NumTags = Gi_NumTags;
	gi.NumMorphs = Gi_NumMorphs;
	gi.InitCommands = Gi_InitCommands;
	gi.CalculateBounds = Gi_CalculateBounds;
	gi.TIKI_CacheAnim = Gi_TIKI_CacheAnim;

	gi.Anim_NameForNum = Gi_Anim_NameForNum;
	gi.Anim_NumForName = Gi_Anim_NumForName;
	gi.Anim_Random = Gi_Anim_Random;
	gi.Anim_NumFrames = Gi_Anim_NumFrames;
	gi.Anim_Time = Gi_Anim_Time;
	gi.Anim_Delta = Gi_Anim_Delta;
	gi.Anim_AbsoluteDelta = Gi_Anim_AbsoluteDelta;
	gi.Anim_Flags = Gi_Anim_Flags;
	gi.Anim_HasCommands = Gi_Anim_HasCommands;

	gi.Frame_Commands = Gi_Frame_Commands;
	gi.Frame_Delta = Gi_Frame_Delta;
	gi.Frame_Time = Gi_Frame_Time;
	gi.Frame_Bounds = Gi_Frame_Bounds;

	gi.Surface_NameToNum = Gi_Surface_NameToNum;
	gi.Surface_NumToName = Gi_Surface_NumToName;
	gi.Surface_Flags = Gi_Surface_Flags;
	gi.Surface_NumSkins = Gi_Surface_NumSkins;

	gi.Morph_NumForName = Gi_Morph_NumForName;
	gi.Morph_NameForNum = Gi_Morph_NameForNum;
	gi.GetExpression = Gi_GetExpression;

	gi.Tag_NumForName = Gi_Tag_NumForName;
	gi.Tag_NameForNum = Gi_Tag_NameForNum;
	gi.Tag_Orientation = Gi_Tag_Orientation;
	gi.Tag_OrientationEx = Gi_Tag_OrientationEx;
	gi.Bone_GetParentNum = Gi_Bone_GetParentNum;

	gi.Alias_Add = Gi_Alias_Add;
	gi.Alias_FindRandom = Gi_Alias_FindRandom;
	gi.Alias_Find = Gi_Alias_Find;
	gi.Alias_Dump = Gi_Alias_Dump;
	gi.Alias_Clear = Gi_Alias_Clear;
	gi.Alias_FindDialog = Gi_Alias_FindDialog;
	gi.Alias_FindSpecificAnim = Gi_Alias_FindSpecificAnim;
	gi.Alias_CheckLoopAnim = Gi_Alias_CheckLoopAnim;
	gi.Alias_GetList = Gi_Alias_GetList;
	gi.Alias_UpdateDialog = Gi_Alias_UpdateDialog;
	gi.Alias_AddActorDialog = Gi_Alias_AddActorDialog;
	gi.NameForNum = Gi_NameForNum;

	gi.GlobalAlias_Add = Gi_GlobalAlias_Add;
	gi.GlobalAlias_FindRandom = Gi_GlobalAlias_FindRandom;
	gi.GlobalAlias_Find = Gi_GlobalAlias_Find;
	gi.GlobalAlias_Dump = Gi_GlobalAlias_Dump;
	gi.GlobalAlias_Clear = Gi_GlobalAlias_Clear;

	gi.isClientActive = Gi_isClientActive;
	gi.centerprintf = Gi_centerprintf;
	gi.locationprintf = Gi_locationprintf;
	gi.Sound = Gi_Sound;
	gi.StopSound = Gi_StopSound;
	gi.SoundLength = Gi_SoundLength;
	gi.RecordHitMark = Gi_RecordHitMark;
	gi.GetNextMorphTarget = Gi_GetNextMorphTarget;
	gi.CalcCRC = CalcCrc16;

	gi.DebugLines = &h.debugLinesPtr;
	gi.numDebugLines = &h.numDebugLinesVal;
	gi.LocateGameData = Gi_LocateGameData;
	gi.SetFarPlane = Gi_SetFarPlane;
	gi.TikiReload = Gi_TikiReload;
	gi.TikiLoadFromTS = Gi_TikiLoadFromTS;
	gi.ToolServerGetData = Gi_ToolServerGetData;
	gi.SetSkyPortal = Gi_SetSkyPortal;
	gi.WidgetPrintf = Gi_WidgetPrintf;
	gi.ProcessLoadingScreen = Gi_ProcessLoadingScreen;

	gi.MObjective_GetDescription = Gi_MObjective_GetDescription;
	gi.MObjective_SetDescription = Gi_MObjective_SetDescription;
	gi.MObjective_GetShowObjective = Gi_MObjective_GetShowObjective;
	gi.MObjective_SetShowObjective = Gi_MObjective_SetShowObjective;
	gi.MObjective_GetObjectiveComplete = Gi_MObjective_GetObjectiveComplete;
	gi.MObjective_SetObjectiveComplete = Gi_MObjective_SetObjectiveComplete;
	gi.MObjective_GetObjectiveFailed = Gi_MObjective_GetObjectiveFailed;
	gi.MObjective_SetObjectiveFailed = Gi_MObjective_SetObjectiveFailed;
	gi.MObjective_GetNameFromIndex = Gi_MObjective_GetNameFromIndex;
	gi.MObjective_GetIndexFromName = Gi_MObjective_GetIndexFromName;
	gi.MObjective_NewObjective = Gi_MObjective_NewObjective;
	gi.MObjective_ClearObjectiveList = Gi_MObjective_ClearObjectiveList;
	gi.MObjective_ParseObjectiveFile = Gi_MObjective_ParseObjectiveFile;
	gi.MObjective_Update = Gi_MObjective_Update;
	gi.MObjective_GetNumObjectives = Gi_MObjective_GetNumObjectives;
	gi.MObjective_GetNumActiveObjectives = Gi_MObjective_GetNumActiveObjectives;
	gi.MObjective_GetNumCompleteObjectives = Gi_MObjective_GetNumCompleteObjectives;
	gi.MObjective_GetNumFailedObjectives = Gi_MObjective_GetNumFailedObjectives;
	gi.MObjective_GetNumIncompleteObjectives = Gi_MObjective_GetNumIncompleteObjectives;

	gi.MI_GetShader = Gi_MI_GetShader;
	gi.MI_SetShader = Gi_MI_SetShader;
	gi.MI_GetInformationData = Gi_MI_GetInformationData;
	gi.MI_SetInformationData = Gi_MI_SetInformationData;
	gi.MI_GetNameFromIndex = Gi_MI_GetNameFromIndex;
	gi.MI_GetIndexFromName = Gi_MI_GetIndexFromName;
	gi.MI_NewInformation = Gi_MI_NewInformation;
	gi.MI_ClearInformationList = Gi_MI_ClearInformationList;
	gi.MI_SetShowInformation = Gi_MI_SetShowInformation;
	gi.MI_GetShowInformation = Gi_MI_GetShowInformation;

	gi.SR_InitializeStringResource = Gi_SR_InitializeStringResource;
	gi.SR_UninitializeStringResource = Gi_SR_UninitializeStringResource;
	gi.SR_LoadLevelStrings = Gi_SR_LoadLevelStrings;

	gi.GetViewModeMask = Gi_GetViewModeMask;
	gi.GetViewModeClassMask = Gi_GetViewModeClassMask;
	gi.GetViewModeSendInMode = Gi_GetViewModeSendInMode;
	gi.GetViewModeSendNotInMode = Gi_GetViewModeSendNotInMode;
	gi.GetViewModeScreenBlend = Gi_GetViewModeScreenBlend;

	gi.GetLevelDefs = Gi_GetLevelDefs;
	gi.areSublevels = Gi_areSublevels;
	gi.SurfaceTypeToName = Gi_SurfaceTypeToName;

	gi.PointContents = Gi_PointContentsSimple;
	gi.BSPEntityData = Gi_BSPEntityData;
	gi.BSPModelMinsMaxsOrigin = Gi_BSPModelMinsMaxsOrigin;
	gi.AvailableMemory = Gi_AvailableMemory;
	gi.HunkAlloc = Gi_HunkAlloc;
	gi.FS_FOpenFile = Gi_FS_FOpenFile;
	gi.FS_Seek = Gi_FS_FSeek;
	gi.DropClient = Gi_DropClient;
	gi.SV_GetServerinfo = Gi_SV_GetServerinfo;
	gi.Nav_FindPath = Gi_Nav_FindPath;
	gi.GetStitchSectionForPoint = Gi_GetStitchSectionForPoint;
}

} // namespace

// ---------------------------------------------------------------------------
// HazardServer public implementation

struct HazardServer::Impl : public HostState {};

HazardServer::HazardServer() : impl_(new Impl()) {}
HazardServer::~HazardServer()
{
	Shutdown();
	delete impl_;
}

void HazardServer::SetHostEnv(HostEnv env)
{
	if (impl_)
		impl_->env = std::move(env);
}

bool HazardServer::Init(const std::string& dataDir, const std::string& saveDir, std::string& err)
{
	Shutdown();
	impl_->dataDir = dataDir;
	impl_->saveDir = saveDir.empty() ? (fs::path(dataDir) / "saves").string() : saveDir;
	impl_->lastError.clear();
	impl_->gameDirCache.clear();
	impl_->dflsCache.clear();
	impl_->objectiveDescs.clear();
	impl_->lightingGroupMap.clear();
	impl_->dynamicLights.fill(1.0f);
	impl_->dynamicLightDefaults.fill(1.0f);

	impl_->models.SetReader([this](const std::string& relPath, std::vector<uint8_t>& out, std::string& rerr) {
		return impl_->ReadFileBytes(relPath, out, rerr);
	});

	gHost = impl_;
	PopulateGameImport(*impl_, impl_->gi);

	// Standard SP EF2 cvars expected before G_InitGame.
	impl_->GetOrCreateCvar("maxclients", "1", 0);
	impl_->GetOrCreateCvar("maxentities", "32768", 0);
	impl_->GetOrCreateCvar("sv_fps", "20", 0);
	impl_->GetOrCreateCvar("g_gametype", "0", 0);
	impl_->GetOrCreateCvar("skill", "1", 0);
	impl_->GetOrCreateCvar("developer", "0", 0);
	impl_->GetOrCreateCvar("cheats", "0", 0);
	impl_->GetOrCreateCvar("bot_enable", "0", 0);
	impl_->GetOrCreateCvar("precache", "1", 0);

	// Load game cvar defaults from native global/game.dfscript (with legacy global/game.cfg fallback).
	{
		std::vector<uint8_t> cfgBytes;
		std::string cfgErr;
		if (impl_->ReadFileBytes("global/game.dfscript", cfgBytes, cfgErr))
		{
			dfscript::File doc;
			std::string dfErr;
			if (dfscript::Parse(reinterpret_cast<const char*>(cfgBytes.data()), cfgBytes.size(),
								"global/game.dfscript", doc, dfErr) &&
				doc.kind == dfscript::Kind::Data)
			{
				for (const dfscript::Node& sec : doc.sections)
				{
					if (!sec.bBlock || sec.name != "cvars") continue;
					for (const dfscript::Node& kv : sec.kids)
					{
						if (kv.bBlock || kv.items.empty()) continue;
						impl_->GetOrCreateCvar(kv.name.c_str(), kv.items[0].text.c_str(), 0);
					}
				}
			}
		}
		else if (impl_->ReadFileBytes("global/game.cfg", cfgBytes, cfgErr))
		{
			std::string txt(reinterpret_cast<const char*>(cfgBytes.data()), cfgBytes.size());
			size_t pos = 0;
			while (pos < txt.size())
			{
				size_t nl = txt.find('\n', pos);
				if (nl == std::string::npos) nl = txt.size();
				std::string line = txt.substr(pos, nl - pos);
				pos = (nl < txt.size()) ? nl + 1 : nl;
				const size_t cmt = line.find("//");
				if (cmt != std::string::npos) line.resize(cmt);
				std::vector<std::string> tok;
				size_t i = 0;
				while (i < line.size())
				{
					while (i < line.size() && std::isspace((unsigned char)line[i])) ++i;
					if (i >= line.size()) break;
					if (line[i] == '"')
					{
						++i;
						const size_t s = i;
						while (i < line.size() && line[i] != '"') ++i;
						tok.push_back(line.substr(s, i - s));
						if (i < line.size()) ++i;
					}
					else
					{
						const size_t s = i;
						while (i < line.size() && !std::isspace((unsigned char)line[i])) ++i;
						tok.push_back(line.substr(s, i - s));
					}
				}
				if (tok.size() >= 3)
				{
					const std::string cmd = ToLower(tok[0]);
					if (cmd == "set" || cmd == "seta" || cmd == "setd" || cmd == "sets" || cmd == "setu")
						impl_->SetCvar(tok[1].c_str(), tok[2].c_str());
				}
			}
		}
	}

	impl_->ge = GetGameAPI(&impl_->gi);
	if (!impl_->ge || impl_->ge->apiversion != GAME_API_VERSION)
	{
		err = "GetGameAPI failed or version mismatch";
		gHost = nullptr;
		return false;
	}

	impl_->ge->error_message = nullptr;
	impl_->ge->Init(0, 1337);
	if (impl_->ge->error_message)
	{
		err = std::string("G_InitGame error: ") + impl_->ge->error_message;
		impl_->lastError = err;
		return false;
	}

	const float vh = (impl_->env.defaultViewheight >= 64.0f) ? impl_->env.defaultViewheight : 85.0f;
	char vhBuf[32];
	std::snprintf(vhBuf, sizeof(vhBuf), "%.0f", vh);
	impl_->SetCvar("sv_defaultviewheight", vhBuf);
	impl_->SetCvar("g_ef1mode", impl_->env.cinematicSkipFallback ? "1" : "0");

	impl_->initialized = true;
	return true;
}

bool HazardServer::LoadMap(const std::string& rawMapName, std::string& err)
{
	if (!impl_->initialized || !impl_->ge)
	{
		err = "HazardServer not initialized";
		return false;
	}

	// Support EF2 "mapname$spawnspot" syntax natively while loading level/<clean>.dfw.
	std::string mapName = rawMapName;
	std::string spawnSuffix;
	if (const size_t dollar = mapName.find('$'); dollar != std::string::npos)
	{
		spawnSuffix = mapName.substr(dollar);
		mapName.resize(dollar);
	}

	std::vector<uint8_t> dfwBytes;
	if (!impl_->ReadFileBytes("level/" + mapName + ".dfw", dfwBytes, err))
		return false;

	std::vector<uint8_t> dfnavBytes;
	std::string navErr;
	const bool hasNavFile = impl_->ReadFileBytes("level/" + mapName + ".dfnav", dfnavBytes, navErr);

	if (impl_->mapLoaded && impl_->ge && impl_->ge->Cleanup)
	{
		gHost = impl_;
		impl_->ge->Cleanup(qfalse);
		impl_->mapLoaded = false;
	}

	// Release per-map file handles, pools, caches, and queues before loading the new world.
	impl_->CloseOpenFiles();
	impl_->strPool.Clear();
	impl_->hitMarkQueue.clear();
	impl_->soundLenCache.clear();
	impl_->logLines.clear();
	impl_->serverCmdDropCount = 0;
	impl_->soundDropCount = 0;
	impl_->hitMarkDropCount = 0;

	if (!impl_->world.Load(dfwBytes, hasNavFile ? &dfnavBytes : nullptr, err))
		return false;

	impl_->mapName = mapName;
	impl_->SpatialClear();
	impl_->linkedFlags.clear();
	impl_->entArea1.clear();
	impl_->entArea2.clear();
	impl_->hasPrevPlayerOrigin = false;
	impl_->subTickAlpha = 1.0f;
	impl_->hasLiveViewAngles = false;
	impl_->levelTimeMs = 100;
	impl_->frameCount = 0;
	impl_->clientConnected = false;
	impl_->models.Clear();
	impl_->exprCache.clear();
	impl_->dflsCache.clear();
	impl_->lightingGroupMap.clear();
	impl_->dynamicLights.fill(1.0f);
	impl_->dynamicLightDefaults.fill(1.0f);
	impl_->windDirection[0] = impl_->windDirection[1] = impl_->windDirection[2] = 0.0f;
	impl_->windIntensity = 0.0f;
	impl_->weatherType = 0;
	impl_->weatherIntensity = 0;
	impl_->farplaneDist = 0;
	impl_->farplaneCull = false;
	impl_->aliasMirrorNodes.clear();
	impl_->aliasMirrorActors.clear();
	impl_->objectives.clear();
	impl_->missionInfos.clear();
	impl_->soundQueue.clear();
	impl_->serverCmdQueue.clear();
	impl_->pendingConsoleCmds.clear();
	impl_->latchedSyncPulse = hz_sim::BorgSyncPulse{};
	impl_->syncPulseExpireMs = 0;
	impl_->adaptedWarnExpireMs = 0;
	impl_->prevUseButtonDown = false;
	impl_->lastInteractSeq = 0;
	impl_->lastInteractKind = 0;
	hz_sim::WeaponOverheatSystem::Get().Reset();
	for (auto& m : impl_->csIndexMaps) m.clear();
	for (auto& s : impl_->configstrings) s.clear();
	// Reserve CS_MODELS / ModelRegistry indices 1..(numSub-1) for inline brush models
	// so "*N" never collides with TIKI models and runs foreign init_server commands (FIX-05).
	const int numSub = impl_->world.NumSubModels();
	impl_->models.ReserveBrushSlots(numSub);
	for (int sm = 1; sm < numSub && (size_t)(CS_MODELS + sm) < impl_->configstrings.size(); ++sm)
		impl_->configstrings[(size_t)(CS_MODELS + sm)] = "*" + std::to_string(sm);
	impl_->SetCvar("mapname", mapName.c_str());

	gHost = impl_;
	impl_->ge->error_message = nullptr;
	hz_diag::Reset(mapName);
	const std::string spawnMapArg = spawnSuffix.empty() ? mapName : (mapName + spawnSuffix);
	impl_->ge->SpawnEntities(spawnMapArg.c_str(), impl_->world.EntityString().c_str(), impl_->levelTimeMs);
	if (impl_->ge->error_message)
	{
		err = std::string("G_SpawnEntities error: ") + impl_->ge->error_message;
		impl_->lastError = err;
		return false;
	}

	// Match Q3/EF2 SV_SpawnServer pre-connect warmup so main() setupAI() threads
	// (including wait(.1) before waitForPlayer()) finish before GetPlayer(0) exists (FIX-05).
	constexpr int kPreConnectFrames = 4;
	constexpr int kPreConnectMsec = 50;
	for (int f = 0; f < kPreConnectFrames; ++f)
	{
		impl_->levelTimeMs += kPreConnectMsec;
		if (impl_->ge->PrepFrame)
			impl_->ge->PrepFrame();
		impl_->ge->RunFrame(impl_->levelTimeMs, kPreConnectMsec);
		if (impl_->ge->error_message)
		{
			err = std::string("G_RunFrame warmup error: ") + impl_->ge->error_message;
			impl_->lastError = err;
			return false;
		}
		++impl_->frameCount;
	}

	std::string playerName = impl_->env.defaultPlayerName;
	if (playerName.empty())
	{
		if (const cvar_t* cv = Gi_cvar_get("name"); cv && cv->string && cv->string[0])
			playerName = cv->string;
		else
			playerName = "Player";
	}
	std::string playerModel = impl_->env.defaultPlayerModel;
	if (playerModel.empty())
	{
		if (const cvar_t* cv = Gi_cvar_get("g_playermodel"); cv && cv->string && cv->string[0])
			playerModel = std::string(cv->string) + ".tik";
	}
	impl_->clientUserinfo = "\\name\\" + playerName;
	if (!playerModel.empty())
		impl_->clientUserinfo += "\\model\\" + playerModel;

	const char* deny = impl_->ge->ClientConnect(0, qtrue, qfalse, qfalse);
	if (deny)
	{
		err = std::string("ClientConnect denied: ") + deny;
		impl_->lastError = err;
		return false;
	}

	usercmd_t cmd{};
	cmd.serverTime = impl_->levelTimeMs;
	cmd.msec = 50;
	gentity_t* playerEnt = impl_->EntByNum(0);
	if (playerEnt)
	{
		impl_->clientConnected = true;
		impl_->ge->ClientBegin(playerEnt, &cmd);
	}
	if (impl_->ge->error_message)
	{
		err = std::string("ClientBegin error: ") + impl_->ge->error_message;
		impl_->lastError = err;
		return false;
	}

	impl_->mapLoaded = true;
	return true;
}

bool HazardServer::RunFrame(int frameTimeMs,
						 signed char forwardMove,
						 signed char rightMove,
						 int buttons,
						 float viewPitchDeg,
						 float viewYawDeg,
						 signed char upMove)
{
	if (!impl_->mapLoaded || !impl_->ge)
		return false;

	gHost = impl_;
	// Mark prior tick's SVF_SENDONCE entities sent before G_RunFrame deletes them (non-const).
	AcknowledgeSentEntities();
	impl_->levelTimeMs += frameTimeMs;
	impl_->ge->error_message = nullptr;

	if (impl_->ge->PrepFrame)
		impl_->ge->PrepFrame();

	if (impl_->clientConnected)
	{
		if (gentity_t* playerEnt = impl_->EntByNum(0))
		{
			if (playerEnt->inuse && playerEnt->client)
			{
				for (int a = 0; a < 3; ++a)
					impl_->prevPlayerOrigin[a] = playerEnt->client->ps.origin[a];
				impl_->hasPrevPlayerOrigin = true;
			}
			usercmd_t cmd{};
			cmd.serverTime = impl_->levelTimeMs;
			cmd.msec = (byte)std::clamp(frameTimeMs, 1, 200);
			cmd.forwardmove = forwardMove;
			cmd.rightmove = rightMove;
			cmd.upmove = upMove;
			cmd.buttons = (short)buttons;
			const bool useDown = (buttons & (1 << 5)) != 0;
			if (useDown && !impl_->prevUseButtonDown)
			{
				// Record rising-edge +use interaction for 1st-person hand gesture (ANIM-04).
				++impl_->lastInteractSeq;
				impl_->lastInteractKind = 8; // FocusInteractKind::Use default
				if (playerEnt->inuse && playerEnt->client)
				{
					const float eye[3] = {
						playerEnt->client->ps.origin[0],
						playerEnt->client->ps.origin[1],
						playerEnt->client->ps.origin[2] + (float)playerEnt->client->ps.viewheight
					};
					float fwd[3] = {};
					AngleVectorsLeft(playerEnt->client->ps.viewangles, fwd, nullptr, nullptr);
					const hz_sim::FocusedTargetState f = hz_sim::FocusInteractableManager::Get().ResolveFocus(
						eye, fwd, false, false, false);
					if (f.valid && f.kind != hz_sim::FocusInteractKind::None)
					{
						impl_->lastInteractKind = static_cast<int>(f.kind);
						if (f.deckNodeId > 0)
						{
							hz_sim::DeckInteractResult useRes{};
							const float nowSec = (float)impl_->levelTimeMs * 0.001f;
							if (hz_sim::ShipDeckGraph::Get().UseInteractiveNode(f.deckNodeId, nowSec, useRes))
							{
								if (Player* pl = GetPlayer(0))
								{
									if (useRes.healthGain > 0)
										pl->health = std::min(pl->max_health, pl->health + (float)useRes.healthGain);
									if (useRes.armorGain > 0)
										pl->SetArmorValue(std::min(100, pl->GetArmorValue() + useRes.armorGain));
								}
							}
						}
					}
				}
			}
			impl_->prevUseButtonDown = useDown;
			cmd.angles[0] = (short)(viewPitchDeg * (65536.0f / 360.0f));
			cmd.angles[1] = (short)(viewYawDeg * (65536.0f / 360.0f));
			impl_->ge->ClientThink(playerEnt, &cmd);
		}
	}

	impl_->ge->RunFrame(impl_->levelTimeMs, frameTimeMs);
	DrainPendingSectionCommands(*this, impl_->pendingConsoleCmds);
	++impl_->frameCount;
	{
		// Wave 3B (INT-01 / TACT-01) + COMB-01: Unified pillar tick & cross-system synergies.
		const float dtSec = (float)frameTimeMs * 0.001f;
		const float nowSec = (float)impl_->levelTimeMs * 0.001f;
		auto& deck = hz_sim::ShipDeckGraph::Get();
		deck.TickInteractiveNodes(dtSec, nowSec);
		hz_sim::TransporterEnhancerManager::Get().TickTacticalTransports(dtSec, nowSec);
		hz_sim::CombatHitPipeline::Get().TickComboPrimers(nowSec);

		bool nearCryoOrRep = false;
		if (Player* pl = GetPlayer(0))
		{
			const float pOrg[3] = { pl->origin.x, pl->origin.y, pl->origin.z };
			const int secId = deck.FindSectorAtPoint(pOrg);
			const auto alertFx = deck.GetSectorAlertEffects(secId);
			hz_sim::UnifiedAiSystem::Get().SetGlobalVisionRangeMult(alertFx.aiVisionRangeMult);
			nearCryoOrRep = deck.IsNearCryoOrReplicator(pOrg);
			if (deck.IsPointInCryoCloud(pOrg))
			{
				Weapon* w = pl->GetActiveWeapon(WEAPON_DUAL);
				if (!w) w = pl->GetActiveWeapon(WEAPON_RIGHT);
				if (!w) w = pl->GetActiveWeapon(WEAPON_LEFT);
				if (w)
				{
					auto& ts = w->GetThermalStateMutable();
					ts.heat = 0.0f;
					ts.phase = hz_sim::ThermalPhase::Nominal;
					ts.ventProgress = 0.0f;
					ts.overloadLocked = false;
				}
			}
		}

		// COMB-01: Step active Thermal Core projectiles and apply radial blast / Borg break / console detonation.
		std::vector<hz_sim::ThermalCoreDetonation> coreDets;
		hz_sim::WeaponOverheatSystem::Get().TickThermalCores(dtSec, nearCryoOrRep, coreDets);
		for (const auto& det : coreDets)
		{
			const float radSq = det.radius * det.radius;
			for (int i = 1; i < impl_->numGEnts; ++i)
			{
				gentity_t* ge = impl_->EntByNum(i);
				if (!ge || !ge->inuse || !ge->entity)
					continue;
				const float dx = ge->s.origin[0] - det.pos[0];
				const float dy = ge->s.origin[1] - det.pos[1];
				const float dz = ge->s.origin[2] - det.pos[2];
				const float dSq = dx * dx + dy * dy + dz * dz;
				if (dSq > radSq)
					continue;
				if (det.breaksBorgAdaptation)
					hz_sim::BorgAdaptationManager::Get().BreakDroneAdaptation(i, 12.0f);
				const float dist = std::sqrt(dSq);
				const float falloff = 1.0f - std::clamp(dist / std::max(1.0f, det.radius), 0.0f, 1.0f);
				const float dmg = det.damage * (0.35f + 0.65f * falloff);
				Vector dir = (dist > 1e-3f) ? Vector(dx / dist, dy / dist, dz / dist) : Vector(0.0f, 0.0f, 1.0f);
				Entity* attacker = (impl_->EntByNum(0) && impl_->EntByNum(0)->entity) ? impl_->EntByNum(0)->entity : ge->entity;
				ge->entity->Damage(attacker, attacker, dmg, Vector(det.pos[0], det.pos[1], det.pos[2]), dir, dir,
									(int)(220.0f * falloff), 0, MOD_EXPLOSION);
			}
			if (det.detonatesConsoles)
			{
				hz_sim::DmgCascadeManager::Get().TriggerExplosion(det.pos, det.radius, impl_->levelTimeMs);
			}
		}
	}
	{
		hz_sim::BorgSyncPulse pulse{};
		if (hz_sim::BorgAdaptationManager::Get().ConsumeLastSyncPulse(pulse))
		{
			impl_->latchedSyncPulse = pulse;
			impl_->syncPulseExpireMs = impl_->levelTimeMs + 900;
		}
		if (hz_sim::BorgAdaptationManager::Get().ConsumeShieldAdaptedWarn())
		{
			impl_->adaptedWarnExpireMs = impl_->levelTimeMs + 1500;
		}
	}
	if (hz_diag::Enabled())
	{
		hz_diag::Get().serverTicks++;
		if (const gentity_t* pe = impl_->EntByNum(0); pe && pe->inuse && pe->client)
			hz_diag::RecordPlayerZ(pe->client->ps.origin[2]);
		for (int i = 1; i < impl_->numGEnts; ++i)
		{
			const gentity_t* e = impl_->EntByNum(i);
			if (!e || !e->inuse || e->s.modelindex <= 0)
				continue;
			const size_t csIdx = (size_t)(CS_MODELS + e->s.modelindex);
			if (csIdx < impl_->configstrings.size() && !impl_->configstrings[csIdx].empty() &&
				impl_->configstrings[csIdx][0] == '*')
			{
				hz_diag::RecordDoorState(i, e->s.origin, e->s.angles);
			}
		}
	}

	if (impl_->ge->error_message)
	{
		impl_->lastError = impl_->ge->error_message;
		return false;
	}
	return true;
}

void HazardServer::SetCvar(const std::string& name, const std::string& value)
{
	if (impl_ && !name.empty())
		impl_->SetCvar(name.c_str(), value.c_str());
}

void HazardServer::SetSubTickState(float tickAlpha, bool hasLiveAngles, float livePitchDeg, float liveYawDeg)
{
	if (!impl_)
		return;
	impl_->subTickAlpha = std::clamp(std::isfinite(tickAlpha) ? tickAlpha : 1.0f, 0.0f, 1.0f);
	impl_->hasLiveViewAngles = hasLiveAngles && std::isfinite(livePitchDeg) && std::isfinite(liveYawDeg);
	if (impl_->hasLiveViewAngles)
	{
		impl_->liveViewAngles[0] = livePitchDeg;
		impl_->liveViewAngles[1] = liveYawDeg;
		impl_->liveViewAngles[2] = 0.0f;
	}
}

bool HazardServer::ConsoleCommand(const std::string& cmdLine)
{
	if (!impl_->initialized || !impl_->ge)
		return false;
	gHost = impl_;
	impl_->cmdArgs.clear();
	impl_->cmdArgsJoined.clear();
	size_t i = 0;
	while (i < cmdLine.size())
	{
		while (i < cmdLine.size() && std::isspace((unsigned char)cmdLine[i])) ++i;
		if (i >= cmdLine.size()) break;
		if (cmdLine[i] == '"')
		{
			++i;
			const size_t s = i;
			while (i < cmdLine.size() && cmdLine[i] != '"') ++i;
			impl_->cmdArgs.push_back(cmdLine.substr(s, i - s));
			if (i < cmdLine.size() && cmdLine[i] == '"') ++i;
		}
		else
		{
			const size_t s = i;
			while (i < cmdLine.size() && !std::isspace((unsigned char)cmdLine[i])) ++i;
			impl_->cmdArgs.push_back(cmdLine.substr(s, i - s));
		}
	}
	for (size_t k = 1; k < impl_->cmdArgs.size(); ++k)
	{
		if (k > 1) impl_->cmdArgsJoined += ' ';
		impl_->cmdArgsJoined += impl_->cmdArgs[k];
	}
	if (!impl_->cmdArgs.empty())
	{
		const std::string cmdLower = ToLower(impl_->cmdArgs[0]);
		auto findPlayerWeapon = [&]() -> Weapon* {
			Player* pl = GetPlayer(0);
			if (!pl) return nullptr;
			if (Weapon* w = pl->GetActiveWeapon(WEAPON_DUAL)) return w;
			if (Weapon* w = pl->GetActiveWeapon(WEAPON_RIGHT)) return w;
			return pl->GetActiveWeapon(WEAPON_LEFT);
		};
		auto parseBitOrId = [](const std::string& tok, bool isPerk) -> uint32_t {
			if (tok.empty()) return 0u;
			if (std::isdigit((unsigned char)tok[0]))
				return (uint32_t)std::strtoul(tok.c_str(), nullptr, 0);
			const std::string low = ToLower(tok);
			if (!isPerk)
			{
				size_t cnt = 0;
				const auto* defs = hz_sim::ProgressionSystem::GetAllWeaponModules(cnt);
				for (size_t k = 0; k < cnt; ++k)
				{
					if (ToLower(defs[k].id) == low || ToLower(defs[k].name) == low)
						return defs[k].bit;
				}
			}
			else
			{
				size_t cnt = 0;
				const auto* defs = hz_sim::ProgressionSystem::GetAllOfficerPerks(cnt);
				for (size_t k = 0; k < cnt; ++k)
				{
					if (ToLower(defs[k].id) == low || ToLower(defs[k].name) == low)
						return defs[k].bit;
				}
			}
			return 0u;
		};

		if (cmdLower == "maglock")
		{
			hz_sim::ZeroGSystem::Get().ToggleMagLock();
			return true;
		}
		if (cmdLower == "bash" || cmdLower == "melee_bash")
		{
			if (Player* pl = GetPlayer(0))
				pl->ExecuteKineticBash();
			return true;
		}
		if (cmdLower == "shield_discharge")
		{
			if (Player* pl = GetPlayer(0))
				pl->ExecuteShieldDischarge();
			return true;
		}
		if (cmdLower == "eva_dash")
		{
			if (Player* pl = GetPlayer(0))
				pl->ExecuteEvaDash();
			return true;
		}
		if (cmdLower == "overload_toss")
		{
			Player* pl = GetPlayer(0);
			Weapon* w = findPlayerWeapon();
			if (pl && w)
			{
				const float eye[3] = {
					pl->origin.x,
					pl->origin.y,
					pl->origin.z + (float)pl->viewheight
				};
				float fwd[3] = {};
				AngleVectorsLeft(pl->client->ps.viewangles, fwd, nullptr, nullptr);
				const bool inVac = hz_sim::ZeroGSystem::Get().IsPointInVacuum(eye);
				hz_sim::ThermalCoreEvent ev{};
				hz_sim::WeaponOverheatSystem::Get().TryEjectThermalCore(
					w->getName().c_str(), w->GetThermalStateMutable(), eye, fwd, 560.0f, inVac, ev);
			}
			return true;
		}
		if (cmdLower == "deck_alert")
		{
			auto& deck = hz_sim::ShipDeckGraph::Get();
			if (impl_->cmdArgs.size() >= 2)
			{
				const std::string a = ToLower(impl_->cmdArgs[1]);
				if (a == "normal" || a == "0") deck.SetShipAlertMode(hz_sim::DeckAlertLevel::Normal);
				else if (a == "yellow" || a == "1") deck.SetShipAlertMode(hz_sim::DeckAlertLevel::Yellow);
				else if (a == "red" || a == "2") deck.SetShipAlertMode(hz_sim::DeckAlertLevel::Red);
				else if (a == "blackout" || a == "3") deck.SetShipAlertMode(hz_sim::DeckAlertLevel::Blackout);
				else if (a == "blue" || a == "bluealert" || a == "4") deck.SetShipAlertMode(hz_sim::DeckAlertLevel::BlueAlert);
				else deck.CycleShipAlertMode();
			}
			else
			{
				deck.CycleShipAlertMode();
			}
			return true;
		}
		if (cmdLower == "deck_use")
		{
			if (Player* pl = GetPlayer(0))
			{
				const float pOrg[3] = { pl->origin.x, pl->origin.y, pl->origin.z };
				hz_sim::DeckInteractResult res{};
				const float nowSec = (float)impl_->levelTimeMs * 0.001f;
				if (hz_sim::ShipDeckGraph::Get().UseNearestInteractiveNode(pOrg, 140.0f, nowSec, res))
				{
					if (res.healthGain > 0)
						pl->health = std::min(pl->max_health, pl->health + (float)res.healthGain);
					if (res.armorGain > 0)
						pl->SetArmorValue(std::min(100, pl->GetArmorValue() + res.armorGain));
				}
			}
			return true;
		}
		if (cmdLower == "holo_decoy")
		{
			if (Player* pl = GetPlayer(0))
			{
				float fwd[3] = {};
				AngleVectorsLeft(pl->client->ps.viewangles, fwd, nullptr, nullptr);
				const float dPos[3] = {
					pl->origin.x + fwd[0] * 110.0f,
					pl->origin.y + fwd[1] * 110.0f,
					pl->origin.z
				};
				hz_sim::UnifiedAiSystem::Get().DeployHoloDecoy(dPos, pl->client->ps.viewangles[1], 10.0f);
			}
			return true;
		}
		if (cmdLower == "hack_turret")
		{
			if (Player* pl = GetPlayer(0))
			{
				int bestEnt = -1;
				float bestDistSq = 320.0f * 320.0f;
				for (int i = 1; i < impl_->numGEnts; ++i)
				{
					gentity_t* ge = impl_->EntByNum(i);
					if (!ge || !ge->inuse || !ge->entity)
						continue;
					const std::string cn = ToLower(ge->entity->getClassname());
					if (cn.find("turret") == std::string::npos && cn.find("sentry") == std::string::npos &&
						cn.find("drone") == std::string::npos)
						continue;
					const float dx = ge->s.origin[0] - pl->origin.x;
					const float dy = ge->s.origin[1] - pl->origin.y;
					const float dz = ge->s.origin[2] - pl->origin.z;
					const float d2 = dx * dx + dy * dy + dz * dz;
					if (d2 < bestDistSq)
					{
						bestDistSq = d2;
						bestEnt = i;
					}
				}
				if (bestEnt > 0)
					hz_sim::UnifiedAiSystem::Get().HackTurretToFriendly(bestEnt, 45.0f);
			}
			return true;
		}
		if (cmdLower == "trans_turret" || cmdLower == "trans_supply" || cmdLower == "trans_blink")
		{
			if (Player* pl = GetPlayer(0))
			{
				float fwd[3] = {};
				AngleVectorsLeft(pl->client->ps.viewangles, fwd, nullptr, nullptr);
				const float pOrg[3] = { pl->origin.x, pl->origin.y, pl->origin.z };
				const float dist = (cmdLower == "trans_blink") ? 520.0f : 180.0f;
				const float aimPos[3] = {
					pOrg[0] + fwd[0] * dist,
					pOrg[1] + fwd[1] * dist,
					pOrg[2]
				};
				auto act = hz_sim::TacticalTransportAction::BeamAutoTurret;
				if (cmdLower == "trans_supply") act = hz_sim::TacticalTransportAction::BeamSupplyCrate;
				else if (cmdLower == "trans_blink") act = hz_sim::TacticalTransportAction::SiteToSiteBlink;
				hz_sim::TacticalTransportResult res{};
				const float nowSec = (float)impl_->levelTimeMs * 0.001f;
				if (hz_sim::TransporterEnhancerManager::Get().TriggerTacticalTransport(
						act, pOrg, aimPos, pl->client->ps.viewangles[1], nowSec, res))
				{
					if (act == hz_sim::TacticalTransportAction::BeamSupplyCrate)
					{
						pl->health = std::min(pl->max_health, pl->health + res.healthRestored);
					}
					else if (act == hz_sim::TacticalTransportAction::SiteToSiteBlink)
					{
						pl->setOrigin(Vector(res.targetPos[0], res.targetPos[1], res.targetPos[2]));
					}
				}
			}
			return true;
		}
		if (cmdLower == "squad_combo")
		{
			if (Player* pl = GetPlayer(0))
			{
				auto ab = hz_sim::SquadComboAbility::ChellEpsOverload;
				if (impl_->cmdArgs.size() >= 2)
				{
					const std::string a = ToLower(impl_->cmdArgs[1]);
					if (a == "jurot" || a == "tachyon" || a == "2") ab = hz_sim::SquadComboAbility::JurotTachyonWave;
					else if (a == "korban" || a == "suppress" || a == "3") ab = hz_sim::SquadComboAbility::KorbanSuppressFire;
				}
				float fwd[3] = {};
				AngleVectorsLeft(pl->client->ps.viewangles, fwd, nullptr, nullptr);
				int bestEnt = -1;
				float bestScore = -1.0f;
				float bestPos[3] = { pl->origin.x + fwd[0] * 240.0f, pl->origin.y + fwd[1] * 240.0f, pl->origin.z + 40.0f };
				for (int i = 1; i < impl_->numGEnts; ++i)
				{
					gentity_t* ge = impl_->EntByNum(i);
					if (!ge || !ge->inuse || !ge->entity || ge->entity->health <= 0.0f)
						continue;
					const float dx = ge->s.origin[0] - pl->origin.x;
					const float dy = ge->s.origin[1] - pl->origin.y;
					const float dz = ge->s.origin[2] - pl->origin.z;
					const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
					if (dist < 16.0f || dist > 1024.0f) continue;
					const float dot = (dx * fwd[0] + dy * fwd[1] + dz * fwd[2]) / dist;
					if (dot > 0.75f && dot > bestScore)
					{
						bestScore = dot;
						bestEnt = i;
						bestPos[0] = ge->s.origin[0];
						bestPos[1] = ge->s.origin[1];
						bestPos[2] = ge->s.origin[2];
					}
				}
				if (bestEnt > 0)
				{
					const float nowSec = (float)impl_->levelTimeMs * 0.001f;
					hz_sim::SquadCommandManager::Get().OrderSquadComboAbility(ab, bestEnt, bestPos, nowSec);
				}
			}
			return true;
		}
		if (cmdLower == "phaser_mode")
		{
			if (Weapon* w = findPlayerWeapon())
			{
				if (impl_->cmdArgs.size() >= 2)
				{
					const std::string mArg = ToLower(impl_->cmdArgs[1]);
					int mode = (int)hz_sim::PhaserMode::Kill;
					if (mArg == "stun" || mArg == "0") mode = 0;
					else if (mArg == "kill" || mArg == "1") mode = 1;
					else if (mArg == "wide" || mArg == "widebeam" || mArg == "2") mode = 2;
					else if (mArg == "overload" || mArg == "3") mode = 3;
					else mode = std::atoi(mArg.c_str()) & 3;
					w->SetPhaserMode(static_cast<hz_sim::PhaserMode>(mode));
				}
				else
				{
					w->CycleSpecialPhaserMode();
				}
				impl_->SetCvar("hz_phaser_mode", std::to_string((int)w->GetPhaserMode()).c_str());
			}
			return true;
		}
		if (cmdLower == "remodulate")
		{
			if (Weapon* w = findPlayerWeapon())
				w->Remodulate();
			impl_->adaptedWarnExpireMs = 0;
			return true;
		}
		if (cmdLower == "squad_formup" || cmdLower == "squad_search" ||
			cmdLower == "squad_secure" || cmdLower == "squad_recall")
		{
			int stance = 0;
			if (cmdLower == "squad_search") stance = 1;
			else if (cmdLower == "squad_secure") stance = 2;
			else if (cmdLower == "squad_recall") stance = 3;
			if (Player* pl = GetPlayer(0))
				pl->SetSquadStanceCmd(stance);
			else
				hz_sim::SquadCommandManager::Get().SetStance(static_cast<hz_sim::SquadStance>(stance));
			return true;
		}
		if (cmdLower == "eps_alloc" && impl_->cmdArgs.size() >= 3)
		{
			auto parseCh = [](const std::string& s) -> int {
				const std::string l = ToLower(s);
				if (l == "forcefields" || l == "0") return 0;
				if (l == "gravity" || l == "1") return 1;
				if (l == "lighting" || l == "sensors" || l == "lightingsensors" || l == "2") return 2;
				if (l == "turrets" || l == "medbays" || l == "turretsmedbays" || l == "3") return 3;
				return std::atoi(l.c_str());
			};
			auto& eps = hz_sim::EpsGridManager::Get();
			if (ToLower(impl_->cmdArgs[1]) == "delta" && impl_->cmdArgs.size() >= 4)
			{
				const int ch = parseCh(impl_->cmdArgs[2]);
				const int d = std::atoi(impl_->cmdArgs[3].c_str());
				if (ch >= 0 && ch < 4)
				{
					const auto chan = static_cast<hz_sim::EpsChannel>(ch);
					eps.SetChannelAllocation(chan, eps.GetChannelAllocation(chan) + d);
				}
			}
			else
			{
				const int ch = parseCh(impl_->cmdArgs[1]);
				const int mw = std::atoi(impl_->cmdArgs[2].c_str());
				if (ch >= 0 && ch < 4)
					eps.SetChannelAllocation(static_cast<hz_sim::EpsChannel>(ch), mw);
			}
			return true;
		}
		if (cmdLower == "eps_profile" && impl_->cmdArgs.size() >= 2)
		{
			const int p = std::clamp(std::atoi(impl_->cmdArgs[1].c_str()), 0, 3);
			hz_sim::EpsGridManager::Get().ApplyProfile(static_cast<hz_sim::EpsProfile>(p));
			return true;
		}
		if (cmdLower == "eps_cycle")
		{
			hz_sim::EpsGridManager::Get().CycleProfile();
			return true;
		}
		if (cmdLower == "prog_unlock_module" && impl_->cmdArgs.size() >= 2)
		{
			const uint32_t bit = parseBitOrId(impl_->cmdArgs[1], false);
			if (bit != 0u)
				hz_sim::ProgressionSystem::Get().PurchaseModule(bit);
			return true;
		}
		if (cmdLower == "prog_equip_module" && impl_->cmdArgs.size() >= 2)
		{
			const uint32_t bit = parseBitOrId(impl_->cmdArgs[1], false);
			if (bit != 0u)
			{
				auto& prog = hz_sim::ProgressionSystem::Get();
				const bool equip = (impl_->cmdArgs.size() >= 3)
					? (std::atoi(impl_->cmdArgs[2].c_str()) != 0)
					: !prog.IsModuleEquipped(bit);
				prog.EquipModule(bit, equip);
			}
			return true;
		}
		if (cmdLower == "prog_unlock_perk" && impl_->cmdArgs.size() >= 2)
		{
			const uint32_t bit = parseBitOrId(impl_->cmdArgs[1], true);
			if (bit != 0u)
				hz_sim::ProgressionSystem::Get().PurchasePerk(bit);
			return true;
		}
		if (cmdLower == "dialog_choice" && impl_->cmdArgs.size() >= 2)
		{
			const int idx = std::atoi(impl_->cmdArgs[1].c_str());
			if (idx < 0)
				hz_sim::HubDialogueManager::Get().EndDialogue();
			else
				hz_sim::HubDialogueManager::Get().SelectChoice(idx);
			return true;
		}
	}
	if (impl_->ge->ConsoleCommand() != qfalse)
	{
		DrainPendingSectionCommands(*this, impl_->pendingConsoleCmds);
		return true;
	}
	// Forward player-scoped commands (skipcinematic, use, weapnext, give, god, noclip).
	if (impl_->mapLoaded && impl_->ge->ClientCommand)
	{
		impl_->ge->ClientCommand(0);
		return true;
	}
	return false;
}

namespace
{

constexpr char kSaveMetaMagic[4] = { 'H', 'Z', 'M', 'T' };
constexpr uint32_t kSaveMetaVersion = 1u;

bool WriteSaveMetaStr(FILE* fp, const std::string& s)
{
	const uint32_t len = (uint32_t)s.size();
	if (std::fwrite(&len, sizeof(len), 1, fp) != 1)
		return false;
	return len == 0 || std::fwrite(s.data(), 1, len, fp) == len;
}

bool ReadSaveMetaStr(FILE* fp, std::string& out, uint32_t maxLen)
{
	uint32_t len = 0;
	if (std::fread(&len, sizeof(len), 1, fp) != 1 || len > maxLen)
		return false;
	out.resize(len);
	return len == 0 || std::fread(out.data(), 1, len, fp) == len;
}

void WriteSaveMetaFile(const fs::path& metaPath, const HostState& host)
{
	std::error_code ec;
	if (metaPath.has_parent_path())
		fs::create_directories(metaPath.parent_path(), ec);
	FILE* fp = std::fopen(metaPath.string().c_str(), "wb");
	if (!fp)
		return;
	const uint32_t ver = kSaveMetaVersion;
	const uint32_t numObj = (uint32_t)host.objectives.size();
	const uint32_t numInfo = (uint32_t)host.missionInfos.size();
	bool ok = std::fwrite(kSaveMetaMagic, 1, 4, fp) == 4 &&
			  std::fwrite(&ver, sizeof(ver), 1, fp) == 1 &&
			  std::fwrite(&numObj, sizeof(numObj), 1, fp) == 1;
	for (uint32_t i = 0; ok && i < numObj; ++i)
	{
		const ObjectiveEntry& o = host.objectives[i];
		const uint8_t flags = (uint8_t)((o.show ? 1u : 0u) | (o.complete ? 2u : 0u) | (o.failed ? 4u : 0u));
		ok = WriteSaveMetaStr(fp, o.name) &&
			 WriteSaveMetaStr(fp, o.description) &&
			 std::fwrite(&flags, 1, 1, fp) == 1;
	}
	ok = ok && std::fwrite(&numInfo, sizeof(numInfo), 1, fp) == 1;
	for (uint32_t i = 0; ok && i < numInfo; ++i)
	{
		const InfoEntry& mi = host.missionInfos[i];
		const uint8_t show = mi.show ? 1u : 0u;
		ok = WriteSaveMetaStr(fp, mi.name) &&
			 WriteSaveMetaStr(fp, mi.shader) &&
			 WriteSaveMetaStr(fp, mi.data) &&
			 std::fwrite(&show, 1, 1, fp) == 1;
	}
	std::fclose(fp);
}

void ReadSaveMetaFile(const fs::path& metaPath, HostState& host)
{
	FILE* fp = std::fopen(metaPath.string().c_str(), "rb");
	if (!fp)
		return;
	char magic[4] = {};
	uint32_t ver = 0, numObj = 0, numInfo = 0;
	bool ok = std::fread(magic, 1, 4, fp) == 4 &&
			  std::memcmp(magic, kSaveMetaMagic, 4) == 0 &&
			  std::fread(&ver, sizeof(ver), 1, fp) == 1 &&
			  ver == kSaveMetaVersion &&
			  std::fread(&numObj, sizeof(numObj), 1, fp) == 1 &&
			  numObj <= 4096u;
	std::vector<ObjectiveEntry> objs;
	if (ok)
		objs.reserve(numObj);
	for (uint32_t i = 0; ok && i < numObj; ++i)
	{
		ObjectiveEntry o;
		uint8_t flags = 0;
		ok = ReadSaveMetaStr(fp, o.name, 4096u) &&
			 ReadSaveMetaStr(fp, o.description, 16384u) &&
			 std::fread(&flags, 1, 1, fp) == 1;
		o.show = (flags & 1u) != 0;
		o.complete = (flags & 2u) != 0;
		o.failed = (flags & 4u) != 0;
		if (ok)
			objs.push_back(std::move(o));
	}
	ok = ok && std::fread(&numInfo, sizeof(numInfo), 1, fp) == 1 && numInfo <= 4096u;
	std::vector<InfoEntry> infos;
	if (ok)
		infos.reserve(numInfo);
	for (uint32_t i = 0; ok && i < numInfo; ++i)
	{
		InfoEntry mi;
		uint8_t show = 0;
		ok = ReadSaveMetaStr(fp, mi.name, 4096u) &&
			 ReadSaveMetaStr(fp, mi.shader, 4096u) &&
			 ReadSaveMetaStr(fp, mi.data, 16384u) &&
			 std::fread(&show, 1, 1, fp) == 1;
		mi.show = show != 0;
		if (ok)
			infos.push_back(std::move(mi));
	}
	std::fclose(fp);
	if (ok)
	{
		host.objectives = std::move(objs);
		host.missionInfos = std::move(infos);
	}
}

} // namespace

bool HazardServer::WriteLevelSave(const std::string& saveName, std::string& err)
{
	if (!impl_->mapLoaded || !impl_->ge)
	{
		err = "no map loaded";
		return false;
	}
	const std::string cleanSave = CleanRelPath(saveName.c_str());
	if (cleanSave.empty())
	{
		err = "invalid save path";
		return false;
	}
	gHost = impl_;
	impl_->ge->error_message = nullptr;
	impl_->ge->WriteLevel(cleanSave.c_str(), qfalse);
	if (impl_->ge->error_message)
	{
		err = impl_->ge->error_message;
		return false;
	}
	const fs::path baseDir = fs::path(impl_->saveDir.empty() ? impl_->dataDir : impl_->saveDir);
	WriteSaveMetaFile(baseDir / (cleanSave + ".hzmeta"), *impl_);
	return true;
}

bool HazardServer::ReadLevelSave(const std::string& saveName, std::string& err)
{
	if (!impl_->mapLoaded || !impl_->ge)
	{
		err = "no map loaded";
		return false;
	}
	const std::string cleanSave = CleanRelPath(saveName.c_str());
	if (cleanSave.empty())
	{
		err = "invalid save path";
		return false;
	}
	gHost = impl_;
	impl_->ge->error_message = nullptr;
	const qboolean ok = impl_->ge->ReadLevel(cleanSave.c_str());
	if (!ok || impl_->ge->error_message)
	{
		err = impl_->ge->error_message ? impl_->ge->error_message : "ReadLevel returned false";
		return false;
	}
	if (impl_->ge->GetLevelTimeMs)
		impl_->levelTimeMs = impl_->ge->GetLevelTimeMs();
	// Restore objectives/missionInfos wiped by level.CleanUp() inside G_ArchiveLevel.
	const fs::path baseDir = fs::path(impl_->saveDir.empty() ? impl_->dataDir : impl_->saveDir);
	ReadSaveMetaFile(baseDir / (cleanSave + ".hzmeta"), *impl_);
	return true;
}

bool HazardServer::WritePersistant(const std::string& saveName, bool sublevelTransition)
{
	if (!impl_ || !impl_->mapLoaded || !impl_->ge || !impl_->ge->WritePersistant)
		return false;
	const std::string cleanSave = CleanRelPath(saveName.c_str());
	if (cleanSave.empty())
		return false;
	gHost = impl_;
	impl_->ge->error_message = nullptr;
	impl_->ge->WritePersistant(cleanSave.c_str(), sublevelTransition ? qtrue : qfalse);
	return impl_->ge->error_message == nullptr;
}

bool HazardServer::ReadPersistant(const std::string& saveName, bool sublevelTransition)
{
	if (!impl_ || !impl_->mapLoaded || !impl_->ge || !impl_->ge->ReadPersistant)
		return false;
	const std::string cleanSave = CleanRelPath(saveName.c_str());
	if (cleanSave.empty())
		return false;
	gHost = impl_;
	impl_->ge->error_message = nullptr;
	const qboolean ok = impl_->ge->ReadPersistant(cleanSave.c_str(), sublevelTransition ? qtrue : qfalse);
	return ok != qfalse && impl_->ge->error_message == nullptr;
}

void HazardServer::AcknowledgeSentEntities()
{
	if (!impl_ || !impl_->mapLoaded)
		return;
	for (int i = 0; i < impl_->numGEnts; ++i)
	{
		gentity_t* e = impl_->EntByNum(i);
		if (e && e->inuse && (e->svflags & SVF_SENDONCE) && !(e->svflags & SVF_NOCLIENT))
			e->svflags |= SVF_SENT;
	}
}

void HazardServer::UnloadMap()
{
	if (!impl_ || !impl_->mapLoaded)
		return;
	if (impl_->ge && impl_->ge->Cleanup)
	{
		gHost = impl_;
		impl_->ge->Cleanup(qfalse);
	}
	impl_->mapLoaded = false;
	impl_->clientConnected = false;
	impl_->CloseOpenFiles();
	impl_->models.Clear();
	impl_->strPool.Clear();
	impl_->exprCache.clear();
	impl_->aliasMirrorNodes.clear();
	impl_->aliasMirrorActors.clear();
	impl_->objectives.clear();
	impl_->missionInfos.clear();
	impl_->soundQueue.clear();
	impl_->hitMarkQueue.clear();
	impl_->serverCmdQueue.clear();
	impl_->pendingConsoleCmds.clear();
	impl_->soundLenCache.clear();
	impl_->logLines.clear();
	impl_->serverCmdDropCount = 0;
	impl_->soundDropCount = 0;
	impl_->hitMarkDropCount = 0;
	impl_->latchedSyncPulse = hz_sim::BorgSyncPulse{};
	impl_->syncPulseExpireMs = 0;
	impl_->adaptedWarnExpireMs = 0;
	impl_->prevUseButtonDown = false;
	impl_->lastInteractSeq = 0;
	impl_->lastInteractKind = 0;
	hz_sim::WeaponOverheatSystem::Get().Reset();
	impl_->mapName.clear();
}

void HazardServer::Shutdown()
{
	if (!impl_) return;
	if (impl_->initialized && impl_->ge)
	{
		gHost = impl_;
		impl_->ge->Shutdown();
	}
	impl_->CloseOpenFiles();
	if (impl_->debugLinesPtr)
	{
		std::free(impl_->debugLinesPtr);
		impl_->debugLinesPtr = nullptr;
	}
	impl_->ge = nullptr;
	impl_->initialized = false;
	impl_->mapLoaded = false;
	impl_->clientConnected = false;
	impl_->world.Clear();
	impl_->models.Clear();
	impl_->strPool.Clear();
	impl_->soundQueue.clear();
	impl_->hitMarkQueue.clear();
	impl_->serverCmdQueue.clear();
	impl_->soundLenCache.clear();
	impl_->logLines.clear();
	impl_->serverCmdDropCount = 0;
	impl_->soundDropCount = 0;
	impl_->hitMarkDropCount = 0;
	if (gHost == impl_)
		gHost = nullptr;
}

bool HazardServer::IsInitialized() const { return impl_->initialized; }
bool HazardServer::IsMapLoaded() const { return impl_->mapLoaded; }
bool HazardServer::IsSaveAllowed(bool inCamera) const
{
	if (!impl_ || !impl_->mapLoaded)
		return false;
	const gentity_t* pe = impl_->EntByNum(0);
	if (!pe || !pe->inuse || !pe->client)
		return false;
	const playerState_t& ps = pe->client->ps;
	if (ps.stats[STAT_HEALTH] <= 0)
		return false;
	if (level.mission_failed != qfalse || (ps.missionStatus & MISSION_FAILED) != 0)
		return false;
	if (inCamera && level.cinematic != qfalse)
		return false;
	return true;
}
const std::string& HazardServer::DataDir() const { return impl_->dataDir; }
bool HazardServer::ConsumeTimeScale(float& outTimeScale)
{
	if (!impl_ || !impl_->hasPendingTimeScale)
		return false;
	outTimeScale = impl_->pendingTimeScale;
	impl_->hasPendingTimeScale = false;
	return true;
}

ServerStats HazardServer::GetStats() const
{
	ServerStats st;
	st.levelTimeMs = impl_->levelTimeMs;
	st.frameCount = impl_->frameCount;
	st.numEntities = impl_->numGEnts;
	st.registeredModels = impl_->models.ModelCount();
	st.traceCount = impl_->traceCount;
	st.navQueries = impl_->navQueries;
	st.navHits = impl_->navHits;
	st.soundCalls = impl_->soundCalls;
	st.mapName = impl_->mapName;
	st.lastError = impl_->lastError;
	for (int i = 0; i < impl_->numGEnts; ++i)
	{
		if (const gentity_t* e = impl_->EntByNum(i); e && e->inuse)
			++st.activeEntities;
		if (i < (int)impl_->linkedFlags.size() && impl_->linkedFlags[(size_t)i])
			++st.linkedEntities;
	}
	return st;
}

void HazardServer::CollectActiveEntities(std::vector<EntitySnapshot>& out) const
{
	// Reuse existing EntitySnapshot slots & std::string heap capacities across frames
	// instead of destroying/re-allocating ~7,500 strings every render frame (FIX-06).
	size_t writeIdx = 0;
	if ((int)impl_->entWasInUse.size() < impl_->numGEnts)
	{
		impl_->entWasInUse.resize((size_t)impl_->numGEnts, 0);
		impl_->entLastModelIndex.resize((size_t)impl_->numGEnts, -1);
		impl_->entSpawnGen.resize((size_t)impl_->numGEnts, 0);
	}
	for (int i = 0; i < impl_->numGEnts; ++i)
	{
		gentity_t* e = impl_->EntByNum(i);
		if (!e || !e->inuse)
		{
			impl_->entWasInUse[(size_t)i] = 0;
			continue;
		}
		if (!impl_->entWasInUse[(size_t)i] || impl_->entLastModelIndex[(size_t)i] != e->s.modelindex)
		{
			impl_->entWasInUse[(size_t)i] = 1;
			impl_->entLastModelIndex[(size_t)i] = e->s.modelindex;
			impl_->entSpawnGen[(size_t)i] = impl_->nextSpawnGen++;
		}
		if (writeIdx >= out.size())
			out.emplace_back();
		EntitySnapshot& snap = out[writeIdx++];
		snap.modelPath.clear();
		snap.viewmodelPath.clear();
		snap.customShaderPath.clear();
		snap.beamShaderPath.clear();
		snap.loopSoundPath.clear();
		snap.loopSoundVolume = 1.0f;
		snap.loopSoundMinDist = -1.0f;
		snap.hiddenSurfaceMask = 0;
		snap.hidden = false;
		snap.number = e->s.number;
		snap.spawnGen = impl_->entSpawnGen[(size_t)i];
		snap.sendOnce = (e->svflags & SVF_SENDONCE) != 0;
		snap.eType = e->s.eType;
		snap.modelIndex = e->s.modelindex;
		snap.viewmodelIndex = e->s.viewmodelindex;
		snap.bmodel = e->bmodel != qfalse;
		if (snap.bmodel)
		{
			char bmBuf[16];
			std::snprintf(bmBuf, sizeof(bmBuf), "*%d", snap.modelIndex);
			snap.modelPath.assign(bmBuf);
		}
		else if (const auto* m = impl_->models.GetModel(snap.modelIndex))
		{
			snap.modelPath.assign(m->name);
		}
		if (snap.viewmodelIndex > 0)
		{
			if (const auto* vm = impl_->models.GetModel(snap.viewmodelIndex))
				snap.viewmodelPath.assign(vm->name);
		}
		if (e->s.customShader > 0 && (CS_IMAGES + e->s.customShader) < (int)impl_->configstrings.size())
			snap.customShaderPath.assign(impl_->configstrings[(size_t)(CS_IMAGES + e->s.customShader)]);
		if ((e->s.eType == ET_BEAM || e->s.eType == ET_MULTIBEAM) &&
			e->s.tag_num > 0 && (CS_IMAGES + e->s.tag_num) < (int)impl_->configstrings.size())
			snap.beamShaderPath.assign(impl_->configstrings[(size_t)(CS_IMAGES + e->s.tag_num)]);
		if (e->s.loopSound > 0 && (CS_SOUNDS + e->s.loopSound) < (int)impl_->configstrings.size())
		{
			snap.loopSoundPath.assign(impl_->configstrings[(size_t)(CS_SOUNDS + e->s.loopSound)]);
			snap.loopSoundVolume = e->s.loopSoundVolume;
			snap.loopSoundMinDist = e->s.loopSoundMinDist;
		}
		snap.shaderTime = 0.0f;
		const bool hasAbsBounds = (e->absmax[0] > e->absmin[0] || e->absmax[1] > e->absmin[1] || e->absmax[2] > e->absmin[2]);
		for (int a = 0; a < 3; ++a)
		{
			snap.origin[a] = e->currentOrigin[a];
			snap.origin2[a] = e->s.origin2[a];
			snap.angles[a] = e->currentAngles[a];
			snap.mins[a] = e->mins[a];
			snap.maxs[a] = e->maxs[a];
			if (hasAbsBounds)
			{
				snap.absmin[a] = e->absmin[a];
				snap.absmax[a] = e->absmax[a];
			}
			else
			{
				const float lo = std::min(e->mins[a], -16.0f);
				const float hi = std::max(e->maxs[a], 16.0f);
				snap.absmin[a] = e->currentOrigin[a] + lo;
				snap.absmax[a] = e->currentOrigin[a] + hi;
			}
			snap.attachOffset[a] = e->s.attach_offset[a];
			snap.attachAnglesOffset[a] = e->s.attach_angles_offset[a];
		}
		snap.scale = (e->s.scale > 0.0f) ? e->s.scale : 1.0f;
		snap.alpha = e->s.alpha;
		snap.animationRate = (e->s.animationRate > 0.0f && std::isfinite(e->s.animationRate)) ? e->s.animationRate : 1.0f;
		snap.anim = e->s.anim;
		snap.frame = e->s.frame;
		snap.torsoAnim = e->s.torso_anim;
		snap.torsoFrame = e->s.torso_frame;
		snap.skinNum = e->s.skinNum;
		snap.renderfx = e->s.renderfx;
		snap.eFlags = e->s.eFlags;
		snap.solid = (int)e->solid;
		snap.constantLight = e->s.constantLight;
		snap.affectingViewModes = e->s.affectingViewModes;
		snap.parent = e->s.parent;
		snap.tagNum = e->s.tag_num;
		snap.attachUseAngles = e->s.attach_use_angles != qfalse;
		for (int b = 0; b < EntitySnapshot::kMaxBoneControllers && b < NUM_BONE_CONTROLLERS; ++b)
		{
			snap.boneTag[b] = e->s.bone_tag[b];
			for (int k = 0; k < 4; ++k)
				snap.boneQuat[b][k] = e->s.bone_quat[b][k];
			for (int k = 0; k < 3; ++k)
				snap.boneAngles[b][k] = e->s.bone_angles[b][k];
			snap.boneHasAngles[b] = (e->s.bone_tag[b] >= 0);
		}
		for (int m = 0; m < EntitySnapshot::kMaxMorphControllers && m < NUM_MORPH_CONTROLLERS; ++m)
		{
			snap.morphIndex[m] = e->s.morph_controllers[m].index;
			snap.morphPercent[m] = e->s.morph_controllers[m].percent;
		}
		if (!snap.bmodel && snap.modelIndex > 0)
		{
			if (const auto* md = impl_->models.GetModel(snap.modelIndex))
			{
				const int nSurf = std::min((int)md->surfaces.size(), 64);
				uint64_t hmask = 0;
				for (int s = 0; s < nSurf; ++s)
				{
					const bool dynNoDraw = (s < MAX_MODEL_SURFACES) && ((e->s.surfaces[s] & MDL_SURFACE_NODRAW) != 0);
					const bool defNoDraw = (s >= MAX_MODEL_SURFACES) && ((md->surfaces[(size_t)s].flags & dfo_model::kSurfNoDraw) != 0);
					if (dynNoDraw || defNoDraw)
						hmask |= (1ULL << s);
				}
				snap.hiddenSurfaceMask = hmask;
			}
		}
		// RF_DONTDRAW suppresses mesh drawing only; keep entity in snapshot so
		// ghost FX entities (e.g. fx-beamsparkle.tik) still run client emitters/sounds.
		snap.hidden = (e->svflags & SVF_NOCLIENT) != 0;
		snap.cloakState = ((e->s.eFlags & hz_sim::kEfCloakActive) != 0)
			? (((e->s.eFlags & hz_sim::kEfCloakFlicker) != 0) ? 1 : 2)
			: 0;
		snap.tachyonTagged = (e->s.eFlags & hz_sim::kEfTachyonTagged) != 0;
		snap.magBootsActive = (e->s.eFlags & hz_sim::kEfMagBootsActive) != 0;
		snap.suitShieldActive = (e->s.eFlags & hz_sim::kEfSuitShieldActive) != 0;
		snap.actorDowned = (e->s.eFlags & hz_sim::kEfActorDowned) != 0;
		// ACT-01: reset reused slot acting fields and populate from ActorActingManager.
		snap.actingPose = 0;
		snap.emotionTag = 0;
		snap.emotionWeight = 0.0f;
		snap.facialProfileFlags = hz_sim::ActorActingManager::InferFacialProfileFlags(snap.modelPath.c_str());
		snap.hasHandIk = false;
		snap.handIkSide = 1;
		snap.handIkWorldPos[0] = snap.handIkWorldPos[1] = snap.handIkWorldPos[2] = 0.0f;
		snap.handIkWorldNormal[0] = 0.0f;
		snap.handIkWorldNormal[1] = 0.0f;
		snap.handIkWorldNormal[2] = 1.0f;
		snap.lcarsTapRateHz = 0.0f;
		snap.hasGazeOverride = false;
		snap.gazeWorldPos[0] = snap.gazeWorldPos[1] = snap.gazeWorldPos[2] = 0.0f;
		if (const auto* act = hz_sim::ActorActingManager::Get().FindActor(snap.number))
		{
			snap.actingPose = static_cast<int>(act->actingPose);
			snap.emotionTag = static_cast<int>(act->emotionTag);
			snap.emotionWeight = act->emotionWeight;
			snap.facialProfileFlags |= act->facialProfileFlags;
			snap.hasHandIk = act->hasHandIk;
			snap.handIkSide = static_cast<int>(act->handIkSide);
			for (int k = 0; k < 3; ++k)
			{
				snap.handIkWorldPos[k] = act->handIkWorldPos[k];
				snap.handIkWorldNormal[k] = act->handIkWorldNormal[k];
				snap.gazeWorldPos[k] = act->gazeWorldPos[k];
			}
			snap.lcarsTapRateHz = act->lcarsTapRateHz;
			snap.hasGazeOverride = act->hasGazeOverride;
		}
	}
	out.resize(writeIdx);
}

bool HazardServer::GetPlayerSnapshot(PlayerSnapshot& out) const
{
	out = PlayerSnapshot{};
	if (!impl_ || !impl_->mapLoaded)
		return false;
	const gentity_t* pe = impl_->EntByNum(0);
	if (!pe || !pe->inuse || !pe->client)
		return false;
	const playerState_t& ps = pe->client->ps;
	out.valid = true;
	out.hasPrevOrigin = impl_->hasPrevPlayerOrigin;
	out.tickAlpha = impl_->subTickAlpha;
	out.hasLiveViewAngles = impl_->hasLiveViewAngles;
	out.cameraCutBit = (ps.camera_flags & CF_CAMERA_CUT_BIT) != 0;
	for (int a = 0; a < 3; ++a)
	{
		out.origin[a] = ps.origin[a];
		out.prevOrigin[a] = impl_->hasPrevPlayerOrigin ? impl_->prevPlayerOrigin[a] : ps.origin[a];
		out.velocity[a] = ps.velocity[a];
		out.viewangles[a] = ps.viewangles[a];
		out.liveViewAngles[a] = impl_->hasLiveViewAngles ? impl_->liveViewAngles[a] : ps.viewangles[a];
		out.cameraOrigin[a] = ps.camera_origin[a];
		out.cameraAngles[a] = ps.camera_angles[a];
	}
	for (int a = 0; a < 4; ++a)
		out.blend[a] = ps.blend[a];
	out.letterbox = (float)ps.stats[STAT_LETTERBOX] / 100.0f;
	out.cinematic = ps.stats[STAT_CINEMATIC] != 0;
	out.useCamera = (ps.pm_flags & PMF_CAMERA_VIEW) != 0;
	out.viewheight = (ps.viewheight != 0) ? (float)ps.viewheight : 85.0f;
	out.fov = (ps.fov >= 5.0f && ps.fov <= 175.0f) ? ps.fov : 80.0f;
	out.health = ps.stats[STAT_HEALTH];
	out.armor = ps.stats[STAT_ARMOR_LEVEL];
	out.ammo = ps.stats[STAT_AMMO_LEFT];
	out.maxAmmo = ps.stats[STAT_MAXAMMO_LEFT];
	out.clipAmmo = ps.stats[STAT_CLIPAMMO_LEFT];
	out.maxClipAmmo = ps.stats[STAT_MAXCLIPAMMO_LEFT];
	out.shotsLeft = ps.stats[STAT_NUM_SHOTS_LEFT];
	out.maxShotsLeft = ps.stats[STAT_MAX_NUM_SHOTS_LEFT];
	out.shotsRight = ps.stats[STAT_NUM_SHOTS_RIGHT];
	out.pmFlags = ps.pm_flags;
	out.viewModeMask = ps.viewMode;
	out.dialogEntNum = ps.dialogEntnum;
	if (ps.dialogSoundIndex > 0 && (CS_SOUNDS + ps.dialogSoundIndex) < (int)impl_->configstrings.size())
		out.dialogSoundPath = impl_->configstrings[(size_t)(CS_SOUNDS + ps.dialogSoundIndex)];
	out.bossHealth = ps.stats[STAT_BOSSHEALTH];
	if (ps.stats[STAT_BOSSNAME_CONFIGINDEX] > 0 &&
		ps.stats[STAT_BOSSNAME_CONFIGINDEX] < (int)impl_->configstrings.size())
		out.bossName = impl_->configstrings[(size_t)ps.stats[STAT_BOSSNAME_CONFIGINDEX]];
	int weapIdx = ps.activeItems[ITEM_NAME_WEAPON_DUAL];
	if (weapIdx <= 0)
		weapIdx = ps.activeItems[ITEM_NAME_WEAPON_LEFT];
	if (weapIdx <= 0)
		weapIdx = ps.activeItems[ITEM_NAME_WEAPON_RIGHT];
	if (weapIdx > 0 && (CS_ITEMS + weapIdx) < (int)impl_->configstrings.size())
		out.weaponName = impl_->configstrings[(size_t)(CS_ITEMS + weapIdx)];
	if (CS_SOUNDTRACK < (int)impl_->configstrings.size())
		out.soundtrack = impl_->configstrings[CS_SOUNDTRACK];
	if (CS_FOGINFO < (int)impl_->configstrings.size() && !impl_->configstrings[CS_FOGINFO].empty())
	{
		int cull = 0, fog = 0;
		float dist = 0.0f, r = 0.0f, g = 0.0f, b = 0.0f;
		if (std::sscanf(impl_->configstrings[CS_FOGINFO].c_str(), "%d %d %f %f %f %f", &cull, &fog, &dist, &r, &g, &b) == 6)
		{
			out.farplaneFog = (fog != 0 || cull != 0) && dist > 16.0f;
			out.farplaneDist = dist;
			out.farplaneColor[0] = r;
			out.farplaneColor[1] = g;
			out.farplaneColor[2] = b;
		}
	}
	else if (impl_->farplaneDist > 16)
	{
		out.farplaneFog = impl_->farplaneCull;
		out.farplaneDist = (float)impl_->farplaneDist;
	}
	out.windDirection[0] = impl_->windDirection[0];
	out.windDirection[1] = impl_->windDirection[1];
	out.windDirection[2] = impl_->windDirection[2];
	out.windIntensity = impl_->windIntensity;
	static_assert(MAX_LIGHTING_GROUPS == 32, "PlayerSnapshot::dynamicLights size must match MAX_LIGHTING_GROUPS");
	out.weatherType = impl_->weatherType;
	out.weatherIntensity = impl_->weatherIntensity;
	out.reverbType = ps.reverb_type;
	out.reverbLevel = ps.reverb_level;
	{
		// Matches eaxmodes[] in src/game/ef2/game/q_shared.c (not exported from libef2_fgame.so).
		static constexpr const char* kEaxModeNames[] = {
			"generic", "paddedcell", "room", "bathroom", "livingroom",
			"stoneroom", "auditorium", "concerthall", "cave", "arena",
			"hangar", "carpetedhallway", "hallway", "stonecorridor", "alley",
			"forest", "city", "mountains", "quarry", "plain",
			"parkinglot", "sewerpipe", "underwater", "drugged", "dizzy",
			"psychotic"
		};
		static_assert(std::size(kEaxModeNames) == eax_totalnumber, "kEaxModeNames must match eax_totalnumber");
		if (ps.reverb_type >= 0 && ps.reverb_type < eax_totalnumber)
			out.reverbZone = kEaxModeNames[ps.reverb_type];
	}
	out.dynamicLights = impl_->dynamicLights;
	out.musicMood = ps.current_music_mood;
	out.fallbackMusicMood = ps.fallback_music_mood;

	// M1/M2/M3 system snapshots (Thermal, Weapon Mode, Borg Adapt, Zero-G, Squad, EPS, Prog, Cloak, Enhancers, Hub Dialogue, Holodeck).
	if (const hz_sim::ActiveWeaponThermalTelemetry therm = hz_sim::GetActiveWeaponThermal(GetPlayer(0)); therm.valid)
	{
		out.weaponHeat = therm.heat;
		out.weaponOverheated = (therm.phase == static_cast<uint8_t>(hz_sim::ThermalPhase::Overheated) ||
								therm.phase == static_cast<uint8_t>(hz_sim::ThermalPhase::VentPenalty));
		if (therm.phase == static_cast<uint8_t>(hz_sim::ThermalPhase::VentPenalty))
			out.weaponOverheatState = 2;
		else if (therm.phase == static_cast<uint8_t>(hz_sim::ThermalPhase::Overheated))
			out.weaponOverheatState = 1;
		else
			out.weaponOverheatState = 0;
		out.weaponVentProgress = therm.ventProgress;
		out.coolWinMin = therm.coolWinMin;
		out.coolWinMax = therm.coolWinMax;
		out.weaponMode = static_cast<int>(therm.phaserMode);
		out.weaponFreqBand = therm.freqBand;
		out.inVacuum = therm.inVacuum;
	}
	{
		const auto& zg = hz_sim::ZeroGSystem::Get().GetPlayerState();
		out.zeroGMode = static_cast<int>(zg.mode);
		out.inVacuum = out.inVacuum || zg.inVacuum;
		out.o2Pct = zg.o2Pct;
		out.helmetSealed = zg.helmetSealed || out.inVacuum;
		hz_sim::ZeroGSystem::NormalizeOrUp(zg.magNormal, out.magNormal);
	}
	{
		const auto& deck = hz_sim::ShipDeckGraph::Get();
		out.deckAlertLevel = static_cast<int>(deck.GetAlertAtPoint(out.origin));
		out.sectorPressure = deck.GetPressureAtPoint(out.origin);
		std::vector<hz_sim::EpsConduitLink> links;
		deck.ExportEpsConduitLinks(links);
		out.epsConduits.clear();
		out.epsConduits.reserve(links.size());
		for (const auto& lnk : links)
		{
			PlayerSnapshot::EpsConduitSnapshot snap{};
			for (int k = 0; k < 3; ++k)
			{
				snap.from[k] = lnk.from[k];
				snap.to[k] = lnk.to[k];
			}
			snap.powered = lnk.powered;
			snap.kind = lnk.kind;
			out.epsConduits.push_back(snap);
		}
		const auto& decoy = hz_sim::UnifiedAiSystem::Get().GetActiveHoloDecoy();
		out.holoDecoyActive = decoy.active;
		for (int k = 0; k < 3; ++k) out.holoDecoyPos[k] = decoy.pos[k];
		out.holoDecoyYaw = decoy.yawDeg;
		const auto& tur = hz_sim::TransporterEnhancerManager::Get().GetTacticalTurret();
		out.tacticalTurretActive = tur.active;
		for (int k = 0; k < 3; ++k) out.tacticalTurretPos[k] = tur.pos[k];
		out.tacticalTurretYaw = tur.yawDeg;
		const auto& crisis = hz_sim::ShipCrisisDirector::Get();
		const auto& tele = crisis.GetTelegraph();
		if (crisis.GetPhase() == hz_sim::CrisisPhase::Telegraph)
		{
			out.crisisTelegraphKind = static_cast<int>(tele.pendingKind);
			out.crisisTelegraphSec = tele.remainingSec;
		}
	}
	{
		const auto& borg = hz_sim::BorgAdaptationManager::Get();
		out.shieldAdaptedWarn = borg.HasShieldAdaptedWarn() ||
			(impl_->levelTimeMs < impl_->adaptedWarnExpireMs) ||
			(!out.weaponName.empty() && borg.IsAdaptedAt(out.weaponName.c_str(), out.weaponFreqBand, out.origin));
		if (impl_->levelTimeMs < impl_->syncPulseExpireMs && impl_->latchedSyncPulse.active)
		{
			out.collectiveSyncPulse = true;
			out.collectiveSyncOrigin[0] = impl_->latchedSyncPulse.origin[0];
			out.collectiveSyncOrigin[1] = impl_->latchedSyncPulse.origin[1];
			out.collectiveSyncOrigin[2] = impl_->latchedSyncPulse.origin[2];
			out.collectiveSyncRadius = impl_->latchedSyncPulse.radius;
			out.collectiveSyncFreqBand = impl_->latchedSyncPulse.freqBand;
		}
	}
	{
		const auto& sq = hz_sim::SquadCommandManager::Get();
		hz_sim::SquadMemberTelemetry members[hz_sim::kMaxSquadMembers]{};
		sq.GetTelemetry(members);
		for (int i = 0; i < 3; ++i)
		{
			std::snprintf(out.squadMembers[i].name, sizeof(out.squadMembers[i].name), "%s", members[i].name);
			out.squadMembers[i].role = static_cast<int>(members[i].role);
			out.squadMembers[i].healthPct = members[i].healthPct;
			out.squadMembers[i].shieldPct = members[i].shieldPct;
			out.squadMembers[i].status = members[i].status;
		}
		out.squadStance = static_cast<int>(sq.GetStance());
		out.downedBleedoutPct = sq.IsPlayerDowned() ? sq.GetPlayerBleedoutPct() : 0;

		const float* eyeAng = out.useCamera ? out.cameraAngles : out.liveViewAngles;
		const float eyePos[3] = {
			out.useCamera ? out.cameraOrigin[0] : out.origin[0],
			out.useCamera ? out.cameraOrigin[1] : out.origin[1],
			out.useCamera ? out.cameraOrigin[2] : (out.origin[2] + out.viewheight),
		};
		constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
		const float pr = eyeAng[0] * kDegToRad;
		const float yr = eyeAng[1] * kDegToRad;
		const float rr = eyeAng[2] * kDegToRad;
		const float sp = std::sin(pr), cp = std::cos(pr);
		const float sy = std::sin(yr), cy = std::cos(yr);
		const float sr = std::sin(rr), cr = std::cos(rr);
		const float fwd[3] = { cp * cy, cp * sy, -sp };
		const float right[3] = { -sr * sp * cy + cr * sy, -sr * sp * sy - cr * cy, -sr * cp };
		const float up[3] = { cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp };

		// ARCH-02 Pillar 5: unified Triad focus arbitration across SquadContextKind (1..7)
		// and FocusInteractableManager interactables (8..15).
		const std::string lowWep = ToLower(out.weaponName);
		const bool holdingTricorder = (lowWep.find("tricorder") != std::string::npos);
		const bool holdingPhaser = (lowWep.find("phaser") != std::string::npos);
		const hz_sim::FocusedTargetState focused = hz_sim::FocusInteractableManager::Get().ResolveFocus(
			eyePos, fwd, holdingTricorder, holdingPhaser, out.zeroGMode != 0);
		if (focused.valid && focused.kind != hz_sim::FocusInteractKind::None)
		{
			out.ctxMarkerValid = true;
			out.ctxMarkerKind = static_cast<int>(focused.kind);
			out.ctxMarkerPos[0] = focused.worldPos[0];
			out.ctxMarkerPos[1] = focused.worldPos[1];
			out.ctxMarkerPos[2] = focused.worldPos[2];
			out.focusProgressPct = focused.progressPct;
		}
		else
		{
			out.ctxMarkerKind = static_cast<int>(sq.GetContextKind());
			out.ctxMarkerValid = sq.HasPriorityContextTarget() && (out.ctxMarkerKind != 0);
			if (out.ctxMarkerValid)
				sq.GetContextTargetPos(out.ctxMarkerPos);
		}
		out.lastInteractSeq = impl_->lastInteractSeq;
		out.lastInteractKind = impl_->lastInteractKind;
		if (out.ctxMarkerValid)
		{
			switch (static_cast<hz_sim::FocusInteractKind>(out.ctxMarkerKind))
			{
			case hz_sim::FocusInteractKind::SquadRevive:        out.useableHint = "REVIVE"; break;
			case hz_sim::FocusInteractKind::SquadHackRepair:    out.useableHint = "REPAIR"; break;
			case hz_sim::FocusInteractKind::SquadSealBreach:    out.useableHint = "SEAL BREACH"; break;
			case hz_sim::FocusInteractKind::SquadEngage:        out.useableHint = "ENGAGE"; break;
			case hz_sim::FocusInteractKind::SquadHold:          out.useableHint = "HOLD"; break;
			case hz_sim::FocusInteractKind::SquadBreachDoor:    out.useableHint = "BREACH"; break;
			case hz_sim::FocusInteractKind::SquadPlaceEnhancer: out.useableHint = "ENHANCER"; break;
			case hz_sim::FocusInteractKind::Use:                out.useableHint = "USE"; break;
			case hz_sim::FocusInteractKind::Talk:               out.useableHint = "TALK"; break;
			case hz_sim::FocusInteractKind::TricorderScan:      out.useableHint = "SCAN"; break;
			case hz_sim::FocusInteractKind::TricorderRepair:    out.useableHint = "REPAIR"; break;
			case hz_sim::FocusInteractKind::TricorderHack:      out.useableHint = "HACK"; break;
			case hz_sim::FocusInteractKind::PhaserCut:          out.useableHint = "CUT"; break;
			case hz_sim::FocusInteractKind::PhaserWeld:         out.useableHint = "WELD"; break;
			case hz_sim::FocusInteractKind::MagLeap:            out.useableHint = "MAG-LEAP"; break;
			default: break;
			}
			const float dx = out.ctxMarkerPos[0] - eyePos[0];
			const float dy = out.ctxMarkerPos[1] - eyePos[1];
			const float dz = out.ctxMarkerPos[2] - eyePos[2];
			const float zFwd = dx * fwd[0] + dy * fwd[1] + dz * fwd[2];
			const float xRight = dx * right[0] + dy * right[1] + dz * right[2];
			const float yUp = dx * up[0] + dy * up[1] + dz * up[2];
			if (zFwd > 1.0f)
			{
				const float tanHalfX = std::tan(std::clamp(out.fov, 30.0f, 140.0f) * 0.5f * kDegToRad);
				const float tanHalfY = tanHalfX * 0.5625f;
				const float ndcX = xRight / (zFwd * tanHalfX);
				const float ndcY = yUp / (zFwd * tanHalfY);
				out.ctxMarkerScreenX = std::clamp(0.5f + 0.5f * ndcX, 0.06f, 0.94f);
				out.ctxMarkerScreenY = std::clamp(0.5f - 0.5f * ndcY, 0.08f, 0.92f);
			}
			else
			{
				out.ctxMarkerScreenX = (xRight >= 0.0f) ? 0.92f : 0.08f;
				out.ctxMarkerScreenY = 0.84f;
			}
		}
	}
	{
		const auto& eps = hz_sim::EpsGridManager::Get();
		out.epsBudgetMW = eps.GetBudgetMW();
		for (int i = 0; i < 4; ++i)
			out.epsAlloc[i] = eps.GetChannelAllocation(static_cast<hz_sim::EpsChannel>(i));
		out.epsBlackout = eps.IsBlackout();
	}
	{
		const auto& prog = hz_sim::ProgressionSystem::Get();
		out.techData = prog.GetResearchData(hz_sim::ResearchCategory::Tech);
		out.bioData = prog.GetResearchData(hz_sim::ResearchCategory::Bio);
		out.tactData = prog.GetResearchData(hz_sim::ResearchCategory::Tactical);
		out.unlockedModulesMask = prog.GetUnlockedModulesMask();
		out.equippedModulesMask = prog.GetEquippedModulesMask();
		out.perksMask = prog.GetPerksMask();
		out.squadPerksMask = prog.GetSquadPerksMask();
	}
	out.tachyonTargetsVisible = hz_sim::CloakSystemManager::Get().GetTachyonTaggedCount();
	out.enhancersPlaced = hz_sim::TransporterEnhancerManager::Get().GetPlacedCount();
	{
		const auto& dlg = hz_sim::HubDialogueManager::Get();
		out.dialogActive = dlg.IsActive();
		if (const auto* node = dlg.GetCurrentNode(); node && out.dialogActive)
		{
			out.dialogSpeaker = node->speaker;
			out.dialogPrompt = node->prompt;
			out.dialogChoiceCount = std::min(4, (int)node->choices.size());
			for (int i = 0; i < out.dialogChoiceCount; ++i)
				out.dialogChoices[(size_t)i] = node->choices[(size_t)i].text;
		}
	}
	{
		const auto& holo = hz_sim::HolodeckSimManager::Get();
		out.holoMode = static_cast<int>(holo.GetMode());
		out.holoMalfunction = holo.IsMalfunction();
	}
	// Owned weapons & inventory items (CAMP-02).
	if (Player* pl = GetPlayer(0))
	{
		struct RawWeaponEntry
		{
			int order = 0;
			int seq = 0;
			PlayerSnapshot::WeaponSlotSnapshot slot;
		};
		std::vector<RawWeaponEntry> rawWeapons;
		std::set<std::string> seenWeapons;
		std::unordered_map<std::string, size_t> invIndexByName;
		Item* cur = nullptr;
		const int invTotal = pl->NumInventoryItems();
		for (int i = 0; i < invTotal; ++i)
		{
			cur = pl->NextItem(cur);
			if (!cur)
				break;
			const std::string rawName = cur->getName().c_str();
			if (rawName.empty())
				continue;
			const std::string lowName = ToLower(rawName);
			std::string iconPath;
			const int iconIdx = cur->getIcon();
			if (iconIdx > 0 && (CS_IMAGES + iconIdx) < (int)impl_->configstrings.size())
				iconPath = impl_->configstrings[(size_t)(CS_IMAGES + iconIdx)];

			if (cur->isSubclassOf(Weapon))
			{
				if (!seenWeapons.insert(lowName).second)
					continue;
				Weapon* w = static_cast<Weapon*>(cur);
				RawWeaponEntry entry;
				entry.order = w->GetOrder();
				entry.seq = i;
				entry.slot.name = rawName;
				entry.slot.displayName = PrettyItemName(rawName);
				entry.slot.icon = std::move(iconPath);
				entry.slot.active = (pl->IsActiveWeapon(w) != qfalse);
				entry.slot.available = (w->HasAmmo(FIRE_MODE1) != qfalse) ||
									   (w->HasAmmo(FIRE_MODE2) != qfalse) ||
									   (w->GetUseNoAmmo() != qfalse);

				const str ammoType = w->GetAmmoType(FIRE_MODE1);
				const int reqAmmo = w->GetRequiredAmmo(FIRE_MODE1);
				const bool usesAmmo = (reqAmmo > 0) && (ammoType.length() > 0) &&
									  (ToLower(ammoType.c_str()) != "none");
				if (usesAmmo)
				{
					const int clipSz = w->GetClipSize(FIRE_MODE1);
					const int res = std::max(0, pl->AmmoCount(ammoType));
					const int resMax = std::max(0, pl->MaxAmmoCount(ammoType));
					if (clipSz > 0)
					{
						const int clip = std::max(0, w->ClipAmmo(FIRE_MODE1));
						entry.slot.ammo = (res > 0) ? (clip + res) : clip;
						entry.slot.maxAmmo = (resMax > 0) ? (clipSz + resMax) : clipSz;
					}
					else
					{
						entry.slot.ammo = res;
						entry.slot.maxAmmo = resMax;
					}
				}
				rawWeapons.push_back(std::move(entry));
			}
			else if (cur->isSubclassOf(InventoryItem))
			{
				const int amt = std::max(1, (int)std::lround(cur->getAmount()));
				if (auto it = invIndexByName.find(lowName); it != invIndexByName.end())
				{
					out.ownedInventory[it->second].count += amt;
				}
				else if (out.ownedInventory.size() < 16)
				{
					invIndexByName[lowName] = out.ownedInventory.size();
					PlayerSnapshot::InventorySlotSnapshot invSlot;
					invSlot.name = rawName;
					invSlot.count = amt;
					invSlot.icon = std::move(iconPath);
					out.ownedInventory.push_back(std::move(invSlot));
				}
			}
		}

		std::stable_sort(rawWeapons.begin(), rawWeapons.end(),
			[](const RawWeaponEntry& a, const RawWeaponEntry& b) {
				const int ao = (a.order > 0) ? a.order : 10000;
				const int bo = (b.order > 0) ? b.order : 10000;
				if (ao != bo) return ao < bo;
				return a.seq < b.seq;
			});

		const size_t wepCap = std::min<size_t>(rawWeapons.size(), 16u);
		out.ownedWeapons.reserve(wepCap);
		for (size_t wi = 0; wi < wepCap; ++wi)
		{
			out.ownedWeapons.push_back(std::move(rawWeapons[wi].slot));
			out.weaponsMask |= (1u << (wi + 1));
			if (out.ownedWeapons.back().active && out.activeWeaponIndex < 0)
				out.activeWeaponIndex = (int)wi;
		}
		if (out.activeWeaponIndex < 0 && !out.weaponName.empty())
		{
			const std::string activeLow = ToLower(out.weaponName);
			for (size_t wi = 0; wi < out.ownedWeapons.size(); ++wi)
			{
				if (ToLower(out.ownedWeapons[wi].name) == activeLow)
				{
					out.ownedWeapons[wi].active = true;
					out.activeWeaponIndex = (int)wi;
					break;
				}
			}
		}
	}
	// Optical zoom mode & FOV (matches zoom.rml / DF3_HudZoomModeName: 1=binoculars, 2=disruptor/sniper, 3=nvg).
	{
		const bool pmZoom = (ps.pm_flags & PMF_ZOOM) != 0;
		const bool pmNvg = (ps.pm_flags & PMF_NIGHTVISION) != 0;
		const bool fovZoomed = !out.cinematic && !out.useCamera && (out.fov >= 5.0f && out.fov < 65.0f);
		if (pmZoom || fovZoomed)
		{
			const std::string lowWep = ToLower(out.weaponName);
			out.zoomFov = out.fov;
			if (lowWep.find("tricorder") != std::string::npos || lowWep.find("binoc") != std::string::npos)
				out.zoomMode = 1;
			else
				out.zoomMode = 2;
		}
		else if (pmNvg && !out.cinematic && !out.useCamera)
		{
			out.zoomMode = 3;
			out.zoomFov = out.fov;
		}
	}
	if (out.useableHint.empty() && (ps.pm_flags & PMF_LEVELEXIT) != 0)
		out.useableHint = "USE";
	out.missionFailed = (level.mission_failed != qfalse) || ((ps.missionStatus & MISSION_FAILED) != 0);
	if (CS_FAILEDREASON < (int)impl_->configstrings.size())
		out.missionFailedReason = impl_->configstrings[CS_FAILEDREASON];
	return true;
}

void HazardServer::GetObjectives(std::vector<ObjectiveSnapshot>& out) const
{
	out.clear();
	if (!impl_)
		return;
	out.reserve(impl_->objectives.size());
	for (const auto& o : impl_->objectives)
	{
		ObjectiveSnapshot snap;
		snap.name = o.name;
		snap.description = o.description;
		snap.show = o.show;
		snap.complete = o.complete;
		snap.failed = o.failed;
		out.push_back(std::move(snap));
	}
}

dfo_model::ModelRegistry& HazardServer::ModelsMutable() { return impl_->models; }

bool HazardServer::EnsureModelAnimLoaded(int modelIndex, int animNum)
{
	if (!impl_ || animNum < 0) return false;
	auto* m = impl_->models.GetModel(modelIndex);
	if (!m) return false;
	return impl_->models.EnsureAnimClipLoaded(*m, animNum);
}

bool HazardServer::ReadVfsFile(const std::string& relPath, std::vector<uint8_t>& out) const
{
	if (!impl_) return false;
	std::string dummyErr;
	return impl_->ReadFileBytes(relPath, out, dummyErr);
}

float HazardServer::MeasureSoundLength(const std::string& relPath) const
{
	if (!impl_) return 0.0f;
	return ResolveAndMeasureSoundLength(*impl_, relPath.c_str());
}

void HazardServer::DrainSoundEvents(std::vector<SoundEvent>& out)
{
	out.clear();
	if (!impl_) return;
	out.swap(impl_->soundQueue);
}

void HazardServer::DrainHitMarkEvents(std::vector<HitMarkEvent>& out)
{
	out.clear();
	if (!impl_) return;
	out.swap(impl_->hitMarkQueue);
}

void HazardServer::DrainDmgPanelEvents(std::vector<DmgPanelEventSnapshot>& out)
{
	out.clear();
	if (!impl_ || !impl_->mapLoaded) return;
	std::vector<hz_sim::DmgPanelEvent> evs;
	hz_sim::DmgCascadeManager::Get().PopPendingExtinguishEvents(evs);
	out.reserve(evs.size());
	for (const auto& ev : evs)
	{
		DmgPanelEventSnapshot snap;
		snap.origin[0] = ev.origin[0];
		snap.origin[1] = ev.origin[1];
		snap.origin[2] = ev.origin[2];
		snap.radius = ev.radius;
		out.push_back(snap);
	}
}

void HazardServer::GetHullBreaches(std::vector<HullBreachSnapshot>& out) const
{
	out.clear();
	if (!impl_ || !impl_->mapLoaded) return;
	const auto& windows = hz_sim::HullBreachManager::Get().GetWindows();
	out.reserve(windows.size());
	for (const auto& w : windows)
	{
		HullBreachSnapshot snap;
		snap.id = w.id;
		snap.origin[0] = w.origin[0];
		snap.origin[1] = w.origin[1];
		snap.origin[2] = w.origin[2];
		snap.stage = static_cast<int>(w.stage);
		snap.pullRadius = w.pullRadius;
		out.push_back(snap);
	}
}

void HazardServer::DrainServerCommands(std::vector<std::string>& out)
{
	out.clear();
	if (!impl_) return;
	out.swap(impl_->serverCmdQueue);
}

void HazardServer::DrainConsoleCommands(std::vector<std::string>& out)
{
	out.clear();
	if (!impl_) return;
	while (!impl_->pendingConsoleCmds.empty())
	{
		out.push_back(std::move(impl_->pendingConsoleCmds.front()));
		impl_->pendingConsoleCmds.pop_front();
	}
}

namespace
{
HazardServer* gActiveServer = nullptr;
} // namespace

HazardServer* ActiveServer() { return gActiveServer; }
void SetActiveServer(HazardServer* server) { gActiveServer = server; }

const std::vector<std::string>& HazardServer::LogLines() const { return impl_->logLines; }
const WorldCollision& HazardServer::World() const { return impl_->world; }
int HazardServer::PointContents(const float p[3]) const { return (p && IsMapLoaded()) ? impl_->world.PointContents(p, 0) : 0; }
int HazardServer::PointLiquidContentsDf3(const float p[3]) const
{
	// Translate EF2 liquid bits (LAVA=1<<3, SLIME=1<<4, WATER=1<<5) to canonical DF3
	// flags (tr_underwater.h kContentsLava/kContentsWater/kContentsSlime) for the Vulkan underwater pass.
	const int ef2 = PointContents(p);
	int df3 = 0;
	if (ef2 & (1 << 3))
		df3 |= 0x00000002;
	if (ef2 & (1 << 5))
		df3 |= 0x00000004;
	if (ef2 & (1 << 4))
		df3 |= 0x00020000;
	return df3;
}
const dfo_model::ModelRegistry& HazardServer::Models() const { return impl_->models; }

void HazardServer::SetLogCallback(std::function<void(int, const std::string&)> cb)
{
	impl_->logCb = std::move(cb);
}

bool QueryActiveNavPath(const float startZUp[3],
						const float endZUp[3],
						std::vector<std::array<float, 3>>& outWaypoints)
{
	if (!gHost || !gHost->world.HasNavMesh())
		return false;
	++gHost->navQueries;

	// AI-02: merge UnifiedAiSystem NavCostField hazards + active ZeroG vacuum breaches
	// so Detour pathfinding itself routes around plasma fires, forcefields, and breaches.
	std::vector<NavHazardZone> navHazards;
	for (const auto& uh : hz_sim::UnifiedAiSystem::Get().GetHazards())
	{
		if (!uh.active || uh.radius <= 1.0f)
			continue;
		NavHazardZone z{};
		z.origin[0] = uh.origin[0];
		z.origin[1] = uh.origin[1];
		z.origin[2] = uh.origin[2];
		z.radius = uh.radius;
		z.costMultiplier = std::max(1.5f, uh.costMultiplier);
		navHazards.push_back(z);
	}
	std::vector<hz_sim::BreachHazardSphere> hazards;
	hz_sim::ZeroGSystem::Get().GetActiveBreachHazards(hazards);
	for (const auto& bh : hazards)
	{
		if (!bh.active || bh.radius <= 1.0f)
			continue;
		NavHazardZone z{};
		z.origin[0] = bh.origin[0];
		z.origin[1] = bh.origin[1];
		z.origin[2] = bh.origin[2];
		z.radius = bh.radius;
		z.costMultiplier = 10.0f;
		navHazards.push_back(z);
	}

	const bool ok = gHost->world.FindNavPath(
		startZUp, endZUp, outWaypoints,
		navHazards.empty() ? nullptr : navHazards.data(),
		(int)navHazards.size());
	if (!ok)
		return false;
	++gHost->navHits;

	if (!hazards.empty() && !outWaypoints.empty())
	{
		constexpr float kSafetyPad = 48.0f;
		// 1. Push any intermediate waypoints that fall inside an active unsealed breach hazard sphere.
		for (size_t wi = 1; wi + 1 < outWaypoints.size(); ++wi)
		{
			auto& wp = outWaypoints[wi];
			for (const auto& h : hazards)
			{
				if (!h.active || h.radius <= 1.0f)
					continue;
				const float safeR = h.radius + kSafetyPad;
				const float dx = wp[0] - h.origin[0];
				const float dy = wp[1] - h.origin[1];
				const float dz = wp[2] - h.origin[2];
				if (dx * dx + dy * dy + dz * dz >= safeR * safeR)
					continue;
				float lenXY = std::sqrt(dx * dx + dy * dy);
				float ux = (lenXY > 1e-3f) ? (dx / lenXY) : 1.0f;
				float uy = (lenXY > 1e-3f) ? (dy / lenXY) : 0.0f;
				float cand[3] = { h.origin[0] + ux * safeR, h.origin[1] + uy * safeR, wp[2] };
				float snapped[3]{};
				if (gHost->world.NearestNavPoint(cand, snapped))
				{
					const float sdx = snapped[0] - h.origin[0];
					const float sdy = snapped[1] - h.origin[1];
					if (sdx * sdx + sdy * sdy >= h.radius * h.radius)
					{
						wp[0] = snapped[0];
						wp[1] = snapped[1];
						wp[2] = snapped[2];
						continue;
					}
				}
				wp[0] = cand[0];
				wp[1] = cand[1];
			}
		}

		// 2. Reroute straight segments that pass directly through an active breach hazard sphere.
		std::vector<std::array<float, 3>> filtered;
		filtered.reserve(std::min<size_t>(64, outWaypoints.size() * (hazards.size() + 1)));
		filtered.push_back(outWaypoints[0]);
		for (size_t wi = 0; wi + 1 < outWaypoints.size(); ++wi)
		{
			const std::array<float, 3> a = filtered.back();
			const std::array<float, 3> b = outWaypoints[wi + 1];
			for (const auto& h : hazards)
			{
				if (!h.active || h.radius <= 1.0f || filtered.size() >= 64)
					continue;
				const float safeR = h.radius + kSafetyPad;
				const float abx = b[0] - a[0];
				const float aby = b[1] - a[1];
				const float abz = b[2] - a[2];
				const float len2 = abx * abx + aby * aby + abz * abz;
				if (len2 < 1e-4f)
					continue;
				const float t = std::clamp(((h.origin[0] - a[0]) * abx + (h.origin[1] - a[1]) * aby + (h.origin[2] - a[2]) * abz) / len2, 0.0f, 1.0f);
				const float cx = a[0] + t * abx;
				const float cy = a[1] + t * aby;
				const float cz = a[2] + t * abz;
				const float dx = cx - h.origin[0];
				const float dy = cy - h.origin[1];
				const float dz = cz - h.origin[2];
				if (dx * dx + dy * dy + dz * dz >= safeR * safeR)
					continue;
				float ux = dx;
				float uy = dy;
				float dXY = std::sqrt(ux * ux + uy * uy);
				if (dXY < 1e-3f)
				{
					const float abXY = std::sqrt(abx * abx + aby * aby);
					ux = (abXY > 1e-3f) ? (-aby / abXY) : 1.0f;
					uy = (abXY > 1e-3f) ? (abx / abXY) : 0.0f;
				}
				else
				{
					ux /= dXY;
					uy /= dXY;
				}
				float detour[3] = { h.origin[0] + ux * safeR, h.origin[1] + uy * safeR, cz };
				float snapped[3]{};
				if (gHost->world.NearestNavPoint(detour, snapped))
				{
					const float sdx = snapped[0] - h.origin[0];
					const float sdy = snapped[1] - h.origin[1];
					if (sdx * sdx + sdy * sdy >= h.radius * h.radius)
					{
						filtered.push_back({ snapped[0], snapped[1], snapped[2] });
						continue;
					}
				}
				filtered.push_back({ detour[0], detour[1], detour[2] });
			}
			filtered.push_back(b);
		}
		outWaypoints.swap(filtered);
	}
	return true;
}

bool QueryActiveNavNearest(const float posZUp[3], float outZUp[3])
{
	if (!gHost || !gHost->world.HasNavMesh())
		return false;
	return gHost->world.NearestNavPoint(posZUp, outZUp);
}

} // namespace hz_sv
