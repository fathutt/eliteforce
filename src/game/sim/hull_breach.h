/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_HULL_BREACH_H
#define HZ_SIM_HULL_BREACH_H

#include <cstdint>
#include <vector>

class Archiver;

namespace hz_sim
{

enum class HullBreachStage : uint8_t
{
	Intact = 0,
	Cracked = 1,
	Breached = 2,
	Sealed = 3,
};

struct HullBreachState
{
	int id = 0;
	float origin[3]{};
	float health = 100.0f;
	float maxHealth = 100.0f;
	HullBreachStage stage = HullBreachStage::Intact;
	float sealTimer = 0.0f;
	float pullRadius = 512.0f;
	float pullStrength = 650.0f;
};

class HullBreachManager
{
public:
	static HullBreachManager& Get();

	void Reset();
	void RegisterWindow( int id, const float origin[3], float maxHealth = 100.0f );
	HullBreachStage ApplyDamage( int id, float damage );
	void Tick( float dt );
	void ForceSeal( int id );
	bool TryFieldRepairAt( const float origin[3], float amount, float maxRadius = 128.0f );
	bool ComputeVacuumPullAt( const float origin[3], float outVel[3] ) const;
	const HullBreachState* GetWindow( int id ) const;
	const std::vector<HullBreachState>& GetWindows() const;

	void SerializeState( std::vector<uint8_t>& out ) const;
	bool DeserializeState( const std::vector<uint8_t>& in );
	void Archive( Archiver& arc );

private:
	std::vector<HullBreachState> windows_;
};

} // namespace hz_sim

#endif // HZ_SIM_HULL_BREACH_H
