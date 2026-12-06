/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Install layout and game discovery (FMT-10, DF-Shared-Formats section 6):
//
//   <exe>/assets/        platform payload (shaders.pak, fonts, icons, shared rml/shaders/textures)
//   <data>/shared/       shared game data
//   <data>/<id>/         a game: its game.dfscript and its data tree (ja, jo, ...)
//   <user>/logs/         pre-game-selection logs (before a game id is chosen)
//   <user>/<id>/         portable player writes (config.cfg, saves, screenshots, logs)
//
// <data> resolves as: explicit path (fs_datapath / -data) > DF3_DATA env > <base>/data.
// <user> defaults to <exe>/user; if unwritable, startup refuses loudly with a reason.

#ifndef DF3_CORE_DF_PATHS_H
#define DF3_CORE_DF_PATHS_H

#include <stddef.h>

#define DF3_GAMES_MAX 16
#define DF3_GAME_ID_MAX 64

typedef struct df3GameEntry_s {
	char	id[DF3_GAME_ID_MAX];
	char	scriptPath[512];
} df3GameEntry_t;

// Normalise a game directory selector into a safe lowercase directory id.
// Accepts [a-z0-9_-] without path separators or traversal.
// Returns 1 on success, 0 if raw is invalid or does not fit.
int DF3_CanonicalGameId( const char *raw, char *out, size_t outSize );

// Resolve <data> root: explicitPath (fs_datapath / -data) > envPath (DF3_DATA) > <basePath>/data.
// Strips trailing '/' and '\\'. Returns 1 on success, 0 if output does not fit.
int DF3_DataRootFor( const char *explicitPath, const char *envPath,
					 const char *basePath, char *out, size_t outSize );

// Build <exeDir>/user (portable user root). Returns 1 on success.
int DF3_UserRootFor( const char *exeDir, char *out, size_t outSize );

// Build <userRoot>/<gameId> when gameId is non-empty, or <userRoot>/logs before a game is chosen.
int DF3_UserGameDirFor( const char *userRoot, const char *gameId, char *out, size_t outSize );

// Build <userRoot>/logs (pre-game-selection log directory).
int DF3_PreGameLogsDir( const char *userRoot, char *out, size_t outSize );

// Discover games under dataRoot: every immediate subdirectory (sorted by name) containing
// game.dfscript is returned in out[0..count-1]. Subdirectories without game.dfscript
// (such as data/shared or data/manifest) are skipped and noted in skippedLog (if non-null).
// Returns the number of discovered games (0 if dataRoot does not exist or has none).
int DF3_DiscoverGames( const char *dataRoot, df3GameEntry_t *out, int maxGames,
					   char *skippedLog, size_t skippedLogSize );

// Verify that dir is writable by creating and deleting a probe file (.df3_write_probe).
// Returns 1 if writable; 0 otherwise with a human-readable explanation in err.
int DF3_CheckWritable( const char *dir, char *err, size_t errSize );

// Return 1 if path exists on disk and is a directory, 0 otherwise.
int DF3_DirExists( const char *path );

#endif // DF3_CORE_DF_PATHS_H
