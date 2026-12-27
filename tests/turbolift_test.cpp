/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for HUB-01 / GEO-03 / ARCH-01 Ship Hub Turbolift directory
// loaded directly from games/{ef1,ef2}/campaign.dfscript.

#include "src/ui/rml/rml_turbolift.h"

#include <cstdio>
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
	err.clear();
	CHECK(df3::LoadCampaignConfigFromDir((gamesRoot / "ef2").string(), ef2, err));

	CHECK(ef1.turbolift.stops.size() == 20); // 10 Virtual Voyager decks + brig + 9 holodecks
	CHECK(ef2.turbolift.stops.size() == 11); // 7 Enterprise-E decks + 4 training holodecks
	CHECK(ef1.turbolift.hubMap == "uss_voyager");
	CHECK(ef2.turbolift.hubMap == "uss_enterprise_e");

	int voyDecks = 0, voyHolos = 0;
	for (const auto& s : ef1.turbolift.stops)
	{
		if (s.isHolodeck) ++voyHolos;
		else ++voyDecks;
	}
	CHECK(voyDecks == 11);
	CHECK(voyHolos == 9);

	// Story episode index tracking for hub progression (9 Season 1 episodes).
	CHECK(DF3_StoryEpisodeNumber(&ef1, "borg1") == 1);
	CHECK(DF3_StoryEpisodeNumber(&ef1, "voy4") == 2);
	CHECK(DF3_StoryEpisodeNumber(&ef1, "stasis2") == 3);
	CHECK(DF3_StoryEpisodeNumber(&ef1, "scavboss") == 4);
	CHECK(DF3_StoryEpisodeNumber(&ef1, "borg5") == 5);
	CHECK(DF3_StoryEpisodeNumber(&ef1, "dn6") == 6);
	CHECK(DF3_StoryEpisodeNumber(&ef1, "voy16") == 7);
	CHECK(DF3_StoryEpisodeNumber(&ef1, "forgeboss") == 8);
	CHECK(DF3_StoryEpisodeNumber(&ef1, "s01e09_borg_sphere") == 9);
	CHECK(DF3_StoryEpisodeNumber(&ef1, "tour/deck01") == 0);
	CHECK(DF3_StoryEpisodeNumber(&ef1, "_holodeck_proton") == 0);

	// Next Season 1 episode dispatch clamping (1..9).
	CHECK(DF3_NextCampaignEpisode(&ef1, 0)->startMap == "s01e01_borg_prologue");
	CHECK(DF3_NextCampaignEpisode(&ef1, 2)->startMap == "s01e02_voyager_boarded");
	CHECK(DF3_NextCampaignEpisode(&ef1, 8)->startMap == "s01e08_the_forge");
	CHECK(DF3_NextCampaignEpisode(&ef1, 9)->startMap == "s01e09_borg_sphere");
	CHECK(DF3_NextCampaignEpisode(&ef1, 99)->startMap == "s01e09_borg_sphere");

	// Pause menu turbolift availability.
	CHECK(DF3_IsTurboliftAvailable(&ef1, "tour/deck04"));
	CHECK(DF3_IsTurboliftAvailable(&ef1, "uss_voyager"));
	CHECK(DF3_IsTurboliftAvailable(&ef1, "s01e09_borg_sphere"));
	CHECK(DF3_IsTurboliftAvailable(&ef2, "ent-deck1_bridge"));
	CHECK(DF3_IsTurboliftAvailable(&ef2, "uss_enterprise_e"));
	CHECK(!DF3_IsTurboliftAvailable(&ef2, "m2l1-sfa"));
	CHECK(!DF3_IsTurboliftAvailable(nullptr, "uss_voyager"));

	if (gFailures)
	{
		std::fprintf(stderr, "turbolift_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("turbolift_test: %d checks passed\n", gChecks);
	return 0;
}
