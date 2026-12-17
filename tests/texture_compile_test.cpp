/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// Unit tests for AST-36: df3convert textures (PNG -> KTX2 BC7/BC5/BC4/RGBA8).

#include "bc7decomp.h"
#include "rgbcx.h"
#include "src/asset/ktx2.h"
#include "tools/convert/texture_compile.h"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{

int g_failed = 0;

void Check(bool cond, const char* msg)
{
	if (!cond)
	{
		std::fprintf(stderr, "FAIL: %s\n", msg);
		++g_failed;
	}
}

uint32_t Crc32(const uint8_t* data, size_t len)
{
	uint32_t crc = 0xFFFFFFFFu;
	for (size_t i = 0; i < len; ++i)
	{
		crc ^= data[i];
		for (int b = 0; b < 8; ++b)
			crc = (crc >> 1) ^ ((crc & 1u) ? 0xEDB88320u : 0u);
	}
	return ~crc;
}

uint32_t Adler32(const uint8_t* data, size_t len)
{
	uint32_t s1 = 1, s2 = 0;
	for (size_t i = 0; i < len; ++i)
	{
		s1 = (s1 + data[i]) % 65521u;
		s2 = (s2 + s1) % 65521u;
	}
	return (s2 << 16) | s1;
}

void AppendBe32(std::vector<uint8_t>& out, uint32_t v)
{
	out.push_back(static_cast<uint8_t>((v >> 24) & 0xFF));
	out.push_back(static_cast<uint8_t>((v >> 16) & 0xFF));
	out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
	out.push_back(static_cast<uint8_t>(v & 0xFF));
}

void AppendPngChunk(std::vector<uint8_t>& out, const char type[4], const std::vector<uint8_t>& payload)
{
	AppendBe32(out, static_cast<uint32_t>(payload.size()));
	const size_t typePos = out.size();
	out.insert(out.end(), type, type + 4);
	out.insert(out.end(), payload.begin(), payload.end());
	const uint32_t crc = Crc32(out.data() + typePos, 4 + payload.size());
	AppendBe32(out, crc);
}

// Minimal valid RGBA8 PNG writer using stored (uncompressed) zlib blocks.
bool WriteTestPng(const fs::path& path, uint32_t width, uint32_t height, const std::vector<uint8_t>& rgba)
{
	std::error_code ec;
	if (path.has_parent_path())
		fs::create_directories(path.parent_path(), ec);

	std::vector<uint8_t> raw;
	raw.reserve(static_cast<size_t>(height) * (1 + static_cast<size_t>(width) * 4));
	for (uint32_t y = 0; y < height; ++y)
	{
		raw.push_back(0); // filter type 0 (None)
		const uint8_t* row = rgba.data() + static_cast<size_t>(y) * width * 4;
		raw.insert(raw.end(), row, row + static_cast<size_t>(width) * 4);
	}

	std::vector<uint8_t> zbuf;
	zbuf.push_back(0x78); // CMF: deflate, 32K window
	zbuf.push_back(0x01); // FLG: no dict, check bits
	size_t off = 0;
	while (off < raw.size())
	{
		const size_t chunk = std::min<size_t>(65535u, raw.size() - off);
		const bool finalBlock = (off + chunk == raw.size());
		zbuf.push_back(finalBlock ? 0x01 : 0x00);
		const uint16_t len = static_cast<uint16_t>(chunk);
		const uint16_t nlen = static_cast<uint16_t>(~len);
		zbuf.push_back(static_cast<uint8_t>(len & 0xFF));
		zbuf.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
		zbuf.push_back(static_cast<uint8_t>(nlen & 0xFF));
		zbuf.push_back(static_cast<uint8_t>((nlen >> 8) & 0xFF));
		zbuf.insert(zbuf.end(), raw.begin() + static_cast<std::ptrdiff_t>(off),
					raw.begin() + static_cast<std::ptrdiff_t>(off + chunk));
		off += chunk;
	}
	AppendBe32(zbuf, Adler32(raw.data(), raw.size()));

	static constexpr uint8_t kPngSig[8] = { 137, 80, 78, 71, 13, 10, 26, 10 };
	std::vector<uint8_t> png(kPngSig, kPngSig + 8);

	std::vector<uint8_t> ihdr;
	AppendBe32(ihdr, width);
	AppendBe32(ihdr, height);
	ihdr.push_back(8); // bit depth
	ihdr.push_back(6); // RGBA
	ihdr.push_back(0); // compression
	ihdr.push_back(0); // filter
	ihdr.push_back(0); // interlace
	AppendPngChunk(png, "IHDR", ihdr);
	AppendPngChunk(png, "IDAT", zbuf);
	AppendPngChunk(png, "IEND", {});

	std::ofstream f(path, std::ios::binary | std::ios::trunc);
	if (!f)
		return false;
	f.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
	return f.good();
}

