/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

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

// cmodel.c -- model loading

#include "cm_local.h"

// PRIdPTR, for the two bounds messages that print a ptrdiff_t.
#include <cinttypes>
#include "cm_bsp_check.h"
#include "cm_dfw.h"
#include "core/saved_game.h"
#include "core/saved_game_helper.h"

#ifdef BSPC
void SetPlaneSignbits (cplane_t *out) {
	int	bits, j;

	// for fast box on planeside test
	bits = 0;
	for (j=0 ; j<3 ; j++) {
		if (out->normal[j] < 0) {
			bits |= 1<<j;
		}
	}
	out->signbits = bits;
}
#endif //BSPC

// to allow boxes to be treated as brush models, we allocate
// some extra indexes along with those needed by the map
#define	BOX_BRUSHES		1
#define	BOX_SIDES		6
#define	BOX_LEAFS		2
#define	BOX_PLANES		12

#define	LL(x) x=LittleLong(x)


// The lump element sizes in cm_bsp_check.h are numbers, because that file has
// to stay free of these structures - a test compiles it with nothing else.
// These tie the numbers back to the structures: change one in qfiles.h and the
// build stops here, rather than the check quietly starting to accept lumps it
// should refuse. Two of the twelve were guessed wrong when they were first
// written, and only measuring caught it.
static_assert( sizeof( dheader_t ) == BSP_HEADER_BYTES, "BSP header size" );
static_assert( sizeof( dshader_t ) == BSP_ELEM_SHADERS, "shader lump element" );
static_assert( sizeof( dplane_t ) == BSP_ELEM_PLANES, "plane lump element" );
static_assert( sizeof( dnode_t ) == BSP_ELEM_NODES, "node lump element" );
static_assert( sizeof( dleaf_t ) == BSP_ELEM_LEAFS, "leaf lump element" );
static_assert( sizeof( int ) == BSP_ELEM_LEAFSURFACES, "leafsurface lump element" );
static_assert( sizeof( int ) == BSP_ELEM_LEAFBRUSHES, "leafbrush lump element" );
static_assert( sizeof( dmodel_t ) == BSP_ELEM_MODELS, "model lump element" );
static_assert( sizeof( dbrush_t ) == BSP_ELEM_BRUSHES, "brush lump element" );
static_assert( sizeof( dbrushside_t ) == BSP_ELEM_BRUSHSIDES, "brushside lump element" );
static_assert( sizeof( drawVert_t ) == BSP_ELEM_DRAWVERTS, "drawvert lump element" );
static_assert( sizeof( dfog_t ) == BSP_ELEM_FOGS, "fog lump element" );
static_assert( sizeof( dsurface_t ) == BSP_ELEM_SURFACES, "surface lump element" );

// AND THE ONE THING IN qfiles.h THAT ASKS TO BE CHECKED AND WAS NOT. The line
// there reads
//
//     #define MAX_MAP_AREAS  0x100  // MAX_MAP_AREA_BYTES in q_shared must match!
//
// and nothing made it match. They are in two different headers and the only
// thing joining them was that sentence.
//
// What depends on it is a write, not a read. CMod_LoadLeafs below refuses a
// leaf whose area is at or past MAX_MAP_AREAS, so that is the widest index any
// map can produce; CM_WriteAreaBits then sets buffer[i>>3] for every area up
// to that, into a byte[MAX_MAP_AREA_BYTES]. Raise MAX_MAP_AREAS to 0x200 for
// larger maps - which is an obvious thing to want here - and the loader starts
// accepting area 400, the writer starts writing buffer[50], and the vector is
// 32 bytes long. Every areamask in the tree overflows: clientSnapshot_t, the
// client's own copy, the cgame snapshot and two renderer structures, all of
// them sized from the OTHER constant.
//
// The two agree today, 0x100 areas in 32 bytes exactly. This makes the build
// say so rather than the comment.
static_assert( MAX_MAP_AREA_BYTES * 8 >= MAX_MAP_AREAS,
	"MAX_MAP_AREA_BYTES must hold one bit per area: see MAX_MAP_AREAS in qfiles.h" );


clipMap_t	cmg;
int			c_pointcontents;
int			c_traces, c_brush_traces, c_patch_traces;


byte		*cmod_base;

#ifndef BSPC
cvar_t		*cm_noAreas;
cvar_t		*cm_noCurves;
cvar_t		*cm_playerCurveClip;
#endif

cmodel_t	box_model;
cplane_t	*box_planes;
cbrush_t	*box_brush;

int			CM_OrOfAllContentsFlagsInMap;


void	CM_InitBoxHull (void);
void	CM_FloodAreaConnections (clipMap_t &cm);

clipMap_t	SubBSP[MAX_SUB_BSP];
int			NumSubBSP = 0, TotalSubModels = 0;

/*
===============================================================================

					MAP LOADING

===============================================================================
*/

/*
=================
CMod_LoadShaders
=================
*/
void CMod_LoadShaders( lump_t *l, clipMap_t	&cm )
{
	dshader_t	*in;
	int			i, count;
	CCMShader	*out;

	in = (dshader_t *)(cmod_base + l->fileofs);
	if (l->filelen % sizeof(*in)) {
		Com_Error (ERR_DROP, "CMod_LoadShaders: funny lump size");
	}
	count = l->filelen / sizeof(*in);

	if (count < 1) {
		Com_Error (ERR_DROP, "Map with no shaders");
	}
	cm.shaders = (CCMShader *)Z_Malloc( (1 + count) * sizeof( *cm.shaders ), TAG_BSP, qtrue );	//+1 for the BOX_SIDES to point at
	cm.numShaders = count;

	out = cm.shaders;
	for ( i = 0; i < count; i++, in++, out++ )
	{
		Q_strncpyz(out->shader, in->shader, MAX_QPATH);
		out->contentFlags = LittleLong( in->contentFlags );
		out->surfaceFlags = LittleLong( in->surfaceFlags );
	}
}


