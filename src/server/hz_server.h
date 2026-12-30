/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef HZ_SERVER_HAZARD_SERVER_H
#define HZ_SERVER_HAZARD_SERVER_H

// Native single-player server host for Star Trek: Elite Force II fgame
// (FGAME-02 / FGAME-03). Connects ef2_fgame directly to .dfw collision,
// .dfnav Recast/Detour navigation, and dfo_model::ModelRegistry.

#include "src/server/hz_world_col.h"

#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace dfo_model
{
class ModelRegistry;
} // namespace dfo_model

namespace hz_sv
{

struct ServerStats
{
	int levelTimeMs = 0;
	int frameCount = 0;
	int numEntities = 0;
	int activeEntities = 0;
	int linkedEntities = 0;
	int registeredModels = 0;
	int traceCount = 0;
	int navQueries = 0;
	int navHits = 0;
	int soundCalls = 0;
	std::string mapName;
	std::string lastError;
};

struct EntitySnapshot
{
	static constexpr int kMaxBoneControllers = 5;
	static constexpr int kMaxMorphControllers = 10;

	int number = 0;
	int eType = 0;
	int modelIndex = 0;
	int viewmodelIndex = 0;
	std::string modelPath;
	std::string viewmodelPath;
	std::string customShaderPath;
	std::string beamShaderPath;
	std::string loopSoundPath;
	float loopSoundVolume = 1.0f;
	float loopSoundMinDist = 0.0f;
	float shaderTime = 0.0f;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float origin2[3] = { 0.0f, 0.0f, 0.0f };
	float angles[3] = { 0.0f, 0.0f, 0.0f };
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	float absmin[3] = { 0.0f, 0.0f, 0.0f };
	float absmax[3] = { 0.0f, 0.0f, 0.0f };
	float scale = 1.0f;
	float alpha = 1.0f;
	float animationRate = 1.0f;
	int anim = 0;
	int frame = 0;
	int torsoAnim = 0;
	int torsoFrame = 0;
	int skinNum = 0;
	int renderfx = 0;
	int eFlags = 0;
	int solid = 0;
	uint32_t constantLight = 0;
	uint32_t affectingViewModes = 0;
	int parent = kEntityNumNone;
	int tagNum = -1;
	bool attachUseAngles = false;
	float attachOffset[3] = { 0.0f, 0.0f, 0.0f };
	float attachAnglesOffset[3] = { 0.0f, 0.0f, 0.0f };
	int boneTag[kMaxBoneControllers] = { -1, -1, -1, -1, -1 };
	float boneQuat[kMaxBoneControllers][4] = {};
	float boneAngles[kMaxBoneControllers][3] = {};
	bool boneHasAngles[kMaxBoneControllers] = {};
	int morphIndex[kMaxMorphControllers] = { -1, -1, -1, -1, -1, -1, -1, -1, -1, -1 };
	float morphPercent[kMaxMorphControllers] = {};
	bool bmodel = false;
	bool hidden = false;
	bool sendOnce = false;
	uint32_t spawnGen = 0;
	uint64_t hiddenSurfaceMask = 0;
	int cloakState = 0; // 0=Revealed, 1=Flickering, 2=Cloaked
	bool tachyonTagged = false;
	bool magBootsActive = false;
	bool suitShieldActive = false;
	bool actorDowned = false;

