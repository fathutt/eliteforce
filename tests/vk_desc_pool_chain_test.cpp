/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "render/vulkan/vk_desc_pool_chain.h"
#include "render/vulkan/vk_frame_guards.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

static int g_failures = 0;

static void check( const char *name, bool cond )
{
	if ( !cond ) {
		std::printf( "FAIL: %s\n", name );
		++g_failures;
	}
}

namespace {

struct FakePool {
	uint32_t capacity = 0;
	uint32_t used = 0;
	bool destroyed = false;
	uint32_t resetCount = 0;
};

void test_desc_pool_chain()
{
	constexpr uint32_t kMaxPools = 3;
	constexpr uint32_t kCapPerPool = 2;

	std::vector<FakePool> storage;
	storage.reserve( 8 );
	uint32_t pools[kMaxPools] = {};
	uint32_t poolCount = 0;
	uint32_t activeIdx = 0;
	uint32_t nextSetId = 100;

	auto createPool = [&]( uint32_t &outPool ) -> bool {
		storage.push_back( FakePool{ kCapPerPool, 0, false, 0 } );
		outPool = static_cast<uint32_t>( storage.size() ); // 1-based handle
		return true;
	};
	auto allocFrom = [&]( uint32_t poolHandle, uint32_t &outSet ) -> df3::DescAllocResult {
		FakePool &p = storage[poolHandle - 1];
		if ( p.used >= p.capacity ) {
			return df3::DescAllocResult::PoolExhausted;
		}
		p.used++;
		outSet = nextSetId++;
		return df3::DescAllocResult::Ok;
	};

	uint32_t set = 0;
	uint32_t owner = 0;

	// Allocate 6 sets -> grows across 3 chunks (2 sets each).
	for ( int i = 0; i < 6; ++i ) {
		const auto r = df3::vk_desc_pool_chain_alloc(
			pools, kMaxPools, poolCount, activeIdx, set, owner, createPool, allocFrom );
		check( "alloc_ok", r == df3::DescAllocResult::Ok );
		check( "alloc_owner_nonzero", owner != 0 );
	}
	check( "chain_grew_to_3", poolCount == 3 );

	// 7th allocation hits pool ceiling cleanly.
	const auto full = df3::vk_desc_pool_chain_alloc(
		pools, kMaxPools, poolCount, activeIdx, set, owner, createPool, allocFrom );
	check( "chain_exhausted_loud", full == df3::DescAllocResult::PoolExhausted );

	// Free one slot in chunk 0 -> chain wraps around and reuses chunk 0 without growing.
	storage[pools[0] - 1].used--;
	const auto reused = df3::vk_desc_pool_chain_alloc(
		pools, kMaxPools, poolCount, activeIdx, set, owner, createPool, allocFrom );
	check( "chain_reuses_freed_chunk", reused == df3::DescAllocResult::Ok && owner == pools[0] );

	// Map-change reset: resets pool 0, destroys pools 1 and 2.
	df3::vk_desc_pool_chain_reset(
		pools, poolCount, activeIdx,
		[&]( uint32_t p ) {
			storage[p - 1].used = 0;
			storage[p - 1].resetCount++;
		},
		[&]( uint32_t p ) {
			storage[p - 1].destroyed = true;
		} );
	check( "reset_pool_count_1", poolCount == 1 && activeIdx == 0 );
	check( "reset_kept_pool0", !storage[0].destroyed && storage[0].resetCount == 1 && storage[0].used == 0 );
	check( "reset_destroyed_overflow", storage[1].destroyed && storage[2].destroyed );
}

void test_drawsurf_range_clamp()
{
	int count = -1;

	// Normal slice.
	check( "ds_normal", df3::vk_clamp_drawsurf_range( 10, 25, 100, count ) && count == 15 );

	// Overflow numDrawSurfs clamped to maxDrawSurfs without wrap.
	check( "ds_overflow_clamped", df3::vk_clamp_drawsurf_range( 90, 140, 100, count ) && count == 10 );

	// Empty view (first == num) -> false, count == 0.
	check( "ds_empty", !df3::vk_clamp_drawsurf_range( 50, 50, 100, count ) && count == 0 );

	// Sub-view started AFTER buffer was already full (first >= max) -> false, no OOB/negative count.
	check( "ds_first_at_max", !df3::vk_clamp_drawsurf_range( 100, 120, 100, count ) && count == 0 );
	check( "ds_first_past_max", !df3::vk_clamp_drawsurf_range( 105, 120, 100, count ) && count == 0 );
	check( "ds_negative_first", !df3::vk_clamp_drawsurf_range( -1, 10, 100, count ) && count == 0 );
}

void test_atomic_write( const std::filesystem::path &tmpDir )
{
	std::error_code ec;
	std::filesystem::remove_all( tmpDir, ec );
	std::filesystem::create_directories( tmpDir, ec );

	const std::filesystem::path target = tmpDir / "vkpipelines.bin";
	const std::filesystem::path tmpFile = tmpDir / "vkpipelines.bin.tmp";

	const std::string payload1 = "PIPELINE_CACHE_V1_0123456789";
	check( "atomic_write_v1", df3::vk_write_file_atomic( target.string(), payload1.data(), payload1.size() ) );
	check( "atomic_no_leftover_tmp_v1", !std::filesystem::exists( tmpFile ) );

	// Overwrite existing file atomically.
	const std::string payload2 = "PIPELINE_CACHE_V2_REPLACED";
	check( "atomic_write_v2", df3::vk_write_file_atomic( target.string(), payload2.data(), payload2.size() ) );
	check( "atomic_no_leftover_tmp_v2", !std::filesystem::exists( tmpFile ) );

	std::ifstream in( target, std::ios::binary );
	std::string readBack( ( std::istreambuf_iterator<char>( in ) ), std::istreambuf_iterator<char>() );
	check( "atomic_content_matches_v2", readBack == payload2 );

	// Reject empty path and null non-zero buffer.
	check( "atomic_empty_path_rejected", !df3::vk_write_file_atomic( "", payload1.data(), payload1.size() ) );
	check( "atomic_null_data_rejected", !df3::vk_write_file_atomic( target.string(), nullptr, 16 ) );

	std::filesystem::remove_all( tmpDir, ec );
}

} // namespace

int main( int argc, char **argv )
{
	std::printf( "vk_desc_pool_chain_test\n" );
	test_desc_pool_chain();
	test_drawsurf_range_clamp();

	const std::filesystem::path tmpDir = ( argc > 1 && argv[1][0] )
		? std::filesystem::path( argv[1] )
		: ( std::filesystem::temp_directory_path() / "df3_vk_frame_guards_test" );
	test_atomic_write( tmpDir );

	if ( g_failures != 0 ) {
		std::printf( "FAILED: %d check(s)\n", g_failures );
		return 1;
	}
	std::printf( "PASS\n" );
	return 0;
}
