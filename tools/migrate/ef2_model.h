/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_EF2_MODEL_H
#define DF3_TOOLS_MIGRATE_EF2_MODEL_H

#include "tools/migrate/migrate.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace df3migrate
{

struct Ef2ModelConvertOptions
{
	int maxClips = 4; // 0 = all clips referenced by the .tik, >0 = cap for fast PoC
	bool validate = true;
	bool skipTextures = false;
	bool quiet = false;
};

struct Ef2ModelConvertStats
{
	uint32_t bones = 0;
	uint32_t surfaces = 0;
	uint32_t replacedSurfaces = 0;
	uint32_t hiddenSurfaces = 0;
	uint32_t vertices = 0;
	uint32_t triangles = 0;
	uint32_t morphTargets = 0;
	uint32_t expressions = 0;
	uint32_t tags = 0;
	uint32_t clipsWritten = 0;
	uint32_t clipsValidated = 0;
	uint32_t clipsFailed = 0;
	uint32_t texturesWritten = 0;
	uint32_t texturesMissing = 0;
	uint32_t dfmWritten = 0;
	bool isTan = false;
	bool dfoValidated = false;
	bool dfscriptValidated = false;
	float maxBindDiscrepancy = 0.0f;
	std::string outModelPath;
	std::string outScriptPath;
};

struct Ef2BatchModelsOptions
{
	int maxModels = 0; // 0 = all
	int maxClips = 0;  // 0 = all clips
	bool validate = true;
	bool skipTextures = false;
	bool convertStandaloneTan = true;
	std::string prefix; // optional VFS path prefix filter (e.g. "models/char/")
};

struct Ef2BatchModelsStats
{
	uint32_t tikTotal = 0;
	uint32_t tikSkbOk = 0;
	uint32_t tikTanOk = 0;
	uint32_t tikSkippedInclude = 0;
	uint32_t tikSkippedNull = 0;
	uint32_t tikMissingSource = 0;
	uint32_t tikFailed = 0;
	uint32_t standaloneTanTotal = 0;
	uint32_t standaloneTanOk = 0;
	uint32_t standaloneTanFailed = 0;
	uint32_t clipsWritten = 0;
	uint32_t clipsValidated = 0;
	uint32_t clipsFailed = 0;
	uint32_t dfoValidated = 0;
	uint32_t dfoValidateFailed = 0;
	uint32_t dfscriptValidateFailed = 0;
	uint32_t texturesWritten = 0;
	uint32_t texturesMissing = 0;
	uint32_t dfmWritten = 0;
	uint32_t totalMorphTargets = 0;
	uint32_t totalExpressions = 0;
	float maxBindDiscrepancy = 0.0f;
	std::string worstBindModel;
	std::map<std::string, uint32_t> failureReasons;
	std::vector<std::string> sampleFailures;
	std::vector<std::string> sampleMissingClips;
};

struct Ef2LipsyncConvertStats
{
	uint32_t lipConverted = 0;
	uint32_t vlpConverted = 0;
	uint32_t failed = 0;
};

// Convert an EF2 retail .tik model (skeletal SKB/SKM/SKA or vertex-animated TAN v2)
// into native DF3 .dfo 2.0 + clean .dfscript + clip .dfo files under outDataDir.
bool ConvertEf2TikModel(const Game& g,
						const std::string& tikPath,
						const std::string& outDataDir,
						const Ef2ModelConvertOptions& opt,
						Ef2ModelConvertStats& stats,
						std::string& err);

// Batch-convert all EF2 retail .tik models (and optional unreferenced standalone .tan)
// with shared shader/clip/texture deduplication and optional dfo_df3 + dfscript validation.
bool ConvertEf2AllModels(const Game& g,
						 const std::string& outDataDir,
						 const Ef2BatchModelsOptions& opt,
						 Ef2BatchModelsStats& stats,
						 std::string& err);

// Convert EF2 .lip and .vlp dialog lipsync files under loc/ or sound/ into native
// DF3 .dfls tracks under <outDataDir>/lipsync/ (clean extensionless stems).
// maxFiles == 0 converts all; >0 caps count for quick verification.
bool ConvertEf2Lipsync(const Game& g,
					   const std::string& outDataDir,
					   int maxFiles,
					   Ef2LipsyncConvertStats& stats,
					   std::string& err);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_EF2_MODEL_H
