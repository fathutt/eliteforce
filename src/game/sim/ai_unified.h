/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_AI_UNIFIED_H
#define HZ_SIM_AI_UNIFIED_H

#include "actor_acting.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

class Archiver;

namespace hz_sim
{

enum class AiFaction : uint8_t
{
	Generic = 0,
	Borg = 1,
	Romulan = 2,
	Klingon = 3,
	Hirogen = 4,
	Swarm = 5,
	HazardTeam = 6,
	AmbientCrew = 7,
	Count = 8,
};

enum class NavHazardKind : uint8_t
{
	VacuumBreach = 0,
	PlasmaFire = 1,
	Forcefield = 2,
	FireLane = 3,
};

enum class AiGroupRole : uint8_t
{
	None = 0,
	Suppress = 1,
	Flank = 2,
	FlushGrenade = 3,
	MeleeCharge = 4,
	HoldCover = 5,
	Revive = 6,
	Engineer = 7,
	AmbientWork = 8,
	Evacuate = 9,
};

enum class AiActionKind : uint8_t
{
	None = 0,
	ScriptedOverride = 1,
	MoveTactical = 2,
	UseCover = 3,
	FlankCloaked = 4,
	SuppressFire = 5,
	FlushGrenade = 6,
	MeleeCharge = 7,
	ReactHazard = 8,
	OperateSmartObject = 9,
	ExecuteSquadTask = 10,
	AvoidLineOfFire = 11,
};

enum class AiCalloutKind : uint8_t
{
	None = 0,
	Flanking = 1,
	ShieldsDown = 2,
	BorgAdapted = 3,
	HazardWarning = 4,
	FlushCover = 5,
	SectorClear = 6,
};

struct NavHazardVolume
{
	int id = 0;
	NavHazardKind kind = NavHazardKind::PlasmaFire;
	float origin[3]{};
	float radius = 128.0f;
	float costMultiplier = 8.0f;
	bool active = true;
};

struct CoverSlot
{
	int id = 0;
	float origin[3]{};
	float coverNormal[3]{ 1.0f, 0.0f, 0.0f };
	int reservedByEntNum = -1;
	bool active = true;
};

struct SoundStimulus
{
	float origin[3]{};
	float radius = 512.0f;
	int sourceEntNum = -1;
	float expireTimeSec = 0.0f;
};

struct FactionAiProfile
{
	AiFaction faction = AiFaction::Generic;
	float coverPreference = 0.6f;
	float flankPreference = 0.4f;
	float cloakFlankWeight = 0.0f;
	float meleeOnShieldBreak = 0.0f;
	float hazardAvoidance = 0.8f;
	float blackoutVisionScale = 0.35f;
	float flushCoverDelaySec = 4.5f;
	bool hasMagBoots = false;
	bool collectiveThreatShare = false;
	bool neverTakesCover = false;
	bool usesSniperReposition = false;
};

struct AiDecisionContext
{
	int entNum = -1;
	int groupId = 0;
	AiFaction faction = AiFaction::Generic;
	float origin[3]{};
	float forward[3]{ 1.0f, 0.0f, 0.0f };
	float healthPct = 100.0f;
	float shieldPct = 100.0f;
	bool scriptedLocked = false;
	bool inCombat = false;
	bool hasThreat = false;
	int threatEntNum = -1;
	float threatPos[3]{};
	float threatBehindCoverSec = 0.0f;
	bool isPlayerAlly = false;
	bool hasPlayerPos = false;
	float playerPos[3]{};
	bool playerAimingThroughMe = false;
	float playerAimDir[3]{ 1.0f, 0.0f, 0.0f };
	bool hasSquadOrder = false;
	float squadOrderPos[3]{};
	bool hasSmartObject = false;
	float smartObjectPos[3]{};
	float nowSec = 0.0f;
};

struct AiActorIntent
{
	AiActionKind action = AiActionKind::None;
	AiGroupRole role = AiGroupRole::None;
	bool hasMoveTarget = false;
	float moveTarget[3]{};
	float moveSpeed = 220.0f;
	bool hasLookTarget = false;
	float lookTarget[3]{};
	bool fireWeapon = false;
	bool requestCloak = false;
	bool requestGrenade = false;
	bool avoidingLineOfFire = false;
	ActingPoseKind actingPose = ActingPoseKind::None;
	uint8_t emotionTag = 0;
	AiCalloutKind callout = AiCalloutKind::None;
};

struct AiGroupMemberState
{
	int entNum = -1;
	AiFaction faction = AiFaction::Generic;
	AiGroupRole role = AiGroupRole::None;
	int reservedCoverId = -1;
	float origin[3]{};
};

struct AiGroupBlackboard
{
	int groupId = 0;
	bool hasSharedThreat = false;
	int sharedThreatEntNum = -1;
	float sharedThreatPos[3]{};
	float sharedThreatTimeSec = 0.0f;
	float nextCalloutTimeSec = 0.0f;
	std::vector<AiGroupMemberState> members;
};

struct TurretBlindBerserkState
{
	int entityNum = -1;
	float expireTimeSec = 0.0f;
};

struct ActiveHoloDecoy
{
	bool active = false;
	float pos[3]{};
	float yawDeg = 0.0f;
	float remainingSec = 0.0f;
	float cooldownSec = 0.0f;
	float aggroRadius = 560.0f;
};

struct HackedTurretState
{
	int entityNum = -1;
	float expireTimeSec = 0.0f;
	int originalActorType = -1;
	bool allianceApplied = false;
};

// Pillar 2: Unified 4-layer organic AI pipeline:
//   L1: WorldPerception + NavCostField + CoverIndex
//   L2: AiGroupCoordinator (enemy groups + SQUAD-01 + AmbientCrew)
//   L3: AiBrain + declarative FactionAiProfile (.dfscript) + AiAction
//   L4: AiActorIntent -> locomotion + ANIM-03 + ACT-01
class UnifiedAiSystem
{
public:
	static constexpr int kPlayerSquadGroupId = -100;
	static constexpr int kAmbientCrewGroupId = -200;

