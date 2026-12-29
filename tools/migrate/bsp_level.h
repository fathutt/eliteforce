/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_BSP_LEVEL_H
#define DF3_TOOLS_MIGRATE_BSP_LEVEL_H

// One-time retail RBSP -> DF3 level source (level/src/<map>/) + transitional
// light file (light/<map>.dfl) exporter (FMT-03/04/06).
// Lives strictly inside throwaway tools/migrate/, never in df3convert or engine.

#include "src/asset/dfl.h"
#include "tools/convert/level_src.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace df3migrate
{

constexpr float kEf1ToEf2Scale = 1.45f;

namespace scale_detail
{

inline std::string LowerAscii(std::string s)
{
	for (char& c : s)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}

inline std::string FormatFloat(double v)
{
	if (std::fabs(v) < 1e-6)
		v = 0.0;
	char buf[64];
	std::snprintf(buf, sizeof(buf), "%.6g", v);
	return buf;
}

inline bool ScaleVec3String(const std::string& in, double scale, std::string& out)
{
	double x = 0.0, y = 0.0, z = 0.0;
	if (std::sscanf(in.c_str(), "%lf %lf %lf", &x, &y, &z) != 3)
		return false;
	out = FormatFloat(x * scale) + " " + FormatFloat(y * scale) + " " + FormatFloat(z * scale);
	return true;
}

inline bool ScaleFloatString(const std::string& in, double scale, std::string& out)
{
	char* end = nullptr;
	const double v = std::strtod(in.c_str(), &end);
	if (!end || end == in.c_str() || !std::isfinite(v))
		return false;
	out = FormatFloat(v * scale);
	return true;
}

inline std::string ScaleEntitiesText(const std::string& text, float scale)
{
	if (text.empty())
		return text;

	size_t i = 0;
	const size_t n = text.size();
	auto skipWs = [&]() {
		while (i < n)
		{
			while (i < n && std::isspace(static_cast<unsigned char>(text[i])))
				++i;
			if (i + 1 < n && text[i] == '/' && text[i + 1] == '/')
			{
				while (i < n && text[i] != '\n')
					++i;
				continue;
			}
			break;
		}
	};
	auto readTok = [&](std::string& tok) -> bool {
		skipWs();
		if (i >= n)
			return false;
		if (text[i] == '"')
		{
			++i;
			tok.clear();
			while (i < n && text[i] != '"')
			{
				if (text[i] == '\\' && i + 1 < n)
					++i;
				tok.push_back(text[i++]);
			}
			if (i < n && text[i] == '"')
				++i;
			return true;
		}
		if (text[i] == '{' || text[i] == '}')
		{
			tok.assign(1, text[i++]);
			return true;
		}
		const size_t s = i;
		while (i < n && !std::isspace(static_cast<unsigned char>(text[i])) &&
			   text[i] != '{' && text[i] != '}')
			++i;
		tok.assign(text.data() + s, i - s);
		return true;
	};

	std::ostringstream os;
	std::string tok;
	while (readTok(tok))
	{
		if (tok != "{")
			continue;
		std::vector<std::pair<std::string, std::string>> pairs;
		std::string cn;
		while (readTok(tok) && tok != "}")
		{
			std::string val;
			if (!readTok(val))
				break;
			if (LowerAscii(tok) == "classname")
				cn = LowerAscii(val);
			pairs.emplace_back(std::move(tok), std::move(val));
		}

		const bool isDoor = (cn == "func_door");
		const bool isLinearMover = (cn == "func_door" || cn == "func_plat" || cn == "func_train");
		const bool isWorld = (cn == "worldspawn");
		bool hasLip = false;

		for (auto& kv : pairs)
		{
			const std::string lk = LowerAscii(kv.first);
			if (lk == "origin" || lk == "mins" || lk == "maxs")
			{
				std::string scaled;
				if (ScaleVec3String(kv.second, (double)scale, scaled))
					kv.second = std::move(scaled);
			}
			else if (isLinearMover && (lk == "lip" || lk == "height" || lk == "speed"))
			{
				if (lk == "lip")
					hasLip = true;
				std::string scaled;
				if (ScaleFloatString(kv.second, (double)scale, scaled))
					kv.second = std::move(scaled);
			}
			else if (isWorld && lk == "distancecull")
			{
				std::string scaled;
				if (ScaleFloatString(kv.second, (double)scale, scaled))
					kv.second = std::move(scaled);
			}
		}

		if (isDoor && !hasLip)
			pairs.emplace_back("lip", std::to_string(std::lround(8.0 * (double)scale)));

		os << "{\n";
		for (const auto& kv : pairs)
			os << "\"" << kv.first << "\" \"" << kv.second << "\"\n";
		os << "}\n";
	}
	return os.str();
}

} // namespace scale_detail

// SCALE-01: Uniformly scale a LevelSource (geometry, collision, lights, entities).
inline bool ScaleLevelSource(df3convert::LevelSource& src, float scale)
{
	if (!std::isfinite(scale) || scale <= 0.0f)
		return false;
	if (std::fabs(scale - 1.0f) <= 1e-6f)
		return true;

	for (int a = 0; a < 3; ++a)
	{
		src.info.boundsMin[a] *= scale;
		src.info.boundsMax[a] *= scale;
	}
	if (src.info.distanceCull > 0.0f)
		src.info.distanceCull *= scale;

	for (auto& m : src.models)
	{
		for (int a = 0; a < 3; ++a)
		{
			m.mins[a] *= scale;
			m.maxs[a] *= scale;
		}
	}
	for (auto& r : src.regions)
	{
		for (int a = 0; a < 3; ++a)
		{
			r.mins[a] *= scale;
			r.maxs[a] *= scale;
		}
	}
	for (auto& c : src.areaCells)
	{
		for (int a = 0; a < 3; ++a)
		{
			c.mins[a] *= scale;
			c.maxs[a] *= scale;
		}
	}
	for (auto& f : src.fogs)
	{
		for (int a = 0; a < 3; ++a)
		{
			f.mins[a] *= scale;
			f.maxs[a] *= scale;
		}
		if (f.hasSurface)
			f.surfacePlane[3] *= scale;
		if (f.depthForOpaque > 0.0f)
			f.depthForOpaque *= scale;
	}
	for (auto& fl : src.flares)
	{
		for (int a = 0; a < 3; ++a)
			fl.origin[a] *= scale;
	}
	for (auto& im : src.instances.models)
	{
		for (int a = 0; a < 3; ++a)
		{
			im.boundsMin[a] *= scale;
			im.boundsMax[a] *= scale;
		}
		for (int l = 0; l < 4; ++l)
			im.lodDistances[l] *= scale;
	}
	for (auto& inst : src.instances.instances)
	{
		inst.transform[3] *= scale;
		inst.transform[7] *= scale;
		inst.transform[11] *= scale;
		inst.cullRadius *= scale;
		if (inst.maxDist > 0.0f)
			inst.maxDist *= scale;
	}
	for (auto& bn : src.instances.bvh)
	{
		for (int a = 0; a < 3; ++a)
		{
			bn.mins[a] *= scale;
			bn.maxs[a] *= scale;
		}
	}
	for (auto& mesh : src.meshes)
	{
		for (float& p : mesh.positions)
			p *= scale;
	}
	for (auto& mesh : src.collisionMeshes)
	{
		for (float& p : mesh.positions)
			p *= scale;
	}
	for (auto& cm : src.extraColMeshes)
	{
		for (float& v : cm.vertices)
			v *= scale;
	}
	for (auto& pl : src.planes)
		pl.dist *= scale;
	for (auto& b : src.brushes)
	{
		for (int a = 0; a < 3; ++a)
		{
			b.mins[a] *= scale;
			b.maxs[a] *= scale;
		}
	}

	const float invSqScale = scale * scale;
	for (auto& lt : src.lights)
	{
		for (int a = 0; a < 3; ++a)
			lt.position[a] *= scale;
		if (lt.range > 0.0f)
			lt.range *= scale;
		if (lt.type != dfw::LightType::Directional)
			lt.intensity *= invSqScale;
	}

	src.entities = scale_detail::ScaleEntitiesText(src.entities, scale);
	return true;
}

struct BspExtractStats
{
	uint32_t materials = 0;
	uint32_t models = 0;
	uint32_t planarMeshes = 0;
	uint32_t patches = 0;
	uint32_t flares = 0;
	uint32_t brushes = 0;
	uint32_t skippedNotex = 0;
	uint32_t fogs = 0;
	uint32_t lightmapPages = 0;
	uint32_t lightGridCells = 0;
};

// Parse a retail RBSP buffer into a DF3 LevelSource (ready for WriteLevelSourceDir
// or df3convert::CompileLevel) and an optional transitional dfl::LightFile
// (caller sets outLight->geometryHash after compiling the .dfw).
// By default (discardRetailLight=true, owner decision 08.12): Bezier patches are
// baked once into scene.glb meshes, textures/radiant/notex faces are stripped,
// and legacy Q3 lightmap UV1 / _minlight vertex colors are discarded for clean
// Blender UV1 + HDR baking.
bool ExtractBspToLevelSource(const uint8_t* data,
							 size_t size,
							 df3convert::LevelSource& outSrc,
							 dfl::LightFile* outLight,
							 BspExtractStats* stats,
							 std::string& err,
							 bool discardRetailLight = true);

// SKY-09 / FMT-19: populate dfw::SkyData (cubemap, cloudHeight, sunDir, sunColor) from
// concatenated retail .shader text matching sky.skyMaterial. Remaps legacy
// incomplete single-face starfields (textures/skies/stars) to DF3's 6-face
// starfield cubemap (texture/stars). When outLights is non-null and !noShaderSun,
// emits the calibrated linear-HDR Directional sun (q3map_sun * 0.025) into LITS.
// Returns true if the sky block was found.
bool PopulateSkyFromShaderText(const std::string& shaderText,
							   dfw::SkyData& sky,
							   std::vector<dfw::Light>* outLights = nullptr,
							   bool noShaderSun = false);

// FMT-19: parse Q3 "classname" "light" entities (including _color 0..255 normalization,
// sRGB->linear, 0.28x linear-HDR calibration, target spotlights, and suppression of
// giant fake-sky fill lights when sky or directional sun is present) into typed LITS.
// Returns true if worldspawn set _noshadersun 1.
bool ExtractQ3LightsToLits(const std::string& entitiesText,
						   bool hasSky,
						   std::vector<dfw::Light>& outLights);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_BSP_LEVEL_H
