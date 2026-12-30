/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tr_dfw.h"
#include "tr_light_cookie.h"
#include "tr_dfw_instancing.h"
#include "tr_char_shadows.h"
#include "tr_dfw_vbo_pack.h"
#include "tr_portal_policy.h"
#include "tr_dfo.h"
#include "tr_dfl_decode.h"
#include "tr_sky_horizon.h"
#include "tr_pbr_specialty.h"
#include "asset/dfl.h"
#include "asset/dfw.h"
#include "asset/ktx2.h"
#include "tr_cache.h"

#define JSON_IMPLEMENTATION
#include "json.h"
#undef JSON_IMPLEMENTATION

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <unordered_map>
#include <vector>

#ifdef USE_VK_PBR
extern void R_ReportMaterialMaps( void );
#endif
extern cvar_t *r_ambientScale;
extern cvar_t *r_directedScale;

static world_t s_worldData;

void R_ColorShiftLightingBytes( const byte in[4], byte out[4], qboolean hasAlpha )
{
	int r, g, b;
	const int exponent = r_mapOverBrightBits->integer - tr.overbrightBits;

	if ( exponent >= 0 ) {
		r = in[0] << exponent;
		g = in[1] << exponent;
		b = in[2] << exponent;
	} else {
		const int down = Q_min( -exponent, 8 );
		r = in[0] >> down;
		g = in[1] >> down;
		b = in[2] >> down;
	}

	if ( (r|g|b) > 255 ) {
		int max = r > g ? r : g;
		max = max > b ? max : b;
		r = r * 255 / max;
		g = g * 255 / max;
		b = b * 255 / max;
	}

	if ( r_mapGreyScale->integer ) {
		const byte luma = LUMA( r, g, b );
		out[0] = luma;
		out[1] = luma;
		out[2] = luma;
	} else if ( r_mapGreyScale->value ) {
		const float scale = fabs( r_mapGreyScale->value );
		const float luma = LUMA( r, g, b );
		out[0] = (byte)LERP( r, luma, scale );
		out[1] = (byte)LERP( g, luma, scale );
		out[2] = (byte)LERP( b, luma, scale );
	} else {
		out[0] = (byte)r;
		out[1] = (byte)g;
		out[2] = (byte)b;
	}

	if ( hasAlpha ) {
		out[3] = in[3];
	}
}

void RE_SetWorldVisData( const byte *vis )
{
	tr.externalVisData = vis;
}

#define DF3_WORLD_PHASES 32

static const char	*tr_worldPhaseName[DF3_WORLD_PHASES];
static int64_t		tr_worldPhaseNs[DF3_WORLD_PHASES];
static int			tr_worldPhaseCount;
static int			tr_worldPhaseLost;
static int64_t		tr_worldWholeNs;

static void R_WorldPhase( const char *name, int64_t ns )
{
	for ( int i = 0; i < tr_worldPhaseCount; i++ ) {
		if ( !strcmp( tr_worldPhaseName[i], name ) ) {
			tr_worldPhaseNs[i] += ns;
			return;
		}
	}
	if ( tr_worldPhaseCount >= DF3_WORLD_PHASES ) {
		tr_worldPhaseLost++;
		return;
	}
	tr_worldPhaseName[tr_worldPhaseCount] = name;
	tr_worldPhaseNs[tr_worldPhaseCount] = ns;
	tr_worldPhaseCount++;
}

#define DF3_WORLD_TIME( name, call ) \
	do { \
		const int64_t df3T = Sys_Nanoseconds(); \
		call; \
		R_WorldPhase( name, Sys_Nanoseconds() - df3T ); \
	} while ( 0 )

void R_WorldLoadReport( void )
{
	int64_t named = 0;

	if ( tr_worldPhaseCount == 0 ) {
		return;
	}

	for ( int i = 0; i < tr_worldPhaseCount; i++ ) {
		if ( !strncmp( tr_worldPhaseName[i], "of which", 8 ) ) {
			continue;
		}
		named += tr_worldPhaseNs[i];
	}

	CL_RefPrintf( PRINT_ALL, "world map: %i ms in %i phase(s)\n",
		(int)( tr_worldWholeNs / 1000000 ), tr_worldPhaseCount );

	for ( int i = 0; i < tr_worldPhaseCount; i++ ) {
		if ( tr_worldPhaseNs[i] / 1000000 > 0 ) {
			CL_RefPrintf( PRINT_ALL, "  %-22s %5i ms\n",
				tr_worldPhaseName[i], (int)( tr_worldPhaseNs[i] / 1000000 ) );
		}
	}

	CL_RefPrintf( PRINT_ALL, "  %-22s %5i ms\n", "(everything else)",
		(int)( ( tr_worldWholeNs - named ) / 1000000 ) );

	if ( tr_worldPhaseLost > 0 ) {
		CL_RefPrintf( PRINT_ALL, "  %i phase(s) did not fit in the table\n",
			tr_worldPhaseLost );
	}

	Com_Memset( tr_worldPhaseNs, 0, sizeof( tr_worldPhaseNs ) );
	tr_worldPhaseCount = 0;
	tr_worldPhaseLost = 0;
	tr_worldWholeNs = 0;
}

static void R_BuildLightGridImageInternal( world_t &worldData, qboolean reuseExisting )
{
	world_t *w = &worldData;

	if ( !reuseExisting ) {
		tr.lightGridImage = nullptr;
	}
	VectorClear( tr.lightGridImageOrigin );
	VectorClear( tr.lightGridImageScale );

	const qboolean useHdrGrid = ( w->lightGridDataHdr && w->lightGridArray32 ) ? qtrue : qfalse;
	if ( ( !useHdrGrid && ( !w->lightGridData || !w->lightGridArray ) ) || !w->numGridArrayElements ) {
		vk_update_light_volume_descriptor();
		return;
	}

	const int gw = w->lightGridBounds[0];
	const int gh = w->lightGridBounds[1];
	const int gd = w->lightGridBounds[2];
	if ( gw < 1 || gh < 1 || gd < 1 ) {
		vk_update_light_volume_descriptor();
		return;
	}

	if ( (size_t)gw * gh * gd != (size_t)w->numGridArrayElements ) {
		CL_RefPrintf( PRINT_WARNING, "light grid is %ix%ix%i but the array has %i cell(s); no light volume on this map\n",
			gw, gh, gd, w->numGridArrayElements );
		vk_update_light_volume_descriptor();
		return;
	}

	const size_t bytes = (size_t)gw * gh * gd * 4;
	byte *pic = (byte *)R_Z_Malloc( (int)bytes, TAG_BSP, qfalse );

	for ( int n = 0; n < w->numGridArrayElements; n++ ) {
		byte *out = pic + (size_t)n * 4;
		float rgb[3] = { 0.0f, 0.0f, 0.0f };
		out[3] = 255;

		if ( useHdrGrid ) {
			const uint32_t palIdx = w->lightGridArray32[n];
			if ( palIdx >= (uint32_t)w->numGridDataElements ) {
				out[0] = out[1] = out[2] = 0;
				continue;
			}
			const df3::dfl_runtime::HdrGridCell &cell = w->lightGridDataHdr[palIdx];
			if ( cell.styles[0] == LS_NONE ) {
				out[0] = out[1] = out[2] = 0;
				continue;
			}
			for ( int j = 0; j < MAXLIGHTMAPS; j++ ) {
				const byte style = cell.styles[j];
				if ( style == LS_NONE )
					break;
				if ( style >= MAX_LIGHT_STYLES )
					continue;
				for ( int c = 0; c < 3; c++ ) {
					const float scale = (float)styleColors[style][c];
					rgb[c] += scale * Q_max( cell.ambientLight[j][c], cell.directLight[j][c] );
				}
			}
		} else {
			const int palIdx = w->lightGridArray[n];
			if ( palIdx < 0 || palIdx >= w->numGridDataElements ) {
				out[0] = out[1] = out[2] = 0;
				continue;
			}
			const mgrid_t *data = w->lightGridData + palIdx;
			if ( data->styles[0] == LS_NONE ) {
				out[0] = out[1] = out[2] = 0;
				continue;
			}
			for ( int j = 0; j < MAXLIGHTMAPS; j++ ) {
				const byte style = data->styles[j];
				if ( style == LS_NONE )
					break;
				if ( style >= MAX_LIGHT_STYLES )
					continue;
				for ( int c = 0; c < 3; c++ ) {
					const float scale = styleColors[style][c] / 255.0f;
					rgb[c] += scale * (float)Q_max( data->ambientLight[j][c], data->directLight[j][c] );
				}
			}
		}

		for ( int c = 0; c < 3; c++ ) {
			out[c] = (byte)Com_Clamp( 0.0f, 255.0f, rgb[c] );
		}
	}

	if ( reuseExisting && tr.lightGridImage != nullptr ) {
		R_UpdateImage3DInPlace( tr.lightGridImage, pic, gw, gh, gd );
	} else {
		tr.lightGridImage = R_CreateImage3D( "*lightgrid", pic, gw, gh, gd );
	}

	R_Z_Free( pic );

	for ( int j = 0; j < 3; j++ ) {
		tr.lightGridImageOrigin[j] = w->lightGridOrigin[j] - w->lightGridSize[j] * 0.5f;
		tr.lightGridImageScale[j] = 1.0f / ( w->lightGridSize[j] * (float)w->lightGridBounds[j] );
	}

	vk_update_light_volume_descriptor();

	CL_RefPrintf( PRINT_DEVELOPER, "light grid volume: %ix%ix%i cell(s), %i KiB\n",
		gw, gh, gd, (int)( bytes / 1024 ) );
}

void R_CreateLightGridImage( world_t &worldData )
{
	R_BuildLightGridImageInternal( worldData, qfalse );
}

void R_UpdateLightGridImage( world_t &worldData )
{
	R_BuildLightGridImageInternal( worldData, qtrue );
}

struct dfwRenderData_s
{
	std::string baseName;
	uint64_t geometryHash = 0;
	bool hasSky = false;
	bool skyCubeIsExplicit = false;
	dfw::SkyData sky;
	image_t *skyCube = nullptr;
	std::vector<dfwHorizonRing_t> horizonRings;
	std::vector<dfw::IblProbe> probes;
	dfw::RoofDepthData roof;

	// Heap-owned LightGrid arrays so repeated .dfl hot reloads never leak hunk memory.
	std::vector<mgrid_t> lightGridData;
	std::vector<word> lightGridArray;
	std::vector<df3::dfl_runtime::HdrGridCell> lightGridDataHdr;
	std::vector<uint32_t> lightGridArray32;

	// Temporary linear HDR CPU copy of .dfl lightmap pages, populated during load
	// for surface sprite lighting and released right after R_BuildSurfaceSpritesVBO.
	struct CpuLightmapPage
	{
		uint32_t width = 0;
		uint32_t height = 0;
		std::vector<float> rgb;        // width * height * 3 linear RGB
		std::vector<float> directFrac; // width * height baked deluxe.a directness [0..0.85]
	};
	std::vector<CpuLightmapPage> cpuLightmaps;

	// Cluster BVH (world model 0)
	std::vector<dfw::BvhNode> clusterBvh;
	std::vector<uint32_t> clusterOrder;

	// Native .dfw clusters (1:1 with w.clusters; model 0..N contiguous) & GPU SoA VBO/IBO (WLD-08)
	std::vector<dfwCluster_t> clusters;
	std::vector<srfFlare_t> flares;
	dfwWorldVbo_t gpuWorldVbo{};

	// Compact CPU arrays indexed directly by global vertex/index IDs for decals
	// (R_MarkFragments), surface sprites, portal planes, and dynamic shader fallback.
	std::vector<float> cpuPositions;
	std::vector<float> cpuNormals;
	std::vector<float> cpuTangents;
	std::vector<float> cpuUv0;
	std::vector<float> cpuUv1;
	std::vector<float> cpuUv2;
	std::vector<uint8_t> cpuColors;
	std::vector<uint32_t> cpuIndices;

	// Area/cluster lookup BVH (replaces R_PointInLeaf for PVS)
	std::vector<dfw::AreaCell> areaCells;
	std::vector<dfw::BvhNode> areaBvh;
	std::vector<uint32_t> areaOrder;

	// Per-DFW-cluster (visCluster, area) pairs intersecting cluster AABB.
	// Empty range means no AREA cell overlaps this cluster (kept visible).
	struct ClusterVisRef
	{
		int32_t visCluster = -1;
		int32_t area = -1;
	};
	std::vector<ClusterVisRef> clusterVisRefs;
	std::vector<std::pair<uint32_t, uint32_t>> clusterVisRange;

	// MAP-01c: 3D vegetation & static prop instancing (optional INST chunk).
	dfw::InstanceData instances;
	std::vector<qhandle_t> instanceModelHandles;
	std::vector<uint32_t> instanceModelLodCounts;
	std::vector<df3::instancing::InstanceLight> instanceLights; // ENG-45: baked .dfl lightgrid per instance
	df3::instancing::CullScratch instanceCullScratch;
	std::vector<df3::instancing::GpuInstanceData> instanceGpuScratch;
	std::vector<df3::instancing::InstanceBatch> instanceBatchesScratch;
};

