/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "cm_dfw.h"
#include "asset/dfw.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace
{

constexpr float kClipEps = static_cast<float>( SURFACE_CLIP_EPSILON );

inline uint8_t PlaneSignbits( const float n[3] )
{
	uint8_t bits = 0;
	if ( n[0] < 0.0f ) bits |= 1u;
	if ( n[1] < 0.0f ) bits |= 2u;
	if ( n[2] < 0.0f ) bits |= 4u;
	return bits;
}

inline uint8_t PlaneType( const float n[3] )
{
	// Match BoxOnPlaneSide: axial fast-path assumes positive unit normals only.
	if ( n[0] == 1.0f ) return PLANE_X;
	if ( n[1] == 1.0f ) return PLANE_Y;
	if ( n[2] == 1.0f ) return PLANE_Z;
	return PLANE_NON_AXIAL;
}

inline bool PointInBox( const float p[3], const float mins[3], const float maxs[3] )
{
	return p[0] >= mins[0] && p[0] <= maxs[0] &&
		   p[1] >= mins[1] && p[1] <= maxs[1] &&
		   p[2] >= mins[2] && p[2] <= maxs[2];
}

inline bool BoxesOverlap( const float aMin[3], const float aMax[3], const float bMin[3], const float bMax[3] )
{
	return aMin[0] <= bMax[0] && aMax[0] >= bMin[0] &&
		   aMin[1] <= bMax[1] && aMax[1] >= bMin[1] &&
		   aMin[2] <= bMax[2] && aMax[2] >= bMin[2];
}

struct SweptRay
{
	float start[3];
	float dir[3];
	float invDir[3];
	float pad[3];
	bool axisZero[3];
};

inline SweptRay MakeSweptRay( const traceWork_t *tw, float extraPad )
{
	SweptRay r{};
	for ( int a = 0; a < 3; ++a )
	{
		r.start[a] = tw->start[a];
		r.dir[a] = tw->end[a] - tw->start[a];
		r.pad[a] = tw->size[1][a] + extraPad;
		if ( std::fabs( r.dir[a] ) < 1e-8f )
		{
			r.axisZero[a] = true;
			r.invDir[a] = 0.0f;
		}
		else
		{
			r.axisZero[a] = false;
			r.invDir[a] = 1.0f / r.dir[a];
		}
	}
	return r;
}

// Minkowski-padded ray-AABB slab test against [0, tMax].
// Returns true and writes entry parameter tEnter in [0, tMax] on hit.
inline bool RayHitsBox( const SweptRay &r,
						const float bMin[3],
						const float bMax[3],
						float tMax,
						float &outTEnter )
{
	float t0 = 0.0f;
	float t1 = tMax;
	for ( int a = 0; a < 3; ++a )
	{
		const float mn = bMin[a] - r.pad[a];
		const float mx = bMax[a] + r.pad[a];
		if ( r.axisZero[a] )
		{
			if ( r.start[a] < mn || r.start[a] > mx )
				return false;
		}
		else
		{
			float ta = ( mn - r.start[a] ) * r.invDir[a];
			float tb = ( mx - r.start[a] ) * r.invDir[a];
			if ( ta > tb )
				std::swap( ta, tb );
			if ( ta > t0 ) t0 = ta;
			if ( tb < t1 ) t1 = tb;
			if ( t0 > t1 )
				return false;
		}
	}
	outTEnter = t0;
	return true;
}

// ============================================================================
// Native convex hull (half-space intersection) queries
// ============================================================================

inline bool PointInConvexHull( const DfwClipWorld &cm, const DfwConvexHull &hull, const float p[3] )
{
	if ( !PointInBox( p, hull.mins, hull.maxs ) )
		return false;
	const DfwHullPlane *planes = cm.hullPlanes.data() + hull.firstPlane;
	for ( uint32_t i = 0; i < hull.planeCount; ++i )
	{
		const DfwHullPlane &pl = planes[i];
		const float d = p[0] * pl.normal[0] + p[1] * pl.normal[1] + p[2] * pl.normal[2] - pl.dist;
		if ( d > 0.0f )
			return false;
	}
	return true;
}

inline void TestBoxInConvexHull( const DfwClipWorld &cm, traceWork_t *tw, const DfwConvexHull &hull )
{
	if ( hull.planeCount == 0 )
		return;
	if ( !BoxesOverlap( tw->bounds[0], tw->bounds[1], hull.mins, hull.maxs ) )
		return;

	const DfwHullPlane *planes = cm.hullPlanes.data() + hull.firstPlane;
	for ( uint32_t i = 0; i < hull.planeCount; ++i )
	{
		const DfwHullPlane &pl = planes[i];
		const float *off = tw->offsets[pl.signbits];
		const float dist = pl.dist - ( off[0] * pl.normal[0] + off[1] * pl.normal[1] + off[2] * pl.normal[2] );
		const float d = tw->start[0] * pl.normal[0] + tw->start[1] * pl.normal[1] + tw->start[2] * pl.normal[2] - dist;
		if ( d > 0.0f )
			return;
	}

	tw->trace.startsolid = tw->trace.allsolid = qtrue;
	tw->trace.fraction = 0.0f;
	tw->trace.contents = hull.contents;
}

inline void TraceThroughConvexHull( const DfwClipWorld &cm, traceWork_t *tw, const DfwConvexHull &hull )
{
	if ( hull.planeCount == 0 )
		return;

	c_brush_traces++;

	float enterFrac = -1.0f;
	float leaveFrac = 1.0f;
	const DfwHullPlane *clipPlane = nullptr;
	bool getout = false;
	bool startout = false;

	const DfwHullPlane *planes = cm.hullPlanes.data() + hull.firstPlane;
	for ( uint32_t i = 0; i < hull.planeCount; ++i )
	{
		const DfwHullPlane &pl = planes[i];
		const float *off = tw->offsets[pl.signbits];
		const float dist = pl.dist - ( off[0] * pl.normal[0] + off[1] * pl.normal[1] + off[2] * pl.normal[2] );
		const float d1 = tw->start[0] * pl.normal[0] + tw->start[1] * pl.normal[1] + tw->start[2] * pl.normal[2] - dist;
		const float d2 = tw->end[0] * pl.normal[0] + tw->end[1] * pl.normal[1] + tw->end[2] * pl.normal[2] - dist;

		if ( d2 > 0.0f )
			getout = true;
		if ( d1 > 0.0f )
			startout = true;

		if ( d1 > 0.0f && ( d2 >= kClipEps || d2 >= d1 ) )
			return;
		if ( d1 <= 0.0f && d2 <= 0.0f )
			continue;

		if ( d1 > d2 )
		{
			float f = ( d1 - kClipEps ) / ( d1 - d2 );
			if ( f < 0.0f )
				f = 0.0f;
			if ( f > enterFrac )
			{
				enterFrac = f;
				clipPlane = &pl;
			}
		}
		else
		{
			const float f = ( d1 + kClipEps ) / ( d1 - d2 );
			if ( f < leaveFrac )
				leaveFrac = f;
		}
	}

	if ( !startout )
	{
		tw->trace.startsolid = qtrue;
		if ( !getout )
		{
			tw->trace.allsolid = qtrue;
			tw->trace.fraction = 0.0f;
			tw->trace.contents = hull.contents;
		}
		else
		{
			tw->trace.contents |= hull.contents;
		}
		return;
	}

	if ( enterFrac < leaveFrac && enterFrac > -1.0f && enterFrac < tw->trace.fraction )
	{
		if ( enterFrac < 0.0f )
			enterFrac = 0.0f;
		tw->trace.fraction = enterFrac;
		if ( clipPlane )
		{
			VectorCopy( clipPlane->normal, tw->trace.plane.normal );
			tw->trace.plane.dist = clipPlane->dist;
			tw->trace.plane.type = clipPlane->type;
			tw->trace.plane.signbits = clipPlane->signbits;
			tw->trace.surfaceFlags = (int)clipPlane->surfaceFlags;
		}
		tw->trace.contents = hull.contents;
	}
}

// ============================================================================
// Native triangle mesh queries (NO 11-plane prisms, NO 0.5u fake slab!)
// - Point rays: direct two-sided Moller-Trumbore with SURFACE_CLIP_EPSILON pullback
// - Swept / stationary AABBs: exact 13-axis SAT Minkowski half-space clipping
// ============================================================================

inline void TraceRayThroughTriangle( traceWork_t *tw,
									 const float v0[3],
									 const float v1[3],
									 const float v2[3],
									 uint32_t contentFlags,
									 uint32_t surfaceFlags )
{
	c_patch_traces++;

	const float e1[3] = { v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2] };
	const float e2[3] = { v2[0] - v0[0], v2[1] - v0[1], v2[2] - v0[2] };

	// Q3 CW winding: cross(e2, e1) points outward.
	const float nRaw[3] = {
		e2[1] * e1[2] - e2[2] * e1[1],
		e2[2] * e1[0] - e2[0] * e1[2],
		e2[0] * e1[1] - e2[1] * e1[0]
	};
	const float nLenSq = nRaw[0] * nRaw[0] + nRaw[1] * nRaw[1] + nRaw[2] * nRaw[2];
	if ( nLenSq < 1e-12f )
		return;

	const float invLen = 1.0f / std::sqrt( nLenSq );
	float n[3] = { nRaw[0] * invLen, nRaw[1] * invLen, nRaw[2] * invLen };

	const float dir[3] = {
		tw->end[0] - tw->start[0],
		tw->end[1] - tw->start[1],
		tw->end[2] - tw->start[2]
	};
	float denom = dir[0] * n[0] + dir[1] * n[1] + dir[2] * n[2];
	if ( std::fabs( denom ) < 1e-7f )
		return;

	// Two-sided thin sheet: orient normal against incoming ray.
	if ( denom > 0.0f )
	{
		n[0] = -n[0];
		n[1] = -n[1];
		n[2] = -n[2];
		denom = -denom;
	}

	const float dFront = n[0] * v0[0] + n[1] * v0[1] + n[2] * v0[2];
	const float d1 = tw->start[0] * n[0] + tw->start[1] * n[1] + tw->start[2] * n[2] - dFront;
	const float d2 = d1 + denom; // == dot(end, n) - dFront, strictly < d1

	if ( d1 <= 0.0f || d2 >= kClipEps )
		return;

	const float tPlane = d1 / ( d1 - d2 );
	const float hitP[3] = {
		tw->start[0] + tPlane * dir[0],
		tw->start[1] + tPlane * dir[1],
		tw->start[2] + tPlane * dir[2]
	};

	// Watertight barycentric test in the triangle plane.
	const float vp[3] = { hitP[0] - v0[0], hitP[1] - v0[1], hitP[2] - v0[2] };
	const float c0[3] = {
		e2[1] * vp[2] - e2[2] * vp[1],
		e2[2] * vp[0] - e2[0] * vp[2],
		e2[0] * vp[1] - e2[1] * vp[0]
	};
	const float c1[3] = {
		vp[1] * e1[2] - vp[2] * e1[1],
		vp[2] * e1[0] - vp[0] * e1[2],
		vp[0] * e1[1] - vp[1] * e1[0]
	};
	const float invLenSq = 1.0f / nLenSq;
	const float u = ( c0[0] * nRaw[0] + c0[1] * nRaw[1] + c0[2] * nRaw[2] ) * invLenSq;
	const float v = ( c1[0] * nRaw[0] + c1[1] * nRaw[1] + c1[2] * nRaw[2] ) * invLenSq;
	constexpr float kBaryEps = 1e-5f;
	if ( u < -kBaryEps || v < -kBaryEps || ( u + v ) > 1.0f + kBaryEps )
		return;

	float enterFrac = ( d1 - kClipEps ) / ( d1 - d2 );
	if ( enterFrac < 0.0f )
		enterFrac = 0.0f;

	if ( enterFrac < tw->trace.fraction )
	{
		tw->trace.fraction = enterFrac;
		VectorCopy( n, tw->trace.plane.normal );
		tw->trace.plane.dist = dFront;
		tw->trace.plane.type = PlaneType( n );
		tw->trace.plane.signbits = PlaneSignbits( n );
		tw->trace.surfaceFlags = (int)surfaceFlags;
		tw->trace.contents = (int)contentFlags;
	}
}

