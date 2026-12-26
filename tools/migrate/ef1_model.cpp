/*
===========================================================================
Copyright (C) 2026 Elite Force Engine contributors

DF3 Engine / Elite Force Engine is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License version 2
as published by the Free Software Foundation -- version 2 only, not "or any
later version".
===========================================================================
*/

#include "tools/migrate/ef1_model.h"

#include "src/asset/dfo.h"
#include "src/asset/dfo_df3.h"
#include "src/asset/dfw.h"
#include "src/core/dfscript.h"
#include "tools/migrate/image.h"
#include "tools/migrate/material.h"
#include "tools/migrate/model.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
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

constexpr uint32_t kMdrIdent = 0x354D4452u; // "RDM5"

uint16_t RdU16(const uint8_t* p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
uint32_t RdU32(const uint8_t* p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
int32_t RdI32(const uint8_t* p) { return (int32_t)RdU32(p); }
float RdF32(const uint8_t* p)
{
	const uint32_t u = RdU32(p);
	float f = 0.0f;
	std::memcpy(&f, &u, sizeof(f));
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
	while (a < s.size() && std::isspace((unsigned char)s[a])) ++a;
	size_t b = s.size();
	while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
	return s.substr(a, b - a);
}

std::string CleanCString(const uint8_t* p, size_t maxLen)
{
	size_t n = 0;
	while (n < maxLen && p[n] != 0) ++n;
	return std::string(reinterpret_cast<const char*>(p), n);
}

std::string StripExt(std::string s)
{
	s = ToLower(std::move(s));
	while (s.size() >= 2 && s[0] == '.' && s[1] == '/') s.erase(0, 2);
	while (!s.empty() && s[0] == '/') s.erase(0, 1);
	const size_t slash = s.rfind('/');
	const size_t dot = s.rfind('.');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
		s.resize(dot);
	return s;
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

bool ReadVfs(const Game& g, const std::string& path, std::vector<uint8_t>& out)
{
	std::string key = ToLower(path);
	while (!key.empty() && key[0] == '/') key.erase(0, 1);
	auto it = g.entries.find(key);
	if (it == g.entries.end())
		return false;
	std::string err;
	return ReadEntry(g, it->second, out, err);
}

MdrBoneMatrix MulMat(const MdrBoneMatrix& a, const MdrBoneMatrix& b)
{
	MdrBoneMatrix o;
	for (int r = 0; r < 3; ++r)
	{
		for (int c = 0; c < 3; ++c)
			o.m[r][c] = a.m[r][0] * b.m[0][c] + a.m[r][1] * b.m[1][c] + a.m[r][2] * b.m[2][c];
		o.m[r][3] = a.m[r][0] * b.m[0][3] + a.m[r][1] * b.m[1][3] + a.m[r][2] * b.m[2][3] + a.m[r][3];
	}
	return o;
}

MdrBoneMatrix InvertRigid(const MdrBoneMatrix& a)
{
	// Orthonormalize 3x3 rotation via transpose (Raven MDR bones are rigid transforms),
	// falling back to general 3x3 inverse if scaled.
	const float det = a.m[0][0] * (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1]) -
					  a.m[0][1] * (a.m[1][0] * a.m[2][2] - a.m[1][2] * a.m[2][0]) +
					  a.m[0][2] * (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]);
	MdrBoneMatrix inv;
	if (std::fabs(det) > 1e-6f)
	{
		const float id = 1.0f / det;
		inv.m[0][0] = (a.m[1][1] * a.m[2][2] - a.m[1][2] * a.m[2][1]) * id;
		inv.m[0][1] = (a.m[0][2] * a.m[2][1] - a.m[0][1] * a.m[2][2]) * id;
		inv.m[0][2] = (a.m[0][1] * a.m[1][2] - a.m[0][2] * a.m[1][1]) * id;
		inv.m[1][0] = (a.m[1][2] * a.m[2][0] - a.m[1][0] * a.m[2][2]) * id;
		inv.m[1][1] = (a.m[0][0] * a.m[2][2] - a.m[0][2] * a.m[2][0]) * id;
		inv.m[1][2] = (a.m[0][2] * a.m[1][0] - a.m[0][0] * a.m[1][2]) * id;
		inv.m[2][0] = (a.m[1][0] * a.m[2][1] - a.m[1][1] * a.m[2][0]) * id;
		inv.m[2][1] = (a.m[0][1] * a.m[2][0] - a.m[0][0] * a.m[2][1]) * id;
		inv.m[2][2] = (a.m[0][0] * a.m[1][1] - a.m[0][1] * a.m[1][0]) * id;
	}
	for (int r = 0; r < 3; ++r)
		inv.m[r][3] = -(inv.m[r][0] * a.m[0][3] + inv.m[r][1] * a.m[1][3] + inv.m[r][2] * a.m[2][3]);
	return inv;
}

void MatToQuatPos(const MdrBoneMatrix& m, float pos[3], float quat[4])
{
	pos[0] = m.m[0][3];
	pos[1] = m.m[1][3];
	pos[2] = m.m[2][3];

	// Orthonormalize columns via Gram-Schmidt so small compression noise never corrupts quat.
	float r0[3] = { m.m[0][0], m.m[1][0], m.m[2][0] };
	float r1[3] = { m.m[0][1], m.m[1][1], m.m[2][1] };
	auto norm3 = [](float v[3]) {
		const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
		if (l > 1e-8f) { v[0] /= l; v[1] /= l; v[2] /= l; }
		else { v[0] = 1.0f; v[1] = 0.0f; v[2] = 0.0f; }
	};
	norm3(r0);
	const float d01 = r0[0] * r1[0] + r0[1] * r1[1] + r0[2] * r1[2];
	r1[0] -= d01 * r0[0]; r1[1] -= d01 * r0[1]; r1[2] -= d01 * r0[2];
	norm3(r1);
	float r2[3] = {
		r0[1] * r1[2] - r0[2] * r1[1],
		r0[2] * r1[0] - r0[0] * r1[2],
		r0[0] * r1[1] - r0[1] * r1[0]
	};
	norm3(r2);

	const float m00 = r0[0], m01 = r1[0], m02 = r2[0];
	const float m10 = r0[1], m11 = r1[1], m12 = r2[1];
	const float m20 = r0[2], m21 = r1[2], m22 = r2[2];
	const float tr = m00 + m11 + m22;
	if (tr > 0.0f)
	{
		const float s = 2.0f * std::sqrt(tr + 1.0f);
		quat[3] = 0.25f * s;
		quat[0] = (m21 - m12) / s;
		quat[1] = (m02 - m20) / s;
		quat[2] = (m10 - m01) / s;
	}
	else if (m00 > m11 && m00 > m22)
	{
		const float s = 2.0f * std::sqrt(std::max(1e-8f, 1.0f + m00 - m11 - m22));
		quat[3] = (m21 - m12) / s;
		quat[0] = 0.25f * s;
		quat[1] = (m01 + m10) / s;
		quat[2] = (m02 + m20) / s;
	}
	else if (m11 > m22)
	{
		const float s = 2.0f * std::sqrt(std::max(1e-8f, 1.0f + m11 - m00 - m22));
		quat[3] = (m02 - m20) / s;
		quat[0] = (m01 + m10) / s;
		quat[1] = 0.25f * s;
		quat[2] = (m12 + m21) / s;
	}
	else
	{
		const float s = 2.0f * std::sqrt(std::max(1e-8f, 1.0f + m22 - m00 - m11));
		quat[3] = (m10 - m01) / s;
		quat[0] = (m02 + m20) / s;
		quat[1] = (m12 + m21) / s;
		quat[2] = 0.25f * s;
	}
	const float ql = std::sqrt(quat[0] * quat[0] + quat[1] * quat[1] + quat[2] * quat[2] + quat[3] * quat[3]);
	if (ql > 1e-8f)
		for (int i = 0; i < 4; ++i) quat[i] /= ql;
	else
		quat[0] = quat[1] = quat[2] = 0.0f, quat[3] = 1.0f;
}

void WriteColMajor4x4(const MdrBoneMatrix& m, std::vector<float>& dst)
{
	// Column 0..3 of row-major 3x4 affine matrix.
	dst.push_back(m.m[0][0]); dst.push_back(m.m[1][0]); dst.push_back(m.m[2][0]); dst.push_back(0.0f);
	dst.push_back(m.m[0][1]); dst.push_back(m.m[1][1]); dst.push_back(m.m[2][1]); dst.push_back(0.0f);
	dst.push_back(m.m[0][2]); dst.push_back(m.m[1][2]); dst.push_back(m.m[2][2]); dst.push_back(0.0f);
	dst.push_back(m.m[0][3]); dst.push_back(m.m[1][3]); dst.push_back(m.m[2][3]); dst.push_back(1.0f);
}

std::map<std::string, std::string> ParseSkinFile(const Game& g, const std::string& path)
{
	std::map<std::string, std::string> out;
	std::vector<uint8_t> bytes;
	if (!ReadVfs(g, path, bytes) || bytes.empty())
		return out;
	std::istringstream iss(std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
	std::string line;
	while (std::getline(iss, line))
	{
		const size_t c = line.find(',');
		if (c == std::string::npos) continue;
		const std::string surf = ToLower(Trim(line.substr(0, c)));
		const std::string tex = ToLower(Trim(line.substr(c + 1)));
		if (!surf.empty() && !tex.empty() && surf.rfind("tag_", 0) != 0)
			out[surf] = tex;
	}
	return out;
}

struct Ef1AnimSeq
{
	std::string name;
	int firstFrame = 0;
	int numFrames = 1;
	int loopFrames = 0;
	float fps = 20.0f;
};

std::vector<Ef1AnimSeq> ParseEf1AnimationCfg(const Game& g, const std::string& path)
{
	std::vector<Ef1AnimSeq> seqs;
	std::vector<uint8_t> bytes;
	if (!ReadVfs(g, path, bytes) || bytes.empty())
		return seqs;
	std::istringstream iss(std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
	std::string line;
	while (std::getline(iss, line))
	{
		const size_t sl = line.find("//");
		if (sl != std::string::npos) line.resize(sl);
		line = Trim(line);
		if (line.empty()) continue;
		std::istringstream ls(line);
		Ef1AnimSeq s;
		int loopF = 0;
		float fps = 20.0f;
		if (!(ls >> s.name >> s.firstFrame >> s.numFrames >> loopF >> fps))
			continue;
		if (s.numFrames <= 0) continue;
		s.name = ToLower(s.name);
		s.loopFrames = loopF;
		s.fps = (fps > 0.1f) ? fps : 20.0f;
		seqs.push_back(std::move(s));
	}
	return seqs;
}

struct Ef1NpcDef
{
	std::string name;
	std::string headModel;
	std::string torsoModel;
	std::string legsModel;
	float scale = 1.0f;
};

std::map<std::string, Ef1NpcDef> ParseEf1NpcDefs(const Game& g)
{
	std::map<std::string, Ef1NpcDef> defs;
	const char* const kCfgFiles[] = { "ext_data/npcs.cfg", "ext_data/addon.npc" };
	for (const char* cfg : kCfgFiles)
	{
		std::vector<uint8_t> bytes;
		if (!ReadVfs(g, cfg, bytes) || bytes.empty())
			continue;
		std::string src(reinterpret_cast<const char*>(bytes.data()), bytes.size());
		// Strip /* ... */ and // comments.
		std::string clean;
		clean.reserve(src.size());
		for (size_t i = 0; i < src.size(); )
		{
			if (i + 1 < src.size() && src[i] == '/' && src[i + 1] == '*')
			{
				i += 2;
				while (i + 1 < src.size() && !(src[i] == '*' && src[i + 1] == '/')) ++i;
				if (i + 1 < src.size()) i += 2;
				clean.push_back(' ');
			}
			else if (i + 1 < src.size() && src[i] == '/' && src[i + 1] == '/')
			{
				while (i < src.size() && src[i] != '\n') ++i;
			}
			else
			{
				clean.push_back(src[i++]);
			}
		}

		size_t p = 0;
		const size_t n = clean.size();
		auto readTok = [&](std::string& tok) -> bool {
			while (p < n && std::isspace((unsigned char)clean[p])) ++p;
			if (p >= n) return false;
			if (clean[p] == '{' || clean[p] == '}')
			{
				tok.assign(1, clean[p++]);
				return true;
			}
			if (clean[p] == '"')
			{
				++p;
				const size_t s = p;
				while (p < n && clean[p] != '"') ++p;
				tok.assign(clean.data() + s, p - s);
				if (p < n) ++p;
				return true;
			}
			const size_t s = p;
			while (p < n && !std::isspace((unsigned char)clean[p]) && clean[p] != '{' && clean[p] != '}') ++p;
			tok.assign(clean.data() + s, p - s);
			return true;
		};

		std::string tok;
		while (readTok(tok))
		{
			if (tok == "{" || tok == "}") continue;
			std::string brace;
			if (!readTok(brace) || brace != "{") continue;
			Ef1NpcDef def;
			def.name = ToLower(tok);
			while (readTok(tok) && tok != "}")
			{
				std::string val;
				if (!readTok(val) || val == "}") break;
				const std::string lk = ToLower(tok);
				const std::string lv = ToLower(val);
				if (lk == "headmodel") def.headModel = lv;
				else if (lk == "torsomodel") def.torsoModel = lv;
				else if (lk == "legsmodel") def.legsModel = lv;
				else if (lk == "scale")
				{
					const float sv = std::strtof(lv.c_str(), nullptr);
					if (sv > 10.0f && sv < 400.0f) def.scale = sv / 100.0f;
					else if (sv > 0.1f && sv <= 10.0f) def.scale = sv;
				}
			}
			if (!def.legsModel.empty() || !def.torsoModel.empty())
				defs[def.name] = std::move(def);
		}
	}

	// Ensure standalone EF1 unique bosses/cast present in pk3s are also registered.
	auto addFallback = [&](const char* name, const char* head, const char* torso, const char* legs) {
		if (defs.find(name) == defs.end())
		{
			Ef1NpcDef d;
			d.name = name;
			d.headModel = head;
			d.torsoModel = torso;
			d.legsModel = legs;
			defs[name] = std::move(d);
		}
	};
	addFallback("satansrobot", "satan", "satan", "satan");
	addFallback("captainproton", "proton", "proton", "proton");
	addFallback("hirogen_alpha", "hirogen_boss", "hirogen_boss", "hirogen_boss");
	addFallback("warbot_boss", "warbot_boss", "warbot_boss", "warbot_boss");
	addFallback("forge_bossw", "none", "forge_bossw", "forge_bossw");
	addFallback("stasis2", "none", "none", "stasis2");
	addFallback("borgbig", "borgbig", "borgbig", "borgbig");
	addFallback("borgfoster", "borgfoster", "borgfoster", "borgfoster");
	addFallback("imperial_blue", "imperial2", "imperial/blue", "imperial/blue");
	addFallback("imperial_gold", "imperial2", "imperial/gold", "imperial/gold");
	addFallback("imperial_raider", "imperial2", "imperial/raider", "imperial/raider");
	addFallback("arachnia", "arachnia", "arachnia", "arachnia");
	return defs;
}

struct Ef1MatCtx
{
	std::map<std::string, ShaderDef> shaders;
	std::set<std::string> writtenDfm;
	std::set<std::string> writtenPng;
	std::map<std::string, std::string> exportedClips;
	DfmStats dfmStats;

	void LoadShaders(const Game& g)
	{
		for (const auto& kv : g.entries)
		{
			if ((kv.first.rfind("scripts/", 0) == 0 || kv.first.rfind("shaders/", 0) == 0) &&
				kv.first.size() > 7 && kv.first.compare(kv.first.size() - 7, 7, ".shader") == 0)
			{
				std::vector<uint8_t> bytes;
				std::string err;
				if (!ReadEntry(g, kv.second, bytes, err) || bytes.empty()) continue;
				std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
				std::vector<ShaderDef> list;
				if (!ParseShaderFile(text, list, err)) continue;
				for (auto& d : list)
				{
					shaders[ToLower(d.name)] = d;
					shaders[dfw::CanonicalizePath(d.name)] = std::move(d);
				}
			}
		}
	}

	bool ExportTextureStem(const Game& g, const std::string& rawStem, const std::string& outDataDir,
						   bool skipTextures, Ef1ModelConvertStats& stats)
	{
		std::string stem = StripExt(rawStem);
		if (stem.empty() || stem[0] == '$') return false;
		const std::string canon = dfw::CanonicalizePath(stem);
		if (writtenPng.count(canon)) return true;

		const fs::path dstPng = fs::path(outDataDir) / (canon + ".png");
		if (fs::exists(dstPng))
		{
			writtenPng.insert(canon);
			return true;
		}
		if (skipTextures)
			return true;

		const char* const kExts[] = { ".tga", ".jpg", ".jpeg", ".png", ".dds" };
		std::vector<std::string> stems = { stem };
		if (stem.rfind("model/", 0) == 0) stems.push_back("models/" + stem.substr(6));
		if (stem.rfind("texture/", 0) == 0) stems.push_back("textures/" + stem.substr(8));
		for (const auto& st : stems)
		{
			for (const char* ext : kExts)
			{
				std::vector<uint8_t> raw;
				if (!ReadVfs(g, st + ext, raw) || raw.empty()) continue;
				std::vector<uint8_t> png;
				std::string ierr;
				if (std::strcmp(ext, ".png") == 0 && LooksLikePng(raw.data(), raw.size(), nullptr, nullptr))
				{
					png = std::move(raw);
				}
				else
				{
					Image img;
					bool decOk = false;
					if (std::strcmp(ext, ".tga") == 0) decOk = DecodeTga(raw.data(), raw.size(), img, ierr);
					else if (std::strcmp(ext, ".jpg") == 0 || std::strcmp(ext, ".jpeg") == 0)
						decOk = DecodeJpeg(raw.data(), raw.size(), img, ierr);
					else if (std::strcmp(ext, ".dds") == 0) decOk = DecodeDds(raw.data(), raw.size(), img, ierr);
					if (!decOk) continue;
					DropOpaqueAlpha(img);
					png = EncodePng(img);
				}
				if (!png.empty() && WriteBytesFile(dstPng, png.data(), png.size(), ierr))
				{
					writtenPng.insert(canon);
					stats.texturesWritten++;
					return true;
				}
			}
		}
		return false;
	}

	std::string EnsureMaterial(const Game& g, const std::string& rawShader, const std::string& outDataDir,
							   bool skipTextures, Ef1ModelConvertStats& stats)
	{
		std::string clean = StripExt(rawShader);
		if (clean.empty()) return "white";
		const std::string canon = dfw::CanonicalizePath(clean);
		if (writtenDfm.count(canon)) return canon;

		const fs::path dstDfm = fs::path(outDataDir) / (canon + ".dfm");
		auto sit = shaders.find(clean);
		if (sit == shaders.end()) sit = shaders.find(canon);
		if (sit != shaders.end())
		{
			const std::string dfmText = ToDfm(sit->second, dfmStats);
			for (const auto& ln : sit->second.lines)
			{
				if (ln.tokens.size() < 2) continue;
				const std::string kw = ToLower(ln.tokens[0]);
				if (kw == "map" || kw == "clampmap")
					ExportTextureStem(g, ln.tokens[1], outDataDir, skipTextures, stats);
				else if (kw == "animmap" || kw == "clampanimmap")
				{
					for (size_t ti = 2; ti < ln.tokens.size(); ++ti)
						ExportTextureStem(g, ln.tokens[ti], outDataDir, skipTextures, stats);
				}
			}
			if (!fs::exists(dstDfm))
			{
				std::string werr;
				if (WriteBytesFile(dstDfm, dfmText.data(), dfmText.size(), werr))
					stats.dfmWritten++;
			}
			writtenDfm.insert(canon);
			return canon;
		}

		ExportTextureStem(g, clean, outDataDir, skipTextures, stats);
		if (!fs::exists(dstDfm))
		{
			const std::string dfmText = "@version 2\n@kind dfm\n\nmaterial {\n\talbedo: " + canon + "\n}\n";
			std::string werr;
			if (WriteBytesFile(dstDfm, dfmText.data(), dfmText.size(), werr))
				stats.dfmWritten++;
		}
		writtenDfm.insert(canon);
		return canon;
	}
};

std::string FindPlayerDir(const Game& g, const std::string& dirName)
{
	const std::string low = ToLower(dirName);
	for (const char* prefix : { "models/players/", "models/players2/" })
	{
		const std::string base = std::string(prefix) + low + "/";
		for (const char* probe : { "lower.mdr", "upper.mdr", "head.md3", "lower.md3", "upper.md3" })
		{
			if (g.entries.count(base + probe))
				return base;
		}
	}
	return {};
}

void SplitModelSkin(const std::string& spec, std::string& outDir, std::string& outSkin)
{
	outDir.clear();
	outSkin = "default";
	const std::string s = ToLower(Trim(spec));
	if (s.empty() || s == "none" || s == "null") return;
	const size_t sl = s.find('/');
	if (sl == std::string::npos)
	{
		outDir = s;
	}
	else
	{
		outDir = s.substr(0, sl);
		outSkin = s.substr(sl + 1);
		if (outSkin.empty()) outSkin = "default";
	}
}

bool WriteValidatedDfoAndScript(const Df2Dfo& dfo,
								const dfo_df3::Extension& ext,
								const std::string& modelRelNoExt,
								const std::string& dfscriptText,
								const std::string& outDataDir,
								bool validate,
								std::string& err)
{
	std::vector<uint8_t> dfoBytes;
	if (!dfo_df3::Write(dfo, ext, dfoBytes, err))
		return false;
	if (validate)
	{
		Df2Dfo chk;
		dfo_df3::Extension chkExt;
		std::vector<std::string> warnings;
		if (!dfo_df3::Read(dfoBytes.data(), dfoBytes.size(), chk, chkExt, warnings, err, "DF3"))
			return false;
		dfscript::File f;
		if (!dfscript::Parse(dfscriptText.data(), dfscriptText.size(), modelRelNoExt + ".dfscript", f, err))
			return false;
	}
	const fs::path dfoPath = fs::path(outDataDir) / (modelRelNoExt + ".dfo");
	const fs::path scrPath = fs::path(outDataDir) / (modelRelNoExt + ".dfscript");
	return WriteBytesFile(dfoPath, dfoBytes.data(), dfoBytes.size(), err) &&
		   WriteBytesFile(scrPath, dfscriptText.data(), dfscriptText.size(), err);
}

bool ConvertOneMd3(const Game& g,
				   const std::string& md3Path,
				   const std::string& outDataDir,
				   Ef1MatCtx& matCtx,
				   const Ef1ModelConvertOptions& opt,
				   Ef1ModelConvertStats& stats,
				   std::string& err)
{
	std::vector<uint8_t> raw;
	if (!ReadVfs(g, md3Path, raw))
	{
		err = "cannot read " + md3Path;
		return false;
	}
	Md3 md3;
	if (!ReadMd3(raw.data(), raw.size(), md3, err))
		return false;
	if (md3.surfaces.empty())
	{
		err = "no surfaces in " + md3Path;
		return false;
	}

	const std::string stemNoExt = StripExt(md3Path);
	auto skinMap = ParseSkinFile(g, stemNoExt + ".skin");
	if (skinMap.empty()) skinMap = ParseSkinFile(g, stemNoExt + "_default.skin");

	Df2Dfo dfo;
	dfo.profile = dfo_df3::kProfile;
	dfo.profileRev = dfo_df3::kProfileRev;
	dfo.metresPerUnit = dfo_df3::kMetresPerUnit;
	dfo.upAxis = dfo_df3::kUpAxis;
	dfo.forwardAxis = dfo_df3::kForwardAxis;
	dfo.rightAxis = dfo_df3::kRightAxis;

	Df2DfoNode root;
	root.name = "root";
	root.parent = -1;
	dfo.nodes.push_back(root);

	dfo_df3::Extension ext;
	ext.skeleton.flags = dfo_df3::kSkelCanonicalAxes;
	ext.skeleton.scale = 1.0f;

	std::map<std::string, uint32_t> matIdxByName;
	auto internMat = [&](const std::string& rawShader) -> uint32_t {
		const std::string canon = matCtx.EnsureMaterial(g, rawShader, outDataDir, opt.skipTextures, stats);
		auto it = matIdxByName.find(canon);
		if (it != matIdxByName.end()) return it->second;
		const uint32_t idx = (uint32_t)dfo.materials.size();
		dfo.materials.push_back(canon);
		matIdxByName[canon] = idx;
		return idx;
	};

	std::vector<Df2DfoMesh> meshes;
	std::vector<dfo_df3::MeshSkin> meshSkins;
	for (const auto& s : md3.surfaces)
	{
		if (s.numVerts <= 0 || s.tris.empty()) continue;
		std::string sh = s.shaders.empty() ? "" : s.shaders[0];
		auto skIt = skinMap.find(ToLower(s.name));
		if (skIt != skinMap.end()) sh = skIt->second;
		if (sh.empty() && !skinMap.empty()) sh = skinMap.begin()->second;
		const uint32_t matIdx = internMat(sh);

		Df2DfoMesh m;
		m.name = s.name.empty() ? "surface" : ToLower(s.name);
		m.node = 0;
		const size_t nv = (size_t)s.numVerts;
		m.positions.assign(s.xyz.begin(), s.xyz.begin() + (ptrdiff_t)(nv * 3u));
		m.normals.assign(s.normal.begin(), s.normal.begin() + (ptrdiff_t)(nv * 3u));
		m.uvs.assign(s.st.begin(), s.st.begin() + (ptrdiff_t)(nv * 2u));

		Df2DfoSurface surf;
		surf.material = matIdx;
		surf.indices = s.tris;
		m.surfaces.push_back(std::move(surf));

		dfo_df3::SubtreeNode stn;
		stn.name = m.name;
		stn.parent = -1;
		stn.dominantNode = 0;
		ext.subtree.nodes.push_back(std::move(stn));

		meshes.push_back(std::move(m));
		meshSkins.push_back(dfo_df3::MeshSkin{});
	}
	if (meshes.empty())
	{
		err = "no renderable surfaces in " + md3Path;
		return false;
	}
	dfo.geosets.push_back(std::move(meshes));

	if (!md3.tags.empty())
	{
		for (const auto& tg : md3.tags[0])
		{
			Df2DfoPoint pt;
			pt.name = tg.name;
			pt.node = 0;
			MdrBoneMatrix tm;
			for (int r = 0; r < 3; ++r)
			{
				for (int c = 0; c < 3; ++c) tm.m[r][c] = tg.axis[c][r];
				tm.m[r][3] = tg.origin[r];
			}
			MatToQuatPos(tm, pt.t, pt.q);
			dfo.points.push_back(std::move(pt));
		}
	}

	std::string modelRel = stemNoExt;
	if (modelRel.rfind("models/", 0) == 0) modelRel.replace(0, 7, "model/");
	else if (modelRel.rfind("model/", 0) != 0) modelRel = "model/" + modelRel;

	std::ostringstream ds;
	ds << "@version 1\n@kind data\n\nmodel {\n";
	ds << "\tmesh: " << modelRel << ".dfo\n";
	ds << "\tscale: 1\n";
	ds << "\tanimations {\n\t\ta0 {\n\t\t\talias: idle\n\t\t}\n\t}\n";
	ds << "}\n";

	return WriteValidatedDfoAndScript(dfo, ext, modelRel, ds.str(), outDataDir, opt.validate, err);
}

bool ConvertOneEf1Npc(const Game& g,
					  const Ef1NpcDef& def,
					  const std::string& outDataDir,
					  Ef1MatCtx& matCtx,
					  const Ef1ModelConvertOptions& opt,
					  Ef1ModelConvertStats& stats,
					  std::string& err)
{
	std::string legsDirName, legsSkinName;
	std::string torsoDirName, torsoSkinName;
	std::string headDirName, headSkinName;
	SplitModelSkin(def.legsModel, legsDirName, legsSkinName);
	SplitModelSkin(def.torsoModel, torsoDirName, torsoSkinName);
	SplitModelSkin(def.headModel, headDirName, headSkinName);

	const std::string legsBase = legsDirName.empty() ? "" : FindPlayerDir(g, legsDirName);
	const std::string torsoBase = torsoDirName.empty() ? "" : FindPlayerDir(g, torsoDirName);
	const std::string headBase = headDirName.empty() ? "" : FindPlayerDir(g, headDirName);

	ParsedMdr lowerMdr, upperMdr;
	bool hasLower = false, hasUpper = false;
	if (!legsBase.empty())
	{
		std::vector<uint8_t> b;
		if (ReadVfs(g, legsBase + "lower.mdr", b) && ParseEf1Mdr(b.data(), b.size(), lowerMdr, err))
			hasLower = true;
	}
	if (!torsoBase.empty())
	{
		std::vector<uint8_t> b;
		if (ReadVfs(g, torsoBase + "upper.mdr", b) && ParseEf1Mdr(b.data(), b.size(), upperMdr, err))
			hasUpper = true;
	}
	if (!hasLower && !hasUpper)
	{
		err = "no MDR found for NPC " + def.name;
		return false;
	}

	Md3 headMd3;
	bool hasHead = false;
	if (!headBase.empty())
	{
		std::vector<uint8_t> b;
		std::string herr;
		if (ReadVfs(g, headBase + "head.md3", b) && ReadMd3(b.data(), b.size(), headMd3, herr))
			hasHead = true;
	}

	auto loadPartSkin = [&](const std::string& base, const char* part, const std::string& skin,
							const std::map<std::string, std::string>* fallback) {
		auto m = ParseSkinFile(g, base + part + "_" + skin + ".skin");
		if (m.empty() && skin != "default") m = ParseSkinFile(g, base + part + "_default.skin");
		if (m.empty() && fallback) m = *fallback;
		return m;
	};
	const auto lowerSkin = hasLower ? loadPartSkin(legsBase, "lower", legsSkinName, nullptr) : std::map<std::string, std::string>{};
	const auto upperSkin = hasUpper ? loadPartSkin(torsoBase, "upper", torsoSkinName, &lowerSkin) : std::map<std::string, std::string>{};
	const auto headSkin = hasHead ? loadPartSkin(headBase, "head", headSkinName, nullptr) : std::map<std::string, std::string>{};

	const auto animSeqs = ParseEf1AnimationCfg(g, hasLower ? (legsBase + "animation.cfg") : (torsoBase + "animation.cfg"));

	int bindFrameLower = 0;
	int bindFrameUpper = 0;
	for (const auto& s : animSeqs)
	{
		if (s.name == "both_stand1" || s.name == "both_stand2" || s.name == "legs_idle")
		{
			if (hasLower && s.firstFrame < lowerMdr.numFrames) bindFrameLower = s.firstFrame;
			if (hasUpper && s.firstFrame < upperMdr.numFrames) bindFrameUpper = s.firstFrame;
			if (s.name == "both_stand1") break;
		}
	}

	// Build unified skeleton: [lower bones 0..L-1] + [upper bones L..L+U-1 parented to tag_torso] + [head bone L+U].
	const int L = hasLower ? lowerMdr.numBones : 0;
	const int U = hasUpper ? upperMdr.numBones : 0;

	int tagTorsoBone = -1;
	if (hasLower)
	{
		for (const auto& tg : lowerMdr.tags)
		{
			if (ToLower(tg.name) == "tag_torso" && tg.boneIndex >= 0 && tg.boneIndex < L)
			{
				tagTorsoBone = tg.boneIndex;
				break;
			}
		}
	}
	int tagHeadBone = -1;
	if (hasUpper)
	{
		for (const auto& tg : upperMdr.tags)
		{
			if (ToLower(tg.name) == "tag_head" && tg.boneIndex >= 0 && tg.boneIndex < U)
			{
				tagHeadBone = L + tg.boneIndex;
				break;
			}
		}
	}
	else if (hasLower)
	{
		for (const auto& tg : lowerMdr.tags)
		{
			if (ToLower(tg.name) == "tag_head" && tg.boneIndex >= 0 && tg.boneIndex < L)
			{
				tagHeadBone = tg.boneIndex;
				break;
			}
		}
	}

	const int headBoneIdx = hasHead ? (L + U) : -1;
	const int totalBones = L + U + (hasHead ? 1 : 0);

	Df2Dfo dfo;
	dfo.profile = dfo_df3::kProfile;
	dfo.profileRev = dfo_df3::kProfileRev;
	dfo.metresPerUnit = dfo_df3::kMetresPerUnit;
	dfo.upAxis = dfo_df3::kUpAxis;
	dfo.forwardAxis = dfo_df3::kForwardAxis;
	dfo.rightAxis = dfo_df3::kRightAxis;

	dfo_df3::Extension ext;
	ext.skeleton.flags = dfo_df3::kSkelCanonicalAxes;
	ext.skeleton.scale = 1.0f;

	std::vector<MdrBoneMatrix> bindWorld((size_t)totalBones);
	dfo.nodes.resize((size_t)totalBones);
	for (int b = 0; b < L; ++b)
	{
		const MdrBoneMatrix& bm = lowerMdr.frameBones[(size_t)bindFrameLower * (size_t)L + (size_t)b];
		bindWorld[(size_t)b] = bm;
		auto& nd = dfo.nodes[(size_t)b];
		nd.name = "l_" + std::to_string(b);
		nd.parent = -1;
		MatToQuatPos(bm, nd.t, nd.q);
	}
	for (int u = 0; u < U; ++u)
	{
		const MdrBoneMatrix& bm = upperMdr.frameBones[(size_t)bindFrameUpper * (size_t)U + (size_t)u];
		bindWorld[(size_t)(L + u)] = (tagTorsoBone >= 0) ? MulMat(bindWorld[(size_t)tagTorsoBone], bm) : bm;
		auto& nd = dfo.nodes[(size_t)(L + u)];
		nd.name = "u_" + std::to_string(u);
		nd.parent = tagTorsoBone;
		MatToQuatPos(bm, nd.t, nd.q);
	}
	if (hasHead)
	{
		MdrBoneMatrix id;
		bindWorld[(size_t)headBoneIdx] = (tagHeadBone >= 0) ? bindWorld[(size_t)tagHeadBone] : id;
		auto& nd = dfo.nodes[(size_t)headBoneIdx];
		nd.name = "head_root";
		nd.parent = tagHeadBone;
		MatToQuatPos(id, nd.t, nd.q);
	}

	// Compute inverse bind matrices (column-major 4x4).
	ext.skin.inverseBindMatrices.reserve((size_t)totalBones * 16u);
	for (int i = 0; i < totalBones; ++i)
		WriteColMajor4x4(InvertRigid(bindWorld[(size_t)i]), ext.skin.inverseBindMatrices);

	// Register tags as DFO points (including tag_weapon / tag_head / tag_torso / tag_mouth).
	auto addTagPoint = [&](const std::string& name, int nodeIdx) {
		if (nodeIdx < 0 || nodeIdx >= totalBones) return;
		Df2DfoPoint pt;
		pt.name = name;
		pt.node = nodeIdx;
		dfo.points.push_back(std::move(pt));
	};
	if (hasLower)
		for (const auto& tg : lowerMdr.tags) addTagPoint(tg.name, tg.boneIndex);
	if (hasUpper)
		for (const auto& tg : upperMdr.tags) addTagPoint(tg.name, L + tg.boneIndex);
	if (hasHead)
	{
		addTagPoint("tag_mouth", headBoneIdx);
		addTagPoint("tag_eyes", headBoneIdx);
		if (!headMd3.tags.empty())
		{
			for (const auto& tg : headMd3.tags[0])
			{
				Df2DfoPoint pt;
				pt.name = tg.name;
				pt.node = headBoneIdx;
				pt.t[0] = tg.origin[0]; pt.t[1] = tg.origin[1]; pt.t[2] = tg.origin[2];
				dfo.points.push_back(std::move(pt));
			}
		}
	}

	std::map<std::string, uint32_t> matIdxByName;
	auto internMat = [&](const std::string& rawShader) -> uint32_t {
		const std::string canon = matCtx.EnsureMaterial(g, rawShader, outDataDir, opt.skipTextures, stats);
		auto it = matIdxByName.find(canon);
		if (it != matIdxByName.end()) return it->second;
		const uint32_t idx = (uint32_t)dfo.materials.size();
		dfo.materials.push_back(canon);
		matIdxByName[canon] = idx;
		return idx;
	};

	std::vector<Df2DfoMesh> meshes;
	std::vector<dfo_df3::MeshSkin> meshSkins;

	auto appendMdrPart = [&](const ParsedMdr& part, int boneOffset, const std::map<std::string, std::string>& skin) {
		for (const auto& s : part.surfaces)
		{
			if (s.verts.empty() || s.indices.empty()) continue;
			std::string sh = s.shader;
			auto skIt = skin.find(ToLower(s.name));
			if (skIt != skin.end()) sh = skIt->second;
			if (sh.empty() && !skin.empty()) sh = skin.begin()->second;
			const uint32_t matIdx = internMat(sh);

			Df2DfoMesh m;
			m.name = s.name.empty() ? "surface" : ToLower(s.name);
			m.node = boneOffset;
			const size_t nv = s.verts.size();
			m.positions.resize(nv * 3u);
			m.normals.resize(nv * 3u);
			m.uvs.resize(nv * 2u);

			dfo_df3::MeshSkin ms;
			ms.weightCount = 4;
			ms.joints.assign(nv * 4u, 0);
			ms.weights.assign(nv * 4u, 0.0f);

			for (size_t vi = 0; vi < nv; ++vi)
			{
				const auto& v = s.verts[vi];
				float px = 0.0f, py = 0.0f, pz = 0.0f;
				float nx = 0.0f, ny = 0.0f, nz = 0.0f;
				// Sort weights descending and keep top 4 normalized.
				auto ws = v.weights;
				std::sort(ws.begin(), ws.end(), [](const MdrWeight& a, const MdrWeight& b) {
					return a.weight > b.weight;
				});
				if (ws.size() > 4) ws.resize(4);
				float wsum = 0.0f;
				for (const auto& w : ws) wsum += w.weight;
				const float wscale = (wsum > 1e-6f) ? (1.0f / wsum) : 1.0f;

				for (size_t wi = 0; wi < ws.size(); ++wi)
				{
					const int gb = std::clamp(boneOffset + ws[wi].boneIndex, 0, totalBones - 1);
					const float bw = ws[wi].weight * wscale;
					const MdrBoneMatrix& wb = bindWorld[(size_t)gb];
					const float ox = ws[wi].offset[0], oy = ws[wi].offset[1], oz = ws[wi].offset[2];
					px += bw * (wb.m[0][0] * ox + wb.m[0][1] * oy + wb.m[0][2] * oz + wb.m[0][3]);
					py += bw * (wb.m[1][0] * ox + wb.m[1][1] * oy + wb.m[1][2] * oz + wb.m[1][3]);
					pz += bw * (wb.m[2][0] * ox + wb.m[2][1] * oy + wb.m[2][2] * oz + wb.m[2][3]);
					nx += bw * (wb.m[0][0] * v.normal[0] + wb.m[0][1] * v.normal[1] + wb.m[0][2] * v.normal[2]);
					ny += bw * (wb.m[1][0] * v.normal[0] + wb.m[1][1] * v.normal[1] + wb.m[1][2] * v.normal[2]);
					nz += bw * (wb.m[2][0] * v.normal[0] + wb.m[2][1] * v.normal[1] + wb.m[2][2] * v.normal[2]);
					ms.joints[vi * 4u + wi] = (uint16_t)gb;
					ms.weights[vi * 4u + wi] = bw;
				}
				if (ws.empty())
				{
					ms.joints[vi * 4u] = (uint16_t)std::clamp(boneOffset, 0, totalBones - 1);
					ms.weights[vi * 4u] = 1.0f;
				}
				const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
				if (nl > 1e-6f) { nx /= nl; ny /= nl; nz /= nl; }
				else { nx = 0.0f; ny = 0.0f; nz = 1.0f; }

				m.positions[vi * 3u + 0] = px; m.positions[vi * 3u + 1] = py; m.positions[vi * 3u + 2] = pz;
				m.normals[vi * 3u + 0] = nx; m.normals[vi * 3u + 1] = ny; m.normals[vi * 3u + 2] = nz;
				m.uvs[vi * 2u + 0] = v.uv[0]; m.uvs[vi * 2u + 1] = v.uv[1];
			}

			Df2DfoSurface surf;
			surf.material = matIdx;
			surf.indices = s.indices;
			m.surfaces.push_back(std::move(surf));

			dfo_df3::SubtreeNode stn;
			stn.name = m.name;
			stn.parent = -1;
			stn.dominantNode = boneOffset;
			ext.subtree.nodes.push_back(std::move(stn));

			meshes.push_back(std::move(m));
			meshSkins.push_back(std::move(ms));
		}
	};

	if (hasLower) appendMdrPart(lowerMdr, 0, lowerSkin);
	if (hasUpper) appendMdrPart(upperMdr, L, upperSkin);
	if (hasHead)
	{
		const MdrBoneMatrix& hb = bindWorld[(size_t)headBoneIdx];
		for (const auto& s : headMd3.surfaces)
		{
			if (s.numVerts <= 0 || s.tris.empty()) continue;
			std::string sh = s.shaders.empty() ? "" : s.shaders[0];
			auto skIt = headSkin.find(ToLower(s.name));
			if (skIt != headSkin.end()) sh = skIt->second;
			if (sh.empty() && !headSkin.empty()) sh = headSkin.begin()->second;
			const uint32_t matIdx = internMat(sh);

			Df2DfoMesh m;
			m.name = s.name.empty() ? "head" : ToLower(s.name);
			m.node = headBoneIdx;
			const size_t nv = (size_t)s.numVerts;
			m.positions.resize(nv * 3u);
			m.normals.resize(nv * 3u);
			m.uvs.assign(s.st.begin(), s.st.begin() + (ptrdiff_t)(nv * 2u));

			dfo_df3::MeshSkin ms;
			ms.weightCount = 1;
			ms.joints.assign(nv, (uint16_t)headBoneIdx);
			ms.weights.assign(nv, 1.0f);

			for (size_t vi = 0; vi < nv; ++vi)
			{
				const float ox = s.xyz[vi * 3u + 0], oy = s.xyz[vi * 3u + 1], oz = s.xyz[vi * 3u + 2];
				const float inx = s.normal[vi * 3u + 0], iny = s.normal[vi * 3u + 1], inz = s.normal[vi * 3u + 2];
				m.positions[vi * 3u + 0] = hb.m[0][0] * ox + hb.m[0][1] * oy + hb.m[0][2] * oz + hb.m[0][3];
				m.positions[vi * 3u + 1] = hb.m[1][0] * ox + hb.m[1][1] * oy + hb.m[1][2] * oz + hb.m[1][3];
				m.positions[vi * 3u + 2] = hb.m[2][0] * ox + hb.m[2][1] * oy + hb.m[2][2] * oz + hb.m[2][3];
				float nx = hb.m[0][0] * inx + hb.m[0][1] * iny + hb.m[0][2] * inz;
				float ny = hb.m[1][0] * inx + hb.m[1][1] * iny + hb.m[1][2] * inz;
				float nz = hb.m[2][0] * inx + hb.m[2][1] * iny + hb.m[2][2] * inz;
				const float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
				if (nl > 1e-6f) { nx /= nl; ny /= nl; nz /= nl; }
				m.normals[vi * 3u + 0] = nx; m.normals[vi * 3u + 1] = ny; m.normals[vi * 3u + 2] = nz;
			}

			Df2DfoSurface surf;
			surf.material = matIdx;
			surf.indices = s.tris;
			m.surfaces.push_back(std::move(surf));

			dfo_df3::SubtreeNode stn;
			stn.name = m.name;
			stn.parent = -1;
			stn.dominantNode = headBoneIdx;
			ext.subtree.nodes.push_back(std::move(stn));

			meshes.push_back(std::move(m));
			meshSkins.push_back(std::move(ms));
		}
	}

	if (meshes.empty())
	{
		err = "no meshes built for NPC " + def.name;
		return false;
	}
	dfo.geosets.push_back(std::move(meshes));
	ext.skin.geosets.push_back(std::move(meshSkins));

	// Export deduplicated DF3C v2 clips for this rig into model/ef1_char/_clips/<rigKey>/.
	const std::string rigKey = (legsDirName.empty() ? "none" : legsDirName) + "_" +
							   (torsoDirName.empty() ? "none" : torsoDirName);
	auto exportClip = [&](const Ef1AnimSeq& seq) -> std::string {
		const std::string clipRel = "model/ef1_char/_clips/" + rigKey + "/" + seq.name;
		auto it = matCtx.exportedClips.find(clipRel);
		if (it != matCtx.exportedClips.end())
			return it->second;

		const int nFrames = std::min(seq.numFrames, 240);
		if (nFrames <= 0) return {};

		Df2Dfo clipDfo;
		clipDfo.profile = dfo_df3::kProfile;
		clipDfo.profileRev = dfo_df3::kProfileRev;
		clipDfo.bClip = true;
		clipDfo.metresPerUnit = dfo_df3::kMetresPerUnit;
		clipDfo.upAxis = dfo_df3::kUpAxis;
		clipDfo.forwardAxis = dfo_df3::kForwardAxis;
		clipDfo.rightAxis = dfo_df3::kRightAxis;
		clipDfo.clip.name = seq.name;
		clipDfo.clip.fps = seq.fps;
		clipDfo.clip.frames = (uint32_t)nFrames;
		clipDfo.clip.joints = (uint32_t)(L + U);
		clipDfo.nodes.resize((size_t)(L + U));

		// Build tracks for all L + U bones.
		clipDfo.clip.tracks.resize((size_t)(L + U));
		for (int b = 0; b < L; ++b)
		{
			clipDfo.nodes[(size_t)b] = dfo.nodes[(size_t)b];
			auto& tr = clipDfo.clip.tracks[(size_t)b];
			tr.node = b;
			tr.times.resize((size_t)nFrames);
			tr.t.resize((size_t)nFrames * 3u);
			tr.q.resize((size_t)nFrames * 4u);
			for (int f = 0; f < nFrames; ++f)
			{
				tr.times[(size_t)f] = (float)f / seq.fps;
				const int sf = std::clamp(seq.firstFrame + f, 0, std::max(0, lowerMdr.numFrames - 1));
				const MdrBoneMatrix& bm = lowerMdr.frameBones[(size_t)sf * (size_t)L + (size_t)b];
				MatToQuatPos(bm, &tr.t[(size_t)f * 3u], &tr.q[(size_t)f * 4u]);
			}
		}
		for (int u = 0; u < U; ++u)
		{
			clipDfo.nodes[(size_t)(L + u)] = dfo.nodes[(size_t)(L + u)];
			auto& tr = clipDfo.clip.tracks[(size_t)(L + u)];
			tr.node = L + u;
			tr.times.resize((size_t)nFrames);
			tr.t.resize((size_t)nFrames * 3u);
			tr.q.resize((size_t)nFrames * 4u);
			for (int f = 0; f < nFrames; ++f)
			{
				tr.times[(size_t)f] = (float)f / seq.fps;
				const int sf = std::clamp(seq.firstFrame + f, 0, std::max(0, upperMdr.numFrames - 1));
				const MdrBoneMatrix& bm = upperMdr.frameBones[(size_t)sf * (size_t)U + (size_t)u];
				MatToQuatPos(bm, &tr.t[(size_t)f * 3u], &tr.q[(size_t)f * 4u]);
			}
		}

		dfo_df3::Extension clipExt;
		clipExt.clipMeta.loopFrame = (seq.loopFrames >= 0) ? seq.loopFrames : -1;
		if (seq.loopFrames >= 0) clipExt.clipMeta.flags = dfo_df3::kClipLoop;
		clipExt.clipMeta.frameMeta.resize((size_t)nFrames);
		for (int f = 0; f < nFrames; ++f)
		{
			auto& fb = clipExt.clipMeta.frameMeta[(size_t)f];
			fb.boundsMin[0] = -16.0f; fb.boundsMin[1] = -16.0f; fb.boundsMin[2] = 0.0f;
			fb.boundsMax[0] = 16.0f;  fb.boundsMax[1] = 16.0f;  fb.boundsMax[2] = 64.0f;
			fb.radius = 36.0f;
		}

		std::vector<uint8_t> cbytes;
		std::string cerr;
		if (!dfo_df3::Write(clipDfo, clipExt, cbytes, cerr))
			return {};
		if (!WriteBytesFile(fs::path(outDataDir) / (clipRel + ".dfo"), cbytes.data(), cbytes.size(), cerr))
			return {};
		matCtx.exportedClips[clipRel] = clipRel;
		stats.clipsWritten++;
		return clipRel;
	};

	// Map key EF1 animation.cfg sequences to EF2 standard aliases + original names.
	std::map<std::string, std::string> aliasToClip;
	auto tryMapAlias = [&](const std::string& ef2Alias, std::initializer_list<const char*> candidates) {
		for (const char* cand : candidates)
		{
			for (const auto& s : animSeqs)
			{
				if (s.name == cand)
				{
					const std::string clip = exportClip(s);
					if (!clip.empty())
					{
						aliasToClip[ef2Alias] = clip;
						return;
					}
				}
			}
		}
	};
	tryMapAlias("idle", { "both_stand1", "both_stand2", "both_stand3", "legs_idle", "both_alert1" });
	tryMapAlias("stand", { "both_stand1", "both_stand2", "legs_idle" });
	tryMapAlias("walk", { "both_walk1", "legs_walk1", "both_walk2" });
	tryMapAlias("run", { "both_run1", "legs_run1", "both_run2" });
	tryMapAlias("fire", { "both_attack1", "torso_attack1", "both_attack2" });
	tryMapAlias("attack", { "both_attack1", "both_attack2", "torso_attack1" });
	tryMapAlias("pain", { "both_pain1", "both_pain2", "both_pain3" });
	tryMapAlias("death", { "both_death1", "both_death2", "both_death3" });
	tryMapAlias("dead", { "both_dead1", "both_dead2", "both_dead3" });
	tryMapAlias("talk", { "both_talk1", "both_stand1", "both_stand2" });
	tryMapAlias("sit_idle", { "both_sit1", "both_sit2", "both_stand1" });
	tryMapAlias("typing", { "both_console1idle", "both_console1", "both_stand1" });
	tryMapAlias("combat_idle", { "both_alert1", "both_attack1", "both_stand1" });

	// Ensure every character has at least an "idle" clip even if animation.cfg was missing/custom.
	if (aliasToClip.find("idle") == aliasToClip.end() && !animSeqs.empty())
	{
		const std::string c = exportClip(animSeqs[0]);
		if (!c.empty()) aliasToClip["idle"] = c;
	}

	const std::string modelRel = "model/ef1_char/" + def.name;
	std::ostringstream ds;
	ds << "@version 1\n@kind data\n\nmodel {\n";
	ds << "\tmesh: " << modelRel << ".dfo\n";
	ds << "\tscale: " << def.scale << "\n";
	ds << "\tanimations {\n";
	size_t ai = 0;
	if (aliasToClip.empty())
	{
		ds << "\t\ta0 {\n\t\t\talias: idle\n\t\t}\n";
	}
	else
	{
		for (const auto& kv : aliasToClip)
		{
			ds << "\t\ta" << ai++ << " {\n";
			ds << "\t\t\talias: " << kv.first << "\n";
			ds << "\t\t\tclip: " << kv.second << "\n";
			ds << "\t\t}\n";
		}
	}
	ds << "\t}\n}\n";

	return WriteValidatedDfoAndScript(dfo, ext, modelRel, ds.str(), outDataDir, opt.validate, err);
}

} // namespace

bool ParseEf1Mdr(const uint8_t* data, size_t size, ParsedMdr& out, std::string& err)
{
	out = ParsedMdr{};
	if (!data || size < 104)
	{
		err = "MDR too small";
		return false;
	}
	if (RdU32(data) != kMdrIdent || RdI32(data + 4) != 2)
	{
		err = "MDR header is not RDM5 v2";
		return false;
	}
	out.name = CleanCString(data + 8, 64);
	out.numFrames = RdI32(data + 72);
	out.numBones = RdI32(data + 76);
	const int32_t ofsFrames = RdI32(data + 80);
	const int32_t numLODs = RdI32(data + 84);
	const int32_t ofsLODs = RdI32(data + 88);
	const int32_t numTags = RdI32(data + 92);
	const int32_t ofsTags = RdI32(data + 96);

	if (out.numFrames <= 0 || out.numBones <= 0 || out.numBones > 256 || numLODs <= 0 ||
		ofsLODs <= 0 || (size_t)ofsLODs + 12u > size)
	{
		err = "MDR header counts out of range";
		return false;
	}

	const bool compressed = (ofsFrames < 0);
	const size_t frameBase = compressed ? (size_t)(-ofsFrames) : (size_t)ofsFrames;
	const size_t boneBytes = compressed ? 24u : 48u;
	const size_t frameStride = 40u + (size_t)out.numBones * boneBytes;
	if (frameBase + (size_t)out.numFrames * frameStride > size)
	{
		err = "MDR frames out of bounds";
		return false;
	}

	out.frameBones.resize((size_t)out.numFrames * (size_t)out.numBones);
	for (int32_t f = 0; f < out.numFrames; ++f)
	{
		const uint8_t* fp = data + frameBase + (size_t)f * frameStride + 40u;
		for (int32_t b = 0; b < out.numBones; ++b)
		{
			MdrBoneMatrix& bm = out.frameBones[(size_t)f * (size_t)out.numBones + (size_t)b];
			const uint8_t* bp = fp + (size_t)b * boneBytes;
			if (compressed)
			{
				// Raven RDM5 v2 MC_UnCompress: Comp[0..2] translation (1/64), Comp[3..11] 3x3 (1/32768).
				for (int i = 0; i < 3; ++i)
					bm.m[i][3] = ((float)RdU16(bp + (size_t)i * 2u) - 32768.0f) / 64.0f;
				for (int r = 0; r < 3; ++r)
					for (int c = 0; c < 3; ++c)
						bm.m[r][c] = ((float)RdU16(bp + 6u + (size_t)(r * 3 + c) * 2u) - 32768.0f) / 32768.0f;
			}
			else
			{
				for (int r = 0; r < 3; ++r)
					for (int c = 0; c < 4; ++c)
						bm.m[r][c] = RdF32(bp + (size_t)(r * 4 + c) * 4u);
			}
		}
	}

	// Read LOD 0 surfaces.
	const size_t lodOff = (size_t)ofsLODs;
	const int32_t numSurfs = RdI32(data + lodOff + 0);
	const int32_t ofsSurfs = RdI32(data + lodOff + 4);
	if (numSurfs <= 0 || ofsSurfs < 12 || lodOff + (size_t)ofsSurfs > size)
	{
		err = "MDR LOD0 header invalid";
		return false;
	}

	size_t spos = lodOff + (size_t)ofsSurfs;
	out.surfaces.resize((size_t)numSurfs);
	for (int32_t si = 0; si < numSurfs; ++si)
	{
		if (spos + 168u > size)
		{
			err = "MDR surface truncated";
			return false;
		}
		const uint8_t* sp = data + spos;
		auto& surf = out.surfaces[(size_t)si];
		surf.name = ToLower(CleanCString(sp + 4, 64));
		surf.shader = ToLower(CleanCString(sp + 68, 64));
		const int32_t nVerts = RdI32(sp + 140);
		const int32_t ofsVerts = RdI32(sp + 144);
		const int32_t nTris = RdI32(sp + 148);
		const int32_t ofsTris = RdI32(sp + 152);
		const int32_t ofsEnd = RdI32(sp + 164);
		if (nVerts < 0 || nTris < 0 || ofsVerts < 0 || ofsTris < 0 || ofsEnd <= 0 || spos + (size_t)ofsEnd > size)
		{
			err = "MDR surface offsets invalid";
			return false;
		}
		if ((size_t)ofsTris + (size_t)nTris * 12u > (size_t)ofsEnd)
		{
			err = "MDR triangles out of bounds";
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
				err = "MDR vertex truncated";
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
				err = "MDR vertex weights invalid";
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

	if (numTags > 0 && ofsTags > 0 && (size_t)ofsTags + (size_t)numTags * 36u <= size)
	{
		out.tags.resize((size_t)numTags);
		for (int32_t ti = 0; ti < numTags; ++ti)
		{
			const uint8_t* tp = data + ofsTags + (size_t)ti * 36u;
			out.tags[(size_t)ti].boneIndex = RdI32(tp + 0);
			out.tags[(size_t)ti].name = CleanCString(tp + 4, 32);
		}
	}
	return true;
}

bool ConvertEf1AllModels(const Game& g,
						 const std::string& outDataDir,
						 const Ef1ModelConvertOptions& opt,
						 Ef1ModelConvertStats& stats,
						 std::string& err)
{
	stats = Ef1ModelConvertStats{};
	Ef1MatCtx matCtx;
	matCtx.LoadShaders(g);

	// 1. Convert all EF1 .md3 props, boltons, weapons, chunks, and mapobjects.
	for (const auto& kv : g.entries)
	{
		const std::string& k = kv.first;
		if (k.size() <= 4 || k.compare(k.size() - 4, 4, ".md3") != 0)
			continue;
		// Skip split player head/lod pieces (assembled into full character DFOs below).
		if ((k.rfind("models/players/", 0) == 0 || k.rfind("models/players2/", 0) == 0) &&
			k.find("/head") != std::string::npos)
			continue;
		std::string merr;
		if (ConvertOneMd3(g, k, outDataDir, matCtx, opt, stats, merr))
		{
			stats.md3Converted++;
		}
		else
		{
			stats.md3Failed++;
			if (stats.sampleFailures.size() < 20)
				stats.sampleFailures.push_back(k + ": " + merr);
		}
	}

	// 2. Convert all unique EF1 skeletal characters/enemies/bosses (.mdr + head.md3 + .skin + animation.cfg).
	const auto npcDefs = ParseEf1NpcDefs(g);
	for (const auto& kv : npcDefs)
	{
		std::string nerr;
		if (ConvertOneEf1Npc(g, kv.second, outDataDir, matCtx, opt, stats, nerr))
		{
			stats.npcConverted++;
		}
		else
		{
			stats.npcFailed++;
			if (stats.sampleFailures.size() < 20)
				stats.sampleFailures.push_back("npc/" + kv.first + ": " + nerr);
		}
	}

	if (!opt.quiet)
	{
		std::printf("df3migrate ef1-models done: md3=%u(fail=%u) npcs=%u(fail=%u) clips=%u tex=%u dfm=%u\n",
					stats.md3Converted, stats.md3Failed, stats.npcConverted, stats.npcFailed,
					stats.clipsWritten, stats.texturesWritten, stats.dfmWritten);
		for (const auto& f : stats.sampleFailures)
			std::fprintf(stderr, "  fail: %s\n", f.c_str());
	}
	err.clear();
	return true;
}

} // namespace df3migrate
