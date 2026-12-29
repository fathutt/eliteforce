/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "core/ef_campaign_config.h"
#include "core/dfscript.h"

#include <cctype>
#include <cstdio>
#include <filesystem>

namespace df3
{
namespace
{

std::string LowerAscii(std::string s)
{
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	return s;
}

std::string StripQuotes(std::string s)
{
	if (s.size() >= 2 && s.front() == '"' && s.back() == '"')
		return s.substr(1, s.size() - 2);
	return s;
}

bool ReadItemsList(const dfscript::Node* node, std::vector<std::string>& out, bool lowercase = false)
{
	if (!node || node->bBlock || node->items.empty())
		return false;
	for (const auto& it : node->items)
	{
		std::string val = StripQuotes(it.text);
		if (!val.empty())
			out.push_back(lowercase ? LowerAscii(val) : val);
	}
	return true;
}

bool ReadFirstText(const dfscript::Node* node, std::string& out, bool lowercase = false)
{
	if (!node || node->bBlock || node->items.empty())
		return false;
	std::string val;
	if (node->items.size() == 1)
	{
		val = StripQuotes(node->items[0].text);
	}
	else
	{
		for (size_t i = 0; i < node->items.size(); ++i)
		{
			if (i > 0)
				val += ", ";
			val += node->items[i].text;
		}
		val = StripQuotes(val);
	}
	out = lowercase ? LowerAscii(val) : val;
	return true;
}

} // namespace

std::string NormalizeCampaignMapName(const char* rawMap)
{
	if (!rawMap)
		return {};
	std::string s = LowerAscii(rawMap);
	const size_t dollar = s.find('$');
	if (dollar != std::string::npos)
		s.erase(dollar);
	if (s.rfind("maps/", 0) == 0)
		s.erase(0, 5);
	else if (s.rfind("level/", 0) == 0)
		s.erase(0, 6);
	if (s.size() > 4 && (s.substr(s.size() - 4) == ".bsp" || s.substr(s.size() - 4) == ".dfw"))
		s.erase(s.size() - 4);
	return s;
}

const CampaignEpisode* CampaignConfig::FindEpisodeForMap(const char* rawMap) const
{
	const std::string m = NormalizeCampaignMapName(rawMap);
	if (m.empty())
		return nullptr;

	for (const auto& ep : episodes)
	{
		if (!ep.startMap.empty() && LowerAscii(ep.startMap) == m)
			return &ep;
	}
	for (const auto& ep : episodes)
	{
		for (const auto& part : ep.parts)
		{
			if (NormalizeCampaignMapName(part.c_str()) == m)
				return &ep;
		}
	}
	for (const auto& ep : episodes)
	{
		for (const auto& leg : ep.legacyMaps)
		{
			if (NormalizeCampaignMapName(leg.c_str()) == m)
				return &ep;
		}
	}
	return nullptr;
}

const CampaignEpisode* CampaignConfig::EpisodeByNumber(int episodeNum) const
{
	std::vector<const CampaignEpisode*> storyEps;
	storyEps.reserve(episodes.size());
	for (const auto& ep : episodes)
	{
		if (!ep.isHub)
			storyEps.push_back(&ep);
	}
	if (storyEps.empty())
		return nullptr;
	for (const auto* ep : storyEps)
	{
		if (ep->number == episodeNum)
			return ep;
	}
	if (episodeNum < 1)
		episodeNum = 1;
	if (episodeNum > (int)storyEps.size())
		episodeNum = (int)storyEps.size();
	return storyEps[(size_t)(episodeNum - 1)];
}

int CampaignConfig::StoryEpisodeNumber(const char* rawMap) const
{
	const CampaignEpisode* ep = FindEpisodeForMap(rawMap);
	if (!ep || ep->isHub)
		return 0;
	if (ep->number > 0)
		return ep->number;
	int idx = 0;
	for (const auto& item : episodes)
	{
		if (item.isHub)
			continue;
		++idx;
		if (&item == ep)
			return idx;
	}
	return 0;
}

bool CampaignConfig::IsTurboliftAvailable(const char* rawMap, int storyEpisode) const
{
	if (turbolift.stops.empty())
		return false;
	if (turbolift.minStory > 0 && storyEpisode < turbolift.minStory)
		return false;
	if (turbolift.hubOnly)
	{
		const CampaignEpisode* ep = FindEpisodeForMap(rawMap);
		return ep && ep->isHub;
	}
	return true;
}

bool CampaignConfig::MatchesNextSeasonTrigger(const char* rawMap) const
{
	if (nextSeason.triggerMaps.empty())
		return false;
	const std::string m = NormalizeCampaignMapName(rawMap);
	if (m.empty())
		return false;
	for (const auto& trig : nextSeason.triggerMaps)
	{
		if (NormalizeCampaignMapName(trig.c_str()) == m)
			return true;
	}
	return false;
}

std::string CampaignConfig::InferSpeakerName(const std::string& soundPath) const
{
	const std::string low = LowerAscii(soundPath);
	const size_t slash = low.find_last_of('/');
	const std::string base = (slash != std::string::npos) ? low.substr(slash + 1) : low;
	const size_t us = base.find('_');
	if (us == std::string::npos || us == 0)
		return {};
	std::string prefix = base.substr(0, us);
	for (const auto& sp : speakers)
	{
		if (sp.prefix == prefix)
			return sp.label;
	}
	if (!prefix.empty() && std::isalpha((unsigned char)prefix[0]))
	{
		prefix[0] = (char)std::toupper((unsigned char)prefix[0]);
		return prefix;
	}
	return {};
}

bool LoadCampaignConfigFromBuffer(const char* text, size_t len, const std::string& sourcePath,
								  CampaignConfig& out, std::string& err)
{
	out = CampaignConfig{};
	if (!text || len == 0)
	{
		err = "empty campaign.dfscript";
		return false;
	}

	dfscript::File doc;
	if (!dfscript::Parse(text, len, sourcePath, doc, err))
		return false;
	if (doc.kind != dfscript::Kind::Data)
	{
		err = sourcePath + ": expected @kind data";
		return false;
	}

	const dfscript::Node* camp = nullptr;
	for (const auto& sec : doc.sections)
	{
		if (sec.bBlock && sec.name == "campaign")
		{
			camp = &sec;
			break;
		}
	}
	if (!camp)
	{
		err = sourcePath + ": missing `campaign { ... }` section";
		return false;
	}

	ReadFirstText(camp->Kid("base_game"), out.baseGame, true);
	out.playerViewheight = 85.0f;
	if (const auto* n = camp->Kid("player_viewheight"))
	{
		double v = 0.0;
		if (!dfscript::Float(*n, v, err))
			return false;
		out.playerViewheight = (float)v;
	}
	if (const auto* n = camp->Kid("season_number"))
	{
		int v = 0;
		if (!dfscript::Int(*n, v, err))
			return false;
		out.seasonNumber = v;
	}
	ReadFirstText(camp->Kid("season"), out.seasonCode);
	ReadFirstText(camp->Kid("heading"), out.heading);
	ReadFirstText(camp->Kid("ship"), out.shipName);
	ReadFirstText(camp->Kid("hub_map"), out.hubMap, true);
	ReadFirstText(camp->Kid("hub_cvar"), out.hubCvar);
	if (const auto* n = camp->Kid("cinematic_skip_fallback"))
	{
		if (!dfscript::Bool(*n, out.cinematicSkipFallback, err))
			return false;
	}
	ReadFirstText(camp->Kid("default_player_name"), out.defaultPlayerName);
	ReadFirstText(camp->Kid("default_player_model"), out.defaultPlayerModel);

	if (const auto* ns = camp->Kid("next_season"); ns && ns->bBlock)
	{
		ReadItemsList(ns->Kid("trigger_maps"), out.nextSeason.triggerMaps, true);
		ReadFirstText(ns->Kid("game"), out.nextSeason.game, true);
		ReadFirstText(ns->Kid("map"), out.nextSeason.map, true);
	}

	if (const auto* uis = camp->Kid("ui_sounds"); uis && uis->bBlock)
	{
		ReadItemsList(uis->Kid("hover"), out.uiSounds.hover);
		ReadItemsList(uis->Kid("click"), out.uiSounds.click);
		ReadItemsList(uis->Kid("back"), out.uiSounds.back);
		ReadItemsList(uis->Kid("change"), out.uiSounds.change);
		ReadItemsList(uis->Kid("error"), out.uiSounds.error);
	}

	ReadItemsList(camp->Kid("menu_music"), out.menuMusic);

	if (const auto* eps = camp->Kid("episodes"); eps && eps->bBlock)
	{
		for (const auto& epNode : eps->kids)
		{
			if (!epNode.bBlock)
				continue;
			CampaignEpisode ep;
			ep.id = epNode.name;
			if (const auto* n = epNode.Kid("number"))
			{
				if (!dfscript::Int(*n, ep.number, err))
					return false;
			}
			ReadFirstText(epNode.Kid("code"), ep.code);
			ReadFirstText(epNode.Kid("card"), ep.cardLabel);
			ReadFirstText(epNode.Kid("title"), ep.title);
			ReadFirstText(epNode.Kid("subtitle"), ep.subtitle);
			ReadFirstText(epNode.Kid("map"), ep.startMap, true);
			if (const auto* n = epNode.Kid("player_viewheight"))
			{
				double v = 0.0;
				if (!dfscript::Float(*n, v, err))
					return false;
				ep.playerViewheight = (float)v;
			}
			ReadItemsList(epNode.Kid("parts"), ep.parts, true);
			ReadItemsList(epNode.Kid("legacy_maps"), ep.legacyMaps, true);
			ReadItemsList(epNode.Kid("ambient_set"), ep.ambientSets, true);
			if (const auto* n = epNode.Kid("is_hub"))
			{
				if (!dfscript::Bool(*n, ep.isHub, err))
					return false;
			}
			if (const auto* atm = epNode.Kid("atmosphere"); atm && atm->bBlock)
			{
				auto parseRgb = [&](const char* key, float dst[3]) {
					std::string rgbStr;
					if (ReadFirstText(atm->Kid(key), rgbStr))
					{
						float r = dst[0], g = dst[1], b = dst[2];
						if (std::sscanf(rgbStr.c_str(), "%f %f %f", &r, &g, &b) == 3)
						{
							dst[0] = r;
							dst[1] = g;
							dst[2] = b;
						}
					}
				};
				auto parseFloat = [&](const char* key, float& dst) -> bool {
					if (const auto* n = atm->Kid(key))
					{
						double v = 0.0;
						if (!dfscript::Float(*n, v, err))
							return false;
						dst = (float)v;
					}
					return true;
				};
				if (const auto* n = atm->Kid("height_fog"))
				{
					if (!dfscript::Bool(*n, ep.atmosphere.heightFogEnabled, err))
						return false;
				}
				parseRgb("height_fog_color", ep.atmosphere.heightFogColor);
				if (!parseFloat("height_fog_density", ep.atmosphere.heightFogDensity))
					return false;
				if (!parseFloat("height_fog_falloff", ep.atmosphere.heightFogFalloff))
					return false;
				if (!parseFloat("height_fog_plane_offset", ep.atmosphere.heightFogPlaneOffset))
					return false;
				if (!parseFloat("height_fog_start_dist", ep.atmosphere.heightFogStartDist))
					return false;
				if (!parseFloat("height_fog_max_opacity", ep.atmosphere.heightFogMaxOpacity))
					return false;

				ReadFirstText(atm->Kid("cookie"), ep.atmosphere.cookieType, true);
				ReadFirstText(atm->Kid("cookie_alt"), ep.atmosphere.cookieAltType, true);
				parseRgb("cookie_color", ep.atmosphere.cookieColor);
				if (!parseFloat("cookie_radius", ep.atmosphere.cookieRadius))
					return false;
				if (!parseFloat("cookie_scale", ep.atmosphere.cookieScale))
					return false;
				if (!parseFloat("cookie_cone", ep.atmosphere.cookieConeDeg))
					return false;
				if (!parseFloat("cookie_speed", ep.atmosphere.cookieSpeed))
					return false;
				if (!parseFloat("cookie_contrast", ep.atmosphere.cookieContrast))
					return false;
				if (!parseFloat("cookie_volumetric", ep.atmosphere.cookieVolumetric))
					return false;
				if (const auto* n = atm->Kid("cookie_max_lights"))
				{
					if (!dfscript::Int(*n, ep.atmosphere.cookieMaxLights, err))
						return false;
				}
				ReadFirstText(atm->Kid("lut"), ep.atmosphere.lutName, true);
				if (!parseFloat("lut_intensity", ep.atmosphere.lutIntensity))
					return false;
				ReadFirstText(atm->Kid("air_particles"), ep.atmosphere.airParticlesPreset, true);
				if (!parseFloat("air_particles_density", ep.atmosphere.airParticlesDensity))
					return false;
				ReadFirstText(atm->Kid("sky_orbital_preset"), ep.atmosphere.skyOrbitalPreset, true);
				if (!parseFloat("sky_warp_speed", ep.atmosphere.skyWarpSpeed))
					return false;
				parseRgb("sky_warp_dir", ep.atmosphere.skyWarpDir);
			}
			out.episodes.push_back(std::move(ep));
		}
	}

	if (const auto* tl = camp->Kid("turbolift"); tl && tl->bBlock)
	{
		ReadFirstText(tl->Kid("heading"), out.turbolift.heading);
		ReadFirstText(tl->Kid("hub_map"), out.turbolift.hubMap, true);
		if (out.turbolift.hubMap.empty())
			out.turbolift.hubMap = out.hubMap;
		if (const auto* n = tl->Kid("min_story"))
		{
			if (!dfscript::Int(*n, out.turbolift.minStory, err))
				return false;
		}
		if (const auto* n = tl->Kid("hub_only"))
		{
			if (!dfscript::Bool(*n, out.turbolift.hubOnly, err))
				return false;
		}
		if (const auto* stops = tl->Kid("stops"); stops && stops->bBlock)
		{
			for (const auto& sNode : stops->kids)
			{
				if (!sNode.bBlock)
					continue;
				CampaignTurboliftStop st;
				st.id = sNode.name;
				ReadFirstText(sNode.Kid("badge"), st.badge);
				ReadFirstText(sNode.Kid("label"), st.label);
				ReadFirstText(sNode.Kid("map"), st.mapName, true);
				ReadFirstText(sNode.Kid("spawn"), st.spawn);
				if (const auto* n = sNode.Kid("part_index"))
				{
					if (!dfscript::Int(*n, st.partIndex, err))
						return false;
				}
				if (const auto* n = sNode.Kid("story_unlock"))
				{
					if (!dfscript::Int(*n, st.storyUnlock, err))
						return false;
				}
				if (const auto* n = sNode.Kid("holodeck"))
				{
					if (!dfscript::Bool(*n, st.isHolodeck, err))
						return false;
				}
				out.turbolift.stops.push_back(std::move(st));
			}
		}
	}

	if (const auto* spk = camp->Kid("speakers"); spk && spk->bBlock)
	{
		for (const auto& kv : spk->kids)
		{
			if (kv.bBlock || kv.items.empty())
				continue;
			out.speakers.push_back(CampaignSpeaker{ LowerAscii(kv.name), StripQuotes(kv.items[0].text) });
		}
	}

	ReadItemsList(camp->Kid("loc_packs"), out.locPacks, true);

	if (const auto* ws = camp->Kid("weapon_slots"); ws && ws->bBlock)
	{
		for (const auto& kv : ws->kids)
		{
			if (kv.bBlock || kv.items.empty())
				continue;
			std::string key = LowerAscii(kv.name);
			if (key.rfind("slot", 0) != 0)
				continue;
			const int slotIdx = std::atoi(key.c_str() + 4);
			if (slotIdx < 0 || slotIdx > 31)
				continue;
			if ((size_t)slotIdx >= out.weaponSlots.size())
				out.weaponSlots.resize((size_t)slotIdx + 1);
			ReadItemsList(&kv, out.weaponSlots[(size_t)slotIdx]);
		}
	}
	return true;
}

bool LoadCampaignConfigFromDir(const std::string& gameDir, CampaignConfig& out, std::string& err)
{
	namespace fs = std::filesystem;
	if (gameDir.empty())
	{
		err = "empty game directory";
		return false;
	}
	const fs::path dirPath(gameDir);
	const fs::path filePath = dirPath / "campaign.dfscript";
	FILE* fp = std::fopen(filePath.string().c_str(), "rb");
	if (!fp)
	{
		err = "cannot open " + filePath.string();
		return false;
	}
	std::fseek(fp, 0, SEEK_END);
	const long sz = std::ftell(fp);
	std::fseek(fp, 0, SEEK_SET);
	if (sz <= 0 || sz > 1024 * 1024)
	{
		std::fclose(fp);
		err = "invalid size for " + filePath.string();
		return false;
	}
	std::string text((size_t)sz, '\0');
	if (std::fread(text.data(), 1, (size_t)sz, fp) != (size_t)sz)
	{
		std::fclose(fp);
		err = "read error: " + filePath.string();
		return false;
	}
	std::fclose(fp);
	if (!LoadCampaignConfigFromBuffer(text.data(), text.size(), filePath.string(), out, err))
		return false;
	std::string dirName = dirPath.filename().string();
	if (dirName.empty() && dirPath.has_parent_path())
		dirName = dirPath.parent_path().filename().string();
	out.gameId = LowerAscii(dirName);
	return true;
}

bool LoadCampaignConfigVfs(const CampaignReadFn& readFn, CampaignConfig& out, std::string& err)
{
	if (!readFn)
	{
		err = "no VFS reader";
		return false;
	}
	std::string text;
	if (!readFn("campaign.dfscript", text, err))
		return false;
	return LoadCampaignConfigFromBuffer(text.data(), text.size(), "campaign.dfscript", out, err);
}

} // namespace df3
