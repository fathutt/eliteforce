/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_CONVERT_FLOORPLAN_BUILD_H
#define DF3_TOOLS_CONVERT_FLOORPLAN_BUILD_H

// Offline 2D floorplan generator from NAV-01 Detour navmesh and/or dfw::ColMesh (MAP-01).

#include "DetourNavMesh.h"
#include "src/asset/dfmap.h"
#include "src/asset/dfw.h"

#include <cstdint>
#include <string>

namespace df3convert
{

enum class FloorplanMode
{
	Mode2D = 0,
	Mode3D = 1,
};

struct FloorplanBuildOptions
{
	float floorGapZ = 160.0f;		// vertical gap that separates distinct floor layers (units)
	uint32_t maxFloors = 32u;		// cap on generated floor layers (HUB-02 multi-deck ships)
	float minWalkableNz = 0.70f;	// ColMesh fallback normal-Z floor threshold
	float vertexSnap = 0.5f;		// vertex quantization cell size (units)
	FloorplanMode mode = FloorplanMode::Mode3D;
	bool includeSilhouette = true;	// emit exterior silhouette wireframe edges in 3D mode
	uint32_t maxSilhouetteEdges = 800u;
};

struct FloorplanBuildStats
{
	uint32_t sourceNavPolys = 0;
	uint32_t sourceColTris = 0;
	uint32_t floors = 0;
	uint32_t verts = 0;
	uint32_t tris = 0;
	uint32_t edges = 0;
	uint32_t markers = 0;
	bool usedNavMesh = false;
};

bool BuildFloorplanFromWorld(const dfw::World& world,
							 const dtNavMesh* navMesh,
							 const FloorplanBuildOptions& opt,
							 dfmap::Floorplan& outPlan,
							 FloorplanBuildStats* stats,
							 std::string& err);

} // namespace df3convert

#endif // DF3_TOOLS_CONVERT_FLOORPLAN_BUILD_H
