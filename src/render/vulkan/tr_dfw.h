/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_RENDER_VULKAN_TR_DFW_H
#define DF3_RENDER_VULKAN_TR_DFW_H

// Runtime .dfw + external .dfl world loader, direct GPU SoA VBO/IBO rendering,
// and BVH culling/decal walkers for the Vulkan renderer (FMT-03, FMT-06, WLD-08).
// Zero runtime tr_curve.cpp calls, zero legacy msurface_t/srfTriangles_t/AppendClusterSlices.

#include "tr_local.h"

// Attempt to load level/<base>.dfw (and optional light/<base>.dfl) into worldData.
// Returns qtrue if .dfw existed and was loaded; qfalse if no .dfw exists.
// Malformed .dfw files raise Com_Error( ERR_DROP, ... ) loudly.
qboolean R_TryLoadDfwWorldMap( const char *name, world_t &worldData, int index );

// Free heap-owned DFW render structures (called on world reload and RE_Shutdown).
void R_FreeDfwWorldData( world_t &worldData );

// Bilinearly sample a loaded .dfl lightmap page in linear HDR RGB (used when building
// surface sprite VBOs so grass/foliage matches terrain lighting and baked shadows).
qboolean R_DfwSampleLightmap( const world_t &worldData, int lmIndex, float u, float v, vec3_t outRgb );
// ENG-46: Sample baked .dfl deluxemap directional fraction [0..0.85] for surface sprites.
qboolean R_DfwSampleLightmapDirectFrac( const world_t &worldData, int lmIndex, float u, float v, float *outDirectFrac );

// Release temporary CPU lightmap copies after surface sprite VBO generation completes.
void R_DfwReleaseLightmapCpuCache( world_t &worldData );

// SKY-09: return the FMT-03 sky cubemap (either loaded from sky.cubemap or
// synthesized from sky gradient/sun parameters), or NULL if none.
image_t *R_DfwGetSkyCube( const world_t *world );
qboolean R_DfwHasExplicitSkyCube( const world_t *world );

// SKY-11 / PBR-51: read FMT-03 SkyData sun/horizon/cloud parameters if the
// world provides a native DFW sky block.
qboolean R_DfwGetSkyParams( const world_t *world,
							vec3_t outSunDir,
							vec3_t outSunColor,
							vec3_t outZenithColor,
							vec3_t outHorizonColor,
							float *outCloudHeight );

// SKY-10: pre-resolved, back-to-front sorted 2.5D distant horizon ring layers
// loaded once from dfw::SkyData::horizonLayers at map load.
typedef struct dfwHorizonRing_s {
	image_t		*texture;
	image_t		*emissive;
	float		radius;
	float		heightOffset;
	float		parallaxFactor;
	float		fogDensityScale;
} dfwHorizonRing_t;

uint32_t R_DfwGetHorizonRings( const world_t *world, const dfwHorizonRing_t **outRings );

// VOL-07 / VOL-08: static top-down roof height map (baked in DFW ROOF chunk or
// built once at map load from solid non-sky world geometry).
namespace dfw {
struct RoofDepthData;
struct OrbitalPlanetData;
}
const dfw::RoofDepthData *R_DfwGetRoofDepth( const world_t *world );

// SKY-15: read optional procedural orbital planet parameters from DFW SKY_ chunk.
qboolean R_DfwGetSkyOrbital( const world_t *world, dfw::OrbitalPlanetData *outData );

// VOL-28: live look-dev console command `fog [off | <r> <g> <b> <depth> [planeZ]]`.
void R_FogCommand_f( void );

// P4-3 (ENG-36): resolve effective Volumetric Height Fog state (cvar override, refdef, or worldspawn)
// and live look-dev console command `heightfog [off | <r> <g> <b> <density> <falloff> <planeZ> [startDist] [maxOpacity]]`.
qboolean R_GetActiveHeightFog( df3::godrays::HeightFogParams *out, const trRefdef_t *refdef );
void R_HeightFogCommand_f( void );

// IBL-02: load DFW IBLP probe entries and offline .ktx2 cubemaps (prefilter + irradiance)
// alongside light/<map>.dfl, leaving missing probes unset so load-time capture can fall back.
void R_DfwLoadIblProbes( const world_t &worldData );

// Direct GPU VBO/IBO draw submission for SF_DFW_CLUSTER (WLD-08).
void RB_SurfaceDfwCluster( const dfwCluster_t *cl );

// Plane query for SS_PORTAL / mirror surfaces backed by SF_DFW_CLUSTER.
qboolean R_DfwPlaneForCluster( const dfwCluster_t *cl, cplane_t *plane );

// Compact CPU geometry view (for decals R_MarkFragments and surface sprites).
typedef struct dfwClusterCpuView_s {
	const float		*positions;   // 3 * totalVertices
	const float		*normals;     // 3 * totalVertices
	const float		*uv1;         // 2 * totalVertices
	const byte		*colors;      // 4 * totalVertices
	const uint32_t	*indices;     // global index buffer
	uint32_t		totalVertices;
	uint32_t		firstIndex;
	uint32_t		numIndexes;
} dfwClusterCpuView_t;

qboolean R_DfwGetClusterCpuView( const world_t &worldData, const dfwCluster_t *cl, dfwClusterCpuView_t *out );

// BVH-backed cluster walkers (worldData.dfw != nullptr).
int R_DfwPointCluster( const world_t *world, const vec3_t p );
void R_DfwAddWorldSurfaces( world_t *world, void (*addClusterFn)( dfwCluster_t *cl ) );
void R_DfwAddInstanceSurfaces( world_t *world );
void R_DfwGetWorldFlares( const world_t *world, const srfFlare_t **outFlares, uint32_t *outCount );
void R_DfwCollectLightSurfaces( world_t *world, const dlight_t *dl, void (*addLitFn)( dfwCluster_t *cl ) );
void R_DfwBoxClusters( world_t *world,
					   const vec3_t mins,
					   const vec3_t maxs,
					   dfwCluster_t **list,
					   int listSize,
					   int *numClusters );

#endif // DF3_RENDER_VULKAN_TR_DFW_H
