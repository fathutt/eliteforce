/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_TRANSPORTER_ENHANCER_H
#define HZ_SIM_TRANSPORTER_ENHANCER_H

#include <cstdint>
#include <vector>

class Archiver;

namespace hz_sim
{

enum class EnhancerBeamAction : uint8_t
{
	SupplyCrate = 0,
	Reinforcement = 1,
	EvacuateWounded = 2,
};

enum class TacticalTransportAction : int
{
	None = 0,
	BeamAutoTurret = 1,
	BeamSupplyCrate = 2,
	SiteToSiteBlink = 3,
};

struct TacticalTurretState
{
	bool active = false;
	float pos[3]{};
	float yawDeg = 0.0f;
	float remainingSec = 30.0f;
	float fireTimerSec = 0.0f;
	float nextFireTimeSec = -1e9f;
};

struct TacticalTurretShot
{
	float from[3]{};
	float to[3]{};
	int targetEntNum = -1;
	float damage = 18.0f;
};

struct ActiveSupplyCrate
{
	bool active = false;
	float pos[3]{};
	float remainingSec = 0.0f;
	float healthBonus = 35.0f;
	float armorBonus = 20.0f;
	float ammoRefillFrac = 0.50f;
};

struct SupplyCratePickupResult
{
	bool pickedUp = false;
	float healthBonus = 0.0f;
	float armorBonus = 0.0f;
	float ammoRefillFrac = 0.0f;
};

struct TransporterTraceHit
{
	bool hit = false;
	bool startSolid = false;
	float fraction = 1.0f;
	float endPos[3]{};
	float normal[3]{ 0.0f, 0.0f, 1.0f };
};

using TransporterTraceCallback = void ( * )( const float start[3],
											 const float end[3],
											 const float mins[3],
											 const float maxs[3],
											 TransporterTraceHit& out );

struct TacticalTransportResult
{
	bool succeeded = false;
	TacticalTransportAction action = TacticalTransportAction::None;
	float targetPos[3]{};
	float healthRestored = 0.0f;
	float ammoRefillFrac = 0.0f;
	float cooldownSec = 0.0f;
};

struct PatternEnhancerNode
{
	int id = 0;
	int entNum = -1;
	float origin[3]{};
	bool active = false;
};

struct InterferenceZoneInfo
{
	int id = 0;
	float mins[3]{};
	float maxs[3]{};
	bool active = true;
};

class TransporterEnhancerManager
{
public:
	static constexpr float kBeamCooldownSec = 30.0f;
	static constexpr float kMaxSiteToSiteBlinkDist = 640.0f;
	static constexpr float kEnhancerBlinkSnapDist = 960.0f;
	static constexpr float kTurretDeployMaxDist = 420.0f;
	static constexpr float kSupplyDeployMaxDist = 320.0f;
	static constexpr float kAutoTurretDurationSec = 30.0f;
	static constexpr float kAutoTurretCooldownSec = 35.0f;
	static constexpr float kTurretFireIntervalSec = 0.45f;
	static constexpr float kTurretMaxRange = 640.0f;
	static constexpr float kTurretShotDamage = 18.0f;
	static constexpr float kSupplyCrateDurationSec = 45.0f;
	static constexpr float kSupplyCratePickupRadius = 72.0f;
	static constexpr float kSupplyCrateCooldownSec = 30.0f;
	static constexpr float kSiteToSiteBlinkCooldownSec = 20.0f;

	static TransporterEnhancerManager& Get();

	void Reset();
	void SetTraceCallback( TransporterTraceCallback cb );
	void Tick( float dt );
	int PlaceEnhancer( const float origin[3] );
	void ClearEnhancers();
	int GetPlacedCount() const;
	const std::vector<PatternEnhancerNode>& GetNodes() const;
	bool GetCenterPoint( float out[3] ) const;

	void RegisterInterferenceZone( int id, const float mins[3], const float maxs[3], bool active = true );
	void SetInterferenceZoneActive( int id, bool active );
	bool IsPointInInterference( const float origin[3] ) const;
	bool CanBeamAt( const float origin[3] ) const;

	bool IsTriangleValid( float minDist = 64.0f, float maxDist = 640.0f ) const;
	bool ExecuteBeamAction( EnhancerBeamAction action );

	// TACT-01: Tactical Transporter Beacon evolution (auto-turret, supply crate, site-to-site blink).
	bool TriggerTacticalTransport( TacticalTransportAction action,
								   const float playerPos[3],
								   const float aimPos[3],
								   float playerYawDeg,
								   float nowSec,
								   TacticalTransportResult& out );
	void TickTacticalTransports( float dtSec, float nowSec );
	const TacticalTurretState& GetTacticalTurret() const;
	bool TryFireTacticalTurret( float nowSec, int targetEntNum, const float targetPos[3], TacticalTurretShot& out );
	const ActiveSupplyCrate& GetActiveSupplyCrate() const;
	bool TryPickupSupplyCrate( const float playerPos[3], float pickupRadius, SupplyCratePickupResult& out );
	float GetTacticalCooldownRemaining( TacticalTransportAction action, float nowSec ) const;

	int GetSupplyCrateCount() const;
	int GetReinforcementRequests() const;
	int GetEvacuationCount() const;

	void SerializeState( std::vector<uint8_t>& out ) const;
	bool DeserializeState( const std::vector<uint8_t>& in );
	void Archive( Archiver& arc );

private:
	std::vector<PatternEnhancerNode> nodes_;
	std::vector<InterferenceZoneInfo> zones_;
	int supplyCratesBeamed_ = 0;
	int reinforcementRequests_ = 0;
	int evacuationsCompleted_ = 0;
	float supplyCooldownSec_ = 0.0f;
	float reinforcementCooldownSec_ = 0.0f;
	float evacuateCooldownSec_ = 0.0f;
	TacticalTurretState tacticalTurret_{};
	ActiveSupplyCrate activeSupplyCrate_{};
	float tacticalTurretReadyAtSec_ = -1e9f;
	float tacticalSupplyReadyAtSec_ = -1e9f;
	float tacticalBlinkReadyAtSec_ = -1e9f;
	TransporterTraceCallback traceCallback_ = nullptr;
};

} // namespace hz_sim

#endif // HZ_SIM_TRANSPORTER_ENHANCER_H
