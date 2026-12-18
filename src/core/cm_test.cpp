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

// cm_test.cpp -- point/box leaf, point contents, PVS, and area portals on DfwClipWorld (WLD-07)

#include "cm_local.h"
#include "cm_dfw.h"

void CM_CleanLeafCache( void )
{
}

void CM_PointAreaCluster( const vec3_t p, int *outArea, int *outCluster )
{
	CM_DfwPointAreaCluster( cmg, p, outArea, outCluster );
}

qboolean CM_BoxAreaClusters( const vec3_t mins, const vec3_t maxs, cmBoxVis_t *out )
{
	return CM_DfwBoxAreaClusters( cmg, mins, maxs, out );
}

void CM_VisibleBounds( int area, int cluster, cmVisBounds_t *out )
{
#ifndef BSPC
	const qboolean noAreas = ( cm_noAreas && cm_noAreas->integer ) ? qtrue : qfalse;
#else
	const qboolean noAreas = qfalse;
#endif
	CM_DfwVisibleBounds( cmg, area, cluster, noAreas, out );
}

int CM_PointContents( const vec3_t p, clipHandle_t model )
{
	if ( !cmg.loaded )
		return 0;

	if ( model == BOX_MODEL_HANDLE )
		return CM_DfwPointContentsTempBox( gTempBox, p );

	DfwClipWorld *local = &cmg;
	int localIdx = 0;
	if ( model != 0 )
	{
		CM_ClipHandleToSubModel( model, &local, &localIdx );
	}
	return CM_DfwPointContents( *local, p, localIdx );
}

int CM_TransformedPointContents( const vec3_t p, clipHandle_t model, const vec3_t origin, const vec3_t angles )
{
	vec3_t p_l;
	vec3_t temp;
	vec3_t forward, right, up;

	VectorSubtract( p, origin, p_l );

	if ( model != BOX_MODEL_HANDLE && ( angles[0] || angles[1] || angles[2] ) )
	{
		AngleVectors( angles, forward, right, up );

		VectorCopy( p_l, temp );
		p_l[0] = DotProduct( temp, forward );
		p_l[1] = -DotProduct( temp, right );
		p_l[2] = DotProduct( temp, up );
	}

	return CM_PointContents( p_l, model );
}

/*
===============================================================================

PVS

===============================================================================
*/

byte *CM_ClusterPVS( int cluster )
{
	static byte fallbackVis[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
	if ( cmg.visibility.empty() )
		return fallbackVis;
	if ( cluster < 0 || cluster >= cmg.numClusters || !cmg.vised )
		return cmg.visibility.data();
	return cmg.visibility.data() + (size_t)cluster * (size_t)cmg.clusterBytes;
}

/*
===============================================================================

AREAPORTALS

===============================================================================
*/

static void CM_FloodArea_r( int areaNum, int floodnum, DfwClipWorld &cm )
{
	cArea_t *area = &cm.areas[(size_t)areaNum];

	if ( area->floodvalid == cm.floodvalid )
	{
		if ( area->floodnum == floodnum )
			return;
		Com_Error( ERR_DROP, "FloodArea_r: reflooded" );
	}

	area->floodnum = floodnum;
	area->floodvalid = cm.floodvalid;
	const int32_t *con = cm.areaPortals.data() + (size_t)areaNum * (size_t)cm.numAreas;
	for ( int i = 0; i < cm.numAreas; i++ )
	{
		if ( con[i] > 0 )
			CM_FloodArea_r( i, floodnum, cm );
	}
}

void CM_FloodAreaConnections( DfwClipWorld &cm )
{
	if ( cm.numAreas <= 0 || cm.areas.empty() )
		return;

	cm.floodvalid++;
	int floodnum = 0;

	for ( int i = 0; i < cm.numAreas; i++ )
	{
		cArea_t *area = &cm.areas[(size_t)i];
		if ( area->floodvalid == cm.floodvalid )
			continue;
		floodnum++;
		CM_FloodArea_r( i, floodnum, cm );
	}
}

void CM_AdjustAreaPortalState( int area1, int area2, qboolean open )
{
	if ( area1 < 0 || area2 < 0 )
		return;

	if ( area1 >= cmg.numAreas || area2 >= cmg.numAreas )
		Com_Error( ERR_DROP, "CM_ChangeAreaPortalState: bad area number" );

	const size_t n = (size_t)cmg.numAreas;
	if ( open )
	{
		cmg.areaPortals[(size_t)area1 * n + (size_t)area2]++;
		cmg.areaPortals[(size_t)area2 * n + (size_t)area1]++;
	}
	else
	{
		cmg.areaPortals[(size_t)area1 * n + (size_t)area2]--;
		cmg.areaPortals[(size_t)area2 * n + (size_t)area1]--;
		if ( cmg.areaPortals[(size_t)area2 * n + (size_t)area1] < 0 )
			Com_Error( ERR_DROP, "CM_AdjustAreaPortalState: negative reference count" );
	}

	CM_FloodAreaConnections( cmg );
}

qboolean CM_AreasConnected( int area1, int area2 )
{
#ifndef BSPC
	if ( cm_noAreas && cm_noAreas->integer )
		return qtrue;
#endif

	if ( area1 < 0 || area2 < 0 )
		return qfalse;

	if ( area1 >= cmg.numAreas || area2 >= cmg.numAreas )
		Com_Error( ERR_DROP, "area >= cmg.numAreas" );

	return ( cmg.areas[(size_t)area1].floodnum == cmg.areas[(size_t)area2].floodnum ) ? qtrue : qfalse;
}

int CM_WriteAreaBits( byte *buffer, int area )
{
	const int bytes = ( cmg.numAreas + 7 ) >> 3;

#ifndef BSPC
	if ( ( cm_noAreas && cm_noAreas->integer ) || area == -1 || cmg.numAreas <= 0 )
#else
	if ( area == -1 || cmg.numAreas <= 0 )
#endif
	{
		memset( buffer, 255, bytes );
	}
	else
	{
		const int floodnum = cmg.areas[(size_t)area].floodnum;
		for ( int i = 0; i < cmg.numAreas; i++ )
		{
			if ( cmg.areas[(size_t)i].floodnum == floodnum )
				buffer[i >> 3] |= 1 << ( i & 7 );
		}
	}

	return bytes;
}

void CM_SnapPVS( vec3_t origin, byte *buffer )
{
	int clientarea = 0;
	CM_PointAreaCluster( origin, &clientarea, nullptr );

	memset( buffer, 0, MAX_MAP_AREA_BYTES );
	CM_WriteAreaBits( buffer, clientarea );
	for ( int i = 0; i < MAX_MAP_AREA_BYTES / 4; i++ )
		( (int *)buffer )[i] ^= -1;
}
