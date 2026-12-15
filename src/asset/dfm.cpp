/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "dfm.h"

#include <cctype>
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

std::string_view Trim(std::string_view s)
{
	size_t b = 0;
	while (b < s.size() && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r'))
	{
		++b;
	}
	size_t e = s.size();
	while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r'))
	{
		--e;
	}
	return s.substr(b, e - b);
}

bool StartsWith(std::string_view s, std::string_view prefix)
{
	return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool TokenizeLine(std::string_view line, std::vector<std::string>& tokens, std::string& err)
{
	tokens.clear();
	size_t i = 0;
	const size_t n = line.size();
	while (i < n)
	{
		while (i < n && (line[i] == ' ' || line[i] == '\t'))
		{
			++i;
		}
		if (i >= n)
		{
			break;
		}
		if (line[i] == '"')
		{
			++i;
			std::string tok;
			while (i < n && line[i] != '"')
			{
				tok.push_back(line[i++]);
			}
			if (i >= n || line[i] != '"')
			{
				err = "unterminated quoted string";
				return false;
			}
			++i;
			tokens.push_back(std::move(tok));
		}
		else
		{
			size_t start = i;
			while (i < n && line[i] != ' ' && line[i] != '\t')
			{
				++i;
			}
			tokens.emplace_back(line.substr(start, i - start));
		}
	}
	return true;
}

std::string JoinArgs(const std::vector<std::string>& t, size_t from)
{
	std::string r;
	for (size_t i = from; i < t.size(); ++i)
	{
		if (!r.empty())
		{
			r.push_back(' ');
		}
		r += t[i];
	}
	return r;
}

bool FormatBlend(const std::vector<std::string>& t, std::string& out)
{
	if (t.size() == 2)
	{
		const std::string m = ToLower(t[1]);
		if (m == "add")
		{
			out = "blendFunc GL_ONE GL_ONE";
			return true;
		}
		if (m == "filter")
		{
			out = "blendFunc GL_DST_COLOR GL_ZERO";
			return true;
		}
		if (m == "blend")
		{
			out = "blendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA";
			return true;
		}
		out = "blendFunc " + t[1];
		return true;
	}
	if (t.size() >= 3)
	{
		auto glFactor = [](const std::string& raw) -> std::string {
			const std::string low = ToLower(raw);
			if (StartsWith(low, "gl_"))
			{
				return raw;
			}
			std::string up = "GL_";
			up.reserve(3 + raw.size());
			for (char c : raw)
			{
				up.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(c))));
			}
			return up;
		};
		out = "blendFunc " + glFactor(t[1]) + " " + glFactor(t[2]);
		return true;
	}
	return false;
}

// Explicit PBR stage keywords (MAT-03).
bool LowerPbrDirective(const std::vector<std::string>& t, std::string& out)
{
	const std::string kw = ToLower(t[0]);
	if (kw == "normal" || kw == "normalmap")
	{
		if (t.size() < 2)
			return false;
		out = "normalMap " + t[1];
		return true;
	}
	if (kw == "normal_height" || kw == "normalheightmap")
	{
		if (t.size() < 2)
			return false;
		out = "normalHeightMap " + t[1];
		return true;
	}
	if (kw == "orm" || kw == "ormmap")
	{
		if (t.size() < 2)
			return false;
		out = "ormMap " + t[1];
		return true;
	}
	if (kw == "orms" || kw == "ormsmap")
	{
		if (t.size() < 2)
			return false;
		out = "ormsMap " + t[1];
		return true;
	}
	if (kw == "rmo" || kw == "rmomap")
	{
		if (t.size() < 2)
			return false;
		out = "rmoMap " + t[1];
		return true;
	}
	if (kw == "rmos" || kw == "rmosmap")
	{
		if (t.size() < 2)
			return false;
		out = "rmosMap " + t[1];
		return true;
	}
	if (kw == "moxr" || kw == "moxrmap")
	{
		if (t.size() < 2)
			return false;
		out = "moxrMap " + t[1];
		return true;
	}
	if (kw == "mosr" || kw == "mosrmap")
	{
		if (t.size() < 2)
			return false;
		out = "mosrMap " + t[1];
		return true;
	}
	if (kw == "specular" || kw == "specularmap" || kw == "specmap")
	{
		if (t.size() < 2)
			return false;
		out = "specularMap " + t[1];
		return true;
	}
	if (kw == "normal_scale" || kw == "normalscale")
	{
		if (t.size() < 2)
			return false;
		out = "normalScale " + JoinArgs(t, 1);
		return true;
	}
	if (kw == "specular_scale" || kw == "specularscale")
	{
		if (t.size() < 2)
			return false;
		out = "specularScale " + JoinArgs(t, 1);
		return true;
	}
	if (kw == "roughness")
	{
		if (t.size() < 2)
			return false;
		out = "roughness " + JoinArgs(t, 1);
		return true;
	}
	if (kw == "gloss")
	{
		if (t.size() < 2)
			return false;
		out = "gloss " + JoinArgs(t, 1);
		return true;
	}
	if (kw == "parallax_depth" || kw == "parallaxdepth")
	{
		if (t.size() < 2)
			return false;
		out = "parallaxDepth " + JoinArgs(t, 1);
		return true;
	}
	if (kw == "parallax_bias" || kw == "parallaxbias")
	{
		if (t.size() < 2)
			return false;
		out = "parallaxBias " + JoinArgs(t, 1);
		return true;
	}
	if (kw == "specular_reflectance" || kw == "specularreflectance")
	{
		if (t.size() < 2)
			return false;
		out = "specularReflectance " + JoinArgs(t, 1);
		return true;
	}
	if (kw == "specular_exponent" || kw == "specularexponent")
	{
		if (t.size() < 2)
			return false;
		out = "specularExponent " + JoinArgs(t, 1);
		return true;
	}
	return false;
}

