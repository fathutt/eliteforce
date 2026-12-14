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
#include <map>
#include <string>
#include <utility>
#include <vector>

struct dfwClipData_s
{
	uint64_t geometryHash = 0;
	std::vector<dfw::AreaCell> areaCells;
	std::vector<dfw::BvhNode> areaBvh;
	std::vector<uint32_t> areaOrder;

	std::vector<dfw::BvhNode> brushBvh;
	std::vector<uint32_t> brushOrder;

	std::vector<dfw::ColMesh> colMeshes;
	std::vector<dfw::BvhNode> meshBvh;
	std::vector<uint32_t> meshOrder;
};

// Defined in cm_trace.cpp
extern void CM_TraceThroughBrush( traceWork_t *tw, cbrush_t *brush );
extern void CM_TestBoxInBrush( traceWork_t *tw, cbrush_t *brush );

static constexpr int kBoxBrushes = 1;
static constexpr int kBoxSides   = 6;
static constexpr int kBoxPlanes  = 12;

namespace
{

inline int PlaneSignbits( const vec3_t n )
{
	int bits = 0;
	if ( n[0] < 0.0f ) bits |= 1;
	if ( n[1] < 0.0f ) bits |= 2;
	if ( n[2] < 0.0f ) bits |= 4;
	return bits;
}

inline bool PointInBox( const vec3_t p, const float mins[3], const float maxs[3] )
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

struct ConvexPlane
{
	float normal[3];
	float dist;
	int signbits;
};

int BuildTriBevelPlanes( const float v0[3], const float v1[3], const float v2[3], ConvexPlane planes[11] )
{
	float e1[3], e2[3], n[3];
	VectorSubtract( v1, v0, e1 );
	VectorSubtract( v2, v0, e2 );
	// Q3 CW winding: cross(e2, e1) points outward.
	CrossProduct( e2, e1, n );
	const float nLen = VectorNormalize( n );
	if ( nLen < 1e-6f )
		return 0;

	int np = 0;
	auto pushPlane = [&]( float nx, float ny, float nz, float d ) {
		ConvexPlane& pl = planes[np++];
		pl.normal[0] = nx;
		pl.normal[1] = ny;
		pl.normal[2] = nz;
		pl.dist = d;
		pl.signbits = PlaneSignbits( pl.normal );
	};

	const float dFront = DotProduct( n, v0 );
	// Front & back slab (thin 0.5u slab prevents grazing numerical pass-through).
	pushPlane( n[0], n[1], n[2], dFront );
	pushPlane( -n[0], -n[1], -n[2], -dFront + 0.5f );

	// 6 axial bevels of the triangle AABB.
	float tMin[3], tMax[3];
	for ( int a = 0; a < 3; ++a )
	{
		tMin[a] = std::min( v0[a], std::min( v1[a], v2[a] ) );
		tMax[a] = std::max( v0[a], std::max( v1[a], v2[a] ) );
	}
	pushPlane( -1, 0, 0, -tMin[0] );
	pushPlane(  1, 0, 0,  tMax[0] );
	pushPlane( 0, -1, 0, -tMin[1] );
	pushPlane( 0,  1, 0,  tMax[1] );
	pushPlane( 0, 0, -1, -tMin[2] );
	pushPlane( 0, 0,  1,  tMax[2] );

	// 3 outward edge bevel planes perpendicular to triangle plane.
	const float* verts[3] = { v0, v1, v2 };
	for ( int e = 0; e < 3; ++e )
	{
		const float* a = verts[e];
		const float* b = verts[(e + 1) % 3];
		const float* opp = verts[(e + 2) % 3];
		float edge[3], en[3];
		VectorSubtract( b, a, edge );
		CrossProduct( edge, n, en );
		if ( VectorNormalize( en ) < 1e-6f )
			continue;
		float ed = DotProduct( en, a );
		// Flip if opposite vertex is on the positive (outside) side.
		if ( DotProduct( en, opp ) > ed )
		{
			en[0] = -en[0];
			en[1] = -en[1];
			en[2] = -en[2];
			ed = -ed;
		}
		pushPlane( en[0], en[1], en[2], ed );
	}
	return np;
}

void TraceThroughTriPrism( traceWork_t *tw,
						   const float v0[3],
						   const float v1[3],
						   const float v2[3],
						   uint32_t contentFlags,
						   uint32_t surfaceFlags )
{
	ConvexPlane planes[11];
	const int np = BuildTriBevelPlanes( v0, v1, v2, planes );
	if ( np == 0 )
		return;

	float enterFrac = -1.0f;
	float leaveFrac = 1.0f;
	const ConvexPlane* clipPlane = nullptr;
	bool getout = false;
	bool startout = false;

	for ( int i = 0; i < np; ++i )
	{
		const ConvexPlane& pl = planes[i];
		const float dist = pl.dist - DotProduct( tw->offsets[pl.signbits], pl.normal );
		const float d1 = DotProduct( tw->start, pl.normal ) - dist;
		const float d2 = DotProduct( tw->end, pl.normal ) - dist;

		if ( d2 > 0.0f )
			getout = true;
		if ( d1 > 0.0f )
			startout = true;

		if ( d1 > 0.0f && ( d2 >= SURFACE_CLIP_EPSILON || d2 >= d1 ) )
			return;
		if ( d1 <= 0.0f && d2 <= 0.0f )
			continue;

		if ( d1 > d2 )
		{
			float f = ( d1 - (float)SURFACE_CLIP_EPSILON ) / ( d1 - d2 );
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
			const float f = ( d1 + (float)SURFACE_CLIP_EPSILON ) / ( d1 - d2 );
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
			tw->trace.contents = (int)contentFlags;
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
			tw->trace.plane.type = PlaneTypeForNormal( tw->trace.plane.normal );
			tw->trace.plane.signbits = (byte)clipPlane->signbits;
		}
		tw->trace.surfaceFlags = (int)surfaceFlags;
		tw->trace.contents = (int)contentFlags;
	}
}

void TestBoxInTriPrism( traceWork_t *tw,
						const float v0[3],
						const float v1[3],
						const float v2[3],
						uint32_t contentFlags )
{
	ConvexPlane planes[11];
	const int np = BuildTriBevelPlanes( v0, v1, v2, planes );
	if ( np == 0 )
		return;
	for ( int i = 0; i < np; ++i )
	{
		const ConvexPlane& pl = planes[i];
		const float dist = pl.dist - DotProduct( tw->offsets[pl.signbits], pl.normal );
		if ( DotProduct( tw->start, pl.normal ) - dist > 0.0f )
			return;
	}
	tw->trace.startsolid = tw->trace.allsolid = qtrue;
	tw->trace.fraction = 0.0f;
	tw->trace.contents = (int)contentFlags;
}

struct SweptRay
{
	float start[3];
	float dir[3];
	float invDir[3];
	float pad[3];
	bool axisZero[3];
};

static inline SweptRay MakeSweptRay( const traceWork_t *tw, float extraPad )
{
	SweptRay r;
	for ( int i = 0; i < 3; ++i )
	{
		r.start[i] = tw->start[i];
		r.dir[i] = tw->end[i] - tw->start[i];
		const float halfExt = std::max( std::fabs( tw->size[0][i] ), std::fabs( tw->size[1][i] ) );
		r.pad[i] = halfExt + extraPad;
		if ( std::fabs( r.dir[i] ) < 1e-8f )
		{
			r.axisZero[i] = true;
			r.invDir[i] = 0.0f;
		}
		else
		{
			r.axisZero[i] = false;
			r.invDir[i] = 1.0f / r.dir[i];
		}
	}
	return r;
}

static inline bool RayHitsBox( const SweptRay &r,
							   const float bmin[3],
							   const float bmax[3],
							   float maxT,
							   float &outTEnter )
{
	float tmin = 0.0f;
	float tmax = maxT;
	for ( int i = 0; i < 3; ++i )
	{
		const float lo = bmin[i] - r.pad[i];
		const float hi = bmax[i] + r.pad[i];
		if ( r.axisZero[i] )
		{
			if ( r.start[i] < lo || r.start[i] > hi )
				return false;
		}
		else
		{
			float t0 = ( lo - r.start[i] ) * r.invDir[i];
			float t1 = ( hi - r.start[i] ) * r.invDir[i];
			if ( t0 > t1 )
				std::swap( t0, t1 );
			if ( t0 > tmin )
				tmin = t0;
			if ( t1 < tmax )
				tmax = t1;
			if ( tmin > tmax )
				return false;
		}
	}
	outTEnter = tmin;
	return true;
}

void TraceThroughColMesh( traceWork_t *tw, const dfw::ColMesh& cm, bool posTest, const SweptRay *ray = nullptr )
{
	if ( !( cm.contentFlags & (uint32_t)tw->contents ) )
		return;
	if ( cm.triBvh.empty() )
		return;
	float rootT = 0.0f;
	if ( ray )
	{
		if ( !RayHitsBox( *ray, cm.mins, cm.maxs, tw->trace.fraction, rootT ) )
			return;
	}
	else
	{
		if ( !BoxesOverlap( tw->bounds[0], tw->bounds[1], cm.mins, cm.maxs ) )
			return;
	}

	struct StackEntry { uint32_t idx; float tEnter; };
	StackEntry stack[128];
	uint32_t sp = 0;
	stack[sp++] = { 0u, rootT };
	while ( sp > 0 )
	{
		const StackEntry cur = stack[--sp];
		if ( ray && cur.tEnter > tw->trace.fraction )
			continue;
		const dfw::BvhNode& node = cm.triBvh[cur.idx];
		if ( !ray && !BoxesOverlap( tw->bounds[0], tw->bounds[1], node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t tri = cm.triOrder[first + i];
				const uint32_t i0 = cm.indices[(size_t)tri * 3 + 0];
				const uint32_t i1 = cm.indices[(size_t)tri * 3 + 1];
				const uint32_t i2 = cm.indices[(size_t)tri * 3 + 2];
				const float* v0 = &cm.vertices[(size_t)i0 * 3];
				const float* v1 = &cm.vertices[(size_t)i1 * 3];
				const float* v2 = &cm.vertices[(size_t)i2 * 3];
				if ( posTest )
				{
					TestBoxInTriPrism( tw, v0, v1, v2, cm.contentFlags );
					if ( tw->trace.allsolid )
						return;
				}
				else
				{
					if ( ray )
					{
						float tmin[3] = {
							std::min( v0[0], std::min( v1[0], v2[0] ) ),
							std::min( v0[1], std::min( v1[1], v2[1] ) ),
							std::min( v0[2], std::min( v1[2], v2[2] ) )
						};
						float tmax[3] = {
							std::max( v0[0], std::max( v1[0], v2[0] ) ),
							std::max( v0[1], std::max( v1[1], v2[1] ) ),
							std::max( v0[2], std::max( v1[2], v2[2] ) )
						};
						float triT = 0.0f;
						if ( !RayHitsBox( *ray, tmin, tmax, tw->trace.fraction, triT ) )
							continue;
					}
					TraceThroughTriPrism( tw, v0, v1, v2, cm.contentFlags, cm.surfaceFlags );
					if ( !tw->trace.fraction )
						return;
				}
			}
		}
		else if ( sp + 2 <= 128 )
		{
			const uint32_t lIdx = (uint32_t)node.left;
			const uint32_t rIdx = (uint32_t)node.right;
			if ( ray )
			{
				float tL = 0.0f, tR = 0.0f;
				const bool hitL = RayHitsBox( *ray, cm.triBvh[lIdx].mins, cm.triBvh[lIdx].maxs, tw->trace.fraction, tL );
				const bool hitR = RayHitsBox( *ray, cm.triBvh[rIdx].mins, cm.triBvh[rIdx].maxs, tw->trace.fraction, tR );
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
			else
			{
				stack[sp++] = { rIdx, 0.0f };
				stack[sp++] = { lIdx, 0.0f };
			}
		}
	}
}

bool PointInBrush( const vec3_t p, const cbrush_t& b )
{
	if ( !b.numsides )
		return false;
	if ( p[0] < b.bounds[0][0] || p[0] > b.bounds[1][0] ||
		 p[1] < b.bounds[0][1] || p[1] > b.bounds[1][1] ||
		 p[2] < b.bounds[0][2] || p[2] > b.bounds[1][2] )
		return false;
	for ( int i = 0; i < b.numsides; ++i )
	{
		const cplane_t* pl = b.sides[i].plane;
		if ( DotProduct( p, pl->normal ) > pl->dist )
			return false;
	}
	return true;
}

} // namespace

qboolean CM_ResolveDfwPath( const char *mapName, char *outPath, int outSize )
{
	if ( !mapName || !mapName[0] || !outPath || outSize <= 0 )
		return qfalse;

	std::string s( mapName );
	for ( char& c : s )
		c = ( c == '\\' ) ? '/' : (char)std::tolower( (unsigned char)c );

	// Strip leading "maps/" or "level/" prefix.
	if ( s.rfind( "maps/", 0 ) == 0 )
		s.erase( 0, 5 );
	else if ( s.rfind( "level/", 0 ) == 0 )
		s.erase( 0, 6 );

	// Strip trailing ".bsp" or ".dfw".
	if ( s.size() > 4 && ( s.compare( s.size() - 4, 4, ".bsp" ) == 0 ||
						   s.compare( s.size() - 4, 4, ".dfw" ) == 0 ) )
	{
		s.resize( s.size() - 4 );
	}
	if ( s.empty() )
		return qfalse;

	Com_sprintf( outPath, outSize, "level/%s.dfw", s.c_str() );
	return qtrue;
}

qboolean CM_HasDfwMap( const char *mapName )
{
	char dfwPath[MAX_QPATH];
	if ( !CM_ResolveDfwPath( mapName, dfwPath, sizeof( dfwPath ) ) )
		return qfalse;
	return ( FS_ReadFile( dfwPath, NULL ) > 0 ) ? qtrue : qfalse;
}

void CM_FreeDfwData( clipMap_t &cm )
{
	if ( cm.dfw )
	{
		delete cm.dfw;
		cm.dfw = nullptr;
	}
}

int CM_DfwOrContents( const clipMap_t &cm )
{
	int mask = 0;
	for ( int bi = 0; bi < cm.numBrushes; ++bi )
		mask |= cm.brushes[bi].contents;
	if ( cm.dfw )
	{
		for ( const auto &mesh : cm.dfw->colMeshes )
			mask |= (int)mesh.contentFlags;
	}
	return mask;
}

int CM_DfwModelColMeshContents( const clipMap_t &cm, const cLeaf_t &leaf )
{
	if ( !cm.dfw || leaf.numLeafSurfaces <= 0 || leaf.firstLeafSurface < 0 )
		return 0;
	int mask = 0;
	const size_t first = (size_t)leaf.firstLeafSurface;
	for ( int i = 0; i < leaf.numLeafSurfaces; ++i )
	{
		const size_t mi = first + (size_t)i;
		if ( mi < cm.dfw->colMeshes.size() )
			mask |= (int)cm.dfw->colMeshes[mi].contentFlags;
	}
	return mask;
}

qboolean CM_TryLoadDfwMap( const char *name, clipMap_t &cm, unsigned int *checksum )
{
	char dfwPath[MAX_QPATH];
	if ( !CM_ResolveDfwPath( name, dfwPath, sizeof( dfwPath ) ) )
		return qfalse;

	void *rawBuf = nullptr;
	const int fileLen = FS_ReadFile( dfwPath, &rawBuf );
	if ( fileLen <= 0 || !rawBuf )
		return qfalse;

	dfw::World w;
	std::string err;
	std::vector<std::string> warnings;
	const bool ok = dfw::ReadBytes( static_cast<const uint8_t *>( rawBuf ), (size_t)fileLen, w, err, &warnings );
	FS_FreeFile( rawBuf );

	for ( const auto& warn : warnings )
		Com_Printf( S_COLOR_YELLOW "WARNING: %s: %s\n", dfwPath, warn.c_str() );

	if ( !ok )
	{
		Com_Error( ERR_DROP, "CM_LoadMap: %s: %s", dfwPath, err.c_str() );
		return qfalse;
	}

	// 1. Shaders (plus deduplicated per-side surfaceFlags overrides when a brushSide
	//    specifies surfaceFlags differing from its base material, GEO-09).
	struct ShaderRec
	{
		std::string name;
		int surfaceFlags;
		int contentFlags;
	};
	std::vector<ShaderRec> shaderList;
	shaderList.reserve( w.materials.size() );
	for ( const auto &mat : w.materials )
		shaderList.push_back( { mat.name, (int)mat.surfaceFlags, (int)mat.contentFlags } );

	std::vector<int> sideShaderNum( w.collision.brushSides.size(), 0 );
	std::map<std::pair<uint32_t, uint32_t>, int> sideOverrideMap;
	for ( size_t i = 0; i < w.collision.brushSides.size(); ++i )
	{
		const auto &bs = w.collision.brushSides[i];
		const uint32_t baseIdx = ( bs.materialIdx < (uint32_t)w.materials.size() ) ? bs.materialIdx : 0u;
		if ( w.materials.empty() )
		{
			if ( bs.surfaceFlags != 0 )
			{
				const auto key = std::make_pair( 0u, bs.surfaceFlags );
				auto it = sideOverrideMap.find( key );
				if ( it == sideOverrideMap.end() )
				{
					const int idx = (int)shaderList.size();
					shaderList.push_back( { "default", (int)bs.surfaceFlags, 0 } );
					sideOverrideMap.emplace( key, idx );
					sideShaderNum[i] = idx;
				}
				else
				{
					sideShaderNum[i] = it->second;
				}
			}
			continue;
		}
		if ( bs.surfaceFlags != w.materials[baseIdx].surfaceFlags )
		{
			const auto key = std::make_pair( baseIdx, bs.surfaceFlags );
			auto it = sideOverrideMap.find( key );
			if ( it == sideOverrideMap.end() )
			{
				const int idx = (int)shaderList.size();
				shaderList.push_back(
					{ w.materials[baseIdx].name, (int)bs.surfaceFlags, (int)w.materials[baseIdx].contentFlags } );
				sideOverrideMap.emplace( key, idx );
				sideShaderNum[i] = idx;
			}
			else
			{
				sideShaderNum[i] = it->second;
			}
		}
		else
		{
			sideShaderNum[i] = (int)baseIdx;
		}
	}

	cm.numShaders = (int)shaderList.size();
	// +1 headroom for CM_InitBoxHull BOX_SIDES pointing at cm.shaders[cm.numShaders] (matches CMod_LoadShaders).
	cm.shaders = (CCMShader *)Z_Malloc( ( 1 + std::max( 1, cm.numShaders ) ) * sizeof( CCMShader ), TAG_BSP, qtrue );
	for ( int i = 0; i < cm.numShaders; ++i )
	{
		Q_strncpyz( cm.shaders[i].shader, shaderList[(size_t)i].name.c_str(), sizeof( cm.shaders[i].shader ) );
		cm.shaders[i].surfaceFlags = shaderList[(size_t)i].surfaceFlags;
		cm.shaders[i].contentFlags = shaderList[(size_t)i].contentFlags;
	}

	// 2. Planes (plus BOX_PLANES headroom for CM_InitBoxHull)
	cm.numPlanes = (int)w.collision.planes.size();
	cm.planes = (cplane_t *)Z_Malloc( ( kBoxPlanes + std::max( 1, cm.numPlanes ) ) * sizeof( cplane_t ), TAG_BSP, qtrue );
	for ( int i = 0; i < cm.numPlanes; ++i )
	{
		const auto& pl = w.collision.planes[(size_t)i];
		VectorCopy( pl.normal, cm.planes[i].normal );
		cm.planes[i].dist = pl.dist;
		cm.planes[i].type = PlaneTypeForNormal( cm.planes[i].normal );
		cm.planes[i].signbits = (byte)PlaneSignbits( cm.planes[i].normal );
	}

	// 3. BrushSides (plus BOX_SIDES headroom)
	cm.numBrushSides = (int)w.collision.brushSides.size();
	cm.brushsides =
		(cbrushside_t *)Z_Malloc( ( kBoxSides + std::max( 1, cm.numBrushSides ) ) * sizeof( cbrushside_t ), TAG_BSP, qtrue );
	for ( int i = 0; i < cm.numBrushSides; ++i )
	{
		const auto& bs = w.collision.brushSides[(size_t)i];
		cm.brushsides[i].plane = &cm.planes[bs.planeNum];
		cm.brushsides[i].shaderNum = sideShaderNum[(size_t)i];
	}

	// 4. Brushes (plus BOX_BRUSHES headroom)
	cm.numBrushes = (int)w.collision.brushes.size();
	cm.brushes = (cbrush_t *)Z_Malloc( ( kBoxBrushes + std::max( 1, cm.numBrushes ) ) * sizeof( cbrush_t ), TAG_BSP, qtrue );
	for ( int i = 0; i < cm.numBrushes; ++i )
	{
		const auto& b = w.collision.brushes[(size_t)i];
		cm.brushes[i].sides = cm.brushsides + b.firstSide;
		cm.brushes[i].numsides = (unsigned short)std::min<uint32_t>( b.sideCount, 65535u );
		cm.brushes[i].contents = (int)b.contentFlags;
		cm.brushes[i].shaderNum = ( b.sideCount > 0 ) ? cm.brushsides[b.firstSide].shaderNum : 0;
		VectorCopy( b.mins, cm.brushes[i].bounds[0] );
		VectorCopy( b.maxs, cm.brushes[i].bounds[1] );
	}

	// 5. Leafbrushes: linear identity array [0..numBrushes-1] + BOX_BRUSHES headroom
	cm.numLeafBrushes = cm.numBrushes;
	cm.leafbrushes =
		(int *)Z_Malloc( ( kBoxBrushes + std::max( 1, cm.numLeafBrushes ) ) * sizeof( int ), TAG_BSP, qtrue );
	for ( int i = 0; i < cm.numLeafBrushes; ++i )
		cm.leafbrushes[i] = i;

	// 6. Leafs (1 per AreaCell, or 1 default leaf if empty)
	const int numCells = (int)w.areas.cells.size();
	cm.numLeafs = std::max( 1, numCells );
	cm.leafs = (cLeaf_t *)Z_Malloc( cm.numLeafs * sizeof( cLeaf_t ), TAG_BSP, qtrue );
	cm.numAreas = std::max( 1, (int)w.areas.areaCount );
	cm.numClusters = std::max( 1, (int)w.vis.numClusters );
	if ( numCells > 0 )
	{
		for ( int i = 0; i < numCells; ++i )
		{
			cm.leafs[i].area = w.areas.cells[(size_t)i].area;
			cm.leafs[i].cluster = w.areas.cells[(size_t)i].cluster;
			if ( cm.leafs[i].area >= cm.numAreas )
				cm.numAreas = cm.leafs[i].area + 1;
			if ( cm.leafs[i].cluster >= cm.numClusters )
				cm.numClusters = cm.leafs[i].cluster + 1;
		}
	}
	else
	{
		cm.leafs[0].area = 0;
		cm.leafs[0].cluster = 0;
	}
	if ( cm.numAreas > MAX_MAP_AREAS )
	{
		Com_Error( ERR_DROP, "CM_LoadMap: %s has %i areas (max %i)", dfwPath, cm.numAreas, MAX_MAP_AREAS );
		return qfalse;
	}
	cm.areas = (cArea_t *)Z_Malloc( cm.numAreas * sizeof( cArea_t ), TAG_BSP, qtrue );
	cm.areaPortals = (int *)Z_Malloc( cm.numAreas * cm.numAreas * sizeof( int ), TAG_BSP, qtrue );

	// 7. Submodels (*0..*N)
	cm.numSubModels = std::max( 1, (int)w.models.size() );
	cm.cmodels = (cmodel_t *)Z_Malloc( cm.numSubModels * sizeof( cmodel_t ), TAG_BSP, qtrue );
	for ( int i = 0; i < (int)w.models.size(); ++i )
	{
		const auto& m = w.models[(size_t)i];
		VectorCopy( m.mins, cm.cmodels[i].mins );
		VectorCopy( m.maxs, cm.cmodels[i].maxs );
		cm.cmodels[i].leaf.firstLeafBrush = (ptrdiff_t)m.firstBrush;
		cm.cmodels[i].leaf.numLeafBrushes = (int)m.brushCount;
		cm.cmodels[i].leaf.firstLeafSurface = (ptrdiff_t)m.firstColMesh;
		cm.cmodels[i].leaf.numLeafSurfaces = (int)m.colMeshCount;
	}

	// 8. Visibility
	if ( w.vis.numClusters > 0 && w.vis.rowBytes > 0 && !w.vis.bits.empty() )
	{
		cm.numClusters = (int)w.vis.numClusters;
		cm.clusterBytes = (int)w.vis.rowBytes;
		cm.visibility = (byte *)Z_Malloc( w.vis.bits.size(), TAG_BSP, qfalse );
		std::memcpy( cm.visibility, w.vis.bits.data(), w.vis.bits.size() );
		cm.vised = qtrue;
	}
	else
	{
		cm.clusterBytes = ( cm.numClusters + 31 ) & ~31;
		cm.clusterBytes >>= 3;
		if ( cm.clusterBytes < 1 )
			cm.clusterBytes = 1;
		cm.visibility = (byte *)Z_Malloc( cm.clusterBytes, TAG_BSP, qfalse );
		std::memset( cm.visibility, 255, cm.clusterBytes );
		cm.vised = qfalse;
	}

	// 9. Entity string (check optional sidecar .ent override just like CMod_LoadEntityString)
	cm.numEntityChars = (int)w.entities.size() + 1;
	cm.entityString = (char *)Z_Malloc( cm.numEntityChars, TAG_BSP, qfalse );
	if ( !w.entities.empty() )
		std::memcpy( cm.entityString, w.entities.data(), w.entities.size() );
	cm.entityString[w.entities.size()] = '\0';

	// 10. Store BVHs & ColMeshes in cm.dfw (zero BSP nodes, zero cm_patch!).
	auto *dfwData = new dfwClipData_s();
	dfwData->geometryHash = w.info.geometryHash;
	dfwData->areaCells = std::move( w.areas.cells );
	dfwData->areaBvh = std::move( w.areas.bvh );
	dfwData->areaOrder = std::move( w.areas.cellOrder );
	dfwData->brushBvh = std::move( w.collision.brushBvh );
	dfwData->brushOrder = std::move( w.collision.brushOrder );
	dfwData->colMeshes = std::move( w.collision.meshes );
	dfwData->meshBvh = std::move( w.collision.meshBvh );
	dfwData->meshOrder = std::move( w.collision.meshOrder );
	cm.dfw = dfwData;

	// Checksum: preserve retail navChecksum if present (for D1 .navNEW transition),
	// otherwise deterministic 32-bit fold of geometryHash.
	if ( checksum )
	{
		*checksum = ( w.info.navChecksum != 0 )
						? (unsigned int)w.info.navChecksum
						: (unsigned int)( (uint32_t)( w.info.geometryHash ^ ( w.info.geometryHash >> 32 ) ) );
	}

	Com_Printf( "CM_LoadMap: loaded %s (models=%i brushes=%i colMeshes=%i areas=%i clusters=%i)\n",
				dfwPath, cm.numSubModels, cm.numBrushes, (int)dfwData->colMeshes.size(), cm.numAreas, cm.numClusters );
	return qtrue;
}

int CM_DfwPointLeafnum( const clipMap_t &cm, const vec3_t p )
{
	const dfwClipData_s *d = cm.dfw;
	if ( !d || d->areaBvh.empty() || d->areaCells.empty() )
		return 0;

	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0;
	int bestLeaf = 0;
	float bestVol = 1e30f;

	while ( sp > 0 )
	{
		const dfw::BvhNode& node = d->areaBvh[stack[--sp]];
		if ( !PointInBox( p, node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t ci = d->areaOrder[first + i];
				const auto& cell = d->areaCells[ci];
				if ( PointInBox( p, cell.mins, cell.maxs ) )
				{
					const float vol = ( cell.maxs[0] - cell.mins[0] ) * ( cell.maxs[1] - cell.mins[1] ) *
									  ( cell.maxs[2] - cell.mins[2] );
					if ( vol < bestVol )
					{
						bestVol = vol;
						bestLeaf = (int)ci;
					}
				}
			}
		}
		else if ( sp + 2 <= 128 )
		{
			stack[sp++] = (uint32_t)node.right;
			stack[sp++] = (uint32_t)node.left;
		}
	}
	return bestLeaf;
}

void CM_DfwBoxLeafnums( const clipMap_t &cm, leafList_t *ll )
{
	const dfwClipData_s *d = cm.dfw;
	if ( !d || d->areaBvh.empty() || d->areaCells.empty() )
	{
		if ( ll->count < ll->maxcount )
		{
			ll->list[ll->count++] = 0;
			ll->lastLeaf = 0;
		}
		return;
	}

	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0;
	while ( sp > 0 )
	{
		const dfw::BvhNode& node = d->areaBvh[stack[--sp]];
		if ( !BoxesOverlap( ll->bounds[0], ll->bounds[1], node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t ci = d->areaOrder[first + i];
				const auto& cell = d->areaCells[ci];
				if ( !BoxesOverlap( ll->bounds[0], ll->bounds[1], cell.mins, cell.maxs ) )
					continue;
				ll->lastLeaf = (int)ci;
				if ( ll->count >= ll->maxcount )
				{
					ll->overflowed = qtrue;
					return;
				}
				ll->list[ll->count++] = (int)ci;
			}
		}
		else if ( sp + 2 <= 128 )
		{
			stack[sp++] = (uint32_t)node.right;
			stack[sp++] = (uint32_t)node.left;
		}
	}
}

int CM_DfwPointContents( const clipMap_t &cm, const vec3_t p, clipHandle_t model )
{
	const dfwClipData_s *d = cm.dfw;
	if ( !d )
		return 0;

	int contents = 0;
	if ( model != 0 )
	{
		clipMap_t *local = nullptr;
		cmodel_t *cmod = CM_ClipHandleToModel( model, &local );
		if ( !cmod || !local )
			return 0;
		const cLeaf_t &leaf = cmod->leaf;
		for ( int k = 0; k < leaf.numLeafBrushes; ++k )
		{
			const int bi = local->leafbrushes[leaf.firstLeafBrush + k];
			if ( bi >= 0 && bi < local->numBrushes && PointInBrush( p, local->brushes[bi] ) )
				contents |= local->brushes[bi].contents;
		}
		return contents;
	}

	if ( d->brushBvh.empty() )
		return 0;

	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0;
	while ( sp > 0 )
	{
		const dfw::BvhNode& node = d->brushBvh[stack[--sp]];
		if ( !PointInBox( p, node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t bi = d->brushOrder[first + i];
				if ( bi < (uint32_t)cm.numBrushes && PointInBrush( p, cm.brushes[bi] ) )
					contents |= cm.brushes[bi].contents;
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

void CM_DfwPositionTest( clipMap_t *local, traceWork_t *tw, clipHandle_t model )
{
	const dfwClipData_s *d = local ? local->dfw : nullptr;
	if ( !d )
		return;

	if ( model != 0 )
	{
		clipMap_t *modLocal = nullptr;
		cmodel_t *cmod = CM_ClipHandleToModel( model, &modLocal );
		if ( !cmod || !modLocal )
			return;
		const cLeaf_t &leaf = cmod->leaf;
		for ( int k = 0; k < leaf.numLeafBrushes; ++k )
		{
			const int bi = modLocal->leafbrushes[leaf.firstLeafBrush + k];
			cbrush_t *b = &modLocal->brushes[bi];
			if ( b->checkcount == modLocal->checkcount )
				continue;
			b->checkcount = (unsigned short)modLocal->checkcount;
			if ( !( b->contents & tw->contents ) )
				continue;
			CM_TestBoxInBrush( tw, b );
			if ( tw->trace.allsolid )
				return;
		}
		if ( modLocal->dfw )
		{
			const int first = (int)leaf.firstLeafSurface;
			for ( int k = 0; k < leaf.numLeafSurfaces; ++k )
			{
				const size_t mi = (size_t)( first + k );
				if ( mi < modLocal->dfw->colMeshes.size() )
				{
					TraceThroughColMesh( tw, modLocal->dfw->colMeshes[mi], true );
					if ( tw->trace.allsolid )
						return;
				}
			}
		}
		return;
	}

	// World brushes via brushBvh
	if ( !d->brushBvh.empty() )
	{
		uint32_t stack[128];
		uint32_t sp = 0;
		stack[sp++] = 0;
		while ( sp > 0 )
		{
			const dfw::BvhNode& node = d->brushBvh[stack[--sp]];
			if ( !BoxesOverlap( tw->bounds[0], tw->bounds[1], node.mins, node.maxs ) )
				continue;
			if ( node.left < 0 )
			{
				const uint32_t first = (uint32_t)( ~node.left );
				const uint32_t count = (uint32_t)node.right;
				for ( uint32_t i = 0; i < count; ++i )
				{
					cbrush_t *b = &local->brushes[d->brushOrder[first + i]];
					if ( b->checkcount == local->checkcount )
						continue;
					b->checkcount = (unsigned short)local->checkcount;
					if ( !( b->contents & tw->contents ) )
						continue;
					CM_TestBoxInBrush( tw, b );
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

	// World collision meshes via meshBvh
	if ( !d->meshBvh.empty() )
	{
		uint32_t stack[128];
		uint32_t sp = 0;
		stack[sp++] = 0;
		while ( sp > 0 )
		{
			const dfw::BvhNode& node = d->meshBvh[stack[--sp]];
			if ( !BoxesOverlap( tw->bounds[0], tw->bounds[1], node.mins, node.maxs ) )
				continue;
			if ( node.left < 0 )
			{
				const uint32_t first = (uint32_t)( ~node.left );
				const uint32_t count = (uint32_t)node.right;
				for ( uint32_t i = 0; i < count; ++i )
				{
					TraceThroughColMesh( tw, d->colMeshes[d->meshOrder[first + i]], true );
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
}

void CM_DfwTrace( clipMap_t *local, traceWork_t *tw, clipHandle_t model )
{
	const dfwClipData_s *d = local ? local->dfw : nullptr;
	if ( !d )
		return;

	const SweptRay ray = MakeSweptRay( tw, 1.0f );

	if ( model != 0 )
	{
		clipMap_t *modLocal = nullptr;
		cmodel_t *cmod = CM_ClipHandleToModel( model, &modLocal );
		if ( !cmod || !modLocal )
			return;
		const cLeaf_t &leaf = cmod->leaf;
		for ( int k = 0; k < leaf.numLeafBrushes; ++k )
		{
			const int bi = modLocal->leafbrushes[leaf.firstLeafBrush + k];
			cbrush_t *b = &modLocal->brushes[bi];
			if ( b->checkcount == modLocal->checkcount )
				continue;
			b->checkcount = (unsigned short)modLocal->checkcount;
			if ( !( b->contents & tw->contents ) )
				continue;
			float bt = 0.0f;
			if ( !RayHitsBox( ray, b->bounds[0], b->bounds[1], tw->trace.fraction, bt ) )
				continue;
			CM_TraceThroughBrush( tw, b );
			if ( !tw->trace.fraction )
				return;
		}
		if ( modLocal->dfw )
		{
			const int first = (int)leaf.firstLeafSurface;
			for ( int k = 0; k < leaf.numLeafSurfaces; ++k )
			{
				const size_t mi = (size_t)( first + k );
				if ( mi < modLocal->dfw->colMeshes.size() )
				{
					TraceThroughColMesh( tw, modLocal->dfw->colMeshes[mi], false, &ray );
					if ( !tw->trace.fraction )
						return;
				}
			}
		}
		return;
	}

	struct StackEntry { uint32_t idx; float tEnter; };

	// World brushes via brushBvh (swept-AABB ray-slab + near-child-first pruning)
	if ( !d->brushBvh.empty() )
	{
		float rootT = 0.0f;
		if ( RayHitsBox( ray, d->brushBvh[0].mins, d->brushBvh[0].maxs, tw->trace.fraction, rootT ) )
		{
			StackEntry stack[128];
			uint32_t sp = 0;
			stack[sp++] = { 0u, rootT };
			while ( sp > 0 )
			{
				const StackEntry cur = stack[--sp];
				if ( cur.tEnter > tw->trace.fraction )
					continue;
				const dfw::BvhNode& node = d->brushBvh[cur.idx];
				if ( node.left < 0 )
				{
					const uint32_t first = (uint32_t)( ~node.left );
					const uint32_t count = (uint32_t)node.right;
					for ( uint32_t i = 0; i < count; ++i )
					{
						cbrush_t *b = &local->brushes[d->brushOrder[first + i]];
						if ( b->checkcount == local->checkcount )
							continue;
						b->checkcount = (unsigned short)local->checkcount;
						if ( !( b->contents & tw->contents ) )
							continue;
						float bt = 0.0f;
						if ( !RayHitsBox( ray, b->bounds[0], b->bounds[1], tw->trace.fraction, bt ) )
							continue;
						CM_TraceThroughBrush( tw, b );
						if ( !tw->trace.fraction )
							return;
					}
				}
				else if ( sp + 2 <= 128 )
				{
					const uint32_t lIdx = (uint32_t)node.left;
					const uint32_t rIdx = (uint32_t)node.right;
					float tL = 0.0f, tR = 0.0f;
					const bool hitL = RayHitsBox( ray, d->brushBvh[lIdx].mins, d->brushBvh[lIdx].maxs, tw->trace.fraction, tL );
					const bool hitR = RayHitsBox( ray, d->brushBvh[rIdx].mins, d->brushBvh[rIdx].maxs, tw->trace.fraction, tR );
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

	// World collision meshes (tessellated patches + authored colmeshes) via meshBvh
	if ( !d->meshBvh.empty() )
	{
		float rootT = 0.0f;
		if ( RayHitsBox( ray, d->meshBvh[0].mins, d->meshBvh[0].maxs, tw->trace.fraction, rootT ) )
		{
			StackEntry stack[128];
			uint32_t sp = 0;
			stack[sp++] = { 0u, rootT };
			while ( sp > 0 )
			{
				const StackEntry cur = stack[--sp];
				if ( cur.tEnter > tw->trace.fraction )
					continue;
				const dfw::BvhNode& node = d->meshBvh[cur.idx];
				if ( node.left < 0 )
				{
					const uint32_t first = (uint32_t)( ~node.left );
					const uint32_t count = (uint32_t)node.right;
					for ( uint32_t i = 0; i < count; ++i )
					{
						TraceThroughColMesh( tw, d->colMeshes[d->meshOrder[first + i]], false, &ray );
						if ( !tw->trace.fraction )
							return;
					}
				}
				else if ( sp + 2 <= 128 )
				{
					const uint32_t lIdx = (uint32_t)node.left;
					const uint32_t rIdx = (uint32_t)node.right;
					float tL = 0.0f, tR = 0.0f;
					const bool hitL = RayHitsBox( ray, d->meshBvh[lIdx].mins, d->meshBvh[lIdx].maxs, tw->trace.fraction, tL );
					const bool hitR = RayHitsBox( ray, d->meshBvh[rIdx].mins, d->meshBvh[rIdx].maxs, tw->trace.fraction, tR );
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
}
