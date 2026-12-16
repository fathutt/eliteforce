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
// Zero retail BSP or Bezier patch code: reads only LevelSource (level.src,
// entities.src, scene.glb, optional collision.src / collision.glb).

#include "src/asset/dfw.h"
#include "tools/convert/level_src.h"

#include <cstdint>
#include <string>

namespace df3convert
{

struct CompileOptions
{
	uint32_t lodLevels = 3; // 1 = LOD 0 only; 2..4 = discrete meshopt_simplify LODs (WLD-05)
	bool computeTangents = true;
	// Angle-threshold normal welding for world/submodel geometry (GEO-02).
	// Default 45 deg smooths faceted columns/bevels while keeping 90-deg corners sharp.
	// <= 0 disables normal welding.
	float normalWeldAngle = 45.0f;
	float normalWeldEpsilon = 0.01f; // DF3 units (~0.25 mm)
	// Offline subdivision of large planar liquid surfaces for future Gerstner waves
	// (VOL-06). Longest-edge bisection splits edges longer than liquidSubdivideStep
	// (0 disables); adaptive step clamp prevents vertex blow-up on giant lakes.
	float liquidSubdivideStep = 64.0f;
	uint32_t liquidMaxCellsPerMesh = 8192u;
	// Automatic lightmap UV1 atlas generation & page packing for static meshes
	// without pre-assigned lightmapNum >= 0 (Blender workflow, 08.12).
	bool autoPackLightmapUv1 = true;
	float lightmapUnitsPerTexel = 18.0f; // world units per base 128-page texel (at bake --scale 2 -> 9 units/texel)
	uint32_t lightmapPagePixels = 128u;  // logical base page size matching df3bake
	float lightmapChartPadding = 2.0f;   // padding in base page texels between charts
};

struct CompileStats
{
	uint32_t inputMeshes = 0;
	uint32_t outputClusters = 0;
	uint32_t outputVertices = 0;
	uint32_t outputTriangles = 0;
	uint32_t outputColBrushes = 0;
	uint32_t outputColMeshes = 0;
	uint32_t weldedNormals = 0;
	uint32_t subdividedLiquidTris = 0;
	uint32_t autoPackedPages = 0;
	uint32_t lightsCount = 0;
};

bool CompileLevel(const LevelSource& src,
				  uint64_t sourceHash,
				  const CompileOptions& opt,
				  dfw::World& outWorld,
				  CompileStats* stats,
				  std::string& err);

} // namespace df3convert

#endif // DF3_TOOLS_CONVERT_LEVEL_COMPILE_H
