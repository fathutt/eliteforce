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

// Runtime .dfw + external .dfl world loader and BVH culling/decal walkers for
// the Vulkan renderer (FMT-03, FMT-04, FMT-06).
// Zero runtime tr_curve.cpp calls: patches arrive as pre-tessellated, stitched,
// meshoptimizer-optimized triangle clusters.

#include "tr_local.h"

// Attempt to load level/<base>.dfw (and optional light/<base>.dfl) into worldData.
// Returns qtrue if .dfw existed and was loaded; qfalse if no .dfw exists (fallback .bsp).
// Malformed .dfw files raise Com_Error( ERR_DROP, ... ) loudly.
qboolean R_TryLoadDfwWorldMap( const char *name, world_t &worldData, int index );

// Free heap-owned DFW render structures (called on world reload and RE_Shutdown).
void R_FreeDfwWorldData( world_t &worldData );

// Bilinearly sample a loaded .dfl lightmap page in linear HDR RGB (used when building
// surface sprite VBOs so grass/foliage matches terrain lighting and baked shadows).
qboolean R_DfwSampleLightmap( const world_t &worldData, int lmIndex, float u, float v, vec3_t outRgb );

// Release temporary CPU lightmap copies after surface sprite VBO generation completes.
void R_DfwReleaseLightmapCpuCache( world_t &worldData );

// SKY-09: return the FMT-03 sky cubemap (either loaded from sky.cubemap or
// synthesized from sky gradient/sun parameters), or NULL if none.
image_t *R_DfwGetSkyCube( const world_t *world );

// BVH-backed replacements for BSP node/leaf walkers when worldData.dfw != nullptr.
int R_DfwPointCluster( const world_t *world, const vec3_t p );
void R_DfwAddWorldSurfaces( world_t *world, void (*addSurfFn)( msurface_t *surf ) );
void R_DfwCollectLightSurfaces( world_t *world, const dlight_t *dl, void (*addLitFn)( msurface_t *surf ) );
void R_DfwBoxSurfaces( world_t *world,
					   const vec3_t mins,
					   const vec3_t maxs,
					   surfaceType_t **list,
					   int listSize,
					   int *numSurfaces,
					   const vec3_t dir );

#endif // DF3_RENDER_VULKAN_TR_DFW_H
