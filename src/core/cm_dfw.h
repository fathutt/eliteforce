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

// Native .dfw BVH collision/visibility/portal loader and tracer for CM_* (WLD-07).
// Traces directly against convex hulls (half-space planes) and triangle meshes
// (Moller-Trumbore for rays, exact 13-axis SAT for swept/stationary AABBs)
// without legacy clipMap_t stuffing or 11-plane triangle prisms.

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

#endif // DF3_CORE_CM_DFW_H
