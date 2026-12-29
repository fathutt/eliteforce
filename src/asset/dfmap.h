/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFMAP_H
#define DF3_ASSET_DFMAP_H

// Offline-generated 2D/3D floorplan asset (.dfmap v1/v2, MAP-01 / HUB-02).
// Zero engine dependencies (C++ stdlib only), matching dfnav / dfw asset style.
//
// Binary layout (little-endian):
//   Header (56 bytes):
//     [ 0.. 3] u32 magic       = 'DFMP' (0x504D4644)
//     [ 4.. 7] u32 version     = 1 (2D Vertex) or 2 (3D Vertex)
//     [ 8..19] f32 boundsMin[3]
//     [20..31] f32 boundsMax[3]
//     [32..35] u32 numFloors
//     [36..39] u32 numVerts
//     [40..43] u32 numTris
//     [44..47] u32 numEdges
//     [48..51] u32 numMarkers
//     [52..55] u32 crc         = IEEE CRC-32 of payload bytes [56..EOF)
//   Payload:
//     Floor[numFloors]     (12 bytes each: minZ, maxZ, meanZ)
//     Vertex[numVerts]     (v1: 8 bytes x, y; v2: 12 bytes x, y, z)
//     Tri[numTris]         (20 bytes each: i0, i1, i2, floorIdx, pad, cluster)
//     Edge[numEdges]       (16 bytes each: v0, v1, floorIdx, flags, cluster)
//     Marker[numMarkers]   (52 bytes each: x, y, z, kind, pad, floorIdx, cluster, label[32])

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dfmap
{

constexpr uint32_t kMagic = 0x504D4644u; // "DFMP"
constexpr uint32_t kVersionV1 = 1u;
constexpr uint32_t kVersion = 2u;
constexpr uint32_t kHeaderSize = 56u;
constexpr uint32_t kMaxFloors = 64u;
constexpr uint32_t kMaxVerts = 1u << 20;
constexpr uint32_t kMaxTris = 2u << 20;
constexpr uint32_t kMaxEdges = 2u << 20;
constexpr uint32_t kMaxMarkers = 4096u;
constexpr uint16_t kEdgeFlagExteriorSilhouette = 1u << 0;

enum class MarkerKind : uint8_t
{
	Start = 0,
	Exit = 1,
	Objective = 2,
	Poi = 3,
};

struct Floor
{
	float minZ = 0.0f;
	float maxZ = 0.0f;
	float meanZ = 0.0f;
};

struct Vertex
{
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;
};

struct Tri
{
	uint32_t i0 = 0;
	uint32_t i1 = 0;
	uint32_t i2 = 0;
	int16_t floorIdx = 0;
	int32_t cluster = -1;
};

struct Edge
{
	uint32_t v0 = 0;
	uint32_t v1 = 0;
	int16_t floorIdx = 0;
	uint16_t flags = 0;
	int32_t cluster = -1;
};

struct Marker
{
	float x = 0.0f;
	float y = 0.0f;
	float z = 0.0f;
	MarkerKind kind = MarkerKind::Poi;
	int16_t floorIdx = 0;
	int32_t cluster = -1;
	char label[32] = {};
};

struct Floorplan
{
	float boundsMin[3] = { 0.0f, 0.0f, 0.0f };
	float boundsMax[3] = { 0.0f, 0.0f, 0.0f };
	std::vector<Floor> floors;
	std::vector<Vertex> verts;
	std::vector<Tri> tris;
	std::vector<Edge> edges;
	std::vector<Marker> markers;
};

uint32_t Crc32(const uint8_t* data, size_t size);

bool Write(const Floorplan& plan, std::vector<uint8_t>& out, std::string& err, uint32_t version = kVersion);
bool Read(const uint8_t* data, size_t size, Floorplan& outPlan, std::string& err);

bool WriteFile(const std::string& path, const Floorplan& plan, std::string& err, uint32_t version = kVersion);
bool ReadFile(const std::string& path, Floorplan& outPlan, std::string& err);

// Returns the floor index closest to world Z, or 0 if floors is empty.
inline int FloorForZ(const Floorplan& plan, float z)
{
	if (plan.floors.empty())
		return 0;
	int best = 0;
	float bestDist = 1e30f;
	for (size_t i = 0; i < plan.floors.size(); ++i)
	{
		const Floor& f = plan.floors[i];
		float d = 0.0f;
		if (z < f.minZ)
			d = f.minZ - z;
		else if (z > f.maxZ)
			d = z - f.maxZ;
		else
			d = std::fabs(z - f.meanZ) * 0.01f; // tie-break overlapping ranges
		if (d < bestDist)
		{
			bestDist = d;
			best = (int)i;
		}
	}
	return best;
}

} // namespace dfmap

#endif // DF3_ASSET_DFMAP_H
