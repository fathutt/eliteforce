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

// Runtime .dfw map collision/visibility/portal loader and BVH queries for CM_*.
// Replaces BSP node/leaf traversal and runtime cm_patch.cpp when a .dfw map is loaded.

#include "cm_local.h"

// Convert "maps/foo.bsp", "maps/foo", "foo", or "level/foo.dfw" -> "level/foo.dfw".
qboolean CM_ResolveDfwPath( const char *mapName, char *outPath, int outSize );

// Returns qtrue if a .dfw exists in the VFS for the given map name.
qboolean CM_HasDfwMap( const char *mapName );

// Attempt to load level/<base>.dfw into `cm`. Returns qtrue if a .dfw existed
// and was loaded; returns qfalse if no .dfw exists (caller falls back to .bsp).
// Malformed .dfw files raise Com_Error( ERR_DROP, ... ) loudly.
qboolean CM_TryLoadDfwMap( const char *name, clipMap_t &cm, unsigned int *checksum );

// Release heap memory owned by cm.dfw (called from CM_ClearMap / CM_FreeSubBSP).
void CM_FreeDfwData( clipMap_t &cm );

// Return bitwise OR of contentFlags across all brushes and collision meshes (GEO-09).
int CM_DfwOrContents( const clipMap_t &cm );

// Return bitwise OR of contentFlags across a DFW submodel's collision meshes.
int CM_DfwModelColMeshContents( const clipMap_t &cm, const cLeaf_t &leaf );

// BVH-backed replacements for BSP node/leaf queries when cm.dfw != nullptr.
int CM_DfwPointLeafnum( const clipMap_t &cm, const vec3_t p );
void CM_DfwBoxLeafnums( const clipMap_t &cm, leafList_t *ll );
int CM_DfwPointContents( const clipMap_t &cm, const vec3_t p, clipHandle_t model );
void CM_DfwPositionTest( clipMap_t *local, traceWork_t *tw, clipHandle_t model );
void CM_DfwTrace( clipMap_t *local, traceWork_t *tw, clipHandle_t model );

#endif // DF3_CORE_CM_DFW_H
