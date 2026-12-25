/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "render/vulkan/tr_dfw_vbo_pack.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace
{

int gFails = 0;

#define CHECK( expr )                                                                           \
	do                                                                                          \
	{                                                                                           \
		if ( !( expr ) )                                                                        \
		{                                                                                       \
			std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr );              \
			++gFails;                                                                           \
		}                                                                                       \
	} while ( 0 )

bool NearF( float a, float b, float eps = 1e-4f )
{
	return std::fabs( a - b ) <= eps;
}

dfw::Cluster MakeGridCluster( uint32_t gridW, uint32_t gridH, bool withUv1, bool withUv2, bool withColor, bool withTan )
{
	dfw::Cluster cl;
	cl.attrBits = 0;
	if ( withUv1 ) cl.attrBits |= dfw::kAttrUv1;
	if ( withUv2 ) cl.attrBits |= dfw::kAttrUv2;
	if ( withColor ) cl.attrBits |= dfw::kAttrColor;
	if ( withTan ) cl.attrBits |= dfw::kAttrTangent;

	const uint32_t nv = gridW * gridH;
	cl.positions.resize( (size_t)nv * 3 );
	cl.normals.resize( (size_t)nv * 3 );
	cl.uv0.resize( (size_t)nv * 2 );
	if ( withUv1 ) cl.uv1.resize( (size_t)nv * 2 );
	if ( withUv2 ) cl.uv2.resize( (size_t)nv * 2 );
	if ( withColor ) cl.colors.resize( (size_t)nv * 4 );
	if ( withTan ) cl.tangents.resize( (size_t)nv * 4 );

	for ( uint32_t y = 0; y < gridH; ++y )
	{
		for ( uint32_t x = 0; x < gridW; ++x )
		{
			const uint32_t v = y * gridW + x;
			cl.positions[v * 3 + 0] = (float)x * 16.0f;
			cl.positions[v * 3 + 1] = (float)y * 16.0f;
			cl.positions[v * 3 + 2] = 4.0f;
			cl.normals[v * 3 + 0] = 0.0f;
			cl.normals[v * 3 + 1] = 0.0f;
			cl.normals[v * 3 + 2] = 1.0f;
			cl.uv0[v * 2 + 0] = (float)x / (float)gridW;
			cl.uv0[v * 2 + 1] = (float)y / (float)gridH;
			if ( withUv1 )
			{
				cl.uv1[v * 2 + 0] = 0.25f;
				cl.uv1[v * 2 + 1] = 0.75f;
			}
			if ( withUv2 )
			{
				cl.uv2[v * 2 + 0] = 0.5f;
				cl.uv2[v * 2 + 1] = 0.125f;
			}
			if ( withColor )
			{
				cl.colors[v * 4 + 0] = 80u;
				cl.colors[v * 4 + 1] = 100u;
				cl.colors[v * 4 + 2] = 120u;
				cl.colors[v * 4 + 3] = 200u;
			}
			if ( withTan )
			{
				cl.tangents[v * 4 + 0] = 0.0f;
				cl.tangents[v * 4 + 1] = 1.0f;
				cl.tangents[v * 4 + 2] = 0.0f;
				cl.tangents[v * 4 + 3] = -1.0f;
			}
		}
	}

	dfw::Lod lod0;
	lod0.maxError = 0.0f;
	for ( uint32_t y = 0; y + 1 < gridH; ++y )
	{
		for ( uint32_t x = 0; x + 1 < gridW; ++x )
		{
			const uint32_t a = y * gridW + x;
			const uint32_t b = a + 1;
			const uint32_t c = a + gridW;
			const uint32_t d = c + 1;
			lod0.indices.push_back( a );
			lod0.indices.push_back( b );
			lod0.indices.push_back( d );
			lod0.indices.push_back( a );
			lod0.indices.push_back( d );
			lod0.indices.push_back( c );
		}
	}
	cl.lods.push_back( std::move( lod0 ) );

	// Coarse LOD1 (single quad covering outer corners).
	dfw::Lod lod1;
	lod1.maxError = 2.5f;
	lod1.indices = { 0, gridW - 1, nv - 1, 0, nv - 1, ( gridH - 1 ) * gridW };
	cl.lods.push_back( std::move( lod1 ) );

	return cl;
}

