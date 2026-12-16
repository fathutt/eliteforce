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

// tr_marks.c -- polygon projection on the world polygons

#include "tr_local.h"
#include "tr_dfw.h"

#define MAX_VERTS_ON_POLY		64

#define MARKER_OFFSET			0	// 1

/*
=============
R_ChopPolyBehindPlane

Out must have space for two more vertexes than in
=============
*/
#define	SIDE_FRONT	0
#define	SIDE_BACK	1
#define	SIDE_ON		2
static void R_ChopPolyBehindPlane( int numInPoints, vec3_t inPoints[MAX_VERTS_ON_POLY],
								   int *numOutPoints, vec3_t outPoints[MAX_VERTS_ON_POLY],
							vec3_t normal, float dist, float epsilon) {
	float		dists[MAX_VERTS_ON_POLY+4] = { 0 };
	int			sides[MAX_VERTS_ON_POLY+4] = { 0 };
	int			counts[3];
	float		dot;
	int			i, j;
	float		*p1, *p2, *clip;
	float		d;

	// don't clip if it might overflow
	if ( numInPoints >= MAX_VERTS_ON_POLY - 2 ) {
		*numOutPoints = 0;
		return;
	}

	counts[0] = counts[1] = counts[2] = 0;

	// determine sides for each point
	for ( i = 0 ; i < numInPoints ; i++ ) {
		dot = DotProduct( inPoints[i], normal );
		dot -= dist;
		dists[i] = dot;
		if ( dot > epsilon ) {
			sides[i] = SIDE_FRONT;
		} else if ( dot < -epsilon ) {
			sides[i] = SIDE_BACK;
		} else {
			sides[i] = SIDE_ON;
		}
		counts[sides[i]]++;
	}
	sides[i] = sides[0];
	dists[i] = dists[0];

	*numOutPoints = 0;

	if ( !counts[0] ) {
		return;
	}
	if ( !counts[1] ) {
		*numOutPoints = numInPoints;
		memcpy( outPoints, inPoints, numInPoints * sizeof(vec3_t) );
		return;
	}

	for ( i = 0 ; i < numInPoints ; i++ ) {
		p1 = inPoints[i];
		clip = outPoints[ *numOutPoints ];

		if ( sides[i] == SIDE_ON ) {
			VectorCopy( p1, clip );
			(*numOutPoints)++;
			continue;
		}

		if ( sides[i] == SIDE_FRONT ) {
			VectorCopy( p1, clip );
			(*numOutPoints)++;
			clip = outPoints[ *numOutPoints ];
		}

		if ( sides[i+1] == SIDE_ON || sides[i+1] == sides[i] ) {
			continue;
		}

		// generate a split point
		p2 = inPoints[ (i+1) % numInPoints ];

		d = dists[i] - dists[i+1];
		if ( d == 0 ) {
			dot = 0;
		} else {
			dot = dists[i] / d;
		}

		// clip xyz

		for (j=0 ; j<3 ; j++) {
			clip[j] = p1[j] + dot * ( p2[j] - p1[j] );
		}

		(*numOutPoints)++;
	}
}

/*
=================
R_AddMarkFragments

=================
*/
static void R_AddMarkFragments( int numClipPoints, vec3_t clipPoints[2][MAX_VERTS_ON_POLY],
				   int numPlanes, vec3_t *normals, float *dists,
				   int maxPoints, vec3_t pointBuffer,
				   int maxFragments, markFragment_t *fragmentBuffer,
				   int *returnedPoints, int *returnedFragments,
				   vec3_t mins, vec3_t maxs ) {
	int pingPong, i;
	markFragment_t	*mf;

	// chop the surface by all the bounding planes of the to be projected polygon
	pingPong = 0;

	for ( i = 0 ; i < numPlanes ; i++ ) {

		R_ChopPolyBehindPlane( numClipPoints, clipPoints[pingPong],
						   &numClipPoints, clipPoints[!pingPong],
							normals[i], dists[i], 0.5 );
		pingPong ^= 1;
		if ( numClipPoints == 0 ) {
			break;
		}
	}
	// completely clipped away?
	if ( numClipPoints == 0 ) {
		return;
	}

	// add this fragment to the returned list
	if ( numClipPoints + (*returnedPoints) > maxPoints ) {
		return;	// not enough space for this polygon
	}
	/*
	// all the clip points should be within the bounding box
	for ( i = 0 ; i < numClipPoints ; i++ ) {
		int j;
		for ( j = 0 ; j < 3 ; j++ ) {
			if (clipPoints[pingPong][i][j] < mins[j] - 0.5) break;
			if (clipPoints[pingPong][i][j] > maxs[j] + 0.5) break;
		}
		if (j < 3) break;
	}
	if (i < numClipPoints) return;
	*/

	mf = fragmentBuffer + (*returnedFragments);
	mf->firstPoint = (*returnedPoints);
	mf->numPoints = numClipPoints;
	memcpy( pointBuffer + (*returnedPoints) * 3, clipPoints[pingPong], numClipPoints * sizeof(vec3_t) );

	(*returnedPoints) += numClipPoints;
	(*returnedFragments)++;
}

