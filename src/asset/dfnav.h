/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFNAV_H
#define DF3_ASSET_DFNAV_H

// Thin binary wrapper for Recast/Detour navigation meshes (.dfnav v1, NAV-02).
// Shared format for DF2/DF3: zero engine dependencies (only Detour + C++ stdlib).
//
// Binary layout (little-endian):
//   Header (44 bytes):
//     [ 0.. 3] u32 magic    = 'DFNV' (0x564E4644)
//     [ 4.. 7] u32 version  = 1
//     [ 8..35] dtNavMeshParams (orig[3], tileWidth, tileHeight, maxTiles, maxPolys)
//     [36..39] u32 numTiles
//     [40..43] u32 crc      = IEEE CRC-32 of tile payload bytes [44..EOF)
//   Tiles (repeated numTiles times, matching Recast Sample_TileMesh):
//     u32 tileRef
//     u32 dataSize
//     u8  data[dataSize]    = raw dtMeshTile bytes from dtCreateNavMeshData
//
// Coordinates inside Detour tiles are Recast native Y-up. Use ZUpToRecast /
// RecastToZUp for right-handed Z-up worlds (DF2/DF3): (x, y, z) <-> (x, z, -y).

#include "DetourNavMesh.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dfnav
{

constexpr uint32_t kMagic = 0x564E4644u; // "DFNV"
constexpr uint32_t kVersion = 1u;
constexpr uint32_t kHeaderSize = 44u;
constexpr uint32_t kTileHeaderSize = 8u;
constexpr uint32_t kMaxTiles = 65536u;
constexpr uint32_t kMaxTileBytes = 64u << 20;

struct Header
{
	uint32_t magic = kMagic;
	uint32_t version = kVersion;
	dtNavMeshParams params{};
	uint32_t numTiles = 0;
	uint32_t crc = 0;
};

// Right-handed Z-up (DF2/DF3) <-> Recast Y-up (det = +1, preserves winding).
inline void ZUpToRecast(const float in[3], float out[3])
{
	const float x = in[0], y = in[1], z = in[2];
	out[0] = x;
	out[1] = z;
	out[2] = -y;
}

inline void RecastToZUp(const float in[3], float out[3])
{
	const float rx = in[0], ry = in[1], rz = in[2];
	out[0] = rx;
	out[1] = -rz;
	out[2] = ry;
}

uint32_t Crc32(const uint8_t* data, size_t size);

bool Write(const dtNavMesh& mesh, std::vector<uint8_t>& out, std::string& err);
bool Read(const uint8_t* data, size_t size, dtNavMesh& outMesh, std::string& err, Header* outHeader = nullptr);

bool WriteFile(const std::string& path, const dtNavMesh& mesh, std::string& err);
bool ReadFile(const std::string& path, dtNavMesh& outMesh, std::string& err, Header* outHeader = nullptr);

} // namespace dfnav

#endif // DF3_ASSET_DFNAV_H
