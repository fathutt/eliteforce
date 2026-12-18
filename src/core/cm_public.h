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

#ifndef __CM_PUBLIC_H__
#define __CM_PUBLIC_H__

#include "qfiles.h"

qboolean CM_DeleteCachedMap(qboolean bGuaranteedOkToDelete);
void		CM_LoadMap( const char *name, qboolean clientload, int *checksum, qboolean subBSP);
void		CM_ClearMap( void );
int			CM_TotalMapContents();

clipHandle_t CM_InlineModel( int index );		// 0 = world, 1 + are bmodels
clipHandle_t CM_TempBoxModel( const vec3_t mins, const vec3_t maxs );//, const int contents );

void		CM_ModelBounds( clipHandle_t model, vec3_t mins, vec3_t maxs );
int		CM_ModelContents( clipHandle_t model, int subBSPIndex );


int			CM_NumInlineModels( void );
char		*CM_EntityString (void);
const void	*CM_DfwEntities( void );
char		*CM_SubBSPEntityString (int index);
int			CM_LoadSubBSP(const char *name, qboolean clientload);
int			CM_FindSubBSP(int modelIndex);

// returns an ORed contents mask
int			CM_PointContents( const vec3_t p, clipHandle_t model );
int			CM_TransformedPointContents( const vec3_t p, clipHandle_t model, const vec3_t origin, const vec3_t angles );

void		CM_BoxTrace ( trace_t *results, const vec3_t start, const vec3_t end,
						  const vec3_t mins, const vec3_t maxs,
						  clipHandle_t model, int brushmask);
void		CM_TransformedBoxTrace( trace_t *results, const vec3_t start, const vec3_t end,
						  const vec3_t mins, const vec3_t maxs,
						  clipHandle_t model, int brushmask,
						  const vec3_t origin, const vec3_t angles);

byte		*CM_ClusterPVS (int cluster);
int			CM_NumClusters (void);

#define CM_MAX_ENT_CLUSTERS 16

typedef struct {
	int			areanum;
	int			areanum2;
	int			numClusters;
	int			clusternums[CM_MAX_ENT_CLUSTERS];
	int			lastCluster;
	qboolean	touchedThreeAreas;
} cmBoxVis_t;

typedef struct {
	qboolean	hasPvs;
	qboolean	pvsEmpty;
	vec3_t		pvsMins;
	vec3_t		pvsMaxs;
	qboolean	hasArea;
	qboolean	areaEmpty;
	vec3_t		areaMins;
	vec3_t		areaMaxs;
} cmVisBounds_t;

void		CM_PointAreaCluster( const vec3_t p, int *outArea, int *outCluster );
qboolean	CM_BoxAreaClusters( const vec3_t mins, const vec3_t maxs, cmBoxVis_t *out );
void		CM_VisibleBounds( int area, int cluster, cmVisBounds_t *out );

void		CM_AdjustAreaPortalState( int area1, int area2, qboolean open );
qboolean	CM_AreasConnected( int area1, int area2 );

int			CM_WriteAreaBits( byte *buffer, int area );

//for savegames
void		CM_WritePortalState ();
void		CM_ReadPortalState ();

// cm_marks.c
int	CM_MarkFragments( int numPoints, const vec3_t *points, const vec3_t projection,
				   int maxPoints, vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer );


#endif //__CM_PUBLIC_H__