/*
=================
R_MarkFragments

=================
*/
int R_MarkFragments( int numPoints, const vec3_t *points, const vec3_t projection,
				   int maxPoints, vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer ) {
	int				numClusters, numPlanes;
	int				i;
	dfwCluster_t	*clusters[64];
	vec3_t			mins, maxs;
	int				returnedFragments;
	int				returnedPoints;
	vec3_t			normals[MAX_VERTS_ON_POLY+2];
	float			dists[MAX_VERTS_ON_POLY+2];
	vec3_t			clipPoints[2][MAX_VERTS_ON_POLY];
	vec3_t			projectionDir;
	vec3_t			v1, v2;

	if ( !tr.world || !tr.world->dfw || !r_marksOnTriangleMeshes->integer ) {
		return 0;
	}

	//increment view count for double check prevention
	tr.viewCount++;

	VectorNormalize2( projection, projectionDir );
	ClearBounds( mins, maxs );
	for ( i = 0 ; i < numPoints ; i++ ) {
		vec3_t	temp;

		AddPointToBounds( points[i], mins, maxs );
		VectorAdd( points[i], projection, temp );
		AddPointToBounds( temp, mins, maxs );
		VectorMA( points[i], -20, projectionDir, temp );
		AddPointToBounds( temp, mins, maxs );
	}

	if (numPoints > MAX_VERTS_ON_POLY) numPoints = MAX_VERTS_ON_POLY;
	for ( i = 0 ; i < numPoints ; i++ ) {
		VectorSubtract(points[(i+1)%numPoints], points[i], v1);
		VectorAdd(points[i], projection, v2);
		VectorSubtract(points[i], v2, v2);
		CrossProduct(v1, v2, normals[i]);
		VectorNormalizeFast(normals[i]);
		dists[i] = DotProduct(normals[i], points[i]);
	}
	VectorCopy(projectionDir, normals[numPoints]);
	dists[numPoints] = DotProduct(normals[numPoints], points[0]) - 32;
	VectorCopy(projectionDir, normals[numPoints+1]);
	VectorInverse(normals[numPoints+1]);
	dists[numPoints+1] = DotProduct(normals[numPoints+1], points[0]) - 20;
	numPlanes = numPoints + 2;

	numClusters = 0;
	R_DfwBoxClusters( tr.world, mins, maxs, clusters, 64, &numClusters );

	returnedPoints = 0;
	returnedFragments = 0;

	for ( i = 0 ; i < numClusters ; i++ ) {
		dfwClusterCpuView_t view;
		if ( !R_DfwGetClusterCpuView( *tr.world, clusters[i], &view ) ) {
			continue;
		}
		for ( uint32_t k = 0; k + 2 < view.numIndexes; k += 3 )
		{
			const uint32_t i0 = view.indices[view.firstIndex + k + 0];
			const uint32_t i1 = view.indices[view.firstIndex + k + 1];
			const uint32_t i2 = view.indices[view.firstIndex + k + 2];
			if ( i0 >= view.totalVertices || i1 >= view.totalVertices || i2 >= view.totalVertices )
				continue;

			const float *p0 = view.positions + (size_t)i0 * 3;
			const float *p1 = view.positions + (size_t)i1 * 3;
			const float *p2 = view.positions + (size_t)i2 * 3;

			if ( ( p0[0] < mins[0] && p1[0] < mins[0] && p2[0] < mins[0] ) ||
				 ( p0[0] > maxs[0] && p1[0] > maxs[0] && p2[0] > maxs[0] ) ||
				 ( p0[1] < mins[1] && p1[1] < mins[1] && p2[1] < mins[1] ) ||
				 ( p0[1] > maxs[1] && p1[1] > maxs[1] && p2[1] > maxs[1] ) ||
				 ( p0[2] < mins[2] && p1[2] < mins[2] && p2[2] < mins[2] ) ||
				 ( p0[2] > maxs[2] && p1[2] > maxs[2] && p2[2] > maxs[2] ) )
			{
				continue;
			}

			const float *n0 = view.normals + (size_t)i0 * 3;
			const float *n1 = view.normals + (size_t)i1 * 3;
			const float *n2 = view.normals + (size_t)i2 * 3;

			if ( DotProduct( n0, projectionDir ) > -0.5f &&
				 DotProduct( n1, projectionDir ) > -0.5f &&
				 DotProduct( n2, projectionDir ) > -0.5f )
			{
				continue;
			}

			VectorMA( p0, MARKER_OFFSET, n0, clipPoints[0][0] );
			VectorMA( p1, MARKER_OFFSET, n1, clipPoints[0][1] );
			VectorMA( p2, MARKER_OFFSET, n2, clipPoints[0][2] );

			R_AddMarkFragments( 3, clipPoints,
								numPlanes, normals, dists,
								maxPoints, pointBuffer,
								maxFragments, fragmentBuffer, &returnedPoints, &returnedFragments, mins, maxs );
			if ( returnedFragments == maxFragments )
			{
				return returnedFragments;
			}
		}
	}
	return returnedFragments;
}

