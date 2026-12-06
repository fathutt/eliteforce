/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_CONVERT_PATCH_TESS_H
#define DF3_TOOLS_CONVERT_PATCH_TESS_H

// Offline Bezier patch tessellation, seam stitching, MikkTSpace tangents, and
// meshoptimizer vertex/overdraw/fetch optimization + discrete LOD generation
// (FMT-04, FMT-06, WLD-05).
//
// Zero runtime/engine dependencies; links only dfw + meshoptimizer + mikktspace.

#include "src/asset/dfw.h"

#include <cstdint>
#include <vector>

namespace df3convert
{

enum class PatchMode
{
	// Temporary transitional mode: reproduces Q3/RBSP subdivision density so
	// transitional retail lightmaps (bakerVersion=0 in .dfl) match UV1 cleanly.
	// Retired once all maps are baked by PBR-45.
	Compat,
	// Permanent target mode: adaptive geometric-error subdivision with discrete
	// meshoptimizer LODs (WLD-05).
	Adaptive,
};

struct PatchCtrlVert
{
	float pos[3] = { 0.0f, 0.0f, 0.0f };
	float normal[3] = { 0.0f, 0.0f, 1.0f };
	float uv0[2] = { 0.0f, 0.0f };
	float uv1[2] = { 0.0f, 0.0f };
	float uv2[2] = { 0.0f, 0.0f };
	uint8_t color[4] = { 255, 255, 255, 255 };
	float uv1Extra[6] = { 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f };
};

struct PatchInput
{
	uint32_t width = 0;  // odd >= 3
	uint32_t height = 0; // odd >= 3
	uint32_t regionIdx = 0;
	uint32_t modelIdx = 0;
	uint32_t materialIdx = 0;
	uint32_t attrBits = 0;
	uint32_t surfaceFlags = 0;
	uint32_t contentFlags = 0;
	int32_t fogNum = -1;
	int16_t lightmapNum[4] = { -3, -3, -3, -3 };
	uint8_t lightmapStyles[4] = { dfw::kLightStyleNone, dfw::kLightStyleNone, dfw::kLightStyleNone,
								  dfw::kLightStyleNone };
	uint8_t vertexStyles[4] = { dfw::kLightStyleNone, dfw::kLightStyleNone, dfw::kLightStyleNone,
								dfw::kLightStyleNone };
	std::vector<PatchCtrlVert> ctrl; // width * height
};

struct TessOptions
{
	PatchMode mode = PatchMode::Compat;
	float subdivisions = 4.0f;  // Q3 r_subdivisions equivalent for Compat, or target error for Adaptive
	uint32_t maxGridDim = 65;   // per-patch grid cap (can be lifted for Adaptive)
	uint32_t lodLevels = 1;     // 1 = LOD 0 only; 2..4 = generate simplified LODs via meshopt_simplify
	bool weldSeams = true;      // stitch coincident boundary vertices across adjacent patches
	bool computeTangents = true;
};

struct TessMesh
{
	std::vector<float> positions; // 3 * V
	std::vector<float> normals;   // 3 * V
	std::vector<float> uv0;       // 2 * V
	std::vector<float> uv1;       // 2 * V (if kAttrUv1)
	std::vector<float> uv2;       // 2 * V (if kAttrUv2)
	std::vector<uint8_t> colors;  // 4 * V (if kAttrColor)
	std::vector<float> tangents;  // 4 * V (if kAttrTangent)
	std::vector<float> uv1Extra;  // 6 * V (if kAttrLmStyles)
	std::vector<uint32_t> indices;
};

// Tessellate a batch of Bezier patches, weld shared boundaries across patches
// in the same model, compute smooth normals & MikkTSpace tangents, and output
// one TessMesh per input patch (same index order).
bool TessellatePatches(const std::vector<PatchInput>& patches,
					   const TessOptions& opt,
					   std::vector<TessMesh>& outMeshes,
					   std::string& err);

// Optimize a Cluster in-place: compute MikkTSpace tangents (if missing &
// requested), deduplicate/remap vertices, run meshopt_optimizeVertexCache +
// meshopt_optimizeOverdraw + meshopt_optimizeVertexFetch, and build optional
// discrete LODs via meshopt_simplify (border-locked).
void OptimizeCluster(dfw::Cluster& cluster, uint32_t lodLevels, bool computeTangents);

// Build a dfw::ColMesh + triangle BVH from a tessellated patch mesh.
dfw::ColMesh BuildColMeshFromTess(const TessMesh& mesh,
								  uint32_t contentFlags,
								  uint32_t surfaceFlags,
								  uint32_t materialIdx);

} // namespace df3convert

#endif // DF3_TOOLS_CONVERT_PATCH_TESS_H
