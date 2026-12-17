/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace dfl
{

namespace
{

std::string FourCCToString(uint32_t id)
{
	std::string s(4, '?');
	for (int i = 0; i < 4; ++i)
	{
		const uint8_t ch = (uint8_t)((id >> (i * 8)) & 0xFFu);
		s[i] = (ch >= 32 && ch < 127) ? (char)ch : '.';
	}
	return s;
}

class Writer
{
public:
	std::vector<uint8_t> buf;

	void U8(uint8_t v) { buf.push_back(v); }
	void U16(uint16_t v)
	{
		buf.push_back((uint8_t)(v & 0xFFu));
		buf.push_back((uint8_t)((v >> 8) & 0xFFu));
	}
	void U32(uint32_t v)
	{
		buf.push_back((uint8_t)(v & 0xFFu));
		buf.push_back((uint8_t)((v >> 8) & 0xFFu));
		buf.push_back((uint8_t)((v >> 16) & 0xFFu));
		buf.push_back((uint8_t)((v >> 24) & 0xFFu));
	}
	void U64(uint64_t v)
	{
		U32((uint32_t)(v & 0xFFFFFFFFull));
		U32((uint32_t)((v >> 32) & 0xFFFFFFFFull));
	}
	void F32(float v)
	{
		uint32_t bits = 0;
		std::memcpy(&bits, &v, sizeof(bits));
		U32(bits);
	}
	void Bytes(const void* p, size_t n)
	{
		if (n == 0)
			return;
		const auto* b = static_cast<const uint8_t*>(p);
		buf.insert(buf.end(), b, b + n);
	}
	void Pad4()
	{
		while ((buf.size() & 3u) != 0)
			buf.push_back(0);
	}
};

class Reader
{
public:
	const uint8_t* data = nullptr;
	size_t size = 0;
	size_t pos = 0;

	Reader(const uint8_t* p, size_t n) : data(p), size(n), pos(0) {}

	size_t Remaining() const { return size - pos; }
	bool HasAtLeast(uint64_t count, uint64_t minBytesPerItem) const
	{
		if (count == 0 || minBytesPerItem == 0)
			return true;
		return count <= Remaining() / minBytesPerItem;
	}

	bool U8(uint8_t& out)
	{
		if (Remaining() < 1)
			return false;
		out = data[pos++];
		return true;
	}
	bool U16(uint16_t& out)
	{
		if (Remaining() < 2)
			return false;
		out = (uint16_t)data[pos] | ((uint16_t)data[pos + 1] << 8);
		pos += 2;
		return true;
	}
	bool U32(uint32_t& out)
	{
		if (Remaining() < 4)
			return false;
		out = (uint32_t)data[pos] | ((uint32_t)data[pos + 1] << 8) | ((uint32_t)data[pos + 2] << 16) |
			  ((uint32_t)data[pos + 3] << 24);
		pos += 4;
		return true;
	}
	bool U64(uint64_t& out)
	{
		uint32_t lo = 0, hi = 0;
		if (!U32(lo) || !U32(hi))
			return false;
		out = (uint64_t)lo | ((uint64_t)hi << 32);
		return true;
	}
	bool F32(float& out)
	{
		uint32_t bits = 0;
		if (!U32(bits))
			return false;
		std::memcpy(&out, &bits, sizeof(out));
		return true;
	}
	bool Bytes(uint8_t* dst, size_t n)
	{
		if (Remaining() < n)
			return false;
		if (n > 0)
			std::memcpy(dst, data + pos, n);
		pos += n;
		return true;
	}
};

inline uint8_t FloatToU8Clamped(float v)
{
	if (!(v > 0.0f))
		return 0;
	if (v >= 255.0f)
		return 255;
	return (uint8_t)(v + 0.5f);
}

} // namespace

uint16_t FloatToHalf(float f)
{
	uint32_t x = 0;
	std::memcpy(&x, &f, sizeof(x));
	const uint32_t sign = (x >> 16) & 0x8000u;
	const uint32_t exp = (x >> 23) & 0xFFu;
	const uint32_t mant = x & 0x7FFFFFu;

	if (exp == 255u)
	{
		if (mant == 0)
			return (uint16_t)(sign | 0x7C00u); // inf
		return (uint16_t)(sign | 0x7E00u | (mant >> 13)); // NaN
	}
	int32_t newExp = (int32_t)exp - 127 + 15;
	if (newExp >= 31)
		return (uint16_t)(sign | 0x7BFFu); // clamp overflow to max finite half (65504)
	if (newExp <= 0)
	{
		if (newExp < -10)
			return (uint16_t)sign;
		const uint32_t m = (mant | 0x800000u) >> (14 - newExp);
		return (uint16_t)(sign | ((m + 1u) >> 1));
	}
	const uint32_t rounded = mant + 0x1000u;
	if (rounded & 0x800000u)
	{
		++newExp;
		if (newExp >= 31)
			return (uint16_t)(sign | 0x7BFFu);
		return (uint16_t)(sign | ((uint32_t)newExp << 10));
	}
	return (uint16_t)(sign | ((uint32_t)newExp << 10) | (rounded >> 13));
}

float HalfToFloat(uint16_t h)
{
	const uint32_t sign = ((uint32_t)(h & 0x8000u)) << 16;
	const uint32_t exp = (h >> 10) & 0x1Fu;
	const uint32_t mant = h & 0x3FFu;
	uint32_t out = 0;

	if (exp == 0)
	{
		if (mant == 0)
		{
			out = sign;
		}
		else
		{
			uint32_t m = mant;
			int32_t e = -14;
			while ((m & 0x400u) == 0)
			{
				m <<= 1;
				--e;
			}
			m &= 0x3FFu;
			out = sign | ((uint32_t)(e + 127) << 23) | (m << 13);
		}
	}
	else if (exp == 31)
	{
		out = sign | 0x7F800000u | (mant << 13);
	}
	else
	{
		out = sign | ((exp - 15 + 127) << 23) | (mant << 13);
	}

	float f = 0.0f;
	std::memcpy(&f, &out, sizeof(f));
	return f;
}

bool WriteBytes(const LightFile& lf, std::vector<uint8_t>& out, std::string& err)
{
	out.clear();
	err.clear();

	if (lf.flags != 0)
	{
		err = "DFL flags must be 0";
		return false;
	}
	if (lf.pages.size() > kMaxPages)
	{
		err = "DFL lightmap page count exceeds ceiling";
		return false;
	}

	struct ChunkEntry
	{
		uint32_t id;
		std::vector<uint8_t> payload;
	};
	std::vector<ChunkEntry> chunks;

	// LMAP
	if (!lf.pages.empty())
	{
		const size_t bytesPerTexel = (lf.lightmapFormat == LightmapFormat::Rgba16fLinear) ? 8 : 4;
		Writer w;
		w.U32((uint32_t)lf.pages.size());
		w.U8((uint8_t)lf.lightmapFormat);
		w.U8(lf.hasDeluxe ? 1u : 0u);
		w.U16(0);
		for (const auto& p : lf.pages)
		{
			if (p.width == 0 || p.height == 0 || p.width > kMaxPageDim || p.height > kMaxPageDim)
			{
				err = "DFL lightmap page dimensions invalid";
				return false;
			}
			const size_t expected = (size_t)p.width * (size_t)p.height * bytesPerTexel;
			if (p.pixels.size() != expected)
			{
				err = "DFL lightmap page pixel byte count mismatch";
				return false;
			}
			if (lf.hasDeluxe && p.deluxe.size() != expected)
			{
				err = "DFL deluxe page pixel byte count mismatch";
				return false;
			}
			w.U32(p.width);
			w.U32(p.height);
			w.Bytes(p.pixels.data(), p.pixels.size());
			if (lf.hasDeluxe)
				w.Bytes(p.deluxe.data(), p.deluxe.size());
		}
		chunks.push_back({ kChunkLmap, std::move(w.buf) });
	}

	// GRID
	if (lf.hasGrid)
	{
		const uint64_t totalCells =
			(uint64_t)lf.grid.bounds[0] * (uint64_t)lf.grid.bounds[1] * (uint64_t)lf.grid.bounds[2];
		if (totalCells > kMaxGridCells || lf.grid.indices.size() != totalCells ||
			lf.grid.palette.size() > kMaxGridPalette)
		{
			err = "DFL lightgrid counts invalid";
			return false;
		}
		Writer w;
		for (int i = 0; i < 3; ++i)
			w.F32(lf.grid.origin[i]);
		for (int i = 0; i < 3; ++i)
			w.F32(lf.grid.cellSize[i]);
		for (int i = 0; i < 3; ++i)
			w.U32(lf.grid.bounds[i]);
		w.U8((uint8_t)lf.grid.format);
		w.U8(0);
		w.U8(0);
		w.U8(0);
		w.U32((uint32_t)lf.grid.palette.size());
		w.U32((uint32_t)lf.grid.indices.size());
		for (uint32_t idx : lf.grid.indices)
		{
			if (!lf.grid.palette.empty() && idx >= lf.grid.palette.size())
			{
				err = "DFL lightgrid index out of palette range";
				return false;
			}
			w.U32(idx);
		}
		for (const auto& cell : lf.grid.palette)
		{
			w.Bytes(cell.styles, 4);
			w.Bytes(cell.latLong, 2);
			w.U16(0);
			if (lf.grid.format == LightGridFormat::U8Retail)
			{
				for (int s = 0; s < 4; ++s)
					for (int c = 0; c < 3; ++c)
						w.U8(FloatToU8Clamped(cell.ambient[s][c]));
				for (int s = 0; s < 4; ++s)
					for (int c = 0; c < 3; ++c)
						w.U8(FloatToU8Clamped(cell.direct[s][c]));
			}
			else
			{
				for (int s = 0; s < 4; ++s)
					for (int c = 0; c < 3; ++c)
						w.U16(FloatToHalf(cell.ambient[s][c]));
				for (int s = 0; s < 4; ++s)
					for (int c = 0; c < 3; ++c)
						w.U16(FloatToHalf(cell.direct[s][c]));
			}
		}
		chunks.push_back({ kChunkGrid, std::move(w.buf) });
	}

	for (const auto& unk : lf.unknown)
		chunks.push_back({ unk.id, unk.bytes });

	if (chunks.size() > kMaxChunks)
	{
		err = "DFL chunk count exceeds ceiling";
		return false;
	}

	const size_t headerSize = 32 + chunks.size() * 12;
	size_t cursor = (headerSize + 3u) & ~size_t(3u);
	std::vector<uint32_t> offsets(chunks.size(), 0);
	for (size_t i = 0; i < chunks.size(); ++i)
	{
		if (cursor > 0xFFFFFFFFull || chunks[i].payload.size() > 0xFFFFFFFFull ||
			cursor + chunks[i].payload.size() > 0xFFFFFFFFull)
		{
			err = "DFL file exceeds 4 GiB limit";
			return false;
		}
		offsets[i] = (uint32_t)cursor;
		cursor += chunks[i].payload.size();
		cursor = (cursor + 3u) & ~size_t(3u);
	}

	Writer file;
	file.buf.reserve(cursor);
	file.U32(kMagic);
	file.U16(kMajor);
	file.U16(kMinor);
	file.U32(lf.bakerVersion);
	file.U8((uint8_t)kProfileTag[0]);
	file.U8((uint8_t)kProfileTag[1]);
	file.U8((uint8_t)kProfileTag[2]);
	file.U8(kProfileRev);
	file.U64(lf.geometryHash);
	file.U32((uint32_t)chunks.size());
	file.U32(lf.flags);

	for (size_t i = 0; i < chunks.size(); ++i)
	{
		file.U32(chunks[i].id);
		file.U32(offsets[i]);
		file.U32((uint32_t)chunks[i].payload.size());
	}
	file.Pad4();

	for (size_t i = 0; i < chunks.size(); ++i)
	{
		file.Bytes(chunks[i].payload.data(), chunks[i].payload.size());
		file.Pad4();
	}

	out = std::move(file.buf);
	return true;
}

bool WriteFile(const std::string& path, const LightFile& lf, std::string& err)
{
	std::vector<uint8_t> bytes;
	if (!WriteBytes(lf, bytes, err))
		return false;
	FILE* f = std::fopen(path.c_str(), "wb");
	if (!f)
	{
		err = "DFL failed to open output file: " + path;
		return false;
	}
	const bool ok = bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
	if (std::fclose(f) != 0 || !ok)
	{
		err = "DFL failed writing file: " + path;
		return false;
	}
	return true;
}

bool ReadBytes(const uint8_t* data,
			   size_t size,
			   uint64_t expectedGeometryHash,
			   LightFile& out,
			   std::string& err,
			   std::vector<std::string>* warnings)
{
	out = LightFile{};
	err.clear();

	if (!data || size < 32)
	{
		err = "DFL file too small for 32-byte header";
		return false;
	}

	Reader hdr(data, size);
	uint32_t magic = 0;
	uint16_t major = 0, minor = 0;
	uint32_t chunkCount = 0;
	uint8_t prof[4] = {};
	if (!hdr.U32(magic) || !hdr.U16(major) || !hdr.U16(minor) || !hdr.U32(out.bakerVersion) ||
		!hdr.Bytes(prof, 4) || !hdr.U64(out.geometryHash) || !hdr.U32(chunkCount) || !hdr.U32(out.flags))
	{
		err = "DFL header truncated";
		return false;
	}
	if (magic != kMagic)
	{
		err = "DFL bad magic (expected 'DFL\\0')";
		return false;
	}
	if (prof[0] != (uint8_t)kProfileTag[0] || prof[1] != (uint8_t)kProfileTag[1] ||
		prof[2] != (uint8_t)kProfileTag[2] || prof[3] != kProfileRev)
	{
		err = "DFL profile mismatch (expected DF3 rev 1)";
		return false;
	}
	if (major != kMajor)
	{
		err = "DFL unsupported major version " + std::to_string(major);
		return false;
	}
	if (out.flags != 0)
	{
		err = "DFL has unknown header flags";
		return false;
	}
	if (expectedGeometryHash != 0 && out.geometryHash != expectedGeometryHash)
	{
		err = "DFL geometry hash mismatch (stale baked light for this .dfw)";
		return false;
	}
	if (chunkCount > kMaxChunks || size < 32 + (size_t)chunkCount * 12)
	{
		err = "DFL chunk table invalid or truncated";
		return false;
	}

	struct TableRec
	{
		uint32_t id;
		uint32_t offset;
		uint32_t size;
	};
	std::vector<TableRec> table(chunkCount);
	const size_t minPayload = 32 + (size_t)chunkCount * 12;
	for (uint32_t i = 0; i < chunkCount; ++i)
	{
		if (!hdr.U32(table[i].id) || !hdr.U32(table[i].offset) || !hdr.U32(table[i].size))
		{
			err = "DFL chunk table entry truncated";
			return false;
		}
		if ((table[i].offset & 3u) != 0 || table[i].offset < minPayload || table[i].offset > size ||
			table[i].size > size - table[i].offset)
		{
			err = "DFL chunk '" + FourCCToString(table[i].id) + "' out of bounds or unaligned";
			return false;
		}
	}

	for (const auto& t : table)
	{
		if (t.id == kChunkLmap)
		{
			Reader r(data + t.offset, t.size);
			uint32_t pageCount = 0;
			uint8_t fmt = 0, hasDel = 0;
			uint16_t pad = 0;
			if (!r.U32(pageCount) || !r.U8(fmt) || !r.U8(hasDel) || !r.U16(pad) || pageCount > kMaxPages ||
				fmt > 1 || hasDel > 1)
			{
				err = "DFL LMAP header invalid";
				return false;
			}
			out.lightmapFormat = (fmt == 1) ? LightmapFormat::Rgba16fLinear : LightmapFormat::Rgba8Srgb;
			out.hasDeluxe = (hasDel != 0);
			const size_t bytesPerTexel = (out.lightmapFormat == LightmapFormat::Rgba16fLinear) ? 8 : 4;
			const size_t minPageBytes = 8 + bytesPerTexel * (out.hasDeluxe ? 2 : 1);
			if (!r.HasAtLeast(pageCount, minPageBytes))
			{
				err = "DFL LMAP page count exceeds remaining bytes";
				return false;
			}
			out.pages.resize(pageCount);
			for (uint32_t i = 0; i < pageCount; ++i)
			{
				auto& p = out.pages[i];
				if (!r.U32(p.width) || !r.U32(p.height) || p.width == 0 || p.height == 0 ||
					p.width > kMaxPageDim || p.height > kMaxPageDim)
				{
					err = "DFL LMAP page dimensions invalid";
					return false;
				}
				const size_t nb = (size_t)p.width * (size_t)p.height * bytesPerTexel;
				const size_t totalNeeded = out.hasDeluxe ? nb * 2 : nb;
				if (r.Remaining() < totalNeeded)
				{
					err = "DFL LMAP page pixels truncated";
					return false;
				}
				p.pixels.resize(nb);
				if (!r.Bytes(p.pixels.data(), nb))
				{
					err = "DFL LMAP page pixels truncated";
					return false;
				}
				if (out.hasDeluxe)
				{
					p.deluxe.resize(nb);
					if (!r.Bytes(p.deluxe.data(), nb))
					{
						err = "DFL LMAP deluxe pixels truncated";
						return false;
					}
				}
			}
		}
		else if (t.id == kChunkGrid)
		{
			Reader r(data + t.offset, t.size);
			uint8_t fmt = 0, p0 = 0, p1 = 0, p2 = 0;
			uint32_t paletteCount = 0, indexCount = 0;
			for (int i = 0; i < 3; ++i)
			{
				if (!r.F32(out.grid.origin[i]))
				{
					err = "DFL GRID origin truncated";
					return false;
				}
			}
			for (int i = 0; i < 3; ++i)
			{
				if (!r.F32(out.grid.cellSize[i]))
				{
					err = "DFL GRID cellSize truncated";
					return false;
				}
			}
			for (int i = 0; i < 3; ++i)
			{
				if (!r.U32(out.grid.bounds[i]))
				{
					err = "DFL GRID bounds truncated";
					return false;
				}
			}
			if (!r.U8(fmt) || !r.U8(p0) || !r.U8(p1) || !r.U8(p2) || !r.U32(paletteCount) ||
				!r.U32(indexCount) || fmt > 1 || paletteCount > kMaxGridPalette || indexCount > kMaxGridCells)
			{
				err = "DFL GRID header invalid";
				return false;
			}
			const uint64_t expectedCells = (uint64_t)out.grid.bounds[0] * (uint64_t)out.grid.bounds[1] *
										   (uint64_t)out.grid.bounds[2];
			if (expectedCells != indexCount)
			{
				err = "DFL GRID index count does not match bounds";
				return false;
			}
			out.grid.format = (fmt == 1) ? LightGridFormat::F16Hdr : LightGridFormat::U8Retail;
			const size_t bytesPerCell = (out.grid.format == LightGridFormat::F16Hdr) ? (8 + 4 * 3 * 4) : (8 + 4 * 3 * 2);
			if (!r.HasAtLeast(indexCount, 4) ||
				(uint64_t)indexCount * 4 + (uint64_t)paletteCount * bytesPerCell > r.Remaining())
			{
				err = "DFL GRID payload truncated";
				return false;
			}
			out.grid.indices.resize(indexCount);
			for (uint32_t i = 0; i < indexCount; ++i)
			{
				if (!r.U32(out.grid.indices[i]) || (paletteCount > 0 && out.grid.indices[i] >= paletteCount))
				{
					err = "DFL GRID index out of palette range";
					return false;
				}
			}
			out.grid.palette.resize(paletteCount);
			for (uint32_t i = 0; i < paletteCount; ++i)
			{
				auto& cell = out.grid.palette[i];
				uint16_t pad = 0;
				if (!r.Bytes(cell.styles, 4) || !r.Bytes(cell.latLong, 2) || !r.U16(pad))
				{
					err = "DFL GRID cell header truncated";
					return false;
				}
				if (out.grid.format == LightGridFormat::U8Retail)
				{
					for (int s = 0; s < 4; ++s)
					{
						for (int c = 0; c < 3; ++c)
						{
							uint8_t v = 0;
							if (!r.U8(v))
							{
								err = "DFL GRID cell ambient truncated";
								return false;
							}
							cell.ambient[s][c] = (float)v;
						}
					}
					for (int s = 0; s < 4; ++s)
					{
						for (int c = 0; c < 3; ++c)
						{
							uint8_t v = 0;
							if (!r.U8(v))
							{
								err = "DFL GRID cell direct truncated";
								return false;
							}
							cell.direct[s][c] = (float)v;
						}
					}
				}
				else
				{
					for (int s = 0; s < 4; ++s)
					{
						for (int c = 0; c < 3; ++c)
						{
							uint16_t h = 0;
							if (!r.U16(h))
							{
								err = "DFL GRID cell HDR ambient truncated";
								return false;
							}
							cell.ambient[s][c] = HalfToFloat(h);
						}
					}
					for (int s = 0; s < 4; ++s)
					{
						for (int c = 0; c < 3; ++c)
						{
							uint16_t h = 0;
							if (!r.U16(h))
							{
								err = "DFL GRID cell HDR direct truncated";
								return false;
							}
							cell.direct[s][c] = HalfToFloat(h);
						}
					}
				}
			}
			out.hasGrid = true;
		}
		else
		{
			UnknownChunk unk;
			unk.id = t.id;
			unk.bytes.assign(data + t.offset, data + t.offset + t.size);
			out.unknown.push_back(std::move(unk));
			if (warnings)
			{
				warnings->push_back("unknown DFL chunk '" + FourCCToString(t.id) + "' (" +
									std::to_string(t.size) + " bytes) skipped");
			}
		}
	}

	return true;
}

bool ReadFile(const std::string& path,
			  uint64_t expectedGeometryHash,
			  LightFile& out,
			  std::string& err,
			  std::vector<std::string>* warnings)
{
	FILE* f = std::fopen(path.c_str(), "rb");
	if (!f)
	{
		err = "DFL failed to open file: " + path;
		return false;
	}
	if (std::fseek(f, 0, SEEK_END) != 0)
	{
		std::fclose(f);
		err = "DFL failed to seek file: " + path;
		return false;
	}
	const long sz = std::ftell(f);
	if (sz < 0 || std::fseek(f, 0, SEEK_SET) != 0)
	{
		std::fclose(f);
		err = "DFL failed to size file: " + path;
		return false;
	}
	std::vector<uint8_t> buf((size_t)sz);
	if (sz > 0 && std::fread(buf.data(), 1, (size_t)sz, f) != (size_t)sz)
	{
		std::fclose(f);
		err = "DFL failed reading file: " + path;
		return false;
	}
	std::fclose(f);
	return ReadBytes(buf.data(), buf.size(), expectedGeometryHash, out, err, warnings);
}

} // namespace dfl
