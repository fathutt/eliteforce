/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Data-driven Season / Episode catalog for the Star Trek: Elite Force dilogy
// (GEO-03: balanced 9+9 seasons + 2 unified ship hubs = 20 seamless worlds.
// Season 1 USS Voyager = 9 episodes ending with Endgame: The Borg Sphere +
// uss_voyager hub; Season 2 USS Enterprise-E = 9 episodes starting at
// Starfleet Academy + uss_enterprise_e hub).

#pragma once

#include <cctype>
#include <cstddef>
#include <cstring>
#include <string>

struct df3EpisodeDesc_t
{
	const char* code;       // e.g. "S01E01", "HUB"
	const char* cardLabel;  // e.g. "SEASON 1 // EPISODE 01"
	const char* title;      // e.g. "THE BORG SIMULATION"
	const char* subtitle;   // e.g. "Holodeck Borg Cube Assault & Briefing"
	const char* startMap;   // Stitched seamless world launched when chosen in Episodes menu
	const char* fallbackMap;// Original retail part 0 fallback if stitched world not yet compiled
	bool isHub;
};

struct df3SeasonDesc_t
{
	const char* gameId;      // "ef1" or "ef2"
	const char* seasonCode;  // "SEASON 1" / "SEASON 2"
	const char* heading;     // "SEASON 1 // USS VOYAGER"
	const char* shipName;    // "USS Voyager" / "USS Enterprise-E"
	const df3EpisodeDesc_t* episodes;
	size_t episodeCount;
};

inline const df3EpisodeDesc_t kEf1SeasonEpisodes[] = {
	{ "S01E01", "SEASON 1 // EPISODE 01", "THE BORG SIMULATION",
	  "Holodeck Borg Cube Assault & Hazard Team Briefing", "s01e01_borg_prologue", "borg1", false },
	{ "S01E02", "SEASON 1 // EPISODE 02", "RED ALERT: VOYAGER BOARDED",
	  "Ship Graveyard Ambush & Defense of USS Voyager", "s01e02_voyager_boarded", "voy1", false },
	{ "S01E03", "SEASON 1 // EPISODE 03", "THE STASIS MATRIX",
	  "Etherian Stasis Vessel & Trapped Species", "s01e03_stasis_vessel", "stasis1", false },
	{ "S01E04", "SEASON 1 // EPISODE 04", "SCAVENGER'S GRAVEYARD",
	  "Inside the Scavenger Ship", "s01e04_scavenger_ship", "scav1", false },
	{ "S01E05", "SEASON 1 // EPISODE 05", "RETURN TO THE COLLECTIVE",
	  "Borg Cube Infiltration & Species 8472", "s01e05_borg_cube", "borg3", false },
	{ "S01E06", "SEASON 1 // EPISODE 06", "THE TERRAN DREADNOUGHT",
	  "Mirror Vessel & Robotic War Machine", "s01e06_dreadnought", "dn1", false },
	{ "S01E07", "SEASON 1 // EPISODE 07", "CARGO BAY OUTBREAK",
	  "Harvester Infiltration Aboard USS Voyager", "s01e07_cargo_outbreak", "voy15", false },
	{ "S01E08", "SEASON 1 // EPISODE 08", "HEART OF THE FORGE",
	  "The Harvester Stronghold Assault", "s01e08_the_forge", "forge1", false },
	{ "S01E09", "SEASON 1 // EPISODE 09", "ENDGAME: THE BORG SPHERE",
	  "Voyager Homecoming & Season 1 Finale", "s01e09_borg_sphere", "m1l1a-borg_sphere", false },
	{ "HUB", "SEASON 1 // SHIP HUB", "USS VOYAGER",
	  "Unified Virtual Voyager Decks, Bridge & Holodecks", "uss_voyager", "tour/deck01", true },
};

inline const df3EpisodeDesc_t kEf2SeasonEpisodes[] = {
	{ "S02E01", "SEASON 2 // EPISODE 01", "STARFLEET ACADEMY",
	  "Two Years Later: San Francisco & Reassignment to Enterprise-E", "s02e01_sfa", "m2l0-sfa", false },
	{ "S02E02", "SEASON 2 // EPISODE 02", "DISTRESS CALL: USS DALLAS",
	  "Derelict Starfleet Vessel in the Expanse", "s02e02_uss_dallas", "m3l1a-forever", false },
	{ "S02E03", "SEASON 2 // EPISODE 03", "ATTREXIAN STATION",
	  "Exomorph Outbreak on Orbital Station", "s02e03_attrexian_station", "m4l1a-attrexian_station", false },
	{ "S02E04", "SEASON 2 // EPISODE 04", "THE RUINS OF DRULL",
	  "Ancient Idryll Citadel on Drull III", "s02e04_drull_ruins1", "m5l1a-drull_ruins1", false },
	{ "S02E05", "SEASON 2 // EPISODE 05", "RED ALERT: UNDER SIEGE",
	  "Defense of USS Enterprise-E", "s02e05_enterprise_siege", "m6l0-attack", false },
	{ "S02E06", "SEASON 2 // EPISODE 06", "ATTREXIAN COLONY",
	  "Colony Rescue & Exomorph Siege", "s02e06_attrexian_colony", "m7l1a-attrexian_colony", false },
	{ "S02E07", "SEASON 2 // EPISODE 07", "ECHOES OF THE IDRYLL",
	  "Subterranean Sanctum of Drull", "s02e07_drull_ruins2", "m8l1a-drull_ruins2", false },
	{ "S02E08", "SEASON 2 // EPISODE 08", "THE KLINGON OUTPOST",
	  "Mercenary Stronghold & Empty Crown", "s02e08_klingon_outpost", "m9l1a-klingon_base", false },
	{ "S02E09", "SEASON 2 // EPISODE 09", "ROMULAN GAMBIT & THE MASTER",
	  "Romulan Installation & Season 2 Finale", "s02e09_romulan_finale", "m10l1-romulan_installation", false },
	{ "HUB", "SEASON 2 // SHIP HUB", "USS ENTERPRISE-E",
	  "Unified Bridge, Engineering, Crew Quarters & Holodecks", "uss_enterprise_e", "ent-deck1_bridge", true },
};

