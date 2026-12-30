/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_SHIP_DECK_GRAPH_H
#define HZ_SIM_SHIP_DECK_GRAPH_H

#include <array>
#include <cstdint>
#include <vector>

class Archiver;

namespace hz_sim
{

enum class DeckAlertLevel : uint8_t
{
	Normal = 0,
	YellowAlert = 1,
	Yellow = 1,
	RedAlert = 2,
	Red = 2,
	Blackout = 3,
	BlueAlert = 4,
};

enum class CrewAlertPosture : int
{
	Routine = 0,
	Ready = 1,
	BattleStations = 2,
	Emergency = 3,
	EvacSeal = 4,
};

struct DeckAlertEffects
{
	DeckAlertLevel level = DeckAlertLevel::Normal;
	float aiVisionRangeMult = 1.0f;
	float shieldRegenMult = 1.0f;
	float weaponBonusMult = 1.0f;
	float o2EvaMult = 1.0f;
	bool autoEmergencyForcefields = false;
	bool autoSealAirlocks = false;
	bool replicatorsCombatMode = false;
	bool powerTurretsAndFields = true;
	CrewAlertPosture crewPosture = CrewAlertPosture::Routine;
};

enum class DeckInteractiveKind : int
{
	None = 0,
	LcarsForcefield = 1,
	LcarsLighting = 2,
	LcarsGravity = 3,
	LcarsAlertTerminal = 4,
	Replicator = 5,
	CryoPipe = 6,
	PlasmaCoil = 7,
};

struct DeckInteractiveNode
{
	int nodeId = 0;
	DeckInteractiveKind kind = DeckInteractiveKind::None;
	int sectorId = 0;
	int entNum = -1;
	float origin[3]{};
	float targetOrigin[3]{};
	bool hasTargetOrigin = false;
	float health = 60.0f;
	float maxHealth = 60.0f;
	bool activeState = false;
	bool ruptured = false;
	float cooldownUntilSec = 0.0f;
	float effectRemainingSec = 0.0f;
	float effectRadius = 0.0f;
};

struct DeckInteractResult
{
	int nodeId = 0;
	DeckInteractiveKind kind = DeckInteractiveKind::None;
	int sectorId = 0;
	bool success = false;
	bool onCooldown = false;
	float cooldownRemainingSec = 0.0f;
	bool newToggleState = false;
	DeckAlertLevel newAlertLevel = DeckAlertLevel::Normal;
	int healthGain = 0;
	int armorGain = 0;
	float coolBuffMult = 1.0f;
	float coolBuffDurationSec = 0.0f;
	bool combatMode = false;
	const char* label = "";
};

struct DeckNodeDamageResult
{
	int nodeId = 0;
	DeckInteractiveKind kind = DeckInteractiveKind::None;
	int sectorId = 0;
	float origin[3]{};
	bool hit = false;
	bool ruptured = false;
	float effectRadius = 0.0f;
	float effectDurationSec = 0.0f;
	bool extinguishedSectorFire = false;
	bool coolsPlayerWeaponToZero = false;
	float enemySlowMult = 1.0f;
	bool stripsBorgAdaptation = false;
	bool stunsTargets = false;
};

enum EpsConduitLinkKind : int
{
	kConduitKindPower      = 0,
	kConduitKindForcefield = 1,
	kConduitKindLighting   = 2,
	kConduitKindGravity    = 3,
	kConduitKindTurret     = 4,
};

struct EpsConduitLink
{
	float from[3]{};
	float to[3]{};
	bool powered = true;
	int kind = kConduitKindPower;
};

struct DeckTurretNode
{
	int entNum = -1;
	int sectorId = 0;
	float origin[3]{};
};

using ForcefieldToggleCallback = void ( * )( const float origin[3], float radius, bool active );

enum class CrisisMode : uint8_t
{
	Off = 0,
	Siege = 1,
	Derelict = 2,
};

enum class CrisisEventKind : uint8_t
{
	None = 0,
	HullBreach = 1,
	GravityFailure = 2,
	EpsOverload = 3,
	ConsoleCascade = 4,
	BoardingDetour = 5,
};

enum class CrisisPhase : uint8_t
{
	Idle = 0,
	BuildUp = 1,
	Telegraph = 2,
	Peak = 3,
	Relax = 4,
};

struct ShipSectorState
{
	int sectorId = 0;
	int stitchSection = -1;
	float mins[3]{};
	float maxs[3]{};
	bool hasBounds = false;
	std::array<int, 4> epsAlloc{ 25, 25, 25, 25 };
	float hullIntegrity = 100.0f;
	float pressure = 1.0f;
	bool inVacuum = false;
	bool gravityEnabled = true;
	DeckAlertLevel alertLevel = DeckAlertLevel::Normal;
	float hazardLevel = 0.0f;
	bool crisisExempt = false;
	std::vector<int> breachIds;
	std::vector<int> generatorIds;
	std::vector<int> terminalIds;
	std::vector<int> adjacentSectors;
};

struct CrisisTelegraphState
{
	CrisisEventKind pendingKind = CrisisEventKind::None;
	int targetSectorId = 0;
	float remainingSec = 0.0f;
	float origin[3]{};
};

struct CrisisDispatchedEvent
{
	CrisisEventKind kind = CrisisEventKind::None;
	int sectorId = 0;
	float origin[3]{};
	int timeMs = 0;
};

// Pillar 3: single source of truth for per-sector ship state (EPS, integrity,
// pressure, gravity, alert, breaches) and L4D/FTL-style ShipCrisisDirector.
class ShipDeckGraph
{
public:
	static constexpr float kReplicatorCooldownSec = 18.0f;
	static constexpr float kReplicatorCoolBuffSec = 30.0f;
	static constexpr float kReplicatorCoolBuffMult = 1.35f;
	static constexpr float kCryoCloudDurationSec = 10.0f;
	static constexpr float kCryoCloudRadius = 160.0f;
	static constexpr float kCryoSlowMult = 0.55f;
	static constexpr float kPlasmaEmpRadius = 200.0f;
	static constexpr float kPlasmaEmpWideStunRadius = 280.0f;
	static constexpr float kPlasmaEmpStunSec = 4.5f;
	static constexpr int kLcarsGravityZoneBase = 9000;

