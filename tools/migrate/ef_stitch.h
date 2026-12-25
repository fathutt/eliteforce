/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

// GEO-01: Native LevelSource stitcher merging adjacent campaign map halves
// (e.g. m1l1a + m1l1b, borg1 + borg2) into a single seamless .dfw + .dfnav.

#pragma once

#include "tools/convert/level_src.h"

#include <cstdint>
#include <string>
#include <vector>

namespace df3migrate
{

struct StitchPart
{
	std::string mapName;
	df3convert::LevelSource src;
	bool hasExplicitOffset = false;
	float offset[3] = { 0.0f, 0.0f, 0.0f };
};

struct StitchStats
{
	uint32_t partsMerged = 0;
	uint32_t totalMeshes = 0;
	uint32_t totalModels = 0;
	uint32_t totalBrushes = 0;
	uint32_t seamlessLinks = 0;
};

bool StitchLevelSources(const std::vector<StitchPart>& parts,
						df3convert::LevelSource& out,
						StitchStats* stats,
						std::string& err);

} // namespace df3migrate
