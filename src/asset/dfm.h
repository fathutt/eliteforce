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
#include <utility>
#include <vector>

namespace df3::dfm
{

// Material file header contract (MAT-05, dfscript @version 2):
//   line 1: @version 2
//   line 2: @kind dfm
inline constexpr int kDfmVersion = 2;
inline constexpr const char* kHeaderVersionLine = "@version 2";
inline constexpr const char* kHeaderKindLine = "@kind dfm";

// Typed liquid surface classification and physical parameters (VOL-05).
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
	LiquidKind kind = LiquidKind::None;
	bool kindExplicit = false;
	bool hasOverrides = false;

	float waveScale = 96.0f;
	float waveSpeed = 1.0f;
	float normalScale = 1.0f;
	float fresnel = 1.0f;
	float clarity = 192.0f;
	float foam = 24.0f;
	float refract = 24.0f;
	float blur = 40.0f;
	float edgeFade = 12.0f;
	float specExp = 320.0f;
	float deepColor[3] = {0.02f, 0.09f, 0.14f};
	float absorb[3] = {3.0f, 1.2f, 0.7f};
	float foamColor[3] = {0.92f, 0.95f, 0.98f};
	float emissive[3] = {0.0f, 0.0f, 0.0f};
	float emissiveContrast = 0.0f;
};

LiquidParams DefaultLiquidParams(LiquidKind kind);
bool ParseLiquidKind(std::string_view token, LiquidKind& out);

// Typed physical glass parameters (PBR-60).
struct GlassParams
{
	float ior = 1.50f;
	float thickness = 2.0f;
	float roughness = 0.04f;
	float fresnel = 1.0f;
	float opacity = 0.12f;
	float specular = 1.0f;
	float tint[3] = {0.90f, 0.96f, 1.00f};
};

GlassParams DefaultGlassParams();

// Typed procedural GPU energy field parameters (SHD-01: forcefields, shields, transporter).
enum class EnergyKind : uint8_t
{
	None = 0,
	Forcefield,
	Shield,
	Transporter,
};

struct EnergyParams
{
	EnergyKind kind = EnergyKind::None;
	float color[3] = {0.16f, 0.65f, 1.00f};
	float accent[3] = {0.72f, 0.92f, 1.00f};
	float scale = 10.0f;
	float speed = 1.1f;
	float fresnel = 2.2f;
	float intensity = 2.1f;
	float edgeFade = 20.0f;
	float distortion = 1.1f;
	float opacity = 0.22f;
};

EnergyParams DefaultEnergyParams(EnergyKind kind);
bool ParseEnergyKind(std::string_view token, EnergyKind& out);

// Typed per-pixel subsurface scattering parameters (PBR-12).
struct SssParams
{
	float strength = 0.0f;
	float color[3] = {0.85f, 0.25f, 0.15f};
};

SssParams DefaultSssParams();

// World-space macro variation anti-tiling parameters (P3-1 / ENG-28).
struct MacroVariationParams
{
	float strength = 0.0f;     // [0..1], 0 disables macro variation
	float scaleMeters = 14.0f; // primary world period in meters
};

// Default lighting context when a simple PBR/DF1/DF2 .dfm omits explicit
// stage blocks and relies on the renderer's standard lighting pass.
enum class DefaultLighting : uint8_t
{
	Diffuse,     // LIGHTMAP_NONE (models/entities: rgbGen lightingDiffuse)
	Vertex,      // LIGHTMAP_BY_VERTEX (rgbGen exactVertex)
	Ui2D,        // LIGHTMAP_2D (UI quad: alpha blend + vertex color/alpha)
	WhiteImage,  // LIGHTMAP_WHITEIMAGE (fullbright world)
	Lightmap     // lightmapIndex >= 0 (world lightmap + albedo modulate)
};

enum class CullMode : uint8_t
{
	Front = 0,
	Back,
	None,
};

enum class NormalMapKind : uint8_t
{
	None = 0,
	Normal,
	NormalHeight,
};

enum class PhysicalMapKind : uint8_t
{
	None = 0,
	Orm,
	Orms,
	Rmo,
	Rmos,
	Moxr,
	Mosr,
};

enum class MapKind : uint8_t
{
	None = 0,
	Image,
	ClampImage,
	ScreenMap,
	Lightmap,
	Deluxemap,
	WhiteImage,
	AnimMap,
	ClampAnimMap,
	OneShotAnimMap,
	VideoMap,
};

enum class RgbGen : uint8_t
{
	Auto = 0,
	Identity,
	IdentityLighting,
	Entity,
	OneMinusEntity,
	Vertex,
	ExactVertex,
	OneMinusVertex,
	LightingDiffuse,
	LightingDiffuseEntity,
	Const,
	Wave,
};

enum class AlphaGen : uint8_t
{
	Auto = 0,
	Identity,
	Entity,
	OneMinusEntity,
	Vertex,
	OneMinusVertex,
	LightingSpecular,
	Dot,
	OneMinusDot,
	Portal,
	Const,
	Wave,
};

enum class AlphaTest : uint8_t
{
	None = 0,
	Gt0,
	Lt128,
	Ge128,
	Ge192,
};

enum class DepthFunc : uint8_t
{
	Lequal = 0,
	Equal,
	Disable,
};

enum class TcGen : uint8_t
{
	Auto = 0,
	Texture,
	Lightmap,
	Environment,
	Uv2,
	Vector,
};

struct WaveFormDef
{
	std::string func;
	float base = 0.0f;
	float amplitude = 0.0f;
	float phase = 0.0f;
	float frequency = 0.0f;
};