void TestOversizedClusterExceedsLegacyTessLimit()
{
	// 80 x 80 = 6400 vertices in a single cluster (> legacy SHADER_MAX_VERTEXES = 4096).
	dfw::World w;
	w.clusters.push_back( MakeGridCluster( 80, 80, true, false, true, true ) );
	w.clusters.push_back( MakeGridCluster( 4, 4, false, false, false, false ) );

	std::vector<uint8_t> autoFlags( w.clusters.size(), 0 );
	const DfwPackedWorldVbo packed = DfwPackWorldVbo( w, autoFlags, /*identityLightByte=*/255 );

	CHECK( packed.clusters.size() == 2 );
	CHECK( packed.layout.totalVertices == 6400u + 16u );
	CHECK( packed.clusters[0].baseVertex == 0u );
	CHECK( packed.clusters[0].numVertices == 6400u );
	CHECK( packed.clusters[0].lodCount == 2u );
	CHECK( packed.clusters[0].lods[0].firstIndex == 0u );
	CHECK( packed.clusters[0].lods[0].numIndexes == 79u * 79u * 6u );
	CHECK( packed.clusters[0].lods[1].numIndexes == 6u );
	CHECK( NearF( packed.clusters[0].lods[1].maxError, 2.5f ) );

	// Second cluster's indices must be pre-biased by baseVertex = 6400.
	CHECK( packed.clusters[1].baseVertex == 6400u );
	CHECK( packed.clusters[1].numVertices == 16u );
	const uint32_t c1First = packed.clusters[1].lods[0].firstIndex;
	const uint32_t c1Count = packed.clusters[1].lods[0].numIndexes;
	CHECK( c1Count == 3u * 3u * 6u );
	for ( uint32_t i = 0; i < c1Count; ++i )
	{
		const uint32_t idx = packed.indices[c1First + i];
		CHECK( idx >= 6400u && idx < 6416u );
	}

	// All SoA stream offsets must be 16-byte aligned; lightdir shares normal; unit identity shares color buffers.
	CHECK( ( packed.layout.xyzOffset & 15ull ) == 0 );
	CHECK( ( packed.layout.normalOffset & 15ull ) == 0 );
	CHECK( packed.layout.lightdirOffset == packed.layout.normalOffset );
	CHECK( ( packed.layout.tangentOffset & 15ull ) == 0 );
	CHECK( ( packed.layout.uv0Offset & 15ull ) == 0 );
	CHECK( ( packed.layout.uv1Offset & 15ull ) == 0 );
	CHECK( ( packed.layout.uv2Offset & 15ull ) == 0 );
	CHECK( ( packed.layout.colorExactOffset & 15ull ) == 0 );
	CHECK( ( packed.layout.colorExactOpaqueOffset & 15ull ) == 0 );
	CHECK( ( packed.layout.colorWhiteOffset & 15ull ) == 0 );
	CHECK( packed.layout.colorVertexOffset == packed.layout.colorExactOffset );
	CHECK( packed.layout.colorVertexOpaqueOffset == packed.layout.colorExactOpaqueOffset );
	CHECK( packed.layout.colorIdentityOffset == packed.layout.colorWhiteOffset );

	// FMT-19: .dfw vertex colors are direct (no overbright shift): (80, 100, 120, 200).
	const uint8_t *colExact = packed.vertexBytes.data() + packed.layout.colorExactOffset;
	const uint8_t *colExactOp = packed.vertexBytes.data() + packed.layout.colorExactOpaqueOffset;
	CHECK( colExact[0] == 80u && colExact[1] == 100u && colExact[2] == 120u && colExact[3] == 200u );
	CHECK( colExactOp[0] == 80u && colExactOp[1] == 100u && colExactOp[2] == 120u && colExactOp[3] == 255u );

	// Check UV2 fallback: cluster 0 has uv1 (0.25, 0.75) and no uv2 -> uv2 must equal uv1.
	const float *uv2 = reinterpret_cast<const float *>( packed.vertexBytes.data() + packed.layout.uv2Offset );
	CHECK( NearF( uv2[0], 0.25f ) && NearF( uv2[1], 0.75f ) );

	// Check fallback tangent on cluster 1 (no kAttrTangent) -> (1, 0, 0, 1).
	const float *tan1 = reinterpret_cast<const float *>( packed.vertexBytes.data() + packed.layout.tangentOffset ) + 6400u * 4u;
	CHECK( NearF( tan1[0], 1.0f ) && NearF( tan1[1], 0.0f ) && NearF( tan1[2], 0.0f ) && NearF( tan1[3], 1.0f ) );
}