namespace
{

bool ResolveBaseName( const char *mapName, std::string &outBase )
{
	if ( !mapName || !mapName[0] )
		return false;
	std::string s( mapName );
	for ( char &c : s )
		c = ( c == '\\' ) ? '/' : (char)std::tolower( (unsigned char)c );
	if ( s.rfind( "maps/", 0 ) == 0 )
		s.erase( 0, 5 );
	else if ( s.rfind( "level/", 0 ) == 0 )
		s.erase( 0, 6 );
	if ( s.size() > 4 && ( s.compare( s.size() - 4, 4, ".bsp" ) == 0 ||
						   s.compare( s.size() - 4, 4, ".dfw" ) == 0 ) )
	{
		s.resize( s.size() - 4 );
	}
	if ( s.empty() )
		return false;
	outBase = std::move( s );
	return true;
}

inline bool PointInBox( const vec3_t p, const float mins[3], const float maxs[3] )
{
	return p[0] >= mins[0] && p[0] <= maxs[0] &&
		   p[1] >= mins[1] && p[1] <= maxs[1] &&
		   p[2] >= mins[2] && p[2] <= maxs[2];
}

inline bool BoxesOverlap( const float aMin[3], const float aMax[3], const float bMin[3], const float bMax[3] )
{
	return aMin[0] <= bMax[0] && aMax[0] >= bMin[0] &&
		   aMin[1] <= bMax[1] && aMax[1] >= bMin[1] &&
		   aMin[2] <= bMax[2] && aMax[2] >= bMin[2];
}

void ApplyDflLightGrid( const dfl::LightFile &lf, world_t &worldData, qboolean reuseGridImage )
{
	if ( !lf.hasGrid || lf.grid.palette.empty() || lf.grid.indices.empty() || !worldData.dfw )
		return;

	VectorCopy( lf.grid.origin, worldData.lightGridOrigin );
	VectorCopy( lf.grid.cellSize, worldData.lightGridSize );
	for ( int a = 0; a < 3; ++a )
	{
		worldData.lightGridInverseSize[a] = ( worldData.lightGridSize[a] > 0.0f )
												? ( 1.0f / worldData.lightGridSize[a] )
												: 0.0f;
		worldData.lightGridBounds[a] = (int)lf.grid.bounds[a];
	}

	worldData.dflBakerVersion = lf.bakerVersion;

	if ( lf.grid.format == dfl::LightGridFormat::F16Hdr )
	{
		// PBR-48: unclipped 4-style HDR lightgrid with uint32 palette indices.
		df3::dfl_runtime::BuildHdrLightGrid( lf.grid, worldData.dfw->lightGridDataHdr,
											 worldData.dfw->lightGridArray32 );
		worldData.dfw->lightGridData.clear();
		worldData.dfw->lightGridArray.clear();
		worldData.lightGridData = nullptr;
		worldData.lightGridArray = nullptr;
		worldData.lightGridDataHdr = worldData.dfw->lightGridDataHdr.data();
		worldData.lightGridArray32 = worldData.dfw->lightGridArray32.data();
		worldData.numGridDataElements = (int)worldData.dfw->lightGridDataHdr.size();
		worldData.numGridArrayElements = (int)worldData.dfw->lightGridArray32.size();
	}
	else
	{
		// FMT-19: U8 lightgrid path without legacy Q3 overbright shift (direct 0..255).
		const int numPal = std::min<int>( (int)lf.grid.palette.size(), 65535 );
		int gridSamples = 0, ambCeiling = 0, dirCeiling = 0;
		worldData.dfw->lightGridData.resize( (size_t)numPal );
		for ( int i = 0; i < numPal; ++i )
		{
			const auto &srcCell = lf.grid.palette[(size_t)i];
			mgrid_t &dstCell = worldData.dfw->lightGridData[(size_t)i];
			std::memcpy( dstCell.styles, srcCell.styles, 4 );
			std::memcpy( dstCell.latLong, srcCell.latLong, 2 );
			for ( int s = 0; s < MAXLIGHTMAPS; ++s )
			{
				for ( int c = 0; c < 3; ++c )
				{
					dstCell.ambientLight[s][c] = (byte)std::clamp( srcCell.ambient[s][c], 0.0f, 255.0f );
					dstCell.directLight[s][c] = (byte)std::clamp( srcCell.direct[s][c], 0.0f, 255.0f );
				}
				gridSamples++;
				if ( dstCell.ambientLight[s][0] == 255 || dstCell.ambientLight[s][1] == 255 || dstCell.ambientLight[s][2] == 255 )
					ambCeiling++;
				if ( dstCell.directLight[s][0] == 255 || dstCell.directLight[s][1] == 255 || dstCell.directLight[s][2] == 255 )
					dirCeiling++;
			}
		}
		if ( gridSamples > 0 )
		{
			CL_RefPrintf( PRINT_ALL, "lightgrid bake: %i sample(s), %.1f%% ambient on 255, %.1f%% directed on 255\n",
						  gridSamples, 100.0 * ambCeiling / gridSamples, 100.0 * dirCeiling / gridSamples );
			CL_RefPrintf( PRINT_ALL, "lightgrid shift: %i ambient cell(s), 0.0%% did not fit the overbright shift and were scaled down\n",
						  gridSamples );
			CL_RefPrintf( PRINT_ALL, "lightgrid shift: %i directed cell(s), 0.0%% did not fit the overbright shift and were scaled down\n",
						  gridSamples );
		}

		const int numArr = (int)lf.grid.indices.size();
		worldData.dfw->lightGridArray.resize( (size_t)numArr );
		for ( int i = 0; i < numArr; ++i )
		{
			const uint32_t idx = lf.grid.indices[(size_t)i];
			worldData.dfw->lightGridArray[(size_t)i] = ( idx < (uint32_t)numPal ) ? (word)idx : 0;
		}

		worldData.dfw->lightGridDataHdr.clear();
		worldData.dfw->lightGridArray32.clear();
		worldData.lightGridDataHdr = nullptr;
		worldData.lightGridArray32 = nullptr;
		worldData.numGridDataElements = numPal;
		worldData.lightGridData = worldData.dfw->lightGridData.data();
		worldData.numGridArrayElements = numArr;
		worldData.lightGridArray = worldData.dfw->lightGridArray.data();
	}

	if ( reuseGridImage )
		R_UpdateLightGridImage( worldData );
	else
		R_CreateLightGridImage( worldData );
}

void UploadDflLighting( const std::string &dflPath, uint64_t geometryHash, world_t &worldData )
{
	void *rawBuf = nullptr;
	const int fileLen = FS_ReadFile( dflPath.c_str(), &rawBuf );
	if ( fileLen <= 0 || !rawBuf )
		return;

	dfl::LightFile lf;
	std::string err;
	std::vector<std::string> warnings;
	const bool ok = dfl::ReadBytes( static_cast<const uint8_t *>( rawBuf ), (size_t)fileLen, geometryHash, lf, err,
									&warnings );
	FS_FreeFile( rawBuf );

	for ( const auto &w : warnings )
		CL_RefPrintf( PRINT_WARNING, "WARNING: %s: %s\n", dflPath.c_str(), w.c_str() );

	if ( !ok )
	{
		CL_RefPrintf( PRINT_WARNING, S_COLOR_RED "R_LoadWorldMap: %s: %s -- ignoring stale baked light\n",
					  dflPath.c_str(), err.c_str() );
		return;
	}

	worldData.dflBakerVersion = lf.bakerVersion;

	// 1. Lightmap pages (+ optional linear deluxe)
	const bool useHdrFloat16 = ( r_hdr && r_hdr->integer != 0 );
	const float retailShiftScale = 1.0f;
	const int lmVkFormat = useHdrFloat16 ? (int)VK_FORMAT_R16G16B16A16_SFLOAT : (int)VK_FORMAT_R8G8B8A8_UNORM;
	const int deluxeVkFormat = ( lf.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear && useHdrFloat16 )
								   ? (int)VK_FORMAT_R16G16B16A16_SFLOAT
								   : (int)VK_FORMAT_R8G8B8A8_UNORM;

	tr.worldInternalLightmapping = qfalse;
	tr.worldDeluxeMapping = lf.hasDeluxe ? qtrue : qfalse;
	tr.hdrLighting = ( lf.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear ) ? qtrue : qfalse;

	const int numPages = std::min<int>( (int)lf.pages.size(), MAX_LIGHTMAPS );
	tr.numLightmaps = numPages;
	tr.lightmaps = ( numPages > 0 ) ? (image_t **)R_Hunk_Alloc( (size_t)numPages * sizeof( image_t * ), h_low ) : nullptr;
	tr.deluxemaps = ( numPages > 0 && lf.hasDeluxe )
						? (image_t **)R_Hunk_Alloc( (size_t)numPages * sizeof( image_t * ), h_low )
						: nullptr;
	const imgFlags_t lmFlags =
		IMGFLAG_NOLIGHTSCALE | IMGFLAG_NO_COMPRESSION | IMGFLAG_LIGHTMAP | IMGFLAG_NOSCALE | IMGFLAG_CLAMPTOEDGE;
	const imgFlags_t deluxeFlags = lmFlags | IMGFLAG_LINEAR;

	std::vector<uint8_t> lmBytes;
	std::vector<uint8_t> delBytes;
	int bpp = 0;
	if ( worldData.dfw )
	{
		worldData.dfw->cpuLightmaps.clear();
		worldData.dfw->cpuLightmaps.resize( (size_t)numPages );
	}
	for ( int i = 0; i < numPages; ++i )
	{
		const auto &page = lf.pages[(size_t)i];
		df3::dfl_runtime::DecodeLightmapPage( lf, page, useHdrFloat16, retailShiftScale, lmBytes, bpp );
		tr.lightmaps[i] = R_CreateImage( va( "*lightmap%d", i ), lmBytes.data(), (int)page.width, (int)page.height,
										 lmFlags, lmVkFormat, 0 );

		if ( worldData.dfw && page.width > 0 && page.height > 0 )
		{
			auto &cpuPage = worldData.dfw->cpuLightmaps[(size_t)i];
			cpuPage.width = page.width;
			cpuPage.height = page.height;
			const size_t texels = (size_t)page.width * (size_t)page.height;
			cpuPage.rgb.resize( texels * 3u );
			if ( lf.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear &&
				 page.pixels.size() >= texels * 8u )
			{
				for ( size_t t = 0; t < texels; ++t )
				{
					const size_t base = t * 8u;
					for ( int c = 0; c < 3; ++c )
					{
						const uint16_t h = (uint16_t)page.pixels[base + (size_t)c * 2u] |
										   ( (uint16_t)page.pixels[base + (size_t)c * 2u + 1u] << 8 );
						const float f = dfl::HalfToFloat( h );
						cpuPage.rgb[t * 3u + (size_t)c] = ( std::isfinite( f ) && f > 0.0f ) ? f : 0.0f;
					}
				}
			}
			else if ( page.pixels.size() >= texels * 4u )
			{
				const float inv255 = retailShiftScale / 255.0f;
				for ( size_t t = 0; t < texels; ++t )
				{
					const size_t base = t * 4u;
					for ( int c = 0; c < 3; ++c )
					{
						cpuPage.rgb[t * 3u + (size_t)c] = (float)page.pixels[base + (size_t)c] * inv255;
					}
				}
			}
		}

		if ( lf.hasDeluxe && !page.deluxe.empty() )
		{
			df3::dfl_runtime::DecodeDeluxemapPage( lf, page, useHdrFloat16, delBytes, bpp );
			tr.deluxemaps[i] = R_CreateImage( va( "*deluxemap%d", i ), delBytes.data(), (int)page.width,
											  (int)page.height, deluxeFlags, deluxeVkFormat, 0 );

			if ( worldData.dfw && page.width > 0 && page.height > 0 )
			{
				auto &cpuPage = worldData.dfw->cpuLightmaps[(size_t)i];
				const size_t texels = (size_t)page.width * (size_t)page.height;
				cpuPage.directFrac.resize( texels, 0.70f );
				if ( lf.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear &&
					 page.deluxe.size() >= texels * 8u )
				{
					for ( size_t t = 0; t < texels; ++t )
					{
						const size_t base = t * 8u + 6u;
						const uint16_t h = (uint16_t)page.deluxe[base] |
										   ( (uint16_t)page.deluxe[base + 1u] << 8 );
						const float f = dfl::HalfToFloat( h );
						cpuPage.directFrac[t] = ( std::isfinite( f ) && f >= 0.0f )
							? std::clamp( f, 0.0f, 1.0f )
							: 0.70f;
					}
				}
				else if ( page.deluxe.size() >= texels * 4u )
				{
					for ( size_t t = 0; t < texels; ++t )
					{
						const float a = (float)page.deluxe[t * 4u + 3u] * ( 1.0f / 255.0f );
						cpuPage.directFrac[t] = ( a > 0.95f ) ? 0.70f : std::clamp( a, 0.0f, 0.85f );
					}
				}
			}
		}
	}

	// 2. 4-style LightGrid (PBR-48: native F16Hdr + uint32 array, U8Retail fallback)
	ApplyDflLightGrid( lf, worldData, qfalse );

	CL_RefPrintf( PRINT_ALL, "R_LoadWorldMap: loaded %s (baker=%u pages=%i hdr=%i deluxe=%i grid=%i gridHdr=%i)\n",
				  dflPath.c_str(), lf.bakerVersion, numPages, useHdrFloat16 ? 1 : 0, lf.hasDeluxe ? 1 : 0,
				  worldData.numGridArrayElements, ( worldData.lightGridDataHdr != nullptr ) ? 1 : 0 );
}

// ENG-45 (BUG-13): Precompute per-instance .dfl 3D lightgrid lighting for all
// SF_DFW_INSTANCES vegetation/prop instances once on map load and .dfl hot-reload.
void RebuildDfwInstanceLights( world_t &worldData )
{
	if ( !worldData.dfw )
		return;
	auto &d = *worldData.dfw;
	const size_t nInst = d.instances.instances.size();
	d.instanceLights.assign( nInst, df3::instancing::InstanceLight{} );
	if ( nInst == 0u || !worldData.lightGridDataHdr || !worldData.lightGridArray32 )
		return;

	uint8_t styles[64][4];
	std::memcpy( styles, styleColors, sizeof( styles ) );
	if ( styles[0][0] == 0 && styles[0][1] == 0 && styles[0][2] == 0 )
	{
		for ( int s = 0; s < 64; ++s )
			styles[s][0] = styles[s][1] = styles[s][2] = styles[s][3] = 255;
	}

	const float ambCvar = ( r_ambientScale && r_ambientScale->value >= 0.0f ) ? r_ambientScale->value : 0.6f;
	const float dirCvar = ( r_directedScale && r_directedScale->value >= 0.0f ) ? r_directedScale->value : 1.0f;
	const float hdrAmbientScale = ( worldData.dflBakerVersion >= 1u )
		? ( ambCvar * ( 1.0f / 0.6f ) )
		: ambCvar;

	const size_t nModels = d.instances.models.size();
	std::vector<std::array<float, 6>> modelLocalBounds( nModels );
	for ( size_t m = 0; m < nModels; ++m )
	{
		const auto &im = d.instances.models[m];
		const bool hasImBounds =
			( im.boundsMax[0] > im.boundsMin[0] ) ||
			( im.boundsMax[1] > im.boundsMin[1] ) ||
			( im.boundsMax[2] > im.boundsMin[2] );
		if ( hasImBounds )
		{
			modelLocalBounds[m] = {
				im.boundsMin[0], im.boundsMin[1], im.boundsMin[2],
				im.boundsMax[0], im.boundsMax[1], im.boundsMax[2]
			};
		}
		else if ( m < d.instanceModelHandles.size() && d.instanceModelHandles[m] > 0 )
		{
			vec3_t mn, mx;
			R_ModelBounds( d.instanceModelHandles[m], mn, mx );
			modelLocalBounds[m] = { mn[0], mn[1], mn[2], mx[0], mx[1], mx[2] };
		}
		else
		{
			modelLocalBounds[m] = { -16.0f, -16.0f, 0.0f, 16.0f, 16.0f, 48.0f };
		}
	}

	constexpr float kInv255 = 1.0f / 255.0f;
	for ( size_t i = 0; i < nInst; ++i )
	{
		const auto &inst = d.instances.instances[i];
		const float orig[3] = { inst.transform[3], inst.transform[7], inst.transform[11] };
		const float axis[3][3] = {
			{ inst.transform[0], inst.transform[4], inst.transform[8] },
			{ inst.transform[1], inst.transform[5], inst.transform[9] },
			{ inst.transform[2], inst.transform[6], inst.transform[10] },
		};
		float wMin[3], wMax[3];
		if ( inst.modelIdx < nModels )
		{
			const auto &lb = modelLocalBounds[inst.modelIdx];
			const float lMin[3] = { lb[0], lb[1], lb[2] };
			const float lMax[3] = { lb[3], lb[4], lb[5] };
			df3::char_shadows::ComputeEntityWorldAabb( orig, axis, lMin, lMax, wMin, wMax );
		}
		else
		{
			const float r = ( inst.cullRadius > 0.0f ) ? inst.cullRadius : 32.0f;
			for ( int a = 0; a < 3; ++a )
			{
				wMin[a] = orig[a] - r;
				wMax[a] = orig[a] + r;
			}
		}

		float amb255[3] = { 0.0f, 0.0f, 0.0f };
		float dir255[3] = { 0.0f, 0.0f, 0.0f };
		float dirVec[3] = { 0.0f, 0.0f, 1.0f };
		df3::dfl_runtime::SampleHdrLightGridBounds(
			worldData.lightGridOrigin, worldData.lightGridInverseSize, worldData.lightGridBounds,
			worldData.lightGridDataHdr, static_cast<uint32_t>( worldData.numGridDataElements ),
			worldData.lightGridArray32, static_cast<uint32_t>( worldData.numGridArrayElements ),
			wMin, wMax, styles, hdrAmbientScale, dirCvar,
			amb255, dir255, dirVec );

		auto &dst = d.instanceLights[i];
		dst.ambientLight[0] = amb255[0] * kInv255;
		dst.ambientLight[1] = amb255[1] * kInv255;
		dst.ambientLight[2] = amb255[2] * kInv255;
		dst.ambientLight[3] = 1.0f;
		dst.directedLight[0] = dir255[0] * kInv255;
		dst.directedLight[1] = dir255[1] * kInv255;
		dst.directedLight[2] = dir255[2] * kInv255;
		dst.directedLight[3] = 0.0f;
		dst.lightDir[0] = dirVec[0];
		dst.lightDir[1] = dirVec[1];
		dst.lightDir[2] = dirVec[2];
		dst.lightDir[3] = 0.0f;
	}
}

} // namespace

void R_FreeDfwWorldData( world_t &worldData )
{
	if ( worldData.dfw )
	{
		delete worldData.dfw;
		worldData.dfw = nullptr;
	}
}

