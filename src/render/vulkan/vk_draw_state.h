/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Pure state-machine helpers for per-frame uniform ring reservation (FND-74),
// vertex buffer slice indexing (FIX-39), and GPU descriptor bind range
// tracking (FIX-22). Kept header-only and device-free for ctest coverage.

#ifndef VK_DRAW_STATE_H
#define VK_DRAW_STATE_H

#include <cstddef>
#include <cstdint>

constexpr uint32_t DF3_DRAW_DESC_MAX_SETS = 8u;

inline uint64_t DF3_UniformRingPad64( uint64_t value, uint32_t alignment )
{
	if ( alignment <= 1u ) {
		return value;
	}
	const uint64_t a = (uint64_t)alignment;
	const uint64_t rem = value % a;
	return rem ? ( value + ( a - rem ) ) : value;
}

inline uint32_t DF3_UniformNextCapacity( uint64_t required )
{
	constexpr uint32_t kMaxCap = 0x80000000u; // 2 GiB upper power-of-two cap
	if ( required == 0u ) {
		return 1u;
	}
	if ( required >= kMaxCap ) {
		return kMaxCap;
	}
	uint32_t v = (uint32_t)required;
	v--;
	v |= v >> 1;
	v |= v >> 2;
	v |= v >> 4;
	v |= v >> 8;
	v |= v >> 16;
	v++;
	return v;
}

// Reserve an aligned slice in the per-frame geometry/uniform buffer.
// On overflow: never returns 0xFFFFFFFF; writes *out_offset = 0, requests
// growth via *geometry_buffer_size_new (monotonic), and returns false.
inline bool DF3_UniformRingReserve(
	uint32_t *ring_offset,
	uint32_t alignment,
	uint32_t advance,
	uint32_t capacity,
	uint32_t *out_offset,
	uint32_t *geometry_buffer_size_new )
{
	if ( !ring_offset || !out_offset || !geometry_buffer_size_new ) {
		return false;
	}
	const uint64_t aligned = DF3_UniformRingPad64( (uint64_t)*ring_offset, alignment );
	const uint64_t end = aligned + (uint64_t)advance;

	if ( capacity == 0u || end > (uint64_t)capacity || end > (uint64_t)0xFFFFFFFEu ) {
		const uint32_t grown = DF3_UniformNextCapacity( end );
		if ( grown > *geometry_buffer_size_new ) {
			*geometry_buffer_size_new = grown;
		}
		*out_offset = 0u;
		return false;
	}

	*out_offset = (uint32_t)aligned;
	*ring_offset = (uint32_t)end;
	return true;
}

// Clamp any sentinel (~0U) or out-of-range dynamic UBO offset back to 0 so
// vkCmdBindDescriptorSets never receives pDynamicOffsets >= buffer size.
inline uint32_t DF3_SanitizeDynamicOffset( uint32_t offset, uint32_t capacity )
{
	if ( capacity == 0u || offset == ~0u || offset >= capacity ) {
		return 0u;
	}
	return offset;
}

// FIX-39: validate vertex buffer binding slice so buffers[] and offsets[] are
// always sliced at the exact same base index (shade_buffers + first,
// shade_offset + first).
inline bool DF3_VertexBindSlice(
	int bind_base,
	int bind_count,
	int max_slots,
	uint32_t *out_first,
	uint32_t *out_count )
{
	if ( !out_first || !out_count ) {
		return false;
	}
	if ( bind_base < 0 || bind_count <= 0 || max_slots <= 0 ) {
		*out_first = 0u;
		*out_count = 0u;
		return false;
	}
	if ( bind_base + bind_count > max_slots ) {
		*out_first = 0u;
		*out_count = 0u;
		return false;
	}
	*out_first = (uint32_t)bind_base;
	*out_count = (uint32_t)bind_count;
	return true;
}

typedef struct df3_desc_bind_plan_s {
	bool     should_bind;
	uint32_t start;
	uint32_t count;
} df3_desc_bind_plan_t;

// FIX-22: compute the contiguous descriptor set range [start, start + count)
// that must be bound for this draw item, accounting for:
//   - incompatible pipeline layout switches (invalidates all previously bound sets),
//   - sets the item marked as changed ([item_start..item_end]),
//   - required sets (set 0 uniform, set 1 diffuse/SSBO) that are not yet bound
//     on the GPU or differ from the item's recorded descriptor set.
// Never emits a range that extends past desc_count or includes a null handle
// when valid sets exist below it; callers still fill any interior holes before
// calling vkCmdBindDescriptorSets.
inline df3_desc_bind_plan_t DF3_PlanDescriptorBind(
	uint32_t item_start,
	uint32_t item_end,
	uint32_t desc_count,
	bool layout_changed,
	const uint64_t *item_sets,
	const uint64_t *bound_sets,
	bool force_set0,
	bool force_set1 )
{
	df3_desc_bind_plan_t plan = { false, 0u, 0u };
	if ( desc_count == 0u || !item_sets || !bound_sets ) {
		return plan;
	}
	if ( desc_count > DF3_DRAW_DESC_MAX_SETS ) {
		desc_count = DF3_DRAW_DESC_MAX_SETS;
	}

	uint32_t start = ~0u;
	uint32_t end = 0u;

	if ( item_start != ~0u && item_start < desc_count ) {
		start = item_start;
		end = ( item_end < desc_count ) ? item_end : ( desc_count - 1u );
		if ( end < start ) {
			end = start;
		}
	}

	if ( layout_changed ) {
		for ( uint32_t i = 0u; i < desc_count; ++i ) {
			if ( item_sets[i] != 0u ) {
				if ( i < start ) start = i;
				if ( i > end ) end = i;
			}
		}
		// Even when vk_clear_descriptor_cache() zeroed current[0], set 0 is
		// required on every layout bind (caller supplies uniform_descriptor).
		if ( force_set0 ) {
			start = 0u;
		}
	} else {
		if ( force_set0 && ( bound_sets[0] == 0u || ( item_sets[0] != 0u && bound_sets[0] != item_sets[0] ) ) ) {
			start = 0u;
		}
		if ( force_set1 && desc_count > 1u && item_sets[1] != 0u && bound_sets[1] != item_sets[1] ) {
			if ( 1u < start ) start = 1u;
			if ( 1u > end ) end = 1u;
		}
		// Any higher set recorded on the item that is not yet bound on GPU
		// (for instance after a post-process / depth-resolve pass cleared GPU state).
		for ( uint32_t i = 2u; i < desc_count; ++i ) {
			if ( item_sets[i] != 0u && bound_sets[i] == 0u ) {
				if ( i < start ) start = i;
				if ( i > end ) end = i;
			}
		}
	}

	if ( start == ~0u ) {
		return plan;
	}

	// Trim trailing null slots that were not actually populated on the item
	// (e.g. a caller left end > last valid set).
	while ( end > start && item_sets[end] == 0u ) {
		--end;
	}
	if ( item_sets[start] == 0u && start == end && !( force_set0 && start == 0u ) ) {
		return plan;
	}

	plan.should_bind = true;
	plan.start = start;
	plan.count = end - start + 1u;
	return plan;
}

#endif // VK_DRAW_STATE_H