bool IsPbrKeyword(const std::string& kw)
{
	return kw == "normal" || kw == "normalmap"
		|| kw == "normal_height" || kw == "normalheightmap"
		|| kw == "orm" || kw == "ormmap"
		|| kw == "orms" || kw == "ormsmap"
		|| kw == "rmo" || kw == "rmomap"
		|| kw == "rmos" || kw == "rmosmap"
		|| kw == "moxr" || kw == "moxrmap"
		|| kw == "mosr" || kw == "mosrmap"
		|| kw == "specular" || kw == "specularmap" || kw == "specmap"
		|| kw == "normal_scale" || kw == "normalscale"
		|| kw == "specular_scale" || kw == "specularscale"
		|| kw == "roughness" || kw == "gloss"
		|| kw == "parallax_depth" || kw == "parallaxdepth"
		|| kw == "parallax_bias" || kw == "parallaxbias"
		|| kw == "specular_reflectance" || kw == "specularreflectance"
		|| kw == "specular_exponent" || kw == "specularexponent";
}

bool LowerStageDirective(
	const Directive& d,
	std::string_view sourceLabel,
	std::string& outLine,
	std::vector<std::string>& warnings)
{
	const auto& t = d.tokens;
	const std::string kw = ToLower(t[0]);

	if (IsPbrKeyword(kw))
	{
		if (!LowerPbrDirective(t, outLine))
		{
			warnings.push_back(
				"DF3: '" + std::string(sourceLabel) + "' line " + std::to_string(d.line) +
				", '" + kw + "' is missing its argument; passed over");
			return false;
		}
		return true;
	}

	if (kw == "map" || kw == "clampmap" || kw == "screenmap"
		|| kw == "animmap" || kw == "oneshotanimmap" || kw == "clampanimmap"
		|| kw == "videomap" || kw == "tcgen" || kw == "tcmod"
		|| kw == "depthwrite" || kw == "depthfunc" || kw == "detail" || kw == "glow"
		|| kw == "surfacesprites" || StartsWith(kw, "ss"))
	{
		outLine = JoinArgs(t, 0);
		return true;
	}
	if (kw == "blend" || kw == "blendfunc")
	{
		if (!FormatBlend(t, outLine))
		{
			warnings.push_back(
				"DF3: '" + std::string(sourceLabel) + "' line " + std::to_string(d.line) +
				", 'blend' is missing its factors; passed over");
			return false;
		}
		return true;
	}
	if (kw == "rgb" || kw == "rgbgen")
	{
		outLine = "rgbGen " + JoinArgs(t, 1);
		return true;
	}
	if (kw == "alpha" || kw == "alphagen")
	{
		outLine = "alphaGen " + JoinArgs(t, 1);
		return true;
	}
	if (kw == "alphatest" || kw == "alphafunc")
	{
		outLine = "alphaFunc " + JoinArgs(t, 1);
		return true;
	}

	warnings.push_back(
		"DF3: '" + std::string(sourceLabel) + "' line " + std::to_string(d.line) +
		", '" + t[0] + "' is not a stage word this engine knows; passed over");
	return false;
}

} // namespace

std::string SingularDataPath(std::string_view relPath)
{
	std::string s = ToLower(relPath);
	for (char& c : s)
	{
		if (c == '\\')
		{
			c = '/';
		}
	}
	const size_t slash = s.find('/');
	if (slash == std::string::npos)
	{
		return s;
	}
	const std::string_view top(s.data(), slash);
	const std::string_view rest(s.data() + slash, s.size() - slash);

	static constexpr struct
	{
		const char* plural;
		const char* singular;
	} kMap[] = {
		{"models", "model"},
		{"textures", "texture"},
		{"effects", "effect"},
		{"scripts", "script"},
		{"powerups", "powerup"},
		{"sprites", "sprite"},
		{"maps", "level"},
		{"shaders", "material"},
		{"strings", "text"},
		{"strip", "text"},
		{"ext_data", "template"},
		{"sounds", "sound"},
		{"fonts", "font"},
	};

	for (const auto& entry : kMap)
	{
		if (top == entry.plural)
		{
			std::string out(entry.singular);
			out.append(rest);
			return out;
		}
	}
	return s;
}

