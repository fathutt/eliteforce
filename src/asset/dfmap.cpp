/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfmap.h"

#include <cstring>
#include <fstream>

namespace dfmap
{
namespace
{

void PutU16(std::vector<uint8_t>& out, uint16_t v)
{
	out.push_back((uint8_t)(v & 0xFFu));
	out.push_back((uint8_t)((v >> 8) & 0xFFu));
}

void PutU32(std::vector<uint8_t>& out, uint32_t v)
{
	out.push_back((uint8_t)(v & 0xFFu));
	out.push_back((uint8_t)((v >> 8) & 0xFFu));
	out.push_back((uint8_t)((v >> 16) & 0xFFu));
	out.push_back((uint8_t)((v >> 24) & 0xFFu));
}

void PutF32(std::vector<uint8_t>& out, float v)
{
	uint32_t bits = 0;
	std::memcpy(&bits, &v, sizeof(bits));
	PutU32(out, bits);
}

uint16_t GetU16(const uint8_t* p)
{
	return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

uint32_t GetU32(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

float GetF32(const uint8_t* p)
{
	const uint32_t bits = GetU32(p);
	float v = 0.0f;
	std::memcpy(&v, &bits, sizeof(v));
	return v;
}

} // namespace

uint32_t Crc32(const uint8_t* data, size_t size)
{
	uint32_t crc = 0xFFFFFFFFu;
	for (size_t i = 0; i < size; ++i)
	{
		crc ^= (uint32_t)data[i];
		for (int b = 0; b < 8; ++b)
		{
			const uint32_t mask = 0u - (crc & 1u);
			crc = (crc >> 1) ^ (0xEDB88320u & mask);
		}
	}
	return ~crc;
}

bool Write(const Floorplan& plan, std::vector<uint8_t>& out, std::string& err, uint32_t version)
{
	if (version != kVersionV1 && version != kVersion)
	{
		err = "dfmap: unsupported write version";
		return false;
	}
	if (plan.floors.size() > kMaxFloors || plan.verts.size() > kMaxVerts ||
		plan.tris.size() > kMaxTris || plan.edges.size() > kMaxEdges ||
		plan.markers.size() > kMaxMarkers)
	{
		err = "dfmap: floorplan exceeds format limits";
		return false;
	}

	const uint32_t numVerts = (uint32_t)plan.verts.size();
	for (const Tri& t : plan.tris)
	{
		if (t.i0 >= numVerts || t.i1 >= numVerts || t.i2 >= numVerts)
		{
			err = "dfmap: triangle index out of bounds";
			return false;
		}
	}
	for (const Edge& e : plan.edges)
	{
		if (e.v0 >= numVerts || e.v1 >= numVerts)
		{
			err = "dfmap: edge index out of bounds";
			return false;
		}
	}

	const size_t vertBytes = (version == kVersionV1) ? 8u : 12u;
	const size_t payloadBytes =
		plan.floors.size() * 12u +
		plan.verts.size() * vertBytes +
		plan.tris.size() * 20u +
		plan.edges.size() * 16u +
		plan.markers.size() * 52u;

	out.clear();
	out.reserve(kHeaderSize + payloadBytes);

	// Header (56 bytes; CRC patched after payload is written).
	PutU32(out, kMagic);
	PutU32(out, version);
	for (int i = 0; i < 3; ++i)
		PutF32(out, plan.boundsMin[i]);
	for (int i = 0; i < 3; ++i)
		PutF32(out, plan.boundsMax[i]);
	PutU32(out, (uint32_t)plan.floors.size());
	PutU32(out, (uint32_t)plan.verts.size());
	PutU32(out, (uint32_t)plan.tris.size());
	PutU32(out, (uint32_t)plan.edges.size());
	PutU32(out, (uint32_t)plan.markers.size());
	PutU32(out, 0u); // CRC placeholder

	for (const Floor& f : plan.floors)
	{
		PutF32(out, f.minZ);
		PutF32(out, f.maxZ);
		PutF32(out, f.meanZ);
	}
	for (const Vertex& v : plan.verts)
	{
		PutF32(out, v.x);
		PutF32(out, v.y);
		if (version != kVersionV1)
			PutF32(out, v.z);
	}
	for (const Tri& t : plan.tris)
	{
		PutU32(out, t.i0);
		PutU32(out, t.i1);
		PutU32(out, t.i2);
		PutU16(out, (uint16_t)t.floorIdx);
		PutU16(out, 0u);
		PutU32(out, (uint32_t)t.cluster);
	}
	for (const Edge& e : plan.edges)
	{
		PutU32(out, e.v0);
		PutU32(out, e.v1);
		PutU16(out, (uint16_t)e.floorIdx);
		PutU16(out, e.flags);
		PutU32(out, (uint32_t)e.cluster);
	}
	for (const Marker& m : plan.markers)
	{
		PutF32(out, m.x);
		PutF32(out, m.y);
		PutF32(out, m.z);
		out.push_back((uint8_t)m.kind);
		out.push_back(0u);
		PutU16(out, (uint16_t)m.floorIdx);
		PutU32(out, (uint32_t)m.cluster);
		for (int i = 0; i < 32; ++i)
			out.push_back((uint8_t)m.label[i]);
	}

	const uint32_t crc = (out.size() > kHeaderSize)
		? Crc32(out.data() + kHeaderSize, out.size() - kHeaderSize)
		: Crc32(nullptr, 0);
	out[52] = (uint8_t)(crc & 0xFFu);
	out[53] = (uint8_t)((crc >> 8) & 0xFFu);
	out[54] = (uint8_t)((crc >> 16) & 0xFFu);
	out[55] = (uint8_t)((crc >> 24) & 0xFFu);
	return true;
}

bool Read(const uint8_t* data, size_t size, Floorplan& outPlan, std::string& err)
{
	if (!data || size < kHeaderSize)
	{
		err = "dfmap: truncated header";
		return false;
	}

	const uint32_t magic = GetU32(data + 0);
	const uint32_t version = GetU32(data + 4);
	if (magic != kMagic)
	{
		err = "dfmap: bad magic";
		return false;
	}
	if (version != kVersionV1 && version != kVersion)
	{
		err = "dfmap: unsupported version";
		return false;
	}

	Floorplan plan;
	for (int i = 0; i < 3; ++i)
		plan.boundsMin[i] = GetF32(data + 8 + i * 4);
	for (int i = 0; i < 3; ++i)
		plan.boundsMax[i] = GetF32(data + 20 + i * 4);

	const uint32_t numFloors = GetU32(data + 32);
	const uint32_t numVerts = GetU32(data + 36);
	const uint32_t numTris = GetU32(data + 40);
	const uint32_t numEdges = GetU32(data + 44);
	const uint32_t numMarkers = GetU32(data + 48);
	const uint32_t storedCrc = GetU32(data + 52);

	if (numFloors > kMaxFloors || numVerts > kMaxVerts || numTris > kMaxTris ||
		numEdges > kMaxEdges || numMarkers > kMaxMarkers)
	{
		err = "dfmap: header counts exceed limits";
		return false;
	}

	const size_t vertBytes = (version == kVersionV1) ? 8u : 12u;
	const size_t expectedPayload =
		(size_t)numFloors * 12u +
		(size_t)numVerts * vertBytes +
		(size_t)numTris * 20u +
		(size_t)numEdges * 16u +
		(size_t)numMarkers * 52u;
	if (size != kHeaderSize + expectedPayload)
	{
		err = "dfmap: size mismatch";
		return false;
	}

	const uint32_t actualCrc = Crc32(data + kHeaderSize, expectedPayload);
	if (actualCrc != storedCrc)
	{
		err = "dfmap: CRC mismatch";
		return false;
	}

	const uint8_t* p = data + kHeaderSize;
	plan.floors.resize(numFloors);
	for (uint32_t i = 0; i < numFloors; ++i)
	{
		plan.floors[i].minZ = GetF32(p + 0);
		plan.floors[i].maxZ = GetF32(p + 4);
		plan.floors[i].meanZ = GetF32(p + 8);
		p += 12;
	}

	plan.verts.resize(numVerts);
	for (uint32_t i = 0; i < numVerts; ++i)
	{
		plan.verts[i].x = GetF32(p + 0);
		plan.verts[i].y = GetF32(p + 4);
		plan.verts[i].z = (version == kVersionV1) ? 0.0f : GetF32(p + 8);
		p += vertBytes;
	}

	plan.tris.resize(numTris);
	for (uint32_t i = 0; i < numTris; ++i)
	{
		Tri& t = plan.tris[i];
		t.i0 = GetU32(p + 0);
		t.i1 = GetU32(p + 4);
		t.i2 = GetU32(p + 8);
		t.floorIdx = (int16_t)GetU16(p + 12);
		t.cluster = (int32_t)GetU32(p + 16);
		if (t.i0 >= numVerts || t.i1 >= numVerts || t.i2 >= numVerts)
		{
			err = "dfmap: triangle vertex index out of bounds";
			return false;
		}
		p += 20;
	}

	plan.edges.resize(numEdges);
	for (uint32_t i = 0; i < numEdges; ++i)
	{
		Edge& e = plan.edges[i];
		e.v0 = GetU32(p + 0);
		e.v1 = GetU32(p + 4);
		e.floorIdx = (int16_t)GetU16(p + 8);
		e.flags = GetU16(p + 10);
		e.cluster = (int32_t)GetU32(p + 12);
		if (e.v0 >= numVerts || e.v1 >= numVerts)
		{
			err = "dfmap: edge vertex index out of bounds";
			return false;
		}
		p += 16;
	}

	plan.markers.resize(numMarkers);
	for (uint32_t i = 0; i < numMarkers; ++i)
	{
		Marker& m = plan.markers[i];
		m.x = GetF32(p + 0);
		m.y = GetF32(p + 4);
		m.z = GetF32(p + 8);
		m.kind = (MarkerKind)p[12];
		m.floorIdx = (int16_t)GetU16(p + 14);
		m.cluster = (int32_t)GetU32(p + 16);
		std::memcpy(m.label, p + 20, 32);
		m.label[31] = '\0';
		p += 52;
	}

	outPlan = std::move(plan);
	return true;
}

bool WriteFile(const std::string& path, const Floorplan& plan, std::string& err, uint32_t version)
{
	std::vector<uint8_t> bytes;
	if (!Write(plan, bytes, err, version))
		return false;
	std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
	if (!ofs)
	{
		err = "dfmap: cannot open for writing: " + path;
		return false;
	}
	ofs.write((const char*)bytes.data(), (std::streamsize)bytes.size());
	if (!ofs.good())
	{
		err = "dfmap: write failed: " + path;
		return false;
	}
	return true;
}

bool ReadFile(const std::string& path, Floorplan& outPlan, std::string& err)
{
	std::ifstream ifs(path, std::ios::binary | std::ios::ate);
	if (!ifs)
	{
		err = "dfmap: cannot open for reading: " + path;
		return false;
	}
	const std::streamoff sz = ifs.tellg();
	if (sz < 0)
	{
		err = "dfmap: cannot stat file: " + path;
		return false;
	}
	ifs.seekg(0, std::ios::beg);
	std::vector<uint8_t> bytes((size_t)sz);
	if (sz > 0)
	{
		ifs.read((char*)bytes.data(), sz);
		if (!ifs.good())
		{
			err = "dfmap: read failed: " + path;
			return false;
		}
	}
	return Read(bytes.data(), bytes.size(), outPlan, err);
}

} // namespace dfmap
