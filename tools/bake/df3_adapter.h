/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

#include <string>
#include <vector>

#include "src/asset/dfw.h"
#include "tools/bake/bake_core.h"

namespace df3::bake {

struct Df3AdapterOptions {
	std::string dataDir; // root of data/ (expects <dataDir>/<game>/ and <dataDir>/shared/)
	std::string gameId;  // "ja" or "jo" (optional; auto-inferred from .dfw path if empty)
	std::string configPath; // optional <map>.bake.cfg override
	bool respectMinlight = false; // false by default per DF3-World-Visual-Language.md
	bool respectNoShaderSun = true;
};

struct Df3AdapterReport {
	uint32_t worldClusters = 0;
	uint32_t skippedBmodelClusters = 0;
	uint32_t staticPropModels = 0;
	uint32_t staticPropTriangles = 0;
	uint32_t materialsLoadedDfm = 0;
	uint32_t materialsLoadedAlbedo = 0;
	uint32_t entityLights = 0;
	uint32_t entitySpotLights = 0;
	uint32_t surfaceLightMaterials = 0;
	bool sunFromDfm = false;
	bool sunFromDfw = false;
	bool sunBlockedByNoShaderSun = false;
	bool ignoredWorldspawnMinlight = false;
	bool configApplied = false;
	std::vector<std::string> warnings;
};

// Build an engine-neutral BakeScene from an already-loaded dfw::World.
bool BuildSceneFromDfw( const dfw::World &world, const Df3AdapterOptions &opts, BakeScene &outScene,
						BakeOptions &ioBakeOpts, Df3AdapterReport &outReport, std::string &outError );

// Apply a standalone .bake.cfg override text to an existing BakeScene + BakeOptions.
bool ApplyBakeConfigText( const std::string &text, BakeScene &ioScene, BakeOptions &ioBakeOpts,
						  std::vector<std::string> &warnings, std::string &outError );

} // namespace df3::bake
