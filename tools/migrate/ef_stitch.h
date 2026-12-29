/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// GEO-01 / GEO-02: Native LevelSource stitcher merging adjacent campaign map
// halves and ship hub decks into seamless DF3 level/src/ worlds for Blender.

#pragma once

#include "tools/convert/level_src.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace df3migrate
{

struct StitchPart
{
	std::string mapName;
	df3convert::LevelSource src;
	bool hasExplicitOffset = false;
	float offset[3] = { 0.0f, 0.0f, 0.0f };
	float scale = 1.0f;
};

struct StitchOptions
{
	bool isHub = false;
	size_t hubDeckCount = 0; // first N parts stack vertically as ship decks; remainder pack in XY grid
	std::vector<std::string> globalThreadAllowlist;
	std::vector<std::pair<std::string, std::string>> externalMapRedirects;
};

struct StitchPartPlacement
{
	uint32_t index = 0;
	std::string mapName;
	std::string cleanName;
	std::string prefix;
	float scale = 1.0f;
	float offset[3] = { 0.0f, 0.0f, 0.0f };
	float playableMins[3] = { 0.0f, 0.0f, 0.0f };
	float playableMaxs[3] = { 0.0f, 0.0f, 0.0f };
	float entryOrigin[3] = { 0.0f, 0.0f, 0.0f };
	float entryAngle = 0.0f;
};

struct StitchStats
{
	uint32_t partsMerged = 0;
	uint32_t totalMeshes = 0;
	uint32_t totalModels = 0;
	uint32_t totalBrushes = 0;
	uint32_t seamlessLinks = 0;
	std::vector<StitchPartPlacement> placements;
};

bool StitchLevelSources(const std::vector<StitchPart>& parts,
						df3convert::LevelSource& out,
						StitchStats* stats,
						std::string& err,
						const StitchOptions& opt = StitchOptions{});

} // namespace df3migrate