	static UnifiedAiSystem& Get();

	void Reset();
	void LoadDefaultFactionProfiles();
	bool LoadFactionProfilesFromText( const char* text );
	const FactionAiProfile& GetFactionProfile( AiFaction faction ) const;
	static AiFaction InferFactionFromName( const char* nameOrArchetype, bool isAlly );
	static AiFaction InferFactionForActor( const char* targetName,
										   const char* archetype,
										   const char* modelName,
										   bool isAlly );

	void AutoPopulateFromWorld();
	bool ShouldEvaluateActorTick( int entNum, float nowSec );

	// Layer 1: NavCostField + CoverIndex + WorldPerception
	static constexpr int kThermalCoreHazardIdOffset = 500000;
	void RegisterHazard( const NavHazardVolume& hazard );
	void ClearHazard( int id );
	void RegisterThermalCoreHazard( int coreId, const float pos[3], float radius );
	void ClearThermalCoreHazard( int coreId );
	const std::vector<NavHazardVolume>& GetHazards() const;
	float EvaluatePointHazardCost( const float pos[3], AiFaction faction ) const;
	float EvaluateSegmentCost( const float a[3], const float b[3], AiFaction faction ) const;
	bool ComputeHazardDetourPoint( const float from[3], const float to[3], AiFaction faction, float outPoint[3] ) const;

	void RegisterCoverSlot( int id, const float origin[3], const float coverNormal[3] );
	void ClearCoverSlots();
	int CoverSlotCount() const { return static_cast<int>( coverSlots_.size() ); }
	int ReserveBestCover( int entNum, const float actorPos[3], const float threatPos[3], float maxRange, float outPos[3] );
	void ReleaseCoverForEntity( int entNum );