std::string NormalizeStem(std::string_view path)
{
	std::string s = ToLower(path);
	for (char& c : s)
	{
		if (c == '\\')
		{
			c = '/';
		}
	}
	const size_t slash = s.rfind('/');
	const size_t dot = s.rfind('.');
	if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
	{
		const std::string_view ext(s.data() + dot, s.size() - dot);
		if (ext == ".tga" || ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".ktx2" || ext == ".roq" || ext == ".dfm")
		{
			s.resize(dot);
		}
	}
	return s;
}

std::string MaterialPath(std::string_view materialName)
{
	std::string stem = NormalizeStem(materialName);
	if (stem.empty() || stem[0] == '/' || stem.find("..") != std::string::npos)
	{
		return {};
	}
	for (char c : stem)
	{
		const unsigned char uc = static_cast<unsigned char>(c);
		if (!(std::isalnum(uc) || c == '_' || c == '-' || c == '/' || c == '.' || c == '+'))
		{
			return {};
		}
	}
	return SingularDataPath(stem + ".dfm");
}

bool Parse(std::string_view text, Document& out, std::string& err)
{
	out.body.clear();
	out.stages.clear();
	err.clear();

	size_t pos = 0;
	const size_t n = text.size();
	int lineNo = 0;
	bool sawVersion = false;
	bool sawKind = false;
	bool inStage = false;

	auto nextLine = [&](std::string_view& line) -> bool {
		if (pos >= n)
		{
			return false;
		}
		const size_t start = pos;
		while (pos < n && text[pos] != '\n')
		{
			++pos;
		}
		line = text.substr(start, pos - start);
		if (pos < n && text[pos] == '\n')
		{
			++pos;
		}
		++lineNo;
		return true;
	};

	std::string_view raw;
	while (nextLine(raw))
	{
		const std::string_view trimmed = Trim(raw);

		// Strict 2-line header check (DF2 FMT-155 contract):
		// line 1 MUST be "@version 1", line 2 MUST be "@kind dfm".
		if (lineNo == 1)
		{
			if (trimmed != kHeaderVersionLine)
			{
				err = "line 1: expected '" + std::string(kHeaderVersionLine) + "', got '" +
					std::string(trimmed) + "'";
				return false;
			}
			sawVersion = true;
			continue;
		}
		if (lineNo == 2)
		{
			if (trimmed != kHeaderKindLine)
			{
				err = "line 2: expected '" + std::string(kHeaderKindLine) + "', got '" +
					std::string(trimmed) + "'";
				return false;
			}
			sawKind = true;
			continue;
		}

		if (trimmed.empty() || trimmed[0] == '#')
		{
			continue;
		}

		std::vector<std::string> tokens;
		std::string tokErr;
		if (!TokenizeLine(trimmed, tokens, tokErr))
		{
			err = "line " + std::to_string(lineNo) + ": " + tokErr;
			return false;
		}
		if (tokens.empty())
		{
			continue;
		}

		const std::string kw = ToLower(tokens[0]);
		if (kw == "stage")
		{
			if (tokens.size() != 1)
			{
				err = "line " + std::to_string(lineNo) + ": 'stage' takes no arguments";
				return false;
			}
			if (inStage)
			{
				err = "line " + std::to_string(lineNo) + ": nested 'stage' inside an open stage";
				return false;
			}
			Stage st;
			st.startLine = lineNo;
			out.stages.push_back(std::move(st));
			inStage = true;
			continue;
		}
		if (kw == "end")
		{
			if (tokens.size() != 1)
			{
				err = "line " + std::to_string(lineNo) + ": 'end' takes no arguments";
				return false;
			}
			if (!inStage)
			{
				err = "line " + std::to_string(lineNo) + ": 'end' without matching 'stage'";
				return false;
			}
			inStage = false;
			continue;
		}

		Directive d;
		d.line = lineNo;
		d.tokens = std::move(tokens);
		if (inStage)
		{
			out.stages.back().directives.push_back(std::move(d));
		}
		else
		{
			out.body.push_back(std::move(d));
		}
	}

	if (!sawVersion || !sawKind)
	{
		err = "missing required 2-line header ('@version 1' and '@kind dfm')";
		return false;
	}
	if (inStage)
	{
		err = "unclosed 'stage' block starting at line " + std::to_string(out.stages.back().startLine);
		return false;
	}
	return true;
}

