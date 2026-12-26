/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Ship Hub Turbolift directory for Season 1 (unified uss_voyager: 10 decks +
// brig + 9 holodecks) and Season 2 (unified uss_enterprise_e: 7 decks + 4
// holodecks) (HUB-01 / GEO-02).

#pragma once

#include "rml_episodes.h"

#include <cstddef>
#include <cstring>

struct df3TurboliftStop_t
{
	const char* badge;    // e.g. "DECK 01", "HOLO 1"
	const char* label;    // e.g. "Bridge & Ready Room"
	const char* mapName;  // Fallback standalone map name (e.g. "tour/deck01")
	int hubPartIndex;     // Part index inside unified hub world (stitch_goto_s<N> / s<N>_spawn)
	bool isHolodeck;
};

struct df3ShipHub_t
{
	const char* gameId;
	const char* hubMap;   // "uss_voyager" or "uss_enterprise_e"
	const char* heading;
	const df3TurboliftStop_t* stops;
	size_t stopCount;
};

// Part indices match tools/migrate/ef_stitch_groups.json -> ef1 -> uss_voyager.
inline const df3TurboliftStop_t kVoyagerHubStops[] = {
	{ "DECK 01", "Bridge & Captain's Ready Room", "tour/deck01", 0, false },
	{ "DECK 02", "Mess Hall & Officer Quarters", "tour/deck02", 1, false },
	{ "DECK 03", "Crew Quarters", "tour/deck03", 2, false },
	{ "DECK 04", "Holodecks & Hazard Ops Armory", "tour/deck04", 3, false },
	{ "DECK 05", "Sickbay", "tour/deck05", 4, false },
	{ "DECK 08", "Astrometrics Lab", "tour/deck08", 5, false },
	{ "DECK 09", "Hazard Team Quarters", "tour/deck09", 6, false },
	{ "DECK 10", "Shuttlebay & Cargo Bay", "tour/deck10", 7, false },
	{ "DECK 11", "Main Engineering & Warp Core", "tour/deck11", 8, false },
	{ "DECK 15", "Secondary Hull & Archive", "tour/deck15", 9, false },
	{ "BRIG",    "Security Brig", "_brig", 10, false },
	{ "HOLO 01", "Captain Proton: Chaotica's Fortress", "_holodeck_proton", 11, true },
	{ "HOLO 02", "Captain Proton: Fortress Part II", "_holodeck_proton2", 12, true },
	{ "HOLO 03", "Hazard Team Firing Range", "_holodeck_firingrange", 13, true },
	{ "HOLO 04", "Camelot Simulation", "_holodeck_camelot", 14, true },
	{ "HOLO 05", "High Noon Showdown", "_holodeck_highnoon", 15, true },
	{ "HOLO 06", "Botanical Garden", "_holodeck_garden", 16, true },
	{ "HOLO 07", "Ancient Temple", "_holodeck_temple", 17, true },
	{ "HOLO 08", "Klingon Warlord Arena", "_holodeck_warlord", 18, true },
	{ "HOLO 09", "Voyager Minigame Arena", "_holodeck_minigame", 19, true },
};

// Part indices match tools/migrate/ef_stitch_groups.json -> ef2 -> uss_enterprise_e.
inline const df3TurboliftStop_t kEnterpriseHubStops[] = {
	{ "DECK 01",  "Main Bridge & Observation Lounge", "ent-deck1_bridge", 0, false },
	{ "DECK 07A", "Crew Quarters & Corridor A", "ent-deck7a", 1, false },
	{ "DECK 07B", "Lounge & Crew Quarters B", "ent-deck7b", 2, false },
	{ "DECK 07C", "Astrometrics & Quarters C", "ent-deck7c", 3, false },
	{ "DECK 08",  "Hazard Ops & Sickbay", "ent-deck8", 4, false },
	{ "DECK 11",  "Shuttlebay & Cargo", "ent-deck11", 5, false },
	{ "DECK 16",  "Main Engineering & Warp Core", "ent-deck16_engineering", 6, false },
	{ "HOLO 01",  "Hazard Training: Mobility", "ent-training1", 7, true },
	{ "HOLO 02",  "Hazard Training: Tactics", "ent-training2", 8, true },
	{ "HOLO 03",  "Hazard Training: Stealth", "ent-training3", 9, true },
	{ "HOLO 04",  "Hazard Training: Combat", "ent-training4", 10, true },
};

inline const df3ShipHub_t kEfShipHubs[] = {
	{ "ef1", "uss_voyager", "USS VOYAGER // TURBOLIFT DIRECTORY",
	  kVoyagerHubStops, sizeof(kVoyagerHubStops) / sizeof(kVoyagerHubStops[0]) },
	{ "ef2", "uss_enterprise_e", "USS ENTERPRISE-E // TURBOLIFT DIRECTORY",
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

inline const df3EpisodeDesc_t* DF3_NextSeason1Episode(int hubEpisodeIndex)
{
	if (hubEpisodeIndex < 1) hubEpisodeIndex = 1;
	if (hubEpisodeIndex > 9) hubEpisodeIndex = 9;
	return &kEf1SeasonEpisodes[hubEpisodeIndex - 1];
}

inline bool DF3_IsTurboliftAvailable(const char* gameId, const char* mapName)
{
	if (!gameId || !gameId[0]) return false;
	std::string id(gameId);
	for (char& c : id) c = (char)std::tolower((unsigned char)c);
	if (id == "ef1")
		return true;
	if (id == "ef2")
	{
		const auto* ep = DF3_FindEpisodeForMap("ef2", mapName);
		return ep && ep->isHub;
	}
	return false;
}
