/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

#include <cctype>
#include <cstddef>
#include <cstring>

#include "core/campaign.h"
#include "core/game_desc.h"

// UI-55 / ARC-99: Act-end Force point awards driven by game.dfscript (maps.*.force_points
// / force_act and game.tier_force_points), with deduplication by act ID.

struct df3ForceActAward_t
{
	const char *actId;
	int         points;
};

static inline bool DF3_StrEqNoCase( const char *a, const char *b )
{
	if ( !a || !b ) {
		return false;
	}
	while ( *a && *b ) {
		if ( std::tolower( (unsigned char)*a ) != std::tolower( (unsigned char)*b ) ) {
			return false;
		}
		++a;
		++b;
	}
	return *a == '\0' && *b == '\0';
}

// Returns the canonical act ID and Force-point award earned upon completing
// `mapName` according to `desc`, or { nullptr, 0 } for maps that do not end a Force act.
static inline df3ForceActAward_t DF3_ForceActForMap( const df3GameDesc_t *desc, const char *mapName )
{
	if ( !desc || !desc->loaded || !mapName || !mapName[0] ) {
		return { nullptr, 0 };
	}

	// Strip optional path prefix (e.g. "maps/kejim" -> "kejim").
	const char *base = mapName;
	for ( const char *p = mapName; *p; ++p ) {
		if ( *p == '/' || *p == '\\' ) {
			base = p + 1;
		}
	}

	if ( const df3MapDesc_t *md = DF3_FindMapDesc( desc, base ) ) {
		if ( md->forcePoints > 0 ) {
			return { md->forceAct[0] ? md->forceAct : md->name, md->forcePoints };
		}
	}

	if ( desc->tierForcePoints > 0 && DF3_CampaignTierOf( &desc->campaign, base ) > 0 ) {
		return { base, desc->tierForcePoints };
	}

	return { nullptr, 0 };
}

// Checks whether `actId` is already present as a whitespace-separated token in `awardedList`.
static inline bool DF3_ForceActAlreadyAwarded( const char *awardedList, const char *actId )
{
	if ( !awardedList || !awardedList[0] || !actId || !actId[0] ) {
		return false;
	}
	const size_t idLen = std::strlen( actId );
	const char *p = awardedList;
	while ( *p ) {
		while ( *p && std::isspace( (unsigned char)*p ) ) {
			++p;
		}
		const char *start = p;
		while ( *p && !std::isspace( (unsigned char)*p ) ) {
			++p;
		}
		const size_t tokLen = (size_t)( p - start );
		if ( tokLen == idLen ) {
			bool match = true;
			for ( size_t i = 0; i < idLen; ++i ) {
				if ( std::tolower( (unsigned char)start[i] ) != std::tolower( (unsigned char)actId[i] ) ) {
					match = false;
					break;
				}
			}
			if ( match ) {
				return true;
			}
		}
	}
	return false;
}

// Appends `actId` to a whitespace-separated list into `outBuf` (safe if awardedList == outBuf).
static inline bool DF3_AppendForceAct( const char *awardedList, const char *actId, char *outBuf, size_t outSize )
{
	if ( !outBuf || outSize == 0 || !actId || !actId[0] ) {
		return false;
	}
	auto copyUnchanged = [&]() {
		if ( awardedList && awardedList != outBuf ) {
			const size_t n = std::strlen( awardedList );
			const size_t cp = ( n < outSize - 1 ) ? n : ( outSize - 1 );
			std::memmove( outBuf, awardedList, cp );
			outBuf[cp] = '\0';
		} else if ( !awardedList ) {
			outBuf[0] = '\0';
		}
	};
	if ( DF3_ForceActAlreadyAwarded( awardedList, actId ) ) {
		copyUnchanged();
		return false;
	}
	const size_t curLen = awardedList ? std::strlen( awardedList ) : 0;
	const size_t idLen = std::strlen( actId );
	const size_t sep = ( curLen > 0 ) ? 1 : 0;
	if ( curLen + sep + idLen + 1 > outSize ) {
		copyUnchanged();
		return false;
	}
	if ( curLen > 0 ) {
		if ( awardedList != outBuf ) {
			std::memmove( outBuf, awardedList, curLen );
		}
		outBuf[curLen] = ' ';
	}
	std::memcpy( outBuf + curLen + sep, actId, idLen );
	outBuf[curLen + sep + idLen] = '\0';
	return true;
}
