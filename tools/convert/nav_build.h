/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_CONVERT_NAV_BUILD_H
#define DF3_TOOLS_CONVERT_NAV_BUILD_H

// Offline Recast navmesh builder from dfw::World collision geometry (NAV-03).
// Consumes world model 0 dfw::ColMesh triangles and solid dfw::ColBrush volumes
// (excluding moving submodels models[1..]) and emits a tiled dtNavMesh ready
// for dfnav::Write().

#include "DetourNavMesh.h"
#include "src/asset/dfw.h"

#include <cstdint>
#include <string>

namespace df3convert
{

constexpr uint16_t kNavPolyFlagWalk = 0x01;
constexpr uint16_t kNavPolyFlagCrawl = 0x02;
constexpr uint16_t kNavPolyFlagLadder = 0x04;
constexpr uint8_t kNavPolyAreaGround = 0;
constexpr uint8_t DFNAV_AREA_CRAWL = 1;
constexpr uint8_t kNavPolyAreaCrawl = DFNAV_AREA_CRAWL;
constexpr uint8_t kNavPolyAreaLadder = 2;

struct NavBuildOptions
{
	// Tuned for DF3 humanoid NPCs (radius 15u, height 64u, step 18u, slope 45.6 deg).
	float cellSize = 6.0f;
	float cellHeight = 4.0f;
	float agentHeight = 64.0f;
	float crawlAgentHeight = 46.0f; // crouch/crawl Jefferies tube clearance (crouchMaxZ=49)
	float agentRadius = 12.0f;
	float agentMaxClimb = 20.0f;
	float agentMaxSlope = 46.0f;
	int tileSize = 64; // cells per tile side (64 * 6u = 384u)
	float regionMinSize = 8.0f;
	float regionMergeSize = 20.0f;
	float edgeMaxLen = 128.0f;
	float edgeMaxError = 1.3f;
	float detailSampleDist = 36.0f;
	float detailSampleMaxError = 4.0f;
	bool enableCrawlZones = true;
	bool enableLadderLinks = true;
};

struct NavBuildStats
{
	uint32_t inputBrushes = 0;
	uint32_t inputColMeshes = 0;
	uint32_t inputTriangles = 0;
	uint32_t tileGridX = 0;
	uint32_t tileGridY = 0;
	uint32_t builtTiles = 0;
	uint32_t totalPolys = 0;
	uint32_t crawlPolys = 0;
	uint32_t ladderLinks = 0;
	uint32_t totalVerts = 0;
};

bool BuildNavMeshFromWorld(const dfw::World& world,
						   const NavBuildOptions& opt,
						   dtNavMesh& outMesh,
						   NavBuildStats* stats,
						   std::string& err);

} // namespace df3convert

#endif // DF3_TOOLS_CONVERT_NAV_BUILD_H