/*
=================
CMod_LoadSubmodels
=================
*/
void CMod_LoadSubmodels( lump_t *l, clipMap_t	&cm ) {
	dmodel_t	*in;
	cmodel_t	*out;
	int			i, j, count;
	int			*indexes;

	in = (dmodel_t *)(cmod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "CMod_LoadSubmodels: funny lump size");
	count = l->filelen / sizeof(*in);

	if (count < 1) {
		Com_Error (ERR_DROP, "Map with no models");
	}

	// Only the lump's own sanity here. How many of these fit beside the models
	// numbered already - BOX_MODEL_HANDLE included - is CM_LoadMap_Actual's check.
	if ( count > MAX_SUBMODELS ) {
		Com_Error( ERR_DROP, "MAX_SUBMODELS (%d) exceeded by %d", MAX_SUBMODELS, count-MAX_SUBMODELS );
	}

	cm.cmodels = (struct cmodel_s *) Z_Malloc( count * sizeof( *cm.cmodels ), TAG_BSP, qtrue );
	cm.numSubModels = count;

	for ( i=0 ; i<count ; i++, in++, out++)
	{
		out = &cm.cmodels[i];

		for (j=0 ; j<3 ; j++)
		{	// spread the mins / maxs by a pixel
			out->mins[j] = LittleFloat (in->mins[j]) - 1;
			out->maxs[j] = LittleFloat (in->maxs[j]) + 1;
		}

		//rww - I changed this to do the &cm == &cmg check. sof2 does not have to do this,
		//but I think they have a different tracing system that allows it to catch subbsp
		//stuff without extra leaf data. The reason we have to do this for subbsp instances
		//is that they often are compiled in a sort of "prefab" form, so the first model isn't
		//necessarily the world model.
		if ( i == 0 && &cm == &cmg ) {
			continue;	// world model doesn't need other info
		}

		// make a "leaf" just to hold the model's brushes and surfaces
		out->leaf.numLeafBrushes = LittleLong( in->numBrushes );
		indexes = (int *) Z_Malloc( out->leaf.numLeafBrushes * 4, TAG_BSP, qfalse);
		out->leaf.firstLeafBrush = indexes - cm.leafbrushes;
		for ( j = 0 ; j < out->leaf.numLeafBrushes ; j++ ) {
			indexes[j] = LittleLong( in->firstBrush ) + j;
		}

		out->leaf.numLeafSurfaces = LittleLong( in->numSurfaces );
		indexes = (int *) Z_Malloc( out->leaf.numLeafSurfaces * 4, TAG_BSP, qfalse);
		out->leaf.firstLeafSurface = indexes - cm.leafsurfaces;
		for ( j = 0 ; j < out->leaf.numLeafSurfaces ; j++ ) {
			indexes[j] = LittleLong( in->firstSurface ) + j;
		}
	}
}


/*
=================
CMod_LoadNodes

=================
*/
void CMod_LoadNodes( lump_t *l, clipMap_t &cm ) {
	dnode_t		*in;
	int			child;
	cNode_t		*out;
	int			i, j, count;

	in = (dnode_t *)(cmod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "MOD_LoadBmodel: funny lump size");
	count = l->filelen / sizeof(*in);

	if (count < 1)
		Com_Error (ERR_DROP, "Map has no nodes");
	cm.nodes = (cNode_t *) Z_Malloc( count * sizeof( *cm.nodes ), TAG_BSP, qfalse);
	cm.numNodes = count;

	out = cm.nodes;

	for (i=0 ; i<count ; i++, out++, in++)
	{
		const int planeNum = LittleLong( in->planeNum );

		if ( planeNum < 0 || planeNum >= cm.numPlanes ) {
			Com_Error( ERR_DROP, "CMod_LoadNodes: node %i has plane %i of %i", i, planeNum, cm.numPlanes );
		}
		out->plane = cm.planes + planeNum;

		// A child is a node index, or the ones-complement of a leaf index when
		// negative. Both were stored raw and followed later by the trace code,
		// which is where the crash landed - a long way from the file it came
		// from.
		for (j=0 ; j<2 ; j++)
		{
			child = LittleLong (in->children[j]);
			if ( child >= 0 ) {
				if ( child >= count ) {
					Com_Error( ERR_DROP, "CMod_LoadNodes: node %i child %i is node %i of %i",
						i, j, child, count );
				}
			} else {
				const int leaf = -1 - child;

				if ( leaf < 0 || leaf >= cm.numLeafs ) {
					Com_Error( ERR_DROP, "CMod_LoadNodes: node %i child %i is leaf %i of %i",
						i, j, leaf, cm.numLeafs );
				}
			}
			out->children[j] = child;
		}
	}

}

/*
=================
CM_BoundBrush

=================
*/
void CM_BoundBrush( cbrush_t *b ) {
	b->bounds[0][0] = -b->sides[0].plane->dist;
	b->bounds[1][0] = b->sides[1].plane->dist;

	b->bounds[0][1] = -b->sides[2].plane->dist;
	b->bounds[1][1] = b->sides[3].plane->dist;

	b->bounds[0][2] = -b->sides[4].plane->dist;
	b->bounds[1][2] = b->sides[5].plane->dist;
}


/*
=================
CMod_LoadBrushes

=================
*/
void CMod_LoadBrushes( lump_t *l, clipMap_t &cm ) {
	dbrush_t	*in;
	cbrush_t	*out;
	int			i, count;

	in = (dbrush_t *)(cmod_base + l->fileofs);
	if (l->filelen % sizeof(*in)) {
		Com_Error (ERR_DROP, "MOD_LoadBmodel: funny lump size");
	}
	count = l->filelen / sizeof(*in);

	cm.brushes = (cbrush_t *) Z_Malloc( ( BOX_BRUSHES + count ) * sizeof( *cm.brushes ), TAG_BSP, qfalse);
	cm.numBrushes = count;

	out = cm.brushes;

	for ( i=0 ; i<count ; i++, out++, in++ ) {
		{
			const int firstSide = LittleLong(in->firstSide);
			const int numSides = LittleLong(in->numSides);

			if ( firstSide < 0 || numSides < 0 ||
				(int64_t)firstSide + numSides > cm.numBrushSides ) {
				Com_Error( ERR_DROP, "CMod_LoadBrushes: brush %i wants sides %i..%i of %i",
					i, firstSide, firstSide + numSides, cm.numBrushSides );
			}
			out->sides = cm.brushsides + firstSide;
			out->numsides = numSides;
		}

		out->shaderNum = LittleLong( in->shaderNum );
		if ( out->shaderNum < 0 || out->shaderNum >= cm.numShaders ) {
			Com_Error( ERR_DROP, "CMod_LoadBrushes: bad shaderNum: %i", out->shaderNum );
		}
		out->contents = cm.shaders[out->shaderNum].contentFlags;
		//JK2 HACK: for water that cuts vis but is not solid!!! (used on yavin swamp)
		if ( Com_IsOutcast() && ( cm.shaders[out->shaderNum].surfaceFlags & SURF_SLICK ) )
		{
			out->contents &= ~CONTENTS_SOLID;
		}
		CM_OrOfAllContentsFlagsInMap |= out->contents;
		out->checkcount=0;

		CM_BoundBrush( out );
	}

}

/*
=================
CMod_LoadLeafs
=================
*/
void CMod_LoadLeafs (lump_t *l, clipMap_t &cm)
{
	int			i;
	cLeaf_t		*out;
	dleaf_t 	*in;
	int			count;

	in = (dleaf_t *)(cmod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "MOD_LoadBmodel: funny lump size");
	count = l->filelen / sizeof(*in);

	if (count < 1)
		Com_Error (ERR_DROP, "Map with no leafs");

	cm.leafs = (cLeaf_t *) Z_Malloc( ( BOX_LEAFS + count ) * sizeof( *cm.leafs ), TAG_BSP, qfalse);
	cm.numLeafs = count;
	out = cm.leafs;

	for ( i=0 ; i<count ; i++, in++, out++)
	{
		out->cluster = LittleLong (in->cluster);
		out->area = LittleLong (in->area);
		out->firstLeafBrush = LittleLong (in->firstLeafBrush);
		out->numLeafBrushes = LittleLong (in->numLeafBrushes);
		out->firstLeafSurface = LittleLong (in->firstLeafSurface);
		out->numLeafSurfaces = LittleLong (in->numLeafSurfaces);

		if (out->cluster >= cm.numClusters)
			cm.numClusters = out->cluster + 1;
		if (out->area >= cm.numAreas)
			cm.numAreas = out->area + 1;
	}

	cm.areas = (cArea_t *) Z_Malloc( cm.numAreas * sizeof( *cm.areas ), TAG_BSP, qtrue );
	cm.areaPortals = (int *) Z_Malloc( cm.numAreas * cm.numAreas * sizeof( *cm.areaPortals ), TAG_BSP, qtrue );
}

