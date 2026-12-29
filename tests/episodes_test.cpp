/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for UI-02 / GEO-03 / ARCH-01 balanced 9+9 Season / Episode catalog
// loaded directly from games/{ef1,ef2}/campaign.dfscript.

#include "src/ui/rml/rml_episodes.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>

namespace
{

int gChecks = 0;
int gFailures = 0;

#define CHECK(cond)                                                               \
	do {                                                                          \
		++gChecks;                                                                \
		if (!(cond)) {                                                            \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);  \
			++gFailures;                                                          \
		}                                                                         \
	} while (0)

} // namespace

int main(int argc, char** argv)
{
	const std::filesystem::path gamesRoot = (argc > 1 && argv[1] && argv[1][0])
		? std::filesystem::path(argv[1])
		: std::filesystem::path("games");

	df3::CampaignConfig ef1;
	df3::CampaignConfig ef2;
	std::string err;
	CHECK(df3::LoadCampaignConfigFromDir((gamesRoot / "ef1").string(), ef1, err));
	if (!err.empty())
		std::fprintf(stderr, "ef1 load note: %s\n", err.c_str());
	err.clear();
	CHECK(df3::LoadCampaignConfigFromDir((gamesRoot / "ef2").string(), ef2, err));
	if (!err.empty())
		std::fprintf(stderr, "ef2 load note: %s\n", err.c_str());

	CHECK(ef1.baseGame == "ef2");
	CHECK(ef2.baseGame.empty());
	CHECK(ef1.playerViewheight == 85.0f);
	CHECK(ef2.playerViewheight == 85.0f);
	CHECK(ef1.seasonNumber == 1);
	CHECK(ef2.seasonNumber == 2);
	CHECK(ef1.hubCvar == "ef1_hub_episode");
	CHECK(ef2.hubCvar == "ef2_hub_episode");
	CHECK(ef1.MatchesNextSeasonTrigger("m2l0-sfa"));
	CHECK(ef1.MatchesNextSeasonTrigger("s02e01_sfa"));
	CHECK(ef1.MatchesNextSeasonTrigger("maps/S02E01_SFA.dfw$anchor"));
	CHECK(ef1.nextSeason.game == "ef2");
	CHECK(ef1.nextSeason.map == "s02e01_sfa");
	CHECK(!ef1.uiSounds.hover.empty());
	CHECK(ef1.uiSounds.hover[0] == "sound/interface/button2.wav");
	CHECK(!ef2.uiSounds.click.empty());
	CHECK(ef2.uiSounds.click[0] == "sound/misc/menu/click.wav");
	CHECK(!ef1.menuMusic.empty());
	CHECK(ef1.menuMusic[0] == "music/elite1.mp3");
	CHECK(!ef2.menuMusic.empty());
	CHECK(ef2.menuMusic[0] == "sound/music/intro/intro.mp3");
	CHECK(!ef1.speakers.empty());
	CHECK(ef1.InferSpeakerName("loc/eng/sound/dialog/borg/munro_01.mp3") == "Munro");
	CHECK(ef2.InferSpeakerName("sound/dialog/ent/picard_02.wav") == "Picard");
	CHECK(!ef2.locPacks.empty());

	CHECK(ef1.episodes.size() == 10); // 9 Season 1 episodes + unified uss_voyager hub
	CHECK(ef2.episodes.size() == 10); // 9 Season 2 episodes + unified uss_enterprise_e hub
	for (const auto& ep : ef1.episodes)
		CHECK(!ep.ambientSets.empty());
	for (const auto& ep : ef2.episodes)
		CHECK(!ep.ambientSets.empty());

	// Season 1 map classification (USS Voyager, 9 episodes + hub).
	const auto* e = DF3_FindEpisodeForMap(&ef1, "borg1");
	CHECK(e && e->code == "S01E01" && !e->isHub);
	e = DF3_FindEpisodeForMap(&ef1, "holodeck");
	CHECK(e && e->code == "S01E01");
	e = DF3_FindEpisodeForMap(&ef1, "maps/voy4.bsp");
	CHECK(e && e->code == "S01E02");
	e = DF3_FindEpisodeForMap(&ef1, "stasis2");
	CHECK(e && e->code == "S01E03");
	e = DF3_FindEpisodeForMap(&ef1, "scavboss");
	CHECK(e && e->code == "S01E04");
	e = DF3_FindEpisodeForMap(&ef1, "borg6");
	CHECK(e && e->code == "S01E05");
	e = DF3_FindEpisodeForMap(&ef1, "dn6");
	CHECK(e && e->code == "S01E06");
	e = DF3_FindEpisodeForMap(&ef1, "voy16");
	CHECK(e && e->code == "S01E07");
	e = DF3_FindEpisodeForMap(&ef1, "forgeboss");
	CHECK(e && e->code == "S01E08");
	e = DF3_FindEpisodeForMap(&ef1, "m1l1a-borg_sphere$start");
	CHECK(e && e->code == "S01E09");
	e = DF3_FindEpisodeForMap(&ef1, "s01e09_borg_sphere");
	CHECK(e && e->code == "S01E09" && !e->isHub);
	e = DF3_FindEpisodeForMap(&ef1, "maps/s01e09_borg_sphere.bsp$start");
	CHECK(e && e->code == "S01E09" && !e->isHub);
	e = DF3_FindEpisodeForMap(&ef1, "tour/deck04");
	CHECK(e && e->code == "HUB" && e->isHub);
	e = DF3_FindEpisodeForMap(&ef1, "_holodeck_proton");
	CHECK(e && e->code == "HUB" && e->isHub);
	e = DF3_FindEpisodeForMap(&ef1, "uss_voyager");
	CHECK(e && e->code == "HUB" && e->isHub);

	// Season 2 map classification (USS Enterprise-E, 9 episodes + hub).
	e = DF3_FindEpisodeForMap(&ef2, "m2l1-sfa");
	CHECK(e && e->code == "S02E01");
	e = DF3_FindEpisodeForMap(&ef2, "s02e01_sfa");
	CHECK(e && e->code == "S02E01");
	e = DF3_FindEpisodeForMap(&ef2, "m3l1a-forever");
	CHECK(e && e->code == "S02E02");
	e = DF3_FindEpisodeForMap(&ef2, "m6-exterior");
	CHECK(e && e->code == "S02E05");
	e = DF3_FindEpisodeForMap(&ef2, "m9l1a-klingon_base");
	CHECK(e && e->code == "S02E08");
	e = DF3_FindEpisodeForMap(&ef2, "level/m11l3b-drull_ruins3_boss.dfw");
	CHECK(e && e->code == "S02E09");
	e = DF3_FindEpisodeForMap(&ef2, "uss_enterprise_e$s4_spawn");
	CHECK(e && e->code == "HUB" && e->isHub);
	e = DF3_FindEpisodeForMap(&ef2, "ent-deck1_bridge");
	CHECK(e && e->code == "HUB" && e->isHub);

	CHECK(DF3_FindEpisodeForMap(nullptr, "s01e01_borg_prologue") == nullptr);

	// FIX-07: Data-driven per-episode volumetric atmosphere & light cookie profiles.
	const auto* borgSphere = DF3_FindEpisodeForMap(&ef1, "s01e09_borg_sphere");
	CHECK(borgSphere != nullptr);
	CHECK(borgSphere && borgSphere->atmosphere.heightFogEnabled);
	CHECK(borgSphere && borgSphere->atmosphere.heightFogDensity > 0.0005f);
	CHECK(borgSphere && borgSphere->atmosphere.heightFogColor[1] > borgSphere->atmosphere.heightFogColor[0]);
	CHECK(borgSphere && !borgSphere->atmosphere.cookieType.empty());
	CHECK(borgSphere && borgSphere->atmosphere.cookieVolumetric > 0.0f);
	CHECK(borgSphere && borgSphere->atmosphere.cookieMaxLights == 2);
	CHECK(borgSphere && borgSphere->playerViewheight == 0.0f);

	const auto* borgCube = DF3_FindEpisodeForMap(&ef1, "s01e05_borg_cube");
	CHECK(borgCube && borgCube->atmosphere.heightFogEnabled);
	const auto* voyHub = DF3_FindEpisodeForMap(&ef1, "uss_voyager");
	CHECK(voyHub && !voyHub->atmosphere.heightFogEnabled);

	if (gFailures)
	{
		std::fprintf(stderr, "episodes_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("episodes_test: %d checks passed\n", gChecks);
	return 0;
}