	static ShipDeckGraph& Get();

	static DeckAlertEffects ComputeAlertEffects( DeckAlertLevel level );

	void Reset();
	void RegisterSector( int sectorId,
						 const float mins[3],
						 const float maxs[3],
						 int stitchSection = -1,
						 bool crisisExempt = false );
	void ConnectSectors( int sectorA, int sectorB );
	void SetSectorCrisisExempt( int sectorId, bool exempt );

	void AttachBreach( int sectorId, int breachId );
	void AttachGravityGenerator( int sectorId, int genId );
	void AttachEpsTerminal( int sectorId, int termId );

	int FindSectorAtPoint( const float pos[3] ) const;
	ShipSectorState* FindSector( int sectorId );
	const ShipSectorState* FindSector( int sectorId ) const;
	const std::vector<ShipSectorState>& GetSectors() const;

	void ApplyHullImpact( int sectorId, float damage, const float hitPos[3], int currentTimeMs );
	void SetSectorPressure( int sectorId, float pressure, bool inVacuum );
	void SetSectorGravity( int sectorId, bool enabled );
	void SetSectorEpsAlloc( int sectorId, const std::array<int, 4>& alloc );
	void SetSectorAlert( int sectorId, DeckAlertLevel alert );
	void SyncGlobalEpsToSectors( const std::array<int, 4>& alloc, bool blackout );

	// INT-01: Ship-wide systemic alert modes and per-sector gameplay modifiers.
	void SetShipAlertMode( DeckAlertLevel level );
	DeckAlertLevel CycleShipAlertMode();
	DeckAlertLevel GetShipAlertMode() const;
	DeckAlertEffects GetSectorAlertEffects( int sectorId ) const;

	DeckAlertLevel GetAlertAtPoint( const float pos[3] ) const;
	float GetPressureAtPoint( const float pos[3] ) const;