/*
=================
CMod_LoadPlanes
=================
*/
void CMod_LoadPlanes (lump_t *l, clipMap_t &cm)
{
	int			i, j;
	cplane_t	*out;
	dplane_t 	*in;
	int			count;
	int			bits;

	in = (dplane_t *)(cmod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "MOD_LoadBmodel: funny lump size");
	count = l->filelen / sizeof(*in);

	if (count < 1)
		Com_Error (ERR_DROP, "Map with no planes");
	cm.planes = (struct cplane_s *) Z_Malloc( ( BOX_PLANES + count ) * sizeof( *cm.planes ), TAG_BSP, qfalse);
	cm.numPlanes = count;

	out = cm.planes;

	for ( i=0 ; i<count ; i++, in++, out++)
	{
		bits = 0;
		for (j=0 ; j<3 ; j++)
		{
			out->normal[j] = LittleFloat (in->normal[j]);
			if (out->normal[j] < 0)
				bits |= 1<<j;
		}

		out->dist = LittleFloat (in->dist);
		out->type = PlaneTypeForNormal( out->normal );
		out->signbits = bits;
	}
}

/*
=================
CMod_LoadLeafBrushes
=================
*/
void CMod_LoadLeafBrushes (lump_t *l, clipMap_t &cm)
{
	int			i;
	int			*out;
	int		 	*in;
	int			count;

	in = (int *)(cmod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "MOD_LoadBmodel: funny lump size");
	count = l->filelen / sizeof(*in);

	cm.leafbrushes = (int *) Z_Malloc( ( BOX_BRUSHES + count ) * sizeof( *cm.leafbrushes ), TAG_BSP, qfalse);
	cm.numLeafBrushes = count;

	out = cm.leafbrushes;

	for ( i=0 ; i<count ; i++, in++, out++) {
		*out = LittleLong (*in);
	}
}

/*
=================
CMod_LoadLeafSurfaces
=================
*/
void CMod_LoadLeafSurfaces( lump_t *l, clipMap_t &cm )
{
	int			i;
	int			*out;
	int		 	*in;
	int			count;

	in = (int *)(cmod_base + l->fileofs);
	if (l->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "MOD_LoadBmodel: funny lump size");
	count = l->filelen / sizeof(*in);

	cm.leafsurfaces = (int *) Z_Malloc( count * sizeof( *cm.leafsurfaces ), TAG_BSP, qfalse);
	cm.numLeafSurfaces = count;

	out = cm.leafsurfaces;

	for ( i=0 ; i<count ; i++, in++, out++) {
		*out = LittleLong (*in);
	}
}

/*
=================
CMod_LoadBrushSides
=================
*/
void CMod_LoadBrushSides (lump_t *l, clipMap_t &cm)
{
	int				i;
	cbrushside_t	*out;
	dbrushside_t 	*in;
	int				count;
	int				num;

	in = (dbrushside_t *)(cmod_base + l->fileofs);
	if ( l->filelen % sizeof(*in) ) {
		Com_Error (ERR_DROP, "MOD_LoadBmodel: funny lump size");
	}
	count = l->filelen / sizeof(*in);

	cm.brushsides = (cbrushside_t *) Z_Malloc( ( BOX_SIDES + count ) * sizeof( *cm.brushsides ), TAG_BSP, qfalse);
	cm.numBrushSides = count;

	out = cm.brushsides;

	for ( i=0 ; i<count ; i++, in++, out++) {
		num = LittleLong( in->planeNum );
		if ( num < 0 || num >= cm.numPlanes ) {
			Com_Error( ERR_DROP, "CMod_LoadBrushSides: side %i has plane %i of %i", i, num, cm.numPlanes );
		}
		out->plane = &cm.planes[num];
		out->shaderNum = LittleLong( in->shaderNum );
		if ( out->shaderNum < 0 || out->shaderNum >= cm.numShaders ) {
			Com_Error( ERR_DROP, "CMod_LoadBrushSides: bad shaderNum: %i", out->shaderNum );
		}
//		out->surfaceFlags = cm.shaders[out->shaderNum].surfaceFlags;
	}
}


/*
=================
CMod_LoadEntityString
=================
*/
void CMod_LoadEntityString( lump_t *l, clipMap_t &cm, const char* name ) {
	fileHandle_t h;
	char entName[MAX_QPATH];

	// Attempt to load entities from an external .ent file if available
	Q_strncpyz(entName, name, sizeof(entName));
	const size_t entNameLen = strlen(entName);
	entName[entNameLen - 3] = 'e';
	entName[entNameLen - 2] = 'n';
	entName[entNameLen - 1] = 't';
	const int iEntityFileLen = FS_FOpenFileRead(entName, &h, qfalse);
	if (h)
	{
		cm.entityString = (char *) Z_Malloc( iEntityFileLen + 1, TAG_BSP, qfalse );
		cm.numEntityChars = iEntityFileLen + 1;
		FS_Read(cm.entityString, iEntityFileLen, h);
		FS_FCloseFile(h);
		cm.entityString[iEntityFileLen] = '\0';
		Com_Printf("Loaded entities from %s\n", entName);
		return;
	}

	// One byte more than the lump, and a terminator we write ourselves. The
	// entity lump is a C string by convention only - nothing in the format
	// obliges it to end in a zero - and every consumer hands it to COM_Parse,
	// which stops at one. Without this, a lump that does not carry a terminator
	// is parsed past the end of the block it was copied into. The .ent branch
	// above already did it this way; the branch that reads the map did not.
	cm.entityString = (char *) Z_Malloc( l->filelen + 1, TAG_BSP, qfalse);
	cm.numEntityChars = l->filelen + 1;
	memcpy (cm.entityString, cmod_base + l->fileofs, l->filelen);
	cm.entityString[l->filelen] = '\0';
}

/*
=================
CMod_LoadVisibility
=================
*/
void CMod_LoadVisibility( lump_t *l, clipMap_t &cm ) {
	int		len;
	byte	*buf;

    len = l->filelen;
	if ( !len ) {
		cm.clusterBytes = ( cm.numClusters + 31 ) & ~31;
		cm.visibility = (unsigned char *) Z_Malloc( cm.clusterBytes, TAG_BSP, qfalse);
		memset( cm.visibility, 255, cm.clusterBytes );
		return;
	}
	buf = cmod_base + l->fileofs;

	// The two ints are read out of the lump before anything says the lump is
	// long enough to hold them, and the rows they describe are indexed later as
	// visibility + cluster * clusterBytes.
	if ( len < VIS_HEADER ) {
		Com_Error( ERR_DROP, "CMod_LoadVisibility: visibility lump is %i bytes", len );
	}

	cm.vised = qtrue;
	cm.visibility = (unsigned char *) Z_Malloc( len, TAG_BSP, qtrue );

	{
		const int numClusters = LittleLong( ((int *)buf)[0] );
		const int clusterBytes = LittleLong( ((int *)buf)[1] );

		if ( numClusters < 0 || clusterBytes < 0 ||
			(int64_t)numClusters * clusterBytes > len - VIS_HEADER ) {
			Com_Error( ERR_DROP, "CMod_LoadVisibility: %i clusters of %i bytes do not fit in %i",
				numClusters, clusterBytes, len - VIS_HEADER );
		}
		if ( numClusters < cm.numClusters ) {
			Com_Error( ERR_DROP, "CMod_LoadVisibility: %i clusters in the table, %i referred to by leafs",
				numClusters, cm.numClusters );
		}
		if ( clusterBytes < ( numClusters + 7 ) >> 3 ) {
			Com_Error( ERR_DROP, "CMod_LoadVisibility: %i bytes per row is short for %i clusters",
				clusterBytes, numClusters );
		}

		cm.numClusters = numClusters;
		cm.clusterBytes = clusterBytes;
	}

	memcpy (cm.visibility, buf + VIS_HEADER, len - VIS_HEADER );
}

