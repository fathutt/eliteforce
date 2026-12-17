/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_GAME_NAV_DETOUR_H
#define DF3_GAME_NAV_DETOUR_H

// Engine-independent Detour dtNavMeshQuery wrapper in DF3 Z-up world units
// (NAV-01). Shared by JA and JO game modules and tested directly in ctest.

#include <DetourNavMesh.h>
#include <DetourNavMeshQuery.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace df3::nav
{

class DetourRuntime
{
public:
	static constexpr int kMaxQueryNodes = 2048;
	static constexpr int kMaxPolyPath = 256;

	DetourRuntime() = default;

	bool LoadFromMemory(const uint8_t* data, size_t size, std::string& err);
	void Clear();

	bool IsLoaded() const { return m_loaded; }
	uint32_t TileCount() const { return m_tileCount; }
	uint32_t PolyCount() const { return m_polyCount; }
	const dtNavMesh* Mesh() const { return m_mesh.get(); }

	bool FindNearestPoly(const float posZ[3],
						 dtPolyRef& outRef,
						 float outPtZ[3],
						 float searchXY = 64.0f,
						 float searchZ = 128.0f) const;

	bool GetPolyCenter(dtPolyRef ref, float outPtZ[3]) const;

	// Deterministic random neighbor polygon (pass Q_flrand wrapper in gamecode).
	dtPolyRef ChooseRandomNeighbor(dtPolyRef ref, float (*frand)()) const;

	// Compute straight-path corners in DF3 Z-up space. Returns false only if no
	// start/goal poly exists or findPath yields 0 polys. Sets *outPartial = true
	// when the goal polygon could not be reached completely.
	bool FindStraightPath(const float startZ[3],
						  const float goalZ[3],
						  float* outCornersZ,
						  int maxCorners,
						  int& outCount,
						  bool* outPartial = nullptr) const;

	bool AreConnected(const float aZ[3], const float bZ[3]) const;

	// Estimated path distance in world units between two poly refs (or DF3_INFINITE).
	int EstimatePathCost(dtPolyRef startRef, dtPolyRef goalRef) const;

	bool SafePathExists(const float startZ[3],
						const float goalZ[3],
						const float dangerZ[3],
						float dangerDist) const;

	bool FindRandomPointAround(const float originZ[3],
							   float radius,
							   float outPtZ[3],
							   float (*frand)()) const;

	bool FindFarthestPointFrom(const float originZ[3],
							   const float threatZ[3],
							   float searchRadius,
							   float outPtZ[3],
							   float (*frand)()) const;

	// Cast a horizontal ray along the navmesh from startZ toward endZ.
	// outT in [0..1] (1.0 = reached endZ without leaving walkable surface).
	bool Raycast(const float startZ[3], const float endZ[3], float& outT) const;

private:
	void BuildConnectedComponents();
	int PolyLinearIndex(dtPolyRef ref) const;
	uint32_t PolyComponent(dtPolyRef ref) const;

	std::unique_ptr<dtNavMesh> m_mesh;
	std::unique_ptr<dtNavMeshQuery> m_query;
	dtQueryFilter m_filter;
	std::vector<uint32_t> m_tilePolyOffset;
	std::vector<uint32_t> m_tilePolyCount;
	std::vector<uint32_t> m_polyComponent;
	bool m_loaded = false;
	uint32_t m_tileCount = 0;
	uint32_t m_polyCount = 0;
};

} // namespace df3::nav

#endif // DF3_GAME_NAV_DETOUR_H
