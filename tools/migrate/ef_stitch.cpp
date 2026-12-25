/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "tools/migrate/ef_stitch.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <map>
#include <sstream>
#include <unordered_map>

namespace df3migrate
{
namespace
{

std::string Lower(std::string s)
{
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	return s;
}

std::string CleanMapKey(const std::string& raw)
{
	std::string s = Lower(raw);
	if (s.rfind("maps/", 0) == 0) s.erase(0, 5);
	const size_t dollar = s.find('$');
	if (dollar != std::string::npos) s.erase(dollar);
	if (s.size() > 4 && (s.substr(s.size() - 4) == ".bsp" || s.substr(s.size() - 4) == ".dfw"))
		s.erase(s.size() - 4);
	return s;
}

struct EntKV
{
	std::vector<std::pair<std::string, std::string>> pairs;

	std::string Get(const std::string& k) const
	{
		const std::string lk = Lower(k);
		for (const auto& kv : pairs)
			if (Lower(kv.first) == lk) return kv.second;
		return {};
	}
	bool Has(const std::string& k) const
	{
		const std::string lk = Lower(k);
		for (const auto& kv : pairs)
			if (Lower(kv.first) == lk) return true;
		return false;
	}
	void Set(const std::string& k, const std::string& v)
	{
		const std::string lk = Lower(k);
		for (auto& kv : pairs)
		{
			if (Lower(kv.first) == lk)
			{
				kv.second = v;
				return;
			}
		}
		pairs.emplace_back(k, v);
	}
	void Erase(const std::string& k)
	{
		const std::string lk = Lower(k);
		pairs.erase(std::remove_if(pairs.begin(), pairs.end(),
								   [&](const auto& kv) { return Lower(kv.first) == lk; }),
					pairs.end());
	}
};

std::vector<EntKV> ParseEnts(const std::string& src)
{
	std::vector<EntKV> out;
	size_t p = 0;
	const size_t n = src.size();
	auto readTok = [&](std::string& tok) -> bool {
		while (p < n && (src[p] == ' ' || src[p] == '\t' || src[p] == '\r' || src[p] == '\n')) ++p;
		if (p >= n) return false;
		if (src[p] == '"')
		{
			++p;
			const size_t s = p;
			while (p < n && src[p] != '"') ++p;
			tok.assign(src.data() + s, p - s);
			if (p < n) ++p;
			return true;
		}
		const size_t s = p;
		while (p < n && src[p] != ' ' && src[p] != '\t' && src[p] != '\r' && src[p] != '\n') ++p;
		tok.assign(src.data() + s, p - s);
		return true;
	};
	std::string tok;
	while (readTok(tok))
	{
		if (tok != "{") continue;
		EntKV e;
		while (readTok(tok) && tok != "}")
		{
			std::string val;
			if (!readTok(val)) break;
			e.pairs.emplace_back(tok, val);
		}
		out.push_back(std::move(e));
	}
	return out;
}

void EmitEnt(std::ostringstream& os, const EntKV& e)
{
	os << "{\n";
	for (const auto& kv : e.pairs)
		os << "\"" << kv.first << "\" \"" << kv.second << "\"\n";
	os << "}\n";
}

std::string ShiftVec3Str(const std::string& s, const float off[3])
{
	double x = 0, y = 0, z = 0;
	if (std::sscanf(s.c_str(), "%lf %lf %lf", &x, &y, &z) != 3)
		return s;
	char buf[128];
	std::snprintf(buf, sizeof(buf), "%.6g %.6g %.6g", x + off[0], y + off[1], z + off[2]);
	return buf;
}

void ComputeBounds(const df3convert::LevelSource& src, float mins[3], float maxs[3])
{
	if (!src.models.empty())
	{
		for (int a = 0; a < 3; ++a)
		{
			mins[a] = src.models[0].mins[a];
			maxs[a] = src.models[0].maxs[a];
		}
		if (maxs[0] > mins[0])
			return;
	}
	for (int a = 0; a < 3; ++a)
	{
		mins[a] = std::numeric_limits<float>::max();
		maxs[a] = -std::numeric_limits<float>::max();
	}
	for (const auto& m : src.meshes)
	{
		for (size_t i = 0; i + 2 < m.positions.size(); i += 3)
		{
			for (int a = 0; a < 3; ++a)
			{
				mins[a] = std::min(mins[a], m.positions[i + a]);
				maxs[a] = std::max(maxs[a], m.positions[i + a]);
			}
		}
	}
	if (mins[0] > maxs[0])
	{
		for (int a = 0; a < 3; ++a) { mins[a] = -64.0f; maxs[a] = 64.0f; }
	}
}

} // namespace

bool StitchLevelSources(const std::vector<StitchPart>& parts,
						df3convert::LevelSource& out,
						StitchStats* stats,
						std::string& err)
{
	out = df3convert::LevelSource{};
	if (stats) *stats = StitchStats{};
	err.clear();

	if (parts.empty())
	{
		err = "StitchLevelSources: no input parts";
		return false;
	}

	// Build mapName -> part index table so internal trigger_changelevel links become seamless.
	std::unordered_map<std::string, size_t> partByMap;
	for (size_t i = 0; i < parts.size(); ++i)
		partByMap[CleanMapKey(parts[i].mapName)] = i;

	// Compute non-overlapping world offsets for each part.
	std::vector<std::array<float, 3>> offsets(parts.size(), { 0.0f, 0.0f, 0.0f });
	float runningMaxX = -std::numeric_limits<float>::max();
	for (size_t i = 0; i < parts.size(); ++i)
	{
		float bmin[3], bmax[3];
		ComputeBounds(parts[i].src, bmin, bmax);
		if (i == 0)
		{
			if (parts[i].hasExplicitOffset)
				offsets[0] = { parts[i].offset[0], parts[i].offset[1], parts[i].offset[2] };
			runningMaxX = bmax[0] + offsets[0][0];
		}
		else if (parts[i].hasExplicitOffset)
		{
			offsets[i] = { parts[i].offset[0], parts[i].offset[1], parts[i].offset[2] };
			runningMaxX = std::max(runningMaxX, bmax[0] + offsets[i][0]);
		}
		else
		{
			const float dx = (runningMaxX + 512.0f) - bmin[0];
			offsets[i] = { dx, 0.0f, 0.0f };
			runningMaxX = bmax[0] + dx;
		}
	}

	out.info = parts[0].src.info;
	// World model 0 holds the combined static world bounds & brushes.
	df3convert::ModelBrushRange worldModel;
	for (int a = 0; a < 3; ++a)
	{
		worldModel.mins[a] = std::numeric_limits<float>::max();
		worldModel.maxs[a] = -std::numeric_limits<float>::max();
	}
	out.models.push_back(worldModel);

	std::unordered_map<std::string, uint32_t> matLookup;
	std::ostringstream entOut;
	uint32_t areaBase = 0;
	uint32_t clusterBase = 0;

	// Pass 1: accumulate world brushes first so model 0's [firstBrush, brushCount) is contiguous.
	std::vector<std::vector<uint32_t>> matRemap(parts.size());
	std::vector<uint32_t> planeBases(parts.size(), 0);
	std::vector<uint32_t> sideBases(parts.size(), 0);

	for (size_t pi = 0; pi < parts.size(); ++pi)
	{
		const auto& src = parts[pi].src;
		const float* off = offsets[pi].data();

		matRemap[pi].resize(src.materials.size());
		for (size_t mi = 0; mi < src.materials.size(); ++mi)
		{
			const std::string key = Lower(src.materials[mi].name);
			auto it = matLookup.find(key);
			if (it == matLookup.end())
			{
				const uint32_t idx = (uint32_t)out.materials.size();
				matLookup[key] = idx;
				out.materials.push_back(src.materials[mi]);
				matRemap[pi][mi] = idx;
			}
			else
			{
				matRemap[pi][mi] = it->second;
			}
		}

		planeBases[pi] = (uint32_t)out.planes.size();
		for (auto pl : src.planes)
		{
			pl.dist += pl.normal[0] * off[0] + pl.normal[1] * off[1] + pl.normal[2] * off[2];
			out.planes.push_back(pl);
		}

		sideBases[pi] = (uint32_t)out.brushSides.size();
		for (auto bs : src.brushSides)
		{
			bs.planeNum += planeBases[pi];
			if (bs.materialIdx < matRemap[pi].size())
				bs.materialIdx = matRemap[pi][bs.materialIdx];
			out.brushSides.push_back(bs);
		}

		// Append world model 0's brushes for this part.
		if (!src.models.empty())
		{
			const auto& wm = src.models[0];
			for (uint32_t bi = 0; bi < wm.brushCount && (wm.firstBrush + bi) < src.brushes.size(); ++bi)
			{
				auto b = src.brushes[wm.firstBrush + bi];
				b.firstSide += sideBases[pi];
				for (int a = 0; a < 3; ++a)
				{
					b.mins[a] += off[a];
					b.maxs[a] += off[a];
				}
				out.brushes.push_back(b);
			}
			out.models[0].contents |= wm.contents;
			for (int a = 0; a < 3; ++a)
			{
				out.models[0].mins[a] = std::min(out.models[0].mins[a], wm.mins[a] + off[a]);
				out.models[0].maxs[a] = std::max(out.models[0].maxs[a], wm.maxs[a] + off[a]);
			}
		}
	}
	out.models[0].firstBrush = 0;
	out.models[0].brushCount = (uint32_t)out.brushes.size();

	// Pass 2: inline submodels (*1..*N), meshes, lights, fogs, areas, and entities.
	uint32_t seamlessLinks = 0;
	for (size_t pi = 0; pi < parts.size(); ++pi)
	{
		const auto& src = parts[pi].src;
		const float* off = offsets[pi].data();
		const uint32_t subModelOffset = (uint32_t)out.models.size() - 1u;
		const uint32_t fogBase = (uint32_t)out.fogs.size();

		if (!out.hasSky && src.hasSky)
		{
			out.hasSky = true;
			out.sky = src.sky;
		}

		for (size_t mi = 1; mi < src.models.size(); ++mi)
		{
			auto m = src.models[mi];
			const uint32_t newFirstBrush = (uint32_t)out.brushes.size();
			for (uint32_t bi = 0; bi < m.brushCount && (m.firstBrush + bi) < src.brushes.size(); ++bi)
			{
				auto b = src.brushes[m.firstBrush + bi];
				b.firstSide += sideBases[pi];
				for (int a = 0; a < 3; ++a)
				{
					b.mins[a] += off[a];
					b.maxs[a] += off[a];
				}
				out.brushes.push_back(b);
			}
			m.firstBrush = newFirstBrush;
			for (int a = 0; a < 3; ++a)
			{
				m.mins[a] += off[a];
				m.maxs[a] += off[a];
			}
			out.models.push_back(m);
		}

		for (auto mesh : src.meshes)
		{
			mesh.name = "p" + std::to_string(pi) + "_" + mesh.name;
			if (mesh.modelIdx > 0)
				mesh.modelIdx += subModelOffset;
			if (mesh.fogNum >= 0)
				mesh.fogNum += (int32_t)fogBase;
			// Discard retail baked lightmap page numbers across stitched maps; LGT-01 re-bakes clean .dfl.
			mesh.lightmapNum = dfw::kLightmapNone;
			for (size_t vi = 0; vi + 2 < mesh.positions.size(); vi += 3)
			{
				mesh.positions[vi + 0] += off[0];
				mesh.positions[vi + 1] += off[1];
				mesh.positions[vi + 2] += off[2];
			}
			out.meshes.push_back(std::move(mesh));
		}

		for (auto cm : src.extraColMeshes)
		{
			if (cm.modelIdx > 0) cm.modelIdx += subModelOffset;
			if (cm.materialIdx < matRemap[pi].size()) cm.materialIdx = matRemap[pi][cm.materialIdx];
			for (size_t vi = 0; vi + 2 < cm.vertices.size(); vi += 3)
			{
				cm.vertices[vi + 0] += off[0];
				cm.vertices[vi + 1] += off[1];
				cm.vertices[vi + 2] += off[2];
			}
			out.extraColMeshes.push_back(std::move(cm));
		}

		for (auto l : src.lights)
		{
			l.position[0] += off[0];
			l.position[1] += off[1];
			l.position[2] += off[2];
			out.lights.push_back(l);
		}

		for (auto f : src.fogs)
		{
			for (int a = 0; a < 3; ++a)
			{
				f.mins[a] += off[a];
				f.maxs[a] += off[a];
			}
			out.fogs.push_back(std::move(f));
		}

		uint32_t maxArea = 0;
		uint32_t maxCluster = 0;
		for (auto ac : src.areaCells)
		{
			for (int a = 0; a < 3; ++a)
			{
				ac.mins[a] += off[a];
				ac.maxs[a] += off[a];
			}
			if (ac.area >= 0)
			{
				maxArea = std::max(maxArea, (uint32_t)ac.area);
				ac.area += (int32_t)areaBase;
			}
			if (ac.cluster >= 0)
			{
				maxCluster = std::max(maxCluster, (uint32_t)ac.cluster);
				ac.cluster += (int32_t)clusterBase;
			}
			out.areaCells.push_back(ac);
		}
		areaBase += maxArea + 1u;
		clusterBase += maxCluster + 1u;

		// Entities: keep worldspawn/start from part 0; prefix names and rewrite internal changelevels.
		const std::string prefix = (pi == 0) ? "" : ("s" + std::to_string(pi) + "_");
		bool emittedSectionSpawn = false;
		const auto ents = ParseEnts(src.entities);
		for (auto e : ents)
		{
			const std::string cn = Lower(e.Get("classname"));
			if (cn.empty()) continue;
			if (cn == "worldspawn")
			{
				if (pi == 0) EmitEnt(entOut, e);
				continue;
			}
			if (e.Has("origin"))
				e.Set("origin", ShiftVec3Str(e.Get("origin"), off));
			const std::string mdl = e.Get("model");
			if (mdl.size() >= 2 && mdl[0] == '*')
			{
				const long idx = std::strtol(mdl.c_str() + 1, nullptr, 10);
				if (idx > 0)
					e.Set("model", "*" + std::to_string(idx + (long)subModelOffset));
			}
			if (!prefix.empty())
			{
				if (e.Has("targetname")) e.Set("targetname", prefix + e.Get("targetname"));
				if (e.Has("target")) e.Set("target", prefix + e.Get("target"));
			}
			if (cn == "info_player_start" && pi > 0)
			{
				// Convert secondary part's player start into a seamless arrival destination.
				e.Set("classname", "script_origin");
				if (!emittedSectionSpawn)
				{
					e.Set("targetname", "s" + std::to_string(pi) + "_entry_spawn");
					emittedSectionSpawn = true;
				}
				EmitEnt(entOut, e);
				continue;
			}
			if (cn == "trigger_changelevel" || cn == "target_level_change")
			{
				const std::string dest = CleanMapKey(e.Has("map") ? e.Get("map") : e.Get("mapname"));
				auto it = partByMap.find(dest);
				if (it != partByMap.end() && it->second != pi)
				{
					// Internal boundary between stitched parts -> seamless teleport destination.
					e.Set("classname", "trigger_relay");
					e.Set("target", "s" + std::to_string(it->second) + "_entry_spawn");
					e.Erase("map");
					e.Erase("mapname");
					seamlessLinks++;
				}
			}
			EmitEnt(entOut, e);
		}
	}

	out.areaCount = std::max<uint32_t>(1u, areaBase);
	out.entities = entOut.str();
	// Combined vis is cleared so renderer uses frustum culling cleanly across stitched sections.
	out.vis = dfw::VisData{};

	if (stats)
	{
		stats->partsMerged = (uint32_t)parts.size();
		stats->totalMeshes = (uint32_t)out.meshes.size();
		stats->totalModels = (uint32_t)out.models.size();
		stats->totalBrushes = (uint32_t)out.brushes.size();
		stats->seamlessLinks = seamlessLinks;
	}
	return true;
}

} // namespace df3migrate
