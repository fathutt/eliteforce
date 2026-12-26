/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for HUB-01 / GEO-03 Virtual Voyager & Enterprise-E Ship Hub Turbolift directory.

#include "src/ui/rml/rml_turbolift.h"

#include <cstdio>
#include <cstring>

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

int main()
{
	const auto* voy = DF3_FindShipHub("ef1");
	const auto* ent = DF3_FindShipHub("ef2");
	CHECK(voy != nullptr);
	CHECK(ent != nullptr);
	CHECK(DF3_FindShipHub("none") == nullptr);
	CHECK(voy->stopCount == 20); // 10 Virtual Voyager decks + brig + 9 holodecks
	CHECK(ent->stopCount == 11); // 7 Enterprise-E decks + 4 training holodecks
	CHECK(std::strcmp(voy->hubMap, "uss_voyager") == 0);
	CHECK(std::strcmp(ent->hubMap, "uss_enterprise_e") == 0);

	int voyDecks = 0, voyHolos = 0;
	for (size_t i = 0; i < voy->stopCount; ++i)
	{
		if (voy->stops[i].isHolodeck) ++voyHolos;
		else ++voyDecks;
	}
	CHECK(voyDecks == 11);
	CHECK(voyHolos == 9);

	// Story episode index tracking for hub progression (9 Season 1 episodes).
	CHECK(DF3_StoryEpisodeNumber("ef1", "borg1") == 1);
	CHECK(DF3_StoryEpisodeNumber("ef1", "voy4") == 2);
	CHECK(DF3_StoryEpisodeNumber("ef1", "stasis2") == 3);
	CHECK(DF3_StoryEpisodeNumber("ef1", "scavboss") == 4);
	CHECK(DF3_StoryEpisodeNumber("ef1", "borg5") == 5);
	CHECK(DF3_StoryEpisodeNumber("ef1", "dn6") == 6);
	CHECK(DF3_StoryEpisodeNumber("ef1", "voy16") == 7);
	CHECK(DF3_StoryEpisodeNumber("ef1", "forgeboss") == 8);
	CHECK(DF3_StoryEpisodeNumber("ef1", "s01e09_borg_sphere") == 9);
	CHECK(DF3_StoryEpisodeNumber("ef1", "tour/deck01") == 0);
	CHECK(DF3_StoryEpisodeNumber("ef1", "_holodeck_proton") == 0);

	// Next Season 1 episode dispatch clamping (1..9).
	CHECK(std::strcmp(DF3_NextSeason1Episode(0)->startMap, "s01e01_borg_prologue") == 0);
	CHECK(std::strcmp(DF3_NextSeason1Episode(2)->startMap, "s01e02_voyager_boarded") == 0);
	CHECK(std::strcmp(DF3_NextSeason1Episode(8)->startMap, "s01e08_the_forge") == 0);
	CHECK(std::strcmp(DF3_NextSeason1Episode(9)->startMap, "s01e09_borg_sphere") == 0);
	CHECK(std::strcmp(DF3_NextSeason1Episode(99)->startMap, "s01e09_borg_sphere") == 0);

	// Pause menu turbolift availability.
	CHECK(DF3_IsTurboliftAvailable("ef1", "tour/deck04"));
	CHECK(DF3_IsTurboliftAvailable("ef1", "uss_voyager"));
	CHECK(DF3_IsTurboliftAvailable("ef1", "s01e09_borg_sphere"));
	CHECK(DF3_IsTurboliftAvailable("ef2", "ent-deck1_bridge"));
	CHECK(DF3_IsTurboliftAvailable("ef2", "uss_enterprise_e"));
	CHECK(!DF3_IsTurboliftAvailable("ef2", "m2l1-sfa"));

	if (gFailures)
	{
		std::fprintf(stderr, "turbolift_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("turbolift_test: %d checks passed\n", gChecks);
	return 0;
}