bool ToShaderBody(
	const Document& doc,
	std::string_view materialName,
	std::string_view sourceLabel,
	DefaultLighting lighting,
	std::string& outBody,
	std::vector<std::string>& warnings,
	std::string& err)
{
	outBody = "{\n";
	warnings.clear();
	err.clear();

	bool isTranslucent = false;
	bool isFlat = false;
	bool isGlass = false;
	bool hasSurfaceTrans = false;
	bool hasCull = false;
	bool hasNoLightmap = false;
	bool hasTopLevelVisual = false;
	std::string topLevelAlbedo;
	std::vector<std::string> topLevelPbrLines;

	for (const Directive& d : doc.body)
	{
		const auto& t = d.tokens;
		const std::string kw = ToLower(t[0]);

		// DF1/DF2 common words (FMT-MIDDLE)
		if (kw == "translucent")
		{
			isTranslucent = true;
			hasTopLevelVisual = true;
			continue;
		}
		if (kw == "flat")
		{
			isFlat = true;
			hasTopLevelVisual = true;
			continue;
		}
		if (kw == "rate")
		{
			// DF1 animated cel FPS; accepted silently per FMT-MIDDLE.
			continue;
		}

		// Top-level simple PBR material shorthand (MAT-03)
		if (kw == "albedo" || kw == "map")
		{
			if (t.size() < 2)
			{
				warnings.push_back(
					"DF3: '" + std::string(sourceLabel) + "' line " + std::to_string(d.line) +
					", '" + kw + "' is missing its texture stem; passed over");
				continue;
			}
			topLevelAlbedo = t[1];
			hasTopLevelVisual = true;
			continue;
		}
		if (IsPbrKeyword(kw))
		{
			std::string pbrLine;
			if (!LowerPbrDirective(t, pbrLine))
			{
				warnings.push_back(
					"DF3: '" + std::string(sourceLabel) + "' line " + std::to_string(d.line) +
					", '" + kw + "' is missing its argument; passed over");
				continue;
			}
			topLevelPbrLines.push_back(std::move(pbrLine));
			hasTopLevelVisual = true;
			continue;
		}

		// DF3 shader-level directives
		if (kw == "surface" || kw == "surfaceparm")
		{
			if (t.size() >= 2)
			{
				if (ToLower(t[1]) == "trans")
				{
					hasSurfaceTrans = true;
				}
				outBody += "surfaceparm " + JoinArgs(t, 1) + "\n";
			}
			continue;
		}
		if (kw == "cull")
		{
			hasCull = true;
			if (t.size() >= 2)
			{
				const std::string arg = ToLower(t[1]);
				if (arg == "none" || arg == "disable" || arg == "twosided")
				{
					outBody += "cull disable\n";
				}
				else
				{
					outBody += "cull " + t[1] + "\n";
				}
			}
			continue;
		}
		if (kw == "nomip" || kw == "nomipmaps")
		{
			outBody += "nomipmaps\n";
			continue;
		}
		if (kw == "nopicmip" || kw == "polygonoffset" || kw == "portal" || kw == "notc"
			|| kw == "sort" || kw == "fogparms" || kw == "sun" || kw == "lightcolor"
			|| kw == "material" || kw == "surfacelight")
		{
			outBody += JoinArgs(t, 0) + "\n";
			continue;
		}
		if (kw == "deform" || kw == "deformvertexes")
		{
			outBody += "deformVertexes " + JoinArgs(t, 1) + "\n";
			continue;
		}
		if (kw == "sky" || kw == "skyparms")
		{
			outBody += "skyParms " + JoinArgs(t, 1) + "\n";
			continue;
		}
		if (kw == "bake")
		{
			if (t.size() >= 2)
			{
				if (ToLower(t[1]) == "nolightmap")
				{
					hasNoLightmap = true;
				}
				outBody += "q3map_" + t[1];
				if (t.size() > 2)
				{
					outBody += " " + JoinArgs(t, 2);
				}
				outBody += "\n";
			}
			continue;
		}
		if (kw == "distance_field" || kw == "df3distancefield")
		{
			outBody += "df3DistanceField\n";
			continue;
		}
		if (kw == "backdrop_cube" || kw == "df3backdropcube")
		{
			if (t.size() >= 2)
			{
				outBody += "df3BackdropCube " + JoinArgs(t, 1) + "\n";
			}
			continue;
		}
		if (kw == "liquid" || kw == "df3liquid")
		{
			outBody += "df3Liquid";
			if (t.size() > 1)
			{
				outBody += " " + JoinArgs(t, 1);
			}
			outBody += "\n";
			continue;
		}
		// Typed liquid_* parameters are read directly from Document via ExtractLiquidParams (VOL-05).
		if (kw.rfind("liquid_", 0) == 0)
		{
			continue;
		}
		// Typed glass / glass_* parameters are read directly via ExtractGlassParams (PBR-60).
		if (kw == "glass" || kw.rfind("glass_", 0) == 0)
		{
			isGlass = true;
			isTranslucent = true;
			hasTopLevelVisual = true;
			continue;
		}
		// Typed per-pixel SSS parameters are read directly via ExtractSssParams (PBR-12).
		if (kw == "sss" || kw == "sss_color")
		{
			continue;
		}
		if (kw == "light_volume" || kw == "df3lightvolume")
		{
			outBody += "df3LightVolume";
			if (t.size() > 1)
			{
				outBody += " " + JoinArgs(t, 1);
			}
			outBody += "\n";
			continue;
		}

		// Unknown top-level directive: forward-compatible skip with warning (FMT-MIDDLE).
		warnings.push_back(
			"DF3: '" + std::string(sourceLabel) + "' line " + std::to_string(d.line) +
			", '" + t[0] + "' is not a word this engine knows; passed over");
	}

	if (isGlass)
	{
		if (!hasSurfaceTrans)
		{
			outBody += "surfaceparm trans\n";
		}
		if (!hasCull)
		{
			outBody += "cull disable\n";
		}
		if (!hasNoLightmap)
		{
			outBody += "q3map_nolightmap\n";
		}
	}

	if (!doc.stages.empty())
	{
		if (!topLevelPbrLines.empty())
		{
			warnings.push_back(
				"DF3: '" + std::string(sourceLabel) +
				"' has both top-level PBR fields and explicit stage blocks; top-level PBR fields ignored");
		}
		for (const Stage& st : doc.stages)
		{
			outBody += "{\n";
			for (const Directive& d : st.directives)
			{
				std::string line;
				if (LowerStageDirective(d, sourceLabel, line, warnings))
				{
					outBody += "\t" + line + "\n";
				}
			}
			outBody += "}\n";
		}
	}
	else if (hasTopLevelVisual || doc.body.empty())
	{
		// Simple single-stage material (flat, glass, translucent, or explicit top-level PBR).
		const std::string albedo = !topLevelAlbedo.empty()
			? topLevelAlbedo
			: ((isFlat || isGlass) ? "$whiteimage" : NormalizeStem(materialName));

		auto appendPbr = [&]() {
			for (const std::string& pbrLine : topLevelPbrLines)
			{
				outBody += "\t" + pbrLine + "\n";
			}
		};

		if (lighting == DefaultLighting::Ui2D)
		{
			outBody += "{\n";
			outBody += "\tmap " + albedo + "\n";
			outBody += "\tblendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA\n";
			outBody += "\trgbGen vertex\n";
			outBody += "\talphaGen vertex\n";
			appendPbr();
			outBody += "}\n";
		}
		else if (isTranslucent)
		{
			outBody += "{\n";
			outBody += "\tmap " + albedo + "\n";
			outBody += "\tblendFunc GL_SRC_ALPHA GL_ONE_MINUS_SRC_ALPHA\n";
			if (lighting == DefaultLighting::Diffuse)
			{
				outBody += "\trgbGen lightingDiffuse\n";
			}
			else if (lighting == DefaultLighting::Vertex)
			{
				outBody += "\trgbGen exactVertex\n";
			}
			else
			{
				outBody += "\trgbGen identity\n";
			}
			appendPbr();
			outBody += "}\n";
		}
		else if (lighting == DefaultLighting::Lightmap)
		{
			outBody += "{\n";
			outBody += "\tmap $lightmap\n";
			outBody += "\trgbGen identity\n";
			outBody += "}\n";
			outBody += "{\n";
			outBody += "\tmap " + albedo + "\n";
			outBody += "\tblendFunc GL_DST_COLOR GL_ZERO\n";
			outBody += "\trgbGen identity\n";
			appendPbr();
			outBody += "}\n";
		}
		else if (lighting == DefaultLighting::WhiteImage)
		{
			outBody += "{\n";
			outBody += "\tmap $whiteimage\n";
			outBody += "\trgbGen identityLighting\n";
			outBody += "}\n";
			outBody += "{\n";
			outBody += "\tmap " + albedo + "\n";
			outBody += "\tblendFunc GL_DST_COLOR GL_ZERO\n";
			outBody += "\trgbGen identity\n";
			appendPbr();
			outBody += "}\n";
		}
		else if (lighting == DefaultLighting::Vertex)
		{
			outBody += "{\n";
			outBody += "\tmap " + albedo + "\n";
			outBody += "\trgbGen exactVertex\n";
			appendPbr();
			outBody += "}\n";
		}
		else
		{
			outBody += "{\n";
			outBody += "\tmap " + albedo + "\n";
			outBody += "\trgbGen lightingDiffuse\n";
			appendPbr();
			outBody += "}\n";
		}
	}

	outBody += "}\n";
	return true;
}