qboolean R_TryLoadDfwWorldMap( const char *name, world_t &worldData, int index )
{
	std::string baseName;
	if ( !ResolveBaseName( name, baseName ) )
		return qfalse;

	const std::string dfwPath = "level/" + baseName + ".dfw";
	void *rawBuf = nullptr;
	const int fileLen = FS_ReadFile( dfwPath.c_str(), &rawBuf );
	if ( fileLen <= 0 || !rawBuf )
		return qfalse;

	dfw::World w;
	std::string err;
	std::vector<std::string> warnings;
	dfw::ReadOptions readOpts;
	readOpts.skipCollision = true;
	const bool ok = dfw::ReadBytes( static_cast<const uint8_t *>( rawBuf ), (size_t)fileLen, w, err, &warnings, readOpts );
	FS_FreeFile( rawBuf );

	for ( const auto &warn : warnings )
		CL_RefPrintf( PRINT_WARNING, "WARNING: %s: %s\n", dfwPath.c_str(), warn.c_str() );

	if ( !ok )
	{
		Com_Error( ERR_DROP, "RE_LoadWorldMap: %s: %s", dfwPath.c_str(), err.c_str() );
		return qfalse;
	}

	R_FreeDfwWorldData( worldData );
	worldData = {};
	Q_strncpyz( worldData.name, dfwPath.c_str(), sizeof( worldData.name ) );
	Q_strncpyz( worldData.baseName, baseName.c_str(), sizeof( worldData.baseName ) );
	Q_strncpyz( tr.worldDir, ("maps/" + baseName).c_str(), sizeof( tr.worldDir ) );

	// Allocate heap-owned DFW render data before lighting so lightGrid arrays live here.
	auto *dfwData = new dfwRenderData_s();
	dfwData->baseName = baseName;
	dfwData->geometryHash = w.info.geometryHash;
	dfwData->hasSky = w.hasSky;
	dfwData->sky = w.sky;
	dfwData->probes = w.probes;
	if ( w.roof.width > 0 && w.roof.height > 0 &&
		 w.roof.roofZ.size() == (size_t)w.roof.width * (size_t)w.roof.height )
	{
		dfwData->roof = std::move( w.roof );
	}
	else
	{
		dfw::BuildRoofDepthMap( w, dfwData->roof );
	}
	dfwData->instances = std::move( w.instances );
	if ( !dfwData->instances.models.empty() )
	{
		dfwData->instanceModelHandles.resize( dfwData->instances.models.size(), 0 );
		dfwData->instanceModelLodCounts.resize( dfwData->instances.models.size(), 1u );
		for ( size_t i = 0; i < dfwData->instances.models.size(); ++i )
		{
			const std::string &mpath = dfwData->instances.models[i].path;
			if ( !mpath.empty() )
			{
				const qhandle_t h = RE_RegisterModel( mpath.c_str() );
				dfwData->instanceModelHandles[i] = h;
				if ( h > 0 )
					dfwData->instanceModelLodCounts[i] = R_DfoGetModelLodCount( h );
			}
		}
	}
	worldData.dfw = dfwData;

	// SKY-09: build FMT-03 sky cubemap (explicit 6-face cubemap or HDR gradient
	// + sun from SkyData) and apply map sun parameters directly from the .dfw.
	// Indoor skyportal/caulk maps carry SkyData defaults (daytime blue gradient + overhead sun)
	// with no real outdoor skybox; skip synthetic sky IBL and sun injection for them.
	if ( !index && dfwData->hasSky )
	{
		const bool isPortalOrCaulkSky =
			dfwData->sky.cubemap.empty() &&
			( Q_stristr( dfwData->sky.skyMaterial.c_str(), "skyportal" ) != nullptr ||
			  Q_stristr( dfwData->sky.skyMaterial.c_str(), "caulk" ) != nullptr ||
			  Q_stristr( dfwData->sky.skyMaterial.c_str(), "nightsky" ) != nullptr );
		if ( !dfwData->sky.cubemap.empty() )
		{
			dfwData->skyCube = R_BuildSkyCubemap( dfwData->sky.cubemap.c_str() );
			if ( dfwData->skyCube == nullptr )
			{
				R_FreeDfwWorldData( worldData );
				Com_Error( ERR_DROP, "SKY-09: failed to build DFW sky cubemap '%s' for %s",
						   w.sky.cubemap.c_str(), dfwPath.c_str() );
				return qfalse;
			}
			dfwData->skyCubeIsExplicit = true;
		}
		else if ( !isPortalOrCaulkSky )
		{
			const dfw::OrbitalPlanetData *orbital =
				( ( dfwData->sky.flags & dfw::kSkyFlagOrbitalPlanet ) != 0u ) ? &dfwData->sky.orbital : nullptr;
			dfwData->skyCube = R_BuildGradientSkyCubemap(
				va( "*dfwsky_%s", baseName.c_str() ),
				dfwData->sky.zenithColor,
				dfwData->sky.horizonColor,
				dfwData->sky.sunDir,
				dfwData->sky.sunColor,
				orbital );
			dfwData->skyCubeIsExplicit = false;
		}
		else
		{
			dfwData->skyCube = nullptr;
			dfwData->skyCubeIsExplicit = false;
		}

		const float sLen = VectorLength( dfwData->sky.sunDir );
		if ( !isPortalOrCaulkSky && sLen > 0.5f &&
			 ( dfwData->sky.sunColor[0] > 0.0f || dfwData->sky.sunColor[1] > 0.0f || dfwData->sky.sunColor[2] > 0.0f ) )
		{
			VectorScale( dfwData->sky.sunDir, 1.0f / sLen, tr.sunDirection );
			// tr_backend.cpp scales tr.sunLight by (1/255) when uploading uniform.sunColor.
			VectorScale( dfwData->sky.sunColor, 255.0f, tr.sunLight );
		}
		else if ( isPortalOrCaulkSky )
		{
			VectorClear( tr.sunLight );
		}

		// SKY-10: resolve 2.5D cylindrical distant horizon rings once at map load
		// and sort back-to-front by radius descending.
		if ( !dfwData->sky.horizonLayers.empty() )
		{
			std::vector<df3::sky_horizon::RingSortKey> order;
			order.reserve( dfwData->sky.horizonLayers.size() );
			for ( uint32_t hi = 0; hi < dfwData->sky.horizonLayers.size(); ++hi )
			{
				const auto &hl = dfwData->sky.horizonLayers[hi];
				if ( hl.texture.empty() || hl.radius <= 0.0f )
					continue;
				order.push_back( { hl.radius, hi } );
			}
			df3::sky_horizon::SortRingsBackToFront( order );

			dfwData->horizonRings.reserve( order.size() );
			for ( const auto &key : order )
			{
				const auto &hl = dfwData->sky.horizonLayers[key.sourceIndex];
				image_t *tex = R_FindImageFile( hl.texture.c_str(), IMGFLAG_MIPMAP, 0 );
				if ( tex == nullptr )
				{
					CL_RefPrintf( PRINT_WARNING, "SKY-10: horizon layer texture '%s' not found\n",
								  hl.texture.c_str() );
					continue;
				}
				image_t *emissive = nullptr;
				if ( !hl.emissive.empty() )
				{
					emissive = R_FindImageFile( hl.emissive.c_str(), IMGFLAG_MIPMAP, 0 );
				}
				dfwHorizonRing_t ring{};
				ring.texture = tex;
				ring.emissive = emissive;
				ring.radius = hl.radius;
				ring.heightOffset = hl.heightOffset;
				ring.parallaxFactor = hl.parallaxFactor;
				ring.fogDensityScale = hl.fogDensityScale;
				dfwData->horizonRings.push_back( ring );
			}
		}
	}

	// 2. External baked lighting (.dfl) - lightmaps, deluxe, and 4-style lightgrid.
	if ( !index )
	{
		tr.numLightmaps = 0;
		const std::string dflPath = "light/" + baseName + ".dfl";
		UploadDflLighting( dflPath, w.info.geometryHash, worldData );
		RebuildDfwInstanceLights( worldData );
	}

	// 3. Fogs (+1 slot for fog 0 = "no fog", +2 spare slots: live `fog` look-dev + nightvision)
	worldData.numfogs = (int)w.fogs.size() + 1;
	worldData.fogs = (fog_t *)R_Hunk_Alloc( (size_t)( worldData.numfogs + 2 ) * sizeof( fog_t ), h_low );
	worldData.globalFog = ( w.globalFog >= 0 && w.globalFog < (int)w.fogs.size() ) ? ( w.globalFog + 1 ) : -1;
	for ( size_t i = 0; i < w.fogs.size(); ++i )
	{
		const auto &sf = w.fogs[i];
		fog_t &df = worldData.fogs[i + 1];

		// VOL-28: read color & depthForOpaque directly from dfw::FogVolume when
		// present; only touch legacy R_FindShader(sf.material)->fogParms if unset.
		float fbColor[3] = { 0.0f, 0.0f, 0.0f };
		float fbDepth = 0.0f;
		if ( sf.depthForOpaque <= 0.0f && !sf.material.empty() )
		{
			shader_t *fsh = R_FindShader( sf.material.c_str(), lightmapsNone, stylesDefault, qtrue );
			if ( fsh )
			{
				VectorCopy( fsh->fogParms.color, fbColor );
				fbDepth = fsh->fogParms.depthForOpaque;
			}
		}
		dfw::ResolveFogVolumeParams( sf, fbColor, fbDepth, df.parms.color, df.parms.depthForOpaque );

		df.colorInt = ColorBytes4( df.parms.color[0] * tr.identityLight, df.parms.color[1] * tr.identityLight,
								   df.parms.color[2] * tr.identityLight, 1.0f );
		for ( int c = 0; c < 4; ++c )
		{
			const unsigned byteVal = ( df.colorInt >> ( c * 8 ) ) & 255u;
			df.colorRGBA[c] = (unsigned char)byteVal;
			df.color[c] = (float)byteVal / 255.0f;
		}
		const float safeDepth = ( df.parms.depthForOpaque < 1.0f ) ? 1.0f : df.parms.depthForOpaque;
		df.tcScale = 1.0f / ( safeDepth * 8.0f );
		df.originalBrushNumber = ( worldData.globalFog == (int)i + 1 ) ? -1 : (int)i;
		VectorCopy( sf.mins, df.bounds[0] );
		VectorCopy( sf.maxs, df.bounds[1] );
		df.hasSurface = sf.hasSurface ? qtrue : qfalse;
		if ( sf.hasSurface )
		{
			df.surface[0] = sf.surfacePlane[0];
			df.surface[1] = sf.surfacePlane[1];
			df.surface[2] = sf.surfacePlane[2];
			df.surface[3] = sf.surfacePlane[3];
		}
	}

	// 4. Resolve shaders per cluster and pack directly into a single GPU SoA VBO + 32-bit IBO (WLD-08).
	const size_t numClusters = w.clusters.size();
	std::vector<shader_t *> clusterShaders( numClusters, tr.defaultShader );
	std::vector<int> clusterFogs( numClusters, 0 );
	std::vector<uint8_t> clusterAutoSprites( numClusters, 0 );

	for ( size_t clIdx = 0; clIdx < numClusters; ++clIdx )
	{
		const auto &cl = w.clusters[clIdx];
		const char *matName = ( cl.materialIdx < w.materials.size() )
								  ? w.materials[cl.materialIdx].name.c_str()
								  : "default";

		int lmIdx[MAXLIGHTMAPS] = { LIGHTMAP_NONE, LIGHTMAP_NONE, LIGHTMAP_NONE, LIGHTMAP_NONE };
		byte lmStyles[MAXLIGHTMAPS] = { LS_NONE, LS_NONE, LS_NONE, LS_NONE };
		byte vStyles[MAXLIGHTMAPS] = { LS_NORMAL, LS_NONE, LS_NONE, LS_NONE };
		int ln = DfwResolveClusterLightmap(
			cl.modelIdx, (int)cl.lightmapNum, cl.attrBits,
			tr.numLightmaps, LIGHTMAP_NONE, LIGHTMAP_BY_VERTEX );
		if ( ln >= 0 && ln < tr.numLightmaps && tr.lightmaps[ln] &&
			 DfwClusterHasSubpixelAutoLm( cl, tr.lightmaps[ln]->width, tr.lightmaps[ln]->height ) )
		{
			ln = LIGHTMAP_BY_VERTEX;
		}
		lmIdx[0] = ln;
		if ( ln >= 0 )
			lmStyles[0] = LS_NORMAL;
		const int *useLm = lmIdx;
		const byte *useStyles = lmStyles;
		if ( lmIdx[0] == LIGHTMAP_BY_VERTEX || lmIdx[0] == LIGHTMAP_NONE || r_vertexLight->integer ||
			 tr.numLightmaps == 0 )
		{
			if ( r_vertexLight->integer || tr.numLightmaps == 0 )
				useLm = lightmapsVertex;
			useStyles = vStyles;
		}
		shader_t *sh = R_FindShader( matName, useLm, useStyles, qtrue );
		const bool isSkyMat = ( cl.materialIdx < w.materials.size() ) &&
							  ( ( w.materials[cl.materialIdx].surfaceFlags & dfw::kSurfSky ) != 0 );
		if ( isSkyMat && dfwData->hasSky && !sh->isSky && tr.dfwSkyShader != nullptr )
		{
			// SKY-09: FMT-03 map defines sky in SKY_ chunk without legacy skyParms.
			sh = tr.dfwSkyShader;
		}
		if ( r_liquids->integer && !sh->liquidOverridden && sh->liquidType == LIQUID_NONE &&
			 cl.materialIdx < w.materials.size() )
		{
			const uint32_t cf = w.materials[cl.materialIdx].contentFlags;
			if ( cf & CONTENTS_LAVA )
				sh->liquidType = LIQUID_LAVA;
			else if ( cf & CONTENTS_SLIME )
				sh->liquidType = LIQUID_SLIME;
			else if ( cf & CONTENTS_WATER )
				sh->liquidType = LIQUID_WATER;
			if ( sh->liquidType != LIQUID_NONE ) {
				if ( !sh->hasLiquidParams || !sh->liquidParams.hasOverrides ) {
					sh->liquidParams = df3::dfm::DefaultLiquidParams( R_ToDfmLiquidKind( sh->liquidType ) );
					sh->hasLiquidParams = qtrue;
				}
				// Ensure promoted liquids render after vk_depth_resolve() so scene depth/color
				// are populated and excluded from the opaque depth prepass (M-03).
				sh->depthPrepass = DEPTHPREPASS_SKIP;
				if ( sh->sort < SOFT_PARTICLE_INSERT_POINT ) {
					sh->sort = SOFT_PARTICLE_INSERT_POINT;
					int sIdx = sh->sortedIndex;
					while ( sIdx >= 0 && sIdx + 1 < tr.numShaders && tr.sortedShaders[sIdx] == sh &&
							tr.sortedShaders[sIdx + 1]->sort < sh->sort ) {
						tr.sortedShaders[sIdx] = tr.sortedShaders[sIdx + 1];
						tr.sortedShaders[sIdx]->sortedIndex = sIdx;
						sIdx++;
					}
					if ( sIdx >= 0 && sIdx < tr.numShaders ) {
						tr.sortedShaders[sIdx] = sh;
						sh->sortedIndex = sIdx;
					}
				}
			}
		}
		if ( sh->defaultShader )
			sh = tr.defaultShader;

		clusterShaders[clIdx] = sh;
		// BUG-7: world clusters without an explicit local fog brush inherit worldData.globalFog.
		clusterFogs[clIdx] = ( cl.fogNum >= 0 && cl.fogNum < (int)w.fogs.size() )
			? ( cl.fogNum + 1 )
			: ( ( worldData.globalFog > 0 ) ? worldData.globalFog : 0 );

		for ( int di = 0; di < sh->numDeforms; ++di )
		{
			if ( sh->deforms[di] && sh->deforms[di]->deformation == DEFORM_AUTOSPRITE )
			{
				clusterAutoSprites[clIdx] = 1;
				break;
			}
		}
	}

	// FMT-19: .dfw vertex colors are direct (no Q3 overbright shift).
	DfwPackedWorldVbo packed = DfwPackWorldVbo( w, clusterAutoSprites, (uint8_t)tr.identityLightByte );

	// Store compact CPU streams for decals, surface sprites, portals, and dynamic shader streaming.
	dfwData->cpuPositions = std::move( packed.cpuPositions );
	dfwData->cpuNormals = std::move( packed.cpuNormals );
	dfwData->cpuTangents = std::move( packed.cpuTangents );
	dfwData->cpuUv0 = std::move( packed.cpuUv0 );
	dfwData->cpuUv1 = std::move( packed.cpuUv1 );
	dfwData->cpuUv2 = std::move( packed.cpuUv2 );
	dfwData->cpuColors = std::move( packed.cpuColors );
	dfwData->cpuIndices = std::move( packed.indices );

	// Upload single device-local SoA VBO and 32-bit IBO directly from packed .dfw geometry.
	std::memset( &dfwData->gpuWorldVbo, 0, sizeof( dfwData->gpuWorldVbo ) );
	dfwData->gpuWorldVbo.totalVertices = packed.layout.totalVertices;
	dfwData->gpuWorldVbo.xyzOffset = packed.layout.xyzOffset;
	dfwData->gpuWorldVbo.normalOffset = packed.layout.normalOffset;
	dfwData->gpuWorldVbo.tangentOffset = packed.layout.tangentOffset;
	dfwData->gpuWorldVbo.lightdirOffset = packed.layout.lightdirOffset;
	dfwData->gpuWorldVbo.uv0Offset = packed.layout.uv0Offset;
	dfwData->gpuWorldVbo.uv1Offset = packed.layout.uv1Offset;
	dfwData->gpuWorldVbo.uv2Offset = packed.layout.uv2Offset;
	dfwData->gpuWorldVbo.colorExactOffset = packed.layout.colorExactOffset;
	dfwData->gpuWorldVbo.colorExactOpaqueOffset = packed.layout.colorExactOpaqueOffset;
	dfwData->gpuWorldVbo.colorVertexOffset = packed.layout.colorVertexOffset;
	dfwData->gpuWorldVbo.colorVertexOpaqueOffset = packed.layout.colorVertexOpaqueOffset;
	dfwData->gpuWorldVbo.colorWhiteOffset = packed.layout.colorWhiteOffset;
	dfwData->gpuWorldVbo.colorIdentityOffset = packed.layout.colorIdentityOffset;

#ifdef USE_VBO
	if ( !packed.vertexBytes.empty() && !dfwData->cpuIndices.empty() &&
		 packed.vertexBytes.size() <= (size_t)INT_MAX &&
		 dfwData->cpuIndices.size() * sizeof( uint32_t ) <= (size_t)INT_MAX )
	{
		dfwData->gpuWorldVbo.vbo = R_CreateVBO(
			va( "dfw_world_%s", baseName.c_str() ),
			packed.vertexBytes.data(),
			(int)packed.vertexBytes.size() );
		dfwData->gpuWorldVbo.ibo = R_CreateIBO(
			va( "dfw_world_%s", baseName.c_str() ),
			reinterpret_cast<const byte *>( dfwData->cpuIndices.data() ),
			(int)( dfwData->cpuIndices.size() * sizeof( uint32_t ) ) );
	}
#endif

	// Build native dfwCluster_t array (1:1 with w.clusters; zero legacy msurface_t/srfTriangles_t).
	dfwData->clusters.resize( numClusters );
	for ( size_t clIdx = 0; clIdx < numClusters; ++clIdx )
	{
		const auto &srcCl = w.clusters[clIdx];
		const auto &pm = packed.clusters[clIdx];
		dfwCluster_t &dst = dfwData->clusters[clIdx];
		std::memset( &dst, 0, sizeof( dst ) );
		dst.surfaceType = SF_DFW_CLUSTER;
		dst.clusterIndex = (uint32_t)clIdx;
		dst.baseVertex = pm.baseVertex;
		dst.numVertices = pm.numVertices;
		dst.lodCount = std::min<uint32_t>( pm.lodCount, DFW_CLUSTER_MAX_LODS );
		for ( uint32_t li = 0; li < dst.lodCount; ++li )
		{
			dst.lods[li].firstIndex = pm.lods[li].firstIndex;
			dst.lods[li].numIndexes = pm.lods[li].numIndexes;
			dst.lods[li].maxError = pm.lods[li].maxError;
		}
		dst.surfaceFlags = srcCl.surfaceFlags;
		if ( srcCl.materialIdx < w.materials.size() )
			dst.surfaceFlags |= w.materials[srcCl.materialIdx].surfaceFlags;
		dst.collapsedAutoSprite = pm.collapsedAutoSprite ? qtrue : qfalse;
		dst.shader = clusterShaders[clIdx];
		dst.fogIndex = clusterFogs[clIdx];
		dst.cubemapIndex = 0;
		VectorCopy( pm.boundsMin, dst.bounds[0] );
		VectorCopy( pm.boundsMax, dst.bounds[1] );
	}

	// Preserve optional world flares on dfwData.
	dfwData->flares.reserve( w.flares.size() );
	for ( const auto &fl : w.flares )
	{
		srfFlare_t sf{};
		sf.surfaceType = SF_FLARE;
		VectorCopy( fl.origin, sf.origin );
		VectorCopy( fl.normal, sf.normal );
		VectorCopy( fl.color, sf.color );
		const char *matName = ( fl.materialIdx < w.materials.size() )
								  ? w.materials[fl.materialIdx].name.c_str()
								  : "default";
		sf.shader = R_FindShader( matName, lightmapsNone, stylesDefault, qtrue );
		dfwData->flares.push_back( sf );
	}

	worldData.clusters = dfwData->clusters.empty() ? nullptr : dfwData->clusters.data();
	worldData.numWorldClusters = (int)dfwData->clusters.size();

	// RND-01: Harvest emissive console/terminal screen clusters into spatially merged bounce lights.
	worldData.numScreenLights = 0;
	worldData.screenLights = nullptr;
	if ( !index && !dfwData->clusters.empty() )
	{
		std::vector<df3::pbr_specialty::ScreenLightCandidate> rawScreens;
		std::vector<uint32_t> rawClusterIdx;
		for ( size_t clIdx = 0; clIdx < dfwData->clusters.size(); ++clIdx )
		{
			dfwCluster_t &cl = dfwData->clusters[clIdx];
			cl.crtState = 0;
			if ( !cl.shader || !cl.shader->isCrtScreen || cl.numVertices == 0 )
				continue;
			// Skip tiny decorative pips or massive non-console sky/backdrop geometry.
			const float dx = cl.bounds[1][0] - cl.bounds[0][0];
			const float dy = cl.bounds[1][1] - cl.bounds[0][1];
			const float dz = cl.bounds[1][2] - cl.bounds[0][2];
			const float diag = std::sqrt( dx * dx + dy * dy + dz * dz );
			if ( diag < 14.0f || diag > 420.0f )
				continue;

			float nx = 0.0f, ny = 0.0f, nz = 0.0f;
			const uint32_t totalNormVerts = static_cast<uint32_t>( dfwData->cpuNormals.size() / 3 );
			const uint32_t maxV = std::min<uint32_t>( cl.baseVertex + cl.numVertices, totalNormVerts );
			for ( uint32_t vi = cl.baseVertex; vi < maxV; ++vi )
			{
				nx += dfwData->cpuNormals[static_cast<size_t>( vi ) * 3 + 0];
				ny += dfwData->cpuNormals[static_cast<size_t>( vi ) * 3 + 1];
				nz += dfwData->cpuNormals[static_cast<size_t>( vi ) * 3 + 2];
			}
			const float nLen = std::sqrt( nx * nx + ny * ny + nz * nz );
			if ( nLen > 1e-3f )
			{
				nx /= nLen; ny /= nLen; nz /= nLen;
			}
			else
			{
				nx = 0.0f; ny = 0.0f; nz = 1.0f;
			}

			df3::pbr_specialty::ScreenLightCandidate cand{};
			cand.origin[0] = ( cl.bounds[0][0] + cl.bounds[1][0] ) * 0.5f + nx * 20.0f;
			cand.origin[1] = ( cl.bounds[0][1] + cl.bounds[1][1] ) * 0.5f + ny * 20.0f;
			cand.origin[2] = ( cl.bounds[0][2] + cl.bounds[1][2] ) * 0.5f + nz * 20.0f;
			cand.radius = std::clamp( 88.0f + diag * 0.45f, 96.0f, 168.0f );
			df3::pbr_specialty::ClassifyScreenLightTint( cl.shader->name, cand.color );
			rawScreens.push_back( cand );
			rawClusterIdx.push_back( static_cast<uint32_t>( clIdx ) );
		}
		// Spatial merge without a 64-light ceiling so large ship decks track all console lights.
		constexpr size_t kMaxDfwScreenLights = 512;
		constexpr float kMergeDistSq = 72.0f * 72.0f;
		std::vector<df3::pbr_specialty::ScreenLightCandidate> merged;
		std::vector<uint32_t> mergedClusterIdx;
		std::vector<int> mergeCounts;
		for ( size_t ri = 0; ri < rawScreens.size(); ++ri )
		{
			const auto &cand = rawScreens[ri];
			int mergedIdx = -1;
			for ( size_t mi = 0; mi < merged.size(); ++mi )
			{
				const float ddx = cand.origin[0] - merged[mi].origin[0];
				const float ddy = cand.origin[1] - merged[mi].origin[1];
				const float ddz = cand.origin[2] - merged[mi].origin[2];
				if ( ddx * ddx + ddy * ddy + ddz * ddz <= kMergeDistSq )
				{
					mergedIdx = static_cast<int>( mi );
					break;
				}
			}
			if ( mergedIdx >= 0 )
			{
				const int prev = mergeCounts[static_cast<size_t>( mergedIdx )];
				const float inv = 1.0f / static_cast<float>( prev + 1 );
				auto &dst = merged[static_cast<size_t>( mergedIdx )];
				for ( int k = 0; k < 3; ++k )
				{
					dst.origin[k] = ( dst.origin[k] * static_cast<float>( prev ) + cand.origin[k] ) * inv;
					dst.color[k]  = ( dst.color[k]  * static_cast<float>( prev ) + cand.color[k] )  * inv;
				}
				dst.radius = std::max( dst.radius, cand.radius );
				mergeCounts[static_cast<size_t>( mergedIdx )] = prev + 1;
			}
			else if ( merged.size() < kMaxDfwScreenLights )
			{
				merged.push_back( cand );
				mergedClusterIdx.push_back( rawClusterIdx[ri] );
				mergeCounts.push_back( 1 );
			}
		}
		if ( !merged.empty() )
		{
			worldData.numScreenLights = static_cast<int>( merged.size() );
			worldData.screenLights = (world_t::screenLight_s *)R_Hunk_Alloc(
				worldData.numScreenLights * (int)sizeof( world_t::screenLight_s ), h_low );
			for ( size_t si = 0; si < merged.size(); ++si )
			{
				VectorCopy( merged[si].origin, worldData.screenLights[si].origin );
				VectorCopy( merged[si].color, worldData.screenLights[si].color );
				worldData.screenLights[si].radius = merged[si].radius;
				worldData.screenLights[si].state = 0;
				worldData.screenLights[si].clusterIndex = mergedClusterIdx[si];
			}
			CL_RefPrintf( PRINT_ALL, "R_LoadWorldMap: %i emissive console bounce light(s)\n", worldData.numScreenLights );
		}
	}

	// 5. Submodels (*0..*N)
	const int numModels = std::max( 1, (int)w.models.size() );
	worldData.numBModels = numModels;
	worldData.bmodels = (bmodel_t *)R_Hunk_Alloc( (size_t)numModels * sizeof( bmodel_t ), h_low );
	for ( int i = 0; i < numModels; ++i )
	{
		model_t *model = R_AllocModel();
		if ( !model )
		{
			R_FreeDfwWorldData( worldData );
			Com_Error( ERR_DROP, "R_TryLoadDfwWorldMap: R_AllocModel() failed" );
			return qfalse;
		}
		bmodel_t *bm = &worldData.bmodels[i];
		model->type = MOD_BRUSH;
		model->data.bmodel = bm;
		if ( index )
			Com_sprintf( model->name, sizeof( model->name ), "*%d-%d", index, i );
		else
			Com_sprintf( model->name, sizeof( model->name ), "*%d", i );

		if ( i < (int)w.models.size() )
		{
			VectorCopy( w.models[(size_t)i].mins, bm->bounds[0] );
			VectorCopy( w.models[(size_t)i].maxs, bm->bounds[1] );
			bm->firstCluster = (int)w.models[(size_t)i].firstCluster;
			bm->numClusters = (int)w.models[(size_t)i].clusterCount;
		}
		else
		{
			bm->firstCluster = 0;
			bm->numClusters = 0;
		}
		CModelCache->InsertModelHandle( model->name, model->index );
	}

	// 6. Visibility
	if ( w.vis.numClusters > 0 && w.vis.rowBytes > 0 && !w.vis.bits.empty() )
	{
		worldData.numClusters = (int)w.vis.numClusters;
		worldData.clusterBytes = (int)w.vis.rowBytes;
		byte *visCopy = (byte *)R_Hunk_Alloc( (int)w.vis.bits.size(), h_low );
		std::memcpy( visCopy, w.vis.bits.data(), w.vis.bits.size() );
		worldData.vis = visCopy;
	}
	else
	{
		worldData.numClusters = 1;
		worldData.clusterBytes = 4;
		worldData.vis = nullptr;
	}
	worldData.novis = (byte *)R_Hunk_Alloc( std::max( 1, worldData.clusterBytes ), h_low );
	std::memset( worldData.novis, 0xFF, (size_t)std::max( 1, worldData.clusterBytes ) );

	// 7. Entities & worldspawn distanceCull/ambient
	if ( !index )
	{
		worldData.entityString = (char *)R_Hunk_Alloc( (int)(w.entities.size() + 1), h_low );
		if ( !w.entities.empty() )
			std::memcpy( worldData.entityString, w.entities.data(), w.entities.size() );
		worldData.entityString[w.entities.size()] = '\0';
		worldData.entityParsePoint = worldData.entityString;

		R_ParsePostProcessEntities( worldData.entityString );
		R_ParseWorldVolumetricEntities( worldData.entityString );
		tr.distanceCull = ( w.info.distanceCull > 0.0f ) ? w.info.distanceCull : 6000.0f;
	}

	// 8. Save BVHs into worldData.dfw
	dfwData->clusterBvh = std::move( w.clusterBvh );
	dfwData->clusterOrder = std::move( w.clusterOrder );
	dfwData->areaCells = std::move( w.areas.cells );
	dfwData->areaBvh = std::move( w.areas.bvh );
	dfwData->areaOrder = std::move( w.areas.cellOrder );

	// 8b. Precompute per-cluster (visCluster, area) overlap lists for PVS/areamask culling.
	//     Query actual LOD0 triangle AABBs rather than the merged cluster AABB so sealed rooms
	//     enclosed within another cluster's bounding box (e.g. ef1/borg1 intro) stay culled.
	dfwData->clusterVisRange.assign( w.clusters.size(), { 0u, 0u } );
	if ( !dfwData->areaBvh.empty() && worldData.vis != nullptr && worldData.numClusters > 0 )
	{
		std::vector<uint32_t> hitCells;
		std::vector<dfwRenderData_s::ClusterVisRef> uniqueRefs;
		std::vector<uint32_t> cellStamp( dfwData->areaCells.size(), 0u );
		uint32_t curStamp = 0u;
		constexpr float kPad = 1.0f;
		auto addBoxCells = [&]( const float qMin[3], const float qMax[3] ) {
			hitCells.clear();
			dfw::QueryBvhBox( dfwData->areaBvh, dfwData->areaOrder, qMin, qMax, hitCells );
			for ( uint32_t cellIdx : hitCells )
			{
				if ( cellIdx >= dfwData->areaCells.size() || cellStamp[cellIdx] == curStamp )
					continue;
				const auto &cell = dfwData->areaCells[cellIdx];
				if ( cell.cluster < 0 || cell.cluster >= worldData.numClusters )
					continue;
				if ( !BoxesOverlap( qMin, qMax, cell.mins, cell.maxs ) )
					continue;
				cellStamp[cellIdx] = curStamp;
				bool dup = false;
				for ( const auto &r : uniqueRefs )
				{
					if ( r.visCluster == cell.cluster && r.area == cell.area )
					{
						dup = true;
						break;
					}
				}
				if ( !dup )
					uniqueRefs.push_back( { cell.cluster, cell.area } );
			}
		};
		for ( size_t clIdx = 0; clIdx < w.clusters.size(); ++clIdx )
		{
			const auto &cl = w.clusters[clIdx];
			++curStamp;
			uniqueRefs.clear();
			const size_t vCount = cl.positions.size() / 3;
			if ( !cl.lods.empty() && cl.lods[0].indices.size() >= 3 && vCount > 0 )
			{
				const auto &idx = cl.lods[0].indices;
				for ( size_t t = 0; t + 2 < idx.size(); t += 3 )
				{
					const uint32_t i0 = idx[t], i1 = idx[t + 1], i2 = idx[t + 2];
					if ( i0 >= vCount || i1 >= vCount || i2 >= vCount )
						continue;
					const float *p0 = &cl.positions[i0 * 3];
					const float *p1 = &cl.positions[i1 * 3];
					const float *p2 = &cl.positions[i2 * 3];
					float tMin[3], tMax[3];
					for ( int a = 0; a < 3; ++a )
					{
						tMin[a] = std::min( p0[a], std::min( p1[a], p2[a] ) ) - kPad;
						tMax[a] = std::max( p0[a], std::max( p1[a], p2[a] ) ) + kPad;
					}
					addBoxCells( tMin, tMax );
				}
			}
			if ( uniqueRefs.empty() )
			{
				const float qMin[3] = { cl.mins[0] - kPad, cl.mins[1] - kPad, cl.mins[2] - kPad };
				const float qMax[3] = { cl.maxs[0] + kPad, cl.maxs[1] + kPad, cl.maxs[2] + kPad };
				addBoxCells( qMin, qMax );
			}
			const uint32_t first = (uint32_t)dfwData->clusterVisRefs.size();
			dfwData->clusterVisRefs.insert( dfwData->clusterVisRefs.end(), uniqueRefs.begin(), uniqueRefs.end() );
			dfwData->clusterVisRange[clIdx] = { first, (uint32_t)uniqueRefs.size() };
		}
	}

	worldData.dataSize = fileLen;

	// Seed tr.worldEntity with sensible map ambient/sun lighting so any
	// nolightmap world cluster that specifies rgbGen lightingDiffuse (e.g.
	// baked foliage props) never renders pitch black against zero entity light.
	{
		vec3_t sunDir = { 0.35f, 0.25f, 0.90f };
		vec3_t ambCol = { 0.28f, 0.30f, 0.32f };
		vec3_t dirCol = { 0.85f, 0.82f, 0.76f };
		if ( w.hasSky )
		{
			const float sLen = std::sqrt( w.sky.sunDir[0] * w.sky.sunDir[0] +
										  w.sky.sunDir[1] * w.sky.sunDir[1] +
										  w.sky.sunDir[2] * w.sky.sunDir[2] );
			if ( sLen > 1e-4f )
			{
				sunDir[0] = w.sky.sunDir[0] / sLen;
				sunDir[1] = w.sky.sunDir[1] / sLen;
				sunDir[2] = w.sky.sunDir[2] / sLen;
			}
			const float zSum = w.sky.zenithColor[0] + w.sky.zenithColor[1] + w.sky.zenithColor[2];
			if ( zSum > 1e-4f )
			{
				for ( int c = 0; c < 3; ++c )
					ambCol[c] = std::clamp( 0.5f * ( w.sky.zenithColor[c] + w.sky.horizonColor[c] ) * 0.45f, 0.005f, 0.6f );
			}
			const float sSum = w.sky.sunColor[0] + w.sky.sunColor[1] + w.sky.sunColor[2];
			if ( sSum > 1e-4f )
			{
				for ( int c = 0; c < 3; ++c )
					dirCol[c] = std::clamp( w.sky.sunColor[c] * 0.9f, 0.0f, 1.5f );
			}
		}
		VectorCopy( sunDir, tr.worldEntity.lightDir );
		VectorScale( ambCol, 255.0f, tr.worldEntity.ambientLight );
		VectorScale( dirCol, 255.0f, tr.worldEntity.directedLight );
		tr.worldEntity.lightingCalculated = qtrue;
	}

	CL_RefPrintf( PRINT_ALL, "R_LoadWorldMap: loaded %s (clusters=%u verts=%u indices=%u models=%i, direct GPU SoA VBO)\n",
				  dfwPath.c_str(), (unsigned)w.clusters.size(), (unsigned)dfwData->gpuWorldVbo.totalVertices,
				  (unsigned)dfwData->cpuIndices.size(), numModels );
#ifdef USE_VK_PBR
	R_ReportMaterialMaps();
#endif
	return qtrue;
}

