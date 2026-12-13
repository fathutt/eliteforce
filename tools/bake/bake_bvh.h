/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

#include <cstdint>
#include <vector>

#include "tools/bake/bake_core.h"

namespace df3::bake {

struct RayHit {
	bool hit = false;
	bool isSky = false;
	bool frontFace = true;
	bool isTwoSided = false;
	float t = 0.0f;
	uint32_t triIdx = 0; // index into BakeScene::triangles
	float u = 0.0f;      // barycentric weight for vertex 1
	float v = 0.0f;      // barycentric weight for vertex 2
};

// Fast engine-neutral SAH-BVH over BakeScene triangles.
// Supports nearest-hit Trace() (including sky hits) and any-hit Shadow()
// (ignoring sky and non-shadow-casting surfaces).
class BakeBvh {
public:
	void Build( const BakeScene &scene );

	bool Empty() const { return nodes_.empty(); }
	uint32_t NodeCount() const { return static_cast<uint32_t>( nodes_.size() ); }
	uint32_t TriCount() const { return static_cast<uint32_t>( tris_.size() ); }

	RayHit Trace( const float origin[3], const float dir[3], float tMin, float tMax,
				  int32_t ignoreTri = -1, uint32_t *outTriTests = nullptr ) const;

	bool Shadow( const float origin[3], const float dir[3], float tMin, float tMax,
				 int32_t ignoreTri = -1, uint32_t *outTriTests = nullptr ) const;

private:
	struct TriData {
		float v0[3];
		float e1[3];
		float e2[3];
		float centroid[3];
		float bmin[3];
		float bmax[3];
		uint32_t sceneTriIdx;
		uint32_t materialIdx;
		uint8_t isSky;
		uint8_t castsShadow;
		uint8_t flipFront;
		uint8_t isTwoSided;
		uint8_t hasAlphaTest;
	};

	struct Node {
		float bmin[3];
		float bmax[3];
		uint32_t leftFirst = 0; // child index (left; right = left+1) or first tri index
		uint32_t triCount = 0;  // 0 = internal node, >0 = leaf
		uint8_t splitAxis = 0;
	};

	void BuildNode( uint32_t nodeIdx, uint32_t start, uint32_t count, int depth );
	bool AlphaTestPass( const TriData &td, float u, float v ) const;

	const BakeScene *scene_ = nullptr;
	std::vector<TriData> tris_;
	std::vector<uint32_t> triOrder_;
	std::vector<Node> nodes_;
};

} // namespace df3::bake
