/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfnav.h"

#include "DetourAlloc.h"

#include <cmath>
#include <cstring>
#include <fstream>

namespace dfnav
{

namespace
{

template <typename T>
void PushPod(std::vector<uint8_t>& buf, const T& v)
{
	const size_t pos = buf.size();
	buf.resize(pos + sizeof(T));
	std::memcpy(buf.data() + pos, &v, sizeof(T));
}

template <typename T>
bool PopPod(const uint8_t* data, size_t size, size_t& pos, T& v)
{
	if (size - pos < sizeof(T))
		return false;
	std::memcpy(&v, data + pos, sizeof(T));
	pos += sizeof(T);
	return true;
}

bool ValidateParams(const dtNavMeshParams& p)
{
	return std::isfinite(p.orig[0]) && std::isfinite(p.orig[1]) && std::isfinite(p.orig[2]) &&
		   std::isfinite(p.tileWidth) && p.tileWidth > 0.0f &&
		   std::isfinite(p.tileHeight) && p.tileHeight > 0.0f &&
		   p.maxTiles > 0 && (uint32_t)p.maxTiles <= kMaxTiles && p.maxPolys > 0;
}

} // namespace

uint32_t Crc32(const uint8_t* data, size_t size)
{
	uint32_t crc = 0xFFFFFFFFu;
	for (size_t i = 0; i < size; ++i)
	{
		crc ^= data[i];
		for (int b = 0; b < 8; ++b)
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
	}
	return ~crc;
}

bool Write(const dtNavMesh& mesh, std::vector<uint8_t>& out, std::string& err)
{
	const dtNavMeshParams* params = mesh.getParams();
	if (!params || !ValidateParams(*params))
		return err = "dfnav: invalid dtNavMeshParams", false;

	std::vector<uint8_t> payload;
	uint32_t numTiles = 0;
	const int maxTiles = mesh.getMaxTiles();
	for (int i = 0; i < maxTiles; ++i)
	{
		const dtMeshTile* tile = mesh.getTile(i);
		if (!tile || !tile->header || !tile->data || tile->dataSize <= 0)
			continue;
		const uint32_t ref = (uint32_t)mesh.getTileRef(tile);
		const uint32_t sz = (uint32_t)tile->dataSize;
		PushPod(payload, ref);
		PushPod(payload, sz);
		payload.insert(payload.end(), tile->data, tile->data + sz);
		++numTiles;
	}

	const uint32_t crc = Crc32(payload.data(), payload.size());
	out.clear();
	out.reserve(kHeaderSize + payload.size());
	PushPod(out, kMagic);
	PushPod(out, kVersion);
	PushPod(out, params->orig[0]);
	PushPod(out, params->orig[1]);
	PushPod(out, params->orig[2]);
	PushPod(out, params->tileWidth);
	PushPod(out, params->tileHeight);
	PushPod(out, (int32_t)params->maxTiles);
	PushPod(out, (int32_t)params->maxPolys);
	PushPod(out, numTiles);
	PushPod(out, crc);
	out.insert(out.end(), payload.begin(), payload.end());
	return true;
}

bool Read(const uint8_t* data, size_t size, dtNavMesh& outMesh, std::string& err, Header* outHeader)
{
	if (!data || size < kHeaderSize)
		return err = "dfnav: truncated header", false;

	Header hdr{};
	int32_t maxTiles = 0, maxPolys = 0;
	size_t pos = 0;
	PopPod(data, size, pos, hdr.magic);
	PopPod(data, size, pos, hdr.version);
	PopPod(data, size, pos, hdr.params.orig[0]);
	PopPod(data, size, pos, hdr.params.orig[1]);
	PopPod(data, size, pos, hdr.params.orig[2]);
	PopPod(data, size, pos, hdr.params.tileWidth);
	PopPod(data, size, pos, hdr.params.tileHeight);
	PopPod(data, size, pos, maxTiles);
	PopPod(data, size, pos, maxPolys);
	PopPod(data, size, pos, hdr.numTiles);
	PopPod(data, size, pos, hdr.crc);
	hdr.params.maxTiles = maxTiles;
	hdr.params.maxPolys = maxPolys;

	if (hdr.magic != kMagic)
		return err = "dfnav: bad magic", false;
	if (hdr.version != kVersion)
		return err = "dfnav: unsupported version " + std::to_string(hdr.version), false;
	if (!ValidateParams(hdr.params) || hdr.numTiles > (uint32_t)hdr.params.maxTiles)
		return err = "dfnav: invalid navmesh params or tile count", false;

	const uint32_t actualCrc = Crc32(data + kHeaderSize, size - kHeaderSize);
	if (actualCrc != hdr.crc)
		return err = "dfnav: CRC mismatch", false;

	if (dtStatusFailed(outMesh.init(&hdr.params)))
		return err = "dfnav: dtNavMesh::init failed", false;

	std::vector<dtTileRef> addedTiles;
	addedTiles.reserve(hdr.numTiles);
	auto rollbackTiles = [&]() {
		for (dtTileRef ref : addedTiles)
			outMesh.removeTile(ref, nullptr, nullptr);
	};

	for (uint32_t i = 0; i < hdr.numTiles; ++i)
	{
		uint32_t tileRef = 0, dataSize = 0;
		if (!PopPod(data, size, pos, tileRef) || !PopPod(data, size, pos, dataSize))
		{
			rollbackTiles();
			return err = "dfnav: truncated tile header", false;
		}
		if (dataSize < sizeof(dtMeshHeader) || dataSize > kMaxTileBytes || size - pos < dataSize)
		{
			rollbackTiles();
			return err = "dfnav: invalid tile dataSize", false;
		}

		auto* tileBuf = static_cast<unsigned char*>(dtAlloc(dataSize, DT_ALLOC_PERM));
		if (!tileBuf)
		{
			rollbackTiles();
			return err = "dfnav: dtAlloc failed", false;
		}
		std::memcpy(tileBuf, data + pos, dataSize);
		pos += dataSize;

		dtTileRef actualRef = 0;
		if (dtStatusFailed(outMesh.addTile(tileBuf, (int)dataSize, DT_TILE_FREE_DATA, (dtTileRef)tileRef, &actualRef)))
		{
			dtFree(tileBuf);
			rollbackTiles();
			return err = "dfnav: dtNavMesh::addTile failed", false;
		}
		addedTiles.push_back(actualRef);
	}

	if (pos != size)
	{
		rollbackTiles();
		return err = "dfnav: trailing bytes after tile payload", false;
	}
	if (outHeader)
		*outHeader = hdr;
	return true;
}

bool WriteFile(const std::string& path, const dtNavMesh& mesh, std::string& err)
{
	std::vector<uint8_t> bytes;
	if (!Write(mesh, bytes, err))
		return false;
	std::ofstream f(path, std::ios::binary | std::ios::trunc);
	if (!f)
		return err = "dfnav: cannot create " + path, false;
	if (!bytes.empty() && !f.write(reinterpret_cast<const char*>(bytes.data()), (std::streamsize)bytes.size()))
		return err = "dfnav: write error on " + path, false;
	return true;
}

bool ReadFile(const std::string& path, dtNavMesh& outMesh, std::string& err, Header* outHeader)
{
	std::ifstream f(path, std::ios::binary | std::ios::ate);
	if (!f)
		return err = "dfnav: cannot open " + path, false;
	const std::streamoff sz = f.tellg();
	if (sz < 0)
		return err = "dfnav: cannot stat " + path, false;
	std::vector<uint8_t> bytes((size_t)sz);
	f.seekg(0, std::ios::beg);
	if (sz > 0 && !f.read(reinterpret_cast<char*>(bytes.data()), sz))
		return err = "dfnav: read error on " + path, false;
	return Read(bytes.data(), bytes.size(), outMesh, err, outHeader);
}

} // namespace dfnav
