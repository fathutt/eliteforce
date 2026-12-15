/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "ktx2.h"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <limits>

#if defined(DF3_HAVE_ZSTD) && DF3_HAVE_ZSTD
#include <zstd.h>
#endif

namespace df3::ktx2
{
namespace
{

constexpr uint8_t kKtx2Identifier[12] = {
	0xAB, 0x4B, 0x54, 0x58, 0x20, 0x32, 0x30, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A
};

constexpr size_t kHeaderBytes     = 80;
constexpr size_t kLevelEntryBytes = 24;

inline uint32_t ReadU32(const uint8_t* p)
{
	uint32_t v = 0;
	std::memcpy(&v, p, sizeof(v));
	return v;
}

inline uint64_t ReadU64(const uint8_t* p)
{
	uint64_t v = 0;
	std::memcpy(&v, p, sizeof(v));
	return v;
}

inline void AppendU32(std::vector<uint8_t>& out, uint32_t v)
{
	const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
	out.insert(out.end(), p, p + sizeof(v));
}

inline void AppendU64(std::vector<uint8_t>& out, uint64_t v)
{
	const uint8_t* p = reinterpret_cast<const uint8_t*>(&v);
	out.insert(out.end(), p, p + sizeof(v));
}

uint32_t MaxMipCount(uint32_t w, uint32_t h)
{
	uint32_t m = std::max(w, h);
	uint32_t c = 1;
	while (m > 1)
	{
		m >>= 1;
		++c;
	}
	return c;
}

uint32_t MipDim(uint32_t base, uint32_t mip)
{
	const uint32_t d = base >> mip;
	return d > 0 ? d : 1u;
}

} // namespace

bool GetFormatInfo(uint32_t vkFormat, FormatInfo& out)
{
	out = FormatInfo{};
	out.vkFormat = vkFormat;
	switch (vkFormat)
	{
	case kVkFormatR8G8B8A8Unorm:
		out.blockWidth = 1; out.blockHeight = 1; out.blockBytes = 4; out.typeSize = 1;
		return true;
	case kVkFormatR8G8B8A8Srgb:
		out.blockWidth = 1; out.blockHeight = 1; out.blockBytes = 4; out.typeSize = 1; out.isSrgb = true;
		return true;
	case kVkFormatR16G16B16A16Sfloat:
		out.blockWidth = 1; out.blockHeight = 1; out.blockBytes = 8; out.typeSize = 2; out.isFloat = true;
		return true;
	case kVkFormatBc4UnormBlock:
	case kVkFormatBc4SnormBlock:
		out.blockWidth = 4; out.blockHeight = 4; out.blockBytes = 8; out.typeSize = 1; out.isCompressed = true;
		return true;
	case kVkFormatBc5UnormBlock:
	case kVkFormatBc5SnormBlock:
		out.blockWidth = 4; out.blockHeight = 4; out.blockBytes = 16; out.typeSize = 1; out.isCompressed = true;
		return true;
	case kVkFormatBc6hUfloatBlock:
	case kVkFormatBc6hSfloatBlock:
		out.blockWidth = 4; out.blockHeight = 4; out.blockBytes = 16; out.typeSize = 1; out.isCompressed = true; out.isFloat = true;
		return true;
	case kVkFormatBc7UnormBlock:
		out.blockWidth = 4; out.blockHeight = 4; out.blockBytes = 16; out.typeSize = 1; out.isCompressed = true;
		return true;
	case kVkFormatBc7SrgbBlock:
		out.blockWidth = 4; out.blockHeight = 4; out.blockBytes = 16; out.typeSize = 1; out.isCompressed = true; out.isSrgb = true;
		return true;
	default:
		out = FormatInfo{};
		return false;
	}
}

size_t ComputeSliceBytes(uint32_t vkFormat, uint32_t width, uint32_t height)
{
	FormatInfo info{};
	if (!GetFormatInfo(vkFormat, info) || width == 0 || height == 0)
		return 0;

	const uint64_t bx = (static_cast<uint64_t>(width) + info.blockWidth - 1u) / info.blockWidth;
	const uint64_t by = (static_cast<uint64_t>(height) + info.blockHeight - 1u) / info.blockHeight;
	if (bx > (std::numeric_limits<uint64_t>::max() / std::max<uint64_t>(by, 1u)))
		return 0;
	const uint64_t blocks = bx * by;
	if (blocks > (std::numeric_limits<uint64_t>::max() / info.blockBytes))
		return 0;
	const uint64_t total = blocks * info.blockBytes;
	if (total > std::numeric_limits<size_t>::max())
		return 0;
	return static_cast<size_t>(total);
}

bool HasZstdSupport()
{
#if defined(DF3_HAVE_ZSTD) && DF3_HAVE_ZSTD
	return true;
#else
	return false;
#endif
}

bool Parse(const uint8_t* bytes, size_t size, Image& out, std::string& err)
{
	out = Image{};
	err.clear();

	if (!bytes || size < kHeaderBytes)
	{
		err = "ktx2: buffer smaller than 80-byte header";
		return false;
	}
	if (std::memcmp(bytes, kKtx2Identifier, sizeof(kKtx2Identifier)) != 0)
	{
		err = "ktx2: invalid KTX2 identifier";
		return false;
	}

	const uint32_t vkFormat    = ReadU32(bytes + 12);
	const uint32_t typeSize    = ReadU32(bytes + 16);
	const uint32_t pixelWidth  = ReadU32(bytes + 20);
	const uint32_t pixelHeight = ReadU32(bytes + 24);
	const uint32_t pixelDepth  = ReadU32(bytes + 28);
	const uint32_t layerCount  = ReadU32(bytes + 32);
	const uint32_t faceCount   = ReadU32(bytes + 36);
	const uint32_t levelCount  = ReadU32(bytes + 40);
	const uint32_t supercomp   = ReadU32(bytes + 44);
	const uint32_t dfdOffset   = ReadU32(bytes + 48);
	const uint32_t dfdLength   = ReadU32(bytes + 52);
	const uint32_t kvdOffset   = ReadU32(bytes + 56);
	const uint32_t kvdLength   = ReadU32(bytes + 60);
	const uint64_t sgdOffset   = ReadU64(bytes + 64);
	const uint64_t sgdLength   = ReadU64(bytes + 72);

	FormatInfo fmt{};
	if (!GetFormatInfo(vkFormat, fmt))
	{
		err = "ktx2: unsupported VkFormat " + std::to_string(vkFormat);
		return false;
	}
	if (typeSize != fmt.typeSize)
	{
		err = "ktx2: unexpected typeSize " + std::to_string(typeSize);
		return false;
	}
	if (pixelWidth == 0 || pixelHeight == 0 || pixelWidth > kMaxDimension || pixelHeight > kMaxDimension)
	{
		err = "ktx2: invalid dimensions";
		return false;
	}
	if (pixelDepth != 0)
	{
		err = "ktx2: 3D textures (pixelDepth != 0) are not supported";
		return false;
	}
	if (layerCount > kMaxLayers)
	{
		err = "ktx2: layerCount exceeds limit";
		return false;
	}
	if (faceCount != 1 && faceCount != 6)
	{
		err = "ktx2: invalid faceCount " + std::to_string(faceCount) + " (expected 1 or 6)";
		return false;
	}
	if (faceCount == 6 && pixelWidth != pixelHeight)
	{
		err = "ktx2: cubemap faces must be square";
		return false;
	}

	const uint32_t effectiveLevels = (levelCount == 0) ? 1u : levelCount;
	const uint32_t maxPossibleMips = MaxMipCount(pixelWidth, pixelHeight);
	if (effectiveLevels > kMaxMipLevels || effectiveLevels > maxPossibleMips)
	{
		err = "ktx2: levelCount out of range";
		return false;
	}

	if (supercomp != kSupercompressionNone && supercomp != kSupercompressionZstd)
	{
		err = "ktx2: unsupported supercompressionScheme " + std::to_string(supercomp);
		return false;
	}
	if (supercomp == kSupercompressionZstd && !HasZstdSupport())
	{
		err = "ktx2: file uses Zstd supercompression, but this build was compiled without libzstd";
		return false;
	}

	// Validate auxiliary section bounds if present.
	if (dfdLength != 0 && (static_cast<uint64_t>(dfdOffset) + dfdLength > size))
	{
		err = "ktx2: DFD extends past end of file";
		return false;
	}
	if (kvdLength != 0 && (static_cast<uint64_t>(kvdOffset) + kvdLength > size))
	{
		err = "ktx2: KVD extends past end of file";
		return false;
	}
	if (sgdLength != 0 && (sgdOffset > size || sgdLength > size - sgdOffset))
	{
		err = "ktx2: SGD extends past end of file";
		return false;
	}

	const size_t levelIndexEnd = kHeaderBytes + static_cast<size_t>(effectiveLevels) * kLevelEntryBytes;
	if (levelIndexEnd > size)
	{
		err = "ktx2: level index truncated";
		return false;
	}

	const uint32_t effectiveLayers = (layerCount == 0) ? 1u : layerCount;

	out.vkFormat               = vkFormat;
	out.width                  = pixelWidth;
	out.height                 = pixelHeight;
	out.depth                  = 0;
	out.layerCount             = layerCount;
	out.faceCount              = faceCount;
	out.supercompressionScheme = supercomp;
	out.levels.reserve(effectiveLevels);

	for (uint32_t m = 0; m < effectiveLevels; ++m)
	{
		const uint8_t* entry = bytes + kHeaderBytes + static_cast<size_t>(m) * kLevelEntryBytes;
		const uint64_t byteOffset             = ReadU64(entry + 0);
		const uint64_t byteLength             = ReadU64(entry + 8);
		const uint64_t uncompressedByteLength = ReadU64(entry + 16);

		if (byteOffset > size || byteLength > size - byteOffset)
		{
			err = "ktx2: mip level " + std::to_string(m) + " data out of bounds";
			return false;
		}

		const uint32_t mw = MipDim(pixelWidth, m);
		const uint32_t mh = MipDim(pixelHeight, m);
		const size_t faceBytes = ComputeSliceBytes(vkFormat, mw, mh);
		if (faceBytes == 0 || faceBytes > std::numeric_limits<uint32_t>::max())
		{
			err = "ktx2: mip level slice size overflow";
			return false;
		}
		const uint64_t sliceCount = static_cast<uint64_t>(faceCount) * effectiveLayers;
		const uint64_t expectedBytes = static_cast<uint64_t>(faceBytes) * sliceCount;

		if (uncompressedByteLength != expectedBytes)
		{
			err = "ktx2: mip level " + std::to_string(m) + " uncompressedByteLength mismatch";
			return false;
		}

		MipLevel lvl{};
		lvl.width     = mw;
		lvl.height    = mh;
		lvl.faceBytes = static_cast<uint32_t>(faceBytes);
		lvl.data.resize(static_cast<size_t>(expectedBytes));

		if (supercomp == kSupercompressionNone)
		{
			if (byteLength != expectedBytes)
			{
				err = "ktx2: uncompressed mip level " + std::to_string(m) + " byteLength mismatch";
				return false;
			}
			std::memcpy(lvl.data.data(), bytes + byteOffset, static_cast<size_t>(byteLength));
		}
		else
		{
#if defined(DF3_HAVE_ZSTD) && DF3_HAVE_ZSTD
			const size_t res = ZSTD_decompress(lvl.data.data(), lvl.data.size(),
			                                   bytes + byteOffset, static_cast<size_t>(byteLength));
			if (ZSTD_isError(res) || res != lvl.data.size())
			{
				err = std::string("ktx2: Zstd decompression failed on mip ") + std::to_string(m) +
				      ": " + (ZSTD_isError(res) ? ZSTD_getErrorName(res) : "size mismatch");
				return false;
			}
#else
			err = "ktx2: Zstd unavailable";
			return false;
#endif
		}

		out.levels.push_back(std::move(lvl));
	}

	return true;
}

bool Write(const Image& img, std::vector<uint8_t>& outBytes, std::string& err, bool useZstd)
{
	outBytes.clear();
	err.clear();

	FormatInfo fmt{};
	if (!GetFormatInfo(img.vkFormat, fmt))
	{
		err = "ktx2: unsupported VkFormat for write";
		return false;
	}
	if (img.width == 0 || img.height == 0 || img.width > kMaxDimension || img.height > kMaxDimension)
	{
		err = "ktx2: invalid dimensions for write";
		return false;
	}
	if (img.faceCount != 1 && img.faceCount != 6)
	{
		err = "ktx2: invalid faceCount for write";
		return false;
	}
	if (img.faceCount == 6 && img.width != img.height)
	{
		err = "ktx2: cubemap must be square";
		return false;
	}
	if (img.levels.empty() || img.levels.size() > kMaxMipLevels ||
	    img.levels.size() > MaxMipCount(img.width, img.height))
	{
		err = "ktx2: invalid mip level count for write";
		return false;
	}
	if (useZstd && !HasZstdSupport())
	{
		err = "ktx2: Zstd requested for write, but libzstd is not compiled in";
		return false;
	}

	const uint32_t levelCount = static_cast<uint32_t>(img.levels.size());
	const uint32_t effectiveLayers = img.EffectiveLayers();

	// Prepare payloads for each mip level (compressed or raw).
	std::vector<std::vector<uint8_t>> payloads(levelCount);
	for (uint32_t m = 0; m < levelCount; ++m)
	{
		const MipLevel& lvl = img.levels[m];
		const uint32_t mw = MipDim(img.width, m);
		const uint32_t mh = MipDim(img.height, m);
		const size_t faceBytes = ComputeSliceBytes(img.vkFormat, mw, mh);
		const size_t expected = faceBytes * img.faceCount * effectiveLayers;
		if (lvl.data.size() != expected)
		{
			err = "ktx2: mip level " + std::to_string(m) + " payload size mismatch on write";
			return false;
		}
		if (!useZstd)
		{
			payloads[m] = lvl.data;
		}
		else
		{
#if defined(DF3_HAVE_ZSTD) && DF3_HAVE_ZSTD
			const size_t bound = ZSTD_compressBound(lvl.data.size());
			payloads[m].resize(bound);
			const size_t csize = ZSTD_compress(payloads[m].data(), bound,
			                                   lvl.data.data(), lvl.data.size(), 3);
			if (ZSTD_isError(csize))
			{
				err = std::string("ktx2: Zstd compress failed: ") + ZSTD_getErrorName(csize);
				return false;
			}
			payloads[m].resize(csize);
#endif
		}
	}

	// KTX2 spec requires mip data ordered smallest-to-largest in file, aligned to lcm(blockBytes, 4).
	const uint64_t align = useZstd ? 1u : std::max<uint64_t>(fmt.blockBytes, 4u);
	auto alignUp = [](uint64_t v, uint64_t a) -> uint64_t {
		return a <= 1 ? v : ((v + a - 1u) / a) * a;
	};

	const uint64_t indexEnd = kHeaderBytes + static_cast<uint64_t>(levelCount) * kLevelEntryBytes;
	std::vector<uint64_t> offsets(levelCount, 0);
	uint64_t cursor = alignUp(indexEnd, 4u);
	for (int m = static_cast<int>(levelCount) - 1; m >= 0; --m)
	{
		cursor = alignUp(cursor, align);
		offsets[static_cast<size_t>(m)] = cursor;
		cursor += payloads[static_cast<size_t>(m)].size();
	}

	outBytes.reserve(static_cast<size_t>(cursor));
	// 80-byte header
	outBytes.insert(outBytes.end(), kKtx2Identifier, kKtx2Identifier + sizeof(kKtx2Identifier));
	AppendU32(outBytes, img.vkFormat);
	AppendU32(outBytes, fmt.typeSize);
	AppendU32(outBytes, img.width);
	AppendU32(outBytes, img.height);
	AppendU32(outBytes, 0); // pixelDepth
	AppendU32(outBytes, img.layerCount);
	AppendU32(outBytes, img.faceCount);
	AppendU32(outBytes, levelCount);
	AppendU32(outBytes, useZstd ? kSupercompressionZstd : kSupercompressionNone);
	AppendU32(outBytes, 0); // dfdByteOffset
	AppendU32(outBytes, 0); // dfdByteLength
	AppendU32(outBytes, 0); // kvdByteOffset
	AppendU32(outBytes, 0); // kvdByteLength
	AppendU64(outBytes, 0); // sgdByteOffset
	AppendU64(outBytes, 0); // sgdByteLength

	// Level index (level 0 .. levelCount-1)
	for (uint32_t m = 0; m < levelCount; ++m)
	{
		AppendU64(outBytes, offsets[m]);
		AppendU64(outBytes, payloads[m].size());
		AppendU64(outBytes, img.levels[m].data.size());
	}

	// Level payloads (smallest mip first)
	for (int m = static_cast<int>(levelCount) - 1; m >= 0; --m)
	{
		const size_t idx = static_cast<size_t>(m);
		if (outBytes.size() < offsets[idx])
			outBytes.resize(static_cast<size_t>(offsets[idx]), 0);
		outBytes.insert(outBytes.end(), payloads[idx].begin(), payloads[idx].end());
	}

	return true;
}

bool LoadFile(const std::string& path, Image& out, std::string& err)
{
	std::ifstream f(path, std::ios::binary | std::ios::ate);
	if (!f)
	{
		err = "ktx2: cannot open file '" + path + "'";
		return false;
	}
	const std::streamoff sz = f.tellg();
	if (sz < 0)
	{
		err = "ktx2: cannot read file size '" + path + "'";
		return false;
	}
	f.seekg(0, std::ios::beg);
	std::vector<uint8_t> buf(static_cast<size_t>(sz));
	if (sz > 0 && !f.read(reinterpret_cast<char*>(buf.data()), sz))
	{
		err = "ktx2: read failed '" + path + "'";
		return false;
	}
	return Parse(buf.data(), buf.size(), out, err);
}

bool SaveFile(const std::string& path, const Image& img, std::string& err, bool useZstd)
{
	std::vector<uint8_t> buf;
	if (!Write(img, buf, err, useZstd))
		return false;
	std::ofstream f(path, std::ios::binary | std::ios::trunc);
	if (!f)
	{
		err = "ktx2: cannot open for write '" + path + "'";
		return false;
	}
	if (!buf.empty())
		f.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
	if (!f.good())
	{
		err = "ktx2: write failed '" + path + "'";
		return false;
	}
	return true;
}

} // namespace df3::ktx2
