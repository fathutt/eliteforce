/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_SERVER_SV_ENTITY_BVH_H
#define DF3_SERVER_SV_ENTITY_BVH_H

// 3D dynamic AABB BVH for server entity spatial queries (ARC-95).
// Replaces legacy Quake 2D worldSector_t BSP sector arrays.

#include <algorithm>
#include <cassert>
#include <cstdint>
#include <vector>

class SvEntityBvh
{
public:
	static constexpr int kNull = -1;

	struct Node
	{
		float mins[3] = { 0.0f, 0.0f, 0.0f };
		float maxs[3] = { 0.0f, 0.0f, 0.0f };
		int   parent  = kNull;
		int   left    = kNull;
		int   right   = kNull;
		int   height  = -1; // -1 = free, 0 = leaf, >= 1 = internal
		int   entNum  = -1;

		bool IsLeaf() const { return left == kNull; }
	};

	void Clear()
	{
		nodes_.clear();
		root_ = kNull;
		freeList_ = kNull;
		leafCount_ = 0;
	}

	// Returns a 1-based handle (> 0). Handle 0 always represents "unlinked".
	int Insert( int entNum, const float mins[3], const float maxs[3] )
	{
		const int leaf = AllocNode();
		Node &ln = nodes_[leaf];
		for ( int i = 0; i < 3; ++i )
		{
			ln.mins[i] = mins[i];
			ln.maxs[i] = maxs[i];
		}
		ln.parent = kNull;
		ln.left = kNull;
		ln.right = kNull;
		ln.height = 0;
		ln.entNum = entNum;

		InsertLeaf( leaf );
		++leafCount_;
		return leaf + 1;
	}

	void Remove( int handle )
	{
		if ( handle <= 0 )
			return;
		const int leaf = handle - 1;
		assert( leaf >= 0 && leaf < (int)nodes_.size() );
		assert( nodes_[leaf].height == 0 && nodes_[leaf].IsLeaf() );
		RemoveLeaf( leaf );
		FreeNode( leaf );
		--leafCount_;
	}

	template <typename NodePred, typename LeafFn>
	void QueryFiltered( NodePred &&nodePred, LeafFn &&leafFn ) const
	{
		if ( root_ == kNull )
			return;

		int stack[128];
		int sp = 0;
		std::vector<int> overflow;
		stack[sp++] = root_;

		while ( sp > 0 || !overflow.empty() )
		{
			int idx;
			if ( !overflow.empty() )
			{
				idx = overflow.back();
				overflow.pop_back();
			}
			else
			{
				idx = stack[--sp];
			}

			const Node &n = nodes_[idx];
			if ( !nodePred( n.mins, n.maxs ) )
				continue;

			if ( n.IsLeaf() )
			{
				if ( !leafFn( n.entNum ) )
					return;
			}
			else
			{
				if ( sp + 2 <= 128 )
				{
					stack[sp++] = n.right;
					stack[sp++] = n.left;
				}
				else
				{
					overflow.push_back( n.right );
					overflow.push_back( n.left );
				}
			}
		}
	}

	template <typename Fn>
	void Query( const float mins[3], const float maxs[3], Fn &&fn ) const
	{
		QueryFiltered(
			[&]( const float nMins[3], const float nMaxs[3] ) -> bool {
				return BoxesOverlap( mins, maxs, nMins, nMaxs );
			},
			fn );
	}

	template <typename LeafFn>
	void ForEachLeaf( LeafFn &&leafFn ) const
	{
		QueryFiltered(
			[]( const float[3], const float[3] ) -> bool { return true; },
			leafFn );
	}

	int LeafCount() const { return leafCount_; }
	int NodeCount() const { return (int)nodes_.size(); }
	int Root() const { return root_; }
	int Height() const { return root_ == kNull ? 0 : nodes_[root_].height; }
	const std::vector<Node> &Nodes() const { return nodes_; }

	static bool BoxesOverlap( const float aMins[3], const float aMaxs[3],
							  const float bMins[3], const float bMaxs[3] )
	{
		return !( aMins[0] > bMaxs[0] || aMins[1] > bMaxs[1] || aMins[2] > bMaxs[2] ||
				  aMaxs[0] < bMins[0] || aMaxs[1] < bMins[1] || aMaxs[2] < bMins[2] );
	}

private:
	static float SurfaceArea( const float mins[3], const float maxs[3] )
	{
		const float dx = std::max( 0.0f, maxs[0] - mins[0] );
		const float dy = std::max( 0.0f, maxs[1] - mins[1] );
		const float dz = std::max( 0.0f, maxs[2] - mins[2] );
		return 2.0f * ( dx * dy + dy * dz + dz * dx );
	}

