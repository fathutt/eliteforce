/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#ifndef DF3_SERVER_EF2_WORLD_COL_H
#define DF3_SERVER_EF2_WORLD_COL_H

// Standalone .dfw collision, PVS/area-portal visibility, and .dfnav
// Recast/Detour navigation backend for the EF2 server host (FGAME-02/03).
// Zero dependency on DF3 or EF2 q_shared.h so both can link cleanly.

#include "DetourNavMesh.h"
#include "DetourNavMeshQuery.h"
#include "src/asset/dfnav.h"
#include "src/asset/dfw.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace ef2_sv
{

// Must match GENTITYNUM_BITS (15) in src/game/ef2/game/q_shared.h.
constexpr int kMaxEntities = 32768;
constexpr int kEntityNumNone = kMaxEntities - 1;
constexpr int kEntityNumWorld = kMaxEntities - 2;

struct TraceHit
{
	bool allsolid = false;
	bool startsolid = false;
	float fraction = 1.0f;
	float endpos[3] = { 0.0f, 0.0f, 0.0f };
	float planeNormal[3] = { 0.0f, 0.0f, 1.0f };
	float planeDist = 0.0f;
	uint8_t planeType = 3;
	uint8_t planeSignbits = 0;
	int surfaceFlags = 0;
	int contents = 0;
	int entityNum = kEntityNumNone;
};

class WorldCollision
{
public:
	bool Load(const std::vector<uint8_t>& dfwBytes,
			  const std::vector<uint8_t>* dfnavBytes,
			  std::string& err);
	void Clear();

	bool IsLoaded() const { return loaded_; }
	int NumSubModels() const { return (int)world_.models.size(); }
	const std::string& EntityString() const { return ef2EntityString_; }
	const std::vector<dfw::Light>& Lights() const { return world_.lights; }

	bool SubModelBounds(int subModelIdx, float outMins[3], float outMaxs[3]) const;
	int SubModelContents(int subModelIdx) const;

	int PointContents(const float p[3], int subModelIdx = 0, const float* origin = nullptr,
					  const float* angles = nullptr) const;
	int PointBrushNum(const float p[3]) const;

	void TraceSubModel(const float start[3],
					   const float mins[3],
					   const float maxs[3],
					   const float end[3],
					   int subModelIdx,
					   int contentMask,
					   const float* origin,
					   const float* angles,
					   TraceHit& ioHit) const;

	static void TraceBox(const float start[3],
						 const float mins[3],
						 const float maxs[3],
						 const float end[3],
						 const float boxMins[3],
						 const float boxMaxs[3],
						 const float boxOrigin[3],
						 const float* boxAngles,
						 int boxContents,
						 int entityNum,
						 TraceHit& ioHit);

	void PointAreaCluster(const float p[3], int& outArea, int& outCluster) const;
	bool InPVS(const float p1[3], const float p2[3], bool ignorePortals = false) const;
	bool BoxInPVS(const float viewOrg[3], const float mins[3], const float maxs[3]) const;
	bool HasVisibleSky(const float viewOrg[3]) const;
	int SectionIndexForPoint(const float p[3]) const;
	bool AreasConnected(int area1, int area2) const;
	void AdjustAreaPortalState(int area1, int area2, bool open);
	void WriteAreaMask(const float viewOrg[3], uint8_t outMask[32]) const;
	void BoxAreas(const float mins[3], const float maxs[3], int& outArea1, int& outArea2) const;

	// Recast/Detour .dfnav pathfinding queries (FGAME-03).
	bool HasNavMesh() const { return hasNav_; }
	bool FindNavPath(const float startZUp[3],
					 const float endZUp[3],
					 std::vector<std::array<float, 3>>& outWaypoints) const;
	bool NearestNavPoint(const float posZUp[3], float outZUp[3]) const;

private:
	void RebuildAreaFlood();
	void TraceBrush(const dfw::ColBrush& brush,
					const float start[3],
					const float end[3],
					const float mins[3],
					const float maxs[3],
					int contentMask,
					int entityNum,
					TraceHit& ioHit) const;
	void TraceColMesh(const dfw::ColMesh& mesh,
					  const float start[3],
					  const float end[3],
					  const float mins[3],
					  const float maxs[3],
					  int contentMask,
					  int entityNum,
					  TraceHit& ioHit) const;

	dfw::World world_;
	std::string ef2EntityString_;
	bool loaded_ = false;

	int numAreas_ = 0;
	std::vector<int> areaPortals_; // numAreas * numAreas open counts
	std::vector<int> areaFlood_;   // connected component ID per area
	struct SkyBox
	{
		float mins[3];
		float maxs[3];
	};
	std::vector<SkyBox> skyBoxes_;
	struct SectionBox
	{
		int partIndex = -1;
		float mins[3];
		float maxs[3];
	};
	std::vector<SectionBox> sectionBoxes_;

	dtNavMesh navMesh_;
	mutable dtNavMeshQuery navQuery_;
	bool hasNav_ = false;
};

} // namespace ef2_sv

#endif // DF3_SERVER_EF2_WORLD_COL_H
