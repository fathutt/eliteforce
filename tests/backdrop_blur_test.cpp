/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "render/vulkan/vk_backdrop_blur.h"

#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !(cond) ) { \
		std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

int main()
{
	using namespace df3::backdrop_blur;

	// 1. Degenerate / disabled inputs yield empty chain
	CHECK( ComputeChain( 0, 0, 1.0f ).levelCount == 0 );
	CHECK( ComputeChain( 1, 1, 1.0f ).levelCount == 0 );
	CHECK( ComputeChain( 1920, 1080, 0.0f ).levelCount == 0 );
	CHECK( ComputeChain( 1920, 1080, -1.0f ).levelCount == 0 );
	CHECK( ComputeChain( 1920, 1080, 1.0f, 0 ).levelCount == 0 );

	// 2. 720p (1280x720) -> 3 levels: 640x360, 320x180, 160x90
	{
		const Chain c = ComputeChain( 1280, 720, 1.0f );
		CHECK( c.levelCount == 3 );
		CHECK( c.downsamplePasses == 3 );
		CHECK( c.upsamplePasses == 3 );
		CHECK( c.levels[0].width == 640 && c.levels[0].height == 360 );
		CHECK( c.levels[1].width == 320 && c.levels[1].height == 180 );
		CHECK( c.levels[2].width == 160 && c.levels[2].height == 90 );
		CHECK( c.offset > 1.0f && c.offset <= 2.0f );
	}

	// 3. 1080p (1920x1080) -> 4 levels
	{
		const Chain c = ComputeChain( 1920, 1080, 1.0f );
		CHECK( c.levelCount == 4 );
		CHECK( c.levels[0].width == 960 && c.levels[0].height == 540 );
		CHECK( c.levels[3].width == 120 && c.levels[3].height == 67 );
	}

	// 4. 4K (3840x2160) upper chain-length clamp and VRAM budget (< 16 MB in RGBA8)
	{
		const Chain c = ComputeChain( 3840, 2160, 1.0f );
		CHECK( c.levelCount == kMaxLevels );
		CHECK( c.levelCount <= kMaxLevels );
		CHECK( c.downsamplePasses == kMaxLevels );
		CHECK( c.upsamplePasses == kMaxLevels );
		CHECK( c.levels[0].width == 1920 && c.levels[0].height == 1080 );
		CHECK( c.levels[1].width == 960 && c.levels[1].height == 540 );
		CHECK( c.levels[2].width == 480 && c.levels[2].height == 270 );
		CHECK( c.levels[3].width == 240 && c.levels[3].height == 135 );
		CHECK( c.levels[4].width == 120 && c.levels[4].height == 67 );
		CHECK( c.approxVramBytes > 10u * 1024u * 1024u );
		CHECK( c.approxVramBytes < 12u * 1024u * 1024u );

		// Even if caller asks for more than kMaxLevels at 8K, hard ceiling holds.
		const Chain c8k = ComputeChain( 7680, 4320, 2.0f, 99 );
		CHECK( c8k.levelCount == kMaxLevels );
	}

	// 5. Ultrawide 3440x1440 monotonic halving
	{
		const Chain c = ComputeChain( 3440, 1440, 1.0f );
		CHECK( c.levelCount == 4 );
		for ( uint32_t i = 1; i < c.levelCount; ++i ) {
			CHECK( c.levels[i].width < c.levels[i - 1].width );
			CHECK( c.levels[i].height < c.levels[i - 1].height );
			CHECK( c.levels[i].invWidth > 0.0f && c.levels[i].invHeight > 0.0f );
		}
	}

	// 6. Tiny viewport stops gracefully without zero-sized mips
	{
		const Chain c = ComputeChain( 4, 4, 1.0f );
		CHECK( c.levelCount >= 1 && c.levelCount <= 2 );
		for ( uint32_t i = 0; i < c.levelCount; ++i ) {
			CHECK( c.levels[i].width >= 1 && c.levels[i].height >= 1 );
		}
	}

	if ( g_failures == 0 ) {
		std::printf( "backdrop_blur_test: OK\n" );
		return 0;
	}
	return 1;
}
