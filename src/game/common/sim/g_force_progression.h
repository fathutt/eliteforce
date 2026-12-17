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

// UI-55: Act-end Force point awards matching vanilla scenario progression
// for both Jedi Outcast and Jedi Academy, with deduplication by act ID.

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

// Returns the canonical act ID and vanilla Force-point award earned upon
// completing `mapName`, or { nullptr, 0 } for maps that do not end a Force act.
static inline df3ForceActAward_t DF3_ForceActForMap( const char *mapName, bool isOutcast )
{
	if ( !mapName || !mapName[0] ) {
		return { nullptr, 0 };
	}

	// Strip optional path prefix (e.g. "maps/kejim" -> "kejim").
	const char *base = mapName;
	for ( const char *p = mapName; *p; ++p ) {
		if ( *p == '/' || *p == '\\' ) {
			base = p + 1;
		}
	}

	if ( isOutcast ) {
		// Measured vanilla JO non-dark Force rank-ups across each act (FRC-09 + UI-55):
		// Valley/Trial -> +4 (Jump/Speed/Push/Pull lvl 1)
		// Nar Shaddaa  -> +3 (Jump 2, Speed 2, MindTrick 1)
		// Bespin       -> +3 (Push 2, Pull 2, Heal 1)
		// Cairn        -> +5 (MindTrick 2, Speed 3, Heal 2, Push 3, Pull 3)
		// Doomgiver    -> +3 (Jump 3, MindTrick 3, Heal 3)
		// Yavin Temple -> +1 (Saber Throw 3)
		// Both stitched planet names and original final-map names map to the same
		// canonical actId so revisiting or switching never double-awards.
		if ( DF3_StrEqNoCase( base, "valley" ) || DF3_StrEqNoCase( base, "yavin_trial" ) ) {
			return { "jo_valley", 4 };
		}
		if ( DF3_StrEqNoCase( base, "nar_shaddaa" ) || DF3_StrEqNoCase( base, "ns_starpad" ) ) {
			return { "jo_nar_shaddaa", 3 };
		}
		if ( DF3_StrEqNoCase( base, "bespin" ) || DF3_StrEqNoCase( base, "bespin_platform" ) ) {
			return { "jo_bespin", 3 };
		}
		if ( DF3_StrEqNoCase( base, "cairn" ) || DF3_StrEqNoCase( base, "cairn_dock1" ) ) {
			return { "jo_cairn", 5 };
		}
		if ( DF3_StrEqNoCase( base, "doomgiver" ) || DF3_StrEqNoCase( base, "doom_shields" ) ) {
			return { "jo_doomgiver", 3 };
		}
		if ( DF3_StrEqNoCase( base, "yavin_temple" ) || DF3_StrEqNoCase( base, "yavin_courtyard" ) ) {
			return { "jo_yavin", 1 };
		}
		return { nullptr, 0 };
	}

	// Jedi Academy: 1 Force point per completed tier mission or story mission
	// (matching vanilla between-mission point grants).
	if ( ( base[0] == 't' || base[0] == 'T' ) &&
		 ( base[1] == '1' || base[1] == '2' || base[1] == '3' ) &&
		 base[2] == '_' && base[3] != '\0' ) {
		return { base, 1 };
	}
	static const char *const kJaStoryActs[] = {
		"yavin1b", "hoth2", "hoth3",
		"vjun1", "vjun2", "vjun3",
		"taspir1", "taspir2"
	};
	for ( const char *story : kJaStoryActs ) {
		if ( DF3_StrEqNoCase( base, story ) ) {
			return { story, 1 };
		}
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