struct StageDef
{
	MapKind mapKind = MapKind::None;
	std::string mapName;
	float animFps = 0.0f;
	std::vector<std::string> animFrames;

	bool hasBlend = false;
	std::string blendSrc;
	std::string blendDst;

	bool depthWrite = false;
	bool depthWriteExplicit = false;
	DepthFunc depthFunc = DepthFunc::Lequal;
	AlphaTest alphaTest = AlphaTest::None;
	bool isDetail = false;
	bool glow = false;
	float glowHdrScale = 0.0f; // > 0 overrides default bloom HDR multiplier (from emissive_scale)

	RgbGen rgbGen = RgbGen::Auto;
	float rgbConst[3] = {1.0f, 1.0f, 1.0f};
	WaveFormDef rgbWave;

	AlphaGen alphaGen = AlphaGen::Auto;
	float alphaConst = 1.0f;
	float alphaMin = 0.0f;
	float alphaMax = 1.0f;
	bool hasPortalRange = false;
	float portalRange = 256.0f;
	WaveFormDef alphaWave;

	TcGen tcGen = TcGen::Auto;
	float tcGenVectors[2][3] = {};
	std::vector<std::string> tcMods;

	std::string surfaceSprites;
	std::vector<std::pair<std::string, std::string>> ssOptions;

	// Explicit PBR fields (MAT-03 / MAT-05).
	NormalMapKind normalKind = NormalMapKind::None;
	std::string normalMap;
	PhysicalMapKind physicalKind = PhysicalMapKind::None;
	std::string physicalMap;

	bool hasNormalScale = false;
	int normalScaleCount = 0;
	float normalScale[3] = {1.0f, 1.0f, 0.0f};

	bool hasRoughness = false;
	float roughness = 1.0f;

	bool hasParallaxDepth = false;
	float parallaxDepth = 0.0f;

	bool hasParallaxBias = false;
	float parallaxBias = 0.0f;

	bool hasSpecularScale = false;
	int specularScaleCount = 0;
	float specularScale[4] = {1.0f, 1.0f, 1.0f, 1.0f};

	bool hasSpecularReflectance = false;
	float specularReflectance = 0.04f;

	bool hasSpecularExponent = false;
	float specularExponent = 1.0f;
};

// Direct typed material representation parsed from dfscript @version 2 / @kind dfm
// without lowering through legacy Q3 .shader text (MAT-05).
struct MaterialDef
{
	bool isEmpty = true;

	CullMode cull = CullMode::Front;
	bool hasCull = false;

	std::vector<std::string> surfaceParms;
	std::vector<std::string> bakeDirectives;
	bool bakeNoLightmap = false;
	bool bakeAlphaShadow = false;
	std::string bakeLightImage;

	bool noMipMaps = false;
	bool noPicMip = false;
	bool polygonOffset = false;
	bool noTC = false;
	bool portal = false;
	bool entityMergable = false;
	bool noGlFog = false;
	bool distanceField = false;
	bool translucent = false;
	bool flat = false;

	bool hasClampTime = false;
	float clampTime = 0.0f;

	int lightVolumeOverride = 0; // 0 = unset, 1 = yes, -1 = no

	std::string sort;
	std::string materialType;

	bool hasFogParms = false;
	float fogColor[3] = {0.0f, 0.0f, 0.0f};
	float fogDepth = 0.0f;

	bool hasSky = false;
	std::string skyOuter;
	float skyCloudHeight = 512.0f;
	std::string skyInner;

	std::string backdropCube;

	bool hasSun = false;
	float sunColor[3] = {0.0f, 0.0f, 0.0f};
	float sunIntensity = 0.0f;
	float sunDegrees = 0.0f;
	float sunElevation = 0.0f;

	bool hasSurfacelight = false;
	float surfacelight = 0.0f;

	std::vector<std::string> deforms;

	bool hasLiquid = false;
	LiquidParams liquid;

	bool hasGlass = false;
	GlassParams glass;

	bool hasEnergy = false;
	EnergyParams energy;

	bool hasSss = false;
	SssParams sss;

	bool hasMacroVariation = false;
	MacroVariationParams macroVariation;

	// Simple single-stage shorthand PBR fields (used when stages is empty).
	bool hasTopLevelVisual = false;
	bool hasTopLevelPbr = false;
	std::string albedo;
	StageDef topLevelPbr;

	// Optional top-level PBR emissive map + HDR RGB scale (e.g. console screens, nav lights).
	bool hasEmissive = false;
	std::string emissive;
	float emissiveScale[3] = {1.0f, 1.0f, 1.0f};

	std::vector<StageDef> stages;
};

// Maps a legacy plural top-level data folder (textures/, models/, effects/, ...)
// to its canonical singular DF3 folder (texture/, model/, effect/, ...).
// Paths already singular or without a mapped prefix are returned normalized
// (lowercase, forward slashes). Note: levelshots/ is intentionally NOT mapped.
std::string SingularDataPath(std::string_view relPath);

// Normalizes a material or image stem: lowercase, backslashes -> '/', and
// strips known image/material extensions (.tga, .jpg, .jpeg, .png, .ktx2, .roq, .dfm).
std::string NormalizeStem(std::string_view path);

// Matches a loaded renderer image name against a watched VFS image path
// for hot reload (ENG-14 / MAT-05).
enum class ImageAliasKind
{
	None = 0,
	Direct,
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
	return ImageAliasKind::None;
}

// Returns the VFS path of the .dfm file for a material name, e.g.
// "textures/yavin/wall" -> "texture/yavin/wall.dfm".
// Returns an empty string if the name is empty, absolute, contains "..", or
// uses disallowed characters.
std::string MaterialPath(std::string_view materialName);

} // namespace df3::dfm
