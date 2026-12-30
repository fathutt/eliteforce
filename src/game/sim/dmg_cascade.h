/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_DMG_CASCADE_H
#define HZ_SIM_DMG_CASCADE_H

#include <cstdint>
#include <vector>

class Archiver;

namespace hz_sim
{

struct DmgPanelEvent
{
	float origin[3]{};
	float radius = 96.0f;
	int triggerTimeMs = 0;
	bool triggered = false;
};

class DmgCascadeManager
{
public:
	static DmgCascadeManager& Get();

	void Reset();
	void TriggerImpactCascade( const float origin[3], const float dir[3], int count, int startTimeMs );
	void TriggerExplosion( const float origin[3], float radius, int triggerTimeMs );
	void Tick( int currentTimeMs );
	void PopPendingExtinguishEvents( std::vector<DmgPanelEvent>& out );
	int GetPendingCount() const;
	int GetTriggeredCount() const;

	void SerializeState( std::vector<uint8_t>& out ) const;
	bool DeserializeState( const std::vector<uint8_t>& in );
	void Archive( Archiver& arc );

private:
	std::vector<DmgPanelEvent> events_;
	std::vector<DmgPanelEvent> ready_;
};

} // namespace hz_sim

#endif // HZ_SIM_DMG_CASCADE_H
