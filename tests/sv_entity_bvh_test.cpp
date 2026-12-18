/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for SvEntityBvh (ARC-95: 3D dynamic AABB BVH replacing worldSector_t).

#include "server/sv_entity_bvh.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

static int gFailures = 0;

#define EXPECT( cond, msg )                                                      \
	do {                                                                         \
		if ( !( cond ) ) {                                                       \
			std::fprintf( stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg ); \
			++gFailures;                                                         \
		}                                                                        \
	} while ( 0 )

static void ValidateTree( const SvEntityBvh &bvh )
{
	const auto &nodes = bvh.Nodes();
	const int root = bvh.Root();
	if ( root == SvEntityBvh::kNull )
	{
		EXPECT( bvh.LeafCount() == 0, "empty root must have 0 leaves" );
		return;
	}
	EXPECT( nodes[root].parent == SvEntityBvh::kNull, "root parent must be kNull" );

	int visitedLeaves = 0;
	std::vector<int> stack{ root };
	int visits = 0;
	while ( !stack.empty() )
	{
		const int idx = stack.back();
		stack.pop_back();
		++visits;
		if ( visits > (int)nodes.size() + 4 )
		{
			EXPECT( false, "cycle detected in SvEntityBvh" );
			return;
		}
		const auto &n = nodes[idx];
		if ( n.IsLeaf() )
		{
			EXPECT( n.height == 0, "leaf height must be 0" );
			EXPECT( n.right == SvEntityBvh::kNull, "leaf right must be kNull" );
			++visitedLeaves;
		}
		else
		{
			EXPECT( n.left >= 0 && n.right >= 0, "internal node must have both children" );
			const auto &l = nodes[n.left];
			const auto &r = nodes[n.right];
			EXPECT( l.parent == idx && r.parent == idx, "child parent pointer mismatch" );
			EXPECT( n.height == 1 + std::max( l.height, r.height ), "internal height mismatch" );
			for ( int a = 0; a < 3; ++a )
			{
				const float expectedMin = std::min( l.mins[a], r.mins[a] );
				const float expectedMax = std::max( l.maxs[a], r.maxs[a] );
				EXPECT( std::fabs( n.mins[a] - expectedMin ) < 1e-5f, "internal mins mismatch" );
				EXPECT( std::fabs( n.maxs[a] - expectedMax ) < 1e-5f, "internal maxs mismatch" );
			}
			stack.push_back( n.left );
			stack.push_back( n.right );
		}
	}
	EXPECT( visitedLeaves == bvh.LeafCount(), "reachable leaf count mismatch" );
}

struct BoxRec
{
	int   entNum;
	int   handle;
	float mins[3];
	float maxs[3];
	bool  alive;
};

static void TestBruteForceEquivalenceAndDynamicUpdates()
{
	SvEntityBvh bvh;
	std::mt19937 rng( 0xDF3A95u );
	std::uniform_real_distribution<float> posDist( -4000.0f, 4000.0f );
	std::uniform_real_distribution<float> halfDist( 4.0f, 128.0f );

	std::vector<BoxRec> boxes;
	constexpr int kCount = 600;
	boxes.reserve( kCount );

	for ( int i = 0; i < kCount; ++i )
	{
		BoxRec r{};
		r.entNum = i;
		for ( int a = 0; a < 3; ++a )
		{
			const float c = posDist( rng );
			const float h = halfDist( rng );
			r.mins[a] = c - h;
			r.maxs[a] = c + h;
		}
		r.handle = bvh.Insert( r.entNum, r.mins, r.maxs );
		r.alive = true;
		EXPECT( r.handle > 0, "handle must be > 0" );
		boxes.push_back( r );
	}
	ValidateTree( bvh );
	EXPECT( bvh.LeafCount() == kCount, "leaf count after insert" );

	// Remove half and reinsert a quarter at new positions (dynamic move).
	for ( int i = 0; i < kCount; i += 2 )
	{
		bvh.Remove( boxes[i].handle );
		boxes[i].handle = 0;
		boxes[i].alive = false;
	}
	ValidateTree( bvh );
	EXPECT( bvh.LeafCount() == kCount / 2, "leaf count after remove" );

	for ( int i = 0; i < kCount; i += 4 )
	{
		for ( int a = 0; a < 3; ++a )
		{
			const float c = posDist( rng );
			const float h = halfDist( rng );
			boxes[i].mins[a] = c - h;
			boxes[i].maxs[a] = c + h;
		}
		boxes[i].handle = bvh.Insert( boxes[i].entNum, boxes[i].mins, boxes[i].maxs );
		boxes[i].alive = true;
	}
	ValidateTree( bvh );

	// Compare 300 random 3D AABB queries against brute-force oracle.
	std::vector<int> got;
	std::vector<int> expected;
	for ( int q = 0; q < 300; ++q )
	{
		float qMins[3], qMaxs[3];
		for ( int a = 0; a < 3; ++a )
		{
			const float c = posDist( rng );
			const float h = halfDist( rng ) * 4.0f;
			qMins[a] = c - h;
			qMaxs[a] = c + h;
		}
		got.clear();
		expected.clear();
		bvh.Query( qMins, qMaxs, [&]( int ent ) {
			got.push_back( ent );
			return true;
		} );
		for ( const auto &b : boxes )
		{
			if ( b.alive && SvEntityBvh::BoxesOverlap( qMins, qMaxs, b.mins, b.maxs ) )
				expected.push_back( b.entNum );
		}
		std::sort( got.begin(), got.end() );
		std::sort( expected.begin(), expected.end() );
		if ( got != expected )
		{
			EXPECT( false, "BVH query result diverges from brute-force oracle" );
			break;
		}
	}

	// Early-stop test (maxcount).
	const float hugeMins[3] = { -1e6f, -1e6f, -1e6f };
	const float hugeMaxs[3] = { 1e6f, 1e6f, 1e6f };
	int stopped = 0;
	bvh.Query( hugeMins, hugeMaxs, [&]( int ) {
		++stopped;
		return stopped < 7;
	} );
	EXPECT( stopped == 7, "Query must stop immediately when callback returns false" );

	// Remove all remaining entities.
	for ( auto &b : boxes )
	{
		if ( b.alive )
		{
			bvh.Remove( b.handle );
			b.handle = 0;
			b.alive = false;
		}
	}
	ValidateTree( bvh );
	EXPECT( bvh.LeafCount() == 0 && bvh.Height() == 0, "empty tree after removing all" );
}

