/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for vk_draw_state.h: FND-74 (uniform ring overflow without
// 0xFFFFFFFF), FIX-39 (vertex buffer + offset slice parity), FIX-22
// (descriptor set 1 always bound across layout switches & cache resets).

#include "render/vulkan/vk_draw_state.h"

#include <cstdio>
#include <cstdlib>

static int s_failed = 0;

#define EXPECT(cond, msg) do { \
	if ( !(cond) ) { \
		std::fprintf( stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg ); \
		++s_failed; \
	} \
} while (0)

static void TestUniformRingOverflow_FND74()
{
	uint32_t ring = 1000u;
	uint32_t out_off = 0xDEADBEEFu;
	uint32_t new_cap = 0u;

	// Normal aligned allocation (alignment 256 -> offset 1024, end 1280).
	bool ok = DF3_UniformRingReserve( &ring, 256u, 256u, 2048u, &out_off, &new_cap );
	EXPECT( ok, "in-bounds reserve succeeds" );
	EXPECT( out_off == 1024u, "offset aligned to 256" );
	EXPECT( ring == 1280u, "ring advanced to 1280" );
	EXPECT( new_cap == 0u, "no growth requested when fitting" );

	// Overflow: needs 1024 bytes starting at 1280 -> 2304 > 2048.
	ok = DF3_UniformRingReserve( &ring, 256u, 1024u, 2048u, &out_off, &new_cap );
	EXPECT( !ok, "overflow returns false" );
	EXPECT( out_off == 0u, "overflow must return 0, never 0xFFFFFFFF" );
	EXPECT( out_off != ~0u, "sentinel ~0U must never leak" );
	EXPECT( new_cap == 4096u, "growth requested as power of two >= 2304" );
	EXPECT( ring == 1280u, "ring offset untouched on overflow" );

	// Larger subsequent overflow must grow monotonically, smaller must not shrink.
	ok = DF3_UniformRingReserve( &ring, 256u, 512u, 2048u, &out_off, &new_cap );
	EXPECT( ok, "smaller draw after overflow still fits in remaining ring" );
	EXPECT( new_cap == 4096u, "growth request stays monotonic" );

	ok = DF3_UniformRingReserve( &ring, 256u, 5000u, 2048u, &out_off, &new_cap );
	EXPECT( !ok, "larger overflow fails" );
	EXPECT( out_off == 0u, "larger overflow returns 0" );
	EXPECT( new_cap == 8192u, "growth increases monotonically to 8192" );

	// Sanitizer clamps ~0U and out-of-range offsets to 0.
	EXPECT( DF3_SanitizeDynamicOffset( ~0u, 2048u ) == 0u, "sanitize ~0U -> 0" );
	EXPECT( DF3_SanitizeDynamicOffset( 2048u, 2048u ) == 0u, "sanitize ==cap -> 0" );
	EXPECT( DF3_SanitizeDynamicOffset( 256u, 2048u ) == 256u, "sanitize valid -> unchanged" );
	EXPECT( DF3_SanitizeDynamicOffset( 256u, 0u ) == 0u, "sanitize zero cap -> 0" );
}

static void TestVertexBindSlice_FIX39()
{
	// Simulated buffers[12] and offsets[12]: slot 0 holds a distinct decoy buffer,
	// slots 2..4 hold the actual streams bound at bind_base = 2, bind_count = 3.
	uint32_t buffers[12] = { 999u, 888u, 20u, 30u, 40u, 0, 0, 0, 0, 0, 0, 0 };
	uint32_t offsets[12] = { 777u, 666u, 200u, 300u, 400u, 0, 0, 0, 0, 0, 0, 0 };

	uint32_t first = 0u, count = 0u;
	EXPECT( DF3_VertexBindSlice( 2, 3, 12, &first, &count ), "valid slice 2..4" );
	EXPECT( first == 2u && count == 3u, "first=2 count=3" );
	for ( uint32_t i = 0u; i < count; ++i ) {
		EXPECT( buffers[first + i] == (20u + i * 10u), "buffer slice indexed from bind_base" );
		EXPECT( offsets[first + i] == (200u + i * 100u), "offset slice indexed from bind_base" );
	}

	// Invalid slices rejected cleanly.
	EXPECT( !DF3_VertexBindSlice( -1, 1, 12, &first, &count ), "negative bind_base rejected" );
	EXPECT( !DF3_VertexBindSlice( 0, 0, 12, &first, &count ), "zero bind_count rejected" );
	EXPECT( !DF3_VertexBindSlice( 10, 4, 12, &first, &count ), "overflow slice rejected" );
}

