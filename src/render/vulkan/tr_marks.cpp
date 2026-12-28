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
#include "tr_decal_pool.h"
#include "tr_dfw.h"

#define MAX_VERTS_ON_POLY		64

#define MARKER_OFFSET			df3::decals::kDecalNormalOffset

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

/*
===============================================================================
MIG-02 / FX-21: Renderer-owned split decal ring pools
  - g_persistentDecals (4096): level-lifetime saber burns, blaster marks, blast scorches
  - g_transientDecals  (512):  short-lived saber cooling glow & footsteps
===============================================================================
*/

namespace
{

struct srfDecal_t
{
	surfaceType_t surfaceType; // SF_DECAL
	uint32_t slotIndex;
	byte rgba[4];
	byte isTransient;
};

df3::decals::DecalPool g_persistentDecals(
	df3::decals::kMaxRenderDecals,
	df3::decals::kMaxDecalVerts,
	df3::decals::kMaxDecalIndices );
df3::decals::DecalPool g_transientDecals(
	df3::decals::kMaxTransientDecals,
	df3::decals::kMaxTransientVerts,
	df3::decals::kMaxTransientIndices );
srfDecal_t g_persistentDecalSurfs[df3::decals::kMaxRenderDecals];
srfDecal_t g_transientDecalSurfs[df3::decals::kMaxTransientDecals];

int FindDecalFogIndex( const vec3_t bounds[2] )
{
	if ( !tr.world || !tr.world->fogs || tr.world->numfogs <= 1 ) {
		return 0;
	}
	for ( int f = 1; f < tr.world->numfogs; ++f ) {
		const fog_t *fog = &tr.world->fogs[f];
		if ( bounds[1][0] >= fog->bounds[0][0] && bounds[0][0] <= fog->bounds[1][0] &&
			 bounds[1][1] >= fog->bounds[0][1] && bounds[0][1] <= fog->bounds[1][1] &&
			 bounds[1][2] >= fog->bounds[0][2] && bounds[0][2] <= fog->bounds[1][2] ) {
			return f;
		}
	}
	return 0;
}

} // namespace

void RE_ClearDecals( void )
{
	g_persistentDecals.Clear();
	g_transientDecals.Clear();
}

