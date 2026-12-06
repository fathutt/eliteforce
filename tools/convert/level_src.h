/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_CONVERT_LEVEL_SRC_H
#define DF3_TOOLS_CONVERT_LEVEL_SRC_H

// Multi-file single-owner level source layout (data/<id>/level/src/<map>/):
//   level.src      metadata, materials, models, regions, areas, portals, vis, sky, fogs, flares
//   entities.src   raw UTF-8 entity list
//   scene.glb      render geometry (glTF 2.0, editable in Blender out of the box)
//   patches.src    Bezier patch control grids (tessellated offline by df3convert, FMT-04)
//   collision.src  separate convex brush hulls + legacy text colmeshes (GEO-09)
//   collision.glb  optional Blender-authored collision meshes (glTF 2.0, GEO-09)

#include "src/asset/dfw.h"
#include "tools/convert/glb_io.h"
#include "tools/convert/patch_tess.h"

#include <cstdint>
#include <string>
#include <vector>

namespace df3convert
{

struct ModelBrushRange
{
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	uint32_t firstBrush = 0;
	uint32_t brushCount = 0;
	uint32_t contents = 0;
};

struct AuthoredColMesh
{
	uint32_t modelIdx = 0;
	uint32_t contentFlags = 0;
	uint32_t surfaceFlags = 0;
	uint32_t materialIdx = 0;
	std::vector<float> vertices;
	std::vector<uint32_t> indices;
};

struct LevelSource
{
	dfw::Info info;
	std::vector<dfw::Material> materials;
	std::vector<ModelBrushRange> models; // model 0 = world, 1..N = inline submodels *1..*N
	std::vector<dfw::Region> regions;
	uint32_t areaCount = 0;
	std::vector<dfw::AreaCell> areaCells;
	std::vector<dfw::Portal> portals;
	dfw::VisData vis;
	bool hasSky = false;
	dfw::SkyData sky;
	std::vector<dfw::FogVolume> fogs;
	int32_t globalFog = -1;
	std::vector<dfw::Flare> flares;

	std::string entities;
	std::vector<SceneMesh> meshes;
	std::vector<PatchInput> patches;

	std::vector<dfw::ColPlane> planes;
	std::vector<dfw::ColBrushSide> brushSides;
	std::vector<dfw::ColBrush> brushes;
	std::vector<AuthoredColMesh> extraColMeshes;
	std::vector<SceneMesh> collisionMeshes; // optional collision.glb (GEO-09)
};

bool WriteLevelSourceDir(const std::string& dir, const LevelSource& src, std::string& err);
bool ReadLevelSourceDir(const std::string& dir, LevelSource& out, std::string& err, uint64_t* outSourceHash = nullptr);

} // namespace df3convert

#endif // DF3_TOOLS_CONVERT_LEVEL_SRC_H
