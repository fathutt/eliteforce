/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_BSP_LEVEL_H
#define DF3_TOOLS_MIGRATE_BSP_LEVEL_H

// One-time retail RBSP -> DF3 level source (level/src/<map>/) + transitional
// light file (light/<map>.dfl) exporter (FMT-03/04/06).
// Lives strictly inside throwaway tools/migrate/, never in df3convert or engine.

#include "src/asset/dfl.h"
#include "tools/convert/level_src.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace df3migrate
{

struct BspExtractStats
{
	uint32_t materials = 0;
	uint32_t models = 0;
	uint32_t planarMeshes = 0;
	uint32_t patches = 0;
	uint32_t flares = 0;
	uint32_t brushes = 0;
	uint32_t skippedNotex = 0;
	uint32_t fogs = 0;
	uint32_t lightmapPages = 0;
	uint32_t lightGridCells = 0;
};

// Parse a retail RBSP buffer into a DF3 LevelSource (ready for WriteLevelSourceDir
// or df3convert::CompileLevel) and an optional transitional dfl::LightFile
// (caller sets outLight->geometryHash after compiling the .dfw).
// By default (discardRetailLight=true, owner decision 08.12): Bezier patches are
// baked once into scene.glb meshes, textures/radiant/notex faces are stripped,
// and legacy Q3 lightmap UV1 / _minlight vertex colors are discarded for clean
// Blender UV1 + HDR baking.
bool ExtractBspToLevelSource(const uint8_t* data,
							 size_t size,
							 df3convert::LevelSource& outSrc,
							 dfl::LightFile* outLight,
							 BspExtractStats* stats,
							 std::string& err,
							 bool discardRetailLight = true);

// SKY-09 / FMT-19: populate dfw::SkyData (cubemap, cloudHeight, sunDir, sunColor) from
// concatenated retail .shader text matching sky.skyMaterial. Remaps legacy
// incomplete single-face starfields (textures/skies/stars) to DF3's 6-face
// starfield cubemap (texture/stars). When outLights is non-null and !noShaderSun,
// emits the calibrated linear-HDR Directional sun (q3map_sun * 0.025) into LITS.
// Returns true if the sky block was found.
bool PopulateSkyFromShaderText(const std::string& shaderText,
							   dfw::SkyData& sky,
							   std::vector<dfw::Light>* outLights = nullptr,
							   bool noShaderSun = false);

// FMT-19: parse Q3 "classname" "light" entities (including _color 0..255 normalization,
// sRGB->linear, 0.28x linear-HDR calibration, target spotlights, and suppression of
// giant fake-sky fill lights when sky or directional sun is present) into typed LITS.
// Returns true if worldspawn set _noshadersun 1.
bool ExtractQ3LightsToLits(const std::string& entitiesText,
						   bool hasSky,
						   std::vector<dfw::Light>& outLights);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_BSP_LEVEL_H
