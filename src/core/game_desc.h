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

#define DF3_GAME_MAX_MOVIES 16
#define DF3_GAME_MAX_DIFFICULTIES 3
#define DF3_GAME_STR_LEN 128

enum df3CrawlKeyKind_t
{
	DF3_CRAWL_KEY_NONE = 0,
	DF3_CRAWL_KEY_NAME = 1,   // <crawl_prefix><language> (e.g. tc_english)
	DF3_CRAWL_KEY_NUMBER = 2, // <crawl_prefix><SE_LanguageNumber> (e.g. tc_0)
};

typedef struct df3MovieDesc_s
{
	char	id[64];
	char	path[DF3_GAME_STR_LEN];
	char	audio[DF3_GAME_STR_LEN];
	char	foreignAudio[DF3_GAME_STR_LEN];
	char	crawlPrefix[DF3_GAME_STR_LEN];
	char	crawlFallback[DF3_GAME_STR_LEN];
	int		crawlKey; // df3CrawlKeyKind_t
	bool	hold;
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

#endif // DF3_CORE_GAME_DESC_H
