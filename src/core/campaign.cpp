/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "campaign.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

int DF3_TierOf( const char *map )
{
	if ( !map ) {
		return 0;
	}

	if ( map[0] == 't' && map[1] >= '1' && map[1] <= '3' && map[2] == '_' &&
			map[3] != '\0' ) {
		return map[1] - '0';
	}

	return 0;
}

// A bounded copy that always terminates.
//
// Not strncpy, which does not when the source fills the buffer, and not
// Q_strncpyz, which lives in the engine this file deliberately does not
// include. Four lines is cheaper than either compromise.
static void DF3_Copy( char *dst, size_t size, const char *src )
{
	size_t n = 0;

	if ( !dst || !size ) {
		return;
	}

	if ( src ) {
		while ( src[n] && n + 1 < size ) {
			dst[n] = src[n];
			n++;
		}
	}

	dst[n] = '\0';
}

// One word of a space separated list, into a buffer. Returns where the next one
// starts, or NULL at the end. Written once because both walkers below need it
// and a second copy is a second place for the trailing-space case to be wrong.
static const char *DF3_NextWord( const char *p, char *out, size_t size )
{
	size_t n = 0;

	if ( !p ) {
		return nullptr;
	}

	while ( *p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' ) {
		p++;
	}

	if ( !*p ) {
		return nullptr;
	}

	while ( *p && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r' ) {
		if ( n + 1 < size ) {
			out[n++] = *p;
		}
		p++;
	}

	out[n] = '\0';

	return p;
}

int DF3_TierDone( const char *completed, const char *map )
{
	char word[DF3_CAMPAIGN_MAP_LEN];

	if ( !completed || !map || !map[0] ) {
		return 0;
	}

	for ( const char *p = completed; ( p = DF3_NextWord( p, word, sizeof( word ) ) ) != nullptr; ) {
		size_t i = 0;

		// Case insensitive, because a map name reaches this from three places -
		// the cvar, the maps directory and a campaign file - and only one of
		// them is written by us.
		for ( i = 0; word[i] && map[i]; i++ ) {
			if ( tolower( (unsigned char)word[i] ) != tolower( (unsigned char)map[i] ) ) {
				break;
			}
		}

		if ( !word[i] && !map[i] ) {
			return 1;
		}
	}

	return 0;
}

int DF3_HighestTier( const char *completed )
{
	char	word[DF3_CAMPAIGN_MAP_LEN];
	int		highest = 0;

	if ( !completed ) {
		return 0;
	}

	for ( const char *p = completed; ( p = DF3_NextWord( p, word, sizeof( word ) ) ) != nullptr; ) {
		const int tier = DF3_TierOf( word );

		if ( tier > highest ) {
			highest = tier;
		}
	}

	return highest;
}

int DF3_TierFromStory( int story )
{
	if ( story >= 1 && story <= 4 ) {
		return 1;
	}
	if ( story >= 7 && story <= 9 ) {
		return 2;
	}
	if ( story >= 12 && story <= 14 ) {
		return 3;
	}

	return 0;
}

int DF3_CampaignTierOf( const df3Campaign_t *campaign, const char *map )
{
	if ( !map || !map[0] ) {
		return 0;
	}
	if ( campaign && campaign->nameCount > 0 ) {
		for ( int i = 0; i < campaign->nameCount; i++ ) {
			size_t j = 0;
			for ( j = 0; campaign->names[i].map[j] && map[j]; j++ ) {
				if ( tolower( (unsigned char)campaign->names[i].map[j] ) !=
						tolower( (unsigned char)map[j] ) ) {
					break;
				}
			}
			if ( !campaign->names[i].map[j] && !map[j] && campaign->names[i].tier > 0 ) {
				return campaign->names[i].tier;
			}
		}
	}
	return DF3_TierOf( map );
}

int DF3_CampaignTierFromStory( const df3Campaign_t *campaign, int story )
{
	if ( campaign && campaign->tierCount > 0 ) {
		int hasRanges = 0;
		for ( int t = 1; t < DF3_CAMPAIGN_TIERS; t++ ) {
			if ( campaign->storyMin[t] > 0 && campaign->storyMax[t] >= campaign->storyMin[t] ) {
				hasRanges = 1;
				if ( story >= campaign->storyMin[t] && story <= campaign->storyMax[t] ) {
					return t;
				}
			}
		}
		if ( hasRanges ) {
			return 0;
		}
	}
	return DF3_TierFromStory( story );
}