// Exact 13-axis SAT swept-AABB vs triangle (zero-thickness exact Minkowski polyhedron).
inline void TraceBoxThroughTriangleSAT( traceWork_t *tw,
										const float v0[3],
										const float v1[3],
										const float v2[3],
										uint32_t contentFlags,
										uint32_t surfaceFlags )
{
	c_patch_traces++;

	const float ext[3] = { tw->size[1][0], tw->size[1][1], tw->size[1][2] };
	const float *s = tw->start;
	const float *e = tw->end;

	float enterFrac = -1.0f;
	float leaveFrac = 1.0f;
	float hitNormal[3] = { 0.0f, 0.0f, 1.0f };
	float hitDist = 0.0f;
	bool hasHit = false;
	bool startout = false;
	bool getout = false;

	auto testHalfSpace = [&]( float nx, float ny, float nz, float planeDist, float d1, float d2 ) -> bool {
		if ( d2 > 0.0f )
			getout = true;
		if ( d1 > 0.0f )
			startout = true;

		if ( d1 > 0.0f && ( d2 >= kClipEps || d2 >= d1 ) )
			return false; // Separated along this half-space.
		if ( d1 <= 0.0f && d2 <= 0.0f )
			return true;

		if ( d1 > d2 )
		{
			float f = ( d1 - kClipEps ) / ( d1 - d2 );
			if ( f < 0.0f )
				f = 0.0f;
			if ( f > enterFrac )
			{
				enterFrac = f;
				hitNormal[0] = nx;
				hitNormal[1] = ny;
				hitNormal[2] = nz;
				hitDist = planeDist;
				hasHit = true;
			}
		}
		else
		{
			const float f = ( d1 + kClipEps ) / ( d1 - d2 );
			if ( f < leaveFrac )
				leaveFrac = f;
		}
		return true;
	};

	auto testUnitAxis = [&]( float ax, float ay, float az ) -> bool {
		const float p0 = v0[0] * ax + v0[1] * ay + v0[2] * az;
		const float p1 = v1[0] * ax + v1[1] * ay + v1[2] * az;
		const float p2 = v2[0] * ax + v2[1] * ay + v2[2] * az;
		const float tMin = std::min( p0, std::min( p1, p2 ) );
		const float tMax = std::max( p0, std::max( p1, p2 ) );
		const float r = std::fabs( ax ) * ext[0] + std::fabs( ay ) * ext[1] + std::fabs( az ) * ext[2];

		const float sProj = s[0] * ax + s[1] * ay + s[2] * az;
		const float eProj = e[0] * ax + e[1] * ay + e[2] * az;

		// +axis face: minkowski dist = tMax + r, world plane dist = tMax
		if ( !testHalfSpace( ax, ay, az, tMax, sProj - ( tMax + r ), eProj - ( tMax + r ) ) )
			return false;
		// -axis face: minkowski dist = -(tMin - r), world plane dist = -tMin
		if ( !testHalfSpace( -ax, -ay, -az, -tMin, ( tMin - r ) - sProj, ( tMin - r ) - eProj ) )
			return false;
		return true;
	};

	// 1-3. World axes (fast AABB rejection before any sqrt/cross).
	for ( int a = 0; a < 3; ++a )
	{
		const float tMin = std::min( v0[a], std::min( v1[a], v2[a] ) );
		const float tMax = std::max( v0[a], std::max( v1[a], v2[a] ) );
		const float r = ext[a];
		const float nx = ( a == 0 ) ? 1.0f : 0.0f;
		const float ny = ( a == 1 ) ? 1.0f : 0.0f;
		const float nz = ( a == 2 ) ? 1.0f : 0.0f;
		if ( !testHalfSpace( nx, ny, nz, tMax, s[a] - ( tMax + r ), e[a] - ( tMax + r ) ) )
			return;
		if ( !testHalfSpace( -nx, -ny, -nz, -tMin, ( tMin - r ) - s[a], ( tMin - r ) - e[a] ) )
			return;
	}

	// 4. Triangle plane normal (Q3 CW outward normal).
	const float e0[3] = { v1[0] - v0[0], v1[1] - v0[1], v1[2] - v0[2] };
	const float e2[3] = { v0[0] - v2[0], v0[1] - v2[1], v0[2] - v2[2] };
	const float nRaw[3] = {
		( v2[1] - v0[1] ) * e0[2] - ( v2[2] - v0[2] ) * e0[1],
		( v2[2] - v0[2] ) * e0[0] - ( v2[0] - v0[0] ) * e0[2],
		( v2[0] - v0[0] ) * e0[1] - ( v2[1] - v0[1] ) * e0[0]
	};
	const float nLenSq = nRaw[0] * nRaw[0] + nRaw[1] * nRaw[1] + nRaw[2] * nRaw[2];
	if ( nLenSq < 1e-12f )
		return;
	{
		const float invN = 1.0f / std::sqrt( nLenSq );
		const float nx = nRaw[0] * invN;
		const float ny = nRaw[1] * invN;
		const float nz = nRaw[2] * invN;
		const float dTri = v0[0] * nx + v0[1] * ny + v0[2] * nz;
		const float r = std::fabs( nx ) * ext[0] + std::fabs( ny ) * ext[1] + std::fabs( nz ) * ext[2];
		const float sProj = s[0] * nx + s[1] * ny + s[2] * nz;
		const float eProj = e[0] * nx + e[1] * ny + e[2] * nz;
		if ( !testHalfSpace( nx, ny, nz, dTri, sProj - ( dTri + r ), eProj - ( dTri + r ) ) )
			return;
		if ( !testHalfSpace( -nx, -ny, -nz, -dTri, ( dTri - r ) - sProj, ( dTri - r ) - eProj ) )
			return;
	}

	// 5-13. Nine cross-product axes: edge_k x worldAxis_j.
	const float e1[3] = { v2[0] - v1[0], v2[1] - v1[1], v2[2] - v1[2] };
	const float *edges[3] = { e0, e1, e2 };
	for ( int k = 0; k < 3; ++k )
	{
		const float ex = edges[k][0];
		const float ey = edges[k][1];
		const float ez = edges[k][2];

		// edge x (1, 0, 0) = (0, ez, -ey)
		{
			const float lsq = ez * ez + ey * ey;
			if ( lsq > 1e-10f )
			{
				const float inv = 1.0f / std::sqrt( lsq );
				if ( !testUnitAxis( 0.0f, ez * inv, -ey * inv ) )
					return;
			}
		}
		// edge x (0, 1, 0) = (-ez, 0, ex)
		{
			const float lsq = ez * ez + ex * ex;
			if ( lsq > 1e-10f )
			{
				const float inv = 1.0f / std::sqrt( lsq );
				if ( !testUnitAxis( -ez * inv, 0.0f, ex * inv ) )
					return;
			}
		}
		// edge x (0, 0, 1) = (ey, -ex, 0)
		{
			const float lsq = ey * ey + ex * ex;
			if ( lsq > 1e-10f )
			{
				const float inv = 1.0f / std::sqrt( lsq );
				if ( !testUnitAxis( ey * inv, -ex * inv, 0.0f ) )
					return;
			}
		}
	}

	if ( !startout )
	{
		tw->trace.startsolid = qtrue;
		if ( !getout )
		{
			tw->trace.allsolid = qtrue;
			tw->trace.fraction = 0.0f;
			tw->trace.contents = (int)contentFlags;
		}
		else
		{
			tw->trace.contents |= (int)contentFlags;
		}
		return;
	}

	if ( enterFrac < leaveFrac && enterFrac > -1.0f && enterFrac < tw->trace.fraction )
	{
		if ( enterFrac < 0.0f )
			enterFrac = 0.0f;
		tw->trace.fraction = enterFrac;
		if ( hasHit )
		{
			VectorCopy( hitNormal, tw->trace.plane.normal );
			tw->trace.plane.dist = hitDist;
			tw->trace.plane.type = PlaneType( hitNormal );
			tw->trace.plane.signbits = PlaneSignbits( hitNormal );
		}
		tw->trace.surfaceFlags = (int)surfaceFlags;
		tw->trace.contents = (int)contentFlags;
	}
}

