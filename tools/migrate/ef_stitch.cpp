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

#include "src/core/surfaceflags.h"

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

constexpr float kPartPad = 512.0f;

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
	if (s.rfind("level/", 0) == 0) s.erase(0, 6);
	const size_t dollar = s.find('$');
	if (dollar != std::string::npos) s.erase(dollar);
	if (s.size() > 4 && (s.substr(s.size() - 4) == ".bsp" || s.substr(s.size() - 4) == ".dfw"))
		s.erase(s.size() - 4);
	return s;
}

// Targetname-safe map identifier matching TriggerChangeLevel::ChangeLevel ("tour/deck05" -> "tour_deck05").
std::string StitchMapId(const std::string& raw)
{
	std::string s = CleanMapKey(raw);
	for (char& c : s)
	{
		if (c == '/' || c == '\\' || c == '-' || c == ' ')
			c = '_';
	}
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

bool ParseVec3(const std::string& s, float out[3])
{
	double x = 0, y = 0, z = 0;
	if (std::sscanf(s.c_str(), "%lf %lf %lf", &x, &y, &z) != 3)
		return false;
	out[0] = (float)x;
	out[1] = (float)y;
	out[2] = (float)z;
	return true;
}

std::string FmtVec3(const float v[3])
{
	char buf[128];
	std::snprintf(buf, sizeof(buf), "%.6g %.6g %.6g", v[0], v[1], v[2]);
	return buf;
}

std::string ShiftVec3Str(const std::string& s, const float off[3])
{
	float v[3];
	if (!ParseVec3(s, v))
		return s;
	v[0] += off[0];
	v[1] += off[1];
	v[2] += off[2];
	return FmtVec3(v);
}

bool IsOuterSkyOrUtilityMat(const std::string& raw, uint32_t sflags)
{
	if ((sflags & (SURF_SKY | SURF_NODRAW)) != 0)
		return true;
	const std::string l = Lower(raw);
	return l.find("skyportal") != std::string::npos ||
		   l.find("/sky/") != std::string::npos ||
		   l.find("skies/") != std::string::npos ||
		   l.find("common/caulk") != std::string::npos ||
		   l.find("common/nodraw") != std::string::npos ||
		   l.find("common/clip") != std::string::npos;
}

// Compute tight interior bounds excluding giant outer skyportal shells so
// stitched ship decks and campaign episodes pack cleanly inside +/-65536.
void ComputePlayableBounds(const df3convert::LevelSource& src, float mins[3], float maxs[3])
{
	for (int a = 0; a < 3; ++a)
	{
		mins[a] = std::numeric_limits<float>::max();
		maxs[a] = -std::numeric_limits<float>::max();
	}
	bool found = false;
	for (const auto& m : src.meshes)
	{
		if (IsOuterSkyOrUtilityMat(m.material, m.surfaceFlags))
			continue;
		for (size_t i = 0; i + 2 < m.positions.size(); i += 3)
		{
			for (int a = 0; a < 3; ++a)
			{
				mins[a] = std::min(mins[a], m.positions[i + a]);
				maxs[a] = std::max(maxs[a], m.positions[i + a]);
			}
			found = true;
		}
	}
	if (found && maxs[0] > mins[0])
		return;
	if (!src.models.empty() && src.models[0].maxs[0] > src.models[0].mins[0])
	{
		for (int a = 0; a < 3; ++a)
		{
			mins[a] = src.models[0].mins[a];
			maxs[a] = src.models[0].maxs[a];
		}
		return;
	}
	for (int a = 0; a < 3; ++a) { mins[a] = -128.0f; maxs[a] = 128.0f; }
}

bool FindPartSpawn(const std::vector<EntKV>& ents, const float pmin[3], const float pmax[3],
				   float outOrigin[3], float& outAngle)
{
	// Prefer un-named info_player_start, then any info_player_start, then deathmatch, then bbox center.
	const EntKV* best = nullptr;
	for (const auto& e : ents)
	{
		const std::string cn = Lower(e.Get("classname"));
		if (cn == "info_player_start")
		{
			if (!e.Has("targetname"))
			{
				best = &e;
				break;
			}
			if (!best) best = &e;
		}
	}
	if (!best)
	{
		for (const auto& e : ents)
		{
			const std::string cn = Lower(e.Get("classname"));
			if (cn == "info_player_deathmatch" || cn == "info_player_intermission")
			{
				best = &e;
				break;
			}
		}
	}
	if (best && ParseVec3(best->Get("origin"), outOrigin))
	{
		outAngle = best->Has("angle") ? (float)std::atof(best->Get("angle").c_str()) : 0.0f;
		return true;
	}
	outOrigin[0] = 0.5f * (pmin[0] + pmax[0]);
	outOrigin[1] = 0.5f * (pmin[1] + pmax[1]);
	outOrigin[2] = pmin[2] + 64.0f;
	outAngle = 0.0f;
	return false;
}

} // namespace

