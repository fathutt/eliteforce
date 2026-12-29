/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "tools/migrate/ef1_entity_map.h"
#include "tools/migrate/bsp_level.h"
#include "tools/migrate/ef1_icarus.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>

namespace df3migrate
{
namespace
{

std::string Lower(std::string s)
{
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	return s;
}

std::string CleanTargetName(const std::string& raw)
{
	std::string out;
	out.reserve(raw.size());
	for (char c : raw)
		out.push_back((std::isalnum((unsigned char)c) || c == '_') ? (char)std::tolower((unsigned char)c) : '_');
	return out;
}

std::string ShiftOriginZ(const std::string& originStr, double dz)
{
	double x = 0, y = 0, z = 0;
	if (std::sscanf(originStr.c_str(), "%lf %lf %lf", &x, &y, &z) != 3)
		return originStr;
	z += dz;
	char buf[96];
	std::snprintf(buf, sizeof(buf), "%.6g %.6g %.6g", x, y, z);
	return buf;
}

std::string MultiplyScaleStr(const std::string& rawScale, double factor)
{
	double cur = 1.0;
	if (!rawScale.empty())
	{
		char* end = nullptr;
		const double parsed = std::strtod(rawScale.c_str(), &end);
		if (end && end != rawScale.c_str() && std::isfinite(parsed) && parsed > 0.0)
			cur = parsed;
	}
	char buf[64];
	std::snprintf(buf, sizeof(buf), "%.6g", cur * factor);
	return buf;
}

struct RawEntity
{
	std::vector<std::pair<std::string, std::string>> pairs;

	std::string Get(const std::string& key) const
	{
		const std::string lk = Lower(key);
		for (const auto& kv : pairs)
			if (Lower(kv.first) == lk)
				return kv.second;
		return {};
	}

	bool Has(const std::string& key) const
	{
		const std::string lk = Lower(key);
		for (const auto& kv : pairs)
			if (Lower(kv.first) == lk)
				return true;
		return false;
	}

	void Set(const std::string& key, const std::string& val)
	{
		const std::string lk = Lower(key);
		for (auto& kv : pairs)
		{
			if (Lower(kv.first) == lk)
			{
				kv.second = val;
				return;
			}
		}
		pairs.emplace_back(key, val);
	}

