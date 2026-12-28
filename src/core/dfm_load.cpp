/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "core/dfm_load.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>

namespace df3::dfm
{
namespace
{

std::string ToLower(std::string_view s)
{
	std::string r;
	r.reserve(s.size());
	for (char c : s)
	{
		r.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
	}
	return r;
}

bool StartsWith(std::string_view s, std::string_view prefix)
{
	return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

std::vector<std::string> SplitWords(std::string_view s)
{
	std::vector<std::string> out;
	size_t i = 0;
	const size_t n = s.size();
	while (i < n)
	{
		while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r'))
		{
			++i;
		}
		if (i >= n)
		{
			break;
		}
		const size_t start = i;
		while (i < n && s[i] != ' ' && s[i] != '\t' && s[i] != '\r')
		{
			++i;
		}
		out.emplace_back(s.substr(start, i - start));
	}
	return out;
}

bool ParseFloatStr(const std::string& s, float& out)
{
	if (s.empty())
	{
		return false;
	}
	char* end = nullptr;
	const float v = std::strtof(s.c_str(), &end);
	if (end == s.c_str() || *end != '\0' || !std::isfinite(v))
	{
		return false;
	}
	out = v;
	return true;
}

bool ParseBoolItem(const dfscript::Node& n, bool& out)
{
	if (n.bBlock || n.items.size() != 1 || n.items[0].bVector)
	{
		return false;
	}
	const std::string t = ToLower(n.items[0].text);
	if (t == "yes" || t == "true" || t == "1")
	{
		out = true;
		return true;
	}
	if (t == "no" || t == "false" || t == "0")
	{
		out = false;
		return true;
	}
	return false;
}

bool ParseFloatNode(const dfscript::Node& n, float& out)
{
	if (n.bBlock || n.items.size() != 1 || n.items[0].bVector)
	{
		return false;
	}
	return ParseFloatStr(n.items[0].text, out);
}

bool ParseVec3Item(const dfscript::Item& it, float out[3])
{
	if (it.bVector)
	{
		if (it.vec.size() != 3)
		{
			return false;
		}
		float v[3];
		if (!ParseFloatStr(it.vec[0], v[0]) || !ParseFloatStr(it.vec[1], v[1]) || !ParseFloatStr(it.vec[2], v[2]))
		{
			return false;
		}
		out[0] = v[0];
		out[1] = v[1];
		out[2] = v[2];
		return true;
	}
	const auto w = SplitWords(it.text);
	if (w.size() != 3)
	{
		return false;
	}
	float v[3];
	if (!ParseFloatStr(w[0], v[0]) || !ParseFloatStr(w[1], v[1]) || !ParseFloatStr(w[2], v[2]))
	{
		return false;
	}
	out[0] = v[0];
	out[1] = v[1];
	out[2] = v[2];
	return true;
}

bool ParseFloatList(const dfscript::Node& n, std::vector<float>& out)
{
	out.clear();
	if (n.bBlock || n.items.empty())
	{
		return false;
	}
	for (const dfscript::Item& it : n.items)
	{
		if (it.bVector)
		{
			for (const std::string& elem : it.vec)
			{
				float f = 0.0f;
				if (!ParseFloatStr(elem, f))
				{
					return false;
				}
				out.push_back(f);
			}
		}
		else
		{
			for (const std::string& w : SplitWords(it.text))
			{
				float f = 0.0f;
				if (!ParseFloatStr(w, f))
				{
					return false;
				}
				out.push_back(f);
			}
		}
	}
	return !out.empty();
}

bool ParseWaveFromWords(const std::vector<std::string>& w, size_t from, WaveFormDef& out)
{
	if (w.size() < from + 5)
	{
		return false;
	}
	out.func = ToLower(w[from]);
	return ParseFloatStr(w[from + 1], out.base) &&
		ParseFloatStr(w[from + 2], out.amplitude) &&
		ParseFloatStr(w[from + 3], out.phase) &&
		ParseFloatStr(w[from + 4], out.frequency);
}

std::string NormalizeGlFactor(const std::string& raw)
{
	const std::string low = ToLower(raw);
	if (StartsWith(low, "gl_"))
	{
		std::string up;
		up.reserve(raw.size());
		for (char c : raw)
		{
			up.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
		}
		return up;
	}
	std::string up = "GL_";
	up.reserve(3 + raw.size());
	for (char c : raw)
	{
		up.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
	}
	return up;
}

bool IsStageBlockName(const std::string& name)
{
	const std::string low = ToLower(name);
	if (low == "stage")
	{
		return true;
	}
	if (StartsWith(low, "stage") && low.size() > 5)
	{
		const char c = low[5];
		return (c >= '0' && c <= '9') || c == '_';
	}
	return false;
}

// Applies a shared PBR property (used both at material top-level shorthand and inside stage blocks).
// Returns true if the key was recognized as a PBR keyword.
bool ApplyPbrKey(const dfscript::Node& k, StageDef& dst, std::vector<std::string>& warnings)
{
	const std::string kw = ToLower(k.name);

	auto singleText = [&](std::string& val) -> bool {
		if (k.bBlock || k.items.size() != 1 || k.items[0].bVector || k.items[0].text.empty())
		{
			return false;
		}
		val = k.items[0].text;
		return true;
	};

	if (kw == "normal" || kw == "normalmap")
	{
		std::string v;
		if (!singleText(v))
		{
			warnings.push_back("DF3: " + k.Where() + ": '" + k.name + "' expects a texture stem; passed over");
			return true;
		}
		dst.normalKind = NormalMapKind::Normal;
		dst.normalMap = std::move(v);
		return true;
	}
	if (kw == "normal_height" || kw == "normalheightmap")
	{
		std::string v;
		if (!singleText(v))
		{
			warnings.push_back("DF3: " + k.Where() + ": '" + k.name + "' expects a texture stem; passed over");
			return true;
		}
		dst.normalKind = NormalMapKind::NormalHeight;
		dst.normalMap = std::move(v);
		return true;
	}
	if (kw == "orm" || kw == "ormmap" || kw == "orms" || kw == "ormsmap" ||
		kw == "rmo" || kw == "rmomap" || kw == "rmos" || kw == "rmosmap" ||
		kw == "moxr" || kw == "moxrmap" || kw == "mosr" || kw == "mosrmap")
	{
		std::string v;
		if (!singleText(v))
		{
			warnings.push_back("DF3: " + k.Where() + ": '" + k.name + "' expects a texture stem; passed over");
			return true;
		}
		if (kw == "orm" || kw == "ormmap") dst.physicalKind = PhysicalMapKind::Orm;
		else if (kw == "orms" || kw == "ormsmap") dst.physicalKind = PhysicalMapKind::Orms;
		else if (kw == "rmo" || kw == "rmomap") dst.physicalKind = PhysicalMapKind::Rmo;
		else if (kw == "rmos" || kw == "rmosmap") dst.physicalKind = PhysicalMapKind::Rmos;
		else if (kw == "moxr" || kw == "moxrmap") dst.physicalKind = PhysicalMapKind::Moxr;
		else dst.physicalKind = PhysicalMapKind::Mosr;
		dst.physicalMap = std::move(v);
		return true;
	}
	if (kw == "normal_scale" || kw == "normalscale")
	{
		std::vector<float> vals;
		if (!ParseFloatList(k, vals) || vals.empty() || vals.size() > 3)
		{
			warnings.push_back("DF3: " + k.Where() + ": invalid '" + k.name + "'; passed over");
			return true;
		}
		dst.hasNormalScale = true;
		dst.normalScaleCount = static_cast<int>(vals.size());
		dst.normalScale[0] = vals[0];
		dst.normalScale[1] = (vals.size() >= 2) ? vals[1] : vals[0];
		dst.normalScale[2] = (vals.size() >= 3) ? vals[2] : 0.0f;
		return true;
	}
	if (kw == "roughness")
	{
		float f = 0.0f;
		if (!ParseFloatNode(k, f))
		{
			warnings.push_back("DF3: " + k.Where() + ": invalid 'roughness'; passed over");
			return true;
		}
		dst.hasRoughness = true;
		dst.roughness = f;
		return true;
	}
	if (kw == "gloss")
	{
		float f = 0.0f;
		if (!ParseFloatNode(k, f))
		{
			warnings.push_back("DF3: " + k.Where() + ": invalid 'gloss'; passed over");
			return true;
		}
		dst.hasRoughness = true;
		dst.roughness = 1.0f - f;
		return true;
	}
	if (kw == "parallax_depth" || kw == "parallaxdepth")
	{
		float f = 0.0f;
		if (!ParseFloatNode(k, f))
		{
			warnings.push_back("DF3: " + k.Where() + ": invalid 'parallax_depth'; passed over");
			return true;
		}
		dst.hasParallaxDepth = true;
		dst.parallaxDepth = f;
		return true;
	}
	if (kw == "parallax_bias" || kw == "parallaxbias")
	{
		float f = 0.0f;
		if (!ParseFloatNode(k, f))
		{
			warnings.push_back("DF3: " + k.Where() + ": invalid 'parallax_bias'; passed over");
			return true;
		}
		dst.hasParallaxBias = true;
		dst.parallaxBias = f;
		return true;
	}
	if (kw == "specular_scale" || kw == "specularscale")
	{
		std::vector<float> vals;
		if (!ParseFloatList(k, vals) || vals.size() < 2 || vals.size() > 4)
		{
			warnings.push_back("DF3: " + k.Where() + ": invalid 'specular_scale'; passed over");
			return true;
		}
		dst.hasSpecularScale = true;
		dst.specularScaleCount = static_cast<int>(vals.size());
		for (size_t i = 0; i < vals.size(); ++i)
		{
			dst.specularScale[i] = vals[i];
		}
		return true;
	}
	if (kw == "specular_reflectance" || kw == "specularreflectance")
	{
		float f = 0.0f;
		if (!ParseFloatNode(k, f))
		{
			warnings.push_back("DF3: " + k.Where() + ": invalid 'specular_reflectance'; passed over");
			return true;
		}
		dst.hasSpecularReflectance = true;
		dst.specularReflectance = f;
		return true;
	}
	if (kw == "specular_exponent" || kw == "specularexponent")
	{
		float f = 0.0f;
		if (!ParseFloatNode(k, f))
		{
			warnings.push_back("DF3: " + k.Where() + ": invalid 'specular_exponent'; passed over");
			return true;
		}
		dst.hasSpecularExponent = true;
		dst.specularExponent = f;
		return true;
	}
	return false;
}

bool ParseAlphaTestNode(const dfscript::Node& k, AlphaTest& out, std::vector<std::string>& warnings)
{
	if (k.items.size() != 1 || k.items[0].bVector)
	{
		warnings.push_back("DF3: " + k.Where() + ": invalid 'alphatest'; passed over");
		return false;
	}
	const std::string f = ToLower(k.items[0].text);
	if (f == "gt0") { out = AlphaTest::Gt0; return true; }
	if (f == "lt128") { out = AlphaTest::Lt128; return true; }
	if (f == "ge128") { out = AlphaTest::Ge128; return true; }
	if (f == "ge192") { out = AlphaTest::Ge192; return true; }
	warnings.push_back("DF3: " + k.Where() + ": unknown alphatest '" + k.items[0].text + "'; passed over");
	return false;
}

void ParseStageNode(const dfscript::Node& block, StageDef& st, std::vector<std::string>& warnings)
{
	for (const dfscript::Node& k : block.kids)
	{
		if (k.bBlock)
		{
			warnings.push_back("DF3: " + k.Where() + ": unexpected nested block '" + k.name + "' in stage; passed over");
			continue;
		}
		if (ApplyPbrKey(k, st, warnings))
		{
			continue;
		}
		const std::string kw = ToLower(k.name);

		if (kw == "map")
		{
			if (k.items.size() != 1 || k.items[0].bVector)
			{
				warnings.push_back("DF3: " + k.Where() + ": invalid 'map'; passed over");
				continue;
			}
			const std::string& arg = k.items[0].text;
			const std::string low = ToLower(arg);
			if (low == "$whiteimage")
			{
				st.mapKind = MapKind::WhiteImage;
			}
			else if (low == "$lightmap")
			{
				st.mapKind = MapKind::Lightmap;
			}
			else if (low == "$deluxemap")
			{
				st.mapKind = MapKind::Deluxemap;
			}
			else
			{
				st.mapKind = MapKind::Image;
				st.mapName = arg;
			}
			continue;
		}
		if (kw == "clampmap" || kw == "screenmap" || kw == "videomap")
		{
			if (k.items.size() != 1 || k.items[0].bVector)
			{
				warnings.push_back("DF3: " + k.Where() + ": invalid '" + k.name + "'; passed over");
				continue;
			}
			if (kw == "clampmap") st.mapKind = MapKind::ClampImage;
			else if (kw == "screenmap") st.mapKind = MapKind::ScreenMap;
			else st.mapKind = MapKind::VideoMap;
			st.mapName = k.items[0].text;
			continue;
		}
		if (kw == "animmap" || kw == "clampanimmap" || kw == "oneshotanimmap")
		{
			std::vector<std::string> toks;
			for (const dfscript::Item& it : k.items)
			{
				if (!it.bVector)
				{
					auto w = SplitWords(it.text);
					toks.insert(toks.end(), w.begin(), w.end());
				}
			}
			float fps = 0.0f;
			if (toks.size() < 2 || !ParseFloatStr(toks[0], fps))
			{
				warnings.push_back("DF3: " + k.Where() + ": invalid '" + k.name + "'; passed over");
				continue;
			}
			if (kw == "clampanimmap") st.mapKind = MapKind::ClampAnimMap;
			else if (kw == "oneshotanimmap") st.mapKind = MapKind::OneShotAnimMap;
			else st.mapKind = MapKind::AnimMap;
			st.animFps = fps;
			st.animFrames.assign(toks.begin() + 1, toks.end());
			continue;
		}
		if (kw == "blend" || kw == "blendfunc")
		{
			std::vector<std::string> toks;
			for (const dfscript::Item& it : k.items)
			{
				if (!it.bVector)
				{
					auto w = SplitWords(it.text);
					toks.insert(toks.end(), w.begin(), w.end());
				}
			}
			if (toks.size() == 1)
			{
				const std::string m = ToLower(toks[0]);
				if (m == "add")
				{
					st.hasBlend = true;
					st.blendSrc = "GL_ONE";
					st.blendDst = "GL_ONE";
				}
				else if (m == "filter")
				{
					st.hasBlend = true;
					st.blendSrc = "GL_DST_COLOR";
					st.blendDst = "GL_ZERO";
				}
				else if (m == "blend")
				{
					st.hasBlend = true;
					st.blendSrc = "GL_SRC_ALPHA";
					st.blendDst = "GL_ONE_MINUS_SRC_ALPHA";
				}
				else
				{
					warnings.push_back("DF3: " + k.Where() + ": unknown blend '" + toks[0] + "'; passed over");
				}
			}
			else if (toks.size() >= 2)
			{
				st.hasBlend = true;
				st.blendSrc = NormalizeGlFactor(toks[0]);
				st.blendDst = NormalizeGlFactor(toks[1]);
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ": 'blend' missing factors; passed over");
			}
			continue;
		}
		if (kw == "rgb" || kw == "rgbgen")
		{
			if (k.items.empty() || k.items[0].bVector)
			{
				warnings.push_back("DF3: " + k.Where() + ": invalid 'rgb'; passed over");
				continue;
			}
			const auto w = SplitWords(k.items[0].text);
			if (w.empty())
			{
				continue;
			}
			const std::string mode = ToLower(w[0]);
			if (mode == "identity") st.rgbGen = RgbGen::Identity;
			else if (mode == "identitylighting") st.rgbGen = RgbGen::IdentityLighting;
			else if (mode == "entity") st.rgbGen = RgbGen::Entity;
			else if (mode == "oneminusentity") st.rgbGen = RgbGen::OneMinusEntity;
			else if (mode == "vertex") st.rgbGen = RgbGen::Vertex;
			else if (mode == "exactvertex") st.rgbGen = RgbGen::ExactVertex;
			else if (mode == "oneminusvertex") st.rgbGen = RgbGen::OneMinusVertex;
			else if (mode == "lightingdiffuse") st.rgbGen = RgbGen::LightingDiffuse;
			else if (mode == "lightingdiffuseentity") st.rgbGen = RgbGen::LightingDiffuseEntity;
			else if (mode == "wave")
			{
				if (ParseWaveFromWords(w, 1, st.rgbWave))
				{
					st.rgbGen = RgbGen::Wave;
				}
				else
				{
					warnings.push_back("DF3: " + k.Where() + ": invalid 'rgb: wave'; passed over");
				}
			}
			else if (mode == "const")
			{
				float col[3] = {1.0f, 1.0f, 1.0f};
				bool ok = false;
				if (k.items.size() >= 2 && ParseVec3Item(k.items[1], col))
				{
					ok = true;
				}
				else if (w.size() >= 4 && ParseFloatStr(w[1], col[0]) && ParseFloatStr(w[2], col[1]) && ParseFloatStr(w[3], col[2]))
				{
					ok = true;
				}
				if (ok)
				{
					st.rgbGen = RgbGen::Const;
					st.rgbConst[0] = col[0];
					st.rgbConst[1] = col[1];
					st.rgbConst[2] = col[2];
				}
				else
				{
					warnings.push_back("DF3: " + k.Where() + ": invalid 'rgb: const'; passed over");
				}
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ": unknown rgb mode '" + w[0] + "'; passed over");
			}
			continue;
		}
		if (kw == "alpha" || kw == "alphagen")
		{
			if (k.items.empty() || k.items[0].bVector)
			{
				warnings.push_back("DF3: " + k.Where() + ": invalid 'alpha'; passed over");
				continue;
			}
			const auto w = SplitWords(k.items[0].text);
			if (w.empty())
			{
				continue;
			}
			const std::string mode = ToLower(w[0]);
			if (mode == "identity") st.alphaGen = AlphaGen::Identity;
			else if (mode == "entity") st.alphaGen = AlphaGen::Entity;
			else if (mode == "oneminusentity") st.alphaGen = AlphaGen::OneMinusEntity;
			else if (mode == "vertex") st.alphaGen = AlphaGen::Vertex;
			else if (mode == "oneminusvertex") st.alphaGen = AlphaGen::OneMinusVertex;
			else if (mode == "lightingspecular") st.alphaGen = AlphaGen::LightingSpecular;
			else if (mode == "dot" || mode == "oneminusdot")
			{
				st.alphaGen = (mode == "dot") ? AlphaGen::Dot : AlphaGen::OneMinusDot;
				st.alphaMin = 0.0f;
				st.alphaMax = 1.0f;
				if (w.size() >= 2)
					ParseFloatStr(w[1], st.alphaMin);
				if (w.size() >= 3)
					ParseFloatStr(w[2], st.alphaMax);
			}
			else if (mode == "portal")
			{
				st.alphaGen = AlphaGen::Portal;
				float pr = 256.0f;
				if (w.size() >= 2 && ParseFloatStr(w[1], pr))
				{
					st.hasPortalRange = true;
					st.portalRange = pr;
				}
			}
			else if (mode == "const")
			{
				float a = 1.0f;
				if (w.size() >= 2 && ParseFloatStr(w[1], a))
				{
					st.alphaGen = AlphaGen::Const;
					st.alphaConst = a;
				}
				else
				{
					warnings.push_back("DF3: " + k.Where() + ": invalid 'alpha: const'; passed over");
				}
			}
			else if (mode == "wave")
			{
				if (ParseWaveFromWords(w, 1, st.alphaWave))
				{
					st.alphaGen = AlphaGen::Wave;
				}
				else
				{
					warnings.push_back("DF3: " + k.Where() + ": invalid 'alpha: wave'; passed over");
				}
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ": unknown alpha mode '" + w[0] + "'; passed over");
			}
			continue;
		}
		if (kw == "alphatest" || kw == "alphafunc")
		{
			ParseAlphaTestNode(k, st.alphaTest, warnings);
			continue;
		}
		if (kw == "tcgen" || kw == "texgen")
		{
			if (k.items.empty() || k.items[0].bVector)
			{
				warnings.push_back("DF3: " + k.Where() + ": invalid 'tcgen'; passed over");
				continue;
			}
			const auto w = SplitWords(k.items[0].text);
			const std::string mode = w.empty() ? std::string() : ToLower(w[0]);
			if (mode == "environment") st.tcGen = TcGen::Environment;
			else if (mode == "lightmap") st.tcGen = TcGen::Lightmap;
			else if (mode == "texture" || mode == "base") st.tcGen = TcGen::Texture;
			else if (mode == "uv2") st.tcGen = TcGen::Uv2;
			else if (mode == "vector")
			{
				if (k.items.size() >= 3 && ParseVec3Item(k.items[1], st.tcGenVectors[0]) &&
					ParseVec3Item(k.items[2], st.tcGenVectors[1]))
				{
					st.tcGen = TcGen::Vector;
				}
				else
				{
					warnings.push_back("DF3: " + k.Where() + ": invalid 'tcgen: vector'; passed over");
				}
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ": unknown tcgen '" + k.items[0].text + "'; passed over");
			}
			continue;
		}
		if (kw == "tcmod")
		{
			for (const dfscript::Item& it : k.items)
			{
				if (!it.bVector && !it.text.empty())
				{
					st.tcMods.push_back(it.text);
				}
			}
			continue;
		}
		if (kw == "depthwrite")
		{
			bool b = true;
			if (!ParseBoolItem(k, b))
			{
				warnings.push_back("DF3: " + k.Where() + ": invalid 'depthwrite'; passed over");
				continue;
			}
			st.depthWrite = b;
			st.depthWriteExplicit = true;
			continue;
		}
		if (kw == "depthfunc")
		{
			if (k.items.size() != 1 || k.items[0].bVector)
			{
				warnings.push_back("DF3: " + k.Where() + ": invalid 'depthfunc'; passed over");
				continue;
			}
			const std::string f = ToLower(k.items[0].text);
			if (f == "lequal") st.depthFunc = DepthFunc::Lequal;
			else if (f == "equal") st.depthFunc = DepthFunc::Equal;
			else if (f == "disable") st.depthFunc = DepthFunc::Disable;
			else warnings.push_back("DF3: " + k.Where() + ": unknown depthfunc '" + k.items[0].text + "'; passed over");
			continue;
		}
		if (kw == "detail")
		{
			bool b = false;
			if (ParseBoolItem(k, b)) st.isDetail = b;
			continue;
		}
		if (kw == "glow")
		{
			bool b = false;
			if (ParseBoolItem(k, b)) st.glow = b;
			continue;
		}
		if (kw == "surfacesprites")
		{
			if (k.items.size() == 1 && !k.items[0].bVector)
			{
				st.surfaceSprites = k.items[0].text;
			}
			continue;
		}
		if (StartsWith(kw, "ss"))
		{
			std::string val;
			if (k.items.size() == 1 && !k.items[0].bVector)
			{
				// Flag-only ss options like ssfaceup/sshangdown/ssfxweather are written as `yes` in v2.
				const std::string low = ToLower(k.items[0].text);
				if (low == "no" || low == "false")
				{
					continue;
				}
				val = (low == "yes" || low == "true") ? std::string() : k.items[0].text;
			}
			st.ssOptions.emplace_back(k.name, std::move(val));
			continue;
		}

