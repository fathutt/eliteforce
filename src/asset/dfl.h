/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFL_H
#define DF3_ASSET_DFL_H

// Standalone binary codec for DF3 external baked lighting (.dfl v1.0).
// Stored at data/<id>/light/<map>.dfl alongside level/<map>.dfw and keyed
// strictly by dfw::Info::geometryHash + bakerVersion.
// Zero engine dependencies.
//
// Header (32 bytes, little-endian):
//   bytes  0..3   "DFL\0"
//   bytes  4..5   u16 major (1)
//   bytes  6..7   u16 minor (0)
//   bytes  8..11  u32 bakerVersion (0 = transitional retail export, >=1 = DF3 HDR baker)
//   bytes 12..15  char profile[3] + u8 profileRev ("DF3\x01")
//   bytes 16..23  u64 geometryHash (must match DFW INFO.geometryHash)
//   bytes 24..27  u32 chunkCount
//   bytes 28..31  u32 flags (must be 0)
//
// Chunk table (12 * chunkCount bytes): { u32 fourcc, u32 offset, u32 size }
// Chunks:
//   LMAP  lightmap pages (+ optional deluxe pages), RGBA8_SRGB or RGBA16F_LINEAR
//   GRID  4-style 3D lightgrid (u32 cell indices, no 65535 limit; U8 or F16 HDR)

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dfl
{

constexpr uint32_t FourCC(char a, char b, char c, char d)
{
	return (uint32_t)(uint8_t)a | ((uint32_t)(uint8_t)b << 8) | ((uint32_t)(uint8_t)c << 16) |
		   ((uint32_t)(uint8_t)d << 24);
}

constexpr uint32_t kMagic = FourCC('D', 'F', 'L', '\0');
constexpr uint16_t kMajor = 1;
constexpr uint16_t kMinor = 0;
constexpr char kProfileTag[4] = "DF3";
constexpr uint8_t kProfileRev = 1;

constexpr uint32_t kBakerRetailTransitional = 0;

constexpr uint32_t kChunkLmap = FourCC('L', 'M', 'A', 'P');
constexpr uint32_t kChunkGrid = FourCC('G', 'R', 'I', 'D');

enum class LightmapFormat : uint8_t
{
	Rgba8Srgb = 0,
	Rgba16fLinear = 1,
};

enum class LightGridFormat : uint8_t
{
	U8Retail = 0,
	F16Hdr = 1,
};

constexpr uint32_t kMaxChunks      = 64;
constexpr uint32_t kMaxPages       = 4096;
constexpr uint32_t kMaxPageDim     = 8192;
constexpr uint32_t kMaxGridCells   = 1u << 24; // 16M voxels
constexpr uint32_t kMaxGridPalette = 1u << 22; // 4M unique cells

struct LightmapPage
{
	uint32_t width = 0;
	uint32_t height = 0;
	// Rgba8Srgb:     width * height * 4 bytes (uint8_t RGBA)
	// Rgba16fLinear: width * height * 8 bytes (uint16_t half RGBA, little-endian)
	std::vector<uint8_t> pixels;
	// Optional directional deluxemap (same dims & format when hasDeluxe == true).
	std::vector<uint8_t> deluxe;
};

struct LightGridCell
{
	uint8_t styles[4] = { 0xFF, 0xFF, 0xFF, 0xFF };
	uint8_t latLong[2] = { 0, 0 };
	float ambient[4][3] = {};
	float direct[4][3] = {};
};

struct LightGrid
{
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float cellSize[3] = { 64.0f, 64.0f, 128.0f };
	uint32_t bounds[3] = { 0, 0, 0 };
	LightGridFormat format = LightGridFormat::U8Retail;
	std::vector<uint32_t> indices; // bounds[0] * bounds[1] * bounds[2] -> index into palette
	std::vector<LightGridCell> palette;
};

struct UnknownChunk
{
	uint32_t id = 0;
	std::vector<uint8_t> bytes;
};

struct LightFile
{
	uint32_t bakerVersion = kBakerRetailTransitional;
	uint64_t geometryHash = 0;
	uint32_t flags = 0;

	LightmapFormat lightmapFormat = LightmapFormat::Rgba8Srgb;
	bool hasDeluxe = false;
	std::vector<LightmapPage> pages;

	bool hasGrid = false;
	LightGrid grid;

	std::vector<UnknownChunk> unknown;
};

// IEEE-754 binary16 conversion helpers (round-trip tested).
uint16_t FloatToHalf(float f);
float HalfToFloat(uint16_t h);

bool WriteBytes(const LightFile& lf, std::vector<uint8_t>& out, std::string& err);
bool WriteFile(const std::string& path, const LightFile& lf, std::string& err);

// If expectedGeometryHash != 0, refuses loudly on mismatch with file header.
bool ReadBytes(const uint8_t* data,
			   size_t size,
			   uint64_t expectedGeometryHash,
			   LightFile& out,
			   std::string& err,
			   std::vector<std::string>* warnings = nullptr);
bool ReadFile(const std::string& path,
			  uint64_t expectedGeometryHash,
			  LightFile& out,
			  std::string& err,
			  std::vector<std::string>* warnings = nullptr);

} // namespace dfl

#endif // DF3_ASSET_DFL_H
