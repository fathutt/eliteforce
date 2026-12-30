/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "cm_dfw.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <mutex>
#include <queue>
#include <string>
#include <utility>
#include <vector>

namespace
{

constexpr float kClipEps = 0.125f;
constexpr float kPi = 3.14159265358979323846f;
constexpr uint8_t kPlaneX = 0;
constexpr uint8_t kPlaneY = 1;
constexpr uint8_t kPlaneZ = 2;
constexpr uint8_t kPlaneNonAxial = 3;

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
	if ( n[0] == 1.0f ) return kPlaneX;
	if ( n[1] == 1.0f ) return kPlaneY;
	if ( n[2] == 1.0f ) return kPlaneZ;
	return kPlaneNonAxial;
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

inline void AnglesToAxisRows( const float angles[3], float axis[3][3] )
{
	const float p = angles[0] * ( kPi / 180.0f );
	const float y = angles[1] * ( kPi / 180.0f );
	const float r = angles[2] * ( kPi / 180.0f );
	const float sp = std::sin( p ), cp = std::cos( p );
	const float sy = std::sin( y ), cy = std::cos( y );
	const float sr = std::sin( r ), cr = std::cos( r );

	axis[0][0] = cp * cy;
	axis[0][1] = cp * sy;
	axis[0][2] = -sp;
	axis[1][0] = -( sr * sp * cy - cr * sy );
	axis[1][1] = -( sr * sp * sy + cr * cy );
	axis[1][2] = -( sr * cp );
	axis[2][0] = cr * sp * cy + sr * sy;
	axis[2][1] = cr * sp * sy - sr * cy;
	axis[2][2] = cr * cp;
}

inline bool HasNonZeroAngles( const float *angles )
{
	return angles && ( std::fabs( angles[0] ) > 1e-5f ||
					   std::fabs( angles[1] ) > 1e-5f ||
					   std::fabs( angles[2] ) > 1e-5f );
}

inline void WorldToLocalPoint( const float p[3], const float origin[3], const float axis[3][3], bool rotated, float out[3] )
{
	const float dx = p[0] - origin[0];
	const float dy = p[1] - origin[1];
	const float dz = p[2] - origin[2];
	if ( !rotated )
	{
		out[0] = dx;
		out[1] = dy;
		out[2] = dz;
		return;
	}
	out[0] = dx * axis[0][0] + dy * axis[0][1] + dz * axis[0][2];
	out[1] = dx * axis[1][0] + dy * axis[1][1] + dz * axis[1][2];
	out[2] = dx * axis[2][0] + dy * axis[2][1] + dz * axis[2][2];
}

inline void LocalToWorldDir( const float v[3], const float axis[3][3], float out[3] )
{
	out[0] = v[0] * axis[0][0] + v[1] * axis[1][0] + v[2] * axis[2][0];
	out[1] = v[0] * axis[0][1] + v[1] * axis[1][1] + v[2] * axis[2][1];
	out[2] = v[0] * axis[0][2] + v[1] * axis[1][2] + v[2] * axis[2][2];
}

struct CoreTraceWork
{
	float start[3] = { 0.0f, 0.0f, 0.0f };
	float end[3] = { 0.0f, 0.0f, 0.0f };
	float size[2][3] = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
	float offsets[8][3] = {};
	float bounds[2][3] = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
	int contents = 0;
	bool isPoint = true;
	df3::cm::TraceResult result;
	int *brushTraces = nullptr;
	int *patchTraces = nullptr;
};

void InitCoreTraceWork( CoreTraceWork &tw,
						const float start[3],
						const float end[3],
						const float symMins[3],
						const float symMaxs[3],
						int contentMask,
						float initFrac )
{
	for ( int a = 0; a < 3; ++a )
	{
		tw.start[a] = start[a];
		tw.end[a] = end[a];
		tw.size[0][a] = symMins[a];
		tw.size[1][a] = symMaxs[a];
		if ( start[a] < end[a] )
		{
			tw.bounds[0][a] = start[a] + symMins[a];
			tw.bounds[1][a] = end[a] + symMaxs[a];
		}
		else
		{
			tw.bounds[0][a] = end[a] + symMins[a];
			tw.bounds[1][a] = start[a] + symMaxs[a];
		}
	}
	for ( int b = 0; b < 8; ++b )
	{
		tw.offsets[b][0] = ( b & 1 ) ? symMaxs[0] : symMins[0];
		tw.offsets[b][1] = ( b & 2 ) ? symMaxs[1] : symMins[1];
		tw.offsets[b][2] = ( b & 4 ) ? symMaxs[2] : symMins[2];
	}
	tw.contents = contentMask;
	tw.isPoint = ( symMaxs[0] < 1e-4f && symMaxs[1] < 1e-4f && symMaxs[2] < 1e-4f );
	tw.result = df3::cm::TraceResult{};
	tw.result.fraction = initFrac;
}

struct SweptRay
{
	float start[3];
	float dir[3];
	float invDir[3];
	float pad[3];
	bool axisZero[3];
};

inline SweptRay MakeSweptRay( const CoreTraceWork &tw, float extraPad )
{
	SweptRay r{};
	for ( int a = 0; a < 3; ++a )
	{
		r.start[a] = tw.start[a];
		r.dir[a] = tw.end[a] - tw.start[a];
		r.pad[a] = tw.size[1][a] + extraPad;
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

template <typename LeafFn>
inline void TraversePointBvh( const std::vector<dfw::BvhNode> &bvh,
							  const std::vector<uint32_t> &order,
							  const float p[3],
							  LeafFn &&onLeaf )
{
	if ( bvh.empty() )
		return;
	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0u;
	while ( sp > 0 )
	{
		const dfw::BvhNode &node = bvh[stack[--sp]];
		if ( !PointInBox( p, node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = static_cast<uint32_t>( ~node.left );
			const uint32_t count = static_cast<uint32_t>( node.right );
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t oi = first + i;
				if ( oi >= order.size() )
					break;
				onLeaf( order[oi] );
			}
		}
		else if ( sp + 2u <= 128u )
		{
			stack[sp++] = static_cast<uint32_t>( node.right );
			stack[sp++] = static_cast<uint32_t>( node.left );
		}
	}
}

template <typename LeafFn>
inline bool TraverseBoxBvh( const std::vector<dfw::BvhNode> &bvh,
							const std::vector<uint32_t> &order,
							const float mins[3],
							const float maxs[3],
							LeafFn &&onLeaf )
{
	if ( bvh.empty() )
		return false;
	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0u;
	while ( sp > 0 )
	{
		const dfw::BvhNode &node = bvh[stack[--sp]];
		if ( !BoxesOverlap( mins, maxs, node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = static_cast<uint32_t>( ~node.left );
			const uint32_t count = static_cast<uint32_t>( node.right );
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t oi = first + i;
				if ( oi >= order.size() )
					break;
				if ( onLeaf( order[oi] ) )
					return true;
			}
		}
		else if ( sp + 2u <= 128u )
		{
			stack[sp++] = static_cast<uint32_t>( node.right );
			stack[sp++] = static_cast<uint32_t>( node.left );
		}
	}
	return false;
}

template <typename LeafFn>
inline void TraverseRayBvh( const std::vector<dfw::BvhNode> &bvh,
							const std::vector<uint32_t> &order,
							const SweptRay &ray,
							const float &fraction,
							LeafFn &&onLeaf )
{
	if ( bvh.empty() )
		return;
	struct StackEntry { uint32_t idx; float tEnter; };
	StackEntry stack[128];
	uint32_t sp = 0;
	float rootT = 0.0f;
	if ( !RayHitsBox( ray, bvh[0].mins, bvh[0].maxs, fraction, rootT ) )
		return;
	stack[sp++] = { 0u, rootT };

	while ( sp > 0 )
	{
		const StackEntry cur = stack[--sp];
		if ( cur.tEnter > fraction )
			continue;
		const dfw::BvhNode &node = bvh[cur.idx];
		if ( node.left < 0 )
		{
			const uint32_t first = static_cast<uint32_t>( ~node.left );
			const uint32_t count = static_cast<uint32_t>( node.right );
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t oi = first + i;
				if ( oi >= order.size() )
					break;
				onLeaf( order[oi] );
				if ( fraction == 0.0f )
					return;
			}
		}
		else if ( sp + 2u <= 128u )
		{
			const uint32_t lIdx = static_cast<uint32_t>( node.left );
			const uint32_t rIdx = static_cast<uint32_t>( node.right );
			float tL = 0.0f, tR = 0.0f;
			const bool hitL = RayHitsBox( ray, bvh[lIdx].mins, bvh[lIdx].maxs, fraction, tL );
			const bool hitR = RayHitsBox( ray, bvh[rIdx].mins, bvh[rIdx].maxs, fraction, tR );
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

// ============================================================================
// Native convex hull (half-space intersection) queries
// ============================================================================

template <typename PlaneT, typename HullT>
inline bool PointInConvexHull( const PlaneT *allPlanes, const HullT &hull, const float p[3] )
{
	if ( !PointInBox( p, hull.mins, hull.maxs ) )
		return false;
	const PlaneT *planes = allPlanes + hull.firstPlane;
	for ( uint32_t i = 0; i < hull.planeCount; ++i )
	{
		const PlaneT &pl = planes[i];
		const float d = p[0] * pl.normal[0] + p[1] * pl.normal[1] + p[2] * pl.normal[2] - pl.dist;
		if ( d > 0.0f )
			return false;
	}
	return true;
}

template <typename PlaneT, typename HullT>
inline void TestBoxInConvexHull( const PlaneT *allPlanes, CoreTraceWork &tw, const HullT &hull )
{
	if ( hull.planeCount == 0 )
		return;
	if ( !BoxesOverlap( tw.bounds[0], tw.bounds[1], hull.mins, hull.maxs ) )
		return;

	const PlaneT *planes = allPlanes + hull.firstPlane;
	for ( uint32_t i = 0; i < hull.planeCount; ++i )
	{
		const PlaneT &pl = planes[i];
		const float *off = tw.offsets[pl.signbits];
		const float dist = pl.dist - ( off[0] * pl.normal[0] + off[1] * pl.normal[1] + off[2] * pl.normal[2] );
		const float d = tw.start[0] * pl.normal[0] + tw.start[1] * pl.normal[1] + tw.start[2] * pl.normal[2] - dist;
		if ( d > 0.0f )
			return;
	}

	tw.result.startsolid = true;
	tw.result.allsolid = true;
	tw.result.fraction = 0.0f;
	tw.result.contents = hull.contents;
}

template <typename PlaneT, typename HullT>
inline void TraceThroughConvexHull( const PlaneT *allPlanes, CoreTraceWork &tw, const HullT &hull )
{
	if ( hull.planeCount == 0 )
		return;
	if ( tw.brushTraces )
		( *tw.brushTraces )++;

	float enterFrac = -1.0f;
	float leaveFrac = 1.0f;
	const PlaneT *clipPlane = nullptr;
	bool getout = false;
	bool startout = false;

	const PlaneT *planes = allPlanes + hull.firstPlane;
	for ( uint32_t i = 0; i < hull.planeCount; ++i )
	{
		const PlaneT &pl = planes[i];
		const float *off = tw.offsets[pl.signbits];
		const float dist = pl.dist - ( off[0] * pl.normal[0] + off[1] * pl.normal[1] + off[2] * pl.normal[2] );
		const float d1 = tw.start[0] * pl.normal[0] + tw.start[1] * pl.normal[1] + tw.start[2] * pl.normal[2] - dist;
		const float d2 = tw.end[0] * pl.normal[0] + tw.end[1] * pl.normal[1] + tw.end[2] * pl.normal[2] - dist;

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
		tw.result.startsolid = true;
		if ( !getout )
		{
			tw.result.allsolid = true;
			tw.result.fraction = 0.0f;
			tw.result.contents = hull.contents;
		}
		else
		{
			tw.result.contents |= hull.contents;
		}
		return;
	}

	if ( enterFrac < leaveFrac && enterFrac > -1.0f && enterFrac < tw.result.fraction )
	{
		if ( enterFrac < 0.0f )
			enterFrac = 0.0f;
		tw.result.fraction = enterFrac;
		if ( clipPlane )
		{
			tw.result.planeNormal[0] = clipPlane->normal[0];
			tw.result.planeNormal[1] = clipPlane->normal[1];
			tw.result.planeNormal[2] = clipPlane->normal[2];
			tw.result.planeDist = clipPlane->dist;
			tw.result.planeType = clipPlane->type;
			tw.result.planeSignbits = clipPlane->signbits;
			tw.result.surfaceFlags = clipPlane->surfaceFlags;
		}
		tw.result.contents = hull.contents;
	}
}

// ============================================================================
// Native triangle mesh queries (two-sided Moller-Trumbore + exact 13-axis SAT)
// ============================================================================

inline void TraceRayThroughTriangle( CoreTraceWork &tw,
									 const float v0[3],
									 const float v1[3],
									 const float v2[3],
									 uint32_t contentFlags,
									 uint32_t surfaceFlags )
{
	if ( tw.patchTraces )
		( *tw.patchTraces )++;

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
		tw.end[0] - tw.start[0],
		tw.end[1] - tw.start[1],
		tw.end[2] - tw.start[2]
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
	const float d1 = tw.start[0] * n[0] + tw.start[1] * n[1] + tw.start[2] * n[2] - dFront;
	const float d2 = d1 + denom;

	if ( d1 <= 0.0f || d2 >= kClipEps )
		return;

	const float tPlane = d1 / ( d1 - d2 );
	const float hitP[3] = {
		tw.start[0] + tPlane * dir[0],
		tw.start[1] + tPlane * dir[1],
		tw.start[2] + tPlane * dir[2]
	};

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

	if ( enterFrac < tw.result.fraction )
	{
		tw.result.fraction = enterFrac;
		tw.result.planeNormal[0] = n[0];
		tw.result.planeNormal[1] = n[1];
		tw.result.planeNormal[2] = n[2];
		tw.result.planeDist = dFront;
		tw.result.planeType = PlaneType( n );
		tw.result.planeSignbits = PlaneSignbits( n );
		tw.result.surfaceFlags = surfaceFlags;
		tw.result.contents = static_cast<int32_t>( contentFlags );
	}
}

// Exact 13-axis SAT swept-AABB vs triangle (zero-thickness exact Minkowski polyhedron).
inline void TraceBoxThroughTriangleSAT( CoreTraceWork &tw,
										const float v0[3],
										const float v1[3],
										const float v2[3],
										uint32_t contentFlags,
										uint32_t surfaceFlags )
{
	if ( tw.patchTraces )
		( *tw.patchTraces )++;

	const float ext[3] = { tw.size[1][0], tw.size[1][1], tw.size[1][2] };
	const float *s = tw.start;
	const float *e = tw.end;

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

	auto testUnitAxis = [&]( float ax, float ay, float az ) -> bool {
		const float p0 = v0[0] * ax + v0[1] * ay + v0[2] * az;
		const float p1 = v1[0] * ax + v1[1] * ay + v1[2] * az;
		const float p2 = v2[0] * ax + v2[1] * ay + v2[2] * az;
		const float tMin = std::min( p0, std::min( p1, p2 ) );
		const float tMax = std::max( p0, std::max( p1, p2 ) );
		const float r = std::fabs( ax ) * ext[0] + std::fabs( ay ) * ext[1] + std::fabs( az ) * ext[2];

		const float sProj = s[0] * ax + s[1] * ay + s[2] * az;
		const float eProj = e[0] * ax + e[1] * ay + e[2] * az;

		if ( !testHalfSpace( ax, ay, az, tMax, sProj - ( tMax + r ), eProj - ( tMax + r ) ) )
			return false;
		if ( !testHalfSpace( -ax, -ay, -az, -tMin, ( tMin - r ) - sProj, ( tMin - r ) - eProj ) )
			return false;
		return true;
	};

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

	const float e1[3] = { v2[0] - v1[0], v2[1] - v1[1], v2[2] - v1[2] };
	const float *edges[3] = { e0, e1, e2 };
	for ( int k = 0; k < 3; ++k )
	{
		const float ex = edges[k][0];
		const float ey = edges[k][1];
		const float ez = edges[k][2];
		{
			const float lsq = ez * ez + ey * ey;
			if ( lsq > 1e-10f )
			{
				const float inv = 1.0f / std::sqrt( lsq );
				if ( !testUnitAxis( 0.0f, ez * inv, -ey * inv ) )
					return;
			}
		}
		{
			const float lsq = ez * ez + ex * ex;
			if ( lsq > 1e-10f )
			{
				const float inv = 1.0f / std::sqrt( lsq );
				if ( !testUnitAxis( -ez * inv, 0.0f, ex * inv ) )
					return;
			}
		}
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
		tw.result.startsolid = true;
		if ( !getout )
		{
			tw.result.allsolid = true;
			tw.result.fraction = 0.0f;
			tw.result.contents = static_cast<int32_t>( contentFlags );
		}
		else
		{
			tw.result.contents |= static_cast<int32_t>( contentFlags );
		}
		return;
	}

	if ( enterFrac < leaveFrac && enterFrac > -1.0f && enterFrac < tw.result.fraction )
	{
		if ( enterFrac < 0.0f )
			enterFrac = 0.0f;
		tw.result.fraction = enterFrac;
		if ( hasHit )
		{
			tw.result.planeNormal[0] = hitNormal[0];
			tw.result.planeNormal[1] = hitNormal[1];
			tw.result.planeNormal[2] = hitNormal[2];
			tw.result.planeDist = hitDist;
			tw.result.planeType = PlaneType( hitNormal );
			tw.result.planeSignbits = PlaneSignbits( hitNormal );
		}
		tw.result.surfaceFlags = surfaceFlags;
		tw.result.contents = static_cast<int32_t>( contentFlags );
	}
}

inline void TestBoxInTriangleSAT( CoreTraceWork &tw,
								  const float v0[3],
								  const float v1[3],
								  const float v2[3],
								  uint32_t contentFlags )
{
	const float ext[3] = { tw.size[1][0], tw.size[1][1], tw.size[1][2] };
	const float *c = tw.start;

	const float a0[3] = { v0[0] - c[0], v0[1] - c[1], v0[2] - c[2] };
	const float a1[3] = { v1[0] - c[0], v1[1] - c[1], v1[2] - c[2] };
	const float a2[3] = { v2[0] - c[0], v2[1] - c[1], v2[2] - c[2] };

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

	tw.result.startsolid = true;
	tw.result.allsolid = true;
	tw.result.fraction = 0.0f;
	tw.result.contents = static_cast<int32_t>( contentFlags );
}

void TraceThroughColMesh( CoreTraceWork &tw, const SweptRay &ray, const dfw::ColMesh &m )
{
	if ( ( static_cast<int>( m.contentFlags ) & tw.contents ) == 0 )
		return;
	float meshTEnter = 0.0f;
	if ( !RayHitsBox( ray, m.mins, m.maxs, tw.result.fraction, meshTEnter ) )
		return;

	auto testTri = [&]( uint32_t triIdx ) {
		const size_t base = static_cast<size_t>( triIdx ) * 3u;
		if ( base + 2u >= m.indices.size() )
			return;
		const uint32_t i0 = m.indices[base + 0u];
		const uint32_t i1 = m.indices[base + 1u];
		const uint32_t i2 = m.indices[base + 2u];
		if ( static_cast<size_t>( i0 ) * 3u + 2u >= m.vertices.size() ||
			 static_cast<size_t>( i1 ) * 3u + 2u >= m.vertices.size() ||
			 static_cast<size_t>( i2 ) * 3u + 2u >= m.vertices.size() )
		{
			return;
		}
		const float *v0 = &m.vertices[static_cast<size_t>( i0 ) * 3u];
		const float *v1 = &m.vertices[static_cast<size_t>( i1 ) * 3u];
		const float *v2 = &m.vertices[static_cast<size_t>( i2 ) * 3u];
		if ( tw.isPoint )
			TraceRayThroughTriangle( tw, v0, v1, v2, m.contentFlags, m.surfaceFlags );
		else
			TraceBoxThroughTriangleSAT( tw, v0, v1, v2, m.contentFlags, m.surfaceFlags );
	};

	if ( m.triBvh.empty() )
	{
		const uint32_t triCount = static_cast<uint32_t>( m.indices.size() / 3u );
		for ( uint32_t ti = 0; ti < triCount; ++ti )
		{
			testTri( ti );
			if ( tw.result.fraction == 0.0f )
				return;
		}
		return;
	}

	TraverseRayBvh( m.triBvh, m.triOrder, ray, tw.result.fraction, testTri );
}

void PositionTestColMesh( CoreTraceWork &tw, const dfw::ColMesh &m )
{
	if ( ( static_cast<int>( m.contentFlags ) & tw.contents ) == 0 )
		return;
	if ( !BoxesOverlap( tw.bounds[0], tw.bounds[1], m.mins, m.maxs ) )
		return;

	auto testTri = [&]( uint32_t triIdx ) -> bool {
		const size_t base = static_cast<size_t>( triIdx ) * 3u;
		if ( base + 2u >= m.indices.size() )
			return false;
		const uint32_t i0 = m.indices[base + 0u];
		const uint32_t i1 = m.indices[base + 1u];
		const uint32_t i2 = m.indices[base + 2u];
		if ( static_cast<size_t>( i0 ) * 3u + 2u >= m.vertices.size() ||
			 static_cast<size_t>( i1 ) * 3u + 2u >= m.vertices.size() ||
			 static_cast<size_t>( i2 ) * 3u + 2u >= m.vertices.size() )
		{
			return false;
		}
		TestBoxInTriangleSAT( tw,
							  &m.vertices[static_cast<size_t>( i0 ) * 3u],
							  &m.vertices[static_cast<size_t>( i1 ) * 3u],
							  &m.vertices[static_cast<size_t>( i2 ) * 3u],
							  m.contentFlags );
		return tw.result.allsolid;
	};

	if ( m.triBvh.empty() )
	{
		const uint32_t triCount = static_cast<uint32_t>( m.indices.size() / 3u );
		for ( uint32_t ti = 0; ti < triCount; ++ti )
		{
			if ( testTri( ti ) )
				return;
		}
		return;
	}

	TraverseBoxBvh( m.triBvh, m.triOrder, tw.bounds[0], tw.bounds[1], testTri );
}

void TraceAabbBoxCore( const float boxMins[3], const float boxMaxs[3], int boxContents, CoreTraceWork &tw )
{
	if ( tw.brushTraces )
		( *tw.brushTraces )++;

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
		const float r = tw.size[1][a];
		const float nx = ( a == 0 ) ? 1.0f : 0.0f;
		const float ny = ( a == 1 ) ? 1.0f : 0.0f;
		const float nz = ( a == 2 ) ? 1.0f : 0.0f;
		if ( !testFace( nx, ny, nz, boxMaxs[a],
						tw.start[a] - ( boxMaxs[a] + r ),
						tw.end[a] - ( boxMaxs[a] + r ) ) )
			return;
		if ( !testFace( -nx, -ny, -nz, -boxMins[a],
						( boxMins[a] - r ) - tw.start[a],
						( boxMins[a] - r ) - tw.end[a] ) )
			return;
	}

	if ( !startout )
	{
		tw.result.startsolid = true;
		if ( !getout )
		{
			tw.result.allsolid = true;
			tw.result.fraction = 0.0f;
			tw.result.contents = boxContents;
		}
		else
		{
			tw.result.contents |= boxContents;
		}
		return;
	}

	if ( enterFrac < leaveFrac && enterFrac > -1.0f && enterFrac < tw.result.fraction )
	{
		if ( enterFrac < 0.0f )
			enterFrac = 0.0f;
		tw.result.fraction = enterFrac;
		if ( hasHit )
		{
			tw.result.planeNormal[0] = hitNormal[0];
			tw.result.planeNormal[1] = hitNormal[1];
			tw.result.planeNormal[2] = hitNormal[2];
			tw.result.planeDist = hitDist;
			tw.result.planeType = PlaneType( hitNormal );
			tw.result.planeSignbits = PlaneSignbits( hitNormal );
		}
		tw.result.surfaceFlags = 0;
		tw.result.contents = boxContents;
	}
}

// ============================================================================
// Templated BVH / submodel query drivers shared by DfwClipInstance and CM_Dfw*
// ============================================================================

template <typename PlaneT, typename HullT, typename SubT>
int PointContentsCore( const PlaneT *hullPlanes,
					   const HullT *hulls,
					   size_t hullCount,
					   const std::vector<dfw::BvhNode> &hullBvh,
					   const std::vector<uint32_t> &hullOrder,
					   const SubT *submodels,
					   size_t subCount,
					   const float p[3],
					   int localSubModel )
{
	int contents = 0;
	if ( localSubModel > 0 )
	{
		if ( static_cast<size_t>( localSubModel ) >= subCount )
			return 0;
		const SubT &sub = submodels[localSubModel];
		const uint32_t end = std::min<uint32_t>( sub.firstHull + sub.hullCount, static_cast<uint32_t>( hullCount ) );
		for ( uint32_t hi = sub.firstHull; hi < end; ++hi )
		{
			if ( PointInConvexHull( hullPlanes, hulls[hi], p ) )
				contents |= hulls[hi].contents;
		}
		return contents;
	}

	if ( hullBvh.empty() )
	{
		if ( subCount == 0 )
			return 0;
		const SubT &sub = submodels[0];
		const uint32_t end = std::min<uint32_t>( sub.firstHull + sub.hullCount, static_cast<uint32_t>( hullCount ) );
		for ( uint32_t hi = sub.firstHull; hi < end; ++hi )
		{
			if ( PointInConvexHull( hullPlanes, hulls[hi], p ) )
				contents |= hulls[hi].contents;
		}
		return contents;
	}

	TraversePointBvh( hullBvh, hullOrder, p, [&]( uint32_t hi ) {
		if ( hi < hullCount && PointInConvexHull( hullPlanes, hulls[hi], p ) )
			contents |= hulls[hi].contents;
	} );
	return contents;
}

template <typename PlaneT, typename HullT, typename SubT>
void PositionTestCore( const PlaneT *hullPlanes,
					   const HullT *hulls,
					   size_t hullCount,
					   const std::vector<dfw::BvhNode> &hullBvh,
					   const std::vector<uint32_t> &hullOrder,
					   const std::vector<dfw::ColMesh> &colMeshes,
					   const std::vector<dfw::BvhNode> &meshBvh,
					   const std::vector<uint32_t> &meshOrder,
					   const SubT *submodels,
					   size_t subCount,
					   CoreTraceWork &tw,
					   int localSubModel )
{
	auto testHull = [&]( uint32_t hi ) -> bool {
		if ( hi >= hullCount )
			return false;
		const HullT &h = hulls[hi];
		if ( ( h.contents & tw.contents ) == 0 )
			return false;
		TestBoxInConvexHull( hullPlanes, tw, h );
		return tw.result.allsolid;
	};
	auto testMesh = [&]( uint32_t mi ) -> bool {
		if ( mi < colMeshes.size() )
			PositionTestColMesh( tw, colMeshes[mi] );
		return tw.result.allsolid;
	};

	if ( localSubModel > 0 )
	{
		if ( static_cast<size_t>( localSubModel ) >= subCount )
			return;
		const SubT &sub = submodels[localSubModel];
		const uint32_t hullEnd = std::min<uint32_t>( sub.firstHull + sub.hullCount, static_cast<uint32_t>( hullCount ) );
		for ( uint32_t hi = sub.firstHull; hi < hullEnd; ++hi )
			if ( testHull( hi ) )
				return;
		const uint32_t meshEnd = std::min<uint32_t>( sub.firstMesh + sub.meshCount, static_cast<uint32_t>( colMeshes.size() ) );
		for ( uint32_t mi = sub.firstMesh; mi < meshEnd; ++mi )
			if ( testMesh( mi ) )
				return;
		return;
	}

	if ( !hullBvh.empty() )
	{
		if ( TraverseBoxBvh( hullBvh, hullOrder, tw.bounds[0], tw.bounds[1], testHull ) )
			return;
	}
	else if ( subCount > 0 )
	{
		const SubT &sub = submodels[0];
		const uint32_t hullEnd = std::min<uint32_t>( sub.firstHull + sub.hullCount, static_cast<uint32_t>( hullCount ) );
		for ( uint32_t hi = sub.firstHull; hi < hullEnd; ++hi )
			if ( testHull( hi ) )
				return;
	}

	if ( !meshBvh.empty() )
	{
		TraverseBoxBvh( meshBvh, meshOrder, tw.bounds[0], tw.bounds[1], testMesh );
	}
	else if ( subCount > 0 )
	{
		const SubT &sub = submodels[0];
		const uint32_t meshEnd = std::min<uint32_t>( sub.firstMesh + sub.meshCount, static_cast<uint32_t>( colMeshes.size() ) );
		for ( uint32_t mi = sub.firstMesh; mi < meshEnd; ++mi )
			if ( testMesh( mi ) )
				return;
	}
}

template <typename PlaneT, typename HullT, typename SubT>
void TraceCore( const PlaneT *hullPlanes,
				const HullT *hulls,
				size_t hullCount,
				const std::vector<dfw::BvhNode> &hullBvh,
				const std::vector<uint32_t> &hullOrder,
				const std::vector<dfw::ColMesh> &colMeshes,
				const std::vector<dfw::BvhNode> &meshBvh,
				const std::vector<uint32_t> &meshOrder,
				const SubT *submodels,
				size_t subCount,
				CoreTraceWork &tw,
				int localSubModel )
{
	const SweptRay ray = MakeSweptRay( tw, 1.0f );
	auto testHull = [&]( uint32_t hi ) {
		if ( hi >= hullCount )
			return;
		const HullT &h = hulls[hi];
		if ( ( h.contents & tw.contents ) == 0 )
			return;
		float hT = 0.0f;
		if ( !RayHitsBox( ray, h.mins, h.maxs, tw.result.fraction, hT ) )
			return;
		TraceThroughConvexHull( hullPlanes, tw, h );
	};
	auto testMesh = [&]( uint32_t mi ) {
		if ( mi < colMeshes.size() )
			TraceThroughColMesh( tw, ray, colMeshes[mi] );
	};

	if ( localSubModel > 0 )
	{
		if ( static_cast<size_t>( localSubModel ) >= subCount )
			return;
		const SubT &sub = submodels[localSubModel];
		const uint32_t hullEnd = std::min<uint32_t>( sub.firstHull + sub.hullCount, static_cast<uint32_t>( hullCount ) );
		for ( uint32_t hi = sub.firstHull; hi < hullEnd; ++hi )
		{
			testHull( hi );
			if ( tw.result.fraction == 0.0f )
				return;
		}
		const uint32_t meshEnd = std::min<uint32_t>( sub.firstMesh + sub.meshCount, static_cast<uint32_t>( colMeshes.size() ) );
		for ( uint32_t mi = sub.firstMesh; mi < meshEnd; ++mi )
		{
			testMesh( mi );
			if ( tw.result.fraction == 0.0f )
				return;
		}
		return;
	}

	if ( !hullBvh.empty() )
	{
		TraverseRayBvh( hullBvh, hullOrder, ray, tw.result.fraction, testHull );
	}
	else if ( subCount > 0 )
	{
		const SubT &sub = submodels[0];
		const uint32_t hullEnd = std::min<uint32_t>( sub.firstHull + sub.hullCount, static_cast<uint32_t>( hullCount ) );
		for ( uint32_t hi = sub.firstHull; hi < hullEnd; ++hi )
		{
			testHull( hi );
			if ( tw.result.fraction == 0.0f )
				return;
		}
	}

	if ( tw.result.fraction == 0.0f )
		return;

	if ( !meshBvh.empty() )
	{
		TraverseRayBvh( meshBvh, meshOrder, ray, tw.result.fraction, testMesh );
	}
	else if ( subCount > 0 )
	{
		const SubT &sub = submodels[0];
		const uint32_t meshEnd = std::min<uint32_t>( sub.firstMesh + sub.meshCount, static_cast<uint32_t>( colMeshes.size() ) );
		for ( uint32_t mi = sub.firstMesh; mi < meshEnd; ++mi )
		{
			testMesh( mi );
			if ( tw.result.fraction == 0.0f )
				return;
		}
	}
}

struct SharedGeomCache
{
	std::mutex mtx;
	std::weak_ptr<const dfw::World> world;
	std::weak_ptr<const df3::cm::DfwGeometry> geom;
};

SharedGeomCache &GetSharedGeomCache()
{
	static SharedGeomCache cache;
	return cache;
}

} // namespace

// ============================================================================
// Engine-agnostic df3::cm shared geometry & DfwClipInstance implementation
// ============================================================================

namespace df3::cm
{

std::shared_ptr<const DfwGeometry> BuildSharedGeometry( const std::shared_ptr<const dfw::World> &world )
{
	if ( !world )
		return nullptr;

	auto &cache = GetSharedGeomCache();
	{
		std::lock_guard<std::mutex> lock( cache.mtx );
		if ( !cache.world.owner_before( world ) && !world.owner_before( cache.world ) )
		{
			if ( auto existing = cache.geom.lock() )
				return existing;
		}
	}

	auto g = std::make_shared<DfwGeometry>();
	g->sourceWorld = world;
	g->geometryHash = world->info.geometryHash;

	const auto &col = world->collision;
	g->hullPlanes.reserve( col.brushSides.size() );
	g->hulls.resize( col.brushes.size() );
	int allContents = 0;

	for ( size_t bi = 0; bi < col.brushes.size(); ++bi )
	{
		const auto &sb = col.brushes[bi];
		ConvexHull &dh = g->hulls[bi];
		std::memcpy( dh.mins, sb.mins, sizeof( dh.mins ) );
		std::memcpy( dh.maxs, sb.maxs, sizeof( dh.maxs ) );
		dh.firstPlane = static_cast<uint32_t>( g->hullPlanes.size() );
		dh.contents = static_cast<int32_t>( sb.contentFlags );
		allContents |= static_cast<int>( sb.contentFlags );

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

			HullPlane hp{};
			hp.normal[0] = sp.normal[0];
			hp.normal[1] = sp.normal[1];
			hp.normal[2] = sp.normal[2];
			hp.dist = sp.dist;
			hp.surfaceFlags = ss.surfaceFlags;
			hp.type = PlaneType( hp.normal );
			hp.signbits = PlaneSignbits( hp.normal );
			g->hullPlanes.push_back( hp );
			++written;
		}
		dh.planeCount = written;
	}

	for ( const auto &m : col.meshes )
		allContents |= static_cast<int>( m.contentFlags );
	g->allContents = allContents;

	const size_t numModels = std::max<size_t>( 1u, world->models.size() );
	g->submodels.resize( numModels );
	for ( size_t i = 0; i < numModels; ++i )
	{
		SubModel &sub = g->submodels[i];
		std::memset( &sub, 0, sizeof( sub ) );
		int subContents = 0;
		if ( i < world->models.size() )
		{
			const auto &m = world->models[i];
			std::memcpy( sub.mins, m.mins, sizeof( sub.mins ) );
			std::memcpy( sub.maxs, m.maxs, sizeof( sub.maxs ) );
			sub.firstHull = m.firstBrush;
			sub.hullCount = m.brushCount;
			sub.firstMesh = m.firstColMesh;
			sub.meshCount = m.colMeshCount;
			subContents |= static_cast<int>( m.contents );
		}
		else
		{
			sub.firstHull = 0;
			sub.hullCount = static_cast<uint32_t>( g->hulls.size() );
			sub.firstMesh = 0;
			sub.meshCount = static_cast<uint32_t>( col.meshes.size() );
		}

		const uint32_t hullEnd = std::min<uint32_t>( sub.firstHull + sub.hullCount, static_cast<uint32_t>( g->hulls.size() ) );
		for ( uint32_t hi = sub.firstHull; hi < hullEnd; ++hi )
			subContents |= g->hulls[hi].contents;
		const uint32_t meshEnd = std::min<uint32_t>( sub.firstMesh + sub.meshCount, static_cast<uint32_t>( col.meshes.size() ) );
		for ( uint32_t mi = sub.firstMesh; mi < meshEnd; ++mi )
			subContents |= static_cast<int>( col.meshes[mi].contentFlags );
		sub.contents = subContents;
	}

	int maxArea = static_cast<int>( world->areas.areaCount );
	for ( const auto &cell : world->areas.cells )
	{
		if ( cell.area + 1 > maxArea )
			maxArea = cell.area + 1;
	}
	g->numAreas = std::max( 1, maxArea );

	if ( world->vis.numClusters > 0 && world->vis.rowBytes > 0 && !world->vis.bits.empty() )
	{
		g->numClusters = static_cast<int>( world->vis.numClusters );
		g->clusterBytes = static_cast<int>( world->vis.rowBytes );
		g->vised = true;
	}
	else
	{
		g->numClusters = 1;
		g->clusterBytes = 4;
		g->vised = false;
	}

	std::shared_ptr<const DfwGeometry> shared = std::move( g );
	{
		std::lock_guard<std::mutex> lock( cache.mtx );
		cache.world = world;
		cache.geom = shared;
	}
	return shared;
}

bool TraceBox( const float start[3],
			   const float mins[3],
			   const float maxs[3],
			   const float end[3],
			   const float boxMins[3],
			   const float boxMaxs[3],
			   const float boxOrigin[3],
			   const float *boxAngles,
			   int boxContents,
			   TraceResult &ioResult )
{
	float symMins[3], symMaxs[3], sAdj[3], eAdj[3];
	for ( int a = 0; a < 3; ++a )
	{
		const float offset = 0.5f * ( mins[a] + maxs[a] );
		symMins[a] = mins[a] - offset;
		symMaxs[a] = maxs[a] - offset;
		sAdj[a] = start[a] + offset;
		eAdj[a] = end[a] + offset;
	}

	const bool rot = HasNonZeroAngles( boxAngles );
	float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	if ( rot )
		AnglesToAxisRows( boxAngles, axis );

	float sLoc[3], eLoc[3];
	WorldToLocalPoint( sAdj, boxOrigin, axis, rot, sLoc );
	WorldToLocalPoint( eAdj, boxOrigin, axis, rot, eLoc );

	const float prevFrac = ioResult.fraction;
	CoreTraceWork tw;
	InitCoreTraceWork( tw, sLoc, eLoc, symMins, symMaxs, boxContents, prevFrac );
	TraceAabbBoxCore( boxMins, boxMaxs, boxContents, tw );

	if ( tw.result.allsolid )
	{
		ioResult.startsolid = true;
		ioResult.allsolid = true;
		ioResult.fraction = 0.0f;
		ioResult.contents = boxContents;
		return true;
	}
	if ( tw.result.startsolid )
		ioResult.startsolid = true;

	if ( tw.result.fraction < prevFrac )
	{
		ioResult.fraction = tw.result.fraction;
		float wn[3] = { tw.result.planeNormal[0], tw.result.planeNormal[1], tw.result.planeNormal[2] };
		if ( rot )
			LocalToWorldDir( tw.result.planeNormal, axis, wn );
		ioResult.planeNormal[0] = wn[0];
		ioResult.planeNormal[1] = wn[1];
		ioResult.planeNormal[2] = wn[2];
		ioResult.planeDist = tw.result.planeDist +
							 wn[0] * boxOrigin[0] + wn[1] * boxOrigin[1] + wn[2] * boxOrigin[2];
		ioResult.planeType = PlaneType( wn );
		ioResult.planeSignbits = PlaneSignbits( wn );
		ioResult.surfaceFlags = 0;
		ioResult.contents = boxContents;
		return true;
	}
	return false;
}

bool DfwClipInstance::LoadFromWorld( const std::shared_ptr<const dfw::World> &world )
{
	Clear();
	geom_ = BuildSharedGeometry( world );
	if ( !geom_ )
		return false;

	numAreas_ = geom_->numAreas;
	areaPortals_.assign( static_cast<size_t>( numAreas_ ) * static_cast<size_t>( numAreas_ ), 0 );
	areaManaged_.assign( static_cast<size_t>( numAreas_ ), 0u );
	areaFlood_.assign( static_cast<size_t>( numAreas_ ), 0 );
	RebuildAreaFlood();
	return true;
}

void DfwClipInstance::Clear()
{
	geom_.reset();
	numAreas_ = 0;
	areaPortals_.clear();
	areaManaged_.clear();
	areaFlood_.clear();
}

int DfwClipInstance::NumSubModels() const
{
	return ( geom_ && geom_->sourceWorld ) ? static_cast<int>( geom_->sourceWorld->models.size() ) : 0;
}

bool DfwClipInstance::SubModelBounds( int subModelIdx, float outMins[3], float outMaxs[3] ) const
{
	if ( !geom_ || !geom_->sourceWorld || subModelIdx < 0 ||
		 static_cast<size_t>( subModelIdx ) >= geom_->sourceWorld->models.size() )
	{
		outMins[0] = outMins[1] = outMins[2] = 0.0f;
		outMaxs[0] = outMaxs[1] = outMaxs[2] = 0.0f;
		return false;
	}
	const auto &m = geom_->submodels[static_cast<size_t>( subModelIdx )];
	for ( int a = 0; a < 3; ++a )
	{
		outMins[a] = m.mins[a];
		outMaxs[a] = m.maxs[a];
	}
	return true;
}

int DfwClipInstance::SubModelContents( int subModelIdx ) const
{
	if ( !geom_ || !geom_->sourceWorld || subModelIdx < 0 ||
		 static_cast<size_t>( subModelIdx ) >= geom_->sourceWorld->models.size() )
	{
		return 0;
	}
	return geom_->submodels[static_cast<size_t>( subModelIdx )].contents;
}

int DfwClipInstance::PointContents( const float p[3], int subModelIdx, const float *origin, const float *angles ) const
{
	if ( !geom_ || !geom_->sourceWorld || subModelIdx < 0 ||
		 static_cast<size_t>( subModelIdx ) >= geom_->sourceWorld->models.size() )
	{
		return 0;
	}

	float pt[3] = { p[0], p[1], p[2] };
	if ( origin )
	{
		const bool rot = HasNonZeroAngles( angles );
		float axis[3][3];
		if ( rot )
			AnglesToAxisRows( angles, axis );
		WorldToLocalPoint( p, origin, axis, rot, pt );
	}

	const auto &col = geom_->sourceWorld->collision;
	return PointContentsCore( geom_->hullPlanes.data(),
							  geom_->hulls.data(),
							  geom_->hulls.size(),
							  col.brushBvh,
							  col.brushOrder,
							  geom_->submodels.data(),
							  geom_->submodels.size(),
							  pt,
							  subModelIdx );
}

int DfwClipInstance::PointBrushNum( const float p[3] ) const
{
	if ( !geom_ || !geom_->sourceWorld || geom_->sourceWorld->models.empty() )
		return -1;
	const auto &m = geom_->submodels[0];
	const uint32_t end = std::min<uint32_t>( m.firstHull + m.hullCount, static_cast<uint32_t>( geom_->hulls.size() ) );
	for ( uint32_t hi = m.firstHull; hi < end; ++hi )
	{
		if ( PointInConvexHull( geom_->hullPlanes.data(), geom_->hulls[hi], p ) )
			return static_cast<int>( hi );
	}
	return -1;
}

bool DfwClipInstance::TraceSubModel( const float start[3],
									 const float mins[3],
									 const float maxs[3],
									 const float end[3],
									 int subModelIdx,
									 int contentMask,
									 const float *origin,
									 const float *angles,
									 TraceResult &ioResult ) const
{
	if ( !geom_ || !geom_->sourceWorld || subModelIdx < 0 ||
		 static_cast<size_t>( subModelIdx ) >= geom_->sourceWorld->models.size() )
	{
		return false;
	}

	// Center asymmetric sweep boxes before rotating into local submodel space.
	float symMins[3], symMaxs[3], sAdj[3], eAdj[3];
	for ( int a = 0; a < 3; ++a )
	{
		const float offset = 0.5f * ( mins[a] + maxs[a] );
		symMins[a] = mins[a] - offset;
		symMaxs[a] = maxs[a] - offset;
		sAdj[a] = start[a] + offset;
		eAdj[a] = end[a] + offset;
	}

	const bool hasOrigin = ( origin != nullptr );
	const bool rot = hasOrigin && HasNonZeroAngles( angles );
	float axis[3][3] = { { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
	float sLoc[3] = { sAdj[0], sAdj[1], sAdj[2] };
	float eLoc[3] = { eAdj[0], eAdj[1], eAdj[2] };
	if ( hasOrigin )
	{
		if ( rot )
			AnglesToAxisRows( angles, axis );
		WorldToLocalPoint( sAdj, origin, axis, rot, sLoc );
		WorldToLocalPoint( eAdj, origin, axis, rot, eLoc );
	}

	const float prevFrac = ioResult.fraction;
	CoreTraceWork tw;
	InitCoreTraceWork( tw, sLoc, eLoc, symMins, symMaxs, contentMask, prevFrac );

	const auto &col = geom_->sourceWorld->collision;
	const bool isPositionTest = ( sLoc[0] == eLoc[0] && sLoc[1] == eLoc[1] && sLoc[2] == eLoc[2] );
	if ( isPositionTest )
	{
		PositionTestCore( geom_->hullPlanes.data(),
						  geom_->hulls.data(),
						  geom_->hulls.size(),
						  col.brushBvh,
						  col.brushOrder,
						  col.meshes,
						  col.meshBvh,
						  col.meshOrder,
						  geom_->submodels.data(),
						  geom_->submodels.size(),
						  tw,
						  subModelIdx );
	}
	else
	{
		TraceCore( geom_->hullPlanes.data(),
				   geom_->hulls.data(),
				   geom_->hulls.size(),
				   col.brushBvh,
				   col.brushOrder,
				   col.meshes,
				   col.meshBvh,
				   col.meshOrder,
				   geom_->submodels.data(),
				   geom_->submodels.size(),
				   tw,
				   subModelIdx );
	}

	if ( tw.result.allsolid )
	{
		ioResult.startsolid = true;
		ioResult.allsolid = true;
		ioResult.fraction = 0.0f;
		ioResult.contents = tw.result.contents;
		return true;
	}
	if ( tw.result.startsolid )
		ioResult.startsolid = true;

	if ( tw.result.fraction < prevFrac )
	{
		ioResult.fraction = tw.result.fraction;
		float wn[3] = { tw.result.planeNormal[0], tw.result.planeNormal[1], tw.result.planeNormal[2] };
		if ( rot )
			LocalToWorldDir( tw.result.planeNormal, axis, wn );
		ioResult.planeNormal[0] = wn[0];
		ioResult.planeNormal[1] = wn[1];
		ioResult.planeNormal[2] = wn[2];
		ioResult.planeDist = tw.result.planeDist;
		if ( hasOrigin )
		{
			ioResult.planeDist += wn[0] * origin[0] + wn[1] * origin[1] + wn[2] * origin[2];
		}
		ioResult.planeType = PlaneType( wn );
		ioResult.planeSignbits = PlaneSignbits( wn );
		ioResult.surfaceFlags = tw.result.surfaceFlags;
		ioResult.contents = tw.result.contents;
		return true;
	}
	return false;
}

void DfwClipInstance::PointAreaCluster( const float p[3], int &outArea, int &outCluster ) const
{
	outArea = 0;
	outCluster = -1;
	if ( !geom_ || !geom_->sourceWorld || geom_->sourceWorld->areas.cells.empty() )
		return;

	const auto &areas = geom_->sourceWorld->areas;
	int bestIdx = -1;
	float bestVol = std::numeric_limits<float>::infinity();

	auto considerCell = [&]( uint32_t ci ) {
		if ( ci >= areas.cells.size() )
			return;
		const auto &c = areas.cells[ci];
		// Skip solid/invalid leaf AABBs so overlapping solid leaves never mask open rooms.
		if ( c.area < 0 || c.cluster < 0 || !PointInBox( p, c.mins, c.maxs ) )
			return;
		const float vol = ( c.maxs[0] - c.mins[0] ) *
						  ( c.maxs[1] - c.mins[1] ) *
						  ( c.maxs[2] - c.mins[2] );
		if ( vol < bestVol )
		{
			bestVol = vol;
			bestIdx = static_cast<int>( ci );
		}
	};

	if ( !areas.bvh.empty() )
	{
		TraversePointBvh( areas.bvh, areas.cellOrder, p, considerCell );
	}
	else
	{
		for ( uint32_t i = 0; i < areas.cells.size(); ++i )
			considerCell( i );
	}

	if ( bestIdx >= 0 )
	{
		outArea = areas.cells[static_cast<size_t>( bestIdx )].area;
		outCluster = areas.cells[static_cast<size_t>( bestIdx )].cluster;
	}
}

void DfwClipInstance::BoxAreas( const float mins[3], const float maxs[3], int &outArea1, int &outArea2 ) const
{
	outArea1 = -1;
	outArea2 = -1;
	if ( !geom_ || !geom_->sourceWorld || geom_->sourceWorld->areas.cells.empty() )
		return;

	const auto &areas = geom_->sourceWorld->areas;
	auto checkCell = [&]( uint32_t ci ) -> bool {
		if ( ci >= areas.cells.size() )
			return false;
		const auto &c = areas.cells[ci];
		if ( c.area < 0 || !BoxesOverlap( mins, maxs, c.mins, c.maxs ) )
			return false;
		if ( outArea1 < 0 )
			outArea1 = c.area;
		else if ( c.area != outArea1 )
		{
			outArea2 = c.area;
			return true;
		}
		return false;
	};

	if ( !areas.bvh.empty() )
	{
		TraverseBoxBvh( areas.bvh, areas.cellOrder, mins, maxs, checkCell );
		return;
	}

	for ( uint32_t i = 0; i < areas.cells.size(); ++i )
	{
		if ( checkCell( i ) )
			return;
	}
}

bool DfwClipInstance::InPVS( const float p1[3], const float p2[3], bool ignorePortals ) const
{
	if ( !geom_ || !geom_->sourceWorld )
		return true;
	int a1 = 0, c1 = -1, a2 = 0, c2 = -1;
	PointAreaCluster( p1, a1, c1 );
	PointAreaCluster( p2, a2, c2 );
	if ( !ignorePortals && !AreasConnected( a1, a2 ) )
		return false;
	const auto &vis = geom_->sourceWorld->vis;
	if ( vis.bits.empty() || vis.rowBytes == 0 || c1 < 0 || c2 < 0 ||
		 static_cast<uint32_t>( c1 ) >= vis.numClusters || static_cast<uint32_t>( c2 ) >= vis.numClusters )
	{
		return true;
	}
	const uint8_t *row = vis.bits.data() + static_cast<size_t>( c1 ) * static_cast<size_t>( vis.rowBytes );
	return ( row[c2 >> 3] & ( 1u << ( c2 & 7 ) ) ) != 0;
}

bool DfwClipInstance::BoxInPVS( const float viewOrg[3], const float mins[3], const float maxs[3] ) const
{
	if ( !geom_ || !geom_->sourceWorld )
		return true;
	const auto &areas = geom_->sourceWorld->areas;
	const auto &vis = geom_->sourceWorld->vis;
	if ( areas.cells.empty() || vis.bits.empty() || vis.rowBytes == 0 || vis.numClusters == 0 )
		return true;

	int viewArea = 0, viewCluster = -1;
	PointAreaCluster( viewOrg, viewArea, viewCluster );
	if ( viewCluster < 0 || static_cast<uint32_t>( viewCluster ) >= vis.numClusters )
		return true;

	const uint8_t *row = vis.bits.data() + static_cast<size_t>( viewCluster ) * static_cast<size_t>( vis.rowBytes );
	constexpr float kPad = 4.0f;
	const float qMin[3] = { mins[0] - kPad, mins[1] - kPad, mins[2] - kPad };
	const float qMax[3] = { maxs[0] + kPad, maxs[1] + kPad, maxs[2] + kPad };

	bool anyValidCell = false;
	auto checkCell = [&]( const dfw::AreaCell &c ) -> bool {
		if ( c.cluster < 0 || static_cast<uint32_t>( c.cluster ) >= vis.numClusters )
			return false;
		if ( !BoxesOverlap( qMin, qMax, c.mins, c.maxs ) )
			return false;
		anyValidCell = true;
		return ( row[c.cluster >> 3] & ( 1u << ( c.cluster & 7 ) ) ) != 0;
	};

	if ( !areas.bvh.empty() )
	{
		if ( TraverseBoxBvh( areas.bvh, areas.cellOrder, qMin, qMax, [&]( uint32_t ci ) {
			return ci < areas.cells.size() && checkCell( areas.cells[ci] );
		} ) )
			return true;
	}
	else
	{
		for ( const auto &c : areas.cells )
		{
			if ( checkCell( c ) )
				return true;
		}
	}
	// Stay conservative when an entity lies completely outside valid BSP leaves (void/skybox).
	return !anyValidCell;
}

void DfwClipInstance::RebuildAreaFlood()
{
	std::fill( areaFlood_.begin(), areaFlood_.end(), 0 );
	// Unmanaged areas (no portal registered yet) stay connected in flood group 1.
	int floodId = 1;
	for ( int i = 0; i < numAreas_; ++i )
	{
		if ( static_cast<size_t>( i ) < areaManaged_.size() && areaManaged_[static_cast<size_t>( i )] == 0u )
			areaFlood_[static_cast<size_t>( i )] = floodId;
	}
	for ( int i = 0; i < numAreas_; ++i )
	{
		if ( areaFlood_[static_cast<size_t>( i )] != 0 )
			continue;
		++floodId;
		std::queue<int> q;
		areaFlood_[static_cast<size_t>( i )] = floodId;
		q.push( i );
		while ( !q.empty() )
		{
			const int cur = q.front();
			q.pop();
			for ( int j = 0; j < numAreas_; ++j )
			{
				if ( areaFlood_[static_cast<size_t>( j )] == 0 &&
					 areaPortals_[static_cast<size_t>( cur ) * static_cast<size_t>( numAreas_ ) + static_cast<size_t>( j )] > 0 )
				{
					areaFlood_[static_cast<size_t>( j )] = floodId;
					q.push( j );
				}
			}
		}
	}
}

bool DfwClipInstance::AreasConnected( int area1, int area2 ) const
{
	if ( numAreas_ <= 1 || area1 == area2 )
		return true;
	if ( area1 < 0 || area2 < 0 || area1 >= numAreas_ || area2 >= numAreas_ )
		return true;
	return areaFlood_[static_cast<size_t>( area1 )] == areaFlood_[static_cast<size_t>( area2 )];
}

void DfwClipInstance::AdjustAreaPortalState( int area1, int area2, bool open )
{
	if ( area1 < 0 || area2 < 0 || area1 >= numAreas_ || area2 >= numAreas_ || area1 == area2 )
		return;
	areaManaged_[static_cast<size_t>( area1 )] = 1u;
	areaManaged_[static_cast<size_t>( area2 )] = 1u;
	int &c12 = areaPortals_[static_cast<size_t>( area1 ) * static_cast<size_t>( numAreas_ ) + static_cast<size_t>( area2 )];
	int &c21 = areaPortals_[static_cast<size_t>( area2 ) * static_cast<size_t>( numAreas_ ) + static_cast<size_t>( area1 )];
	if ( open )
	{
		++c12;
		++c21;
	}
	else if ( c12 > 0 )
	{
		--c12;
		--c21;
	}
	RebuildAreaFlood();
}

void DfwClipInstance::WriteAreaMask( const float viewOrg[3], uint8_t outMask[32] ) const
{
	// Quake3/DF3 renderer convention: bit == 0 means visible, bit == 1 means culled.
	std::memset( outMask, 0, 32 );
	if ( !geom_ || numAreas_ <= 1 || !viewOrg )
		return;
	int area = -1, cluster = -1;
	PointAreaCluster( viewOrg, area, cluster );
	if ( area < 0 || area >= numAreas_ )
		return;
	for ( int a = 0; a < numAreas_ && a < 256; ++a )
	{
		if ( !AreasConnected( area, a ) )
			outMask[a >> 3] |= static_cast<uint8_t>( 1u << ( a & 7 ) );
	}
}

} // namespace df3::cm

#ifdef DF3_ENGINE

// ============================================================================
// Engine CM_* adapter layer (shares all core math & cached DfwGeometry above)
// ============================================================================

namespace
{

void SyncFromEngineTraceWork( const traceWork_t *tw, CoreTraceWork &ctw )
{
	for ( int a = 0; a < 3; ++a )
	{
		ctw.start[a] = tw->start[a];
		ctw.end[a] = tw->end[a];
		ctw.size[0][a] = tw->size[0][a];
		ctw.size[1][a] = tw->size[1][a];
		ctw.bounds[0][a] = tw->bounds[0][a];
		ctw.bounds[1][a] = tw->bounds[1][a];
	}
	for ( int b = 0; b < 8; ++b )
	{
		ctw.offsets[b][0] = tw->offsets[b][0];
		ctw.offsets[b][1] = tw->offsets[b][1];
		ctw.offsets[b][2] = tw->offsets[b][2];
	}
	ctw.contents = tw->contents;
	ctw.isPoint = ( tw->isPoint != qfalse );
	ctw.result.allsolid = ( tw->trace.allsolid != qfalse );
	ctw.result.startsolid = ( tw->trace.startsolid != qfalse );
	ctw.result.fraction = tw->trace.fraction;
	ctw.result.planeNormal[0] = tw->trace.plane.normal[0];
	ctw.result.planeNormal[1] = tw->trace.plane.normal[1];
	ctw.result.planeNormal[2] = tw->trace.plane.normal[2];
	ctw.result.planeDist = tw->trace.plane.dist;
	ctw.result.planeType = tw->trace.plane.type;
	ctw.result.planeSignbits = tw->trace.plane.signbits;
	ctw.result.surfaceFlags = static_cast<uint32_t>( tw->trace.surfaceFlags );
	ctw.result.contents = tw->trace.contents;
	ctw.brushTraces = &c_brush_traces;
	ctw.patchTraces = &c_patch_traces;
}

void SyncToEngineTraceWork( const CoreTraceWork &ctw, traceWork_t *tw )
{
	tw->trace.allsolid = ctw.result.allsolid ? qtrue : qfalse;
	tw->trace.startsolid = ctw.result.startsolid ? qtrue : qfalse;
	tw->trace.fraction = ctw.result.fraction;
	VectorCopy( ctw.result.planeNormal, tw->trace.plane.normal );
	tw->trace.plane.dist = ctw.result.planeDist;
	tw->trace.plane.type = ctw.result.planeType;
	tw->trace.plane.signbits = ctw.result.planeSignbits;
	tw->trace.surfaceFlags = static_cast<int>( ctw.result.surfaceFlags );
	tw->trace.contents = ctw.result.contents;
}

} // namespace

qboolean CM_ResolveDfwPath( const char *mapName, char *outPath, int outSize )
{
	if ( !mapName || !mapName[0] || !outPath || outSize <= 0 )
		return qfalse;

	std::string s( mapName );
	for ( char &c : s )
		c = ( c == '\\' ) ? '/' : static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );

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
	if ( !CM_ResolveDfwPath( mapName, path, static_cast<int>( sizeof( path ) ) ) )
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
	if ( !CM_ResolveDfwPath( name, dfwPath, static_cast<int>( sizeof( dfwPath ) ) ) )
		return qfalse;

	void *rawBuf = nullptr;
	const int fileLen = FS_ReadFile( dfwPath, &rawBuf );
	if ( fileLen <= 0 || !rawBuf )
		return qfalse;

	std::string err;
	std::vector<std::string> warnings;
	const std::shared_ptr<const dfw::World> wPtr =
		dfw::ReadCached( static_cast<const uint8_t *>( rawBuf ), static_cast<size_t>( fileLen ), err, &warnings );
	FS_FreeFile( rawBuf );

	for ( const auto &warn : warnings )
		Com_Printf( "WARNING: %s: %s\n", dfwPath, warn.c_str() );

	if ( !wPtr )
	{
		Com_Error( ERR_DROP, "CM_LoadMap: %s: %s", dfwPath, err.c_str() );
		return qfalse;
	}

	const std::shared_ptr<const df3::cm::DfwGeometry> geom = df3::cm::BuildSharedGeometry( wPtr );
	if ( !geom )
		return qfalse;

	if ( geom->numAreas > MAX_MAP_AREAS )
	{
		Com_Error( ERR_DROP, "CM_TryLoadDfwMap: %s has %d areas (max %d)", dfwPath, geom->numAreas, MAX_MAP_AREAS );
		return qfalse;
	}

	const dfw::World &w = *wPtr;
	cm.Reset();

	cm.hullPlanes.resize( geom->hullPlanes.size() );
	for ( size_t i = 0; i < geom->hullPlanes.size(); ++i )
	{
		const auto &src = geom->hullPlanes[i];
		DfwHullPlane &dst = cm.hullPlanes[i];
		std::memcpy( dst.normal, src.normal, sizeof( dst.normal ) );
		dst.dist = src.dist;
		dst.surfaceFlags = src.surfaceFlags;
		dst.type = src.type;
		dst.signbits = src.signbits;
	}
	cm.hulls.resize( geom->hulls.size() );
	for ( size_t i = 0; i < geom->hulls.size(); ++i )
	{
		const auto &src = geom->hulls[i];
		DfwConvexHull &dst = cm.hulls[i];
		std::memcpy( dst.mins, src.mins, sizeof( dst.mins ) );
		std::memcpy( dst.maxs, src.maxs, sizeof( dst.maxs ) );
		dst.firstPlane = src.firstPlane;
		dst.planeCount = src.planeCount;
		dst.contents = src.contents;
	}
	cm.hullBvh = w.collision.brushBvh;
	cm.hullOrder = w.collision.brushOrder;
	cm.colMeshes = w.collision.meshes;
	cm.meshBvh = w.collision.meshBvh;
	cm.meshOrder = w.collision.meshOrder;
	cm.allContents = geom->allContents;

	cm.submodels.resize( geom->submodels.size() );
	for ( size_t i = 0; i < geom->submodels.size(); ++i )
	{
		const auto &src = geom->submodels[i];
		DfwSubModel &dst = cm.submodels[i];
		std::memcpy( dst.mins, src.mins, sizeof( dst.mins ) );
		std::memcpy( dst.maxs, src.maxs, sizeof( dst.maxs ) );
		dst.firstHull = src.firstHull;
		dst.hullCount = src.hullCount;
		dst.firstMesh = src.firstMesh;
		dst.meshCount = src.meshCount;
		dst.contents = src.contents;
	}

	cm.areaCells = w.areas.cells;
	cm.areaBvh = w.areas.bvh;
	cm.areaOrder = w.areas.cellOrder;
	if ( cm.areaCells.empty() )
	{
		dfw::AreaCell fallback{};
		fallback.area = 0;
		fallback.cluster = 0;
		cm.areaCells.push_back( fallback );
	}
	cm.numAreas = geom->numAreas;
	cm.areas.assign( static_cast<size_t>( cm.numAreas ), cArea_t{ 0, 0 } );
	cm.areaPortals.assign( static_cast<size_t>( cm.numAreas ) * static_cast<size_t>( cm.numAreas ), 0 );
	cm.floodvalid = 0;

	if ( geom->vised )
	{
		cm.numClusters = geom->numClusters;
		cm.clusterBytes = geom->clusterBytes;
		cm.vised = qtrue;
		cm.visibility = w.vis.bits;
	}
	else
	{
		cm.numClusters = 1;
		cm.clusterBytes = 4;
		cm.vised = qfalse;
		cm.visibility.assign( 4u, 0xFFu );
	}

	cm.entities = w.entityList;
	cm.entityString = w.entities;
	cm.loaded = qtrue;

	if ( checksum )
	{
		const uint64_t h = geom->geometryHash;
		*checksum = static_cast<unsigned int>( ( h ^ ( h >> 32 ) ) & 0xFFFFFFFFu );
	}

	Com_Printf( "CM_LoadMap: loaded %s (hulls=%u meshes=%u models=%u areas=%d, native BVH)\n",
				dfwPath,
				static_cast<unsigned>( cm.hulls.size() ),
				static_cast<unsigned>( cm.colMeshes.size() ),
				static_cast<unsigned>( cm.submodels.size() ),
				cm.numAreas );
	return qtrue;
}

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

	TraversePointBvh( cm.areaBvh, cm.areaOrder, p, [&]( uint32_t ci ) {
		if ( ci >= cm.areaCells.size() )
			return;
		const auto &cell = cm.areaCells[ci];
		if ( !PointInBox( p, cell.mins, cell.maxs ) )
			return;
		const float vol = ( cell.maxs[0] - cell.mins[0] ) *
						  ( cell.maxs[1] - cell.mins[1] ) *
						  ( cell.maxs[2] - cell.mins[2] );
		if ( vol < bestVol )
		{
			bestVol = vol;
			bestIdx = static_cast<int>( ci );
		}
	} );

	const auto &best = cm.areaCells[static_cast<size_t>( bestIdx )];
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

	TraverseBoxBvh( cm.areaBvh, cm.areaOrder, mins, maxs, [&]( uint32_t ci ) -> bool {
		if ( ci >= cm.areaCells.size() )
			return false;
		const auto &cell = cm.areaCells[ci];
		if ( !BoxesOverlap( mins, maxs, cell.mins, cell.maxs ) )
			return false;

		anyOverlap = true;
		if ( cell.cluster > lastClusterSeen )
			lastClusterSeen = cell.cluster;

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
		return false;
	} );

	if ( clusterOverflow )
	{
		if ( out->numClusters > 1 )
			std::sort( out->clusternums, out->clusternums + out->numClusters );
		out->lastCluster = lastClusterSeen;
	}

	return anyOverlap ? qtrue : qfalse;
}

int CM_DfwPointContents( const DfwClipWorld &cm, const vec3_t p, int localSubModel )
{
	if ( !cm.loaded )
		return 0;
	c_pointcontents++;
	return PointContentsCore( cm.hullPlanes.data(),
							  cm.hulls.data(),
							  cm.hulls.size(),
							  cm.hullBvh,
							  cm.hullOrder,
							  cm.submodels.data(),
							  cm.submodels.size(),
							  p,
							  localSubModel );
}

void CM_DfwPositionTest( const DfwClipWorld &cm, traceWork_t *tw, int localSubModel )
{
	if ( !cm.loaded || !tw )
		return;
	CoreTraceWork ctw;
	SyncFromEngineTraceWork( tw, ctw );
	PositionTestCore( cm.hullPlanes.data(),
					  cm.hulls.data(),
					  cm.hulls.size(),
					  cm.hullBvh,
					  cm.hullOrder,
					  cm.colMeshes,
					  cm.meshBvh,
					  cm.meshOrder,
					  cm.submodels.data(),
					  cm.submodels.size(),
					  ctw,
					  localSubModel );
	SyncToEngineTraceWork( ctw, tw );
}

void CM_DfwTrace( const DfwClipWorld &cm, traceWork_t *tw, int localSubModel )
{
	if ( !cm.loaded || !tw )
		return;
	CoreTraceWork ctw;
	SyncFromEngineTraceWork( tw, ctw );
	TraceCore( cm.hullPlanes.data(),
			   cm.hulls.data(),
			   cm.hulls.size(),
			   cm.hullBvh,
			   cm.hullOrder,
			   cm.colMeshes,
			   cm.meshBvh,
			   cm.meshOrder,
			   cm.submodels.data(),
			   cm.submodels.size(),
			   ctw,
			   localSubModel );
	SyncToEngineTraceWork( ctw, tw );
}

int CM_DfwPointContentsTempBox( const DfwTempBox &box, const vec3_t p )
{
	c_pointcontents++;
	return PointInBox( p, box.mins, box.maxs ) ? CONTENTS_BODY : 0;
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
	CoreTraceWork ctw;
	SyncFromEngineTraceWork( tw, ctw );
	TraceAabbBoxCore( box.mins, box.maxs, CONTENTS_BODY, ctw );
	SyncToEngineTraceWork( ctw, tw );
}

void CM_DfwVisibleBounds( DfwClipWorld &cm, int area, int cluster, qboolean noAreas, cmVisBounds_t *out )
{
	if ( !out )
		return;
	std::memset( out, 0, sizeof( *out ) );

	if ( !cm.loaded || cm.areaCells.empty() )
		return;

	for ( int i = 0; i < DfwClipWorld::kVisBoundsCacheSlots; ++i )
	{
		const auto &entry = cm.visBoundsCache[i];
		if ( entry.valid &&
			 entry.area == area &&
			 entry.cluster == cluster &&
			 entry.floodvalid == cm.floodvalid &&
			 entry.noAreas == noAreas )
		{
			*out = entry.bounds;
			return;
		}
	}

	const bool checkPvs = ( cm.vised != qfalse ) &&
		( cluster >= 0 && cluster < cm.numClusters ) &&
		!cm.visibility.empty() &&
		( cm.clusterBytes > 0 );
	const byte *pvsRow = checkPvs
		? ( cm.visibility.data() + static_cast<size_t>( cluster ) * static_cast<size_t>( cm.clusterBytes ) )
		: nullptr;

	const bool checkArea = ( !noAreas ) &&
		( area >= 0 && area < cm.numAreas ) &&
		( static_cast<int>( cm.areas.size() ) >= cm.numAreas );
	const int clientFlood = checkArea ? cm.areas[static_cast<size_t>( area )].floodnum : 0;

	cmVisBounds_t res;
	std::memset( &res, 0, sizeof( res ) );
	res.hasPvs = checkPvs ? qtrue : qfalse;
	res.pvsEmpty = checkPvs ? qtrue : qfalse;
	res.hasArea = checkArea ? qtrue : qfalse;
	res.areaEmpty = checkArea ? qtrue : qfalse;

	for ( int a = 0; a < 3; ++a )
	{
		res.pvsMins[a] = 1e30f;
		res.pvsMaxs[a] = -1e30f;
		res.areaMins[a] = 1e30f;
		res.areaMaxs[a] = -1e30f;
	}

	if ( checkPvs || checkArea )
	{
		for ( const dfw::AreaCell &cell : cm.areaCells )
		{
			if ( checkPvs && cell.cluster >= 0 && cell.cluster < cm.numClusters )
			{
				const int byteIdx = cell.cluster >> 3;
				if ( byteIdx < cm.clusterBytes && ( pvsRow[byteIdx] & ( 1 << ( cell.cluster & 7 ) ) ) )
				{
					res.pvsEmpty = qfalse;
					for ( int a = 0; a < 3; ++a )
					{
						if ( cell.mins[a] < res.pvsMins[a] ) res.pvsMins[a] = cell.mins[a];
						if ( cell.maxs[a] > res.pvsMaxs[a] ) res.pvsMaxs[a] = cell.maxs[a];
					}
				}
			}
			if ( checkArea && cell.area >= 0 && cell.area < cm.numAreas )
			{
				if ( cm.areas[static_cast<size_t>( cell.area )].floodnum == clientFlood )
				{
					res.areaEmpty = qfalse;
					for ( int a = 0; a < 3; ++a )
					{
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

#endif // DF3_ENGINE