		warnings.push_back("DF3: " + k.Where() + ", '" + k.name + "' is not a stage word this engine knows; passed over");
	}
}

void ParseMaterialNode(const dfscript::Node& mat, MaterialDef& out, std::vector<std::string>& warnings)
{
	out = MaterialDef{};
	out.isEmpty = mat.kids.empty();

	// Pre-scan liquid kind (explicit `liquid:` wins over `surface: water|slime|lava`).
	LiquidKind inferredLiquid = LiquidKind::None;
	LiquidKind explicitLiquid = LiquidKind::None;
	bool hasExplicitLiquid = false;
	bool hasLiquidOverride = false;
	bool hasSurfaceTrans = false;

	for (const dfscript::Node& k : mat.kids)
	{
		if (k.bBlock)
		{
			continue;
		}
		const std::string kw = ToLower(k.name);
		if ((kw == "liquid" || kw == "df3liquid") && k.items.size() == 1 && !k.items[0].bVector)
		{
			LiquidKind lk = LiquidKind::None;
			if (ParseLiquidKind(k.items[0].text, lk))
			{
				explicitLiquid = lk;
				hasExplicitLiquid = true;
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ", unknown liquid kind '" + k.items[0].text + "'");
			}
		}
		else if (kw == "surface" || kw == "surfaceparm")
		{
			for (const dfscript::Item& it : k.items)
			{
				if (it.bVector)
				{
					continue;
				}
				const std::string sp = ToLower(it.text);
				if (sp == "lava")
					inferredLiquid = LiquidKind::Lava;
				else if (sp == "slime" && inferredLiquid != LiquidKind::Lava)
					inferredLiquid = LiquidKind::Slime;
				else if (sp == "water" && inferredLiquid == LiquidKind::None)
					inferredLiquid = LiquidKind::Water;
			}
		}
		else if (StartsWith(kw, "liquid_"))
		{
			hasLiquidOverride = true;
		}
	}

	const LiquidKind baseLiquid = hasExplicitLiquid ? explicitLiquid : inferredLiquid;
	if (hasExplicitLiquid || inferredLiquid != LiquidKind::None || hasLiquidOverride)
	{
		out.hasLiquid = true;
		out.liquid = DefaultLiquidParams(baseLiquid);
		out.liquid.kindExplicit = hasExplicitLiquid;
	}

	out.glass = DefaultGlassParams();
	out.sss = DefaultSssParams();

	for (const dfscript::Node& k : mat.kids)
	{
		if (k.bBlock)
		{
			if (IsStageBlockName(k.name))
			{
				StageDef st;
				ParseStageNode(k, st, warnings);
				out.stages.push_back(std::move(st));
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ", unknown block '" + k.name + "' in material; passed over");
			}
			continue;
		}

		const std::string kw = ToLower(k.name);

		if (kw == "translucent")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b)
			{
				out.translucent = true;
				out.hasTopLevelVisual = true;
			}
			continue;
		}
		if (kw == "alphatest" || kw == "alphafunc")
		{
			if (ParseAlphaTestNode(k, out.topLevelPbr.alphaTest, warnings))
			{
				out.hasTopLevelVisual = true;
			}
			continue;
		}
		if (kw == "flat")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b)
			{
				out.flat = true;
				out.hasTopLevelVisual = true;
			}
			continue;
		}
		if (kw == "rate" || kw == "lightcolor" || kw == "tesssize" || kw == "light")
		{
			continue;
		}
		if (kw == "albedo" || kw == "map")
		{
			if (k.items.size() == 1 && !k.items[0].bVector)
			{
				out.albedo = k.items[0].text;
				out.hasTopLevelVisual = true;
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ", '" + k.name + "' is missing its texture stem; passed over");
			}
			continue;
		}
		if (kw == "emissive")
		{
			if (k.items.size() == 1 && !k.items[0].bVector && !k.items[0].text.empty())
			{
				out.emissive = k.items[0].text;
				out.hasEmissive = true;
				out.hasTopLevelVisual = true;
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ", 'emissive' is missing its texture stem; passed over");
			}
			continue;
		}
		if (kw == "emissive_scale" || kw == "emissivescale")
		{
			float s = 1.0f;
			float v3[3] = {1.0f, 1.0f, 1.0f};
			if (k.items.size() == 1 && ParseVec3Item(k.items[0], v3))
			{
				out.emissiveScale[0] = std::max(0.0f, v3[0]);
				out.emissiveScale[1] = std::max(0.0f, v3[1]);
				out.emissiveScale[2] = std::max(0.0f, v3[2]);
			}
			else if (ParseFloatNode(k, s))
			{
				const float cs = std::max(0.0f, s);
				out.emissiveScale[0] = cs;
				out.emissiveScale[1] = cs;
				out.emissiveScale[2] = cs;
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ", invalid emissive_scale arguments");
			}
			continue;
		}
		if (ApplyPbrKey(k, out.topLevelPbr, warnings))
		{
			out.hasTopLevelPbr = true;
			out.hasTopLevelVisual = true;
			continue;
		}
		if (kw == "surface" || kw == "surfaceparm")
		{
			for (const dfscript::Item& it : k.items)
			{
				if (!it.bVector && !it.text.empty())
				{
					if (ToLower(it.text) == "trans")
					{
						hasSurfaceTrans = true;
					}
					out.surfaceParms.push_back(it.text);
				}
			}
			continue;
		}
		if (kw == "cull")
		{
			if (k.items.size() == 1 && !k.items[0].bVector)
			{
				out.hasCull = true;
				const std::string arg = ToLower(k.items[0].text);
				if (arg == "none" || arg == "disable" || arg == "twosided")
					out.cull = CullMode::None;
				else if (arg == "back" || arg == "backside" || arg == "backsided")
					out.cull = CullMode::Back;
				else
					out.cull = CullMode::Front;
			}
			continue;
		}
		if (kw == "nomip" || kw == "nomipmaps")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b)
			{
				out.noMipMaps = true;
				out.noPicMip = true;
			}
			continue;
		}
		if (kw == "nopicmip")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b) out.noPicMip = true;
			continue;
		}
		if (kw == "polygonoffset")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b) out.polygonOffset = true;
			continue;
		}
		if (kw == "notc")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b) out.noTC = true;
			continue;
		}
		if (kw == "portal")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b) out.portal = true;
			continue;
		}
		if (kw == "entitymergable")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b) out.entityMergable = true;
			continue;
		}
		if (kw == "noglfog")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b) out.noGlFog = true;
			continue;
		}
		if (kw == "clamptime" || kw == "clamp_time")
		{
			float f = 0.0f;
			if (ParseFloatNode(k, f))
			{
				out.hasClampTime = true;
				out.clampTime = f;
			}
			continue;
		}
		if (kw == "sort")
		{
			if (k.items.size() == 1 && !k.items[0].bVector)
			{
				out.sort = k.items[0].text;
			}
			continue;
		}
		if (kw == "material")
		{
			if (k.items.size() == 1 && !k.items[0].bVector)
			{
				out.materialType = k.items[0].text;
			}
			continue;
		}
		if (kw == "surfacelight")
		{
			float f = 0.0f;
			if (ParseFloatNode(k, f))
			{
				out.hasSurfacelight = true;
				out.surfacelight = f;
			}
			continue;
		}
		if (kw == "sun")
		{
			std::vector<float> vals;
			if (ParseFloatList(k, vals) && vals.size() >= 6)
			{
				out.hasSun = true;
				out.sunColor[0] = vals[0];
				out.sunColor[1] = vals[1];
				out.sunColor[2] = vals[2];
				out.sunIntensity = vals[3];
				out.sunDegrees = vals[4];
				out.sunElevation = vals[5];
			}
			continue;
		}
		if (kw == "fogparms")
		{
			float col[3] = {};
			float depth = 0.0f;
			if (k.items.size() >= 2 && ParseVec3Item(k.items[0], col) && !k.items[1].bVector && ParseFloatStr(k.items[1].text, depth))
			{
				out.hasFogParms = true;
				out.fogColor[0] = col[0];
				out.fogColor[1] = col[1];
				out.fogColor[2] = col[2];
				out.fogDepth = depth;
			}
			else
			{
				std::vector<float> vals;
				if (ParseFloatList(k, vals) && vals.size() >= 4)
				{
					out.hasFogParms = true;
					out.fogColor[0] = vals[0];
					out.fogColor[1] = vals[1];
					out.fogColor[2] = vals[2];
					out.fogDepth = vals[3];
				}
			}
			continue;
		}
		if (kw == "sky" || kw == "skyparms")
		{
			if (k.items.size() == 1 && !k.items[0].bVector)
			{
				const auto w = SplitWords(k.items[0].text);
				if (!w.empty())
				{
					out.hasSky = true;
					out.skyOuter = w[0];
					out.skyCloudHeight = 512.0f;
					if (w.size() >= 2 && w[1] != "-")
					{
						float ch = 512.0f;
						if (ParseFloatStr(w[1], ch))
						{
							out.skyCloudHeight = ch;
						}
					}
					out.skyInner = (w.size() >= 3) ? w[2] : "-";
				}
			}
			continue;
		}
		if (kw == "deform" || kw == "deformvertexes")
		{
			for (const dfscript::Item& it : k.items)
			{
				if (!it.bVector && !it.text.empty())
				{
					out.deforms.push_back(it.text);
				}
			}
			continue;
		}
		if (kw == "bake")
		{
			for (const dfscript::Item& it : k.items)
			{
				if (it.bVector || it.text.empty())
				{
					continue;
				}
				out.bakeDirectives.push_back(it.text);
				const auto w = SplitWords(it.text);
				if (w.empty())
				{
					continue;
				}
				const std::string bk = ToLower(w[0]);
				if (bk == "nolightmap")
				{
					out.bakeNoLightmap = true;
				}
				else if (bk == "alphashadow")
				{
					out.bakeAlphaShadow = true;
				}
				else if (bk == "surfacelight" && w.size() >= 2)
				{
					float f = 0.0f;
					if (ParseFloatStr(w[1], f))
					{
						out.hasSurfacelight = true;
						out.surfacelight = f;
					}
				}
				else if (bk == "lightimage" && w.size() >= 2)
				{
					out.bakeLightImage = w[1];
				}
				else if (bk == "material" && w.size() >= 2)
				{
					out.materialType = w[1];
				}
				else if ((bk == "sun" || bk == "sunext") && w.size() >= 7)
				{
					float c0, c1, c2, inten, deg, elev;
					if (ParseFloatStr(w[1], c0) && ParseFloatStr(w[2], c1) && ParseFloatStr(w[3], c2) &&
						ParseFloatStr(w[4], inten) && ParseFloatStr(w[5], deg) && ParseFloatStr(w[6], elev))
					{
						out.hasSun = true;
						out.sunColor[0] = c0;
						out.sunColor[1] = c1;
						out.sunColor[2] = c2;
						out.sunIntensity = inten;
						out.sunDegrees = deg;
						out.sunElevation = elev;
					}
				}
			}
			continue;
		}
		if (kw == "distance_field" || kw == "df3distancefield")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b) out.distanceField = true;
			continue;
		}
		if (kw == "backdrop_cube" || kw == "df3backdropcube")
		{
			if (k.items.size() == 1 && !k.items[0].bVector)
			{
				out.backdropCube = k.items[0].text;
			}
			continue;
		}
		if (kw == "light_volume" || kw == "df3lightvolume")
		{
			bool b = false;
			if (ParseBoolItem(k, b))
			{
				out.lightVolumeOverride = b ? 1 : -1;
			}
			continue;
		}
		if (kw == "liquid" || kw == "df3liquid")
		{
			// Already handled in pre-scan.
			continue;
		}
		if (StartsWith(kw, "liquid_"))
		{
			float f = 0.0f;
			bool matched = true;
			if (kw == "liquid_wave_scale" && ParseFloatNode(k, f)) out.liquid.waveScale = f;
			else if (kw == "liquid_wave_speed" && ParseFloatNode(k, f)) out.liquid.waveSpeed = f;
			else if (kw == "liquid_normal_scale" && ParseFloatNode(k, f)) out.liquid.normalScale = f;
			else if (kw == "liquid_fresnel" && ParseFloatNode(k, f)) out.liquid.fresnel = f;
			else if (kw == "liquid_clarity" && ParseFloatNode(k, f)) out.liquid.clarity = f;
			else if (kw == "liquid_foam" && ParseFloatNode(k, f)) out.liquid.foam = f;
			else if (kw == "liquid_refract" && ParseFloatNode(k, f)) out.liquid.refract = f;
			else if (kw == "liquid_blur" && ParseFloatNode(k, f)) out.liquid.blur = f;
			else if (kw == "liquid_edge_fade" && ParseFloatNode(k, f)) out.liquid.edgeFade = f;
			else if (kw == "liquid_spec_exp" && ParseFloatNode(k, f)) out.liquid.specExp = f;
			else if (kw == "liquid_deep_color" && k.items.size() == 1 && ParseVec3Item(k.items[0], out.liquid.deepColor)) ;
			else if (kw == "liquid_absorb" && k.items.size() == 1 && ParseVec3Item(k.items[0], out.liquid.absorb)) ;
			else if (kw == "liquid_foam_color" && k.items.size() == 1 && ParseVec3Item(k.items[0], out.liquid.foamColor)) ;
			else if (kw == "liquid_emissive" && k.items.size() == 1 && ParseVec3Item(k.items[0], out.liquid.emissive)) ;
			else if (kw == "liquid_emissive_contrast" && ParseFloatNode(k, f)) out.liquid.emissiveContrast = f;
			else
			{
				matched = false;
				warnings.push_back("DF3: " + k.Where() + ", invalid or unknown liquid parameter '" + k.name + "'");
			}
			if (matched)
			{
				out.liquid.hasOverrides = true;
			}
			continue;
		}
		if (kw == "glass")
		{
			bool b = false;
			if (ParseBoolItem(k, b) && b)
			{
				out.hasGlass = true;
				out.translucent = true;
				out.hasTopLevelVisual = true;
			}
			continue;
		}
		if (StartsWith(kw, "glass_"))
		{
			out.hasGlass = true;
			out.translucent = true;
			out.hasTopLevelVisual = true;
			float f = 0.0f;
			if (kw == "glass_ior" && ParseFloatNode(k, f)) out.glass.ior = f;
			else if (kw == "glass_thickness" && ParseFloatNode(k, f)) out.glass.thickness = f;
			else if (kw == "glass_roughness" && ParseFloatNode(k, f)) out.glass.roughness = f;
			else if (kw == "glass_fresnel" && ParseFloatNode(k, f)) out.glass.fresnel = f;
			else if (kw == "glass_opacity" && ParseFloatNode(k, f)) out.glass.opacity = f;
			else if (kw == "glass_specular" && ParseFloatNode(k, f)) out.glass.specular = f;
			else if (kw == "glass_tint" && k.items.size() == 1 && ParseVec3Item(k.items[0], out.glass.tint)) ;
			else
			{
				warnings.push_back("DF3: " + k.Where() + ", invalid or unknown glass parameter '" + k.name + "'");
			}
			continue;
		}
		if (kw == "energy")
		{
			if (k.items.size() == 1 && !k.items[0].bVector)
			{
				EnergyKind ek = EnergyKind::None;
				if (ParseEnergyKind(k.items[0].text, ek) && ek != EnergyKind::None)
				{
					if (!out.hasEnergy)
					{
						out.energy = DefaultEnergyParams(ek);
					}
					else
					{
						out.energy.kind = ek;
					}
					out.hasEnergy = true;
					out.translucent = true;
					out.hasTopLevelVisual = true;
				}
				else if (ek != EnergyKind::None)
				{
					warnings.push_back("DF3: " + k.Where() + ", invalid energy kind '" + k.items[0].text + "'");
				}
			}
			continue;
		}
		if (StartsWith(kw, "energy_"))
		{
			if (!out.hasEnergy)
			{
				out.energy = DefaultEnergyParams(EnergyKind::Forcefield);
			}
			out.hasEnergy = true;
			out.translucent = true;
			out.hasTopLevelVisual = true;
			float f = 0.0f;
			if (kw == "energy_color" && k.items.size() == 1 && ParseVec3Item(k.items[0], out.energy.color)) ;
			else if (kw == "energy_accent" && k.items.size() == 1 && ParseVec3Item(k.items[0], out.energy.accent)) ;
			else if (kw == "energy_scale" && ParseFloatNode(k, f)) out.energy.scale = f;
			else if (kw == "energy_speed" && ParseFloatNode(k, f)) out.energy.speed = f;
			else if (kw == "energy_fresnel" && ParseFloatNode(k, f)) out.energy.fresnel = f;
			else if (kw == "energy_intensity" && ParseFloatNode(k, f)) out.energy.intensity = f;
			else if (kw == "energy_edge" && ParseFloatNode(k, f)) out.energy.edgeFade = f;
			else if (kw == "energy_distortion" && ParseFloatNode(k, f)) out.energy.distortion = f;
			else if (kw == "energy_opacity" && ParseFloatNode(k, f)) out.energy.opacity = f;
			else
			{
				warnings.push_back("DF3: " + k.Where() + ", invalid or unknown energy parameter '" + k.name + "'");
			}
			continue;
		}
		if (kw == "sss")
		{
			if (k.items.size() == 1 && !k.items[0].bVector)
			{
				const std::string arg = ToLower(k.items[0].text);
				float f = 0.0f;
				if (arg == "skin")
				{
					out.hasSss = true;
					out.sss.strength = 0.45f;
					out.sss.color[0] = 0.85f; out.sss.color[1] = 0.26f; out.sss.color[2] = 0.15f;
				}
				else if (arg == "foliage")
				{
					out.hasSss = true;
					out.sss.strength = 0.55f;
					out.sss.color[0] = 0.30f; out.sss.color[1] = 0.62f; out.sss.color[2] = 0.14f;
				}
				else if (arg == "yes" || arg == "true")
				{
					out.hasSss = true;
					out.sss.strength = 0.45f;
				}
				else if (ParseFloatStr(k.items[0].text, f))
				{
					out.hasSss = true;
					out.sss.strength = f;
				}
				else
				{
					warnings.push_back("DF3: " + k.Where() + ", invalid sss argument '" + k.items[0].text + "'");
				}
			}
			continue;
		}
		if (kw == "sss_color")
		{
			if (k.items.size() == 1 && ParseVec3Item(k.items[0], out.sss.color))
			{
				out.hasSss = true;
				if (out.sss.strength <= 0.0f)
				{
					out.sss.strength = 0.45f;
				}
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ", invalid sss_color arguments");
			}
			continue;
		}
		if (kw == "macro_variation")
		{
			float strength = 0.0f;
			float scaleM = out.macroVariation.scaleMeters;
			bool ok = false;
			if (k.items.size() == 1)
			{
				const dfscript::Item& it = k.items[0];
				if (it.bVector)
				{
					if (it.vec.size() == 2 && ParseFloatStr(it.vec[0], strength) && ParseFloatStr(it.vec[1], scaleM))
					{
						ok = true;
					}
					else if (it.vec.size() == 1 && ParseFloatStr(it.vec[0], strength))
					{
						ok = true;
					}
				}
				else
				{
					const auto w = SplitWords(it.text);
					if (w.size() == 1 && ParseFloatStr(w[0], strength))
					{
						ok = true;
					}
					else if (w.size() == 2 && ParseFloatStr(w[0], strength) && ParseFloatStr(w[1], scaleM))
					{
						ok = true;
					}
				}
			}
			else if (k.items.size() == 2 && !k.items[0].bVector && !k.items[1].bVector &&
				ParseFloatStr(k.items[0].text, strength) && ParseFloatStr(k.items[1].text, scaleM))
			{
				ok = true;
			}
			if (ok)
			{
				out.hasMacroVariation = true;
				out.macroVariation.strength = std::clamp(strength, 0.0f, 1.0f);
				out.macroVariation.scaleMeters = std::clamp(scaleM, 1.0f, 256.0f);
			}
			else
			{
				warnings.push_back("DF3: " + k.Where() + ", invalid macro_variation arguments");
			}
			continue;
		}

		// Unknown top-level directive: forward-compatible skip with warning (FMT-MIDDLE).
		warnings.push_back("DF3: " + k.Where() + ", '" + k.name + "' is not a word this engine knows; passed over");
	}

	if (out.hasGlass || out.hasEnergy)
	{
		if (!hasSurfaceTrans)
		{
			out.surfaceParms.push_back("trans");
		}
		if (!out.hasCull)
		{
			out.hasCull = true;
			out.cull = CullMode::None;
		}
		out.bakeNoLightmap = true;
	}

	if (!out.stages.empty() && out.hasTopLevelPbr)
	{
		warnings.push_back("DF3: '" + mat.file + "' has both top-level PBR fields and explicit stage blocks; top-level PBR fields ignored");
	}
}

} // namespace