// Exact 13-axis SAT stationary AABB vs triangle overlap test.
inline void TestBoxInTriangleSAT( traceWork_t *tw,
								  const float v0[3],
								  const float v1[3],
								  const float v2[3],
								  uint32_t contentFlags )
{
	const float ext[3] = { tw->size[1][0], tw->size[1][1], tw->size[1][2] };
	const float *c = tw->start;

	// Translate triangle into box-centered coordinates.
	const float a0[3] = { v0[0] - c[0], v0[1] - c[1], v0[2] - c[2] };
	const float a1[3] = { v1[0] - c[0], v1[1] - c[1], v1[2] - c[2] };
	const float a2[3] = { v2[0] - c[0], v2[1] - c[1], v2[2] - c[2] };

	// 1-3. World axes.
	for ( int axis = 0; axis < 3; ++axis )
	{
		const float mn = std::min( a0[axis], std::min( a1[axis], a2[axis] ) );
		const float mx = std::max( a0[axis], std::max( a1[axis], a2[axis] ) );
		if ( mn > ext[axis] || mx < -ext[axis] )
			return;
	}

	const float e0[3] = { a1[0] - a0[0], a1[1] - a0[1], a1[2] - a0[2] };
	const float e1[3] = { a2[0] - a1[0], a2[1] - a1[1], a2[2] - a1[2] };
	const float e2[3] = { a0[0] - a2[0], a0[1] - a2[1], a0[2] - a2[2] };

	// 4. Triangle plane normal.
	const float n[3] = {
		( a2[1] - a0[1] ) * e0[2] - ( a2[2] - a0[2] ) * e0[1],
		( a2[2] - a0[2] ) * e0[0] - ( a2[0] - a0[0] ) * e0[2],
		( a2[0] - a0[0] ) * e0[1] - ( a2[1] - a0[1] ) * e0[0]
	};
	if ( n[0] * n[0] + n[1] * n[1] + n[2] * n[2] < 1e-12f )
		return;
	{
		const float d = a0[0] * n[0] + a0[1] * n[1] + a0[2] * n[2];
		const float r = std::fabs( n[0] ) * ext[0] + std::fabs( n[1] ) * ext[1] + std::fabs( n[2] ) * ext[2];
		if ( std::fabs( d ) > r )
			return;
	}

	// 5-13. Nine cross-product axes (unnormalized works identically for zero-centered overlap).
	auto axisSeparated = [&]( float ax, float ay, float az ) -> bool {
		const float p0 = a0[0] * ax + a0[1] * ay + a0[2] * az;
		const float p1 = a1[0] * ax + a1[1] * ay + a1[2] * az;
		const float p2 = a2[0] * ax + a2[1] * ay + a2[2] * az;
		const float mn = std::min( p0, std::min( p1, p2 ) );
		const float mx = std::max( p0, std::max( p1, p2 ) );
		const float r = std::fabs( ax ) * ext[0] + std::fabs( ay ) * ext[1] + std::fabs( az ) * ext[2];
		return ( mn > r || mx < -r );
	};

	const float *edges[3] = { e0, e1, e2 };
	for ( int k = 0; k < 3; ++k )
	{
		const float ex = edges[k][0];
		const float ey = edges[k][1];
		const float ez = edges[k][2];
		if ( axisSeparated( 0.0f, ez, -ey ) ) return;
		if ( axisSeparated( -ez, 0.0f, ex ) ) return;
		if ( axisSeparated( ey, -ex, 0.0f ) ) return;
	}

	tw->trace.startsolid = tw->trace.allsolid = qtrue;
	tw->trace.fraction = 0.0f;
	tw->trace.contents = (int)contentFlags;
}