void RE_AddDecal( const refDecal_t *d )
{
	if ( !tr.registered || !tr.world || !d || !d->hShader || d->radius <= 0.0f ) {
		return;
	}

	vec3_t axis[3];
	vec3_t originalPoints[4];
	vec3_t projection;
	vec3_t uvOrigin;
	float uScale, vScale;

	if ( VectorNormalize2( d->dir, axis[0] ) == 0.0f ) {
		return;
	}

	if ( d->useSegment ) {
		VectorSubtract( d->endPoint, d->origin, axis[1] );
		if ( VectorNormalize( axis[1] ) == 0.0f ) {
			return;
		}
		CrossProduct( axis[1], axis[0], axis[2] );
		for ( int i = 0; i < 3; ++i ) {
			originalPoints[0][i] = d->origin[i]   - d->radius * axis[1][i] - d->radius * axis[2][i];
			originalPoints[1][i] = d->endPoint[i] + d->radius * axis[1][i] - d->radius * axis[2][i];
			originalPoints[2][i] = d->endPoint[i] + d->radius * axis[1][i] + d->radius * axis[2][i];
			originalPoints[3][i] = d->origin[i]   - d->radius * axis[1][i] + d->radius * axis[2][i];
		}
		VectorScale( axis[0], -1.0f, projection );
		VectorAdd( d->origin, d->endPoint, uvOrigin );
		VectorScale( uvOrigin, 0.5f, uvOrigin );
		uScale = ( d->uvScale[0] != 0.0f ) ? d->uvScale[0] : ( 0.5f / d->radius );
		vScale = ( d->uvScale[1] != 0.0f ) ? d->uvScale[1] : ( 0.5f / d->radius );
	} else {
		PerpendicularVector( axis[1], axis[0] );
		RotatePointAroundVector( axis[2], axis[0], axis[1], d->orientation );
		CrossProduct( axis[0], axis[2], axis[1] );
		for ( int i = 0; i < 3; ++i ) {
			originalPoints[0][i] = d->origin[i] - d->radius * axis[1][i] - d->radius * axis[2][i];
			originalPoints[1][i] = d->origin[i] + d->radius * axis[1][i] - d->radius * axis[2][i];
			originalPoints[2][i] = d->origin[i] + d->radius * axis[1][i] + d->radius * axis[2][i];
			originalPoints[3][i] = d->origin[i] - d->radius * axis[1][i] + d->radius * axis[2][i];
		}
		VectorScale( axis[0], -20.0f, projection );
		VectorCopy( d->origin, uvOrigin );
		uScale = 0.5f / d->radius;
		vScale = 0.5f / d->radius;
	}

	constexpr int kMaxFrags = 128;
	constexpr int kMaxPts = 384;
	markFragment_t frags[kMaxFrags];
	vec3_t pts[kMaxPts];

	const int numFrags = R_MarkFragments( 4, (const vec3_t *)originalPoints, projection,
		kMaxPts, pts[0], kMaxFrags, frags );
	if ( numFrags <= 0 ) {
		return;
	}

	df3::decals::DecalVert verts[kMaxPts];
	uint32_t indices[kMaxPts * 3];
	uint32_t vertCount = 0;
	uint32_t idxCount = 0;

	vec3_t bounds[2];
	ClearBounds( bounds[0], bounds[1] );

	for ( int f = 0; f < numFrags; ++f ) {
		const markFragment_t &mf = frags[f];
		if ( mf.numPoints < 3 ) {
			continue;
		}
		const uint32_t baseVert = vertCount;
		if ( baseVert + (uint32_t)mf.numPoints > (uint32_t)kMaxPts ) {
			break;
		}
		for ( int j = 0; j < mf.numPoints; ++j ) {
			const float *p = pts[mf.firstPoint + j];
			df3::decals::DecalVert &dv = verts[vertCount++];
			dv.xyz[0] = p[0];
			dv.xyz[1] = p[1];
			dv.xyz[2] = p[2];
			AddPointToBounds( p, bounds[0], bounds[1] );

			vec3_t delta;
			VectorSubtract( p, uvOrigin, delta );
			dv.st[0] = 0.5f + DotProduct( delta, axis[1] ) * uScale;
			dv.st[1] = 0.5f + DotProduct( delta, axis[2] ) * vScale;
		}
		for ( int j = 0; j < mf.numPoints - 2; ++j ) {
			if ( idxCount + 3u > (uint32_t)( kMaxPts * 3 ) ) {
				break;
			}
			indices[idxCount++] = baseVert;
			indices[idxCount++] = baseVert + (uint32_t)j + 1u;
			indices[idxCount++] = baseVert + (uint32_t)j + 2u;
		}
	}

	if ( vertCount < 3u || idxCount < 3u ) {
		return;
	}

	const bool isPersistent = ( d->durationMs < 0 );
	df3::decals::DecalMeta meta;
	meta.shaderHandle = d->hShader;
	meta.fogIndex = FindDecalFogIndex( bounds );
	meta.spawnTimeMs = ( d->spawnTimeMs > 0 ? d->spawnTimeMs : tr.refdef.time ) - d->ageOffsetMs;
	meta.durationMs = isPersistent ? df3::decals::kPersistentDecalDuration
		: ( ( d->durationMs > 0 ) ? d->durationMs : 10000 );
	meta.fadeMs = isPersistent ? 0 : ( ( d->fadeMs >= 0 ) ? d->fadeMs : 1000 );
	meta.alphaFade = ( d->alphaFade != qfalse );
	for ( int c = 0; c < 4; ++c ) {
		const float clamped = std::clamp( d->rgba[c], 0.0f, 1.0f );
		meta.baseColor[c] = static_cast<uint8_t>( clamped * 255.0f );
	}
	VectorCopy( bounds[0], meta.bounds[0] );
	VectorCopy( bounds[1], meta.bounds[1] );

	if ( isPersistent ) {
		g_persistentDecals.Allocate( meta, verts, vertCount, indices, idxCount );
	} else {
		g_transientDecals.Allocate( meta, verts, vertCount, indices, idxCount );
	}
}

