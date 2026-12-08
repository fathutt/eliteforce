/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_CONVERT_MESH_OPT_H
#define DF3_TOOLS_CONVERT_MESH_OPT_H

// Cluster MikkTSpace tangent generation, meshoptimizer vertex/overdraw/fetch
// optimization + discrete LODs, and collision mesh BVH builder.

#include "src/asset/dfw.h"

#include <cstdint>
#include <vector>

namespace df3convert
{

// Optimize a Cluster in-place: compute MikkTSpace tangents (if missing &
// requested), deduplicate/remap vertices, run meshopt_optimizeVertexCache +
// meshopt_optimizeOverdraw + meshopt_optimizeVertexFetch, and build optional
// discrete LODs via meshopt_simplify (border-locked).
void OptimizeCluster(dfw::Cluster& cluster, uint32_t lodLevels, bool computeTangents);

// Build a dfw::ColMesh + triangle BVH from raw triangle soup (3*V floats, 3*T indices).
dfw::ColMesh BuildColMeshFromTris(const std::vector<float>& positions,
								  const std::vector<uint32_t>& indices,
								  uint32_t contentFlags,
								  uint32_t surfaceFlags,
								  uint32_t materialIdx);

} // namespace df3convert

#endif // DF3_TOOLS_CONVERT_MESH_OPT_H
