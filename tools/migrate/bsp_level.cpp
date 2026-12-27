/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/bsp_level.h"

#include "src/core/surfaceflags.h"
#include "tools/migrate/patch_tess.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace df3migrate
{

namespace
{

constexpr uint32_t kRbspIdent = 0x50534252u; // "RBSP"
constexpr uint32_t kRbspVersion = 1u;
constexpr uint32_t kIbspIdent = 0x50534249u; // "IBSP" (Q3 / EF1)
constexpr uint32_t kIbspVersion = 46u;
constexpr int kIbspHeaderLumps = 17;
constexpr uint32_t kEf2Ident = 0x21324645u; // "EF2!"
constexpr uint32_t kEf2Version = 20u;
constexpr int kEf2HeaderLumps = 30;
constexpr int kHeaderLumps = 18;

uint32_t MapEf2SurfaceFlags(uint32_t f)
{
	uint32_t out = 0;
	if (f & (1u << 0))  out |= SURF_NODAMAGE;
	if (f & (1u << 1))  out |= SURF_SLICK;
	if (f & (1u << 2))  out |= SURF_SKY;
	if (f & (1u << 4))  out |= SURF_NOIMPACT;
	if (f & (1u << 5))  out |= SURF_NOMARKS;
	if (f & (1u << 7))  out |= SURF_NODRAW;
	if (f & (1u << 8))  out |= SURF_NODRAW; // SURF_SKIP
	if (f & (1u << 13)) out |= SURF_NOSTEPS;
	if (f & ((1u << 16) | (1u << 17) | (1u << 26))) out |= SURF_METALSTEPS;
	if (f & (1u << 23)) out |= SURF_NODLIGHT;
	return out;
}

uint32_t MapIbspSurfaceFlags(uint32_t f)
{
	// Q3/EF1 IBSP v46 surface flags -> DF3 RBSP bit layout (surfaceflags.h).
	uint32_t out = 0;
	if (f & (1u << 0))  out |= SURF_NODAMAGE;
	if (f & (1u << 1))  out |= SURF_SLICK;
	if (f & (1u << 2))  out |= SURF_SKY;
	if (f & (1u << 4))  out |= SURF_NOIMPACT;
	if (f & (1u << 5))  out |= SURF_NOMARKS;
	if (f & (1u << 7))  out |= SURF_NODRAW;
	if (f & (1u << 8))  out |= SURF_NODRAW; // Q3 SURF_HINT
	if (f & (1u << 9))  out |= SURF_NODRAW; // Q3 SURF_SKIP
	if (f & (1u << 12)) out |= SURF_METALSTEPS;
	if (f & (1u << 13)) out |= SURF_NOSTEPS;
	if (f & (1u << 17)) out |= SURF_NODLIGHT;
	return out;
}

uint32_t MapIbspContentFlags(uint32_t f)
{
	// Q3/EF1 IBSP v46 content flags -> DF3 RBSP bit layout.
	uint32_t out = 0;
	if (f & (1u << 0))  out |= CONTENTS_SOLID;
	if (f & (1u << 3))  out |= CONTENTS_LAVA;
	if (f & (1u << 4))  out |= CONTENTS_SLIME;
	if (f & (1u << 5))  out |= CONTENTS_WATER;
	if (f & (1u << 6))  out |= CONTENTS_FOG;
	if (f & (1u << 16)) out |= CONTENTS_PLAYERCLIP;
	if (f & (1u << 17)) out |= CONTENTS_MONSTERCLIP;
	if (f & (1u << 18)) out |= CONTENTS_TELEPORTER;
	if (f & (1u << 27)) out |= CONTENTS_DETAIL;
	if (f & (1u << 29)) out |= CONTENTS_TRANSLUCENT;
	if (f & (1u << 31)) out |= CONTENTS_NODROP;
	return out;
}

uint32_t MapEf2ContentFlags(uint32_t f)
{
	uint32_t out = 0;
	if (f & (1u << 0))  out |= CONTENTS_SOLID;
	if (f & (1u << 3))  out |= CONTENTS_LAVA;
	if (f & (1u << 4))  out |= CONTENTS_SLIME;
	if (f & (1u << 5))  out |= CONTENTS_WATER;
	if (f & (1u << 6))  out |= CONTENTS_FOG;
	if (f & (1u << 7))  out |= CONTENTS_LADDER;
	if (f & (1u << 11)) out |= CONTENTS_TELEPORTER;
	if (f & (1u << 16)) out |= CONTENTS_PLAYERCLIP;
	if (f & (1u << 17)) out |= CONTENTS_MONSTERCLIP;
	if (f & (1u << 19)) out |= CONTENTS_SHOTCLIP;
	if (f & (1u << 22)) out |= CONTENTS_BOTCLIP;
	if (f & (1u << 27)) out |= CONTENTS_DETAIL;
	if (f & (1u << 29)) out |= CONTENTS_TRANSLUCENT;
	if (f & (1u << 31)) out |= CONTENTS_NODROP;
	return out;
}
constexpr int kLumpEntities = 0;
constexpr int kLumpShaders = 1;
constexpr int kLumpPlanes = 2;
constexpr int kLumpLeafs = 4;
constexpr int kLumpModels = 7;
constexpr int kLumpBrushes = 8;
constexpr int kLumpBrushSides = 9;
constexpr int kLumpDrawVerts = 10;
constexpr int kLumpDrawIndexes = 11;
constexpr int kLumpFogs = 12;
constexpr int kLumpSurfaces = 13;
constexpr int kLumpLightmaps = 14;
constexpr int kLumpLightGrid = 15;
constexpr int kLumpVisibility = 16;
constexpr int kLumpLightArray = 17;

constexpr int kMstPlanar = 1;
constexpr int kMstPatch = 2;
constexpr int kMstTriSoup = 3;
constexpr int kMstFlare = 4;
constexpr int kMstTerrain = 5;

struct LumpSpan
{
	const uint8_t* ptr = nullptr;
	uint32_t len = 0;
};

uint16_t RdU16(const uint8_t* p)
{
	return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

uint32_t RdU32(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

int32_t RdI32(const uint8_t* p) { return (int32_t)RdU32(p); }

float RdF32(const uint8_t* p)
{
	const uint32_t b = RdU32(p);
	float f = 0.0f;
	std::memcpy(&f, &b, sizeof(f));
	return f;
}

std::string CleanShaderStem(const uint8_t* raw, size_t maxLen)
{
	size_t n = 0;
	while (n < maxLen && raw[n] != '\0')
		++n;
	std::string s(reinterpret_cast<const char*>(raw), n);
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	// Strip common image extension if present.
	for (const char* ext : { ".tga", ".jpg", ".jpeg", ".png", ".dds" })
	{
		const size_t el = std::strlen(ext);
		if (s.size() > el && s.compare(s.size() - el, el, ext) == 0)
		{
			s.resize(s.size() - el);
			break;
		}
	}
	return s;
}

// Parse worldspawn key-values (and misc_skyportal) from Q3 entity string.
void ParseEntityMetadata(const std::string& ents, df3convert::LevelSource& dst)
{
	size_t p = 0;
	const size_t n = ents.size();
	auto skipWs = [&]() {
		while (p < n && (ents[p] == ' ' || ents[p] == '\t' || ents[p] == '\r' || ents[p] == '\n'))
			++p;
	};
	auto readTok = [&](std::string& out) -> bool {
		skipWs();
		if (p >= n)
			return false;
		if (ents[p] == '"')
		{
			++p;
			const size_t s = p;
			while (p < n && ents[p] != '"')
				++p;
			out.assign(ents.data() + s, p - s);
			if (p < n)
				++p;
			return true;
		}
		const size_t s = p;
		while (p < n && ents[p] != ' ' && ents[p] != '\t' && ents[p] != '\r' && ents[p] != '\n')
			++p;
		out.assign(ents.data() + s, p - s);
		return true;
	};

	std::string tok;
	while (readTok(tok))
	{
		if (tok != "{")
			continue;
		std::map<std::string, std::string> kv;
		while (readTok(tok) && tok != "}")
		{
			std::string val;
			if (!readTok(val))
				break;
			std::string lk = tok;
			for (char& c : lk)
				c = (char)std::tolower((unsigned char)c);
			kv[lk] = val;
		}
		const std::string cn = kv.count("classname") ? kv["classname"] : "";
		if (cn == "worldspawn")
		{
			if (kv.count("distancecull"))
				dst.info.distanceCull = std::strtof(kv["distancecull"].c_str(), nullptr);
			if (kv.count("gridsize"))
			{
				float g[3] = { 64, 64, 128 };
				if (std::sscanf(kv["gridsize"].c_str(), "%f %f %f", &g[0], &g[1], &g[2]) == 3)
					std::memcpy(dst.info.gridSize, g, sizeof(g));
			}
		}
	}
}

// Q3/OpenJK Com_BlockChecksum (MD4 XOR 4 words) so D1 retail .navNEW matches!
uint32_t Q3BlockChecksum(const uint8_t* data, size_t len)
{
	// Minimal RFC 1320 MD4 matching src/core/md4.cpp::Com_BlockChecksum.
	auto rotl = [](uint32_t x, int n) -> uint32_t { return (x << n) | (x >> (32 - n)); };
	uint32_t A = 0x67452301u, B = 0xefcdab89u, C = 0x98badcfeu, D = 0x10325476u;

	const uint64_t bitLen = (uint64_t)len * 8ull;
	const size_t padLen = ((len % 64) < 56) ? (56 - (len % 64)) : (120 - (len % 64));
	std::vector<uint8_t> msg;
	msg.reserve(len + padLen + 8);
	msg.insert(msg.end(), data, data + len);
	msg.push_back(0x80u);
	msg.insert(msg.end(), padLen - 1, 0u);
	for (int i = 0; i < 8; ++i)
		msg.push_back((uint8_t)((bitLen >> (i * 8)) & 0xFFu));

	for (size_t off = 0; off < msg.size(); off += 64)
	{
		uint32_t X[16];
		for (int i = 0; i < 16; ++i)
			X[i] = RdU32(msg.data() + off + i * 4);
		uint32_t a = A, b = B, c = C, d = D;

		// Round 1
		auto R1 = [&](uint32_t& aa, uint32_t bb, uint32_t cc, uint32_t dd, int k, int s) {
			aa = rotl(aa + ((bb & cc) | ((~bb) & dd)) + X[k], s);
		};
		R1(a, b, c, d, 0, 3);  R1(d, a, b, c, 1, 7);  R1(c, d, a, b, 2, 11);  R1(b, c, d, a, 3, 19);
		R1(a, b, c, d, 4, 3);  R1(d, a, b, c, 5, 7);  R1(c, d, a, b, 6, 11);  R1(b, c, d, a, 7, 19);
		R1(a, b, c, d, 8, 3);  R1(d, a, b, c, 9, 7);  R1(c, d, a, b, 10, 11); R1(b, c, d, a, 11, 19);
		R1(a, b, c, d, 12, 3); R1(d, a, b, c, 13, 7); R1(c, d, a, b, 14, 11); R1(b, c, d, a, 15, 19);

		// Round 2
		auto R2 = [&](uint32_t& aa, uint32_t bb, uint32_t cc, uint32_t dd, int k, int s) {
			aa = rotl(aa + ((bb & cc) | (bb & dd) | (cc & dd)) + X[k] + 0x5A827999u, s);
		};
		R2(a, b, c, d, 0, 3); R2(d, a, b, c, 4, 5); R2(c, d, a, b, 8, 9);  R2(b, c, d, a, 12, 13);
		R2(a, b, c, d, 1, 3); R2(d, a, b, c, 5, 5); R2(c, d, a, b, 9, 9);  R2(b, c, d, a, 13, 13);
		R2(a, b, c, d, 2, 3); R2(d, a, b, c, 6, 5); R2(c, d, a, b, 10, 9); R2(b, c, d, a, 14, 13);
		R2(a, b, c, d, 3, 3); R2(d, a, b, c, 7, 5); R2(c, d, a, b, 11, 9); R2(b, c, d, a, 15, 13);

		// Round 3
		auto R3 = [&](uint32_t& aa, uint32_t bb, uint32_t cc, uint32_t dd, int k, int s) {
			aa = rotl(aa + (bb ^ cc ^ dd) + X[k] + 0x6ED9EBA1u, s);
		};
		R3(a, b, c, d, 0, 3); R3(d, a, b, c, 8, 9);  R3(c, d, a, b, 4, 11); R3(b, c, d, a, 12, 15);
		R3(a, b, c, d, 2, 3); R3(d, a, b, c, 10, 9); R3(c, d, a, b, 6, 11); R3(b, c, d, a, 14, 15);
		R3(a, b, c, d, 1, 3); R3(d, a, b, c, 9, 9);  R3(c, d, a, b, 5, 11); R3(b, c, d, a, 13, 15);
		R3(a, b, c, d, 3, 3); R3(d, a, b, c, 11, 9); R3(c, d, a, b, 7, 11); R3(b, c, d, a, 15, 15);

		A += a;
		B += b;
		C += c;
		D += d;
	}
	return A ^ B ^ C ^ D;
}

} // namespace

bool ExtractBspToLevelSource(const uint8_t* data,
							 size_t size,
							 df3convert::LevelSource& outSrc,
							 dfl::LightFile* outLight,
							 BspExtractStats* stats,
							 std::string& err,
							 bool discardRetailLight)
{
	outSrc = df3convert::LevelSource{};
	if (outLight)
		*outLight = dfl::LightFile{};
	err.clear();

	if (!data || size < 12)
	{
		err = "BSP too small for header";
		return false;
	}
	const uint32_t ident = RdU32(data);
	const uint32_t version = RdU32(data + 4);
	const bool isEf2 = (ident == kEf2Ident && version == kEf2Version);
	const bool isRbsp = (ident == kRbspIdent && version == kRbspVersion);
	const bool isIbsp = (ident == kIbspIdent && version == kIbspVersion);
	if (!isRbsp && !isEf2 && !isIbsp)
	{
		err = "BSP header is neither RBSP v1, IBSP v46, nor EF2! v20";
		return false;
	}

	LumpSpan lumps[kHeaderLumps];
	if (isRbsp || isIbsp)
	{
		const int nLumps = isIbsp ? kIbspHeaderLumps : kHeaderLumps;
		const size_t headerBytes = 8 + (size_t)nLumps * 8;
		if (size < headerBytes)
		{
			err = "BSP too small for Q3/RBSP header";
			return false;
		}
		for (int i = 0; i < nLumps; ++i)
		{
			const uint32_t ofs = RdU32(data + 8 + i * 8);
			const uint32_t len = RdU32(data + 8 + i * 8 + 4);
			if (ofs > size || len > size - ofs)
			{
				err = "BSP lump " + std::to_string(i) + " out of bounds";
				return false;
			}
			lumps[i] = { data + ofs, len };
		}
	}
	else
	{
		const size_t headerBytes = 12 + (size_t)kEf2HeaderLumps * 8;
		if (size < headerBytes)
		{
			err = "BSP too small for EF2! header";
			return false;
		}
		LumpSpan raw[kEf2HeaderLumps];
		for (int i = 0; i < kEf2HeaderLumps; ++i)
		{
			const uint32_t ofs = RdU32(data + 12 + i * 8);
			const uint32_t len = RdU32(data + 12 + i * 8 + 4);
			if (ofs > size || len > size - ofs)
			{
				err = "EF2 BSP lump " + std::to_string(i) + " out of bounds";
				return false;
			}
			raw[i] = { data + ofs, len };
		}
		lumps[kLumpEntities]    = raw[16];
		lumps[kLumpShaders]     = raw[0];
		lumps[kLumpPlanes]      = raw[1];
		lumps[kLumpLeafs]       = raw[10];
		lumps[kLumpModels]      = raw[15];
		lumps[kLumpBrushes]     = raw[13];
		lumps[kLumpBrushSides]  = raw[12];
		lumps[kLumpDrawVerts]   = raw[6];
		lumps[kLumpDrawIndexes] = raw[7];
		lumps[kLumpFogs]        = raw[14];
		lumps[kLumpSurfaces]    = raw[5];
		lumps[kLumpLightmaps]   = raw[2];
		lumps[kLumpVisibility]  = raw[17];
	}

	outSrc.info.navChecksum = Q3BlockChecksum(data, size);

	// 1. Shaders / Materials (72B RBSP, 76B EF2)
	const uint32_t shaderStride = isEf2 ? 76u : 72u;
	if ((lumps[kLumpShaders].len % shaderStride) != 0)
	{
		err = "BSP LUMP_SHADERS size invalid";
		return false;
	}
	const uint32_t numShaders = lumps[kLumpShaders].len / shaderStride;
	outSrc.materials.resize(numShaders);
	for (uint32_t i = 0; i < numShaders; ++i)
	{
		const uint8_t* p = lumps[kLumpShaders].ptr + (size_t)i * shaderStride;
		outSrc.materials[i].name = dfw::CanonicalizePath(CleanShaderStem(p, 64));
		const uint32_t rawSurf = RdU32(p + 64);
		const uint32_t rawCont = RdU32(p + 68);
		const uint32_t mappedSurf = isEf2 ? MapEf2SurfaceFlags(rawSurf)
										  : (isIbsp ? MapIbspSurfaceFlags(rawSurf) : rawSurf);
		const uint32_t mappedCont = isEf2 ? MapEf2ContentFlags(rawCont)
										  : (isIbsp ? MapIbspContentFlags(rawCont) : rawCont);
		outSrc.materials[i].surfaceFlags = dfw::SanitizeSurfaceFlags(mappedSurf);
		outSrc.materials[i].contentFlags = dfw::SanitizeContentFlags(mappedCont);
		// Detect first sky shader for SKY_ block (DF3 kSurfSky = 0x2000).
		if (!outSrc.hasSky && (outSrc.materials[i].surfaceFlags & dfw::kSurfSky) != 0)
		{
			outSrc.hasSky = true;
			outSrc.sky.skyMaterial = outSrc.materials[i].name;
			// Space / portal / night skies must not inherit dfw::Sky's default daytime Earth blue dome.
			std::string lowSky = outSrc.sky.skyMaterial;
			for (char& ch : lowSky)
				ch = (char)std::tolower((unsigned char)ch);
			if (lowSky.find("skyportal") != std::string::npos ||
				lowSky.find("junk_sky") != std::string::npos ||
				lowSky.find("nightsky") != std::string::npos ||
				lowSky.find("stardome") != std::string::npos ||
				lowSky.find("space") != std::string::npos ||
				lowSky.find("nebula") != std::string::npos ||
				lowSky.find("stars") != std::string::npos ||
				lowSky.find("black") != std::string::npos)
			{
				outSrc.sky.sunColor[0] = outSrc.sky.sunColor[1] = outSrc.sky.sunColor[2] = 0.0f;
				outSrc.sky.zenithColor[0] = outSrc.sky.zenithColor[1] = outSrc.sky.zenithColor[2] = 0.0f;
				outSrc.sky.horizonColor[0] = outSrc.sky.horizonColor[1] = outSrc.sky.horizonColor[2] = 0.0f;
			}
		}
	}

	// 2. Entities
	if (lumps[kLumpEntities].len > 0)
	{
		size_t elen = lumps[kLumpEntities].len;
		while (elen > 0 && lumps[kLumpEntities].ptr[elen - 1] == '\0')
			--elen;
		outSrc.entities.assign(reinterpret_cast<const char*>(lumps[kLumpEntities].ptr), elen);
		ParseEntityMetadata(outSrc.entities, outSrc);
	}

	// 3. Planes (16B each)
	if ((lumps[kLumpPlanes].len % 16) != 0)
	{
		err = "BSP LUMP_PLANES size invalid";
		return false;
	}
	const uint32_t numPlanes = lumps[kLumpPlanes].len / 16;
	outSrc.planes.resize(numPlanes);
	for (uint32_t i = 0; i < numPlanes; ++i)
	{
		const uint8_t* p = lumps[kLumpPlanes].ptr + (size_t)i * 16;
		outSrc.planes[i].normal[0] = RdF32(p + 0);
		outSrc.planes[i].normal[1] = RdF32(p + 4);
		outSrc.planes[i].normal[2] = RdF32(p + 8);
		outSrc.planes[i].dist = RdF32(p + 12);
	}

	// 4. Brushsides (RBSP: 12B planeNum/shaderNum/drawSurfNum; IBSP: 8B planeNum/shaderNum; EF2: 8B shaderNum/planeNum)
	const uint32_t brushSideStride = isRbsp ? 12u : 8u;
	if ((lumps[kLumpBrushSides].len % brushSideStride) != 0)
	{
		err = "BSP LUMP_BRUSHSIDES size invalid";
		return false;
	}
	const uint32_t numBrushSides = lumps[kLumpBrushSides].len / brushSideStride;
	outSrc.brushSides.resize(numBrushSides);
	for (uint32_t i = 0; i < numBrushSides; ++i)
	{
		const uint8_t* p = lumps[kLumpBrushSides].ptr + (size_t)i * brushSideStride;
		const uint32_t planeNum = isEf2 ? RdU32(p + 4) : RdU32(p + 0);
		const uint32_t shaderNum = isEf2 ? RdU32(p + 0) : RdU32(p + 4);
		if (planeNum >= numPlanes || shaderNum >= numShaders)
		{
			err = "BSP brushside references invalid plane or shader";
			return false;
		}
		outSrc.brushSides[i].planeNum = planeNum;
		outSrc.brushSides[i].materialIdx = shaderNum;
		outSrc.brushSides[i].surfaceFlags = outSrc.materials[shaderNum].surfaceFlags;
	}

	// 5. Brushes (12B: RBSP firstSide/numSides/shaderNum; EF2 numSides/firstSide/shaderNum)
	if ((lumps[kLumpBrushes].len % 12) != 0)
	{
		err = "BSP LUMP_BRUSHES size invalid";
		return false;
	}
	const uint32_t numBrushes = lumps[kLumpBrushes].len / 12;
	outSrc.brushes.resize(numBrushes);
	for (uint32_t i = 0; i < numBrushes; ++i)
	{
		const uint8_t* p = lumps[kLumpBrushes].ptr + (size_t)i * 12;
		const uint32_t firstSide = isEf2 ? RdU32(p + 4) : RdU32(p + 0);
		const uint32_t sideCount = isEf2 ? RdU32(p + 0) : RdU32(p + 4);
		const uint32_t shaderNum = RdU32(p + 8);
		if (firstSide > numBrushSides || sideCount > numBrushSides - firstSide || shaderNum >= numShaders)
		{
			err = "BSP brush invalid";
			return false;
		}
		auto& b = outSrc.brushes[i];
		b.firstSide = firstSide;
		b.sideCount = sideCount;
		b.contentFlags = outSrc.materials[shaderNum].contentFlags;
		if (sideCount >= 6)
		{
			// Exact Q3 CM_BoundBrush axial bounds from first 6 sides.
			b.mins[0] = -outSrc.planes[outSrc.brushSides[firstSide + 0].planeNum].dist;
			b.maxs[0] = outSrc.planes[outSrc.brushSides[firstSide + 1].planeNum].dist;
			b.mins[1] = -outSrc.planes[outSrc.brushSides[firstSide + 2].planeNum].dist;
			b.maxs[1] = outSrc.planes[outSrc.brushSides[firstSide + 3].planeNum].dist;
			b.mins[2] = -outSrc.planes[outSrc.brushSides[firstSide + 4].planeNum].dist;
			b.maxs[2] = outSrc.planes[outSrc.brushSides[firstSide + 5].planeNum].dist;
		}
	}

	// 6. Models (40B each: mins[3], maxs[3], firstSurface, numSurfaces, firstBrush, numBrushes)
	if ((lumps[kLumpModels].len % 40) != 0)
	{
		err = "BSP LUMP_MODELS size invalid";
		return false;
	}
	const uint32_t numModels = lumps[kLumpModels].len / 40;
	if (numModels == 0)
	{
		err = "BSP has 0 models";
		return false;
	}
	const uint32_t surfStride = isEf2 ? 132u : (isIbsp ? 104u : 148u);
	if ((lumps[kLumpSurfaces].len % surfStride) != 0)
	{
		err = "BSP LUMP_SURFACES size invalid";
		return false;
	}
	const uint32_t numSurfaces = lumps[kLumpSurfaces].len / surfStride;
	std::vector<uint32_t> surfToModel(numSurfaces, 0u);
	outSrc.models.resize(numModels);
	for (uint32_t i = 0; i < numModels; ++i)
	{
		const uint8_t* p = lumps[kLumpModels].ptr + (size_t)i * 40;
		auto& m = outSrc.models[i];
		for (int a = 0; a < 3; ++a)
			m.mins[a] = RdF32(p + a * 4);
		for (int a = 0; a < 3; ++a)
			m.maxs[a] = RdF32(p + 12 + a * 4);
		const uint32_t firstSurf = RdU32(p + 24);
		const uint32_t surfCount = RdU32(p + 28);
		m.firstBrush = RdU32(p + 32);
		m.brushCount = RdU32(p + 36);
		if (firstSurf > numSurfaces || surfCount > numSurfaces - firstSurf)
		{
			err = "BSP model surface range out of bounds";
			return false;
		}
		for (uint32_t s = 0; s < surfCount; ++s)
			surfToModel[firstSurf + s] = i;
		uint32_t contents = 0;
		for (uint32_t b = 0; b < m.brushCount && (m.firstBrush + b) < numBrushes; ++b)
			contents |= outSrc.brushes[m.firstBrush + b].contentFlags;
		m.contents = contents;
	}

	// 7. Leafs -> AreaCells + AreaPortals (48B each)
	if ((lumps[kLumpLeafs].len % 48) != 0)
	{
		err = "BSP LUMP_LEAFS size invalid";
		return false;
	}
	const uint32_t numLeafs = lumps[kLumpLeafs].len / 48;
	int32_t maxArea = 0;
	for (uint32_t i = 0; i < numLeafs; ++i)
	{
		const uint8_t* p = lumps[kLumpLeafs].ptr + (size_t)i * 48;
		const int32_t cluster = RdI32(p + 0);
		const int32_t area = RdI32(p + 4);
		if (area < 0 && cluster < 0)
			continue;
		dfw::AreaCell c;
		c.mins[0] = (float)RdI32(p + 8);
		c.mins[1] = (float)RdI32(p + 12);
		c.mins[2] = (float)RdI32(p + 16);
		c.maxs[0] = (float)RdI32(p + 20);
		c.maxs[1] = (float)RdI32(p + 24);
		c.maxs[2] = (float)RdI32(p + 28);
		c.area = area;
		c.cluster = cluster;
		if (c.area > maxArea)
			maxArea = c.area;
		outSrc.areaCells.push_back(c);
	}
	outSrc.areaCount = (uint32_t)(maxArea + 1);

	// 8. Visibility (8B header + bitset)
	if (lumps[kLumpVisibility].len >= 8)
	{
		const uint32_t nc = RdU32(lumps[kLumpVisibility].ptr + 0);
		const uint32_t rb = RdU32(lumps[kLumpVisibility].ptr + 4);
		const size_t need = (size_t)nc * (size_t)rb;
		if (lumps[kLumpVisibility].len >= 8 + need && need <= dfw::kMaxVisBytes)
		{
			outSrc.vis.numClusters = nc;
			outSrc.vis.rowBytes = rb;
			outSrc.vis.bits.assign(lumps[kLumpVisibility].ptr + 8, lumps[kLumpVisibility].ptr + 8 + need);
		}
	}

	// 9. Fogs (72B each: shader[64], brushNum, visibleSide)
	if ((lumps[kLumpFogs].len % 72) != 0)
	{
		err = "BSP LUMP_FOGS size invalid";
		return false;
	}
	const uint32_t numFogs = lumps[kLumpFogs].len / 72;
	outSrc.fogs.resize(numFogs);
	for (uint32_t i = 0; i < numFogs; ++i)
	{
		const uint8_t* p = lumps[kLumpFogs].ptr + (size_t)i * 72;
		auto& f = outSrc.fogs[i];
		f.material = CleanShaderStem(p, 64);
		const int32_t brushNum = RdI32(p + 64);
		const int32_t visSide = RdI32(p + 68);
		if (brushNum == -1)
		{
			outSrc.globalFog = (int32_t)i;
			std::memcpy(f.mins, outSrc.models[0].mins, sizeof(f.mins));
			std::memcpy(f.maxs, outSrc.models[0].maxs, sizeof(f.maxs));
		}
		else if (brushNum >= 0 && (uint32_t)brushNum < numBrushes)
		{
			const auto& b = outSrc.brushes[(size_t)brushNum];
			std::memcpy(f.mins, b.mins, sizeof(f.mins));
			std::memcpy(f.maxs, b.maxs, sizeof(f.maxs));
			if (visSide >= 0 && (uint32_t)visSide < b.sideCount)
			{
				const auto& pl = outSrc.planes[outSrc.brushSides[b.firstSide + (uint32_t)visSide].planeNum];
				f.hasSurface = true;
				f.surfacePlane[0] = -pl.normal[0];
				f.surfacePlane[1] = -pl.normal[1];
				f.surfacePlane[2] = -pl.normal[2];
				f.surfacePlane[3] = -pl.dist;
			}
		}
	}

	// 10. Surfaces (148B RBSP / 104B IBSP / 132B EF2) + DrawVerts (80B RBSP / 44B IBSP / 48B EF2) + DrawIndexes (4B)
	const uint32_t vertStride = isEf2 ? 48u : (isIbsp ? 44u : 80u);
	if ((lumps[kLumpDrawVerts].len % vertStride) != 0 || (lumps[kLumpDrawIndexes].len % 4) != 0)
	{
		err = "BSP drawverts or drawindexes lump size invalid";
		return false;
	}
	const uint32_t numVerts = lumps[kLumpDrawVerts].len / vertStride;
	const uint32_t numIndexes = lumps[kLumpDrawIndexes].len / 4;
	const uint32_t rawLmPagesTotal = lumps[kLumpLightmaps].len / (128u * 128u * 3u);

	bool anyOddLightmap = false;
	int32_t maxLmNum = -1;

	// Group surfaces by (model, material, fog, lightmap, attrBits) before emitting
	// SceneMesh so scene.glb stays compact and clean in Blender (1 mesh per material).
	struct SurfGroupKey
	{
		uint32_t modelIdx;
		uint32_t shaderNum;
		uint32_t attrBits;
		int32_t fogNum;
		int16_t lm;
		bool operator<(const SurfGroupKey& o) const
		{
			return std::tie(modelIdx, shaderNum, attrBits, fogNum, lm) <
				   std::tie(o.modelIdx, o.shaderNum, o.attrBits, o.fogNum, o.lm);
		}
	};
	std::map<SurfGroupKey, df3convert::SceneMesh> surfGroups;
	std::vector<df3convert::PatchInput> rawPatches;
	uint32_t skippedNotex = 0;

	auto getOrCreateGroup = [&](const SurfGroupKey& key) -> df3convert::SceneMesh& {
		auto it = surfGroups.find(key);
		if (it != surfGroups.end())
			return it->second;
		df3convert::SceneMesh sm;
		const std::string& matName = outSrc.materials[key.shaderNum].name;
		std::string shortName = matName;
		if (size_t slash = shortName.rfind('/'); slash != std::string::npos)
			shortName = shortName.substr(slash + 1);
		sm.name = (key.modelIdx == 0 ? "" : ("sub" + std::to_string(key.modelIdx) + "_")) + shortName + "_" +
				  std::to_string(surfGroups.size());
		sm.material = matName;
		sm.modelIdx = key.modelIdx;
		sm.regionIdx = 0;
		sm.attrBits = key.attrBits;
		sm.surfaceFlags = outSrc.materials[key.shaderNum].surfaceFlags;
		sm.fogNum = key.fogNum;
		sm.lightmapNum = key.lm;
		return surfGroups.emplace(key, std::move(sm)).first->second;
	};

	for (uint32_t si = 0; si < numSurfaces; ++si)
	{
		const uint8_t* sp = lumps[kLumpSurfaces].ptr + (size_t)si * surfStride;
		const uint32_t shaderNum = RdU32(sp + 0);
		const int32_t fogNum = RdI32(sp + 4);
		const int32_t surfType = RdI32(sp + 8);
		const uint32_t firstVert = RdU32(sp + 12);
		const uint32_t nVerts = RdU32(sp + 16);
		const uint32_t firstIdx = RdU32(sp + 20);
		const uint32_t nIdx = RdU32(sp + 24);

		if (shaderNum >= numShaders)
			continue;

		// Strip editor fallback notex faces in clean mode.
		if (discardRetailLight && outSrc.materials[shaderNum].name == "textures/radiant/notex")
		{
			skippedNotex++;
			continue;
		}

		int32_t ln0 = (isEf2 || isIbsp) ? RdI32(sp + 28) : RdI32(sp + 36);
		if ((isEf2 || isIbsp) && (ln0 < 0 || (ln0 & (1 << 30)) != 0 || (uint32_t)ln0 >= rawLmPagesTotal))
			ln0 = -1;
		// Preserve orthogonal BSP lightmap UV1 charts and page indices even when
		// discarding retail RGB lightmaps, so df3bake bakes clean seamless pages
		// instead of falling back to per-triangle auto-packing.
		int16_t lm0 = (ln0 >= 0) ? (int16_t)ln0 : dfw::kLightmapNone;
		if (ln0 >= 0)
		{
			if ((ln0 & 1) != 0)
				anyOddLightmap = true;
			if (ln0 > maxLmNum)
				maxLmNum = ln0;
		}

		if (surfType == kMstFlare && isRbsp)
		{
			dfw::Flare fl;
			fl.materialIdx = shaderNum;
			fl.origin[0] = RdF32(sp + 92);
			fl.origin[1] = RdF32(sp + 96);
			fl.origin[2] = RdF32(sp + 100);
			fl.color[0] = RdF32(sp + 104);
			fl.color[1] = RdF32(sp + 108);
			fl.color[2] = RdF32(sp + 112);
			fl.normal[0] = RdF32(sp + 128);
			fl.normal[1] = RdF32(sp + 132);
			fl.normal[2] = RdF32(sp + 136);
			fl.fogNum = fogNum;
			outSrc.flares.push_back(fl);
			continue;
		}

		if (firstVert > numVerts || nVerts > numVerts - firstVert || nVerts == 0)
			continue;

		uint32_t attrBits = discardRetailLight ? 0u : dfw::kAttrColor;
		if (lm0 >= 0)
			attrBits |= dfw::kAttrUv1;

		const size_t uv1Ofs = isEf2 ? 40u : 20u;
		const size_t nrmOfs = isEf2 ? 20u : (isIbsp ? 28u : 52u);
		const size_t colOfs = isEf2 ? 32u : (isIbsp ? 40u : 64u);

		if (surfType == kMstPatch)
		{
			const uint32_t pw = (isEf2 || isIbsp) ? RdU32(sp + 96) : RdU32(sp + 140);
			const uint32_t ph = (isEf2 || isIbsp) ? RdU32(sp + 100) : RdU32(sp + 144);
			if (pw < 3 || ph < 3 || (pw & 1u) == 0 || (ph & 1u) == 0 || pw * ph != nVerts)
				continue;
			df3convert::PatchInput patch;
			patch.width = pw;
			patch.height = ph;
			patch.regionIdx = 0;
			patch.modelIdx = surfToModel[si];
			patch.materialIdx = shaderNum;
			patch.attrBits = attrBits;
			patch.surfaceFlags = outSrc.materials[shaderNum].surfaceFlags;
			patch.contentFlags = outSrc.materials[shaderNum].contentFlags;
			patch.fogNum = fogNum;
			patch.lightmapNum = lm0;
			patch.ctrl.resize(nVerts);
			for (uint32_t v = 0; v < nVerts; ++v)
			{
				const uint8_t* vp = lumps[kLumpDrawVerts].ptr + (size_t)(firstVert + v) * vertStride;
				auto& cv = patch.ctrl[v];
				cv.pos[0] = RdF32(vp + 0);
				cv.pos[1] = RdF32(vp + 4);
				cv.pos[2] = RdF32(vp + 8);
				cv.uv0[0] = RdF32(vp + 12);
				cv.uv0[1] = RdF32(vp + 16);
				cv.uv1[0] = RdF32(vp + uv1Ofs);
				cv.uv1[1] = RdF32(vp + uv1Ofs + 4);
				cv.normal[0] = RdF32(vp + nrmOfs);
				cv.normal[1] = RdF32(vp + nrmOfs + 4);
				cv.normal[2] = RdF32(vp + nrmOfs + 8);
				std::memcpy(cv.color, vp + colOfs, 4);
			}
			rawPatches.push_back(std::move(patch));
		}
		else if (surfType == kMstPlanar || surfType == kMstTriSoup || (isEf2 && surfType == kMstTerrain))
		{
			if ((isEf2 || isIbsp) && (outSrc.materials[shaderNum].surfaceFlags & SURF_NODRAW) != 0)
				continue;
			if (firstIdx > numIndexes || nIdx > numIndexes - firstIdx || nIdx == 0 || (nIdx % 3) != 0)
				continue;
			SurfGroupKey key{ surfToModel[si], shaderNum, attrBits, fogNum, lm0 };
			df3convert::SceneMesh& sm = getOrCreateGroup(key);
			const uint32_t baseV = (uint32_t)(sm.positions.size() / 3);
			for (uint32_t v = 0; v < nVerts; ++v)
			{
				const uint8_t* vp = lumps[kLumpDrawVerts].ptr + (size_t)(firstVert + v) * vertStride;
				sm.positions.push_back(RdF32(vp + 0));
				sm.positions.push_back(RdF32(vp + 4));
				sm.positions.push_back(RdF32(vp + 8));
				sm.uv0.push_back(RdF32(vp + 12));
				sm.uv0.push_back(RdF32(vp + 16));
				if (attrBits & dfw::kAttrUv1)
				{
					sm.uv1.push_back(RdF32(vp + uv1Ofs));
					sm.uv1.push_back(RdF32(vp + uv1Ofs + 4));
				}
				sm.normals.push_back(RdF32(vp + nrmOfs));
				sm.normals.push_back(RdF32(vp + nrmOfs + 4));
				sm.normals.push_back(RdF32(vp + nrmOfs + 8));
				if (attrBits & dfw::kAttrColor)
					sm.colors.insert(sm.colors.end(), vp + colOfs, vp + colOfs + 4);
			}
			for (uint32_t k = 0; k < nIdx; ++k)
			{
				const uint32_t rel = RdU32(lumps[kLumpDrawIndexes].ptr + (size_t)(firstIdx + k) * 4);
				if (rel >= nVerts)
				{
					err = "BSP draw index exceeds surface vertex count";
					return false;
				}
				sm.indices.push_back(baseV + rel);
			}
			// EF2 MST_TERRAIN patches have no brushes; emit collision meshes so actors don't fall through terrain.
			if (isEf2 && surfType == kMstTerrain && outSrc.materials[shaderNum].contentFlags != 0)
			{
				df3convert::AuthoredColMesh cm;
				cm.modelIdx = surfToModel[si];
				cm.contentFlags = outSrc.materials[shaderNum].contentFlags;
				cm.surfaceFlags = outSrc.materials[shaderNum].surfaceFlags;
				cm.materialIdx = shaderNum;
				cm.vertices.reserve((size_t)nVerts * 3u);
				for (uint32_t v = 0; v < nVerts; ++v)
				{
					const uint8_t* vp = lumps[kLumpDrawVerts].ptr + (size_t)(firstVert + v) * vertStride;
					cm.vertices.push_back(RdF32(vp + 0));
					cm.vertices.push_back(RdF32(vp + 4));
					cm.vertices.push_back(RdF32(vp + 8));
				}
				cm.indices.reserve(nIdx);
				for (uint32_t k = 0; k < nIdx; ++k)
					cm.indices.push_back(RdU32(lumps[kLumpDrawIndexes].ptr + (size_t)(firstIdx + k) * 4));
				outSrc.extraColMeshes.push_back(std::move(cm));
			}
		}
	}

	// Bake Bezier patches once into regular triangle meshes in scene.glb (+ collision colmeshes).
	// GEO-01: finer 1.5-unit curve error for smoother Starfleet corridors, arches, and domes.
	if (!rawPatches.empty())
	{
		df3convert::TessOptions topt;
		topt.mode = df3convert::PatchMode::Adaptive;
		topt.subdivisions = 1.5f;
		std::vector<df3convert::TessMesh> tessMeshes;
		if (!df3convert::TessellatePatches(rawPatches, topt, tessMeshes, err))
			return false;
		for (size_t i = 0; i < rawPatches.size(); ++i)
		{
			const auto& p = rawPatches[i];
			const auto& tm = tessMeshes[i];
			if (tm.positions.empty() || tm.indices.empty())
				continue;
			if ((p.surfaceFlags & SURF_NODRAW) == 0)
			{
				SurfGroupKey key{ p.modelIdx, p.materialIdx, p.attrBits, p.fogNum, p.lightmapNum };
				df3convert::SceneMesh& sm = getOrCreateGroup(key);
				const uint32_t baseV = (uint32_t)(sm.positions.size() / 3);
				sm.positions.insert(sm.positions.end(), tm.positions.begin(), tm.positions.end());
				sm.normals.insert(sm.normals.end(), tm.normals.begin(), tm.normals.end());
				sm.uv0.insert(sm.uv0.end(), tm.uv0.begin(), tm.uv0.end());
				if (p.attrBits & dfw::kAttrUv1)
					sm.uv1.insert(sm.uv1.end(), tm.uv1.begin(), tm.uv1.end());
				if (p.attrBits & dfw::kAttrColor)
					sm.colors.insert(sm.colors.end(), tm.colors.begin(), tm.colors.end());
				for (uint32_t idx : tm.indices)
					sm.indices.push_back(baseV + idx);
			}
			if (p.contentFlags != 0)
			{
				df3convert::AuthoredColMesh cm;
				cm.modelIdx = p.modelIdx;
				cm.contentFlags = p.contentFlags;
				cm.surfaceFlags = p.surfaceFlags;
				cm.materialIdx = p.materialIdx;
				cm.vertices = tm.positions;
				cm.indices = tm.indices;
				outSrc.extraColMeshes.push_back(std::move(cm));
			}
		}
	}

	outSrc.meshes.reserve(surfGroups.size());
	for (auto& kv : surfGroups)
		outSrc.meshes.push_back(std::move(kv.second));

	// Remap even-only lightmap indices if retail RBSP paired lightmaps with deluxe maps.
	const bool bspHasDeluxe = (isRbsp && !anyOddLightmap && maxLmNum >= 2 && (lumps[kLumpLightmaps].len / (128u * 128u * 3u)) >= 2u);
	if (bspHasDeluxe && (!outLight || discardRetailLight))
	{
		for (auto& sm : outSrc.meshes)
			if (sm.lightmapNum >= 0)
				sm.lightmapNum /= 2;
	}

	// 11. Optional transitional retail lightmaps + 4-style lightgrid -> dfl::LightFile
	if (outLight && !discardRetailLight)
	{
		outLight->bakerVersion = dfl::kBakerRetailTransitional;
		outLight->lightmapFormat = dfl::LightmapFormat::Rgba8Srgb;

		const size_t lmPageBytes = 128 * 128 * 3;
		const uint32_t rawPages = lumps[kLumpLightmaps].len / (uint32_t)lmPageBytes;
		const bool hasDeluxe = (isRbsp && !anyOddLightmap && rawPages >= 2 && (rawPages % 2) == 0 && maxLmNum >= 0);
		outLight->hasDeluxe = hasDeluxe;

		if (rawPages > 0)
		{
			const uint32_t step = hasDeluxe ? 2u : 1u;
			for (uint32_t pi = 0; pi < rawPages; pi += step)
			{
				dfl::LightmapPage page;
				page.width = 128;
				page.height = 128;
				page.pixels.resize(128 * 128 * 4);
				const uint8_t* rgb = lumps[kLumpLightmaps].ptr + (size_t)pi * lmPageBytes;
				for (size_t t = 0; t < 128 * 128; ++t)
				{
					page.pixels[t * 4 + 0] = rgb[t * 3 + 0];
					page.pixels[t * 4 + 1] = rgb[t * 3 + 1];
					page.pixels[t * 4 + 2] = rgb[t * 3 + 2];
					page.pixels[t * 4 + 3] = 255u;
				}
				if (hasDeluxe)
				{
					page.deluxe.resize(128 * 128 * 4);
					const uint8_t* drgb = lumps[kLumpLightmaps].ptr + (size_t)(pi + 1) * lmPageBytes;
					for (size_t t = 0; t < 128 * 128; ++t)
					{
						page.deluxe[t * 4 + 0] = drgb[t * 3 + 0];
						page.deluxe[t * 4 + 1] = drgb[t * 3 + 1];
						page.deluxe[t * 4 + 2] = drgb[t * 3 + 2];
						page.deluxe[t * 4 + 3] = 255u;
					}
				}
				outLight->pages.push_back(std::move(page));
			}
			// Remap even-only lightmap indices if deluxe paired them!
			if (hasDeluxe)
			{
				for (auto& sm : outSrc.meshes)
					if (sm.lightmapNum >= 0)
						sm.lightmapNum /= 2;
			}
		}

		// Lightgrid (30B dgrid_t + 2B LUMP_LIGHTARRAY indices)
		const uint32_t paletteCount = lumps[kLumpLightGrid].len / 30u;
		const uint32_t arrayCount = lumps[kLumpLightArray].len / 2u;
		if (paletteCount > 0 && arrayCount > 0)
		{
			auto& gr = outLight->grid;
			gr.format = dfl::LightGridFormat::U8Retail;
			std::memcpy(gr.cellSize, outSrc.info.gridSize, sizeof(gr.cellSize));
			for (int a = 0; a < 3; ++a)
			{
				if (gr.cellSize[a] <= 0.0f)
					gr.cellSize[a] = (a == 2) ? 128.0f : 64.0f;
				gr.origin[a] = gr.cellSize[a] * std::ceil(outSrc.models[0].mins[a] / gr.cellSize[a]);
				const float maxAligned = gr.cellSize[a] * std::floor(outSrc.models[0].maxs[a] / gr.cellSize[a]);
				const int b = (int)((maxAligned - gr.origin[a]) / gr.cellSize[a]) + 1;
				gr.bounds[a] = (b > 0) ? (uint32_t)b : 1u;
			}
			const uint64_t expected = (uint64_t)gr.bounds[0] * (uint64_t)gr.bounds[1] * (uint64_t)gr.bounds[2];
			if (expected == arrayCount)
			{
				gr.indices.resize(arrayCount);
				for (uint32_t i = 0; i < arrayCount; ++i)
				{
					const uint16_t raw = RdU16(lumps[kLumpLightArray].ptr + (size_t)i * 2);
					gr.indices[i] = (raw < paletteCount) ? (uint32_t)raw : 0u;
				}
				gr.palette.resize(paletteCount);
				for (uint32_t i = 0; i < paletteCount; ++i)
				{
					const uint8_t* gp = lumps[kLumpLightGrid].ptr + (size_t)i * 30;
					auto& cell = gr.palette[i];
					for (int s = 0; s < 4; ++s)
						for (int c = 0; c < 3; ++c)
							cell.ambient[s][c] = (float)gp[s * 3 + c];
					for (int s = 0; s < 4; ++s)
						for (int c = 0; c < 3; ++c)
							cell.direct[s][c] = (float)gp[12 + s * 3 + c];
					std::memcpy(cell.styles, gp + 24, 4);
					std::memcpy(cell.latLong, gp + 28, 2);
				}
				outLight->hasGrid = true;
			}
		}
	}

	if (stats)
	{
		stats->materials = (uint32_t)outSrc.materials.size();
		stats->models = (uint32_t)outSrc.models.size();
		stats->planarMeshes = (uint32_t)outSrc.meshes.size();
		stats->patches = (uint32_t)rawPatches.size();
		stats->flares = (uint32_t)outSrc.flares.size();
		stats->brushes = (uint32_t)outSrc.brushes.size();
		stats->skippedNotex = skippedNotex;
		stats->fogs = (uint32_t)outSrc.fogs.size();
		stats->lightmapPages = outLight ? (uint32_t)outLight->pages.size() : 0u;
		stats->lightGridCells = (outLight && outLight->hasGrid) ? (uint32_t)outLight->grid.indices.size() : 0u;
	}
	return true;
}

namespace
{

float SrgbToLinearMigrate(float c)
{
	c = std::clamp(c, 0.0f, 1.0f);
	return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

std::string ToLowerStr(std::string s)
{
	for (char& c : s)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return s;
}

bool ParseVec3Migrate(const std::string& s, float out[3])
{
	float a = 0.0f, b = 0.0f, c = 0.0f;
	if (std::sscanf(s.c_str(), "%f %f %f", &a, &b, &c) == 3)
	{
		out[0] = a;
		out[1] = b;
		out[2] = c;
		return true;
	}
	return false;
}

float ParseFloatMigrate(const std::string& s, float def)
{
	if (s.empty())
		return def;
	char* end = nullptr;
	const float v = std::strtof(s.c_str(), &end);
	return (end && end != s.c_str() && std::isfinite(v)) ? v : def;
}

int ParseIntMigrate(const std::string& s, int def)
{
	if (s.empty())
		return def;
	char* end = nullptr;
	const long v = std::strtol(s.c_str(), &end, 10);
	return (end && end != s.c_str()) ? static_cast<int>(v) : def;
}

struct MigrateEntityDict
{
	std::unordered_map<std::string, std::string> kv;
	std::string Get(const std::string& k, const std::string& def = "") const
	{
		auto it = kv.find(k);
		return (it != kv.end()) ? it->second : def;
	}
	bool Has(const std::string& k) const { return kv.find(k) != kv.end(); }
};

std::vector<MigrateEntityDict> ParseMigrateEntities(const std::string& text)
{
	std::vector<MigrateEntityDict> out;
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
	auto readQuoted = [&](std::string& s) -> bool {
		skipWs();
		if (i >= n || text[i] != '"')
			return false;
		++i;
		s.clear();
		while (i < n && text[i] != '"')
		{
			if (text[i] == '\\' && i + 1 < n)
				++i;
			s.push_back(text[i++]);
		}
		if (i < n && text[i] == '"')
			++i;
		return true;
	};
	while (true)
	{
		skipWs();
		if (i >= n)
			break;
		if (text[i] != '{')
		{
			++i;
			continue;
		}
		++i;
		MigrateEntityDict d;
		while (true)
		{
			skipWs();
			if (i >= n || text[i] == '}')
			{
				if (i < n)
					++i;
				break;
			}
			std::string k, v;
			if (!readQuoted(k))
			{
				++i;
				continue;
			}
			if (!readQuoted(v))
				break;
			d.kv[ToLowerStr(k)] = std::move(v);
		}
		out.push_back(std::move(d));
	}
	return out;
}

} // namespace

bool PopulateSkyFromShaderText(const std::string& shaderText,
							   dfw::SkyData& sky,
							   std::vector<dfw::Light>* outLights,
							   bool noShaderSun)
{
	if (sky.skyMaterial.empty() || shaderText.empty())
		return false;

	auto normLower = [](std::string s) {
		for (char& c : s)
		{
			if (c == '\\')
				c = '/';
			else
				c = (char)std::tolower((unsigned char)c);
		}
		return s;
	};

	const std::string target = normLower(sky.skyMaterial);

	// Tokenize Q3 shader text respecting // line comments, /* */ block comments, and braces.
	size_t i = 0;
	const size_t n = shaderText.size();
	auto skipWsAndComments = [&]() {
		while (i < n)
		{
			if (std::isspace((unsigned char)shaderText[i]))
			{
				++i;
			}
			else if (i + 1 < n && shaderText[i] == '/' && shaderText[i + 1] == '/')
			{
				i += 2;
				while (i < n && shaderText[i] != '\n')
					++i;
			}
			else if (i + 1 < n && shaderText[i] == '/' && shaderText[i + 1] == '*')
			{
				i += 2;
				while (i + 1 < n && !(shaderText[i] == '*' && shaderText[i + 1] == '/'))
					++i;
				if (i + 1 < n)
					i += 2;
			}
			else
			{
				break;
			}
		}
	};

	auto nextToken = [&](bool& crossedNewline) -> std::string {
		crossedNewline = false;
		while (i < n)
		{
			if (shaderText[i] == '\n')
			{
				crossedNewline = true;
				++i;
			}
			else if (std::isspace((unsigned char)shaderText[i]))
			{
				++i;
			}
			else if (i + 1 < n && shaderText[i] == '/' && shaderText[i + 1] == '/')
			{
				i += 2;
				while (i < n && shaderText[i] != '\n')
					++i;
			}
			else if (i + 1 < n && shaderText[i] == '/' && shaderText[i + 1] == '*')
			{
				i += 2;
				while (i + 1 < n && !(shaderText[i] == '*' && shaderText[i + 1] == '/'))
					++i;
				if (i + 1 < n)
					i += 2;
			}
			else
			{
				break;
			}
		}
		if (i >= n)
			return {};
		if (shaderText[i] == '{' || shaderText[i] == '}')
			return std::string(1, shaderText[i++]);
		if (shaderText[i] == '"')
		{
			++i;
			const size_t start = i;
			while (i < n && shaderText[i] != '"')
				++i;
			std::string tok = shaderText.substr(start, i - start);
			if (i < n && shaderText[i] == '"')
				++i;
			return tok;
		}
		const size_t start = i;
		while (i < n && !std::isspace((unsigned char)shaderText[i]) && shaderText[i] != '{' && shaderText[i] != '}')
			++i;
		return shaderText.substr(start, i - start);
	};

	(void)skipWsAndComments;

	while (i < n)
	{
		bool nl = false;
		std::string name = nextToken(nl);
		if (name.empty())
			break;
		if (name == "{" || name == "}")
			continue;
		std::string brace = nextToken(nl);
		if (brace != "{")
			continue;

		const bool matched = (normLower(name) == target);
		bool emittedSunLight = false;
		int depth = 1;
		while (depth > 0 && i < n)
		{
			std::string tok = nextToken(nl);
			if (tok.empty())
				break;
			if (tok == "{")
			{
				++depth;
				continue;
			}
			if (tok == "}")
			{
				--depth;
				continue;
			}
			if (!matched || depth != 1)
				continue;

			const std::string key = normLower(tok);
			if (key == "skyparms")
			{
				bool nl1 = false, nl2 = false, nl3 = false;
				const std::string outer = nextToken(nl1);
				const std::string cloudH = nextToken(nl2);
				const std::string inner = nextToken(nl3);
				(void)inner;
				if (!outer.empty() && outer != "-")
				{
					std::string normOuter = normLower(outer);
					// Remap legacy incomplete single-face JO starfield to DF3's 6-face starfield cubemap.
					if (normOuter == "textures/skies/stars" || normOuter == "texture/skies/stars")
						sky.cubemap = "texture/stars";
					else
						sky.cubemap = normOuter;
				}
				const float ch = std::strtof(cloudH.c_str(), nullptr);
				if (ch > 0.0f)
					sky.cloudHeight = ch;
			}
			else if (key == "q3map_sun" || key == "q3map_sunext" || key == "sun")
			{
				bool nls[6] = {};
				const float r = std::strtof(nextToken(nls[0]).c_str(), nullptr);
				const float g = std::strtof(nextToken(nls[1]).c_str(), nullptr);
				const float b = std::strtof(nextToken(nls[2]).c_str(), nullptr);
				const float intensity = std::strtof(nextToken(nls[3]).c_str(), nullptr);
				const float degrees = std::strtof(nextToken(nls[4]).c_str(), nullptr);
				const float elevation = std::strtof(nextToken(nls[5]).c_str(), nullptr);

				constexpr float kDeg2Rad = 3.14159265358979323846f / 180.0f;
				const float yaw = degrees * kDeg2Rad;
				const float pitch = elevation * kDeg2Rad;
				sky.sunDir[0] = std::cos(yaw) * std::cos(pitch);
				sky.sunDir[1] = std::sin(yaw) * std::cos(pitch);
				sky.sunDir[2] = std::sin(pitch);

				const float maxC = std::max(r, std::max(g, b));
				const float scale = std::clamp(intensity / 100.0f, 0.1f, 8.0f);
				if (maxC > 1e-4f)
				{
					sky.sunColor[0] = (r / maxC) * scale;
					sky.sunColor[1] = (g / maxC) * scale;
					sky.sunColor[2] = (b / maxC) * scale;
				}
				if (outLights && !noShaderSun && !emittedSunLight && intensity > 0.0f)
				{
					const float normC = (maxC > 1.5f) ? (1.0f / 255.0f) : 1.0f;
					dfw::Light sun{};
					sun.name = "q3map_sun";
					sun.type = dfw::LightType::Directional;
					// dfw::Light::direction is the direction light travels (-dirToSun).
					sun.direction[0] = -sky.sunDir[0];
					sun.direction[1] = -sky.sunDir[1];
					sun.direction[2] = -sky.sunDir[2];
					sun.color[0] = SrgbToLinearMigrate(r * normC);
					sun.color[1] = SrgbToLinearMigrate(g * normC);
					sun.color[2] = SrgbToLinearMigrate(b * normC);
					sun.intensity = std::clamp(intensity * 0.025f, 0.25f, 8.0f);
					outLights->push_back(std::move(sun));
					emittedSunLight = true;
				}
			}
		}

		if (matched)
			return true;
	}
	return false;
}

bool ExtractQ3LightsToLits(const std::string& entitiesText,
						   bool hasSky,
						   std::vector<dfw::Light>& outLights)
{
	const auto entities = ParseMigrateEntities(entitiesText);
	std::unordered_map<std::string, std::array<float, 3>> targetOrigins;
	bool noShaderSun = false;
	for (const auto& e : entities)
	{
		const std::string cls = ToLowerStr(e.Get("classname"));
		const std::string tn = ToLowerStr(e.Get("targetname"));
		if (!tn.empty() && e.Has("origin"))
		{
			std::array<float, 3> p{};
			if (ParseVec3Migrate(e.Get("origin"), p.data()))
				targetOrigins[tn] = p;
		}
		if (cls == "worldspawn" && ParseIntMigrate(e.Get("_noshadersun", "0"), 0) != 0)
			noShaderSun = true;
	}

	bool hasDirectionalSun = false;
	for (const auto& lt : outLights)
	{
		if (lt.type == dfw::LightType::Directional && lt.intensity > 0.0f)
		{
			hasDirectionalSun = true;
			break;
		}
	}

	constexpr float kPi = 3.14159265358979323846f;
	constexpr float kQ3EntityLightToHdr = 0.28f;
	constexpr int kEf2LightFlagDynamic = 16;  // SF_LIGHT_DYNAMIC (qfiles.h)
	constexpr int kEf2LightFlagNoWorld = 64;  // SF_LIGHT_NO_WORLD (entity-only fill)
	uint32_t lightIdx = 0;

	for (const auto& e : entities)
	{
		if (ToLowerStr(e.Get("classname")) != "light")
			continue;

		dfw::Light L{};
		if (!ParseVec3Migrate(e.Get("origin"), L.position))
			continue;

		const int spawnflags = ParseIntMigrate(e.Get("spawnflags", "0"), 0);
		const bool hasEf2Keys = e.Has("brightness") || e.Has("falloff_end_dist") || e.Has("falloff_start_dist");
		if (hasEf2Keys)
		{
			// Skip entity-only fill lights and script-switched dynamic lights from static bake (FIX-06).
			if ((spawnflags & kEf2LightFlagNoWorld) != 0)
				continue;
			if ((spawnflags & kEf2LightFlagDynamic) != 0 && (e.Has("targetname") || e.Has("group_name")))
				continue;

			const float brightness = std::max(0.0f, ParseFloatMigrate(e.Get("brightness", "1"), 1.0f));
			const float scaleVal = std::max(0.0f, ParseFloatMigrate(e.Get("scale", "1"), 1.0f));
			const float falloffStart = std::max(0.0f, ParseFloatMigrate(e.Get("falloff_start_dist", "0"), 0.0f));
			const float falloffEnd = std::max(0.0f, ParseFloatMigrate(e.Get("falloff_end_dist", "0"), 0.0f));
			const float fallbackRad = ParseFloatMigrate(e.Get("light", "300"), 300.0f);
			const float range = (falloffEnd > 1.0f) ? std::max(falloffEnd, falloffStart + 16.0f)
													: std::max(32.0f, fallbackRad);
			L.range = range;
			// Calibrate EF2 brightness + falloff_end_dist to df3bake's (I*75)/(d^2+256)*win^2 curve:
			// tiny 48u step LEDs stay gentle (~3), 312u room fixtures stay balanced (~54), zero blowout.
			L.intensity = brightness * scaleVal * (range * range * 0.00055f + range * 0.045f);
			if (L.intensity <= 0.0f)
				continue;
		}
		else
		{
			const float baseLight = ParseFloatMigrate(e.Get("light", "300"), 300.0f);
			const float scaleVal = ParseFloatMigrate(e.Get("scale", "1"), 1.0f);
			const float rawEff = std::max(0.0f, baseLight * scaleVal);
			const bool isLegacySkyFill = (scaleVal >= 10.0f && rawEff >= 5000.0f);
			if (isLegacySkyFill && (hasSky || hasDirectionalSun))
				continue;

			L.intensity = rawEff * kQ3EntityLightToHdr;
			if (L.intensity <= 0.0f)
				continue;
		}

		float rawColor[3] = { 1.0f, 1.0f, 1.0f };
		if (e.Has("_color"))
			ParseVec3Migrate(e.Get("_color"), rawColor);
		else if (e.Has("color"))
			ParseVec3Migrate(e.Get("color"), rawColor);

		const float maxC = std::max(rawColor[0], std::max(rawColor[1], rawColor[2]));
		const float normC = (maxC > 1.5f) ? (1.0f / 255.0f) : 1.0f;
		L.color[0] = SrgbToLinearMigrate(rawColor[0] * normC);
		L.color[1] = SrgbToLinearMigrate(rawColor[1] * normC);
		L.color[2] = SrgbToLinearMigrate(rawColor[2] * normC);

		L.name = "q3_light_" + std::to_string(lightIdx++);
		L.type = dfw::LightType::Point;

		const std::string target = ToLowerStr(e.Get("target"));
		if (!target.empty())
		{
			auto it = targetOrigins.find(target);
			if (it != targetOrigins.end())
			{
				const float dx = it->second[0] - L.position[0];
				const float dy = it->second[1] - L.position[1];
				const float dz = it->second[2] - L.position[2];
				const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
				if (dist > 1e-3f)
				{
					L.type = dfw::LightType::Spot;
					L.direction[0] = dx / dist;
					L.direction[1] = dy / dist;
					L.direction[2] = dz / dist;
					bool usedEf2Angles = false;
					if (hasEf2Keys && e.Has("angle_penumbra"))
					{
						const float penDeg = ParseFloatMigrate(e.Get("angle_penumbra"), 60.0f);
						const float hotDeg = ParseFloatMigrate(e.Get("angle_hotspot"), penDeg * 0.5f);
						if (penDeg > 0.5f && penDeg < 170.0f)
						{
							const float outerRad = std::clamp(penDeg, 1.0f, 88.0f) * (kPi / 180.0f);
							const float innerRad = std::clamp(hotDeg, 0.5f, std::min(penDeg, 87.0f)) * (kPi / 180.0f);
							L.outerConeCos = std::cos(outerRad);
							L.innerConeCos = std::cos(innerRad);
							usedEf2Angles = true;
						}
					}
					if (!usedEf2Angles)
					{
						const float rad = std::max(8.0f, ParseFloatMigrate(e.Get("radius", "64"), 64.0f));
						const float outerAngle = std::atan2(rad, dist);
						L.outerConeCos = std::cos(std::min(outerAngle, kPi * 0.48f));
						L.innerConeCos = std::cos(std::min(outerAngle * 0.7f, kPi * 0.45f));
					}
				}
			}
		}

		outLights.push_back(std::move(L));
	}

	return noShaderSun;
}

} // namespace df3migrate