int RE_ReloadDflLighting( const char *vfsPath )
{
	if ( !tr.inited || !tr.worldMapLoaded || !tr.world || !tr.world->dfw || !vfsPath || !vfsPath[0] )
		return 0;

	// Extract bare map base name from "light/<map>.dfl" (or "<map>.dfl")
	std::string base( vfsPath );
	for ( char &c : base )
		c = ( c == '\\' ) ? '/' : (char)std::tolower( (unsigned char)c );
	if ( base.rfind( "light/", 0 ) == 0 )
		base.erase( 0, 6 );
	if ( base.size() > 4 && base.compare( base.size() - 4, 4, ".dfl" ) == 0 )
		base.resize( base.size() - 4 );
	if ( base.empty() || Q_stricmp( base.c_str(), tr.world->baseName ) != 0 )
		return 0;

	void *rawBuf = nullptr;
	const int fileLen = FS_ReadFile( vfsPath, &rawBuf );
	if ( fileLen <= 0 || !rawBuf )
	{
		if ( rawBuf )
			FS_FreeFile( rawBuf );
		CL_RefPrintf( PRINT_WARNING, "HotReload: failed to read '%s' - keeping existing lighting\n", vfsPath );
		return 0;
	}

	dfl::LightFile lf;
	std::string err;
	std::vector<std::string> warnings;
	const bool ok = dfl::ReadBytes( static_cast<const uint8_t *>( rawBuf ), (size_t)fileLen,
									tr.world->dfw->geometryHash, lf, err, &warnings );
	FS_FreeFile( rawBuf );

	for ( const auto &w : warnings )
		CL_RefPrintf( PRINT_WARNING, "HotReload: %s: %s\n", vfsPath, w.c_str() );

	if ( !ok )
	{
		CL_RefPrintf( PRINT_WARNING, "HotReload: ignoring invalid/stale '%s' (%s) - keeping existing lighting\n",
					  vfsPath, err.c_str() );
		return 0;
	}

	const int numPages = std::min<int>( (int)lf.pages.size(), MAX_LIGHTMAPS );
	const bool wantDeluxe = lf.hasDeluxe;
	const bool hadDeluxe = ( tr.worldDeluxeMapping != qfalse && tr.deluxemaps != nullptr );

	const bool useHdrFloat16 = ( r_hdr && r_hdr->integer != 0 );
	const float retailShiftScale = 1.0f;
	const int targetLmFormat = useHdrFloat16 ? (int)VK_FORMAT_R16G16B16A16_SFLOAT : (int)VK_FORMAT_R8G8B8A8_UNORM;
	const int targetDelFormat = ( lf.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear && useHdrFloat16 )
									? (int)VK_FORMAT_R16G16B16A16_SFLOAT
									: (int)VK_FORMAT_R8G8B8A8_UNORM;
	bool formatChanged = false;
	if ( numPages > 0 && tr.lightmaps && tr.lightmaps[0] && tr.lightmaps[0]->internalFormat != targetLmFormat )
		formatChanged = true;
	if ( wantDeluxe && numPages > 0 && tr.deluxemaps && tr.deluxemaps[0] &&
		 tr.deluxemaps[0]->internalFormat != targetDelFormat )
		formatChanged = true;

	// Structural change (page count, deluxe toggle, or GPU pixel format) requires a clean level reload.
	if ( numPages != tr.numLightmaps || wantDeluxe != hadDeluxe || formatChanged )
	{
		CL_RefPrintf( PRINT_ALL,
					  "HotReload: '%s' changed layout (pages %d->%d, deluxe %d->%d, fmtChange=%d) - requesting level reload\n",
					  vfsPath, tr.numLightmaps, numPages, hadDeluxe ? 1 : 0, wantDeluxe ? 1 : 0,
					  formatChanged ? 1 : 0 );
		return -1;
	}

	R_ImagePipeDrain();
	vk_flush_staging_buffer( qfalse );
	vk_wait_idle();

	tr.hdrLighting = ( lf.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear ) ? qtrue : qfalse;

	std::vector<uint8_t> lmBytes;
	std::vector<uint8_t> delBytes;
	int bpp = 0;
	for ( int i = 0; i < numPages; ++i )
	{
		const auto &page = lf.pages[(size_t)i];
		if ( tr.lightmaps && tr.lightmaps[i] )
		{
			df3::dfl_runtime::DecodeLightmapPage( lf, page, useHdrFloat16, retailShiftScale, lmBytes, bpp );
			tr.lightmaps[i]->width = (int)page.width;
			tr.lightmaps[i]->height = (int)page.height;
			vk_upload_image( tr.lightmaps[i], lmBytes.data() );
		}
		if ( wantDeluxe && !page.deluxe.empty() && tr.deluxemaps && tr.deluxemaps[i] )
		{
			df3::dfl_runtime::DecodeDeluxemapPage( lf, page, useHdrFloat16, delBytes, bpp );
			tr.deluxemaps[i]->width = (int)page.width;
			tr.deluxemaps[i]->height = (int)page.height;
			vk_upload_image( tr.deluxemaps[i], delBytes.data() );
		}
	}

	if ( lf.hasGrid && !lf.grid.palette.empty() && !lf.grid.indices.empty() )
	{
		ApplyDflLightGrid( lf, *tr.world, qtrue );
		RebuildDfwInstanceLights( *tr.world );
	}

	vk_release_retired_images_all();
	if ( vk.device != VK_NULL_HANDLE )
	{
		vk_flush_staging_buffer( qfalse );
		vk_wait_idle();
	}

	CL_RefPrintf( PRINT_ALL, "HotReload: reloaded lighting '%s' in-place (pages=%d deluxe=%d grid=%d)\n",
				  vfsPath, numPages, wantDeluxe ? 1 : 0, tr.world->numGridArrayElements );
	return 1;
}