static void TestSorted3DVerticalBalance()
{
	// Pathological case for legacy 2D worldSector_t: 1024 entities stacked along Z
	// at identical X/Y. AVL balancing must keep height O(log N).
	SvEntityBvh bvh;
	for ( int i = 0; i < 1024; ++i )
	{
		const float z = (float)i * 64.0f;
		const float mins[3] = { -16.0f, -16.0f, z };
		const float maxs[3] = { 16.0f, 16.0f, z + 32.0f };
		bvh.Insert( i, mins, maxs );
	}
	ValidateTree( bvh );
	EXPECT( bvh.Height() <= 16, "AVL-balanced 1024-leaf vertical stack height must be <= 16" );

	// Exact touching-boundary overlap on Z slice for entity 512.
	const float qMins[3] = { -1.0f, -1.0f, 512.0f * 64.0f + 32.0f };
	const float qMaxs[3] = { 1.0f, 1.0f, 512.0f * 64.0f + 32.0f };
	std::vector<int> hits;
	bvh.Query( qMins, qMaxs, [&]( int ent ) {
		hits.push_back( ent );
		return true;
	} );
	EXPECT( hits.size() == 1 && hits[0] == 512, "inclusive touching boundary must match entity 512" );
}

static void TestQueryFilteredAndForEachLeaf()
{
	SvEntityBvh bvh;
	for ( int i = 0; i < 64; ++i )
	{
		const float x = (float)i * 100.0f;
		const float mins[3] = { x, 0.0f, 0.0f };
		const float maxs[3] = { x + 40.0f, 40.0f, 40.0f };
		bvh.Insert( i, mins, maxs );
	}

	// Two-box intersection predicate (PVS box [0..1500] AND area box [500..2500] -> [500..1500]).
	const float pvsMins[3]  = {    0.0f, -10.0f, -10.0f };
	const float pvsMaxs[3]  = { 1500.0f,  50.0f,  50.0f };
	const float areaMins[3] = {  500.0f, -10.0f, -10.0f };
	const float areaMaxs[3] = { 2500.0f,  50.0f,  50.0f };

	int visitedNodes = 0;
	std::vector<int> filtered;
	bvh.QueryFiltered(
		[&]( const float nMins[3], const float nMaxs[3] ) -> bool {
			++visitedNodes;
			return SvEntityBvh::BoxesOverlap( nMins, nMaxs, pvsMins, pvsMaxs )
				&& SvEntityBvh::BoxesOverlap( nMins, nMaxs, areaMins, areaMaxs );
		},
		[&]( int ent ) -> bool {
			filtered.push_back( ent );
			return true;
		} );
	std::sort( filtered.begin(), filtered.end() );
	// Entities i=5..15 overlap [500..1500] (entity 5 is [500..540], entity 15 is [1500..1540]).
	EXPECT( filtered.size() == 11 && filtered.front() == 5 && filtered.back() == 15,
		"QueryFiltered two-box predicate matches exact overlapping leaves" );
	EXPECT( visitedNodes < bvh.NodeCount(), "QueryFiltered prunes outside subtrees" );

	int allLeaves = 0;
	bvh.ForEachLeaf( [&]( int ) -> bool {
		++allLeaves;
		return true;
	} );
	EXPECT( allLeaves == 64, "ForEachLeaf visits every linked leaf" );
}

int main()
{
	TestBruteForceEquivalenceAndDynamicUpdates();
	TestSorted3DVerticalBalance();
	TestQueryFilteredAndForEachLeaf();
	if ( gFailures != 0 )
	{
		std::fprintf( stderr, "sv_entity_bvh_test: %d failure(s)\n", gFailures );
		return 1;
	}
	std::printf( "sv_entity_bvh_test: ALL PASS\n" );
	return 0;
}
