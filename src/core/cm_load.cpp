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

// cm_load.cpp -- native .dfw collision world loading & clip-handle registry (WLD-07)

#include "cm_local.h"
#include "cm_dfw.h"
#include "core/saved_game.h"
#include "core/saved_game_helper.h"

#include <algorithm>

static_assert( MAX_MAP_AREA_BYTES * 8 >= MAX_MAP_AREAS,
	"MAX_MAP_AREA_BYTES must hold one bit per area: see MAX_MAP_AREAS in qfiles.h" );

DfwClipWorld	cmg;
DfwClipWorld	SubBSP[MAX_SUB_BSP];
int				NumSubBSP = 0;
int				TotalSubModels = 0;
DfwTempBox		gTempBox = { { 0, 0, 0 }, { 0, 0, 0 } };

int				c_pointcontents;
int				c_traces, c_brush_traces, c_patch_traces;

cvar_t			*cm_noAreas;
cvar_t			*cm_noCurves;
cvar_t			*cm_playerCurveClip;

int				CM_OrOfAllContentsFlagsInMap;

void			*gpvCachedMapDiskImage = NULL;
int				giCachedMapDiskImageSize = 0;
char			gsCachedMapDiskImage[MAX_QPATH];
qboolean		gbUsingCachedMapDataRightNow = qfalse;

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

static int CM_InlineModelsBefore( const DfwClipWorld &cm )
{
	if ( &cm == &cmg )
		return 0;

	int count = (int)cmg.submodels.size();
	for ( int i = 0; i < NumSubBSP && &SubBSP[i] != &cm; i++ )
		count += (int)SubBSP[i].submodels.size();
	return count;
}

