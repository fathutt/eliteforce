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

// cm_load.cpp -- native .dfw collision model loading & clip-handle registry

#include "cm_local.h"
#include "cm_dfw.h"
#include "core/saved_game.h"
#include "core/saved_game_helper.h"

static_assert( MAX_MAP_AREA_BYTES * 8 >= MAX_MAP_AREAS,
	"MAX_MAP_AREA_BYTES must hold one bit per area: see MAX_MAP_AREAS in qfiles.h" );

clipMap_t	cmg;
int			c_pointcontents;
int			c_traces, c_brush_traces, c_patch_traces;

cvar_t		*cm_noAreas;
cvar_t		*cm_noCurves;
cvar_t		*cm_playerCurveClip;

cmodel_t	box_model;
cplane_t	*box_planes;
cbrush_t	*box_brush;

int			CM_OrOfAllContentsFlagsInMap;

void	CM_InitBoxHull( void );
void	CM_FloodAreaConnections( clipMap_t &cm );

clipMap_t	SubBSP[MAX_SUB_BSP];
int			NumSubBSP = 0, TotalSubModels = 0;

void *gpvCachedMapDiskImage = NULL;
int   giCachedMapDiskImageSize = 0;
char  gsCachedMapDiskImage[MAX_QPATH];
qboolean gbUsingCachedMapDataRightNow = qfalse;

qboolean CM_DeleteCachedMap( qboolean bGuaranteedOkToDelete )
{
	qboolean bActuallyFreedSomething = qfalse;

	if ( bGuaranteedOkToDelete || !gbUsingCachedMapDataRightNow )
	{
		if ( gpvCachedMapDiskImage )
		{
			Z_Free( gpvCachedMapDiskImage );
			gpvCachedMapDiskImage = NULL;
			giCachedMapDiskImageSize = 0;
			bActuallyFreedSomething = qtrue;
		}
		gsCachedMapDiskImage[0] = '\0';
		cmg.name[0] = '\0';
	}

	return bActuallyFreedSomething;
}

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