//==================================================================


/*
=================
CMod_LoadPatches
=================
*/
#define	MAX_PATCH_VERTS		1024
void CMod_LoadPatches( lump_t *surfs, lump_t *verts, clipMap_t &cm ) {
	mapVert_t	*dv, *dv_p;
	dsurface_t	*in;
	int			count;
	int			i, j;
	int			c;
	cPatch_t	*patch;
	vec3_t		points[MAX_PATCH_VERTS];
	int			width, height;
	int			shaderNum;

	in = (dsurface_t *)(cmod_base + surfs->fileofs);
	if (surfs->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "MOD_LoadBmodel: funny lump size");
	cm.numSurfaces = count = surfs->filelen / sizeof(*in);
	cm.surfaces = (cPatch_t **) Z_Malloc( cm.numSurfaces * sizeof( cm.surfaces[0] ), TAG_BSP, qtrue );

	dv = (mapVert_t *)(cmod_base + verts->fileofs);
	if (verts->filelen % sizeof(*dv))
		Com_Error (ERR_DROP, "MOD_LoadBmodel: funny lump size");

	// scan through all the surfaces, but only load patches,
	// not planar faces
	for ( i = 0 ; i < count ; i++, in++ ) {
		if ( LittleLong( in->surfaceType ) != MST_PATCH ) {
			continue;		// ignore other surfaces
		}
		// FIXME: check for non-colliding patches

		cm.surfaces[ i ] = patch = (cPatch_t *) Z_Malloc( sizeof( *patch ), TAG_BSP, qtrue );

		// load the full drawverts onto the stack
		width = LittleLong( in->patchWidth );
		height = LittleLong( in->patchHeight );
		c = width * height;
		if ( c > MAX_PATCH_VERTS ) {
			Com_Error( ERR_DROP, "ParseMesh: MAX_PATCH_VERTS" );
		}

		dv_p = dv + LittleLong( in->firstVert );
		for ( j = 0 ; j < c ; j++, dv_p++ ) {
			points[j][0] = LittleFloat( dv_p->xyz[0] );
			points[j][1] = LittleFloat( dv_p->xyz[1] );
			points[j][2] = LittleFloat( dv_p->xyz[2] );
		}

		shaderNum = LittleLong( in->shaderNum );
		patch->contents = cm.shaders[shaderNum].contentFlags;
		CM_OrOfAllContentsFlagsInMap |= patch->contents;

		patch->surfaceFlags = cm.shaders[shaderNum].surfaceFlags;

		// create the internal facet structure
		patch->pc = CM_GeneratePatchCollide( width, height, points );
	}
}

//==================================================================

#ifdef BSPC
/*
==================
CM_FreeMap

Free any loaded map and all submodels
==================
*/
void CM_FreeMap(void) {
	memset( &cm, 0, sizeof( cm ) );
	Hunk_ClearHigh();
	CM_ClearLevelPatches();
}
#endif //BSPC

/*
==================
CM_LoadMap

Loads in the map and all submodels
==================
*/
/*
=================
CMod_ValidateReferences

Every index that points from one lump into another, checked once, after all of
them are loaded.

It is a pass of its own rather than a check inside each loader because the load
order does not match the reference order: leafs are read before the leafbrush
and leafsurface arrays they index into, and submodels before the patches. A
check written in place would be comparing against a count that is still zero,
which reads like a check and is not one.
=================
*/
static void CMod_ValidateReferences( clipMap_t &cm )
{
	int i;

	for ( i = 0 ; i < cm.numLeafBrushes ; i++ ) {
		if ( cm.leafbrushes[i] < 0 || cm.leafbrushes[i] >= cm.numBrushes ) {
			Com_Error( ERR_DROP, "CM_LoadMap: leafbrush %i is brush %i of %i",
				i, cm.leafbrushes[i], cm.numBrushes );
		}
	}

	for ( i = 0 ; i < cm.numLeafSurfaces ; i++ ) {
		if ( cm.leafsurfaces[i] < 0 || cm.leafsurfaces[i] >= cm.numSurfaces ) {
			Com_Error( ERR_DROP, "CM_LoadMap: leafsurface %i is surface %i of %i",
				i, cm.leafsurfaces[i], cm.numSurfaces );
		}
	}

	// A node whose child index leads back to itself, directly or round a longer
	// loop, is not an out-of-range read: every index is legal. What it does is
	// hang CM_PointLeafnum_r, which descends with a plain "while (num >= 0)"
	// and never leaves. For a test machine that is the worst failure there is -
	// it reads as "slow", not as "broken".
	//
	// Reachability from the root, once, with a mark per node: a well-formed BSP
	// tree visits each node exactly once, so a second visit is a cycle and a
	// node never visited is unreachable. Iterative, because a stack overflow
	// while checking for unbounded descent would be its own joke.
	if ( cm.numNodes > 0 ) {
		byte *visited = (byte *)Z_Malloc( cm.numNodes, TAG_TEMP_WORKSPACE, qtrue );
		int *stack = (int *)Z_Malloc( cm.numNodes * sizeof( int ), TAG_TEMP_WORKSPACE, qfalse );
		int top = 0;

		stack[top++] = 0;
		while ( top > 0 ) {
			const int num = stack[--top];
			int j;

			if ( visited[num] ) {
				Z_Free( stack );
				Z_Free( visited );
				Com_Error( ERR_DROP, "CM_LoadMap: node %i is reached twice, the tree has a cycle", num );
			}
			visited[num] = 1;

			for ( j = 0 ; j < 2 ; j++ ) {
				const int child = cm.nodes[num].children[j];

				if ( child >= 0 ) {
					stack[top++] = child;
				}
			}
		}

		for ( i = 0 ; i < cm.numNodes ; i++ ) {
			if ( !visited[i] ) {
				Z_Free( stack );
				Z_Free( visited );
				Com_Error( ERR_DROP, "CM_LoadMap: node %i is not reachable from the root", i );
			}
		}

		Z_Free( stack );
		Z_Free( visited );
	}

	for ( i = 0 ; i < cm.numLeafs ; i++ ) {
		const cLeaf_t *leaf = &cm.leafs[i];

		if ( leaf->firstLeafBrush < 0 || leaf->numLeafBrushes < 0 ||
			(int64_t)leaf->firstLeafBrush + leaf->numLeafBrushes > cm.numLeafBrushes ) {
			// firstLeafBrush is a ptrdiff_t, not an int - see cm_local.h:47 -
			// and this message prints the value that FAILED the bounds test
			// above, so it is exactly the case where the number can be too
			// large for %i to say truthfully.
			Com_Error( ERR_DROP, "CM_LoadMap: leaf %i wants leafbrushes %" PRIdPTR "..%" PRIdPTR " of %i",
				i, leaf->firstLeafBrush, leaf->firstLeafBrush + leaf->numLeafBrushes,
				cm.numLeafBrushes );
		}

		if ( leaf->firstLeafSurface < 0 || leaf->numLeafSurfaces < 0 ||
			(int64_t)leaf->firstLeafSurface + leaf->numLeafSurfaces > cm.numLeafSurfaces ) {
			Com_Error( ERR_DROP, "CM_LoadMap: leaf %i wants leafsurfaces %" PRIdPTR "..%" PRIdPTR " of %i",
				i, leaf->firstLeafSurface, leaf->firstLeafSurface + leaf->numLeafSurfaces,
				cm.numLeafSurfaces );
		}

		// -1 is a solid leaf and legal; anything past the vis table is not, and
		// it is used to index a PVS row.
		if ( leaf->cluster < -1 || leaf->cluster > INT_MAX - 64 ) {
			Com_Error( ERR_DROP, "CM_LoadMap: leaf %i has cluster %i", i, leaf->cluster );
		}

		// cm.numAreas IS NOT A BOUND. CMod_LoadLeafs grew it out of these very
		// values - "if (out->area >= cm.numAreas) cm.numAreas = out->area + 1"
		// - so this condition was a tautology and has never once been true. It
		// read as a range check and was arithmetic agreeing with itself.
		//
		// What actually bounds an area is the width of the bit vector it
		// indexes, and that is fixed rather than derived: byte[MAX_MAP_AREA_BYTES]
		// in clientSnapshot_t, in the client's own copy, in the cgame snapshot
		// and in two renderer structures. CM_WriteAreaBits writes buffer[i>>3]
		// for every i below cm.numAreas, so a map with more areas than the
		// vector holds is not a rejected map - it is a write past the end of
		// the server's frame. The renderer's copy of this loader has bounded
		// the same field against MAX_MAP_AREAS all along.
		//
		// Retail is nowhere near it: the widest of the 167 shipped maps of the
		// two games reaches area 26, and doom_detention is the one that does.
		if ( leaf->area < -1 || leaf->area >= MAX_MAP_AREAS ) {
			Com_Error( ERR_DROP, "CM_LoadMap: leaf %i is in area %i, and the area bit vector holds %i",
				i, leaf->area, MAX_MAP_AREAS );
		}
	}
}