	// ACT-01: procedural acting, emotion, Vulcan/species facial profile, LCARS Hand IK, gaze override.
	int actingPose = 0;
	int emotionTag = 0;
	float emotionWeight = 0.0f;
	uint32_t facialProfileFlags = 0;
	bool hasHandIk = false;
	int handIkSide = 1;
	float handIkWorldPos[3] = { 0.0f, 0.0f, 0.0f };
	float handIkWorldNormal[3] = { 0.0f, 0.0f, 1.0f };
	float lcarsTapRateHz = 0.0f;
	bool hasGazeOverride = false;
	float gazeWorldPos[3] = { 0.0f, 0.0f, 0.0f };
};

struct SquadMemberSnapshot
{
	char name[16] = {};
	int role = 2;
	int healthPct = 100;
	int shieldPct = 100;
	int status = 0;
};

struct DmgPanelEventSnapshot
{
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float radius = 96.0f;
};

struct HullBreachSnapshot
{
	int id = 0;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	int stage = 0;
	float pullRadius = 512.0f;
};

struct PlayerSnapshot
{
	bool valid = false;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float prevOrigin[3] = { 0.0f, 0.0f, 0.0f };
	bool hasPrevOrigin = false;
	float tickAlpha = 1.0f;
	float velocity[3] = { 0.0f, 0.0f, 0.0f };
	float viewangles[3] = { 0.0f, 0.0f, 0.0f };
	float liveViewAngles[3] = { 0.0f, 0.0f, 0.0f };
	bool hasLiveViewAngles = false;
	float cameraOrigin[3] = { 0.0f, 0.0f, 0.0f };
	float cameraAngles[3] = { 0.0f, 0.0f, 0.0f };
	bool cameraCutBit = false;
	float blend[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	float letterbox = 0.0f;
	bool cinematic = false;
	bool useCamera = false;
	float viewheight = 85.0f;
	float fov = 80.0f;
	int health = 100;
	int armor = 0;
	int ammo = -1;
	int maxAmmo = 0;
	int clipAmmo = 0;
	int maxClipAmmo = 0;
	int shotsLeft = 0;
	int maxShotsLeft = 0;
	int shotsRight = 0;
	int pmFlags = 0;
	uint32_t viewModeMask = 0;
	int dialogEntNum = -1;
	std::string dialogSoundPath;
	int bossHealth = 0;
	std::string bossName;
	std::string weaponName;
	std::string soundtrack;
	int musicMood = 0;
	int fallbackMusicMood = 0;
	bool farplaneFog = false;
	float farplaneDist = 0.0f;
	float farplaneColor[3] = { 0.0f, 0.0f, 0.0f };
	float windDirection[3] = { 0.0f, 0.0f, 0.0f };
	float windIntensity = 0.0f;
	int weatherType = 0;
	int weatherIntensity = 0;
	int reverbType = 0;
	float reverbLevel = 0.0f;
	std::string reverbZone;
	std::array<float, 32> dynamicLights{};

	// Thermal, weapon mode & shield adaptation (R1 / PHASER-01 / BORG-01).
	float weaponHeat = 0.0f;
	bool weaponOverheated = false;
	int weaponOverheatState = 0; // 0=nominal, 1=overheated, 2=vent_penalty
	float weaponVentProgress = 0.0f;
	float coolWinMin = 0.42f;
	float coolWinMax = 0.66f;
	int weaponMode = 1;
	int weaponFreqBand = 0;
	bool shieldAdaptedWarn = false;
	bool collectiveSyncPulse = false;
	float collectiveSyncOrigin[3] = { 0.0f, 0.0f, 0.0f };
	float collectiveSyncRadius = 1024.0f;
	int collectiveSyncFreqBand = 0;

	// Zero-G / vacuum (ZEROG-01 / ZEROG-02).
	int zeroGMode = 0;
	bool inVacuum = false;
	float o2Pct = 100.0f;
	bool helmetSealed = false;
	float magNormal[3] = { 0.0f, 0.0f, 1.0f };

	// ShipDeckGraph + ShipCrisisDirector + FocusInteractable (ARCH-02).
	int deckAlertLevel = 0; // 0=Normal, 1=Yellow, 2=Red, 3=Blackout
	int crisisTelegraphKind = 0;
	float crisisTelegraphSec = 0.0f;
	float sectorPressure = 1.0f;
	int focusProgressPct = 0;

	// Squad telemetry & contextual marker (SQUAD-01).
	SquadMemberSnapshot squadMembers[3]{};
	int squadStance = 0;
	int downedBleedoutPct = 0;
	bool ctxMarkerValid = false;
	int ctxMarkerKind = 0;
	float ctxMarkerPos[3] = { 0.0f, 0.0f, 0.0f };
	float ctxMarkerScreenX = 0.5f;
	float ctxMarkerScreenY = 0.5f;

	// EPS Power Grid (EPS-01).
	int epsBudgetMW = 100;
	int epsAlloc[4] = { 25, 25, 25, 25 };
	bool epsBlackout = false;

	// Starfleet Progression (PROG-01).
	int techData = 0;
	int bioData = 0;
	int tactData = 0;
	uint32_t unlockedModulesMask = 0;
	uint32_t equippedModulesMask = 0;
	uint32_t perksMask = 0;
	uint32_t squadPerksMask = 0;

	// Cloak / Tachyon & Pattern Enhancers (CLOAK-01 / TRANS-01).
	int tachyonTargetsVisible = 0;
	int enhancersPlaced = 0;

	// Hub Branching Dialogue (HUB-03).
	bool dialogActive = false;
	std::string dialogSpeaker;
	std::string dialogPrompt;
	int dialogChoiceCount = 0;
	std::array<std::string, 4> dialogChoices{};

	// Holodeck Simulation (HOLO-01).
	int holoMode = 0;
	bool holoMalfunction = false;

	// Owned arsenal, inventory, optical zoom, and interactable hint (CAMP-02).
	struct WeaponSlotSnapshot
	{
		std::string name;
		std::string displayName;
		int ammo = -1;
		int maxAmmo = 0;
		bool active = false;
		bool available = false;
		std::string icon;
	};
	std::vector<WeaponSlotSnapshot> ownedWeapons;
	struct InventorySlotSnapshot
	{
		std::string name;
		int count = 1;
		std::string icon;
	};
	std::vector<InventorySlotSnapshot> ownedInventory;
	int activeWeaponIndex = -1;
	uint32_t weaponsMask = 0;
	int zoomMode = 0;
	float zoomFov = 0.0f;
	std::string useableHint;

	// First-person interaction gesture trigger (ANIM-04).
	int lastInteractSeq = 0;
	int lastInteractKind = 0;

	// Wave 3B (INT-01 / TACT-01): 3D EPS conduit links, Holo-Decoy, and tactical turret.
	struct EpsConduitSnapshot
	{
		float from[3] = { 0.0f, 0.0f, 0.0f };
		float to[3] = { 0.0f, 0.0f, 0.0f };
		bool powered = true;
		int kind = 0;
	};
	std::vector<EpsConduitSnapshot> epsConduits;
	bool holoDecoyActive = false;
	float holoDecoyPos[3] = { 0.0f, 0.0f, 0.0f };
	float holoDecoyYaw = 0.0f;
	float holoDecoyRemainingSec = 0.0f;
	bool tacticalTurretActive = false;
	float tacticalTurretPos[3] = { 0.0f, 0.0f, 0.0f };
	float tacticalTurretYaw = 0.0f;
	bool supplyCrateActive = false;
	float supplyCratePos[3] = { 0.0f, 0.0f, 0.0f };
	struct ThermalCoreSnapshot
	{
		float pos[3] = { 0.0f, 0.0f, 0.0f };
		float fuseSec = 0.0f;
	};
	std::vector<ThermalCoreSnapshot> thermalCores;
	float thermalCoreCooldownSec = 0.0f;
	float focusCooldownSec = 0.0f;
	float replicatorBuffRemainingSec = 0.0f;
	bool squadComboReady[3] = { true, true, true };

	// Mission failure state (FIX-09).
	bool missionFailed = false;
	std::string missionFailedReason;
};

struct VfsOps
{
	std::function<bool(const char* relPath, std::vector<uint8_t>& out)> readFile;
	std::function<bool(const char* relPath)> exists;
	std::function<std::vector<std::string>(const char* dir, const char* ext)> listFiles;
};

struct CvarOps
{
	std::function<bool(const char* name, std::string& outVal)> get;
	std::function<void(const char* name, const char* val, int flags)> ensure;
	std::function<void(const char* name, const char* val)> set;
};

struct HostEnv
{
	VfsOps vfs;
	CvarOps cvar;
	float defaultViewheight = 0.0f;
	bool cinematicSkipFallback = false;
	std::string defaultPlayerName;
	std::string defaultPlayerModel;
};

struct ObjectiveSnapshot
{
	std::string name;
	std::string description;
	bool show = false;
	bool complete = false;
	bool failed = false;
};

struct SoundEvent
{
	std::string soundPath;
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	bool hasOrigin = false;
	bool stop = false;
	int entityNum = 0;
	int channel = 0;
	float volume = 1.0f;
	float minDist = 0.0f;
};

struct HitMarkEvent
{
	int entityNum = -1;
	float hitPos[3] = { 0.0f, 0.0f, 0.0f };
	float hitDir[3] = { 0.0f, 0.0f, 0.0f };
	float damage = 0.0f;
	int meansOfDeath = 0;
};

class HazardServer
{
public:
	HazardServer();
	~HazardServer();