int DF3_CampaignHighestTier( const df3Campaign_t *campaign, const char *completed )
{
	char	word[DF3_CAMPAIGN_MAP_LEN];
	int		highest = 0;

	if ( !completed ) {
		return 0;
	}

	for ( const char *p = completed; ( p = DF3_NextWord( p, word, sizeof( word ) ) ) != nullptr; ) {
		const int tier = DF3_CampaignTierOf( campaign, word );
		if ( tier > highest ) {
			highest = tier;
		}
	}

	return highest;
}

// A token: a bare word, or a quoted string with the quotes taken off. Comments
// run from // to the end of the line. Deliberately smaller than the engine's
// own parser, because this file does not include the engine - and because the
// campaign file is four lines and a format nobody should have to learn.
static const char *DF3_Token( const char *p, char *out, size_t size )
{
	size_t n = 0;

	if ( !p ) {
		return nullptr;
	}

	for ( ;; ) {
		while ( *p && (unsigned char)*p <= ' ' ) {
			p++;
		}

		if ( p[0] == '/' && p[1] == '/' ) {
			while ( *p && *p != '\n' ) {
				p++;
			}
			continue;
		}

		break;
	}

	if ( !*p ) {
		return nullptr;
	}

	if ( *p == '"' ) {
		p++;
		while ( *p && *p != '"' ) {
			if ( n + 1 < size ) {
				out[n++] = *p;
			}
			p++;
		}
		if ( *p == '"' ) {
			p++;
		}
	} else {
		while ( *p && (unsigned char)*p > ' ' ) {
			if ( n + 1 < size ) {
				out[n++] = *p;
			}
			p++;
		}
	}

	out[n] = '\0';

	return p;
}

int DF3_ParseCampaign( const char *text, df3Campaign_t *out )
{
	char		token[DF3_CAMPAIGN_TITLE_LEN];
	const char	*p = text;
	int			tiers = 0;

	if ( !out ) {
		return 0;
	}

	memset( out, 0, sizeof( *out ) );

	if ( !text ) {
		return 0;
	}

	while ( ( p = DF3_Token( p, token, sizeof( token ) ) ) != nullptr ) {
		if ( !strcmp( token, "tier" ) ) {
			p = DF3_Token( p, token, sizeof( token ) );

			if ( !p ) {
				break;
			}

			const int	tier = atoi( token );
			const int	keep = ( tier > 0 && tier < DF3_CAMPAIGN_TIERS );

			p = DF3_Token( p, token, sizeof( token ) );

			if ( !p || strcmp( token, "{" ) != 0 ) {
				continue;
			}

			if ( keep ) {
				tiers++;
			}

			while ( ( p = DF3_Token( p, token, sizeof( token ) ) ) != nullptr ) {
				if ( !strcmp( token, "}" ) ) {
					break;
				}

				if ( !strcmp( token, "next" ) ) {
					char value[DF3_CAMPAIGN_MAP_LEN];

					p = DF3_Token( p, value, sizeof( value ) );

					if ( !p ) {
						break;
					}
					if ( keep ) {
						DF3_Copy( out->next[tier], sizeof( out->next[0] ),
							value );
					}
				} else if ( !strcmp( token, "required" ) ) {
					p = DF3_Token( p, token, sizeof( token ) );

					if ( !p ) {
						break;
					}
					if ( keep ) {
						out->required[tier] = atoi( token );
					}
				}
			}

			if ( !p ) {
				break;
			}

			continue;
		}

		if ( !strcmp( token, "mission" ) ) {
			char map[DF3_CAMPAIGN_MAP_LEN];

			p = DF3_Token( p, map, sizeof( map ) );

			if ( !p ) {
				break;
			}

			p = DF3_Token( p, token, sizeof( token ) );

			if ( !p || strcmp( token, "{" ) != 0 ) {
				continue;
			}

			while ( ( p = DF3_Token( p, token, sizeof( token ) ) ) != nullptr ) {
				if ( !strcmp( token, "}" ) ) {
					break;
				}

				if ( !strcmp( token, "title" ) ) {
					char title[DF3_CAMPAIGN_TITLE_LEN];

					p = DF3_Token( p, title, sizeof( title ) );

					if ( !p ) {
						break;
					}

					if ( out->nameCount < DF3_CAMPAIGN_MAX_NAMES ) {
						df3CampaignName_t *entry = &out->names[out->nameCount++];

						DF3_Copy( entry->map, sizeof( entry->map ), map );
						DF3_Copy( entry->title, sizeof( entry->title ), title );
					}
				}
			}

			if ( !p ) {
				break;
			}
		}
	}

	out->tierCount = tiers;
	return tiers;
}

