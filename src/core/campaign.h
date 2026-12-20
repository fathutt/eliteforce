/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#pragma once

// Where the player is in Jedi Academy's campaign, as arithmetic on strings.

#include <stddef.h>

#define DF3_CAMPAIGN_TIERS			4	// 0 is unused; the campaign has 1..3
#define DF3_CAMPAIGN_MAX_NAMES		64
#define DF3_CAMPAIGN_MAX_STEPS		64
#define DF3_CAMPAIGN_MAP_LEN		64
#define DF3_CAMPAIGN_TITLE_LEN		64

typedef struct {
	char	map[DF3_CAMPAIGN_MAP_LEN];
	char	title[DF3_CAMPAIGN_TITLE_LEN];
	int		tier;
} df3CampaignName_t;

typedef struct {
	char	map[DF3_CAMPAIGN_MAP_LEN];
	char	spawn[DF3_CAMPAIGN_MAP_LEN];	// optional spawntarget for maptransition
	int		act;		// 1..3
	int		optional;	// 1 if authored later (skip when absent on disk)
} df3CampaignStep_t;

typedef struct {
	// Which story map follows each tier, and how many of the tier's missions
	// open the way to it. An empty name or a count of nought means the file did
	// not say, and the screen treats that as "there is no way onward yet"
	// rather than as "always" - a hub that offered the next story map before a
	// mission was played would let somebody walk past a whole tier.
	char	next[DF3_CAMPAIGN_TIERS][DF3_CAMPAIGN_MAP_LEN];
	int		required[DF3_CAMPAIGN_TIERS];
	int		storyMin[DF3_CAMPAIGN_TIERS];
	int		storyMax[DF3_CAMPAIGN_TIERS];
	int		tierCount;

	int					nameCount;
	df3CampaignName_t	names[DF3_CAMPAIGN_MAX_NAMES];

	// Linear 3-act progression (AMG-11): disables tier mission-select hub and
	// briefing popups, sequencing maps directly through `steps`.
	int					linear;
	int					stepCount;
	df3CampaignStep_t	steps[DF3_CAMPAIGN_MAX_STEPS];
} df3Campaign_t;

// The tier a map belongs to, or nought for a map that is not a tier mission.
//
// THE GAME'S OWN TEST, spelled the same way. g_target.cpp records a finished
// level in tiers_complete only when the name looks like t<N>_something with N
// between one and three, so this is not a convention the hub invented - it is
// the campaign's definition, and asking it of the maps directory asks the same
// question of the same install.
int		DF3_TierOf( const char *map );

// Whether a map is named in a tiers_complete list.
//
// Word by word rather than a substring search. "t1_sour" is a substring of
// nothing in the retail campaign and would be of the first mission anybody adds
// called "t1_sourcell", and a hub that marked an unplayed mission finished is a
// hub that hides it.
int		DF3_TierDone( const char *completed, const char *map );

// The highest tier named in a tiers_complete list, or nought for none.
int		DF3_HighestTier( const char *completed );

// The tier a story number is inside, or nought when it is between tiers.
//
// The ranges have gaps - 1 to 4, 7 to 9, 12 to 14 - and the gaps are the story
// missions. A number in one of them is "you are not in a tier right now", which
// is a real state and not an error.
int		DF3_TierFromStory( int story );

// Campaign-data-driven tier lookup (FMT-14): consults campaign.dfscript data first,
// falling back to DF3_TierOf / DF3_TierFromStory when no campaign data was loaded.
int		DF3_CampaignTierOf( const df3Campaign_t *campaign, const char *map );
int		DF3_CampaignTierFromStory( const df3Campaign_t *campaign, int story );
int		DF3_CampaignHighestTier( const df3Campaign_t *campaign, const char *completed );

// The campaign file, parsed. Returns the number of tier blocks understood.
//
//     tier 1 { next hoth2  required 4 }
//     mission t1_sour { title "Corellia" }
//
// A block with a tier number outside the campaign is skipped and the rest of
// the file is still read: one bad line should not cost the whole campaign.
int		DF3_ParseCampaign( const char *text, df3Campaign_t *out );

// A map's readable name, or the map's own name when the file did not give it
// one. The second is not a failure - a mission nobody described is still a
// mission, and the map name is a worse label than a title and a better one than
// an empty row.
const char	*DF3_CampaignName( const df3Campaign_t *campaign, const char *map );

// Linear 3-act campaign progression (AMG-11).
// `mapExists` is optional; when provided, steps marked `optional` are skipped
// if `mapExists(step.map)` returns 0 (e.g. maps scheduled for later art waves).
int			DF3_CampaignIsLinear( const df3Campaign_t *campaign );
int			DF3_CampaignActOf( const df3Campaign_t *campaign, const char *map, const char *completed );
const df3CampaignStep_t	*DF3_CampaignNextStep( const df3Campaign_t *campaign, const char *currentMap,
				const char *completed, int (*mapExists)( const char *map ) );
const char	*DF3_CampaignNextMap( const df3Campaign_t *campaign, const char *currentMap,
				const char *completed, int (*mapExists)( const char *map ) );
