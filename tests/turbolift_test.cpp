/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for HUB-01 Virtual Voyager & Enterprise-E Ship Hub Turbolift directory.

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
	CHECK(voy->stopCount == 18); // 10 Virtual Voyager decks + 8 holodecks
	CHECK(ent->stopCount == 11); // 7 Enterprise-E decks + 4 training holodecks

	int voyDecks = 0, voyHolos = 0;
	for (size_t i = 0; i < voy->stopCount; ++i)
	{
		if (voy->stops[i].isHolodeck) ++voyHolos;
		else ++voyDecks;
	}
	CHECK(voyDecks == 10);
	CHECK(voyHolos == 8);

	// Story episode index tracking for hub progression.
	CHECK(DF3_StoryEpisodeNumber("ef1", "borg1") == 1);
	CHECK(DF3_StoryEpisodeNumber("ef1", "stasis2") == 2);
	CHECK(DF3_StoryEpisodeNumber("ef1", "scavboss") == 3);
	CHECK(DF3_StoryEpisodeNumber("ef1", "borg5") == 4);
	CHECK(DF3_StoryEpisodeNumber("ef1", "dn6") == 5);
	CHECK(DF3_StoryEpisodeNumber("ef1", "forgeboss") == 6);
	CHECK(DF3_StoryEpisodeNumber("ef1", "tour/deck01") == 0);
	CHECK(DF3_StoryEpisodeNumber("ef1", "_holodeck_proton") == 0);

	// Next Season 1 episode dispatch clamping.
	CHECK(std::strcmp(DF3_NextSeason1Episode(0)->startMap, "borg1") == 0);
	CHECK(std::strcmp(DF3_NextSeason1Episode(2)->startMap, "stasis1") == 0);
	CHECK(std::strcmp(DF3_NextSeason1Episode(6)->startMap, "forge1") == 0);
	CHECK(std::strcmp(DF3_NextSeason1Episode(99)->startMap, "forge1") == 0);

	// Pause menu turbolift availability.
	CHECK(DF3_IsTurboliftAvailable("ef1", "tour/deck04"));
	CHECK(DF3_IsTurboliftAvailable("ef1", "borg1"));
	CHECK(DF3_IsTurboliftAvailable("ef2", "ent-deck1_bridge"));
	CHECK(!DF3_IsTurboliftAvailable("ef2", "m1l1a-borg_sphere"));

	if (gFailures)
	{
		std::fprintf(stderr, "turbolift_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("turbolift_test: %d checks passed\n", gChecks);
	return 0;
}
