/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Where the player is in the campaign, decided from two strings.
//
// The tier hub is built out of tier_storyinfo, tiers_complete and the maps on
// the disk. Every question it asks of those is a decision about strings, and
// every one of them has a way of being wrong that no screenshot shows:
//
//   - a substring match marks t1_sour finished because t1_sourcell is;
//   - the last word of a list is dropped for want of a trailing space;
//   - a tier is read out of the wrong character, so t12_foo is tier one;
//   - a campaign file with one bad block takes the rest of the file with it.
//
// A hub that gets any of those wrong looks like a working hub. That is why
// these live in a file with no engine in it and are asked directly.

#include "../src/core/campaign.h"

#include <cstdio>
#include <cstring>

namespace
{

int g_checks = 0;
int g_failures = 0;

void check( bool ok, const char *what )
{
	g_checks++;

	if ( !ok ) {
		g_failures++;
		printf( "FAIL: %s\n", what );
	}
}

void testTierOf()
{
	check( DF3_TierOf( "t1_sour" ) == 1, "t1_sour is tier one" );
	check( DF3_TierOf( "t2_rancor" ) == 2, "t2_rancor is tier two" );
	check( DF3_TierOf( "t3_byss" ) == 3, "t3_byss is tier three" );

	// The story maps, which are not tier missions and must not be listed as
	// any tier's.
	check( DF3_TierOf( "yavin1" ) == 0, "yavin1 is not a tier mission" );
	check( DF3_TierOf( "hoth2" ) == 0, "hoth2 is not a tier mission" );

	// The shapes that look like one and are not. The game's own test is exactly
	// three characters and this has to agree with it or the hub and the save
	// disagree about which maps count.
	check( DF3_TierOf( "t4_nope" ) == 0, "there is no tier four" );
	check( DF3_TierOf( "t0_nope" ) == 0, "there is no tier nought" );
	check( DF3_TierOf( "t12_foo" ) == 0, "t12_foo is not tier one" );
	check( DF3_TierOf( "t1sour" ) == 0, "the underscore is required" );
	check( DF3_TierOf( "t1_" ) == 0, "a tier prefix with no map is not a map" );
	check( DF3_TierOf( "" ) == 0, "an empty name is not a mission" );
	check( DF3_TierOf( NULL ) == 0, "no name is not a mission" );
}

void testDone()
{
	const char *list = "t1_sour t1_rail t2_rancor";

	check( DF3_TierDone( list, "t1_sour" ), "the first word counts" );
	check( DF3_TierDone( list, "t1_rail" ), "a middle word counts" );
	check( DF3_TierDone( list, "t2_rancor" ), "the last word counts" );

	// THE SUBSTRING TRAP, which is the whole reason this is a word walk. A hub
	// that used strstr would mark an unplayed mission finished and hide it.
	check( !DF3_TierDone( "t1_sourcell", "t1_sour" ),
		"a longer name does not finish a shorter one" );
	check( !DF3_TierDone( "t1_sour", "t1_sourcell" ),
		"a shorter name does not finish a longer one" );

	// The shapes a cvar really comes in.
	check( DF3_TierDone( "  t1_sour  ", "t1_sour" ), "spaces around a word" );
	check( DF3_TierDone( "t1_a t1_b ", "t1_b" ), "a trailing space" );
	check( DF3_TierDone( "T1_SOUR", "t1_sour" ), "case does not matter" );
	check( !DF3_TierDone( "", "t1_sour" ), "an empty list finishes nothing" );
	check( !DF3_TierDone( NULL, "t1_sour" ), "no list finishes nothing" );
	check( !DF3_TierDone( "t1_sour", "" ), "nothing is not finished" );
}

void testHighest()
{
	check( DF3_HighestTier( "" ) == 0, "nothing finished is no tier" );
	check( DF3_HighestTier( "t1_sour" ) == 1, "one tier one mission" );
	check( DF3_HighestTier( "t1_sour t3_byss t2_rancor" ) == 3,
		"the highest, not the last" );
	check( DF3_HighestTier( "yavin1 hoth2" ) == 0,
		"story maps do not raise the tier" );
}

void testStory()
{
	check( DF3_TierFromStory( 1 ) == 1, "one is tier one" );
	check( DF3_TierFromStory( 4 ) == 1, "four is tier one" );
	check( DF3_TierFromStory( 8 ) == 2, "eight is tier two" );
	check( DF3_TierFromStory( 13 ) == 3, "thirteen is tier three" );

	// THE GAPS ARE A STATE. Five and six are the story missions between the
	// first tier and the second; a hub asked then is being asked while the
	// player is not in a tier at all.
	check( DF3_TierFromStory( 0 ) == 0, "nought is between tiers" );
	check( DF3_TierFromStory( 5 ) == 0, "five is between tiers" );
	check( DF3_TierFromStory( 6 ) == 0, "six is between tiers" );
	check( DF3_TierFromStory( 10 ) == 0, "ten is between tiers" );
	check( DF3_TierFromStory( 99 ) == 0, "past the end is between tiers" );
	check( DF3_TierFromStory( -1 ) == 0, "before the start is between tiers" );
}

void testCampaignFile()
{
	df3Campaign_t campaign;

	const char *text =
		"// the campaign, as three facts\n"
		"tier 1 { next hoth2  required 4 }\n"
		"tier 2 {\n"
		"    next     vjun1\n"
		"    required 5\n"
		"}\n"
		"mission t1_sour { title \"Corellia\" }\n"
		"mission t1_rail { title \"Bespin\" }\n";

	const int tiers = DF3_ParseCampaign( text, &campaign );

	check( tiers == 2, "two tier blocks" );
	check( !strcmp( campaign.next[1], "hoth2" ), "tier one leads to hoth2" );
	check( campaign.required[1] == 4, "tier one needs four" );
	check( !strcmp( campaign.next[2], "vjun1" ), "tier two leads to vjun1" );
	check( campaign.required[2] == 5, "tier two needs five" );
	check( campaign.nameCount == 2, "two mission names" );

	check( !strcmp( DF3_CampaignName( &campaign, "t1_sour" ), "Corellia" ),
		"a described mission gets its name" );
	check( !strcmp( DF3_CampaignName( &campaign, "T1_RAIL" ), "Bespin" ),
		"and case does not matter here either" );

	// THE UNDESCRIBED MISSION IS STILL A MISSION. A mod that adds one and says
	// nothing about it has to appear on the screen, under the only name there
	// is.
	check( !strcmp( DF3_CampaignName( &campaign, "t1_new" ), "t1_new" ),
		"an undescribed mission falls back to its map name" );
	check( !strcmp( DF3_CampaignName( NULL, "t1_new" ), "t1_new" ),
		"and so does one with no file at all" );

	// ONE BAD BLOCK IS ONE BAD BLOCK. A tier number outside the campaign is
	// skipped and everything after it is still read - the alternative is a
	// typo in the first line costing the whole file.
	const char *broken =
		"tier 9 { next nowhere required 1 }\n"
		"tier 1 { next hoth2   required 4 }\n";

	check( DF3_ParseCampaign( broken, &campaign ) == 1,
		"the impossible tier is skipped" );
	check( !strcmp( campaign.next[1], "hoth2" ),
		"and the one after it is still read" );

	// And the ways a file can simply stop. None of these may read past the end;
	// under asan that is the whole check.
	const char *truncated[] = {
		"tier",
		"tier 1",
		"tier 1 {",
		"tier 1 { next",
		"tier 1 { next hoth2",
		"tier 1 { required",
		"mission",
		"mission t1_sour",
		"mission t1_sour {",
		"mission t1_sour { title",
		"mission t1_sour { title \"unterminated",
		"//",
		"",
	};

	for ( size_t i = 0; i < sizeof( truncated ) / sizeof( truncated[0] ); i++ ) {
		DF3_ParseCampaign( truncated[i], &campaign );
	}

	check( true, "a file that stops anywhere is read to the end and no further" );

	check( DF3_ParseCampaign( NULL, &campaign ) == 0, "no file, no tiers" );
	check( campaign.nameCount == 0, "and nothing left over from the last one" );
}

void testNameOverflow()
{
	df3Campaign_t	campaign;
	char			text[64 * 1024];
	int				at = 0;

	// More names than there is room for. The cap is a cap and not a crash: the
	// entries past it are dropped and the ones before it are still right.
	for ( int i = 0; i < DF3_CAMPAIGN_MAX_NAMES * 2; i++ ) {
		at += snprintf( text + at, sizeof( text ) - at,
			"mission t1_m%i { title \"name %i\" }\n", i, i );
	}

	DF3_ParseCampaign( text, &campaign );

	check( campaign.nameCount == DF3_CAMPAIGN_MAX_NAMES,
		"the name table fills and stops" );
	check( !strcmp( DF3_CampaignName( &campaign, "t1_m0" ), "name 0" ),
		"the first name survived the overflow" );
}

static int noOptionalMaps( const char *map )
{
	return ( strstr( map, "opt_" ) == NULL ) ? 1 : 0;
}

static int allMapsPresent( const char * )
{
	return 1;
}

void testLinearCampaign()
{
	df3Campaign_t c;
	memset( &c, 0, sizeof( c ) );

	check( !DF3_CampaignIsLinear( &c ), "empty campaign is not linear" );

	c.linear = 1;
	const struct { const char *map; int act; int opt; } seq[] = {
		{ "start_a", 1, 0 },
		{ "hub_x",   1, 0 },
		{ "m1_a",    1, 0 },
		{ "hub_x",   1, 0 },
		{ "opt_f1",  1, 1 },
		{ "m1_b",    1, 0 },
		{ "hub_y",   2, 0 },
		{ "m2_a",    2, 0 },
		{ "hub_y",   2, 0 },
		{ "final_z", 3, 0 },
	};
	c.stepCount = (int)( sizeof( seq ) / sizeof( seq[0] ) );
	for ( int i = 0; i < c.stepCount; i++ ) {
		snprintf( c.steps[i].map, sizeof( c.steps[i].map ), "%s", seq[i].map );
		c.steps[i].act = seq[i].act;
		c.steps[i].optional = seq[i].opt;
	}

	check( DF3_CampaignIsLinear( &c ) == 1, "linear campaign active" );

	const char *n1 = DF3_CampaignNextMap( &c, "start_a", "", noOptionalMaps );
	check( n1 && !strcmp( n1, "hub_x" ), "first step advances to hub_x" );

	const char *n2 = DF3_CampaignNextMap( &c, "hub_x", "start_a", noOptionalMaps );
	check( n2 && !strcmp( n2, "m1_a" ), "first hub_x visit advances to m1_a" );

	const char *n3 = DF3_CampaignNextMap( &c, "hub_x", "start_a hub_x m1_a", noOptionalMaps );
	check( n3 && !strcmp( n3, "m1_b" ), "second hub_x visit skips missing optional opt_f1 -> m1_b" );

	const char *n3opt = DF3_CampaignNextMap( &c, "hub_x", "start_a hub_x m1_a", allMapsPresent );
	check( n3opt && !strcmp( n3opt, "opt_f1" ), "second hub_x visit enters opt_f1 when present" );

	const char *n4 = DF3_CampaignNextMap( &c, "hub_y", "start_a hub_x m1_a m1_b", noOptionalMaps );
	check( n4 && !strcmp( n4, "m2_a" ), "first hub_y visit advances to m2_a" );

	const char *n5 = DF3_CampaignNextMap( &c, "hub_y", "start_a hub_x m1_a m1_b hub_y m2_a", noOptionalMaps );
	check( n5 && !strcmp( n5, "final_z" ), "second hub_y visit advances to final_z" );

	check( DF3_CampaignActOf( &c, "final_z", "m2_a" ) == 3, "final_z is in act 3" );
	check( DF3_CampaignNextMap( &c, "final_z", "hub_y m2_a", noOptionalMaps ) == NULL,
		"end of campaign returns NULL" );
}

}	// namespace


int main( void )
{
	testTierOf();
	testDone();
	testHighest();
	testStory();
	testCampaignFile();
	testNameOverflow();
	testLinearCampaign();

	printf( "campaign: %i check(s), %i failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