int R_DfwPointCluster( const world_t *world, const vec3_t p )
{
	if ( !world || !world->dfw || world->dfw->areaBvh.empty() )
		return 0;
	const auto &d = *world->dfw;
	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0;
	int bestCluster = -1;
	float bestVol = 1e30f;

	while ( sp > 0 )
	{
		const dfw::BvhNode &node = d.areaBvh[stack[--sp]];
		if ( !PointInBox( p, node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				const auto &cell = d.areaCells[d.areaOrder[first + i]];
				if ( PointInBox( p, cell.mins, cell.maxs ) )
				{
					const float vol = ( cell.maxs[0] - cell.mins[0] ) * ( cell.maxs[1] - cell.mins[1] ) *
									  ( cell.maxs[2] - cell.mins[2] );
					if ( vol < bestVol )
					{
						bestVol = vol;
						bestCluster = cell.cluster;
					}
				}
			}
		}
		else if ( sp + 2 <= 128 )
		{
			stack[sp++] = (uint32_t)node.right;
			stack[sp++] = (uint32_t)node.left;
		}
	}
	return bestCluster;
}

static qboolean R_DfwStageNeedsGpuEval( const shaderStage_t *stage )
{
	for ( uint32_t b = 0; b < stage->numTexBundles; ++b )
	{
		const textureBundle_t &bnd = stage->bundle[b];
		if ( bnd.image[0] == nullptr )
			continue;
		if ( bnd.numTexMods > 0 || bnd.tcGen == TCGEN_ENVIRONMENT_MAPPED )
			return qtrue;
		switch ( bnd.rgbGen )
		{
		case CGEN_WAVEFORM:
		case CGEN_CONST:
		case CGEN_ENTITY:
		case CGEN_ONE_MINUS_ENTITY:
			return qtrue;
		default:
			break;
		}
		switch ( bnd.alphaGen )
		{
		case AGEN_WAVEFORM:
		case AGEN_CONST:
		case AGEN_ENTITY:
		case AGEN_ONE_MINUS_ENTITY:
		case AGEN_LIGHTING_SPECULAR:
		case AGEN_PORTAL:
			return qtrue;
		default:
			break;
		}
	}
	return qfalse;
}

static qboolean R_DfwCanUseWorldVbo( const shader_t *shader, const trRefEntity_t *ent )
{
	if ( !shader || shader->isSky || shader->backdropCube || shader->numDeforms > 0 )
		return qfalse;

	if ( ent && ( ent->e.renderfx & ( RF_RGB_TINT | RF_FORCE_ENT_ALPHA ) ) )
		return qfalse;

	int activeStages = 0;
	for ( int i = 0; i < shader->numUnfoggedPasses; ++i )
	{
		const shaderStage_t *stage = shader->stages[i];
		if ( !stage || !stage->active )
			break;
		if ( stage->ss && stage->ss->type )
			continue;
		if ( stage->depthFragment )
			return qfalse;

		++activeStages;
		const qboolean needsGpuEval = R_DfwStageNeedsGpuEval( stage );
		if ( needsGpuEval )
		{
			// vbo_dfw_eval reuses USE_VBO_STATIC shaders (no lightmap tx1 or vertex color attr).
			if ( !vk.vboMdvActive )
				return qfalse;
			if ( stage->numTexBundles > 1 && stage->bundle[1].isLightmap && !stage->bundle[0].isLightmap )
				return qfalse;
		}

		for ( uint32_t b = 0; b < stage->numTexBundles; ++b )
		{
			const textureBundle_t &bnd = stage->bundle[b];
			if ( bnd.image[0] == nullptr )
				continue;
			if ( bnd.adjustColorsForFog != ACFF_NONE )
				return qfalse;
			if ( needsGpuEval && bnd.isLightmap )
				return qfalse;

			switch ( bnd.tcGen )
			{
			case TCGEN_BAD:
			case TCGEN_TEXTURE:
			case TCGEN_LIGHTMAP:
			case TCGEN_UV2:
			case TCGEN_ENVIRONMENT_MAPPED:
				break;
			default:
				return qfalse;
			}

			switch ( bnd.rgbGen )
			{
			case CGEN_BAD:
			case CGEN_IDENTITY:
			case CGEN_IDENTITY_LIGHTING:
				break;
			case CGEN_EXACT_VERTEX:
			case CGEN_VERTEX:
				if ( needsGpuEval )
					return qfalse;
				break;
			case CGEN_WAVEFORM:
			case CGEN_CONST:
			case CGEN_ENTITY:
			case CGEN_ONE_MINUS_ENTITY:
				break;
			default:
				return qfalse;
			}

			switch ( bnd.alphaGen )
			{
			case AGEN_IDENTITY:
			case AGEN_SKIP:
			case AGEN_WAVEFORM:
			case AGEN_CONST:
			case AGEN_ENTITY:
			case AGEN_ONE_MINUS_ENTITY:
			case AGEN_LIGHTING_SPECULAR:
			case AGEN_PORTAL:
				break;
			case AGEN_VERTEX:
				if ( needsGpuEval || ( bnd.rgbGen != CGEN_EXACT_VERTEX && bnd.rgbGen != CGEN_VERTEX ) )
					return qfalse;
				break;
			default:
				return qfalse;
			}
		}
	}

	return ( activeStages > 0 ) ? qtrue : qfalse;
}

static inline void DfwWriteCpuVertexToTess( const dfwRenderData_s &d, uint32_t gVert, int dstVert )
{
	const float *p = &d.cpuPositions[(size_t)gVert * 3];
	const float *n = &d.cpuNormals[(size_t)gVert * 3];
	const float *t = &d.cpuTangents[(size_t)gVert * 4];
	const float *u0 = &d.cpuUv0[(size_t)gVert * 2];
	const float *u1 = &d.cpuUv1[(size_t)gVert * 2];
	const float *u2 = &d.cpuUv2[(size_t)gVert * 2];
	const uint8_t *c = &d.cpuColors[(size_t)gVert * 4];

	tess.xyz[dstVert][0] = p[0];
	tess.xyz[dstVert][1] = p[1];
	tess.xyz[dstVert][2] = p[2];
	tess.xyz[dstVert][3] = 1.0f;

	tess.normal[dstVert][0] = n[0];
	tess.normal[dstVert][1] = n[1];
	tess.normal[dstVert][2] = n[2];
	tess.normal[dstVert][3] = 0.0f;

#ifdef USE_VK_PBR
	tess.qtangent[dstVert][0] = t[0];
	tess.qtangent[dstVert][1] = t[1];
	tess.qtangent[dstVert][2] = t[2];
	tess.qtangent[dstVert][3] = t[3];
	tess.lightdir[dstVert][0] = n[0];
	tess.lightdir[dstVert][1] = n[1];
	tess.lightdir[dstVert][2] = n[2];
	tess.lightdir[dstVert][3] = 0.0f;
#else
	(void)t;
#endif

	tess.texCoords[0][dstVert][0] = u0[0];
	tess.texCoords[0][dstVert][1] = u0[1];
	tess.texCoords[1][dstVert][0] = u1[0];
	tess.texCoords[1][dstVert][1] = u1[1];
	tess.texCoords[MAXLIGHTMAPS + 1][dstVert][0] = u2[0];
	tess.texCoords[MAXLIGHTMAPS + 1][dstVert][1] = u2[1];

	tess.vertexColors[dstVert][0] = c[0];
	tess.vertexColors[dstVert][1] = c[1];
	tess.vertexColors[dstVert][2] = c[2];
	tess.vertexColors[dstVert][3] = c[3];
}

void RB_SurfaceDfwCluster( const dfwCluster_t *cl )
{
	if ( !cl || !tr.world || !tr.world->dfw || cl->lodCount == 0 )
		return;

	const auto &d = *tr.world->dfw;
	uint32_t lodIdx = 0u;
	if ( cl->lodCount > 1u && !cl->collapsedAutoSprite &&
		 !( tess.shader && tess.shader->isSky ) &&
		 r_worldLodDist && r_worldLodDist->value > 0.0f )
	{
		const int bias = r_lodbias ? r_lodbias->integer : 0;
		lodIdx = DfwSelectClusterLod( cl->bounds[0], cl->bounds[1],
									  backEnd.ori.viewOrigin,
									  cl->lodCount, cl->lods,
									  r_worldLodDist->value, bias );
	}
	const dfwLodRange_t &lod = cl->lods[lodIdx];
	if ( lod.numIndexes == 0 )
		return;

	if ( tess.shader && tess.shader->isCrtScreen )
	{
		if ( ( tess.numVertexes > 0 || tess.multiDrawPrimitives > 0 ) && tess.dfwCrtState != cl->crtState )
		{
			RB_EndSurface();
			RB_BeginSurface( tess.shader, tess.fogNum, tess.cubemapIndex );
		}
		if ( tess.numVertexes == 0 && tess.multiDrawPrimitives == 0 )
		{
			tess.dfwCrtState = cl->crtState;
		}
	}

#ifdef USE_VBO
	if ( tess.shader && tess.shader->isSky && tess.allowVBO )
	{
		if ( tess.numVertexes > 0 || tess.vbo_model != nullptr )
			VBO_Flush();
		tess.surfType = SF_DFW_CLUSTER;
		tess.vbo_dfw_world = &d.gpuWorldVbo;
		tess.ibo_model = d.gpuWorldVbo.ibo;
		if ( tess.multiDrawPrimitives == 0 )
		{
			tess.multiDrawFirstIndex[0] = (glIndex_t *)(uintptr_t)lod.firstIndex;
			tess.multiDrawNumIndexes[0] = (GLsizei)lod.numIndexes;
			tess.multiDrawPrimitives = 1;
		}
		return;
	}

	if ( vk.vboWorldActive && tess.allowVBO && !r_shownormals->integer &&
		 d.gpuWorldVbo.vbo != nullptr && d.gpuWorldVbo.ibo != nullptr &&
		 R_DfwCanUseWorldVbo( tess.shader, backEnd.currentEntity ) )
	{
		if ( tess.numVertexes > 0 )
		{
			RB_EndSurface();
			RB_BeginSurface( tess.shader, tess.fogNum, tess.cubemapIndex );
		}
		else if ( tess.vbo_model != nullptr )
		{
			VBO_Flush();
		}
		else if ( tess.multiDrawPrimitives >= MAX_MULTIDRAW_PRIMITIVES )
		{
			RB_EndSurface();
			RB_BeginSurface( tess.shader, tess.fogNum, tess.cubemapIndex );
		}

		tess.surfType = SF_DFW_CLUSTER;
		tess.vbo_dfw_world = &d.gpuWorldVbo;
		tess.ibo_model = d.gpuWorldVbo.ibo;
		const int n = tess.multiDrawPrimitives++;
		tess.multiDrawFirstIndex[n] = (glIndex_t *)(uintptr_t)lod.firstIndex;
		tess.multiDrawNumIndexes[n] = (GLsizei)lod.numIndexes;
		return;
	}

	VBO_Flush();
#endif

	// Streaming CPU fallback (dynamic world shaders, DEFORM_AUTOSPRITE, backdropCube,
	// r_vbo 0, r_shownormals 1, or SurfIsOffscreen). Never hits SHADER_MAX_VERTEXES.
	tess.surfType = SF_DFW_CLUSTER;
	const uint32_t nv = cl->numVertices;
	const uint32_t ni = lod.numIndexes;
	const uint32_t *srcIdx = d.cpuIndices.data() + lod.firstIndex;

	if ( cl->collapsedAutoSprite && ( nv & 3u ) == 0u && ni == ( nv >> 2 ) * 6u )
	{
		const uint32_t numQuads = nv >> 2;
		for ( uint32_t q = 0; q < numQuads; ++q )
		{
			RB_CHECKOVERFLOW( 4, 6 );
			const int baseOut = tess.numVertexes;
			const int baseIdx = tess.numIndexes;
			const uint32_t gBase = cl->baseVertex + q * 4u;
			for ( uint32_t k = 0; k < 4; ++k )
				DfwWriteCpuVertexToTess( d, gBase + k, baseOut + (int)k );
			tess.indexes[baseIdx + 0] = baseOut + 0;
			tess.indexes[baseIdx + 1] = baseOut + 1;
			tess.indexes[baseIdx + 2] = baseOut + 2;
			tess.indexes[baseIdx + 3] = baseOut + 0;
			tess.indexes[baseIdx + 4] = baseOut + 2;
			tess.indexes[baseIdx + 5] = baseOut + 3;
			tess.numVertexes += 4;
			tess.numIndexes += 6;
		}
		return;
	}

	if ( nv < (uint32_t)( SHADER_MAX_VERTEXES - 1 ) && ni < (uint32_t)( SHADER_MAX_INDEXES - 1 ) )
	{
		RB_CHECKOVERFLOW( (int)nv, (int)ni );
		const int baseOut = tess.numVertexes;
		const int baseIdx = tess.numIndexes;
		for ( uint32_t v = 0; v < nv; ++v )
			DfwWriteCpuVertexToTess( d, cl->baseVertex + v, baseOut + (int)v );
		for ( uint32_t k = 0; k < ni; ++k )
			tess.indexes[baseIdx + (int)k] = (glIndex_t)( baseOut + (int)( srcIdx[k] - cl->baseVertex ) );
		tess.numVertexes += (int)nv;
		tess.numIndexes += (int)ni;
		return;
	}

	// Oversized dynamic cluster: stream triangle-by-triangle with automatic batch flushes.
	for ( uint32_t k = 0; k + 2 < ni; k += 3 )
	{
		RB_CHECKOVERFLOW( 3, 3 );
		const int baseOut = tess.numVertexes;
		const int baseIdx = tess.numIndexes;
		DfwWriteCpuVertexToTess( d, srcIdx[k + 0], baseOut + 0 );
		DfwWriteCpuVertexToTess( d, srcIdx[k + 1], baseOut + 1 );
		DfwWriteCpuVertexToTess( d, srcIdx[k + 2], baseOut + 2 );
		tess.indexes[baseIdx + 0] = baseOut + 0;
		tess.indexes[baseIdx + 1] = baseOut + 1;
		tess.indexes[baseIdx + 2] = baseOut + 2;
		tess.numVertexes += 3;
		tess.numIndexes += 3;
	}
}

qboolean R_DfwPlaneForCluster( const dfwCluster_t *cl, cplane_t *plane )
{
	if ( !cl || !plane || !tr.world || !tr.world->dfw || cl->lodCount == 0 || cl->lods[0].numIndexes < 3 )
		return qfalse;
	const auto &d = *tr.world->dfw;
	const uint32_t *idx = d.cpuIndices.data() + cl->lods[0].firstIndex;
	const float *v0 = &d.cpuPositions[(size_t)idx[0] * 3];
	const float *v1 = &d.cpuPositions[(size_t)idx[1] * 3];
	const float *v2 = &d.cpuPositions[(size_t)idx[2] * 3];
	vec4_t plane4;
	PlaneFromPoints( plane4, v0, v1, v2 );
	VectorCopy( plane4, plane->normal );
	plane->dist = plane4[3];
	if ( (size_t)idx[0] * 3 + 2 < d.cpuNormals.size() )
	{
		df3::portal::AlignPortalPlaneToNormal( plane->normal, plane->dist, &d.cpuNormals[(size_t)idx[0] * 3] );
	}
	return qtrue;
}

qboolean R_DfwGetClusterCpuView( const world_t &worldData, const dfwCluster_t *cl, dfwClusterCpuView_t *out )
{
	if ( !worldData.dfw || !cl || !out || cl->lodCount == 0 || cl->lods[0].numIndexes == 0 )
		return qfalse;
	const auto &d = *worldData.dfw;
	out->positions = d.cpuPositions.data();
	out->normals = d.cpuNormals.data();
	out->uv1 = d.cpuUv1.data();
	out->colors = d.cpuColors.data();
	out->indices = d.cpuIndices.data();
	out->totalVertices = d.gpuWorldVbo.totalVertices;
	out->firstIndex = cl->lods[0].firstIndex;
	out->numIndexes = cl->lods[0].numIndexes;
	return qtrue;
}

void R_DfwAddWorldSurfaces( world_t *world, void (*addClusterFn)( dfwCluster_t *cl ) )
{
	if ( !world || !world->dfw )
		return;
	auto &d = *world->dfw;
	if ( d.clusterBvh.empty() )
	{
		// Fallback: iterate model 0 clusters directly.
		if ( world->numBModels > 0 && world->bmodels )
		{
			const bmodel_t &m0 = world->bmodels[0];
			for ( int i = 0; i < m0.numClusters; ++i )
			{
				dfwCluster_t *cl = &d.clusters[(size_t)( m0.firstCluster + i )];
				AddPointToBounds( cl->bounds[0], tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );
				AddPointToBounds( cl->bounds[1], tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );
				addClusterFn( cl );
			}
		}
		return;
	}

	const byte *vis = nullptr;
	if ( !r_novis->integer && world->vis != nullptr && tr.viewCluster >= 0 && tr.viewCluster < world->numClusters )
	{
		vis = world->vis + tr.viewCluster * world->clusterBytes;
	}

	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0;
	while ( sp > 0 )
	{
		const dfw::BvhNode &node = d.clusterBvh[stack[--sp]];
		vec3_t bounds[2];
		VectorCopy( node.mins, bounds[0] );
		VectorCopy( node.maxs, bounds[1] );
		if ( R_CullLocalBox( bounds ) == CULL_OUT )
			continue;

		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t clIdx = d.clusterOrder[first + i];
				if ( clIdx >= d.clusters.size() )
					continue;
				if ( vis != nullptr && clIdx < d.clusterVisRange.size() )
				{
					const auto vr = d.clusterVisRange[clIdx];
					if ( vr.second > 0 )
					{
						bool visible = false;
						for ( uint32_t r = 0; r < vr.second; ++r )
						{
							const auto &ref = d.clusterVisRefs[vr.first + r];
							if ( !( vis[ref.visCluster >> 3] & ( 1 << ( ref.visCluster & 7 ) ) ) )
								continue;
							if ( ref.area >= 0 && ( ref.area >> 3 ) < MAX_MAP_AREA_BYTES &&
								 ( tr.refdef.areamask[ref.area >> 3] & ( 1 << ( ref.area & 7 ) ) ) )
							{
								continue;
							}
							visible = true;
							break;
						}
						if ( !visible )
							continue;
					}
				}
				dfwCluster_t *cl = &d.clusters[clIdx];
				AddPointToBounds( cl->bounds[0], tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );
				AddPointToBounds( cl->bounds[1], tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );
				addClusterFn( cl );
			}
		}
		else if ( sp + 2 <= 128 )
		{
			stack[sp++] = (uint32_t)node.right;
			stack[sp++] = (uint32_t)node.left;
		}
	}
}