LiquidParams DefaultLiquidParams(LiquidKind kind)
{
	LiquidParams p = {};
	p.kind = kind;
	p.waveScale = 96.0f;
	p.waveSpeed = 1.0f;
	p.normalScale = 1.0f;
	p.fresnel = 1.0f;
	p.clarity = 192.0f;
	p.foam = 24.0f;
	p.refract = 24.0f;
	p.blur = 40.0f;
	p.edgeFade = 12.0f;
	p.specExp = 320.0f;
	p.deepColor[0] = 0.02f; p.deepColor[1] = 0.09f; p.deepColor[2] = 0.14f;
	p.absorb[0] = 3.0f;     p.absorb[1] = 1.2f;     p.absorb[2] = 0.7f;
	p.foamColor[0] = 0.92f; p.foamColor[1] = 0.95f; p.foamColor[2] = 0.98f;
	switch (kind)
	{
		case LiquidKind::Water:
			p.waveScale = 96.0f;
			p.waveSpeed = 1.0f;
			p.normalScale = 1.0f;
			p.fresnel = 1.0f;
			p.clarity = 192.0f;
			p.foam = 24.0f;
			p.refract = 24.0f;
			p.blur = 40.0f;
			p.edgeFade = 12.0f;
			p.specExp = 320.0f;
			p.deepColor[0] = 0.02f; p.deepColor[1] = 0.09f; p.deepColor[2] = 0.14f;
			p.absorb[0] = 3.0f;     p.absorb[1] = 1.2f;     p.absorb[2] = 0.7f;
			p.foamColor[0] = 0.92f; p.foamColor[1] = 0.95f; p.foamColor[2] = 0.98f;
			p.emissive[0] = 0.0f;   p.emissive[1] = 0.0f;   p.emissive[2] = 0.0f;
			p.emissiveContrast = 0.0f;
			break;
		case LiquidKind::Swamp:
			p.waveScale = 88.0f;
			p.waveSpeed = 0.45f;
			p.normalScale = 0.65f;
			p.fresnel = 0.70f;
			p.clarity = 36.0f;
			p.foam = 10.0f;
			p.refract = 10.0f;
			p.blur = 20.0f;
			p.edgeFade = 10.0f;
			p.specExp = 120.0f;
			p.deepColor[0] = 0.035f; p.deepColor[1] = 0.055f; p.deepColor[2] = 0.022f;
			p.absorb[0] = 2.6f;      p.absorb[1] = 1.5f;      p.absorb[2] = 4.2f;
			p.foamColor[0] = 0.42f;  p.foamColor[1] = 0.48f;  p.foamColor[2] = 0.30f;
			p.emissive[0] = 0.0f;    p.emissive[1] = 0.0f;    p.emissive[2] = 0.0f;
			p.emissiveContrast = 0.0f;
			break;
		case LiquidKind::Slime:
			p.waveScale = 76.0f;
			p.waveSpeed = 0.35f;
			p.normalScale = 0.75f;
			p.fresnel = 0.55f;
			p.clarity = 22.0f;
			p.foam = 6.0f;
			p.refract = 6.0f;
			p.blur = 24.0f;
			p.edgeFade = 6.0f;
			p.specExp = 96.0f;
			p.deepColor[0] = 0.03f; p.deepColor[1] = 0.14f; p.deepColor[2] = 0.02f;
			p.absorb[0] = 4.5f;     p.absorb[1] = 1.0f;     p.absorb[2] = 5.0f;
			p.foamColor[0] = 0.35f; p.foamColor[1] = 0.80f; p.foamColor[2] = 0.20f;
			p.emissive[0] = 0.08f;  p.emissive[1] = 0.48f;  p.emissive[2] = 0.05f;
			p.emissiveContrast = 0.35f;
			break;
		case LiquidKind::Lava:
			p.waveScale = 96.0f;
			p.waveSpeed = 0.25f;
			p.normalScale = 1.15f;
			p.fresnel = 0.20f;
			p.clarity = 8.0f;
			p.foam = 0.0f;
			p.refract = 0.0f;
			p.blur = 0.0f;
			p.edgeFade = 0.0f;
			p.specExp = 48.0f;
			p.deepColor[0] = 0.05f; p.deepColor[1] = 0.015f; p.deepColor[2] = 0.008f;
			p.absorb[0] = 6.0f;     p.absorb[1] = 8.0f;      p.absorb[2] = 10.0f;
			p.foamColor[0] = 0.0f;  p.foamColor[1] = 0.0f;   p.foamColor[2] = 0.0f;
			p.emissive[0] = 2.8f;   p.emissive[1] = 0.68f;   p.emissive[2] = 0.08f;
			p.emissiveContrast = 1.0f;
			break;
		case LiquidKind::Fall:
			p.waveScale = 64.0f;
			p.waveSpeed = 1.0f;
			p.normalScale = 1.0f;
			p.fresnel = 0.90f;
			p.clarity = 120.0f;
			p.foam = 0.0f;
			p.refract = 18.0f;
			p.blur = 14.0f;
			p.edgeFade = 0.0f;
			p.specExp = 256.0f;
			p.deepColor[0] = 0.04f; p.deepColor[1] = 0.12f; p.deepColor[2] = 0.18f;
			p.absorb[0] = 2.5f;     p.absorb[1] = 1.1f;     p.absorb[2] = 0.7f;
			p.foamColor[0] = 0.92f; p.foamColor[1] = 0.95f; p.foamColor[2] = 0.98f;
			p.emissive[0] = 0.0f;   p.emissive[1] = 0.0f;   p.emissive[2] = 0.0f;
			p.emissiveContrast = 0.0f;
			break;
		case LiquidKind::None:
		default:
			break;
	}
	return p;
}