static void R_SubmitDecalPool(
	df3::decals::DecalPool &pool,
	srfDecal_t *surfs,
	bool isTransient,
	const trRefdef_t *refdef )
{
	pool.Expire( refdef->time );
	const uint32_t activeCount = pool.ActiveCount();
	if ( activeCount == 0u ) {
		return;
	}

	const uint32_t cap = pool.Capacity();
	const uint32_t tail = pool.Tail();
	for ( uint32_t i = 0; i < activeCount; ++i ) {
		const uint32_t slotIdx = ( tail + i ) % cap;
		const df3::decals::DecalSlot &slot = pool.Slot( slotIdx );
		byte rgba[4];
		if ( !df3::decals::DecalPool::ComputeModulate( slot, refdef->time, rgba ) ) {
			continue;
		}
		if ( R_CullLocalBox( slot.meta.bounds ) == CULL_OUT ) {
			continue;
		}
		shader_t *sh = R_GetShaderByHandle( slot.meta.shaderHandle );
		if ( !sh ) {
			continue;
		}

		srfDecal_t &surf = surfs[slotIdx];
		surf.surfaceType = SF_DECAL;
		surf.slotIndex = slotIdx;
		surf.isTransient = isTransient ? 1 : 0;
		Com_Memcpy( surf.rgba, rgba, 4 );

		R_AddDrawSurf( (surfaceType_t *)&surf, REFENTITYNUM_WORLD, sh, slot.meta.fogIndex, 0 );
	}
}

void R_AddDecalSurfaces( const trRefdef_t *refdef )
{
	if ( !refdef || ( refdef->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) ) ) {
		return;
	}

	// Submit persistent burns/scars first so transient cooling glow renders on top.
	R_SubmitDecalPool( g_persistentDecals, g_persistentDecalSurfs, false, refdef );
	R_SubmitDecalPool( g_transientDecals, g_transientDecalSurfs, true, refdef );
}

void RB_SurfaceDecal( const void *surfPtr )
{
	const srfDecal_t *srf = (const srfDecal_t *)surfPtr;
	if ( !srf ) {
		return;
	}
	const df3::decals::DecalPool &pool = srf->isTransient ? g_transientDecals : g_persistentDecals;
	if ( srf->slotIndex >= pool.Capacity() ) {
		return;
	}
	const df3::decals::DecalSlot &slot = pool.Slot( srf->slotIndex );
	if ( !slot.active || slot.expired || slot.numVerts < 3u || slot.numIndices < 3u ) {
		return;
	}

#ifdef USE_VBO
	VBO_Flush();
#endif

	if ( slot.numVerts >= SHADER_MAX_VERTEXES || slot.numIndices >= SHADER_MAX_INDEXES ) {
		return;
	}

	RB_CHECKOVERFLOW( (int)slot.numVerts, (int)slot.numIndices );

#ifdef USE_VBO
	tess.surfType = SF_DECAL;
#endif

	const df3::decals::DecalVert *srcVerts = pool.Verts() + slot.firstVert;
	const uint32_t *srcIdx = pool.Indices() + slot.firstIndex;

	const uint32_t baseVert = (uint32_t)tess.numVertexes;
	byteAlias_t colorAlias;
	Com_Memcpy( colorAlias.b, srf->rgba, 4 );

	for ( uint32_t i = 0; i < slot.numVerts; ++i ) {
		const uint32_t dst = baseVert + i;
		VectorCopy( srcVerts[i].xyz, tess.xyz[dst] );
		tess.texCoords[0][dst][0] = srcVerts[i].st[0];
		tess.texCoords[0][dst][1] = srcVerts[i].st[1];
		byteAlias_t *baDest = (byteAlias_t *)&tess.vertexColors[dst];
		baDest->i = colorAlias.i;
	}

	uint32_t dstIdx = (uint32_t)tess.numIndexes;
	for ( uint32_t i = 0; i < slot.numIndices; ++i ) {
		tess.indexes[dstIdx++] = (glIndex_t)( baseVert + srcIdx[i] );
	}

	tess.numVertexes = (int)( baseVert + slot.numVerts );
	tess.numIndexes = (int)dstIdx;
}

