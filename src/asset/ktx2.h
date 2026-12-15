/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_KTX2_H
#define DF3_ASSET_KTX2_H

// Standalone, zero-engine-dependency KTX2 v2.0 container parser & writer (AST-14).
// Shared-ready across DF1/DF2/DF3: validates Khronos KTX2 header, mip level index,
// 2D and 6-face cubemap layouts, supported GPU VkFormat values (RGBA8, RGBA16F,
// BC4, BC5, BC6H, BC7), and optional Zstd supercompression (when DF3_HAVE_ZSTD=1).

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace df3::ktx2
{

// Standard Khronos VkFormat numeric values (kept Vulkan-header-free for standalone reuse).
constexpr uint32_t kVkFormatUndefined        = 0;
constexpr uint32_t kVkFormatR8G8B8A8Unorm    = 37;
constexpr uint32_t kVkFormatR8G8B8A8Srgb     = 43;
constexpr uint32_t kVkFormatR16G16B16A16Sfloat = 97;
constexpr uint32_t kVkFormatBc4UnormBlock    = 139;
constexpr uint32_t kVkFormatBc4SnormBlock    = 140;
constexpr uint32_t kVkFormatBc5UnormBlock    = 141;
constexpr uint32_t kVkFormatBc5SnormBlock    = 142;
constexpr uint32_t kVkFormatBc6hUfloatBlock  = 143;
constexpr uint32_t kVkFormatBc6hSfloatBlock  = 144;
constexpr uint32_t kVkFormatBc7UnormBlock    = 145;
constexpr uint32_t kVkFormatBc7SrgbBlock     = 146;

constexpr uint32_t kSupercompressionNone = 0;
constexpr uint32_t kSupercompressionZstd = 2;

constexpr uint32_t kMaxDimension = 16384;
constexpr uint32_t kMaxMipLevels = 16;
constexpr uint32_t kMaxLayers    = 256;

struct FormatInfo
{
	uint32_t vkFormat    = 0;
	uint32_t blockWidth  = 0;
	uint32_t blockHeight = 0;
	uint32_t blockBytes  = 0;
	uint32_t typeSize    = 1;
	bool     isCompressed = false;
	bool     isSrgb       = false;
	bool     isFloat      = false;
};

struct MipLevel
{
	uint32_t width     = 0;
	uint32_t height    = 0;
	uint32_t faceBytes = 0; // bytes for a single face/layer slice at this mip
	// Contiguous payload: [layer0: face0..faceN-1][layer1: ...]
	std::vector<uint8_t> data;

	const uint8_t* FaceData(uint32_t face, uint32_t layer = 0, uint32_t faceCount = 1) const
	{
		const size_t idx = (static_cast<size_t>(layer) * faceCount + face) * faceBytes;
		if (idx + faceBytes > data.size())
			return nullptr;
		return data.data() + idx;
	}
};

struct Image
{
	uint32_t vkFormat              = 0;
	uint32_t width                 = 0;
	uint32_t height                = 0;
	uint32_t depth                 = 0; // 0 for 2D / cubemap per KTX2 spec
	uint32_t layerCount            = 0; // 0 for non-array per KTX2 spec
	uint32_t faceCount             = 1; // 1 = 2D, 6 = cubemap
	uint32_t supercompressionScheme = kSupercompressionNone;
	std::vector<MipLevel> levels;

	bool IsCubemap() const { return faceCount == 6; }
	uint32_t EffectiveLayers() const { return layerCount == 0 ? 1u : layerCount; }
};

// Look up format layout info. Returns false for unsupported VkFormat values.
bool GetFormatInfo(uint32_t vkFormat, FormatInfo& out);

// Compute byte size of a single 2D slice (one face, one layer) for a supported format.
// Returns 0 on unsupported format or overflow.
size_t ComputeSliceBytes(uint32_t vkFormat, uint32_t width, uint32_t height);

// True if Zstd supercompression support was compiled in.
bool HasZstdSupport();

// Parse a KTX2 buffer into `out`. On failure returns false and writes a clear error.
bool Parse(const uint8_t* bytes, size_t size, Image& out, std::string& err);

// Serialize `img` into a compliant KTX2 v2.0 byte buffer.
// If `useZstd` is true, compresses each mip level with Zstd (fails if Zstd unavailable).
bool Write(const Image& img, std::vector<uint8_t>& outBytes, std::string& err, bool useZstd = false);

// File helpers (standalone std::ifstream / std::ofstream).
bool LoadFile(const std::string& path, Image& out, std::string& err);
bool SaveFile(const std::string& path, const Image& img, std::string& err, bool useZstd = false);

} // namespace df3::ktx2

#endif // DF3_ASSET_KTX2_H