inline const df3SeasonDesc_t kEfSeasons[] = {
	{ "ef1", "SEASON 1", "SEASON 1 // USS VOYAGER", "USS Voyager",
	  kEf1SeasonEpisodes, sizeof(kEf1SeasonEpisodes) / sizeof(kEf1SeasonEpisodes[0]) },
	{ "ef2", "SEASON 2", "SEASON 2 // USS ENTERPRISE-E", "USS Enterprise-E",
	  kEf2SeasonEpisodes, sizeof(kEf2SeasonEpisodes) / sizeof(kEf2SeasonEpisodes[0]) },
};

inline std::string DF3_NormalizeEpisodeMapName(const char* rawMap)
{
	if (!rawMap) return {};
	std::string s(rawMap);
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	if (s.rfind("maps/", 0) == 0) s.erase(0, 5);
	else if (s.rfind("level/", 0) == 0) s.erase(0, 6);
	if (s.size() > 4 && (s.substr(s.size() - 4) == ".bsp" || s.substr(s.size() - 4) == ".dfw"))
		s.erase(s.size() - 4);
	const size_t dollar = s.find('$');
	if (dollar != std::string::npos)
		s.erase(dollar);
	return s;
}

inline const df3SeasonDesc_t* DF3_FindSeason(const char* gameId)
{
	if (!gameId || !gameId[0]) return nullptr;
	std::string id(gameId);
	for (char& c : id) c = (char)std::tolower((unsigned char)c);
	for (const auto& season : kEfSeasons)
	{
		if (id == season.gameId)
			return &season;
	}
	return nullptr;
}

inline const df3EpisodeDesc_t* DF3_FindEpisodeForMap(const char* gameId, const char* rawMap)
{
	const df3SeasonDesc_t* season = DF3_FindSeason(gameId);
	if (!season) return nullptr;
	const std::string m = DF3_NormalizeEpisodeMapName(rawMap);
	if (m.empty()) return nullptr;

	// Direct match against stitched world IDs first.
	for (size_t i = 0; i < season->episodeCount; ++i)
	{
		if (m == season->episodes[i].startMap)
			return &season->episodes[i];
	}

	auto startsWith = [&](const char* prefix) {
		return m.rfind(prefix, 0) == 0;
	};

	if (std::strcmp(season->gameId, "ef1") == 0)
	{
		if (m == "uss_voyager" || startsWith("tour/") || startsWith("_holodeck") || m == "_brig" || m == "brig")
			return &kEf1SeasonEpisodes[9];
		if (m == "borg1" || m == "borg2" || m == "holodeck")
			return &kEf1SeasonEpisodes[0];
		if (m == "voy1" || m == "voy2" || m == "voy3" || m == "voy4" || m == "voy5")
			return &kEf1SeasonEpisodes[1];
		if (startsWith("stasis") || m == "voy6" || m == "voy7" || m == "voy8")
			return &kEf1SeasonEpisodes[2];
		if (startsWith("scav") || m == "voy9")
			return &kEf1SeasonEpisodes[3];
		if (startsWith("borg") || m == "voy13" || m == "voy14")
			return &kEf1SeasonEpisodes[4];
		if (startsWith("dn"))
			return &kEf1SeasonEpisodes[5];
		if (m == "voy15" || m == "voy16" || m == "voy17")
			return &kEf1SeasonEpisodes[6];
		if (startsWith("forge") || m == "voy20")
			return &kEf1SeasonEpisodes[7];
		if (m == "m0-intro" || startsWith("m1l"))
			return &kEf1SeasonEpisodes[8];
		return nullptr;
	}

	if (std::strcmp(season->gameId, "ef2") == 0)
	{
		if (m == "uss_enterprise_e" || startsWith("ent-"))
			return &kEf2SeasonEpisodes[9];
		if (startsWith("m2l"))
			return &kEf2SeasonEpisodes[0];
		if (startsWith("m3l"))
			return &kEf2SeasonEpisodes[1];
		if (startsWith("m4l"))
			return &kEf2SeasonEpisodes[2];
		if (startsWith("m5l"))
			return &kEf2SeasonEpisodes[3];
		if (startsWith("m6"))
			return &kEf2SeasonEpisodes[4];
		if (startsWith("m7l"))
			return &kEf2SeasonEpisodes[5];
		if (startsWith("m8l"))
			return &kEf2SeasonEpisodes[6];
		if (startsWith("m9l"))
			return &kEf2SeasonEpisodes[7];
		if (startsWith("m10") || startsWith("m11") || startsWith("m12"))
			return &kEf2SeasonEpisodes[8];
		return nullptr;
	}

	return nullptr;
}
