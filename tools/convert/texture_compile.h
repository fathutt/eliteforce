/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_CONVERT_TEXTURE_COMPILE_H
#define DF3_CONVERT_TEXTURE_COMPILE_H

// Offline PNG -> KTX2 texture compiler (AST-36) using vendored MIT bc7enc_rdo
// (BC7 sRGB albedo, BC5 normal, BC4/BC7 linear ORM/masks, uncompressed RGBA8 UI).

#include "src/asset/ktx2.h"

#include <cstdint>
#include <filesystem>
#include <string>

namespace df3convert
{

enum class TextureRole : uint8_t
{
	Albedo = 0,       // BC7 sRGB, full mip chain (linear-space box filter)
	Normal = 1,       // BC5 UNORM, full mip chain (renormalized vectors)
	NormalHeight = 2, // BC7 UNORM linear (preserves height in alpha), full mip chain
	Orm = 3,          // BC7 UNORM linear (multi-channel PBR: ORM/RMO/MOXR/spec), full mip chain
	Mask = 4,         // BC4 UNORM if grayscale/1-channel else BC7 UNORM, full mip chain
	Ui = 5            // Uncompressed RGBA8 sRGB, single mip level (crisp UI/HUD/fonts)
};

enum class TextureQuality : uint8_t
{
	Fast = 0,    // BC7 max_partitions=4, uber=0
	Default = 1, // BC7 max_partitions=16, uber=0
	High = 2     // BC7 max_partitions=64, uber=2
};

struct TextureCompileOptions
{
	// 0 = auto-detect from relative path / filename suffix (and image channels for Mask).
	// Otherwise an explicit df3::ktx2::kVkFormat* value.
	uint32_t forcedVkFormat = df3::ktx2::kVkFormatUndefined;
	TextureQuality quality = TextureQuality::Default;
	bool generateMipmaps = true; // Ignored for auto UI role (always 1 mip unless forced).
	bool useZstd = false;
	bool force = false;
	bool quiet = false;
	uint32_t jobs = 0; // 0 = hardware_concurrency
};

struct TextureCompileStats
{
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t mipLevels = 0;
	uint32_t vkFormat = 0;
	size_t outputBytes = 0;
	TextureRole role = TextureRole::Albedo;
};

struct TextureBatchStats
{
	uint32_t scanned = 0;
	uint32_t converted = 0;
	uint32_t skipped = 0;
	uint32_t failed = 0;
	uint64_t totalOutputBytes = 0;
};

// Classify a texture's semantic role from its relative path (forward or back slashes).
TextureRole ClassifyTextureRole(const std::string& relPath);

// Pick the target VkFormat for a role (and whether the pixels are single-channel/grayscale).
uint32_t PickVkFormatForRole(TextureRole role, bool isGrayscaleOpaque);

// Human-readable names for logging and CLI parsing.
const char* TextureRoleName(TextureRole role);
const char* VkFormatShortName(uint32_t vkFormat);
bool ParseVkFormatName(const std::string& name, uint32_t& outVkFormat);

// Check whether an existing .ktx2 file is up-to-date relative to `srcPng` and has a valid
// KTX2 header whose VkFormat matches what `role` / `opt` expects.
bool IsTextureKtx2UpToDate(const std::filesystem::path& srcPng,
						   const std::filesystem::path& dstKtx2,
						   TextureRole role,
						   const TextureCompileOptions& opt);

// Compress an in-memory RGBA8 buffer into a KTX2 Image.
bool CompileRgbaToKtx2(const uint8_t* rgba,
					   uint32_t width,
					   uint32_t height,
					   TextureRole role,
					   const TextureCompileOptions& opt,
					   df3::ktx2::Image& outImage,
					   TextureCompileStats* outStats,
					   std::string& err);

// Compile a single PNG file on disk to a KTX2 file on disk (atomic temp+rename write).
bool CompilePngFileToKtx2(const std::filesystem::path& srcPng,
						  const std::filesystem::path& dstKtx2,
						  const std::string& relPathForRole,
						  const TextureCompileOptions& opt,
						  TextureCompileStats* outStats,
						  std::string& err);

// Recursively scan `inDir` for `.png` files and incrementally compile them to `.ktx2`
// alongside each `.png` (when `outDir` is empty) or mirrored under `outDir`.
bool ConvertTexturesDirectory(const std::filesystem::path& inDir,
							  const std::filesystem::path& outDir,
							  const TextureCompileOptions& opt,
							  TextureBatchStats& outStats,
							  std::string& err);

} // namespace df3convert

#endif // DF3_CONVERT_TEXTURE_COMPILE_H
