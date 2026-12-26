/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// Unit tests for UI-02 Season / Episode catalog and map-to-episode resolution.

#include "src/ui/rml/rml_episodes.h"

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
	const auto* s1 = DF3_FindSeason("ef1");
	const auto* s2 = DF3_FindSeason("ef2");
	CHECK(s1 != nullptr);
	CHECK(s2 != nullptr);
	CHECK(DF3_FindSeason("unknown") == nullptr);
	CHECK(s1->episodeCount == 7);  // 6 stitched episodes + unified uss_voyager hub
	CHECK(s2->episodeCount == 12); // 11 stitched episodes + unified uss_enterprise_e hub

	// Season 1 map classification.
	const auto* e = DF3_FindEpisodeForMap("ef1", "borg1");
	CHECK(e && std::strcmp(e->code, "S01E01") == 0 && !e->isHub);
	e = DF3_FindEpisodeForMap("ef1", "maps/voy5.bsp");
	CHECK(e && std::strcmp(e->code, "S01E01") == 0);
	e = DF3_FindEpisodeForMap("ef1", "stasis2");
	CHECK(e && std::strcmp(e->code, "S01E02") == 0);
	e = DF3_FindEpisodeForMap("ef1", "scavboss");
	CHECK(e && std::strcmp(e->code, "S01E03") == 0);
	e = DF3_FindEpisodeForMap("ef1", "borg6");
	CHECK(e && std::strcmp(e->code, "S01E04") == 0);
	e = DF3_FindEpisodeForMap("ef1", "dn6");
	CHECK(e && std::strcmp(e->code, "S01E05") == 0);
	e = DF3_FindEpisodeForMap("ef1", "forgeboss");
	CHECK(e && std::strcmp(e->code, "S01E06") == 0);
	e = DF3_FindEpisodeForMap("ef1", "tour/deck04");
	CHECK(e && std::strcmp(e->code, "HUB") == 0 && e->isHub);
	e = DF3_FindEpisodeForMap("ef1", "_holodeck_proton");
	CHECK(e && std::strcmp(e->code, "HUB") == 0 && e->isHub);

	e = DF3_FindEpisodeForMap("ef1", "uss_voyager");
	CHECK(e && std::strcmp(e->code, "HUB") == 0 && e->isHub);
	e = DF3_FindEpisodeForMap("ef1", "s01e01_borg_prologue");
	CHECK(e && std::strcmp(e->code, "S01E01") == 0 && !e->isHub);

	// Season 2 map classification (including stitched worlds & $spawnspot suffix).
	e = DF3_FindEpisodeForMap("ef2", "m1l1a-borg_sphere$start");
	CHECK(e && std::strcmp(e->code, "S02E01") == 0);
	e = DF3_FindEpisodeForMap("ef2", "s02e01_borg_sphere_b");
	CHECK(e && std::strcmp(e->code, "S02E01B") == 0);
	e = DF3_FindEpisodeForMap("ef2", "uss_enterprise_e$s4_spawn");
	CHECK(e && std::strcmp(e->code, "HUB") == 0 && e->isHub);
	e = DF3_FindEpisodeForMap("ef2", "m2l1-sfa");
	CHECK(e && std::strcmp(e->code, "S02E02") == 0);
	e = DF3_FindEpisodeForMap("ef2", "m6-exterior");
	CHECK(e && std::strcmp(e->code, "S02E06") == 0);
	e = DF3_FindEpisodeForMap("ef2", "m9l1a-klingon_base");
	CHECK(e && std::strcmp(e->code, "S02E09") == 0);
	e = DF3_FindEpisodeForMap("ef2", "level/m11l3b-drull_ruins3_boss.dfw");
	CHECK(e && std::strcmp(e->code, "S02E10") == 0);
	e = DF3_FindEpisodeForMap("ef2", "ent-deck1_bridge");
	CHECK(e && std::strcmp(e->code, "HUB") == 0 && e->isHub);

	if (gFailures)
	{
		std::fprintf(stderr, "episodes_test: %d of %d checks failed\n", gFailures, gChecks);
		return 1;
	}
	std::printf("episodes_test: %d checks passed\n", gChecks);
	return 0;
}