void *gpvCachedMapDiskImage = NULL;
// Its length, which used to be knowable only inside CM_LoadMap. The renderer
// reads this same buffer through R_CachedMapImage() and had no way to ask how
// long it is - so every bounds check it could make against the lump table was
// unmakeable. See RE_LoadWorldMap.
int   giCachedMapDiskImageSize = 0;
char  gsCachedMapDiskImage[MAX_QPATH];
qboolean gbUsingCachedMapDataRightNow = qfalse;	// if true, signifies that you can't delete this at the moment!! (used during z_malloc()-fail recovery attempt)

// called in response to a "devmapbsp blah" or "devmapall blah" command, do NOT use inside CM_Load unless you pass in qtrue
//
// new bool return used to see if anything was freed, used during z_malloc failure re-try
//
qboolean CM_DeleteCachedMap(qboolean bGuaranteedOkToDelete)
{
	qboolean bActuallyFreedSomething = qfalse;

	if (bGuaranteedOkToDelete || !gbUsingCachedMapDataRightNow)
	{
		// dump cached disk image...
		//
		if (gpvCachedMapDiskImage)
		{
			Z_Free(	gpvCachedMapDiskImage );
					gpvCachedMapDiskImage = NULL;
					giCachedMapDiskImageSize = 0;

			bActuallyFreedSomething = qtrue;
		}
		gsCachedMapDiskImage[0] = '\0';

		// force map loader to ignore cached internal BSP structures for next level CM_LoadMap() call...
		//
		cmg.name[0] = '\0';
	}

	return bActuallyFreedSomething;
}

// How many inline models are numbered ahead of cm: none for the map itself, and
// for a sub-BSP the map's and then every sub-BSP loaded before it - the same walk
// CM_ClipHandleToModel makes. Counted rather than read from TotalSubModels, which
// only CM_ClearMap resets and a reload from scratch does not.
static int CM_InlineModelsBefore( const clipMap_t &cm )
{
	if ( &cm == &cmg ) {
		return 0;
	}

	int count = cmg.numSubModels;

	for ( int i = 0; i < NumSubBSP && &SubBSP[i] != &cm; i++ ) {
		count += SubBSP[i].numSubModels;
	}
	return count;
}

