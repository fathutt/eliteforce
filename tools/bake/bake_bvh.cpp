/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/bake/bake_bvh.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace df3::bake {

namespace {

constexpr uint32_t kLeafMax = 4u;
constexpr int kMaxDepth = 64;
constexpr int kSahBins = 12;
constexpr float kInf = std::numeric_limits<float>::infinity();

struct Aabb {
	float bmin[3] = { kInf, kInf, kInf };
	float bmax[3] = { -kInf, -kInf, -kInf };

	void Expand( const float p[3] )
	{
		for ( int a = 0; a < 3; ++a )
		{
			if ( p[a] < bmin[a] ) bmin[a] = p[a];
			if ( p[a] > bmax[a] ) bmax[a] = p[a];
		}
	}

	void ExpandBox( const float mn[3], const float mx[3] )
	{
		for ( int a = 0; a < 3; ++a )
		{
			if ( mn[a] < bmin[a] ) bmin[a] = mn[a];
			if ( mx[a] > bmax[a] ) bmax[a] = mx[a];
		}
	}

	float HalfArea() const
	{
		const float dx = bmax[0] - bmin[0];
		const float dy = bmax[1] - bmin[1];
		const float dz = bmax[2] - bmin[2];
		if ( dx < 0.0f || dy < 0.0f || dz < 0.0f )
			return 0.0f;
		return dx * dy + dy * dz + dz * dx;
	}
};

inline bool IntersectAabb( const float bmin[3], const float bmax[3], const float orig[3], const float invDir[3],
						   float tMin, float tMax, float &outEntry )
{
	float lo = tMin;
	float hi = tMax;
	for ( int a = 0; a < 3; ++a )
	{
		const float t0 = ( bmin[a] - orig[a] ) * invDir[a];
		const float t1 = ( bmax[a] - orig[a] ) * invDir[a];
		const float mn = ( t0 < t1 ) ? t0 : t1;
		const float mx = ( t0 < t1 ) ? t1 : t0;
		if ( mn > lo ) lo = mn;
		if ( mx < hi ) hi = mx;
		if ( hi < lo ) return false;
	}
	outEntry = lo;
	return true;
}

inline bool IntersectTri( const float v0[3], const float e1[3], const float e2[3], const float orig[3],
						  const float dir[3], float tMin, float tMax, float &outT, float &outU, float &outV,
						  bool &outFront )
{
	// Two-sided Moller-Trumbore intersection.
	const float px = dir[1] * e2[2] - dir[2] * e2[1];
	const float py = dir[2] * e2[0] - dir[0] * e2[2];
	const float pz = dir[0] * e2[1] - dir[1] * e2[0];
	const float det = e1[0] * px + e1[1] * py + e1[2] * pz;
	if ( std::fabs( det ) < 1e-8f )
		return false;

	const float invDet = 1.0f / det;
	const float tx = orig[0] - v0[0];
	const float ty = orig[1] - v0[1];
	const float tz = orig[2] - v0[2];

	const float u = ( tx * px + ty * py + tz * pz ) * invDet;
	if ( u < 0.0f || u > 1.0f )
		return false;

	const float qx = ty * e1[2] - tz * e1[1];
	const float qy = tz * e1[0] - tx * e1[2];
	const float qz = tx * e1[1] - ty * e1[0];

	const float v = ( dir[0] * qx + dir[1] * qy + dir[2] * qz ) * invDet;
	if ( v < 0.0f || ( u + v ) > 1.0f )
		return false;

	const float t = ( e2[0] * qx + e2[1] * qy + e2[2] * qz ) * invDet;
	if ( t <= tMin || t >= tMax )
		return false;

	outT = t;
	outU = u;
	outV = v;
	outFront = ( det > 0.0f );
	return true;
}

} // namespace

void BakeBvh::Build( const BakeScene &scene )
{
	scene_ = &scene;
	tris_.clear();
	triOrder_.clear();
	nodes_.clear();

	tris_.reserve( scene.triangles.size() );
	for ( size_t i = 0; i < scene.triangles.size(); ++i )
	{
		const auto &st = scene.triangles[i];
		const bool validMat = st.materialIdx < scene.materials.size();
		const bool isSky = validMat && scene.materials[st.materialIdx].isSky;
		const bool isOpaque = !validMat || scene.materials[st.materialIdx].isOpaque;
		const bool castsShadow = !validMat || scene.materials[st.materialIdx].castsShadow;
		const bool isTwoSided = validMat && scene.materials[st.materialIdx].isTwoSided;
		const bool hasAlphaTest = validMat && !scene.materials[st.materialIdx].alphaMask.empty() &&
								  scene.materials[st.materialIdx].alphaWidth > 0u &&
								  scene.materials[st.materialIdx].alphaHeight > 0u;
		if ( !isSky && !isOpaque && !hasAlphaTest )
			continue;

		TriData td{};
		td.sceneTriIdx = static_cast<uint32_t>( i );
		td.materialIdx = st.materialIdx;
		td.isSky = isSky ? 1u : 0u;
		td.castsShadow = ( !isSky && castsShadow ) ? 1u : 0u;
		td.isTwoSided = ( isTwoSided || hasAlphaTest ) ? 1u : 0u;
		td.hasAlphaTest = hasAlphaTest ? 1u : 0u;

		for ( int a = 0; a < 3; ++a )
		{
			td.v0[a] = st.p[0][a];
			td.e1[a] = st.p[1][a] - st.p[0][a];
			td.e2[a] = st.p[2][a] - st.p[0][a];
			td.bmin[a] = std::min( st.p[0][a], std::min( st.p[1][a], st.p[2][a] ) );
			td.bmax[a] = std::max( st.p[0][a], std::max( st.p[1][a], st.p[2][a] ) );
			td.centroid[a] = ( st.p[0][a] + st.p[1][a] + st.p[2][a] ) * ( 1.0f / 3.0f );
		}

		// Skip degenerate zero-area triangles.
		const float cx = td.e1[1] * td.e2[2] - td.e1[2] * td.e2[1];
		const float cy = td.e1[2] * td.e2[0] - td.e1[0] * td.e2[2];
		const float cz = td.e1[0] * td.e2[1] - td.e1[1] * td.e2[0];
		if ( cx * cx + cy * cy + cz * cz < 1e-12f )
			continue;

		// Orient front-face classification against the authored vertex normal so
		// CW Quake-3 .dfw geometry and CCW .dfo/synthetic geometry both report
		// frontFace=true from open air and frontFace=false from inside solid rock.
		const float avgNx = st.n[0][0] + st.n[1][0] + st.n[2][0];
		const float avgNy = st.n[0][1] + st.n[1][1] + st.n[2][1];
		const float avgNz = st.n[0][2] + st.n[1][2] + st.n[2][2];
		const float avgLen2 = avgNx * avgNx + avgNy * avgNy + avgNz * avgNz;
		td.flipFront = ( avgLen2 > 1e-8f && ( cx * avgNx + cy * avgNy + cz * avgNz ) < 0.0f ) ? 1u : 0u;

		tris_.push_back( td );
	}

	if ( tris_.empty() )
		return;

	triOrder_.resize( tris_.size() );
	for ( size_t i = 0; i < tris_.size(); ++i )
		triOrder_[i] = static_cast<uint32_t>( i );

	nodes_.reserve( tris_.size() * 2u );
	nodes_.push_back( Node{} );
	BuildNode( 0u, 0u, static_cast<uint32_t>( tris_.size() ), 0 );
}

void BakeBvh::BuildNode( uint32_t nodeIdx, uint32_t start, uint32_t count, int depth )
{
	Aabb bounds{};
	Aabb centroidBounds{};
	for ( uint32_t i = 0; i < count; ++i )
	{
		const TriData &td = tris_[triOrder_[start + i]];
		bounds.ExpandBox( td.bmin, td.bmax );
		centroidBounds.Expand( td.centroid );
	}

	for ( int a = 0; a < 3; ++a )
	{
		nodes_[nodeIdx].bmin[a] = bounds.bmin[a];
		nodes_[nodeIdx].bmax[a] = bounds.bmax[a];
	}

	if ( count <= kLeafMax || depth >= kMaxDepth )
	{
		nodes_[nodeIdx].leftFirst = start;
		nodes_[nodeIdx].triCount = count;
		return;
	}

	// Binned SAH split search across all 3 axes.
	int bestAxis = -1;
	float bestSplitPos = 0.0f;
	float bestCost = static_cast<float>( count ) * bounds.HalfArea();

	struct Bin {
		Aabb box;
		uint32_t count = 0;
	};

	for ( int axis = 0; axis < 3; ++axis )
	{
		const float cMin = centroidBounds.bmin[axis];
		const float cMax = centroidBounds.bmax[axis];
		const float extent = cMax - cMin;
		if ( extent < 1e-6f )
			continue;

		Bin bins[kSahBins];
		const float scale = static_cast<float>( kSahBins ) / extent;
		for ( uint32_t i = 0; i < count; ++i )
		{
			const TriData &td = tris_[triOrder_[start + i]];
			int b = static_cast<int>( ( td.centroid[axis] - cMin ) * scale );
			b = std::clamp( b, 0, kSahBins - 1 );
			bins[b].count++;
			bins[b].box.ExpandBox( td.bmin, td.bmax );
		}

		float leftArea[kSahBins - 1];
		uint32_t leftCount[kSahBins - 1];
		Aabb runLeft{};
		uint32_t sumLeft = 0;
		for ( int i = 0; i < kSahBins - 1; ++i )
		{
			sumLeft += bins[i].count;
			if ( bins[i].count > 0 )
				runLeft.ExpandBox( bins[i].box.bmin, bins[i].box.bmax );
			leftCount[i] = sumLeft;
			leftArea[i] = runLeft.HalfArea();
		}

		Aabb runRight{};
		uint32_t sumRight = 0;
		for ( int i = kSahBins - 2; i >= 0; --i )
		{
			sumRight += bins[i + 1].count;
			if ( bins[i + 1].count > 0 )
				runRight.ExpandBox( bins[i + 1].box.bmin, bins[i + 1].box.bmax );
			if ( leftCount[i] == 0 || sumRight == 0 )
				continue;
			const float cost = leftArea[i] * static_cast<float>( leftCount[i] ) +
							   runRight.HalfArea() * static_cast<float>( sumRight );
			if ( cost < bestCost )
			{
				bestCost = cost;
				bestAxis = axis;
				bestSplitPos = cMin + ( static_cast<float>( i + 1 ) / static_cast<float>( kSahBins ) ) * extent;
			}
		}
	}

	uint32_t mid = start;
	if ( bestAxis >= 0 )
	{
		auto it = std::partition( triOrder_.begin() + start, triOrder_.begin() + start + count,
								  [&]( uint32_t idx ) { return tris_[idx].centroid[bestAxis] < bestSplitPos; } );
		mid = static_cast<uint32_t>( it - triOrder_.begin() );
	}

	// Fallback to equal-count midpoint split on widest axis when SAH stalls.
	if ( bestAxis < 0 || mid == start || mid == start + count )
	{
		float ext[3] = {
			centroidBounds.bmax[0] - centroidBounds.bmin[0],
			centroidBounds.bmax[1] - centroidBounds.bmin[1],
			centroidBounds.bmax[2] - centroidBounds.bmin[2],
		};
		bestAxis = ( ext[0] >= ext[1] && ext[0] >= ext[2] ) ? 0 : ( ( ext[1] >= ext[2] ) ? 1 : 2 );
		mid = start + count / 2u;
		std::nth_element( triOrder_.begin() + start, triOrder_.begin() + mid, triOrder_.begin() + start + count,
						  [&]( uint32_t a, uint32_t b ) { return tris_[a].centroid[bestAxis] < tris_[b].centroid[bestAxis]; } );
	}

	const uint32_t leftIdx = static_cast<uint32_t>( nodes_.size() );
	nodes_.push_back( Node{} );
	nodes_.push_back( Node{} );
	nodes_[nodeIdx].leftFirst = leftIdx;
	nodes_[nodeIdx].triCount = 0u;
	nodes_[nodeIdx].splitAxis = static_cast<uint8_t>( bestAxis );

	BuildNode( leftIdx, start, mid - start, depth + 1 );
	BuildNode( leftIdx + 1u, mid, start + count - mid, depth + 1 );
}

bool BakeBvh::AlphaTestPass( const TriData &td, float u, float v ) const
{
	if ( td.hasAlphaTest == 0u || scene_ == nullptr )
		return true;
	if ( td.materialIdx >= scene_->materials.size() || td.sceneTriIdx >= scene_->triangles.size() )
		return true;
	const auto &mat = scene_->materials[td.materialIdx];
	if ( mat.alphaMask.empty() || mat.alphaWidth == 0u || mat.alphaHeight == 0u )
		return true;

	const auto &tri = scene_->triangles[td.sceneTriIdx];
	const float w0 = 1.0f - u - v;
	float s = tri.uv0[0][0] * w0 + tri.uv0[1][0] * u + tri.uv0[2][0] * v;
	float t = tri.uv0[0][1] * w0 + tri.uv0[1][1] * u + tri.uv0[2][1] * v;
	s -= std::floor( s );
	t -= std::floor( t );
	const uint32_t px = std::min( mat.alphaWidth - 1u, static_cast<uint32_t>( s * static_cast<float>( mat.alphaWidth ) ) );
	const uint32_t py = std::min( mat.alphaHeight - 1u, static_cast<uint32_t>( t * static_cast<float>( mat.alphaHeight ) ) );
	return mat.alphaMask[static_cast<size_t>( py ) * mat.alphaWidth + px] >= 128u;
}

RayHit BakeBvh::Trace( const float origin[3], const float dir[3], float tMin, float tMax,
					   int32_t ignoreTri, uint32_t *outTriTests ) const
{
	RayHit best{};
	if ( nodes_.empty() )
		return best;

	float invDir[3];
	for ( int a = 0; a < 3; ++a )
		invDir[a] = ( std::fabs( dir[a] ) > 1e-12f ) ? ( 1.0f / dir[a] ) : ( ( dir[a] >= 0.0f ) ? 1e12f : -1e12f );

	float rootEntry = 0.0f;
	if ( !IntersectAabb( nodes_[0].bmin, nodes_[0].bmax, origin, invDir, tMin, tMax, rootEntry ) )
		return best;

	uint32_t stack[kMaxDepth + 2];
	int sp = 0;
	stack[sp++] = 0u;
	float closestT = tMax;
	uint32_t triTests = 0u;

	while ( sp > 0 )
	{
		const Node &node = nodes_[stack[--sp]];
		if ( node.triCount > 0u )
		{
			for ( uint32_t i = 0; i < node.triCount; ++i )
			{
				const TriData &td = tris_[triOrder_[node.leftFirst + i]];
				if ( static_cast<int32_t>( td.sceneTriIdx ) == ignoreTri )
					continue;
				++triTests;
				float t = 0.0f, u = 0.0f, v = 0.0f;
				bool front = true;
				if ( IntersectTri( td.v0, td.e1, td.e2, origin, dir, tMin, closestT, t, u, v, front ) )
				{
					if ( !AlphaTestPass( td, u, v ) )
						continue;
					closestT = t;
					best.hit = true;
					best.isSky = ( td.isSky != 0u );
					best.frontFace = ( td.flipFront != 0u ) ? !front : front;
					best.isTwoSided = ( td.isTwoSided != 0u );
					best.t = t;
					best.triIdx = td.sceneTriIdx;
					best.u = u;
					best.v = v;
				}
			}
			continue;
		}

		const uint32_t leftIdx = node.leftFirst;
		const uint32_t rightIdx = leftIdx + 1u;
		float tL = 0.0f, tR = 0.0f;
		const bool hitL = IntersectAabb( nodes_[leftIdx].bmin, nodes_[leftIdx].bmax, origin, invDir, tMin, closestT, tL );
		const bool hitR = IntersectAabb( nodes_[rightIdx].bmin, nodes_[rightIdx].bmax, origin, invDir, tMin, closestT, tR );

		if ( hitL && hitR )
		{
			// Visit closer child first so closestT shrinks early.
			if ( tL <= tR )
			{
				stack[sp++] = rightIdx;
				stack[sp++] = leftIdx;
			}
			else
			{
				stack[sp++] = leftIdx;
				stack[sp++] = rightIdx;
			}
		}
		else if ( hitL )
		{
			stack[sp++] = leftIdx;
		}
		else if ( hitR )
		{
			stack[sp++] = rightIdx;
		}
	}

	if ( outTriTests )
		*outTriTests = triTests;
	return best;
}

bool BakeBvh::Shadow( const float origin[3], const float dir[3], float tMin, float tMax,
					  int32_t ignoreTri, uint32_t *outTriTests ) const
{
	if ( nodes_.empty() )
		return false;

	float invDir[3];
	for ( int a = 0; a < 3; ++a )
		invDir[a] = ( std::fabs( dir[a] ) > 1e-12f ) ? ( 1.0f / dir[a] ) : ( ( dir[a] >= 0.0f ) ? 1e12f : -1e12f );

	float rootEntry = 0.0f;
	if ( !IntersectAabb( nodes_[0].bmin, nodes_[0].bmax, origin, invDir, tMin, tMax, rootEntry ) )
		return false;

	uint32_t stack[kMaxDepth + 2];
	int sp = 0;
	stack[sp++] = 0u;
	uint32_t triTests = 0u;

	while ( sp > 0 )
	{
		const Node &node = nodes_[stack[--sp]];
		if ( node.triCount > 0u )
		{
			for ( uint32_t i = 0; i < node.triCount; ++i )
			{
				const TriData &td = tris_[triOrder_[node.leftFirst + i]];
				if ( td.castsShadow == 0u || static_cast<int32_t>( td.sceneTriIdx ) == ignoreTri )
					continue;
				++triTests;
				float t = 0.0f, u = 0.0f, v = 0.0f;
				bool front = true;
				if ( IntersectTri( td.v0, td.e1, td.e2, origin, dir, tMin, tMax, t, u, v, front ) )
				{
					if ( !AlphaTestPass( td, u, v ) )
						continue;
					if ( outTriTests )
						*outTriTests = triTests;
					return true;
				}
			}
			continue;
		}

		const uint32_t leftIdx = node.leftFirst;
		const uint32_t rightIdx = leftIdx + 1u;
		float tL = 0.0f, tR = 0.0f;
		const bool hitL = IntersectAabb( nodes_[leftIdx].bmin, nodes_[leftIdx].bmax, origin, invDir, tMin, tMax, tL );
		const bool hitR = IntersectAabb( nodes_[rightIdx].bmin, nodes_[rightIdx].bmax, origin, invDir, tMin, tMax, tR );
		if ( hitL && hitR )
		{
			if ( tL <= tR )
			{
				stack[sp++] = rightIdx;
				stack[sp++] = leftIdx;
			}
			else
			{
				stack[sp++] = leftIdx;
				stack[sp++] = rightIdx;
			}
		}
		else if ( hitL )
		{
			stack[sp++] = leftIdx;
		}
		else if ( hitR )
		{
			stack[sp++] = rightIdx;
		}
	}

	if ( outTriTests )
		*outTriTests = triTests;
	return false;
}

} // namespace df3::bake
