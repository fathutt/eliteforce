/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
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

#include "../code/qcommon/jkx_campaign.h"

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
	check( JKX_TierOf( "t1_sour" ) == 1, "t1_sour is tier one" );
	check( JKX_TierOf( "t2_rancor" ) == 2, "t2_rancor is tier two" );
	check( JKX_TierOf( "t3_byss" ) == 3, "t3_byss is tier three" );

	// The story maps, which are not tier missions and must not be listed as
	// any tier's.
	check( JKX_TierOf( "yavin1" ) == 0, "yavin1 is not a tier mission" );
	check( JKX_TierOf( "hoth2" ) == 0, "hoth2 is not a tier mission" );

	// The shapes that look like one and are not. The game's own test is exactly
	// three characters and this has to agree with it or the hub and the save
	// disagree about which maps count.
	check( JKX_TierOf( "t4_nope" ) == 0, "there is no tier four" );
	check( JKX_TierOf( "t0_nope" ) == 0, "there is no tier nought" );
	check( JKX_TierOf( "t12_foo" ) == 0, "t12_foo is not tier one" );
	check( JKX_TierOf( "t1sour" ) == 0, "the underscore is required" );
	check( JKX_TierOf( "t1_" ) == 0, "a tier prefix with no map is not a map" );
	check( JKX_TierOf( "" ) == 0, "an empty name is not a mission" );
	check( JKX_TierOf( NULL ) == 0, "no name is not a mission" );
}

void testDone()
{
	const char *list = "t1_sour t1_rail t2_rancor";

	check( JKX_TierDone( list, "t1_sour" ), "the first word counts" );
	check( JKX_TierDone( list, "t1_rail" ), "a middle word counts" );
	check( JKX_TierDone( list, "t2_rancor" ), "the last word counts" );

	// THE SUBSTRING TRAP, which is the whole reason this is a word walk. A hub
	// that used strstr would mark an unplayed mission finished and hide it.
	check( !JKX_TierDone( "t1_sourcell", "t1_sour" ),
		"a longer name does not finish a shorter one" );
	check( !JKX_TierDone( "t1_sour", "t1_sourcell" ),
		"a shorter name does not finish a longer one" );

	// The shapes a cvar really comes in.
	check( JKX_TierDone( "  t1_sour  ", "t1_sour" ), "spaces around a word" );
	check( JKX_TierDone( "t1_a t1_b ", "t1_b" ), "a trailing space" );
	check( JKX_TierDone( "T1_SOUR", "t1_sour" ), "case does not matter" );
	check( !JKX_TierDone( "", "t1_sour" ), "an empty list finishes nothing" );
	check( !JKX_TierDone( NULL, "t1_sour" ), "no list finishes nothing" );
	check( !JKX_TierDone( "t1_sour", "" ), "nothing is not finished" );
}

void testHighest()
{
	check( JKX_HighestTier( "" ) == 0, "nothing finished is no tier" );
	check( JKX_HighestTier( "t1_sour" ) == 1, "one tier one mission" );
	check( JKX_HighestTier( "t1_sour t3_byss t2_rancor" ) == 3,
		"the highest, not the last" );
	check( JKX_HighestTier( "yavin1 hoth2" ) == 0,
		"story maps do not raise the tier" );
}

void testStory()
{
	check( JKX_TierFromStory( 1 ) == 1, "one is tier one" );
	check( JKX_TierFromStory( 4 ) == 1, "four is tier one" );
	check( JKX_TierFromStory( 8 ) == 2, "eight is tier two" );
	check( JKX_TierFromStory( 13 ) == 3, "thirteen is tier three" );

	// THE GAPS ARE A STATE. Five and six are the story missions between the
	// first tier and the second; a hub asked then is being asked while the
	// player is not in a tier at all.
	check( JKX_TierFromStory( 0 ) == 0, "nought is between tiers" );
	check( JKX_TierFromStory( 5 ) == 0, "five is between tiers" );
	check( JKX_TierFromStory( 6 ) == 0, "six is between tiers" );
	check( JKX_TierFromStory( 10 ) == 0, "ten is between tiers" );
	check( JKX_TierFromStory( 99 ) == 0, "past the end is between tiers" );
	check( JKX_TierFromStory( -1 ) == 0, "before the start is between tiers" );
}

void testCampaignFile()
{
	jkxCampaign_t campaign;

	const char *text =
		"// the campaign, as three facts\n"
		"tier 1 { next hoth2  required 4 }\n"
		"tier 2 {\n"
		"    next     vjun1\n"
		"    required 5\n"
		"}\n"
		"mission t1_sour { title \"Corellia\" }\n"
		"mission t1_rail { title \"Bespin\" }\n";

	const int tiers = JKX_ParseCampaign( text, &campaign );

	check( tiers == 2, "two tier blocks" );
	check( !strcmp( campaign.next[1], "hoth2" ), "tier one leads to hoth2" );
	check( campaign.required[1] == 4, "tier one needs four" );
	check( !strcmp( campaign.next[2], "vjun1" ), "tier two leads to vjun1" );
	check( campaign.required[2] == 5, "tier two needs five" );
	check( campaign.nameCount == 2, "two mission names" );

	check( !strcmp( JKX_CampaignName( &campaign, "t1_sour" ), "Corellia" ),
		"a described mission gets its name" );
	check( !strcmp( JKX_CampaignName( &campaign, "T1_RAIL" ), "Bespin" ),
		"and case does not matter here either" );

	// THE UNDESCRIBED MISSION IS STILL A MISSION. A mod that adds one and says
	// nothing about it has to appear on the screen, under the only name there
	// is.
	check( !strcmp( JKX_CampaignName( &campaign, "t1_new" ), "t1_new" ),
		"an undescribed mission falls back to its map name" );
	check( !strcmp( JKX_CampaignName( NULL, "t1_new" ), "t1_new" ),
		"and so does one with no file at all" );

	// ONE BAD BLOCK IS ONE BAD BLOCK. A tier number outside the campaign is
	// skipped and everything after it is still read - the alternative is a
	// typo in the first line costing the whole file.
	const char *broken =
		"tier 9 { next nowhere required 1 }\n"
		"tier 1 { next hoth2   required 4 }\n";

	check( JKX_ParseCampaign( broken, &campaign ) == 1,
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
		JKX_ParseCampaign( truncated[i], &campaign );
	}

	check( true, "a file that stops anywhere is read to the end and no further" );

	check( JKX_ParseCampaign( NULL, &campaign ) == 0, "no file, no tiers" );
	check( campaign.nameCount == 0, "and nothing left over from the last one" );
}

void testNameOverflow()
{
	jkxCampaign_t	campaign;
	char			text[64 * 1024];
	int				at = 0;

	// More names than there is room for. The cap is a cap and not a crash: the
	// entries past it are dropped and the ones before it are still right.
	for ( int i = 0; i < JKX_CAMPAIGN_MAX_NAMES * 2; i++ ) {
		at += snprintf( text + at, sizeof( text ) - at,
			"mission t1_m%i { title \"name %i\" }\n", i, i );
	}

	JKX_ParseCampaign( text, &campaign );

	check( campaign.nameCount == JKX_CAMPAIGN_MAX_NAMES,
		"the name table fills and stops" );
	check( !strcmp( JKX_CampaignName( &campaign, "t1_m0" ), "name 0" ),
		"the first name survived the overflow" );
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

	printf( "campaign: %i check(s), %i failure(s)\n", g_checks, g_failures );
	return g_failures ? 1 : 0;
}
