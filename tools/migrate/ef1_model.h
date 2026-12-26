/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_EF1_MODEL_H
#define DF3_TOOLS_MIGRATE_EF1_MODEL_H

// EF1 retail model migration (.md3 props/weapons + Raven RDM5 v2 .mdr skeletal
// characters/enemies/bosses -> DF3 .dfo 2.0 + .dfscript + DF3C v2 clips).

#include "tools/migrate/migrate.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace df3migrate
{

struct MdrWeight
{
	int32_t boneIndex = 0;
	float weight = 0.0f;
	float offset[3] = { 0.0f, 0.0f, 0.0f };
};

struct MdrVertex
{
	float normal[3] = { 0.0f, 0.0f, 1.0f };
	float uv[2] = { 0.0f, 0.0f };
	std::vector<MdrWeight> weights;
};

struct MdrSurface
{
	std::string name;
	std::string shader;
	std::vector<MdrVertex> verts;
	std::vector<uint32_t> indices;
};

struct MdrTag
{
	int32_t boneIndex = -1;
	std::string name;
};

struct MdrBoneMatrix
{
	// Row-major 3x4 affine matrix: p_model = R * offset + t.
	float m[3][4] = {
		{ 1.0f, 0.0f, 0.0f, 0.0f },
		{ 0.0f, 1.0f, 0.0f, 0.0f },
		{ 0.0f, 0.0f, 1.0f, 0.0f },
	};
};

struct ParsedMdr
{
	std::string name;
	int32_t numFrames = 0;
	int32_t numBones = 0;
	// [frame * numBones + bone]
	std::vector<MdrBoneMatrix> frameBones;
	std::vector<MdrSurface> surfaces;
	std::vector<MdrTag> tags;
};

// Parse a Raven RDM5 v2 skeletal .mdr binary into LOD 0 surfaces, bone matrices, and tags.
bool ParseEf1Mdr(const uint8_t* data, size_t size, ParsedMdr& out, std::string& err);

struct Ef1ModelConvertOptions
{
	bool validate = true;
	bool skipTextures = false;
	bool quiet = false;
};

struct Ef1ModelConvertStats
{
	uint32_t md3Converted = 0;
	uint32_t md3Failed = 0;
	uint32_t npcConverted = 0;
	uint32_t npcFailed = 0;
	uint32_t clipsWritten = 0;
	uint32_t texturesWritten = 0;
	uint32_t dfmWritten = 0;
	std::vector<std::string> sampleFailures;
};

// Convert all EF1 .md3 props/boltons/weapons/chunks and all unique EF1 NPC/enemy/boss
// skeletal characters (.mdr + head.md3 + .skin + animation.cfg) into DF3 .dfo 2.0 + .dfscript.
bool ConvertEf1AllModels(const Game& g,
						 const std::string& outDataDir,
						 const Ef1ModelConvertOptions& opt,
						 Ef1ModelConvertStats& stats,
						 std::string& err);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_EF1_MODEL_H
