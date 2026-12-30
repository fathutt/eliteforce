/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_EPS_GRID_H
#define HZ_SIM_EPS_GRID_H

#include <array>
#include <cstdint>
#include <vector>

class Archiver;

namespace hz_sim
{

enum class DeckAlertLevel : uint8_t;

enum class EpsChannel : uint8_t
{
	Forcefields = 0,
	Gravity = 1,
	LightingSensors = 2,
	TurretsMedbays = 3,
	Count = 4,
};

enum class EpsProfile : uint8_t
{
	Balanced = 0,
	Combat = 1,
	LifeSupport = 2,
	StealthBlackout = 3,
};

struct EpsTerminalState
{
	int id = 0;
	float origin[3]{};
	float health = 100.0f;
	float maxHealth = 100.0f;
	bool damaged = false;
};

class EpsGridManager
{
public:
	static constexpr int kMinPoweredMW = 15;

	static EpsGridManager& Get();

	void Reset();
	void SetEpsGridEnabled( bool enabled );
	bool IsEpsGridEnabled() const;
	void SetBudgetMW( int totalMW );
	int GetBudgetMW() const;
	bool SetChannelAllocation( EpsChannel ch, int mw );
	int GetChannelAllocation( EpsChannel ch ) const;
	void ApplyProfile( EpsProfile profile );
	void ApplyAlertRoutingBias( DeckAlertLevel alertLevel );
	EpsProfile CycleProfile();
	EpsProfile GetCurrentProfile() const;
	const std::array<int, 4>& GetAllocations() const { return alloc_; }

	bool IsBlackout() const;
	bool AreForcefieldsPowered() const;
	bool IsGravityPowered() const;
	bool AreTurretsPowered() const;
	float GetMedbayRegenScale() const;

	void RegisterTerminal( int id, const float origin[3], float maxHealth = 100.0f );
	bool DamageTerminal( int id, float damage );
	bool RepairTerminal( int id, float amount );
	bool TryFieldRepairTerminalAt( const float origin[3], float amount, float maxRadius = 128.0f );
	const EpsTerminalState* GetTerminal( int id ) const;
	const std::vector<EpsTerminalState>& GetTerminals() const { return terminals_; }

	void SerializeState( std::vector<uint8_t>& out ) const;
	bool DeserializeState( const std::vector<uint8_t>& in );
	void Archive( Archiver& arc );

private:
	void SyncWorldSystems() const;

	int budgetMW_ = 100;
	std::array<int, 4> alloc_{ 25, 25, 25, 25 };
	EpsProfile profile_ = EpsProfile::Balanced;
	bool epsGridEnabled_ = true;
	std::vector<EpsTerminalState> terminals_;
};

} // namespace hz_sim

#endif // HZ_SIM_EPS_GRID_H
