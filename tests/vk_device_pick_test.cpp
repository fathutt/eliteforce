/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Unit tests for FND-121 pure Vulkan helpers: physical device ranking,
// blur-chain mip extent clamping, and tone-map readback pixel decoding.

#include "../src/render/vulkan/vk_device_pick.h"

#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>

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

bool nearf(float a, float b, float eps = 1e-4f)
{
    return std::fabs(a - b) <= eps;
}

void testDeviceRankingAuto()
{
    std::printf("device ranking: auto prefers iGPU over CPU (llvmpipe)\n");
    const VkPhysicalDeviceType llvmpipeThenIgpu[] = {
        VK_PHYSICAL_DEVICE_TYPE_CPU,
        VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU,
    };
    uint32_t order[2] = {};
    vk_order_physical_devices(llvmpipeThenIgpu, 2, -1, order);
    check(order[0] == 1 && order[1] == 0, "[CPU, INTEGRATED] picks INTEGRATED first");

    const VkPhysicalDeviceType allTypes[] = {
        VK_PHYSICAL_DEVICE_TYPE_CPU,
        VK_PHYSICAL_DEVICE_TYPE_OTHER,
        VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU,
        VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU,
        VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU,
    };
    uint32_t orderAll[5] = {};
    vk_order_physical_devices(allTypes, 5, -1, orderAll);
    check(orderAll[0] == 4 && orderAll[1] == 3 && orderAll[2] == 2 && orderAll[3] == 1 && orderAll[4] == 0,
          "full ranking DISCRETE > INTEGRATED > VIRTUAL > OTHER > CPU");

    const VkPhysicalDeviceType twoIgpu[] = {
        VK_PHYSICAL_DEVICE_TYPE_CPU,
        VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU,
        VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU,
    };
    uint32_t orderTie[3] = {};
    vk_order_physical_devices(twoIgpu, 3, -1, orderTie);
    check(orderTie[0] == 1 && orderTie[1] == 2 && orderTie[2] == 0, "stable order on equal ranks");
}

void testDeviceRankingPreferIgpuAndExplicit()
{
    std::printf("device ranking: -2 prefers iGPU, explicit index goes first with ranked fallback\n");
    const VkPhysicalDeviceType types[] = {
        VK_PHYSICAL_DEVICE_TYPE_CPU,
        VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU,
        VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU,
    };
    uint32_t order[3] = {};
    vk_order_physical_devices(types, 3, -2, order);
    check(order[0] == 2 && order[1] == 1 && order[2] == 0,
          "r_device=-2 prefers INTEGRATED > DISCRETE > CPU");

    vk_order_physical_devices(types, 3, 0, order);
    check(order[0] == 0 && order[1] == 1 && order[2] == 2,
          "explicit r_device=0 tried first, fallback falls through DISCRETE then INTEGRATED");

    vk_order_physical_devices(types, 3, 99, order);
    check(order[0] == 1 && order[1] == 2 && order[2] == 0,
          "out-of-range r_device falls back to auto ranking");
}

void testBlurMipExtentNeverZero()
{
    std::printf("blur mip extent: small windows clamp to 1 instead of 0\n");
    check(vk_blur_mip_extent(0, 0) == 1, "base 0 image 0 -> 1");
    check(vk_blur_mip_extent(1, 0) == 1, "base 1 image 0 -> 1");
    check(vk_blur_mip_extent(15, 7) == 1, "base 15 level 3 (>>4) -> 1 (not 0)");
    check(vk_blur_mip_extent(15, 8) == 1, "base 15 image 8 -> 1");
    check(vk_blur_mip_extent(640, 0) == 640, "base 640 image 0 -> 640");
    check(vk_blur_mip_extent(640, 1) == 320, "base 640 image 1 -> 320");
    check(vk_blur_mip_extent(640, 2) == 320, "base 640 image 2 -> 320");
    check(vk_blur_mip_extent(640, 7) == 40, "base 640 image 7 -> 40");
    check(vk_blur_mip_extent(640, 8) == 40, "base 640 image 8 -> 40");
}