void TraceThroughColMesh( traceWork_t *tw, const SweptRay &ray, const dfw::ColMesh &m )
{
	if ( ( (int)m.contentFlags & tw->contents ) == 0 )
		return;
	float meshTEnter = 0.0f;
	if ( !RayHitsBox( ray, m.mins, m.maxs, tw->trace.fraction, meshTEnter ) )
		return;

	auto testTri = [&]( uint32_t triIdx ) {
		const size_t base = (size_t)triIdx * 3;
		if ( base + 2 >= m.indices.size() )
			return;
		const uint32_t i0 = m.indices[base + 0];
		const uint32_t i1 = m.indices[base + 1];
		const uint32_t i2 = m.indices[base + 2];
		if ( (size_t)i0 * 3 + 2 >= m.vertices.size() ||
			 (size_t)i1 * 3 + 2 >= m.vertices.size() ||
			 (size_t)i2 * 3 + 2 >= m.vertices.size() )
		{
			return;
		}
		const float *v0 = &m.vertices[(size_t)i0 * 3];
		const float *v1 = &m.vertices[(size_t)i1 * 3];
		const float *v2 = &m.vertices[(size_t)i2 * 3];
		if ( tw->isPoint )
			TraceRayThroughTriangle( tw, v0, v1, v2, m.contentFlags, m.surfaceFlags );
		else
			TraceBoxThroughTriangleSAT( tw, v0, v1, v2, m.contentFlags, m.surfaceFlags );
	};

	if ( m.triBvh.empty() )
	{
		const uint32_t triCount = (uint32_t)( m.indices.size() / 3 );
		for ( uint32_t ti = 0; ti < triCount; ++ti )
		{
			testTri( ti );
			if ( tw->trace.fraction == 0.0f )
				return;
		}
		return;
	}

	struct StackEntry { uint32_t idx; float tEnter; };
	StackEntry stack[128];
	uint32_t sp = 0;
	float rootT = 0.0f;
	if ( !RayHitsBox( ray, m.triBvh[0].mins, m.triBvh[0].maxs, tw->trace.fraction, rootT ) )
		return;
	stack[sp++] = { 0u, rootT };

	while ( sp > 0 )
	{
		const StackEntry cur = stack[--sp];
		if ( cur.tEnter > tw->trace.fraction )
			continue;
		const dfw::BvhNode &node = m.triBvh[cur.idx];
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				testTri( m.triOrder[first + i] );
				if ( tw->trace.fraction == 0.0f )
					return;
			}
		}
		else if ( sp + 2 <= 128 )
		{
			const uint32_t lIdx = (uint32_t)node.left;
			const uint32_t rIdx = (uint32_t)node.right;
			float tL = 0.0f, tR = 0.0f;
			const bool hitL = RayHitsBox( ray, m.triBvh[lIdx].mins, m.triBvh[lIdx].maxs, tw->trace.fraction, tL );
			const bool hitR = RayHitsBox( ray, m.triBvh[rIdx].mins, m.triBvh[rIdx].maxs, tw->trace.fraction, tR );
			if ( hitL && hitR )
			{
				if ( tL <= tR )
				{
					stack[sp++] = { rIdx, tR };
					stack[sp++] = { lIdx, tL };
				}
				else
				{
					stack[sp++] = { lIdx, tL };
					stack[sp++] = { rIdx, tR };
				}
			}
			else if ( hitL )
			{
				stack[sp++] = { lIdx, tL };
			}
			else if ( hitR )
			{
				stack[sp++] = { rIdx, tR };
			}
		}
	}
}

void PositionTestColMesh( traceWork_t *tw, const dfw::ColMesh &m )
{
	if ( ( (int)m.contentFlags & tw->contents ) == 0 )
		return;
	if ( !BoxesOverlap( tw->bounds[0], tw->bounds[1], m.mins, m.maxs ) )
		return;

	auto testTri = [&]( uint32_t triIdx ) {
		const size_t base = (size_t)triIdx * 3;
		if ( base + 2 >= m.indices.size() )
			return;
		const uint32_t i0 = m.indices[base + 0];
		const uint32_t i1 = m.indices[base + 1];
		const uint32_t i2 = m.indices[base + 2];
		if ( (size_t)i0 * 3 + 2 >= m.vertices.size() ||
			 (size_t)i1 * 3 + 2 >= m.vertices.size() ||
			 (size_t)i2 * 3 + 2 >= m.vertices.size() )
		{
			return;
		}
		TestBoxInTriangleSAT( tw,
							  &m.vertices[(size_t)i0 * 3],
							  &m.vertices[(size_t)i1 * 3],
							  &m.vertices[(size_t)i2 * 3],
							  m.contentFlags );
	};

	if ( m.triBvh.empty() )
	{
		const uint32_t triCount = (uint32_t)( m.indices.size() / 3 );
		for ( uint32_t ti = 0; ti < triCount; ++ti )
		{
			testTri( ti );
			if ( tw->trace.allsolid )
				return;
		}
		return;
	}

	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0u;
	while ( sp > 0 )
	{
		const dfw::BvhNode &node = m.triBvh[stack[--sp]];
		if ( !BoxesOverlap( tw->bounds[0], tw->bounds[1], node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				testTri( m.triOrder[first + i] );
				if ( tw->trace.allsolid )
					return;
			}
		}
		else if ( sp + 2 <= 128 )
		{
			stack[sp++] = (uint32_t)node.right;
			stack[sp++] = (uint32_t)node.left;
		}
	}
}

} // namespace

// ============================================================================
// Path resolution & native .dfw loader
// ============================================================================

qboolean CM_ResolveDfwPath( const char *mapName, char *outPath, int outSize )
{
	if ( !mapName || !mapName[0] || !outPath || outSize <= 0 )
		return qfalse;

	std::string s( mapName );
	for ( char &c : s )
		c = ( c == '\\' ) ? '/' : (char)std::tolower( (unsigned char)c );

	if ( s.rfind( "maps/", 0 ) == 0 )
		s.erase( 0, 5 );
	else if ( s.rfind( "level/", 0 ) == 0 )
		s.erase( 0, 6 );

	if ( s.size() > 4 && ( s.compare( s.size() - 4, 4, ".bsp" ) == 0 ||
						   s.compare( s.size() - 4, 4, ".dfw" ) == 0 ) )
	{
		s.resize( s.size() - 4 );
	}
	if ( s.empty() )
		return qfalse;
	if ( static_cast<int>( 6 + s.size() + 4 ) >= outSize )
	{
		Com_Printf( S_COLOR_YELLOW "WARNING: CM_ResolveDfwPath: map name '%s' exceeds MAX_QPATH (%d)\n", s.c_str(), outSize );
		return qfalse;
	}

	Com_sprintf( outPath, outSize, "level/%s.dfw", s.c_str() );
	return qtrue;
}

qboolean CM_HasDfwMap( const char *mapName )
{
	char path[MAX_QPATH];
	if ( !CM_ResolveDfwPath( mapName, path, (int)sizeof( path ) ) )
		return qfalse;
	return ( FS_ReadFile( path, nullptr ) > 0 ) ? qtrue : qfalse;
}