void TestRoleClassification()
{
	using df3convert::ClassifyTextureRole;
	using df3convert::TextureRole;

	Check(ClassifyTextureRole("texture/yavin/wall.png") == TextureRole::Albedo, "wall.png -> Albedo");
	Check(ClassifyTextureRole("texture/yavin/wall_n.png") == TextureRole::Normal, "wall_n.png -> Normal");
	Check(ClassifyTextureRole("model/imp_mine/lambda_hull_normal.png") == TextureRole::Normal, "_normal.png -> Normal");
	Check(ClassifyTextureRole("texture/yavin/wall_nh.png") == TextureRole::NormalHeight, "_nh.png -> NormalHeight");
	Check(ClassifyTextureRole("model/imp_mine/lambda_hull_orm.png") == TextureRole::Orm, "_orm.png -> Orm");
	Check(ClassifyTextureRole("texture/metal/panel_rmo.png") == TextureRole::Orm, "_rmo.png -> Orm");
	Check(ClassifyTextureRole("model/ships/tie_spec.png") == TextureRole::Orm, "_spec.png -> Orm");
	Check(ClassifyTextureRole("texture/rock/moss_ao.png") == TextureRole::Mask, "_ao.png -> Mask");
	Check(ClassifyTextureRole("texture/rock/moss_roughness.png") == TextureRole::Mask, "_roughness.png -> Mask");
	Check(ClassifyTextureRole("gfx/2d/crosshaira.png") == TextureRole::Ui, "gfx/2d -> Ui");
	Check(ClassifyTextureRole("shared/gfx/menus/title.png") == TextureRole::Ui, "gfx/menus -> Ui");
	Check(ClassifyTextureRole("ui/icons/saber.png") == TextureRole::Ui, "ui/icons -> Ui");
	Check(ClassifyTextureRole("fonts/df3_sans.png") == TextureRole::Ui, "fonts -> Ui");
}

void TestBc7SrgbRoundTrip()
{
	const uint32_t w = 32, h = 32;
	std::vector<uint8_t> rgba(w * h * 4);
	for (uint32_t y = 0; y < h; ++y)
	{
		for (uint32_t x = 0; x < w; ++x)
		{
			const size_t i = (static_cast<size_t>(y) * w + x) * 4;
			rgba[i + 0] = static_cast<uint8_t>(x * 8);
			rgba[i + 1] = static_cast<uint8_t>(y * 8);
			rgba[i + 2] = static_cast<uint8_t>(255 - x * 4);
			rgba[i + 3] = static_cast<uint8_t>(128 + (y * 4));
		}
	}

	df3convert::TextureCompileOptions opt;
	df3::ktx2::Image img;
	df3convert::TextureCompileStats st{};
	std::string err;
	Check(df3convert::CompileRgbaToKtx2(rgba.data(), w, h, df3convert::TextureRole::Albedo, opt, img, &st, err),
		  "BC7 sRGB compile succeeded");
	Check(img.vkFormat == df3::ktx2::kVkFormatBc7SrgbBlock, "BC7 sRGB VkFormat");
	Check(img.levels.size() == 6, "32x32 full mip chain = 6 levels");

	std::vector<uint8_t> bytes;
	Check(df3::ktx2::Write(img, bytes, err, false), "BC7 KTX2 serialize");
	df3::ktx2::Image parsed;
	Check(df3::ktx2::Parse(bytes.data(), bytes.size(), parsed, err), "BC7 KTX2 parse");
	Check(parsed.vkFormat == df3::ktx2::kVkFormatBc7SrgbBlock && parsed.levels.size() == 6,
		  "BC7 KTX2 round-trip metadata");

	// Decode mip 0 with bc7decomp and check reconstruction error.
	double sumSqErr = 0.0;
	int maxDiff = 0;
	const uint32_t blocksX = w / 4, blocksY = h / 4;
	const uint8_t* mip0 = parsed.levels[0].data.data();
	for (uint32_t by = 0; by < blocksY; ++by)
	{
		for (uint32_t bx = 0; bx < blocksX; ++bx)
		{
			bc7decomp::color_rgba decoded[16];
			const uint8_t* blk = mip0 + (static_cast<size_t>(by) * blocksX + bx) * 16;
			Check(bc7decomp::unpack_bc7(blk, decoded), "bc7decomp unpack_bc7 valid");
			for (uint32_t py = 0; py < 4; ++py)
			{
				for (uint32_t px = 0; px < 4; ++px)
				{
					const size_t si = (static_cast<size_t>(by * 4 + py) * w + (bx * 4 + px)) * 4;
					const bc7decomp::color_rgba& d = decoded[py * 4 + px];
					for (int c = 0; c < 4; ++c)
					{
						const int diff = std::abs(static_cast<int>(d.m_comps[c]) - static_cast<int>(rgba[si + c]));
						if (diff > maxDiff)
							maxDiff = diff;
						sumSqErr += static_cast<double>(diff * diff);
					}
				}
			}
		}
	}
	const double mse = sumSqErr / static_cast<double>(w * h * 4);
	const double psnr = (mse > 0.0) ? (10.0 * std::log10((255.0 * 255.0) / mse)) : 99.0;
	Check(psnr > 35.0, "BC7 sRGB PSNR > 35 dB");
	Check(maxDiff <= 16, "BC7 sRGB max channel error <= 16");
}

