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

void testCaptureUnpackRgb24()
{
    std::printf("capture unpack rgb24: RGBA8, BGRA8, B4G4R4A4, 10-bit packed, UNORM16, FP16\n");

    // 1. RGBA8_UNORM (2x2 with padded rowPitch=16) + vertical flip check
    {
        uint8_t src[2 * 16] = {};
        // Top row (y=0): pixel(0,0)=(10,20,30,255), pixel(1,0)=(40,50,60,255)
        src[0] = 10; src[1] = 20; src[2] = 30; src[3] = 255;
        src[4] = 40; src[5] = 50; src[6] = 60; src[7] = 255;
        // Bottom row (y=1): pixel(0,1)=(70,80,90,255), pixel(1,1)=(100,110,120,255)
        src[16] = 70;  src[17] = 80;  src[18] = 90;  src[19] = 255;
        src[20] = 100; src[21] = 110; src[22] = 120; src[23] = 255;

        uint8_t dst[2 * 2 * 3] = {};
        check(vk_unpack_capture_rgb24(VK_FORMAT_R8G8B8A8_UNORM, src, 16, 2, 2, dst), "RGBA8 unpack ok");
        // Bottom-up output: row 0 in dst is src y=1; row 1 in dst is src y=0
        check(dst[0] == 70 && dst[1] == 80 && dst[2] == 90, "RGBA8 bottom row pixel 0");
        check(dst[3] == 100 && dst[4] == 110 && dst[5] == 120, "RGBA8 bottom row pixel 1");
        check(dst[6] == 10 && dst[7] == 20 && dst[8] == 30, "RGBA8 top row pixel 0");
        check(dst[9] == 40 && dst[10] == 50 && dst[11] == 60, "RGBA8 top row pixel 1");
    }

    // 2. BGRA8_UNORM swaps B and R into RGB
    {
        uint8_t src[4] = {197, 174, 152, 255};  // B=197, G=174, R=152 (sky blue)
        uint8_t dst[3] = {};
        check(vk_unpack_capture_rgb24(VK_FORMAT_B8G8R8A8_UNORM, src, 4, 1, 1, dst), "BGRA8 unpack ok");
        check(dst[0] == 152 && dst[1] == 174 && dst[2] == 197, "BGRA8 sky blue -> RGB(152,174,197)");
    }

    // 3. B4G4R4A4_UNORM_PACK16: [15:12]=B, [11:8]=G, [7:4]=R, [3:0]=A
    {
        const uint16_t p = (uint16_t)((0xFu << 12) | (0x8u << 8) | (0x2u << 4) | 0xFu);
        uint8_t src[2] = {};
        std::memcpy(src, &p, sizeof(p));
        uint8_t dst[3] = {};
        check(vk_unpack_capture_rgb24(VK_FORMAT_B4G4R4A4_UNORM_PACK16, src, 2, 1, 1, dst), "B4G4R4A4 unpack ok");
        check(dst[0] == 34 && dst[1] == 136 && dst[2] == 255, "B4G4R4A4 full-range RGB(34,136,255)");
    }

    // 4. A2B10G10R10_UNORM_PACK32: [29:20]=B, [19:10]=G, [9:0]=R
    {
        const uint32_t sky = (3u << 30) | (790u << 20) | (698u << 10) | 610u;
        const uint32_t amber = (3u << 30) | (317u << 20) | (642u << 10) | 810u;
        const uint32_t pure_white = 0xFFFFFFFFu;
        uint32_t row[3] = {sky, amber, pure_white};
        uint8_t dst[9] = {};
        check(vk_unpack_capture_rgb24(VK_FORMAT_A2B10G10R10_UNORM_PACK32,
                  reinterpret_cast<const uint8_t*>(row), sizeof(row), 3, 1, dst),
              "A2B10G10R10 unpack ok");
        check(dst[0] == 152 && dst[1] == 174 && dst[2] == 197, "A2B10G10R10 sky blue");
        check(dst[3] == 202 && dst[4] == 160 && dst[5] == 79, "A2B10G10R10 amber gold");
        check(dst[6] == 255 && dst[7] == 255 && dst[8] == 255, "A2B10G10R10 white -> 255");
    }

    // 5. A2R10G10B10_UNORM_PACK32: [29:20]=R, [19:10]=G, [9:0]=B
    {
        const uint32_t sky = (3u << 30) | (610u << 20) | (698u << 10) | 790u;
        uint8_t dst[3] = {};
        check(vk_unpack_capture_rgb24(VK_FORMAT_A2R10G10B10_UNORM_PACK32,
                  reinterpret_cast<const uint8_t*>(&sky), 4, 1, 1, dst),
              "A2R10G10B10 unpack ok");
        check(dst[0] == 152 && dst[1] == 174 && dst[2] == 197, "A2R10G10B10 sky blue");
    }

    // 6. R16G16B16A16_UNORM
    {
        const uint16_t u[4] = {65535u, 32768u, 0u, 65535u};
        uint8_t dst[3] = {};
        check(vk_unpack_capture_rgb24(VK_FORMAT_R16G16B16A16_UNORM,
                  reinterpret_cast<const uint8_t*>(u), 8, 1, 1, dst),
              "R16G16B16A16_UNORM unpack ok");
        check(dst[0] == 255 && dst[1] == 128 && dst[2] == 0, "R16G16B16A16_UNORM RGB(255,128,0)");
    }

    // 7. R16G16B16A16_SFLOAT (in-range, >1.0 HDR clamp, negative, NaN)
    {
        // 1.0=0x3C00, 0.5=0x3800, 0.25=0x3400; 2.0=0x4000, -1.0=0xBC00, NaN=0x7E00
        const uint16_t fp16[8] = {0x3C00u, 0x3800u, 0x3400u, 0x3C00u,
                                  0x4000u, 0xBC00u, 0x7E00u, 0x3C00u};
        uint8_t dst[6] = {};
        check(vk_unpack_capture_rgb24(VK_FORMAT_R16G16B16A16_SFLOAT,
                  reinterpret_cast<const uint8_t*>(fp16), sizeof(fp16), 2, 1, dst),
              "R16G16B16A16_SFLOAT unpack ok");
        check(dst[0] == 255 && dst[1] == 128 && dst[2] == 64, "FP16 (1.0, 0.5, 0.25) -> (255, 128, 64)");
        check(dst[3] == 255 && dst[4] == 0 && dst[5] == 0, "FP16 (2.0, -1.0, NaN) clamps to (255, 0, 0)");
    }

    // 8. Unknown format returns false cleanly
    {
        uint8_t src[4] = {1, 2, 3, 4};
        uint8_t dst[3] = {};
        check(!vk_unpack_capture_rgb24(VK_FORMAT_UNDEFINED, src, 4, 1, 1, dst), "unknown format returns false");
    }
}

}  // namespace

int main()
{
    testDeviceRankingAuto();
    testDeviceRankingPreferIgpuAndExplicit();
    testBlurMipExtentNeverZero();
    testLuminanceDecodeAllFormats();
    testAcquireResultClassification();
    testCaptureUnpackRgb24();

    std::printf("\n%d check(s), %d failure(s)\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}
