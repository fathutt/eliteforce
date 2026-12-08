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

// Strip Blender duplicate suffix ".001" .. ".999" from material names.
std::string StripBlenderNumericSuffix(const std::string& s)
{
	if (s.size() > 4 && s[s.size() - 4] == '.' &&
		std::isdigit((unsigned char)s[s.size() - 3]) &&
		std::isdigit((unsigned char)s[s.size() - 2]) &&
		std::isdigit((unsigned char)s[s.size() - 1]))
	{
		return s.substr(0, s.size() - 4);
	}
	return s;
}

struct Mat4
{
	// Column-major 4x4 (glTF convention: m[col*4 + row]).
	float m[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
};

Mat4 MulMat4(const Mat4& a, const Mat4& b)
{
	Mat4 r;
	for (int c = 0; c < 4; ++c)
	{
		for (int row = 0; row < 4; ++row)
		{
			float s = 0.0f;
			for (int k = 0; k < 4; ++k)
				s += a.m[k * 4 + row] * b.m[c * 4 + k];
			r.m[c * 4 + row] = s;
		}
	}
	return r;
}

void MulPoint(const Mat4& m, const float p[3], float out[3])
{
	out[0] = m.m[0] * p[0] + m.m[4] * p[1] + m.m[8] * p[2] + m.m[12];
	out[1] = m.m[1] * p[0] + m.m[5] * p[1] + m.m[9] * p[2] + m.m[13];
	out[2] = m.m[2] * p[0] + m.m[6] * p[1] + m.m[10] * p[2] + m.m[14];
}

void MulDir(const Mat4& m, const float d[3], float out[3])
{
	out[0] = m.m[0] * d[0] + m.m[4] * d[1] + m.m[8] * d[2];
	out[1] = m.m[1] * d[0] + m.m[5] * d[1] + m.m[9] * d[2];
	out[2] = m.m[2] * d[0] + m.m[6] * d[1] + m.m[10] * d[2];
	const float len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2]);
	if (len > 1e-8f)
	{
		out[0] /= len;
		out[1] /= len;
		out[2] /= len;
	}
}

float Mat3Det(const Mat4& m)
{
	return m.m[0] * (m.m[5] * m.m[10] - m.m[9] * m.m[6]) -
		   m.m[4] * (m.m[1] * m.m[10] - m.m[9] * m.m[2]) +
		   m.m[8] * (m.m[1] * m.m[6] - m.m[5] * m.m[2]);
}

