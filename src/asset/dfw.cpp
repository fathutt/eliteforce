/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfw.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <mutex>
#include <utility>

namespace dfw
{

namespace
{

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
	void I16(int16_t v) { U16((uint16_t)v); }
	void U32(uint32_t v)
	{
		buf.push_back((uint8_t)(v & 0xFFu));
		buf.push_back((uint8_t)((v >> 8) & 0xFFu));
		buf.push_back((uint8_t)((v >> 16) & 0xFFu));
		buf.push_back((uint8_t)((v >> 24) & 0xFFu));
	}
	void I32(int32_t v) { U32((uint32_t)v); }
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
	void F32Array(const float* p, size_t n)
	{
		for (size_t i = 0; i < n; ++i)
			F32(p[i]);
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
	bool String(const std::string& s, std::string& err)
	{
		if (s.size() > kMaxStringBytes)
		{
			err = "DFW string exceeds maximum length";
			return false;
		}
		U16((uint16_t)s.size());
		Bytes(s.data(), s.size());
		Pad4();
		return true;
	}
	void Bvh(const std::vector<BvhNode>& nodes, const std::vector<uint32_t>& order)
	{
		U32((uint32_t)nodes.size());
		for (const auto& n : nodes)
		{
			F32Array(n.mins, 3);
			F32Array(n.maxs, 3);
			I32(n.left);
			I32(n.right);
		}
		U32((uint32_t)order.size());
		for (uint32_t idx : order)
			U32(idx);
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
	bool I16(int16_t& out)
	{
		uint16_t u = 0;
		if (!U16(u))
			return false;
		out = (int16_t)u;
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
	bool I32(int32_t& out)
	{
		uint32_t u = 0;
		if (!U32(u))
			return false;
		out = (int32_t)u;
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
	bool F32Array(float* dst, size_t n)
	{
		if (Remaining() < n * 4)
			return false;
		for (size_t i = 0; i < n; ++i)
		{
			uint32_t bits = (uint32_t)data[pos] | ((uint32_t)data[pos + 1] << 8) |
							((uint32_t)data[pos + 2] << 16) | ((uint32_t)data[pos + 3] << 24);
			pos += 4;
			std::memcpy(&dst[i], &bits, sizeof(float));
		}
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
	bool SkipPad4()
	{
		size_t rem = pos & 3u;
		if (rem != 0)
		{
			size_t pad = 4 - rem;
			if (Remaining() < pad)
				return false;
			pos += pad;
		}
		return true;
	}
	bool String(std::string& out)
	{
		uint16_t len = 0;
		if (!U16(len) || len > kMaxStringBytes || Remaining() < len)
			return false;
		out.assign(reinterpret_cast<const char*>(data + pos), len);
		pos += len;
		return SkipPad4();
	}
	bool Bvh(std::vector<BvhNode>& nodes, std::vector<uint32_t>& order, uint32_t maxItemCount, std::string& err)
	{
		uint32_t nodeCount = 0;
		if (!U32(nodeCount) || nodeCount > kMaxBvhNodes)
		{
			err = "DFW BVH node count out of bounds";
			return false;
		}
		if (Remaining() < (size_t)nodeCount * 32)
		{
			err = "DFW BVH nodes truncated";
			return false;
		}
		nodes.resize(nodeCount);
		for (uint32_t i = 0; i < nodeCount; ++i)
		{
			if (!F32Array(nodes[i].mins, 3) || !F32Array(nodes[i].maxs, 3) || !I32(nodes[i].left) ||
				!I32(nodes[i].right))
			{
				err = "DFW BVH node truncated";
				return false;
			}
		}
		uint32_t orderCount = 0;
		if (!U32(orderCount) || orderCount > kMaxBvhNodes || Remaining() < (size_t)orderCount * 4)
		{
			err = "DFW BVH order truncated or out of bounds";
			return false;
		}
		order.resize(orderCount);
		for (uint32_t i = 0; i < orderCount; ++i)
		{
			if (!U32(order[i]) || maxItemCount == 0 || order[i] >= maxItemCount)
			{
				err = "DFW BVH order item index out of range";
				return false;
			}
		}
		// Validate node links and leaf spans.
		for (uint32_t i = 0; i < nodeCount; ++i)
		{
			const BvhNode& n = nodes[i];
			if (n.left < 0)
			{
				uint32_t first = (uint32_t)(~n.left);
				uint32_t count = (uint32_t)n.right;
				if (n.right < 0 || first > orderCount || count > orderCount - first)
				{
					err = "DFW BVH leaf range out of bounds";
					return false;
				}
			}
			else
			{
				if ((uint32_t)n.left >= nodeCount || n.right < 0 || (uint32_t)n.right >= nodeCount ||
					(uint32_t)n.left <= i || (uint32_t)n.right <= i)
				{
					err = "DFW BVH child index invalid or cyclic";
					return false;
				}
			}
		}
		return true;
	}
};

constexpr uint64_t kFnvOffset = 14695981039346656037ull;
constexpr uint64_t kFnvPrime  = 1099511628211ull;

inline void HashBytes(uint64_t& h, const void* p, size_t n)
{
	const auto* b = static_cast<const uint8_t*>(p);
	for (size_t i = 0; i < n; ++i)
	{
		h ^= b[i];
		h *= kFnvPrime;
	}
}

inline void HashU32(uint64_t& h, uint32_t v)
{
	uint8_t b[4] = {
		(uint8_t)(v & 0xFFu),
		(uint8_t)((v >> 8) & 0xFFu),
		(uint8_t)((v >> 16) & 0xFFu),
		(uint8_t)((v >> 24) & 0xFFu),
	};
	HashBytes(h, b, 4);
}

inline void HashF32(uint64_t& h, float v)
{
	if (v == 0.0f)
		v = 0.0f; // canonicalize -0.0f
	uint32_t bits = 0;
	std::memcpy(&bits, &v, sizeof(bits));
	HashU32(h, bits);
}

struct ChunkEntry
{
	uint32_t id = 0;
	std::vector<uint8_t> payload;
};

int32_t BuildBvhRecursive(std::vector<BvhItemBounds>& work,
						  uint32_t begin,
						  uint32_t end,
						  uint32_t maxLeafItems,
						  std::vector<BvhNode>& outNodes,
						  std::vector<uint32_t>& outOrder)
{
	const int32_t nodeIdx = (int32_t)outNodes.size();
	outNodes.emplace_back();

	float bMin[3] = { std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
					  std::numeric_limits<float>::max() };
	float bMax[3] = { -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
					  -std::numeric_limits<float>::max() };
	float cMin[3] = { std::numeric_limits<float>::max(), std::numeric_limits<float>::max(),
					  std::numeric_limits<float>::max() };
	float cMax[3] = { -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
					  -std::numeric_limits<float>::max() };

	for (uint32_t i = begin; i < end; ++i)
	{
		for (int a = 0; a < 3; ++a)
		{
			bMin[a] = std::min(bMin[a], work[i].mins[a]);
			bMax[a] = std::max(bMax[a], work[i].maxs[a]);
			const float c = 0.5f * (work[i].mins[a] + work[i].maxs[a]);
			cMin[a] = std::min(cMin[a], c);
			cMax[a] = std::max(cMax[a], c);
		}
	}

	const uint32_t count = end - begin;
	if (count <= maxLeafItems)
	{
		const uint32_t first = (uint32_t)outOrder.size();
		for (uint32_t i = begin; i < end; ++i)
			outOrder.push_back(work[i].itemIndex);
		BvhNode& node = outNodes[(size_t)nodeIdx];
		std::memcpy(node.mins, bMin, sizeof(bMin));
		std::memcpy(node.maxs, bMax, sizeof(bMax));
		node.left = ~(int32_t)first;
		node.right = (int32_t)count;
		return nodeIdx;
	}

	int axis = 0;
	float bestExtent = cMax[0] - cMin[0];
	for (int a = 1; a < 3; ++a)
	{
		const float ext = cMax[a] - cMin[a];
		if (ext > bestExtent)
		{
			bestExtent = ext;
			axis = a;
		}
	}

	uint32_t mid = begin + count / 2;
	if (bestExtent > 1e-6f)
	{
		const float split = 0.5f * (cMin[axis] + cMax[axis]);
		auto it = std::partition(work.begin() + begin, work.begin() + end, [axis, split](const BvhItemBounds& item) {
			return 0.5f * (item.mins[axis] + item.maxs[axis]) < split;
		});
		mid = (uint32_t)(it - work.begin());
		if (mid == begin || mid == end)
		{
			mid = begin + count / 2;
			std::nth_element(work.begin() + begin, work.begin() + mid, work.begin() + end,
							 [axis](const BvhItemBounds& a, const BvhItemBounds& b) {
								 return (a.mins[axis] + a.maxs[axis]) < (b.mins[axis] + b.maxs[axis]);
							 });
		}
	}

	const int32_t leftIdx = BuildBvhRecursive(work, begin, mid, maxLeafItems, outNodes, outOrder);
	const int32_t rightIdx = BuildBvhRecursive(work, mid, end, maxLeafItems, outNodes, outOrder);

	BvhNode& node = outNodes[(size_t)nodeIdx];
	std::memcpy(node.mins, bMin, sizeof(bMin));
	std::memcpy(node.maxs, bMax, sizeof(bMax));
	node.left = leftIdx;
	node.right = rightIdx;
	return nodeIdx;
}

inline bool BoxesOverlap(const float aMin[3], const float aMax[3], const float bMin[3], const float bMax[3])
{
	return aMin[0] <= bMax[0] && aMax[0] >= bMin[0] && aMin[1] <= bMax[1] && aMax[1] >= bMin[1] &&
		   aMin[2] <= bMax[2] && aMax[2] >= bMin[2];
}

std::string ToLowerAscii(const std::string& s)
{
	std::string out;
	out.reserve(s.size());
	for (char c : s)
		out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
	return out;
}

bool EqIgnoreCase(const std::string& a, const char* b)
{
	const size_t n = std::strlen(b);
	if (a.size() != n)
		return false;
	for (size_t i = 0; i < n; ++i)
	{
		if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
			return false;
	}
	return true;
}

bool TryParseSubmodelStar(const std::string& val, int32_t& outIdx)
{
	if (val.size() < 2 || val[0] != '*')
		return false;
	for (size_t i = 1; i < val.size(); ++i)
	{
		if (!std::isdigit(static_cast<unsigned char>(val[i])))
			return false;
	}
	char* endPtr = nullptr;
	const long n = std::strtol(val.c_str() + 1, &endPtr, 10);
	if (!endPtr || *endPtr != '\0' || n <= 0 || n > 1000000L)
		return false;
	outIdx = static_cast<int32_t>(n);
	return true;
}

bool TryParseStrictInt(const std::string& val, int32_t& outInt)
{
	if (val.empty())
		return false;
	const char* p = val.c_str();
	while (*p == ' ' || *p == '\t')
		++p;
	if (*p == '\0')
		return false;
	char* endPtr = nullptr;
	const long v = std::strtol(p, &endPtr, 10);
	if (!endPtr || endPtr == p)
		return false;
	while (*endPtr == ' ' || *endPtr == '\t')
		++endPtr;
	if (*endPtr != '\0')
		return false;
	if (v < std::numeric_limits<int32_t>::min() || v > std::numeric_limits<int32_t>::max())
		return false;
	outInt = static_cast<int32_t>(v);
	return true;
}

bool TryParseStrictFloat(const std::string& val, float& outFloat)
{
	if (val.empty())
		return false;
	const char* p = val.c_str();
	while (*p == ' ' || *p == '\t')
		++p;
	if (*p == '\0')
		return false;
	char* endPtr = nullptr;
	const float v = std::strtof(p, &endPtr);
	if (!endPtr || endPtr == p || !std::isfinite(v))
		return false;
	while (*endPtr == ' ' || *endPtr == '\t')
		++endPtr;
	if (*endPtr != '\0')
		return false;
	outFloat = v;
	return true;
}

bool TryParseFloatTuple(const std::string& val, float* outVals, int count)
{
	const char* p = val.c_str();
	for (int i = 0; i < count; ++i)
	{
		while (*p == ' ' || *p == '\t')
			++p;
		if (*p == '\0')
			return false;
		char* endPtr = nullptr;
		const float v = std::strtof(p, &endPtr);
		if (!endPtr || endPtr == p || !std::isfinite(v))
			return false;
		outVals[i] = v;
		p = endPtr;
	}
	while (*p == ' ' || *p == '\t')
		++p;
	return (*p == '\0');
}

bool IsVec4Key(const std::string& key)
{
	return EqIgnoreCase(key, "startRGBA") || EqIgnoreCase(key, "finalRGBA");
}

bool IsVec3Key(const std::string& key)
{
	return EqIgnoreCase(key, "origin") || EqIgnoreCase(key, "mins") || EqIgnoreCase(key, "maxs") ||
		   EqIgnoreCase(key, "angles") || EqIgnoreCase(key, "modelAngles") || EqIgnoreCase(key, "_color") ||
		   EqIgnoreCase(key, "gridsize");
}

bool IsIntKey(const std::string& key)
{
	return EqIgnoreCase(key, "spawnflags") || EqIgnoreCase(key, "health") || EqIgnoreCase(key, "count") ||
		   EqIgnoreCase(key, "bounceCount") || EqIgnoreCase(key, "dmg") || EqIgnoreCase(key, "material") ||
		   EqIgnoreCase(key, "sounds") || EqIgnoreCase(key, "endFrame") || EqIgnoreCase(key, "alt_fire") ||
		   EqIgnoreCase(key, "loopAnim") || EqIgnoreCase(key, "splashDamage") || EqIgnoreCase(key, "splashRadius") ||
		   EqIgnoreCase(key, "delay") || EqIgnoreCase(key, "delayscripttime") || EqIgnoreCase(key, "notsingle") ||
		   EqIgnoreCase(key, "clearstats") || EqIgnoreCase(key, "breath") || EqIgnoreCase(key, "region") ||
		   EqIgnoreCase(key, "distancecull");
}

bool IsFloatKey(const std::string& key)
{
	return EqIgnoreCase(key, "speed") || EqIgnoreCase(key, "wait") || EqIgnoreCase(key, "random") ||
		   EqIgnoreCase(key, "radius") || EqIgnoreCase(key, "angle") || EqIgnoreCase(key, "mass") ||
		   EqIgnoreCase(key, "lip") || EqIgnoreCase(key, "height") || EqIgnoreCase(key, "zoffset") ||
		   EqIgnoreCase(key, "gravity");
}

EntityProp MakeTypedEntityProp(const std::string& key, const std::string& rawVal)
{
	EntityProp p;
	p.key = key;
	if (IsVec4Key(key))
	{
		float v[4] = {};
		if (TryParseFloatTuple(rawVal, v, 4))
		{
			p.type = EntityPropType::Vec4;
			std::memcpy(p.vecVal, v, sizeof(v));
			return p;
		}
	}
	else if (IsVec3Key(key))
	{
		float v[3] = {};
		if (TryParseFloatTuple(rawVal, v, 3))
		{
			p.type = EntityPropType::Vec3;
			p.vecVal[0] = v[0];
			p.vecVal[1] = v[1];
			p.vecVal[2] = v[2];
			return p;
		}
	}
	else if (IsIntKey(key))
	{
		int32_t iv = 0;
		if (TryParseStrictInt(rawVal, iv))
		{
			p.type = EntityPropType::Int;
			p.intVal = iv;
			return p;
		}
	}
	else if (IsFloatKey(key))
	{
		float fv = 0.0f;
		if (TryParseStrictFloat(rawVal, fv))
		{
			p.type = EntityPropType::Float;
			p.vecVal[0] = fv;
			return p;
		}
	}
	p.type = EntityPropType::String;
	p.strVal = rawVal;
	return p;
}

std::string FormatFloatClean(float v)
{
	if (v == 0.0f)
		return "0";
	char buf[64];
	std::snprintf(buf, sizeof(buf), "%.6g", (double)v);
	return std::string(buf);
}

} // namespace

std::string CanonicalizePath(const std::string& raw)
{
	if (raw.empty())
		return {};
	std::string s = ToLowerAscii(raw);
	for (char& c : s)
	{
		if (c == '\\')
			c = '/';
	}
	while (s.size() >= 2 && s[0] == '.' && s[1] == '/')
		s.erase(0, 2);
	while (!s.empty() && s[0] == '/')
		s.erase(0, 1);
	// Collapse duplicate slashes.
	std::string collapsed;
	collapsed.reserve(s.size());
	bool prevSlash = false;
	for (char c : s)
	{
		if (c == '/')
		{
			if (!prevSlash)
				collapsed.push_back(c);
			prevSlash = true;
		}
		else
		{
			collapsed.push_back(c);
			prevSlash = false;
		}
	}
	s.swap(collapsed);

	const size_t slash = s.find('/');
	if (slash == std::string::npos)
		return s;

	const std::string top = s.substr(0, slash);
	const std::string rest = s.substr(slash);

	static constexpr struct
	{
		const char* plural;
		const char* singular;
	} kMap[] = {
		{ "models",   "model" },
		{ "textures", "texture" },
		{ "effects",  "effect" },
		{ "scripts",  "script" },
		{ "powerups", "powerup" },
		{ "sprites",  "sprite" },
		{ "maps",     "level" },
		{ "shaders",  "material" },
		{ "strings",  "text" },
		{ "strip",    "text" },
		{ "ext_data", "template" },
		{ "sounds",   "sound" },
		{ "fonts",    "font" },
	};

	for (const auto& entry : kMap)
	{
		if (top == entry.plural)
			return std::string(entry.singular) + rest;
	}
	return s;
}

bool IsEditorOnlyEntityKey(const std::string& rawKey)
{
	return EqIgnoreCase(rawKey, "autobound") || EqIgnoreCase(rawKey, "groupname");
}

std::string CanonicalizeEntityKey(const std::string& rawKey)
{
	// Preserve EF1/EF2 entity keys verbatim (no Jedi Academy G_Spawn aliasing).
	return rawKey;
}

bool ParseLegacyEntitiesText(const std::string& text, std::vector<Entity>& outEntities)
{
	outEntities.clear();
	size_t pos = 0;
	const size_t n = text.size();

	auto skipWsAndComments = [&]() {
		while (pos < n)
		{
			const unsigned char c = static_cast<unsigned char>(text[pos]);
			if (c <= ' ')
			{
				++pos;
				continue;
			}
			if (c == '/' && pos + 1 < n && text[pos + 1] == '/')
			{
				pos += 2;
				while (pos < n && text[pos] != '\n')
					++pos;
				continue;
			}
			break;
		}
	};

	auto readQuoted = [&](std::string& outTok) -> bool {
		skipWsAndComments();
		if (pos >= n || text[pos] != '"')
			return false;
		++pos;
		outTok.clear();
		while (pos < n && text[pos] != '"')
			outTok.push_back(text[pos++]);
		if (pos >= n || text[pos] != '"')
			return false;
		++pos;
		return true;
	};

	while (true)
	{
		skipWsAndComments();
		if (pos >= n)
			break;
		if (text[pos] != '{')
			return false;
		++pos;

		Entity ent;
		std::vector<std::pair<std::string, std::string>> rawPairs;
		while (true)
		{
			skipWsAndComments();
			if (pos >= n)
				return false;
			if (text[pos] == '}')
			{
				++pos;
				break;
			}
			std::string k, v;
			if (!readQuoted(k) || !readQuoted(v))
				return false;
			rawPairs.emplace_back(std::move(k), std::move(v));
		}

		for (const auto& kv : rawPairs)
		{
			if (IsEditorOnlyEntityKey(kv.first))
				continue;
			if (EqIgnoreCase(kv.first, "classname"))
			{
				ent.classname = kv.second;
				continue;
			}
			if (EqIgnoreCase(kv.first, "model"))
			{
				int32_t subIdx = -1;
				if (TryParseSubmodelStar(kv.second, subIdx))
				{
					ent.submodelIdx = subIdx;
					continue;
				}
			}
			if (EqIgnoreCase(kv.first, "submodel"))
			{
				int32_t subIdx = -1;
				if (TryParseStrictInt(kv.second, subIdx) && subIdx >= 1)
				{
					ent.submodelIdx = subIdx;
					continue;
				}
			}

			ent.props.push_back(MakeTypedEntityProp(kv.first, kv.second));
		}

		if (outEntities.size() >= kMaxEntities)
			return false;
		outEntities.push_back(std::move(ent));
	}

	return true;
}

std::string FormatEntityPropValue(const EntityProp& prop)
{
	switch (prop.type)
	{
	case EntityPropType::String:
		return prop.strVal;
	case EntityPropType::Int:
		return std::to_string(prop.intVal);
	case EntityPropType::Float:
		return FormatFloatClean(prop.vecVal[0]);
	case EntityPropType::Vec3:
		return FormatFloatClean(prop.vecVal[0]) + " " + FormatFloatClean(prop.vecVal[1]) + " " +
			   FormatFloatClean(prop.vecVal[2]);
	case EntityPropType::Vec4:
		return FormatFloatClean(prop.vecVal[0]) + " " + FormatFloatClean(prop.vecVal[1]) + " " +
			   FormatFloatClean(prop.vecVal[2]) + " " + FormatFloatClean(prop.vecVal[3]);
	case EntityPropType::Bool:
		return prop.boolVal ? "1" : "0";
	}
	return {};
}

std::string FormatEntitiesToText(const std::vector<Entity>& entities)
{
	std::string out;
	out.reserve(entities.size() * 96);
	for (const auto& e : entities)
	{
		out += "{\n";
		if (!e.classname.empty())
		{
			out += "\"classname\" \"";
			out += e.classname;
			out += "\"\n";
		}
		if (e.submodelIdx >= 1)
		{
			out += "\"submodel\" \"";
			out += std::to_string(e.submodelIdx);
			out += "\"\n";
		}
		for (const auto& p : e.props)
		{
			out += "\"";
			out += p.key;
			out += "\" \"";
			out += FormatEntityPropValue(p);
			out += "\"\n";
		}
		out += "}\n";
	}
	return out;
}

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

uint64_t ComputeGeometryHash(const World& world)
{
	uint64_t h = kFnvOffset;
	HashU32(h, (uint32_t)world.materials.size());
	for (const auto& m : world.materials)
	{
		HashU32(h, (uint32_t)m.name.size());
		HashBytes(h, m.name.data(), m.name.size());
	}
	HashU32(h, (uint32_t)world.clusters.size());
	for (const auto& c : world.clusters)
	{
		HashU32(h, c.modelIdx);
		HashU32(h, c.materialIdx);
		HashU32(h, c.attrBits);
		HashU32(h, c.VertexCount());
		for (float v : c.positions)
			HashF32(h, v);
		for (float v : c.normals)
			HashF32(h, v);
		for (float v : c.uv0)
			HashF32(h, v);
		if (c.attrBits & kAttrUv1)
		{
			for (float v : c.uv1)
				HashF32(h, v);
		}
		if (c.attrBits & kAttrUv2)
		{
			for (float v : c.uv2)
				HashF32(h, v);
		}
		if (!c.lods.empty())
		{
			HashU32(h, (uint32_t)c.lods[0].indices.size());
			for (uint32_t idx : c.lods[0].indices)
				HashU32(h, idx);
		}
	}
	return h;
}

void BuildBvh(const std::vector<BvhItemBounds>& items,
			  std::vector<BvhNode>& outNodes,
			  std::vector<uint32_t>& outOrder,
			  uint32_t maxLeafItems)
{
	outNodes.clear();
	outOrder.clear();
	if (items.empty())
		return;
	if (maxLeafItems == 0)
		maxLeafItems = 1;
	std::vector<BvhItemBounds> work = items;
	outNodes.reserve(items.size() * 2);
	outOrder.reserve(items.size());
	BuildBvhRecursive(work, 0, (uint32_t)work.size(), maxLeafItems, outNodes, outOrder);
}

void QueryBvhBox(const std::vector<BvhNode>& nodes,
				 const std::vector<uint32_t>& order,
				 const float qMins[3],
				 const float qMaxs[3],
				 std::vector<uint32_t>& outItems)
{
	if (nodes.empty())
		return;
	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0;
	while (sp > 0)
	{
		const BvhNode& node = nodes[stack[--sp]];
		if (!BoxesOverlap(node.mins, node.maxs, qMins, qMaxs))
			continue;
		if (node.left < 0)
		{
			const uint32_t first = (uint32_t)(~node.left);
			const uint32_t count = (uint32_t)node.right;
			for (uint32_t i = 0; i < count; ++i)
				outItems.push_back(order[first + i]);
		}
		else
		{
			if (sp + 2 <= 128)
			{
				stack[sp++] = (uint32_t)node.right;
				stack[sp++] = (uint32_t)node.left;
			}
		}
	}
}

bool WriteBytes(const World& world, std::vector<uint8_t>& out, std::string& err)
{
	out.clear();
	err.clear();

	if (world.materials.size() > kMaxMaterials || world.models.size() > kMaxModels ||
		world.regions.size() > kMaxRegions || world.clusters.size() > kMaxClusters ||
		world.fogs.size() > kMaxFogs || world.flares.size() > kMaxFlares ||
		world.lights.size() > kMaxLights || world.entities.size() > kMaxEntitiesBytes)
	{
		err = "DFW world exceeds container ceilings";
		return false;
	}

	std::vector<ChunkEntry> chunks;

	// INFO
	{
		Writer w;
		w.F32(world.info.metresPerUnit);
		w.U8(world.info.upAxis);
		w.U8(world.info.forwardAxis);
		w.U8(world.info.rightAxis);
		w.U8(world.info.flags);
		w.U32(world.info.compilerVersion);
		w.U32(world.info.navChecksum);
		w.U64(world.info.sourceHash);
		w.U64(world.info.geometryHash);
		w.F32Array(world.info.boundsMin, 3);
		w.F32Array(world.info.boundsMax, 3);
		w.F32(world.info.distanceCull);
		w.F32Array(world.info.gridSize, 3);
		chunks.push_back({ kChunkInfo, std::move(w.buf) });
	}

	// MATS
	{
		Writer w;
		w.U32((uint32_t)world.materials.size());
		for (const auto& m : world.materials)
		{
			if ((m.surfaceFlags & ~kSurfKnownMask) != 0 || (m.contentFlags & ~kContentKnownMask) != 0)
			{
				err = "DFW material has unknown surface or content flag bits";
				return false;
			}
			if (!w.String(CanonicalizePath(m.name), err))
				return false;
			w.U32(m.surfaceFlags);
			w.U32(m.contentFlags);
		}
		chunks.push_back({ kChunkMats, std::move(w.buf) });
	}

	// MODL
	{
		Writer w;
		w.U32((uint32_t)world.models.size());
		for (const auto& m : world.models)
		{
			if ((m.contents & ~kContentKnownMask) != 0)
			{
				err = "DFW model has unknown content flag bits";
				return false;
			}
			w.F32Array(m.mins, 3);
			w.F32Array(m.maxs, 3);
			w.U32(m.firstCluster);
			w.U32(m.clusterCount);
			w.U32(m.firstBrush);
			w.U32(m.brushCount);
			w.U32(m.firstColMesh);
			w.U32(m.colMeshCount);
			w.U32(m.contents);
		}
		chunks.push_back({ kChunkModl, std::move(w.buf) });
	}

	// REGN
	if (!world.regions.empty())
	{
		Writer w;
		w.U32((uint32_t)world.regions.size());
		for (const auto& r : world.regions)
		{
			if (!w.String(r.name, err))
				return false;
			w.F32Array(r.mins, 3);
			w.F32Array(r.maxs, 3);
			w.U32(r.firstCluster);
			w.U32(r.clusterCount);
			w.U32(r.firstArea);
			w.U32(r.areaCount);
			w.U32(r.flags);
		}
		chunks.push_back({ kChunkRegn, std::move(w.buf) });
	}

	// AREA
	if (world.areas.areaCount > 0 || !world.areas.cells.empty())
	{
		Writer w;
		w.U32(world.areas.areaCount);
		w.U32((uint32_t)world.areas.cells.size());
		for (const auto& c : world.areas.cells)
		{
			w.F32Array(c.mins, 3);
			w.F32Array(c.maxs, 3);
			w.I32(c.area);
			w.I32(c.cluster);
		}
		w.Bvh(world.areas.bvh, world.areas.cellOrder);
		chunks.push_back({ kChunkArea, std::move(w.buf) });
	}

	// VIS_
	if (world.vis.numClusters > 0 && world.vis.rowBytes > 0)
	{
		const size_t expected = (size_t)world.vis.numClusters * (size_t)world.vis.rowBytes;
		if (world.vis.bits.size() != expected || expected > kMaxVisBytes)
		{
			err = "DFW VIS_ bitset size mismatch";
			return false;
		}
		Writer w;
		w.U32(world.vis.numClusters);
		w.U32(world.vis.rowBytes);
		w.Bytes(world.vis.bits.data(), world.vis.bits.size());
		chunks.push_back({ kChunkVis, std::move(w.buf) });
	}

	// CLST + GEOM
	if (!world.clusters.empty())
	{
		Writer wClst;
		Writer wGeom;
		wClst.U32((uint32_t)world.clusters.size());
		wGeom.U32((uint32_t)world.clusters.size());

		for (size_t ci = 0; ci < world.clusters.size(); ++ci)
		{
			const Cluster& c = world.clusters[ci];
			if ((c.attrBits & ~kAttrKnownMask) != 0)
			{
				err = "DFW cluster has unknown attribute bits";
				return false;
			}
			if ((c.surfaceFlags & ~kSurfKnownMask) != 0)
			{
				err = "DFW cluster has unknown surface flag bits";
				return false;
			}
			const uint32_t vcount = c.VertexCount();
			if (c.positions.size() != (size_t)vcount * 3 || c.normals.size() != (size_t)vcount * 3 ||
				c.uv0.size() != (size_t)vcount * 2 || vcount > kMaxClusterVerts)
			{
				err = "DFW cluster required vertex streams mismatched";
				return false;
			}
			if (((c.attrBits & kAttrUv1) != 0) && c.uv1.size() != (size_t)vcount * 2)
			{
				err = "DFW cluster uv1 size mismatch";
				return false;
			}
			if (((c.attrBits & kAttrUv2) != 0) && c.uv2.size() != (size_t)vcount * 2)
			{
				err = "DFW cluster uv2 size mismatch";
				return false;
			}
			if (((c.attrBits & kAttrColor) != 0) && c.colors.size() != (size_t)vcount * 4)
			{
				err = "DFW cluster colors size mismatch";
				return false;
			}
			if (((c.attrBits & kAttrTangent) != 0) && c.tangents.size() != (size_t)vcount * 4)
			{
				err = "DFW cluster tangents size mismatch";
				return false;
			}
			if (c.lods.empty() || c.lods.size() > kMaxLods)
			{
				err = "DFW cluster LOD count invalid";
				return false;
			}

			wClst.U32(c.regionIdx);
			wClst.U32(c.modelIdx);
			wClst.U32(c.materialIdx);
			wClst.U32(c.attrBits);
			wClst.U32(c.surfaceFlags);
			wClst.I32(c.fogNum);
			wClst.I16(c.lightmapNum);
			wClst.U16(0); // pad4
			wClst.F32Array(c.mins, 3);
			wClst.F32Array(c.maxs, 3);
			wClst.U32(vcount);
			wClst.U32((uint32_t)c.lods.size());
			for (const auto& lod : c.lods)
			{
				if ((lod.indices.size() % 3) != 0 || lod.indices.size() > kMaxClusterIndices)
				{
					err = "DFW cluster LOD index count invalid";
					return false;
				}
				wClst.F32(lod.maxError);
				wClst.U32((uint32_t)lod.indices.size());
			}

			// GEOM payload for this cluster
			wGeom.F32Array(c.positions.data(), c.positions.size());
			wGeom.F32Array(c.normals.data(), c.normals.size());
			wGeom.F32Array(c.uv0.data(), c.uv0.size());
			if (c.attrBits & kAttrUv1)
				wGeom.F32Array(c.uv1.data(), c.uv1.size());
			if (c.attrBits & kAttrUv2)
				wGeom.F32Array(c.uv2.data(), c.uv2.size());
			if (c.attrBits & kAttrColor)
				wGeom.Bytes(c.colors.data(), c.colors.size());
			if (c.attrBits & kAttrTangent)
				wGeom.F32Array(c.tangents.data(), c.tangents.size());
			for (const auto& lod : c.lods)
			{
				for (uint32_t idx : lod.indices)
				{
					if (idx >= vcount)
					{
						err = "DFW cluster index out of vertex bounds";
						return false;
					}
					wGeom.U32(idx);
				}
			}
		}

		wClst.Bvh(world.clusterBvh, world.clusterOrder);
		chunks.push_back({ kChunkClst, std::move(wClst.buf) });
		chunks.push_back({ kChunkGeom, std::move(wGeom.buf) });
	}

	// COLL
	if (!world.collision.planes.empty() || !world.collision.brushes.empty() || !world.collision.meshes.empty())
	{
		Writer w;
		w.U32((uint32_t)world.collision.planes.size());
		for (const auto& pl : world.collision.planes)
		{
			w.F32Array(pl.normal, 3);
			w.F32(pl.dist);
		}
		w.U32((uint32_t)world.collision.brushSides.size());
		for (const auto& s : world.collision.brushSides)
		{
			if ((s.surfaceFlags & ~kSurfKnownMask) != 0)
			{
				err = "DFW collision brushside has unknown surface flag bits";
				return false;
			}
			w.U32(s.planeNum);
			w.U32(s.surfaceFlags);
			w.U32(s.materialIdx);
		}
		w.U32((uint32_t)world.collision.brushes.size());
		for (const auto& b : world.collision.brushes)
		{
			if ((b.contentFlags & ~kContentKnownMask) != 0)
			{
				err = "DFW collision brush has unknown content flag bits";
				return false;
			}
			w.U32(b.firstSide);
			w.U32(b.sideCount);
			w.U32(b.contentFlags);
			w.F32Array(b.mins, 3);
			w.F32Array(b.maxs, 3);
		}
		w.U32((uint32_t)world.collision.meshes.size());
		for (const auto& cm : world.collision.meshes)
		{
			if ((cm.contentFlags & ~kContentKnownMask) != 0 || (cm.surfaceFlags & ~kSurfKnownMask) != 0)
			{
				err = "DFW collision mesh has unknown surface or content flag bits";
				return false;
			}
			if ((cm.vertices.size() % 3) != 0 || (cm.indices.size() % 3) != 0)
			{
				err = "DFW collision mesh stream size invalid";
				return false;
			}
			const uint32_t vc = (uint32_t)(cm.vertices.size() / 3);
			const uint32_t ic = (uint32_t)cm.indices.size();
			w.F32Array(cm.mins, 3);
			w.F32Array(cm.maxs, 3);
			w.U32(cm.contentFlags);
			w.U32(cm.surfaceFlags);
			w.U32(cm.materialIdx);
			w.U32(vc);
			w.U32(ic);
			w.F32Array(cm.vertices.data(), cm.vertices.size());
			for (uint32_t idx : cm.indices)
			{
				if (idx >= vc)
				{
					err = "DFW collision mesh index out of range";
					return false;
				}
				w.U32(idx);
			}
			w.Bvh(cm.triBvh, cm.triOrder);
		}
		w.Bvh(world.collision.brushBvh, world.collision.brushOrder);
		w.Bvh(world.collision.meshBvh, world.collision.meshOrder);
		chunks.push_back({ kChunkColl, std::move(w.buf) });
	}

	// SKY_
	if (world.hasSky)
	{
		if (world.sky.horizonLayers.size() > kMaxHorizonLayers)
		{
			err = "DFW sky horizon layer count exceeds ceiling";
			return false;
		}
		Writer w;
		w.U32(world.sky.flags);
		if (!w.String(CanonicalizePath(world.sky.skyMaterial), err) ||
			!w.String(CanonicalizePath(world.sky.cubemap), err))
			return false;
		w.F32Array(world.sky.sunDir, 3);
		w.F32Array(world.sky.sunColor, 3);
		w.F32Array(world.sky.zenithColor, 3);
		w.F32Array(world.sky.horizonColor, 3);
		w.F32(world.sky.cloudHeight);
		w.U32(world.sky.skirtType);
		w.F32(world.sky.skirtBaseZ);
		w.F32(world.sky.skirtInnerRadius);
		w.F32(world.sky.skirtOuterRadius);
		w.U32((uint32_t)world.sky.horizonLayers.size());
		for (const auto& hl : world.sky.horizonLayers)
		{
			if (!w.String(CanonicalizePath(hl.texture), err) ||
				!w.String(CanonicalizePath(hl.emissive), err))
				return false;
			w.F32(hl.radius);
			w.F32(hl.heightOffset);
			w.F32(hl.parallaxFactor);
			w.F32(hl.fogDensityScale);
		}
		if ((world.sky.flags & kSkyFlagOrbitalPlanet) != 0u)
		{
			const auto& op = world.sky.orbital;
			w.F32Array(op.dir, 3);
			w.F32(op.angularRadiusDeg);
			w.F32(op.atmoRatio);
			w.F32Array(op.atmoColor, 3);
			w.F32(op.atmoThickness);
			w.F32Array(op.surfaceColorA, 3);
			w.F32Array(op.surfaceColorB, 3);
			w.F32Array(op.nightColor, 3);
			w.F32(op.cloudCoverage);
			w.F32(op.spinSpeed);
			w.F32(op.starDensity);
			w.F32Array(op.ringNormal, 3);
			w.F32(op.ringInner);
			w.F32(op.ringOuter);
			w.U32(op.style);
			const float psLenSq = op.sunDir[0] * op.sunDir[0] + op.sunDir[1] * op.sunDir[1] + op.sunDir[2] * op.sunDir[2];
			if (psLenSq > 1e-8f)
				w.F32Array(op.sunDir, 3);
		}
		chunks.push_back({ kChunkSky, std::move(w.buf) });
	}

	// FOGS
	if (!world.fogs.empty() || world.globalFog >= 0)
	{
		Writer w;
		w.I32(world.globalFog);
		w.U32((uint32_t)world.fogs.size());
		for (const auto& f : world.fogs)
		{
			if (!w.String(CanonicalizePath(f.material), err))
				return false;
			w.F32Array(f.mins, 3);
			w.F32Array(f.maxs, 3);
			w.U8(f.hasSurface ? 1u : 0u);
			w.U8(0);
			w.U8(0);
			w.U8(0);
			w.F32Array(f.surfacePlane, 4);
			w.F32Array(f.color, 3);
			w.F32(f.depthForOpaque);
		}
		chunks.push_back({ kChunkFogs, std::move(w.buf) });
	}

	// ENTS (v2 typed binary entities, FMT-15)
	{
		std::vector<Entity> parsedEnts;
		const std::vector<Entity>* entsPtr = &world.entityList;
		if (world.entityList.empty() && !world.entities.empty())
		{
			if (!ParseLegacyEntitiesText(world.entities, parsedEnts))
			{
				err = "DFW ENTS legacy entity text malformed";
				return false;
			}
			entsPtr = &parsedEnts;
		}
		if (!entsPtr->empty())
		{
			if (entsPtr->size() > kMaxEntities)
			{
				err = "DFW ENTS count exceeds ceiling";
				return false;
			}
			Writer w;
			w.U32((uint32_t)entsPtr->size());
			for (const auto& e : *entsPtr)
			{
				if (e.submodelIdx < -1 || e.submodelIdx == 0)
				{
					err = "DFW ENTS invalid submodelIdx (expected -1 or >= 1)";
					return false;
				}
				if (e.props.size() > kMaxEntityProps)
				{
					err = "DFW ENTS property count exceeds ceiling";
					return false;
				}
				if (!w.String(e.classname, err))
					return false;
				w.I32(e.submodelIdx);
				w.U32((uint32_t)e.props.size());
				for (const auto& p : e.props)
				{
					int32_t starIdx = -1;
					if (EqIgnoreCase(p.key, "model") && p.type == EntityPropType::String &&
						TryParseSubmodelStar(p.strVal, starIdx))
					{
						err = "DFW v2 ENTS forbids legacy '*N' submodel string; use Entity::submodelIdx";
						return false;
					}
					if (!w.String(p.key, err))
						return false;
					w.U8((uint8_t)p.type);
					w.U8(0);
					w.U8(0);
					w.U8(0);
					switch (p.type)
					{
					case EntityPropType::String:
						if (!w.String(p.strVal, err))
							return false;
						break;
					case EntityPropType::Int:
						w.I32(p.intVal);
						break;
					case EntityPropType::Float:
						w.F32(p.vecVal[0]);
						break;
					case EntityPropType::Vec3:
						w.F32Array(p.vecVal, 3);
						break;
					case EntityPropType::Vec4:
						w.F32Array(p.vecVal, 4);
						break;
					case EntityPropType::Bool:
						w.U32(p.boolVal ? 1u : 0u);
						break;
					default:
						err = "DFW ENTS unknown property type";
						return false;
					}
				}
			}
			chunks.push_back({ kChunkEnts, std::move(w.buf) });
		}
	}

	// FLAR
	if (!world.flares.empty())
	{
		Writer w;
		w.U32((uint32_t)world.flares.size());
		for (const auto& fl : world.flares)
		{
			w.U32(fl.materialIdx);
			w.F32Array(fl.origin, 3);
			w.F32Array(fl.normal, 3);
			w.F32Array(fl.color, 3);
			w.I32(fl.fogNum);
		}
		chunks.push_back({ kChunkFlar, std::move(w.buf) });
	}

	// LITS
	if (!world.lights.empty())
	{
		Writer w;
		w.U32((uint32_t)world.lights.size());
		for (const auto& lt : world.lights)
		{
			if (!w.String(lt.name, err))
				return false;
			w.U8((uint8_t)lt.type);
			w.U8(0);
			w.U8(0);
			w.U8(0);
			w.F32Array(lt.position, 3);
			w.F32Array(lt.direction, 3);
			w.F32Array(lt.color, 3);
			w.F32(lt.intensity);
			w.F32(lt.range);
			w.F32(lt.innerConeCos);
			w.F32(lt.outerConeCos);
		}
		chunks.push_back({ kChunkLits, std::move(w.buf) });
	}

	// IBLP (IBL-02 reflection probes)
	if (!world.probes.empty())
	{
		if (world.probes.size() > kMaxIblProbes)
		{
			err = "DFW IBLP count exceeds ceiling";
			return false;
		}
		Writer w;
		w.U32((uint32_t)world.probes.size());
		for (const auto& pr : world.probes)
		{
			if (!w.String(pr.name, err))
				return false;
			w.F32Array(pr.origin, 3);
			w.F32(pr.radius);
		}
		chunks.push_back({ kChunkIblp, std::move(w.buf) });
	}

	// INST (MAP-01c 3D vegetation & prop instances)
	if (!world.instances.models.empty() || !world.instances.instances.empty())
	{
		if (world.instances.models.size() > kMaxInstanceModels)
		{
			err = "DFW INST model count exceeds ceiling";
			return false;
		}
		if (world.instances.instances.size() > kMaxInstances)
		{
			err = "DFW INST instance count exceeds ceiling";
			return false;
		}
		const uint32_t modelCount = (uint32_t)world.instances.models.size();
		Writer w;
		w.U32(modelCount);
		for (const auto& m : world.instances.models)
		{
			if (!w.String(CanonicalizePath(m.path), err))
				return false;
			w.F32Array(m.lodDistances, 4);
			w.F32Array(m.boundsMin, 3);
			w.F32Array(m.boundsMax, 3);
		}
		w.U32((uint32_t)world.instances.instances.size());
		for (const auto& inst : world.instances.instances)
		{
			if (inst.modelIdx >= modelCount)
			{
				err = "DFW INST instance modelIdx out of bounds";
				return false;
			}
			w.U32(inst.modelIdx);
			w.F32Array(inst.transform, 12);
			w.F32Array(inst.color, 4);
			w.F32(inst.cullRadius);
			w.F32(inst.maxDist);
			w.U32(inst.flags);
		}
		w.Bvh(world.instances.bvh, world.instances.instanceOrder);
		chunks.push_back({ kChunkInst, std::move(w.buf) });
	}

	// ROOF (VOL-07 / VOL-08 static top-down roof height map)
	if (world.roof.width > 0 && world.roof.height > 0)
	{
		if (world.roof.width > kMaxRoofDim || world.roof.height > kMaxRoofDim)
		{
			err = "DFW ROOF dimensions exceed ceiling";
			return false;
		}
		const size_t expected = (size_t)world.roof.width * (size_t)world.roof.height;
		if (world.roof.roofZ.size() != expected)
		{
			err = "DFW ROOF roofZ size mismatch";
			return false;
		}
		Writer w;
		w.U32(world.roof.width);
		w.U32(world.roof.height);
		w.F32(world.roof.minX);
		w.F32(world.roof.minY);
		w.F32(world.roof.maxX);
		w.F32(world.roof.maxY);
		w.F32Array(world.roof.roofZ.data(), expected);
		chunks.push_back({ kChunkRoof, std::move(w.buf) });
	}

	// Unknown chunks preserved verbatim on round-trip.
	for (const auto& unk : world.unknown)
		chunks.push_back({ unk.id, unk.bytes });

	if (chunks.size() > kMaxChunks)
	{
		err = "DFW chunk count exceeds ceiling";
		return false;
	}

	// Compute 4-byte aligned offsets.
	const size_t headerSize = 16 + chunks.size() * 12;
	size_t cursor = (headerSize + 3u) & ~size_t(3u);
	std::vector<uint32_t> offsets(chunks.size(), 0);
	for (size_t i = 0; i < chunks.size(); ++i)
	{
		if (cursor > 0xFFFFFFFFull || chunks[i].payload.size() > 0xFFFFFFFFull ||
			cursor + chunks[i].payload.size() > 0xFFFFFFFFull)
		{
			err = "DFW file exceeds 4 GiB container offset limit";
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
	file.U32((uint32_t)chunks.size());
	file.U8((uint8_t)kProfileTag[0]);
	file.U8((uint8_t)kProfileTag[1]);
	file.U8((uint8_t)kProfileTag[2]);
	file.U8(kProfileRev);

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

bool WriteFile(const std::string& path, const World& world, std::string& err)
{
	std::vector<uint8_t> bytes;
	if (!WriteBytes(world, bytes, err))
		return false;
	FILE* f = std::fopen(path.c_str(), "wb");
	if (!f)
	{
		err = "DFW failed to open output file: " + path;
		return false;
	}
	const bool ok = bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
	if (std::fclose(f) != 0 || !ok)
	{
		err = "DFW failed writing file: " + path;
		return false;
	}
	return true;
}

bool ReadBytes(const uint8_t* data,
			   size_t size,
			   World& out,
			   std::string& err,
			   std::vector<std::string>* warnings,
			   const ReadOptions& options)
{
	out = World{};
	err.clear();

	if (!data || size < 16)
	{
		err = "DFW file too small for 16-byte header";
		return false;
	}

	Reader hdr(data, size);
	uint32_t magic = 0;
	uint16_t major = 0, minor = 0;
	uint32_t chunkCount = 0;
	uint8_t prof[4] = {};
	if (!hdr.U32(magic) || !hdr.U16(major) || !hdr.U16(minor) || !hdr.U32(chunkCount) || !hdr.Bytes(prof, 4))
	{
		err = "DFW header truncated";
		return false;
	}
	if (magic != kMagic)
	{
		err = "DFW bad magic (expected 'DFW\\0')";
		return false;
	}
	if (prof[0] != (uint8_t)kProfileTag[0] || prof[1] != (uint8_t)kProfileTag[1] ||
		prof[2] != (uint8_t)kProfileTag[2] || prof[3] != kProfileRev)
	{
		err = "DFW profile mismatch (expected DF3 rev 1)";
		return false;
	}
	if (major != kMajor && major != kMajorV1)
	{
		err = "DFW unsupported major version " + std::to_string(major);
		return false;
	}
	const bool isV2 = (major == kMajor);
	if (chunkCount > kMaxChunks || size < 16 + (size_t)chunkCount * 12)
	{
		err = "DFW chunk table invalid or truncated";
		return false;
	}

	struct TableRec
	{
		uint32_t id;
		uint32_t offset;
		uint32_t size;
	};
	std::vector<TableRec> table(chunkCount);
	const size_t minPayloadOffset = 16 + (size_t)chunkCount * 12;
	for (uint32_t i = 0; i < chunkCount; ++i)
	{
		if (!hdr.U32(table[i].id) || !hdr.U32(table[i].offset) || !hdr.U32(table[i].size))
		{
			err = "DFW chunk table entry truncated";
			return false;
		}
		if ((table[i].offset & 3u) != 0)
		{
			err = "DFW chunk '" + FourCCToString(table[i].id) + "' not 4-byte aligned";
			return false;
		}
		if (table[i].offset < minPayloadOffset || table[i].offset > size ||
			table[i].size > size - table[i].offset)
		{
			err = "DFW chunk '" + FourCCToString(table[i].id) + "' out of file bounds";
			return false;
		}
	}

	// Verify no chunk overlaps.
	{
		std::vector<std::pair<size_t, size_t>> spans;
		spans.reserve(chunkCount);
		for (const auto& t : table)
		{
			if (t.size > 0)
				spans.emplace_back(t.offset, (size_t)t.offset + t.size);
		}
		std::sort(spans.begin(), spans.end());
		for (size_t i = 1; i < spans.size(); ++i)
		{
			if (spans[i].first < spans[i - 1].second)
			{
				err = "DFW chunk payloads overlap";
				return false;
			}
		}
	}

	auto findChunk = [&](uint32_t id) -> const TableRec* {
		for (const auto& t : table)
		{
			if (t.id == id)
				return &t;
		}
		return nullptr;
	};

	// Mandatory chunks: INFO, MATS, MODL.
	const TableRec* rInfo = findChunk(kChunkInfo);
	const TableRec* rMats = findChunk(kChunkMats);
	const TableRec* rModl = findChunk(kChunkModl);
	if (!rInfo || !rMats || !rModl)
	{
		err = "DFW missing mandatory chunk (INFO, MATS, or MODL)";
		return false;
	}

	// INFO
	{
		Reader r(data + rInfo->offset, rInfo->size);
		if (!r.F32(out.info.metresPerUnit) || !r.U8(out.info.upAxis) || !r.U8(out.info.forwardAxis) ||
			!r.U8(out.info.rightAxis) || !r.U8(out.info.flags) || !r.U32(out.info.compilerVersion) ||
			!r.U32(out.info.navChecksum) || !r.U64(out.info.sourceHash) || !r.U64(out.info.geometryHash) ||
			!r.F32Array(out.info.boundsMin, 3) || !r.F32Array(out.info.boundsMax, 3) ||
			!r.F32(out.info.distanceCull) || !r.F32Array(out.info.gridSize, 3))
		{
			err = "DFW INFO chunk truncated";
			return false;
		}
		if (out.info.flags != 0)
		{
			err = "DFW INFO has unknown flags";
			return false;
		}
	}

	// MATS
	{
		Reader r(data + rMats->offset, rMats->size);
		uint32_t count = 0;
		if (!r.U32(count) || count > kMaxMaterials || !r.HasAtLeast(count, 12))
		{
			err = "DFW MATS count out of bounds";
			return false;
		}
		out.materials.resize(count);
		for (uint32_t i = 0; i < count; ++i)
		{
			if (!r.String(out.materials[i].name) || !r.U32(out.materials[i].surfaceFlags) ||
				!r.U32(out.materials[i].contentFlags))
			{
				err = "DFW MATS entry truncated";
				return false;
			}
			if (isV2)
			{
				if ((out.materials[i].surfaceFlags & ~kSurfKnownMask) != 0 ||
					(out.materials[i].contentFlags & ~kContentKnownMask) != 0)
				{
					err = "DFW MATS entry has unknown surface or content flag bits";
					return false;
				}
			}
			else
			{
				out.materials[i].name = CanonicalizePath(out.materials[i].name);
				out.materials[i].surfaceFlags = SanitizeSurfaceFlags(out.materials[i].surfaceFlags);
				out.materials[i].contentFlags = SanitizeContentFlags(out.materials[i].contentFlags);
			}
		}
	}

	// MODL
	{
		Reader r(data + rModl->offset, rModl->size);
		uint32_t count = 0;
		if (!r.U32(count) || count > kMaxModels || !r.HasAtLeast(count, 52))
		{
			err = "DFW MODL count out of bounds";
			return false;
		}
		out.models.resize(count);
		for (uint32_t i = 0; i < count; ++i)
		{
			auto& m = out.models[i];
			if (!r.F32Array(m.mins, 3) || !r.F32Array(m.maxs, 3) || !r.U32(m.firstCluster) ||
				!r.U32(m.clusterCount) || !r.U32(m.firstBrush) || !r.U32(m.brushCount) ||
				!r.U32(m.firstColMesh) || !r.U32(m.colMeshCount) || !r.U32(m.contents))
			{
				err = "DFW MODL entry truncated";
				return false;
			}
			if (isV2)
			{
				if ((m.contents & ~kContentKnownMask) != 0)
				{
					err = "DFW MODL entry has unknown content flag bits";
					return false;
				}
			}
			else
			{
				m.contents = SanitizeContentFlags(m.contents);
			}
		}
	}

	// REGN
	if (const TableRec* rec = findChunk(kChunkRegn))
	{
		Reader r(data + rec->offset, rec->size);
		uint32_t count = 0;
		if (!r.U32(count) || count > kMaxRegions || !r.HasAtLeast(count, 48))
		{
			err = "DFW REGN count out of bounds";
			return false;
		}
		out.regions.resize(count);
		for (uint32_t i = 0; i < count; ++i)
		{
			auto& rg = out.regions[i];
			if (!r.String(rg.name) || !r.F32Array(rg.mins, 3) || !r.F32Array(rg.maxs, 3) ||
				!r.U32(rg.firstCluster) || !r.U32(rg.clusterCount) || !r.U32(rg.firstArea) ||
				!r.U32(rg.areaCount) || !r.U32(rg.flags))
			{
				err = "DFW REGN entry truncated";
				return false;
			}
		}
	}

	// AREA
	if (const TableRec* rec = findChunk(kChunkArea))
	{
		Reader r(data + rec->offset, rec->size);
		uint32_t cellCount = 0;
		if (!r.U32(out.areas.areaCount) || out.areas.areaCount > kMaxAreas || !r.U32(cellCount) ||
			cellCount > kMaxCells || !r.HasAtLeast(cellCount, 32))
		{
			err = "DFW AREA counts out of bounds";
			return false;
		}
		out.areas.cells.resize(cellCount);
		for (uint32_t i = 0; i < cellCount; ++i)
		{
			auto& c = out.areas.cells[i];
			if (!r.F32Array(c.mins, 3) || !r.F32Array(c.maxs, 3) || !r.I32(c.area) || !r.I32(c.cluster))
			{
				err = "DFW AREA cell truncated";
				return false;
			}
		}
		if (!r.Bvh(out.areas.bvh, out.areas.cellOrder, cellCount, err))
			return false;
	}

	// VIS_
	if (const TableRec* rec = findChunk(kChunkVis))
	{
		Reader r(data + rec->offset, rec->size);
		if (!r.U32(out.vis.numClusters) || !r.U32(out.vis.rowBytes))
		{
			err = "DFW VIS_ header truncated";
			return false;
		}
		if (out.vis.numClusters > kMaxVisClusters ||
			(uint64_t)out.vis.numClusters * (uint64_t)out.vis.rowBytes > kMaxVisBytes)
		{
			err = "DFW VIS_ size exceeds ceiling";
			return false;
		}
		const size_t totalBytes = (size_t)out.vis.numClusters * (size_t)out.vis.rowBytes;
		if (r.Remaining() < totalBytes)
		{
			err = "DFW VIS_ bitset truncated";
			return false;
		}
		out.vis.bits.resize(totalBytes);
		if (!r.Bytes(out.vis.bits.data(), totalBytes))
		{
			err = "DFW VIS_ bitset truncated";
			return false;
		}
	}

	// CLST + GEOM
	const TableRec* rClst = findChunk(kChunkClst);
	const TableRec* rGeom = findChunk(kChunkGeom);
	if ((rClst != nullptr) != (rGeom != nullptr))
	{
		err = "DFW CLST and GEOM chunks must appear together";
		return false;
	}
	if (rClst && rGeom)
	{
		Reader rc(data + rClst->offset, rClst->size);
		Reader rg(data + rGeom->offset, rGeom->size);

		uint32_t clstCount = 0, geomCount = 0;
		if (!rc.U32(clstCount) || !rg.U32(geomCount) || clstCount != geomCount || clstCount > kMaxClusters ||
			!rc.HasAtLeast(clstCount, 68))
		{
			err = "DFW CLST/GEOM cluster count mismatch or out of bounds";
			return false;
		}

		out.clusters.resize(clstCount);
		for (uint32_t ci = 0; ci < clstCount; ++ci)
		{
			Cluster& c = out.clusters[ci];
			uint32_t vcount = 0, lodCount = 0;
			if (!rc.U32(c.regionIdx) || !rc.U32(c.modelIdx) || !rc.U32(c.materialIdx) || !rc.U32(c.attrBits) ||
				!rc.U32(c.surfaceFlags) || !rc.I32(c.fogNum))
			{
				err = "DFW CLST header truncated";
				return false;
			}
			uint16_t lmPad = 0;
			if (!rc.I16(c.lightmapNum) || !rc.U16(lmPad))
			{
				err = "DFW CLST lightmapNum truncated";
				return false;
			}
			if (!rc.F32Array(c.mins, 3) || !rc.F32Array(c.maxs, 3) || !rc.U32(vcount) || !rc.U32(lodCount))
			{
				err = "DFW CLST bounds/counts truncated";
				return false;
			}
			if ((c.attrBits & ~kAttrKnownMask) != 0)
			{
				err = "DFW CLST cluster has unknown attribute bits";
				return false;
			}
			if (isV2)
			{
				if ((c.surfaceFlags & ~kSurfKnownMask) != 0)
				{
					err = "DFW CLST cluster has unknown surface flag bits";
					return false;
				}
			}
			else
			{
				c.surfaceFlags = SanitizeSurfaceFlags(c.surfaceFlags);
			}
			if (c.materialIdx >= out.materials.size() || c.modelIdx >= out.models.size())
			{
				err = "DFW CLST references out-of-range material or model";
				return false;
			}
			if (vcount > kMaxClusterVerts || lodCount == 0 || lodCount > kMaxLods ||
				!rc.HasAtLeast(lodCount, 8))
			{
				err = "DFW CLST vertex or LOD count invalid";
				return false;
			}

			if (!options.skipGeometry)
				c.lods.resize(lodCount);
			std::vector<uint32_t> lodIndexCounts(lodCount, 0);
			uint64_t totalLodIndices = 0;
			for (uint32_t li = 0; li < lodCount; ++li)
			{
				float lodMaxErr = 0.0f;
				if (!rc.F32(lodMaxErr) || !rc.U32(lodIndexCounts[li]) ||
					(lodIndexCounts[li] % 3) != 0 || lodIndexCounts[li] > kMaxClusterIndices)
				{
					err = "DFW CLST LOD descriptor invalid";
					return false;
				}
				if (!options.skipGeometry)
					c.lods[li].maxError = lodMaxErr;
				totalLodIndices += lodIndexCounts[li];
			}

			uint64_t bytesPerVert = 32; // pos(12) + normal(12) + uv0(8)
			if (c.attrBits & kAttrUv1)
				bytesPerVert += 8;
			if (c.attrBits & kAttrUv2)
				bytesPerVert += 8;
			if (c.attrBits & kAttrColor)
				bytesPerVert += 4;
			if (c.attrBits & kAttrTangent)
				bytesPerVert += 16;
			const uint64_t neededGeomBytes = (uint64_t)vcount * bytesPerVert + totalLodIndices * 4;
			if (rg.Remaining() < neededGeomBytes)
			{
				err = "DFW GEOM vertex or index stream truncated";
				return false;
			}

			if (options.skipGeometry)
			{
				rg.pos += (size_t)neededGeomBytes;
				continue;
			}

			// Read vertex streams from GEOM
			c.positions.resize((size_t)vcount * 3);
			c.normals.resize((size_t)vcount * 3);
			c.uv0.resize((size_t)vcount * 2);
			if (!rg.F32Array(c.positions.data(), c.positions.size()) ||
				!rg.F32Array(c.normals.data(), c.normals.size()) || !rg.F32Array(c.uv0.data(), c.uv0.size()))
			{
				err = "DFW GEOM required vertex streams truncated";
				return false;
			}
			if (c.attrBits & kAttrUv1)
			{
				c.uv1.resize((size_t)vcount * 2);
				if (!rg.F32Array(c.uv1.data(), c.uv1.size()))
				{
					err = "DFW GEOM uv1 truncated";
					return false;
				}
			}
			if (c.attrBits & kAttrUv2)
			{
				c.uv2.resize((size_t)vcount * 2);
				if (!rg.F32Array(c.uv2.data(), c.uv2.size()))
				{
					err = "DFW GEOM uv2 truncated";
					return false;
				}
			}
			if (c.attrBits & kAttrColor)
			{
				c.colors.resize((size_t)vcount * 4);
				if (!rg.Bytes(c.colors.data(), c.colors.size()))
				{
					err = "DFW GEOM colors truncated";
					return false;
				}
			}
			if (c.attrBits & kAttrTangent)
			{
				c.tangents.resize((size_t)vcount * 4);
				if (!rg.F32Array(c.tangents.data(), c.tangents.size()))
				{
					err = "DFW GEOM tangents truncated";
					return false;
				}
			}

			for (uint32_t li = 0; li < lodCount; ++li)
			{
				auto& idxVec = c.lods[li].indices;
				idxVec.resize(lodIndexCounts[li]);
				for (uint32_t k = 0; k < lodIndexCounts[li]; ++k)
				{
					if (!rg.U32(idxVec[k]) || idxVec[k] >= vcount)
					{
						err = "DFW GEOM index out of vertex bounds";
						return false;
					}
				}
			}
		}

		if (!rc.Bvh(out.clusterBvh, out.clusterOrder, clstCount, err))
			return false;
	}

	// COLL
	if (const TableRec* rec = findChunk(kChunkColl); rec && !options.skipCollision)
	{
		Reader r(data + rec->offset, rec->size);
		uint32_t planeCount = 0;
		if (!r.U32(planeCount) || planeCount > kMaxPlanes || !r.HasAtLeast(planeCount, 16))
		{
			err = "DFW COLL plane count out of bounds";
			return false;
		}
		out.collision.planes.resize(planeCount);
		for (uint32_t i = 0; i < planeCount; ++i)
		{
			if (!r.F32Array(out.collision.planes[i].normal, 3) || !r.F32(out.collision.planes[i].dist))
			{
				err = "DFW COLL plane truncated";
				return false;
			}
		}

		uint32_t sideCount = 0;
		if (!r.U32(sideCount) || sideCount > kMaxBrushSides || !r.HasAtLeast(sideCount, 12))
		{
			err = "DFW COLL brushside count out of bounds";
			return false;
		}
		out.collision.brushSides.resize(sideCount);
		for (uint32_t i = 0; i < sideCount; ++i)
		{
			auto& s = out.collision.brushSides[i];
			if (!r.U32(s.planeNum) || !r.U32(s.surfaceFlags) || !r.U32(s.materialIdx) ||
				s.planeNum >= planeCount)
			{
				err = "DFW COLL brushside invalid or truncated";
				return false;
			}
			if (isV2)
			{
				if ((s.surfaceFlags & ~kSurfKnownMask) != 0)
				{
					err = "DFW COLL brushside has unknown surface flag bits";
					return false;
				}
			}
			else
			{
				s.surfaceFlags = SanitizeSurfaceFlags(s.surfaceFlags);
			}
		}

		uint32_t brushCount = 0;
		if (!r.U32(brushCount) || brushCount > kMaxBrushes || !r.HasAtLeast(brushCount, 36))
		{
			err = "DFW COLL brush count out of bounds";
			return false;
		}
		out.collision.brushes.resize(brushCount);
		for (uint32_t i = 0; i < brushCount; ++i)
		{
			auto& b = out.collision.brushes[i];
			if (!r.U32(b.firstSide) || !r.U32(b.sideCount) || !r.U32(b.contentFlags) || !r.F32Array(b.mins, 3) ||
				!r.F32Array(b.maxs, 3))
			{
				err = "DFW COLL brush truncated";
				return false;
			}
			if (b.firstSide > sideCount || b.sideCount > sideCount - b.firstSide)
			{
				err = "DFW COLL brush side range out of bounds";
				return false;
			}
			if (isV2)
			{
				if ((b.contentFlags & ~kContentKnownMask) != 0)
				{
					err = "DFW COLL brush has unknown content flag bits";
					return false;
				}
			}
			else
			{
				b.contentFlags = SanitizeContentFlags(b.contentFlags);
			}
		}

		uint32_t colMeshCount = 0;
		if (!r.U32(colMeshCount) || colMeshCount > kMaxColMeshes || !r.HasAtLeast(colMeshCount, 52))
		{
			err = "DFW COLL mesh count out of bounds";
			return false;
		}
		out.collision.meshes.resize(colMeshCount);
		for (uint32_t i = 0; i < colMeshCount; ++i)
		{
			auto& cm = out.collision.meshes[i];
			uint32_t vc = 0, ic = 0;
			if (!r.F32Array(cm.mins, 3) || !r.F32Array(cm.maxs, 3) || !r.U32(cm.contentFlags) ||
				!r.U32(cm.surfaceFlags) || !r.U32(cm.materialIdx) || !r.U32(vc) || !r.U32(ic) ||
				vc > kMaxClusterVerts || ic > kMaxClusterIndices || (ic % 3) != 0)
			{
				err = "DFW COLL mesh header invalid or truncated";
				return false;
			}
			if (isV2)
			{
				if ((cm.contentFlags & ~kContentKnownMask) != 0 || (cm.surfaceFlags & ~kSurfKnownMask) != 0)
				{
					err = "DFW COLL mesh has unknown surface or content flag bits";
					return false;
				}
			}
			else
			{
				cm.contentFlags = SanitizeContentFlags(cm.contentFlags);
				cm.surfaceFlags = SanitizeSurfaceFlags(cm.surfaceFlags);
			}
			if (r.Remaining() < (uint64_t)vc * 12 + (uint64_t)ic * 4)
			{
				err = "DFW COLL mesh vertices or indices truncated";
				return false;
			}
			cm.vertices.resize((size_t)vc * 3);
			cm.indices.resize(ic);
			if (!r.F32Array(cm.vertices.data(), cm.vertices.size()))
			{
				err = "DFW COLL mesh vertices truncated";
				return false;
			}
			for (uint32_t k = 0; k < ic; ++k)
			{
				if (!r.U32(cm.indices[k]) || cm.indices[k] >= vc)
				{
					err = "DFW COLL mesh index out of bounds";
					return false;
				}
			}
			if (!r.Bvh(cm.triBvh, cm.triOrder, ic / 3, err))
				return false;
		}

		if (!r.Bvh(out.collision.brushBvh, out.collision.brushOrder, brushCount, err))
			return false;
		if (!r.Bvh(out.collision.meshBvh, out.collision.meshOrder, colMeshCount, err))
			return false;
	}

	// Validate model spans against loaded clusters/brushes/colMeshes.
	for (const auto& m : out.models)
	{
		if (m.firstCluster > out.clusters.size() || m.clusterCount > out.clusters.size() - m.firstCluster)
		{
			err = "DFW MODL references out-of-range cluster slice";
			return false;
		}
		if (!options.skipCollision &&
			(m.firstBrush > out.collision.brushes.size() ||
			 m.brushCount > out.collision.brushes.size() - m.firstBrush ||
			 m.firstColMesh > out.collision.meshes.size() ||
			 m.colMeshCount > out.collision.meshes.size() - m.firstColMesh))
		{
			err = "DFW MODL references out-of-range brush/colMesh slice";
			return false;
		}
	}

	// SKY_
	if (const TableRec* rec = findChunk(kChunkSky))
	{
		Reader r(data + rec->offset, rec->size);
		uint32_t hlCount = 0;
		if (!r.U32(out.sky.flags) || !r.String(out.sky.skyMaterial) || !r.String(out.sky.cubemap) ||
			!r.F32Array(out.sky.sunDir, 3) || !r.F32Array(out.sky.sunColor, 3) ||
			!r.F32Array(out.sky.zenithColor, 3) || !r.F32Array(out.sky.horizonColor, 3) ||
			!r.F32(out.sky.cloudHeight) || !r.U32(out.sky.skirtType) || !r.F32(out.sky.skirtBaseZ) ||
			!r.F32(out.sky.skirtInnerRadius) || !r.F32(out.sky.skirtOuterRadius) || !r.U32(hlCount) ||
			hlCount > kMaxHorizonLayers || !r.HasAtLeast(hlCount, 24))
		{
			err = "DFW SKY_ chunk invalid or truncated";
			return false;
		}
		out.sky.horizonLayers.resize(hlCount);
		for (uint32_t i = 0; i < hlCount; ++i)
		{
			auto& hl = out.sky.horizonLayers[i];
			if (!r.String(hl.texture) || !r.String(hl.emissive) || !r.F32(hl.radius) ||
				!r.F32(hl.heightOffset) || !r.F32(hl.parallaxFactor) || !r.F32(hl.fogDensityScale))
			{
				err = "DFW SKY_ horizon layer truncated";
				return false;
			}
			if (!isV2)
			{
				hl.texture = CanonicalizePath(hl.texture);
				hl.emissive = CanonicalizePath(hl.emissive);
			}
		}
		if ((out.sky.flags & kSkyFlagOrbitalPlanet) != 0u && r.Remaining() > 0)
		{
			auto& op = out.sky.orbital;
			if (!r.F32Array(op.dir, 3) || !r.F32(op.angularRadiusDeg) || !r.F32(op.atmoRatio) ||
				!r.F32Array(op.atmoColor, 3) || !r.F32(op.atmoThickness) ||
				!r.F32Array(op.surfaceColorA, 3) || !r.F32Array(op.surfaceColorB, 3) ||
				!r.F32Array(op.nightColor, 3) || !r.F32(op.cloudCoverage) || !r.F32(op.spinSpeed) ||
				!r.F32(op.starDensity) || !r.F32Array(op.ringNormal, 3) || !r.F32(op.ringInner) ||
				!r.F32(op.ringOuter) || !r.U32(op.style))
			{
				err = "DFW SKY_ orbital planet block truncated";
				return false;
			}
			if (r.Remaining() >= 12)
			{
				if (!r.F32Array(op.sunDir, 3))
				{
					err = "DFW SKY_ orbital planet sunDir truncated";
					return false;
				}
			}
		}
		if (!isV2)
		{
			out.sky.skyMaterial = CanonicalizePath(out.sky.skyMaterial);
			out.sky.cubemap = CanonicalizePath(out.sky.cubemap);
		}
		out.hasSky = true;
	}

	// FOGS
	if (const TableRec* rec = findChunk(kChunkFogs))
	{
		Reader r(data + rec->offset, rec->size);
		uint32_t count = 0;
		if (!r.I32(out.globalFog) || !r.U32(count) || count > kMaxFogs || !r.HasAtLeast(count, 64))
		{
			err = "DFW FOGS header invalid";
			return false;
		}
		out.fogs.resize(count);
		for (uint32_t i = 0; i < count; ++i)
		{
			auto& f = out.fogs[i];
			uint8_t hs = 0, p0 = 0, p1 = 0, p2 = 0;
			if (!r.String(f.material) || !r.F32Array(f.mins, 3) || !r.F32Array(f.maxs, 3) || !r.U8(hs) ||
				!r.U8(p0) || !r.U8(p1) || !r.U8(p2) || !r.F32Array(f.surfacePlane, 4) ||
				!r.F32Array(f.color, 3) || !r.F32(f.depthForOpaque))
			{
				err = "DFW FOGS entry truncated";
				return false;
			}
			if (!isV2)
				f.material = CanonicalizePath(f.material);
			f.hasSurface = (hs != 0);
		}
	}

	// ENTS
	if (const TableRec* rec = findChunk(kChunkEnts))
	{
		Reader r(data + rec->offset, rec->size);
		if (isV2)
		{
			uint32_t entCount = 0;
			if (!r.U32(entCount) || entCount > kMaxEntities || !r.HasAtLeast(entCount, 12))
			{
				err = "DFW ENTS entity count out of bounds";
				return false;
			}
			out.entityList.resize(entCount);
			for (uint32_t ei = 0; ei < entCount; ++ei)
			{
				auto& e = out.entityList[ei];
				uint32_t propCount = 0;
				if (!r.String(e.classname) || !r.I32(e.submodelIdx) || !r.U32(propCount) ||
					propCount > kMaxEntityProps || !r.HasAtLeast(propCount, 12))
				{
					err = "DFW ENTS entity header invalid or truncated";
					return false;
				}
				if (e.submodelIdx < -1 || e.submodelIdx == 0)
				{
					err = "DFW ENTS invalid submodelIdx";
					return false;
				}
				e.props.resize(propCount);
				for (uint32_t pi = 0; pi < propCount; ++pi)
				{
					auto& p = e.props[pi];
					uint8_t typeByte = 0, p0 = 0, p1 = 0, p2 = 0;
					if (!r.String(p.key) || !r.U8(typeByte) || !r.U8(p0) || !r.U8(p1) || !r.U8(p2))
					{
						err = "DFW ENTS property header truncated";
						return false;
					}
					if (typeByte > (uint8_t)EntityPropType::Bool)
					{
						err = "DFW ENTS unknown property type";
						return false;
					}
					p.type = (EntityPropType)typeByte;
					switch (p.type)
					{
					case EntityPropType::String:
						if (!r.String(p.strVal))
						{
							err = "DFW ENTS string property truncated";
							return false;
						}
						{
							int32_t starIdx = -1;
							if (EqIgnoreCase(p.key, "model") && TryParseSubmodelStar(p.strVal, starIdx))
							{
								err = "DFW v2 ENTS contains forbidden legacy '*N' submodel string";
								return false;
							}
						}
						break;
					case EntityPropType::Int:
						if (!r.I32(p.intVal))
						{
							err = "DFW ENTS int property truncated";
							return false;
						}
						break;
					case EntityPropType::Float:
						if (!r.F32(p.vecVal[0]))
						{
							err = "DFW ENTS float property truncated";
							return false;
						}
						break;
					case EntityPropType::Vec3:
						if (!r.F32Array(p.vecVal, 3))
						{
							err = "DFW ENTS vec3 property truncated";
							return false;
						}
						break;
					case EntityPropType::Vec4:
						if (!r.F32Array(p.vecVal, 4))
						{
							err = "DFW ENTS vec4 property truncated";
							return false;
						}
						break;
					case EntityPropType::Bool:
					{
						uint32_t bv = 0;
						if (!r.U32(bv))
						{
							err = "DFW ENTS bool property truncated";
							return false;
						}
						p.boolVal = (bv != 0);
						break;
					}
					}
				}
			}
			out.entities = FormatEntitiesToText(out.entityList);
		}
		else
		{
			uint32_t byteLen = 0;
			if (!r.U32(byteLen) || byteLen > kMaxEntitiesBytes || r.Remaining() < byteLen)
			{
				err = "DFW ENTS chunk invalid or truncated";
				return false;
			}
			out.entities.assign(reinterpret_cast<const char*>(r.data + r.pos), byteLen);
			if (!out.entities.empty())
				ParseLegacyEntitiesText(out.entities, out.entityList);
		}
	}

	// FLAR
	if (const TableRec* rec = findChunk(kChunkFlar))
	{
		Reader r(data + rec->offset, rec->size);
		uint32_t count = 0;
		if (!r.U32(count) || count > kMaxFlares || !r.HasAtLeast(count, 44))
		{
			err = "DFW FLAR count out of bounds";
			return false;
		}
		out.flares.resize(count);
		for (uint32_t i = 0; i < count; ++i)
		{
			auto& fl = out.flares[i];
			if (!r.U32(fl.materialIdx) || !r.F32Array(fl.origin, 3) || !r.F32Array(fl.normal, 3) ||
				!r.F32Array(fl.color, 3) || !r.I32(fl.fogNum))
			{
				err = "DFW FLAR entry truncated";
				return false;
			}
		}
	}

	// LITS
	if (const TableRec* rec = findChunk(kChunkLits))
	{
		Reader r(data + rec->offset, rec->size);
		uint32_t count = 0;
		if (!r.U32(count) || count > kMaxLights || !r.HasAtLeast(count, 60))
		{
			err = "DFW LITS count out of bounds";
			return false;
		}
		out.lights.resize(count);
		for (uint32_t i = 0; i < count; ++i)
		{
			auto& lt = out.lights[i];
			uint8_t typeByte = 0, p0 = 0, p1 = 0, p2 = 0;
			if (!r.String(lt.name) || !r.U8(typeByte) || !r.U8(p0) || !r.U8(p1) || !r.U8(p2) ||
				!r.F32Array(lt.position, 3) || !r.F32Array(lt.direction, 3) || !r.F32Array(lt.color, 3) ||
				!r.F32(lt.intensity) || !r.F32(lt.range) || !r.F32(lt.innerConeCos) || !r.F32(lt.outerConeCos))
			{
				err = "DFW LITS entry truncated";
				return false;
			}
			if (typeByte > (uint8_t)LightType::Spot)
			{
				err = "DFW LITS unknown light type";
				return false;
			}
			lt.type = (LightType)typeByte;
		}
	}

	// IBLP (IBL-02 reflection probes)
	if (const TableRec* rec = findChunk(kChunkIblp))
	{
		Reader r(data + rec->offset, rec->size);
		uint32_t count = 0;
		if (!r.U32(count) || count > kMaxIblProbes || !r.HasAtLeast(count, 20))
		{
			err = "DFW IBLP count out of bounds";
			return false;
		}
		out.probes.resize(count);
		for (uint32_t i = 0; i < count; ++i)
		{
			auto& pr = out.probes[i];
			if (!r.String(pr.name) || !r.F32Array(pr.origin, 3) || !r.F32(pr.radius))
			{
				err = "DFW IBLP entry truncated";
				return false;
			}
			if (!(pr.radius > 0.0f))
				pr.radius = 512.0f;
		}
	}

	// INST (MAP-01c 3D vegetation & prop instances)
	if (const TableRec* rec = findChunk(kChunkInst))
	{
		Reader r(data + rec->offset, rec->size);
		uint32_t modelCount = 0;
		if (!r.U32(modelCount) || modelCount > kMaxInstanceModels || !r.HasAtLeast(modelCount, 44))
		{
			err = "DFW INST model count out of bounds";
			return false;
		}
		out.instances.models.resize(modelCount);
		for (uint32_t i = 0; i < modelCount; ++i)
		{
			auto& m = out.instances.models[i];
			if (!r.String(m.path) || !r.F32Array(m.lodDistances, 4) ||
				!r.F32Array(m.boundsMin, 3) || !r.F32Array(m.boundsMax, 3))
			{
				err = "DFW INST model entry truncated";
				return false;
			}
			if (!isV2)
				m.path = CanonicalizePath(m.path);
		}
		uint32_t instCount = 0;
		if (!r.U32(instCount) || instCount > kMaxInstances || !r.HasAtLeast(instCount, 80))
		{
			err = "DFW INST instance count out of bounds";
			return false;
		}
		out.instances.instances.resize(instCount);
		for (uint32_t i = 0; i < instCount; ++i)
		{
			auto& inst = out.instances.instances[i];
			if (!r.U32(inst.modelIdx) || !r.F32Array(inst.transform, 12) ||
				!r.F32Array(inst.color, 4) || !r.F32(inst.cullRadius) ||
				!r.F32(inst.maxDist) || !r.U32(inst.flags))
			{
				err = "DFW INST instance entry truncated";
				return false;
			}
			if (inst.modelIdx >= modelCount)
			{
				err = "DFW INST instance modelIdx out of bounds";
				return false;
			}
		}
		if (!r.Bvh(out.instances.bvh, out.instances.instanceOrder, instCount, err))
			return false;
	}

	// Preserve unknown chunks verbatim and emit warnings (FMT-PROFILE).
	// ROOF (VOL-07 / VOL-08)
	if (const TableRec* rec = findChunk(kChunkRoof))
	{
		Reader r(data + rec->offset, rec->size);
		uint32_t rw = 0, rh = 0;
		float minX = 0.0f, minY = 0.0f, maxX = 0.0f, maxY = 0.0f;
		if (!r.U32(rw) || !r.U32(rh) || rw == 0 || rh == 0 || rw > kMaxRoofDim || rh > kMaxRoofDim ||
			!r.F32(minX) || !r.F32(minY) || !r.F32(maxX) || !r.F32(maxY))
		{
			err = "DFW ROOF header invalid or truncated";
			return false;
		}
		const size_t cellCount = (size_t)rw * (size_t)rh;
		if (!r.HasAtLeast(cellCount, 4))
		{
			err = "DFW ROOF payload truncated";
			return false;
		}
		out.roof.width = rw;
		out.roof.height = rh;
		out.roof.minX = minX;
		out.roof.minY = minY;
		out.roof.maxX = maxX;
		out.roof.maxY = maxY;
		out.roof.roofZ.resize(cellCount);
		if (!r.F32Array(out.roof.roofZ.data(), cellCount))
		{
			err = "DFW ROOF payload truncated";
			return false;
		}
	}

	for (const auto& t : table)
	{
		switch (t.id)
		{
		case kChunkInfo:
		case kChunkMats:
		case kChunkModl:
		case kChunkRegn:
		case kChunkArea:
		case kChunkVis:
		case kChunkClst:
		case kChunkGeom:
		case kChunkColl:
		case kChunkSky:
		case kChunkFogs:
		case kChunkEnts:
		case kChunkFlar:
		case kChunkLits:
		case kChunkIblp:
		case kChunkInst:
		case kChunkRoof:
			break;
		default:
		{
			UnknownChunk u;
			u.id = t.id;
			u.bytes.assign(data + t.offset, data + t.offset + t.size);
			out.unknown.push_back(std::move(u));
			if (warnings)
			{
				warnings->push_back("unknown DFW chunk '" + FourCCToString(t.id) + "' (" +
									std::to_string(t.size) + " bytes) skipped");
			}
			break;
		}
		}
	}

	return true;
}

bool ReadFile(const std::string& path, World& out, std::string& err, std::vector<std::string>* warnings)
{
	FILE* f = std::fopen(path.c_str(), "rb");
	if (!f)
	{
		err = "DFW failed to open file: " + path;
		return false;
	}
	if (std::fseek(f, 0, SEEK_END) != 0)
	{
		std::fclose(f);
		err = "DFW failed to seek file: " + path;
		return false;
	}
	const long sz = std::ftell(f);
	if (sz < 0 || std::fseek(f, 0, SEEK_SET) != 0)
	{
		std::fclose(f);
		err = "DFW failed to size file: " + path;
		return false;
	}
	std::vector<uint8_t> buf((size_t)sz);
	if (sz > 0 && std::fread(buf.data(), 1, (size_t)sz, f) != (size_t)sz)
	{
		std::fclose(f);
		err = "DFW failed reading file: " + path;
		return false;
	}
	std::fclose(f);
	return ReadBytes(buf.data(), buf.size(), out, err, warnings);
}

namespace
{

bool ParseModlChunk(const uint8_t* chunkData, size_t chunkSize, bool isV2, std::vector<Model>& outModels, std::string& err)
{
	Reader r(chunkData, chunkSize);
	uint32_t count = 0;
	if (!r.U32(count) || count > kMaxModels || !r.HasAtLeast(count, 52))
	{
		err = "DFW MODL count out of bounds";
		return false;
	}
	outModels.resize(count);
	for (uint32_t i = 0; i < count; ++i)
	{
		auto& m = outModels[i];
		if (!r.F32Array(m.mins, 3) || !r.F32Array(m.maxs, 3) || !r.U32(m.firstCluster) ||
			!r.U32(m.clusterCount) || !r.U32(m.firstBrush) || !r.U32(m.brushCount) ||
			!r.U32(m.firstColMesh) || !r.U32(m.colMeshCount) || !r.U32(m.contents))
		{
			err = "DFW MODL entry truncated";
			return false;
		}
		if (isV2)
		{
			if ((m.contents & ~kContentKnownMask) != 0)
			{
				err = "DFW MODL entry has unknown content flag bits";
				return false;
			}
		}
		else
		{
			m.contents = SanitizeContentFlags(m.contents);
		}
	}
	return true;
}

bool ParseCollChunk(const uint8_t* chunkData, size_t chunkSize, bool isV2, CollisionData& outCollision, std::string& err)
{
	Reader r(chunkData, chunkSize);
	uint32_t planeCount = 0;
	if (!r.U32(planeCount) || planeCount > kMaxPlanes || !r.HasAtLeast(planeCount, 16))
	{
		err = "DFW COLL plane count out of bounds";
		return false;
	}
	outCollision.planes.resize(planeCount);
	for (uint32_t i = 0; i < planeCount; ++i)
	{
		if (!r.F32Array(outCollision.planes[i].normal, 3) || !r.F32(outCollision.planes[i].dist))
		{
			err = "DFW COLL plane truncated";
			return false;
		}
	}

	uint32_t sideCount = 0;
	if (!r.U32(sideCount) || sideCount > kMaxBrushSides || !r.HasAtLeast(sideCount, 12))
	{
		err = "DFW COLL brushside count out of bounds";
		return false;
	}
	outCollision.brushSides.resize(sideCount);
	for (uint32_t i = 0; i < sideCount; ++i)
	{
		auto& s = outCollision.brushSides[i];
		if (!r.U32(s.planeNum) || !r.U32(s.surfaceFlags) || !r.U32(s.materialIdx) ||
			s.planeNum >= planeCount)
		{
			err = "DFW COLL brushside invalid or truncated";
			return false;
		}
		if (isV2)
		{
			if ((s.surfaceFlags & ~kSurfKnownMask) != 0)
			{
				err = "DFW COLL brushside has unknown surface flag bits";
				return false;
			}
		}
		else
		{
			s.surfaceFlags = SanitizeSurfaceFlags(s.surfaceFlags);
		}
	}

	uint32_t brushCount = 0;
	if (!r.U32(brushCount) || brushCount > kMaxBrushes || !r.HasAtLeast(brushCount, 36))
	{
		err = "DFW COLL brush count out of bounds";
		return false;
	}
	outCollision.brushes.resize(brushCount);
	for (uint32_t i = 0; i < brushCount; ++i)
	{
		auto& b = outCollision.brushes[i];
		if (!r.U32(b.firstSide) || !r.U32(b.sideCount) || !r.U32(b.contentFlags) || !r.F32Array(b.mins, 3) ||
			!r.F32Array(b.maxs, 3))
		{
			err = "DFW COLL brush truncated";
			return false;
		}
		if (b.firstSide > sideCount || b.sideCount > sideCount - b.firstSide)
		{
			err = "DFW COLL brush side range out of bounds";
			return false;
		}
		if (isV2)
		{
			if ((b.contentFlags & ~kContentKnownMask) != 0)
			{
				err = "DFW COLL brush has unknown content flag bits";
				return false;
			}
		}
		else
		{
			b.contentFlags = SanitizeContentFlags(b.contentFlags);
		}
	}

	uint32_t colMeshCount = 0;
	if (!r.U32(colMeshCount) || colMeshCount > kMaxColMeshes || !r.HasAtLeast(colMeshCount, 52))
	{
		err = "DFW COLL mesh count out of bounds";
		return false;
	}
	outCollision.meshes.resize(colMeshCount);
	for (uint32_t i = 0; i < colMeshCount; ++i)
	{
		auto& cm = outCollision.meshes[i];
		uint32_t vc = 0, ic = 0;
		if (!r.F32Array(cm.mins, 3) || !r.F32Array(cm.maxs, 3) || !r.U32(cm.contentFlags) ||
			!r.U32(cm.surfaceFlags) || !r.U32(cm.materialIdx) || !r.U32(vc) || !r.U32(ic) ||
			vc > kMaxClusterVerts || ic > kMaxClusterIndices || (ic % 3) != 0)
		{
			err = "DFW COLL mesh header invalid or truncated";
			return false;
		}
		if (isV2)
		{
			if ((cm.contentFlags & ~kContentKnownMask) != 0 || (cm.surfaceFlags & ~kSurfKnownMask) != 0)
			{
				err = "DFW COLL mesh has unknown surface or content flag bits";
				return false;
			}
		}
		else
		{
			cm.contentFlags = SanitizeContentFlags(cm.contentFlags);
			cm.surfaceFlags = SanitizeSurfaceFlags(cm.surfaceFlags);
		}
		if (r.Remaining() < (uint64_t)vc * 12 + (uint64_t)ic * 4)
		{
			err = "DFW COLL mesh vertices or indices truncated";
			return false;
		}
		cm.vertices.resize((size_t)vc * 3);
		cm.indices.resize(ic);
		if (!r.F32Array(cm.vertices.data(), cm.vertices.size()))
		{
			err = "DFW COLL mesh vertices truncated";
			return false;
		}
		for (uint32_t k = 0; k < ic; ++k)
		{
			if (!r.U32(cm.indices[k]) || cm.indices[k] >= vc)
			{
				err = "DFW COLL mesh index out of bounds";
				return false;
			}
		}
		if (!r.Bvh(cm.triBvh, cm.triOrder, ic / 3, err))
			return false;
	}

	if (!r.Bvh(outCollision.brushBvh, outCollision.brushOrder, brushCount, err))
		return false;
	if (!r.Bvh(outCollision.meshBvh, outCollision.meshOrder, colMeshCount, err))
		return false;
	return true;
}

struct WorldCacheKey
{
	size_t size = 0;
	uint64_t hashA = 0;
	uint64_t hashB = 0;

	bool operator==(const WorldCacheKey& o) const
	{
		return size == o.size && hashA == o.hashA && hashB == o.hashB;
	}
};

struct WorldCacheSlot
{
	std::mutex mtx;
	WorldCacheKey key{};
	std::shared_ptr<const World> world;
};

WorldCacheSlot& GetWorldCache()
{
	static WorldCacheSlot slot;
	return slot;
}

WorldCacheKey ComputeWorldCacheKey(const uint8_t* data, size_t size)
{
	uint64_t h1 = 0xcbf29ce484222325ULL ^ static_cast<uint64_t>(size);
	uint64_t h2 = 0x9e3779b97f4a7c15ULL ^ (static_cast<uint64_t>(size) * 0xbf58476d1ce4e5b9ULL);
	if (data && size > 0)
	{
		size_t i = 0;
		for (; i + 8 <= size; i += 8)
		{
			uint64_t word = 0;
			std::memcpy(&word, data + i, 8);
			h1 = (h1 ^ word) * 0x100000001b3ULL;
			h2 = (h2 ^ word) * 0x94d049bb133111ebULL;
			h2 ^= (h2 >> 31);
		}
		if (i < size)
		{
			uint64_t tail = 0;
			std::memcpy(&tail, data + i, size - i);
			h1 = (h1 ^ tail) * 0x100000001b3ULL;
			h2 = (h2 ^ tail) * 0x94d049bb133111ebULL;
			h2 ^= (h2 >> 31);
		}
	}
	return WorldCacheKey{ size, h1, h2 };
}

} // namespace

std::shared_ptr<const World> ReadCached(const uint8_t* data,
										size_t size,
										std::string& err,
										std::vector<std::string>* warnings)
{
	err.clear();
	if (warnings)
		warnings->clear();
	if (!data || size < 16)
	{
		err = "DFW file too small for 16-byte header";
		return nullptr;
	}

	const WorldCacheKey key = ComputeWorldCacheKey(data, size);
	auto& cache = GetWorldCache();
	{
		std::lock_guard<std::mutex> lock(cache.mtx);
		if (cache.world && cache.key == key)
			return cache.world;
	}

	auto parsed = std::make_shared<World>();
	if (!ReadBytes(data, size, *parsed, err, warnings, ReadOptions{}))
		return nullptr;

	std::shared_ptr<const World> immutable = std::move(parsed);
	std::shared_ptr<const World> evicted;
	{
		std::lock_guard<std::mutex> lock(cache.mtx);
		evicted = std::move(cache.world);
		cache.key = key;
		cache.world = immutable;
	}
	evicted.reset();
	return immutable;
}

void ClearWorldCache()
{
	auto& cache = GetWorldCache();
	std::shared_ptr<const World> evicted;
	{
		std::lock_guard<std::mutex> lock(cache.mtx);
		evicted = std::move(cache.world);
		cache.key = WorldCacheKey{};
	}
	evicted.reset();
}

bool ReadCollisionBytes(const uint8_t* data,
						size_t size,
						std::vector<Model>& outModels,
						CollisionData& outCollision,
						std::string& err)
{
	outModels.clear();
	outCollision = CollisionData{};
	err.clear();

	if (!data || size < 16)
	{
		err = "DFW file too small for 16-byte header";
		return false;
	}

	Reader hdr(data, size);
	uint32_t magic = 0;
	uint16_t major = 0, minor = 0;
	uint32_t chunkCount = 0;
	uint8_t prof[4] = {};
	if (!hdr.U32(magic) || !hdr.U16(major) || !hdr.U16(minor) || !hdr.U32(chunkCount) || !hdr.Bytes(prof, 4))
	{
		err = "DFW header truncated";
		return false;
	}
	if (magic != kMagic)
	{
		err = "DFW bad magic (expected 'DFW\\0')";
		return false;
	}
	if (prof[0] != (uint8_t)kProfileTag[0] || prof[1] != (uint8_t)kProfileTag[1] ||
		prof[2] != (uint8_t)kProfileTag[2] || prof[3] != kProfileRev)
	{
		err = "DFW profile mismatch (expected DF3 rev 1)";
		return false;
	}
	if (major != kMajor && major != kMajorV1)
	{
		err = "DFW unsupported major version " + std::to_string(major);
		return false;
	}
	const bool isV2 = (major == kMajor);
	if (chunkCount > kMaxChunks || size < 16 + (size_t)chunkCount * 12)
	{
		err = "DFW chunk table invalid or truncated";
		return false;
	}

	const size_t minPayloadOffset = 16 + (size_t)chunkCount * 12;
	uint32_t modlOff = 0, modlSize = 0;
	bool hasModl = false;
	uint32_t collOff = 0, collSize = 0;
	bool hasColl = false;
	for (uint32_t i = 0; i < chunkCount; ++i)
	{
		uint32_t id = 0, off = 0, sz = 0;
		if (!hdr.U32(id) || !hdr.U32(off) || !hdr.U32(sz))
		{
			err = "DFW chunk table entry truncated";
			return false;
		}
		if ((off & 3u) != 0 || off < minPayloadOffset || off > size || sz > size - off)
		{
			err = "DFW chunk out of file bounds";
			return false;
		}
		if (id == kChunkModl)
		{
			modlOff = off;
			modlSize = sz;
			hasModl = true;
		}
		else if (id == kChunkColl)
		{
			collOff = off;
			collSize = sz;
			hasColl = true;
		}
	}

	if (!hasModl)
	{
		err = "DFW missing mandatory MODL chunk";
		return false;
	}
	if (!ParseModlChunk(data + modlOff, modlSize, isV2, outModels, err))
		return false;
	if (hasColl)
	{
		if (!ParseCollChunk(data + collOff, collSize, isV2, outCollision, err))
			return false;
	}

	for (const auto& m : outModels)
	{
		if (m.firstBrush > outCollision.brushes.size() ||
			m.brushCount > outCollision.brushes.size() - m.firstBrush ||
			m.firstColMesh > outCollision.meshes.size() ||
			m.colMeshCount > outCollision.meshes.size() - m.firstColMesh)
		{
			err = "DFW MODL references out-of-range brush/colMesh slice";
			return false;
		}
	}
	return true;
}

bool ReadCollisionFile(const std::string& path,
					   std::vector<Model>& outModels,
					   CollisionData& outCollision,
					   std::string& err)
{
	outModels.clear();
	outCollision = CollisionData{};
	err.clear();

	FILE* f = std::fopen(path.c_str(), "rb");
	if (!f)
	{
		err = "DFW failed to open file: " + path;
		return false;
	}
	if (std::fseek(f, 0, SEEK_END) != 0)
	{
		std::fclose(f);
		err = "DFW failed to seek file: " + path;
		return false;
	}
	const long fileSize = std::ftell(f);
	if (fileSize < 16 || std::fseek(f, 0, SEEK_SET) != 0)
	{
		std::fclose(f);
		err = "DFW file too small for header: " + path;
		return false;
	}

	uint8_t hdrBytes[16] = {};
	if (std::fread(hdrBytes, 1, 16, f) != 16)
	{
		std::fclose(f);
		err = "DFW failed reading header: " + path;
		return false;
	}
	Reader hdr(hdrBytes, 16);
	uint32_t magic = 0;
	uint16_t major = 0, minor = 0;
	uint32_t chunkCount = 0;
	uint8_t prof[4] = {};
	hdr.U32(magic);
	hdr.U16(major);
	hdr.U16(minor);
	hdr.U32(chunkCount);
	hdr.Bytes(prof, 4);
	if (magic != kMagic || (major != kMajor && major != kMajorV1) ||
		prof[0] != (uint8_t)kProfileTag[0] || prof[1] != (uint8_t)kProfileTag[1] ||
		prof[2] != (uint8_t)kProfileTag[2] || prof[3] != kProfileRev ||
		chunkCount > kMaxChunks || (size_t)fileSize < 16 + (size_t)chunkCount * 12)
	{
		std::fclose(f);
		err = "DFW invalid header or chunk table: " + path;
		return false;
	}
	const bool isV2 = (major == kMajor);

	std::vector<uint8_t> tableBytes((size_t)chunkCount * 12);
	if (chunkCount > 0 && std::fread(tableBytes.data(), 1, tableBytes.size(), f) != tableBytes.size())
	{
		std::fclose(f);
		err = "DFW failed reading chunk table: " + path;
		return false;
	}
	Reader tr(tableBytes.data(), tableBytes.size());
	const size_t minPayloadOffset = 16 + tableBytes.size();
	uint32_t modlOff = 0, modlSize = 0;
	bool hasModl = false;
	uint32_t collOff = 0, collSize = 0;
	bool hasColl = false;
	for (uint32_t i = 0; i < chunkCount; ++i)
	{
		uint32_t id = 0, off = 0, sz = 0;
		tr.U32(id);
		tr.U32(off);
		tr.U32(sz);
		if ((off & 3u) != 0 || off < minPayloadOffset || off > (size_t)fileSize || sz > (size_t)fileSize - off)
		{
			std::fclose(f);
			err = "DFW chunk out of file bounds: " + path;
			return false;
		}
		if (id == kChunkModl)
		{
			modlOff = off;
			modlSize = sz;
			hasModl = true;
		}
		else if (id == kChunkColl)
		{
			collOff = off;
			collSize = sz;
			hasColl = true;
		}
	}
	if (!hasModl)
	{
		std::fclose(f);
		err = "DFW missing mandatory MODL chunk: " + path;
		return false;
	}

	std::vector<uint8_t> modlBuf(modlSize);
	if (modlSize > 0)
	{
		if (std::fseek(f, (long)modlOff, SEEK_SET) != 0 || std::fread(modlBuf.data(), 1, modlSize, f) != modlSize)
		{
			std::fclose(f);
			err = "DFW failed reading MODL chunk: " + path;
			return false;
		}
	}
	std::vector<uint8_t> collBuf(hasColl ? collSize : 0);
	if (hasColl && collSize > 0)
	{
		if (std::fseek(f, (long)collOff, SEEK_SET) != 0 || std::fread(collBuf.data(), 1, collSize, f) != collSize)
		{
			std::fclose(f);
			err = "DFW failed reading COLL chunk: " + path;
			return false;
		}
	}
	std::fclose(f);

	if (!ParseModlChunk(modlBuf.data(), modlBuf.size(), isV2, outModels, err))
		return false;
	if (hasColl && !ParseCollChunk(collBuf.data(), collBuf.size(), isV2, outCollision, err))
		return false;
	for (const auto& m : outModels)
	{
		if (m.firstBrush > outCollision.brushes.size() ||
			m.brushCount > outCollision.brushes.size() - m.firstBrush ||
			m.firstColMesh > outCollision.meshes.size() ||
			m.colMeshCount > outCollision.meshes.size() - m.firstColMesh)
		{
			err = "DFW MODL references out-of-range brush/colMesh slice";
			return false;
		}
	}
	return true;
}

void BuildRoofDepthMap(const World& world, RoofDepthData& out, uint32_t maxDim, bool requireSky)
{
	out = RoofDepthData{};

	auto isSkyMaterial = [&](uint32_t matIdx, uint32_t clusterFlags) -> bool {
		if ((clusterFlags & kSurfSky) != 0)
			return true;
		if (matIdx < world.materials.size())
		{
			const Material& m = world.materials[matIdx];
			if ((m.surfaceFlags & kSurfSky) != 0)
				return true;
			if (m.name.rfind("skies/", 0) == 0 || m.name.rfind("textures/skies/", 0) == 0 ||
				m.name.rfind("texture/skies/", 0) == 0)
				return true;
		}
		return false;
	};

	auto isSolidRoofCluster = [&](const Cluster& cl) -> bool {
		if (cl.modelIdx != 0 || cl.lods.empty() || cl.positions.size() < 9)
			return false;
		if (isSkyMaterial(cl.materialIdx, cl.surfaceFlags))
			return false;
		uint32_t sf = cl.surfaceFlags;
		if (cl.materialIdx < world.materials.size())
		{
			const Material& m = world.materials[cl.materialIdx];
			sf |= m.surfaceFlags;
			if (m.name.rfind("system/", 0) == 0 || m.name.rfind("textures/system/", 0) == 0 ||
				m.name.rfind("texture/system/", 0) == 0 || m.name.rfind("fogs/", 0) == 0 ||
				m.name.rfind("textures/fogs/", 0) == 0 || m.name.rfind("texture/fogs/", 0) == 0)
			{
				return false;
			}
		}
		if ((sf & (kSurfNoDraw | kSurfNoImpact)) != 0)
			return false;
		return true;
	};

	bool hasSkySurface = world.hasSky;
	float minX = 1.0e30f, minY = 1.0e30f;
	float maxX = -1.0e30f, maxY = -1.0e30f;
	bool hasAnySolid = false;

	for (const Cluster& cl : world.clusters)
	{
		if (cl.modelIdx == 0 && isSkyMaterial(cl.materialIdx, cl.surfaceFlags))
			hasSkySurface = true;
		if (!isSolidRoofCluster(cl))
			continue;
		const size_t vcount = cl.positions.size() / 3;
		for (size_t v = 0; v < vcount; ++v)
		{
			const float x = cl.positions[v * 3 + 0];
			const float y = cl.positions[v * 3 + 1];
			if (x < minX) minX = x;
			if (y < minY) minY = y;
			if (x > maxX) maxX = x;
			if (y > maxY) maxY = y;
			hasAnySolid = true;
		}
	}

	if (!hasAnySolid || (requireSky && !hasSkySurface))
		return;

	minX -= 16.0f;
	minY -= 16.0f;
	maxX += 16.0f;
	maxY += 16.0f;

	const float spanX = maxX - minX;
	const float spanY = maxY - minY;
	if (!(spanX > 1.0f) || !(spanY > 1.0f))
		return;

	const uint32_t dimLimit = std::max<uint32_t>(32u, std::min<uint32_t>(maxDim, kMaxRoofDim));
	const float maxSpan = std::max(spanX, spanY);
	const float cellSize = std::max(16.0f, maxSpan / static_cast<float>(dimLimit));
	const uint32_t w = std::max<uint32_t>(32u, std::min<uint32_t>(dimLimit, (uint32_t)std::ceil(spanX / cellSize)));
	const uint32_t h = std::max<uint32_t>(32u, std::min<uint32_t>(dimLimit, (uint32_t)std::ceil(spanY / cellSize)));

	out.width = w;
	out.height = h;
	out.minX = minX;
	out.minY = minY;
	out.maxX = maxX;
	out.maxY = maxY;
	out.roofZ.assign((size_t)w * (size_t)h, kRoofNoOccluderZ);

	const float invSpanX = 1.0f / spanX;
	const float invSpanY = 1.0f / spanY;
	const float stepX = spanX / static_cast<float>(w);
	const float stepY = spanY / static_cast<float>(h);

	for (const Cluster& cl : world.clusters)
	{
		if (!isSolidRoofCluster(cl))
			continue;
		const std::vector<uint32_t>& idx = cl.lods[0].indices;
		const size_t vcount = cl.positions.size() / 3;
		const size_t triCount = idx.size() / 3;
		for (size_t t = 0; t < triCount; ++t)
		{
			const uint32_t i0 = idx[t * 3 + 0];
			const uint32_t i1 = idx[t * 3 + 1];
			const uint32_t i2 = idx[t * 3 + 2];
			if (i0 >= vcount || i1 >= vcount || i2 >= vcount)
				continue;

			const float x0 = cl.positions[i0 * 3 + 0];
			const float y0 = cl.positions[i0 * 3 + 1];
			const float z0 = cl.positions[i0 * 3 + 2];
			const float x1 = cl.positions[i1 * 3 + 0];
			const float y1 = cl.positions[i1 * 3 + 1];
			const float z1 = cl.positions[i1 * 3 + 2];
			const float x2 = cl.positions[i2 * 3 + 0];
			const float y2 = cl.positions[i2 * 3 + 1];
			const float z2 = cl.positions[i2 * 3 + 2];

			const float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
			if (std::fabs(area) < 1e-3f)
				continue;
			const float invArea = 1.0f / area;

			const float triMinX = std::min(x0, std::min(x1, x2));
			const float triMaxX = std::max(x0, std::max(x1, x2));
			const float triMinY = std::min(y0, std::min(y1, y2));
			const float triMaxY = std::max(y0, std::max(y1, y2));

			int ix0 = (int)std::floor((triMinX - minX) * invSpanX * (float)w) - 1;
			int ix1 = (int)std::ceil((triMaxX - minX) * invSpanX * (float)w) + 1;
			int iy0 = (int)std::floor((triMinY - minY) * invSpanY * (float)h) - 1;
			int iy1 = (int)std::ceil((triMaxY - minY) * invSpanY * (float)h) + 1;

			if (ix0 < 0) ix0 = 0;
			if (iy0 < 0) iy0 = 0;
			if (ix1 >= (int)w) ix1 = (int)w - 1;
			if (iy1 >= (int)h) iy1 = (int)h - 1;

			for (int iy = iy0; iy <= iy1; ++iy)
			{
				const float cy = minY + ((float)iy + 0.5f) * stepY;
				float* row = out.roofZ.data() + (size_t)iy * (size_t)w;
				for (int ix = ix0; ix <= ix1; ++ix)
				{
					const float cx = minX + ((float)ix + 0.5f) * stepX;
					const float w0 = ((x1 - cx) * (y2 - cy) - (x2 - cx) * (y1 - cy)) * invArea;
					const float w1 = ((x2 - cx) * (y0 - cy) - (x0 - cx) * (y2 - cy)) * invArea;
					const float w2 = 1.0f - w0 - w1;
					if (w0 >= -1e-3f && w1 >= -1e-3f && w2 >= -1e-3f)
					{
						const float z = w0 * z0 + w1 * z1 + w2 * z2;
						if (z > row[ix])
							row[ix] = z;
					}
				}
			}
		}
	}
}

} // namespace dfw