static void TestDescriptorBindPlan_FIX22()
{
	// Case 1: item only marked set 0 (reset_uniform = qtrue, e.g. missing bundle[0] or DrawTris),
	// while set 1 is NOT bound on GPU yet (bound_sets[1] == 0). Must expand to [0..1].
	uint64_t item_sets[8]  = { 0x100u, 0x200u, 0u, 0u, 0u, 0u, 0u, 0u };
	uint64_t bound_sets[8] = { 0x100u, 0u,     0u, 0u, 0u, 0u, 0u, 0u };

	df3_desc_bind_plan_t p = DF3_PlanDescriptorBind( 0u, 0u, 5u, false, item_sets, bound_sets, true, true );
	EXPECT( p.should_bind, "case 1 binds" );
	EXPECT( p.start == 0u && p.count == 2u, "case 1 expands to bind set 0 and set 1" );

	// Case 2: layout switch (surface_sprite -> main pipeline_layout) invalidates GPU bindings,
	// even if item only marked set 0 and item_sets[1] matches the previous draw's texture.
	uint64_t bound_prev[8] = { 0x100u, 0x200u, 0x300u, 0u, 0u, 0u, 0u, 0u };
	uint64_t item_main[8]  = { 0x100u, 0x200u, 0x300u, 0u, 0u, 0u, 0u, 0u };
	p = DF3_PlanDescriptorBind( 0u, 0u, 5u, true, item_main, bound_prev, true, true );
	EXPECT( p.should_bind, "case 2 binds after layout change" );
	EXPECT( p.start == 0u && p.count == 3u, "case 2 rebinds all populated sets 0..2" );

	// Case 3: item marked nothing (start == ~0U), GPU already has matching set 0 & set 1.
	p = DF3_PlanDescriptorBind( ~0u, 0u, 5u, false, item_sets, bound_prev, true, true );
	EXPECT( !p.should_bind, "case 3 skips redundant bind when GPU matches" );

	// Case 4: item marked nothing (start == ~0U), but GPU state was cleared by depth_resolve/AO.
	uint64_t bound_empty[8] = { 0u, 0u, 0u, 0u, 0u, 0u, 0u, 0u };
	p = DF3_PlanDescriptorBind( ~0u, 0u, 5u, false, item_sets, bound_empty, true, true );
	EXPECT( p.should_bind, "case 4 recovers after cache clear" );
	EXPECT( p.start == 0u && p.count == 2u, "case 4 binds set 0 and set 1" );

	// Case 5: trailing null handles trimmed when item_end overshoots.
	p = DF3_PlanDescriptorBind( 0u, 4u, 5u, false, item_sets, bound_empty, true, true );
	EXPECT( p.should_bind, "case 5 binds" );
	EXPECT( p.start == 0u && p.count == 2u, "case 5 trims trailing nulls past set 1" );

	// Case 6: after vk_clear_descriptor_cache() zeroed current[0] and bound_layout,
	// a 2D/UI draw binds only set 1 (texture). force_set0 must still bind set 0..1
	// so the caller fills slot 0 with uniform_descriptor (prevents VUID-08600).
	uint64_t item_tex_only[8] = { 0u, 0x200u, 0u, 0u, 0u, 0u, 0u, 0u };
	p = DF3_PlanDescriptorBind( 1u, 1u, 5u, true, item_tex_only, bound_empty, true, true );
	EXPECT( p.should_bind && p.start == 0u && p.count == 2u,
		"case 6 forces set 0 bind when layout changed and current[0] is null" );
}

int main()
{
	TestUniformRingOverflow_FND74();
	TestVertexBindSlice_FIX39();
	TestDescriptorBindPlan_FIX22();

	if ( s_failed ) {
		std::fprintf( stderr, "vk_draw_state_test: %d FAILED\n", s_failed );
		return 1;
	}
	std::printf( "vk_draw_state_test: ALL PASS\n" );
	return 0;
}