	HazardServer(const HazardServer&) = delete;
	HazardServer& operator=(const HazardServer&) = delete;

	// Bind engine/test VFS, Cvar, and campaign defaults before Init().
	void SetHostEnv(HostEnv env);

	// Initialize fgame and VFS rooted at `dataDir`.
	bool Init(const std::string& dataDir, const std::string& saveDir, std::string& err);

	// Load level/<mapName>.dfw (+ optional .dfnav), spawn entities, connect & begin SP client.
	bool LoadMap(const std::string& mapName, std::string& err);

	// Advance simulation by one tick (default 50ms = 20 Hz, EF2 standard sv_fps).
	bool RunFrame(int frameTimeMs = 50,
				  signed char forwardMove = 0,
				  signed char rightMove = 0,
				  int buttons = 0,
				  float viewPitchDeg = 0.0f,
				  float viewYawDeg = 0.0f,
				  signed char upMove = 0);

	// Issue a server console command to fgame (e.g. "status", "god", "give all").
	bool ConsoleCommand(const std::string& cmdLine);

	// Set a server cvar value (creates if missing).
	void SetCvar(const std::string& name, const std::string& value);

	// Publish sub-tick interpolation fraction and unquantized live look angles for smooth 60-240 FPS rendering (REF-01).
	void SetSubTickState(float tickAlpha, bool hasLiveAngles, float livePitchDeg, float liveYawDeg);

