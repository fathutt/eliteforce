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
#include <unordered_map>
#include <vector>

namespace df3::vk_pipe
{

// Packed 128-bit key with zero padding bytes (replaces raw memcmp over padded
// Vk_Pipeline_Def structs in vk_pipelines.cpp - BND-03).
struct Key
{
	uint64_t lo = 0;
	uint64_t hi = 0;

	bool operator==( const Key &o ) const noexcept
	{
		return lo == o.lo && hi == o.hi;
	}
	bool operator!=( const Key &o ) const noexcept
	{
		return !(*this == o);
	}

	uint64_t Hash() const noexcept
	{
		// SplitMix64 mixing of both 64-bit halves.
		uint64_t h = lo ^ (hi * 0x9E3779B97F4A7C15ULL);
		h = (h ^ (h >> 30)) * 0xBF58476D1CE4E5B9ULL;
		h = (h ^ (h >> 27)) * 0x94D049BB133111EBULL;
		return h ^ (h >> 31);
	}
};

// Pure POD input mirroring Vk_Pipeline_Def so vk_pipeline_key_test can verify
// key packing, dynamic-state stripping, and MSAA discard-mode discrimination
// without dragging in Vulkan or engine headers.
struct KeyFields
{
	uint32_t stateBits = 0;
	uint32_t faceCulling = 0;
	uint32_t polygonOffset = 0;
	uint32_t mirror = 0;
	uint32_t vboSkinned = 0;
	uint32_t vboStatic = 0;
	uint32_t vboInstanced = 0;
	uint32_t vboDfwEval = 0;
	uint32_t depthOnly = 0;
	uint32_t shaderType = 0;
	uint32_t primitives = 0;
	uint32_t surfaceSpriteFlags = 0;
	uint32_t fogMode = 0;
	uint32_t fogStage = 0;
	uint32_t lineWidth = 0;
	uint32_t absLight = 0;
	uint32_t allowDiscard = 0;
	uint32_t lightFlags = 0;
	uint32_t pbrFlags = 0;
	uint32_t stencilRef = 0;
};

// GLS_* bit constants used for dynamic state masking (mirrors tr_local.h).
inline constexpr uint32_t kGlsSrcBlendBits      = 0x0000000fu;
inline constexpr uint32_t kGlsSrcBlendOne       = 0x00000002u;
inline constexpr uint32_t kGlsSrcBlendSrcAlpha  = 0x00000005u;
inline constexpr uint32_t kGlsDstBlendBits      = 0x000000f0u;
inline constexpr uint32_t kGlsDstBlendOne       = 0x00000020u;
inline constexpr uint32_t kGlsDstBlendOneMinusSrcAlpha = 0x00000060u;
inline constexpr uint32_t kGlsDepthMaskTrue     = 0x00000100u;
inline constexpr uint32_t kGlsDepthTestDisable  = 0x00010000u;
inline constexpr uint32_t kGlsDepthFuncEqual    = 0x00020000u;

inline constexpr uint32_t kGlsDynamicDepthMask =
	kGlsDepthMaskTrue | kGlsDepthTestDisable | kGlsDepthFuncEqual;

// Computes the fragment specialization constant discard_mode (0/1/2) that
// fill_blend_state() sets for MSAA transparent draws. This depends on
// depthWriteEnable, so it must be baked into the static PSO key when MSAA is on.
inline uint32_t ComputeDiscardMode( const KeyFields &f, bool msaaActive ) noexcept
{
	if ( !msaaActive || !f.allowDiscard || f.depthOnly )
	{
		return 0;
	}
	const bool depthWrite = (f.stateBits & kGlsDepthMaskTrue) != 0;
	if ( depthWrite )
	{
		return 0;
	}
	const uint32_t src = f.stateBits & kGlsSrcBlendBits;
	const uint32_t dst = f.stateBits & kGlsDstBlendBits;
	if ( src == kGlsSrcBlendSrcAlpha && dst == kGlsDstBlendOneMinusSrcAlpha )
	{
		return 1;
	}
	if ( src == kGlsSrcBlendOne && dst == kGlsDstBlendOne )
	{
		return 2;
	}
	return 0;
}

// Logical key: identifies a unique Vk_Pipeline_Def entry in vk.pipelines[]
// (preserves dynamic-state fields like face_culling, mirror, depth bits so
// vk_bind_pipeline can emit the exact Vulkan 1.3 dynamic state on draw).
inline Key PackLogicalKey( const KeyFields &f ) noexcept
{
	Key k;
	k.lo = static_cast<uint64_t>(f.stateBits)
		| (static_cast<uint64_t>(f.shaderType & 0x3Fu) << 32)
		| (static_cast<uint64_t>(f.primitives & 0x03u) << 38)
		| (static_cast<uint64_t>(f.faceCulling & 0x03u) << 40)
		| (static_cast<uint64_t>(f.polygonOffset ? 1u : 0u) << 42)
		| (static_cast<uint64_t>(f.mirror ? 1u : 0u) << 43)
		| (static_cast<uint64_t>(f.vboSkinned ? 1u : 0u) << 44)
		| (static_cast<uint64_t>(f.vboStatic ? 1u : 0u) << 45)
		| (static_cast<uint64_t>(f.depthOnly ? 1u : 0u) << 46)
		| (static_cast<uint64_t>(f.fogMode & 0x03u) << 47)
		| (static_cast<uint64_t>(f.fogStage & 0x03u) << 49)
		| (static_cast<uint64_t>(f.lineWidth & 0x0Fu) << 51)
		| (static_cast<uint64_t>(f.absLight ? 1u : 0u) << 55)
		| (static_cast<uint64_t>(f.allowDiscard ? 1u : 0u) << 56)
		| (static_cast<uint64_t>(f.lightFlags & 0x0Fu) << 58)
		| (static_cast<uint64_t>(f.vboInstanced ? 1u : 0u) << 62);

	k.hi = static_cast<uint64_t>(f.surfaceSpriteFlags)
		| (static_cast<uint64_t>(f.pbrFlags & 0xFFFFu) << 32)
		| (static_cast<uint64_t>(f.stencilRef & 0x07u) << 52)
		| (static_cast<uint64_t>(f.vboDfwEval ? 1u : 0u) << 55);
	return k;
}

// Static PSO key: strips core Vulkan 1.3 dynamic states (CULL_MODE, FRONT_FACE,
// DEPTH_TEST_ENABLE, DEPTH_WRITE_ENABLE, DEPTH_COMPARE_OP) so logical pipelines
// that differ only in those states share a single GPU VkPipeline object.
inline Key PackPsoKey( const KeyFields &f, uint32_t renderPassIndex, bool msaaActive ) noexcept
{
	const uint32_t staticStateBits = f.stateBits & ~kGlsDynamicDepthMask;
	const uint32_t discardMode = ComputeDiscardMode( f, msaaActive );

	Key k;
	k.lo = static_cast<uint64_t>(staticStateBits)
		| (static_cast<uint64_t>(f.shaderType & 0x3Fu) << 32)
		| (static_cast<uint64_t>(f.primitives & 0x03u) << 38)
		// bits 40..41 (faceCulling) and bit 43 (mirror) intentionally 0 (dynamic)
		| (static_cast<uint64_t>(f.polygonOffset ? 1u : 0u) << 42)
		| (static_cast<uint64_t>(f.vboSkinned ? 1u : 0u) << 44)
		| (static_cast<uint64_t>(f.vboStatic ? 1u : 0u) << 45)
		| (static_cast<uint64_t>(f.depthOnly ? 1u : 0u) << 46)
		| (static_cast<uint64_t>(f.fogMode & 0x03u) << 47)
		| (static_cast<uint64_t>(f.fogStage & 0x03u) << 49)
		| (static_cast<uint64_t>(f.lineWidth & 0x0Fu) << 51)
		| (static_cast<uint64_t>(f.absLight ? 1u : 0u) << 55)
		| (static_cast<uint64_t>(discardMode & 0x03u) << 56)
		| (static_cast<uint64_t>(f.lightFlags & 0x0Fu) << 58)
		| (static_cast<uint64_t>(f.vboInstanced ? 1u : 0u) << 62);

	k.hi = static_cast<uint64_t>(f.surfaceSpriteFlags)
		| (static_cast<uint64_t>(f.pbrFlags & 0xFFFFu) << 32)
		| (static_cast<uint64_t>(renderPassIndex & 0x0Fu) << 48)
		| (static_cast<uint64_t>(f.stencilRef & 0x07u) << 52)
		| (static_cast<uint64_t>(f.vboDfwEval ? 1u : 0u) << 55);
	return k;
}

// FND-76: flush cached world pipelines across map loads once table occupancy
// reaches 75% of MAX_VK_PIPELINES so repeated map transitions never hit ERR_DROP.
constexpr uint32_t kWorldPipelineFlushThresholdNum = 3u;
constexpr uint32_t kWorldPipelineFlushThresholdDen = 4u;

inline bool ShouldFlushWorldPipelines( uint32_t pipelinesCount, uint32_t maxPipelines, bool keepPipelines ) noexcept
{
	if ( !keepPipelines ) {
		return true;
	}
	return pipelinesCount >= ( maxPipelines * kWorldPipelineFlushThresholdNum ) / kWorldPipelineFlushThresholdDen;
}

// SHD-17: Deduplicate a list of missing logical pipelines into unique static
// PSO compile jobs so parallel load-time prewarming compiles each unique PSO
// once and fans the resulting VkPipeline out to all aliasing logical indices.
struct PrewarmCandidate
{
	uint32_t defIndex = 0;
	Key      psoKey;
};

struct PrewarmJobSpec
{
	uint32_t defIndex = 0; // lowest logical owner index for cache lifetime tracking
	Key      psoKey;
};

struct PrewarmAlias
{
	uint32_t defIndex = 0;
	uint32_t jobIndex = 0;
};

struct PrewarmBatch
{
	std::vector<PrewarmJobSpec> jobs;
	std::vector<PrewarmAlias>   aliases;
};

inline PrewarmBatch PlanPrewarmBatch( const std::vector<PrewarmCandidate> &candidates )
{
	struct KeyHash
	{
		size_t operator()( const Key &k ) const noexcept
		{
			return static_cast<size_t>( k.Hash() );
		}
	};

	PrewarmBatch batch;
	batch.aliases.reserve( candidates.size() );
	std::unordered_map<Key, uint32_t, KeyHash> seen;
	seen.reserve( candidates.size() );

	for ( const PrewarmCandidate &c : candidates ) {
		auto it = seen.find( c.psoKey );
		if ( it == seen.end() ) {
			const uint32_t jobIdx = static_cast<uint32_t>( batch.jobs.size() );
			seen.emplace( c.psoKey, jobIdx );
			batch.jobs.push_back( PrewarmJobSpec{ c.defIndex, c.psoKey } );
			batch.aliases.push_back( PrewarmAlias{ c.defIndex, jobIdx } );
		} else {
			const uint32_t jobIdx = it->second;
			if ( c.defIndex < batch.jobs[jobIdx].defIndex ) {
				batch.jobs[jobIdx].defIndex = c.defIndex;
			}
			batch.aliases.push_back( PrewarmAlias{ c.defIndex, jobIdx } );
		}
	}
	return batch;
}

} // namespace df3::vk_pipe