void TestNonUnitIdentityLight()
{
	dfw::World w;
	w.clusters.push_back( MakeGridCluster( 2, 2, true, true, true, false ) );

	std::vector<uint8_t> autoFlags = { 0 };
	// Direct color (80, 100, 120, 200); identityLightByte = 128 (~0.502) -> ~(40, 50, 60, 200).
	const DfwPackedWorldVbo packed = DfwPackWorldVbo( w, autoFlags, /*identityLightByte=*/128 );

	CHECK( packed.layout.colorVertexOffset != packed.layout.colorExactOffset );
	CHECK( packed.layout.colorVertexOpaqueOffset != packed.layout.colorExactOpaqueOffset );
	CHECK( packed.layout.colorIdentityOffset != packed.layout.colorWhiteOffset );

	const uint8_t *colExact = packed.vertexBytes.data() + packed.layout.colorExactOffset;
	const uint8_t *colVert = packed.vertexBytes.data() + packed.layout.colorVertexOffset;
	const uint8_t *colVertOp = packed.vertexBytes.data() + packed.layout.colorVertexOpaqueOffset;
	const uint8_t *colIdent = packed.vertexBytes.data() + packed.layout.colorIdentityOffset;
	const uint8_t *colWhite = packed.vertexBytes.data() + packed.layout.colorWhiteOffset;

	CHECK( colExact[0] == 80u && colExact[1] == 100u && colExact[2] == 120u && colExact[3] == 200u );
	CHECK( colVert[0] == 40u && colVert[1] == 50u && colVert[2] == 60u && colVert[3] == 200u );
	CHECK( colVertOp[0] == 40u && colVertOp[1] == 50u && colVertOp[2] == 60u && colVertOp[3] == 255u );
	CHECK( colIdent[0] == 128u && colIdent[1] == 128u && colIdent[2] == 128u && colIdent[3] == 255u );
	CHECK( colWhite[0] == 255u && colWhite[1] == 255u && colWhite[2] == 255u && colWhite[3] == 255u );

	// Explicit UV2 preserved when kAttrUv2 is set.
	const float *uv2 = reinterpret_cast<const float *>( packed.vertexBytes.data() + packed.layout.uv2Offset );
	CHECK( NearF( uv2[0], 0.5f ) && NearF( uv2[1], 0.125f ) );
}

void TestAutoSpriteCollapse3x3ToSingleQuad()
{
	// Baked 3x3 Bezier lamp glow (9 verts, 24 indices) -> must collapse to 4 verts, 6 indices.
	dfw::World w;
	w.clusters.push_back( MakeGridCluster( 3, 3, false, false, true, false ) );

	std::vector<uint8_t> autoFlags = { 1 };
	const DfwPackedWorldVbo packed = DfwPackWorldVbo( w, autoFlags, 255 );

	CHECK( packed.clusters.size() == 1 );
	CHECK( packed.clusters[0].collapsedAutoSprite );
	CHECK( packed.clusters[0].numVertices == 4u );
	CHECK( packed.clusters[0].lodCount == 1u );
	CHECK( packed.clusters[0].lods[0].numIndexes == 6u );
	CHECK( packed.layout.totalVertices == 4u );
	CHECK( packed.indices.size() == 6u );
}

void TestSelectClusterLod()
{
	const float bMin[3] = { -100.0f, -100.0f, 0.0f };
	const float bMax[3] = { 100.0f, 100.0f, 200.0f };
	const DfwClusterLodRange lods[4] = {
		{ 0u, 300u, 0.0f },
		{ 300u, 150u, 0.02f },
		{ 450u, 75u, 0.06f },
		{ 525u, 36u, 0.12f },
	};

	// Inside AABB -> dist = 0 -> LOD 0.
	const float inside[3] = { 0.0f, 0.0f, 50.0f };
	CHECK( DfwSelectClusterLod( bMin, bMax, inside, 4u, lods, 4000.0f, 0 ) == 0u );

	// Closest-point distance 3999 -> LOD 0; 4000 -> LOD 1; 8000 -> LOD 2; 16000 -> LOD 3.
	const float justUnder[3] = { 4099.0f, 0.0f, 50.0f };
	const float atLod1[3] = { 4100.0f, 0.0f, 50.0f };
	const float atLod2[3] = { 8100.0f, 0.0f, 50.0f };
	const float atLod3[3] = { 16100.0f, 0.0f, 50.0f };
	CHECK( DfwSelectClusterLod( bMin, bMax, justUnder, 4u, lods, 4000.0f, 0 ) == 0u );
	CHECK( DfwSelectClusterLod( bMin, bMax, atLod1, 4u, lods, 4000.0f, 0 ) == 1u );
	CHECK( DfwSelectClusterLod( bMin, bMax, atLod2, 4u, lods, 4000.0f, 0 ) == 2u );
	CHECK( DfwSelectClusterLod( bMin, bMax, atLod3, 4u, lods, 4000.0f, 0 ) == 3u );

	// Kill-switch baseDist <= 0 always returns LOD 0 even with positive lodBias.
	CHECK( DfwSelectClusterLod( bMin, bMax, atLod3, 4u, lods, 0.0f, 2 ) == 0u );

	// Bias shifts and clamps cleanly.
	CHECK( DfwSelectClusterLod( bMin, bMax, inside, 4u, lods, 4000.0f, 1 ) == 1u );
	CHECK( DfwSelectClusterLod( bMin, bMax, atLod2, 4u, lods, 4000.0f, -1 ) == 1u );
	CHECK( DfwSelectClusterLod( bMin, bMax, atLod3, 4u, lods, 4000.0f, 5 ) == 3u );

	// Empty intermediate LOD slot falls back to populated coarser/finer valid LOD.
	const DfwClusterLodRange sparse[3] = {
		{ 0u, 300u, 0.0f },
		{ 300u, 0u, 0.02f },
		{ 300u, 75u, 0.06f },
	};
	CHECK( DfwSelectClusterLod( bMin, bMax, atLod1, 3u, sparse, 4000.0f, 0 ) == 0u );
	CHECK( DfwSelectClusterLod( bMin, bMax, atLod2, 3u, sparse, 4000.0f, 0 ) == 2u );
	CHECK( DfwSelectClusterLod( bMin, bMax, inside, 3u, sparse, 4000.0f, 1 ) == 0u );
}

