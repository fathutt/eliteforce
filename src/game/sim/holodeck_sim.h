/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_HOLODECK_SIM_H
#define HZ_SIM_HOLODECK_SIM_H

#include <cstdint>

#ifdef HAZARD_SIM_MODULE
#include "entity.h"
#endif

class Archiver;

namespace hz_sim
{

enum class HolodeckMode : uint8_t
{
	Idle = 0,
	CombatTraining = 1,
	ZeroGRange = 2,
	BorgLab = 3,
};

class HolodeckSimManager
{
public:
	static constexpr int kHolodeckZeroGZoneId = 9001;
	static constexpr float kHolodeckZeroGHalfExtent = 512.0f;

	static HolodeckSimManager& Get();

	void Reset();
	void SetZoneOrigin( const float origin[3] );
	void SetMode( HolodeckMode mode );
	HolodeckMode GetMode() const;
	HolodeckMode CycleMode();
	void SetMalfunction( bool malfunction );
	bool IsMalfunction() const;
	void AdvanceWave();
	int GetWave() const;
	void Tick( float dt, float levelTime );
	bool IsZeroGLinkActive() const;
	bool IsBorgLabLinkActive() const;
	bool IsEnemyHolographicNonLethal() const;
	void Archive( Archiver& arc );

private:
	void SyncZeroGZone();

	HolodeckMode mode_ = HolodeckMode::Idle;
	bool malfunction_ = false;
	int wave_ = 0;
	float zoneOrigin_[3]{};
	bool hasZoneOrigin_ = false;
	bool hadActiveEnemiesInWave_ = false;
	float waveClearDelaySec_ = 0.0f;
};

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE
class HolodeckTerminal : public Entity
{
public:
	CLASS_PROTOTYPE( HolodeckTerminal );

	HolodeckTerminal();
	void UseTerminal( Event* ev );
	void SetModeEvent( Event* ev );
	void SetMalfunctionEvent( Event* ev );
	void Archive( Archiver& arc );

private:
	hz_sim::HolodeckMode targetMode_ = hz_sim::HolodeckMode::Idle;
	bool cycleOnUse_ = true;
};
#endif

#endif // HZ_SIM_HOLODECK_SIM_H