void R_DfwAddInstanceSurfaces( world_t *world )
{
	if ( !world || !world->dfw )
		return;
	auto &d = *world->dfw;
	if ( d.instances.instances.empty() || d.instances.models.empty() )
		return;

	df3::instancing::FrustumPlane planes[5];
	uint32_t planeCount = 4u;
	for ( uint32_t i = 0; i < 4u; ++i )
	{
		VectorCopy( tr.viewParms.frustum[i].normal, planes[i].normal );
		planes[i].dist = tr.viewParms.frustum[i].dist;
	}
	if ( tr.distanceCull > 0.0f )
	{
		// Far plane perpendicular to view forward (-axis[0], -(dot(origin, axis[0]) + distanceCull))
		planes[4].normal[0] = -tr.viewParms.ori.axis[0][0];
		planes[4].normal[1] = -tr.viewParms.ori.axis[0][1];
		planes[4].normal[2] = -tr.viewParms.ori.axis[0][2];
		planes[4].dist = -( DotProduct( tr.viewParms.ori.origin, tr.viewParms.ori.axis[0] ) + tr.distanceCull );
		planeCount = 5u;
	}

	df3::instancing::CullView view;
	VectorCopy( tr.viewParms.ori.origin, view.viewOrigin );
	view.planes = planes;
	view.planeCount = planeCount;
	view.maxViewDist = ( tr.distanceCull > 0.0f ) ? tr.distanceCull : 0.0f;
	view.lodBias = 1.0f;
	view.noCull = ( r_nocull && r_nocull->integer ) ? true : false;
	view.maxGpuInstances = ( vk.instance_ssbo_capacity > 0u )
		? vk.instance_ssbo_capacity
		: df3::instancing::kDefaultMaxGpuInstances;
	view.modelAvailableLods = d.instanceModelLodCounts.data();
	view.modelAvailableLodsCount = static_cast<uint32_t>( d.instanceModelLodCounts.size() );
	if ( !d.instanceLights.empty() )
	{
		view.instanceLights = d.instanceLights.data();
		view.instanceLightsCount = static_cast<uint32_t>( d.instanceLights.size() );
	}

	df3::instancing::CullAndBatchInstances(
		d.instances, view, d.instanceCullScratch,
		d.instanceGpuScratch, d.instanceBatchesScratch );

	if ( d.instanceBatchesScratch.empty() )
		return;

	const int fogIndex = ( world->globalFog > 0 && !R_GetActiveHeightFog( nullptr ) ) ? world->globalFog : 0;
	for ( const auto &batch : d.instanceBatchesScratch )
	{
		if ( batch.modelIdx >= d.instanceModelHandles.size() )
			continue;
		const qhandle_t hModel = d.instanceModelHandles[batch.modelIdx];
		if ( hModel <= 0 )
			continue;
		R_DfoSubmitInstancedBatch(
			hModel,
			batch.lod,
			&d.instanceGpuScratch[batch.firstInstance],
			batch.instanceCount,
			fogIndex );
	}
}

void R_DfwGetWorldFlares( const world_t *world, const srfFlare_t **outFlares, uint32_t *outCount )
{
	if ( outFlares ) *outFlares = nullptr;
	if ( outCount ) *outCount = 0;
	if ( !world || !world->dfw || world->dfw->flares.empty() )
		return;
	if ( outFlares ) *outFlares = world->dfw->flares.data();
	if ( outCount ) *outCount = static_cast<uint32_t>( world->dfw->flares.size() );
}

void R_DfwCollectLightSurfaces( world_t *world, const dlight_t *dl, void (*addLitFn)( dfwCluster_t *cl ) )
{
	if ( !world || !world->dfw || !dl || world->dfw->clusterBvh.empty() )
		return;
	auto &d = *world->dfw;
	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0;
	while ( sp > 0 )
	{
		const dfw::BvhNode &node = d.clusterBvh[stack[--sp]];
		if ( R_LightCullBounds( dl, node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t clIdx = d.clusterOrder[first + i];
				if ( clIdx < d.clusters.size() )
					addLitFn( &d.clusters[clIdx] );
			}
		}
		else if ( sp + 2 <= 128 )
		{
			stack[sp++] = (uint32_t)node.right;
			stack[sp++] = (uint32_t)node.left;
		}
	}
}

void R_DfwBoxClusters( world_t *world,
					   const vec3_t mins,
					   const vec3_t maxs,
					   dfwCluster_t **list,
					   int listSize,
					   int *numClusters )
{
	if ( !world || !world->dfw || world->dfw->clusterBvh.empty() )
		return;
	auto &d = *world->dfw;
	uint32_t stack[128];
	uint32_t sp = 0;
	stack[sp++] = 0;
	while ( sp > 0 )
	{
		const dfw::BvhNode &node = d.clusterBvh[stack[--sp]];
		if ( !BoxesOverlap( mins, maxs, node.mins, node.maxs ) )
			continue;
		if ( node.left < 0 )
		{
			const uint32_t first = (uint32_t)( ~node.left );
			const uint32_t count = (uint32_t)node.right;
			for ( uint32_t i = 0; i < count; ++i )
			{
				const uint32_t clIdx = d.clusterOrder[first + i];
				if ( clIdx >= d.clusters.size() )
					continue;
				dfwCluster_t *cl = &d.clusters[clIdx];
				if ( cl->viewCount == tr.viewCount )
					continue;
				cl->viewCount = tr.viewCount;
				if ( ( cl->shader->surfaceFlags | cl->surfaceFlags ) & ( SURF_NOIMPACT | SURF_NOMARKS ) )
					continue;
				if ( !BoxesOverlap( mins, maxs, cl->bounds[0], cl->bounds[1] ) )
					continue;
				if ( *numClusters >= listSize )
					return;
				list[(*numClusters)++] = cl;
			}
		}
		else if ( sp + 2 <= 128 )
		{
			stack[sp++] = (uint32_t)node.right;
			stack[sp++] = (uint32_t)node.left;
		}
	}
}

image_t *R_DfwGetSkyCube( const world_t *world )
{
	if ( !world || !world->dfw || !world->dfw->hasSky )
		return nullptr;
	return world->dfw->skyCube;
}

qboolean R_DfwHasExplicitSkyCube( const world_t *world )
{
	return ( world && world->dfw && world->dfw->hasSky && world->dfw->skyCube && world->dfw->skyCubeIsExplicit )
		? qtrue : qfalse;
}

qboolean R_DfwGetSkyParams( const world_t *world,
							vec3_t outSunDir,
							vec3_t outSunColor,
							vec3_t outZenithColor,
							vec3_t outHorizonColor,
							float *outCloudHeight )
{
	if ( !world || !world->dfw || !world->dfw->hasSky )
		return qfalse;
	const dfw::SkyData &s = world->dfw->sky;
	if ( outSunDir )
		VectorCopy( s.sunDir, outSunDir );
	if ( outSunColor )
		VectorCopy( s.sunColor, outSunColor );
	if ( outZenithColor )
		VectorCopy( s.zenithColor, outZenithColor );
	if ( outHorizonColor )
		VectorCopy( s.horizonColor, outHorizonColor );
	if ( outCloudHeight )
		*outCloudHeight = s.cloudHeight;
	return qtrue;
}

uint32_t R_DfwGetHorizonRings( const world_t *world, const dfwHorizonRing_t **outRings )
{
	if ( outRings )
		*outRings = nullptr;
	if ( !world || !world->dfw || !world->dfw->hasSky || world->dfw->horizonRings.empty() )
		return 0;
	if ( outRings )
		*outRings = world->dfw->horizonRings.data();
	return static_cast<uint32_t>( world->dfw->horizonRings.size() );
}

const dfw::RoofDepthData *R_DfwGetRoofDepth( const world_t *world )
{
	if ( !world || !world->dfw || world->dfw->roof.width == 0 || world->dfw->roof.height == 0 )
		return nullptr;
	return &world->dfw->roof;
}

qboolean R_DfwGetSkyOrbital( const world_t *world, dfw::OrbitalPlanetData *outData )
{
	if ( !world || !world->dfw || !world->dfw->hasSky )
		return qfalse;
	if ( ( world->dfw->sky.flags & dfw::kSkyFlagOrbitalPlanet ) == 0 )
		return qfalse;
	if ( outData )
		*outData = world->dfw->sky.orbital;
	return qtrue;
}

void R_FogCommand_f( void )
{
	if ( !tr.world || !tr.world->fogs )
	{
		CL_RefPrintf( PRINT_ALL, "fog: no world loaded\n" );
		return;
	}

	const int argc = Cmd_Argc();
	if ( argc <= 1 )
	{
		CL_RefPrintf( PRINT_ALL, "fog: %d volume(s), globalFog=%d\n", tr.world->numfogs - 1, tr.world->globalFog );
		for ( int i = 1; i < tr.world->numfogs; ++i )
		{
			const fog_t &f = tr.world->fogs[i];
			CL_RefPrintf( PRINT_ALL, "  [%d] rgb=(%.3f %.3f %.3f) depth=%.1f hasSurface=%d plane=(%.2f %.2f %.2f %.1f)\n",
						  i, f.parms.color[0], f.parms.color[1], f.parms.color[2], f.parms.depthForOpaque,
						  f.hasSurface ? 1 : 0, f.surface[0], f.surface[1], f.surface[2], f.surface[3] );
		}
		CL_RefPrintf( PRINT_ALL, "usage: fog off | fog <r> <g> <b> <depth> [planeZ]\n" );
		return;
	}

	if ( Q_stricmp( Cmd_Argv( 1 ), "off" ) == 0 )
	{
		tr.world->globalFog = -1;
		CL_RefPrintf( PRINT_ALL, "fog: global fog disabled\n" );
		return;
	}

	if ( argc < 5 )
	{
		CL_RefPrintf( PRINT_ALL, "usage: fog off | fog <r> <g> <b> <depth> [planeZ]\n" );
		return;
	}

	const float r = Com_Clamp( 0.0f, 1.0f, (float)Q_atof( Cmd_Argv( 1 ) ) );
	const float g = Com_Clamp( 0.0f, 1.0f, (float)Q_atof( Cmd_Argv( 2 ) ) );
	const float b = Com_Clamp( 0.0f, 1.0f, (float)Q_atof( Cmd_Argv( 3 ) ) );
	const float depth = std::max( 1.0f, (float)Q_atof( Cmd_Argv( 4 ) ) );

	int slot = tr.world->globalFog;
	if ( slot <= 0 || slot >= tr.world->numfogs )
	{
		if ( tr.world->dfw != nullptr && tr.world->numfogs < 16 )
		{
			// tr_dfw allocates (numfogs + 2) slots so one look-dev slot is always available.
			slot = tr.world->numfogs;
			tr.world->numfogs++;
			tr.world->globalFog = slot;
		}
		else if ( tr.world->numfogs > 1 )
		{
			slot = 1;
			tr.world->globalFog = slot;
		}
		else
		{
			CL_RefPrintf( PRINT_ALL, "fog: no fog slot available on this map\n" );
			return;
		}
	}

	fog_t &df = tr.world->fogs[slot];
	df.originalBrushNumber = -1;
	df.bounds[0][0] = df.bounds[0][1] = df.bounds[0][2] = MIN_WORLD_COORD;
	df.bounds[1][0] = df.bounds[1][1] = df.bounds[1][2] = MAX_WORLD_COORD;
	df.parms.color[0] = r;
	df.parms.color[1] = g;
	df.parms.color[2] = b;
	df.parms.depthForOpaque = depth;
	df.colorInt = ColorBytes4( r * tr.identityLight, g * tr.identityLight, b * tr.identityLight, 1.0f );
	for ( int c = 0; c < 4; ++c )
	{
		const unsigned byteVal = ( df.colorInt >> ( c * 8 ) ) & 255u;
		df.colorRGBA[c] = (unsigned char)byteVal;
		df.color[c] = (float)byteVal / 255.0f;
	}
	df.tcScale = 1.0f / ( depth * 8.0f );
	if ( argc >= 6 )
	{
		const float planeZ = (float)Q_atof( Cmd_Argv( 5 ) );
		df.hasSurface = qtrue;
		df.surface[0] = 0.0f;
		df.surface[1] = 0.0f;
		df.surface[2] = -1.0f;
		df.surface[3] = -planeZ;
		CL_RefPrintf( PRINT_ALL, "fog: slot %d rgb=(%.3f %.3f %.3f) depth=%.1f belowZ=%.1f\n",
					  slot, r, g, b, depth, planeZ );
	}
	else
	{
		df.hasSurface = qfalse;
		df.surface[0] = df.surface[1] = df.surface[2] = df.surface[3] = 0.0f;
		CL_RefPrintf( PRINT_ALL, "fog: slot %d rgb=(%.3f %.3f %.3f) depth=%.1f (global)\n",
					  slot, r, g, b, depth );
	}
}

qboolean R_GetActiveHeightFog( df3::godrays::HeightFogParams *out, const trRefdef_t *refdef )
{
	if ( r_heightFog && r_heightFog->integer == 0 )
		return qfalse;

	const trRefdef_t *rd = refdef ? refdef : &tr.refdef;
	df3::godrays::HeightFogParams params{};
	bool active = false;

	if ( r_heightFog && r_heightFog->integer > 0 )
	{
		if ( rd->heightFogEnable )
		{
			params.enabled = true;
			params.colorSrgb[0] = rd->heightFogColor[0];
			params.colorSrgb[1] = rd->heightFogColor[1];
			params.colorSrgb[2] = rd->heightFogColor[2];
			params.density = rd->heightFogDensity;
			params.falloff = rd->heightFogFalloff;
			params.planeZ = rd->heightFogPlaneZ;
			params.startDist = rd->heightFogStartDist;
			params.maxOpacity = rd->heightFogMaxOpacity;
		}
		else if ( tr.world && tr.world->heightFog.enabled )
			params = tr.world->heightFog;
		if ( r_heightFogColor && r_heightFogColor->string[0] )
			df3::godrays::ParseColorSrgb( r_heightFogColor->string, params.colorSrgb );
		if ( r_heightFogDensity )
			params.density = Com_Clamp( 0.0f, 0.1f, r_heightFogDensity->value );
		if ( r_heightFogFalloff )
			params.falloff = Com_Clamp( 0.0f, 0.2f, r_heightFogFalloff->value );
		if ( r_heightFogPlaneZ )
			params.planeZ = r_heightFogPlaneZ->value;
		if ( r_heightFogStartDist )
			params.startDist = Com_Clamp( 0.0f, 4096.0f, r_heightFogStartDist->value );
		if ( r_heightFogMaxOpacity )
			params.maxOpacity = Com_Clamp( 0.0f, 0.98f, r_heightFogMaxOpacity->value );
		params.enabled = ( params.density > 1e-6f );
		active = params.enabled;
	}
	else if ( rd->heightFogEnable && rd->heightFogDensity > 1e-6f )
	{
		params.enabled = true;
		params.colorSrgb[0] = rd->heightFogColor[0];
		params.colorSrgb[1] = rd->heightFogColor[1];
		params.colorSrgb[2] = rd->heightFogColor[2];
		params.density = rd->heightFogDensity;
		params.falloff = rd->heightFogFalloff;
		params.planeZ = rd->heightFogPlaneZ;
		params.startDist = rd->heightFogStartDist;
		params.maxOpacity = rd->heightFogMaxOpacity;
		active = true;
	}
	else if ( tr.world && tr.world->heightFog.enabled && tr.world->heightFog.density > 1e-6f )
	{
		params = tr.world->heightFog;
		active = true;
	}

	if ( active )
	{
		float fogScale = 1.0f;
		float fogColorMod[3] = { 0.0f, 0.0f, 0.0f };
		float fogColorW = 0.0f;
		R_GetPostProcessFogMod( &fogScale, fogColorMod, &fogColorW );
		params.density = Com_Clamp( 0.0f, 0.1f, params.density * fogScale );
		if ( fogColorW > 0.001f )
		{
			for ( int c = 0; c < 3; ++c )
			{
				params.colorSrgb[c] = params.colorSrgb[c] + ( fogColorMod[c] - params.colorSrgb[c] ) * fogColorW;
			}
		}
		if ( params.density <= 1e-6f )
		{
			active = false;
		}
	}

	if ( active && out )
		*out = params;
	return active ? qtrue : qfalse;
}

void R_HeightFogCommand_f( void )
{
	const int argc = Cmd_Argc();
	if ( argc <= 1 )
	{
		df3::godrays::HeightFogParams hf{};
		if ( R_GetActiveHeightFog( &hf ) )
		{
			CL_RefPrintf( PRINT_ALL,
				"heightfog: ON rgb=(%.3f %.3f %.3f) density=%.5f falloff=%.5f planeZ=%.1f startDist=%.1f maxOpacity=%.2f\n",
				hf.colorSrgb[0], hf.colorSrgb[1], hf.colorSrgb[2],
				hf.density, hf.falloff, hf.planeZ, hf.startDist, hf.maxOpacity );
		}
		else
		{
			CL_RefPrintf( PRINT_ALL, "heightfog: OFF\n" );
		}
		CL_RefPrintf( PRINT_ALL, "usage: heightfog off | heightfog <r> <g> <b> <density> <falloff> <planeZ> [startDist] [maxOpacity]\n" );
		return;
	}

	if ( Q_stricmp( Cmd_Argv( 1 ), "off" ) == 0 )
	{
		Cvar_Set( "r_heightFog", "0" );
		CL_RefPrintf( PRINT_ALL, "heightfog: disabled\n" );
		return;
	}

	if ( Q_stricmp( Cmd_Argv( 1 ), "auto" ) == 0 )
	{
		Cvar_Set( "r_heightFog", "-1" );
		CL_RefPrintf( PRINT_ALL, "heightfog: auto (worldspawn)\n" );
		return;
	}

	if ( argc < 7 )
	{
		CL_RefPrintf( PRINT_ALL, "usage: heightfog off | heightfog <r> <g> <b> <density> <falloff> <planeZ> [startDist] [maxOpacity]\n" );
		return;
	}

	const float r = Com_Clamp( 0.0f, 1.0f, (float)Q_atof( Cmd_Argv( 1 ) ) );
	const float g = Com_Clamp( 0.0f, 1.0f, (float)Q_atof( Cmd_Argv( 2 ) ) );
	const float b = Com_Clamp( 0.0f, 1.0f, (float)Q_atof( Cmd_Argv( 3 ) ) );
	const float density = Com_Clamp( 0.0f, 0.1f, (float)Q_atof( Cmd_Argv( 4 ) ) );
	const float falloff = Com_Clamp( 0.0f, 0.2f, (float)Q_atof( Cmd_Argv( 5 ) ) );
	const float planeZ = (float)Q_atof( Cmd_Argv( 6 ) );

	Cvar_Set( "r_heightFogColor", va( "%.4f %.4f %.4f", r, g, b ) );
	Cvar_Set( "r_heightFogDensity", va( "%.6f", density ) );
	Cvar_Set( "r_heightFogFalloff", va( "%.6f", falloff ) );
	Cvar_Set( "r_heightFogPlaneZ", va( "%.2f", planeZ ) );
	if ( argc >= 8 )
		Cvar_Set( "r_heightFogStartDist", va( "%.2f", Com_Clamp( 0.0f, 4096.0f, (float)Q_atof( Cmd_Argv( 7 ) ) ) ) );
	if ( argc >= 9 )
		Cvar_Set( "r_heightFogMaxOpacity", va( "%.3f", Com_Clamp( 0.0f, 0.98f, (float)Q_atof( Cmd_Argv( 8 ) ) ) ) );
	Cvar_Set( "r_heightFog", "1" );
	CL_RefPrintf( PRINT_ALL,
		"heightfog: rgb=(%.3f %.3f %.3f) density=%.5f falloff=%.5f planeZ=%.1f\n",
		r, g, b, density, falloff, planeZ );
}