	void Erase(const std::string& key)
	{
		const std::string lk = Lower(key);
		pairs.erase(std::remove_if(pairs.begin(), pairs.end(),
								   [&](const auto& kv) { return Lower(kv.first) == lk; }),
					pairs.end());
	}
};

std::vector<RawEntity> ParseEntities(const std::string& src)
{
	std::vector<RawEntity> out;
	size_t p = 0;
	const size_t n = src.size();
	auto skipWs = [&]() {
		while (p < n && (src[p] == ' ' || src[p] == '\t' || src[p] == '\r' || src[p] == '\n'))
			++p;
	};
	auto readTok = [&](std::string& tok) -> bool {
		skipWs();
		if (p >= n) return false;
		if (src[p] == '"')
		{
			++p;
			const size_t s = p;
			while (p < n && src[p] != '"') ++p;
			tok.assign(src.data() + s, p - s);
			if (p < n) ++p;
			return true;
		}
		const size_t s = p;
		while (p < n && src[p] != ' ' && src[p] != '\t' && src[p] != '\r' && src[p] != '\n') ++p;
		tok.assign(src.data() + s, p - s);
		return true;
	};

	std::string tok;
	while (readTok(tok))
	{
		if (tok != "{") continue;
		RawEntity ent;
		while (readTok(tok) && tok != "}")
		{
			std::string val;
			if (!readTok(val)) break;
			ent.pairs.emplace_back(tok, val);
		}
		out.push_back(std::move(ent));
	}
	return out;
}

void EmitEntity(std::ostringstream& os, const RawEntity& e)
{
	os << "{\n";
	for (const auto& kv : e.pairs)
		os << "\"" << kv.first << "\" \"" << kv.second << "\"\n";
	os << "}\n";
}

} // namespace

bool MapEf1NpcClass(const std::string& ef1Class, std::string& outEf2TikModel, std::string& outAiStateFile)
{
	const std::string c = Lower(ef1Class);
	if (c.rfind("npc_", 0) != 0)
		return false;

	outAiStateFile.clear();

	// Borg enemies -> EF2 Borg drones (higher-poly) with combat Borg AI.
	if (c == "npc_borg")
	{
		outEf2TikModel = "models/char/borg-sphere-drone-m1.tik";
		outAiStateFile = "ai/brgdrn/ms_brgdrn.dfscript";
		return true;
	}
	// Starfleet Hazard Team -> EF2 higher-quality Voyager-era Hazard Team models (owner decision 26.12).
	if (c == "npc_tuvok")
	{
		outEf2TikModel = "models/char/starfleet_tuvok-voyager.tik";
		return true;
	}
	if (c == "npc_chell")
	{
		outEf2TikModel = "models/char/hazardteam_chell-voyager.tik";
		return true;
	}
	if (c == "npc_telsia")
	{
		outEf2TikModel = "models/char/hazardteam_telsia-voyager.tik";
		return true;
	}
	if (c == "npc_chang")
	{
		outEf2TikModel = "models/char/hazardteam_chang-voyager.tik";
		return true;
	}
	if (c == "npc_jurot")
	{
		outEf2TikModel = "models/char/hazardteam_jurot.tik";
		return true;
	}
	if (c == "npc_munro")
	{
		outEf2TikModel = "models/char/hazardteam_munro-voyager.tik";
		return true;
	}
	if (c == "npc_foster" || c == "npc_biessman" || c == "npc_starfleet")
	{
		outEf2TikModel = "models/char/starfleet_crew-male2.tik";
		return true;
	}
	if (c == "npc_starfleet_random")
	{
		outEf2TikModel = "models/char/starfleet_crew-female-voyager.tik";
		return true;
	}
	// Klingons -> EF2 Klingon mercenaries with combat AI.
	if (c.find("klingon") != std::string::npos)
	{
		outEf2TikModel = "models/char/klingon-m9-merc-disruptor-m1.tik";
		outAiStateFile = "ai/ef1_trooper.dfscript";
		return true;
	}
	// Unique EF1 bridge crew, holodeck cast, aliens, and bosses -> native converted EF1 .mdr -> .dfo 2.0.
	static const struct { const char* ef1; const char* charName; const char* ai; } kEf1Unique[] = {
		{ "npc_janeway",         "janeway",        nullptr },
		{ "npc_seven",           "seven",          nullptr },
		{ "npc_torres",          "torres",         nullptr },
		{ "npc_chakotay",        "chakotay",       nullptr },
		{ "npc_paris",           "paris",          nullptr },
		{ "npc_kim",             "kim",            nullptr },
		{ "npc_doctor",          "doctor",         nullptr },
		{ "npc_neelix",          "neelix",         nullptr },
		{ "npc_vorik",           "vorik",          nullptr },
		{ "npc_captainproton",   "captainproton",  nullptr },
		{ "npc_chaotica",        "chaotica",       nullptr },
		{ "npc_chaoticaguard",   "chaoticaguard",  nullptr },
		{ "npc_goodheart",       "goodheart",      nullptr },
		{ "npc_satansrobot",     "satansrobot",    "ai/ef1_boss.dfscript" },
		{ "npc_desperado",       "desperado",      nullptr },
		{ "npc_paladin",         "paladin",        nullptr },
		{ "npc_munroscav",       "munroscav",      nullptr },
		{ "npc_species8472",     "species8472",    "ai/ef1_species8472.dfscript" },
		{ "npc_reaver",          "reaver",         "ai/ef1_reaver.dfscript" },
		{ "npc_harvester",       "harvester",      "ai/ef1_harvester.dfscript" },
		{ "npc_vohrsoth",        "vohrsoth",       "ai/ef1_boss.dfscript" },
		{ "npc_forgeboss",       "vohrsoth",       "ai/ef1_boss.dfscript" },
		{ "npc_scavboss",        "hirogen_alpha",  "ai/ef1_boss.dfscript" },
		{ "npc_biohulk",         "biohulk",        "ai/ef1_harvester.dfscript" },
		{ "npc_hirogen",         "hirogen",        "ai/ef1_trooper.dfscript" },
		{ "npc_hirogen_alpha",   "hirogen_alpha",  "ai/ef1_boss.dfscript" },
		{ "npc_malon",           "malon",          "ai/ef1_trooper.dfscript" },
		{ "npc_stasis",          "stasis",         "ai/ef1_trooper.dfscript" },
		{ "npc_etherian",        "stasis",         "ai/ef1_trooper.dfscript" },
		{ "npc_avatar",          "avatar",         "ai/ef1_trooper.dfscript" },
		{ "npc_warriorbot",      "warriorbot",     "ai/ef1_trooper.dfscript" },
		{ "npc_scoutbot",        "scoutbot",       "ai/ef1_trooper.dfscript" },
		{ "npc_headbot",         "headbot",        "ai/ef1_trooper.dfscript" },
		{ "npc_hunterseeker",    "hunterseeker",   "ai/ef1_trooper.dfscript" },
		{ "npc_parasite",        "parasite",       "ai/ef1_reaver.dfscript" },
		{ "npc_imperial",        "imperial",       "ai/ef1_trooper.dfscript" },
		{ "npc_imperial_blue",   "imperial_blue",  "ai/ef1_trooper.dfscript" },
		{ "npc_imperial_gold",   "imperial_gold",  "ai/ef1_trooper.dfscript" },
		{ "npc_imperial_raider", "imperial_raider","ai/ef1_trooper.dfscript" },
	};
	for (const auto& u : kEf1Unique)
	{
		if (c == u.ef1)
		{
			outEf2TikModel = std::string("models/ef1_char/") + u.charName + ".tik";
			if (u.ai) outAiStateFile = u.ai;
			return true;
		}
	}
	if (c.find("borg") != std::string::npos)
	{
		outEf2TikModel = "models/char/borg-sphere-drone-m1.tik";
		outAiStateFile = "ai/brgdrn/ms_brgdrn.dfscript";
		return true;
	}
	if (c.find("turret") != std::string::npos)
	{
		outEf2TikModel = "models/ef1_char/scoutbot.tik";
		outAiStateFile = "ai/ef1_trooper.dfscript";
		return true;
	}
	// Generic fallback: Starfleet officer so no NPC spawn fails.
	outEf2TikModel = "models/char/starfleet_crew-male.tik";
	return true;
}

Ef1EntityMapResult MapEf1EntitiesToEf2(const std::string& rawEntities, const std::string& mapName)
{
	Ef1EntityMapResult res;
	const auto ents = ParseEntities(rawEntities);
	res.totalEntities = (uint32_t)ents.size();

	std::set<std::string> scriptsSeen;
	auto recordScript = [&](const std::string& s) {
		if (!s.empty() && Lower(s) != "null")
			scriptsSeen.insert(Lower(s));
	};

	std::ostringstream os;
	bool hasPlayerStart = false;

	for (auto e : ents)
	{
		const std::string cn = Lower(e.Get("classname"));
		if (cn.empty())
			continue;

		// Skip Q3/EF1 compile-time-only lights and legacy waypoints (replaced by .dfnav).
		if (cn == "light" || cn.rfind("waypoint", 0) == 0 || cn == "point_combat")
			continue;

		// Normalize script_targetname / NPC_targetname -> targetname for Morpheus $target lookup,
		// and strip ICARUS/EF1-only metadata keys so EF2 spawn logs stay clean.
		if (!e.Has("targetname") && e.Has("script_targetname"))
			e.Set("targetname", CleanTargetName(e.Get("script_targetname")));
		else if (!e.Has("targetname") && e.Has("npc_targetname"))
			e.Set("targetname", CleanTargetName(e.Get("npc_targetname")));
		else if (e.Has("targetname"))
			e.Set("targetname", CleanTargetName(e.Get("targetname")));
		if (!e.Has("target") && e.Has("npc_target"))
			e.Set("target", CleanTargetName(e.Get("npc_target")));
		else if (e.Has("target"))
			e.Set("target", CleanTargetName(e.Get("target")));
		const std::string rawSpawnScript = e.Get("spawnscript");
		const std::string rawUseScript = e.Get("usescript");
		const std::string rawDeathScript = e.Get("deathscript");
		const bool isActor = (cn.rfind("monster_", 0) == 0 || cn.rfind("actor_", 0) == 0 || cn.rfind("npc_", 0) == 0);
		e.Erase("script_targetname");
		e.Erase("npc_targetname");
		e.Erase("npc_target");
		e.Erase("npc_type");
		e.Erase("soundset");
		e.Erase("infostring");
		e.Erase("nocombatsounds");
		e.Erase("ffdeathscript");
		e.Erase("material");
		e.Erase("sounds");
		e.Erase("paintarget");
		e.Erase("cameragroup");
		e.Erase("nobasicsounds");
		e.Erase("noextrasounds");
		e.Erase("noscavsounds");
		e.Erase("ownername");
		e.Erase("target2");
		e.Erase("angerscript");
		e.Erase("awakescript");
		e.Erase("closetarget");
		e.Erase("touchscript");
		e.Erase("opentarget");
		e.Erase("playerteam");
		e.Erase("attackscript");
		e.Erase("model2");
		e.Erase("noted");
		e.Erase("splashdamage");
		e.Erase("splashradius");
		e.Erase("spawnscript");
		e.Erase("usescript");
		e.Erase("deathscript");
		e.Erase("painscript");
		e.Erase("blockedscript");
		e.Erase("angscript");
		e.Erase("fleescript");
		e.Erase("team");
		if (!isActor)
			e.Erase("statefile");
		e.pairs.erase(std::remove_if(e.pairs.begin(), e.pairs.end(),
									 [&](const auto& kv) {
										 const std::string kl = Lower(kv.first);
										 return kl.rfind("parm", 0) == 0 && kl.size() > 4 &&
												std::isdigit((unsigned char)kl[4]);
									 }),
					  e.pairs.end());

		if (cn == "worldspawn")
		{
			res.worldSpawnScript = rawSpawnScript;
			recordScript(res.worldSpawnScript);
			res.worldMusic = e.Get("music");
			if (!res.worldMusic.empty())
				e.Set("soundtrack", "music/ef1_" + CleanTargetName(mapName) + ".dfscript");
			e.Erase("music");
			e.Erase("targetname");
			e.Erase("target");
			EmitEntity(os, e);
			continue;
		}

		if (cn == "info_player_start" || cn == "info_player_deathmatch")
		{
			if (cn == "info_player_start" && !e.Has("targetname") && e.Has("target") && res.ef1StartTarget.empty())
				res.ef1StartTarget = CleanTargetName(e.Get("target"));
			e.Set("classname", "info_player_start");
			// Q3/EF1 player origin is +24 above floor (mins.z=-24); EF2 starts at floor (mins.z=0).
			if (e.Has("origin"))
				e.Set("origin", ShiftOriginZ(e.Get("origin"), -24.0));
			hasPlayerStart = true;
			EmitEntity(os, e);
			continue;
		}

		if (cn == "target_level_change")
		{
			e.Set("classname", "trigger_changelevel");
			const std::string mn = e.Get("mapname");
			if (!mn.empty())
				e.Set("map", mn);
			e.Erase("mapname");
			res.mappedTriggers++;
			EmitEntity(os, e);
			continue;
		}

		if (cn == "target_scriptrunner")
		{
			recordScript(rawUseScript);
			e.Set("classname", "trigger_relay");
			if (!rawUseScript.empty())
				e.Set("thread", Ef1ScriptThreadName(rawUseScript));
			res.mappedTriggers++;
			EmitEntity(os, e);
			continue;
		}

		if (cn == "target_speaker")
		{
			e.Set("classname", "sound_speaker");
			EmitEntity(os, e);
			continue;
		}

		if (cn == "func_door")
		{
			const std::string model = e.Get("model");
			if (!model.empty() && model[0] == '*')
			{
				// Translate EF1 func_door spawnflags (1=START_OPEN, 4=CRUSHER, 8=TOGGLE, 16=FORCE_ACTIVATE, 0=auto-open)
				// into EF2 Door spawnflags (1=START_OPEN, 32=TOGGLE, 64=DOOR_AUTO_OPEN).
				const int rawSf = std::atoi(e.Get("spawnflags").c_str());
				const bool hasTargetname = !e.Get("targetname").empty();
				int ef2Sf = rawSf;
				if ((rawSf & (64 | 128)) == 0)
				{
					ef2Sf = 0;
					if (rawSf & 1) ef2Sf |= 1;
					if ((rawSf & 8) && hasTargetname) ef2Sf |= 32;
					if (!hasTargetname && !(ef2Sf & 32))
						ef2Sf |= 64;
				}
				if (std::atoi(e.Get("dmg").c_str()) < 0)
					e.Set("dmg", "0");
				if (ef2Sf != 0)
					e.Set("spawnflags", std::to_string(ef2Sf));
				else
					e.Erase("spawnflags");
				res.mappedDoors++;
				EmitEntity(os, e);
			}
			continue;
		}

		if (cn == "func_usable" || cn == "func_static" || cn == "func_breakable" || cn == "func_explodable")
		{
			const std::string model = e.Get("model");
			if (!model.empty() && model[0] == '*')
			{
				const bool isExpl = (cn == "func_breakable" || cn == "func_explodable");
				e.Set("classname", isExpl ? "func_explodingwall" : "script_object");
				EmitEntity(os, e);
			}
			continue;
		}

		if (cn == "trigger_multiple" || cn == "trigger_once" || cn == "trigger_hurt")
		{
			const std::string model = e.Get("model");
			if (model.empty() || model[0] != '*')
				continue;
			if (cn == "trigger_hurt")
			{
				// EF1 START_OFF(1)/SILENT(4) collide with EF2 TriggerUse VISIBLE(1)/NOT_PLAYERS(4).
				e.Erase("spawnflags");
				const std::string dmg = e.Get("dmg");
				if (!dmg.empty())
					e.Set("damage", dmg);
				e.Erase("dmg");
			}
			if (!rawUseScript.empty())
			{
				recordScript(rawUseScript);
				e.Set("thread", Ef1ScriptThreadName(rawUseScript));
			}
			res.mappedTriggers++;
			EmitEntity(os, e);
			continue;
		}

		if (cn == "target_relay" || cn == "target_counter" || cn == "target_activate" ||
			cn == "target_deactivate" || cn == "target_autosave")
		{
			e.Set("classname", "trigger_relay");
			EmitEntity(os, e);
			continue;
		}

		if (cn == "ref_tag" || cn == "info_notnull" || cn == "info_null" || cn == "path_corner")
		{
			e.Set("classname", "script_origin");
			EmitEntity(os, e);
			continue;
		}

		// Map EF1 NPCs -> real combat EF2 Actors for enemies/bosses, script_model for non-combat allies (AI-01).
		std::string tikModel, aiState;
		if (MapEf1NpcClass(cn, tikModel, aiState))
		{
			const bool isEnemyActor = !aiState.empty();
			e.Set("classname", isEnemyActor ? "monster_generic" : "script_model");
			e.Set("model", tikModel);
			const bool isNativeEf1 = (tikModel.rfind("models/ef1_char/", 0) == 0);
			// SCALE-01: EF2 humanoids spawn at native 1.0 inside 1.45x EF1 corridors;
			// native EF1 .mdr models scale up by 1.45x. Shift all Q3 +24 origins to floor z=0.
			if (isNativeEf1)
				e.Set("scale", MultiplyScaleStr(e.Get("scale"), kEf1ToEf2Scale));
			if (e.Has("origin"))
				e.Set("origin", ShiftOriginZ(e.Get("origin"), -24.0));
			if (isEnemyActor)
			{
				e.Set("actortype", "enemy");
				e.Set("masterstatemap", aiState);
				e.Set("aggressive", "1");
				e.Erase("statefile");
			}
			if (!rawDeathScript.empty() && Lower(rawDeathScript) != "null")
				e.Set("killthread", Ef1ScriptThreadName(rawDeathScript));
			if (!rawUseScript.empty() && Lower(rawUseScript) != "null")
				e.Set("usethread", Ef1ScriptThreadName(rawUseScript));
			recordScript(rawSpawnScript);
			recordScript(rawUseScript);
			recordScript(rawDeathScript);
			res.mappedNpcs++;
			EmitEntity(os, e);
			continue;
		}

		// Compile-time Q3Map misc_model is already baked into BSP geometry.
		if (cn == "misc_model")
			continue;

		// Runtime EF1 .md3 props (misc_model_breakable, health/ammo/crystal stations, panels).
		// Promote health/ammo/crystal stations to interactive EF2 Dispenser entities (AI-01).
		if (cn.rfind("misc_model_", 0) == 0)
		{
			std::string mdl = Lower(e.Get("model"));
			const bool isHealthStation = (cn.find("_health") != std::string::npos);
			const bool isAmmoStation = (cn.find("_ammo") != std::string::npos || cn.find("_crystal_station") != std::string::npos);
			if (mdl.empty())
			{
				if (cn == "misc_model_borg_health") mdl = "models/mapobjects/borg/borg_health.md3";
				else if (cn == "misc_model_borg_ammo") mdl = "models/mapobjects/borg/borg_ammo.md3";
				else if (cn == "misc_model_borg_crystal_station") mdl = "models/mapobjects/borg/crys_term.md3";
				else if (cn == "misc_model_scavenger_health") mdl = "models/mapobjects/scavenger/scav_health.md3";
				else if (cn == "misc_model_scavenger_ammo") mdl = "models/mapobjects/scavenger/scav_ammo.md3";
				else if (cn == "misc_model_forge_health") mdl = "models/mapobjects/forge/forge_health.md3";
				else if (cn == "misc_model_forge_ammo") mdl = "models/mapobjects/forge/forge_ammo.md3";
				else if (cn == "misc_model_dreadnought_health") mdl = "models/mapobjects/dn/dn_health.md3";
				else if (cn == "misc_model_dreadnought_ammo") mdl = "models/mapobjects/dn/dn_ammo.md3";
			}
			if (!mdl.empty() && mdl[0] != '*')
			{
				if (isHealthStation || isAmmoStation)
				{
					e.Set("classname", "Dispenser");
					e.Set("dispenser_type", isHealthStation ? "health" : "ammo");
					if (isAmmoStation)
						e.Set("dispenser_subtype", "Plasma");
					e.Set("dispenser_maxamount", "100");
					e.Set("dispenser_rate", "25");
					e.Set("dispenser_regenrate", "5");
				}
				else
				{
					e.Set("classname", "script_model");
				}
				e.Set("model", mdl);
				e.Set("scale", MultiplyScaleStr(e.Get("scale"), kEf1ToEf2Scale));
				e.Erase("health");
				e.Erase("splashdamage");
				e.Erase("splashradius");
				e.Erase("spawnflags");
				EmitEntity(os, e);
			}
			continue;
		}
	}

	if (!hasPlayerStart)
	{
		RawEntity start;
		start.Set("classname", "info_player_start");
		start.Set("origin", "0 0 64");
		EmitEntity(os, start);
	}

	res.mappedEntities = os.str();
	res.referencedScripts.assign(scriptsSeen.begin(), scriptsSeen.end());
	return res;
}

} // namespace df3migrate
