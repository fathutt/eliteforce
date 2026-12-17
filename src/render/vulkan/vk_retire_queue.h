/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Pure state-machine helpers for timeline-gated deferred destruction of
// replaced VkImage / VkImageView / VmaAllocation / VkDescriptorSet resources
// (FND-70 + FIX-23). Kept header-only and device-free for ctest coverage.

#ifndef VK_RETIRE_QUEUE_H
#define VK_RETIRE_QUEUE_H

#include "volk.h"

#include <cstdint>

VK_DEFINE_HANDLE(VmaAllocation)

typedef struct vk_retired_image_s {
	VkImage         image;
	VkImageView     view;
	VmaAllocation   allocation;
	VkDescriptorSet  descriptor_set;
	// Timeline semaphore value after which no submitted command buffer can
	// still reference these handles. UINT64_MAX while retired inside an open
	// (not yet submitted) frame; stamped with vk.frameValue by vk_end_frame.
	uint64_t         timeline_value;
	VkDescriptorPool descriptor_pool;
} vk_retired_image_t;

static constexpr uint64_t VK_RETIRE_PENDING_FRAME = UINT64_MAX;

// Returns the timeline value an image retired right now must wait for.
// - While a frame command buffer is open (frame_open == true), returns
//   VK_RETIRE_PENDING_FRAME so vk_end_frame stamps the actual submitted value
//   even if intermediate staging flushes advance vk.timelineValue first.
// - Between frames (frame_open == false), returns max(frame_value, upload_value)
//   so the previous frame in the OTHER command-buffer slot is waited on too.
static inline uint64_t vk_retire_target_value( bool frame_open, uint64_t frame_value, uint64_t upload_value )
{
	if ( frame_open ) {
		return VK_RETIRE_PENDING_FRAME;
	}
	return ( frame_value > upload_value ) ? frame_value : upload_value;
}

// Stamps every entry retired during the just-submitted frame with its real
// timeline value.
static inline void vk_retire_stamp_pending( vk_retired_image_t *entries, uint32_t count, uint64_t submitted_value )
{
	uint32_t i;
	for ( i = 0; i < count; i++ ) {
		if ( entries[i].timeline_value == VK_RETIRE_PENDING_FRAME ) {
			entries[i].timeline_value = submitted_value;
		}
	}
}

// Moves entries whose timeline_value <= completed into out_ready and compacts
// the remaining entries in-place. Entries with VK_RETIRE_PENDING_FRAME are
// never ready (unless completed == UINT64_MAX, which never happens on a live
// timeline).
static inline void vk_retire_partition_ready( vk_retired_image_t *entries, uint32_t *count,
	uint64_t completed, vk_retired_image_t *out_ready, uint32_t *out_ready_count )
{
	uint32_t keep = 0;
	uint32_t ready = 0;
	uint32_t i;

	for ( i = 0; i < *count; i++ ) {
		if ( entries[i].timeline_value != VK_RETIRE_PENDING_FRAME
			&& entries[i].timeline_value <= completed ) {
			out_ready[ready++] = entries[i];
		} else {
			if ( keep != i ) {
				entries[keep] = entries[i];
			}
			keep++;
		}
	}

	*count = keep;
	*out_ready_count = ready;
}

#endif // VK_RETIRE_QUEUE_H