	// INT-01: Interactive deck nodes (LCARS switches, Replicators, Cryo Pipes, Plasma Coils).
	void SetForcefieldToggleCallback( ForcefieldToggleCallback cb );
	int RegisterInteractiveNode( const DeckInteractiveNode& node );
	const DeckInteractiveNode* FindInteractiveNode( int nodeId ) const;
	const std::vector<DeckInteractiveNode>& GetInteractiveNodes() const;
	void RegisterTurretNode( int entNum, const float origin[3], int sectorId = -1 );
	void ClearTurretNodes();
	const std::vector<DeckTurretNode>& GetTurretNodes() const;
	bool UseInteractiveNode( int nodeId, float nowSec, DeckInteractResult& out );
	bool UseNearestInteractiveNode( const float pos[3], float maxDist, float nowSec, DeckInteractResult& out );
	bool DamageInteractiveNode( int nodeId, float damage, bool isWideOrStun, float nowSec, DeckNodeDamageResult& out );
	bool DamageInteractiveNodesNear( const float pos[3], float radius, float damage, bool isWideOrStun, float nowSec, std::vector<DeckNodeDamageResult>& out );
	void TickInteractiveNodes( float dtSec, float nowSec );
	bool IsPointInCryoCloud( const float pos[3] ) const;
	float GetCryoSlowMultAtPoint( const float pos[3] ) const;
	bool IsNearCryoOrReplicator( const float pos[3], float radius = 220.0f ) const;
	float GetReplicatorCoolBuffMult( float nowSec ) const;
	void ExportEpsConduitLinks( std::vector<EpsConduitLink>& out ) const;

	void SerializeState( std::vector<uint8_t>& out ) const;
	bool DeserializeState( const std::vector<uint8_t>& in );
	void Archive( Archiver& arc );

private:
	ShipSectorState& EnsureDefaultSector();
	DeckInteractiveNode* FindInteractiveNodeMutable( int nodeId );
	void RecomputeSectorAlert( ShipSectorState& sec );

	std::vector<ShipSectorState> sectors_;
	DeckAlertLevel shipAlertMode_ = DeckAlertLevel::Normal;
	std::vector<DeckInteractiveNode> interactiveNodes_;
	std::vector<DeckTurretNode> turretNodes_;
	int nextNodeId_ = 1;
	float replicatorBuffUntilSec_ = -1.0f;
	ForcefieldToggleCallback forcefieldToggleCallback_ = nullptr;
};

class ShipCrisisDirector
{
public:
	static constexpr float kMinTelegraphSec = 1.2f;
	static constexpr float kMaxTelegraphSec = 2.0f;

	static ShipCrisisDirector& Get();

	void Reset( uint64_t seed = 0x517cc1b727220a95ULL );
	void SetMode( CrisisMode mode );
	CrisisMode GetMode() const;
	void SetPausedForScripted( bool paused );
	bool IsPausedForScripted() const;

	void ReportCombatIntensity( float delta );
	float GetIntensity() const;
	CrisisPhase GetPhase() const;
	const CrisisTelegraphState& GetTelegraph() const;

	void Tick( float dt, int currentTimeMs, const float playerPos[3], bool forcefieldsBlockingMain );
	void PopDispatchedEvents( std::vector<CrisisDispatchedEvent>& out );
	int GetTotalDispatchedCount() const;

	static bool HasBlockingForcefieldNearPlayer( const float playerPos[3] );
	static void ExecuteDispatchedCrisisInWorld( const CrisisDispatchedEvent& ev,
												const float playerPos[3],
												int currentTimeMs );

	void SerializeState( std::vector<uint8_t>& out ) const;
	bool DeserializeState( const std::vector<uint8_t>& in );
	void Archive( Archiver& arc );

private:
	uint32_t NextRandom();
	float NextRandomFloat();
	int PickTargetSector( const float playerPos[3] );
	CrisisEventKind PickCrisisKind( const ShipSectorState& sec, bool forcefieldsBlockingMain );
	void ExecutePendingCrisis( int currentTimeMs );

	CrisisMode mode_ = CrisisMode::Off;
	CrisisPhase phase_ = CrisisPhase::Idle;
	bool pausedForScripted_ = false;
	float intensity_ = 0.0f;
	float phaseTimerSec_ = 0.0f;
	uint64_t rngState_ = 0x517cc1b727220a95ULL;
	CrisisTelegraphState telegraph_{};
	std::vector<CrisisDispatchedEvent> dispatched_;
	int totalDispatched_ = 0;
};

} // namespace hz_sim

#endif // HZ_SIM_SHIP_DECK_GRAPH_H