void CM_FreeDfwData( DfwClipWorld &cm )
{
	cm.Reset();
}

int CM_DfwOrContents( const DfwClipWorld &cm )
{
	return cm.allContents;
}

int CM_DfwSubModelContents( const DfwClipWorld &cm, const DfwSubModel &sub )
{
	(void)cm;
	return sub.contents;
}

qboolean CM_TryLoadDfwMap( const char *name, DfwClipWorld &cm, unsigned int *checksum )
{
	char dfwPath[MAX_QPATH];
	if ( !CM_ResolveDfwPath( name, dfwPath, (int)sizeof( dfwPath ) ) )
		return qfalse;

	void *rawBuf = nullptr;
	const int fileLen = FS_ReadFile( dfwPath, &rawBuf );
	if ( fileLen <= 0 || !rawBuf )
		return qfalse;

	dfw::World w;
	std::string err;
	std::vector<std::string> warnings;
	dfw::ReadOptions readOpts;
	readOpts.skipGeometry = true;
	const bool ok = dfw::ReadBytes( static_cast<const uint8_t *>( rawBuf ), (size_t)fileLen, w, err, &warnings, readOpts );
	FS_FreeFile( rawBuf );

	for ( const auto &warn : warnings )
		Com_Printf( "WARNING: %s: %s\n", dfwPath, warn.c_str() );

	if ( !ok )
	{
		Com_Error( ERR_DROP, "CM_LoadMap: %s: %s", dfwPath, err.c_str() );
		return qfalse;
	}

	cm.Reset();

	// 1. Convex hulls (brushes) with per-side surfaceFlags stored directly on each plane.
	const auto &col = w.collision;
	cm.hullPlanes.reserve( col.brushSides.size() );
	cm.hulls.resize( col.brushes.size() );
	int allContents = 0;

	for ( size_t bi = 0; bi < col.brushes.size(); ++bi )
	{
		const auto &sb = col.brushes[bi];
		DfwConvexHull &dh = cm.hulls[bi];
		std::memcpy( dh.mins, sb.mins, sizeof( dh.mins ) );
		std::memcpy( dh.maxs, sb.maxs, sizeof( dh.maxs ) );
		dh.firstPlane = (uint32_t)cm.hullPlanes.size();
		dh.contents = (int32_t)sb.contentFlags;
		allContents |= (int)sb.contentFlags;

		uint32_t written = 0;
		for ( uint32_t si = 0; si < sb.sideCount; ++si )
		{
			const uint32_t sideIdx = sb.firstSide + si;
			if ( sideIdx >= col.brushSides.size() )
				break;
			const auto &ss = col.brushSides[sideIdx];
			if ( ss.planeNum >= col.planes.size() )
				continue;
			const auto &sp = col.planes[ss.planeNum];

			DfwHullPlane hp{};
			hp.normal[0] = sp.normal[0];
			hp.normal[1] = sp.normal[1];
			hp.normal[2] = sp.normal[2];
			hp.dist = sp.dist;
			hp.surfaceFlags = ss.surfaceFlags;
			hp.type = PlaneType( hp.normal );
			hp.signbits = PlaneSignbits( hp.normal );
			cm.hullPlanes.push_back( hp );
			++written;
		}
		dh.planeCount = written;
	}

	cm.hullBvh = std::move( w.collision.brushBvh );
	cm.hullOrder = std::move( w.collision.brushOrder );

	// 2. Triangle collision meshes (pre-built triBvh + world meshBvh).
	cm.colMeshes = std::move( w.collision.meshes );
	cm.meshBvh = std::move( w.collision.meshBvh );
	cm.meshOrder = std::move( w.collision.meshOrder );
	for ( const auto &m : cm.colMeshes )
		allContents |= (int)m.contentFlags;
	cm.allContents = allContents;

	// 3. Inline models (*0 = world, *1..*N = brush/collision submodels).
	const size_t numModels = std::max<size_t>( 1u, w.models.size() );
	cm.submodels.resize( numModels );
	for ( size_t i = 0; i < numModels; ++i )
	{
		DfwSubModel &sub = cm.submodels[i];
		std::memset( &sub, 0, sizeof( sub ) );
		if ( i < w.models.size() )
		{
			const auto &m = w.models[i];
			std::memcpy( sub.mins, m.mins, sizeof( sub.mins ) );
			std::memcpy( sub.maxs, m.maxs, sizeof( sub.maxs ) );
			sub.firstHull = m.firstBrush;
			sub.hullCount = m.brushCount;
			sub.firstMesh = m.firstColMesh;
			sub.meshCount = m.colMeshCount;
		}
		else
		{
			sub.firstHull = 0;
			sub.hullCount = (uint32_t)cm.hulls.size();
			sub.firstMesh = 0;
			sub.meshCount = (uint32_t)cm.colMeshes.size();
		}

		int subContents = 0;
		const uint32_t hullEnd = std::min<uint32_t>( sub.firstHull + sub.hullCount, (uint32_t)cm.hulls.size() );
		for ( uint32_t hi = sub.firstHull; hi < hullEnd; ++hi )
			subContents |= cm.hulls[hi].contents;
		const uint32_t meshEnd = std::min<uint32_t>( sub.firstMesh + sub.meshCount, (uint32_t)cm.colMeshes.size() );
		for ( uint32_t mi = sub.firstMesh; mi < meshEnd; ++mi )
			subContents |= (int)cm.colMeshes[mi].contentFlags;
		sub.contents = subContents;
	}

	// 4. Area cells, area BVH, and portal connectivity matrix.
	cm.areaCells = std::move( w.areas.cells );
	cm.areaBvh = std::move( w.areas.bvh );
	cm.areaOrder = std::move( w.areas.cellOrder );
	if ( cm.areaCells.empty() )
	{
		dfw::AreaCell fallback{};
		fallback.area = 0;
		fallback.cluster = 0;
		cm.areaCells.push_back( fallback );
	}

	int maxArea = (int)w.areas.areaCount;
	for ( const auto &cell : cm.areaCells )
	{
		if ( cell.area + 1 > maxArea )
			maxArea = cell.area + 1;
	}
	if ( maxArea < 1 )
		maxArea = 1;
	if ( maxArea > MAX_MAP_AREAS )
	{
		Com_Error( ERR_DROP, "CM_TryLoadDfwMap: %s has %d areas (max %d)", dfwPath, maxArea, MAX_MAP_AREAS );
		return qfalse;
	}
	cm.numAreas = maxArea;
	cm.areas.assign( (size_t)cm.numAreas, cArea_t{ 0, 0 } );
	cm.areaPortals.assign( (size_t)cm.numAreas * (size_t)cm.numAreas, 0 );
	cm.floodvalid = 0;

	// 5. PVS visibility bitset.
	if ( w.vis.numClusters > 0 && w.vis.rowBytes > 0 && !w.vis.bits.empty() )
	{
		cm.numClusters = (int)w.vis.numClusters;
		cm.clusterBytes = (int)w.vis.rowBytes;
		cm.vised = qtrue;
		cm.visibility = std::move( w.vis.bits );
	}
	else
	{
		cm.numClusters = 1;
		cm.clusterBytes = 4;
		cm.vised = qfalse;
		cm.visibility.assign( 4u, 0xFFu );
	}

	// 6. Typed entities (DFW v2, FMT-15) + legacy text mirror.
	cm.entities = std::move( w.entityList );
	cm.entityString = std::move( w.entities );
	cm.loaded = qtrue;

	if ( checksum )
	{
		const uint64_t h = w.info.geometryHash;
		*checksum = (unsigned int)( ( h ^ ( h >> 32 ) ) & 0xFFFFFFFFu );
	}

	Com_Printf( "CM_LoadMap: loaded %s (hulls=%u meshes=%u models=%u areas=%d, native BVH)\n",
				dfwPath,
				(unsigned)cm.hulls.size(),
				(unsigned)cm.colMeshes.size(),
				(unsigned)cm.submodels.size(),
				cm.numAreas );
	return qtrue;
}

