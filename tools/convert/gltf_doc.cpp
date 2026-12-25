/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/convert/gltf_doc.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace df3convert
{

JsonValue::JsonValue() = default;
JsonValue::~JsonValue() = default;
JsonValue::JsonValue(const JsonValue&) = default;
JsonValue::JsonValue(JsonValue&&) noexcept = default;
JsonValue& JsonValue::operator=(const JsonValue&) = default;
JsonValue& JsonValue::operator=(JsonValue&&) noexcept = default;

const JsonValue* JsonValue::Get(const char* key) const
{
	if (type != kObject || !key)
		return nullptr;
	for (const auto& kv : obj)
	{
		if (kv.first == key)
			return &kv.second;
	}
	return nullptr;
}

double JsonValue::Num(const char* key, double def) const
{
	const JsonValue* p = Get(key);
	return (p && p->type == kNumber) ? p->num : def;
}

int64_t JsonValue::Int(const char* key, int64_t def) const
{
	const JsonValue* p = Get(key);
	return (p && p->type == kNumber) ? (int64_t)std::llround(p->num) : def;
}

bool JsonValue::Bool(const char* key, bool def) const
{
	const JsonValue* p = Get(key);
	return (p && p->type == kBool) ? p->b : def;
}

std::string JsonValue::Str(const char* key, const char* def) const
{
	const JsonValue* p = Get(key);
	return (p && p->type == kString) ? p->str : std::string(def ? def : "");
}

namespace
{

constexpr uint32_t kGlbMagic = 0x46546C67u;     // "glTF"
constexpr uint32_t kGlbChunkJson = 0x4E4F534Au; // "JSON"
constexpr uint32_t kGlbChunkBin = 0x004E4942u;  // "BIN\0"

uint32_t ReadU32LE(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint16_t ReadU16LE(const uint8_t* p)
{
	return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

int16_t ReadI16LE(const uint8_t* p)
{
	return (int16_t)ReadU16LE(p);
}

float ReadF32LE(const uint8_t* p)
{
	const uint32_t bits = ReadU32LE(p);
	float f = 0.0f;
	std::memcpy(&f, &bits, sizeof(f));
	return f;
}

struct JsonParser
{
	const char* s = nullptr;
	size_t n = 0;
	size_t i = 0;
	int depth = 0;
	std::string err;

	JsonParser(const char* data, size_t size) : s(data), n(size) {}

	void SkipWs()
	{
		while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r'))
			++i;
	}

	bool Fail(const char* msg)
	{
		if (err.empty())
			err = std::string(msg) + " at byte " + std::to_string(i);
		return false;
	}

	bool Literal(const char* word, size_t len)
	{
		if (i + len > n || std::memcmp(s + i, word, len) != 0)
			return Fail("unexpected literal");
		i += len;
		return true;
	}

	static void AppendUtf8(uint32_t cp, std::string& out)
	{
		if (cp < 0x80)
			out.push_back((char)cp);
		else if (cp < 0x800)
		{
			out.push_back((char)(0xC0 | (cp >> 6)));
			out.push_back((char)(0x80 | (cp & 0x3F)));
		}
		else if (cp < 0x10000)
		{
			out.push_back((char)(0xE0 | (cp >> 12)));
			out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
			out.push_back((char)(0x80 | (cp & 0x3F)));
		}
		else
		{
			out.push_back((char)(0xF0 | (cp >> 18)));
			out.push_back((char)(0x80 | ((cp >> 12) & 0x3F)));
			out.push_back((char)(0x80 | ((cp >> 6) & 0x3F)));
			out.push_back((char)(0x80 | (cp & 0x3F)));
		}
	}

	bool ParseHex4(uint32_t& cp)
	{
		if (i + 4 > n)
			return Fail("truncated \\u escape");
		cp = 0;
		for (int k = 0; k < 4; ++k)
		{
			const char h = s[i++];
			cp <<= 4;
			if (h >= '0' && h <= '9')
				cp |= (uint32_t)(h - '0');
			else if (h >= 'a' && h <= 'f')
				cp |= (uint32_t)(h - 'a' + 10);
			else if (h >= 'A' && h <= 'F')
				cp |= (uint32_t)(h - 'A' + 10);
			else
				return Fail("invalid \\u escape");
		}
		return true;
	}

	bool ParseString(std::string& out)
	{
		if (i >= n || s[i] != '"')
			return Fail("expected string");
		++i;
		out.clear();
		while (i < n && s[i] != '"')
		{
			const char c = s[i++];
			if ((unsigned char)c < 0x20)
				return Fail("control character in string");
			if (c != '\\')
			{
				out.push_back(c);
				continue;
			}
			if (i >= n)
				return Fail("unterminated escape");
			const char e = s[i++];
			switch (e)
			{
			case '"':
			case '\\':
			case '/': out.push_back(e); break;
			case 'b': out.push_back('\b'); break;
			case 'f': out.push_back('\f'); break;
			case 'n': out.push_back('\n'); break;
			case 'r': out.push_back('\r'); break;
			case 't': out.push_back('\t'); break;
			case 'u':
			{
				uint32_t c1 = 0;
				if (!ParseHex4(c1))
					return false;
				if (c1 >= 0xD800 && c1 < 0xDC00 && i + 2 <= n && s[i] == '\\' && s[i + 1] == 'u')
				{
					i += 2;
					uint32_t c2 = 0;
					if (!ParseHex4(c2))
						return false;
					c1 = 0x10000u + ((c1 - 0xD800u) << 10) + (c2 - 0xDC00u);
				}
				AppendUtf8(c1, out);
				break;
			}
			default: return Fail("unknown escape sequence");
			}
		}
		if (i >= n)
			return Fail("unterminated string");
		++i;
		return true;
	}

	bool ParseNumber(double& out)
	{
		const size_t start = i;
		if (i < n && s[i] == '-')
			++i;
		while (i < n &&
			   ((s[i] >= '0' && s[i] <= '9') || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-'))
			++i;
		if (i == start)
			return Fail("invalid number");
		std::string tok(s + start, i - start);
		char* endPtr = nullptr;
		out = std::strtod(tok.c_str(), &endPtr);
		if (!endPtr || *endPtr != '\0' || !std::isfinite(out))
			return Fail("invalid number");
		return true;
	}

	bool ParseValue(JsonValue& v)
	{
		if (++depth > 64)
			return Fail("JSON nesting too deep");
		SkipWs();
		if (i >= n)
			return Fail("unexpected end of JSON");

		const char c = s[i];
		bool ok = true;
		if (c == '{')
		{
			v.type = JsonValue::kObject;
			++i;
			SkipWs();
			if (i < n && s[i] == '}')
			{
				++i;
			}
			else
			{
				for (;;)
				{
					SkipWs();
					std::pair<std::string, JsonValue> kv;
					if (!ParseString(kv.first))
						return false;
					SkipWs();
					if (i >= n || s[i] != ':')
						return Fail("expected ':'");
					++i;
					if (!ParseValue(kv.second))
						return false;
					v.obj.push_back(std::move(kv));
					SkipWs();
					if (i < n && s[i] == ',')
					{
						++i;
						continue;
					}
					if (i < n && s[i] == '}')
					{
						++i;
						break;
					}
					return Fail("expected ',' or '}'");
				}
			}
		}
		else if (c == '[')
		{
			v.type = JsonValue::kArray;
			++i;
			SkipWs();
			if (i < n && s[i] == ']')
			{
				++i;
			}
			else
			{
				for (;;)
				{
					JsonValue elem;
					if (!ParseValue(elem))
						return false;
					v.arr.push_back(std::move(elem));
					SkipWs();
					if (i < n && s[i] == ',')
					{
						++i;
						continue;
					}
					if (i < n && s[i] == ']')
					{
						++i;
						break;
					}
					return Fail("expected ',' or ']'");
				}
			}
		}
		else if (c == '"')
		{
			v.type = JsonValue::kString;
			ok = ParseString(v.str);
		}
		else if (c == 't')
		{
			v.type = JsonValue::kBool;
			v.b = true;
			ok = Literal("true", 4);
		}
		else if (c == 'f')
		{
			v.type = JsonValue::kBool;
			v.b = false;
			ok = Literal("false", 5);
		}
		else if (c == 'n')
		{
			v.type = JsonValue::kNull;
			ok = Literal("null", 4);
		}
		else if (c == '-' || (c >= '0' && c <= '9'))
		{
			v.type = JsonValue::kNumber;
			ok = ParseNumber(v.num);
		}
		else
		{
			ok = Fail("unexpected character");
		}
		--depth;
		return ok;
	}
};

struct AccessorLayout
{
	int componentType = 0;
	int components = 0;
	size_t elemSize = 0;
	size_t stride = 0;
	size_t count = 0;
	size_t baseOffset = 0;
	bool normalized = false;
};

bool ResolveAccessor(const GltfDoc& doc, int index, AccessorLayout& lay, std::string& err)
{
	const JsonValue* accs = doc.root.Get("accessors");
	const JsonValue* views = doc.root.Get("bufferViews");
	if (!accs || !views || index < 0 || (size_t)index >= accs->Size())
		return err = "accessor index out of range", false;

	const JsonValue& a = (*accs)[(size_t)index];
	if (a.Get("sparse"))
		return err = "sparse glTF accessors are not supported", false;

	const int bvIdx = (int)a.Int("bufferView", -1);
	if (bvIdx < 0 || (size_t)bvIdx >= views->Size())
		return err = "accessor bufferView out of range", false;
	const JsonValue& bv = (*views)[(size_t)bvIdx];

	const int64_t count = a.Int("count", -1);
	if (count < 0)
		return err = "accessor has negative count", false;
	lay.count = (size_t)count;
	lay.componentType = (int)a.Int("componentType", 0);
	lay.normalized = a.Bool("normalized", false);

	const std::string t = a.Str("type");
	if (t == "SCALAR")
		lay.components = 1;
	else if (t == "VEC2")
		lay.components = 2;
	else if (t == "VEC3")
		lay.components = 3;
	else if (t == "VEC4")
		lay.components = 4;
	else if (t == "MAT4")
		lay.components = 16;
	else
		return err = "unsupported accessor type `" + t + "`", false;

	size_t compBytes = 0;
	switch (lay.componentType)
	{
	case 5120:
	case 5121: compBytes = 1; break;
	case 5122:
	case 5123: compBytes = 2; break;
	case 5125:
	case 5126: compBytes = 4; break;
	default: return err = "unsupported accessor componentType", false;
	}
	lay.elemSize = compBytes * (size_t)lay.components;

	const int64_t bvOff = bv.Int("byteOffset", 0);
	const int64_t bvLen = bv.Int("byteLength", 0);
	const int64_t aOff = a.Int("byteOffset", 0);
	const int64_t bvStride = bv.Int("byteStride", 0);
	if (bvOff < 0 || bvLen < 0 || aOff < 0 || bvStride < 0)
		return err = "negative bufferView/accessor offset", false;

	lay.stride = bvStride > 0 ? (size_t)bvStride : lay.elemSize;
	if (lay.stride < lay.elemSize)
		return err = "bufferView byteStride smaller than element size", false;

	if ((size_t)bvOff > doc.bin.size() || (size_t)bvLen > doc.bin.size() - (size_t)bvOff)
		return err = "bufferView exceeds GLB BIN chunk", false;
	if ((size_t)aOff > (size_t)bvLen)
		return err = "accessor byteOffset exceeds bufferView", false;

	if (lay.count > 0)
	{
		const size_t avail = (size_t)bvLen - (size_t)aOff;
		if (avail < lay.elemSize || (lay.count - 1) > (avail - lay.elemSize) / lay.stride)
			return err = "accessor exceeds bufferView length", false;
	}
	lay.baseOffset = (size_t)bvOff + (size_t)aOff;
	return true;
}

} // namespace

bool ParseJsonText(const char* data, size_t size, JsonValue& out, std::string& err)
{
	out = JsonValue();
	if (!data)
		return err = "null JSON buffer", false;
	JsonParser p(data, size);
	if (!p.ParseValue(out))
		return err = p.err, false;
	p.SkipWs();
	if (p.i != p.n)
		return err = "trailing characters after JSON document", false;
	return true;
}

bool GltfDoc::ReadAccessorDouble(int index, std::vector<double>& out, int& components, std::string& err) const
{
	AccessorLayout lay;
	if (!ResolveAccessor(*this, index, lay, err))
		return false;
	components = lay.components;
	out.resize(lay.count * (size_t)lay.components);

	for (size_t i = 0; i < lay.count; ++i)
	{
		const uint8_t* p = bin.data() + lay.baseOffset + i * lay.stride;
		for (int c = 0; c < lay.components; ++c)
		{
			double v = 0.0;
			switch (lay.componentType)
			{
			case 5120:
			{
				const int8_t s = (int8_t)p[c];
				v = lay.normalized ? std::max((double)s / 127.0, -1.0) : (double)s;
				break;
			}
			case 5121:
			{
				const uint8_t u = p[c];
				v = lay.normalized ? (double)u / 255.0 : (double)u;
				break;
			}
			case 5122:
			{
				const int16_t s = ReadI16LE(p + (size_t)c * 2);
				v = lay.normalized ? std::max((double)s / 32767.0, -1.0) : (double)s;
				break;
			}
			case 5123:
			{
				const uint16_t u = ReadU16LE(p + (size_t)c * 2);
				v = lay.normalized ? (double)u / 65535.0 : (double)u;
				break;
			}
			case 5125:
			{
				const uint32_t u = ReadU32LE(p + (size_t)c * 4);
				v = (double)u;
				break;
			}
			case 5126:
			{
				v = (double)ReadF32LE(p + (size_t)c * 4);
				break;
			}
			default: break;
			}
			out[i * (size_t)lay.components + (size_t)c] = v;
		}
	}
	return true;
}

bool GltfDoc::ReadAccessorU32(int index, std::vector<uint32_t>& out, int& components, std::string& err) const
{
	AccessorLayout lay;
	if (!ResolveAccessor(*this, index, lay, err))
		return false;
	components = lay.components;
	out.resize(lay.count * (size_t)lay.components);

	for (size_t i = 0; i < lay.count; ++i)
	{
		const uint8_t* p = bin.data() + lay.baseOffset + i * lay.stride;
		for (int c = 0; c < lay.components; ++c)
		{
			uint32_t v = 0;
			switch (lay.componentType)
			{
			case 5121: v = (uint32_t)p[c]; break;
			case 5123: v = (uint32_t)ReadU16LE(p + (size_t)c * 2); break;
			case 5125: v = ReadU32LE(p + (size_t)c * 4); break;
			default: return err = "accessor is not unsigned integer", false;
			}
			out[i * (size_t)lay.components + (size_t)c] = v;
		}
	}
	return true;
}

bool ReadGlbDocument(const uint8_t* data, size_t size, GltfDoc& out, std::string& err)
{
	out = GltfDoc();
	if (!data || size < 20)
		return err = "GLB file too short", false;
	if (ReadU32LE(data) != kGlbMagic)
		return err = "not a GLB file (bad magic)", false;
	const uint32_t version = ReadU32LE(data + 4);
	if (version != 2)
		return err = "unsupported GLB version " + std::to_string(version), false;
	const uint32_t totalLen = ReadU32LE(data + 8);
	if (totalLen > size || totalLen < 20)
		return err = "GLB total length invalid", false;

	size_t off = 12;
	bool seenJson = false;
	while (off + 8 <= totalLen)
	{
		const uint32_t chunkLen = ReadU32LE(data + off);
		const uint32_t chunkType = ReadU32LE(data + off + 4);
		off += 8;
		if (chunkLen > totalLen - off)
			return err = "GLB chunk exceeds file length", false;
		if (chunkType == kGlbChunkJson)
		{
			if (seenJson)
				return err = "duplicate GLB JSON chunk", false;
			seenJson = true;
			if (!ParseJsonText((const char*)(data + off), chunkLen, out.root, err))
				return err = "GLB JSON parse error: " + err, false;
			if (out.root.type != JsonValue::kObject)
				return err = "GLB JSON root is not an object", false;
		}
		else if (chunkType == kGlbChunkBin)
		{
			if (!out.bin.empty())
				return err = "duplicate GLB BIN chunk", false;
			out.bin.assign(data + off, data + off + chunkLen);
		}
		off += chunkLen;
	}
	if (!seenJson)
		return err = "GLB missing JSON chunk", false;
	return true;
}

} // namespace df3convert
