/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

// Pure CPU packing of .dfw world clusters into a single device-local SoA VBO
// and 32-bit IBO matching existing vbo=0 Vulkan vertex attribute strides
// (xyz/normal/tangent/lightdir = 16B, uv0/uv1/uv2 = 8B, color = 4B), plus
// compact flat CPU arrays for decals (R_MarkFragments), surface sprites,
// portal checks, and streaming fallback for dynamic world shaders (WLD-08).

#include "asset/dfw.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>

struct DfwWorldVboLayout
{
	uint32_t totalVertices = 0;
	uint64_t xyzOffset = 0;
	uint64_t normalOffset = 0;
	uint64_t tangentOffset = 0;
	uint64_t lightdirOffset = 0;
	uint64_t uv0Offset = 0;
	uint64_t uv1Offset = 0;
	uint64_t uv2Offset = 0;
	uint64_t colorExactOffset = 0;
	uint64_t colorExactOpaqueOffset = 0;
	uint64_t colorVertexOffset = 0;
	uint64_t colorVertexOpaqueOffset = 0;
	uint64_t colorWhiteOffset = 0;
	uint64_t colorIdentityOffset = 0;
	uint64_t totalVboBytes = 0;
};

struct DfwClusterLodRange
{
	uint32_t firstIndex = 0;
	uint32_t numIndexes = 0;
	float maxError = 0.0f;
};

struct DfwPackedClusterMeta
{
	uint32_t baseVertex = 0;
	uint32_t numVertices = 0;
	uint32_t lodCount = 0;
	DfwClusterLodRange lods[dfw::kMaxLods] = {};
	float boundsMin[3] = { 0.0f, 0.0f, 0.0f };
	float boundsMax[3] = { 0.0f, 0.0f, 0.0f };
	bool collapsedAutoSprite = false;
};

struct DfwPackedWorldVbo
{
	DfwWorldVboLayout layout;
	std::vector<uint8_t> vertexBytes;
	std::vector<uint32_t> indices;
	std::vector<DfwPackedClusterMeta> clusters;

	// Compact CPU arrays indexed directly by global vertex index [0..totalVertices)
	// and global index array `indices` for decals, surface sprites, portals, and
	// streaming fallback on dynamic world shaders.
	std::vector<float> cpuPositions;  // 3 * totalVertices
	std::vector<float> cpuNormals;    // 3 * totalVertices
	std::vector<float> cpuTangents;   // 4 * totalVertices
	std::vector<float> cpuUv0;        // 2 * totalVertices
	std::vector<float> cpuUv1;        // 2 * totalVertices
	std::vector<float> cpuUv2;        // 2 * totalVertices
	std::vector<uint8_t> cpuColors;   // 4 * totalVertices (direct, unshifted)
};

inline uint64_t DfwAlignUp16( uint64_t v )
{
	return ( v + 15ull ) & ~15ull;
}

// Collapse a baked DEFORM_AUTOSPRITE cluster (e.g. 3x3 Bezier lamp glows)
// into disjoint 4-vertex billboard quads (6 indices each) matching AutospriteDeform.
struct DfwCollapsedAutoSprite
{
	std::vector<float> positions; // 3 * V
	std::vector<float> normals;   // 3 * V
	std::vector<float> uv0;       // 2 * V
	std::vector<uint8_t> colors;  // 4 * V (raw, unshifted)
	std::vector<uint32_t> indices;
};

