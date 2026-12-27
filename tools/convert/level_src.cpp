/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/level_src.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <sstream>

namespace df3convert
{

namespace
{

constexpr uint64_t kFnvOffset = 14695981039346656037ull;
constexpr uint64_t kFnvPrime  = 1099511628211ull;

void HashAppend(uint64_t& h, const void* data, size_t len)
{
	const auto* b = static_cast<const uint8_t*>(data);
	for (size_t i = 0; i < len; ++i)
	{
		h ^= b[i];
		h *= kFnvPrime;
	}
}

bool WriteTextFile(const std::string& path, const std::string& content, std::string& err)
{
	FILE* f = std::fopen(path.c_str(), "wb");
	if (!f)
	{
		err = "failed to open output: " + path;
		return false;
	}
	const bool ok = content.empty() || std::fwrite(content.data(), 1, content.size(), f) == content.size();
	if (std::fclose(f) != 0 || !ok)
	{
		err = "failed writing: " + path;
		return false;
	}
	return true;
}

bool ReadFileBytes(const std::string& path, std::string& out, bool required, std::string& err)
{
	out.clear();
	FILE* f = std::fopen(path.c_str(), "rb");
	if (!f)
	{
		if (required)
			err = "missing required source file: " + path;
		return !required;
	}
	if (std::fseek(f, 0, SEEK_END) != 0)
	{
		std::fclose(f);
		err = "seek failed: " + path;
		return false;
	}
	const long sz = std::ftell(f);
	if (sz < 0 || std::fseek(f, 0, SEEK_SET) != 0)
	{
		std::fclose(f);
		err = "size failed: " + path;
		return false;
	}
	out.resize((size_t)sz);
	if (sz > 0 && std::fread(out.data(), 1, (size_t)sz, f) != (size_t)sz)
	{
		std::fclose(f);
		err = "read failed: " + path;
		return false;
	}
	std::fclose(f);
	return true;
}

std::string Quote(const std::string& s)
{
	std::string r = "\"";
	for (char c : s)
	{
		if (c == '"' || c == '\\')
			r.push_back('\\');
		r.push_back(c);
	}
	r.push_back('"');
	return r;
}

void TokenizeLine(const std::string& line, std::vector<std::string>& toks)
{
	toks.clear();
	size_t i = 0;
	const size_t n = line.size();
	while (i < n)
	{
		while (i < n && (line[i] == ' ' || line[i] == '\t' || line[i] == '\r'))
			++i;
		if (i >= n || line[i] == '#')
			break;
		if (line[i] == '"')
		{
			++i;
			std::string t;
			while (i < n && line[i] != '"')
			{
				if (line[i] == '\\' && i + 1 < n)
					++i;
				t.push_back(line[i++]);
			}
			if (i < n && line[i] == '"')
				++i;
			toks.push_back(std::move(t));
		}
		else
		{
			const size_t start = i;
			while (i < n && line[i] != ' ' && line[i] != '\t' && line[i] != '\r' && line[i] != '#')
				++i;
			toks.emplace_back(line.substr(start, i - start));
		}
	}
}

std::string HexEncode(const std::vector<uint8_t>& bytes)
{
	static constexpr char kHex[] = "0123456789abcdef";
	std::string s;
	s.reserve(bytes.size() * 2);
	for (uint8_t b : bytes)
	{
		s.push_back(kHex[(b >> 4) & 0xFu]);
		s.push_back(kHex[b & 0xFu]);
	}
	return s;
}

bool HexDecode(const std::string& s, std::vector<uint8_t>& out)
{
	if ((s.size() & 1u) != 0)
		return false;
	auto nib = [](char c) -> int {
		if (c >= '0' && c <= '9')
			return c - '0';
		if (c >= 'a' && c <= 'f')
			return 10 + (c - 'a');
		if (c >= 'A' && c <= 'F')
			return 10 + (c - 'A');
		return -1;
	};
	out.reserve(out.size() + s.size() / 2);
	for (size_t i = 0; i < s.size(); i += 2)
	{
		const int hi = nib(s[i]);
		const int lo = nib(s[i + 1]);
		if (hi < 0 || lo < 0)
			return false;
		out.push_back((uint8_t)((hi << 4) | lo));
	}
	return true;
}

float ParseF(const std::string& s) { return std::strtof(s.c_str(), nullptr); }
uint32_t ParseU32(const std::string& s) { return (uint32_t)std::strtoul(s.c_str(), nullptr, 0); }
int32_t ParseI32(const std::string& s) { return (int32_t)std::strtol(s.c_str(), nullptr, 0); }

std::string FmtF(float v)
{
	char buf[32];
	if (v == 0.0f)
		v = 0.0f;
	std::snprintf(buf, sizeof(buf), "%.7g", v);
	return buf;
}

bool ParseLevelSrc(const std::string& text, LevelSource& out, std::string& err)
{
	std::istringstream ss(text);
	std::string line;
	std::vector<std::string> t;
	bool sawHeader = false;

	while (std::getline(ss, line))
	{
		TokenizeLine(line, t);
		if (t.empty())
			continue;
		if (!sawHeader)
		{
			if (t.size() < 2 || t[0] != "df3_level" || t[1] != "1")
			{
				err = "level.src must start with 'df3_level 1'";
				return false;
			}
			sawHeader = true;
			continue;
		}
		const std::string& kw = t[0];
		if (kw == "nav_checksum" && t.size() >= 2)
			out.info.navChecksum = ParseU32(t[1]);
		else if (kw == "distance_cull" && t.size() >= 2)
			out.info.distanceCull = ParseF(t[1]);
		else if (kw == "grid_size" && t.size() >= 4)
		{
			out.info.gridSize[0] = ParseF(t[1]);
			out.info.gridSize[1] = ParseF(t[2]);
			out.info.gridSize[2] = ParseF(t[3]);
		}
		else if (kw == "global_fog" && t.size() >= 2)
			out.globalFog = ParseI32(t[1]);
		else if (kw == "area_count" && t.size() >= 2)
			out.areaCount = ParseU32(t[1]);
		else if (kw == "material" && t.size() >= 4)
			out.materials.push_back({ t[1], ParseU32(t[2]), ParseU32(t[3]) });
		else if (kw == "model" && t.size() >= 10)
		{
			ModelBrushRange m;
			m.mins[0] = ParseF(t[1]);
			m.mins[1] = ParseF(t[2]);
			m.mins[2] = ParseF(t[3]);
			m.maxs[0] = ParseF(t[4]);
			m.maxs[1] = ParseF(t[5]);
			m.maxs[2] = ParseF(t[6]);
			m.firstBrush = ParseU32(t[7]);
			m.brushCount = ParseU32(t[8]);
			m.contents = ParseU32(t[9]);
			out.models.push_back(m);
		}
		else if (kw == "region" && t.size() >= 9)
		{
			dfw::Region r;
			r.name = t[1];
			r.mins[0] = ParseF(t[2]);
			r.mins[1] = ParseF(t[3]);
			r.mins[2] = ParseF(t[4]);
			r.maxs[0] = ParseF(t[5]);
			r.maxs[1] = ParseF(t[6]);
			r.maxs[2] = ParseF(t[7]);
			r.flags = ParseU32(t[8]);
			out.regions.push_back(std::move(r));
		}
		else if (kw == "area_cell" && t.size() >= 9)
		{
			dfw::AreaCell c;
			c.mins[0] = ParseF(t[1]);
			c.mins[1] = ParseF(t[2]);
			c.mins[2] = ParseF(t[3]);
			c.maxs[0] = ParseF(t[4]);
			c.maxs[1] = ParseF(t[5]);
			c.maxs[2] = ParseF(t[6]);
			c.area = ParseI32(t[7]);
			c.cluster = ParseI32(t[8]);
			out.areaCells.push_back(c);
		}
		else if (kw == "vis_header" && t.size() >= 3)
		{
			out.vis.numClusters = ParseU32(t[1]);
			out.vis.rowBytes = ParseU32(t[2]);
			out.vis.bits.clear();
		}
		else if (kw == "vis_hex" && t.size() >= 2)
		{
			if (!HexDecode(t[1], out.vis.bits))
			{
				err = "level.src invalid vis_hex";
				return false;
			}
		}
		else if (kw == "sky" && t.size() >= 17)
		{
			out.hasSky = true;
			out.sky.flags = ParseU32(t[1]);
			out.sky.skyMaterial = t[2];
			out.sky.cubemap = t[3];
			out.sky.sunDir[0] = ParseF(t[4]);
			out.sky.sunDir[1] = ParseF(t[5]);
			out.sky.sunDir[2] = ParseF(t[6]);
			out.sky.sunColor[0] = ParseF(t[7]);
			out.sky.sunColor[1] = ParseF(t[8]);
			out.sky.sunColor[2] = ParseF(t[9]);
			out.sky.zenithColor[0] = ParseF(t[10]);
			out.sky.zenithColor[1] = ParseF(t[11]);
			out.sky.zenithColor[2] = ParseF(t[12]);
			out.sky.horizonColor[0] = ParseF(t[13]);
			out.sky.horizonColor[1] = ParseF(t[14]);
			out.sky.horizonColor[2] = ParseF(t[15]);
			out.sky.cloudHeight = ParseF(t[16]);
			if (t.size() >= 21)
			{
				out.sky.skirtType = ParseU32(t[17]);
				out.sky.skirtBaseZ = ParseF(t[18]);
				out.sky.skirtInnerRadius = ParseF(t[19]);
				out.sky.skirtOuterRadius = ParseF(t[20]);
			}
		}
		else if (kw == "horizon" && t.size() >= 7)
		{
			out.hasSky = true;
			out.sky.horizonLayers.push_back(
				{ t[1], t[2], ParseF(t[3]), ParseF(t[4]), ParseF(t[5]), ParseF(t[6]) });
		}
		else if (kw == "sky_planet" && t.size() >= 16)
		{
			out.hasSky = true;
			out.sky.flags |= dfw::kSkyFlagOrbitalPlanet;
			auto& op = out.sky.orbital;
			op.dir[0] = ParseF(t[1]);
			op.dir[1] = ParseF(t[2]);
			op.dir[2] = ParseF(t[3]);
			op.angularRadiusDeg = ParseF(t[4]);
			op.style = ParseU32(t[5]);
			op.atmoColor[0] = ParseF(t[6]);
			op.atmoColor[1] = ParseF(t[7]);
			op.atmoColor[2] = ParseF(t[8]);
			op.atmoThickness = ParseF(t[9]);
			op.surfaceColorA[0] = ParseF(t[10]);
			op.surfaceColorA[1] = ParseF(t[11]);
			op.surfaceColorA[2] = ParseF(t[12]);
			op.surfaceColorB[0] = ParseF(t[13]);
			op.surfaceColorB[1] = ParseF(t[14]);
			op.surfaceColorB[2] = ParseF(t[15]);
			if (t.size() >= 17)
			{
				op.atmoRatio = ParseF(t[16]);
			}
		}
		else if (kw == "sky_planet_extra" && t.size() >= 7)
		{
			out.hasSky = true;
			out.sky.flags |= dfw::kSkyFlagOrbitalPlanet;
			auto& op = out.sky.orbital;
			op.cloudCoverage = ParseF(t[1]);
			op.spinSpeed = ParseF(t[2]);
			op.starDensity = ParseF(t[3]);
			op.nightColor[0] = ParseF(t[4]);
			op.nightColor[1] = ParseF(t[5]);
			op.nightColor[2] = ParseF(t[6]);
		}
		else if (kw == "sky_planet_ring" && t.size() >= 6)
		{
			out.hasSky = true;
			out.sky.flags |= dfw::kSkyFlagOrbitalPlanet;
			auto& op = out.sky.orbital;
			op.ringNormal[0] = ParseF(t[1]);
			op.ringNormal[1] = ParseF(t[2]);
			op.ringNormal[2] = ParseF(t[3]);
			op.ringInner = ParseF(t[4]);
			op.ringOuter = ParseF(t[5]);
		}
		else if (kw == "sky_planet_sun" && t.size() >= 4)
		{
			out.hasSky = true;
			out.sky.flags |= dfw::kSkyFlagOrbitalPlanet;
			auto& op = out.sky.orbital;
			op.sunDir[0] = ParseF(t[1]);
			op.sunDir[1] = ParseF(t[2]);
			op.sunDir[2] = ParseF(t[3]);
		}
		else if (kw == "fog" && t.size() >= 17)
		{
			dfw::FogVolume f;
			f.material = t[1];
			f.mins[0] = ParseF(t[2]);
			f.mins[1] = ParseF(t[3]);
			f.mins[2] = ParseF(t[4]);
			f.maxs[0] = ParseF(t[5]);
			f.maxs[1] = ParseF(t[6]);
			f.maxs[2] = ParseF(t[7]);
			f.hasSurface = (ParseU32(t[8]) != 0);
			f.surfacePlane[0] = ParseF(t[9]);
			f.surfacePlane[1] = ParseF(t[10]);
			f.surfacePlane[2] = ParseF(t[11]);
			f.surfacePlane[3] = ParseF(t[12]);
			f.color[0] = ParseF(t[13]);
			f.color[1] = ParseF(t[14]);
			f.color[2] = ParseF(t[15]);
			f.depthForOpaque = ParseF(t[16]);
			out.fogs.push_back(std::move(f));
		}
		else if (kw == "flare" && t.size() >= 12)
		{
			dfw::Flare fl;
			fl.materialIdx = ParseU32(t[1]);
			fl.origin[0] = ParseF(t[2]);
			fl.origin[1] = ParseF(t[3]);
			fl.origin[2] = ParseF(t[4]);
			fl.normal[0] = ParseF(t[5]);
			fl.normal[1] = ParseF(t[6]);
			fl.normal[2] = ParseF(t[7]);
			fl.color[0] = ParseF(t[8]);
			fl.color[1] = ParseF(t[9]);
			fl.color[2] = ParseF(t[10]);
			fl.fogNum = ParseI32(t[11]);
			out.flares.push_back(fl);
		}
		else if (kw == "instmodel" && t.size() >= 12)
		{
			dfw::InstanceModel m;
			m.path = t[1];
			for (int k = 0; k < 4; ++k)
				m.lodDistances[k] = ParseF(t[2 + k]);
			for (int k = 0; k < 3; ++k)
				m.boundsMin[k] = ParseF(t[6 + k]);
			for (int k = 0; k < 3; ++k)
				m.boundsMax[k] = ParseF(t[9 + k]);
			out.instances.models.push_back(std::move(m));
		}
		else if (kw == "instance" && t.size() >= 21)
		{
			dfw::Instance inst;
			inst.modelIdx = ParseU32(t[1]);
			for (int k = 0; k < 12; ++k)
				inst.transform[k] = ParseF(t[2 + k]);
			for (int k = 0; k < 4; ++k)
				inst.color[k] = ParseF(t[14 + k]);
			inst.cullRadius = ParseF(t[18]);
			inst.maxDist = ParseF(t[19]);
			inst.flags = ParseU32(t[20]);
			out.instances.instances.push_back(inst);
		}
	}
	if (!sawHeader)
	{
		err = "level.src empty or missing header";
		return false;
	}
	return true;
}

bool ParseCollisionSrc(const std::string& text, LevelSource& out, std::string& err)
{
	if (text.empty())
		return true;
	std::istringstream ss(text);
	std::string line;
	std::vector<std::string> t;
	bool sawHeader = false;
	bool inMesh = false;
	AuthoredColMesh curMesh;

	while (std::getline(ss, line))
	{
		TokenizeLine(line, t);
		if (t.empty())
			continue;
		if (!sawHeader)
		{
			if (t.size() < 2 || t[0] != "df3_collision" || t[1] != "1")
			{
				err = "collision.src must start with 'df3_collision 1'";
				return false;
			}
			sawHeader = true;
			continue;
		}
		if (t[0] == "plane" && t.size() >= 5)
		{
			out.planes.push_back({ { ParseF(t[1]), ParseF(t[2]), ParseF(t[3]) }, ParseF(t[4]) });
		}
		else if (t[0] == "side" && t.size() >= 4)
		{
			out.brushSides.push_back({ ParseU32(t[1]), ParseU32(t[2]), ParseU32(t[3]) });
		}
		else if (t[0] == "brush" && t.size() >= 10)
		{
			dfw::ColBrush b;
			b.firstSide = ParseU32(t[1]);
			b.sideCount = ParseU32(t[2]);
			b.contentFlags = ParseU32(t[3]);
			b.mins[0] = ParseF(t[4]);
			b.mins[1] = ParseF(t[5]);
			b.mins[2] = ParseF(t[6]);
			b.maxs[0] = ParseF(t[7]);
			b.maxs[1] = ParseF(t[8]);
			b.maxs[2] = ParseF(t[9]);
			out.brushes.push_back(b);
		}
		else if (t[0] == "colmesh" && t.size() >= 4)
		{
			curMesh = AuthoredColMesh{};
			curMesh.contentFlags = ParseU32(t[1]);
			curMesh.surfaceFlags = ParseU32(t[2]);
			curMesh.materialIdx = ParseU32(t[3]);
			curMesh.modelIdx = (t.size() >= 5) ? ParseU32(t[4]) : 0u;
			inMesh = true;
		}
		else if (t[0] == "cv" && inMesh && t.size() >= 4)
		{
			curMesh.vertices.push_back(ParseF(t[1]));
			curMesh.vertices.push_back(ParseF(t[2]));
			curMesh.vertices.push_back(ParseF(t[3]));
		}
		else if (t[0] == "ct" && inMesh && t.size() >= 4)
		{
			curMesh.indices.push_back(ParseU32(t[1]));
			curMesh.indices.push_back(ParseU32(t[2]));
			curMesh.indices.push_back(ParseU32(t[3]));
		}
		else if (t[0] == "end" && inMesh)
		{
			out.extraColMeshes.push_back(std::move(curMesh));
			inMesh = false;
		}
	}
	return true;
}

} // namespace

bool WriteLevelSourceDir(const std::string& dir, const LevelSource& src, std::string& err)
{
	std::error_code ec;
	std::filesystem::create_directories(dir, ec);
	if (ec)
	{
		err = "failed to create source directory: " + dir;
		return false;
	}

	// 1. level.src
	{
		std::ostringstream s;
		s << "df3_level 1\n";
		if (src.info.navChecksum != 0)
			s << "nav_checksum " << src.info.navChecksum << "\n";
		if (src.info.distanceCull > 0.0f)
			s << "distance_cull " << FmtF(src.info.distanceCull) << "\n";
		s << "grid_size " << FmtF(src.info.gridSize[0]) << " " << FmtF(src.info.gridSize[1]) << " "
		  << FmtF(src.info.gridSize[2]) << "\n";
		s << "global_fog " << src.globalFog << "\n";
		s << "area_count " << src.areaCount << "\n";

		for (const auto& m : src.materials)
			s << "material " << Quote(m.name) << " " << m.surfaceFlags << " " << m.contentFlags << "\n";
		for (const auto& m : src.models)
		{
			s << "model " << FmtF(m.mins[0]) << " " << FmtF(m.mins[1]) << " " << FmtF(m.mins[2]) << " "
			  << FmtF(m.maxs[0]) << " " << FmtF(m.maxs[1]) << " " << FmtF(m.maxs[2]) << " " << m.firstBrush << " "
			  << m.brushCount << " " << m.contents << "\n";
		}
		for (const auto& r : src.regions)
		{
			s << "region " << Quote(r.name) << " " << FmtF(r.mins[0]) << " " << FmtF(r.mins[1]) << " "
			  << FmtF(r.mins[2]) << " " << FmtF(r.maxs[0]) << " " << FmtF(r.maxs[1]) << " " << FmtF(r.maxs[2]) << " "
			  << r.flags << "\n";
		}
		for (const auto& c : src.areaCells)
		{
			s << "area_cell " << FmtF(c.mins[0]) << " " << FmtF(c.mins[1]) << " " << FmtF(c.mins[2]) << " "
			  << FmtF(c.maxs[0]) << " " << FmtF(c.maxs[1]) << " " << FmtF(c.maxs[2]) << " " << c.area << " "
			  << c.cluster << "\n";
		}
		if (src.vis.numClusters > 0 && src.vis.rowBytes > 0)
		{
			s << "vis_header " << src.vis.numClusters << " " << src.vis.rowBytes << "\n";
			const size_t chunkBytes = 1024;
			for (size_t off = 0; off < src.vis.bits.size(); off += chunkBytes)
			{
				const size_t len = std::min(chunkBytes, src.vis.bits.size() - off);
				std::vector<uint8_t> slice(src.vis.bits.begin() + (ptrdiff_t)off,
										   src.vis.bits.begin() + (ptrdiff_t)(off + len));
				s << "vis_hex " << HexEncode(slice) << "\n";
			}
		}
		if (src.hasSky)
		{
			const auto& sk = src.sky;
			s << "sky " << sk.flags << " " << Quote(sk.skyMaterial) << " " << Quote(sk.cubemap) << " "
			  << FmtF(sk.sunDir[0]) << " " << FmtF(sk.sunDir[1]) << " " << FmtF(sk.sunDir[2]) << " "
			  << FmtF(sk.sunColor[0]) << " " << FmtF(sk.sunColor[1]) << " " << FmtF(sk.sunColor[2]) << " "
			  << FmtF(sk.zenithColor[0]) << " " << FmtF(sk.zenithColor[1]) << " " << FmtF(sk.zenithColor[2]) << " "
			  << FmtF(sk.horizonColor[0]) << " " << FmtF(sk.horizonColor[1]) << " " << FmtF(sk.horizonColor[2]) << " "
			  << FmtF(sk.cloudHeight) << " " << sk.skirtType << " "
			  << FmtF(sk.skirtBaseZ) << " " << FmtF(sk.skirtInnerRadius) << " " << FmtF(sk.skirtOuterRadius) << "\n";
			for (const auto& hl : sk.horizonLayers)
			{
				s << "horizon " << Quote(hl.texture) << " " << Quote(hl.emissive) << " " << FmtF(hl.radius) << " "
				  << FmtF(hl.heightOffset) << " " << FmtF(hl.parallaxFactor) << " " << FmtF(hl.fogDensityScale) << "\n";
			}
			if ((sk.flags & dfw::kSkyFlagOrbitalPlanet) != 0u)
			{
				const auto& op = sk.orbital;
				s << "sky_planet " << FmtF(op.dir[0]) << " " << FmtF(op.dir[1]) << " " << FmtF(op.dir[2]) << " "
				  << FmtF(op.angularRadiusDeg) << " " << op.style << " "
				  << FmtF(op.atmoColor[0]) << " " << FmtF(op.atmoColor[1]) << " " << FmtF(op.atmoColor[2]) << " "
				  << FmtF(op.atmoThickness) << " "
				  << FmtF(op.surfaceColorA[0]) << " " << FmtF(op.surfaceColorA[1]) << " " << FmtF(op.surfaceColorA[2]) << " "
				  << FmtF(op.surfaceColorB[0]) << " " << FmtF(op.surfaceColorB[1]) << " " << FmtF(op.surfaceColorB[2]) << " "
				  << FmtF(op.atmoRatio) << "\n";
				s << "sky_planet_extra " << FmtF(op.cloudCoverage) << " " << FmtF(op.spinSpeed) << " "
				  << FmtF(op.starDensity) << " "
				  << FmtF(op.nightColor[0]) << " " << FmtF(op.nightColor[1]) << " " << FmtF(op.nightColor[2]) << "\n";
				if (op.ringOuter > op.ringInner)
				{
					s << "sky_planet_ring " << FmtF(op.ringNormal[0]) << " " << FmtF(op.ringNormal[1]) << " "
					  << FmtF(op.ringNormal[2]) << " " << FmtF(op.ringInner) << " " << FmtF(op.ringOuter) << "\n";
				}
				const float psLenSq = op.sunDir[0] * op.sunDir[0] + op.sunDir[1] * op.sunDir[1] + op.sunDir[2] * op.sunDir[2];
				if (psLenSq > 1e-8f)
				{
					s << "sky_planet_sun " << FmtF(op.sunDir[0]) << " " << FmtF(op.sunDir[1]) << " "
					  << FmtF(op.sunDir[2]) << "\n";
				}
			}
		}
		for (const auto& f : src.fogs)
		{
			s << "fog " << Quote(f.material) << " " << FmtF(f.mins[0]) << " " << FmtF(f.mins[1]) << " "
			  << FmtF(f.mins[2]) << " " << FmtF(f.maxs[0]) << " " << FmtF(f.maxs[1]) << " " << FmtF(f.maxs[2]) << " "
			  << (f.hasSurface ? 1 : 0) << " " << FmtF(f.surfacePlane[0]) << " " << FmtF(f.surfacePlane[1]) << " "
			  << FmtF(f.surfacePlane[2]) << " " << FmtF(f.surfacePlane[3]) << " " << FmtF(f.color[0]) << " "
			  << FmtF(f.color[1]) << " " << FmtF(f.color[2]) << " " << FmtF(f.depthForOpaque) << "\n";
		}
		for (const auto& fl : src.flares)
		{
			s << "flare " << fl.materialIdx << " " << FmtF(fl.origin[0]) << " " << FmtF(fl.origin[1]) << " "
			  << FmtF(fl.origin[2]) << " " << FmtF(fl.normal[0]) << " " << FmtF(fl.normal[1]) << " "
			  << FmtF(fl.normal[2]) << " " << FmtF(fl.color[0]) << " " << FmtF(fl.color[1]) << " "
			  << FmtF(fl.color[2]) << " " << fl.fogNum << "\n";
		}
		for (const auto& m : src.instances.models)
		{
			s << "instmodel " << Quote(m.path);
			for (int k = 0; k < 4; ++k)
				s << " " << FmtF(m.lodDistances[k]);
			for (int k = 0; k < 3; ++k)
				s << " " << FmtF(m.boundsMin[k]);
			for (int k = 0; k < 3; ++k)
				s << " " << FmtF(m.boundsMax[k]);
			s << "\n";
		}
		for (const auto& inst : src.instances.instances)
		{
			s << "instance " << inst.modelIdx;
			for (int k = 0; k < 12; ++k)
				s << " " << FmtF(inst.transform[k]);
			for (int k = 0; k < 4; ++k)
				s << " " << FmtF(inst.color[k]);
			s << " " << FmtF(inst.cullRadius) << " " << FmtF(inst.maxDist) << " " << inst.flags << "\n";
		}
		if (!WriteTextFile(dir + "/level.src", s.str(), err))
			return false;
	}

	// 2. entities.src
	if (!WriteTextFile(dir + "/entities.src", src.entities, err))
		return false;

	// 3. scene.glb (meshes + optional KHR_lights_punctual)
	if (!src.meshes.empty() || !src.lights.empty())
	{
		if (!WriteSceneGlb(dir + "/scene.glb", src.meshes, err, &src.lights))
			return false;
	}

	// 4. collision.src (transitional; retiring after D1)
	if (!src.planes.empty() || !src.brushes.empty() || !src.extraColMeshes.empty())
	{
		std::ostringstream s;
		s << "df3_collision 1\n";
		for (const auto& pl : src.planes)
		{
			s << "plane " << FmtF(pl.normal[0]) << " " << FmtF(pl.normal[1]) << " " << FmtF(pl.normal[2]) << " "
			  << FmtF(pl.dist) << "\n";
		}
		for (const auto& bs : src.brushSides)
			s << "side " << bs.planeNum << " " << bs.surfaceFlags << " " << bs.materialIdx << "\n";
		for (const auto& b : src.brushes)
		{
			s << "brush " << b.firstSide << " " << b.sideCount << " " << b.contentFlags << " " << FmtF(b.mins[0])
			  << " " << FmtF(b.mins[1]) << " " << FmtF(b.mins[2]) << " " << FmtF(b.maxs[0]) << " " << FmtF(b.maxs[1])
			  << " " << FmtF(b.maxs[2]) << "\n";
		}
		for (const auto& cm : src.extraColMeshes)
		{
			s << "colmesh " << cm.contentFlags << " " << cm.surfaceFlags << " " << cm.materialIdx;
			if (cm.modelIdx != 0)
				s << " " << cm.modelIdx;
			s << "\n";
			for (size_t i = 0; i + 2 < cm.vertices.size(); i += 3)
				s << "cv " << FmtF(cm.vertices[i]) << " " << FmtF(cm.vertices[i + 1]) << " "
				  << FmtF(cm.vertices[i + 2]) << "\n";
			for (size_t i = 0; i + 2 < cm.indices.size(); i += 3)
				s << "ct " << cm.indices[i] << " " << cm.indices[i + 1] << " " << cm.indices[i + 2] << "\n";
			s << "end\n";
		}
		if (!WriteTextFile(dir + "/collision.src", s.str(), err))
			return false;
	}

	// 6. collision.glb (optional Blender-authored collision meshes, GEO-09)
	if (!src.collisionMeshes.empty())
	{
		if (!WriteSceneGlb(dir + "/collision.glb", src.collisionMeshes, err))
			return false;
	}

	return true;
}

bool ReadLevelSourceDir(const std::string& dir, LevelSource& out, std::string& err, uint64_t* outSourceHash)
{
	out = LevelSource{};
	err.clear();
	uint64_t h = kFnvOffset;

	std::string text;
	if (!ReadFileBytes(dir + "/level.src", text, true, err))
		return false;
	HashAppend(h, text.data(), text.size());
	if (!ParseLevelSrc(text, out, err))
		return false;

	if (!ReadFileBytes(dir + "/entities.src", out.entities, false, err))
		return false;
	HashAppend(h, out.entities.data(), out.entities.size());

	std::string glbBytes;
	if (!ReadFileBytes(dir + "/scene.glb", glbBytes, false, err))
		return false;
	if (!glbBytes.empty())
	{
		HashAppend(h, glbBytes.data(), glbBytes.size());
		if (!ReadSceneGlbBytes(reinterpret_cast<const uint8_t*>(glbBytes.data()), glbBytes.size(), out.meshes, err,
							   &out.lights))
			return false;
	}

	if (!ReadFileBytes(dir + "/collision.src", text, false, err))
		return false;
	if (!text.empty())
	{
		HashAppend(h, text.data(), text.size());
		if (!ParseCollisionSrc(text, out, err))
			return false;
	}

	std::string colGlbBytes;
	if (!ReadFileBytes(dir + "/collision.glb", colGlbBytes, false, err))
		return false;
	if (!colGlbBytes.empty())
	{
		HashAppend(h, colGlbBytes.data(), colGlbBytes.size());
		if (!ReadSceneGlbBytes(reinterpret_cast<const uint8_t*>(colGlbBytes.data()), colGlbBytes.size(),
							   out.collisionMeshes, err))
			return false;
	}

	if (outSourceHash)
		*outSourceHash = h;
	return true;
}

} // namespace df3convert
