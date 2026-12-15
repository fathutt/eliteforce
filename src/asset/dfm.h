/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace df3::dfm
{

// Typed liquid surface classification and physical parameters (VOL-05).
// Parsed directly from .dfm AST without lowering through legacy Q3 .shader text.
enum class LiquidKind : uint8_t
{
	None = 0,
	Water,
	Slime,
	Lava,
	Fall,
	Swamp,
};

struct LiquidParams
{
	LiquidKind kind;
	bool kindExplicit;
	bool hasOverrides;

	float waveScale;
	float waveSpeed;
	float normalScale;
	float fresnel;
	float clarity;
	float foam;
	float refract;
	float blur;
	float edgeFade;
	float specExp;
	float deepColor[3];
	float absorb[3];
	float foamColor[3];
	float emissive[3];
	float emissiveContrast;
};

// Returns calibrated HDR physical defaults for a liquid kind (VOL-05).
LiquidParams DefaultLiquidParams(LiquidKind kind);

// Parses "none|water|slime|lava|fall|swamp" (case-insensitive).
bool ParseLiquidKind(std::string_view token, LiquidKind& out);

struct Document;

// Extracts typed LiquidParams directly from a parsed .dfm Document (bypasses ToShaderBody).
// Returns true if the material specified a liquid kind or any liquid_* override.
bool ExtractLiquidParams(const Document& doc, LiquidParams& out, std::vector<std::string>& warnings);

// Typed physical glass parameters (PBR-60).
// Parsed directly from .dfm AST without lowering through legacy Q3 .shader text.
struct GlassParams
{
	float ior;
	float thickness;
	float roughness;
	float fresnel;
	float opacity;
	float specular;
	float tint[3];
};

// Returns calibrated architectural glass defaults (IOR 1.50, clean neutral-cool tint).
GlassParams DefaultGlassParams();

// Extracts typed GlassParams directly from a parsed .dfm Document.
// Returns true if the material specified `glass` or any `glass_*` parameter.
bool ExtractGlassParams(const Document& doc, GlassParams& out, std::vector<std::string>& warnings);

// Typed per-pixel subsurface scattering parameters (PBR-12).
struct SssParams
{
	float strength;
	float color[3]; // linear RGB scatter tint
};

SssParams DefaultSssParams();
bool ExtractSssParams(const Document& doc, SssParams& out, std::vector<std::string>& warnings);

// Material file header contract shared with DF2 (FMT-155 / MAT-03):
//   line 1: @version 1
//   line 2: @kind dfm
inline constexpr const char* kHeaderVersionLine = "@version 1";
inline constexpr const char* kHeaderKindLine = "@kind dfm";

struct Directive
{
	int line = 0;
	std::vector<std::string> tokens;
};

struct Stage
{
	int startLine = 0;
	std::vector<Directive> directives;
};

struct Document
{
	std::vector<Directive> body;
	std::vector<Stage> stages;
};

// Default lighting context when a single-stage PBR/DF1/DF2 .dfm omits explicit
// `stage ... end` blocks and relies on the renderer's standard lighting pass.
enum class DefaultLighting
{
	Diffuse,     // LIGHTMAP_NONE (models/entities: rgbGen lightingDiffuse)
	Vertex,      // LIGHTMAP_BY_VERTEX (rgbGen exactVertex)
	Ui2D,        // LIGHTMAP_2D (UI quad: alpha blend + vertex color/alpha)
	WhiteImage,  // LIGHTMAP_WHITEIMAGE (fullbright world)
	Lightmap     // lightmapIndex >= 0 (world lightmap + albedo modulate)
};

// Maps a legacy plural top-level data folder (textures/, models/, effects/, ...)
// to its canonical singular DF3 folder (texture/, model/, effect/, ...).
// Paths already singular or without a mapped prefix are returned normalized
// (lowercase, forward slashes). Note: levelshots/ is intentionally NOT mapped.
std::string SingularDataPath(std::string_view relPath);

// Normalizes a material or image stem: lowercase, backslashes -> '/', and
// strips known image/material extensions (.tga, .jpg, .jpeg, .png, .roq, .dfm).
std::string NormalizeStem(std::string_view path);

// Matches a loaded renderer image name (e.g. "textures/yavin/wall.tga",
// "textures/yavin/wall_ORMS", "textures/yavin/wall_SDR") against a watched
// VFS image path (e.g. "texture/yavin/wall.png") for hot reload (ENG-14).
enum class ImageAliasKind
{
	None = 0,
	Direct,
	PackedOrms,
	SdrSpecGloss,
};

inline ImageAliasKind MatchImageAlias(std::string_view imageName, std::string_view vfsPath)
{
	if (imageName.empty() || vfsPath.empty())
	{
		return ImageAliasKind::None;
	}
	const std::string targetStem = SingularDataPath(NormalizeStem(vfsPath));
	if (targetStem.empty())
	{
		return ImageAliasKind::None;
	}
	const std::string imgStem = SingularDataPath(NormalizeStem(imageName));
	if (imgStem == targetStem)
	{
		return ImageAliasKind::Direct;
	}
	if (imgStem.size() == targetStem.size() + 5 &&
		imgStem.compare(0, targetStem.size(), targetStem) == 0 &&
		imgStem.compare(targetStem.size(), 5, "_orms") == 0)
	{
		return ImageAliasKind::PackedOrms;
	}
	if (imgStem.size() == targetStem.size() + 4 &&
		imgStem.compare(0, targetStem.size(), targetStem) == 0 &&
		imgStem.compare(targetStem.size(), 4, "_sdr") == 0)
	{
		return ImageAliasKind::SdrSpecGloss;
	}
	return ImageAliasKind::None;
}

// Returns the VFS path of the .dfm file for a material name, e.g.
// "textures/yavin/wall" -> "texture/yavin/wall.dfm".
// Returns an empty string if the name is empty, absolute, contains "..", or
// uses disallowed characters.
std::string MaterialPath(std::string_view materialName);

// Parses a .dfm text document with strict 2-line header validation:
//   line 1 MUST be "@version 1"
//   line 2 MUST be "@kind dfm"
// Returns false with a diagnostic in `err` on invalid header or malformed
// stage/end nesting.
bool Parse(std::string_view text, Document& out, std::string& err);

// Lowers a parsed .dfm document into canonical renderer shader body text
// (everything inside `{ ... }` for ParseShader in tr_shader.cpp).
// Unknown directives are skipped with warnings (FMT-MIDDLE / EVO-02).
// `sourceLabel` is used in warning messages (typically the VFS path).
bool ToShaderBody(
	const Document& doc,
	std::string_view materialName,
	std::string_view sourceLabel,
	DefaultLighting lighting,
	std::string& outBody,
	std::vector<std::string>& warnings,
	std::string& err);

} // namespace df3::dfm
