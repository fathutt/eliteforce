/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_NORMAL_WELD_H
#define DF3_ASSET_NORMAL_WELD_H

// Standalone angle-threshold vertex normal welding shared by offline map
// conversion (tools/convert, GEO-02) and legacy model loading (mdx_weld).
// Zero engine runtime dependencies.

#include <cstddef>

namespace df3asset
{

struct WeldVertex
{
	const float* position; // 3 floats
	float* normal;         // 3 floats (updated in place when welded)
};

// Weld normals of vertices whose positions match bit-for-bit and whose
// incoming normals lie within maxAngleDegrees (dot >= cos(maxAngleDegrees)).
// Every output normal is computed from the incoming snapshot so the result is
// independent of vertex ordering.
// Returns the number of changed normals, or -1 if maxAngleDegrees is not in (0, 180).
int WeldVertexNormalsExact(const WeldVertex* verts, int count, float maxAngleDegrees);

// Weld normals of vertices whose Euclidean position distance is <= positionEpsilon
// and whose incoming normals lie within maxAngleDegrees.
// If positionEpsilon <= 0.0f, delegates to WeldVertexNormalsExact.
// Returns the number of changed normals, or -1 if maxAngleDegrees is not in (0, 180).
int WeldVertexNormals(const WeldVertex* verts,
					  int count,
					  float maxAngleDegrees,
					  float positionEpsilon);

} // namespace df3asset

#endif // DF3_ASSET_NORMAL_WELD_H
