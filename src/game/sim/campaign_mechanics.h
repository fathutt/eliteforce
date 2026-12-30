/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

Hazard Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef HZ_SIM_CAMPAIGN_MECHANICS_H
#define HZ_SIM_CAMPAIGN_MECHANICS_H

#include "ship_deck_graph.h"
#include "eps_grid.h"
#include "ai_unified.h"

#include <cstdint>
#include <string>

namespace hz_sim
{

struct EpisodeMechanicsSpec
{
	const char* canonicalMap = "";
	CrisisMode crisisMode = CrisisMode::Off;
	EpsProfile defaultEpsProfile = EpsProfile::Balanced;
	int epsBudgetMW = 100;
	AiFaction primaryEnemyFaction = AiFaction::Generic;
	bool isHub = false;
	bool enableZeroG = false;
	bool enableBorgAdaptation = false;
	bool enableRomulanCloak = false;
	bool enableSquadRoster = false;
	bool enableTransporterSupport = false;
	bool bridgeCrisisExempt = true;
	bool hasEpsGrid = true;
};

// CAMP-01: systemic rollout of Star Trek mechanics (ShipDeckGraph, CrisisDirector,
// ZeroG, Borg, EPS, Squad, Cloak, Transporter, Progression, ACT-01) across all
// 20 stitched EF1 & EF2 campaign episodes and ship hubs.
class CampaignMechanicsManager
{
public:
	static CampaignMechanicsManager& Get();

	static EpisodeMechanicsSpec ResolveSpecForMap( const char* mapName );

	void Reset();
	EpisodeMechanicsSpec ConfigureForMap( const char* mapName, uint64_t seed = 0 );
	void RestoreMapMetadataForLoad( const char* mapName );
	void BindSpawnedWorldEntities();
	void HookWorldTraceCallbacks();
	void TickWorldPillarSystems( float dtSec, int levelTimeMs );

	const EpisodeMechanicsSpec& ActiveSpec() const { return activeSpec_; }
	const std::string& ActiveMap() const { return activeMap_; }

private:
	EpisodeMechanicsSpec activeSpec_{};
	std::string activeMap_;
};

} // namespace hz_sim

#endif // HZ_SIM_CAMPAIGN_MECHANICS_H
