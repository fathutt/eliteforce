/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/glb_io.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <sstream>
#include <variant>

namespace df3convert
{

namespace
{

constexpr uint32_t kGlbMagic = 0x46546C67u;   // "glTF"
constexpr uint32_t kGlbChunkJson = 0x4E4F534Au; // "JSON"
constexpr uint32_t kGlbChunkBin = 0x004E4942u;  // "BIN\0"

inline void Q3PosToGltf(const float q[3], float out[3])
{
	out[0] = q[1] * kMetresPerUnit;
	out[1] = q[2] * kMetresPerUnit;
	out[2] = q[0] * kMetresPerUnit;
}

inline void Q3DirToGltf(const float q[3], float out[3])
{
	out[0] = q[1];
	out[1] = q[2];
	out[2] = q[0];
}

inline void GltfPosToQ3(const float g[3], float out[3])
{
	const float inv = 1.0f / kMetresPerUnit;
	out[0] = g[2] * inv;
	out[1] = g[0] * inv;
	out[2] = g[1] * inv;
}

inline void GltfDirToQ3(const float g[3], float out[3])
{
	out[0] = g[2];
	out[1] = g[0];
	out[2] = g[1];
}

std::string JsonEscape(const std::string& s)
{
	std::string r;
	r.reserve(s.size() + 2);
	r.push_back('"');
	for (unsigned char c : s)
	{
		if (c == '"' || c == '\\')
		{
			r.push_back('\\');
			r.push_back((char)c);
		}
		else if (c < 0x20)
		{
			char buf[8];
			std::snprintf(buf, sizeof(buf), "\\u%04x", (unsigned)c);
			r += buf;
		}
		else
		{
			r.push_back((char)c);
		}
	}
	r.push_back('"');
	return r;
}

std::string LowerStem(const std::string& s)
{
	std::string r;
	r.reserve(s.size());
	for (char c : s)
		r.push_back(c == '\\' ? '/' : (char)std::tolower((unsigned char)c));
	return r;
}

void AppendU32(std::vector<uint8_t>& out, uint32_t v)
{
	out.push_back((uint8_t)(v & 0xFFu));
	out.push_back((uint8_t)((v >> 8) & 0xFFu));
	out.push_back((uint8_t)((v >> 16) & 0xFFu));
	out.push_back((uint8_t)((v >> 24) & 0xFFu));
}

uint32_t ReadU32(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint16_t ReadU16(const uint8_t* p)
{
	return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

float ReadF32(const uint8_t* p)
{
	uint32_t bits = ReadU32(p);
	float f = 0.0f;
	std::memcpy(&f, &bits, sizeof(f));
	return f;
}

// ---------------------------------------------------------------------------
// Minimal strict JSON DOM parser for reading glTF 2.0 JSON chunk.

struct JsonVal;
using JsonArr = std::vector<JsonVal>;
using JsonObj = std::map<std::string, JsonVal>;

struct JsonVal
{
	std::variant<std::nullptr_t, bool, double, std::string, JsonArr, JsonObj> v = nullptr;

	bool IsObj() const { return std::holds_alternative<JsonObj>(v); }
	bool IsArr() const { return std::holds_alternative<JsonArr>(v); }
	bool IsStr() const { return std::holds_alternative<std::string>(v); }
	bool IsNum() const { return std::holds_alternative<double>(v); }

	const JsonObj* AsObj() const { return std::get_if<JsonObj>(&v); }
	const JsonArr* AsArr() const { return std::get_if<JsonArr>(&v); }
	const std::string* AsStr() const { return std::get_if<std::string>(&v); }
	double AsNum(double def = 0.0) const
	{
		const double* p = std::get_if<double>(&v);
		return p ? *p : def;
	}
	int64_t AsInt(int64_t def = 0) const
	{
		const double* p = std::get_if<double>(&v);
		return p ? (int64_t)std::llround(*p) : def;
	}
	const JsonVal* Get(const char* key) const
	{
		const auto* o = AsObj();
		if (!o)
			return nullptr;
		auto it = o->find(key);
		return (it != o->end()) ? &it->second : nullptr;
	}
};

class JsonParser
{
public:
	const char* s = nullptr;
	size_t n = 0;
	size_t p = 0;

	JsonParser(const char* data, size_t len) : s(data), n(len), p(0) {}

	void SkipWs()
	{
		while (p < n && (s[p] == ' ' || s[p] == '\t' || s[p] == '\r' || s[p] == '\n'))
			++p;
	}

	bool Parse(JsonVal& out)
	{
		SkipWs();
		if (p >= n)
			return false;
		const char c = s[p];
		if (c == '{')
			return ParseObj(out);
		if (c == '[')
			return ParseArr(out);
		if (c == '"')
		{
			std::string str;
			if (!ParseStr(str))
				return false;
			out.v = std::move(str);
			return true;
		}
		if (c == 't' && p + 4 <= n && std::memcmp(s + p, "true", 4) == 0)
		{
			p += 4;
			out.v = true;
			return true;
		}
		if (c == 'f' && p + 5 <= n && std::memcmp(s + p, "false", 5) == 0)
		{
			p += 5;
			out.v = false;
			return true;
		}
		if (c == 'n' && p + 4 <= n && std::memcmp(s + p, "null", 4) == 0)
		{
			p += 4;
			out.v = nullptr;
			return true;
		}
		if (c == '-' || (c >= '0' && c <= '9'))
		{
			char* endPtr = nullptr;
			std::string tmp(s + p, std::min<size_t>(64, n - p));
			const double val = std::strtod(tmp.c_str(), &endPtr);
			if (!endPtr || endPtr == tmp.c_str())
				return false;
			p += (size_t)(endPtr - tmp.c_str());
			out.v = val;
			return true;
		}
		return false;
	}

	bool ParseStr(std::string& out)
	{
		if (p >= n || s[p] != '"')
			return false;
		++p;
		out.clear();
		while (p < n)
		{
			const char c = s[p++];
			if (c == '"')
				return true;
			if (c == '\\')
			{
				if (p >= n)
					return false;
				const char e = s[p++];
				switch (e)
				{
				case '"': out.push_back('"'); break;
				case '\\': out.push_back('\\'); break;
				case '/': out.push_back('/'); break;
				case 'b': out.push_back('\b'); break;
				case 'f': out.push_back('\f'); break;
				case 'n': out.push_back('\n'); break;
				case 'r': out.push_back('\r'); break;
				case 't': out.push_back('\t'); break;
				case 'u':
				{
					if (p + 4 > n)
						return false;
					unsigned cp = 0;
					for (int k = 0; k < 4; ++k)
					{
						char h = s[p++];
						cp <<= 4;
						if (h >= '0' && h <= '9')
							cp |= (unsigned)(h - '0');
						else if (h >= 'a' && h <= 'f')
							cp |= (unsigned)(10 + h - 'a');
						else if (h >= 'A' && h <= 'F')
							cp |= (unsigned)(10 + h - 'A');
						else
							return false;
					}
					if (cp < 0x80)
						out.push_back((char)cp);
					else
						out.push_back('?');
					break;
				}
				default: return false;
				}
			}
			else
			{
				out.push_back(c);
			}
		}
		return false;
	}

	bool ParseArr(JsonVal& out)
	{
		++p;
		JsonArr arr;
		SkipWs();
		if (p < n && s[p] == ']')
		{
			++p;
			out.v = std::move(arr);
			return true;
		}
		while (p < n)
		{
			JsonVal elem;
			if (!Parse(elem))
				return false;
			arr.push_back(std::move(elem));
			SkipWs();
			if (p < n && s[p] == ',')
			{
				++p;
				continue;
			}
			if (p < n && s[p] == ']')
			{
				++p;
				out.v = std::move(arr);
				return true;
			}
			return false;
		}
		return false;
	}

	bool ParseObj(JsonVal& out)
	{
		++p;
		JsonObj obj;
		SkipWs();
		if (p < n && s[p] == '}')
		{
			++p;
			out.v = std::move(obj);
			return true;
		}
		while (p < n)
		{
			SkipWs();
			std::string key;
			if (!ParseStr(key))
				return false;
			SkipWs();
			if (p >= n || s[p] != ':')
				return false;
			++p;
			JsonVal val;
			if (!Parse(val))
				return false;
			obj.emplace(std::move(key), std::move(val));
			SkipWs();
			if (p < n && s[p] == ',')
			{
				++p;
				continue;
			}
			if (p < n && s[p] == '}')
			{
				++p;
				out.v = std::move(obj);
				return true;
			}
			return false;
		}
		return false;
	}
};

struct AccessorInfo
{
	const uint8_t* base = nullptr;
	size_t stride = 0;
	uint32_t count = 0;
	int componentType = 0;
	int numComponents = 0;
	bool normalized = false;
};

int NumComponentsForType(const std::string& t)
{
	if (t == "SCALAR")
		return 1;
	if (t == "VEC2")
		return 2;
	if (t == "VEC3")
		return 3;
	if (t == "VEC4")
		return 4;
	return 0;
}

size_t BytesForCompType(int ct)
{
	switch (ct)
	{
	case 5120: // BYTE
	case 5121: // UNSIGNED_BYTE
		return 1;
	case 5122: // SHORT
	case 5123: // UNSIGNED_SHORT
		return 2;
	case 5125: // UNSIGNED_INT
	case 5126: // FLOAT
		return 4;
	default:
		return 0;
	}
}

bool ResolveAccessor(const JsonArr& accessors,
					 const JsonArr& bufferViews,
					 const uint8_t* binData,
					 size_t binSize,
					 int64_t accIdx,
					 AccessorInfo& out,
					 std::string& err)
{
	if (accIdx < 0 || (size_t)accIdx >= accessors.size())
	{
		err = "GLB accessor index out of range";
		return false;
	}
	const JsonVal& acc = accessors[(size_t)accIdx];
	const int64_t bvIdx = acc.Get("bufferView") ? acc.Get("bufferView")->AsInt(-1) : -1;
	if (bvIdx < 0 || (size_t)bvIdx >= bufferViews.size())
	{
		err = "GLB bufferView index out of range";
		return false;
	}
	const JsonVal& bv = bufferViews[(size_t)bvIdx];
	const int64_t bvOffset = bv.Get("byteOffset") ? bv.Get("byteOffset")->AsInt(0) : 0;
	const int64_t bvLength = bv.Get("byteLength") ? bv.Get("byteLength")->AsInt(0) : 0;
	const int64_t bvStride = bv.Get("byteStride") ? bv.Get("byteStride")->AsInt(0) : 0;
	const int64_t accOffset = acc.Get("byteOffset") ? acc.Get("byteOffset")->AsInt(0) : 0;
	const int64_t count = acc.Get("count") ? acc.Get("count")->AsInt(0) : 0;
	const int compType = (int)(acc.Get("componentType") ? acc.Get("componentType")->AsInt(0) : 0);
	const std::string* typeStr = acc.Get("type") ? acc.Get("type")->AsStr() : nullptr;
	if (!typeStr || bvOffset < 0 || bvLength < 0 || accOffset < 0 || count < 0)
	{
		err = "GLB accessor fields invalid";
		return false;
	}
	const int numComp = NumComponentsForType(*typeStr);
	const size_t compBytes = BytesForCompType(compType);
	if (numComp == 0 || compBytes == 0)
	{
		err = "GLB unsupported accessor type";
		return false;
	}
	const size_t elemBytes = (size_t)numComp * compBytes;
	const size_t stride = (bvStride > 0) ? (size_t)bvStride : elemBytes;
	if (stride < elemBytes)
	{
		err = "GLB bufferView byteStride smaller than element size";
		return false;
	}
	const size_t start = (size_t)bvOffset + (size_t)accOffset;
	const size_t needed = (count > 0) ? ((size_t)(count - 1) * stride + elemBytes) : 0;
	if (start > binSize || needed > binSize - start)
	{
		err = "GLB accessor range exceeds BIN chunk";
		return false;
	}
	out.base = binData + start;
	out.stride = stride;
	out.count = (uint32_t)count;
	out.componentType = compType;
	out.numComponents = numComp;
	out.normalized = acc.Get("normalized") && std::holds_alternative<bool>(acc.Get("normalized")->v) &&
					 std::get<bool>(acc.Get("normalized")->v);
	return true;
}

} // namespace

bool WriteSceneGlbBytes(const std::vector<SceneMesh>& meshes, std::vector<uint8_t>& out, std::string& err)
{
	out.clear();
	err.clear();

	// Collect unique materials in order of appearance.
	std::map<std::string, int> matMap;
	std::vector<std::string> matNames;
	for (const auto& m : meshes)
	{
		const std::string key = LowerStem(m.material.empty() ? "default" : m.material);
		if (matMap.find(key) == matMap.end())
		{
			matMap[key] = (int)matNames.size();
			matNames.push_back(key);
		}
	}

	std::vector<uint8_t> bin;
	struct BvRec
	{
		size_t offset;
		size_t length;
		int target; // 34962 array, 34963 element
	};
	struct AccRec
	{
		int bv;
		int compType;
		size_t count;
		const char* type;
		bool normalized = false;
		bool hasMinMax = false;
		float mn[3] = {};
		float mx[3] = {};
	};
	std::vector<BvRec> bvs;
	std::vector<AccRec> accs;

	auto addFloats = [&](const std::vector<float>& data, size_t count, const char* type, bool minMax) -> int {
		while ((bin.size() & 3u) != 0)
			bin.push_back(0);
		const size_t off = bin.size();
		const size_t nb = data.size() * sizeof(float);
		bin.resize(off + nb);
		for (size_t i = 0; i < data.size(); ++i)
		{
			uint32_t bits = 0;
			std::memcpy(&bits, &data[i], 4);
			bin[off + i * 4 + 0] = (uint8_t)(bits & 0xFFu);
			bin[off + i * 4 + 1] = (uint8_t)((bits >> 8) & 0xFFu);
			bin[off + i * 4 + 2] = (uint8_t)((bits >> 16) & 0xFFu);
			bin[off + i * 4 + 3] = (uint8_t)((bits >> 24) & 0xFFu);
		}
		const int bvIdx = (int)bvs.size();
		bvs.push_back({ off, nb, 34962 });
		AccRec a{ bvIdx, 5126, count, type, false, false, {}, {} };
		if (minMax && count > 0)
		{
			a.hasMinMax = true;
			a.mn[0] = a.mn[1] = a.mn[2] = std::numeric_limits<float>::max();
			a.mx[0] = a.mx[1] = a.mx[2] = -std::numeric_limits<float>::max();
			for (size_t i = 0; i < count; ++i)
			{
				for (int k = 0; k < 3; ++k)
				{
					a.mn[k] = std::min(a.mn[k], data[i * 3 + k]);
					a.mx[k] = std::max(a.mx[k], data[i * 3 + k]);
				}
			}
		}
		const int accIdx = (int)accs.size();
		accs.push_back(a);
		return accIdx;
	};

	auto addBytesVec4Norm = [&](const std::vector<uint8_t>& data, size_t count) -> int {
		while ((bin.size() & 3u) != 0)
			bin.push_back(0);
		const size_t off = bin.size();
		bin.insert(bin.end(), data.begin(), data.end());
		const int bvIdx = (int)bvs.size();
		bvs.push_back({ off, data.size(), 34962 });
		const int accIdx = (int)accs.size();
		accs.push_back({ bvIdx, 5121, count, "VEC4", true, false, {}, {} });
		return accIdx;
	};

	auto addIndices = [&](const std::vector<uint32_t>& idx) -> int {
		while ((bin.size() & 3u) != 0)
			bin.push_back(0);
		const size_t off = bin.size();
		const size_t nb = idx.size() * 4;
		bin.resize(off + nb);
		for (size_t i = 0; i < idx.size(); ++i)
		{
			const uint32_t v = idx[i];
			bin[off + i * 4 + 0] = (uint8_t)(v & 0xFFu);
			bin[off + i * 4 + 1] = (uint8_t)((v >> 8) & 0xFFu);
			bin[off + i * 4 + 2] = (uint8_t)((v >> 16) & 0xFFu);
			bin[off + i * 4 + 3] = (uint8_t)((v >> 24) & 0xFFu);
		}
		const int bvIdx = (int)bvs.size();
		bvs.push_back({ off, nb, 34963 });
		const int accIdx = (int)accs.size();
		accs.push_back({ bvIdx, 5125, idx.size(), "SCALAR", false, false, {}, {} });
		return accIdx;
	};

	std::ostringstream jsMeshes, jsNodes;
	for (size_t mi = 0; mi < meshes.size(); ++mi)
	{
		const SceneMesh& m = meshes[mi];
		const size_t vc = m.positions.size() / 3;
		if (vc == 0 || m.indices.empty() || (m.indices.size() % 3) != 0)
		{
			err = "GLB WriteSceneGlb: empty or invalid mesh";
			return false;
		}
		if (m.normals.size() != vc * 3 || m.uv0.size() != vc * 2)
		{
			err = "GLB WriteSceneGlb: normal/uv0 count mismatch";
			return false;
		}

		// Convert DF3 coordinates -> glTF metres (+Y up, CCW winding).
		std::vector<float> gPos(vc * 3), gNorm(vc * 3);
		for (size_t i = 0; i < vc; ++i)
		{
			Q3PosToGltf(&m.positions[i * 3], &gPos[i * 3]);
			Q3DirToGltf(&m.normals[i * 3], &gNorm[i * 3]);
		}
		std::vector<uint32_t> gIdx = m.indices;
		for (size_t i = 0; i < gIdx.size(); i += 3)
			std::swap(gIdx[i + 1], gIdx[i + 2]);

		const int accPos = addFloats(gPos, vc, "VEC3", true);
		const int accNorm = addFloats(gNorm, vc, "VEC3", false);
		const int accUv0 = addFloats(m.uv0, vc, "VEC2", false);
		int accUv1 = -1, accUv2 = -1, accCol = -1, accTan = -1;
		int accLm1 = -1, accLm2 = -1, accLm3 = -1;

		if ((m.attrBits & dfw::kAttrUv1) && m.uv1.size() == vc * 2)
			accUv1 = addFloats(m.uv1, vc, "VEC2", false);
		if ((m.attrBits & dfw::kAttrUv2) && m.uv2.size() == vc * 2)
			accUv2 = addFloats(m.uv2, vc, "VEC2", false);
		if ((m.attrBits & dfw::kAttrColor) && m.colors.size() == vc * 4)
			accCol = addBytesVec4Norm(m.colors, vc);
		if ((m.attrBits & dfw::kAttrTangent) && m.tangents.size() == vc * 4)
		{
			std::vector<float> gTan(vc * 4);
			for (size_t i = 0; i < vc; ++i)
			{
				Q3DirToGltf(&m.tangents[i * 4], &gTan[i * 4]);
				gTan[i * 4 + 3] = m.tangents[i * 4 + 3];
			}
			accTan = addFloats(gTan, vc, "VEC4", false);
		}
		if ((m.attrBits & dfw::kAttrLmStyles) && m.uv1Extra.size() == vc * 6)
		{
			std::vector<float> l1(vc * 2), l2(vc * 2), l3(vc * 2);
			for (size_t i = 0; i < vc; ++i)
			{
				l1[i * 2 + 0] = m.uv1Extra[i * 6 + 0];
				l1[i * 2 + 1] = m.uv1Extra[i * 6 + 1];
				l2[i * 2 + 0] = m.uv1Extra[i * 6 + 2];
				l2[i * 2 + 1] = m.uv1Extra[i * 6 + 3];
				l3[i * 2 + 0] = m.uv1Extra[i * 6 + 4];
				l3[i * 2 + 1] = m.uv1Extra[i * 6 + 5];
			}
			accLm1 = addFloats(l1, vc, "VEC2", false);
			accLm2 = addFloats(l2, vc, "VEC2", false);
			accLm3 = addFloats(l3, vc, "VEC2", false);
		}
		const int accInd = addIndices(gIdx);

		const std::string matKey = LowerStem(m.material.empty() ? "default" : m.material);
		const int matIdx = matMap[matKey];

		if (mi > 0)
		{
			jsMeshes << ",";
			jsNodes << ",";
		}
		const std::string meshName = m.name.empty() ? ("mesh_" + std::to_string(mi)) : m.name;
		jsMeshes << "{\"name\":" << JsonEscape(meshName) << ",\"primitives\":[{\"attributes\":{"
				 << "\"POSITION\":" << accPos << ",\"NORMAL\":" << accNorm << ",\"TEXCOORD_0\":" << accUv0;
		if (accUv1 >= 0)
			jsMeshes << ",\"TEXCOORD_1\":" << accUv1;
		if (accUv2 >= 0)
			jsMeshes << ",\"TEXCOORD_2\":" << accUv2;
		if (accCol >= 0)
			jsMeshes << ",\"COLOR_0\":" << accCol;
		if (accTan >= 0)
			jsMeshes << ",\"TANGENT\":" << accTan;
		if (accLm1 >= 0)
			jsMeshes << ",\"_DF3_LM1\":" << accLm1 << ",\"_DF3_LM2\":" << accLm2 << ",\"_DF3_LM3\":" << accLm3;
		jsMeshes << "},\"indices\":" << accInd << ",\"material\":" << matIdx << "}]}";

		jsNodes << "{\"name\":" << JsonEscape(meshName) << ",\"mesh\":" << mi << ",\"extras\":{"
				<< "\"df3_model\":" << m.modelIdx << ",\"df3_region\":" << m.regionIdx
				<< ",\"df3_fog\":" << m.fogNum << ",\"df3_sflags\":" << m.surfaceFlags;
		if (m.contentFlags != 0)
			jsNodes << ",\"df3_cflags\":" << m.contentFlags;
		jsNodes << ",\"df3_lm\":["
				<< m.lightmapNum[0] << "," << m.lightmapNum[1] << "," << m.lightmapNum[2] << "," << m.lightmapNum[3]
				<< "],\"df3_lmstyles\":[" << (unsigned)m.lightmapStyles[0] << "," << (unsigned)m.lightmapStyles[1]
				<< "," << (unsigned)m.lightmapStyles[2] << "," << (unsigned)m.lightmapStyles[3]
				<< "],\"df3_vstyles\":[" << (unsigned)m.vertexStyles[0] << "," << (unsigned)m.vertexStyles[1] << ","
				<< (unsigned)m.vertexStyles[2] << "," << (unsigned)m.vertexStyles[3] << "]}}";
	}

	while ((bin.size() & 3u) != 0)
		bin.push_back(0);

	std::ostringstream json;
	json << "{\"asset\":{\"version\":\"2.0\",\"generator\":\"df3convert\"},\"scene\":0,\"scenes\":[{\"nodes\":[";
	for (size_t i = 0; i < meshes.size(); ++i)
	{
		if (i > 0)
			json << ",";
		json << i;
	}
	json << "]}],\"nodes\":[" << jsNodes.str() << "],\"meshes\":[" << jsMeshes.str() << "],\"materials\":[";
	for (size_t i = 0; i < matNames.size(); ++i)
	{
		if (i > 0)
			json << ",";
		json << "{\"name\":" << JsonEscape(matNames[i])
			 << ",\"pbrMetallicRoughness\":{\"metallicFactor\":0,\"roughnessFactor\":1}}";
	}
	json << "],\"buffers\":[{\"byteLength\":" << bin.size() << "}],\"bufferViews\":[";
	for (size_t i = 0; i < bvs.size(); ++i)
	{
		if (i > 0)
			json << ",";
		json << "{\"buffer\":0,\"byteOffset\":" << bvs[i].offset << ",\"byteLength\":" << bvs[i].length
			 << ",\"target\":" << bvs[i].target << "}";
	}
	json << "],\"accessors\":[";
	for (size_t i = 0; i < accs.size(); ++i)
	{
		if (i > 0)
			json << ",";
		const auto& a = accs[i];
		json << "{\"bufferView\":" << a.bv << ",\"componentType\":" << a.compType << ",\"count\":" << a.count
			 << ",\"type\":" << JsonEscape(a.type);
		if (a.normalized)
			json << ",\"normalized\":true";
		if (a.hasMinMax)
		{
			char buf[192];
			std::snprintf(buf, sizeof(buf), ",\"min\":[%.7g,%.7g,%.7g],\"max\":[%.7g,%.7g,%.7g]", a.mn[0], a.mn[1],
						  a.mn[2], a.mx[0], a.mx[1], a.mx[2]);
			json << buf;
		}
		json << "}";
	}
	json << "]}";

	std::string jsStr = json.str();
	while ((jsStr.size() & 3u) != 0)
		jsStr.push_back(' ');

	const uint32_t totalLen = (uint32_t)(12 + 8 + jsStr.size() + (bin.empty() ? 0 : (8 + bin.size())));
	out.reserve(totalLen);
	AppendU32(out, kGlbMagic);
	AppendU32(out, 2u);
	AppendU32(out, totalLen);
	AppendU32(out, (uint32_t)jsStr.size());
	AppendU32(out, kGlbChunkJson);
	out.insert(out.end(), jsStr.begin(), jsStr.end());
	if (!bin.empty())
	{
		AppendU32(out, (uint32_t)bin.size());
		AppendU32(out, kGlbChunkBin);
		out.insert(out.end(), bin.begin(), bin.end());
	}
	return true;
}

bool WriteSceneGlb(const std::string& path, const std::vector<SceneMesh>& meshes, std::string& err)
{
	std::vector<uint8_t> bytes;
	if (!WriteSceneGlbBytes(meshes, bytes, err))
		return false;
	FILE* f = std::fopen(path.c_str(), "wb");
	if (!f)
	{
		err = "GLB failed to open output: " + path;
		return false;
	}
	const bool ok = bytes.empty() || std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
	if (std::fclose(f) != 0 || !ok)
	{
		err = "GLB failed writing: " + path;
		return false;
	}
	return true;
}

bool ReadSceneGlbBytes(const uint8_t* data, size_t size, std::vector<SceneMesh>& outMeshes, std::string& err)
{
	outMeshes.clear();
	err.clear();

	if (!data || size < 20)
	{
		err = "GLB file too small";
		return false;
	}
	if (ReadU32(data) != kGlbMagic || ReadU32(data + 4) != 2u)
	{
		err = "GLB bad magic or unsupported glTF version";
		return false;
	}
	const uint32_t declaredLen = ReadU32(data + 8);
	if (declaredLen > size || declaredLen < 20)
	{
		err = "GLB length invalid";
		return false;
	}

	const char* jsonPtr = nullptr;
	size_t jsonLen = 0;
	const uint8_t* binPtr = nullptr;
	size_t binLen = 0;

	size_t off = 12;
	while (off + 8 <= declaredLen)
	{
		const uint32_t cLen = ReadU32(data + off);
		const uint32_t cType = ReadU32(data + off + 4);
		off += 8;
		if (cLen > declaredLen - off)
		{
			err = "GLB chunk exceeds file length";
			return false;
		}
		if (cType == kGlbChunkJson && !jsonPtr)
		{
			jsonPtr = reinterpret_cast<const char*>(data + off);
			jsonLen = cLen;
		}
		else if (cType == kGlbChunkBin && !binPtr)
		{
			binPtr = data + off;
			binLen = cLen;
		}
		off += cLen;
	}

	if (!jsonPtr || jsonLen == 0)
	{
		err = "GLB missing JSON chunk";
		return false;
	}

	JsonVal root;
	JsonParser parser(jsonPtr, jsonLen);
	if (!parser.Parse(root) || !root.IsObj())
	{
		err = "GLB JSON parse failed";
		return false;
	}

	const JsonArr* meshesArr = root.Get("meshes") ? root.Get("meshes")->AsArr() : nullptr;
	if (!meshesArr || meshesArr->empty())
		return true; // valid empty scene

	const JsonArr* accArr = root.Get("accessors") ? root.Get("accessors")->AsArr() : nullptr;
	const JsonArr* bvArr = root.Get("bufferViews") ? root.Get("bufferViews")->AsArr() : nullptr;
	if (!accArr || !bvArr || !binPtr)
	{
		err = "GLB missing accessors, bufferViews, or BIN chunk";
		return false;
	}
	const JsonArr* matArr = root.Get("materials") ? root.Get("materials")->AsArr() : nullptr;
	const JsonArr* nodeArr = root.Get("nodes") ? root.Get("nodes")->AsArr() : nullptr;

	// Build meshIndex -> node extras map (if nodes exist).
	std::map<size_t, const JsonVal*> meshToNode;
	if (nodeArr)
	{
		for (const auto& nd : *nodeArr)
		{
			if (const JsonVal* mi = nd.Get("mesh"))
			{
				const int64_t idx = mi->AsInt(-1);
				if (idx >= 0)
					meshToNode[(size_t)idx] = &nd;
			}
		}
	}

	for (size_t mi = 0; mi < meshesArr->size(); ++mi)
	{
		const JsonVal& jm = (*meshesArr)[mi];
		const JsonArr* prims = jm.Get("primitives") ? jm.Get("primitives")->AsArr() : nullptr;
		if (!prims)
			continue;

		const JsonVal* node = meshToNode.count(mi) ? meshToNode[mi] : nullptr;
		const JsonVal* extras = node ? node->Get("extras") : nullptr;

		for (size_t pi = 0; pi < prims->size(); ++pi)
		{
			const JsonVal& jp = (*prims)[pi];
			const JsonVal* attrs = jp.Get("attributes");
			if (!attrs || !attrs->IsObj())
				continue;
			const JsonVal* jPos = attrs->Get("POSITION");
			if (!jPos)
				continue;

			AccessorInfo aPos;
			if (!ResolveAccessor(*accArr, *bvArr, binPtr, binLen, jPos->AsInt(-1), aPos, err) ||
				aPos.componentType != 5126 || aPos.numComponents != 3)
			{
				err = "GLB POSITION accessor invalid";
				return false;
			}

			SceneMesh sm;
			if (const JsonVal* jn = jm.Get("name"); jn && jn->AsStr())
				sm.name = *jn->AsStr();
			if (const JsonVal* jmat = jp.Get("material"); jmat && matArr)
			{
				const int64_t mIdx = jmat->AsInt(-1);
				if (mIdx >= 0 && (size_t)mIdx < matArr->size())
				{
					const JsonVal* mn = (*matArr)[(size_t)mIdx].Get("name");
					if (mn && mn->AsStr())
						sm.material = LowerStem(*mn->AsStr());
				}
			}
			if (sm.material.empty())
				sm.material = "default";

			// Apply optional DF3 node extras.
			if (extras && extras->IsObj())
			{
				if (const JsonVal* v = extras->Get("df3_model"))
					sm.modelIdx = (uint32_t)std::max<int64_t>(0, v->AsInt(0));
				if (const JsonVal* v = extras->Get("df3_region"))
					sm.regionIdx = (uint32_t)std::max<int64_t>(0, v->AsInt(0));
				if (const JsonVal* v = extras->Get("df3_fog"))
					sm.fogNum = (int32_t)v->AsInt(-1);
				if (const JsonVal* v = extras->Get("df3_sflags"))
					sm.surfaceFlags = (uint32_t)std::max<int64_t>(0, v->AsInt(0));
				if (const JsonVal* v = extras->Get("df3_cflags"))
					sm.contentFlags = (uint32_t)std::max<int64_t>(0, v->AsInt(0));
				if (const JsonVal* v = extras->Get("df3_lm"); v && v->AsArr() && v->AsArr()->size() == 4)
				{
					for (int k = 0; k < 4; ++k)
						sm.lightmapNum[k] = (int16_t)(*v->AsArr())[k].AsInt(-3);
				}
				if (const JsonVal* v = extras->Get("df3_lmstyles"); v && v->AsArr() && v->AsArr()->size() == 4)
				{
					for (int k = 0; k < 4; ++k)
						sm.lightmapStyles[k] = (uint8_t)(*v->AsArr())[k].AsInt(dfw::kLightStyleNone);
				}
				if (const JsonVal* v = extras->Get("df3_vstyles"); v && v->AsArr() && v->AsArr()->size() == 4)
				{
					for (int k = 0; k < 4; ++k)
						sm.vertexStyles[k] = (uint8_t)(*v->AsArr())[k].AsInt(dfw::kLightStyleNone);
				}
			}

			const uint32_t vc = aPos.count;
			sm.positions.resize((size_t)vc * 3);
			for (uint32_t i = 0; i < vc; ++i)
			{
				const uint8_t* ptr = aPos.base + (size_t)i * aPos.stride;
				float gp[3] = { ReadF32(ptr), ReadF32(ptr + 4), ReadF32(ptr + 8) };
				GltfPosToQ3(gp, &sm.positions[(size_t)i * 3]);
			}

			sm.normals.assign((size_t)vc * 3, 0.0f);
			if (const JsonVal* jNorm = attrs->Get("NORMAL"))
			{
				AccessorInfo aNorm;
				if (!ResolveAccessor(*accArr, *bvArr, binPtr, binLen, jNorm->AsInt(-1), aNorm, err) ||
					aNorm.count != vc || aNorm.componentType != 5126 || aNorm.numComponents != 3)
				{
					err = "GLB NORMAL accessor invalid";
					return false;
				}
				for (uint32_t i = 0; i < vc; ++i)
				{
					const uint8_t* ptr = aNorm.base + (size_t)i * aNorm.stride;
					float gn[3] = { ReadF32(ptr), ReadF32(ptr + 4), ReadF32(ptr + 8) };
					GltfDirToQ3(gn, &sm.normals[(size_t)i * 3]);
				}
			}
			else
			{
				for (uint32_t i = 0; i < vc; ++i)
					sm.normals[(size_t)i * 3 + 2] = 1.0f;
			}

			auto readVec2 = [&](const char* attrName, std::vector<float>& dst) -> bool {
				const JsonVal* jv = attrs->Get(attrName);
				if (!jv)
					return false;
				AccessorInfo ai;
				if (!ResolveAccessor(*accArr, *bvArr, binPtr, binLen, jv->AsInt(-1), ai, err) || ai.count != vc ||
					ai.componentType != 5126 || ai.numComponents != 2)
					return false;
				dst.resize((size_t)vc * 2);
				for (uint32_t i = 0; i < vc; ++i)
				{
					const uint8_t* ptr = ai.base + (size_t)i * ai.stride;
					dst[(size_t)i * 2 + 0] = ReadF32(ptr);
					dst[(size_t)i * 2 + 1] = ReadF32(ptr + 4);
				}
				return true;
			};

			if (!readVec2("TEXCOORD_0", sm.uv0))
				sm.uv0.assign((size_t)vc * 2, 0.0f);
			if (readVec2("TEXCOORD_1", sm.uv1))
				sm.attrBits |= dfw::kAttrUv1;
			if (readVec2("TEXCOORD_2", sm.uv2))
				sm.attrBits |= dfw::kAttrUv2;

			if (const JsonVal* jCol = attrs->Get("COLOR_0"))
			{
				AccessorInfo aCol;
				if (ResolveAccessor(*accArr, *bvArr, binPtr, binLen, jCol->AsInt(-1), aCol, err) && aCol.count == vc)
				{
					sm.colors.resize((size_t)vc * 4, 255);
					for (uint32_t i = 0; i < vc; ++i)
					{
						const uint8_t* ptr = aCol.base + (size_t)i * aCol.stride;
						if (aCol.componentType == 5121)
						{
							for (int c = 0; c < aCol.numComponents && c < 4; ++c)
								sm.colors[(size_t)i * 4 + c] = ptr[c];
						}
						else if (aCol.componentType == 5126)
						{
							for (int c = 0; c < aCol.numComponents && c < 4; ++c)
							{
								float v = std::clamp(ReadF32(ptr + c * 4), 0.0f, 1.0f);
								sm.colors[(size_t)i * 4 + c] = (uint8_t)(v * 255.0f + 0.5f);
							}
						}
					}
					sm.attrBits |= dfw::kAttrColor;
				}
			}

			if (const JsonVal* jTan = attrs->Get("TANGENT"))
			{
				AccessorInfo aTan;
				if (ResolveAccessor(*accArr, *bvArr, binPtr, binLen, jTan->AsInt(-1), aTan, err) &&
					aTan.count == vc && aTan.componentType == 5126 && aTan.numComponents == 4)
				{
					sm.tangents.resize((size_t)vc * 4);
					for (uint32_t i = 0; i < vc; ++i)
					{
						const uint8_t* ptr = aTan.base + (size_t)i * aTan.stride;
						float gt[3] = { ReadF32(ptr), ReadF32(ptr + 4), ReadF32(ptr + 8) };
						GltfDirToQ3(gt, &sm.tangents[(size_t)i * 4]);
						sm.tangents[(size_t)i * 4 + 3] = ReadF32(ptr + 12);
					}
					sm.attrBits |= dfw::kAttrTangent;
				}
			}

			std::vector<float> lm1, lm2, lm3;
			if (readVec2("_DF3_LM1", lm1) && readVec2("_DF3_LM2", lm2) && readVec2("_DF3_LM3", lm3))
			{
				sm.uv1Extra.resize((size_t)vc * 6);
				for (uint32_t i = 0; i < vc; ++i)
				{
					sm.uv1Extra[(size_t)i * 6 + 0] = lm1[(size_t)i * 2 + 0];
					sm.uv1Extra[(size_t)i * 6 + 1] = lm1[(size_t)i * 2 + 1];
					sm.uv1Extra[(size_t)i * 6 + 2] = lm2[(size_t)i * 2 + 0];
					sm.uv1Extra[(size_t)i * 6 + 3] = lm2[(size_t)i * 2 + 1];
					sm.uv1Extra[(size_t)i * 6 + 4] = lm3[(size_t)i * 2 + 0];
					sm.uv1Extra[(size_t)i * 6 + 5] = lm3[(size_t)i * 2 + 1];
				}
				sm.attrBits |= dfw::kAttrLmStyles;
			}

			if (const JsonVal* jInd = jp.Get("indices"))
			{
				AccessorInfo aInd;
				if (!ResolveAccessor(*accArr, *bvArr, binPtr, binLen, jInd->AsInt(-1), aInd, err) ||
					aInd.numComponents != 1 || (aInd.count % 3) != 0)
				{
					err = "GLB indices accessor invalid";
					return false;
				}
				sm.indices.resize(aInd.count);
				for (uint32_t i = 0; i < aInd.count; ++i)
				{
					const uint8_t* ptr = aInd.base + (size_t)i * aInd.stride;
					uint32_t idx = 0;
					if (aInd.componentType == 5125)
						idx = ReadU32(ptr);
					else if (aInd.componentType == 5123)
						idx = ReadU16(ptr);
					else if (aInd.componentType == 5121)
						idx = ptr[0];
					else
					{
						err = "GLB unsupported index componentType";
						return false;
					}
					if (idx >= vc)
					{
						err = "GLB index out of vertex bounds";
						return false;
					}
					sm.indices[i] = idx;
				}
			}
			else
			{
				if ((vc % 3) != 0)
				{
					err = "GLB non-indexed mesh vertex count not multiple of 3";
					return false;
				}
				sm.indices.resize(vc);
				for (uint32_t i = 0; i < vc; ++i)
					sm.indices[i] = i;
			}

			// Reverse glTF CCW -> DF3 CW winding.
			for (size_t i = 0; i < sm.indices.size(); i += 3)
				std::swap(sm.indices[i + 1], sm.indices[i + 2]);

			outMeshes.push_back(std::move(sm));
		}
	}

	return true;
}

bool ReadSceneGlb(const std::string& path, std::vector<SceneMesh>& outMeshes, std::string& err)
{
	FILE* f = std::fopen(path.c_str(), "rb");
	if (!f)
	{
		err = "GLB failed to open: " + path;
		return false;
	}
	if (std::fseek(f, 0, SEEK_END) != 0)
	{
		std::fclose(f);
		err = "GLB failed to seek: " + path;
		return false;
	}
	const long sz = std::ftell(f);
	if (sz < 0 || std::fseek(f, 0, SEEK_SET) != 0)
	{
		std::fclose(f);
		err = "GLB failed to size: " + path;
		return false;
	}
	std::vector<uint8_t> buf((size_t)sz);
	if (sz > 0 && std::fread(buf.data(), 1, (size_t)sz, f) != (size_t)sz)
	{
		std::fclose(f);
		err = "GLB failed reading: " + path;
		return false;
	}
	std::fclose(f);
	return ReadSceneGlbBytes(buf.data(), buf.size(), outMeshes, err);
}

} // namespace df3convert
