/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/ef2_model.h"

#include "src/asset/dfls.h"
#include "src/asset/dfo.h"
#include "src/asset/dfo_df3.h"
#include "src/asset/dfw.h"
#include "src/core/dfscript.h"
#include "tools/migrate/image.h"
#include "tools/migrate/material.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

namespace df3migrate
{
namespace
{

namespace fs = std::filesystem;

constexpr uint32_t kSkbIdent = 0x204C4B53u;  // "SKL "
constexpr uint32_t kSkmIdent = 0x4850524Du;  // "MRPH"
constexpr uint32_t kSkanIdent = 0x4E414B53u; // "SKAN"
constexpr uint32_t kTanIdent = 0x204E4154u;  // "TAN "
constexpr float kSkanQuatScale = 1.0f / 32767.0f;
constexpr float kSkanOffsetScale = 1.0f / 63.0f;
constexpr float kPi = 3.14159265358979323846f;

uint16_t RdU16(const uint8_t* p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
int16_t RdI16(const uint8_t* p) { return (int16_t)RdU16(p); }
uint32_t RdU32(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
int32_t RdI32(const uint8_t* p) { return (int32_t)RdU32(p); }
float RdF32(const uint8_t* p)
{
	const uint32_t b = RdU32(p);
	float f = 0.0f;
	std::memcpy(&f, &b, sizeof(f));
	return f;
}

std::string ToLower(std::string s)
{
	for (char& c : s)
		c = (c == '\\') ? '/' : (char)std::tolower((unsigned char)c);
	return s;
}

std::string Trim(const std::string& s)
{
	size_t a = 0;
	while (a < s.size() && std::isspace((unsigned char)s[a]))
		++a;
	size_t b = s.size();
	while (b > a && std::isspace((unsigned char)s[b - 1]))
		--b;
	return s.substr(a, b - a);
}

std::string StripExt(std::string s)
{
	s = ToLower(std::move(s));
	while (s.size() >= 2 && s[0] == '.' && s[1] == '/')
		s.erase(0, 2);
	while (!s.empty() && s[0] == '/')
		s.erase(0, 1);
	const size_t slash = s.rfind('/');
	const size_t dot = s.rfind('.');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
		s.resize(dot);
	return s;
}

std::string StripImageExt(std::string s)
{
	s = ToLower(std::move(s));
	while (s.size() >= 2 && s[0] == '.' && s[1] == '/')
		s.erase(0, 2);
	while (!s.empty() && s[0] == '/')
		s.erase(0, 1);
	const size_t slash = s.rfind('/');
	const size_t dot = s.rfind('.');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
	{
		const std::string ext = s.substr(dot);
		// .tgaa is a typo in 17 retail EF2 Attrexian .tik files (e.g. body.tgaa).
		if (ext == ".dds" || ext == ".tga" || ext == ".tgaa" || ext == ".jpg" || ext == ".jpeg" || ext == ".png")
			s.resize(dot);
	}
	return s;
}

std::string CleanCString(const uint8_t* p, size_t maxLen)
{
	size_t n = 0;
	while (n < maxLen && p[n] != 0)
		++n;
	return std::string(reinterpret_cast<const char*>(p), n);
}

std::string JoinRelPath(const std::string& baseDir, const std::string& rel)
{
	std::string r = ToLower(rel);
	if (r.empty())
		return r;
	if (r.rfind("models/", 0) == 0 || r.rfind("textures/", 0) == 0 || r.rfind("sound/", 0) == 0 ||
		r.rfind("shaders/", 0) == 0 || r.find('/') != std::string::npos)
	{
		if (r.rfind("models/", 0) == 0 || r.rfind("textures/", 0) == 0)
			return r;
	}
	if (baseDir.empty())
		return r;
	std::string b = ToLower(baseDir);
	while (!b.empty() && b.back() == '/')
		b.pop_back();
	while (!r.empty() && r.front() == '/')
		r.erase(0, 1);
	return b + "/" + r;
}

bool WriteBytesFile(const fs::path& dst, const void* data, size_t n, std::string& err)
{
	std::error_code ec;
	if (dst.has_parent_path())
		fs::create_directories(dst.parent_path(), ec);
	FILE* f = std::fopen(dst.string().c_str(), "wb");
	if (!f)
	{
		err = "cannot open for write: " + dst.string();
		return false;
	}
	const bool ok = (n == 0) || (std::fwrite(data, 1, n, f) == n);
	if (std::fclose(f) != 0 || !ok)
	{
		err = "write failed: " + dst.string();
		return false;
	}
	return true;
}

bool ReadVfsFile(const Game& g, const std::string& path, std::vector<uint8_t>& out, std::string& err)
{
	const std::string key = ToLower(path);
	auto it = g.entries.find(key);
	if (it == g.entries.end())
	{
		err = "missing VFS file: " + key;
		return false;
	}
	return ReadEntry(g, it->second, out, err);
}

// ---------------------------------------------------------------------------
// Quaternion & 3x4 / 4x4 matrix math (column-vector, matching dfo_anim.cpp)

struct Mat3x4
{
	float m[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
};

void NormQuat(float q[4])
{
	const float l = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
	if (l > 1e-8f)
	{
		const float inv = 1.0f / l;
		for (int i = 0; i < 4; ++i)
			q[i] *= inv;
	}
	else
	{
		q[0] = q[1] = q[2] = 0.0f;
		q[3] = 1.0f;
	}
}

Mat3x4 MatFromTR(const float t[3], const float q[4])
{
	const float x = q[0], y = q[1], z = q[2], w = q[3];
	Mat3x4 o;
	o.m[0] = 1.0f - 2.0f * (y * y + z * z);
	o.m[1] = 2.0f * (x * y - z * w);
	o.m[2] = 2.0f * (x * z + y * w);
	o.m[3] = t[0];
	o.m[4] = 2.0f * (x * y + z * w);
	o.m[5] = 1.0f - 2.0f * (x * x + z * z);
	o.m[6] = 2.0f * (y * z - x * w);
	o.m[7] = t[1];
	o.m[8] = 2.0f * (x * z - y * w);
	o.m[9] = 2.0f * (y * z + x * w);
	o.m[10] = 1.0f - 2.0f * (x * x + y * y);
	o.m[11] = t[2];
	return o;
}

Mat3x4 Mul3x4(const Mat3x4& a, const Mat3x4& b)
{
	Mat3x4 r;
	for (int row = 0; row < 3; ++row)
	{
		const float a0 = a.m[row * 4 + 0];
		const float a1 = a.m[row * 4 + 1];
		const float a2 = a.m[row * 4 + 2];
		const float a3 = a.m[row * 4 + 3];
		r.m[row * 4 + 0] = a0 * b.m[0] + a1 * b.m[4] + a2 * b.m[8];
		r.m[row * 4 + 1] = a0 * b.m[1] + a1 * b.m[5] + a2 * b.m[9];
		r.m[row * 4 + 2] = a0 * b.m[2] + a1 * b.m[6] + a2 * b.m[10];
		r.m[row * 4 + 3] = a0 * b.m[3] + a1 * b.m[7] + a2 * b.m[11] + a3;
	}
	return r;
}

void TransformPt(const Mat3x4& m, const float p[3], float out[3])
{
	out[0] = m.m[0] * p[0] + m.m[1] * p[1] + m.m[2] * p[2] + m.m[3];
	out[1] = m.m[4] * p[0] + m.m[5] * p[1] + m.m[6] * p[2] + m.m[7];
	out[2] = m.m[8] * p[0] + m.m[9] * p[1] + m.m[10] * p[2] + m.m[11];
}

void TransformDir(const Mat3x4& m, const float v[3], float out[3])
{
	out[0] = m.m[0] * v[0] + m.m[1] * v[1] + m.m[2] * v[2];
	out[1] = m.m[4] * v[0] + m.m[5] * v[1] + m.m[6] * v[2];
	out[2] = m.m[8] * v[0] + m.m[9] * v[1] + m.m[10] * v[2];
}

// Invert a rigid 3x4 transform (orthonormal 3x3 + translation) into a column-major 4x4 IBM.
void RigidInverseColMajor4x4(const Mat3x4& w, float out16[16])
{
	// R^T
	const float r00 = w.m[0], r01 = w.m[4], r02 = w.m[8];
	const float r10 = w.m[1], r11 = w.m[5], r12 = w.m[9];
	const float r20 = w.m[2], r21 = w.m[6], r22 = w.m[10];
	const float tx = w.m[3], ty = w.m[7], tz = w.m[11];
	const float itx = -(r00 * tx + r01 * ty + r02 * tz);
	const float ity = -(r10 * tx + r11 * ty + r12 * tz);
	const float itz = -(r20 * tx + r21 * ty + r22 * tz);

	// Column 0
	out16[0] = r00; out16[1] = r10; out16[2] = r20; out16[3] = 0.0f;
	// Column 1
	out16[4] = r01; out16[5] = r11; out16[6] = r21; out16[7] = 0.0f;
	// Column 2
	out16[8] = r02; out16[9] = r12; out16[10] = r22; out16[11] = 0.0f;
	// Column 3
	out16[12] = itx; out16[13] = ity; out16[14] = itz; out16[15] = 1.0f;
}

// ---------------------------------------------------------------------------
// Parsed EF2 TIKI definitions

struct TikReplaceSurface
{
	std::string targetSurf;
	std::string sourceSurf;
	std::string skbPath;
	std::string skmPath;
};

struct TikBoneMap
{
	std::string boneName;
	std::string surfaceName;
	float radius = 0.0f;
	float extra = 0.0f;
};

struct TikAnimCmd
{
	bool isClient = false;
	std::string frameTok; // number, "entry", "exit", "first", "last", "every"
	std::vector<std::string> args;
};

struct TikAlias
{
	std::string alias;
	std::string realName;
	std::string params;
	bool isClient = false;
};

struct TikAnimEntry
{
	std::string alias;
	std::string skaPath;
	float weight = 1.0f;
	float blendTime = 0.2f;
	std::vector<std::string> flags;
	std::vector<TikAnimCmd> cmds;
};

struct ParsedTik
{
	bool hasTikiHeader = false;
	bool hasSetupSection = false;
	float scale = 1.0f;
	float radius = 0.0f;
	std::string setupPath;
	std::vector<std::string> seenTexPaths;
	std::string skelModelPath;
	std::string morphFilePath;
	std::map<std::string, std::vector<std::pair<std::string, std::string>>> surfaceShaders; // lower surfName -> ordered (rawShader, texDir)
	std::map<std::string, std::vector<std::string>> surfaceFlags;              // lower surfName -> setup flags
	std::vector<TikReplaceSurface> replacements;
	std::vector<TikBoneMap> boneMappings;
	std::set<std::string> nodrawSurfaces;
	std::vector<std::vector<std::string>> initServerCmds;
	std::vector<std::vector<std::string>> initClientCmds;
	std::vector<TikAlias> aliases;
	std::vector<TikAnimEntry> anims;
	std::string primaryTanPath;
	std::map<std::string, std::vector<std::pair<std::string, float>>> expressions;
};

std::string StripComments(const std::string& src)
{
	std::string out;
	out.reserve(src.size());
	bool inQuote = false;
	size_t i = 0;
	const size_t n = src.size();
	while (i < n)
	{
		if (src[i] == '"')
		{
			inQuote = !inQuote;
			out.push_back(src[i++]);
			continue;
		}
		if (!inQuote && i + 1 < n && src[i] == '/' && src[i + 1] == '/')
		{
			while (i < n && src[i] != '\n')
				++i;
			continue;
		}
		if (!inQuote && i + 1 < n && src[i] == '/' && src[i + 1] == '*')
		{
			i += 2;
			while (i + 1 < n && !(src[i] == '*' && src[i + 1] == '/'))
			{
				if (src[i] == '\n')
					out.push_back('\n');
				++i;
			}
			if (i + 1 < n)
				i += 2;
			continue;
		}
		out.push_back(src[i++]);
	}
	return out;
}

std::string ApplyDefines(const std::string& line, const std::map<std::string, std::string>& defs)
{
	std::string out;
	size_t i = 0;
	while (i < line.size())
	{
		if (line[i] == '$')
		{
			size_t end = line.find('$', i + 1);
			if (end != std::string::npos && end > i + 1)
			{
				const std::string key = ToLower(line.substr(i + 1, end - i - 1));
				auto it = defs.find(key);
				if (it != defs.end())
				{
					out += it->second;
					i = end + 1;
					continue;
				}
			}
		}
		out.push_back(line[i++]);
	}
	return out;
}

std::vector<std::string> TokenizeLine(const std::string& line)
{
	std::vector<std::string> toks;
	size_t i = 0;
	const size_t n = line.size();
	while (i < n)
	{
		while (i < n && std::isspace((unsigned char)line[i]))
			++i;
		if (i >= n)
			break;
		if (line[i] == '{' || line[i] == '}')
		{
			toks.push_back(std::string(1, line[i++]));
			continue;
		}
		if (line[i] == '"')
		{
			++i;
			const size_t s = i;
			while (i < n && line[i] != '"')
				++i;
			toks.push_back(line.substr(s, i - s));
			if (i < n)
				++i;
			continue;
		}
		const size_t s = i;
		while (i < n && !std::isspace((unsigned char)line[i]) && line[i] != '{' && line[i] != '}')
			++i;
		toks.push_back(line.substr(s, i - s));
	}
	return toks;
}

bool ExpandTikText(const Game& g,
				   const std::string& path,
				   std::map<std::string, std::string>& defs,
				   std::set<std::string>& activeStack,
				   std::vector<std::vector<std::string>>& outLines,
				   bool quiet,
				   std::string& err)
{
	const std::string key = ToLower(path);
	if (activeStack.count(key))
		return true; // guard include cycle
	std::vector<uint8_t> raw;
	if (!ReadVfsFile(g, key, raw, err))
		return false;

	activeStack.insert(key);
	const std::string clean = StripComments(std::string(reinterpret_cast<const char*>(raw.data()), raw.size()));
	std::istringstream iss(clean);
	std::string line;
	while (std::getline(iss, line))
	{
		const std::string trimmed = Trim(line);
		if (trimmed.empty())
			continue;
		const std::string expanded = ApplyDefines(trimmed, defs);
		auto toks = TokenizeLine(expanded);
		if (toks.empty())
			continue;
		const std::string kw = ToLower(toks[0]);
		if (kw == "$define" && toks.size() >= 3)
		{
			std::string val;
			for (size_t k = 2; k < toks.size(); ++k)
			{
				if (!val.empty())
					val += ' ';
				val += toks[k];
			}
			defs[ToLower(toks[1])] = val;
			continue;
		}
		if (kw == "$include" && toks.size() >= 2)
		{
			std::string incErr;
			if (!ExpandTikText(g, toks[1], defs, activeStack, outLines, quiet, incErr))
			{
				// Tolerate missing optional includes (e.g. aidata/dialog) with warning.
				if (!quiet)
					fprintf(stderr, "  warn: $include '%s' skipped (%s)\n", toks[1].c_str(), incErr.c_str());
			}
			continue;
		}
		outLines.push_back(std::move(toks));
	}
	activeStack.erase(key);
	return true;
}

bool ParseEf2Tik(const Game& g, const std::string& tikPath, bool quiet, ParsedTik& out, std::string& err)
{
	std::map<std::string, std::string> defs;
	std::set<std::string> active;
	std::vector<std::vector<std::string>> lines;
	if (!ExpandTikText(g, tikPath, defs, active, lines, quiet, err))
		return false;

	enum class Section
	{
		None,
		Setup,
		Init,
		InitServer,
		InitClient,
		Animations,
		AnimBlock,
		AnimServer,
		AnimClient,
		Expressions,
		ExprEntry,
		SkipBlock
	};

	Section sec = Section::None;
	int braceDepth = 0;
	int skipStartDepth = 0;
	int parenDepth = 0;
	// Ritual TIKI keeps setup path separate from animations dir so $include
	// sharedanim blocks never clobber setup surface texture resolution.
	std::string setupPath;
	std::string animPath;
	std::string curTexPath;
	std::vector<std::string> seenTexPaths;
	bool pendingSection = false;
	Section nextSec = Section::None;
	TikAnimEntry curAnim;
	bool hasCurAnim = false;
	std::string curExprName;

	auto flushAnim = [&]() {
		if (hasCurAnim && !curAnim.alias.empty() && !curAnim.skaPath.empty())
			out.anims.push_back(std::move(curAnim));
		curAnim = TikAnimEntry{};
		hasCurAnim = false;
	};

	auto countParens = [](const std::vector<std::string>& ts, int& depth) {
		for (const auto& t : ts)
		{
			if (t == "(")
				++depth;
			else if (t == ")" && depth > 0)
				--depth;
		}
	};

	for (const auto& toks : lines)
	{
		if (toks.empty())
			continue;
		const std::string k0 = ToLower(toks[0]);
		if (k0 == "tiki")
		{
			out.hasTikiHeader = true;
			continue;
		}

		// Handle bare braces
		if (toks.size() == 1 && toks[0] == "{")
		{
			++braceDepth;
			if (pendingSection)
			{
				sec = nextSec;
				pendingSection = false;
			}
			continue;
		}
		if (toks.size() == 1 && toks[0] == "}")
		{
			--braceDepth;
			if (sec == Section::SkipBlock)
			{
				if (braceDepth <= skipStartDepth)
				{
					sec = Section::None;
					braceDepth = 0;
				}
			}
			else if (sec == Section::ExprEntry)
			{
				curExprName.clear();
				sec = Section::Expressions;
			}
			else if (sec == Section::Expressions)
			{
				sec = Section::None;
				braceDepth = 0;
			}
			else if (sec == Section::InitServer || sec == Section::InitClient)
			{
				parenDepth = 0;
				sec = Section::Init;
			}
			else if (sec == Section::AnimServer || sec == Section::AnimClient)
			{
				parenDepth = 0;
				sec = Section::AnimBlock;
			}
			else if (sec == Section::AnimBlock)
			{
				flushAnim();
				sec = Section::Animations;
			}
			else if (braceDepth <= 0)
			{
				flushAnim();
				sec = Section::None;
				braceDepth = 0;
			}
			continue;
		}

		if (sec == Section::SkipBlock)
		{
			for (const auto& t : toks)
			{
				if (t == "{")
					++braceDepth;
				else if (t == "}")
				{
					--braceDepth;
					if (braceDepth <= skipStartDepth)
					{
						sec = Section::None;
						braceDepth = 0;
						break;
					}
				}
			}
			continue;
		}

		// Top-level sections
		if (sec == Section::None)
		{
			if (k0 == "setup")
			{
				out.hasSetupSection = true;
				curTexPath.clear();
				pendingSection = true;
				nextSec = Section::Setup;
			}
			else if (k0 == "init")
			{
				pendingSection = true;
				nextSec = Section::Init;
			}
			else if (k0 == "animations")
			{
				pendingSection = true;
				nextSec = Section::Animations;
				if (toks.size() >= 2 && toks[1] != "{" && toks[1][0] != '(')
					animPath = ToLower(toks[1]);
				else
					animPath = setupPath;
			}
			else if (k0 == "expressions")
			{
				pendingSection = true;
				nextSec = Section::Expressions;
			}
			else
			{
				pendingSection = true;
				nextSec = Section::SkipBlock;
				skipStartDepth = braceDepth;
			}
			if (toks.back() == "{")
			{
				++braceDepth;
				sec = nextSec;
				pendingSection = false;
			}
			continue;
		}

		if (sec == Section::Setup)
		{
			if (k0 == "scale" && toks.size() >= 2)
				out.scale = std::strtof(toks[1].c_str(), nullptr);
			else if (k0 == "radius" && toks.size() >= 2)
				out.radius = std::strtof(toks[1].c_str(), nullptr);
			else if (k0 == "path" && toks.size() >= 2)
			{
				setupPath = ToLower(toks[1]);
				curTexPath.clear();
			}
			else if (k0 == "texturepath" && toks.size() >= 2)
			{
				curTexPath = ToLower(toks[1]);
				seenTexPaths.push_back(curTexPath);
			}
			else if (k0 == "skelmodel" && toks.size() >= 2)
			{
				std::string cand = JoinRelPath(setupPath, toks[1]);
				if (!g.entries.count(ToLower(cand)))
				{
					// Some EF2 retail .tik files (e.g. romulan_stx-female*.tik) set texturepath
					// instead of path before overriding skelmodel.
					for (auto it = seenTexPaths.rbegin(); it != seenTexPaths.rend(); ++it)
					{
						const std::string alt = JoinRelPath(*it, toks[1]);
						if (g.entries.count(ToLower(alt)))
						{
							cand = alt;
							break;
						}
					}
				}
				out.skelModelPath = std::move(cand);
			}
			else if (k0 == "morphfile" && toks.size() >= 2)
				out.morphFilePath = JoinRelPath(setupPath, toks[1]);
			else if (k0 == "surface" && toks.size() >= 4 && ToLower(toks[2]) == "shader")
			{
				const std::string surfName = ToLower(toks[1]);
				const std::string rawSh = ToLower(toks[3]);
				const std::string& texDir = !curTexPath.empty() ? curTexPath : setupPath;
				out.surfaceShaders[surfName].push_back({ rawSh, texDir });
				for (size_t ti = 4; ti < toks.size(); ++ti)
				{
					if (ToLower(toks[ti]) == "flags")
					{
						for (size_t fi = ti + 1; fi < toks.size(); ++fi)
						{
							const std::string fl = ToLower(toks[fi]);
							out.surfaceFlags[surfName].push_back(fl);
							if (fl == "nodraw")
								out.nodrawSurfaces.insert(surfName);
						}
						break;
					}
				}
			}
			else if (k0 == "replacesurface" && toks.size() >= 4)
			{
				TikReplaceSurface rep;
				rep.targetSurf = ToLower(toks[1]);
				rep.sourceSurf = ToLower(toks[2]);
				rep.skbPath = JoinRelPath(setupPath, toks[3]);
				if (toks.size() >= 5)
					rep.skmPath = JoinRelPath(setupPath, toks[4]);
				out.replacements.push_back(std::move(rep));
			}
			else if (k0 == "bonemapping" && toks.size() >= 4)
			{
				TikBoneMap bm;
				bm.boneName = toks[1];
				bm.surfaceName = ToLower(toks[2]);
				bm.radius = std::strtof(toks[3].c_str(), nullptr);
				if (toks.size() >= 5)
					bm.extra = std::strtof(toks[4].c_str(), nullptr);
				out.boneMappings.push_back(std::move(bm));
			}
			continue;
		}

		if (sec == Section::Init)
		{
			if (k0 == "server")
			{
				pendingSection = true;
				nextSec = Section::InitServer;
			}
			else if (k0 == "client")
			{
				pendingSection = true;
				nextSec = Section::InitClient;
			}
			if (toks.back() == "{")
			{
				++braceDepth;
				sec = nextSec;
				pendingSection = false;
			}
			continue;
		}

		if (sec == Section::InitServer || sec == Section::InitClient)
		{
			auto& dst = (sec == Section::InitServer) ? out.initServerCmds : out.initClientCmds;
			if ((parenDepth > 0 || (toks.size() == 1 && toks[0] == "(")) && !dst.empty())
			{
				for (const auto& t : toks)
					dst.back().push_back(t);
				countParens(toks, parenDepth);
				continue;
			}
			if (sec == Section::InitServer && k0 == "surface" && toks.size() >= 3)
			{
				const std::string sname = ToLower(toks[1]);
				for (size_t ti = 2; ti < toks.size(); ++ti)
				{
					const std::string fl = ToLower(toks[ti]);
					if (fl == "+nodraw")
						out.nodrawSurfaces.insert(sname);
					else if (fl == "-nodraw")
						out.nodrawSurfaces.erase(sname);
				}
			}
			if ((k0 == "aliascache" || k0 == "alias") && toks.size() >= 3)
			{
				TikAlias al;
				al.alias = toks[1];
				al.realName = toks[2];
				al.isClient = (sec == Section::InitClient);
				for (size_t ti = 3; ti < toks.size(); ++ti)
				{
					if (!al.params.empty())
						al.params += ' ';
					al.params += toks[ti];
				}
				out.aliases.push_back(std::move(al));
			}
			dst.push_back(toks);
			countParens(toks, parenDepth);
			continue;
		}

		if (sec == Section::Animations)
		{
			if (k0 == "path" && toks.size() >= 2)
			{
				animPath = ToLower(toks[1]);
				continue;
			}
			if (toks.size() >= 2 &&
				(ToLower(toks[1]).find(".ska") != std::string::npos ||
				 ToLower(toks[1]).find(".tan") != std::string::npos))
			{
				flushAnim();
				hasCurAnim = true;
				curAnim.alias = toks[0];
				curAnim.skaPath = JoinRelPath(animPath, toks[1]);
				if (ToLower(toks[1]).find(".tan") != std::string::npos &&
					(out.primaryTanPath.empty() || ToLower(toks[0]) == "idle"))
				{
					out.primaryTanPath = curAnim.skaPath;
				}
				for (size_t ti = 2; ti < toks.size(); ++ti)
				{
					const std::string tk = ToLower(toks[ti]);
					if (tk == "{")
					{
						++braceDepth;
						sec = Section::AnimBlock;
						break;
					}
					if (tk == "weight" && ti + 1 < toks.size())
						curAnim.weight = std::strtof(toks[++ti].c_str(), nullptr);
					else if (tk == "blendtime" && ti + 1 < toks.size())
						curAnim.blendTime = std::strtof(toks[++ti].c_str(), nullptr);
					else
						curAnim.flags.push_back(tk);
				}
				if (sec == Section::Animations)
				{
					// Next line might open a '{' block for this anim
					pendingSection = true;
					nextSec = Section::AnimBlock;
				}
			}
			continue;
		}

		if (sec == Section::AnimBlock)
		{
			if (k0 == "server")
			{
				pendingSection = true;
				nextSec = Section::AnimServer;
			}
			else if (k0 == "client")
			{
				pendingSection = true;
				nextSec = Section::AnimClient;
			}
			if (toks.back() == "{")
			{
				++braceDepth;
				sec = nextSec;
				pendingSection = false;
			}
			continue;
		}

		if (sec == Section::Expressions)
		{
			curExprName = toks[0];
			pendingSection = true;
			nextSec = Section::ExprEntry;
			if (toks.back() == "{")
			{
				++braceDepth;
				sec = Section::ExprEntry;
				pendingSection = false;
			}
			continue;
		}

		if (sec == Section::ExprEntry)
		{
			if (toks.size() >= 2 && !curExprName.empty())
			{
				const float pct = std::strtof(toks[1].c_str(), nullptr);
				if (pct > 0.0f)
					out.expressions[curExprName].push_back({ toks[0], pct * 0.01f });
			}
			continue;
		}

		if (sec == Section::AnimServer || sec == Section::AnimClient)
		{
			if ((parenDepth > 0 || (toks.size() == 1 && toks[0] == "(")) && !curAnim.cmds.empty())
			{
				for (const auto& t : toks)
					curAnim.cmds.back().args.push_back(t);
				countParens(toks, parenDepth);
				continue;
			}
			if (toks.size() >= 2)
			{
				TikAnimCmd cmd;
				cmd.isClient = (sec == Section::AnimClient);
				cmd.frameTok = ToLower(toks[0]);
				cmd.args.assign(toks.begin() + 1, toks.end());
				curAnim.cmds.push_back(std::move(cmd));
				countParens(toks, parenDepth);
			}
			continue;
		}
	}
	flushAnim();
	out.setupPath = std::move(setupPath);
	out.seenTexPaths = std::move(seenTexPaths);
	if (out.skelModelPath.empty() && out.primaryTanPath.empty())
	{
		if (!out.hasTikiHeader || !out.hasSetupSection)
			err = "TIK include fragment (no mesh): " + tikPath;
		else
			err = "TIK null object (no mesh): " + tikPath;
		return false;
	}
	return true;
}

bool HasRetailImage(const Game& g, const std::string& noExt)
{
	if (noExt.empty())
		return false;
	static const char* const kExts[] = { ".dds", ".tga", ".jpg", ".jpeg", ".png" };
	for (const char* ext : kExts)
	{
		if (g.entries.count(noExt + ext))
			return true;
	}
	return false;
}

std::string ResolveEf2TextureStem(const Game& g,
								  const ParsedTik& tik,
								  const std::string& rawMat,
								  const std::string& texDir)
{
	const std::string rawNoExt = StripImageExt(rawMat);
	const bool isBare = (rawMat.find('/') == std::string::npos);
	const std::string joinedNoExt =
		(isBare && !texDir.empty()) ? StripImageExt(JoinRelPath(texDir, rawMat)) : rawNoExt;

	if (HasRetailImage(g, joinedNoExt))
		return SingularDataPath(joinedNoExt);

	if (isBare && !rawNoExt.empty())
	{
		auto tryDir = [&](const std::string& dir, std::string& hit) -> bool {
			if (dir.empty())
				return false;
			const std::string cand = StripImageExt(JoinRelPath(dir, rawNoExt));
			if (HasRetailImage(g, cand))
			{
				hit = cand;
				return true;
			}
			return false;
		};

		std::string hit;
		if (tryDir(tik.setupPath, hit))
			return SingularDataPath(hit);
		for (auto it = tik.seenTexPaths.rbegin(); it != tik.seenTexPaths.rend(); ++it)
		{
			if (tryDir(*it, hit))
				return SingularDataPath(hit);
		}
		const size_t sl = tik.skelModelPath.rfind('/');
		if (sl != std::string::npos && tryDir(tik.skelModelPath.substr(0, sl), hit))
			return SingularDataPath(hit);
		if (rawNoExt.find("face") != std::string::npos && tryDir("models/char/face", hit))
			return SingularDataPath(hit);
	}

	// Some EF2 static worldmodel .tik files reuse the viewmodel texture without duplicating it.
	const size_t wmPos = joinedNoExt.find("/worldmodel/");
	if (wmPos != std::string::npos)
	{
		std::string vmCand = joinedNoExt;
		vmCand.replace(wmPos, 12u, "/viewmodel/");
		if (HasRetailImage(g, vmCand))
			return SingularDataPath(vmCand);
	}

	// Retail EF2 bug-plant.tik references m5-drull/female/female-plant.tga which lives under solan3/.
	const size_t drullPos = joinedNoExt.find("/m5-drull/");
	if (drullPos != std::string::npos)
	{
		std::string solCand = joinedNoExt;
		solCand.replace(drullPos, 10u, "/solan3/");
		if (HasRetailImage(g, solCand))
			return SingularDataPath(solCand);
	}

	return SingularDataPath(joinedNoExt);
}

// Pick the latest surface shader assignment that actually resolves to a shader or retail image,
// so dead overrides in retail .tik files (e.g. teacher-male2/body.tga, engineer-tank.tga) fall
// back to the earlier valid assignment on the same surface.
const std::pair<std::string, std::string>& SelectSurfaceShaderSpec(
	const Game& g,
	const ParsedTik& tik,
	const std::map<std::string, ShaderDef>& shaderByName,
	const std::vector<std::pair<std::string, std::string>>& specs)
{
	for (auto it = specs.rbegin(); it != specs.rend(); ++it)
	{
		const std::string rawNoExt = StripImageExt(it->first);
		const std::string joinedNoExt =
			(it->first.find('/') == std::string::npos && !it->second.empty())
				? StripImageExt(JoinRelPath(it->second, it->first))
				: rawNoExt;
		if (shaderByName.count(rawNoExt) || shaderByName.count(SingularDataPath(rawNoExt)) ||
			shaderByName.count(joinedNoExt) || shaderByName.count(SingularDataPath(joinedNoExt)))
			return *it;
		const std::string resolved = ResolveEf2TextureStem(g, tik, it->first, it->second);
		if (HasRetailImage(g, resolved) || HasRetailImage(g, "models/" + resolved.substr(resolved.rfind("model/", 0) == 0 ? 6u : 0u)))
			return *it;
	}
	return specs.back();
}

// ---------------------------------------------------------------------------
// TAN v2 parser (vertex-animated / rigid models)

struct TanTag
{
	std::string name;
	float origin[3] = { 0, 0, 0 };
	float q[4] = { 0, 0, 0, 1 };
};

struct TanSurface
{
	std::string name;
	std::vector<uint32_t> indices;
	std::vector<float> uvs;
	// frames[f] has 3*nv positions and 3*nv normals
	std::vector<std::vector<float>> framePositions;
	std::vector<std::vector<float>> frameNormals;
};

struct ParsedTan
{
	std::string name;
	int32_t numFrames = 0;
	float totalTime = 0.0f;
	float frameTime = 0.05f;
	float boundsMin[3] = { 0.0f, 0.0f, 0.0f };
	float boundsMax[3] = { 0.0f, 0.0f, 0.0f };
	std::vector<TanTag> tags;
	std::vector<TanSurface> surfaces;
};

void Axis3x3ToQuat(const float ax[9], float outQ[4])
{
	// ax stores 3 basis vectors (rows or columns); convert orthonormal 3x3 to unit quat
	const float m00 = ax[0], m10 = ax[1], m20 = ax[2];
	const float m01 = ax[3], m11 = ax[4], m21 = ax[5];
	const float m02 = ax[6], m12 = ax[7], m22 = ax[8];
	const float tr = m00 + m11 + m22;
	if (tr > 0.0f)
	{
		const float s = std::sqrt(tr + 1.0f) * 2.0f;
		outQ[3] = 0.25f * s;
		outQ[0] = (m21 - m12) / s;
		outQ[1] = (m02 - m20) / s;
		outQ[2] = (m10 - m01) / s;
	}
	else if (m00 > m11 && m00 > m22)
	{
		const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
		outQ[3] = (m21 - m12) / s;
		outQ[0] = 0.25f * s;
		outQ[1] = (m01 + m10) / s;
		outQ[2] = (m02 + m20) / s;
	}
	else if (m11 > m22)
	{
		const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
		outQ[3] = (m02 - m20) / s;
		outQ[0] = (m01 + m10) / s;
		outQ[1] = 0.25f * s;
		outQ[2] = (m12 + m21) / s;
	}
	else
	{
		const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
		outQ[3] = (m10 - m01) / s;
		outQ[0] = (m02 + m20) / s;
		outQ[1] = (m12 + m21) / s;
		outQ[2] = 0.25f * s;
	}
	NormQuat(outQ);
}

bool ParseEf2Tan(const uint8_t* data, size_t size, ParsedTan& out, std::string& err)
{
	out = ParsedTan{};
	if (!data || size < 176)
	{
		err = "TAN too small";
		return false;
	}
	if (RdU32(data) != kTanIdent || RdU32(data + 4) != 2u)
	{
		err = "TAN header is not 'TAN ' v2";
		return false;
	}
	out.name = CleanCString(data + 8, 64);
	out.numFrames = RdI32(data + 0x48);
	const int32_t numTags = RdI32(data + 0x4C);
	const int32_t numSurfs = RdI32(data + 0x50);
	out.totalTime = RdF32(data + 0x54);
	const int32_t ofsFrames = RdI32(data + 0x64);
	const int32_t ofsSurfs = RdI32(data + 0x68);
	const int32_t ofsTags = RdI32(data + 0x6C);

	if (out.numFrames < 1 || numSurfs < 0 || ofsFrames < 0 || ofsSurfs < 0 ||
		(size_t)ofsFrames + (size_t)out.numFrames * 68u > size)
	{
		err = "TAN header offsets invalid";
		return false;
	}

	std::vector<std::array<float, 3>> scales((size_t)out.numFrames);
	std::vector<std::array<float, 3>> offsets((size_t)out.numFrames);
	for (int32_t fi = 0; fi < out.numFrames; ++fi)
	{
		const uint8_t* pf = data + ofsFrames + (size_t)fi * 68u;
		if (fi == 0)
		{
			for (int a = 0; a < 3; ++a)
			{
				out.boundsMin[a] = RdF32(pf + a * 4);
				out.boundsMax[a] = RdF32(pf + 12 + a * 4);
			}
			const float ft = RdF32(pf + 0x40);
			if (ft > 1e-6f && std::isfinite(ft))
				out.frameTime = ft;
		}
		for (int a = 0; a < 3; ++a)
		{
			scales[(size_t)fi][(size_t)a] = RdF32(pf + 0x18 + a * 4);
			offsets[(size_t)fi][(size_t)a] = RdF32(pf + 0x24 + a * 4);
		}
	}

	if (numTags > 0 && ofsTags >= 0)
	{
		const size_t tagStride = 64u + (size_t)out.numFrames * 48u;
		if ((size_t)ofsTags + (size_t)numTags * tagStride <= size)
		{
			out.tags.resize((size_t)numTags);
			for (int32_t ti = 0; ti < numTags; ++ti)
			{
				const uint8_t* tp = data + ofsTags + (size_t)ti * tagStride;
				out.tags[(size_t)ti].name = CleanCString(tp, 64);
				// Frame 0 tag pose: 12 floats (origin[3] + axis[9])
				const uint8_t* pp = tp + 64u;
				for (int a = 0; a < 3; ++a)
					out.tags[(size_t)ti].origin[a] = RdF32(pp + a * 4);
				float ax[9];
				for (int k = 0; k < 9; ++k)
					ax[k] = RdF32(pp + 12 + k * 4);
				Axis3x3ToQuat(ax, out.tags[(size_t)ti].q);
			}
		}
	}

	size_t spos = (size_t)ofsSurfs;
	out.surfaces.resize((size_t)numSurfs);
	for (int32_t si = 0; si < numSurfs; ++si)
	{
		if (spos + 104u > size)
		{
			err = "TAN surface header truncated";
			return false;
		}
		const uint8_t* sp = data + spos;
		auto& surf = out.surfaces[(size_t)si];
		surf.name = ToLower(CleanCString(sp + 4, 64));
		const int32_t nVerts = RdI32(sp + 0x48);
		const int32_t nTris = RdI32(sp + 0x50);
		const int32_t ofsTris = RdI32(sp + 0x54);
		const int32_t ofsSt = RdI32(sp + 0x5C);
		const int32_t ofsXyz = RdI32(sp + 0x60);
		const int32_t ofsEnd = RdI32(sp + 0x64);
		if (nVerts < 0 || nTris < 0 || ofsEnd <= 0 || spos + (size_t)ofsEnd > size ||
			(size_t)ofsTris + (size_t)nTris * 12u > (size_t)ofsEnd ||
			(size_t)ofsSt + (size_t)nVerts * 8u > (size_t)ofsEnd ||
			(size_t)ofsXyz + (size_t)nVerts * (size_t)out.numFrames * 8u > (size_t)ofsEnd)
		{
			err = "TAN surface data out of bounds";
			return false;
		}
		surf.indices.resize((size_t)nTris * 3u);
		for (int32_t t = 0; t < nTris * 3; ++t)
			surf.indices[(size_t)t] = RdU32(sp + ofsTris + (size_t)t * 4u);
		surf.uvs.resize((size_t)nVerts * 2u);
		for (int32_t vi = 0; vi < nVerts; ++vi)
		{
			surf.uvs[(size_t)vi * 2u + 0] = RdF32(sp + ofsSt + (size_t)vi * 8u + 0);
			surf.uvs[(size_t)vi * 2u + 1] = RdF32(sp + ofsSt + (size_t)vi * 8u + 4);
		}
		const int32_t maxStoredFrames = std::min<int32_t>(out.numFrames, 128);
		surf.framePositions.resize((size_t)maxStoredFrames);
		surf.frameNormals.resize((size_t)maxStoredFrames);
		for (int32_t fi = 0; fi < maxStoredFrames; ++fi)
		{
			auto& fp = surf.framePositions[(size_t)fi];
			auto& fn = surf.frameNormals[(size_t)fi];
			fp.resize((size_t)nVerts * 3u);
			fn.resize((size_t)nVerts * 3u);
			const uint8_t* pxyz = sp + ofsXyz + (size_t)fi * (size_t)nVerts * 8u;
			const auto& sc = scales[(size_t)fi];
			const auto& of = offsets[(size_t)fi];
			for (int32_t vi = 0; vi < nVerts; ++vi)
			{
				const uint8_t* vx = pxyz + (size_t)vi * 8u;
				const uint16_t rx = RdU16(vx + 0);
				const uint16_t ry = RdU16(vx + 2);
				const uint16_t rz = RdU16(vx + 4);
				const uint16_t nrm = RdU16(vx + 6);
				fp[(size_t)vi * 3u + 0] = (float)rx * sc[0] + of[0];
				fp[(size_t)vi * 3u + 1] = (float)ry * sc[1] + of[1];
				fp[(size_t)vi * 3u + 2] = (float)rz * sc[2] + of[2];
				const float flat = (float)((nrm >> 8) & 0xFFu) * (2.0f * kPi / 256.0f);
				const float flng = (float)(nrm & 0xFFu) * (2.0f * kPi / 256.0f);
				// EF2 TAN encodes azimuth (hi byte) shifted +90 deg relative to Q3 MD3 X/Y axes.
				fn[(size_t)vi * 3u + 0] = std::sin(flat) * std::sin(flng);
				fn[(size_t)vi * 3u + 1] = -std::cos(flat) * std::sin(flng);
				fn[(size_t)vi * 3u + 2] = std::cos(flng);
			}
		}
		spos += (size_t)ofsEnd;
	}
	return true;
}

// ---------------------------------------------------------------------------
// SKB v4, SKM v2, SKA v4 parsers

struct SkbBone
{
	int16_t parent = -1;
	int16_t boxIndex = -1;
	int32_t flags = 0;
	std::string name;
};

struct SkbWeight
{
	int32_t boneIndex = 0;
	float weight = 0.0f;
	float offset[3] = { 0, 0, 0 };
};

struct SkbVertex
{
	float normal[3] = { 0, 0, 1 };
	float uv[2] = { 0, 0 };
	std::vector<SkbWeight> weights;
};

struct SkbSurface
{
	std::string name;
	std::vector<uint32_t> indices; // 3 * numTriangles
	std::vector<SkbVertex> verts;
	// Attached morph targets (populated from SKM matching this surface's source SKB)
	struct LocalMorphTarget
	{
		std::string name;
		std::vector<std::pair<uint32_t, std::array<float, 3>>> deltas; // (localVertIdx, delta)
	};
	std::vector<LocalMorphTarget> morphTargets;
};

struct ParsedSkb
{
	std::string name;
	float scale = 1.0f;
	std::vector<SkbBone> bones;
	std::vector<SkbSurface> surfaces;
};

bool ParseEf2Skb(const uint8_t* data, size_t size, ParsedSkb& out, std::string& err)
{
	out = ParsedSkb{};
	if (!data || size < 152)
	{
		err = "SKB too small";
		return false;
	}
	if (RdU32(data) != kSkbIdent || RdU32(data + 4) != 4u)
	{
		err = "SKB header is not 'SKL ' v4";
		return false;
	}
	out.name = CleanCString(data + 8, 64);
	const int32_t numSurfs = RdI32(data + 72);
	const int32_t numBones = RdI32(data + 76);
	const int32_t ofsBones = RdI32(data + 80);
	const int32_t ofsSurfs = RdI32(data + 84);
	out.scale = RdF32(data + 148);
	if (out.scale <= 0.0f)
		out.scale = 1.0f;

	if (numBones < 0 || numSurfs < 0 || ofsBones < 0 || ofsSurfs < 0 ||
		(size_t)ofsBones + (size_t)numBones * 72u > size)
	{
		err = "SKB bone table out of bounds";
		return false;
	}

	out.bones.resize((size_t)numBones);
	for (int32_t i = 0; i < numBones; ++i)
	{
		const uint8_t* bp = data + ofsBones + (size_t)i * 72u;
		out.bones[(size_t)i].parent = RdI16(bp + 0);
		out.bones[(size_t)i].boxIndex = RdI16(bp + 2);
		out.bones[(size_t)i].flags = RdI32(bp + 4);
		out.bones[(size_t)i].name = CleanCString(bp + 8, 64);
	}

	size_t spos = (size_t)ofsSurfs;
	out.surfaces.resize((size_t)numSurfs);
	for (int32_t si = 0; si < numSurfs; ++si)
	{
		if (spos + 96u > size)
		{
			err = "SKB surface header truncated";
			return false;
		}
		const uint8_t* sp = data + spos;
		auto& surf = out.surfaces[(size_t)si];
		surf.name = ToLower(CleanCString(sp + 4, 64));
		const int32_t nTris = RdI32(sp + 68);
		const int32_t nVerts = RdI32(sp + 72);
		const int32_t ofsTris = RdI32(sp + 80);
		const int32_t ofsVerts = RdI32(sp + 84);
		const int32_t ofsEnd = RdI32(sp + 92);
		if (nTris < 0 || nVerts < 0 || ofsTris < 0 || ofsVerts < 0 || ofsEnd <= 0 || spos + (size_t)ofsEnd > size)
		{
			err = "SKB surface bounds invalid";
			return false;
		}
		if ((size_t)ofsTris + (size_t)nTris * 12u > (size_t)ofsEnd)
		{
			err = "SKB triangles out of bounds";
			return false;
		}
		surf.indices.resize((size_t)nTris * 3u);
		for (int32_t t = 0; t < nTris * 3; ++t)
			surf.indices[(size_t)t] = RdU32(sp + ofsTris + (size_t)t * 4u);

		surf.verts.resize((size_t)nVerts);
		size_t vp = (size_t)ofsVerts;
		for (int32_t vi = 0; vi < nVerts; ++vi)
		{
			if (vp + 24u > (size_t)ofsEnd)
			{
				err = "SKB vertex truncated";
				return false;
			}
			auto& v = surf.verts[(size_t)vi];
			v.normal[0] = RdF32(sp + vp + 0);
			v.normal[1] = RdF32(sp + vp + 4);
			v.normal[2] = RdF32(sp + vp + 8);
			v.uv[0] = RdF32(sp + vp + 12);
			v.uv[1] = RdF32(sp + vp + 16);
			const int32_t nw = RdI32(sp + vp + 20);
			vp += 24u;
			if (nw < 0 || nw > 32 || vp + (size_t)nw * 20u > (size_t)ofsEnd)
			{
				err = "SKB vertex weights invalid";
				return false;
			}
			v.weights.resize((size_t)nw);
			for (int32_t wi = 0; wi < nw; ++wi)
			{
				auto& w = v.weights[(size_t)wi];
				w.boneIndex = RdI32(sp + vp + 0);
				w.weight = RdF32(sp + vp + 4);
				w.offset[0] = RdF32(sp + vp + 8);
				w.offset[1] = RdF32(sp + vp + 12);
				w.offset[2] = RdF32(sp + vp + 16);
				vp += 20u;
			}
		}
		spos += (size_t)ofsEnd;
	}
	return true;
}

bool AttachSkmToSkb(const uint8_t* data, size_t size, ParsedSkb& skb, bool quiet, std::string& err)
{
	if (!data || size < 88)
	{
		err = "SKM too small";
		return false;
	}
	if (RdU32(data) != kSkmIdent || RdU32(data + 4) != 2u)
	{
		err = "SKM header is not 'MRPH' v2";
		return false;
	}
	const int32_t nVerts = RdI32(data + 72);
	const int32_t nTargets = RdI32(data + 76);
	const int32_t ofsVertMap = RdI32(data + 80);
	const int32_t ofsTargets = RdI32(data + 84);
	if (nVerts <= 0 || nTargets <= 0 || ofsVertMap < 0 || ofsTargets < 0 ||
		(size_t)ofsVertMap + (size_t)nVerts * 4u > size ||
		(size_t)ofsTargets + (size_t)nTargets * 72u > size)
	{
		err = "SKM tables out of bounds";
		return false;
	}

	// Build maxVertIdx -> list of (surfIdx, localVertIdx) across SKB surfaces.
	size_t totalSkbVerts = 0;
	for (const auto& s : skb.surfaces)
		totalSkbVerts += s.verts.size();
	if (totalSkbVerts != (size_t)nVerts && !quiet)
	{
		// Still map up to min count gracefully if SKB/SKM differ slightly.
		fprintf(stderr, "  warn: SKM nVerts=%d vs SKB totalVerts=%zu\n", nVerts, totalSkbVerts);
	}

	std::map<int32_t, std::vector<std::pair<size_t, uint32_t>>> maxToSurfVerts;
	size_t gIdx = 0;
	for (size_t si = 0; si < skb.surfaces.size(); ++si)
	{
		for (uint32_t vi = 0; vi < skb.surfaces[si].verts.size(); ++vi, ++gIdx)
		{
			if (gIdx >= (size_t)nVerts)
				break;
			const int32_t maxV = RdI32(data + ofsVertMap + gIdx * 4u);
			maxToSurfVerts[maxV].push_back({ si, vi });
		}
	}

	for (int32_t ti = 0; ti < nTargets; ++ti)
	{
		const uint8_t* tp = data + ofsTargets + (size_t)ti * 72u;
		const std::string tname = CleanCString(tp, 64);
		const int32_t nv = RdI32(tp + 64);
		const int32_t ofs = RdI32(tp + 68);
		if (nv <= 0 || ofs < 0 || (size_t)ofs + (size_t)nv * 16u > size)
			continue;

		std::map<size_t, std::map<uint32_t, std::array<float, 3>>> perSurf;
		for (int32_t k = 0; k < nv; ++k)
		{
			const uint8_t* dp = data + ofs + (size_t)k * 16u;
			const int32_t maxV = RdI32(dp + 0);
			const float dx = RdF32(dp + 4);
			const float dy = RdF32(dp + 8);
			const float dz = RdF32(dp + 12);
			if (std::fabs(dx) < 1e-6f && std::fabs(dy) < 1e-6f && std::fabs(dz) < 1e-6f)
				continue;
			auto it = maxToSurfVerts.find(maxV);
			if (it == maxToSurfVerts.end())
				continue;
			for (const auto& sv : it->second)
				perSurf[sv.first][sv.second] = { dx, dy, dz };
		}

		for (auto& kv : perSurf)
		{
			SkbSurface::LocalMorphTarget mt;
			mt.name = tname;
			mt.deltas.reserve(kv.second.size());
			for (const auto& dkv : kv.second)
				mt.deltas.push_back({ dkv.first, dkv.second });
			skb.surfaces[kv.first].morphTargets.push_back(std::move(mt));
		}
	}
	return true;
}

struct SkaBonePose
{
	float q[4] = { 0, 0, 0, 1 }; // ALREADY conjugated into DF3 column-vector convention!
	float t[3] = { 0, 0, 0 };
};

struct SkaFrame
{
	float boundsMin[3] = { 0, 0, 0 };
	float boundsMax[3] = { 0, 0, 0 };
	float radius = 0.0f;
	float delta[3] = { 0, 0, 0 };
	std::vector<SkaBonePose> bones;
};

struct ParsedSka
{
	std::string name;
	float frameTime = 0.05f;
	float totalDelta[3] = { 0, 0, 0 };
	std::vector<std::string> boneNames;
	std::vector<SkaFrame> frames;
};

bool ParseEf2Ska(const uint8_t* data, size_t size, ParsedSka& out, std::string& err)
{
	out = ParsedSka{};
	if (!data || size < 112)
	{
		err = "SKA too small";
		return false;
	}
	if (RdU32(data) != kSkanIdent || RdU32(data + 4) != 4u)
	{
		err = "SKA header is not 'SKAN' v4";
		return false;
	}
	out.name = CleanCString(data + 8, 64);
	const int32_t numFrames = RdI32(data + 76);
	const int32_t numBones = RdI32(data + 80);
	out.frameTime = RdF32(data + 88);
	if (out.frameTime <= 1e-6f)
		out.frameTime = 0.05f;
	out.totalDelta[0] = RdF32(data + 92);
	out.totalDelta[1] = RdF32(data + 96);
	out.totalDelta[2] = RdF32(data + 100);
	const int32_t ofsChan = RdI32(data + 104);
	const int32_t ofsFrames = RdI32(data + 108);

	if (numFrames <= 0 || numBones <= 0 || ofsChan < 0 || ofsFrames < ofsChan)
	{
		err = "SKA counts/offsets invalid";
		return false;
	}
	const size_t chanStride = (size_t)(ofsFrames - ofsChan) / (size_t)numBones;
	if (chanStride < 36u || (size_t)ofsChan + (size_t)numBones * chanStride > size)
	{
		err = "SKA channel table invalid";
		return false;
	}
	out.boneNames.resize((size_t)numBones);
	for (int32_t i = 0; i < numBones; ++i)
	{
		const uint8_t* cp = data + ofsChan + (size_t)i * chanStride;
		// First 4 bytes = float base bone length; bone name is char[32] at +4.
		out.boneNames[(size_t)i] = CleanCString(cp + 4, chanStride - 4);
	}

	const size_t frameStride = 40u + (size_t)numBones * 16u;
	if ((size_t)ofsFrames + (size_t)numFrames * frameStride > size)
	{
		err = "SKA frame table truncated";
		return false;
	}
	out.frames.resize((size_t)numFrames);
	for (int32_t fi = 0; fi < numFrames; ++fi)
	{
		const uint8_t* fp = data + ofsFrames + (size_t)fi * frameStride;
		auto& fr = out.frames[(size_t)fi];
		for (int a = 0; a < 3; ++a)
			fr.boundsMin[a] = RdF32(fp + a * 4);
		for (int a = 0; a < 3; ++a)
			fr.boundsMax[a] = RdF32(fp + 12 + a * 4);
		fr.radius = RdF32(fp + 24);
		for (int a = 0; a < 3; ++a)
			fr.delta[a] = RdF32(fp + 28 + a * 4);
		fr.bones.resize((size_t)numBones);
		for (int32_t bi = 0; bi < numBones; ++bi)
		{
			const uint8_t* bp = fp + 40u + (size_t)bi * 16u;
			auto& pose = fr.bones[(size_t)bi];
			// Conjugate EF2 row-vector quaternion (-x, -y, -z, +w) -> DF3 column-vector convention.
			pose.q[0] = -((float)RdI16(bp + 0) * kSkanQuatScale);
			pose.q[1] = -((float)RdI16(bp + 2) * kSkanQuatScale);
			pose.q[2] = -((float)RdI16(bp + 4) * kSkanQuatScale);
			pose.q[3] = ((float)RdI16(bp + 6) * kSkanQuatScale);
			NormQuat(pose.q);
			pose.t[0] = (float)RdI16(bp + 8) * kSkanOffsetScale;
			pose.t[1] = (float)RdI16(bp + 10) * kSkanOffsetScale;
			pose.t[2] = (float)RdI16(bp + 12) * kSkanOffsetScale;
		}
	}
	return true;
}

// Lossless dfscript item encoder: leaves ordinary text readable and %XX-escapes
// only dfscript delimiters/metachars (and empty args as %00).
std::string EscapeDfscriptArg(const std::string& s)
{
	if (s.empty())
		return "%00";
	static const char kHex[] = "0123456789ABCDEF";
	std::string out;
	out.reserve(s.size());
	for (size_t i = 0; i < s.size(); ++i)
	{
		const unsigned char c = (unsigned char)s[i];
		const bool edgeSpace = (i == 0 || i + 1 == s.size()) && (c == ' ' || c == '\t');
		const bool multiSpace = (c == ' ' && i > 0 && s[i - 1] == ' ');
		if (c == '%' || c == ',' || c == ';' || c == '{' || c == '}' || c == '(' || c == ')' || c == '#' ||
			c == '\r' || c == '\n' || c == '\t' || edgeSpace || multiSpace || c < 0x20 || c >= 0x7F)
		{
			out.push_back('%');
			out.push_back(kHex[(c >> 4) & 0xF]);
			out.push_back(kHex[c & 0xF]);
		}
		else
		{
			out.push_back((char)c);
		}
	}
	return out.empty() ? "%00" : out;
}

std::string SanitizeDfscriptKey(const std::string& s);

struct ExportedAnimRef
{
	const TikAnimEntry* entry = nullptr;
	std::string alias;
	std::string clipStem; // empty for TAN-backed anims
};

std::string BuildModelDfscript(const std::string& modelStem,
							   float scale,
							   const ParsedTik& tik,
							   const std::vector<ExportedAnimRef>& anims,
							   const ParsedTan* tanInfo,
							   Ef2ModelConvertStats& stats)
{
	std::ostringstream ds;
	ds << "@version 1\n@kind data\n\n";
	ds << "model {\n";
	ds << "\tmesh: " << modelStem << "\n";
	ds << "\tscale: " << scale << "\n";
	ds << "\tradius: " << tik.radius << "\n";
	if (tanInfo)
	{
		ds << "\tframes: " << tanInfo->numFrames << "\n";
		ds << "\tframe_time: " << tanInfo->frameTime << "\n";
		ds << "\tbounds_min: (" << tanInfo->boundsMin[0] << ", " << tanInfo->boundsMin[1] << ", "
		   << tanInfo->boundsMin[2] << ")\n";
		ds << "\tbounds_max: (" << tanInfo->boundsMax[0] << ", " << tanInfo->boundsMax[1] << ", "
		   << tanInfo->boundsMax[2] << ")\n";
	}
	if (!tik.nodrawSurfaces.empty())
	{
		ds << "\thidden_surfaces: ";
		bool first = true;
		for (const auto& hs : tik.nodrawSurfaces)
		{
			if (!first)
				ds << ", ";
			ds << EscapeDfscriptArg(hs);
			first = false;
		}
		ds << "\n";
	}
	if (!tik.surfaceFlags.empty())
	{
		ds << "\tsurface_flags {\n";
		std::set<std::string> seenSurf;
		for (const auto& sf : tik.surfaceFlags)
		{
			const std::string skey = SanitizeDfscriptKey(sf.first);
			if (sf.second.empty() || !seenSurf.insert(skey).second)
				continue;
			ds << "\t\t" << skey << ": ";
			for (size_t i = 0; i < sf.second.size(); ++i)
			{
				if (i > 0)
					ds << ", ";
				ds << EscapeDfscriptArg(sf.second[i]);
			}
			ds << "\n";
		}
		ds << "\t}\n";
	}
	if (!tik.boneMappings.empty())
	{
		ds << "\tbonemapping {\n";
		for (size_t i = 0; i < tik.boneMappings.size(); ++i)
		{
			const auto& bm = tik.boneMappings[i];
			ds << "\t\tentry" << i << ": " << EscapeDfscriptArg(bm.boneName) << ", "
			   << EscapeDfscriptArg(bm.surfaceName) << ", " << bm.radius << "\n";
		}
		ds << "\t}\n";
	}
	if (!tik.initServerCmds.empty())
	{
		ds << "\tinit_server {\n";
		for (size_t i = 0; i < tik.initServerCmds.size(); ++i)
		{
			const auto& args = tik.initServerCmds[i];
			if (args.empty())
				continue;
			ds << "\t\tc" << i << ": ";
			for (size_t a = 0; a < args.size(); ++a)
			{
				if (a > 0)
					ds << ", ";
				ds << EscapeDfscriptArg(args[a]);
			}
			ds << "\n";
		}
		ds << "\t}\n";
	}
	if (!tik.initClientCmds.empty())
	{
		ds << "\tinit_client {\n";
		for (size_t i = 0; i < tik.initClientCmds.size(); ++i)
		{
			const auto& args = tik.initClientCmds[i];
			if (args.empty())
				continue;
			ds << "\t\tc" << i << ": ";
			for (size_t a = 0; a < args.size(); ++a)
			{
				if (a > 0)
					ds << ", ";
				ds << EscapeDfscriptArg(args[a]);
			}
			ds << "\n";
		}
		ds << "\t}\n";
	}
	if (!tik.aliases.empty())
	{
		ds << "\taliases {\n";
		std::set<std::string> seenAlias;
		size_t ai = 0;
		for (const auto& al : tik.aliases)
		{
			const std::string dedup = ToLower(al.alias) + "|" + ToLower(al.realName);
			if (!seenAlias.insert(dedup).second)
				continue;
			ds << "\t\ta" << ai++ << " {\n";
			ds << "\t\t\talias: " << EscapeDfscriptArg(al.alias) << "\n";
			ds << "\t\t\treal: " << EscapeDfscriptArg(al.realName) << "\n";
			if (!al.params.empty())
				ds << "\t\t\tparams: " << EscapeDfscriptArg(al.params) << "\n";
			ds << "\t\t}\n";
		}
		ds << "\t}\n";
	}
	if (!anims.empty())
	{
		ds << "\tanimations {\n";
		for (size_t i = 0; i < anims.size(); ++i)
		{
			const auto& am = anims[i];
			ds << "\t\ta" << i << " {\n";
			ds << "\t\t\talias: " << EscapeDfscriptArg(am.alias) << "\n";
			if (!am.clipStem.empty())
				ds << "\t\t\tclip: " << EscapeDfscriptArg(am.clipStem) << "\n";
			if (am.entry)
			{
				if (am.entry->weight != 1.0f)
					ds << "\t\t\tweight: " << am.entry->weight << "\n";
				if (am.entry->blendTime != 0.2f)
					ds << "\t\t\tblendtime: " << am.entry->blendTime << "\n";
				if (!am.entry->flags.empty())
				{
					ds << "\t\t\tflags: ";
					for (size_t fi = 0; fi < am.entry->flags.size(); ++fi)
					{
						if (fi > 0)
							ds << ", ";
						ds << EscapeDfscriptArg(am.entry->flags[fi]);
					}
					ds << "\n";
				}
				std::vector<const TikAnimCmd*> svCmds, clCmds;
				for (const auto& c : am.entry->cmds)
				{
					if (c.args.empty())
						continue;
					if (c.isClient)
						clCmds.push_back(&c);
					else
						svCmds.push_back(&c);
				}
				if (!svCmds.empty())
				{
					ds << "\t\t\tserver {\n";
					for (size_t ci = 0; ci < svCmds.size(); ++ci)
					{
						ds << "\t\t\t\tc" << ci << ": " << EscapeDfscriptArg(svCmds[ci]->frameTok);
						for (const auto& a : svCmds[ci]->args)
							ds << ", " << EscapeDfscriptArg(a);
						ds << "\n";
					}
					ds << "\t\t\t}\n";
				}
				if (!clCmds.empty())
				{
					ds << "\t\t\tclient {\n";
					for (size_t ci = 0; ci < clCmds.size(); ++ci)
					{
						ds << "\t\t\t\tc" << ci << ": " << EscapeDfscriptArg(clCmds[ci]->frameTok);
						for (const auto& a : clCmds[ci]->args)
							ds << ", " << EscapeDfscriptArg(a);
						ds << "\n";
					}
					ds << "\t\t\t}\n";
				}
			}
			ds << "\t\t}\n";
		}
		ds << "\t}\n";
	}
	if (!tik.expressions.empty())
	{
		ds << "\texpressions {\n";
		std::set<std::string> seenExprs;
		for (const auto& ekv : tik.expressions)
		{
			const std::string ekey = SanitizeDfscriptKey(ekv.first);
			if (!seenExprs.insert(ekey).second)
				continue;
			ds << "\t\t" << ekey << " {\n";
			std::set<std::string> seenMorphs;
			for (const auto& mkv : ekv.second)
			{
				const std::string mkey = SanitizeDfscriptKey(mkv.first);
				if (!seenMorphs.insert(mkey).second)
					continue;
				ds << "\t\t\t" << mkey << ": " << mkv.second << "\n";
			}
			ds << "\t\t}\n";
			++stats.expressions;
		}
		ds << "\t}\n";
	}
	ds << "}\n";
	return ds.str();
}

std::string SanitizeDfscriptKey(const std::string& s)
{
	std::string out;
	out.reserve(s.size());
	for (char c : s)
	{
		const unsigned char uc = (unsigned char)c;
		if ((uc >= 'a' && uc <= 'z') || (uc >= 'A' && uc <= 'Z') || (uc >= '0' && uc <= '9') ||
			c == '_' || c == '.' || c == '-')
		{
			out.push_back((char)std::tolower(uc));
		}
		else
		{
			out.push_back('_');
		}
	}
	if (out.empty())
		out = "unnamed";
	return out;
}

bool ValidateDfoBytes(const std::vector<uint8_t>& bytes, std::string& err)
{
	Df2Dfo chkDfo;
	dfo_df3::Extension chkExt;
	std::vector<std::string> warnings;
	if (!dfo_df3::Read(bytes.data(), bytes.size(), chkDfo, chkExt, warnings, err, "DF3"))
		return false;
	if (!warnings.empty())
	{
		err = "DFO warning: " + warnings[0];
		return false;
	}
	return true;
}

bool ValidateDfscriptText(const std::string& text, const std::string& path, std::string& err)
{
	dfscript::File f;
	return dfscript::Parse(text.data(), text.size(), path, f, err);
}

struct Ef2SharedContext
{
	std::map<std::string, ShaderDef> shaderByName;
	std::set<std::string> writtenDfm;
	std::set<std::string> writtenTextures;
	std::set<std::string> missingTextures;
	std::set<std::string> exportedClips;
	std::set<std::string> failedClips;
	std::set<std::string> usedTanPaths;
	std::map<std::string, ParsedSkb> skbCache;
	DfmStats dfmStats;
	bool shadersLoaded = false;

	void EnsureShadersLoaded(const Game& g)
	{
		if (shadersLoaded)
			return;
		shadersLoaded = true;
		for (const auto& kv : g.entries)
		{
			if (kv.first.rfind("shaders/", 0) == 0 && kv.first.size() > 7 &&
				kv.first.compare(kv.first.size() - 7, 7, ".shader") == 0)
			{
				std::vector<uint8_t> sbytes;
				std::string serr;
				if (ReadEntry(g, kv.second, sbytes, serr) && !sbytes.empty())
				{
					std::string text(reinterpret_cast<const char*>(sbytes.data()), sbytes.size());
					std::vector<ShaderDef> defs;
					if (ParseShaderFile(text, defs, serr))
					{
						for (auto& d : defs)
						{
							shaderByName[d.name] = d;
							shaderByName[dfw::CanonicalizePath(d.name)] = std::move(d);
						}
					}
				}
			}
		}
	}

	const ParsedSkb* GetParsedSkb(const Game& g, const std::string& skbPath, const std::string& skmPath, bool quiet,
								  std::string& err)
	{
		const std::string key = ToLower(skbPath) + "|" + ToLower(skmPath);
		auto it = skbCache.find(key);
		if (it != skbCache.end())
			return &it->second;
		std::vector<uint8_t> skbBytes;
		if (!ReadVfsFile(g, skbPath, skbBytes, err))
			return nullptr;
		ParsedSkb parsed;
		if (!ParseEf2Skb(skbBytes.data(), skbBytes.size(), parsed, err))
			return nullptr;
		if (!skmPath.empty())
		{
			std::vector<uint8_t> skmBytes;
			std::string merr;
			if (ReadVfsFile(g, skmPath, skmBytes, merr))
				AttachSkmToSkb(skmBytes.data(), skmBytes.size(), parsed, quiet, merr);
		}
		return &skbCache.emplace(key, std::move(parsed)).first->second;
	}
};

void ExportWantedTextures(const Game& g,
						  const std::string& outDataDir,
						  const std::set<std::string>& wantedTextures,
						  Ef2SharedContext& ctx,
						  bool skipTextures,
						  Ef2ModelConvertStats& stats)
{
	if (skipTextures)
		return;
	const char* const kImgExts[] = { ".dds", ".tga", ".jpg", ".jpeg", ".png" };
	for (const auto& stem : wantedTextures)
	{
		if (stem.empty() || stem[0] == '$')
			continue;
		if (ctx.writtenTextures.count(stem))
			continue;
		if (ctx.missingTextures.count(stem))
			continue;
		std::vector<std::string> cands = { stem };
		if (stem.rfind("model/", 0) == 0)
			cands.push_back("models/" + stem.substr(6));
		else if (stem.rfind("texture/", 0) == 0)
			cands.push_back("textures/" + stem.substr(8));
		else if (stem.rfind("sprite/", 0) == 0)
			cands.push_back("sprites/" + stem.substr(7));

		const Entry* found = nullptr;
		std::string foundExt;
		for (const auto& c : cands)
		{
			for (const char* ex : kImgExts)
			{
				auto it = g.entries.find(c + ex);
				if (it != g.entries.end())
				{
					found = &it->second;
					foundExt = ex;
					break;
				}
			}
			if (found)
				break;
		}
		if (!found)
		{
			ctx.missingTextures.insert(stem);
			++stats.texturesMissing;
			continue;
		}
		std::vector<uint8_t> raw;
		std::string rerr;
		if (!ReadEntry(g, *found, raw, rerr))
			continue;
		std::vector<uint8_t> pngOut;
		if (foundExt == ".png")
		{
			pngOut = std::move(raw);
		}
		else
		{
			Image img;
			bool ok = (foundExt == ".dds") ? DecodeDds(raw.data(), raw.size(), img, rerr)
					: (foundExt == ".tga") ? DecodeTga(raw.data(), raw.size(), img, rerr)
										   : DecodeJpeg(raw.data(), raw.size(), img, rerr);
			if (!ok)
				continue;
			DropOpaqueAlpha(img);
			pngOut = EncodePng(img);
		}
		std::string werr;
		if (WriteBytesFile(fs::path(outDataDir) / (stem + ".png"), pngOut.data(), pngOut.size(), werr))
		{
			ctx.writtenTextures.insert(stem);
			++stats.texturesWritten;
		}
	}
}

bool ExportSkaClipStandalone(const Game& g,
							 const std::string& skaPath,
							 const std::string& outDataDir,
							 float skelScale,
							 bool validate,
							 Ef2SharedContext& ctx,
							 Ef2ModelConvertStats& stats,
							 std::string& outClipStem)
{
	const std::string clipStem = SingularDataPath(StripExt(skaPath));
	outClipStem = clipStem;
	if (ctx.exportedClips.count(clipStem))
		return true;
	if (ctx.failedClips.count(clipStem))
		return false;

	std::vector<uint8_t> skaBytes;
	std::string serr;
	if (!ReadVfsFile(g, skaPath, skaBytes, serr))
	{
		ctx.failedClips.insert(clipStem);
		++stats.clipsFailed;
		return false;
	}
	ParsedSka ska;
	if (!ParseEf2Ska(skaBytes.data(), skaBytes.size(), ska, serr))
	{
		ctx.failedClips.insert(clipStem);
		++stats.clipsFailed;
		return false;
	}

	Df2Dfo clipDfo;
	dfo_df3::InitClipDefaults(clipDfo);
	clipDfo.compilerVersion = 1;
	clipDfo.clip.name = clipStem;
	clipDfo.clip.fps = (ska.frameTime > 1e-6f) ? (1.0f / ska.frameTime) : 20.0f;
	clipDfo.clip.frames = (uint32_t)ska.frames.size();
	clipDfo.clip.joints = (uint32_t)ska.boneNames.size();

	// Build clip nodes directly from ALL channels in the SKA so every shared clip is
	// self-contained and binds strictly by bone name to any compatible character skeleton.
	clipDfo.nodes.resize(ska.boneNames.size());
	clipDfo.clip.tracks.reserve(ska.boneNames.size());
	for (size_t ci = 0; ci < ska.boneNames.size(); ++ci)
	{
		Df2DfoNode& cn = clipDfo.nodes[ci];
		cn.name = ska.boneNames[ci];
		cn.parent = -1;
		if (!ska.frames.empty() && ci < ska.frames[0].bones.size())
		{
			std::memcpy(cn.t, ska.frames[0].bones[ci].t, sizeof(cn.t));
			std::memcpy(cn.q, ska.frames[0].bones[ci].q, sizeof(cn.q));
		}

		Df2DfoTrack tr;
		tr.node = (int32_t)ci;
		tr.times.resize(ska.frames.size());
		tr.t.resize(ska.frames.size() * 3u);
		tr.q.resize(ska.frames.size() * 4u);
		for (size_t fi = 0; fi < ska.frames.size(); ++fi)
		{
			tr.times[fi] = (float)fi * ska.frameTime;
			const auto& bp = ska.frames[fi].bones[ci];
			tr.t[fi * 3u + 0] = bp.t[0];
			tr.t[fi * 3u + 1] = bp.t[1];
			tr.t[fi * 3u + 2] = bp.t[2];
			tr.q[fi * 4u + 0] = bp.q[0];
			tr.q[fi * 4u + 1] = bp.q[1];
			tr.q[fi * 4u + 2] = bp.q[2];
			tr.q[fi * 4u + 3] = bp.q[3];
		}
		clipDfo.clip.tracks.push_back(std::move(tr));
	}

	dfo_df3::Extension clipExt;
	clipExt.skeleton.scale = (skelScale > 0.0f) ? skelScale : 1.0f;
	clipExt.skeleton.flags = dfo_df3::kSkelCanonicalAxes;
	clipExt.clipMeta.hasTotalDelta = true;
	clipExt.clipMeta.totalDelta[0] = ska.totalDelta[0];
	clipExt.clipMeta.totalDelta[1] = ska.totalDelta[1];
	clipExt.clipMeta.totalDelta[2] = ska.totalDelta[2];
	clipExt.clipMeta.frameMeta.resize(ska.frames.size());
	for (size_t fi = 0; fi < ska.frames.size(); ++fi)
	{
		auto& dst = clipExt.clipMeta.frameMeta[fi];
		const auto& src = ska.frames[fi];
		for (int a = 0; a < 3; ++a)
		{
			dst.boundsMin[a] = src.boundsMin[a];
			dst.boundsMax[a] = src.boundsMax[a];
			dst.delta[a] = src.delta[a];
		}
		dst.radius = (src.radius >= 0.0f && std::isfinite(src.radius)) ? src.radius : 0.0f;
	}

	std::vector<uint8_t> cbytes;
	if (!dfo_df3::Write(clipDfo, clipExt, cbytes, serr))
	{
		ctx.failedClips.insert(clipStem);
		++stats.clipsFailed;
		return false;
	}
	if (validate)
	{
		std::string verr;
		if (!ValidateDfoBytes(cbytes, verr))
		{
			ctx.failedClips.insert(clipStem);
			++stats.clipsFailed;
			return false;
		}
		++stats.clipsValidated;
	}
	const fs::path dstClip = fs::path(outDataDir) / (clipStem + ".dfo");
	if (!WriteBytesFile(dstClip, cbytes.data(), cbytes.size(), serr))
	{
		ctx.failedClips.insert(clipStem);
		++stats.clipsFailed;
		return false;
	}
	ctx.exportedClips.insert(clipStem);
	++stats.clipsWritten;
	return true;
}

bool ConvertEf2TikModelWithCtx(const Game& g,
							   const std::string& tikPath,
							   const std::string& outDataDir,
							   const Ef2ModelConvertOptions& opt,
							   Ef2SharedContext& ctx,
							   Ef2ModelConvertStats& stats,
							   std::string& err)
{
	stats = Ef2ModelConvertStats{};

	ParsedTik tik;
	if (!ParseEf2Tik(g, tikPath, opt.quiet, tik, err))
		return false;

	ctx.EnsureShadersLoaded(g);

	// Fast path for TAN v2 vertex-animated / rigid models (props, panels, weapons)
	if (tik.skelModelPath.empty() && !tik.primaryTanPath.empty())
	{
		stats.isTan = true;
		ctx.usedTanPaths.insert(ToLower(tik.primaryTanPath));
		for (const auto& a : tik.anims)
		{
			if (ToLower(a.skaPath).find(".tan") != std::string::npos)
				ctx.usedTanPaths.insert(ToLower(a.skaPath));
		}

		std::vector<uint8_t> tanBytes;
		if (!ReadVfsFile(g, tik.primaryTanPath, tanBytes, err))
			return false;
		ParsedTan tan;
		if (!ParseEf2Tan(tanBytes.data(), tanBytes.size(), tan, err))
			return false;

		Df2Dfo dfo;
		dfo_df3::InitModelDefaults(dfo);
		dfo.compilerVersion = 1;
		dfo.radius = tik.radius;

		dfo_df3::Extension ext;
		ext.skeleton.scale = (tik.scale > 0.0f) ? tik.scale : 1.0f;
		ext.skeleton.flags = dfo_df3::kSkelCanonicalAxes;

		Df2DfoNode root;
		root.name = "origin";
		root.parent = -1;
		dfo.nodes.push_back(root);
		for (const auto& tg : tan.tags)
		{
			Df2DfoNode tn;
			tn.name = tg.name;
			tn.parent = 0;
			std::memcpy(tn.t, tg.origin, sizeof(tn.t));
			std::memcpy(tn.q, tg.q, sizeof(tn.q));
			const int32_t ni = (int32_t)dfo.nodes.size();
			dfo.nodes.push_back(tn);
			Df2DfoPoint pt;
			pt.name = tg.name;
			pt.node = ni;
			dfo.points.push_back(std::move(pt));
			++stats.tags;
		}

		std::map<std::string, int32_t> matIdxByName;
		std::set<std::string> wantedTextures;
		auto registerMaterial = [&](const std::pair<std::string, std::string>& shSpec) -> int32_t {
			const std::string& rawMat = shSpec.first;
			const std::string& texDir = shSpec.second;
			const std::string rawNoExt = StripImageExt(rawMat);
			const std::string joinedNoExt =
				(rawMat.find('/') == std::string::npos && !texDir.empty())
					? StripImageExt(JoinRelPath(texDir, rawMat))
					: rawNoExt;

			// Prefer exact global shader name (e.g. `lev-head`, `stx-fem-cloth`), then path-qualified shader.
			const ShaderDef* foundShader = nullptr;
			std::string stem;
			auto sit = ctx.shaderByName.find(rawNoExt);
			if (sit == ctx.shaderByName.end())
				sit = ctx.shaderByName.find(SingularDataPath(rawNoExt));
			if (sit != ctx.shaderByName.end())
			{
				foundShader = &sit->second;
				stem = SingularDataPath(StripImageExt(foundShader->name));
			}
			else
			{
				sit = ctx.shaderByName.find(joinedNoExt);
				if (sit == ctx.shaderByName.end())
					sit = ctx.shaderByName.find(SingularDataPath(joinedNoExt));
				if (sit != ctx.shaderByName.end())
				{
					foundShader = &sit->second;
					stem = SingularDataPath(StripImageExt(foundShader->name));
				}
				else
				{
					stem = ResolveEf2TextureStem(g, tik, rawMat, texDir);
				}
			}

			if (stem.empty())
				return -1;
			auto it = matIdxByName.find(stem);
			if (it != matIdxByName.end())
				return it->second;
			const int32_t idx = (int32_t)dfo.materials.size();
			dfo.materials.push_back(stem);
			matIdxByName[stem] = idx;

			if (foundShader)
			{
				const ShaderDef& def = *foundShader;
				const std::string dfmRel = SingularDataPath(DfmPath(def.name));
				if (!dfmRel.empty() && ctx.writtenDfm.insert(dfmRel).second)
				{
					const std::string dfmText = ToDfm(def, ctx.dfmStats);
					std::string werr;
					if (WriteBytesFile(fs::path(outDataDir) / dfmRel, dfmText.data(), dfmText.size(), werr))
						++stats.dfmWritten;
				}
				for (const auto& line : def.lines)
				{
					if (line.depth != 2 || line.tokens.size() < 2)
						continue;
					const std::string kw = ToLower(line.tokens[0]);
					if ((kw == "map" || kw == "clampmap") && !line.tokens[1].empty() && line.tokens[1][0] != '$')
						wantedTextures.insert(SingularDataPath(StripImageExt(line.tokens[1])));
					else if (kw == "animmap" || kw == "oneshotanimmap" || kw == "clampanimmap")
					{
						for (size_t k = 2; k < line.tokens.size(); ++k)
							if (!line.tokens[k].empty() && line.tokens[k][0] != '$')
								wantedTextures.insert(SingularDataPath(StripImageExt(line.tokens[k])));
					}
				}
			}
			else
			{
				wantedTextures.insert(stem);
			}
			return idx;
		};

		dfo.geosets.resize(1);
		ext.morphs.geosets.resize(1);
		for (const auto& surf : tan.surfaces)
		{
			if (surf.framePositions.empty() || surf.indices.empty())
				continue;
			Df2DfoMesh m;
			m.name = surf.name;
			m.node = 0;
			m.positions = surf.framePositions[0];
			m.normals = surf.frameNormals[0];
			m.uvs = surf.uvs;
			Df2DfoSurface dsurf;
			auto shIt = tik.surfaceShaders.find(surf.name);
			if (shIt != tik.surfaceShaders.end() && !shIt->second.empty())
				dsurf.material = registerMaterial(SelectSurfaceShaderSpec(g, tik, ctx.shaderByName, shIt->second));
			dsurf.indices = surf.indices;
			m.surfaces.push_back(std::move(dsurf));

			dfo_df3::MeshMorphs mm;
			const size_t nv = m.VertexCount();
			for (size_t fi = 1; fi < surf.framePositions.size(); ++fi)
			{
				dfo_df3::MorphTarget mt;
				mt.name = "frame_" + std::to_string(fi);
				for (size_t vi = 0; vi < nv; ++vi)
				{
					const float dx = surf.framePositions[fi][vi * 3 + 0] - m.positions[vi * 3 + 0];
					const float dy = surf.framePositions[fi][vi * 3 + 1] - m.positions[vi * 3 + 1];
					const float dz = surf.framePositions[fi][vi * 3 + 2] - m.positions[vi * 3 + 2];
					if (std::fabs(dx) > 1e-4f || std::fabs(dy) > 1e-4f || std::fabs(dz) > 1e-4f)
					{
						dfo_df3::MorphDelta md;
						md.vertex = (uint32_t)vi;
						md.dp[0] = dx;
						md.dp[1] = dy;
						md.dp[2] = dz;
						md.dn[0] = surf.frameNormals[fi][vi * 3 + 0] - m.normals[vi * 3 + 0];
						md.dn[1] = surf.frameNormals[fi][vi * 3 + 1] - m.normals[vi * 3 + 1];
						md.dn[2] = surf.frameNormals[fi][vi * 3 + 2] - m.normals[vi * 3 + 2];
						mt.deltas.push_back(md);
					}
				}
				if (!mt.deltas.empty())
				{
					mm.targets.push_back(std::move(mt));
					++stats.morphTargets;
				}
			}

			dfo_df3::SubtreeNode st;
			st.name = surf.name;
			st.parent = -1;
			st.dominantNode = 0;
			if (tik.nodrawSurfaces.count(surf.name))
			{
				st.flags |= dfo_df3::kSubtDefaultOff;
				++stats.hiddenSurfaces;
			}
			ext.subtree.nodes.push_back(std::move(st));

			stats.vertices += (uint32_t)nv;
			stats.triangles += (uint32_t)(surf.indices.size() / 3u);
			dfo.geosets[0].push_back(std::move(m));
			ext.morphs.geosets[0].push_back(std::move(mm));
		}
		if (stats.morphTargets == 0)
			ext.morphs.geosets.clear();
		stats.bones = (uint32_t)dfo.nodes.size();
		stats.surfaces = (uint32_t)dfo.geosets[0].size();

		const std::string modelStem = SingularDataPath(StripExt(tikPath));
		const fs::path outDfoPath = fs::path(outDataDir) / (modelStem + ".dfo");
		std::vector<uint8_t> dfoBytes;
		if (!dfo_df3::Write(dfo, ext, dfoBytes, err))
			return false;
		if (opt.validate)
		{
			if (!ValidateDfoBytes(dfoBytes, err))
				return false;
			stats.dfoValidated = true;
		}
		if (!WriteBytesFile(outDfoPath, dfoBytes.data(), dfoBytes.size(), err))
			return false;
		stats.outModelPath = outDfoPath.string();

		ExportWantedTextures(g, outDataDir, wantedTextures, ctx, opt.skipTextures, stats);

		std::vector<ExportedAnimRef> tanAnims;
		for (const auto& a : tik.anims)
		{
			ExportedAnimRef ref;
			ref.entry = &a;
			ref.alias = a.alias;
			tanAnims.push_back(std::move(ref));
		}
		const std::string dsText = BuildModelDfscript(modelStem, ext.skeleton.scale, tik, tanAnims, &tan, stats);
		if (opt.validate)
		{
			if (!ValidateDfscriptText(dsText, modelStem + ".dfscript", err))
				return false;
			stats.dfscriptValidated = true;
		}
		const fs::path outScriptPath = fs::path(outDataDir) / (modelStem + ".dfscript");
		if (!WriteBytesFile(outScriptPath, dsText.data(), dsText.size(), err))
			return false;
		stats.outScriptPath = outScriptPath.string();
		return true;
	}

	// 1. Parse base SKB + optional base SKM (cached across batch)
	const ParsedSkb* cachedBase = ctx.GetParsedSkb(g, tik.skelModelPath, tik.morphFilePath, opt.quiet, err);
	if (!cachedBase)
		return false;
	ParsedSkb baseSkb = *cachedBase;

	// Build bone name lookup for baseSkb
	std::map<std::string, int32_t> boneIndexByName;
	for (size_t bi = 0; bi < baseSkb.bones.size(); ++bi)
		boneIndexByName[ToLower(baseSkb.bones[bi].name)] = (int32_t)bi;

	// 2. Apply replacesurface directives (head, Borg arm, etc. + their SKM morphs)
	for (const auto& rep : tik.replacements)
	{
		std::string rerr;
		const ParsedSkb* rSkbPtr = ctx.GetParsedSkb(g, rep.skbPath, rep.skmPath, opt.quiet, rerr);
		if (!rSkbPtr)
		{
			if (!opt.quiet)
				fprintf(stderr, "  warn: replacesurface SKB failed %s: %s\n", rep.skbPath.c_str(), rerr.c_str());
			continue;
		}
		const ParsedSkb& rSkb = *rSkbPtr;

		// Find source surface in replacement SKB
		const SkbSurface* srcSurf = nullptr;
		for (const auto& s : rSkb.surfaces)
		{
			if (s.name == rep.sourceSurf)
			{
				srcSurf = &s;
				break;
			}
		}
		if (!srcSurf)
			continue;

		// Remap replacement bone indices -> baseSkb bone indices (appending any new bones)
		std::vector<int32_t> boneRemap(rSkb.bones.size(), 0);
		for (size_t rbi = 0; rbi < rSkb.bones.size(); ++rbi)
		{
			const std::string bkey = ToLower(rSkb.bones[rbi].name);
			auto bit = boneIndexByName.find(bkey);
			if (bit != boneIndexByName.end())
			{
				boneRemap[rbi] = bit->second;
			}
			else
			{
				SkbBone nb = rSkb.bones[rbi];
				if (nb.parent >= 0 && (size_t)nb.parent < rbi)
					nb.parent = (int16_t)boneRemap[(size_t)nb.parent];
				else
					nb.parent = 0;
				const int32_t newIdx = (int32_t)baseSkb.bones.size();
				baseSkb.bones.push_back(nb);
				boneIndexByName[bkey] = newIdx;
				boneRemap[rbi] = newIdx;
			}
		}

		// Copy surface and remap its weights
		SkbSurface merged = *srcSurf;
		merged.name = rep.targetSurf;
		for (auto& v : merged.verts)
		{
			for (auto& w : v.weights)
			{
				if (w.boneIndex >= 0 && (size_t)w.boneIndex < boneRemap.size())
					w.boneIndex = boneRemap[(size_t)w.boneIndex];
				else
					w.boneIndex = 0;
			}
		}

		bool replaced = false;
		for (auto& bs : baseSkb.surfaces)
		{
			if (bs.name == rep.targetSurf)
			{
				bs = std::move(merged);
				replaced = true;
				break;
			}
		}
		if (!replaced)
			baseSkb.surfaces.push_back(std::move(merged));
		++stats.replacedSurfaces;
	}

	// 3. Pick reference SKA (prefer idle.ska) to reconstruct bind pose!
	std::string refSkaPath;
	for (const auto& a : tik.anims)
	{
		if (ToLower(a.alias) == "idle" || a.skaPath.find("/idle.ska") != std::string::npos)
		{
			if (g.entries.count(ToLower(a.skaPath)))
			{
				refSkaPath = a.skaPath;
				break;
			}
		}
	}
	if (refSkaPath.empty())
	{
		for (const auto& a : tik.anims)
		{
			if (g.entries.count(ToLower(a.skaPath)))
			{
				refSkaPath = a.skaPath;
				break;
			}
		}
	}
	if (refSkaPath.empty())
	{
		const size_t sl = tik.skelModelPath.rfind('/');
		if (sl != std::string::npos)
		{
			const std::string cand = tik.skelModelPath.substr(0, sl + 1) + "idle.ska";
			if (g.entries.count(cand))
				refSkaPath = cand;
		}
	}

	ParsedSka refSka;
	bool hasRefSka = false;
	if (!refSkaPath.empty())
	{
		std::vector<uint8_t> skaBytes;
		std::string serr;
		if (ReadVfsFile(g, refSkaPath, skaBytes, serr) && ParseEf2Ska(skaBytes.data(), skaBytes.size(), refSka, serr))
			hasRefSka = true;
	}

	// 4. Build rest-pose local transforms, world matrices, and column-major 4x4 IBMs
	const size_t numBones = baseSkb.bones.size();
	std::vector<SkaBonePose> restLocal(numBones);
	if (hasRefSka && !refSka.frames.empty())
	{
		std::map<std::string, size_t> chanByName;
		for (size_t ci = 0; ci < refSka.boneNames.size(); ++ci)
			chanByName[ToLower(refSka.boneNames[ci])] = ci;
		const auto& f0 = refSka.frames[0];
		for (size_t bi = 0; bi < numBones; ++bi)
		{
			auto it = chanByName.find(ToLower(baseSkb.bones[bi].name));
			if (it != chanByName.end() && it->second < f0.bones.size())
				restLocal[bi] = f0.bones[it->second];
		}
	}

	std::vector<Mat3x4> restWorld(numBones);
	std::vector<float> ibms(numBones * 16u, 0.0f);
	for (size_t bi = 0; bi < numBones; ++bi)
	{
		const Mat3x4 loc = MatFromTR(restLocal[bi].t, restLocal[bi].q);
		const int16_t par = baseSkb.bones[bi].parent;
		if (par >= 0 && (size_t)par < bi)
			restWorld[bi] = Mul3x4(restWorld[(size_t)par], loc);
		else
			restWorld[bi] = loc;
		RigidInverseColMajor4x4(restWorld[bi], &ibms[bi * 16u]);
	}

	// 5. Assemble Df2Dfo + dfo_df3::Extension
	Df2Dfo dfo;
	dfo_df3::InitModelDefaults(dfo);
	dfo.compilerVersion = 1;
	dfo.radius = tik.radius;

	dfo_df3::Extension ext;
	ext.skeleton.scale = (tik.scale > 0.0f) ? tik.scale : baseSkb.scale;
	ext.skeleton.flags = dfo_df3::kSkelCanonicalAxes;
	ext.skin.inverseBindMatrices = ibms;

	dfo.nodes.resize(numBones);
	for (size_t bi = 0; bi < numBones; ++bi)
	{
		auto& n = dfo.nodes[bi];
		n.name = baseSkb.bones[bi].name;
		n.parent = (baseSkb.bones[bi].parent >= 0 && (size_t)baseSkb.bones[bi].parent < numBones)
					   ? (int32_t)baseSkb.bones[bi].parent
					   : -1;
		std::memcpy(n.t, restLocal[bi].t, sizeof(n.t));
		std::memcpy(n.q, restLocal[bi].q, sizeof(n.q));
		if (ToLower(n.name).rfind("tag_", 0) == 0)
		{
			Df2DfoPoint pt;
			pt.name = n.name;
			pt.node = (int32_t)bi;
			dfo.points.push_back(std::move(pt));
			++stats.tags;
		}
	}

	std::map<std::string, int32_t> matIdxByName;
	std::set<std::string> wantedTextures;

	auto registerMaterial = [&](const std::pair<std::string, std::string>& shSpec) -> int32_t {
		const std::string& rawMat = shSpec.first;
		const std::string& texDir = shSpec.second;
		const std::string rawNoExt = StripImageExt(rawMat);
		const std::string joinedNoExt =
			(rawMat.find('/') == std::string::npos && !texDir.empty())
				? StripImageExt(JoinRelPath(texDir, rawMat))
				: rawNoExt;

		const ShaderDef* foundShader = nullptr;
		std::string stem;
		auto sit = ctx.shaderByName.find(rawNoExt);
		if (sit == ctx.shaderByName.end())
			sit = ctx.shaderByName.find(SingularDataPath(rawNoExt));
		if (sit != ctx.shaderByName.end())
		{
			foundShader = &sit->second;
			stem = SingularDataPath(StripImageExt(foundShader->name));
		}
		else
		{
			sit = ctx.shaderByName.find(joinedNoExt);
			if (sit == ctx.shaderByName.end())
				sit = ctx.shaderByName.find(SingularDataPath(joinedNoExt));
			if (sit != ctx.shaderByName.end())
			{
				foundShader = &sit->second;
				stem = SingularDataPath(StripImageExt(foundShader->name));
			}
			else
			{
				stem = ResolveEf2TextureStem(g, tik, rawMat, texDir);
			}
		}

		if (stem.empty())
			return -1;
		auto it = matIdxByName.find(stem);
		if (it != matIdxByName.end())
			return it->second;
		const int32_t idx = (int32_t)dfo.materials.size();
		dfo.materials.push_back(stem);
		matIdxByName[stem] = idx;

		if (foundShader)
		{
			const ShaderDef& def = *foundShader;
			const std::string dfmRel = SingularDataPath(DfmPath(def.name));
			if (!dfmRel.empty() && ctx.writtenDfm.insert(dfmRel).second)
			{
				const std::string dfmText = ToDfm(def, ctx.dfmStats);
				std::string werr;
				if (WriteBytesFile(fs::path(outDataDir) / dfmRel, dfmText.data(), dfmText.size(), werr))
					++stats.dfmWritten;
			}
			for (const auto& line : def.lines)
			{
				if (line.depth != 2 || line.tokens.size() < 2)
					continue;
				const std::string kw = ToLower(line.tokens[0]);
				if ((kw == "map" || kw == "clampmap") && !line.tokens[1].empty() && line.tokens[1][0] != '$')
					wantedTextures.insert(SingularDataPath(StripImageExt(line.tokens[1])));
				else if (kw == "animmap" || kw == "oneshotanimmap" || kw == "clampanimmap")
				{
					for (size_t k = 2; k < line.tokens.size(); ++k)
						if (!line.tokens[k].empty() && line.tokens[k][0] != '$')
							wantedTextures.insert(SingularDataPath(StripImageExt(line.tokens[k])));
				}
			}
		}
		else
		{
			wantedTextures.insert(stem);
		}
		return idx;
	};

	dfo.geosets.resize(1);
	ext.skin.geosets.resize(1);
	ext.morphs.geosets.resize(1);
	auto& meshes = dfo.geosets[0];
	auto& meshSkins = ext.skin.geosets[0];
	auto& meshMorphs = ext.morphs.geosets[0];

	for (const auto& surf : baseSkb.surfaces)
	{
		if (surf.verts.empty() || surf.indices.empty())
			continue;

		Df2DfoMesh m;
		m.name = surf.name;
		m.node = 0;

		dfo_df3::MeshSkin skin;
		uint8_t maxW = 1;
		for (const auto& v : surf.verts)
		{
			if (v.weights.size() > 2)
				maxW = 4;
			else if (v.weights.size() == 2 && maxW < 2)
				maxW = 2;
		}
		skin.weightCount = maxW;
		const size_t nv = surf.verts.size();
		m.positions.resize(nv * 3u);
		m.normals.resize(nv * 3u);
		m.uvs.resize(nv * 2u);
		skin.joints.assign(nv * (size_t)maxW, 0u);
		skin.weights.assign(nv * (size_t)maxW, 0.0f);

		std::map<uint16_t, uint32_t> boneVote;
		for (size_t vi = 0; vi < nv; ++vi)
		{
			const auto& sv = surf.verts[vi];
			std::vector<SkbWeight> ws = sv.weights;
			std::sort(ws.begin(), ws.end(),
					  [](const SkbWeight& a, const SkbWeight& b) { return a.weight > b.weight; });
			if (ws.size() > maxW)
				ws.resize(maxW);
			float wSum = 0.0f;
			for (const auto& w : ws)
				wSum += w.weight;
			if (wSum <= 1e-6f)
			{
				ws.clear();
				SkbWeight fallback;
				fallback.boneIndex = 0;
				fallback.weight = 1.0f;
				ws.push_back(fallback);
				wSum = 1.0f;
			}

			float px = 0.0f, py = 0.0f, pz = 0.0f;
			float nx = 0.0f, ny = 0.0f, nz = 0.0f;
			float firstPt[3] = { 0, 0, 0 };
			for (size_t wi = 0; wi < ws.size(); ++wi)
			{
				const float wn = ws[wi].weight / wSum;
				const size_t bi = (ws[wi].boneIndex >= 0 && (size_t)ws[wi].boneIndex < numBones)
									  ? (size_t)ws[wi].boneIndex
									  : 0u;
				skin.joints[vi * (size_t)maxW + wi] = (uint16_t)bi;
				skin.weights[vi * (size_t)maxW + wi] = wn;
				if (wi == 0)
					boneVote[(uint16_t)bi]++;

				float pt[3];
				TransformPt(restWorld[bi], ws[wi].offset, pt);
				if (wi == 0)
					std::memcpy(firstPt, pt, sizeof(firstPt));
				else
				{
					const float dx = pt[0] - firstPt[0], dy = pt[1] - firstPt[1], dz = pt[2] - firstPt[2];
					const float d = std::sqrt(dx * dx + dy * dy + dz * dz);
					if (d > stats.maxBindDiscrepancy)
						stats.maxBindDiscrepancy = d;
				}
				px += wn * pt[0];
				py += wn * pt[1];
				pz += wn * pt[2];

				float rn[3];
				TransformDir(restWorld[bi], sv.normal, rn);
				nx += wn * rn[0];
				ny += wn * rn[1];
				nz += wn * rn[2];
			}

			const float nlen = std::sqrt(nx * nx + ny * ny + nz * nz);
			if (nlen > 1e-6f)
			{
				nx /= nlen;
				ny /= nlen;
				nz /= nlen;
			}
			else
			{
				nx = 0.0f;
				ny = 0.0f;
				nz = 1.0f;
			}

			m.positions[vi * 3u + 0] = px;
			m.positions[vi * 3u + 1] = py;
			m.positions[vi * 3u + 2] = pz;
			m.normals[vi * 3u + 0] = nx;
			m.normals[vi * 3u + 1] = ny;
			m.normals[vi * 3u + 2] = nz;
			m.uvs[vi * 2u + 0] = sv.uv[0];
			m.uvs[vi * 2u + 1] = sv.uv[1];
		}

		Df2DfoSurface dsurf;
		auto shIt = tik.surfaceShaders.find(surf.name);
		if (shIt != tik.surfaceShaders.end() && !shIt->second.empty())
			dsurf.material = registerMaterial(SelectSurfaceShaderSpec(g, tik, ctx.shaderByName, shIt->second));
		dsurf.indices = surf.indices;
		m.surfaces.push_back(std::move(dsurf));

		dfo_df3::MeshMorphs mm;
		std::map<std::string, size_t> morphIdxByName;
		for (const auto& mt : surf.morphTargets)
		{
			dfo_df3::MorphTarget outMt;
			outMt.name = mt.name;
			outMt.defaultWeight = 0.0f;
			outMt.deltas.reserve(mt.deltas.size());
			for (const auto& dv : mt.deltas)
			{
				const uint32_t vi = dv.first;
				if (vi >= nv)
					continue;
				const size_t domBone = skin.joints[vi * (size_t)maxW];
				float worldDelta[3];
				const float localDelta[3] = { dv.second[0], dv.second[1], dv.second[2] };
				TransformDir(restWorld[domBone], localDelta, worldDelta);
				dfo_df3::MorphDelta md;
				md.vertex = vi;
				md.dp[0] = worldDelta[0];
				md.dp[1] = worldDelta[1];
				md.dp[2] = worldDelta[2];
				outMt.deltas.push_back(md);
			}
			std::sort(outMt.deltas.begin(), outMt.deltas.end(),
					  [](const dfo_df3::MorphDelta& a, const dfo_df3::MorphDelta& b) { return a.vertex < b.vertex; });
			if (!outMt.deltas.empty())
			{
				const std::string mkey = ToLower(outMt.name);
				auto mit = morphIdxByName.find(mkey);
				if (mit == morphIdxByName.end())
				{
					morphIdxByName[mkey] = mm.targets.size();
					mm.targets.push_back(std::move(outMt));
					++stats.morphTargets;
				}
				else
				{
					// Duplicate target name in the same SKM/mesh: replace with later definition cleanly.
					mm.targets[mit->second] = std::move(outMt);
				}
			}
		}

		dfo_df3::SubtreeNode st;
		st.name = surf.name;
		st.parent = -1;
		if (tik.nodrawSurfaces.count(surf.name))
		{
			st.flags |= dfo_df3::kSubtDefaultOff;
			++stats.hiddenSurfaces;
		}
		int32_t dom = 0;
		uint32_t bestVote = 0;
		for (const auto& bv : boneVote)
		{
			if (bv.second > bestVote)
			{
				bestVote = bv.second;
				dom = (int32_t)bv.first;
			}
		}
		st.dominantNode = dom;
		ext.subtree.nodes.push_back(std::move(st));

		stats.vertices += (uint32_t)nv;
		stats.triangles += (uint32_t)(surf.indices.size() / 3u);
		meshes.push_back(std::move(m));
		meshSkins.push_back(std::move(skin));
		meshMorphs.push_back(std::move(mm));
	}
	if (stats.morphTargets == 0)
		ext.morphs.geosets.clear();

	stats.bones = (uint32_t)dfo.nodes.size();
	stats.surfaces = (uint32_t)meshes.size();

	const std::string modelStem = SingularDataPath(StripExt(tikPath));
	const fs::path outDfoPath = fs::path(outDataDir) / (modelStem + ".dfo");
	std::vector<uint8_t> dfoBytes;
	if (!dfo_df3::Write(dfo, ext, dfoBytes, err))
		return false;
	if (opt.validate)
	{
		if (!ValidateDfoBytes(dfoBytes, err))
			return false;
		stats.dfoValidated = true;
	}
	if (!WriteBytesFile(outDfoPath, dfoBytes.data(), dfoBytes.size(), err))
		return false;
	stats.outModelPath = outDfoPath.string();

	ExportWantedTextures(g, outDataDir, wantedTextures, ctx, opt.skipTextures, stats);

	// 8. Export animation clips (.ska -> clean <stem>.dfo with bClip=true + DF3C v2 frameMeta)
	std::vector<ExportedAnimRef> manifestAnims;
	uint32_t clipsForThisModel = 0;
	bool hasTikAnims = false;
	for (const auto& a : tik.anims)
	{
		if (ToLower(a.skaPath).find(".ska") == std::string::npos)
			continue;
		if (opt.maxClips > 0 && (int)clipsForThisModel >= opt.maxClips)
			break;
		std::string cstem;
		if (ExportSkaClipStandalone(g, a.skaPath, outDataDir, ext.skeleton.scale, opt.validate, ctx, stats, cstem))
		{
			ExportedAnimRef ref;
			ref.entry = &a;
			ref.alias = a.alias;
			ref.clipStem = std::move(cstem);
			manifestAnims.push_back(std::move(ref));
			++clipsForThisModel;
			hasTikAnims = true;
		}
	}
	if (!hasTikAnims && hasRefSka)
	{
		std::string cstem;
		if (ExportSkaClipStandalone(g, refSkaPath, outDataDir, ext.skeleton.scale, opt.validate, ctx, stats, cstem))
		{
			ExportedAnimRef ref;
			ref.alias = "idle";
			ref.clipStem = std::move(cstem);
			manifestAnims.push_back(std::move(ref));
			++clipsForThisModel;
		}
	}

	// 9. Write clean sidecar <modelStem>.dfscript (NO legacy .tik extension!)
	const std::string dsText = BuildModelDfscript(modelStem, ext.skeleton.scale, tik, manifestAnims, nullptr, stats);
	if (opt.validate)
	{
		if (!ValidateDfscriptText(dsText, modelStem + ".dfscript", err))
			return false;
		stats.dfscriptValidated = true;
	}
	const fs::path outScriptPath = fs::path(outDataDir) / (modelStem + ".dfscript");
	if (!WriteBytesFile(outScriptPath, dsText.data(), dsText.size(), err))
		return false;
	stats.outScriptPath = outScriptPath.string();
	return true;
}

bool ConvertStandaloneTan(const Game& g,
						  const std::string& tanPath,
						  const std::string& outDataDir,
						  bool validate,
						  Ef2ModelConvertStats& stats,
						  std::string& err)
{
	stats = Ef2ModelConvertStats{};
	stats.isTan = true;
	std::vector<uint8_t> tanBytes;
	if (!ReadVfsFile(g, tanPath, tanBytes, err))
		return false;
	ParsedTan tan;
	if (!ParseEf2Tan(tanBytes.data(), tanBytes.size(), tan, err))
		return false;

	Df2Dfo dfo;
	dfo_df3::InitModelDefaults(dfo);
	dfo.compilerVersion = 1;
	dfo_df3::Extension ext;
	ext.skeleton.scale = 1.0f;
	ext.skeleton.flags = dfo_df3::kSkelCanonicalAxes;

	Df2DfoNode root;
	root.name = "origin";
	root.parent = -1;
	dfo.nodes.push_back(root);
	for (const auto& tg : tan.tags)
	{
		Df2DfoNode tn;
		tn.name = tg.name;
		tn.parent = 0;
		std::memcpy(tn.t, tg.origin, sizeof(tn.t));
		std::memcpy(tn.q, tg.q, sizeof(tn.q));
		const int32_t ni = (int32_t)dfo.nodes.size();
		dfo.nodes.push_back(tn);
		Df2DfoPoint pt;
		pt.name = tg.name;
		pt.node = ni;
		dfo.points.push_back(std::move(pt));
		++stats.tags;
	}

	dfo.geosets.resize(1);
	ext.morphs.geosets.resize(1);
	for (const auto& surf : tan.surfaces)
	{
		if (surf.framePositions.empty() || surf.indices.empty())
			continue;
		Df2DfoMesh m;
		m.name = surf.name;
		m.node = 0;
		m.positions = surf.framePositions[0];
		m.normals = surf.frameNormals[0];
		m.uvs = surf.uvs;
		Df2DfoSurface dsurf;
		dsurf.indices = surf.indices;
		m.surfaces.push_back(std::move(dsurf));

		dfo_df3::MeshMorphs mm;
		const size_t nv = m.VertexCount();
		for (size_t fi = 1; fi < surf.framePositions.size(); ++fi)
		{
			dfo_df3::MorphTarget mt;
			mt.name = "frame_" + std::to_string(fi);
			for (size_t vi = 0; vi < nv; ++vi)
			{
				const float dx = surf.framePositions[fi][vi * 3 + 0] - m.positions[vi * 3 + 0];
				const float dy = surf.framePositions[fi][vi * 3 + 1] - m.positions[vi * 3 + 1];
				const float dz = surf.framePositions[fi][vi * 3 + 2] - m.positions[vi * 3 + 2];
				if (std::fabs(dx) > 1e-4f || std::fabs(dy) > 1e-4f || std::fabs(dz) > 1e-4f)
				{
					dfo_df3::MorphDelta md;
					md.vertex = (uint32_t)vi;
					md.dp[0] = dx;
					md.dp[1] = dy;
					md.dp[2] = dz;
					md.dn[0] = surf.frameNormals[fi][vi * 3 + 0] - m.normals[vi * 3 + 0];
					md.dn[1] = surf.frameNormals[fi][vi * 3 + 1] - m.normals[vi * 3 + 1];
					md.dn[2] = surf.frameNormals[fi][vi * 3 + 2] - m.normals[vi * 3 + 2];
					mt.deltas.push_back(md);
				}
			}
			if (!mt.deltas.empty())
			{
				mm.targets.push_back(std::move(mt));
				++stats.morphTargets;
			}
		}

		dfo_df3::SubtreeNode st;
		st.name = surf.name;
		st.parent = -1;
		st.dominantNode = 0;
		ext.subtree.nodes.push_back(std::move(st));
		stats.vertices += (uint32_t)nv;
		stats.triangles += (uint32_t)(surf.indices.size() / 3u);
		dfo.geosets[0].push_back(std::move(m));
		ext.morphs.geosets[0].push_back(std::move(mm));
	}
	if (stats.morphTargets == 0)
		ext.morphs.geosets.clear();

	const std::string modelStem = SingularDataPath(StripExt(tanPath));
	const fs::path outDfoPath = fs::path(outDataDir) / (modelStem + ".dfo");
	std::vector<uint8_t> dfoBytes;
	if (!dfo_df3::Write(dfo, ext, dfoBytes, err))
		return false;
	if (validate)
	{
		if (!ValidateDfoBytes(dfoBytes, err))
			return false;
		stats.dfoValidated = true;
	}
	if (!WriteBytesFile(outDfoPath, dfoBytes.data(), dfoBytes.size(), err))
		return false;
	stats.outModelPath = outDfoPath.string();
	return true;
}

std::string NormalizeReason(const std::string& err)
{
	const size_t colon = err.find(':');
	if (colon != std::string::npos && colon < 48)
		return err.substr(0, colon);
	return err.size() > 48 ? err.substr(0, 48) : err;
}

} // namespace

bool ConvertEf2TikModel(const Game& g,
						const std::string& tikPath,
						const std::string& outDataDir,
						const Ef2ModelConvertOptions& opt,
						Ef2ModelConvertStats& stats,
						std::string& err)
{
	Ef2SharedContext ctx;
	return ConvertEf2TikModelWithCtx(g, tikPath, outDataDir, opt, ctx, stats, err);
}

bool ConvertEf2AllModels(const Game& g,
						 const std::string& outDataDir,
						 const Ef2BatchModelsOptions& opt,
						 Ef2BatchModelsStats& stats,
						 std::string& err)
{
	stats = Ef2BatchModelsStats{};
	Ef2SharedContext ctx;
	ctx.EnsureShadersLoaded(g);

	const std::string pref = ToLower(opt.prefix);
	Ef2ModelConvertOptions mopt;
	mopt.maxClips = opt.maxClips;
	mopt.validate = opt.validate;
	mopt.skipTextures = opt.skipTextures;
	mopt.quiet = true;

	for (const auto& kv : g.entries)
	{
		const std::string& p = kv.first;
		if (p.size() <= 4 || p.compare(p.size() - 4, 4, ".tik") != 0)
			continue;
		if (!pref.empty() && p.rfind(pref, 0) != 0)
			continue;
		if (opt.maxModels > 0 && (int)stats.tikTotal >= opt.maxModels)
			break;
		++stats.tikTotal;

		Ef2ModelConvertStats ms;
		std::string merr;
		if (!ConvertEf2TikModelWithCtx(g, p, outDataDir, mopt, ctx, ms, merr))
		{
			if (merr.rfind("TIK include fragment", 0) == 0)
			{
				++stats.tikSkippedInclude;
				continue;
			}
			if (merr.rfind("TIK null object", 0) == 0)
			{
				++stats.tikSkippedNull;
				continue;
			}
			if (merr.rfind("missing VFS file:", 0) == 0)
			{
				++stats.tikMissingSource;
				if (stats.sampleFailures.size() < 40)
					stats.sampleFailures.push_back(p + " -> " + merr);
				continue;
			}
			++stats.tikFailed;
			stats.failureReasons[NormalizeReason(merr)]++;
			if (stats.sampleFailures.size() < 40)
				stats.sampleFailures.push_back(p + " -> " + merr);
			if (merr.find(".dfscript:") != std::string::npos)
				++stats.dfscriptValidateFailed;
			else if (merr.find("DFO") != std::string::npos)
				++stats.dfoValidateFailed;
			continue;
		}
		if (ms.isTan)
			++stats.tikTanOk;
		else
			++stats.tikSkbOk;
		if (ms.dfoValidated)
			++stats.dfoValidated;
		stats.clipsWritten += ms.clipsWritten;
		stats.clipsValidated += ms.clipsValidated;
		stats.clipsFailed += ms.clipsFailed;
		stats.texturesWritten += ms.texturesWritten;
		stats.texturesMissing += ms.texturesMissing;
		stats.dfmWritten += ms.dfmWritten;
		stats.totalMorphTargets += ms.morphTargets;
		stats.totalExpressions += ms.expressions;
		if (ms.maxBindDiscrepancy > stats.maxBindDiscrepancy)
		{
			stats.maxBindDiscrepancy = ms.maxBindDiscrepancy;
			stats.worstBindModel = p;
		}
	}

	if (opt.convertStandaloneTan)
	{
		for (const auto& kv : g.entries)
		{
			const std::string& p = kv.first;
			if (p.size() <= 4 || p.compare(p.size() - 4, 4, ".tan") != 0)
				continue;
			if (!pref.empty() && p.rfind(pref, 0) != 0)
				continue;
			if (ctx.usedTanPaths.count(p))
				continue;
			// Skip if a .tik with the exact same stem already generated that .dfo
			const std::string tikTwin = p.substr(0, p.size() - 4) + ".tik";
			if (g.entries.count(tikTwin))
				continue;
			++stats.standaloneTanTotal;
			Ef2ModelConvertStats ms;
			std::string merr;
			if (!ConvertStandaloneTan(g, p, outDataDir, opt.validate, ms, merr))
			{
				++stats.standaloneTanFailed;
				stats.failureReasons["standalone_tan: " + NormalizeReason(merr)]++;
				if (stats.sampleFailures.size() < 40)
					stats.sampleFailures.push_back(p + " -> " + merr);
				continue;
			}
			++stats.standaloneTanOk;
			if (ms.dfoValidated)
				++stats.dfoValidated;
			stats.totalMorphTargets += ms.morphTargets;
		}
	}

	for (const auto& fc : ctx.failedClips)
	{
		if (stats.sampleMissingClips.size() < 30)
			stats.sampleMissingClips.push_back(fc);
	}

	(void)err;
	return true;
}

namespace
{

bool MapEf2MorphToViseme(const std::string& rawTok, df3::dfls::Viseme& out)
{
	const std::string t = ToLower(rawTok);
	if (t == "morph_mouth_base" || t == "morph_base" || t == "exp_morph_base")
	{
		out = df3::dfls::Viseme::X;
		return true;
	}
	if (t == "morph_m-b-p")
	{
		out = df3::dfls::Viseme::A;
		return true;
	}
	if (t == "morph_c-t" || t == "morph_e")
	{
		out = df3::dfls::Viseme::B;
		return true;
	}
	if (t == "morph_a-i")
	{
		out = df3::dfls::Viseme::D;
		return true;
	}
	if (t == "morph_o")
	{
		out = df3::dfls::Viseme::E;
		return true;
	}
	if (t == "morph_f-v")
	{
		out = df3::dfls::Viseme::F;
		return true;
	}
	if (t == "morph_l-th")
	{
		out = df3::dfls::Viseme::G;
		return true;
	}
	if (t == "morph_u" || t == "morph_q-w")
	{
		out = df3::dfls::Viseme::H;
		return true;
	}
	return false;
}

std::string Ef2DialogLipsyncRelPath(const std::string& retailPath)
{
	std::string s = StripExt(retailPath);
	// Strip leading loc/<lang>/ prefix (e.g. loc/eng/sound/dialog/...)
	if (s.rfind("loc/", 0) == 0)
	{
		const size_t sl = s.find('/', 4);
		if (sl != std::string::npos)
			s = s.substr(sl + 1);
	}
	if (s.rfind("sound/", 0) == 0)
		s = s.substr(6);
	return "lipsync/" + s + ".dfls";
}

bool ParseEf2LipToDfls(const std::string& text, df3::dfls::Track& out)
{
	out = df3::dfls::Track{};
	std::istringstream iss(text);
	std::string line;
	bool firstLine = true;
	uint32_t maxTimeMs = 0;
	df3::dfls::Viseme lastVis = df3::dfls::Viseme::X;
	bool haveCue = false;

	while (std::getline(iss, line))
	{
		if (firstLine)
		{
			firstLine = false;
			if (line.rfind("Frame#", 0) == 0)
				continue;
		}
		auto toks = TokenizeLine(line);
		if (toks.empty())
			continue;
		char* endp = nullptr;
		const long frame = std::strtol(toks[0].c_str(), &endp, 10);
		if (endp == toks[0].c_str() || frame < 0)
			continue;
		// EF2 .lip runs at 30 fps (33.333ms per frame).
		const uint32_t tMs = (uint32_t)std::lround((double)frame * (1000.0 / 30.0));
		if (tMs > maxTimeMs)
			maxTimeMs = tMs;

		for (size_t i = 1; i < toks.size(); ++i)
		{
			df3::dfls::Viseme v = df3::dfls::Viseme::X;
			if (MapEf2MorphToViseme(toks[i], v))
			{
				if (!haveCue || v != lastVis)
				{
					out.cues.push_back({ tMs, v });
					lastVis = v;
					haveCue = true;
				}
				break;
			}
		}
	}
	out.durationMs = maxTimeMs + 34u;
	return !out.cues.empty() || maxTimeMs > 0;
}

bool ParseEf2VlpToDfls(const std::string& text, df3::dfls::Track& out)
{
	out = df3::dfls::Track{};
	std::istringstream iss(text);
	std::string line;
	if (!std::getline(iss, line))
		return false;
	const float durSec = std::strtof(Trim(line).c_str(), nullptr);
	if (durSec <= 0.0f)
		return false;
	std::vector<int> samples;
	while (std::getline(iss, line))
	{
		const std::string t = Trim(line);
		if (t.empty())
			continue;
		samples.push_back((int)std::strtol(t.c_str(), nullptr, 10));
	}
	if (samples.empty())
		return false;

	out.durationMs = (uint32_t)std::lround((double)durSec * 1000.0);
	const double stepMs = (double)out.durationMs / (double)samples.size();
	df3::dfls::Viseme lastVis = df3::dfls::Viseme::X;
	bool haveCue = false;
	for (size_t i = 0; i < samples.size(); ++i)
	{
		const int amp = samples[i];
		df3::dfls::Viseme v = df3::dfls::Viseme::X;
		if (amp >= 200)
			v = df3::dfls::Viseme::D;
		else if (amp >= 120)
			v = df3::dfls::Viseme::C;
		else if (amp >= 45)
			v = df3::dfls::Viseme::B;
		const uint32_t tMs = (uint32_t)std::lround((double)i * stepMs);
		if (!haveCue || v != lastVis)
		{
			out.cues.push_back({ tMs, v });
			lastVis = v;
			haveCue = true;
		}
	}
	return true;
}

} // namespace

bool ConvertEf2Lipsync(const Game& g,
					   const std::string& outDataDir,
					   int maxFiles,
					   Ef2LipsyncConvertStats& stats,
					   std::string& err)
{
	stats = Ef2LipsyncConvertStats{};
	std::set<std::string> convertedRel;

	// Pass 1: high-detail phoneme .lip files win over amplitude-only .vlp
	for (const auto& kv : g.entries)
	{
		if (maxFiles > 0 && (int)(stats.lipConverted + stats.vlpConverted) >= maxFiles)
			break;
		if (kv.first.size() <= 4 || kv.first.compare(kv.first.size() - 4, 4, ".lip") != 0)
			continue;
		const std::string relOut = Ef2DialogLipsyncRelPath(kv.first);
		std::vector<uint8_t> raw;
		std::string rerr;
		if (!ReadEntry(g, kv.second, raw, rerr))
		{
			++stats.failed;
			continue;
		}
		df3::dfls::Track tr;
		if (!ParseEf2LipToDfls(std::string(reinterpret_cast<const char*>(raw.data()), raw.size()), tr))
		{
			++stats.failed;
			continue;
		}
		std::vector<uint8_t> bin;
		if (!df3::dfls::Encode(tr, bin, rerr) ||
			!WriteBytesFile(fs::path(outDataDir) / relOut, bin.data(), bin.size(), rerr))
		{
			++stats.failed;
			continue;
		}
		convertedRel.insert(relOut);
		++stats.lipConverted;
	}

	// Pass 2: .vlp amplitude envelopes for lines without a .lip file
	for (const auto& kv : g.entries)
	{
		if (maxFiles > 0 && (int)(stats.lipConverted + stats.vlpConverted) >= maxFiles)
			break;
		if (kv.first.size() <= 4 || kv.first.compare(kv.first.size() - 4, 4, ".vlp") != 0)
			continue;
		const std::string relOut = Ef2DialogLipsyncRelPath(kv.first);
		if (convertedRel.count(relOut))
			continue;
		std::vector<uint8_t> raw;
		std::string rerr;
		if (!ReadEntry(g, kv.second, raw, rerr))
		{
			++stats.failed;
			continue;
		}
		df3::dfls::Track tr;
		if (!ParseEf2VlpToDfls(std::string(reinterpret_cast<const char*>(raw.data()), raw.size()), tr))
		{
			++stats.failed;
			continue;
		}
		std::vector<uint8_t> bin;
		if (!df3::dfls::Encode(tr, bin, rerr) ||
			!WriteBytesFile(fs::path(outDataDir) / relOut, bin.data(), bin.size(), rerr))
		{
			++stats.failed;
			continue;
		}
		convertedRel.insert(relOut);
		++stats.vlpConverted;
	}
	(void)err;
	return true;
}

} // namespace df3migrate
