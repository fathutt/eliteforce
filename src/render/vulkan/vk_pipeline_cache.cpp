/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Persistent VkPipelineCache.
//
// Upstream created the cache with initialDataSize = 0 and destroyed it without
// ever calling vkGetPipelineCacheData, so every launch and every vid_restart
// recompiled the lot from scratch. With up to 2304 pipeline definitions, each
// instantiated across several render passes, that is seconds of stall on a warm
// machine and considerably worse on Mesa.
//
// Cache data is driver-specific and explicitly not portable. A blob from
// another GPU, another driver build, or another Vulkan implementation must not
// be handed back: some drivers validate the header and reject it, others do
// not. So the header is checked here against the current device before the blob
// is offered, and mismatches drop the file silently and start clean.

#include "tr_local.h"
#include "vk_frame_guards.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

namespace
{

constexpr const char* kCacheFile = "vkpipelines.bin";

std::string pipelineCachePath()
{
    cvar_t* home = Cvar_Get("fs_homepath", "", 0);
    if (!home || !home->string || !home->string[0]) {
        return {};
    }
    return std::string(home->string) + "/" + kCacheFile;
}

// VkPipelineCacheHeaderVersionOne, as laid down by the specification. Read
// field by field rather than by struct overlay: the file comes off disk and is
// therefore untrusted.
constexpr uint32_t kHeaderLength = 32;
constexpr uint32_t kHeaderVersionOne = 1;

uint32_t readU32(const uint8_t* p)
{
    uint32_t v;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

// A file that is nothing but a header is not a mismatched cache - it is a cache
// the previous run's driver put nothing in, which is a completely different
// thing to be told. Measured 2 September: lavapipe, the software Vulkan the
// bench runs on, returns 32 bytes from vkGetPipelineCacheData after compiling
// 336 pipelines. So every run on this bench wrote a header-only file, and the
// next one reported "pipeline cache is for a different device or driver" - a
// sentence that sent an afternoon looking for a device mismatch that was not
// there.
bool isHeaderOnly(size_t size)
{
    return size <= kHeaderLength;
}

bool headerMatchesDevice(const uint8_t* data, size_t size, const VkPhysicalDeviceProperties& props)
{
    if (isHeaderOnly(size)) {
        return false;
    }
    if (readU32(data + 0) != kHeaderLength) {
        return false;
    }
    if (readU32(data + 4) != kHeaderVersionOne) {
        return false;
    }
    if (readU32(data + 8) != props.vendorID) {
        return false;
    }
    if (readU32(data + 12) != props.deviceID) {
        return false;
    }
    return std::memcmp(data + 16, props.pipelineCacheUUID, VK_UUID_SIZE) == 0;
}

}  // namespace

void vk_create_pipeline_cache(void)
{
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(vk.physical_device, &props);

    std::vector<uint8_t> fileBuf;
    const std::string cachePath = pipelineCachePath();
    if (!cachePath.empty()) {
        std::FILE* f = std::fopen(cachePath.c_str(), "rb");
        if (f) {
            if (std::fseek(f, 0, SEEK_END) == 0) {
                const long sz = std::ftell(f);
                if (sz > 0 && sz < (64L * 1024 * 1024) && std::fseek(f, 0, SEEK_SET) == 0) {
                    fileBuf.resize(static_cast<size_t>(sz));
                    if (std::fread(fileBuf.data(), 1, fileBuf.size(), f) != fileBuf.size()) {
                        fileBuf.clear();
                    }
                }
            }
            std::fclose(f);
        }
    }

    VkPipelineCacheCreateInfo desc;
    Com_Memset(&desc, 0, sizeof(desc));
    desc.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;

    bool reused = false;
    if (!fileBuf.empty()) {
        const long fileSize = static_cast<long>(fileBuf.size());
        if (headerMatchesDevice(fileBuf.data(), fileBuf.size(), props)) {
            desc.initialDataSize = fileBuf.size();
            desc.pInitialData = fileBuf.data();
            reused = true;
        } else if (isHeaderOnly(fileBuf.size())) {
            // Not a mismatch. The driver that wrote it kept nothing, so there
            // is nothing to reuse and nothing wrong.
            CL_RefPrintf(PRINT_ALL, "Vulkan: the last run's driver stored nothing in the "
                "pipeline cache (%li byte(s)), so every pipeline is compiled again\n", fileSize);
        } else {
            // Expected after a driver update or when the config directory is
            // shared between machines. Say so; a silent reset looks like a
            // performance regression nobody can explain.
            CL_RefPrintf(PRINT_ALL, "Vulkan: pipeline cache is for a different device or driver, rebuilding\n");
        }
    }

    const VkResult result = vkCreatePipelineCache(vk.device, &desc, VK_NULL_HANDLE, &vk.pipelineCache);

    const long reusedSize = static_cast<long>(fileBuf.size());
    fileBuf.clear();

    if (result != VK_SUCCESS) {
        // A rejected blob is recoverable: retry empty rather than take the
        // whole renderer down over a cache file.
        CL_RefPrintf(PRINT_WARNING, "Vulkan: pipeline cache rejected (%s), rebuilding\n", vk_result_string(result));
        Com_Memset(&desc, 0, sizeof(desc));
        desc.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
        VK_CHECK(vkCreatePipelineCache(vk.device, &desc, VK_NULL_HANDLE, &vk.pipelineCache));
        reused = false;
    }

    if (reused) {
        CL_RefPrintf(PRINT_ALL, "Vulkan: reusing pipeline cache (%li KiB)\n", reusedSize / 1024);
    }
}

void vk_save_pipeline_cache(void)
{
    if (vk.pipelineCache == VK_NULL_HANDLE) {
        return;
    }

    size_t size = 0;
    if (vkGetPipelineCacheData(vk.device, vk.pipelineCache, &size, nullptr) != VK_SUCCESS || size == 0) {
        return;
    }

    void* data = R_Hunk_AllocateTempMemory(static_cast<int>(size));
    if (data == nullptr) {
        return;
    }

    // The cache can grow between the two calls, so trust the size the second
    // call reports rather than the first.
    size_t written = size;
    if (vkGetPipelineCacheData(vk.device, vk.pipelineCache, &written, data) == VK_SUCCESS && written > 0) {
        const std::string cachePath = pipelineCachePath();
        bool saved = false;
        if (!cachePath.empty()) {
            saved = df3::vk_write_file_atomic(cachePath, data, written);
            if (!saved) {
                CL_RefPrintf(PRINT_WARNING, "Vulkan: failed to write pipeline cache '%s'\n", cachePath.c_str());
            }
        }

        // IN BYTES WHEN IT IS SMALL, and it said "0 KiB" before. A cache that
        // is only its own header is what a driver with no pipeline caching
        // hands back, and "saved pipeline cache (0 KiB)" reads like a bug in
        // the writer rather than the fact that there was nothing to write.
        if (saved) {
            if (isHeaderOnly(written)) {
                CL_RefPrintf(PRINT_ALL, "Vulkan: this driver stored nothing in the pipeline "
                    "cache (%u byte(s), a header and no entries)\n", static_cast<unsigned>(written));
            } else {
                CL_RefPrintf(PRINT_ALL, "Vulkan: saved pipeline cache (%u KiB)\n", static_cast<unsigned>(written / 1024));
            }
        }
    }

    R_Hunk_FreeTempMemory(data);
}

void vk_destroy_pipeline_cache(void)
{
    if (vk.pipelineCache == VK_NULL_HANDLE) {
        return;
    }
    vk_save_pipeline_cache();
    vkDestroyPipelineCache(vk.device, vk.pipelineCache, nullptr);
    vk.pipelineCache = VK_NULL_HANDLE;
}

void vk_reset_pipeline_cache(void)
{
    if (vk.device == VK_NULL_HANDLE) {
        return;
    }
    if (vk.pipelineCache != VK_NULL_HANDLE) {
        vkDestroyPipelineCache(vk.device, vk.pipelineCache, nullptr);
        vk.pipelineCache = VK_NULL_HANDLE;
    }
    VkPipelineCacheCreateInfo desc;
    Com_Memset(&desc, 0, sizeof(desc));
    desc.sType = VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO;
    VK_CHECK(vkCreatePipelineCache(vk.device, &desc, VK_NULL_HANDLE, &vk.pipelineCache));
}
