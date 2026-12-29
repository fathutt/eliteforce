/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_HUB_SCHEDULE_H
#define HZ_SIM_HUB_SCHEDULE_H

#include <string>
#include <vector>

#ifdef HAZARD_SIM_MODULE
#include "actor.h"
#endif

class Archiver;

namespace hz_sim
{

struct HubCrewScheduleEntry
{
	std::string npcId;
	int episode = 0;
	std::string smartObject;
	std::string alertAction;
};

class HubScheduleManager
{
public:
	static HubScheduleManager& Get();

	void Reset();
	void SetEpisode( int episode );
	int GetEpisode() const;
	void SetRedAlert( bool redAlert );
	bool IsRedAlert() const;
	void AddEntry( const HubCrewScheduleEntry& entry );
	std::vector<HubCrewScheduleEntry> GetActiveEntries() const;
	std::string GetEffectiveActionForNpc( const std::string& npcId, bool breachOverride = false ) const;
	int LoadFromScriptText( const char* text );
	bool LoadDefaultScript();
	void Archive( Archiver& arc );

private:
	int episode_ = 0;
	bool redAlert_ = false;
	std::vector<HubCrewScheduleEntry> entries_;
};

} // namespace hz_sim

#ifdef HAZARD_SIM_MODULE
class AmbientCrew : public Actor
{
public:
	CLASS_PROTOTYPE( AmbientCrew );

	AmbientCrew();
	void SetDivision( Event* ev );
	void SetSpecies( Event* ev );
	void SetFacialPreset( Event* ev );
	void SetScheduleId( Event* ev );
	void UseCrew( Event* ev );
	const str& GetDivision() const { return division_; }
	const str& GetSpecies() const { return species_; }
	int GetFacialPreset() const { return facialPreset_; }
	void Think();
	void Archive( Archiver& arc );

private:
	void ApplyAppearanceVariation();
	void ScheduleDflsLipsync( const char* lipsyncAsset );

	str division_;
	str species_;
	str scheduleId_;
	int facialPreset_ = 0;
	str lastScheduledAction_;
};
#endif

#endif // HZ_SIM_HUB_SCHEDULE_H