void TestBc5NormalRoundTrip()
{
	const uint32_t w = 16, h = 16;
	std::vector<uint8_t> rgba(w * h * 4);
	for (uint32_t y = 0; y < h; ++y)
	{
		for (uint32_t x = 0; x < w; ++x)
		{
			const float nx = (static_cast<float>(x) / 15.0f - 0.5f) * 0.8f;
			const float ny = (static_cast<float>(y) / 15.0f - 0.5f) * 0.8f;
			const float nz = std::sqrt(std::max(0.0f, 1.0f - nx * nx - ny * ny));
			const size_t i = (static_cast<size_t>(y) * w + x) * 4;
			rgba[i + 0] = static_cast<uint8_t>((nx * 0.5f + 0.5f) * 255.0f + 0.5f);
			rgba[i + 1] = static_cast<uint8_t>((ny * 0.5f + 0.5f) * 255.0f + 0.5f);
			rgba[i + 2] = static_cast<uint8_t>((nz * 0.5f + 0.5f) * 255.0f + 0.5f);
			rgba[i + 3] = 255;
		}
	}

	df3convert::TextureCompileOptions opt;
	df3::ktx2::Image img;
	std::string err;
	Check(df3convert::CompileRgbaToKtx2(rgba.data(), w, h, df3convert::TextureRole::Normal, opt, img, nullptr, err),
		  "BC5 normal compile succeeded");
	Check(img.vkFormat == df3::ktx2::kVkFormatBc5UnormBlock, "BC5 normal VkFormat");
	Check(img.levels.size() == 5, "16x16 full mip chain = 5 levels");

	int maxErr = 0;
	const uint32_t blocksX = w / 4, blocksY = h / 4;
	for (uint32_t by = 0; by < blocksY; ++by)
	{
		for (uint32_t bx = 0; bx < blocksX; ++bx)
		{
			uint8_t decoded[16 * 4];
			const uint8_t* blk = img.levels[0].data.data() + (static_cast<size_t>(by) * blocksX + bx) * 16;
			rgbcx::unpack_bc5(blk, decoded, 0, 1, 4);
			for (uint32_t py = 0; py < 4; ++py)
			{
				for (uint32_t px = 0; px < 4; ++px)
				{
					const size_t si = (static_cast<size_t>(by * 4 + py) * w + (bx * 4 + px)) * 4;
					const size_t di = (static_cast<size_t>(py) * 4 + px) * 4;
					maxErr = std::max(maxErr, std::abs(static_cast<int>(decoded[di + 0]) - static_cast<int>(rgba[si + 0])));
					maxErr = std::max(maxErr, std::abs(static_cast<int>(decoded[di + 1]) - static_cast<int>(rgba[si + 1])));
				}
			}
		}
	}
	Check(maxErr <= 4, "BC5 normal XY max error <= 4");
}