// ============================================================================
// Native BVH queries on DfwClipWorld
// ============================================================================

void CM_DfwPointAreaCluster( const DfwClipWorld &cm, const vec3_t p, int *outArea, int *outCluster )
{
	if ( !cm.loaded || cm.areaBvh.empty() || cm.areaCells.empty() )
	{
		if ( outArea )
			*outArea = 0;
		if ( outCluster )
			*outCluster = 0;
		return;
	}

	int bestIdx = 0;
	float bestVol = std::numeric_limits<float>::infinity();

	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0u;
	while ( sp > 0 )
	{
		const dfw::BvhNode &node = cm.areaBvh[stack[--sp]];
		if ( !PointInBox( p, node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t ci = cm.areaOrder[first + i];
				if ( ci >= cm.areaCells.size() )
					continue;
				const auto &cell = cm.areaCells[ci];
				if ( !PointInBox( p, cell.mins, cell.maxs ) )
					continue;
				const float vol = ( cell.maxs[0] - cell.mins[0] ) *
								  ( cell.maxs[1] - cell.mins[1] ) *
								  ( cell.maxs[2] - cell.mins[2] );
				if ( vol < bestVol )
				{
					bestVol = vol;
					bestIdx = (int)ci;
				}
			}
		}
		else if ( sp + 2 <= 128 )
		{
			stack[sp++] = (uint32_t)node.right;
			stack[sp++] = (uint32_t)node.left;
		}
	}

	const auto &best = cm.areaCells[(size_t)bestIdx];
	if ( outArea )
		*outArea = best.area;
	if ( outCluster )
		*outCluster = best.cluster;
}