static void CM_LoadMap_Actual( const char *name, qboolean clientload, int *checksum, clipMap_t &cm ) {
	const int		*buf;
	size_t			i;
	dheader_t		header;
	static unsigned	last_checksum;
	void			*subBSPData = NULL;

	if ( !name || !name[0] ) {
		Com_Error( ERR_DROP, "CM_LoadMap: NULL name" );
	}

#ifndef BSPC
	cm_noAreas = Cvar_Get ("cm_noAreas", "0", CVAR_CHEAT,
		"ignore area portals when working out what is visible to the server" );
	cm_noCurves = Cvar_Get ("cm_noCurves", "0", CVAR_CHEAT,
		"leave curved surfaces out of the collision model entirely" );
	cm_playerCurveClip = Cvar_Get ("cm_playerCurveClip", "1", CVAR_ARCHIVE_ND|CVAR_CHEAT,
		"let the player collide with curved surfaces as curves rather than as their control hull" );
#endif
	Com_DPrintf( "CM_LoadMap( %s, %i )\n", name, clientload );

	if ( !strcmp( cm.name, name ) && clientload ) {
		*checksum = last_checksum;
		return;
	}

	if (&cm == &cmg)
	{
		// if there was a cached disk image but the name was empty (ie ERR_DROP happened) or just doesn't match
		//	the current name, then ditch it...
		//
		if (gpvCachedMapDiskImage &&
			(gsCachedMapDiskImage[0] == '\0' || strcmp( gsCachedMapDiskImage, name ))
			)
		{
			Z_Free(gpvCachedMapDiskImage);
				   gpvCachedMapDiskImage = NULL;
				   giCachedMapDiskImageSize = 0;
		   gsCachedMapDiskImage[0] = '\0';

		   CM_ClearMap();
		}
	}

	// if there's a valid map name, and it's the same as last time (respawn?), and it's the server-load,
	//	then keep the data from last time...
	//
	if (name[0] && !strcmp( cm.name, name ) && !clientload && &cm == &cmg )
	{
		// clear some stuff that needs zeroing...
		//
		cm.floodvalid = 0;
		//NO... don't reset this because the brush checkcounts are cached,
		//so when you load up, brush checkcounts equal the cm.checkcount
		//and the trace will be skipped (because everything loads and
		//traces in the same exact order ever time you load the map)
		cm.checkcount++;// = 0;
		memset(cm.areas,		0, cm.numAreas * sizeof( *cm.areas ));
		memset(cm.areaPortals,	0, cm.numAreas * cm.numAreas * sizeof( *cm.areaPortals ));
	}
	else
	{
		// ... else load map from scratch...
		//
		if (&cm == &cmg)
		{
			assert(!clientload);	// logic check. I'm assuming that a client load doesn't get this far?

			// free old stuff
			CM_FreeDfwData( cm );
			memset( &cm, 0, sizeof( cm ) );
			CM_ClearLevelPatches();
			Z_TagFree(TAG_BSP);

			if ( !name[0] ) {
				cm.numLeafs = 1;
				cm.numClusters = 1;
				cm.numAreas = 1;
				cm.cmodels = (struct cmodel_s *) Z_Malloc( sizeof( *cm.cmodels ), TAG_BSP, qtrue );
				*checksum = 0;
				return;
			}
		}

		// Try DF3 native .dfw map (level/<map>.dfw) before legacy retail .bsp (FMT-03).
		if ( CM_TryLoadDfwMap( name, cm, &last_checksum ) )
		{
			CM_OrOfAllContentsFlagsInMap |= CM_DfwOrContents( cm );
			{
				const int before = CM_InlineModelsBefore( cm );
				if ( before + cm.numSubModels > BOX_MODEL_HANDLE ) {
					Com_Error( ERR_DROP, "CM_LoadMap: %s brings %d inline models and %d are numbered already; "
						"a map and its misc_bsp instances share %d", name, cm.numSubModels, before, BOX_MODEL_HANDLE );
				}
			}
			TotalSubModels += cm.numSubModels;
			if ( &cm == &cmg )
			{
				if ( gpvCachedMapDiskImage )
				{
					Z_Free( gpvCachedMapDiskImage );
					gpvCachedMapDiskImage = NULL;
					giCachedMapDiskImageSize = 0;
					gsCachedMapDiskImage[0] = '\0';
				}
				CM_InitBoxHull();
			}
			*checksum = last_checksum;
			CM_FloodAreaConnections( cm );
			if ( !clientload ) {
				Q_strncpyz( cm.name, name, sizeof( cm.name ) );
			}
			CM_CleanLeafCache();
			return;
		}

		// load the file into a buffer that we either discard as usual at the bottom, or if we've got enough memory
		//	then keep it long enough to save the renderer re-loading it, then discard it after that.
		//
		fileHandle_t h;
		const int iBSPLen = FS_FOpenFileRead( name, &h, qfalse );
		if(!h)
		{
			Com_Error (ERR_DROP, "Couldn't load %s", name);
			return;
		}

		// A file shorter than one header was read as one anyway: the copy at
		// "header = *(dheader_t *)buf" below takes sizeof(dheader_t) bytes out
		// of an allocation of iBSPLen, and the version check that would have
		// rejected the file happens after it. Eight bytes past the end of the
		// heap block, for a map truncated by a bad download or a broken pk3,
		// and AddressSanitizer says so the moment one is loaded.
		//
		// Checked here rather than after the read, because the point is not to
		// reach the read.
		if ( iBSPLen < (int)sizeof( dheader_t ) )
		{
			FS_FCloseFile( h );
			Com_Error( ERR_DROP, "CM_LoadMap: %s is %i bytes, shorter than a "
				"BSP header (%i)", name, iBSPLen, (int)sizeof( dheader_t ) );
			return;
		}
		//rww - only do this when not loading a sub-bsp!
		if (&cm == &cmg)
		{
			if (gpvCachedMapDiskImage && gsCachedMapDiskImage[0])
			{ //didn't get cleared elsewhere so free it before we allocate the pointer again
			  //Maps with terrain will allow this to happen because they want everything to be cleared out (going between terrain and no-terrain is messy)
				Z_Free(gpvCachedMapDiskImage);
			}
			gsCachedMapDiskImage[0]	= '\0';		// flag that map isn't valid, until name is filled in
			gpvCachedMapDiskImage	= Z_Malloc( iBSPLen, TAG_BSP_DISKIMAGE, qfalse);
			giCachedMapDiskImageSize = iBSPLen;
			FS_Read(gpvCachedMapDiskImage, iBSPLen, h);
			FS_FCloseFile( h );

			buf = (int*) gpvCachedMapDiskImage;	// so the rest of the code works as normal
		}
		else
		{ //otherwise, read straight in..
			subBSPData = Z_Malloc( iBSPLen, TAG_BSP_DISKIMAGE, qfalse);
			FS_Read(subBSPData, iBSPLen, h);
			FS_FCloseFile( h );

			buf = (int*)subBSPData;
		}

		// carry on as before...

		last_checksum = LittleLong (Com_BlockChecksum (buf, iBSPLen));

		// Every lump inside the file, before a single one of them is read.
		//
		// The loaders below all do the same thing with a lump - add its offset
		// to cmod_base and read filelen/sizeof(element) elements - and nothing
		// compared either number against the length of the file. A lump offset
		// is a signed int out of a .bsp, and a .bsp arrives in a pk3. See
		// cm_bsp_check.h; the check also compares the identifier, which
		// BSP_IDENT declared and nothing had ever read.
		{
			const char *bad = BSP_CheckHeader( (const unsigned char *)buf, (size_t)iBSPLen );

			if ( bad ) {
				Z_Free( gpvCachedMapDiskImage );
				gpvCachedMapDiskImage = NULL;
				giCachedMapDiskImageSize = 0;

				Com_Error( ERR_DROP, "CM_LoadMap: %s: %s", name, bad );
				return;
			}
		}

		header = *(dheader_t *)buf;
		for (i=0 ; i<sizeof(dheader_t)/4 ; i++) {
			((int *)&header)[i] = LittleLong ( ((int *)&header)[i]);
		}

		cmod_base = (byte *)buf;

		// Every loader below indexes through header.lumps[N].fileofs, and until
		// now nothing established that those offsets land inside the file that
		// was read. The renderer loads this same BSP a second time and has the
		// same check; this one matters more, because CM_LoadMap runs first -
		// a hostile map never reaches the renderer's copy.
		for ( int lump = 0 ; lump < HEADER_LUMPS ; lump++ ) {
			const int ofs = header.lumps[lump].fileofs;
			const int len = header.lumps[lump].filelen;

			if ( ofs < 0 || len < 0 || (int64_t)ofs + len > iBSPLen ) {
				Com_Error( ERR_DROP, "CM_LoadMap: %s lump %i is at %i..%i, outside a file of %i bytes",
					name, lump, ofs, ofs + len, iBSPLen );
			}
		}

		// load into heap
		CMod_LoadShaders( &header.lumps[LUMP_SHADERS], cm );
		CMod_LoadLeafs (&header.lumps[LUMP_LEAFS], cm);
		CMod_LoadLeafBrushes (&header.lumps[LUMP_LEAFBRUSHES], cm);
		CMod_LoadLeafSurfaces (&header.lumps[LUMP_LEAFSURFACES], cm);
		CMod_LoadPlanes (&header.lumps[LUMP_PLANES], cm);
		CMod_LoadBrushSides (&header.lumps[LUMP_BRUSHSIDES], cm);
		CMod_LoadBrushes (&header.lumps[LUMP_BRUSHES], cm);
		CMod_LoadSubmodels (&header.lumps[LUMP_MODELS], cm);
		CMod_LoadNodes (&header.lumps[LUMP_NODES], cm);
		CMod_LoadEntityString (&header.lumps[LUMP_ENTITIES], cm, name );
		CMod_LoadVisibility( &header.lumps[LUMP_VISIBILITY], cm );
		CMod_LoadPatches( &header.lumps[LUMP_SURFACES], &header.lumps[LUMP_DRAWVERTS], cm );
		CMod_ValidateReferences( cm );

		// The map and every misc_bsp pasted into it share one numbering of inline
		// models - a sub-BSP's follow the map's and each other's in load order - and
		// CM_ClipHandleToModel answers BOX_MODEL_HANDLE before it looks at any sub-BSP,
		// so a model numbered there would collide as the temporary box without a word.
		// cgame keeps the same numbering in tables MAX_SUBMODELS wide. Nothing counted
		// the total before this; the Academy cgame wrote past its table instead.
		{
			const int before = CM_InlineModelsBefore( cm );

			if ( before + cm.numSubModels > BOX_MODEL_HANDLE ) {
				Com_Error( ERR_DROP, "CM_LoadMap: %s brings %d inline models and %d are numbered already; "
					"a map and its misc_bsp instances share %d", name, cm.numSubModels, before, BOX_MODEL_HANDLE );
			}
		}

		TotalSubModels += cm.numSubModels;

		// we are NOT freeing the file, because it is cached for the ref
		//actually we do because the new hunk sys won't allow it
		// actually we DON'T now <g>, if we've got enough ram to keep it for the renderer's disk-load...
		//
		extern qboolean Sys_LowPhysicalMemory();
		if (Sys_LowPhysicalMemory() //|| com_dedicated->integer	// no need to check for dedicated in single-player codebase
			)
		{
			Z_Free(	gpvCachedMapDiskImage );
					gpvCachedMapDiskImage = NULL;
					giCachedMapDiskImageSize = 0;
		}
		else
		{
			// ... do nothing, and let the renderer free it after it's finished playing with it...
			//
		}

		if (subBSPData)
		{
			Z_Free(subBSPData);
		}

		if (&cm == &cmg)
		{
			CM_InitBoxHull ();

			Q_strncpyz( gsCachedMapDiskImage, name, sizeof(gsCachedMapDiskImage) );	// so the renderer can check it
		}
	}

	*checksum = last_checksum;

	// do this whether or not the map was cached from last load...
	//
	CM_FloodAreaConnections (cm);

	// allow this to be cached if it is loaded by the server
	if ( !clientload ) {
		Q_strncpyz( cm.name, name, sizeof( cm.name ) );
	}
	CM_CleanLeafCache();
}