inline bool DfwTryCollapseAutoSpriteCluster( const dfw::Cluster &cl, DfwCollapsedAutoSprite &out )
{
	if ( cl.lods.empty() )
		return false;
	const auto &srcIndices = cl.lods[0].indices;
	const uint32_t srcVCount = cl.VertexCount();
	if ( srcVCount == 0 || srcIndices.empty() )
		return false;
	if ( ( srcVCount & 3u ) == 0u && srcIndices.size() == (size_t)( srcVCount >> 2 ) * 6u )
		return false; // Already disjoint quads.

	std::vector<uint32_t> parent( srcVCount );
	for ( uint32_t i = 0; i < srcVCount; ++i )
		parent[i] = i;
	auto findRoot = [&]( uint32_t x ) {
		while ( parent[x] != x )
		{
			parent[x] = parent[parent[x]];
			x = parent[x];
		}
		return x;
	};
	for ( size_t i = 0; i + 2 < srcIndices.size(); i += 3 )
	{
		const uint32_t i0 = srcIndices[i + 0];
		const uint32_t i1 = srcIndices[i + 1];
		const uint32_t i2 = srcIndices[i + 2];
		if ( i0 >= srcVCount || i1 >= srcVCount || i2 >= srcVCount )
			continue;
		const uint32_t a = findRoot( i0 );
		const uint32_t b = findRoot( i1 );
		const uint32_t c = findRoot( i2 );
		if ( a != b ) parent[b] = a;
		if ( a != c ) parent[c] = a;
	}

	struct CompBox
	{
		float mins[3] = { 1e30f, 1e30f, 1e30f };
		float maxs[3] = { -1e30f, -1e30f, -1e30f };
		uint8_t color[4] = { 255, 255, 255, 255 };
		bool init = false;
	};
	std::unordered_map<uint32_t, CompBox> comps;
	std::vector<uint32_t> compOrder;
	const bool hasColor = ( cl.attrBits & dfw::kAttrColor ) != 0 && cl.colors.size() >= (size_t)srcVCount * 4;
	for ( uint32_t v = 0; v < srcVCount; ++v )
	{
		const uint32_t root = findRoot( v );
		auto it = comps.find( root );
		if ( it == comps.end() )
		{
			CompBox cb;
			if ( hasColor )
				std::memcpy( cb.color, &cl.colors[(size_t)v * 4], 4 );
			cb.init = true;
			it = comps.emplace( root, cb ).first;
			compOrder.push_back( root );
		}
		CompBox &cb = it->second;
		const float *p = &cl.positions[(size_t)v * 3];
		for ( int a = 0; a < 3; ++a )
		{
			cb.mins[a] = std::min( cb.mins[a], p[a] );
			cb.maxs[a] = std::max( cb.maxs[a], p[a] );
		}
	}

	if ( compOrder.empty() )
		return false;

	const uint32_t numSprites = (uint32_t)compOrder.size();
	out.positions.resize( (size_t)numSprites * 4 * 3 );
	out.normals.resize( (size_t)numSprites * 4 * 3 );
	out.uv0.resize( (size_t)numSprites * 4 * 2 );
	out.colors.resize( (size_t)numSprites * 4 * 4 );
	out.indices.resize( (size_t)numSprites * 6 );

	uint32_t vi = 0;
	uint32_t ii = 0;
	for ( uint32_t root : compOrder )
	{
		const CompBox &cb = comps[root];
		float mid[3], ext[3];
		for ( int a = 0; a < 3; ++a )
		{
			mid[a] = 0.5f * ( cb.mins[a] + cb.maxs[a] );
			ext[a] = 0.5f * ( cb.maxs[a] - cb.mins[a] );
		}
		const float extLen = std::sqrt( ext[0] * ext[0] + ext[1] * ext[1] + ext[2] * ext[2] );
		const float r = std::max( 1.0f, extLen * 0.70710678f );
		const float offX[4] = { -r, r, r, -r };
		const float offY[4] = { -r, -r, r, r };
		const float u0[4] = { 0.0f, 1.0f, 1.0f, 0.0f };
		const float v0[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
		for ( uint32_t k = 0; k < 4; ++k )
		{
			const size_t vIdx = (size_t)( vi + k );
			out.positions[vIdx * 3 + 0] = mid[0] + offX[k];
			out.positions[vIdx * 3 + 1] = mid[1] + offY[k];
			out.positions[vIdx * 3 + 2] = mid[2];
			out.normals[vIdx * 3 + 0] = 0.0f;
			out.normals[vIdx * 3 + 1] = 0.0f;
			out.normals[vIdx * 3 + 2] = 1.0f;
			out.uv0[vIdx * 2 + 0] = u0[k];
			out.uv0[vIdx * 2 + 1] = v0[k];
			std::memcpy( &out.colors[vIdx * 4], cb.color, 4 );
		}
		out.indices[ii + 0] = vi + 0;
		out.indices[ii + 1] = vi + 1;
		out.indices[ii + 2] = vi + 2;
		out.indices[ii + 3] = vi + 0;
		out.indices[ii + 4] = vi + 2;
		out.indices[ii + 5] = vi + 3;
		vi += 4;
		ii += 6;
	}
	return true;
}

inline DfwPackedWorldVbo DfwPackWorldVbo( const dfw::World &world,
										  const std::vector<uint8_t> &clusterIsAutoSprite,
										  uint8_t identityLightByte )
{
	DfwPackedWorldVbo out;
	const size_t numClusters = world.clusters.size();
	out.clusters.resize( numClusters );

	// Pass 1: gather per-cluster CPU arrays + indices (1:1 with world.clusters).
	uint32_t totalVertsEstimate = 0;
	uint32_t totalIdxEstimate = 0;
	for ( const auto &cl : world.clusters )
	{
		totalVertsEstimate += cl.VertexCount();
		for ( const auto &lod : cl.lods )
			totalIdxEstimate += (uint32_t)lod.indices.size();
	}
	out.cpuPositions.reserve( (size_t)totalVertsEstimate * 3 );
	out.cpuNormals.reserve( (size_t)totalVertsEstimate * 3 );
	out.cpuTangents.reserve( (size_t)totalVertsEstimate * 4 );
	out.cpuUv0.reserve( (size_t)totalVertsEstimate * 2 );
	out.cpuUv1.reserve( (size_t)totalVertsEstimate * 2 );
	out.cpuUv2.reserve( (size_t)totalVertsEstimate * 2 );
	out.cpuColors.reserve( (size_t)totalVertsEstimate * 4 );
	out.indices.reserve( totalIdxEstimate );

	for ( size_t ci = 0; ci < numClusters; ++ci )
	{
		const dfw::Cluster &cl = world.clusters[ci];
		DfwPackedClusterMeta &meta = out.clusters[ci];
		std::memcpy( meta.boundsMin, cl.mins, sizeof( meta.boundsMin ) );
		std::memcpy( meta.boundsMax, cl.maxs, sizeof( meta.boundsMax ) );

		const uint32_t baseVert = (uint32_t)( out.cpuPositions.size() / 3 );
		meta.baseVertex = baseVert;

		const bool isAuto = ( ci < clusterIsAutoSprite.size() ) && ( clusterIsAutoSprite[ci] != 0 );
		DfwCollapsedAutoSprite collapsed;
		if ( isAuto && DfwTryCollapseAutoSpriteCluster( cl, collapsed ) )
		{
			const uint32_t nv = (uint32_t)( collapsed.positions.size() / 3 );
			meta.numVertices = nv;
			meta.collapsedAutoSprite = true;

			float bMin[3] = { 1e30f, 1e30f, 1e30f };
			float bMax[3] = { -1e30f, -1e30f, -1e30f };
			for ( uint32_t v = 0; v < nv; ++v )
			{
				const float *p = &collapsed.positions[(size_t)v * 3];
				for ( int a = 0; a < 3; ++a )
				{
					bMin[a] = std::min( bMin[a], p[a] );
					bMax[a] = std::max( bMax[a], p[a] );
				}
				out.cpuPositions.push_back( p[0] );
				out.cpuPositions.push_back( p[1] );
				out.cpuPositions.push_back( p[2] );

				out.cpuNormals.push_back( collapsed.normals[(size_t)v * 3 + 0] );
				out.cpuNormals.push_back( collapsed.normals[(size_t)v * 3 + 1] );
				out.cpuNormals.push_back( collapsed.normals[(size_t)v * 3 + 2] );

				out.cpuTangents.push_back( 1.0f );
				out.cpuTangents.push_back( 0.0f );
				out.cpuTangents.push_back( 0.0f );
				out.cpuTangents.push_back( 1.0f );

				const float u = collapsed.uv0[(size_t)v * 2 + 0];
				const float w = collapsed.uv0[(size_t)v * 2 + 1];
				out.cpuUv0.push_back( u );
				out.cpuUv0.push_back( w );
				out.cpuUv1.push_back( 0.0f );
				out.cpuUv1.push_back( 0.0f );
				out.cpuUv2.push_back( u );
				out.cpuUv2.push_back( w );

				// Keep raw component color for collapsed autosprites (matches legacy AppendClusterSlices).
				out.cpuColors.push_back( collapsed.colors[(size_t)v * 4 + 0] );
				out.cpuColors.push_back( collapsed.colors[(size_t)v * 4 + 1] );
				out.cpuColors.push_back( collapsed.colors[(size_t)v * 4 + 2] );
				out.cpuColors.push_back( collapsed.colors[(size_t)v * 4 + 3] );
			}
			std::memcpy( meta.boundsMin, bMin, sizeof( bMin ) );
			std::memcpy( meta.boundsMax, bMax, sizeof( bMax ) );

			const uint32_t firstIdx = (uint32_t)out.indices.size();
			for ( uint32_t idx : collapsed.indices )
				out.indices.push_back( baseVert + idx );
			meta.lodCount = 1;
			meta.lods[0] = { firstIdx, (uint32_t)collapsed.indices.size(), 0.0f };
			continue;
		}

		const uint32_t nv = cl.VertexCount();
		if ( nv == 0 || cl.lods.empty() )
		{
			meta.numVertices = 0;
			meta.lodCount = 0;
			continue;
		}

		const bool hasUv1 = ( cl.attrBits & dfw::kAttrUv1 ) != 0 && cl.uv1.size() >= (size_t)nv * 2;
		const bool hasUv2 = ( cl.attrBits & dfw::kAttrUv2 ) != 0 && cl.uv2.size() >= (size_t)nv * 2;
		const bool hasColor = ( cl.attrBits & dfw::kAttrColor ) != 0 && cl.colors.size() >= (size_t)nv * 4;
		const bool hasTan = ( cl.attrBits & dfw::kAttrTangent ) != 0 && cl.tangents.size() >= (size_t)nv * 4;
		const bool hasNorm = cl.normals.size() >= (size_t)nv * 3;
		const bool hasUv0 = cl.uv0.size() >= (size_t)nv * 2;

		meta.numVertices = nv;
		float bMin[3] = { 1e30f, 1e30f, 1e30f };
		float bMax[3] = { -1e30f, -1e30f, -1e30f };
		for ( uint32_t v = 0; v < nv; ++v )
		{
			const float px = cl.positions[(size_t)v * 3 + 0];
			const float py = cl.positions[(size_t)v * 3 + 1];
			const float pz = cl.positions[(size_t)v * 3 + 2];
			bMin[0] = std::min( bMin[0], px ); bMax[0] = std::max( bMax[0], px );
			bMin[1] = std::min( bMin[1], py ); bMax[1] = std::max( bMax[1], py );
			bMin[2] = std::min( bMin[2], pz ); bMax[2] = std::max( bMax[2], pz );
			out.cpuPositions.push_back( px );
			out.cpuPositions.push_back( py );
			out.cpuPositions.push_back( pz );

			if ( hasNorm )
			{
				out.cpuNormals.push_back( cl.normals[(size_t)v * 3 + 0] );
				out.cpuNormals.push_back( cl.normals[(size_t)v * 3 + 1] );
				out.cpuNormals.push_back( cl.normals[(size_t)v * 3 + 2] );
			}
			else
			{
				out.cpuNormals.push_back( 0.0f );
				out.cpuNormals.push_back( 0.0f );
				out.cpuNormals.push_back( 1.0f );
			}

			if ( hasTan )
			{
				out.cpuTangents.push_back( cl.tangents[(size_t)v * 4 + 0] );
				out.cpuTangents.push_back( cl.tangents[(size_t)v * 4 + 1] );
				out.cpuTangents.push_back( cl.tangents[(size_t)v * 4 + 2] );
				out.cpuTangents.push_back( cl.tangents[(size_t)v * 4 + 3] );
			}
			else
			{
				out.cpuTangents.push_back( 1.0f );
				out.cpuTangents.push_back( 0.0f );
				out.cpuTangents.push_back( 0.0f );
				out.cpuTangents.push_back( 1.0f );
			}

			const float u0x = hasUv0 ? cl.uv0[(size_t)v * 2 + 0] : 0.0f;
			const float u0y = hasUv0 ? cl.uv0[(size_t)v * 2 + 1] : 0.0f;
			out.cpuUv0.push_back( u0x );
			out.cpuUv0.push_back( u0y );

			const float u1x = hasUv1 ? cl.uv1[(size_t)v * 2 + 0] : 0.0f;
			const float u1y = hasUv1 ? cl.uv1[(size_t)v * 2 + 1] : 0.0f;
			out.cpuUv1.push_back( u1x );
			out.cpuUv1.push_back( u1y );

			if ( hasUv2 )
			{
				out.cpuUv2.push_back( cl.uv2[(size_t)v * 2 + 0] );
				out.cpuUv2.push_back( cl.uv2[(size_t)v * 2 + 1] );
			}
			else if ( hasUv1 )
			{
				out.cpuUv2.push_back( u1x );
				out.cpuUv2.push_back( u1y );
			}
			else
			{
				out.cpuUv2.push_back( u0x );
				out.cpuUv2.push_back( u0y );
			}

			if ( hasColor )
			{
				out.cpuColors.push_back( cl.colors[(size_t)v * 4 + 0] );
				out.cpuColors.push_back( cl.colors[(size_t)v * 4 + 1] );
				out.cpuColors.push_back( cl.colors[(size_t)v * 4 + 2] );
				out.cpuColors.push_back( cl.colors[(size_t)v * 4 + 3] );
			}
			else
			{
				out.cpuColors.push_back( 255 );
				out.cpuColors.push_back( 255 );
				out.cpuColors.push_back( 255 );
				out.cpuColors.push_back( 255 );
			}
		}
		std::memcpy( meta.boundsMin, bMin, sizeof( bMin ) );
		std::memcpy( meta.boundsMax, bMax, sizeof( bMax ) );

		const uint32_t lodCount = (uint32_t)std::min<size_t>( cl.lods.size(), dfw::kMaxLods );
		meta.lodCount = lodCount;
		for ( uint32_t li = 0; li < lodCount; ++li )
		{
			const auto &lod = cl.lods[li];
			const uint32_t firstIdx = (uint32_t)out.indices.size();
			uint32_t validCount = 0;
			const size_t triEnd = ( lod.indices.size() / 3 ) * 3;
			for ( size_t k = 0; k < triEnd; k += 3 )
			{
				const uint32_t i0 = lod.indices[k + 0];
				const uint32_t i1 = lod.indices[k + 1];
				const uint32_t i2 = lod.indices[k + 2];
				if ( i0 < nv && i1 < nv && i2 < nv )
				{
					out.indices.push_back( baseVert + i0 );
					out.indices.push_back( baseVert + i1 );
					out.indices.push_back( baseVert + i2 );
					validCount += 3;
				}
			}
			meta.lods[li] = { firstIdx, validCount, lod.maxError };
		}
	}

	const uint32_t totalVerts = (uint32_t)( out.cpuPositions.size() / 3 );
	out.layout.totalVertices = totalVerts;
	if ( totalVerts == 0 )
		return out;

	// Pass 2: compute 16-byte-aligned SoA offsets matching vbo=0 Vulkan pipelines.
	const bool unitIdentity = ( identityLightByte == 255 );
	const uint64_t vec4Bytes = (uint64_t)totalVerts * 16ull;
	const uint64_t vec2Bytes = (uint64_t)totalVerts * 8ull;
	const uint64_t colBytes = (uint64_t)totalVerts * 4ull;

	uint64_t cur = 0;
	out.layout.xyzOffset = cur;
	cur = DfwAlignUp16( cur + vec4Bytes );

	out.layout.normalOffset = cur;
	out.layout.lightdirOffset = cur; // lightdir == (normal.xyz, 0.0f) for DFW clusters
	cur = DfwAlignUp16( cur + vec4Bytes );

	out.layout.tangentOffset = cur;
	cur = DfwAlignUp16( cur + vec4Bytes );

	out.layout.uv0Offset = cur;
	cur = DfwAlignUp16( cur + vec2Bytes );

	out.layout.uv1Offset = cur;
	cur = DfwAlignUp16( cur + vec2Bytes );

	out.layout.uv2Offset = cur;
	cur = DfwAlignUp16( cur + vec2Bytes );

	out.layout.colorExactOffset = cur;
	cur = DfwAlignUp16( cur + colBytes );

	out.layout.colorExactOpaqueOffset = cur;
	cur = DfwAlignUp16( cur + colBytes );

	out.layout.colorWhiteOffset = cur;
	cur = DfwAlignUp16( cur + colBytes );

	if ( unitIdentity )
	{
		out.layout.colorVertexOffset = out.layout.colorExactOffset;
		out.layout.colorVertexOpaqueOffset = out.layout.colorExactOpaqueOffset;
		out.layout.colorIdentityOffset = out.layout.colorWhiteOffset;
	}
	else
	{
		out.layout.colorVertexOffset = cur;
		cur = DfwAlignUp16( cur + colBytes );

		out.layout.colorVertexOpaqueOffset = cur;
		cur = DfwAlignUp16( cur + colBytes );

		out.layout.colorIdentityOffset = cur;
		cur = DfwAlignUp16( cur + colBytes );
	}

	out.layout.totalVboBytes = cur;
	out.vertexBytes.assign( (size_t)cur, 0u );

	float *dstXyz = reinterpret_cast<float *>( out.vertexBytes.data() + out.layout.xyzOffset );
	float *dstNorm = reinterpret_cast<float *>( out.vertexBytes.data() + out.layout.normalOffset );
	float *dstTan = reinterpret_cast<float *>( out.vertexBytes.data() + out.layout.tangentOffset );
	float *dstUv0 = reinterpret_cast<float *>( out.vertexBytes.data() + out.layout.uv0Offset );
	float *dstUv1 = reinterpret_cast<float *>( out.vertexBytes.data() + out.layout.uv1Offset );
	float *dstUv2 = reinterpret_cast<float *>( out.vertexBytes.data() + out.layout.uv2Offset );
	uint8_t *dstColExact = out.vertexBytes.data() + out.layout.colorExactOffset;
	uint8_t *dstColExactOp = out.vertexBytes.data() + out.layout.colorExactOpaqueOffset;
	uint8_t *dstColWhite = out.vertexBytes.data() + out.layout.colorWhiteOffset;

	for ( uint32_t v = 0; v < totalVerts; ++v )
	{
		dstXyz[(size_t)v * 4 + 0] = out.cpuPositions[(size_t)v * 3 + 0];
		dstXyz[(size_t)v * 4 + 1] = out.cpuPositions[(size_t)v * 3 + 1];
		dstXyz[(size_t)v * 4 + 2] = out.cpuPositions[(size_t)v * 3 + 2];
		dstXyz[(size_t)v * 4 + 3] = 1.0f;

		dstNorm[(size_t)v * 4 + 0] = out.cpuNormals[(size_t)v * 3 + 0];
		dstNorm[(size_t)v * 4 + 1] = out.cpuNormals[(size_t)v * 3 + 1];
		dstNorm[(size_t)v * 4 + 2] = out.cpuNormals[(size_t)v * 3 + 2];
		dstNorm[(size_t)v * 4 + 3] = 0.0f;
	}
	std::memcpy( dstTan, out.cpuTangents.data(), (size_t)vec4Bytes );
	std::memcpy( dstUv0, out.cpuUv0.data(), (size_t)vec2Bytes );
	std::memcpy( dstUv1, out.cpuUv1.data(), (size_t)vec2Bytes );
	std::memcpy( dstUv2, out.cpuUv2.data(), (size_t)vec2Bytes );
	std::memcpy( dstColExact, out.cpuColors.data(), (size_t)colBytes );
	std::memset( dstColWhite, 0xFF, (size_t)colBytes );

	for ( uint32_t v = 0; v < totalVerts; ++v )
	{
		dstColExactOp[(size_t)v * 4 + 0] = out.cpuColors[(size_t)v * 4 + 0];
		dstColExactOp[(size_t)v * 4 + 1] = out.cpuColors[(size_t)v * 4 + 1];
		dstColExactOp[(size_t)v * 4 + 2] = out.cpuColors[(size_t)v * 4 + 2];
		dstColExactOp[(size_t)v * 4 + 3] = 255u;
	}

	if ( !unitIdentity )
	{
		const float idScale = (float)identityLightByte / 255.0f;
		uint8_t *dstColVert = out.vertexBytes.data() + out.layout.colorVertexOffset;
		uint8_t *dstColVertOp = out.vertexBytes.data() + out.layout.colorVertexOpaqueOffset;
		uint8_t *dstColIdent = out.vertexBytes.data() + out.layout.colorIdentityOffset;
		for ( uint32_t v = 0; v < totalVerts; ++v )
		{
			const uint8_t r = (uint8_t)( (float)out.cpuColors[(size_t)v * 4 + 0] * idScale );
			const uint8_t g = (uint8_t)( (float)out.cpuColors[(size_t)v * 4 + 1] * idScale );
			const uint8_t b = (uint8_t)( (float)out.cpuColors[(size_t)v * 4 + 2] * idScale );
			const uint8_t a = out.cpuColors[(size_t)v * 4 + 3];
			dstColVert[(size_t)v * 4 + 0] = r;
			dstColVert[(size_t)v * 4 + 1] = g;
			dstColVert[(size_t)v * 4 + 2] = b;
			dstColVert[(size_t)v * 4 + 3] = a;

			dstColVertOp[(size_t)v * 4 + 0] = r;
			dstColVertOp[(size_t)v * 4 + 1] = g;
			dstColVertOp[(size_t)v * 4 + 2] = b;
			dstColVertOp[(size_t)v * 4 + 3] = 255u;

			dstColIdent[(size_t)v * 4 + 0] = identityLightByte;
			dstColIdent[(size_t)v * 4 + 1] = identityLightByte;
			dstColIdent[(size_t)v * 4 + 2] = identityLightByte;
			dstColIdent[(size_t)v * 4 + 3] = 255u;
		}
	}

	return out;
}

// WLD-05: choose discrete LOD index [0..lodCount-1] for a world cluster based
// on closest-point distance from viewOrigin to its local AABB.
// baseDist <= 0 disables distance LOD (always returns 0).
// Thresholds double each level: LOD 1 at baseDist, LOD 2 at 2*baseDist, etc.
template <typename LodEntry>
inline uint32_t DfwSelectClusterLod( const float boundsMin[3],
									 const float boundsMax[3],
									 const float viewOrigin[3],
									 uint32_t lodCount,
									 const LodEntry *lods,
									 float baseDist,
									 int lodBias )
{
	if ( lodCount <= 1u || !lods || baseDist <= 0.0f )
		return 0u;

	float distSq = 0.0f;
	for ( int a = 0; a < 3; ++a )
	{
		float d = 0.0f;
		if ( viewOrigin[a] < boundsMin[a] )
			d = boundsMin[a] - viewOrigin[a];
		else if ( viewOrigin[a] > boundsMax[a] )
			d = viewOrigin[a] - boundsMax[a];
		distSq += d * d;
	}
	const float dist = std::sqrt( distSq );

	uint32_t selected = 0u;
	float threshold = baseDist;
	for ( uint32_t li = 1u; li < lodCount; ++li )
	{
		if ( lods[li].numIndexes > 0u && dist >= threshold )
			selected = li;
		threshold *= 2.0f;
	}

	int biased = (int)selected + lodBias;
	if ( biased < 0 )
		biased = 0;
	if ( biased >= (int)lodCount )
		biased = (int)lodCount - 1;
	selected = (uint32_t)biased;

	while ( selected > 0u && lods[selected].numIndexes == 0u )
		--selected;
	return selected;
}

// ENG-30: Resolves the effective shader lightmap index for a DFW cluster.
// Dynamic brush entities (modelIdx > 0, e.g. func_static/func_usable trees)
// without a baked lightmap and without per-vertex colors must use LIGHTMAP_NONE
// (entity lightgrid via R_SetupEntityLighting) instead of LIGHTMAP_BY_VERTEX
// (which falls back to fullbright white vertex colors).
inline int DfwResolveClusterLightmap( uint32_t modelIdx,
									  int rawLightmapNum,
									  uint32_t attrBits,
									  int numLightmaps,
									  int lightmapNone,
									  int lightmapByVertex ) noexcept
{
	int ln = rawLightmapNum;
	if ( ln >= numLightmaps )
		ln = lightmapByVertex;
	if ( ln < 0 && modelIdx > 0u && ( attrBits & dfw::kAttrColor ) == 0u )
		return lightmapNone;
	return ln;
}

// Detects baked BSP prop clusters that were split per-triangle into sub-texel
// auto-packed UV1 charts (causing harsh black/white triangle faceting) while
// still retaining smooth q3map vertex colors in the cluster stream.
inline bool DfwClusterHasSubpixelAutoLm( const dfw::Cluster &cl,
										 int lmWidth,
										 int lmHeight ) noexcept
{
	if ( cl.modelIdx != 0u || cl.lightmapNum < 0 || lmWidth <= 0 || lmHeight <= 0 )
		return false;
	if ( ( cl.attrBits & ( dfw::kAttrUv1 | dfw::kAttrColor ) ) != ( dfw::kAttrUv1 | dfw::kAttrColor ) )
		return false;
	if ( cl.lods.empty() || cl.lods[0].indices.size() < 12u )
		return false;
	const uint32_t vcount = cl.VertexCount();
	if ( vcount != cl.lods[0].indices.size() || cl.uv1.size() < (size_t)vcount * 2u ||
		 cl.colors.size() < (size_t)vcount * 4u )
		return false;

	bool hasNonWhiteColor = false;
	for ( size_t i = 0; i + 3u < cl.colors.size(); i += 4u )
	{
		if ( cl.colors[i] < 250u || cl.colors[i + 1u] < 250u || cl.colors[i + 2u] < 250u )
		{
			hasNonWhiteColor = true;
			break;
		}
	}
	if ( !hasNonWhiteColor )
		return false;

	const auto &idx = cl.lods[0].indices;
	const size_t totalTris = idx.size() / 3u;
	const size_t sampleTris = std::min<size_t>( totalTris, 128u );
	double sumMinSpanPx = 0.0;
	for ( size_t t = 0; t < sampleTris; ++t )
	{
		const uint32_t i0 = idx[t * 3u + 0u];
		const uint32_t i1 = idx[t * 3u + 1u];
		const uint32_t i2 = idx[t * 3u + 2u];
		if ( i0 >= vcount || i1 >= vcount || i2 >= vcount )
			continue;
		const float u0 = cl.uv1[(size_t)i0 * 2u], v0 = cl.uv1[(size_t)i0 * 2u + 1u];
		const float u1 = cl.uv1[(size_t)i1 * 2u], v1 = cl.uv1[(size_t)i1 * 2u + 1u];
		const float u2 = cl.uv1[(size_t)i2 * 2u], v2 = cl.uv1[(size_t)i2 * 2u + 1u];
		const float duPx = ( std::max( { u0, u1, u2 } ) - std::min( { u0, u1, u2 } ) ) * (float)lmWidth;
		const float dvPx = ( std::max( { v0, v1, v2 } ) - std::min( { v0, v1, v2 } ) ) * (float)lmHeight;
		sumMinSpanPx += (double)std::min( duPx, dvPx );
	}
	return ( sumMinSpanPx / (double)sampleTris ) < 1.5;
}