qboolean R_DfwSampleLightmap( const world_t &worldData, int lmIndex, float u, float v, vec3_t outRgb )
{
	if ( !worldData.dfw || lmIndex < 0 || lmIndex >= (int)worldData.dfw->cpuLightmaps.size() )
		return qfalse;
	const auto &page = worldData.dfw->cpuLightmaps[(size_t)lmIndex];
	if ( page.width == 0 || page.height == 0 || page.rgb.size() < (size_t)page.width * page.height * 3u )
		return qfalse;

	const float w = (float)page.width;
	const float h = (float)page.height;
	const float fx = std::clamp( u, 0.0f, 1.0f ) * w - 0.5f;
	const float fy = std::clamp( v, 0.0f, 1.0f ) * h - 0.5f;
	const int x0 = std::clamp( (int)std::floor( fx ), 0, (int)page.width - 1 );
	const int y0 = std::clamp( (int)std::floor( fy ), 0, (int)page.height - 1 );
	const int x1 = std::min( x0 + 1, (int)page.width - 1 );
	const int y1 = std::min( y0 + 1, (int)page.height - 1 );
	const float tx = std::clamp( fx - (float)x0, 0.0f, 1.0f );
	const float ty = std::clamp( fy - (float)y0, 0.0f, 1.0f );

	const size_t i00 = ( (size_t)y0 * page.width + (size_t)x0 ) * 3u;
	const size_t i10 = ( (size_t)y0 * page.width + (size_t)x1 ) * 3u;
	const size_t i01 = ( (size_t)y1 * page.width + (size_t)x0 ) * 3u;
	const size_t i11 = ( (size_t)y1 * page.width + (size_t)x1 ) * 3u;

	const float w00 = ( 1.0f - tx ) * ( 1.0f - ty );
	const float w10 = tx * ( 1.0f - ty );
	const float w01 = ( 1.0f - tx ) * ty;
	const float w11 = tx * ty;

	for ( int c = 0; c < 3; ++c )
	{
		outRgb[c] = page.rgb[i00 + (size_t)c] * w00 +
					page.rgb[i10 + (size_t)c] * w10 +
					page.rgb[i01 + (size_t)c] * w01 +
					page.rgb[i11 + (size_t)c] * w11;
	}
	return qtrue;
}

qboolean R_DfwSampleLightmapDirectFrac( const world_t &worldData, int lmIndex, float u, float v, float *outDirectFrac )
{
	if ( !outDirectFrac || !worldData.dfw || lmIndex < 0 || lmIndex >= (int)worldData.dfw->cpuLightmaps.size() )
		return qfalse;
	const auto &page = worldData.dfw->cpuLightmaps[(size_t)lmIndex];
	if ( page.width == 0 || page.height == 0 || page.directFrac.size() < (size_t)page.width * page.height )
		return qfalse;

	const float w = (float)page.width;
	const float h = (float)page.height;
	const float fx = std::clamp( u, 0.0f, 1.0f ) * w - 0.5f;
	const float fy = std::clamp( v, 0.0f, 1.0f ) * h - 0.5f;
	const int x0 = std::clamp( (int)std::floor( fx ), 0, (int)page.width - 1 );
	const int y0 = std::clamp( (int)std::floor( fy ), 0, (int)page.height - 1 );
	const int x1 = std::min( x0 + 1, (int)page.width - 1 );
	const int y1 = std::min( y0 + 1, (int)page.height - 1 );
	const float tx = std::clamp( fx - (float)x0, 0.0f, 1.0f );
	const float ty = std::clamp( fy - (float)y0, 0.0f, 1.0f );

	const size_t i00 = (size_t)y0 * page.width + (size_t)x0;
	const size_t i10 = (size_t)y0 * page.width + (size_t)x1;
	const size_t i01 = (size_t)y1 * page.width + (size_t)x0;
	const size_t i11 = (size_t)y1 * page.width + (size_t)x1;

	*outDirectFrac = page.directFrac[i00] * ( 1.0f - tx ) * ( 1.0f - ty ) +
					 page.directFrac[i10] * tx * ( 1.0f - ty ) +
					 page.directFrac[i01] * ( 1.0f - tx ) * ty +
					 page.directFrac[i11] * tx * ty;
	return qtrue;
}

void R_DfwReleaseLightmapCpuCache( world_t &worldData )
{
	if ( !worldData.dfw )
		return;
	worldData.dfw->cpuLightmaps.clear();
	worldData.dfw->cpuLightmaps.shrink_to_fit();
}

namespace {

image_t *UploadKtx2IblCubemap( const char *imgName, const std::string &vfsPath, bool wantMipmap )
{
	void *raw = nullptr;
	const int len = FS_ReadFile( vfsPath.c_str(), &raw );
	if ( len <= 0 || !raw )
	{
		if ( raw )
			FS_FreeFile( raw );
		return nullptr;
	}

	df3::ktx2::Image ktx{};
	std::string err;
	const bool ok = df3::ktx2::Parse( static_cast<const uint8_t *>( raw ), static_cast<size_t>( len ), ktx, err );
	FS_FreeFile( raw );

	if ( !ok || !ktx.IsCubemap() || ktx.vkFormat != df3::ktx2::kVkFormatR16G16B16A16Sfloat || ktx.levels.empty() )
	{
		CL_RefPrintf( PRINT_WARNING, "IBL-02: invalid KTX2 cubemap '%s': %s\n",
					  vfsPath.c_str(), ok ? "expected RGBA16F 6-face cubemap" : err.c_str() );
		return nullptr;
	}

	const imgFlags_t flags = static_cast<imgFlags_t>(
		IMGFLAG_CUBEMAP | IMGFLAG_CLAMPTOEDGE | IMGFLAG_NO_COMPRESSION |
		( ( wantMipmap && ktx.levels.size() > 1 ) ? IMGFLAG_MIPMAP : IMGFLAG_NONE ) );

	image_t *img = R_CreateImage( imgName, nullptr, static_cast<int>( ktx.width ), static_cast<int>( ktx.height ),
								  flags, VK_FORMAT_R16G16B16A16_SFLOAT, 0 );
	if ( !img )
		return nullptr;

	// Upload each cubemap face's contiguous mip chain to its array layer.
	std::vector<uint8_t> faceChain;
	const int numMips = static_cast<int>( ktx.levels.size() );
	for ( uint32_t face = 0; face < 6; ++face )
	{
		faceChain.clear();
		for ( int m = 0; m < numMips; ++m )
		{
			const auto &lvl = ktx.levels[static_cast<size_t>( m )];
			const uint8_t *src = lvl.FaceData( face, 0, 6 );
			if ( !src )
				return nullptr;
			faceChain.insert( faceChain.end(), src, src + lvl.faceBytes );
		}
		vk_upload_image_data( img, 0, 0, static_cast<int>( ktx.width ), static_cast<int>( ktx.height ),
							  numMips, faceChain.data(), static_cast<int>( faceChain.size() ), qfalse,
							  static_cast<int>( face ) );
	}
	return img;
}

} // namespace

void R_DfwLoadIblProbes( const world_t &worldData )
{
	if ( !worldData.dfw || worldData.dfw->probes.empty() )
		return;

	const auto &probes = worldData.dfw->probes;
	int count = static_cast<int>( probes.size() );
	if ( count > MAX_CUBEMAPS )
	{
		CL_RefPrintf( PRINT_WARNING, "IBL-02: %d DFW probes, capping to MAX_CUBEMAPS (%d)\n", count, MAX_CUBEMAPS );
		count = MAX_CUBEMAPS;
	}

	tr.numCubemaps = count;
	tr.cubemaps = (cubemap_t *)R_Hunk_Alloc( static_cast<size_t>( tr.numCubemaps ) * sizeof( *tr.cubemaps ), h_low );
	Com_Memset( tr.cubemaps, 0, static_cast<size_t>( tr.numCubemaps ) * sizeof( *tr.cubemaps ) );

	int offlineLoaded = 0;
	for ( int i = 0; i < count; ++i )
	{
		const auto &src = probes[static_cast<size_t>( i )];
		cubemap_t &dst = tr.cubemaps[i];
		Q_strncpyz( dst.name, src.name.c_str(), sizeof( dst.name ) );
		VectorCopy( src.origin, dst.origin );
		dst.parallaxRadius = ( src.radius > 0.0f ) ? src.radius : 512.0f;

		const std::string base = "light/" + worldData.dfw->baseName + "_ibl_" + std::to_string( i );
		const std::string prefPath = base + "_prefilter.ktx2";
		const std::string irrPath  = base + "_irradiance.ktx2";

		image_t *pref = UploadKtx2IblCubemap( va( "*ibl_%d_pref", i ), prefPath, true );
		image_t *irr  = pref ? UploadKtx2IblCubemap( va( "*ibl_%d_irr", i ), irrPath, false ) : nullptr;
		if ( pref && irr )
		{
			dst.prefiltered_image = pref;
			dst.irradiance_image  = irr;
			++offlineLoaded;
		}
		else
		{
			dst.prefiltered_image = nullptr;
			dst.irradiance_image  = nullptr;
			CL_RefPrintf( PRINT_WARNING,
						  "IBL-02: probe %d ('%s') missing offline .ktx2 (%s), falling back to load-time GPU capture\n",
						  i, dst.name, prefPath.c_str() );
		}
	}

	if ( offlineLoaded > 0 )
	{
		CL_RefPrintf( PRINT_ALL, "IBL-02: loaded %d/%d offline .ktx2 IBL probe(s) for %s (0 load-time scene captures)\n",
					  offlineLoaded, count, worldData.dfw->baseName.c_str() );
	}
}

qboolean R_DfwReloadIblProbeKtx2( const char *vfsPath )
{
	if ( !tr.inited || !tr.worldMapLoaded || !tr.world || !tr.world->dfw ||
	     !tr.cubemaps || tr.numCubemaps <= 0 || !vfsPath || !vfsPath[0] )
	{
		return qfalse;
	}

	std::string p( vfsPath );
	for ( char &c : p )
	{
		if ( c == '\\' )
			c = '/';
		else
			c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
	}

	const std::string prefix = "light/" + tr.world->dfw->baseName + "_ibl_";
	if ( p.rfind( prefix, 0 ) != 0 )
		return qfalse;

	const size_t idxStart = prefix.size();
	size_t idxEnd = idxStart;
	while ( idxEnd < p.size() && std::isdigit( static_cast<unsigned char>( p[idxEnd] ) ) )
		++idxEnd;
	if ( idxEnd == idxStart )
		return qfalse;

	const int probeIdx = std::atoi( p.substr( idxStart, idxEnd - idxStart ).c_str() );
	if ( probeIdx < 0 || probeIdx >= tr.numCubemaps )
		return qfalse;

	const std::string suffix = p.substr( idxEnd );
	const bool isPrefilter = ( suffix == "_prefilter.ktx2" );
	const bool isIrradiance = ( suffix == "_irradiance.ktx2" );
	if ( !isPrefilter && !isIrradiance )
		return qfalse;

	void *raw = nullptr;
	const int len = FS_ReadFile( vfsPath, &raw );
	if ( len <= 0 || !raw )
	{
		if ( raw )
			FS_FreeFile( raw );
		return qfalse;
	}

	df3::ktx2::Image ktx{};
	std::string err;
	const bool ok = df3::ktx2::Parse( static_cast<const uint8_t *>( raw ), static_cast<size_t>( len ), ktx, err );
	FS_FreeFile( raw );

	if ( !ok || !ktx.IsCubemap() || ktx.vkFormat != df3::ktx2::kVkFormatR16G16B16A16Sfloat || ktx.levels.empty() )
	{
		CL_RefPrintf( PRINT_WARNING, "HotReload: invalid IBL .ktx2 '%s' (%s) - keeping last-known-good\n",
					  vfsPath, ok ? "expected RGBA16F cubemap" : err.c_str() );
		return qfalse;
	}

	cubemap_t &dst = tr.cubemaps[probeIdx];
	image_t *&slot = isPrefilter ? dst.prefiltered_image : dst.irradiance_image;
	const int numMips = static_cast<int>( ktx.levels.size() );

	vk_wait_idle();

	if ( slot && slot->width == static_cast<int>( ktx.width ) && slot->height == static_cast<int>( ktx.height ) )
	{
		std::vector<uint8_t> faceChain;
		for ( uint32_t face = 0; face < 6; ++face )
		{
			faceChain.clear();
			for ( int m = 0; m < numMips; ++m )
			{
				const auto &lvl = ktx.levels[static_cast<size_t>( m )];
				const uint8_t *src = lvl.FaceData( face, 0, 6 );
				if ( !src )
					return qfalse;
				faceChain.insert( faceChain.end(), src, src + lvl.faceBytes );
			}
			vk_upload_image_data( slot, 0, 0, static_cast<int>( ktx.width ), static_cast<int>( ktx.height ),
								  numMips, faceChain.data(), static_cast<int>( faceChain.size() ), qfalse,
								  static_cast<int>( face ) );
		}
	}
	else
	{
		const char *imgName = va( "*ibl_%d_%s", probeIdx, isPrefilter ? "pref" : "irr" );
		image_t *fresh = UploadKtx2IblCubemap( imgName, vfsPath, isPrefilter );
		if ( !fresh )
			return qfalse;
		slot = fresh;
	}

	vk_wait_idle();
	CL_RefPrintf( PRINT_ALL, "HotReload: reloaded IBL probe %d (%s, %ux%u, %d mip%s)\n",
				  probeIdx, isPrefilter ? "prefilter" : "irradiance",
				  ktx.width, ktx.height, numMips, numMips == 1 ? "" : "s" );
	return qtrue;
}

qboolean R_GetEntityToken( char *buffer, int size )
{
	world_t *worldData = &s_worldData;

	if ( size == -1 ) {
		worldData->entityParsePoint = worldData->entityString;
		return qtrue;
	}

	char *s = COM_Parse( (const char **)&worldData->entityParsePoint );
	Q_strncpyz( buffer, s, size );
	if ( !worldData->entityParsePoint && !s[0] ) {
		worldData->entityParsePoint = worldData->entityString;
		return qfalse;
	}
	return qtrue;
}

#ifdef VK_CUBEMAP

#ifndef MAX_SPAWN_VARS
#define MAX_SPAWN_VARS 64
#endif

