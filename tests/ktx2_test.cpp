/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "src/asset/ktx2.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace
{

int g_failures = 0;

#define CHECK(cond, msg)                                                           \
	do                                                                             \
	{                                                                              \
		if (!(cond))                                                               \
		{                                                                          \
			std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
			++g_failures;                                                          \
		}                                                                          \
	} while (0)

void TestFormatInfoAndSizes()
{
	using namespace df3::ktx2;
	FormatInfo info{};

	CHECK(GetFormatInfo(kVkFormatBc7SrgbBlock, info), "BC7_SRGB supported");
	CHECK(info.isCompressed && info.isSrgb && info.blockWidth == 4 && info.blockBytes == 16, "BC7_SRGB layout");
	CHECK(ComputeSliceBytes(kVkFormatBc7SrgbBlock, 16, 16) == 256, "BC7 16x16 == 256B");
	CHECK(ComputeSliceBytes(kVkFormatBc7SrgbBlock, 2, 2) == 16, "BC7 2x2 mip == 1 block (16B)");
	CHECK(ComputeSliceBytes(kVkFormatBc4UnormBlock, 8, 8) == 32, "BC4 8x8 == 32B");
	CHECK(ComputeSliceBytes(kVkFormatBc5UnormBlock, 8, 8) == 64, "BC5 8x8 == 64B");
	CHECK(ComputeSliceBytes(kVkFormatBc6hUfloatBlock, 4, 4) == 16, "BC6H 4x4 == 16B");
	CHECK(ComputeSliceBytes(kVkFormatR16G16B16A16Sfloat, 64, 64) == 64u * 64u * 8u, "RGBA16F 64x64 == 32768B");
	CHECK(!GetFormatInfo(kVkFormatUndefined, info), "UNDEFINED rejected");
	CHECK(!GetFormatInfo(999999u, info), "unknown format rejected");
}

void TestCubemapRgba16fMipChain()
{
	using namespace df3::ktx2;
	Image src{};
	src.vkFormat  = kVkFormatR16G16B16A16Sfloat;
	src.width     = 16;
	src.height    = 16;
	src.faceCount = 6;

	// 5 mip levels: 16, 8, 4, 2, 1
	for (uint32_t m = 0; m < 5; ++m)
	{
		MipLevel lvl{};
		lvl.width     = 16u >> m;
		lvl.height    = 16u >> m;
		lvl.faceBytes = static_cast<uint32_t>(ComputeSliceBytes(src.vkFormat, lvl.width, lvl.height));
		lvl.data.resize(static_cast<size_t>(lvl.faceBytes) * 6u);
		for (size_t i = 0; i < lvl.data.size(); ++i)
			lvl.data[i] = static_cast<uint8_t>((m * 37u + i * 13u) & 0xFFu);
		src.levels.push_back(std::move(lvl));
	}

	std::vector<uint8_t> bytes;
	std::string err;
	CHECK(Write(src, bytes, err, false), ("Write cubemap: " + err).c_str());

	Image dst{};
	CHECK(Parse(bytes.data(), bytes.size(), dst, err), ("Parse cubemap: " + err).c_str());
	CHECK(dst.IsCubemap(), "dst is cubemap");
	CHECK(dst.vkFormat == kVkFormatR16G16B16A16Sfloat, "dst format RGBA16F");
	CHECK(dst.width == 16 && dst.height == 16, "dst 16x16");
	CHECK(dst.levels.size() == 5, "dst has 5 mips");
	for (uint32_t m = 0; m < 5; ++m)
	{
		CHECK(dst.levels[m].width == (16u >> m), "mip width matches");
		CHECK(dst.levels[m].data == src.levels[m].data, "mip bytes match verbatim");
		const uint8_t* f5 = dst.levels[m].FaceData(5, 0, 6);
		CHECK(f5 != nullptr && std::memcmp(f5, src.levels[m].FaceData(5, 0, 6), src.levels[m].faceBytes) == 0,
			  "face 5 slice matches");
	}
}

void TestBc7AndZstdSupercompression()
{
	using namespace df3::ktx2;
	Image src{};
	src.vkFormat  = kVkFormatBc7UnormBlock;
	src.width     = 16;
	src.height    = 8;
	src.faceCount = 1;

	for (uint32_t m = 0; m < 3; ++m)
	{
		MipLevel lvl{};
		lvl.width     = (16u >> m) > 0 ? (16u >> m) : 1u;
		lvl.height    = (8u >> m) > 0 ? (8u >> m) : 1u;
		lvl.faceBytes = static_cast<uint32_t>(ComputeSliceBytes(src.vkFormat, lvl.width, lvl.height));
		lvl.data.assign(lvl.faceBytes, static_cast<uint8_t>(0x40 + m));
		src.levels.push_back(std::move(lvl));
	}

	std::vector<uint8_t> rawBytes;
	std::string err;
	CHECK(Write(src, rawBytes, err, false), "Write BC7 uncompressed");
	Image parsedRaw{};
	CHECK(Parse(rawBytes.data(), rawBytes.size(), parsedRaw, err), "Parse BC7 uncompressed");
	CHECK(parsedRaw.levels.size() == 3 && parsedRaw.levels[0].data == src.levels[0].data, "BC7 raw payload ok");

	if (HasZstdSupport())
	{
		std::vector<uint8_t> zstdBytes;
		CHECK(Write(src, zstdBytes, err, true), ("Write BC7 Zstd: " + err).c_str());
		CHECK(zstdBytes.size() < rawBytes.size(), "Zstd actually compressed constant BC7 payload");
		Image parsedZstd{};
		CHECK(Parse(zstdBytes.data(), zstdBytes.size(), parsedZstd, err), ("Parse BC7 Zstd: " + err).c_str());
		CHECK(parsedZstd.supercompressionScheme == kSupercompressionZstd, "supercompression == Zstd");
		CHECK(parsedZstd.levels.size() == 3, "Zstd mip count");
		for (size_t m = 0; m < 3; ++m)
			CHECK(parsedZstd.levels[m].data == src.levels[m].data, "Zstd decompressed bytes match");
	}
}

void TestRejectMalformedInputs()
{
	using namespace df3::ktx2;
	Image dst{};
	std::string err;

	// Truncated buffer
	const uint8_t tiny[16] = {};
	CHECK(!Parse(tiny, sizeof(tiny), dst, err), "reject truncated header");

	// Valid image, then corrupt magic / format / level bounds
	Image src{};
	src.vkFormat  = kVkFormatR8G8B8A8Srgb;
	src.width     = 4;
	src.height    = 4;
	src.faceCount = 1;
	MipLevel lvl{};
	lvl.width     = 4;
	lvl.height    = 4;
	lvl.faceBytes = 4 * 4 * 4;
	lvl.data.assign(lvl.faceBytes, 0xAB);
	src.levels.push_back(lvl);

	std::vector<uint8_t> bytes;
	CHECK(Write(src, bytes, err, false), "Write valid 4x4 RGBA8");

	{
		auto bad = bytes;
		bad[0] ^= 0xFF;
		CHECK(!Parse(bad.data(), bad.size(), dst, err), "reject bad magic");
	}
	{
		auto bad = bytes;
		// vkFormat at offset 12 -> set to 0 (UNDEFINED)
		std::memset(bad.data() + 12, 0, 4);
		CHECK(!Parse(bad.data(), bad.size(), dst, err), "reject VK_FORMAT_UNDEFINED");
	}
	{
		auto bad = bytes;
		// faceCount at offset 36 -> set to 3 (invalid)
		const uint32_t badFaces = 3;
		std::memcpy(bad.data() + 36, &badFaces, 4);
		CHECK(!Parse(bad.data(), bad.size(), dst, err), "reject faceCount == 3");
	}
	{
		auto bad = bytes;
		// supercompressionScheme at offset 44 -> set to 1 (BasisLZ unsupported)
		const uint32_t basis = 1;
		std::memcpy(bad.data() + 44, &basis, 4);
		CHECK(!Parse(bad.data(), bad.size(), dst, err), "reject BasisLZ supercompression");
	}
	{
		auto bad = bytes;
		bad.resize(bytes.size() - 8);
		CHECK(!Parse(bad.data(), bad.size(), dst, err), "reject truncated level payload");
	}
}

} // namespace

int main()
{
	TestFormatInfoAndSizes();
	TestCubemapRgba16fMipChain();
	TestBc7AndZstdSupercompression();
	TestRejectMalformedInputs();

	if (g_failures != 0)
	{
		std::fprintf(stderr, "ktx2_test: %d failure(s)\n", g_failures);
		return 1;
	}
	std::printf("ktx2_test: ALL PASS (zstd=%s)\n", df3::ktx2::HasZstdSupport() ? "yes" : "no");
	return 0;
}