bool StitchLevelSources(const std::vector<StitchPart>& parts,
						df3convert::LevelSource& out,
						StitchStats* stats,
						std::string& err,
						const StitchOptions& opt)
{
	out = df3convert::LevelSource{};
	if (stats) *stats = StitchStats{};
	err.clear();

	if (parts.empty())
	{
		err = "StitchLevelSources: no input parts";
		return false;
	}

	std::unordered_map<std::string, size_t> partByMap;
	for (size_t i = 0; i < parts.size(); ++i)
		partByMap[CleanMapKey(parts[i].mapName)] = i;

	// Compute playable bounds per part and compact non-overlapping 3D offsets.
	// Part 0 stays at (0,0,0) so its retail script/camera coordinates stay exact.
	std::vector<std::array<float, 3>> pmins(parts.size()), pmaxs(parts.size());
	for (size_t i = 0; i < parts.size(); ++i)
		ComputePlayableBounds(parts[i].src, pmins[i].data(), pmaxs[i].data());

	std::vector<std::array<float, 3>> offsets(parts.size(), { 0.0f, 0.0f, 0.0f });
	if (parts[0].hasExplicitOffset)
		offsets[0] = { parts[0].offset[0], parts[0].offset[1], parts[0].offset[2] };

	const float p0Cx = 0.5f * (pmins[0][0] + pmaxs[0][0]) + offsets[0][0];
	const float p0Cy = 0.5f * (pmins[0][1] + pmaxs[0][1]) + offsets[0][1];
	float colMinZ = pmins[0][2] + offsets[0][2];
	float shipMaxX = pmaxs[0][0] + offsets[0][0];
	float shipMinY = pmins[0][1] + offsets[0][1];

	const size_t deckCount = opt.isHub
		? std::min(parts.size(), opt.hubDeckCount > 0 ? opt.hubDeckCount : parts.size())
		: parts.size();

	// Vertical Z-stack for ship decks (or campaign parts, wrapping column if Z drops past -20000).
	float colCenterX = p0Cx;
	float colCenterY = p0Cy;
	float colMaxX = shipMaxX;
	for (size_t i = 1; i < deckCount; ++i)
	{
		if (parts[i].hasExplicitOffset)
		{
			offsets[i] = { parts[i].offset[0], parts[i].offset[1], parts[i].offset[2] };
		}
		else
		{
			const float w = pmaxs[i][0] - pmins[i][0];
			const float h = pmaxs[i][2] - pmins[i][2];
			const float cx = 0.5f * (pmins[i][0] + pmaxs[i][0]);
			const float cy = 0.5f * (pmins[i][1] + pmaxs[i][1]);

			if (colMinZ - kPartPad - h < -22000.0f)
			{
				// Start a fresh vertical column to the +X side to stay comfortably within +/-65536.
				colCenterX = colMaxX + kPartPad + 0.5f * w;
				colMinZ = pmaxs[0][2] + offsets[0][2] + kPartPad;
			}
			const float dx = colCenterX - cx;
			const float dy = colCenterY - cy;
			const float dz = (colMinZ - kPartPad) - pmaxs[i][2];
			offsets[i] = { dx, dy, dz };
			colMinZ = pmins[i][2] + dz;
			colMaxX = std::max(colMaxX, pmaxs[i][0] + dx);
			shipMaxX = std::max(shipMaxX, pmaxs[i][0] + dx);
			shipMinY = std::min(shipMinY, pmins[i][1] + dy);
		}
	}

	// Remaining hub annexes (holodecks, brig, training rooms): pack in a compact 2D XY grid beside the ship.
	if (opt.isHub && deckCount < parts.size())
	{
		const size_t extraCount = parts.size() - deckCount;
		const size_t cols = std::max<size_t>(1, (size_t)std::ceil(std::sqrt((double)extraCount)));
		float curX = shipMaxX + kPartPad * 2.0f;
		float curY = shipMinY;
		float rowMaxY = curY;
		const float startX = curX;
		const float baseZ = pmins[0][2] + offsets[0][2];

		for (size_t k = 0; k < extraCount; ++k)
		{
			const size_t i = deckCount + k;
			if (parts[i].hasExplicitOffset)
			{
				offsets[i] = { parts[i].offset[0], parts[i].offset[1], parts[i].offset[2] };
				continue;
			}
			if (k > 0 && (k % cols) == 0)
			{
				curX = startX;
				curY = rowMaxY + kPartPad;
				rowMaxY = curY;
			}
			const float dx = curX - pmins[i][0];
			const float dy = curY - pmins[i][1];
			const float dz = baseZ - pmins[i][2];
			offsets[i] = { dx, dy, dz };
			curX = pmaxs[i][0] + dx + kPartPad;
			rowMaxY = std::max(rowMaxY, pmaxs[i][1] + dy);
		}
	}

	out.info = parts[0].src.info;
	df3convert::ModelBrushRange worldModel;
	for (int a = 0; a < 3; ++a)
	{
		worldModel.mins[a] = std::numeric_limits<float>::max();
		worldModel.maxs[a] = -std::numeric_limits<float>::max();
	}
	out.models.push_back(worldModel);

	// Key materials on (lowercase name, isNoDraw) so SURF_NODRAW brushes never hide visible meshes (PLAY-02).
	std::map<std::pair<std::string, bool>, uint32_t> matLookup;
	std::ostringstream entOut;
	uint32_t areaBase = 0;
	uint32_t clusterBase = 0;

	std::vector<std::vector<uint32_t>> matRemap(parts.size());
	std::vector<uint32_t> planeBases(parts.size(), 0);
	std::vector<uint32_t> sideBases(parts.size(), 0);

	// Pass 1: accumulate world brushes first so model 0's [firstBrush, brushCount) is contiguous.
	for (size_t pi = 0; pi < parts.size(); ++pi)
	{
		const auto& src = parts[pi].src;
		const float* off = offsets[pi].data();

		matRemap[pi].resize(src.materials.size());
		for (size_t mi = 0; mi < src.materials.size(); ++mi)
		{
			const bool isNoDraw = (src.materials[mi].surfaceFlags & SURF_NODRAW) != 0;
			const auto key = std::make_pair(Lower(src.materials[mi].name), isNoDraw);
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
	std::vector<StitchPartPlacement> placements;
	placements.reserve(parts.size());
	std::vector<uint32_t> partClusterBases(parts.size(), 0);
	std::vector<uint32_t> partClusterCounts(parts.size(), 0);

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

		// Coalesce retail per-lightmap-page mesh fragments by (modelIdx, material, flags, fog, attrMask)
		// so Blender welds real seams between adjacent surfaces and unwraps ~10x faster with cleaner UV1.
		using MergeKey = std::tuple<uint32_t, uint32_t, std::string, uint32_t, uint32_t, int32_t, uint32_t>;
		std::map<MergeKey, size_t> mergedIdx;
		for (auto mesh : src.meshes)
		{
			if (mesh.positions.empty() || mesh.indices.empty())
				continue;
			if (mesh.modelIdx > 0)
				mesh.modelIdx += subModelOffset;
			if (mesh.fogNum >= 0)
				mesh.fogNum += (int32_t)fogBase;
			// Clear retail lightmap pages & stale tangents so Blender UV1 + df3convert rebuild clean data.
			mesh.lightmapNum = dfw::kLightmapNone;
			mesh.uv1.clear();
			mesh.tangents.clear();
			mesh.attrBits &= ~(dfw::kAttrUv1 | dfw::kAttrTangent);

			const size_t nv = mesh.positions.size() / 3;
			const bool hasN = (mesh.normals.size() == nv * 3);
			const bool hasU0 = (mesh.uv0.size() == nv * 2);
			const bool hasU2 = (mesh.uv2.size() == nv * 2);
			const bool hasC = (mesh.colors.size() == nv * 4);
			const uint32_t mask = (hasN ? 1u : 0u) | (hasU0 ? 2u : 0u) | (hasU2 ? 4u : 0u) | (hasC ? 8u : 0u);
			const MergeKey key{ mesh.modelIdx, mesh.regionIdx, Lower(mesh.material),
								mesh.surfaceFlags, mesh.contentFlags, mesh.fogNum, mask };

			auto it = mergedIdx.find(key);
			if (it == mergedIdx.end())
			{
				mesh.name = "p" + std::to_string(pi) + "_m" + std::to_string(mesh.modelIdx) + "_" + std::to_string(mergedIdx.size());
				for (size_t vi = 0; vi + 2 < mesh.positions.size(); vi += 3)
				{
					mesh.positions[vi + 0] += off[0];
					mesh.positions[vi + 1] += off[1];
					mesh.positions[vi + 2] += off[2];
				}
				mergedIdx.emplace(key, out.meshes.size());
				out.meshes.push_back(std::move(mesh));
			}
			else
			{
				auto& dst = out.meshes[it->second];
				const uint32_t baseV = (uint32_t)(dst.positions.size() / 3);
				dst.positions.reserve(dst.positions.size() + mesh.positions.size());
				for (size_t vi = 0; vi + 2 < mesh.positions.size(); vi += 3)
				{
					dst.positions.push_back(mesh.positions[vi + 0] + off[0]);
					dst.positions.push_back(mesh.positions[vi + 1] + off[1]);
					dst.positions.push_back(mesh.positions[vi + 2] + off[2]);
				}
				if (hasN) dst.normals.insert(dst.normals.end(), mesh.normals.begin(), mesh.normals.end());
				if (hasU0) dst.uv0.insert(dst.uv0.end(), mesh.uv0.begin(), mesh.uv0.end());
				if (hasU2) dst.uv2.insert(dst.uv2.end(), mesh.uv2.begin(), mesh.uv2.end());
				if (hasC) dst.colors.insert(dst.colors.end(), mesh.colors.begin(), mesh.colors.end());
				dst.indices.reserve(dst.indices.size() + mesh.indices.size());
				for (uint32_t idx : mesh.indices)
					dst.indices.push_back(baseV + idx);
			}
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
			if (l.type == dfw::LightType::Directional)
			{
				const bool dupSun = std::any_of(out.lights.begin(), out.lights.end(), [&](const dfw::Light& cur) {
					return cur.type == dfw::LightType::Directional &&
						   std::fabs(cur.direction[0] - l.direction[0]) < 1e-3f &&
						   std::fabs(cur.direction[1] - l.direction[1]) < 1e-3f &&
						   std::fabs(cur.direction[2] - l.direction[2]) < 1e-3f &&
						   std::fabs(cur.intensity - l.intensity) < 1e-2f;
				});
				if (dupSun)
					continue;
			}
			else
			{
				l.position[0] += off[0];
				l.position[1] += off[1];
				l.position[2] += off[2];
			}
			out.lights.push_back(std::move(l));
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
		bool hasCluster = false;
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
				hasCluster = true;
				maxCluster = std::max(maxCluster, (uint32_t)ac.cluster);
				ac.cluster += (int32_t)clusterBase;
			}
			out.areaCells.push_back(ac);
		}
		partClusterBases[pi] = clusterBase;
		const uint32_t partClusters = std::max(src.vis.numClusters, hasCluster ? (maxCluster + 1u) : 1u);
		partClusterCounts[pi] = partClusters;
		areaBase += maxArea + 1u;
		clusterBase += partClusters;

		const std::string prefix = (pi == 0) ? "" : ("s" + std::to_string(pi) + "_");
		const std::string mapId = StitchMapId(parts[pi].mapName);
		const auto ents = ParseEnts(src.entities);

		float localSpawn[3] = { 0.0f, 0.0f, 0.0f };
		float spawnAngle = 0.0f;
		FindPartSpawn(ents, pmins[pi].data(), pmaxs[pi].data(), localSpawn, spawnAngle);
		const float worldSpawn[3] = { localSpawn[0] + off[0], localSpawn[1] + off[1], localSpawn[2] + off[2] };

		StitchPartPlacement place;
		place.index = (uint32_t)pi;
		place.mapName = parts[pi].mapName;
		place.cleanName = mapId;
		place.prefix = prefix;
		for (int a = 0; a < 3; ++a)
		{
			place.offset[a] = off[a];
			place.playableMins[a] = pmins[pi][a] + off[a];
			place.playableMaxs[a] = pmaxs[pi][a] + off[a];
			place.entryOrigin[a] = worldSpawn[a];
		}
		place.entryAngle = spawnAngle;
		placements.push_back(place);

		char angBuf[32];
		std::snprintf(angBuf, sizeof(angBuf), "%.6g", spawnAngle);

		// Entity #0 MUST be worldspawn (G_SpawnEntities rejects any entity before worldspawn).
		if (pi == 0)
		{
			for (const auto& e : ents)
			{
				if (Lower(e.Get("classname")) == "worldspawn")
				{
					EmitEnt(entOut, e);
					break;
				}
			}
		}

		// Emit seamless arrival markers for every part:
		//   stitch_map_<mapId>  (resolved directly by TriggerChangeLevel::ChangeLevel)
		//   s<pi>_entry_spawn   (resolved by Turbolift / stitch_goto_s<pi>)
		//   s<pi>_spawn         (named info_player_start for "map <world>$s<pi>_spawn")
		{
			EntKV destMap;
			destMap.Set("classname", "func_teleportdest");
			destMap.Set("targetname", "stitch_map_" + mapId);
			destMap.Set("origin", FmtVec3(worldSpawn));
			destMap.Set("angle", angBuf);
			EmitEnt(entOut, destMap);

			EntKV destIdx;
			destIdx.Set("classname", "func_teleportdest");
			destIdx.Set("targetname", "s" + std::to_string(pi) + "_entry_spawn");
			destIdx.Set("origin", FmtVec3(worldSpawn));
			destIdx.Set("angle", angBuf);
			EmitEnt(entOut, destIdx);

			EntKV namedStart;
			namedStart.Set("classname", "info_player_start");
			namedStart.Set("targetname", "s" + std::to_string(pi) + "_spawn");
			namedStart.Set("origin", FmtVec3(worldSpawn));
			namedStart.Set("angle", angBuf);
			EmitEnt(entOut, namedStart);
		}

		for (auto e : ents)
		{
			const std::string cn = Lower(e.Get("classname"));
			if (cn.empty() || cn == "worldspawn") continue;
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
				if (e.Has("killtarget")) e.Set("killtarget", prefix + e.Get("killtarget"));
			}
			if (cn == "info_player_start" && pi > 0)
			{
				// Secondary starts always carry a targetname so default load uses part 0.
				if (!e.Has("targetname"))
					e.Set("targetname", prefix + "player_start");
				EmitEnt(entOut, e);
				continue;
			}
			if (cn == "trigger_changelevel" || cn == "target_level_change")
			{
				const std::string dest = CleanMapKey(e.Has("map") ? e.Get("map") : e.Get("mapname"));
				if (cn == "target_level_change")
					e.Set("classname", "trigger_changelevel");
				if (!dest.empty())
					e.Set("map", dest);
				auto it = partByMap.find(dest);
				if (it != partByMap.end() && it->second != pi)
					seamlessLinks++;
			}
			EmitEnt(entOut, e);
		}
	}

	out.areaCount = std::max<uint32_t>(1u, areaBase);
	out.entities = entOut.str();

	// Build block-diagonal PVS matrix so each stitched part retains its native room culling
	// and never leaks geometry or entities into other decks/sections across windows.
	out.vis = dfw::VisData{};
	const uint32_t totalClusters = clusterBase;
	const uint32_t rowBytes = (totalClusters + 7u) / 8u;
	if (totalClusters > 0 && totalClusters <= dfw::kMaxVisClusters &&
		(uint64_t)totalClusters * (uint64_t)rowBytes <= dfw::kMaxVisBytes)
	{
		out.vis.numClusters = totalClusters;
		out.vis.rowBytes = rowBytes;
		out.vis.bits.assign((size_t)totalClusters * (size_t)rowBytes, 0u);
		auto setBit = [&](uint32_t row, uint32_t col) {
			out.vis.bits[(size_t)row * (size_t)rowBytes + (col >> 3)] |= (uint8_t)(1u << (col & 7u));
		};
		for (size_t pi = 0; pi < parts.size(); ++pi)
		{
			const auto& srcVis = parts[pi].src.vis;
			const uint32_t base = partClusterBases[pi];
			const uint32_t cnt = partClusterCounts[pi];
			const bool hasSrcVis = (srcVis.numClusters > 0 && srcVis.rowBytes > 0 &&
									srcVis.bits.size() >= (size_t)srcVis.numClusters * (size_t)srcVis.rowBytes);
			for (uint32_t c = 0; c < cnt; ++c)
			{
				const uint32_t dstRow = base + c;
				setBit(dstRow, dstRow);
				if (hasSrcVis && c < srcVis.numClusters)
				{
					const uint32_t lim = std::min(cnt, srcVis.numClusters);
					const uint8_t* srcRow = srcVis.bits.data() + (size_t)c * (size_t)srcVis.rowBytes;
					for (uint32_t d = 0; d < lim; ++d)
					{
						if (srcRow[d >> 3] & (1u << (d & 7u)))
							setBit(dstRow, base + d);
					}
				}
				else
				{
					for (uint32_t d = 0; d < cnt; ++d)
						setBit(dstRow, base + d);
				}
			}
		}
	}

	if (stats)
	{
		stats->partsMerged = (uint32_t)parts.size();
		stats->totalMeshes = (uint32_t)out.meshes.size();
		stats->totalModels = (uint32_t)out.models.size();
		stats->totalBrushes = (uint32_t)out.brushes.size();
		stats->seamlessLinks = seamlessLinks;
		stats->placements = std::move(placements);
	}
	return true;
}

} // namespace df3migrate
