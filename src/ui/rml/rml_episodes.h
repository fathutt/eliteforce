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
// (UI-02 / GEO-02: Season 1 USS Voyager = 6 seamless episodes + unified uss_voyager hub;
// Season 2 USS Enterprise-E = 11 seamless episodes + unified uss_enterprise_e hub).

#pragma once

#include <cctype>
#include <cstddef>
#include <cstring>
#include <string>

struct df3EpisodeDesc_t
{
	const char* code;       // e.g. "S01E01", "HUB"
	const char* cardLabel;  // e.g. "SEASON 1 // EPISODE 01"
	const char* title;      // e.g. "PROLOGUE: THE BORG CUBE"
	const char* subtitle;   // e.g. "Borg Cube Assault & Awakening"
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
	{ "S01E01", "SEASON 1 // EPISODE 01", "PROLOGUE: THE BORG CUBE",
	  "Borg Cube Assault & Hazard Team Briefing", "s01e01_borg_prologue", "borg1", false },
	{ "S01E02", "SEASON 1 // EPISODE 02", "THE STASIS MATRIX",
	  "Etherian Stasis Vessel & Trapped Species", "s01e02_stasis_vessel", "stasis1", false },
	{ "S01E03", "SEASON 1 // EPISODE 03", "SCAVENGER'S GRAVEYARD",
	  "Inside the Scavenger Ship", "s01e03_scavenger_ship", "scav1", false },
	{ "S01E04", "SEASON 1 // EPISODE 04", "RETURN TO THE COLLECTIVE",
	  "Borg Cube Infiltration & Dampening Field", "s01e04_borg_cube", "borg3", false },
	{ "S01E05", "SEASON 1 // EPISODE 05", "THE TERRAN DREADNOUGHT",
	  "Mirror Vessel & Species 8472", "s01e05_dreadnought", "dn1", false },
	{ "S01E06", "SEASON 1 // EPISODE 06", "HEART OF THE FORGE",
	  "The Harvester Stronghold Finale", "s01e06_the_forge", "forge1", false },
	{ "HUB", "SEASON 1 // SHIP HUB", "USS VOYAGER",
	  "Unified Virtual Voyager Decks, Bridge & Holodecks", "uss_voyager", "tour/deck01", true },
};

inline const df3EpisodeDesc_t kEf2SeasonEpisodes[] = {
	{ "S02E01", "SEASON 2 // EPISODE 01", "ENDGAME: THE BORG SPHERE",
	  "Voyager Homecoming & Borg Sphere Intercept", "s02e01_borg_sphere_a", "m1l1a-borg_sphere", false },
	{ "S02E01B", "SEASON 2 // EPISODE 01 PART II", "BORG SPHERE CORE",
	  "Inner Sphere & Assimilation Matrix", "s02e01_borg_sphere_b", "m1l2a-borg_sphere", false },
	{ "S02E02", "SEASON 2 // EPISODE 02", "STARFLEET ACADEMY",
	  "San Francisco & Reassignment to Enterprise-E", "s02e02_sfa", "m2l0-sfa", false },
	{ "S02E03", "SEASON 2 // EPISODE 03", "DISTRESS CALL: USS DALLAS",
	  "Derelict Starfleet Vessel in the Expanse", "s02e03_uss_dallas", "m3l1a-forever", false },
	{ "S02E04", "SEASON 2 // EPISODE 04", "ATTREXIAN STATION",
	  "Exomorph Outbreak on Orbital Station", "s02e04_attrexian_station", "m4l1a-attrexian_station", false },
	{ "S02E05", "SEASON 2 // EPISODE 05", "THE RUINS OF DRULL",
	  "Ancient Idryll Citadel on Drull III", "s02e05_drull_ruins1", "m5l1a-drull_ruins1", false },
	{ "S02E06", "SEASON 2 // EPISODE 06", "RED ALERT: UNDER SIEGE",
	  "Defense of USS Enterprise-E", "s02e06_enterprise_siege", "m6l0-attack", false },
	{ "S02E07", "SEASON 2 // EPISODE 07", "ATTREXIAN COLONY",
	  "Colony Rescue & Exomorph Siege", "s02e07_attrexian_colony", "m7l1a-attrexian_colony", false },
	{ "S02E08", "SEASON 2 // EPISODE 08", "ECHOES OF THE IDRYLL",
	  "Subterranean Sanctum of Drull", "s02e08_drull_ruins2", "m8l1a-drull_ruins2", false },
	{ "S02E09", "SEASON 2 // EPISODE 09", "THE KLINGON OUTPOST",
	  "Mercenary Stronghold & Empty Crown", "s02e09_klingon_outpost", "m9l1a-klingon_base", false },
	{ "S02E10", "SEASON 2 // EPISODE 10", "ROMULAN GAMBIT & THE MASTER",
	  "Romulan Installation & Season Finale", "s02e10_romulan_finale", "m10l1-romulan_installation", false },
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
			return &kEf1SeasonEpisodes[6];
		if (m == "borg1" || m == "borg2" || m == "holodeck" ||
			m == "voy1" || m == "voy2" || m == "voy3" || m == "voy4" || m == "voy5")
			return &kEf1SeasonEpisodes[0];
		if (startsWith("stasis") || m == "voy6" || m == "voy7" || m == "voy8")
			return &kEf1SeasonEpisodes[1];
		if (startsWith("scav") || m == "voy9")
			return &kEf1SeasonEpisodes[2];
		if (startsWith("borg") || m == "voy13" || m == "voy14" || m == "voy15")
			return &kEf1SeasonEpisodes[3];
		if (startsWith("dn") || m == "voy16" || m == "voy17")
			return &kEf1SeasonEpisodes[4];
		if (startsWith("forge") || m == "voy20")
			return &kEf1SeasonEpisodes[5];
		return nullptr;
	}

	if (std::strcmp(season->gameId, "ef2") == 0)
	{
		if (m == "uss_enterprise_e" || startsWith("ent-"))
			return &kEf2SeasonEpisodes[11];
		if (m == "m0-intro" || startsWith("m1l1"))
			return &kEf2SeasonEpisodes[0];
		if (startsWith("m1l2") || startsWith("m1l3"))
			return &kEf2SeasonEpisodes[1];
		if (startsWith("m2l"))
			return &kEf2SeasonEpisodes[2];
		if (startsWith("m3l"))
			return &kEf2SeasonEpisodes[3];
		if (startsWith("m4l"))
			return &kEf2SeasonEpisodes[4];
		if (startsWith("m5l"))
			return &kEf2SeasonEpisodes[5];
		if (startsWith("m6"))
			return &kEf2SeasonEpisodes[6];
		if (startsWith("m7l"))
			return &kEf2SeasonEpisodes[7];
		if (startsWith("m8l"))
			return &kEf2SeasonEpisodes[8];
		if (startsWith("m9l"))
			return &kEf2SeasonEpisodes[9];
		if (startsWith("m10") || startsWith("m11") || startsWith("m12"))
			return &kEf2SeasonEpisodes[10];
		return nullptr;
	}

	return nullptr;
}