bool ParseLiquidKind(std::string_view token, LiquidKind& out)
{
	const std::string k = ToLower(token);
	if (k == "none")       { out = LiquidKind::None;  return true; }
	if (k == "water")      { out = LiquidKind::Water; return true; }
	if (k == "slime")      { out = LiquidKind::Slime; return true; }
	if (k == "lava")       { out = LiquidKind::Lava;  return true; }
	if (k == "fall")       { out = LiquidKind::Fall;  return true; }
	if (k == "swamp")      { out = LiquidKind::Swamp; return true; }
	return false;
}

bool ExtractLiquidParams(const Document& doc, LiquidParams& out, std::vector<std::string>& warnings)
{
	// Pass 1: determine kind (explicit `liquid` wins over `surface water|slime|lava`).
	LiquidKind inferredKind = LiquidKind::None;
	LiquidKind explicitKind = LiquidKind::None;
	bool hasExplicit = false;

	for (const Directive& d : doc.body)
	{
		if (d.tokens.empty())
			continue;
		const std::string kw = ToLower(d.tokens[0]);
		if ((kw == "liquid" || kw == "df3liquid") && d.tokens.size() >= 2)
		{
			LiquidKind k = LiquidKind::None;
			if (ParseLiquidKind(d.tokens[1], k))
			{
				explicitKind = k;
				hasExplicit = true;
			}
			else
			{
				warnings.push_back("DF3: line " + std::to_string(d.line) +
					", unknown liquid kind '" + d.tokens[1] + "'");
			}
		}
		else if ((kw == "surface" || kw == "surfaceparm") && d.tokens.size() >= 2)
		{
			const std::string sp = ToLower(d.tokens[1]);
			if (sp == "lava")
				inferredKind = LiquidKind::Lava;
			else if (sp == "slime" && inferredKind != LiquidKind::Lava)
				inferredKind = LiquidKind::Slime;
			else if (sp == "water" && inferredKind == LiquidKind::None)
				inferredKind = LiquidKind::Water;
		}
	}

	const LiquidKind baseKind = hasExplicit ? explicitKind : inferredKind;
	out = DefaultLiquidParams(baseKind);
	out.kindExplicit = hasExplicit;

	auto parseFloat = [](const std::string& s, float& val) -> bool {
		char* end = nullptr;
		val = std::strtof(s.c_str(), &end);
		return end != s.c_str();
	};
	auto parseVec3 = [&](const std::vector<std::string>& tok, float dst[3]) -> bool {
		if (tok.size() < 4)
			return false;
		float v[3];
		if (!parseFloat(tok[1], v[0]) || !parseFloat(tok[2], v[1]) || !parseFloat(tok[3], v[2]))
			return false;
		dst[0] = v[0]; dst[1] = v[1]; dst[2] = v[2];
		return true;
	};

	// Pass 2: apply explicit typed liquid_* overrides directly from .dfm AST.
	for (const Directive& d : doc.body)
	{
		if (d.tokens.empty())
			continue;
		const std::string kw = ToLower(d.tokens[0]);
		if (kw.rfind("liquid_", 0) != 0)
			continue;

		float f = 0.0f;
		bool matched = true;
		if (kw == "liquid_wave_scale" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.waveScale = f;
		else if (kw == "liquid_wave_speed" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.waveSpeed = f;
		else if (kw == "liquid_normal_scale" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.normalScale = f;
		else if (kw == "liquid_fresnel" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.fresnel = f;
		else if (kw == "liquid_clarity" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.clarity = f;
		else if (kw == "liquid_foam" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.foam = f;
		else if (kw == "liquid_refract" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.refract = f;
		else if (kw == "liquid_blur" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.blur = f;
		else if (kw == "liquid_edge_fade" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.edgeFade = f;
		else if (kw == "liquid_spec_exp" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.specExp = f;
		else if (kw == "liquid_deep_color" && parseVec3(d.tokens, out.deepColor))
			;
		else if (kw == "liquid_absorb" && parseVec3(d.tokens, out.absorb))
			;
		else if (kw == "liquid_foam_color" && parseVec3(d.tokens, out.foamColor))
			;
		else if (kw == "liquid_emissive" && parseVec3(d.tokens, out.emissive))
			;
		else if (kw == "liquid_emissive_contrast" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.emissiveContrast = f;
		else
		{
			matched = false;
			warnings.push_back("DF3: line " + std::to_string(d.line) +
				", invalid or unknown liquid parameter '" + d.tokens[0] + "'");
		}
		if (matched)
			out.hasOverrides = true;
	}

	return hasExplicit || inferredKind != LiquidKind::None || out.hasOverrides;
}

GlassParams DefaultGlassParams()
{
	GlassParams g{};
	g.ior       = 1.50f;
	g.thickness = 2.0f;
	g.roughness = 0.04f;
	g.fresnel   = 1.0f;
	g.opacity   = 0.12f;
	g.specular  = 1.0f;
	g.tint[0]   = 0.90f;
	g.tint[1]   = 0.96f;
	g.tint[2]   = 1.00f;
	return g;
}

bool ExtractGlassParams(const Document& doc, GlassParams& out, std::vector<std::string>& warnings)
{
	out = DefaultGlassParams();
	bool found = false;

	auto parseFloat = [](const std::string& s, float& val) -> bool {
		char* end = nullptr;
		val = std::strtof(s.c_str(), &end);
		return end != s.c_str();
	};
	auto parseVec3 = [&](const std::vector<std::string>& tok, float dst[3]) -> bool {
		if (tok.size() < 4)
			return false;
		float v[3];
		if (!parseFloat(tok[1], v[0]) || !parseFloat(tok[2], v[1]) || !parseFloat(tok[3], v[2]))
			return false;
		dst[0] = v[0]; dst[1] = v[1]; dst[2] = v[2];
		return true;
	};

	for (const Directive& d : doc.body)
	{
		if (d.tokens.empty())
			continue;
		const std::string kw = ToLower(d.tokens[0]);
		if (kw == "glass")
		{
			found = true;
			continue;
		}
		if (kw.rfind("glass_", 0) != 0)
			continue;

		found = true;
		float f = 0.0f;
		if (kw == "glass_ior" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.ior = f;
		else if (kw == "glass_thickness" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.thickness = f;
		else if (kw == "glass_roughness" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.roughness = f;
		else if (kw == "glass_fresnel" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.fresnel = f;
		else if (kw == "glass_opacity" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.opacity = f;
		else if (kw == "glass_specular" && d.tokens.size() >= 2 && parseFloat(d.tokens[1], f))
			out.specular = f;
		else if (kw == "glass_tint" && parseVec3(d.tokens, out.tint))
			;
		else
		{
			warnings.push_back("DF3: line " + std::to_string(d.line) +
				", invalid or unknown glass parameter '" + d.tokens[0] + "'");
		}
	}

	return found;
}

SssParams DefaultSssParams()
{
	SssParams s{};
	s.strength = 0.0f;
	s.color[0] = 0.85f;
	s.color[1] = 0.25f;
	s.color[2] = 0.15f;
	return s;
}

bool ExtractSssParams(const Document& doc, SssParams& out, std::vector<std::string>& warnings)
{
	out = DefaultSssParams();
	bool found = false;

	auto parseFloat = [](const std::string& s, float& val) -> bool {
		char* end = nullptr;
		val = std::strtof(s.c_str(), &end);
		return end != s.c_str();
	};

	for (const Directive& d : doc.body)
	{
		if (d.tokens.empty())
			continue;
		const std::string kw = ToLower(d.tokens[0]);
		if (kw == "sss")
		{
			found = true;
			if (d.tokens.size() >= 2)
			{
				const std::string arg = ToLower(d.tokens[1]);
				float f = 0.0f;
				if (arg == "skin")
				{
					out.strength = 0.45f;
					out.color[0] = 0.85f; out.color[1] = 0.26f; out.color[2] = 0.15f;
				}
				else if (arg == "foliage")
				{
					out.strength = 0.55f;
					out.color[0] = 0.30f; out.color[1] = 0.62f; out.color[2] = 0.14f;
				}
				else if (parseFloat(d.tokens[1], f))
				{
					out.strength = f;
				}
				else
				{
					warnings.push_back("DF3: line " + std::to_string(d.line) +
						", invalid sss argument '" + d.tokens[1] + "'");
				}
			}
			else
			{
				out.strength = 0.45f;
			}
		}
		else if (kw == "sss_color")
		{
			float v[3];
			if (d.tokens.size() >= 4 &&
				parseFloat(d.tokens[1], v[0]) &&
				parseFloat(d.tokens[2], v[1]) &&
				parseFloat(d.tokens[3], v[2]))
			{
				found = true;
				out.color[0] = v[0]; out.color[1] = v[1]; out.color[2] = v[2];
				if (out.strength <= 0.0f)
				{
					out.strength = 0.45f;
				}
			}
			else
			{
				warnings.push_back("DF3: line " + std::to_string(d.line) +
					", invalid sss_color arguments");
			}
		}
	}

	return found;
}

} // namespace df3::dfm