void TestBc4MaskAndUiAndNonPot()
{
	// 1. Grayscale AO mask -> BC4 UNORM.
	{
		const uint32_t w = 16, h = 16;
		std::vector<uint8_t> rgba(w * h * 4);
		for (uint32_t i = 0; i < w * h; ++i)
		{
			const uint8_t v = static_cast<uint8_t>((i * 255u) / (w * h - 1u));
			rgba[i * 4 + 0] = v;
			rgba[i * 4 + 1] = v;
			rgba[i * 4 + 2] = v;
			rgba[i * 4 + 3] = 255;
		}
		df3convert::TextureCompileOptions opt;
		df3::ktx2::Image img;
		std::string err;
		Check(df3convert::CompileRgbaToKtx2(rgba.data(), w, h, df3convert::TextureRole::Mask, opt, img, nullptr, err),
			  "BC4 mask compile succeeded");
		Check(img.vkFormat == df3::ktx2::kVkFormatBc4UnormBlock, "grayscale Mask -> BC4 UNORM");
		uint8_t decoded[16 * 4];
		rgbcx::unpack_bc4(img.levels[0].data.data(), decoded, 4);
		int maxErr = 0;
		for (uint32_t py = 0; py < 4; ++py)
		{
			for (uint32_t px = 0; px < 4; ++px)
			{
				const uint8_t orig = rgba[(static_cast<size_t>(py) * w + px) * 4];
				const uint8_t dec = decoded[(static_cast<size_t>(py) * 4 + px) * 4];
				maxErr = std::max(maxErr, std::abs(static_cast<int>(dec) - static_cast<int>(orig)));
			}
		}
		Check(maxErr <= 4, "BC4 mask max error <= 4");
	}

	// 2. UI texture (non-POT 19x13) -> uncompressed RGBA8 sRGB, 1 mip, lossless.
	{
		const uint32_t w = 19, h = 13;
		std::vector<uint8_t> rgba(w * h * 4);
		for (size_t i = 0; i < rgba.size(); ++i)
			rgba[i] = static_cast<uint8_t>((i * 37u + 11u) & 0xFFu);

		df3convert::TextureCompileOptions opt;
		df3::ktx2::Image img;
		std::string err;
		Check(df3convert::CompileRgbaToKtx2(rgba.data(), w, h, df3convert::TextureRole::Ui, opt, img, nullptr, err),
			  "UI RGBA8 compile succeeded");
		Check(img.vkFormat == df3::ktx2::kVkFormatR8G8B8A8Srgb, "UI -> RGBA8 sRGB");
		Check(img.levels.size() == 1, "UI -> single mip level");
		Check(img.levels[0].data == rgba, "UI RGBA8 lossless pixel match");
	}

	// 3. Non-multiple-of-4 BC7 (13x9) -> valid KTX2 with 4 mip levels (13x9, 6x4, 3x2, 1x1).
	{
		const uint32_t w = 13, h = 9;
		std::vector<uint8_t> rgba(w * h * 4, 200);
		df3convert::TextureCompileOptions opt;
		df3::ktx2::Image img;
		std::string err;
		Check(df3convert::CompileRgbaToKtx2(rgba.data(), w, h, df3convert::TextureRole::Albedo, opt, img, nullptr, err),
			  "Non-POT 13x9 BC7 compile succeeded");
		Check(img.levels.size() == 4, "13x9 mip chain = 4 levels");
		std::vector<uint8_t> bytes;
		df3::ktx2::Image parsed;
		Check(df3::ktx2::Write(img, bytes, err, false) && df3::ktx2::Parse(bytes.data(), bytes.size(), parsed, err),
			  "Non-POT 13x9 BC7 KTX2 write+parse");
	}
}

