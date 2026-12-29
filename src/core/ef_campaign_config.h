/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_CORE_EF_CAMPAIGN_CONFIG_H
#define DF3_CORE_EF_CAMPAIGN_CONFIG_H

// Data-driven campaign configuration parsed from standalone campaign.dfscript
// (ARCH-01). Kept separate from src/core/campaign.{h,cpp} so campaign_test
// remains dependency-free.

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace df3
{

struct CampaignAtmosphere
{
	bool heightFogEnabled = false;
	float heightFogColor[3] = { 0.14f, 0.20f, 0.24f }; // sRGB
	float heightFogDensity = 0.0014f;
	float heightFogFalloff = 0.0024f;
	float heightFogPlaneOffset = -20.0f; // relative to smooth camera Z for multi-deck worlds
	float heightFogStartDist = 64.0f;
	float heightFogMaxOpacity = 0.65f;

	std::string cookieType; // grate, fan, blinds, imperial, spot, caustics
	std::string cookieAltType;
	float cookieColor[3] = { 0.32f, 1.0f, 0.46f }; // sRGB
	float cookieRadius = 420.0f;
	float cookieScale = 3.2f;
	float cookieConeDeg = 110.0f;
	float cookieSpeed = 0.0f;
	float cookieContrast = 0.80f;
	float cookieVolumetric = 0.0f;
	int cookieMaxLights = 5;

	// ENV-01: per-episode 3D .cube LUT, 3D air particles, and procedural starfield / warp sky.
	std::string lutName;
	float lutIntensity = 0.72f;
	std::string airParticlesPreset;
	float airParticlesDensity = 1.0f;
	std::string skyOrbitalPreset;
	float skyWarpSpeed = 0.0f;
	float skyWarpDir[3] = { 1.0f, 0.0f, 0.0f };
};

struct CampaignEpisode
{
	std::string id;
	int number = 0;
	std::string code;
	std::string cardLabel;
	std::string title;
	std::string subtitle;
	std::string startMap;
	float playerViewheight = 0.0f;
	std::vector<std::string> parts;
	std::vector<std::string> legacyMaps;
	std::vector<std::string> ambientSets;
	bool isHub = false;
	CampaignAtmosphere atmosphere;
};

struct CampaignTurboliftStop
{
	std::string id;
	std::string badge;
	std::string label;
	std::string mapName;
	std::string spawn;
	int partIndex = 0;
	int storyUnlock = 0;
	bool isHolodeck = false;
};

struct CampaignTurbolift
{
	std::string heading;
	std::string hubMap;
	int minStory = 0;
	bool hubOnly = false;
	std::vector<CampaignTurboliftStop> stops;
};

struct CampaignNextSeason
{
	std::vector<std::string> triggerMaps;
	std::string game;
	std::string map;
};

struct CampaignUiSounds
{
	std::vector<std::string> hover;
	std::vector<std::string> click;
	std::vector<std::string> back;
	std::vector<std::string> change;
	std::vector<std::string> error;
};

struct CampaignSpeaker
{
	std::string prefix;
	std::string label;
};

struct CampaignConfig
{
	std::string gameId;
	std::string baseGame;
	float playerViewheight = 0.0f;
	int seasonNumber = 0;
	std::string seasonCode;
	std::string heading;
	std::string shipName;
	std::string hubMap;
	std::string hubCvar;
	bool cinematicSkipFallback = false;
	std::string defaultPlayerName;
	std::string defaultPlayerModel;
	CampaignNextSeason nextSeason;
	CampaignUiSounds uiSounds;
	std::vector<std::string> menuMusic;
	std::vector<CampaignEpisode> episodes;
	CampaignTurbolift turbolift;
	std::vector<CampaignSpeaker> speakers;
	std::vector<std::string> locPacks;
	std::vector<std::vector<std::string>> weaponSlots;

	const CampaignEpisode* FindEpisodeForMap(const char* rawMap) const;
	const CampaignEpisode* EpisodeByNumber(int episodeNum) const;
	int StoryEpisodeNumber(const char* rawMap) const;
	bool IsTurboliftAvailable(const char* rawMap, int storyEpisode = 0) const;
	bool MatchesNextSeasonTrigger(const char* rawMap) const;
	std::string InferSpeakerName(const std::string& soundPath) const;
};

using CampaignReadFn = std::function<bool(const std::string& relPath, std::string& outText, std::string& err)>;

std::string NormalizeCampaignMapName(const char* rawMap);

bool LoadCampaignConfigFromBuffer(const char* text, size_t len, const std::string& sourcePath,
								  CampaignConfig& out, std::string& err);
bool LoadCampaignConfigFromDir(const std::string& gameDir, CampaignConfig& out, std::string& err);
bool LoadCampaignConfigVfs(const CampaignReadFn& readFn, CampaignConfig& out, std::string& err);

} // namespace df3

#endif // DF3_CORE_EF_CAMPAIGN_CONFIG_H