void TestResolveClusterLightmapForUnlitBrushEntity()
{
	constexpr int kLmNone = -1;
	constexpr int kLmByVertex = -3;

	// Dynamic brush entity (modelIdx > 0) with no lightmap and no baked vertex color
	// must use LIGHTMAP_NONE (entity lightgrid), not LIGHTMAP_BY_VERTEX (white fallback).
	CHECK( DfwResolveClusterLightmap( 5u, kLmByVertex, dfw::kAttrTangent, 64, kLmNone, kLmByVertex ) == kLmNone );
	CHECK( DfwResolveClusterLightmap( 19u, 99, dfw::kAttrUv1 | dfw::kAttrTangent, 64, kLmNone, kLmByVertex ) == kLmNone );

	// Dynamic brush entity WITH explicit vertex color keeps LIGHTMAP_BY_VERTEX.
	CHECK( DfwResolveClusterLightmap( 5u, kLmByVertex, dfw::kAttrColor, 64, kLmNone, kLmByVertex ) == kLmByVertex );

	// Dynamic brush entity WITH valid lightmap keeps its lightmap.
	CHECK( DfwResolveClusterLightmap( 5u, 12, 0u, 64, kLmNone, kLmByVertex ) == 12 );

	// World model (modelIdx == 0) keeps LIGHTMAP_BY_VERTEX when unlightmapped.
	CHECK( DfwResolveClusterLightmap( 0u, kLmByVertex, 0u, 64, kLmNone, kLmByVertex ) == kLmByVertex );

	// Sub-texel per-triangle auto-packed prop with baked vertex colors falls back to vertex lighting.
	dfw::Cluster prop{};
	prop.modelIdx = 0u;
	prop.lightmapNum = 5;
	prop.attrBits = dfw::kAttrUv1 | dfw::kAttrColor;
	prop.lods.emplace_back();
	auto &lod = prop.lods.back();
	for ( uint32_t t = 0; t < 6u; ++t )
	{
		for ( uint32_t k = 0; k < 3u; ++k )
		{
			prop.positions.insert( prop.positions.end(), { (float)t, (float)k, 0.0f } );
			prop.normals.insert( prop.normals.end(), { 0.0f, 0.0f, 1.0f } );
			prop.uv0.insert( prop.uv0.end(), { 0.0f, 0.0f } );
			// 1.0 x 0.3 texel triangle on a 256x256 lightmap page.
			const float u = ( k == 1u ) ? ( 1.0f / 256.0f ) : 0.0f;
			const float v = ( k == 2u ) ? ( 0.3f / 256.0f ) : 0.0f;
			prop.uv1.insert( prop.uv1.end(), { u, v } );
			prop.colors.insert( prop.colors.end(), { 180u, 190u, 210u, 255u } );
			lod.indices.push_back( t * 3u + k );
		}
	}
	CHECK( DfwClusterHasSubpixelAutoLm( prop, 256, 256 ) );

	// Large normal lightmapped chart (>1.5 texels tall) stays lightmapped.
	for ( size_t i = 0; i < prop.uv1.size(); i += 2u )
	{
		prop.uv1[i] *= 16.0f;
		prop.uv1[i + 1u] *= 16.0f;
	}
	CHECK( !DfwClusterHasSubpixelAutoLm( prop, 256, 256 ) );
}

} // namespace

int main()
{
	TestOversizedClusterExceedsLegacyTessLimit();
	TestNonUnitIdentityLight();
	TestAutoSpriteCollapse3x3ToSingleQuad();
	TestSelectClusterLod();
	TestResolveClusterLightmapForUnlitBrushEntity();

	if ( gFails == 0 )
	{
		std::printf( "dfw_vbo_pack_test: PASS\n" );
		return 0;
	}
	std::fprintf( stderr, "dfw_vbo_pack_test: %d failure(s)\n", gFails );
	return 1;
}
