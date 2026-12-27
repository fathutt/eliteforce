/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-01: Offline TIKI/DFM FX -> native .dffx converter (lives in tools/migrate,
// emits canonical @version 1 @kind data .dffx validated via dffx::ParseEffectDfscript).

#ifndef DF3MIGRATE_TIKI_FX_CONVERT_H
#define DF3MIGRATE_TIKI_FX_CONVERT_H

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace df3migrate {

struct TikiFxFileOutput {
	std::string relPath; // relative to effect root, e.g. "model/actorweapons/fed-phaser/fire.dffx"
	std::string dffxText;
};

struct TikiFxConvertStats {
	uint32_t modelFilesScanned = 0;
	uint32_t modelFilesWithFx = 0;
	uint32_t dfmFilesScanned = 0;
	uint32_t dffxWritten = 0;
	uint32_t dffxAliasesWritten = 0;
	uint32_t primitivesEmitted = 0;
	uint32_t validateFailed = 0;
};

// Convert a single model .dfscript (containing init_client and/or animations.*.client)
// into one or more .dffx files (init.dffx, <anim>.dffx, and fx/<name>.dffx alias if FX model).
bool ConvertModelDfscriptToDffx(
	std::string_view dfscriptText,
	std::string_view modelRelPath,
	std::vector<TikiFxFileOutput> &outFiles,
	std::string &outError );

// Convert an EF1/EF2 standalone FX .dfm shader into a canonical .dffx file.
bool ConvertDfmFxToDffx(
	std::string_view dfmText,
	std::string_view dfmName,
	std::string &outDffxText,
	std::string &outError );

// Batch convert all model .dfscript files, FX .dfm shaders, and any scripts/effects/.efx
// under `inDataDir` (e.g. data/ef2 or data/ef1) into `outEffectDir` (e.g. data/ef2/effect).
bool ConvertDataDirectoryToDffx(
	std::string_view inDataDir,
	std::string_view outEffectDir,
	bool dryRun,
	TikiFxConvertStats &outStats,
	std::string &outError );

} // namespace df3migrate

#endif // DF3MIGRATE_TIKI_FX_CONVERT_H
