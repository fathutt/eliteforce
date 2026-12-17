/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/texture_compile.h"

#include "bc7enc.h"
#include "rgbcx.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#if defined(_MSC_VER)
#pragma warning(push, 0)
#elif defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#include "src/render/vulkan/utils/stb_image.h"
#if defined(_MSC_VER)
#pragma warning(pop)
#elif defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <mutex>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace df3convert
{
namespace
{

std::once_flag g_encodersInitOnce;
float g_srgbToLinearLut[256];

void EnsureEncodersInitialized()
{
	std::call_once(g_encodersInitOnce, []() {
		bc7enc_compress_block_init();
		rgbcx::init(rgbcx::bc1_approx_mode::cBC1Ideal);
		for (int i = 0; i < 256; ++i)
		{
			const float s = static_cast<float>(i) / 255.0f;
			g_srgbToLinearLut[i] = (s <= 0.04045f)
				? (s / 12.92f)
				: std::pow((s + 0.055f) / 1.055f, 2.4f);
		}
	});
}

inline uint8_t LinearToSrgbByte(float lin)
{
	if (lin <= 0.0f)
		return 0;
	if (lin >= 1.0f)
		return 255;
	const float s = (lin <= 0.0031308f)
		? (lin * 12.92f)
		: (1.055f * std::pow(lin, 1.0f / 2.4f) - 0.055f);
	const int v = static_cast<int>(s * 255.0f + 0.5f);
	return static_cast<uint8_t>(std::clamp(v, 0, 255));
}

std::string NormalizeLowerPath(const std::string& p)
{
	std::string out;
	out.reserve(p.size());
	for (unsigned char c : p)
	{
		if (c == '\\')
			out.push_back('/');
		else
			out.push_back(static_cast<char>(std::tolower(c)));
	}
	return out;
}

bool EndsWith(const std::string& s, const std::string& suffix)
{
	return s.size() >= suffix.size() &&
	       s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool ContainsPathSegment(const std::string& normPath, const char* seg)
{
	const std::string needle(seg);
	if (normPath.rfind(needle, 0) == 0)
		return true;
	return normPath.find("/" + needle) != std::string::npos;
}

bool IsGrayscaleOpaqueRgba(const uint8_t* rgba, uint32_t width, uint32_t height)
{
	const size_t count = static_cast<size_t>(width) * height;
	for (size_t i = 0; i < count; ++i)
	{
		const uint8_t* p = rgba + i * 4;
		if (p[0] != p[1] || p[0] != p[2] || p[3] != 255)
			return false;
	}
	return true;
}

void DownsampleMipRgba(const std::vector<uint8_t>& src,
					   uint32_t sw,
					   uint32_t sh,
					   bool isSrgb,
					   bool isNormal,
					   std::vector<uint8_t>& dst,
					   uint32_t& dw,
					   uint32_t& dh)
{
	dw = std::max<uint32_t>(1u, sw >> 1);
	dh = std::max<uint32_t>(1u, sh >> 1);
	dst.resize(static_cast<size_t>(dw) * dh * 4);

	for (uint32_t y = 0; y < dh; ++y)
	{
		const uint32_t sy0 = y * 2;
		const uint32_t sy1 = std::min(sy0 + 1, sh - 1);
		for (uint32_t x = 0; x < dw; ++x)
		{
			const uint32_t sx0 = x * 2;
			const uint32_t sx1 = std::min(sx0 + 1, sw - 1);

			const uint8_t* p00 = src.data() + (static_cast<size_t>(sy0) * sw + sx0) * 4;
			const uint8_t* p10 = src.data() + (static_cast<size_t>(sy0) * sw + sx1) * 4;
			const uint8_t* p01 = src.data() + (static_cast<size_t>(sy1) * sw + sx0) * 4;
			const uint8_t* p11 = src.data() + (static_cast<size_t>(sy1) * sw + sx1) * 4;
			uint8_t* out = dst.data() + (static_cast<size_t>(y) * dw + x) * 4;

			if (isNormal)
			{
				const uint8_t* ps[4] = { p00, p10, p01, p11 };
				float nx = 0.0f, ny = 0.0f, nz = 0.0f;
				uint32_t aSum = 0;
				for (const uint8_t* p : ps)
				{
					const float vx = static_cast<float>(p[0]) * (2.0f / 255.0f) - 1.0f;
					const float vy = static_cast<float>(p[1]) * (2.0f / 255.0f) - 1.0f;
					float vz = static_cast<float>(p[2]) * (2.0f / 255.0f) - 1.0f;
					if (p[2] == 0)
					{
						const float z2 = 1.0f - vx * vx - vy * vy;
						vz = (z2 > 0.0f) ? std::sqrt(z2) : 0.0f;
					}
					nx += vx;
					ny += vy;
					nz += vz;
					aSum += p[3];
				}
				const float len = std::sqrt(nx * nx + ny * ny + nz * nz);
				if (len > 1e-6f)
				{
					nx /= len;
					ny /= len;
					nz /= len;
				}
				else
				{
					nx = 0.0f;
					ny = 0.0f;
					nz = 1.0f;
				}
				out[0] = static_cast<uint8_t>(std::clamp(static_cast<int>((nx * 0.5f + 0.5f) * 255.0f + 0.5f), 0, 255));
				out[1] = static_cast<uint8_t>(std::clamp(static_cast<int>((ny * 0.5f + 0.5f) * 255.0f + 0.5f), 0, 255));
				out[2] = static_cast<uint8_t>(std::clamp(static_cast<int>((nz * 0.5f + 0.5f) * 255.0f + 0.5f), 0, 255));
				out[3] = static_cast<uint8_t>((aSum + 2u) / 4u);
			}
			else if (isSrgb)
			{
				const uint8_t* ps[4] = { p00, p10, p01, p11 };
				float rSum = 0.0f, gSum = 0.0f, bSum = 0.0f, wSum = 0.0f;
				uint32_t aSum = 0;
				for (const uint8_t* p : ps)
				{
					const float a = static_cast<float>(p[3]) / 255.0f;
					rSum += g_srgbToLinearLut[p[0]] * a;
					gSum += g_srgbToLinearLut[p[1]] * a;
					bSum += g_srgbToLinearLut[p[2]] * a;
					wSum += a;
					aSum += p[3];
				}
				if (wSum > 1e-5f)
				{
					out[0] = LinearToSrgbByte(rSum / wSum);
					out[1] = LinearToSrgbByte(gSum / wSum);
					out[2] = LinearToSrgbByte(bSum / wSum);
				}
				else
				{
					const float rPlain = 0.25f * (g_srgbToLinearLut[p00[0]] + g_srgbToLinearLut[p10[0]] +
												  g_srgbToLinearLut[p01[0]] + g_srgbToLinearLut[p11[0]]);
					const float gPlain = 0.25f * (g_srgbToLinearLut[p00[1]] + g_srgbToLinearLut[p10[1]] +
												  g_srgbToLinearLut[p01[1]] + g_srgbToLinearLut[p11[1]]);
					const float bPlain = 0.25f * (g_srgbToLinearLut[p00[2]] + g_srgbToLinearLut[p10[2]] +
												  g_srgbToLinearLut[p01[2]] + g_srgbToLinearLut[p11[2]]);
					out[0] = LinearToSrgbByte(rPlain);
					out[1] = LinearToSrgbByte(gPlain);
					out[2] = LinearToSrgbByte(bPlain);
				}
				out[3] = static_cast<uint8_t>((aSum + 2u) / 4u);
			}
			else
			{
				for (int c = 0; c < 4; ++c)
				{
					const uint32_t s = static_cast<uint32_t>(p00[c]) + p10[c] + p01[c] + p11[c];
					out[c] = static_cast<uint8_t>((s + 2u) / 4u);
				}
			}
		}
	}
}

void EncodeMipLevel(const uint8_t* rgba,
					uint32_t width,
					uint32_t height,
					uint32_t vkFormat,
					TextureQuality quality,
					df3::ktx2::MipLevel& outLevel)
{
	outLevel.width = width;
	outLevel.height = height;
	const size_t sliceBytes = df3::ktx2::ComputeSliceBytes(vkFormat, width, height);
	outLevel.faceBytes = static_cast<uint32_t>(sliceBytes);
	outLevel.data.resize(sliceBytes);

	if (vkFormat == df3::ktx2::kVkFormatR8G8B8A8Srgb || vkFormat == df3::ktx2::kVkFormatR8G8B8A8Unorm)
	{
		std::memcpy(outLevel.data.data(), rgba, sliceBytes);
		return;
	}

	const uint32_t blocksX = (width + 3u) / 4u;
	const uint32_t blocksY = (height + 3u) / 4u;

	bc7enc_compress_block_params bc7Params{};
	if (vkFormat == df3::ktx2::kVkFormatBc7SrgbBlock || vkFormat == df3::ktx2::kVkFormatBc7UnormBlock)
	{
		bc7enc_compress_block_params_init(&bc7Params);
		if (vkFormat == df3::ktx2::kVkFormatBc7UnormBlock)
			bc7enc_compress_block_params_init_linear_weights(&bc7Params);
		switch (quality)
		{
		case TextureQuality::Fast:
			bc7Params.m_max_partitions = 4;
			bc7Params.m_uber_level = 0;
			break;
		case TextureQuality::Default:
			bc7Params.m_max_partitions = 16;
			bc7Params.m_uber_level = 0;
			break;
		case TextureQuality::High:
			bc7Params.m_max_partitions = BC7ENC_MAX_PARTITIONS;
			bc7Params.m_uber_level = 2;
			break;
		}
	}

	const size_t blockStride = (vkFormat == df3::ktx2::kVkFormatBc4UnormBlock) ? 8u : 16u;
	uint8_t blockPixels[16 * 4];

	for (uint32_t by = 0; by < blocksY; ++by)
	{
		for (uint32_t bx = 0; bx < blocksX; ++bx)
		{
			for (uint32_t py = 0; py < 4; ++py)
			{
				const uint32_t sy = std::min(by * 4u + py, height - 1u);
				for (uint32_t px = 0; px < 4; ++px)
				{
					const uint32_t sx = std::min(bx * 4u + px, width - 1u);
					const uint8_t* srcPx = rgba + (static_cast<size_t>(sy) * width + sx) * 4u;
					uint8_t* dstPx = blockPixels + (static_cast<size_t>(py) * 4u + px) * 4u;
					dstPx[0] = srcPx[0];
					dstPx[1] = srcPx[1];
					dstPx[2] = srcPx[2];
					dstPx[3] = srcPx[3];
				}
			}

			uint8_t* dstBlock = outLevel.data.data() + (static_cast<size_t>(by) * blocksX + bx) * blockStride;
			if (vkFormat == df3::ktx2::kVkFormatBc7SrgbBlock || vkFormat == df3::ktx2::kVkFormatBc7UnormBlock)
			{
				bc7enc_compress_block(dstBlock, blockPixels, &bc7Params);
			}
			else if (vkFormat == df3::ktx2::kVkFormatBc5UnormBlock)
			{
				rgbcx::encode_bc5(dstBlock, blockPixels, 0, 1, 4);
			}
			else if (vkFormat == df3::ktx2::kVkFormatBc4UnormBlock)
			{
				rgbcx::encode_bc4(dstBlock, blockPixels, 4);
			}
		}
	}
}

bool ReadWholeFile(const fs::path& path, std::vector<uint8_t>& out, std::string& err)
{
	std::ifstream f(path, std::ios::binary | std::ios::ate);
	if (!f)
		return err = "cannot open " + path.string(), false;
	const std::streamoff sz = f.tellg();
	if (sz < 0)
		return err = "cannot stat " + path.string(), false;
	out.resize(static_cast<size_t>(sz));
	f.seekg(0, std::ios::beg);
	if (sz > 0 && !f.read(reinterpret_cast<char*>(out.data()), sz))
		return err = "read error on " + path.string(), false;
	return true;
}

bool WriteAtomicBytes(const fs::path& dstPath, const std::vector<uint8_t>& bytes, std::string& err)
{
	std::error_code ec;
	if (dstPath.has_parent_path())
		fs::create_directories(dstPath.parent_path(), ec);

	static std::atomic<uint64_t> s_tmpCounter{ 0 };
	const uint64_t seq = s_tmpCounter.fetch_add(1, std::memory_order_relaxed);
	fs::path tmpPath = dstPath;
	tmpPath += ".tmp." + std::to_string(seq);

	{
		std::ofstream f(tmpPath, std::ios::binary | std::ios::trunc);
		if (!f)
			return err = "cannot create " + tmpPath.string(), false;
		if (!bytes.empty() && !f.write(reinterpret_cast<const char*>(bytes.data()),
									   static_cast<std::streamsize>(bytes.size())))
		{
			f.close();
			fs::remove(tmpPath, ec);
			return err = "write error on " + tmpPath.string(), false;
		}
		if (!f.good())
		{
			f.close();
			fs::remove(tmpPath, ec);
			return err = "flush error on " + tmpPath.string(), false;
		}
	}

	fs::rename(tmpPath, dstPath, ec);
	if (ec)
	{
		std::error_code rmEc;
		fs::remove(dstPath, rmEc);
		ec.clear();
		fs::rename(tmpPath, dstPath, ec);
		if (ec)
		{
			fs::remove(tmpPath, rmEc);
			return err = "rename failed for " + dstPath.string() + ": " + ec.message(), false;
		}
	}
	return true;
}

bool ReadKtx2HeaderFormat(const fs::path& path, uint32_t& outVkFormat, uint32_t& outSupercomp)
{
	static constexpr uint8_t kSig[12] = {
		0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32, 0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A
	};
	std::ifstream f(path, std::ios::binary);
	if (!f)
		return false;
	uint8_t hdr[80];
	if (!f.read(reinterpret_cast<char*>(hdr), sizeof(hdr)))
		return false;
	if (std::memcmp(hdr, kSig, sizeof(kSig)) != 0)
		return false;
	std::memcpy(&outVkFormat, hdr + 12, sizeof(outVkFormat));
	std::memcpy(&outSupercomp, hdr + 44, sizeof(outSupercomp));
	return true;
}

} // namespace

TextureRole ClassifyTextureRole(const std::string& relPath)
{
	const std::string norm = NormalizeLowerPath(relPath);

	// 1. UI / 2D / HUD / Menu / Fonts stay uncompressed RGBA8 sRGB.
	if (ContainsPathSegment(norm, "gfx/2d/") ||
	    ContainsPathSegment(norm, "gfx/hud/") ||
	    ContainsPathSegment(norm, "gfx/menus/") ||
	    ContainsPathSegment(norm, "gfx/misc/") ||
	    ContainsPathSegment(norm, "gfx/console") ||
	    ContainsPathSegment(norm, "menu/") ||
	    ContainsPathSegment(norm, "menus/") ||
	    ContainsPathSegment(norm, "ui/") ||
	    ContainsPathSegment(norm, "hud/") ||
	    ContainsPathSegment(norm, "font/") ||
	    ContainsPathSegment(norm, "fonts/") ||
	    ContainsPathSegment(norm, "icons/"))
	{
		return TextureRole::Ui;
	}

	// Extract filename stem (strip directory and last extension).
	std::string name = norm;
	const size_t slash = name.find_last_of('/');
	if (slash != std::string::npos)
		name = name.substr(slash + 1);
	const size_t dot = name.find_last_of('.');
	if (dot != std::string::npos)
		name = name.substr(0, dot);

	// 2. Normal+Height maps (need alpha for height -> linear BC7).
	if (EndsWith(name, "_nh") || EndsWith(name, "_normalheight"))
		return TextureRole::NormalHeight;

	// 3. Normal maps (2-channel XY -> BC5 UNORM; renderer swizzles R->A, G->G and reconstructs Z).
	if (EndsWith(name, "_n") || EndsWith(name, "_normal") || EndsWith(name, "_norm") ||
	    EndsWith(name, "_nrm") || EndsWith(name, "_bump"))
		return TextureRole::Normal;

	// 4. Multi-channel linear PBR physical maps (ORM/RMO/MOXR/specular -> linear BC7).
	if (EndsWith(name, "_orm") || EndsWith(name, "_orms") ||
	    EndsWith(name, "_rmo") || EndsWith(name, "_rmos") ||
	    EndsWith(name, "_moxr") || EndsWith(name, "_mosr") ||
	    EndsWith(name, "_spec") || EndsWith(name, "_specular") ||
	    EndsWith(name, "_pbr"))
		return TextureRole::Orm;

	// 5. Single-channel linear masks (BC4 UNORM when grayscale, BC7 UNORM if multi-channel).
	if (EndsWith(name, "_ao") || EndsWith(name, "_rough") || EndsWith(name, "_roughness") ||
	    EndsWith(name, "_metal") || EndsWith(name, "_metallic") ||
	    EndsWith(name, "_height") || EndsWith(name, "_disp") || EndsWith(name, "_mask"))
		return TextureRole::Mask;

	// 6. Default: sRGB color / albedo / emissive -> BC7 sRGB.
	return TextureRole::Albedo;
}

uint32_t PickVkFormatForRole(TextureRole role, bool isGrayscaleOpaque)
{
	switch (role)
	{
	case TextureRole::Albedo:
		return df3::ktx2::kVkFormatBc7SrgbBlock;
	case TextureRole::Normal:
		return df3::ktx2::kVkFormatBc5UnormBlock;
	case TextureRole::NormalHeight:
		return df3::ktx2::kVkFormatBc7UnormBlock;
	case TextureRole::Orm:
		return df3::ktx2::kVkFormatBc7UnormBlock;
	case TextureRole::Mask:
		return isGrayscaleOpaque ? df3::ktx2::kVkFormatBc4UnormBlock : df3::ktx2::kVkFormatBc7UnormBlock;
	case TextureRole::Ui:
		return df3::ktx2::kVkFormatR8G8B8A8Srgb;
	}
	return df3::ktx2::kVkFormatBc7SrgbBlock;
}

const char* TextureRoleName(TextureRole role)
{
	switch (role)
	{
	case TextureRole::Albedo:       return "albedo";
	case TextureRole::Normal:       return "normal";
	case TextureRole::NormalHeight: return "normalheight";
	case TextureRole::Orm:          return "orm";
	case TextureRole::Mask:         return "mask";
	case TextureRole::Ui:           return "ui";
	}
	return "unknown";
}

const char* VkFormatShortName(uint32_t vkFormat)
{
	switch (vkFormat)
	{
	case df3::ktx2::kVkFormatBc7SrgbBlock:   return "bc7-srgb";
	case df3::ktx2::kVkFormatBc7UnormBlock:  return "bc7-unorm";
	case df3::ktx2::kVkFormatBc5UnormBlock:  return "bc5";
	case df3::ktx2::kVkFormatBc4UnormBlock:  return "bc4";
	case df3::ktx2::kVkFormatR8G8B8A8Srgb:   return "rgba8-srgb";
	case df3::ktx2::kVkFormatR8G8B8A8Unorm:  return "rgba8-unorm";
	default:                                 return "unknown";
	}
}

bool ParseVkFormatName(const std::string& name, uint32_t& outVkFormat)
{
	const std::string low = NormalizeLowerPath(name);
	if (low == "auto")
	{
		outVkFormat = df3::ktx2::kVkFormatUndefined;
		return true;
	}
	if (low == "bc7-srgb" || low == "bc7_srgb")
	{
		outVkFormat = df3::ktx2::kVkFormatBc7SrgbBlock;
		return true;
	}
	if (low == "bc7-unorm" || low == "bc7_unorm" || low == "bc7")
	{
		outVkFormat = df3::ktx2::kVkFormatBc7UnormBlock;
		return true;
	}
	if (low == "bc5" || low == "bc5-unorm" || low == "bc5_unorm")
	{
		outVkFormat = df3::ktx2::kVkFormatBc5UnormBlock;
		return true;
	}
	if (low == "bc4" || low == "bc4-unorm" || low == "bc4_unorm")
	{
		outVkFormat = df3::ktx2::kVkFormatBc4UnormBlock;
		return true;
	}
	if (low == "rgba8-srgb" || low == "rgba8_srgb")
	{
		outVkFormat = df3::ktx2::kVkFormatR8G8B8A8Srgb;
		return true;
	}
	if (low == "rgba8-unorm" || low == "rgba8_unorm" || low == "rgba8")
	{
		outVkFormat = df3::ktx2::kVkFormatR8G8B8A8Unorm;
		return true;
	}
	return false;
}

bool IsTextureKtx2UpToDate(const fs::path& srcPng,
						   const fs::path& dstKtx2,
						   TextureRole role,
						   const TextureCompileOptions& opt)
{
	std::error_code ec;
	if (!fs::exists(dstKtx2, ec) || !fs::is_regular_file(dstKtx2, ec))
		return false;

	const auto srcTime = fs::last_write_time(srcPng, ec);
	if (ec)
		return false;
	const auto dstTime = fs::last_write_time(dstKtx2, ec);
	if (ec || dstTime < srcTime)
		return false;

	uint32_t hdrFormat = 0;
	uint32_t hdrSuper = 0;
	if (!ReadKtx2HeaderFormat(dstKtx2, hdrFormat, hdrSuper))
		return false;

	const uint32_t wantSuper = opt.useZstd ? df3::ktx2::kSupercompressionZstd : df3::ktx2::kSupercompressionNone;
	if (hdrSuper != wantSuper)
		return false;

	if (opt.forcedVkFormat != df3::ktx2::kVkFormatUndefined)
		return hdrFormat == opt.forcedVkFormat;

	if (role == TextureRole::Mask)
		return hdrFormat == df3::ktx2::kVkFormatBc4UnormBlock || hdrFormat == df3::ktx2::kVkFormatBc7UnormBlock;

	return hdrFormat == PickVkFormatForRole(role, false);
}

bool CompileRgbaToKtx2(const uint8_t* rgba,
					   uint32_t width,
					   uint32_t height,
					   TextureRole role,
					   const TextureCompileOptions& opt,
					   df3::ktx2::Image& outImage,
					   TextureCompileStats* outStats,
					   std::string& err)
{
	outImage = df3::ktx2::Image{};
	err.clear();

	if (!rgba || width == 0 || height == 0 ||
	    width > df3::ktx2::kMaxDimension || height > df3::ktx2::kMaxDimension)
	{
		err = "invalid image dimensions";
		return false;
	}

	EnsureEncodersInitialized();

	uint32_t vkFormat = opt.forcedVkFormat;
	if (vkFormat == df3::ktx2::kVkFormatUndefined)
	{
		const bool isGray = (role == TextureRole::Mask) ? IsGrayscaleOpaqueRgba(rgba, width, height) : false;
		vkFormat = PickVkFormatForRole(role, isGray);
	}

	df3::ktx2::FormatInfo fmtInfo{};
	if (!df3::ktx2::GetFormatInfo(vkFormat, fmtInfo) || fmtInfo.isFloat)
	{
		err = "unsupported target VkFormat " + std::to_string(vkFormat);
		return false;
	}

	const bool wantMips = opt.generateMipmaps &&
	                      !(opt.forcedVkFormat == df3::ktx2::kVkFormatUndefined && role == TextureRole::Ui);
	const bool isSrgb = fmtInfo.isSrgb;
	const bool isNormal = (role == TextureRole::Normal || vkFormat == df3::ktx2::kVkFormatBc5UnormBlock);

	outImage.vkFormat = vkFormat;
	outImage.width = width;
	outImage.height = height;
	outImage.depth = 0;
	outImage.layerCount = 0;
	outImage.faceCount = 1;
	outImage.supercompressionScheme = opt.useZstd ? df3::ktx2::kSupercompressionZstd : df3::ktx2::kSupercompressionNone;

	std::vector<uint8_t> curPixels(rgba, rgba + static_cast<size_t>(width) * height * 4u);
	uint32_t curW = width;
	uint32_t curH = height;

	for (uint32_t m = 0; m < df3::ktx2::kMaxMipLevels; ++m)
	{
		df3::ktx2::MipLevel lvl{};
		EncodeMipLevel(curPixels.data(), curW, curH, vkFormat, opt.quality, lvl);
		outImage.levels.push_back(std::move(lvl));

		if (!wantMips || (curW == 1u && curH == 1u))
			break;

		std::vector<uint8_t> nextPixels;
		uint32_t nextW = 0, nextH = 0;
		DownsampleMipRgba(curPixels, curW, curH, isSrgb, isNormal, nextPixels, nextW, nextH);
		curPixels = std::move(nextPixels);
		curW = nextW;
		curH = nextH;
	}

	if (outStats)
	{
		outStats->width = width;
		outStats->height = height;
		outStats->mipLevels = static_cast<uint32_t>(outImage.levels.size());
		outStats->vkFormat = vkFormat;
		outStats->role = role;
		outStats->outputBytes = 0;
	}
	return true;
}

bool CompilePngFileToKtx2(const fs::path& srcPng,
						  const fs::path& dstKtx2,
						  const std::string& relPathForRole,
						  const TextureCompileOptions& opt,
						  TextureCompileStats* outStats,
						  std::string& err)
{
	std::vector<uint8_t> pngBytes;
	if (!ReadWholeFile(srcPng, pngBytes, err))
		return false;
	if (pngBytes.empty())
		return err = "empty PNG file " + srcPng.string(), false;

	int w = 0, h = 0, comp = 0;
	unsigned char* rgba = stbi_load_from_memory(
		pngBytes.data(), static_cast<int>(pngBytes.size()), &w, &h, &comp, 4);
	if (!rgba)
	{
		const char* reason = stbi_failure_reason();
		err = std::string("PNG decode failed for ") + srcPng.string() + ": " + (reason ? reason : "unknown");
		return false;
	}

	const TextureRole role = ClassifyTextureRole(relPathForRole);
	df3::ktx2::Image ktxImg;
	TextureCompileStats localStats{};
	const bool ok = CompileRgbaToKtx2(rgba, static_cast<uint32_t>(w), static_cast<uint32_t>(h),
									  role, opt, ktxImg, &localStats, err);
	stbi_image_free(rgba);
	if (!ok)
		return false;

	std::vector<uint8_t> ktxBytes;
	if (!df3::ktx2::Write(ktxImg, ktxBytes, err, opt.useZstd))
		return false;

	if (!WriteAtomicBytes(dstKtx2, ktxBytes, err))
		return false;

	localStats.outputBytes = ktxBytes.size();
	if (outStats)
		*outStats = localStats;
	return true;
}

bool ConvertTexturesDirectory(const fs::path& inDir,
							  const fs::path& outDir,
							  const TextureCompileOptions& opt,
							  TextureBatchStats& outStats,
							  std::string& err)
{
	outStats = TextureBatchStats{};
	err.clear();

	std::error_code ec;
	if (!fs::exists(inDir, ec) || !fs::is_directory(inDir, ec))
	{
		err = "input directory does not exist: " + inDir.string();
		return false;
	}

	struct JobItem
	{
		fs::path srcPng;
		fs::path dstKtx2;
		std::string relPath;
		TextureRole role = TextureRole::Albedo;
	};

	std::vector<JobItem> work;
	for (auto it = fs::recursive_directory_iterator(inDir, ec); !ec && it != fs::recursive_directory_iterator();
		 it.increment(ec))
	{
		if (!it->is_regular_file(ec))
			continue;
		const fs::path p = it->path();
		const std::string ext = NormalizeLowerPath(p.extension().string());
		if (ext != ".png")
			continue;

		const fs::path rel = fs::relative(p, inDir, ec);
		if (ec)
			continue;

		fs::path dst = outDir.empty() ? p : (outDir / rel);
		dst.replace_extension(".ktx2");

		const std::string relStr = rel.generic_string();
		const TextureRole role = ClassifyTextureRole(relStr);

		++outStats.scanned;
		if (!opt.force && IsTextureKtx2UpToDate(p, dst, role, opt))
		{
			++outStats.skipped;
			continue;
		}
		work.push_back({ p, dst, relStr, role });
	}
	if (ec)
	{
		err = "directory scan error: " + ec.message();
		return false;
	}

	if (work.empty())
		return true;

	std::sort(work.begin(), work.end(), [](const JobItem& a, const JobItem& b) {
		return a.relPath < b.relPath;
	});

	EnsureEncodersInitialized();

	uint32_t threadCount = opt.jobs;
	if (threadCount == 0)
	{
		threadCount = std::thread::hardware_concurrency();
		if (threadCount == 0)
			threadCount = 1;
	}
	threadCount = std::min<uint32_t>(threadCount, static_cast<uint32_t>(work.size()));

	std::atomic<size_t> nextIndex{ 0 };
	std::atomic<uint32_t> converted{ 0 };
	std::atomic<uint32_t> failed{ 0 };
	std::atomic<uint64_t> totalBytes{ 0 };
	std::mutex logMutex;
	std::string firstError;

	auto worker = [&]() {
		while (true)
		{
			const size_t idx = nextIndex.fetch_add(1, std::memory_order_relaxed);
			if (idx >= work.size())
				break;

			const JobItem& item = work[idx];
			TextureCompileStats st{};
			std::string itemErr;
			if (CompilePngFileToKtx2(item.srcPng, item.dstKtx2, item.relPath, opt, &st, itemErr))
			{
				converted.fetch_add(1, std::memory_order_relaxed);
				totalBytes.fetch_add(st.outputBytes, std::memory_order_relaxed);
				if (!opt.quiet)
				{
					std::lock_guard<std::mutex> lk(logMutex);
					std::printf("  [ok] %s -> %s (%ux%u %s mips=%u %zu B)\n",
								item.relPath.c_str(), item.dstKtx2.filename().string().c_str(),
								st.width, st.height, VkFormatShortName(st.vkFormat), st.mipLevels, st.outputBytes);
				}
			}
			else
			{
				failed.fetch_add(1, std::memory_order_relaxed);
				std::lock_guard<std::mutex> lk(logMutex);
				if (firstError.empty())
					firstError = itemErr;
				std::fprintf(stderr, "  [fail] %s: %s\n", item.relPath.c_str(), itemErr.c_str());
			}
		}
	};

	if (threadCount <= 1)
	{
		worker();
	}
	else
	{
		std::vector<std::thread> threads;
		threads.reserve(threadCount);
		for (uint32_t t = 0; t < threadCount; ++t)
			threads.emplace_back(worker);
		for (auto& th : threads)
			th.join();
	}

	outStats.converted = converted.load();
	outStats.failed = failed.load();
	outStats.totalOutputBytes = totalBytes.load();
	if (outStats.failed > 0)
	{
		err = firstError.empty() ? "one or more textures failed to convert" : firstError;
		return false;
	}
	return true;
}

} // namespace df3convert
