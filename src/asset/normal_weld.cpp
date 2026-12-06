/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "normal_weld.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

namespace df3asset
{

namespace
{

constexpr float kPi = 3.14159265358979323846f;

struct PositionKey
{
	unsigned char bytes[12];

	bool operator==(const PositionKey& other) const
	{
		return std::memcmp(bytes, other.bytes, sizeof(bytes)) == 0;
	}
};

struct PositionHash
{
	size_t operator()(const PositionKey& key) const
	{
		size_t hash = (size_t)1469598103934665603ULL;
		for (size_t i = 0; i < sizeof(key.bytes); ++i)
		{
			hash ^= (size_t)key.bytes[i];
			hash *= (size_t)1099511628211ULL;
		}
		return hash;
	}
};

struct CellKey
{
	int64_t x;
	int64_t y;
	int64_t z;

	bool operator==(const CellKey& o) const
	{
		return x == o.x && y == o.y && z == o.z;
	}
};

struct CellHash
{
	size_t operator()(const CellKey& k) const
	{
		uint64_t h = 1469598103934665603ULL;
		auto mix = [&](uint64_t v) {
			h ^= v;
			h *= 1099511628211ULL;
		};
		mix((uint64_t)k.x);
		mix((uint64_t)k.y);
		mix((uint64_t)k.z);
		return (size_t)h;
	}
};

struct Vec3
{
	float x;
	float y;
	float z;
};

int64_t QuantizeCoord(float v, float invCell)
{
	const double scaled = std::floor((double)v * (double)invCell);
	constexpr double kMin = -4.0e15;
	constexpr double kMax = 4.0e15;
	if (scaled < kMin)
		return (int64_t)kMin;
	if (scaled > kMax)
		return (int64_t)kMax;
	return (int64_t)scaled;
}

} // namespace

int WeldVertexNormalsExact(const WeldVertex* verts, int count, float maxAngleDegrees)
{
	if (!(maxAngleDegrees > 0.0f) || maxAngleDegrees >= 180.0f)
		return -1;
	if (verts == nullptr || count <= 0)
		return 0;

	const float minDot = std::cos(maxAngleDegrees * kPi / 180.0f);

	std::vector<Vec3> before((size_t)count);
	std::unordered_map<PositionKey, std::vector<int>, PositionHash> byPosition;
	byPosition.reserve((size_t)count);

	for (int i = 0; i < count; ++i)
	{
		PositionKey key;
		std::memcpy(key.bytes, verts[i].position, sizeof(key.bytes));
		before[(size_t)i] = { verts[i].normal[0], verts[i].normal[1], verts[i].normal[2] };
		byPosition[key].push_back(i);
	}

	int changed = 0;
	for (const auto& entry : byPosition)
	{
		const std::vector<int>& group = entry.second;
		if (group.size() < 2)
			continue;

		for (size_t a = 0; a < group.size(); ++a)
		{
			const Vec3& mine = before[(size_t)group[a]];
			float sx = mine.x;
			float sy = mine.y;
			float sz = mine.z;
			int taken = 1;

			for (size_t b = 0; b < group.size(); ++b)
			{
				if (a == b)
					continue;
				const Vec3& other = before[(size_t)group[b]];
				const float dot = mine.x * other.x + mine.y * other.y + mine.z * other.z;
				if (dot < minDot)
					continue;
				sx += other.x;
				sy += other.y;
				sz += other.z;
				++taken;
			}

			if (taken < 2)
				continue;

			const float len = std::sqrt(sx * sx + sy * sy + sz * sz);
			if (len < 1e-6f)
				continue;

			const float nx = sx / len;
			const float ny = sy / len;
			const float nz = sz / len;
			float* const out = verts[group[a]].normal;
			if (nx != out[0] || ny != out[1] || nz != out[2])
				++changed;
			out[0] = nx;
			out[1] = ny;
			out[2] = nz;
		}
	}

	return changed;
}

int WeldVertexNormals(const WeldVertex* verts,
					  int count,
					  float maxAngleDegrees,
					  float positionEpsilon)
{
	if (!(maxAngleDegrees > 0.0f) || maxAngleDegrees >= 180.0f)
		return -1;
	if (verts == nullptr || count <= 0)
		return 0;
	if (!(positionEpsilon > 0.0f))
		return WeldVertexNormalsExact(verts, count, maxAngleDegrees);

	const float minDot = std::cos(maxAngleDegrees * kPi / 180.0f);
	const float eps2 = positionEpsilon * positionEpsilon;
	const float invCell = 1.0f / positionEpsilon;

	// Snapshot normalized incoming normals so welding is order-independent.
	std::vector<Vec3> before((size_t)count);
	std::vector<uint8_t> valid((size_t)count, 0);
	std::unordered_map<CellKey, std::vector<int>, CellHash> grid;
	grid.reserve((size_t)count);

	for (int i = 0; i < count; ++i)
	{
		const float* p = verts[i].position;
		const float* n = verts[i].normal;
		if (!std::isfinite(p[0]) || !std::isfinite(p[1]) || !std::isfinite(p[2]) ||
			!std::isfinite(n[0]) || !std::isfinite(n[1]) || !std::isfinite(n[2]))
			continue;
		const float nlen = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
		if (nlen < 1e-6f)
			continue;
		before[(size_t)i] = { n[0] / nlen, n[1] / nlen, n[2] / nlen };
		valid[(size_t)i] = 1;

		CellKey ck{ QuantizeCoord(p[0], invCell), QuantizeCoord(p[1], invCell), QuantizeCoord(p[2], invCell) };
		grid[ck].push_back(i);
	}

	int changed = 0;
	for (const auto& entry : grid)
	{
		const CellKey& ck = entry.first;
		const std::vector<int>& cellVerts = entry.second;

		// Gather pointers to the up-to-27 populated neighbor cells once per cell.
		const std::vector<int>* neighbors[27];
		int neighborCount = 0;
		for (int dx = -1; dx <= 1; ++dx)
		{
			for (int dy = -1; dy <= 1; ++dy)
			{
				for (int dz = -1; dz <= 1; ++dz)
				{
					CellKey nk{ ck.x + dx, ck.y + dy, ck.z + dz };
					auto it = grid.find(nk);
					if (it != grid.end())
						neighbors[neighborCount++] = &it->second;
				}
			}
		}

		for (int idxA : cellVerts)
		{
			if (!valid[(size_t)idxA])
				continue;
			const float* pa = verts[idxA].position;
			const Vec3& mine = before[(size_t)idxA];
			float sx = mine.x;
			float sy = mine.y;
			float sz = mine.z;
			int taken = 1;

			for (int ni = 0; ni < neighborCount; ++ni)
			{
				for (int idxB : *neighbors[ni])
				{
					if (idxB == idxA)
						continue;
					const float* pb = verts[idxB].position;
					const float dx = pa[0] - pb[0];
					const float dy = pa[1] - pb[1];
					const float dz = pa[2] - pb[2];
					if (dx * dx + dy * dy + dz * dz > eps2)
						continue;

					const Vec3& other = before[(size_t)idxB];
					const float dot = mine.x * other.x + mine.y * other.y + mine.z * other.z;
					if (dot < minDot)
						continue;
					sx += other.x;
					sy += other.y;
					sz += other.z;
					++taken;
				}
			}

			if (taken < 2)
				continue;

			const float len = std::sqrt(sx * sx + sy * sy + sz * sz);
			if (len < 1e-6f)
				continue;

			const float nx = sx / len;
			const float ny = sy / len;
			const float nz = sz / len;
			float* const out = verts[idxA].normal;
			if (nx != out[0] || ny != out[1] || nz != out[2])
				++changed;
			out[0] = nx;
			out[1] = ny;
			out[2] = nz;
		}
	}

	return changed;
}

} // namespace df3asset
