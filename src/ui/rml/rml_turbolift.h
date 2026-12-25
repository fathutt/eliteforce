/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Ship Hub Turbolift directory for Season 1 (Virtual Voyager: tour/deck01..15
// + 8 playable holodecks) and Season 2 (USS Enterprise-E decks) (HUB-01).

#pragma once

#include "rml_episodes.h"

#include <cstddef>
#include <cstring>

struct df3TurboliftStop_t
{
	const char* badge;    // e.g. "DECK 01", "HOLO 1"
	const char* label;    // e.g. "Bridge & Ready Room"
	const char* mapName;  // e.g. "tour/deck01"
	bool isHolodeck;
};

struct df3ShipHub_t
{
	const char* gameId;
	const char* heading;
	const df3TurboliftStop_t* stops;
	size_t stopCount;
};

inline const df3TurboliftStop_t kVoyagerHubStops[] = {
	{ "DECK 01", "Bridge & Captain's Ready Room", "tour/deck01", false },
	{ "DECK 02", "Mess Hall & Officer Quarters", "tour/deck02", false },
	{ "DECK 03", "Crew Quarters", "tour/deck03", false },
	{ "DECK 04", "Holodecks & Hazard Ops Armory", "tour/deck04", false },
	{ "DECK 05", "Sickbay", "tour/deck05", false },
	{ "DECK 08", "Astrometrics Lab", "tour/deck08", false },
	{ "DECK 09", "Hazard Team Quarters", "tour/deck09", false },
	{ "DECK 10", "Shuttlebay & Cargo Bay", "tour/deck10", false },
	{ "DECK 11", "Main Engineering & Warp Core", "tour/deck11", false },
	{ "DECK 15", "Secondary Hull & Archive", "tour/deck15", false },
	{ "HOLO 01", "Captain Proton: Chaotica's Fortress", "_holodeck_proton", true },
	{ "HOLO 02", "Hazard Team Firing Range", "_holodeck_firingrange", true },
	{ "HOLO 03", "Camelot Simulation", "_holodeck_camelot", true },
	{ "HOLO 04", "High Noon Showdown", "_holodeck_highnoon", true },
	{ "HOLO 05", "Botanical Garden", "_holodeck_garden", true },
	{ "HOLO 06", "Ancient Temple", "_holodeck_temple", true },
	{ "HOLO 07", "Klingon Warlord Arena", "_holodeck_warlord", true },
	{ "HOLO 08", "Voyager Minigame Arena", "_holodeck_minigame", true },
};

inline const df3TurboliftStop_t kEnterpriseHubStops[] = {
	{ "DECK 01", "Main Bridge & Observation Lounge", "ent-deck1_bridge", false },
	{ "DECK 07A", "Crew Quarters & Corridor A", "ent-deck7a", false },
	{ "DECK 07B", "Lounge & Crew Quarters B", "ent-deck7b", false },
	{ "DECK 07C", "Astrometrics & Quarters C", "ent-deck7c", false },
	{ "DECK 08", "Hazard Ops & Sickbay", "ent-deck8", false },
	{ "DECK 11", "Shuttlebay & Cargo", "ent-deck11", false },
	{ "DECK 16", "Main Engineering & Warp Core", "ent-deck16_engineering", false },
	{ "HOLO 01", "Hazard Training: Mobility", "ent-training1", true },
	{ "HOLO 02", "Hazard Training: Tactics", "ent-training2", true },
	{ "HOLO 03", "Hazard Training: Stealth", "ent-training3", true },
	{ "HOLO 04", "Hazard Training: Combat", "ent-training4", true },
};

inline const df3ShipHub_t kEfShipHubs[] = {
	{ "ef1", "USS VOYAGER // TURBOLIFT DIRECTORY",
	  kVoyagerHubStops, sizeof(kVoyagerHubStops) / sizeof(kVoyagerHubStops[0]) },
	{ "ef2", "USS ENTERPRISE-E // TURBOLIFT DIRECTORY",
	  kEnterpriseHubStops, sizeof(kEnterpriseHubStops) / sizeof(kEnterpriseHubStops[0]) },
};

inline const df3ShipHub_t* DF3_FindShipHub(const char* gameId)
{
	if (!gameId || !gameId[0]) return nullptr;
	std::string id(gameId);
	for (char& c : id) c = (char)std::tolower((unsigned char)c);
	for (const auto& hub : kEfShipHubs)
	{
		if (id == hub.gameId)
			return &hub;
	}
	return nullptr;
}

// Returns 1-based episode index (1..6 for EF1, 1..10 for EF2) or 0 if hub/other.
inline int DF3_StoryEpisodeNumber(const char* gameId, const char* mapName)
{
	const df3SeasonDesc_t* season = DF3_FindSeason(gameId);
	const df3EpisodeDesc_t* ep = DF3_FindEpisodeForMap(gameId, mapName);
	if (!season || !ep || ep->isHub)
		return 0;
	for (size_t i = 0; i < season->episodeCount; ++i)
	{
		if (&season->episodes[i] == ep)
			return (int)(i + 1);
	}
	return 0;
}

// Returns the Season 1 story episode descriptor for a clamped 1..6 progress index.
inline const df3EpisodeDesc_t* DF3_NextSeason1Episode(int hubEpisodeIndex)
{
	if (hubEpisodeIndex < 1) hubEpisodeIndex = 1;
	if (hubEpisodeIndex > 6) hubEpisodeIndex = 6;
	return &kEf1SeasonEpisodes[hubEpisodeIndex - 1];
}

// True when the Ship Turbolift action should be offered in the pause menu.
inline bool DF3_IsTurboliftAvailable(const char* gameId, const char* mapName)
{
	if (!gameId || !gameId[0]) return false;
	std::string id(gameId);
	for (char& c : id) c = (char)std::tolower((unsigned char)c);
	// In Season 1, Virtual Voyager is integrated as an accessible ship hub.
	if (id == "ef1")
		return true;
	// In Season 2, offer turbolift while aboard USS Enterprise-E hub decks.
	if (id == "ef2")
	{
		const auto* ep = DF3_FindEpisodeForMap("ef2", mapName);
		return ep && ep->isHub;
	}
	return false;
}
