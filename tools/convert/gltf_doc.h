/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_CONVERT_GLTF_DOC_H
#define DF3_TOOLS_CONVERT_GLTF_DOC_H

// Zero-dependency binary glTF 2.0 (.glb) reader for df3convert (MDL-04).
// Parses the JSON chunk into a strict DOM and reads typed accessors
// (BYTE/UBYTE/SHORT/USHORT/UINT/FLOAT, SCALAR/VEC2/VEC3/VEC4/MAT4,
// normalized or unnormalized, strided or tightly packed) from the BIN chunk.

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace df3convert
{

struct JsonValue
{
	enum Type
	{
		kNull,
		kBool,
		kNumber,
		kString,
		kArray,
		kObject
	};

	Type type = kNull;
	bool b = false;
	double num = 0.0;
	std::string str;
	std::vector<JsonValue> arr;
	std::vector<std::pair<std::string, JsonValue>> obj;

	// Out-of-line special members so Clang + libstdc++ C++20 sees complete JsonValue inside std::pair.
	JsonValue();
	~JsonValue();
	JsonValue(const JsonValue&);
	JsonValue(JsonValue&&) noexcept;
	JsonValue& operator=(const JsonValue&);
	JsonValue& operator=(JsonValue&&) noexcept;

	const JsonValue* Get(const char* key) const;
	double Num(const char* key, double def = 0.0) const;
	int64_t Int(const char* key, int64_t def = 0) const;
	bool Bool(const char* key, bool def = false) const;
	std::string Str(const char* key, const char* def = "") const;

	size_t Size() const { return type == kArray ? arr.size() : 0; }
	const JsonValue& operator[](size_t i) const { return arr[i]; }
};

bool ParseJsonText(const char* data, size_t size, JsonValue& out, std::string& err);

struct GltfDoc
{
	JsonValue root;
	std::vector<uint8_t> bin;

	// Read accessor `index` as doubles (`components` = 1, 2, 3, 4, or 16).
	// Applies glTF `normalized` conversion when `accessor.normalized == true`.
	bool ReadAccessorDouble(int index, std::vector<double>& out, int& components, std::string& err) const;

	// Read integer scalar/vector accessor `index` directly as uint32 values
	// (no normalization; suitable for INDICES and JOINTS_0).
	bool ReadAccessorU32(int index, std::vector<uint32_t>& out, int& components, std::string& err) const;
};

bool ReadGlbDocument(const uint8_t* data, size_t size, GltfDoc& out, std::string& err);

} // namespace df3convert

#endif // DF3_TOOLS_CONVERT_GLTF_DOC_H