	static void UnionBounds( const float aMins[3], const float aMaxs[3],
							 const float bMins[3], const float bMaxs[3],
							 float outMins[3], float outMaxs[3] )
	{
		for ( int i = 0; i < 3; ++i )
		{
			outMins[i] = std::min( aMins[i], bMins[i] );
			outMaxs[i] = std::max( aMaxs[i], bMaxs[i] );
		}
	}

	int AllocNode()
	{
		if ( freeList_ != kNull )
		{
			const int idx = freeList_;
			freeList_ = nodes_[idx].parent;
			nodes_[idx] = Node{};
			return idx;
		}
		const int idx = (int)nodes_.size();
		nodes_.push_back( Node{} );
		return idx;
	}

	void FreeNode( int idx )
	{
		nodes_[idx].height = -1;
		nodes_[idx].left = kNull;
		nodes_[idx].right = kNull;
		nodes_[idx].entNum = -1;
		nodes_[idx].parent = freeList_;
		freeList_ = idx;
	}

	void InsertLeaf( int leaf )
	{
		if ( root_ == kNull )
		{
			root_ = leaf;
			nodes_[leaf].parent = kNull;
			return;
		}

		const float leafMins[3] = { nodes_[leaf].mins[0], nodes_[leaf].mins[1], nodes_[leaf].mins[2] };
		const float leafMaxs[3] = { nodes_[leaf].maxs[0], nodes_[leaf].maxs[1], nodes_[leaf].maxs[2] };

		int index = root_;
		while ( !nodes_[index].IsLeaf() )
		{
			const int left = nodes_[index].left;
			const int right = nodes_[index].right;

			const float area = SurfaceArea( nodes_[index].mins, nodes_[index].maxs );
			float combMins[3], combMaxs[3];
			UnionBounds( nodes_[index].mins, nodes_[index].maxs, leafMins, leafMaxs, combMins, combMaxs );
			const float combinedArea = SurfaceArea( combMins, combMaxs );

			const float cost = 2.0f * combinedArea;
			const float inheritanceCost = 2.0f * ( combinedArea - area );

			auto childCost = [&]( int child ) -> float {
				float uMins[3], uMaxs[3];
				UnionBounds( leafMins, leafMaxs, nodes_[child].mins, nodes_[child].maxs, uMins, uMaxs );
				const float newArea = SurfaceArea( uMins, uMaxs );
				if ( nodes_[child].IsLeaf() )
					return newArea + inheritanceCost;
				const float oldArea = SurfaceArea( nodes_[child].mins, nodes_[child].maxs );
				return ( newArea - oldArea ) + inheritanceCost;
			};

			const float costL = childCost( left );
			const float costR = childCost( right );
			if ( cost < costL && cost < costR )
				break;

			index = ( costL < costR ) ? left : right;
		}

		const int sibling = index;
		const int oldParent = nodes_[sibling].parent;
		const int newParent = AllocNode();

		nodes_[newParent].parent = oldParent;
		nodes_[newParent].entNum = -1;
		UnionBounds( leafMins, leafMaxs, nodes_[sibling].mins, nodes_[sibling].maxs,
					 nodes_[newParent].mins, nodes_[newParent].maxs );
		nodes_[newParent].height = nodes_[sibling].height + 1;
		nodes_[newParent].left = sibling;
		nodes_[newParent].right = leaf;
		nodes_[sibling].parent = newParent;
		nodes_[leaf].parent = newParent;

		if ( oldParent != kNull )
		{
			if ( nodes_[oldParent].left == sibling )
				nodes_[oldParent].left = newParent;
			else
				nodes_[oldParent].right = newParent;
		}
		else
		{
			root_ = newParent;
		}

		FixUpwards( newParent );
	}

	void RemoveLeaf( int leaf )
	{
		if ( leaf == root_ )
		{
			root_ = kNull;
			return;
		}

		const int parent = nodes_[leaf].parent;
		const int grandParent = nodes_[parent].parent;
		const int sibling = ( nodes_[parent].left == leaf ) ? nodes_[parent].right : nodes_[parent].left;

		if ( grandParent != kNull )
		{
			if ( nodes_[grandParent].left == parent )
				nodes_[grandParent].left = sibling;
			else
				nodes_[grandParent].right = sibling;
			nodes_[sibling].parent = grandParent;
			FreeNode( parent );
			FixUpwards( grandParent );
		}
		else
		{
			root_ = sibling;
			nodes_[sibling].parent = kNull;
			FreeNode( parent );
		}
	}

	void FixUpwards( int index )
	{
		while ( index != kNull )
		{
			index = Balance( index );
			const int left = nodes_[index].left;
			const int right = nodes_[index].right;
			assert( left != kNull && right != kNull );
			nodes_[index].height = 1 + std::max( nodes_[left].height, nodes_[right].height );
			UnionBounds( nodes_[left].mins, nodes_[left].maxs,
						 nodes_[right].mins, nodes_[right].maxs,
						 nodes_[index].mins, nodes_[index].maxs );
			index = nodes_[index].parent;
		}
	}