qboolean CM_DfwBoxAreaClusters( const DfwClipWorld &cm,
								const vec3_t mins,
								const vec3_t maxs,
								cmBoxVis_t *out )
{
	out->areanum = -1;
	out->areanum2 = -1;
	out->numClusters = 0;
	out->lastCluster = 0;
	out->touchedThreeAreas = qfalse;

	if ( !cm.loaded || cm.areaBvh.empty() || cm.areaCells.empty() )
		return qfalse;

	bool anyOverlap = false;
	bool clusterOverflow = false;
	int lastClusterSeen = 0;

	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0u;
	while ( sp > 0 )
	{
		const dfw::BvhNode &node = cm.areaBvh[stack[--sp]];
		if ( !BoxesOverlap( mins, maxs, node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t n = (uint32_t)node.right;
			for ( uint32_t i = 0; i < n; ++i )
			{
				const uint32_t ci = cm.areaOrder[first + i];
				if ( ci >= cm.areaCells.size() )
					continue;
				const auto &cell = cm.areaCells[ci];
				if ( !BoxesOverlap( mins, maxs, cell.mins, cell.maxs ) )
					continue;

				anyOverlap = true;
				if ( cell.cluster > lastClusterSeen )
				{
					lastClusterSeen = cell.cluster;
				}

				if ( cell.area != -1 )
				{
					if ( out->areanum != -1 && out->areanum != cell.area )
					{
						if ( out->areanum2 != -1 && out->areanum2 != cell.area )
							out->touchedThreeAreas = qtrue;
						out->areanum2 = cell.area;
					}
					else
					{
						out->areanum = cell.area;
					}
				}

				if ( cell.cluster != -1 )
				{
					if ( out->numClusters < CM_MAX_ENT_CLUSTERS )
						out->clusternums[out->numClusters++] = cell.cluster;
					else
						clusterOverflow = true;
				}
			}
		}
		else if ( sp + 2 <= 128 )
		{
			stack[sp++] = (uint32_t)node.right;
			stack[sp++] = (uint32_t)node.left;
		}
	}

	if ( clusterOverflow )
	{
		if ( out->numClusters > 1 )
		{
			std::sort( out->clusternums, out->clusternums + out->numClusters );
		}
		out->lastCluster = lastClusterSeen;
	}

	return anyOverlap ? qtrue : qfalse;
}

int CM_DfwPointContents( const DfwClipWorld &cm, const vec3_t p, int localSubModel )
{
	if ( !cm.loaded )
		return 0;

	c_pointcontents++;
	int contents = 0;

	if ( localSubModel > 0 )
	{
		if ( localSubModel >= (int)cm.submodels.size() )
			return 0;
		const DfwSubModel &sub = cm.submodels[(size_t)localSubModel];
		const uint32_t end = std::min<uint32_t>( sub.firstHull + sub.hullCount, (uint32_t)cm.hulls.size() );
		for ( uint32_t hi = sub.firstHull; hi < end; ++hi )
		{
			if ( PointInConvexHull( cm, cm.hulls[hi], p ) )
				contents |= cm.hulls[hi].contents;
		}
		return contents;
	}

	if ( cm.hullBvh.empty() )
		return 0;

	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0u;
	while ( sp > 0 )
	{
		const dfw::BvhNode &node = cm.hullBvh[stack[--sp]];
		if ( !PointInBox( p, node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t hi = cm.hullOrder[first + i];
				if ( hi < cm.hulls.size() && PointInConvexHull( cm, cm.hulls[hi], p ) )
					contents |= cm.hulls[hi].contents;
			}
		}
		else if ( sp + 2 <= 128 )
		{
			stack[sp++] = (uint32_t)node.right;
			stack[sp++] = (uint32_t)node.left;
		}
	}
	return contents;
}

void CM_DfwPositionTest( const DfwClipWorld &cm, traceWork_t *tw, int localSubModel )
{
	if ( !cm.loaded || !tw )
		return;

	if ( localSubModel > 0 )
	{
		if ( localSubModel >= (int)cm.submodels.size() )
			return;
		const DfwSubModel &sub = cm.submodels[(size_t)localSubModel];
		const uint32_t hullEnd = std::min<uint32_t>( sub.firstHull + sub.hullCount, (uint32_t)cm.hulls.size() );
		for ( uint32_t hi = sub.firstHull; hi < hullEnd; ++hi )
		{
			const DfwConvexHull &h = cm.hulls[hi];
			if ( ( h.contents & tw->contents ) == 0 )
				continue;
			TestBoxInConvexHull( cm, tw, h );
			if ( tw->trace.allsolid )
				return;
		}
		const uint32_t meshEnd = std::min<uint32_t>( sub.firstMesh + sub.meshCount, (uint32_t)cm.colMeshes.size() );
		for ( uint32_t mi = sub.firstMesh; mi < meshEnd; ++mi )
		{
			PositionTestColMesh( tw, cm.colMeshes[mi] );
			if ( tw->trace.allsolid )
				return;
		}
		return;
	}

	// World model 0: traverse convex hull BVH.
	if ( !cm.hullBvh.empty() )
	{
		uint32_t stack[128];
		uint32_t sp = 0;
		stack[sp++] = 0u;
		while ( sp > 0 )
		{
			const dfw::BvhNode &node = cm.hullBvh[stack[--sp]];
			if ( !BoxesOverlap( tw->bounds[0], tw->bounds[1], node.mins, node.maxs ) )
				continue;
			if ( node.left < 0 )
			{
				const uint32_t first = (uint32_t)( ~node.left );
				const uint32_t count = (uint32_t)node.right;
				for ( uint32_t i = 0; i < count; ++i )
				{
					const uint32_t hi = cm.hullOrder[first + i];
					if ( hi >= cm.hulls.size() )
						continue;
					const DfwConvexHull &h = cm.hulls[hi];
					if ( ( h.contents & tw->contents ) == 0 )
						continue;
					TestBoxInConvexHull( cm, tw, h );
					if ( tw->trace.allsolid )
						return;
				}
			}
			else if ( sp + 2 <= 128 )
			{
				stack[sp++] = (uint32_t)node.right;
				stack[sp++] = (uint32_t)node.left;
			}
		}
	}

	// World model 0: traverse collision mesh BVH.
	if ( !cm.meshBvh.empty() )
	{
		uint32_t stack[128];
		uint32_t sp = 0;
		stack[sp++] = 0u;
		while ( sp > 0 )
		{
			const dfw::BvhNode &node = cm.meshBvh[stack[--sp]];
			if ( !BoxesOverlap( tw->bounds[0], tw->bounds[1], node.mins, node.maxs ) )
				continue;
			if ( node.left < 0 )
			{
				const uint32_t first = (uint32_t)( ~node.left );
				const uint32_t count = (uint32_t)node.right;
				for ( uint32_t i = 0; i < count; ++i )
				{
					const uint32_t mi = cm.meshOrder[first + i];
					if ( mi < cm.colMeshes.size() )
					{
						PositionTestColMesh( tw, cm.colMeshes[mi] );
						if ( tw->trace.allsolid )
							return;
					}
				}
			}
			else if ( sp + 2 <= 128 )
			{
				stack[sp++] = (uint32_t)node.right;
				stack[sp++] = (uint32_t)node.left;
			}
		}
	}
}

void CM_DfwTrace( const DfwClipWorld &cm, traceWork_t *tw, int localSubModel )
{
	if ( !cm.loaded || !tw )
		return;

	const SweptRay ray = MakeSweptRay( tw, 1.0f );

	if ( localSubModel > 0 )
	{
		if ( localSubModel >= (int)cm.submodels.size() )
			return;
		const DfwSubModel &sub = cm.submodels[(size_t)localSubModel];
		const uint32_t hullEnd = std::min<uint32_t>( sub.firstHull + sub.hullCount, (uint32_t)cm.hulls.size() );
		for ( uint32_t hi = sub.firstHull; hi < hullEnd; ++hi )
		{
			const DfwConvexHull &h = cm.hulls[hi];
			if ( ( h.contents & tw->contents ) == 0 )
				continue;
			float tEnter = 0.0f;
			if ( !RayHitsBox( ray, h.mins, h.maxs, tw->trace.fraction, tEnter ) )
				continue;
			TraceThroughConvexHull( cm, tw, h );
			if ( tw->trace.fraction == 0.0f )
				return;
		}
		const uint32_t meshEnd = std::min<uint32_t>( sub.firstMesh + sub.meshCount, (uint32_t)cm.colMeshes.size() );
		for ( uint32_t mi = sub.firstMesh; mi < meshEnd; ++mi )
		{
			TraceThroughColMesh( tw, ray, cm.colMeshes[mi] );
			if ( tw->trace.fraction == 0.0f )
				return;
		}
		return;
	}

	struct StackEntry { uint32_t idx; float tEnter; };

	// World model 0: traverse convex hull BVH near-child-first with ray-slab pruning.
	if ( !cm.hullBvh.empty() )
	{
		StackEntry stack[128];
		uint32_t sp = 0;
		float rootT = 0.0f;
		if ( RayHitsBox( ray, cm.hullBvh[0].mins, cm.hullBvh[0].maxs, tw->trace.fraction, rootT ) )
			stack[sp++] = { 0u, rootT };

		while ( sp > 0 )
		{
			const StackEntry cur = stack[--sp];
			if ( cur.tEnter > tw->trace.fraction )
				continue;
			const dfw::BvhNode &node = cm.hullBvh[cur.idx];
			if ( node.left < 0 )
			{
				const uint32_t first = (uint32_t)( ~node.left );
				const uint32_t count = (uint32_t)node.right;
				for ( uint32_t i = 0; i < count; ++i )
				{
					const uint32_t hi = cm.hullOrder[first + i];
					if ( hi >= cm.hulls.size() )
						continue;
					const DfwConvexHull &h = cm.hulls[hi];
					if ( ( h.contents & tw->contents ) == 0 )
						continue;
					float hT = 0.0f;
					if ( !RayHitsBox( ray, h.mins, h.maxs, tw->trace.fraction, hT ) )
						continue;
					TraceThroughConvexHull( cm, tw, h );
					if ( tw->trace.fraction == 0.0f )
						return;
				}
			}
			else if ( sp + 2 <= 128 )
			{
				const uint32_t lIdx = (uint32_t)node.left;
				const uint32_t rIdx = (uint32_t)node.right;
				float tL = 0.0f, tR = 0.0f;
				const bool hitL = RayHitsBox( ray, cm.hullBvh[lIdx].mins, cm.hullBvh[lIdx].maxs, tw->trace.fraction, tL );
				const bool hitR = RayHitsBox( ray, cm.hullBvh[rIdx].mins, cm.hullBvh[rIdx].maxs, tw->trace.fraction, tR );
				if ( hitL && hitR )
				{
					if ( tL <= tR )
					{
						stack[sp++] = { rIdx, tR };
						stack[sp++] = { lIdx, tL };
					}
					else
					{
						stack[sp++] = { lIdx, tL };
						stack[sp++] = { rIdx, tR };
					}
				}
				else if ( hitL )
				{
					stack[sp++] = { lIdx, tL };
				}
				else if ( hitR )
				{
					stack[sp++] = { rIdx, tR };
				}
			}
		}
	}

	if ( tw->trace.fraction == 0.0f )
		return;

	// World model 0: traverse collision mesh BVH near-child-first with ray-slab pruning.
	if ( !cm.meshBvh.empty() )
	{
		StackEntry stack[128];
		uint32_t sp = 0;
		float rootT = 0.0f;
		if ( RayHitsBox( ray, cm.meshBvh[0].mins, cm.meshBvh[0].maxs, tw->trace.fraction, rootT ) )
			stack[sp++] = { 0u, rootT };

		while ( sp > 0 )
		{
			const StackEntry cur = stack[--sp];
			if ( cur.tEnter > tw->trace.fraction )
				continue;
			const dfw::BvhNode &node = cm.meshBvh[cur.idx];
			if ( node.left < 0 )
			{
				const uint32_t first = (uint32_t)( ~node.left );
				const uint32_t count = (uint32_t)node.right;
				for ( uint32_t i = 0; i < count; ++i )
				{
					const uint32_t mi = cm.meshOrder[first + i];
					if ( mi < cm.colMeshes.size() )
					{
						TraceThroughColMesh( tw, ray, cm.colMeshes[mi] );
						if ( tw->trace.fraction == 0.0f )
							return;
					}
				}
			}
			else if ( sp + 2 <= 128 )
			{
				const uint32_t lIdx = (uint32_t)node.left;
				const uint32_t rIdx = (uint32_t)node.right;
				float tL = 0.0f, tR = 0.0f;
				const bool hitL = RayHitsBox( ray, cm.meshBvh[lIdx].mins, cm.meshBvh[lIdx].maxs, tw->trace.fraction, tL );
				const bool hitR = RayHitsBox( ray, cm.meshBvh[rIdx].mins, cm.meshBvh[rIdx].maxs, tw->trace.fraction, tR );
				if ( hitL && hitR )
				{
					if ( tL <= tR )
					{
						stack[sp++] = { rIdx, tR };
						stack[sp++] = { lIdx, tL };
					}
					else
					{
						stack[sp++] = { lIdx, tL };
						stack[sp++] = { rIdx, tR };
					}
				}
				else if ( hitL )
				{
					stack[sp++] = { lIdx, tL };
				}
				else if ( hitR )
				{
					stack[sp++] = { rIdx, tR };
				}
			}
		}
	}
}

// ============================================================================
// Direct AABB queries for CM_TempBoxModel (replaces CM_InitBoxHull headroom)
// ============================================================================

int CM_DfwPointContentsTempBox( const DfwTempBox &box, const vec3_t p )
{
	c_pointcontents++;
	if ( PointInBox( p, box.mins, box.maxs ) )
		return CONTENTS_BODY;
	return 0;
}

void CM_DfwPositionTestTempBox( const DfwTempBox &box, traceWork_t *tw )
{
	if ( !tw || ( tw->contents & CONTENTS_BODY ) == 0 )
		return;
	for ( int a = 0; a < 3; ++a )
	{
		if ( tw->start[a] + tw->size[0][a] > box.maxs[a] ||
			 tw->start[a] + tw->size[1][a] < box.mins[a] )
		{
			return;
		}
	}
	tw->trace.startsolid = tw->trace.allsolid = qtrue;
	tw->trace.fraction = 0.0f;
	tw->trace.contents = CONTENTS_BODY;
}

void CM_DfwTraceTempBox( const DfwTempBox &box, traceWork_t *tw )
{
	if ( !tw || ( tw->contents & CONTENTS_BODY ) == 0 )
		return;

	c_brush_traces++;

	float enterFrac = -1.0f;
	float leaveFrac = 1.0f;
	float hitNormal[3] = { 0.0f, 0.0f, 1.0f };
	float hitDist = 0.0f;
	bool hasHit = false;
	bool startout = false;
	bool getout = false;

	auto testFace = [&]( float nx, float ny, float nz, float planeDist, float d1, float d2 ) -> bool {
		if ( d2 > 0.0f )
			getout = true;
		if ( d1 > 0.0f )
			startout = true;
		if ( d1 > 0.0f && ( d2 >= kClipEps || d2 >= d1 ) )
			return false;
		if ( d1 <= 0.0f && d2 <= 0.0f )
			return true;
		if ( d1 > d2 )
		{
			float f = ( d1 - kClipEps ) / ( d1 - d2 );
			if ( f < 0.0f )
				f = 0.0f;
			if ( f > enterFrac )
			{
				enterFrac = f;
				hitNormal[0] = nx;
				hitNormal[1] = ny;
				hitNormal[2] = nz;
				hitDist = planeDist;
				hasHit = true;
			}
		}
		else
		{
			const float f = ( d1 + kClipEps ) / ( d1 - d2 );
			if ( f < leaveFrac )
				leaveFrac = f;
		}
		return true;
	};

	for ( int a = 0; a < 3; ++a )
	{
		const float r = tw->size[1][a];
		const float nx = ( a == 0 ) ? 1.0f : 0.0f;
		const float ny = ( a == 1 ) ? 1.0f : 0.0f;
		const float nz = ( a == 2 ) ? 1.0f : 0.0f;
		if ( !testFace( nx, ny, nz, box.maxs[a],
						tw->start[a] - ( box.maxs[a] + r ),
						tw->end[a] - ( box.maxs[a] + r ) ) )
			return;
		if ( !testFace( -nx, -ny, -nz, -box.mins[a],
						( box.mins[a] - r ) - tw->start[a],
						( box.mins[a] - r ) - tw->end[a] ) )
			return;
	}

	if ( !startout )
	{
		tw->trace.startsolid = qtrue;
		if ( !getout )
		{
			tw->trace.allsolid = qtrue;
			tw->trace.fraction = 0.0f;
			tw->trace.contents = CONTENTS_BODY;
		}
		else
		{
			tw->trace.contents |= CONTENTS_BODY;
		}
		return;
	}

	if ( enterFrac < leaveFrac && enterFrac > -1.0f && enterFrac < tw->trace.fraction )
	{
		if ( enterFrac < 0.0f )
			enterFrac = 0.0f;
		tw->trace.fraction = enterFrac;
		if ( hasHit )
		{
			VectorCopy( hitNormal, tw->trace.plane.normal );
			tw->trace.plane.dist = hitDist;
			tw->trace.plane.type = PlaneType( hitNormal );
			tw->trace.plane.signbits = PlaneSignbits( hitNormal );
		}
		tw->trace.surfaceFlags = 0;
		tw->trace.contents = CONTENTS_BODY;
	}
}

void CM_DfwVisibleBounds( DfwClipWorld &cm, int area, int cluster, qboolean noAreas, cmVisBounds_t *out )
{
	if ( !out ) {
		return;
	}
	memset( out, 0, sizeof( *out ) );

	if ( !cm.loaded || cm.areaCells.empty() ) {
		return;
	}

	for ( int i = 0; i < DfwClipWorld::kVisBoundsCacheSlots; ++i ) {
		const auto &entry = cm.visBoundsCache[i];
		if ( entry.valid
			 && entry.area == area
			 && entry.cluster == cluster
			 && entry.floodvalid == cm.floodvalid
			 && entry.noAreas == noAreas ) {
			*out = entry.bounds;
			return;
		}
	}

	const bool checkPvs = ( cm.vised != qfalse )
		&& ( cluster >= 0 && cluster < cm.numClusters )
		&& !cm.visibility.empty()
		&& ( cm.clusterBytes > 0 );
	const byte *pvsRow = checkPvs
		? ( cm.visibility.data() + static_cast<size_t>( cluster ) * static_cast<size_t>( cm.clusterBytes ) )
		: nullptr;

	const bool checkArea = ( !noAreas )
		&& ( area >= 0 && area < cm.numAreas )
		&& ( static_cast<int>( cm.areas.size() ) >= cm.numAreas );
	const int clientFlood = checkArea ? cm.areas[static_cast<size_t>( area )].floodnum : 0;

	cmVisBounds_t res;
	memset( &res, 0, sizeof( res ) );
	res.hasPvs = checkPvs ? qtrue : qfalse;
	res.pvsEmpty = checkPvs ? qtrue : qfalse;
	res.hasArea = checkArea ? qtrue : qfalse;
	res.areaEmpty = checkArea ? qtrue : qfalse;

	for ( int a = 0; a < 3; ++a ) {
		res.pvsMins[a] = 1e30f;
		res.pvsMaxs[a] = -1e30f;
		res.areaMins[a] = 1e30f;
		res.areaMaxs[a] = -1e30f;
	}

	if ( checkPvs || checkArea ) {
		for ( const dfw::AreaCell &cell : cm.areaCells ) {
			if ( checkPvs && cell.cluster >= 0 && cell.cluster < cm.numClusters ) {
				const int byteIdx = cell.cluster >> 3;
				if ( byteIdx < cm.clusterBytes && ( pvsRow[byteIdx] & ( 1 << ( cell.cluster & 7 ) ) ) ) {
					res.pvsEmpty = qfalse;
					for ( int a = 0; a < 3; ++a ) {
						if ( cell.mins[a] < res.pvsMins[a] ) res.pvsMins[a] = cell.mins[a];
						if ( cell.maxs[a] > res.pvsMaxs[a] ) res.pvsMaxs[a] = cell.maxs[a];
					}
				}
			}
			if ( checkArea && cell.area >= 0 && cell.area < cm.numAreas ) {
				if ( cm.areas[static_cast<size_t>( cell.area )].floodnum == clientFlood ) {
					res.areaEmpty = qfalse;
					for ( int a = 0; a < 3; ++a ) {
						if ( cell.mins[a] < res.areaMins[a] ) res.areaMins[a] = cell.mins[a];
						if ( cell.maxs[a] > res.areaMaxs[a] ) res.areaMaxs[a] = cell.maxs[a];
					}
				}
			}
		}
	}

	auto &slot = cm.visBoundsCache[cm.visBoundsCacheCursor];
	cm.visBoundsCacheCursor = ( cm.visBoundsCacheCursor + 1 ) % DfwClipWorld::kVisBoundsCacheSlots;
	slot.valid = true;
	slot.area = area;
	slot.cluster = cluster;
	slot.floodvalid = cm.floodvalid;
	slot.noAreas = noAreas;
	slot.bounds = res;

	*out = res;
}
