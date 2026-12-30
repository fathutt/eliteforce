/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_CORE_CM_DFW_H
#define DF3_CORE_CM_DFW_H

// Native .dfw BVH collision/visibility/portal loader and tracer (WLD-07 / ARCH-04).
// Traces directly against convex hulls (half-space planes) and triangle meshes
// (Moller-Trumbore for rays, exact 13-axis SAT for swept/stationary AABBs).

#include "../asset/dfw.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace df3::cm
{

struct HullPlane
{
	float normal[3];
	float dist;
	uint32_t surfaceFlags;
	uint8_t type;
	uint8_t signbits;
};

struct ConvexHull
{
	float mins[3];
	float maxs[3];
	uint32_t firstPlane;
	uint32_t planeCount;
	int32_t contents;
};

struct SubModel
{
	float mins[3];
	float maxs[3];
	uint32_t firstHull;
	uint32_t hullCount;
	uint32_t firstMesh;
	uint32_t meshCount;
	int32_t contents;
};

struct TraceResult
{
	bool allsolid = false;
	bool startsolid = false;
	float fraction = 1.0f;
	float planeNormal[3] = { 0.0f, 0.0f, 1.0f };
	float planeDist = 0.0f;
	uint8_t planeType = 3;
	uint8_t planeSignbits = 0;
	uint32_t surfaceFlags = 0;
	int32_t contents = 0;
};

// Immutable compiled .dfw collision geometry shared across engine CM_* and
// HazardServer WorldCollision. References meshes/BVHs/areas/vis from sourceWorld
// directly so a map never holds duplicate collision copies in RAM.
struct DfwGeometry
{
	std::shared_ptr<const dfw::World> sourceWorld;
	std::vector<HullPlane> hullPlanes;
	std::vector<ConvexHull> hulls;
	std::vector<SubModel> submodels;
	int numAreas = 0;
	int numClusters = 0;
	int clusterBytes = 0;
	bool vised = false;
	int allContents = 0;
	uint64_t geometryHash = 0;
};

// Build or borrow cached immutable DfwGeometry for a parsed dfw::World.
std::shared_ptr<const DfwGeometry> BuildSharedGeometry( const std::shared_ptr<const dfw::World> &world );

// Swept-AABB vs oriented box trace. Returns true if ioResult improved or hit solid.
bool TraceBox( const float start[3],
			   const float mins[3],
			   const float maxs[3],
			   const float end[3],
			   const float boxMins[3],
			   const float boxMaxs[3],
			   const float boxOrigin[3],
			   const float *boxAngles,
			   int boxContents,
			   TraceResult &ioResult );

// Reusable .dfw collision/visibility/area-portal instance (engine + standalone tests).
class DfwClipInstance
{
public:
	DfwClipInstance() = default;

	bool LoadFromWorld( const std::shared_ptr<const dfw::World> &world );
	void Clear();

	bool IsLoaded() const { return geom_ != nullptr; }
	int NumSubModels() const;
	int NumAreas() const { return numAreas_; }
	const std::shared_ptr<const DfwGeometry> &Geometry() const { return geom_; }

	bool SubModelBounds( int subModelIdx, float outMins[3], float outMaxs[3] ) const;
	int SubModelContents( int subModelIdx ) const;

	int PointContents( const float p[3],
					   int subModelIdx = 0,
					   const float *origin = nullptr,
					   const float *angles = nullptr ) const;
	int PointBrushNum( const float p[3] ) const;

	// Returns true if this submodel improved ioResult.fraction or newly entered solid.
	bool TraceSubModel( const float start[3],
						const float mins[3],
						const float maxs[3],
						const float end[3],
						int subModelIdx,
						int contentMask,
						const float *origin,
						const float *angles,
						TraceResult &ioResult ) const;

	void PointAreaCluster( const float p[3], int &outArea, int &outCluster ) const;
	void BoxAreas( const float mins[3], const float maxs[3], int &outArea1, int &outArea2 ) const;
	bool InPVS( const float p1[3], const float p2[3], bool ignorePortals = false ) const;
	bool BoxInPVS( const float viewOrg[3], const float mins[3], const float maxs[3] ) const;
	bool AreasConnected( int area1, int area2 ) const;
	void AdjustAreaPortalState( int area1, int area2, bool open );
	void WriteAreaMask( const float viewOrg[3], uint8_t outMask[32] ) const;

private:
	void RebuildAreaFlood();

	std::shared_ptr<const DfwGeometry> geom_;
	int numAreas_ = 0;
	std::vector<int> areaPortals_;
	std::vector<uint8_t> areaManaged_;
	std::vector<int> areaFlood_;
};

} // namespace df3::cm

#ifdef DF3_ENGINE

#include "cm_local.h"

// Convert "maps/foo.bsp", "maps/foo", "foo", or "level/foo.dfw" -> "level/foo.dfw".
qboolean CM_ResolveDfwPath( const char *mapName, char *outPath, int outSize );

// Returns qtrue if a .dfw exists in the VFS for the given map name.
qboolean CM_HasDfwMap( const char *mapName );

// Load level/<base>.dfw directly into `cm`. Returns qtrue if .dfw existed and loaded.
// Malformed .dfw files raise Com_Error( ERR_DROP, ... ) loudly.
qboolean CM_TryLoadDfwMap( const char *name, DfwClipWorld &cm, unsigned int *checksum );

// Release all heap memory owned by `cm`.
void CM_FreeDfwData( DfwClipWorld &cm );

// Return bitwise OR of contentFlags across all hulls and collision meshes.
int CM_DfwOrContents( const DfwClipWorld &cm );

// Return bitwise OR of contentFlags for a submodel's hulls and collision meshes.
int CM_DfwSubModelContents( const DfwClipWorld &cm, const DfwSubModel &sub );

// Native BVH queries on DfwClipWorld.
void CM_DfwPointAreaCluster( const DfwClipWorld &cm, const vec3_t p, int *outArea, int *outCluster );
qboolean CM_DfwBoxAreaClusters( const DfwClipWorld &cm, const vec3_t mins, const vec3_t maxs, cmBoxVis_t *out );
void CM_DfwVisibleBounds( DfwClipWorld &cm, int area, int cluster, qboolean noAreas, cmVisBounds_t *out );
int CM_DfwPointContents( const DfwClipWorld &cm, const vec3_t p, int localSubModel );
void CM_DfwPositionTest( const DfwClipWorld &cm, traceWork_t *tw, int localSubModel );
void CM_DfwTrace( const DfwClipWorld &cm, traceWork_t *tw, int localSubModel );

// Direct AABB queries for CM_TempBoxModel (replaces legacy CM_InitBoxHull).
int CM_DfwPointContentsTempBox( const DfwTempBox &box, const vec3_t p );
void CM_DfwPositionTestTempBox( const DfwTempBox &box, traceWork_t *tw );
void CM_DfwTraceTempBox( const DfwTempBox &box, traceWork_t *tw );

#endif // DF3_ENGINE

#endif // DF3_CORE_CM_DFW_H