void testLuminanceDecodeAllFormats()
{
    std::printf("luminance decode: FP16, UNORM16, RGBA8, BGRA8, 10-bit, B4G4R4A4\n");
    float lum = -1.0f;

    // RGBA16F: (1.0, 0.5, 0.25) -> 0x3C00, 0x3800, 0x3400
    {
        uint16_t fp16[4] = {0x3C00u, 0x3800u, 0x3400u, 0x3C00u};
        uint8_t slot[16] = {};
        std::memcpy(slot, fp16, sizeof(fp16));
        check(vk_decode_luminance_pixel(VK_FORMAT_R16G16B16A16_SFLOAT, slot, &lum), "RGBA16F decoded");
        check(nearf(lum, 0.2126f * 1.0f + 0.7152f * 0.5f + 0.0722f * 0.25f), "RGBA16F luminance matches");
    }

    // RGBA16_UNORM: pure white (65535, 65535, 65535) -> 1.0 (would be NaN if read as FP16!)
    {
        uint16_t u16[4] = {65535u, 65535u, 65535u, 65535u};
        uint8_t slot[16] = {};
        std::memcpy(slot, u16, sizeof(u16));
        check(vk_decode_luminance_pixel(VK_FORMAT_R16G16B16A16_UNORM, slot, &lum), "RGBA16_UNORM decoded");
        check(nearf(lum, 1.0f), "RGBA16_UNORM white -> 1.0 (no FP16 NaN)");
    }

    // RGBA8_UNORM: pure red (255, 0, 0, 255) -> 0.2126
    {
        uint8_t slot[16] = {255, 0, 0, 255};
        check(vk_decode_luminance_pixel(VK_FORMAT_R8G8B8A8_UNORM, slot, &lum), "RGBA8 decoded");
        check(nearf(lum, 0.2126f), "RGBA8 red -> 0.2126");
    }

    // BGRA8_UNORM: pure red in BGRA is (0, 0, 255, 255) -> 0.2126
    {
        uint8_t slot[16] = {0, 0, 255, 255};
        check(vk_decode_luminance_pixel(VK_FORMAT_B8G8R8A8_UNORM, slot, &lum), "BGRA8 decoded");
        check(nearf(lum, 0.2126f), "BGRA8 red -> 0.2126 (channel order respected)");
    }

    // A2B10G10R10_UNORM_PACK32: pure green (g=1023 << 10) -> 0.7152
    {
        uint32_t packed = 1023u << 10;
        uint8_t slot[16] = {};
        std::memcpy(slot, &packed, sizeof(packed));
        check(vk_decode_luminance_pixel(VK_FORMAT_A2B10G10R10_UNORM_PACK32, slot, &lum), "A2B10G10R10 decoded");
        check(nearf(lum, 0.7152f), "A2B10G10R10 green -> 0.7152");
    }

    // A2R10G10B10_UNORM_PACK32: pure blue (b=1023) -> 0.0722
    {
        uint32_t packed = 1023u;
        uint8_t slot[16] = {};
        std::memcpy(slot, &packed, sizeof(packed));
        check(vk_decode_luminance_pixel(VK_FORMAT_A2R10G10B10_UNORM_PACK32, slot, &lum), "A2R10G10B10 decoded");
        check(nearf(lum, 0.0722f), "A2R10G10B10 blue -> 0.0722");
    }

    // B4G4R4A4_UNORM_PACK16: pure white (0xFFFF) -> 1.0
    {
        uint16_t packed = 0xFFFFu;
        uint8_t slot[16] = {};
        std::memcpy(slot, &packed, sizeof(packed));
        check(vk_decode_luminance_pixel(VK_FORMAT_B4G4R4A4_UNORM_PACK16, slot, &lum), "B4G4R4A4 decoded");
        check(nearf(lum, 1.0f), "B4G4R4A4 white -> 1.0");
    }

    // Unknown format returns false cleanly
    {
        uint8_t slot[16] = {};
        check(!vk_decode_luminance_pixel(VK_FORMAT_UNDEFINED, slot, &lum), "unknown format returns false");
    }
}

void testAcquireResultClassification()
{
    std::printf("swapchain acquire classification (FND-73)\n");
    check(vk_classify_acquire_result(VK_SUCCESS, 0, 3, false) == VK_ACQUIRE_OK,
          "VK_SUCCESS with valid index -> OK");
    check(vk_classify_acquire_result(VK_SUBOPTIMAL_KHR, 2, 3, false) == VK_ACQUIRE_SUBOPTIMAL,
          "VK_SUBOPTIMAL_KHR with valid index -> SUBOPTIMAL");
    check(vk_classify_acquire_result(VK_TIMEOUT, 0, 3, false) == VK_ACQUIRE_SKIP_FRAME,
          "VK_TIMEOUT -> SKIP_FRAME (never treated as acquired)");
    check(vk_classify_acquire_result(VK_NOT_READY, 0, 3, false) == VK_ACQUIRE_SKIP_FRAME,
          "VK_NOT_READY -> SKIP_FRAME (never treated as acquired)");
    check(vk_classify_acquire_result(VK_ERROR_OUT_OF_DATE_KHR, 0, 3, false) == VK_ACQUIRE_RETRY_SWAPCHAIN,
          "VK_ERROR_OUT_OF_DATE_KHR first try -> RETRY_SWAPCHAIN");
    check(vk_classify_acquire_result(VK_ERROR_OUT_OF_DATE_KHR, 0, 3, true) == VK_ACQUIRE_FATAL,
          "VK_ERROR_OUT_OF_DATE_KHR second try -> FATAL");
    check(vk_classify_acquire_result(VK_ERROR_DEVICE_LOST, 0, 3, false) == VK_ACQUIRE_FATAL,
          "VK_ERROR_DEVICE_LOST -> FATAL");
    check(vk_classify_acquire_result(VK_SUCCESS, 3, 3, false) == VK_ACQUIRE_FATAL,
          "out-of-range swapchain index -> FATAL");
}

}  // namespace

int main()
{
    testDeviceRankingAuto();
    testDeviceRankingPreferIgpuAndExplicit();
    testBlurMipExtentNeverZero();
    testLuminanceDecodeAllFormats();
    testAcquireResultClassification();

    std::printf("\n%d check(s), %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