bool Load(
	std::string_view text,
	std::string_view path,
	const dfscript::ReadFn& read,
	MaterialDef& out,
	std::vector<std::string>& warnings,
	std::string& err)
{
	out = MaterialDef{};
	warnings.clear();
	err.clear();

	const std::string pathStr(path);
	dfscript::File file;
	if (!dfscript::Parse(text.data(), text.size(), pathStr, file, err))
	{
		return false;
	}
	if (file.version != kDfmVersion || file.kind != dfscript::Kind::Dfm)
	{
		err = pathStr + ":1: expected '@version 2' and '@kind dfm'";
		return false;
	}

	const dfscript::Node* matNode = nullptr;
	dfscript::Doc doc;

	if (!file.includes.empty())
	{
		if (!read)
		{
			err = pathStr + ":" + std::to_string(file.includeLines[0]) + ": @include requires a file reader";
			return false;
		}
		const std::string textCopy(text);
		dfscript::ReadFn wrappedRead = [&](const std::string& reqPath, std::string& outText, std::string& readErr) -> bool {
			if (reqPath == pathStr)
			{
				outText = textCopy;
				return true;
			}
			return read(reqPath, outText, readErr);
		};
		if (!dfscript::Load({pathStr}, wrappedRead, doc, err))
		{
			return false;
		}
		matNode = doc.Section("material");
	}
	else
	{
		if (!dfscript::ResolveExtends(file.sections, err))
		{
			return false;
		}
		for (const dfscript::Node& s : file.sections)
		{
			if (s.name == "material" && s.bBlock)
			{
				matNode = &s;
				break;
			}
		}
	}

	if (!matNode || !matNode->bBlock)
	{
		err = pathStr + ": missing top-level 'material { ... }' block";
		return false;
	}

	ParseMaterialNode(*matNode, out, warnings);
	return true;
}

} // namespace df3::dfm