static void CM_LoadMap_Actual( const char *name, qboolean clientload, int *checksum, DfwClipWorld &cm )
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
		std::fill( cm.areas.begin(), cm.areas.end(), cArea_t{ 0, 0 } );
		std::fill( cm.areaPortals.begin(), cm.areaPortals.end(), 0 );
	}
	else
	{
		if ( &cm == &cmg )
		{
			assert( !clientload );
			CM_FreeDfwData( cm );
			Z_TagFree( TAG_BSP );
		}

		if ( !CM_TryLoadDfwMap( name, cm, &last_checksum ) )
		{
			Com_Error( ERR_DROP, "Couldn't load %s", name );
			return;
		}

		CM_OrOfAllContentsFlagsInMap |= CM_DfwOrContents( cm );
		{
			const int before = CM_InlineModelsBefore( cm );
			const int numModels = (int)cm.submodels.size();
			if ( before + numModels > BOX_MODEL_HANDLE ) {
				Com_Error( ERR_DROP, "CM_LoadMap: %s brings %d inline models and %d are numbered already; "
					"a map and its sub-levels share %d", name, numModels, before, BOX_MODEL_HANDLE );
			}
			TotalSubModels += numModels;
		}

		if ( &cm == &cmg && gpvCachedMapDiskImage )
		{
			Z_Free( gpvCachedMapDiskImage );
			gpvCachedMapDiskImage = NULL;
			giCachedMapDiskImageSize = 0;
			gsCachedMapDiskImage[0] = '\0';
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

	for ( int i = 0; i < NumSubBSP; i++ )
	{
		CM_FreeDfwData( SubBSP[i] );
	}
	NumSubBSP = 0;
	TotalSubModels = 0;
}

int CM_TotalMapContents()
{
	return CM_OrOfAllContentsFlagsInMap;
}

const DfwSubModel *CM_ClipHandleToSubModel( clipHandle_t handle, DfwClipWorld **outWorld, int *outLocalIndex )
{
	if ( handle < 0 )
	{
		Com_Error( ERR_DROP, "CM_ClipHandleToSubModel: bad handle %i", handle );
	}
	if ( handle < (int)cmg.submodels.size() )
	{
		if ( outWorld ) *outWorld = &cmg;
		if ( outLocalIndex ) *outLocalIndex = handle;
		return &cmg.submodels[(size_t)handle];
	}
	if ( handle == BOX_MODEL_HANDLE )
	{
		if ( outWorld ) *outWorld = &cmg;
		if ( outLocalIndex ) *outLocalIndex = BOX_MODEL_HANDLE;
		return nullptr;
	}

	int count = (int)cmg.submodels.size();
	for ( int i = 0; i < NumSubBSP; i++ )
	{
		const int subCount = (int)SubBSP[i].submodels.size();
		if ( handle < count + subCount )
		{
			const int localIdx = handle - count;
			if ( outWorld ) *outWorld = &SubBSP[i];
			if ( outLocalIndex ) *outLocalIndex = localIdx;
			return &SubBSP[i].submodels[(size_t)localIdx];
		}
		count += subCount;
	}

	if ( handle < MAX_SUBMODELS )
	{
		Com_Error( ERR_DROP, "CM_ClipHandleToSubModel: bad handle %i < %i < %i",
			(int)cmg.submodels.size(), handle, MAX_SUBMODELS );
	}
	Com_Error( ERR_DROP, "CM_ClipHandleToSubModel: bad handle %i", handle + MAX_SUBMODELS );
	return nullptr;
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
	return (int)cmg.submodels.size();
}

char *CM_EntityString( void )
{
	return cmg.entityString.data();
}

char *CM_SubBSPEntityString( int index )
{
	return SubBSP[index].entityString.data();
}

int CM_LeafCluster( int leafnum )
{
	if ( leafnum < 0 || leafnum >= (int)cmg.areaCells.size() ) {
		Com_Error( ERR_DROP, "CM_LeafCluster: bad number" );
	}
	return cmg.areaCells[(size_t)leafnum].cluster;
}

int CM_LeafArea( int leafnum )
{
	if ( leafnum < 0 || leafnum >= (int)cmg.areaCells.size() ) {
		Com_Error( ERR_DROP, "CM_LeafArea: bad number" );
	}
	return cmg.areaCells[(size_t)leafnum].area;
}

clipHandle_t CM_TempBoxModel( const vec3_t mins, const vec3_t maxs )
{
	VectorCopy( mins, gTempBox.mins );
	VectorCopy( maxs, gTempBox.maxs );
	return BOX_MODEL_HANDLE;
}

void CM_ModelBounds( clipHandle_t model, vec3_t mins, vec3_t maxs )
{
	if ( model == BOX_MODEL_HANDLE )
	{
		VectorCopy( gTempBox.mins, mins );
		VectorCopy( gTempBox.maxs, maxs );
		return;
	}
	const DfwSubModel *sub = CM_ClipHandleToSubModel( model );
	VectorCopy( sub->mins, mins );
	VectorCopy( sub->maxs, maxs );
}

int CM_LoadSubBSP( const char *name, qboolean clientload )
{
	int checksum;
	int count = (int)cmg.submodels.size();
	for ( int i = 0; i < NumSubBSP; i++ )
	{
		if ( !Q_stricmp( name, SubBSP[i].name ) )
			return count;
		count += (int)SubBSP[i].submodels.size();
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
	int count = (int)cmg.submodels.size();
	if ( modelIndex < count )
		return -1;

	for ( int i = 0; i < NumSubBSP; i++ )
	{
		count += (int)SubBSP[i].submodels.size();
		if ( modelIndex < count )
			return i;
	}
	return -1;
}

void CM_GetWorldBounds( vec3_t mins, vec3_t maxs )
{
	if ( cmg.submodels.empty() )
	{
		VectorClear( mins );
		VectorClear( maxs );
		return;
	}
	VectorCopy( cmg.submodels[0].mins, mins );
	VectorCopy( cmg.submodels[0].maxs, maxs );
}

int CM_ModelContents( clipHandle_t model, int subBSPIndex )
{
	(void)subBSPIndex;
	if ( model == BOX_MODEL_HANDLE )
		return CONTENTS_BODY;
	DfwClipWorld *world = nullptr;
	const DfwSubModel *sub = CM_ClipHandleToSubModel( model, &world );
	if ( !sub || !world )
		return 0;
	return CM_DfwSubModelContents( *world, *sub );
}

void CM_WritePortalState()
{
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance() );

	saved_game.write_chunk<int32_t>(
		INT_ID( 'P', 'R', 'T', 'S' ),
		cmg.areaPortals.data(),
		cmg.numAreas * cmg.numAreas );
}

void CM_ReadPortalState()
{
	df3::SavedGameHelper saved_game(
		&df3::SavedGame::get_instance() );

	saved_game.read_chunk<int32_t>(
		INT_ID( 'P', 'R', 'T', 'S' ),
		cmg.areaPortals.data(),
		cmg.numAreas * cmg.numAreas );

	CM_FloodAreaConnections( cmg );
}
