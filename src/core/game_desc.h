/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_CORE_GAME_DESC_H
#define DF3_CORE_GAME_DESC_H

// Game description loaded from data/<id>/game.dfscript and its @include files
// (FMT-14, ARC-89, DF-Shared-Game-Description.md).
//
// Strictly validates every section and key against DF3-Game-Description-Keys.md
// (AST-02: unknown keys and missing required fields are load-time refusals).

#include "campaign.h"
#include "dfscript.h"

#include <stddef.h>
#include <string>
#include <vector>

#define DF3_GAME_MAX_MOVIES 32
#define DF3_GAME_MAX_DIFFICULTIES 3
#define DF3_GAME_MAX_MAPS 48
#define DF3_GAME_MAX_STRIP_EXTRAS 7
#define DF3_GAME_MAX_UNLOCK_ACTS 8
#define DF3_GAME_MAX_HUMANOID_SKELS 16
#define DF3_GAME_MAX_SCRIPT_CVARS 16
#define DF3_GAME_MAX_ALIASES 8
#define DF3_GAME_MAX_CHARACTERS 8
#define DF3_GAME_MAX_OPENING_MOVIES 8
#define DF3_GAME_STR_LEN 128

typedef struct df3CharacterDesc_s
{
	char	id[64];
	char	label[64];
	char	model[64];
	char	snd[64];
	char	head[64];
	char	torso[64];
	char	legs[64];
} df3CharacterDesc_t;

typedef struct df3MapDesc_s
{
	char	name[64];
	char	overrideTorso[64];
	char	overrideLegs[64];
	bool	noWindAnim;
	char	stripFallback[64];
	int		stripExtraCount;
	char	stripExtras[DF3_GAME_MAX_STRIP_EXTRAS][64];
	char	forceAct[64];
	int		forcePoints;
} df3MapDesc_t;

typedef struct df3MovieDesc_s
{
	char	id[64];
	char	path[DF3_GAME_STR_LEN];
	char	audio[DF3_GAME_STR_LEN];
	char	foreignAudio[DF3_GAME_STR_LEN];
	char	audioMusic[DF3_GAME_STR_LEN];
	char	audioSfx[DF3_GAME_STR_LEN];
	char	audioVoice[DF3_GAME_STR_LEN];
	char	timeline[DF3_GAME_STR_LEN];
	char	crawlIntro[64];
	char	crawlLogo[64];
	char	crawlTitle[64];
	char	crawlText[64];
	bool	hold;
	bool	holdFirst;
	bool	foreignSilent;
} df3MovieDesc_t;

typedef struct df3GameDescCounts_s
{
	int weapons;
	int items;
	int force;
	int sabers;
	int vehicles;
	int vehicleWeapons;
	int templates;
} df3GameDescCounts_t;

typedef struct df3GameDesc_s
{
	bool	loaded;
	int		id;
	char	dir[64];
	char	title[DF3_GAME_STR_LEN];
	char	defaultMap[64];
	char	deathMusic[DF3_GAME_STR_LEN];

	int		difficultyCount;
	char	difficulties[DF3_GAME_MAX_DIFFICULTIES][32];

	int				movieCount;
	df3MovieDesc_t	movies[DF3_GAME_MAX_MOVIES];

	int				mapCount;
	df3MapDesc_t	maps[DF3_GAME_MAX_MAPS];

	int					characterCount;
	df3CharacterDesc_t	characters[DF3_GAME_MAX_CHARACTERS];

	int				humanoidSkeletonCount;
	char			humanoidSkeletons[DF3_GAME_MAX_HUMANOID_SKELS][DF3_GAME_STR_LEN];

	int				scriptCvarCount;
	char			scriptCvars[DF3_GAME_MAX_SCRIPT_CVARS][64];

	int				aliasCount;
	char			aliases[DF3_GAME_MAX_ALIASES][64];
	int				openingMovieCount;
	char			openingMovies[DF3_GAME_MAX_OPENING_MOVIES][DF3_GAME_STR_LEN];
	char			defaultName[64];
	char			defaultSnd[64];
	char			autosaveSkipPrefix[64];
	bool			customCharacter;
	bool			legacyBlockButton;
	bool			legacyAnimTable;
	bool			legacyBinds;
	bool			opaqueAreaPortals;
	int				tierForcePoints;
	bool			workbenchStartUnlocked;
	int				workbenchUnlockActCount;
	char			workbenchUnlockActs[DF3_GAME_MAX_UNLOCK_ACTS][64];
	int				midpointActCount;
	char			midpointActs[DF3_GAME_MAX_UNLOCK_ACTS][64];

	df3Campaign_t		campaign;
	df3GameDescCounts_t	counts;
} df3GameDesc_t;