	void ReportSoundStimulus( const float origin[3], float radius, int sourceEntNum, float nowSec, float durationSec = 4.0f );
	bool QueryAudibleThreat( const float listenerPos[3], float nowSec, float outPos[3], int* outSourceEnt = nullptr ) const;
	float ComputeEffectiveVisionRange( float baseRange,
									   const float observerPos[3],
									   const float targetPos[3],
									   int targetEntNum,
									   AiFaction observerFaction ) const;

	// Layer 2: GroupBlackboard (enemies, SQUAD-01, AmbientCrew)
	void UpsertGroupMember( int groupId, int entNum, AiFaction faction, const float origin[3] );
	void RemoveGroupMember( int entNum );
	void ShareThreatWithGroup( int groupId, int threatEntNum, const float threatPos[3], float nowSec );
	bool GetSharedGroupThreat( int groupId, float nowSec, float outPos[3], int* outEntNum = nullptr ) const;
	AiGroupRole AssignTacticalRole( int groupId, int entNum, AiFaction faction );
	AiCalloutKind RequestGroupCallout( int groupId, AiCalloutKind desired, float nowSec );

	// Friendly line-of-fire avoidance helper (Halo / Republic Commando feel).
	static bool ComputeLineOfFireSidestep( const float playerPos[3],
										   const float playerAimDir[3],
										   const float allyPos[3],
										   float outTargetPos[3] );

	// COMB-01: blinded turrets/drones attack nearest living actor regardless of faction.
	void TriggerTurretBlindBerserk( int entityNum, float durationSec = 8.0f );
	bool IsTurretBlindBerserk( int entityNum ) const;

	// TACT-01: Holographic Decoy + Turret Hacking + global blackout vision scale.
	static constexpr float kHoloDecoyCooldownSec = 18.0f;
	static constexpr float kHoloDecoyAggroRadius = 560.0f;
	bool DeployHoloDecoy( const float pos[3], float yawDeg, float durationSec = 10.0f );
	void ClearHoloDecoy();
	bool IsHoloDecoyActive() const { return holoDecoy_.active; }
	const ActiveHoloDecoy& GetActiveHoloDecoy() const;

	bool HackTurretToFriendly( int turretEntNum, float durationSec = 45.0f );
	bool IsTurretHackedFriendly( int turretEntNum ) const;
	bool IsTurretHackedFriendly( int turretEntNum, float nowSec ) const;
	void ApplyHackedTurretStateToActor( int entNum, bool hacked );
	AiFaction GetEffectiveFaction( int entNum, AiFaction baseFaction ) const;

	void SetGlobalVisionRangeMult( float mult );
	float GetGlobalVisionRangeMult() const;

	// Layer 3 -> Layer 4: evaluate full organic intent for one actor tick.
	AiActorIntent EvaluateActorIntent( const AiDecisionContext& ctx );

	void Tick( float nowSec );
	void Archive( Archiver& arc );

private:
	UnifiedAiSystem();
	AiGroupBlackboard& FindOrCreateGroup( int groupId );
	const AiGroupBlackboard* FindGroupConst( int groupId ) const;

	std::array<FactionAiProfile, static_cast<size_t>( AiFaction::Count )> profiles_{};
	std::vector<NavHazardVolume> hazards_;
	std::vector<CoverSlot> coverSlots_;
	std::vector<SoundStimulus> sounds_;
	std::vector<AiGroupBlackboard> groups_;
	std::vector<TurretBlindBerserkState> blindBerserkTurrets_;
	std::vector<HackedTurretState> hackedTurrets_;
	ActiveHoloDecoy holoDecoy_{};
	float globalVisionRangeMult_ = 1.0f;
	std::array<float, 1024> lastEvalTimeSec_{};
	float lastTickTimeSec_ = 0.0f;
	bool hasTicked_ = false;
};

} // namespace hz_sim

#endif // HZ_SIM_AI_UNIFIED_H