	int Balance( int iA )
	{
		Node &A = nodes_[iA];
		if ( A.IsLeaf() || A.height < 2 )
			return iA;

		const int iB = A.left;
		const int iC = A.right;
		const int balance = nodes_[iC].height - nodes_[iB].height;

		if ( balance > 1 )
		{
			const int iF = nodes_[iC].left;
			const int iG = nodes_[iC].right;

			nodes_[iC].left = iA;
			nodes_[iC].parent = nodes_[iA].parent;
			nodes_[iA].parent = iC;

			if ( nodes_[iC].parent != kNull )
			{
				if ( nodes_[nodes_[iC].parent].left == iA )
					nodes_[nodes_[iC].parent].left = iC;
				else
					nodes_[nodes_[iC].parent].right = iC;
			}
			else
			{
				root_ = iC;
			}

			if ( nodes_[iF].height > nodes_[iG].height )
			{
				nodes_[iC].right = iF;
				nodes_[iA].right = iG;
				nodes_[iG].parent = iA;
				UnionBounds( nodes_[iB].mins, nodes_[iB].maxs, nodes_[iG].mins, nodes_[iG].maxs,
							 nodes_[iA].mins, nodes_[iA].maxs );
				UnionBounds( nodes_[iA].mins, nodes_[iA].maxs, nodes_[iF].mins, nodes_[iF].maxs,
							 nodes_[iC].mins, nodes_[iC].maxs );
				nodes_[iA].height = 1 + std::max( nodes_[iB].height, nodes_[iG].height );
				nodes_[iC].height = 1 + std::max( nodes_[iA].height, nodes_[iF].height );
			}
			else
			{
				nodes_[iC].right = iG;
				nodes_[iA].right = iF;
				nodes_[iF].parent = iA;
				UnionBounds( nodes_[iB].mins, nodes_[iB].maxs, nodes_[iF].mins, nodes_[iF].maxs,
							 nodes_[iA].mins, nodes_[iA].maxs );
				UnionBounds( nodes_[iA].mins, nodes_[iA].maxs, nodes_[iG].mins, nodes_[iG].maxs,
							 nodes_[iC].mins, nodes_[iC].maxs );
				nodes_[iA].height = 1 + std::max( nodes_[iB].height, nodes_[iF].height );
				nodes_[iC].height = 1 + std::max( nodes_[iA].height, nodes_[iG].height );
			}
			return iC;
		}

		if ( balance < -1 )
		{
			const int iD = nodes_[iB].left;
			const int iE = nodes_[iB].right;

			nodes_[iB].left = iA;
			nodes_[iB].parent = nodes_[iA].parent;
			nodes_[iA].parent = iB;

			if ( nodes_[iB].parent != kNull )
			{
				if ( nodes_[nodes_[iB].parent].left == iA )
					nodes_[nodes_[iB].parent].left = iB;
				else
					nodes_[nodes_[iB].parent].right = iB;
			}
			else
			{
				root_ = iB;
			}

			if ( nodes_[iD].height > nodes_[iE].height )
			{
				nodes_[iB].right = iD;
				nodes_[iA].left = iE;
				nodes_[iE].parent = iA;
				UnionBounds( nodes_[iC].mins, nodes_[iC].maxs, nodes_[iE].mins, nodes_[iE].maxs,
							 nodes_[iA].mins, nodes_[iA].maxs );
				UnionBounds( nodes_[iA].mins, nodes_[iA].maxs, nodes_[iD].mins, nodes_[iD].maxs,
							 nodes_[iB].mins, nodes_[iB].maxs );
				nodes_[iA].height = 1 + std::max( nodes_[iC].height, nodes_[iE].height );
				nodes_[iB].height = 1 + std::max( nodes_[iA].height, nodes_[iD].height );
			}
			else
			{
				nodes_[iB].right = iE;
				nodes_[iA].left = iD;
				nodes_[iD].parent = iA;
				UnionBounds( nodes_[iC].mins, nodes_[iC].maxs, nodes_[iD].mins, nodes_[iD].maxs,
							 nodes_[iA].mins, nodes_[iA].maxs );
				UnionBounds( nodes_[iA].mins, nodes_[iA].maxs, nodes_[iE].mins, nodes_[iE].maxs,
							 nodes_[iB].mins, nodes_[iB].maxs );
				nodes_[iA].height = 1 + std::max( nodes_[iC].height, nodes_[iD].height );
				nodes_[iB].height = 1 + std::max( nodes_[iA].height, nodes_[iE].height );
			}
			return iB;
		}

		return iA;
	}

	std::vector<Node> nodes_;
	int root_ = kNull;
	int freeList_ = kNull;
	int leafCount_ = 0;
};

#endif // DF3_SERVER_SV_ENTITY_BVH_H