const char *DF3_CampaignName( const df3Campaign_t *campaign, const char *map )
{
	if ( !map ) {
		return "";
	}

	if ( campaign ) {
		for ( int i = 0; i < campaign->nameCount; i++ ) {
			size_t j = 0;

			for ( j = 0; campaign->names[i].map[j] && map[j]; j++ ) {
				if ( tolower( (unsigned char)campaign->names[i].map[j] ) !=
						tolower( (unsigned char)map[j] ) ) {
					break;
				}
			}

			if ( !campaign->names[i].map[j] && !map[j] ) {
				return campaign->names[i].title;
			}
		}
	}

	return map;
}

static int DF3_StrIeq( const char *a, const char *b )
{
	if ( !a || !b ) {
		return 0;
	}
	size_t i = 0;
	for ( ; a[i] && b[i]; i++ ) {
		if ( tolower( (unsigned char)a[i] ) != tolower( (unsigned char)b[i] ) ) {
			return 0;
		}
	}
	return ( a[i] == '\0' && b[i] == '\0' ) ? 1 : 0;
}

int DF3_CampaignIsLinear( const df3Campaign_t *campaign )
{
	return ( campaign && campaign->linear && campaign->stepCount > 0 ) ? 1 : 0;
}

// Locate the current step index in a linear campaign. When a hub/return map
// appears more than once (e.g. Academy returns across acts), pick the latest
// occurrence whose preceding non-optional step has already been recorded in
// `completed`; otherwise fall back to the first occurrence.
static int DF3_FindCurrentStep( const df3Campaign_t *campaign, const char *currentMap, const char *completed )
{
	if ( !campaign || !currentMap || !currentMap[0] || campaign->stepCount <= 0 ) {
		return -1;
	}

	int firstMatch = -1;
	int bestMatch = -1;

	for ( int i = 0; i < campaign->stepCount; i++ ) {
		if ( !DF3_StrIeq( campaign->steps[i].map, currentMap ) ) {
			continue;
		}
		if ( firstMatch < 0 ) {
			firstMatch = i;
		}
		if ( i == 0 ) {
			bestMatch = i;
			continue;
		}
		// Walk back to the nearest non-optional predecessor and check whether it
		// (or any step after the previous occurrence of currentMap) is completed.
		int prevSame = -1;
		for ( int j = i - 1; j >= 0; j-- ) {
			if ( DF3_StrIeq( campaign->steps[j].map, currentMap ) ) {
				prevSame = j;
				break;
			}
		}
		int unlocked = 0;
		for ( int j = i - 1; j > prevSame; j-- ) {
			if ( DF3_TierDone( completed, campaign->steps[j].map ) ) {
				unlocked = 1;
				break;
			}
		}
		if ( unlocked ) {
			bestMatch = i;
		}
	}

	return ( bestMatch >= 0 ) ? bestMatch : firstMatch;
}

int DF3_CampaignActOf( const df3Campaign_t *campaign, const char *map, const char *completed )
{
	const int idx = DF3_FindCurrentStep( campaign, map, completed );
	if ( idx < 0 ) {
		return 0;
	}
	return campaign->steps[idx].act;
}

const df3CampaignStep_t *DF3_CampaignNextStep( const df3Campaign_t *campaign, const char *currentMap,
	const char *completed, int (*mapExists)( const char *map ) )
{
	if ( !DF3_CampaignIsLinear( campaign ) ) {
		return nullptr;
	}

	const int curIdx = DF3_FindCurrentStep( campaign, currentMap, completed );
	if ( curIdx < 0 ) {
		return nullptr;
	}

	for ( int nextIdx = curIdx + 1; nextIdx < campaign->stepCount; nextIdx++ ) {
		const df3CampaignStep_t *step = &campaign->steps[nextIdx];
		if ( !step->map[0] ) {
			continue;
		}
		if ( step->optional && mapExists && !mapExists( step->map ) ) {
			continue;
		}
		return step;
	}

	return nullptr;
}

const char *DF3_CampaignNextMap( const df3Campaign_t *campaign, const char *currentMap,
	const char *completed, int (*mapExists)( const char *map ) )
{
	const df3CampaignStep_t *step = DF3_CampaignNextStep( campaign, currentMap, completed, mapExists );
	return step ? step->map : nullptr;
}
