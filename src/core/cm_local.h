/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#include "q_shared.h"
#include "qcommon.h"
#include "asset/dfw.h"

#include <cstdint>
#include <string>
#include <vector>

#ifndef CM_LOCAL_H
#define CM_LOCAL_H

#define BOX_MODEL_HANDLE	(MAX_SUBMODELS - 1)

// Keep 1/8 unit away to keep the position valid before network snapping
// and to avoid various numeric issues.
#define SURFACE_CLIP_EPSILON	(0.125)

struct DfwHullPlane
{
	float		normal[3];
	float		dist;
	uint32_t	surfaceFlags;
	uint8_t		type;
	uint8_t		signbits;
};

struct DfwConvexHull
{
	float		mins[3];
	float		maxs[3];
	uint32_t	firstPlane;
	uint32_t	planeCount;
	int32_t		contents;
};

struct DfwSubModel
{
	float		mins[3];
	float		maxs[3];
	uint32_t	firstHull;
	uint32_t	hullCount;
	uint32_t	firstMesh;
	uint32_t	meshCount;
	int32_t		contents;
};

struct cArea_t
{
	int			floodnum;
	int			floodvalid;
};

// Native .dfw collision/visibility/area world (WLD-07):
// replaces legacy clipMap_t / CCMShader / cbrush_t / cLeaf_t / cNode_t / leafbrushes.
struct DfwClipWorld
{
	char						name[MAX_QPATH];
	qboolean					loaded;

	// Convex hulls (from .dfw COLL brushes) + world BVH
	std::vector<DfwHullPlane>	hullPlanes;
	std::vector<DfwConvexHull>	hulls;
	std::vector<dfw::BvhNode>	hullBvh;
	std::vector<uint32_t>		hullOrder;

	// Triangle meshes (from .dfw COLL meshes / collision.glb) + world BVH & per-mesh triBvh
	std::vector<dfw::ColMesh>	colMeshes;
	std::vector<dfw::BvhNode>	meshBvh;
	std::vector<uint32_t>		meshOrder;

	// Inline models (*0 = world, *1..*N = brush/collision submodels)
	std::vector<DfwSubModel>	submodels;

	// Area cells & BVH (replaces BSP leaf tree)
	std::vector<dfw::AreaCell>	areaCells;
	std::vector<dfw::BvhNode>	areaBvh;
	std::vector<uint32_t>		areaOrder;

	// Area portal connectivity (PRTS savegame chunk layout preserved 1:1)
	int							numAreas;
	std::vector<cArea_t>		areas;
	std::vector<int32_t>		areaPortals;
	int							floodvalid;

	// PVS
	int							numClusters;
	int							clusterBytes;
	qboolean					vised;
	std::vector<byte>			visibility;

	// Typed entities (DFW v2 ENTS, FMT-15) + legacy text mirror
	std::vector<dfw::Entity>	entities;
	std::string					entityString;

	// Bitwise OR of contentFlags across all hulls and colMeshes
	int							allContents;

	// Small LRU cache for CM_DfwVisibleBounds (ARC-98)
	struct VisBoundsCacheEntry
	{
		bool			valid = false;
		int				area = -1;
		int				cluster = -1;
		int				floodvalid = -1;
		qboolean		noAreas = qfalse;
		cmVisBounds_t	bounds = {};
	};
	static constexpr int		kVisBoundsCacheSlots = 4;
	VisBoundsCacheEntry			visBoundsCache[kVisBoundsCacheSlots];
	int							visBoundsCacheCursor = 0;

	void Reset()
	{
		name[0] = '\0';
		loaded = qfalse;
		hullPlanes.clear();
		hulls.clear();
		hullBvh.clear();
		hullOrder.clear();
		colMeshes.clear();
		meshBvh.clear();
		meshOrder.clear();
		submodels.clear();
		areaCells.clear();
		areaBvh.clear();
		areaOrder.clear();
		numAreas = 0;
		areas.clear();
		areaPortals.clear();
		floodvalid = 0;
		numClusters = 0;
		clusterBytes = 0;
		vised = qfalse;
		visibility.clear();
		entities.clear();
		entityString.clear();
		allContents = 0;
		for ( int i = 0; i < kVisBoundsCacheSlots; ++i ) {
			visBoundsCache[i].valid = false;
		}
		visBoundsCacheCursor = 0;
	}
};

struct DfwTempBox
{
	vec3_t	mins;
	vec3_t	maxs;
};

extern DfwClipWorld	cmg;
extern DfwClipWorld	SubBSP[MAX_SUB_BSP];
extern int			NumSubBSP;
extern DfwTempBox	gTempBox;

extern int			c_pointcontents;
extern int			c_traces, c_brush_traces, c_patch_traces;
extern cvar_t		*cm_noAreas;
extern cvar_t		*cm_noCurves;
extern cvar_t		*cm_playerCurveClip;

typedef struct traceWork_s {
	vec3_t		start;
	vec3_t		end;
	vec3_t		size[2];	// symmetric half-extents of the box being swept
	vec3_t		offsets[8];	// [signbits][axis] = size[0][axis] or size[1][axis]
	vec3_t		extents;	// size[1] (non-negative half-extents)
	vec3_t		bounds[2];	// enclosing AABB of swept box
	int			contents;	// content mask being tested
	qboolean	isPoint;	// point ray optimization
	trace_t		trace;		// returned trace result
} traceWork_t;

const DfwSubModel *CM_ClipHandleToSubModel( clipHandle_t handle, DfwClipWorld **outWorld = nullptr, int *outLocalIndex = nullptr );
void CM_CleanLeafCache( void );
void CM_FloodAreaConnections( DfwClipWorld &cm );

#endif // CM_LOCAL_H
