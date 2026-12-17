/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/
#pragma once

#include <cstdint>

namespace df3 {

constexpr uint32_t kVkImageDescPoolChunkSets = 4096u;
constexpr uint32_t kVkMaxImageDescPools      = 64u;

enum class DescAllocResult : uint8_t {
	Ok,
	PoolExhausted, // VK_ERROR_OUT_OF_POOL_MEMORY or VK_ERROR_FRAGMENTED_POOL
	FatalError,
};

// Pure growable descriptor-pool chain controller (FND-77).
// Operates on caller-owned POD storage (pools[maxPools], poolCount, activeIdx)
// so it stays safe inside memset-cleared Vk_Instance and is directly unit-testable.
//
// Callbacks:
//   createPool( PoolHandle &outPool ) -> bool
//   allocFromPool( PoolHandle pool, SetHandle &outSet ) -> DescAllocResult
template <typename PoolHandle, typename SetHandle, typename CreatePoolFn, typename AllocFn>
inline DescAllocResult vk_desc_pool_chain_alloc(
	PoolHandle *pools,
	uint32_t maxPools,
	uint32_t &poolCount,
	uint32_t &activeIdx,
	SetHandle &outSet,
	PoolHandle &outPool,
	CreatePoolFn &&createPool,
	AllocFn &&allocFromPool )
{
	// 1. Try existing pools starting from activeIdx (handles reclaimed slots too).
	if ( poolCount > 0 ) {
		if ( activeIdx >= poolCount ) {
			activeIdx = poolCount - 1;
		}
		for ( uint32_t step = 0; step < poolCount; ++step ) {
			const uint32_t idx = ( activeIdx + step ) % poolCount;
			const DescAllocResult res = allocFromPool( pools[idx], outSet );
			if ( res == DescAllocResult::Ok ) {
				activeIdx = idx;
				outPool = pools[idx];
				return DescAllocResult::Ok;
			}
			if ( res == DescAllocResult::FatalError ) {
				return DescAllocResult::FatalError;
			}
		}
	}

	// 2. All existing pools are full or fragmented -> grow by one chunk.
	if ( poolCount >= maxPools ) {
		return DescAllocResult::PoolExhausted;
	}

	PoolHandle newPool{};
	if ( !createPool( newPool ) ) {
		return DescAllocResult::FatalError;
	}

	const uint32_t newIdx = poolCount++;
	pools[newIdx] = newPool;
	activeIdx = newIdx;

	const DescAllocResult res = allocFromPool( newPool, outSet );
	if ( res == DescAllocResult::Ok ) {
		outPool = newPool;
	}
	return res;
}

// Map-change reset helper: resets pool[0] for reuse and destroys overflow pools [1..poolCount-1].
template <typename PoolHandle, typename ResetPoolFn, typename DestroyPoolFn>
inline void vk_desc_pool_chain_reset(
	PoolHandle *pools,
	uint32_t &poolCount,
	uint32_t &activeIdx,
	ResetPoolFn &&resetPool,
	DestroyPoolFn &&destroyPool )
{
	if ( poolCount == 0 ) {
		activeIdx = 0;
		return;
	}
	for ( uint32_t i = 1; i < poolCount; ++i ) {
		destroyPool( pools[i] );
		pools[i] = PoolHandle{};
	}
	resetPool( pools[0] );
	poolCount = 1;
	activeIdx = 0;
}

} // namespace df3
