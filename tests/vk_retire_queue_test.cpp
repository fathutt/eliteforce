/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for FND-70 + FIX-23 timeline-gated image & descriptor retirement.

#include "../src/render/vulkan/vk_retire_queue.h"

#include <cstdio>
#include <cstdint>

namespace
{

int g_checks = 0;
int g_failures = 0;

void check(bool condition, const char* what)
{
    ++g_checks;
    if (!condition) {
        ++g_failures;
        std::printf("  FAIL  %s\n", what);
    }
}

vk_retired_image_t makeEntry(uintptr_t tag, uint64_t value)
{
    vk_retired_image_t e{};
    e.image = reinterpret_cast<VkImage>(tag);
    e.view = reinterpret_cast<VkImageView>(tag + 1);
    e.allocation = reinterpret_cast<VmaAllocation>(tag + 2);
    e.descriptor_set = reinterpret_cast<VkDescriptorSet>(tag + 3);
    e.timeline_value = value;
    return e;
}

void testInterFrameRetirementWaitsForOtherSlot()
{
    std::printf("inter-frame retire waits for last submitted frame (FND-70 V-01)\n");
    // Frame N-1 in slot 0 submitted at timeline=10; slot 1 was last at 8.
    // Between frames (frame_open=false), an image is replaced; next frame waits
    // on slot 1 (completed=8), which must NOT destroy the image used by slot 0.
    const uint64_t target = vk_retire_target_value(false, 10, 9);
    check(target == 10, "between-frame target is max(frameValue=10, uploadValue=9)");

    vk_retired_image_t queue[4] = {};
    vk_retired_image_t ready[4] = {};
    uint32_t count = 0;
    uint32_t readyCount = 0;

    queue[count++] = makeEntry(0x1000, target);

    // Slot 1 completes (completed=8) -> must NOT release!
    vk_retire_partition_ready(queue, &count, 8, ready, &readyCount);
    check(readyCount == 0 && count == 1, "still parked while slot 0 (10) is in flight (completed=8)");

    // Staging flush finishes (completed=9) -> still must NOT release!
    vk_retire_partition_ready(queue, &count, 9, ready, &readyCount);
    check(readyCount == 0 && count == 1, "still parked at completed=9");

    // Slot 0 finishes (completed=10) -> safe to destroy image + free descriptor set!
    vk_retire_partition_ready(queue, &count, 10, ready, &readyCount);
    check(readyCount == 1 && count == 0, "released once completed reaches 10");
    check(ready[0].image == reinterpret_cast<VkImage>(0x1000)
              && ready[0].descriptor_set == reinterpret_cast<VkDescriptorSet>(0x1003),
          "released entry preserves both image and descriptor set handles");
}

void testUploadValueWinsWhenNewerThanFrame()
{
    std::printf("between-frame retire waits for newer uploadValue\n");
    const uint64_t target = vk_retire_target_value(false, 10, 11);
    check(target == 11, "target is uploadValue=11 when upload is newer than frameValue=10");
}

void testMidFrameRetireStampedOnSubmit()
{
    std::printf("mid-frame retire stays pending across staging flushes until vk_end_frame stamps it\n");
    vk_retired_image_t queue[4] = {};
    vk_retired_image_t ready[4] = {};
    uint32_t count = 0;
    uint32_t readyCount = 0;

    // Older between-frame entry waiting on 10, plus mid-frame entry (open frame).
    queue[count++] = makeEntry(0x2000, vk_retire_target_value(false, 10, 8));
    queue[count++] = makeEntry(0x3000, vk_retire_target_value(true, 10, 8));
    check(queue[1].timeline_value == VK_RETIRE_PENDING_FRAME, "open-frame entry uses pending sentinel");

    // Intermediate staging upload advances timeline to 11 and completes!
    // Must release 0x2000 (10 <= 11), must NOT release pending 0x3000.
    vk_retire_partition_ready(queue, &count, 11, ready, &readyCount);
    check(readyCount == 1 && ready[0].image == reinterpret_cast<VkImage>(0x2000),
          "earlier entry (10) freed at completed=11");
    check(count == 1 && queue[0].image == reinterpret_cast<VkImage>(0x3000),
          "pending mid-frame entry preserved in compacted queue");

    // Frame finally submits at timeline=12 -> stamped.
    vk_retire_stamp_pending(queue, count, 12);
    check(queue[0].timeline_value == 12, "pending entry stamped to submitted frameValue=12");

    // Not ready at 11, ready at 12.
    vk_retire_partition_ready(queue, &count, 11, ready, &readyCount);
    check(readyCount == 0 && count == 1, "still parked at completed=11 after stamp");

    vk_retire_partition_ready(queue, &count, 12, ready, &readyCount);
    check(readyCount == 1 && count == 0 && ready[0].image == reinterpret_cast<VkImage>(0x3000),
          "released once stamped frameValue=12 completes");
}

}  // namespace

int main()
{
    testInterFrameRetirementWaitsForOtherSlot();
    testUploadValueWinsWhenNewerThanFrame();
    testMidFrameRetireStampedOnSubmit();

    std::printf("\n%d check(s), %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