// need a wrapper function around this because of multiple returns, need to ensure bool is correct...
//
void CM_LoadMap( const char *name, qboolean clientload, int *checksum, qboolean subBSP )
{
	if (subBSP)
	{
		Com_DPrintf("^5CM_LoadMap->CMLoadSubBSP(%s, %i)\n", name, qfalse);
		CM_LoadSubBSP(va("maps/%s.bsp", ((const char *)name) + 1), qfalse);
		//CM_LoadMap_Actual( name, clientload, checksum, cmg );
	}
	else
	{
		gbUsingCachedMapDataRightNow = qtrue;	// !!!!!!!!!!!!!!!!!!

			CM_LoadMap_Actual( name, clientload, checksum, cmg );

		gbUsingCachedMapDataRightNow = qfalse;	// !!!!!!!!!!!!!!!!!!
	}
	/*
	gbUsingCachedMapDataRightNow = qtrue;	// !!!!!!!!!!!!!!!!!!

		CM_LoadMap_Actual( name, clientload, checksum, cmg );

	gbUsingCachedMapDataRightNow = qfalse;	// !!!!!!!!!!!!!!!!!!
	*/
}

qboolean CM_SameMap(const char *server)
{
	if (!cmg.name[0] || !server || !server[0])
	{
		return qfalse;
	}

	if (Q_stricmp(cmg.name, va("maps/%s.bsp", server)))
	{
		return qfalse;
	}

	return qtrue;
}

/*
==================
CM_ClearMap
==================
*/
void CM_ClearMap( void )
{
	int		i;

	CM_OrOfAllContentsFlagsInMap = CONTENTS_BODY;

	CM_FreeDfwData( cmg );
	memset( &cmg, 0, sizeof( cmg ) );
	CM_ClearLevelPatches();

	for(i = 0; i < NumSubBSP; i++)
	{
		CM_FreeDfwData( SubBSP[i] );
		memset(&SubBSP[i], 0, sizeof(SubBSP[0]));
	}
	NumSubBSP = 0;
	TotalSubModels = 0;
}

int CM_TotalMapContents()
{
	return CM_OrOfAllContentsFlagsInMap;
}

/*
==================
CM_ClipHandleToModel
==================
*/
cmodel_t	*CM_ClipHandleToModel( clipHandle_t handle, clipMap_t **clipMap )
{
	int		i;
	int		count;

	if ( handle < 0 )
	{
		Com_Error( ERR_DROP, "CM_ClipHandleToModel: bad handle %i", handle );
	}
	if ( handle < cmg.numSubModels )
	{
		if (clipMap)
		{
			*clipMap = &cmg;
		}
		return &cmg.cmodels[handle];
	}
	if ( handle == BOX_MODEL_HANDLE )
	{
		if (clipMap)
		{
			*clipMap = &cmg;
		}
		return &box_model;
	}

	count = cmg.numSubModels;
	for(i = 0; i < NumSubBSP; i++)
	{
		if (handle < count + SubBSP[i].numSubModels)
		{
			if (clipMap)
			{
				*clipMap = &SubBSP[i];
			}
			return &SubBSP[i].cmodels[handle - count];
		}
		count += SubBSP[i].numSubModels;
	}

	if ( handle < MAX_SUBMODELS )
	{
		Com_Error( ERR_DROP, "CM_ClipHandleToModel: bad handle %i < %i < %i",
			cmg.numSubModels, handle, MAX_SUBMODELS );
	}
	Com_Error( ERR_DROP, "CM_ClipHandleToModel: bad handle %i", handle + MAX_SUBMODELS );

	return NULL;
}

/*
==================
CM_InlineModel
==================
*/
clipHandle_t	CM_InlineModel( int index ) {
	if ( index < 0 || index >= TotalSubModels ) {
		Com_Error( ERR_DROP, "CM_InlineModel: bad number: %d >= %d (may need to re-BSP map?)", index, TotalSubModels );
	}
	return index;
}

int		CM_NumInlineModels( void ) {
	return cmg.numSubModels;
}

char	*CM_EntityString( void ) {
	return cmg.entityString;
}

char *CM_SubBSPEntityString( int index )
{
	return SubBSP[index].entityString;
}

int		CM_LeafCluster( int leafnum ) {
	if (leafnum < 0 || leafnum >= cmg.numLeafs) {
		Com_Error (ERR_DROP, "CM_LeafCluster: bad number");
	}
	return cmg.leafs[leafnum].cluster;
}