static void CM_LoadMap_Actual( const char *name, qboolean clientload, int *checksum, clipMap_t &cm )
{
	static unsigned last_checksum;

	if ( !name || !name[0] ) {
		Com_Error( ERR_DROP, "CM_LoadMap: NULL name" );
	}

	cm_noAreas = Cvar_Get( "cm_noAreas", "0", CVAR_CHEAT,
		"ignore area portals when working out what is visible to the server" );
	cm_noCurves = Cvar_Get( "cm_noCurves", "0", CVAR_CHEAT,
		"leave curved surfaces out of the collision model entirely" );
	cm_playerCurveClip = Cvar_Get( "cm_playerCurveClip", "1", CVAR_ARCHIVE_ND|CVAR_CHEAT,
		"let the player collide with curved surfaces as curves rather than as their control hull" );

	Com_DPrintf( "CM_LoadMap( %s, %i )\n", name, clientload );

	if ( !strcmp( cm.name, name ) && clientload ) {
		*checksum = last_checksum;
		return;
	}

	if ( &cm == &cmg )
	{
		if ( gpvCachedMapDiskImage &&
			 ( gsCachedMapDiskImage[0] == '\0' || strcmp( gsCachedMapDiskImage, name ) ) )
		{
			Z_Free( gpvCachedMapDiskImage );
			gpvCachedMapDiskImage = NULL;
			giCachedMapDiskImageSize = 0;
			gsCachedMapDiskImage[0] = '\0';
			CM_ClearMap();
		}
	}

	if ( name[0] && !strcmp( cm.name, name ) && !clientload && &cm == &cmg )
	{
		cm.floodvalid = 0;
		cm.checkcount++;
		memset( cm.areas, 0, cm.numAreas * sizeof( *cm.areas ) );
		memset( cm.areaPortals, 0, cm.numAreas * cm.numAreas * sizeof( *cm.areaPortals ) );
	}
	else
	{
		if ( &cm == &cmg )
		{
			assert( !clientload );

			CM_FreeDfwData( cm );
			memset( &cm, 0, sizeof( cm ) );
			Z_TagFree( TAG_BSP );

			if ( !name[0] ) {
				cm.numLeafs = 1;
				cm.numClusters = 1;
				cm.numAreas = 1;
				cm.cmodels = (struct cmodel_s *)Z_Malloc( sizeof( *cm.cmodels ), TAG_BSP, qtrue );
				*checksum = 0;
				return;
			}
		}

		if ( !CM_TryLoadDfwMap( name, cm, &last_checksum ) )
		{
			Com_Error( ERR_DROP, "Couldn't load %s", name );
			return;
		}

		CM_OrOfAllContentsFlagsInMap |= CM_DfwOrContents( cm );
		{
			const int before = CM_InlineModelsBefore( cm );
			if ( before + cm.numSubModels > BOX_MODEL_HANDLE ) {
				Com_Error( ERR_DROP, "CM_LoadMap: %s brings %d inline models and %d are numbered already; "
					"a map and its sub-levels share %d", name, cm.numSubModels, before, BOX_MODEL_HANDLE );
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
	}

	*checksum = last_checksum;
	CM_FloodAreaConnections( cm );
	if ( !clientload ) {
		Q_strncpyz( cm.name, name, sizeof( cm.name ) );
	}
	CM_CleanLeafCache();
}

void CM_LoadMap( const char *name, qboolean clientload, int *checksum, qboolean subBSP )
{
	if ( subBSP )
	{
		Com_DPrintf( "^5CM_LoadMap->CMLoadSubBSP(%s, %i)\n", name, qfalse );
		CM_LoadSubBSP( va( "maps/%s.bsp", ((const char *)name) + 1 ), qfalse );
	}
	else
	{
		gbUsingCachedMapDataRightNow = qtrue;
		CM_LoadMap_Actual( name, clientload, checksum, cmg );
		gbUsingCachedMapDataRightNow = qfalse;
	}
}

qboolean CM_SameMap( const char *server )
{
	if ( !cmg.name[0] || !server || !server[0] )
		return qfalse;
	if ( Q_stricmp( cmg.name, va( "maps/%s.bsp", server ) ) )
		return qfalse;
	return qtrue;
}

void CM_ClearMap( void )
{
	CM_OrOfAllContentsFlagsInMap = CONTENTS_BODY;

	CM_FreeDfwData( cmg );
	memset( &cmg, 0, sizeof( cmg ) );

	for ( int i = 0; i < NumSubBSP; i++ )
	{
		CM_FreeDfwData( SubBSP[i] );
		memset( &SubBSP[i], 0, sizeof( SubBSP[0] ) );
	}
	NumSubBSP = 0;
	TotalSubModels = 0;
}

int CM_TotalMapContents()
{
	return CM_OrOfAllContentsFlagsInMap;
}

cmodel_t *CM_ClipHandleToModel( clipHandle_t handle, clipMap_t **clipMap )
{
	if ( handle < 0 )
	{
		Com_Error( ERR_DROP, "CM_ClipHandleToModel: bad handle %i", handle );
	}
	if ( handle < cmg.numSubModels )
	{
		if ( clipMap )
			*clipMap = &cmg;
		return &cmg.cmodels[handle];
	}
	if ( handle == BOX_MODEL_HANDLE )
	{
		if ( clipMap )
			*clipMap = &cmg;
		return &box_model;
	}

	int count = cmg.numSubModels;
	for ( int i = 0; i < NumSubBSP; i++ )
	{
		if ( handle < count + SubBSP[i].numSubModels )
		{
			if ( clipMap )
				*clipMap = &SubBSP[i];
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

clipHandle_t CM_InlineModel( int index )
{
	if ( index < 0 || index >= TotalSubModels ) {
		Com_Error( ERR_DROP, "CM_InlineModel: bad number: %d >= %d", index, TotalSubModels );
	}
	return index;
}

int CM_NumInlineModels( void )
{
	return cmg.numSubModels;
}

char *CM_EntityString( void )
{
	return cmg.entityString;
}

char *CM_SubBSPEntityString( int index )
{
	return SubBSP[index].entityString;
}

int CM_LeafCluster( int leafnum )
{
	if ( leafnum < 0 || leafnum >= cmg.numLeafs ) {
		Com_Error( ERR_DROP, "CM_LeafCluster: bad number" );
	}
	return cmg.leafs[leafnum].cluster;
}

int CM_LeafArea( int leafnum )
{
	if ( leafnum < 0 || leafnum >= cmg.numLeafs ) {
		Com_Error( ERR_DROP, "CM_LeafArea: bad number" );
	}
	return cmg.leafs[leafnum].area;
}

void CM_InitBoxHull( void )
{
	box_planes = &cmg.planes[cmg.numPlanes];

	box_brush = &cmg.brushes[cmg.numBrushes];
	box_brush->numsides = 6;
	box_brush->sides = cmg.brushsides + cmg.numBrushSides;
	box_brush->contents = CONTENTS_BODY;

	box_model.leaf.numLeafBrushes = 1;
	box_model.leaf.firstLeafBrush = cmg.numLeafBrushes;
	cmg.leafbrushes[cmg.numLeafBrushes] = cmg.numBrushes;

	for ( int i = 0; i < 6; i++ )
	{
		const int side = i & 1;

		cbrushside_t *s = &cmg.brushsides[cmg.numBrushSides + i];
		s->plane = cmg.planes + ( cmg.numPlanes + i * 2 + side );
		s->shaderNum = cmg.numShaders;

		cplane_t *p = &box_planes[i * 2];
		p->type = i >> 1;
		p->signbits = 0;
		VectorClear( p->normal );
		p->normal[i >> 1] = 1;

		p = &box_planes[i * 2 + 1];
		p->type = 3 + ( i >> 1 );
		p->signbits = 0;
		VectorClear( p->normal );
		p->normal[i >> 1] = -1;

		SetPlaneSignbits( p );
	}
}

clipHandle_t CM_TempBoxModel( const vec3_t mins, const vec3_t maxs )
{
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

	return BOX_MODEL_HANDLE;
}

void CM_ModelBounds( clipMap_t &cm, clipHandle_t model, vec3_t mins, vec3_t maxs )
{
	cmodel_t *cmod = CM_ClipHandleToModel( model );
	VectorCopy( cmod->mins, mins );
	VectorCopy( cmod->maxs, maxs );
}

int CM_LoadSubBSP( const char *name, qboolean clientload )
{
	int checksum;
	int count = cmg.numSubModels;
	for ( int i = 0; i < NumSubBSP; i++ )
	{
		if ( !Q_stricmp( name, SubBSP[i].name ) )
			return count;
		count += SubBSP[i].numSubModels;
	}

	if ( NumSubBSP == MAX_SUB_BSP )
	{
		Com_Error( ERR_DROP, "CM_LoadSubBSP: too many unique sub-levels" );
	}

	Com_DPrintf( "CM_LoadSubBSP(%s, %i)\n", name, clientload );
	CM_LoadMap_Actual( name, clientload, &checksum, SubBSP[NumSubBSP] );
	NumSubBSP++;

	return count;
}

int CM_FindSubBSP( int modelIndex )
{
	int count = cmg.numSubModels;
	if ( modelIndex < count )
		return -1;

	for ( int i = 0; i < NumSubBSP; i++ )
	{
		count += SubBSP[i].numSubModels;
		if ( modelIndex < count )
			return i;
	}
	return -1;
}

void CM_GetWorldBounds( vec3_t mins, vec3_t maxs )
{
	VectorCopy( cmg.cmodels[0].mins, mins );
	VectorCopy( cmg.cmodels[0].maxs, maxs );
}

int CM_ModelContents_Actual( clipHandle_t model, clipMap_t *cm )
{
	if ( !cm )
		cm = &cmg;

	int contents = 0;
	const cmodel_t *cmod = CM_ClipHandleToModel( model, &cm );
	for ( int i = 0; i < cmod->leaf.numLeafBrushes; i++ ) {
		const int brushNum = cm->leafbrushes[cmod->leaf.firstLeafBrush + i];
		contents |= cm->brushes[brushNum].contents;
	}

	if ( cm->dfw ) {
		contents |= CM_DfwModelColMeshContents( *cm, cmod->leaf );
	}

	return contents;
}

int CM_ModelContents( clipHandle_t model, int subBSPIndex )
{
	if ( subBSPIndex < 0 )
		return CM_ModelContents_Actual( model, NULL );

	return CM_ModelContents_Actual( model, &SubBSP[subBSPIndex] );
}

void CM_WritePortalState()
{
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance());

	saved_game.write_chunk<int32_t>(
		INT_ID('P', 'R', 'T', 'S'),
		::cmg.areaPortals,
		::cmg.numAreas * ::cmg.numAreas);
}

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