	// Save / restore level archive via ef2_fgame's Archiver.
	bool WriteLevelSave(const std::string& saveName, std::string& err);
	bool ReadLevelSave(const std::string& saveName, std::string& err);
	bool WritePersistant(const std::string& saveName, bool sublevelTransition = false);
	bool ReadPersistant(const std::string& saveName, bool sublevelTransition = false);

	// Mark SVF_SENDONCE entities as sent outside const snapshot collection.
	void AcknowledgeSentEntities();

	// Unload current map via fgame Cleanup (keeps fgame initialized for fast return to menu).
	void UnloadMap();

	// Shutdown fgame cleanly.
	void Shutdown();

	bool IsInitialized() const;
	bool IsMapLoaded() const;
	bool IsSaveAllowed(bool inCamera = false) const;
	const std::string& DataDir() const;
	bool ConsumeTimeScale(float& outTimeScale);
	int LevelTimeMs() const;
	ServerStats GetStats() const;
	void CollectActiveEntities(std::vector<EntitySnapshot>& out) const;
	bool GetPlayerSnapshot(PlayerSnapshot& out) const;
	const PlayerSnapshot* GetCachedPlayerSnapshot() const;
	void GetObjectives(std::vector<ObjectiveSnapshot>& out) const;
	void DrainSoundEvents(std::vector<SoundEvent>& out);
	void DrainHitMarkEvents(std::vector<HitMarkEvent>& out);
	void DrainDmgPanelEvents(std::vector<DmgPanelEventSnapshot>& out);
	void GetHullBreaches(std::vector<HullBreachSnapshot>& out) const;
	void DrainServerCommands(std::vector<std::string>& out);
	void DrainConsoleCommands(std::vector<std::string>& out);
	const std::vector<std::string>& LogLines() const;
	const WorldCollision& World() const;
	int PointContents(const float p[3]) const;
	int PointLiquidContentsDf3(const float p[3]) const;
	const dfo_model::ModelRegistry& Models() const;
	dfo_model::ModelRegistry& ModelsMutable();
	bool EnsureModelAnimLoaded(int modelIndex, int animNum);
	bool ReadVfsFile(const std::string& relPath, std::vector<uint8_t>& out) const;
	float MeasureSoundLength(const std::string& relPath) const;

	void SetLogCallback(std::function<void(int level, const std::string& msg)> cb);

private:
	struct Impl;
	Impl* impl_ = nullptr;
};

// Active engine-owned HazardServer accessor (single-player process-local bridge).
HazardServer* ActiveServer();
void SetActiveServer(HazardServer* server);

// Active-server Recast/Detour .dfnav query bridge callable from ef2_fgame navigate.cpp.
bool QueryActiveNavPath(const float startZUp[3],
						const float endZUp[3],
						std::vector<std::array<float, 3>>& outWaypoints);
bool QueryActiveNavNearest(const float posZUp[3], float outZUp[3]);

// Shared Jolt physics step for cgame-side debris pools when active (hz_asset_bridge.cpp).
bool StepSharedPhysics(float dtSec);

} // namespace hz_sv

#endif // HZ_SERVER_HAZARD_SERVER_H
