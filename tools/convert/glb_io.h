/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_CONVERT_GLB_IO_H
#define DF3_TOOLS_CONVERT_GLB_IO_H

// Minimal, zero-dependency glTF 2.0 (.glb) writer and reader for DF3 level
// render geometry (level/src/<map>/scene.glb, owner decision 06.12.2026).

#include "src/asset/dfw.h"

#include <cstdint>
#include <string>
#include <vector>

namespace df3convert
{

constexpr float kMetresPerUnit = 0.0254f;

struct SceneMesh
{
	std::string name;
	std::string material; // lowercase stem without extension
	uint32_t modelIdx = 0;
	uint32_t regionIdx = 0;
	uint32_t attrBits = 0;
	uint32_t surfaceFlags = 0;
	uint32_t contentFlags = 0; // optional df3_cflags (used by collision.glb, GEO-09)
	int32_t fogNum = -1;
	int16_t lightmapNum = dfw::kLightmapNone;

	// Stored in DF3 engine frame (units, Z up, CW winding) in memory; converted
	// to/from glTF metres (+Y up, CCW) automatically on Write/Read.
	std::vector<float> positions; // 3 * V
	std::vector<float> normals;   // 3 * V
	std::vector<float> uv0;       // 2 * V
	std::vector<float> uv1;       // 2 * V (kAttrUv1)
	std::vector<float> uv2;       // 2 * V (kAttrUv2, FMT-06)
	std::vector<uint8_t> colors;  // 4 * V (kAttrColor)
	std::vector<float> tangents;  // 4 * V (kAttrTangent)
	std::vector<uint32_t> indices;
};

bool WriteSceneGlb(const std::string& path,
				   const std::vector<SceneMesh>& meshes,
				   std::string& err,
				   const std::vector<dfw::Light>* lights = nullptr);
bool WriteSceneGlbBytes(const std::vector<SceneMesh>& meshes,
						std::vector<uint8_t>& out,
						std::string& err,
						const std::vector<dfw::Light>* lights = nullptr);

bool ReadSceneGlb(const std::string& path,
				  std::vector<SceneMesh>& outMeshes,
				  std::string& err,
				  std::vector<dfw::Light>* outLights = nullptr);
bool ReadSceneGlbBytes(const uint8_t* data,
					   size_t size,
					   std::vector<SceneMesh>& outMeshes,
					   std::string& err,
					   std::vector<dfw::Light>* outLights = nullptr);

} // namespace df3convert

#endif // DF3_TOOLS_CONVERT_GLB_IO_H