static qboolean R_ParseSpawnVars( char *spawnVarChars, int maxSpawnVarChars, int *numSpawnVars, char *spawnVars[MAX_SPAWN_VARS][2] )
{
	char keyname[MAX_TOKEN_CHARS];
	char com_token[MAX_TOKEN_CHARS];
	int numSpawnVarChars = 0;

	*numSpawnVars = 0;

	if ( !R_GetEntityToken( com_token, sizeof( com_token ) ) ) {
		return qfalse;
	}
	if ( com_token[0] != '{' ) {
		CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: found %s when expecting {\n", com_token );
		return qfalse;
	}

	while ( 1 ) {
		if ( !R_GetEntityToken( keyname, sizeof( keyname ) ) ) {
			CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: EOF without closing brace\n" );
			return qfalse;
		}
		if ( keyname[0] == '}' ) {
			break;
		}
		if ( !R_GetEntityToken( com_token, sizeof( com_token ) ) ) {
			CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: EOF without closing brace\n" );
			return qfalse;
		}
		if ( com_token[0] == '}' ) {
			CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: closing brace without data\n" );
			return qfalse;
		}
		if ( *numSpawnVars == MAX_SPAWN_VARS ) {
			CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: MAX_SPAWN_VARS\n" );
			return qfalse;
		}

		const int keyLength = (int)strlen( keyname ) + 1;
		const int tokenLength = (int)strlen( com_token ) + 1;
		if ( numSpawnVarChars + keyLength + tokenLength > maxSpawnVarChars ) {
			CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: MAX_SPAWN_VAR_CHARS\n" );
			return qfalse;
		}

		Q_strncpyz( spawnVarChars + numSpawnVarChars, keyname, keyLength );
		spawnVars[*numSpawnVars][0] = spawnVarChars + numSpawnVarChars;
		numSpawnVarChars += keyLength;

		Q_strncpyz( spawnVarChars + numSpawnVarChars, com_token, tokenLength );
		spawnVars[*numSpawnVars][1] = spawnVarChars + numSpawnVarChars;
		numSpawnVarChars += tokenLength;

		(*numSpawnVars)++;
	}

	return qtrue;
}

static void R_LoadEnvironmentJson( const char *baseName )
{
	char filename[MAX_QPATH];
	union {
		char *c;
		void *v;
	} buffer;

	Com_sprintf( filename, sizeof( filename ), "cubemaps/%s/env.json", baseName );

	const int filelen = FS_ReadFile( filename, &buffer.v );
	if ( !buffer.c )
		return;
	char *bufferEnd = buffer.c + filelen;

	CL_RefPrintf( PRINT_ALL, "Loaded Enviroment JSON: %s\n", filename );

	if ( JSON_ValueGetType( buffer.c, bufferEnd ) != JSONTYPE_OBJECT ) {
		CL_RefPrintf( PRINT_ALL, "Bad %s: does not start with a object\n", filename );
		FS_FreeFile( buffer.v );
		return;
	}

	const char *environmentArrayJson = JSON_ObjectGetNamedValue( buffer.c, bufferEnd, "Cubemaps" );
	if ( !environmentArrayJson || JSON_ValueGetType( environmentArrayJson, bufferEnd ) != JSONTYPE_ARRAY ) {
		CL_RefPrintf( PRINT_ALL, "Bad %s: invalid Cubemaps\n", filename );
		FS_FreeFile( buffer.v );
		return;
	}

	tr.numCubemaps = JSON_ArrayGetIndex( environmentArrayJson, bufferEnd, nullptr, 0 );
	if ( tr.numCubemaps > MAX_CUBEMAPS ) {
		CL_RefPrintf( PRINT_WARNING, "%s: %d cubemaps, only %d fit the sort key - the rest are ignored\n",
			filename, tr.numCubemaps, MAX_CUBEMAPS );
		tr.numCubemaps = MAX_CUBEMAPS;
	}

	tr.cubemaps = (cubemap_t *)R_Hunk_Alloc( tr.numCubemaps * sizeof( *tr.cubemaps ), h_low );

	for ( int i = 0; i < tr.numCubemaps; i++ ) {
		cubemap_t *cubemap = &tr.cubemaps[i];
		const char *cubemapJson = JSON_ArrayGetValue( environmentArrayJson, bufferEnd, i );
		const char *keyValueJson = JSON_ObjectGetNamedValue( cubemapJson, bufferEnd, "Name" );
		if ( !JSON_ValueGetString( keyValueJson, bufferEnd, cubemap->name, MAX_QPATH ) )
			cubemap->name[0] = '\0';

		const char *indexes[3];
		keyValueJson = JSON_ObjectGetNamedValue( cubemapJson, bufferEnd, "Position" );
		JSON_ArrayGetIndex( keyValueJson, bufferEnd, indexes, 3 );
		for ( int j = 0; j < 3; j++ )
			cubemap->origin[j] = JSON_ValueGetFloat( indexes[j], bufferEnd );

		cubemap->parallaxRadius = 1000.0f;
		keyValueJson = JSON_ObjectGetNamedValue( cubemapJson, bufferEnd, "Radius" );
		if ( keyValueJson )
			cubemap->parallaxRadius = JSON_ValueGetFloat( keyValueJson, bufferEnd );
	}

	FS_FreeFile( buffer.v );
}

static void R_LoadCubemapEntities( const char *cubemapEntityName )
{
	char spawnVarChars[2048];
	int numSpawnVars;
	char *spawnVars[MAX_SPAWN_VARS][2];
	int numCubemaps = 0;

	while ( R_ParseSpawnVars( spawnVarChars, sizeof( spawnVarChars ), &numSpawnVars, spawnVars ) ) {
		for ( int i = 0; i < numSpawnVars; i++ ) {
			if ( !Q_stricmp( spawnVars[i][0], "classname" ) && !Q_stricmp( spawnVars[i][1], cubemapEntityName ) )
				numCubemaps++;
		}
	}

	if ( !numCubemaps )
		return;

	if ( numCubemaps > MAX_CUBEMAPS ) {
		CL_RefPrintf( PRINT_WARNING, "%s: %d cubemap entities, only %d fit the sort key - the rest are ignored\n",
			cubemapEntityName, numCubemaps, MAX_CUBEMAPS );
		numCubemaps = MAX_CUBEMAPS;
	}

	tr.numCubemaps = numCubemaps;
	tr.cubemaps = (cubemap_t *)R_Hunk_Alloc( tr.numCubemaps * sizeof( *tr.cubemaps ), h_low );

	numCubemaps = 0;
	while ( R_ParseSpawnVars( spawnVarChars, sizeof( spawnVarChars ), &numSpawnVars, spawnVars ) ) {
		char name[MAX_QPATH] = "";
		qboolean isCubemap = qfalse;
		qboolean originSet = qfalse;
		vec3_t origin;
		float parallaxRadius = 1000.0f;

		for ( int i = 0; i < numSpawnVars; i++ ) {
			if ( !Q_stricmp( spawnVars[i][0], "classname" ) && !Q_stricmp( spawnVars[i][1], cubemapEntityName ) )
				isCubemap = qtrue;
			if ( !Q_stricmp( spawnVars[i][0], "name" ) )
				Q_strncpyz( name, spawnVars[i][1], MAX_QPATH );
			if ( !Q_stricmp( spawnVars[i][0], "origin" ) ) {
				sscanf( spawnVars[i][1], "%f %f %f", &origin[0], &origin[1], &origin[2] );
				originSet = qtrue;
			} else if ( !Q_stricmp( spawnVars[i][0], "radius" ) ) {
				sscanf( spawnVars[i][1], "%f", &parallaxRadius );
			}
		}

		if ( isCubemap && originSet ) {
			if ( numCubemaps >= tr.numCubemaps )
				break;
			cubemap_t *cubemap = &tr.cubemaps[numCubemaps];
			Q_strncpyz( cubemap->name, name, MAX_QPATH );
			VectorCopy( origin, cubemap->origin );
			cubemap->parallaxRadius = parallaxRadius;
			numCubemaps++;
		}
	}
}

static void R_AssignCubemapsToWorldSurfaces( world_t &worldData )
{
	for ( int i = 0; i < worldData.numWorldClusters; i++ ) {
		dfwCluster_t *cl = &worldData.clusters[i];
		vec3_t surfOrigin;
		surfOrigin[0] = ( cl->bounds[0][0] + cl->bounds[1][0] ) * 0.5f;
		surfOrigin[1] = ( cl->bounds[0][1] + cl->bounds[1][1] ) * 0.5f;
		surfOrigin[2] = ( cl->bounds[0][2] + cl->bounds[1][2] ) * 0.5f;
		cl->cubemapIndex = R_CubemapForPoint( surfOrigin );
	}
}

static void R_IssuePendingRenderCommands( void )
{
	if ( !tr.registered ) {
		return;
	}
	R_IssueRenderCommands( qfalse );
}

static void R_RenderCubemapSide( int cubemapIndex, int cubemapSide )
{
	refdef_t refdef;
	viewParms_t parms;

	Com_Memset( &refdef, 0, sizeof( refdef ) );
	VectorCopy( tr.cubemaps[cubemapIndex].origin, refdef.vieworg );
	refdef.fov_x = 90;
	refdef.fov_y = 90;
	refdef.width = REF_CUBEMAP_SIZE;
	refdef.height = REF_CUBEMAP_SIZE;

	switch ( cubemapSide ) {
		case 0:
			VectorSet( refdef.viewaxis[0], 1, 0, 0 );
			VectorSet( refdef.viewaxis[1], 0, 0, 1 );
			VectorSet( refdef.viewaxis[2], 0, -1, 0 );
			break;
		case 1:
			VectorSet( refdef.viewaxis[0], -1, 0, 0 );
			VectorSet( refdef.viewaxis[1], 0, 0, -1 );
			VectorSet( refdef.viewaxis[2], 0, -1, 0 );
			break;
		case 2:
			VectorSet( refdef.viewaxis[0], 0, -1, 0 );
			VectorSet( refdef.viewaxis[1], -1, 0, 0 );
			VectorSet( refdef.viewaxis[2], 0, 0, -1 );
			break;
		case 3:
			VectorSet( refdef.viewaxis[0], 0, 1, 0 );
			VectorSet( refdef.viewaxis[1], -1, 0, 0 );
			VectorSet( refdef.viewaxis[2], 0, 0, 1 );
			break;
		case 4:
			VectorSet( refdef.viewaxis[0], 0, 0, 1 );
			VectorSet( refdef.viewaxis[1], -1, 0, 0 );
			VectorSet( refdef.viewaxis[2], 0, -1, 0 );
			break;
		case 5:
			VectorSet( refdef.viewaxis[0], 0, 0, -1 );
			VectorSet( refdef.viewaxis[1], 1, 0, 0 );
			VectorSet( refdef.viewaxis[2], 0, -1, 0 );
			break;
	}

	RE_BeginScene( &refdef );

	Com_Memset( &parms, 0, sizeof( parms ) );
	parms.viewportWidth = REF_CUBEMAP_SIZE;
	parms.viewportHeight = REF_CUBEMAP_SIZE;
	parms.portalView = PV_NONE;
	parms.fovX = 90;
	parms.fovY = 90;

	VectorCopy( refdef.vieworg, parms.ori.origin );
	VectorCopy( refdef.viewaxis[0], parms.ori.axis[0] );
	VectorCopy( refdef.viewaxis[1], parms.ori.axis[1] );
	VectorCopy( refdef.viewaxis[2], parms.ori.axis[2] );
	VectorCopy( refdef.vieworg, parms.pvsOrigin );

	parms.targetCube = &tr.cubemaps[cubemapIndex];
	parms.targetCubeLayer = cubemapSide;

	R_RenderView( &parms );
	RE_EndScene();
}

static void R_RenderAllCubemaps( void )
{
	int frontEndMsec, backEndMsec;
	const uint32_t maxCubemaps = (uint32_t)tr.numCubemaps;

	for ( uint32_t i = 0; i < maxCubemaps; i++ ) {
		if ( tr.cubemaps[i].prefiltered_image != nullptr && tr.cubemaps[i].irradiance_image != nullptr )
			continue;

		RE_BeginFrame( STEREO_CENTER );
		for ( int j = 0; j < 6; j++ )
			R_RenderCubemapSide( (int)i, j );

		RE_ClearScene();
		R_AddConvolveCubemapCmd( &tr.cubemaps[i], i );
		R_IssuePendingRenderCommands();
		RE_EndFrame( &frontEndMsec, &backEndMsec );
	}
}
#endif

static void R_SetSkyCubeForWorld( const world_t &world )
{
	tr.skyCubeImage = tr.emptyCubemap;
	tr.skyCubeIsMap = qfalse;

	if ( R_DfwHasExplicitSkyCube( &world ) ) {
		tr.skyCubeImage = R_DfwGetSkyCube( &world );
		tr.skyCubeIsMap = qtrue;
		CL_RefPrintf( PRINT_ALL, "sky cubemap for reflections: %s (dfw)\n", tr.skyCubeImage->imgName );
	} else {
		for ( int i = 0; i < world.numWorldClusters; i++ ) {
			const shader_t *sh = world.clusters[i].shader;
			if ( sh == nullptr || !sh->isSky || sh->sky == nullptr || sh->sky->cube == nullptr )
				continue;
			tr.skyCubeImage = sh->sky->cube;
			tr.skyCubeIsMap = qtrue;
			CL_RefPrintf( PRINT_ALL, "sky cubemap for reflections: %s\n", sh->name );
			break;
		}
		if ( !tr.skyCubeIsMap ) {
			if ( image_t *dfwCube = R_DfwGetSkyCube( &world ) ) {
				// Only feed real sky cubemaps into global sky IBL; synthetic gradients stay
				// sky-only so indoor spaces do not pick up fake blue daytime reflections.
				tr.skyCubeImage = dfwCube;
				tr.skyCubeIsMap = qfalse;
				CL_RefPrintf( PRINT_ALL, "sky cubemap for reflections: %s (dfw, no IBL)\n", dfwCube->imgName );
			}
		}
	}

	if ( !tr.skyCubeIsMap ) {
		CL_RefPrintf( PRINT_ALL, "sky cubemap for reflections: none, liquids keep the constant\n" );
	}

	vk_update_sky_cube_descriptor();
#ifdef VK_CUBEMAP
	vk_convolve_sky_ibl( tr.skyCubeIsMap ? tr.skyCubeImage : nullptr );
#endif
}

static void R_ReportLiquids( void )
{
	int counts[LIQUID_NUM_TYPES] = { 0 };
	int multiStage = 0;
	int notFirst = 0;
	int total = 0;

	if ( !tr.world ) {
		return;
	}

	for ( int i = 0; i < tr.world->numWorldClusters; i++ ) {
		const shader_t *shader = tr.world->clusters[i].shader;
		if ( !shader || shader->liquidType == LIQUID_NONE )
			continue;
		total++;
		if ( shader->liquidType >= 0 && shader->liquidType < LIQUID_NUM_TYPES )
			counts[shader->liquidType]++;
		if ( shader->numUnfoggedPasses > 1 )
			multiStage++;
		if ( shader->liquidStage != 0 )
			notFirst++;
	}

	if ( !total ) {
		Com_Printf( "no liquid surfaces in this map\n" );
		return;
	}

	if ( counts[LIQUID_SWAMP] > 0 ) {
		Com_Printf( "liquid surfaces: %i water, %i slime, %i lava, %i falling, %i swamp; "
			"%i multi-stage, %i taking a stage other than the first\n",
			counts[LIQUID_WATER], counts[LIQUID_SLIME], counts[LIQUID_LAVA],
			counts[LIQUID_FALL], counts[LIQUID_SWAMP], multiStage, notFirst );
	} else {
		Com_Printf( "liquid surfaces: %i water, %i slime, %i lava, %i falling; "
			"%i multi-stage, %i taking a stage other than the first\n",
			counts[LIQUID_WATER], counts[LIQUID_SLIME], counts[LIQUID_LAVA],
			counts[LIQUID_FALL], multiStage, notFirst );
	}
}

static void R_ReportFakeLightVolumes( void )
{
	int count = 0;
	for ( int i = 0; i < tr.numShaders; i++ ) {
		if ( tr.shaders[i]->fakeLightVolume ) {
			count++;
			if ( count <= 16 ) {
				CL_RefPrintf( PRINT_DEVELOPER, "  light volume: %s\n", tr.shaders[i]->name );
			}
		}
	}

	CL_RefPrintf( PRINT_ALL, "fake light volumes: %i material(s), drawn: %s\n",
		count, r_fakeLightVolumes->integer ? "yes" : "no" );
}

static void RE_LoadWorldMap_Actual( const char *name, world_t &worldData, int index )
{
	const int64_t df3Whole = Sys_Nanoseconds();

	if ( tr.worldMapLoaded && !index ) {
		Com_Error( ERR_DROP, "ERROR: attempted to redundantly load world map\n" );
	}

	if ( !index ) {
		RE_ClearDecals();
		RE_ClearWaterRipples();
		skyboxportal = 0;
		tr.sunDirection[0] = 0.45f;
		tr.sunDirection[1] = 0.3f;
		tr.sunDirection[2] = 0.9f;
		VectorNormalize( tr.sunDirection );
		tr.worldMapLoaded = qtrue;
		tr.world = nullptr;
		tr.mapLoading = qtrue;
	}

	if ( !R_TryLoadDfwWorldMap( name, worldData, index ) ) {
		Com_Error( ERR_DROP, "RE_LoadWorldMap: native .dfw map not found for '%s'", name );
		return;
	}

	if ( !index ) {
#ifdef USE_VK_PBR
	#ifdef VK_CUBEMAP
		if ( r_cubeMapping->integer ) {
			DF3_WORLD_TIME( "dfw ibl probes", R_DfwLoadIblProbes( worldData ) );

			if ( !tr.numCubemaps )
				DF3_WORLD_TIME( "environment json", R_LoadEnvironmentJson( worldData.baseName ) );

			const char *cubemapEntities[] = {
				"misc_cubemap",
				"info_player_deathmatch",
				"info_player_start",
				"info_player_duel",
				"info_player_intermission",
			};

			if ( !tr.numCubemaps ) {
				for ( size_t i = 0; i < ARRAY_LEN( cubemapEntities ); i++ ) {
					R_LoadCubemapEntities( cubemapEntities[i] );
					if ( tr.numCubemaps )
						break;
				}
			}

			if ( tr.numCubemaps )
				DF3_WORLD_TIME( "cubemaps", R_AssignCubemapsToWorldSurfaces( worldData ) );
		}
	#endif
#endif
		// ENG-34 / P4-3: Collect static map light entities carrying "cookie"/"gobo" or "volumetric"/"shaft_intensity",
		// plus optional worldspawn "heightfog" volumetric atmosphere settings.
		worldData.numCookieLights = 0;
		worldData.cookieLights = nullptr;
		worldData.heightFog = df3::godrays::HeightFogParams{};
		if ( worldData.entityString ) {
			if ( df3::godrays::ParseWorldHeightFog( worldData.entityString, worldData.heightFog ) ) {
				CL_RefPrintf( PRINT_ALL,
					"R_LoadWorldMap: worldspawn heightfog rgb=(%.2f %.2f %.2f) density=%.5f falloff=%.5f planeZ=%.1f\n",
					worldData.heightFog.colorSrgb[0], worldData.heightFog.colorSrgb[1], worldData.heightFog.colorSrgb[2],
					worldData.heightFog.density, worldData.heightFog.falloff, worldData.heightFog.planeZ );
			}
			std::vector<df3::light_cookie::MapCookieLight> parsed;
			df3::light_cookie::ParseMapCookieLights( worldData.entityString, parsed );
			if ( !parsed.empty() ) {
				worldData.numCookieLights = static_cast<int>( parsed.size() );
				worldData.cookieLights = (refCookieLight_t *)R_Hunk_Alloc(
					worldData.numCookieLights * (int)sizeof( refCookieLight_t ), h_low );
				for ( size_t ci = 0; ci < parsed.size(); ++ci ) {
					refCookieLight_t &dst = worldData.cookieLights[ci];
					VectorCopy( parsed[ci].origin, dst.origin );
					VectorCopy( parsed[ci].color, dst.color );
					dst.radius     = parsed[ci].radius;
					VectorCopy( parsed[ci].cookie.dir, dst.dir );
					dst.cookieType = static_cast<int>( parsed[ci].cookie.type );
					dst.scale      = parsed[ci].cookie.scale;
					dst.coneDeg    = parsed[ci].cookie.coneDeg;
					dst.softness   = parsed[ci].cookie.softness;
					dst.speed      = parsed[ci].cookie.speed;
					dst.phase      = parsed[ci].cookie.phase;
					dst.contrast   = parsed[ci].cookie.contrast;
					dst.volumetric = parsed[ci].volumetric;
				}
				CL_RefPrintf( PRINT_ALL, "R_LoadWorldMap: %i map cookie/volumetric light(s)\n", worldData.numCookieLights );
			}
		}

		tr.world = &worldData;
		tr.mapLoading = qfalse;
	}
#ifdef USE_VBO_SS
	DF3_WORLD_TIME( "surface sprite VBO", R_BuildSurfaceSpritesVBO( worldData, index ) );
#endif
	R_DfwReleaseLightmapCpuCache( worldData );
	if ( R_CachedMapImage() ) {
		R_ReleaseCachedMapImage();
	}
	tr_worldWholeNs += Sys_Nanoseconds() - df3Whole;
}

void RE_LoadWorldMap( const char *name )
{
	R_SetUsingCachedMap( qtrue );
	RE_LoadWorldMap_Actual( name, s_worldData, 0 );

#ifdef VK_CUBEMAP
	if ( vk.cubemapActive && tr.numCubemaps )
		R_RenderAllCubemaps();
#endif

	R_SetUsingCachedMap( qfalse );

	R_ReportFakeLightVolumes();
#ifdef USE_VK_PBR
	R_ReportMaterialMaps();
#endif
	R_ReportLiquids();
	R_SetSkyCubeForWorld( s_worldData );
	vk_set_clearcolor();
}