// Parse and strictly validate a game description from entryPath using read.
// Validates all sections present (game, campaign, weapons, items, force, sabers,
// vehicles, vehicle_weapons, templates) against DF3-Game-Description-Keys.md.
// difficultyIdx selects which difficulty value to verify/pick (0..2, default 1).
bool DF3_GameDesc_LoadFromReader( const std::string& entryPath,
								  const dfscript::ReadFn& read,
								  df3GameDesc_t& out,
								  std::string& err,
								  int difficultyIdx = 1 );

// Active process-wide game description (populated at startup after FS_InitFilesystem).
const df3GameDesc_t* DF3_GameDesc( void );
void DF3_GameDesc_SetActive( const df3GameDesc_t& desc );
void DF3_GameDesc_Reset( void );

// Find a movie descriptor by extensionless path (case-insensitive, e.g. "video/jk0101_sw").
// Returns nullptr if not listed in game.dfscript.
const df3MovieDesc_t* DF3_FindMovieDesc( const df3GameDesc_t* desc, const char* basePath );

namespace df3_game_desc_detail
{
inline int AsciiLower( unsigned char c )
{
	return ( c >= 'A' && c <= 'Z' ) ? ( c + ( 'a' - 'A' ) ) : c;
}

inline bool EqualsNoCase( const char* a, const char* b )
{
	if ( !a || !b ) {
		return false;
	}
	while ( *a && *b ) {
		if ( AsciiLower( (unsigned char)*a ) != AsciiLower( (unsigned char)*b ) ) {
			return false;
		}
		++a;
		++b;
	}
	return *a == '\0' && *b == '\0';
}

inline bool PrefixOrExactPathNoCase( const char* entry, const char* path )
{
	if ( !entry || !entry[0] || !path || !path[0] ) {
		return false;
	}
	while ( *entry ) {
		if ( AsciiLower( (unsigned char)*entry ) != AsciiLower( (unsigned char)*path ) ) {
			return false;
		}
		++entry;
		++path;
	}
	return *path == '\0' || *path == '/';
}
} // namespace df3_game_desc_detail

// Inline lookup helpers safe to call from both engine and game modules.
inline const df3MapDesc_t* DF3_FindMapDesc( const df3GameDesc_t* desc, const char* mapName )
{
	if ( !desc || !desc->loaded || !mapName || !mapName[0] ) {
		return nullptr;
	}
	for ( int i = 0; i < desc->mapCount; ++i ) {
		if ( df3_game_desc_detail::EqualsNoCase( desc->maps[i].name, mapName ) ) {
			return &desc->maps[i];
		}
	}
	return nullptr;
}

inline bool DF3_IsHumanoidSkeleton( const df3GameDesc_t* desc, const char* glaName )
{
	if ( !glaName || !glaName[0] ) {
		return false;
	}
	if ( !desc || !desc->loaded || desc->humanoidSkeletonCount <= 0 ) {
		return df3_game_desc_detail::PrefixOrExactPathNoCase( "models/players/_humanoid", glaName );
	}
	for ( int i = 0; i < desc->humanoidSkeletonCount; ++i ) {
		if ( df3_game_desc_detail::PrefixOrExactPathNoCase( desc->humanoidSkeletons[i], glaName ) ) {
			return true;
		}
	}
	return false;
}

inline bool DF3_HasScriptCvar( const df3GameDesc_t* desc, const char* cvarName )
{
	if ( !desc || !desc->loaded || !cvarName || !cvarName[0] ) {
		return false;
	}
	for ( int i = 0; i < desc->scriptCvarCount; ++i ) {
		if ( df3_game_desc_detail::EqualsNoCase( desc->scriptCvars[i], cvarName ) ) {
			return true;
		}
	}
	return false;
}

inline bool DF3_GameDescHasAlias( const df3GameDesc_t* desc, const char* name )
{
	if ( !desc || !desc->loaded || !name || !name[0] ) {
		return false;
	}
	for ( int i = 0; i < desc->aliasCount; ++i ) {
		if ( df3_game_desc_detail::EqualsNoCase( desc->aliases[i], name ) ) {
			return true;
		}
	}
	return false;
}

inline bool DF3_GameDescIsWorkbenchUnlockAct( const df3GameDesc_t* desc, const char* actId )
{
	if ( !desc || !desc->loaded || !actId || !actId[0] ) {
		return false;
	}
	for ( int i = 0; i < desc->workbenchUnlockActCount; ++i ) {
		if ( df3_game_desc_detail::EqualsNoCase( desc->workbenchUnlockActs[i], actId ) ) {
			return true;
		}
	}
	return false;
}

inline bool DF3_GameDescIsMidpointAct( const df3GameDesc_t* desc, const char* actId )
{
	if ( !desc || !desc->loaded || !actId || !actId[0] ) {
		return false;
	}
	for ( int i = 0; i < desc->midpointActCount; ++i ) {
		if ( df3_game_desc_detail::EqualsNoCase( desc->midpointActs[i], actId ) ) {
			return true;
		}
	}
	return false;
}

#endif // DF3_CORE_GAME_DESC_H
