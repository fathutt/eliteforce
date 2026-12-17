/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-17 / VOL-12 / VOL-07: Vulkan SSBO-instanced FX particle & ribbon renderer.

#ifndef DF3_RENDER_VULKAN_VK_FX_H
#define DF3_RENDER_VULKAN_VK_FX_H

#include "tr_local.h"
#include "tr_fx_batch.h"

// Public renderer entrypoints (wired into refexport_t).
void RE_AddFxInstances( qhandle_t hShader, const refFxInstance_t *instances, int count, int flags );
void RE_ClearFxInstances( void );

// Backend draw entrypoint called after RB_EndOpaqueSurfaces() when
// scene_depth_texture is resolved and ready for soft particles.
void RB_DrawFxInstancedBatches( void );

// Direct single-batch helper for internal Vulkan callers (e.g., VOL-07 1-draw weather).
void RB_DrawFxInstancesDirect(
	image_t *image,
	const df3::fx::GpuFxInstance *instances,
	uint32_t count,
	df3::fx::FxBlend blend,
	qboolean depthHack );

#endif // DF3_RENDER_VULKAN_VK_FX_H