void TestDirectoryIncrementalBatch(const fs::path& tmpRoot)
{
	std::error_code ec;
	fs::remove_all(tmpRoot, ec);
	fs::create_directories(tmpRoot, ec);

	const std::vector<uint8_t> solidColor(8 * 8 * 4, 180);
	std::vector<uint8_t> gray(8 * 8 * 4);
	for (size_t i = 0; i < 64; ++i)
	{
		gray[i * 4 + 0] = 100;
		gray[i * 4 + 1] = 100;
		gray[i * 4 + 2] = 100;
		gray[i * 4 + 3] = 255;
	}

	const fs::path pAlbedo = tmpRoot / "texture/yavin/brick.png";
	const fs::path pNormal = tmpRoot / "texture/yavin/brick_n.png";
	const fs::path pOrm    = tmpRoot / "texture/yavin/brick_orm.png";
	const fs::path pMask   = tmpRoot / "texture/yavin/brick_ao.png";
	const fs::path pUi     = tmpRoot / "gfx/2d/crosshair.png";

	Check(WriteTestPng(pAlbedo, 8, 8, solidColor), "write brick.png");
	Check(WriteTestPng(pNormal, 8, 8, solidColor), "write brick_n.png");
	Check(WriteTestPng(pOrm, 8, 8, solidColor), "write brick_orm.png");
	Check(WriteTestPng(pMask, 8, 8, gray), "write brick_ao.png");
	Check(WriteTestPng(pUi, 8, 8, solidColor), "write crosshair.png");

	df3convert::TextureCompileOptions opt;
	opt.quiet = true;
	opt.jobs = 2;

	// Run 1: all 5 converted.
	df3convert::TextureBatchStats st1{};
	std::string err;
	Check(df3convert::ConvertTexturesDirectory(tmpRoot, {}, opt, st1, err), "batch run 1 succeeded");
	Check(st1.scanned == 5 && st1.converted == 5 && st1.skipped == 0 && st1.failed == 0,
		  "batch run 1: scanned=5 converted=5 skipped=0");

	// Verify generated formats beside PNGs.
	auto checkFormat = [](const fs::path& pngPath, uint32_t expectedFmt, const char* label) {
		fs::path ktxPath = pngPath;
		ktxPath.replace_extension(".ktx2");
		df3::ktx2::Image img;
		std::string e;
		Check(df3::ktx2::LoadFile(ktxPath.string(), img, e) && img.vkFormat == expectedFmt, label);
	};
	checkFormat(pAlbedo, df3::ktx2::kVkFormatBc7SrgbBlock, "batch albedo -> BC7 sRGB");
	checkFormat(pNormal, df3::ktx2::kVkFormatBc5UnormBlock, "batch normal -> BC5 UNORM");
	checkFormat(pOrm,    df3::ktx2::kVkFormatBc7UnormBlock, "batch orm -> BC7 UNORM");
	checkFormat(pMask,   df3::ktx2::kVkFormatBc4UnormBlock, "batch mask -> BC4 UNORM");
	checkFormat(pUi,     df3::ktx2::kVkFormatR8G8B8A8Srgb, "batch ui -> RGBA8 sRGB");

	// Run 2 (incremental): 0 converted, 5 skipped.
	df3convert::TextureBatchStats st2{};
	Check(df3convert::ConvertTexturesDirectory(tmpRoot, {}, opt, st2, err), "batch run 2 succeeded");
	Check(st2.scanned == 5 && st2.converted == 0 && st2.skipped == 5 && st2.failed == 0,
		  "batch run 2 incremental: converted=0 skipped=5");

	// Touch one PNG forward in time -> exactly 1 reconverted, 4 skipped.
	const auto newer = fs::last_write_time(pNormal) + std::chrono::seconds(5);
	fs::last_write_time(pNormal, newer, ec);
	Check(!ec, "bump mtime on brick_n.png");

	df3convert::TextureBatchStats st3{};
	Check(df3convert::ConvertTexturesDirectory(tmpRoot, {}, opt, st3, err), "batch run 3 succeeded");
	Check(st3.scanned == 5 && st3.converted == 1 && st3.skipped == 4 && st3.failed == 0,
		  "batch run 3 after touch: converted=1 skipped=4");

	// Run 4 (--force): all 5 reconverted.
	opt.force = true;
	df3convert::TextureBatchStats st4{};
	Check(df3convert::ConvertTexturesDirectory(tmpRoot, {}, opt, st4, err), "batch run 4 (--force) succeeded");
	Check(st4.scanned == 5 && st4.converted == 5 && st4.skipped == 0 && st4.failed == 0,
		  "batch run 4 --force: converted=5 skipped=0");

	fs::remove_all(tmpRoot, ec);
}

} // namespace

int main(int argc, char** argv)
{
	const fs::path tmpRoot = (argc >= 2) ? fs::path(argv[1]) : (fs::temp_directory_path() / "df3_texture_compile_test");

	TestRoleClassification();
	TestBc7SrgbRoundTrip();
	TestBc5NormalRoundTrip();
	TestBc4MaskAndUiAndNonPot();
	TestDirectoryIncrementalBatch(tmpRoot);

	if (g_failed != 0)
	{
		std::fprintf(stderr, "texture_compile_test: %d failure(s)\n", g_failed);
		return 1;
	}
	std::printf("texture_compile_test: PASS\n");
	return 0;
}