int		CM_LeafArea( int leafnum ) {
	if ( leafnum < 0 || leafnum >= cmg.numLeafs ) {
		Com_Error (ERR_DROP, "CM_LeafArea: bad number");
	}
	return cmg.leafs[leafnum].area;
}

//=======================================================================


/*
===================
CM_InitBoxHull

Set up the planes and nodes so that the six floats of a bounding box
can just be stored out and get a proper clipping hull structure.
===================
*/
void CM_InitBoxHull (void)
{
	int			i;
	int			side;
	cplane_t	*p;
	cbrushside_t	*s;

	box_planes = &cmg.planes[cmg.numPlanes];

	box_brush = &cmg.brushes[cmg.numBrushes];
	box_brush->numsides = 6;
	box_brush->sides = cmg.brushsides + cmg.numBrushSides;
	box_brush->contents = CONTENTS_BODY;

	box_model.leaf.numLeafBrushes = 1;
//	box_model.leaf.firstLeafBrush = cmg.numBrushes;
	box_model.leaf.firstLeafBrush = cmg.numLeafBrushes;
	cmg.leafbrushes[cmg.numLeafBrushes] = cmg.numBrushes;

	for (i=0 ; i<6 ; i++)
	{
		side = i&1;

		// brush sides
		s = &cmg.brushsides[cmg.numBrushSides+i];
		s->plane = 	cmg.planes + (cmg.numPlanes+i*2+side);
		s->shaderNum = cmg.numShaders;	//not storing flags directly anymore, so be sure to point @ a valid shader

		// planes
		p = &box_planes[i*2];
		p->type = i>>1;
		p->signbits = 0;
		VectorClear (p->normal);
		p->normal[i>>1] = 1;

		p = &box_planes[i*2+1];
		p->type = 3 + (i>>1);
		p->signbits = 0;
		VectorClear (p->normal);
		p->normal[i>>1] = -1;

		SetPlaneSignbits( p );
	}
}



/*
===================
CM_HeadnodeForBox

To keep everything totally uniform, bounding boxes are turned into small
BSP trees instead of being compared directly.
===================
*/
clipHandle_t CM_TempBoxModel( const vec3_t mins, const vec3_t maxs) {//, const int contents ) {
	box_planes[0].dist = maxs[0];
	box_planes[1].dist = -maxs[0];
	box_planes[2].dist = mins[0];
	box_planes[3].dist = -mins[0];
	box_planes[4].dist = maxs[1];
	box_planes[5].dist = -maxs[1];
	box_planes[6].dist = mins[1];
	box_planes[7].dist = -mins[1];
	box_planes[8].dist = maxs[2];
	box_planes[9].dist = -maxs[2];
	box_planes[10].dist = mins[2];
	box_planes[11].dist = -mins[2];

	VectorCopy( mins, box_brush->bounds[0] );
	VectorCopy( maxs, box_brush->bounds[1] );

	//FIXME: this is the "correct" way, but not the way JK2 was designed around... fix for further projects
	//box_brush->contents = contents;

	return BOX_MODEL_HANDLE;
}


/*
===================
CM_ModelBounds
===================
*/
void CM_ModelBounds( clipMap_t &cm, clipHandle_t model, vec3_t mins, vec3_t maxs )
{
	cmodel_t	*cmod;

	cmod = CM_ClipHandleToModel( model );
	VectorCopy( cmod->mins, mins );
	VectorCopy( cmod->maxs, maxs );
}

int CM_LoadSubBSP(const char *name, qboolean clientload)
{
	int		i;
	int		checksum;
	int		count;

	count = cmg.numSubModels;
	for(i = 0; i < NumSubBSP; i++)
	{
		if (!Q_stricmp(name, SubBSP[i].name))
		{
			return count;
		}
		count += SubBSP[i].numSubModels;
	}

	if (NumSubBSP == MAX_SUB_BSP)
	{
		Com_Error (ERR_DROP, "CM_LoadSubBSP: too many unique sub BSPs");
	}

	Com_DPrintf("CM_LoadSubBSP(%s, %i)\n", name, clientload);

	CM_LoadMap_Actual( name, clientload, &checksum, SubBSP[NumSubBSP] );
	NumSubBSP++;

	return count;
}

int CM_FindSubBSP(int modelIndex)
{
	int		i;
	int		count;

	count = cmg.numSubModels;
	if (modelIndex < count)
	{	// belongs to the main bsp
		return -1;
	}

	for(i = 0; i < NumSubBSP; i++)
	{
		count += SubBSP[i].numSubModels;
		if (modelIndex < count)
		{
			return i;
		}
	}
	return -1;
}

void CM_GetWorldBounds ( vec3_t mins, vec3_t maxs )
{
	VectorCopy ( cmg.cmodels[0].mins, mins );
	VectorCopy ( cmg.cmodels[0].maxs, maxs );
}

int CM_ModelContents_Actual( clipHandle_t model, clipMap_t *cm )
{
	if ( !cm ) {
		cm = &cmg;
	}

	int contents = 0;
	const cmodel_t *cmod = CM_ClipHandleToModel( model, &cm );
	for ( int i = 0; i < cmod->leaf.numLeafBrushes; i++ ) {
		int brushNum = cm->leafbrushes[cmod->leaf.firstLeafBrush + i];
		contents |= cm->brushes[brushNum].contents;
	}

	if ( cm->dfw ) {
		contents |= CM_DfwModelColMeshContents( *cm, cmod->leaf );
	} else {
		for ( int i = 0; i < cmod->leaf.numLeafSurfaces; i++ ) {
			int surfaceNum = cm->leafsurfaces[cmod->leaf.firstLeafSurface + i];
			if ( cm->surfaces[surfaceNum] ) {
				// HERNH?  How could we have a null surf within our cmod->leaf.numLeafSurfaces?
				contents |= cm->surfaces[surfaceNum]->contents;
			}
		}
	}

	return contents;
}

int CM_ModelContents(  clipHandle_t model, int subBSPIndex )
{
	if (subBSPIndex < 0)
	{
		return CM_ModelContents_Actual(model, NULL);
	}

	return CM_ModelContents_Actual(model, &SubBSP[subBSPIndex]);
}

//support for save/load games
/*
===================
CM_WritePortalState

Writes the portal state to a savegame file
===================
*/
//
qboolean SG_Append(unsigned int chid, const void *data, int length);
int SG_Read(unsigned int chid, void *pvAddress, int iLength, void **ppvAddressPtr = NULL);

void CM_WritePortalState()
{
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	saved_game.write_chunk<int32_t>(
		INT_ID('P', 'R', 'T', 'S'),
		::cmg.areaPortals,
		::cmg.numAreas * ::cmg.numAreas);
}

/*
===================
CM_ReadPortalState

Reads the portal state from a savegame file
and recalculates the area connections
===================
*/
void CM_ReadPortalState()
{
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	saved_game.read_chunk<int32_t>(
		INT_ID('P', 'R', 'T', 'S'),
		::cmg.areaPortals,
		::cmg.numAreas * ::cmg.numAreas);

	CM_FloodAreaConnections (cmg);
}
