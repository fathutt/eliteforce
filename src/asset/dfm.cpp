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
		if (ext == ".tga" || ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".roq" || ext == ".dfm")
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
				outBody += "surfaceparm " + JoinArgs(t, 1) + "\n";
			}
			continue;
		}
		if (kw == "cull")
		{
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
		// Simple single-stage material (flat, translucent, or explicit top-level PBR).
		const std::string albedo = !topLevelAlbedo.empty()
			? topLevelAlbedo
			: (isFlat ? "$whiteimage" : NormalizeStem(materialName));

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

} // namespace df3::dfm
