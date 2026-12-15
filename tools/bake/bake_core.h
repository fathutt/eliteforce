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
#include <vector>

#include "src/asset/dfl.h"
#include "src/asset/ktx2.h"

namespace df3::bake {

// Engine-neutral bake scene: zero knowledge of Quake3, .dfm, or game entities.
// DF3, DF2, and DF1 adapters each populate BakeScene and invoke BakePattern()
// or BakeFull() to produce a standard .dfl v1.0 file.

struct BakeMaterial {
	std::string name;
	float albedoLinear[3] = { 0.5f, 0.5f, 0.5f };
	float emissiveLinear[3] = { 0.0f, 0.0f, 0.0f };
	float surfacelight = 0.0f;
	bool isSky = false;
	bool isOpaque = true;
	bool castsShadow = true;
	bool receivesLight = true;
	bool isTwoSided = false;
	uint32_t alphaWidth = 0;
	uint32_t alphaHeight = 0;
	std::vector<uint8_t> alphaMask; // optional 8-bit alpha for alpha-tested shadow rays (>= 128 opaque)
};

struct BakeTriangle {
	float p[3][3] = {};
	float n[3][3] = {};
	float uv0[3][2] = {};
	float uv1[3][2] = {};
	int32_t lmPage = -1; // -1 = not lightmapped (still occludes/emits if opaque/sky)
	uint32_t materialIdx = 0;
	uint32_t chartId = 0; // cluster/chart id for edge-stopping denoise & dilation clamp
	uint8_t styles[4] = { 0, 255, 255, 255 };
};

struct BakePointLight {
	float pos[3] = {};
	float colorLinear[3] = { 1.0f, 1.0f, 1.0f };
	float intensity = 300.0f;
	float radius = 0.0f;        // optional cutoff radius (0 = automatic from intensity)
	float sourceRadius = 10.0f; // physical emitter radius in world units for soft penumbra (0 = pinpoint)
	uint8_t style = 0;          // 0..3 (LS_NORMAL..3)
	bool isSpot = false;
	float spotDir[3] = { 0.0f, 0.0f, -1.0f };
	float cosInner = 0.85f;
	float cosOuter = 0.70f;
	bool linearAtten = false;
};

struct BakeSunLight {
	bool enabled = false;
	float dirToSun[3] = { 0.35f, 0.25f, 0.90f }; // unit vector pointing TOWARDS the sun
	float colorLinear[3] = { 1.0f, 0.95f, 0.85f };
	float intensity = 2.5f;
	float angularRadiusRad = 0.035f; // ~2.0 deg soft sun penumbra
};

struct BakeSkyLight {
	bool enabled = false;
	float zenithLinear[3] = { 0.25f, 0.40f, 0.65f };
	float horizonLinear[3] = { 0.55f, 0.60f, 0.68f };
	float intensity = 0.6f;
};

struct BakePageSpec {
	uint32_t width = 128;
	uint32_t height = 128;
};

struct BakeGridSpec {
	bool enabled = true;
	float origin[3] = {};
	float cellSize[3] = { 64.0f, 64.0f, 128.0f };
	uint32_t bounds[3] = { 0, 0, 0 };
};

struct BakeScene {
	uint64_t geometryHash = 0;
	float metresPerUnit = 0.0254f;
	float worldMins[3] = {};
	float worldMaxs[3] = {};
	float ambientLinear[3] = { 0.0f, 0.0f, 0.0f };
	std::vector<BakeMaterial> materials;
	std::vector<BakeTriangle> triangles;
	std::vector<BakePointLight> pointLights;
	BakeSunLight sun;
	BakeSkyLight sky;
	std::vector<BakePageSpec> pages;
	BakeGridSpec grid;
};

enum class BakeMode {
	Pattern, // PBR-57: solver-less deterministic HDR pattern (milliseconds, for CI/data verification)
	Full,    // PBR-45: multithreaded SAH-BVH direct + multi-bounce GI + deluxe + HDR lightgrid
};

struct BakeOptions {
	BakeMode mode = BakeMode::Full;
	int pageScale = 1; // 1, 2, or 4 multiplier over BakePageSpec dimensions
	int bounces = 2;
	int giSamples = 32;
	int sunSamples = 8;
	int gridSamples = 32;
	int threads = 0; // 0 = auto (hardware_concurrency)
	bool bakeDeluxe = true;
	bool bakeGrid = true;
	bool denoise = true;
	float fireflyClamp = 20.0f;
	float surfacelightScale = 1.0f;
	float lightScale = 1.0f;
	std::string oidnBin; // optional external oidnDenoise CLI subprocess (LIC-01 safe)
};

struct BakeStats {
	uint32_t triangles = 0;
	uint32_t lightmappedTriangles = 0;
	uint32_t emittersPoint = 0;
	uint32_t emittersSurface = 0;
	bool hasSun = false;
	bool hasSky = false;
	uint32_t pages = 0;
	uint64_t interiorTexels = 0;
	uint32_t gridCells = 0;
	uint32_t gridPalette = 0;
	float peakLightmap = 0.0f;
	float peakGrid = 0.0f;
	double elapsedMs = 0.0;
};

// Quake3/OpenJK latLong encoding compatible with R_SetupEntityLightingGrid (tr_light.cpp).
void EncodeLatLong( const float dir[3], uint8_t outLatLong[2] );
void DecodeLatLong( const uint8_t latLong[2], float outDir[3] );

// PBR-57: deterministic analytical pattern functions (used by both BakePattern and verification tests).
void PatternLightmapRgb( uint32_t pageIdx, uint32_t x, uint32_t y, uint32_t width, uint32_t height, float outRgb[3] );
void PatternDeluxeDir( uint32_t pageIdx, uint32_t x, uint32_t y, uint32_t width, uint32_t height, float outDir[3] );
void PatternGridCell( uint32_t gx, uint32_t gy, uint32_t gz, const uint32_t bounds[3], dfl::LightGridCell &outCell );

// PBR-57: solver-less deterministic HDR pattern bake (writes Rgba16fLinear LMAP + deluxe + F16Hdr 4-style GRID).
bool BakePattern( const BakeScene &scene, const BakeOptions &opts, dfl::LightFile &outLight, BakeStats &outStats,
				  std::string &outError );

// PBR-45: full multithreaded HDR light baker (implemented in bake_solver.cpp).
bool BakeFull( const BakeScene &scene, const BakeOptions &opts, dfl::LightFile &outLight, BakeStats &outStats,
			   std::string &outError );

// IBL-02: offline local IBL probe baker (prefiltered GGX specular + irradiance KTX2 RGBA16F).
struct IblBakeOptions {
	uint32_t prefilterSize     = 64;
	uint32_t irradianceSize    = 16;
	uint32_t specularSamples   = 64;
	uint32_t irradianceSamples = 128;
	int      threads           = 0;
};

bool BakeIblProbe( const BakeScene &scene,
				   const dfl::LightFile &light,
				   const float origin[3],
				   const IblBakeOptions &opts,
				   df3::ktx2::Image &outPrefiltered,
				   df3::ktx2::Image &outIrradiance,
				   std::string &outError );

} // namespace df3::bake
