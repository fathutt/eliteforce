/*
===========================================================================
Copyright (C) 2026 JKX contributors

This file is part of JKX.

JKX is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "jkx_campaign.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

int JKX_TierOf( const char *map )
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
static void JKX_Copy( char *dst, size_t size, const char *src )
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
static const char *JKX_NextWord( const char *p, char *out, size_t size )
{
	size_t n = 0;

	if ( !p ) {
		return NULL;
	}

	while ( *p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' ) {
		p++;
	}

	if ( !*p ) {
		return NULL;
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

int JKX_TierDone( const char *completed, const char *map )
{
	char word[JKX_CAMPAIGN_MAP_LEN];

	if ( !completed || !map || !map[0] ) {
		return 0;
	}

	for ( const char *p = completed; ( p = JKX_NextWord( p, word, sizeof( word ) ) ) != NULL; ) {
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

int JKX_HighestTier( const char *completed )
{
	char	word[JKX_CAMPAIGN_MAP_LEN];
	int		highest = 0;

	if ( !completed ) {
		return 0;
	}

	for ( const char *p = completed; ( p = JKX_NextWord( p, word, sizeof( word ) ) ) != NULL; ) {
		const int tier = JKX_TierOf( word );

		if ( tier > highest ) {
			highest = tier;
		}
	}

	return highest;
}

int JKX_TierFromStory( int story )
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

// A token: a bare word, or a quoted string with the quotes taken off. Comments
// run from // to the end of the line. Deliberately smaller than the engine's
// own parser, because this file does not include the engine - and because the
// campaign file is four lines and a format nobody should have to learn.
static const char *JKX_Token( const char *p, char *out, size_t size )
{
	size_t n = 0;

	if ( !p ) {
		return NULL;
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
		return NULL;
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

int JKX_ParseCampaign( const char *text, jkxCampaign_t *out )
{
	char		token[JKX_CAMPAIGN_TITLE_LEN];
	const char	*p = text;
	int			tiers = 0;

	if ( !out ) {
		return 0;
	}

	memset( out, 0, sizeof( *out ) );

	if ( !text ) {
		return 0;
	}

	while ( ( p = JKX_Token( p, token, sizeof( token ) ) ) != NULL ) {
		if ( !strcmp( token, "tier" ) ) {
			p = JKX_Token( p, token, sizeof( token ) );

			if ( !p ) {
				break;
			}

			const int	tier = atoi( token );
			const int	keep = ( tier > 0 && tier < JKX_CAMPAIGN_TIERS );

			p = JKX_Token( p, token, sizeof( token ) );

			if ( !p || strcmp( token, "{" ) != 0 ) {
				continue;
			}

			if ( keep ) {
				tiers++;
			}

			while ( ( p = JKX_Token( p, token, sizeof( token ) ) ) != NULL ) {
				if ( !strcmp( token, "}" ) ) {
					break;
				}

				if ( !strcmp( token, "next" ) ) {
					char value[JKX_CAMPAIGN_MAP_LEN];

					p = JKX_Token( p, value, sizeof( value ) );

					if ( !p ) {
						break;
					}
					if ( keep ) {
						JKX_Copy( out->next[tier], sizeof( out->next[0] ),
							value );
					}
				} else if ( !strcmp( token, "required" ) ) {
					p = JKX_Token( p, token, sizeof( token ) );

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
			char map[JKX_CAMPAIGN_MAP_LEN];

			p = JKX_Token( p, map, sizeof( map ) );

			if ( !p ) {
				break;
			}

			p = JKX_Token( p, token, sizeof( token ) );

			if ( !p || strcmp( token, "{" ) != 0 ) {
				continue;
			}

			while ( ( p = JKX_Token( p, token, sizeof( token ) ) ) != NULL ) {
				if ( !strcmp( token, "}" ) ) {
					break;
				}

				if ( !strcmp( token, "title" ) ) {
					char title[JKX_CAMPAIGN_TITLE_LEN];

					p = JKX_Token( p, title, sizeof( title ) );

					if ( !p ) {
						break;
					}

					if ( out->nameCount < JKX_CAMPAIGN_MAX_NAMES ) {
						jkxCampaignName_t *entry = &out->names[out->nameCount++];

						JKX_Copy( entry->map, sizeof( entry->map ), map );
						JKX_Copy( entry->title, sizeof( entry->title ), title );
					}
				}
			}

			if ( !p ) {
				break;
			}
		}
	}

	return tiers;
}

const char *JKX_CampaignName( const jkxCampaign_t *campaign, const char *map )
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