bool IsIdentityMat4(const Mat4& m)
{
	static constexpr float kId[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
	for (int i = 0; i < 16; ++i)
	{
		if (std::fabs(m.m[i] - kId[i]) > 1e-5f)
			return false;
	}
	return true;
}

// Compute quaternion [x, y, z, w] rotating (0, 0, -1) to unit vector dir.
void QuatFromNegZToDir(const float dir[3], float outQ[4])
{
	float d[3] = { dir[0], dir[1], dir[2] };
	const float len = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	if (len > 1e-8f)
	{
		d[0] /= len;
		d[1] /= len;
		d[2] /= len;
	}
	else
	{
		d[0] = 0.0f;
		d[1] = 0.0f;
		d[2] = -1.0f;
	}
	// dot((0,0,-1), d) = -d[2], cross((0,0,-1), d) = (d[1], -d[0], 0)
	const float dot = -d[2];
	if (dot > 0.99999f)
	{
		outQ[0] = 0.0f;
		outQ[1] = 0.0f;
		outQ[2] = 0.0f;
		outQ[3] = 1.0f;
		return;
	}
	if (dot < -0.99999f)
	{
		outQ[0] = 0.0f;
		outQ[1] = 1.0f;
		outQ[2] = 0.0f;
		outQ[3] = 0.0f;
		return;
	}
	const float s = std::sqrt((1.0f + dot) * 2.0f);
	const float invS = 1.0f / s;
	outQ[0] = d[1] * invS;
	outQ[1] = -d[0] * invS;
	outQ[2] = 0.0f;
	outQ[3] = s * 0.5f;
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

bool WriteSceneGlbBytes(const std::vector<SceneMesh>& meshes,
						std::vector<uint8_t>& out,
						std::string& err,
						const std::vector<dfw::Light>* lights)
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
		jsMeshes << "},\"indices\":" << accInd << ",\"material\":" << matIdx << "}]}";

		jsNodes << "{\"name\":" << JsonEscape(meshName) << ",\"mesh\":" << mi << ",\"extras\":{"
				<< "\"df3_model\":" << m.modelIdx << ",\"df3_region\":" << m.regionIdx
				<< ",\"df3_fog\":" << m.fogNum << ",\"df3_sflags\":" << m.surfaceFlags;
		if (m.contentFlags != 0)
			jsNodes << ",\"df3_cflags\":" << m.contentFlags;
		jsNodes << ",\"df3_lm\":" << m.lightmapNum << "}}";
	}

	const bool hasLights = (lights != nullptr && !lights->empty());
	std::ostringstream jsLights;
	size_t totalNodes = meshes.size();
	if (hasLights)
	{
		for (size_t li = 0; li < lights->size(); ++li)
		{
			const auto& lt = (*lights)[li];
			if (li > 0)
				jsLights << ",";
			const char* typeStr = "point";
			if (lt.type == dfw::LightType::Directional)
				typeStr = "directional";
			else if (lt.type == dfw::LightType::Spot)
				typeStr = "spot";

			char buf[256];
			jsLights << "{\"name\":" << JsonEscape(lt.name.empty() ? ("light_" + std::to_string(li)) : lt.name)
					 << ",\"type\":" << JsonEscape(typeStr);
			std::snprintf(buf, sizeof(buf), ",\"color\":[%.7g,%.7g,%.7g],\"intensity\":%.7g",
						  lt.color[0], lt.color[1], lt.color[2], lt.intensity);
			jsLights << buf;
			if (lt.type != dfw::LightType::Directional && lt.range > 0.0f)
			{
				std::snprintf(buf, sizeof(buf), ",\"range\":%.7g", lt.range * kMetresPerUnit);
				jsLights << buf;
			}
			if (lt.type == dfw::LightType::Spot)
			{
				const float innerA = std::acos(std::clamp(lt.innerConeCos, -1.0f, 1.0f));
				const float outerA = std::acos(std::clamp(lt.outerConeCos, -1.0f, 1.0f));
				std::snprintf(buf, sizeof(buf), ",\"spot\":{\"innerConeAngle\":%.7g,\"outerConeAngle\":%.7g}",
							  innerA, outerA);
				jsLights << buf;
			}
			jsLights << "}";

			if (totalNodes > 0)
				jsNodes << ",";
			float gPos[3], gDir[3], gQuat[4];
			Q3PosToGltf(lt.position, gPos);
			Q3DirToGltf(lt.direction, gDir);
			QuatFromNegZToDir(gDir, gQuat);
			std::snprintf(buf, sizeof(buf),
						  "\"translation\":[%.7g,%.7g,%.7g],\"rotation\":[%.7g,%.7g,%.7g,%.7g]",
						  gPos[0], gPos[1], gPos[2], gQuat[0], gQuat[1], gQuat[2], gQuat[3]);
			jsNodes << "{\"name\":" << JsonEscape(lt.name.empty() ? ("light_" + std::to_string(li)) : lt.name)
					<< "," << buf << ",\"extensions\":{\"KHR_lights_punctual\":{\"light\":" << li << "}}}";
			totalNodes++;
		}
	}

	while ((bin.size() & 3u) != 0)
		bin.push_back(0);

	std::ostringstream json;
	json << "{\"asset\":{\"version\":\"2.0\",\"generator\":\"df3convert\"}";
	if (hasLights)
	{
		json << ",\"extensionsUsed\":[\"KHR_lights_punctual\"]"
			 << ",\"extensions\":{\"KHR_lights_punctual\":{\"lights\":[" << jsLights.str() << "]}}";
	}
	json << ",\"scene\":0,\"scenes\":[{\"nodes\":[";
	for (size_t i = 0; i < totalNodes; ++i)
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

bool WriteSceneGlb(const std::string& path,
				   const std::vector<SceneMesh>& meshes,
				   std::string& err,
				   const std::vector<dfw::Light>* lights)
{
	std::vector<uint8_t> bytes;
	if (!WriteSceneGlbBytes(meshes, bytes, err, lights))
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

bool ReadSceneGlbBytes(const uint8_t* data,
					   size_t size,
					   std::vector<SceneMesh>& outMeshes,
					   std::string& err,
					   std::vector<dfw::Light>* outLights)
{
	outMeshes.clear();
	if (outLights)
		outLights->clear();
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

	const JsonArr* matArr = root.Get("materials") ? root.Get("materials")->AsArr() : nullptr;
	const JsonArr* nodeArr = root.Get("nodes") ? root.Get("nodes")->AsArr() : nullptr;

	// Compute world matrices for all glTF nodes (supports Blender TRS / matrix / hierarchy).
	std::vector<Mat4> nodeWorld;
	if (nodeArr && !nodeArr->empty())
	{
		const size_t nNodes = nodeArr->size();
		std::vector<Mat4> localM(nNodes);
		std::vector<int> parentIdx(nNodes, -1);
		for (size_t ni = 0; ni < nNodes; ++ni)
		{
			const JsonVal& nd = (*nodeArr)[ni];
			if (const JsonVal* jMat = nd.Get("matrix"); jMat && jMat->AsArr() && jMat->AsArr()->size() == 16)
			{
				for (int k = 0; k < 16; ++k)
					localM[ni].m[k] = (float)(*jMat->AsArr())[k].AsNum(k % 5 == 0 ? 1.0 : 0.0);
			}
			else
			{
				float tx = 0.0f, ty = 0.0f, tz = 0.0f;
				float qx = 0.0f, qy = 0.0f, qz = 0.0f, qw = 1.0f;
				float sx = 1.0f, sy = 1.0f, sz = 1.0f;
				if (const JsonVal* jT = nd.Get("translation"); jT && jT->AsArr() && jT->AsArr()->size() == 3)
				{
					tx = (float)(*jT->AsArr())[0].AsNum(0.0);
					ty = (float)(*jT->AsArr())[1].AsNum(0.0);
					tz = (float)(*jT->AsArr())[2].AsNum(0.0);
				}
				if (const JsonVal* jR = nd.Get("rotation"); jR && jR->AsArr() && jR->AsArr()->size() == 4)
				{
					qx = (float)(*jR->AsArr())[0].AsNum(0.0);
					qy = (float)(*jR->AsArr())[1].AsNum(0.0);
					qz = (float)(*jR->AsArr())[2].AsNum(0.0);
					qw = (float)(*jR->AsArr())[3].AsNum(1.0);
				}
				if (const JsonVal* jS = nd.Get("scale"); jS && jS->AsArr() && jS->AsArr()->size() == 3)
				{
					sx = (float)(*jS->AsArr())[0].AsNum(1.0);
					sy = (float)(*jS->AsArr())[1].AsNum(1.0);
					sz = (float)(*jS->AsArr())[2].AsNum(1.0);
				}
				const float xx = qx * qx, yy = qy * qy, zz = qz * qz;
				const float xy = qx * qy, xz = qx * qz, yz = qy * qz;
				const float wx = qw * qx, wy = qw * qy, wz = qw * qz;
				Mat4& M = localM[ni];
				M.m[0] = (1.0f - 2.0f * (yy + zz)) * sx;
				M.m[1] = (2.0f * (xy + wz)) * sx;
				M.m[2] = (2.0f * (xz - wy)) * sx;
				M.m[3] = 0.0f;
				M.m[4] = (2.0f * (xy - wz)) * sy;
				M.m[5] = (1.0f - 2.0f * (xx + zz)) * sy;
				M.m[6] = (2.0f * (yz + wx)) * sy;
				M.m[7] = 0.0f;
				M.m[8] = (2.0f * (xz + wy)) * sz;
				M.m[9] = (2.0f * (yz - wx)) * sz;
				M.m[10] = (1.0f - 2.0f * (xx + yy)) * sz;
				M.m[11] = 0.0f;
				M.m[12] = tx;
				M.m[13] = ty;
				M.m[14] = tz;
				M.m[15] = 1.0f;
			}
			if (const JsonVal* jCh = nd.Get("children"); jCh && jCh->AsArr())
			{
				for (const auto& c : *jCh->AsArr())
				{
					const int64_t ci = c.AsInt(-1);
					if (ci >= 0 && (size_t)ci < nNodes)
						parentIdx[(size_t)ci] = (int)ni;
				}
			}
		}
		nodeWorld.resize(nNodes);
		std::vector<uint8_t> computed(nNodes, 0);
		for (size_t ni = 0; ni < nNodes; ++ni)
		{
			std::vector<size_t> chain;
			size_t cur = ni;
			for (size_t guard = 0; guard < nNodes; ++guard)
			{
				if (computed[cur])
					break;
				chain.push_back(cur);
				if (parentIdx[cur] < 0)
					break;
				cur = (size_t)parentIdx[cur];
			}
			for (auto it = chain.rbegin(); it != chain.rend(); ++it)
			{
				const size_t idx = *it;
				if (parentIdx[idx] >= 0)
					nodeWorld[idx] = MulMat4(nodeWorld[(size_t)parentIdx[idx]], localM[idx]);
				else
					nodeWorld[idx] = localM[idx];
				computed[idx] = 1;
			}
		}
	}

	// Parse KHR_lights_punctual (Blender / glTF 2.0 lights).
	if (outLights && nodeArr)
	{
		const JsonVal* exts = root.Get("extensions");
		const JsonVal* khr = exts ? exts->Get("KHR_lights_punctual") : nullptr;
		const JsonArr* lightsArr = (khr && khr->Get("lights")) ? khr->Get("lights")->AsArr() : nullptr;
		if (lightsArr && !lightsArr->empty())
		{
			for (size_t ni = 0; ni < nodeArr->size(); ++ni)
			{
				const JsonVal& nd = (*nodeArr)[ni];
				const JsonVal* nExt = nd.Get("extensions");
				const JsonVal* nKhr = nExt ? nExt->Get("KHR_lights_punctual") : nullptr;
				const JsonVal* jLi = nKhr ? nKhr->Get("light") : nullptr;
				if (!jLi)
					continue;
				const int64_t li = jLi->AsInt(-1);
				if (li < 0 || (size_t)li >= lightsArr->size())
					continue;
				const JsonVal& jl = (*lightsArr)[(size_t)li];
				dfw::Light lt;
				if (const JsonVal* jn = nd.Get("name"); jn && jn->AsStr() && !jn->AsStr()->empty())
					lt.name = *jn->AsStr();
				else if (const JsonVal* jln = jl.Get("name"); jln && jln->AsStr())
					lt.name = *jln->AsStr();

				const std::string tStr = (jl.Get("type") && jl.Get("type")->AsStr()) ? *jl.Get("type")->AsStr() : "point";
				if (tStr == "directional")
					lt.type = dfw::LightType::Directional;
				else if (tStr == "spot")
					lt.type = dfw::LightType::Spot;
				else
					lt.type = dfw::LightType::Point;

				if (const JsonVal* jCol = jl.Get("color"); jCol && jCol->AsArr() && jCol->AsArr()->size() >= 3)
				{
					lt.color[0] = (float)(*jCol->AsArr())[0].AsNum(1.0);
					lt.color[1] = (float)(*jCol->AsArr())[1].AsNum(1.0);
					lt.color[2] = (float)(*jCol->AsArr())[2].AsNum(1.0);
				}
				if (const JsonVal* jInt = jl.Get("intensity"))
					lt.intensity = (float)jInt->AsNum(1.0);
				if (const JsonVal* jRng = jl.Get("range"))
					lt.range = (float)jRng->AsNum(0.0) / kMetresPerUnit;
				if (lt.type == dfw::LightType::Spot)
				{
					if (const JsonVal* jSpot = jl.Get("spot"))
					{
						const float innerA = jSpot->Get("innerConeAngle") ? (float)jSpot->Get("innerConeAngle")->AsNum(0.0) : 0.0f;
						const float outerA = jSpot->Get("outerConeAngle") ? (float)jSpot->Get("outerConeAngle")->AsNum(0.785398f) : 0.785398f;
						lt.innerConeCos = std::cos(innerA);
						lt.outerConeCos = std::cos(outerA);
					}
				}

				const Mat4& wm = nodeWorld[ni];
				const float zero[3] = { 0.0f, 0.0f, 0.0f };
				const float negZ[3] = { 0.0f, 0.0f, -1.0f };
				float gPos[3], gDir[3];
				MulPoint(wm, zero, gPos);
				MulDir(wm, negZ, gDir);
				GltfPosToQ3(gPos, lt.position);
				GltfDirToQ3(gDir, lt.direction);
				outLights->push_back(std::move(lt));
			}
		}
	}

	const JsonArr* meshesArr = root.Get("meshes") ? root.Get("meshes")->AsArr() : nullptr;
	if (!meshesArr || meshesArr->empty())
		return true; // valid lights-only or empty scene

	const JsonArr* accArr = root.Get("accessors") ? root.Get("accessors")->AsArr() : nullptr;
	const JsonArr* bvArr = root.Get("bufferViews") ? root.Get("bufferViews")->AsArr() : nullptr;
	if (!accArr || !bvArr || !binPtr)
	{
		err = "GLB missing accessors, bufferViews, or BIN chunk";
		return false;
	}

	// Build meshIndex -> node index map (if nodes exist).
	std::map<size_t, size_t> meshToNodeIdx;
	if (nodeArr)
	{
		for (size_t ni = 0; ni < nodeArr->size(); ++ni)
		{
			if (const JsonVal* mi = (*nodeArr)[ni].Get("mesh"))
			{
				const int64_t idx = mi->AsInt(-1);
				if (idx >= 0)
					meshToNodeIdx[(size_t)idx] = ni;
			}
		}
	}

	for (size_t mi = 0; mi < meshesArr->size(); ++mi)
	{
		const JsonVal& jm = (*meshesArr)[mi];
		const JsonArr* prims = jm.Get("primitives") ? jm.Get("primitives")->AsArr() : nullptr;
		if (!prims)
			continue;

		const bool hasNode = meshToNodeIdx.count(mi) > 0;
		const size_t nodeIdx = hasNode ? meshToNodeIdx[mi] : 0;
		const JsonVal* node = hasNode ? &(*nodeArr)[nodeIdx] : nullptr;
		const JsonVal* extras = node ? node->Get("extras") : nullptr;
		const bool applyXform = hasNode && !IsIdentityMat4(nodeWorld[nodeIdx]);
		const Mat4 xform = hasNode ? nodeWorld[nodeIdx] : Mat4{};
		const bool flipWinding = applyXform && (Mat3Det(xform) < 0.0f);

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
						sm.material = LowerStem(StripBlenderNumericSuffix(*mn->AsStr()));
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
				if (const JsonVal* v = extras->Get("df3_lm"))
				{
					if (v->AsArr() && !v->AsArr()->empty())
						sm.lightmapNum = (int16_t)(*v->AsArr())[0].AsInt(dfw::kLightmapNone);
					else
						sm.lightmapNum = (int16_t)v->AsInt(dfw::kLightmapNone);
				}
			}

			const uint32_t vc = aPos.count;
			sm.positions.resize((size_t)vc * 3);
			for (uint32_t i = 0; i < vc; ++i)
			{
				const uint8_t* ptr = aPos.base + (size_t)i * aPos.stride;
				float gp[3] = { ReadF32(ptr), ReadF32(ptr + 4), ReadF32(ptr + 8) };
				if (applyXform)
				{
					float wp[3];
					MulPoint(xform, gp, wp);
					GltfPosToQ3(wp, &sm.positions[(size_t)i * 3]);
				}
				else
				{
					GltfPosToQ3(gp, &sm.positions[(size_t)i * 3]);
				}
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
					if (applyXform)
					{
						float wn[3];
						MulDir(xform, gn, wn);
						GltfDirToQ3(wn, &sm.normals[(size_t)i * 3]);
					}
					else
					{
						GltfDirToQ3(gn, &sm.normals[(size_t)i * 3]);
					}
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

			// Reverse glTF CCW -> DF3 CW winding (unless negative-det transform already flipped it).
			if (!flipWinding)
			{
				for (size_t i = 0; i < sm.indices.size(); i += 3)
					std::swap(sm.indices[i + 1], sm.indices[i + 2]);
			}

			outMeshes.push_back(std::move(sm));
		}
	}

	return true;
}

bool ReadSceneGlb(const std::string& path,
				  std::vector<SceneMesh>& outMeshes,
				  std::string& err,
				  std::vector<dfw::Light>* outLights)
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
	return ReadSceneGlbBytes(buf.data(), buf.size(), outMeshes, err, outLights);
}

} // namespace df3convert
