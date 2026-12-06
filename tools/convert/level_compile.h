/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_CONVERT_LEVEL_COMPILE_H
#define DF3_TOOLS_CONVERT_LEVEL_COMPILE_H

// Permanent source -> runtime level compiler (level/src/<map>/ -> <map>.dfw).
// Zero retail BSP code: reads only LevelSource (level.src, entities.src,
// scene.glb, patches.src, collision.src).

#include "src/asset/dfw.h"
#include "tools/convert/level_src.h"

#include <cstdint>
#include <string>

namespace df3convert
{

struct CompileOptions
{
	TessOptions tess;
	// Collision tessellation mode for Bezier patches (GEO-09): decoupled from
	// render tess.mode so switching render patches to Adaptive never alters COLL.
	PatchMode colPatchMode = PatchMode::Compat;
	// Angle-threshold normal welding for world/submodel geometry (GEO-02).
	// Default 45 deg smooths faceted columns/bevels while keeping 90-deg corners sharp.
	// <= 0 disables normal welding.
	float normalWeldAngle = 45.0f;
	float normalWeldEpsilon = 0.01f; // DF3 units (~0.25 mm)
};

struct CompileStats
{
	uint32_t inputMeshes = 0;
	uint32_t inputPatches = 0;
	uint32_t outputClusters = 0;
	uint32_t outputVertices = 0;
	uint32_t outputTriangles = 0;
	uint32_t outputColBrushes = 0;
	uint32_t outputColMeshes = 0;
	uint32_t weldedNormals = 0;
};

bool CompileLevel(const LevelSource& src,
				  uint64_t sourceHash,
				  const CompileOptions& opt,
				  dfw::World& outWorld,
				  CompileStats* stats,
				  std::string& err);

} // namespace df3convert

#endif // DF3_TOOLS_CONVERT_LEVEL_COMPILE_H
