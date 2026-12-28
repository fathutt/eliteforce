/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// P4-1 (ENG-32) unit tests for split retro-albedo / smooth-normal sampler policy.

#include "render/vulkan/vk_sampler_policy.h"

#include <cmath>
#include <cstdio>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL line %d: %s\n", __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

int main() {
	using namespace df3::vk_sampler;

	// 1. Albedo/ORM world texture in default retro mode (GL_NEAREST_MIPMAP_NEAREST) at 16x aniso:
	//    crisp NEAREST close-up magnification, NEAREST mip steps, LINEAR minification + 16x aniso
	//    so oblique floors/corridors stay sharp without mush or pixel sparkle.
	{
		ImageFilterClass albedo{};
		albedo.hasMipmaps = true;
		const ResolvedGlFilter gl = ResolveImageGlFilter( albedo, GlFilter::Nearest, GlFilter::NearestMipmapNearest );
		CHECK( gl.magFilter == GlFilter::Nearest );
		CHECK( gl.minFilter == GlFilter::NearestMipmapNearest );
		CHECK( !gl.noAnisotropy );

		const ResolvedVkSampler vk = ResolveVkSamplerParams( gl.magFilter, gl.minFilter, gl.noAnisotropy, 16.0f );
		CHECK( vk.magFilter == FilterMode::Nearest );
		CHECK( vk.minFilter == FilterMode::Linear );
		CHECK( vk.mipmapMode == MipmapMode::Nearest );
		CHECK( vk.anisotropyEnable );
		CHECK( std::fabs( vk.maxAnisotropy - 16.0f ) < 0.01f );
		CHECK( !vk.clampLodSingleMip );

		// At 1x aniso (anisotropy off), minFilter drops back to pure NEAREST.
		const ResolvedVkSampler vkNoAniso = ResolveVkSamplerParams( gl.magFilter, gl.minFilter, gl.noAnisotropy, 1.0f );
		CHECK( vkNoAniso.magFilter == FilterMode::Nearest );
		CHECK( vkNoAniso.minFilter == FilterMode::Nearest );
		CHECK( vkNoAniso.mipmapMode == MipmapMode::Nearest );
		CHECK( !vkNoAniso.anisotropyEnable );
	}

	// 2. Normal maps are ALWAYS smooth (LINEAR + LINEAR mipmaps + 16x aniso),
	//    even when global r_textureMode is retro NEAREST.
	{
		ImageFilterClass normalMap{};
		normalMap.hasMipmaps = true;
		normalMap.isNormalMap = true;
		const ResolvedGlFilter gl = ResolveImageGlFilter( normalMap, GlFilter::Nearest, GlFilter::NearestMipmapNearest );
		CHECK( gl.magFilter == GlFilter::Linear );
		CHECK( gl.minFilter == GlFilter::LinearMipmapLinear );
		CHECK( !gl.noAnisotropy );

		const ResolvedVkSampler vk = ResolveVkSamplerParams( gl.magFilter, gl.minFilter, gl.noAnisotropy, 16.0f );
		CHECK( vk.magFilter == FilterMode::Linear );
		CHECK( vk.minFilter == FilterMode::Linear );
		CHECK( vk.mipmapMode == MipmapMode::Linear );
		CHECK( vk.anisotropyEnable );
		CHECK( std::fabs( vk.maxAnisotropy - 16.0f ) < 0.01f );
	}

	// 3. Lightmaps stay smooth (LINEAR_MIPMAP_LINEAR + 16x aniso), cubemaps/IBL stay smooth
	//    without anisotropy, 3D lightgrid stays linear without anisotropy, UI (no mipmaps) stays linear.
	{
		ImageFilterClass lm{};
		lm.hasMipmaps = true;
		lm.isLightmap = true;
		const ResolvedGlFilter glLm = ResolveImageGlFilter( lm, GlFilter::Nearest, GlFilter::NearestMipmapNearest );
		CHECK( glLm.magFilter == GlFilter::Linear );
		CHECK( glLm.minFilter == GlFilter::LinearMipmapLinear );
		CHECK( !glLm.noAnisotropy );

		ImageFilterClass cube{};
		cube.hasMipmaps = true;
		cube.isCubemap = true;
		const ResolvedGlFilter glCube = ResolveImageGlFilter( cube, GlFilter::Nearest, GlFilter::NearestMipmapNearest );
		CHECK( glCube.magFilter == GlFilter::Linear );
		CHECK( glCube.minFilter == GlFilter::LinearMipmapLinear );
		CHECK( glCube.noAnisotropy );

		ImageFilterClass vol{};
		vol.hasMipmaps = true;
		vol.is3DVolume = true;
		const ResolvedGlFilter glVol = ResolveImageGlFilter( vol, GlFilter::Nearest, GlFilter::NearestMipmapNearest );
		CHECK( glVol.magFilter == GlFilter::Linear );
		CHECK( glVol.minFilter == GlFilter::Linear );
		CHECK( glVol.noAnisotropy );

		ImageFilterClass ui{};
		ui.hasMipmaps = false;
		ui.isUiOrService = true;
		const ResolvedGlFilter glUi = ResolveImageGlFilter( ui, GlFilter::Nearest, GlFilter::NearestMipmapNearest );
		CHECK( glUi.magFilter == GlFilter::Linear );
		CHECK( glUi.minFilter == GlFilter::Linear );
		CHECK( glUi.noAnisotropy );

		// ENG-56: Non-mipmapped 3D VFX sprites (blaster bolts, sparks, explosions) follow
		// retro NEAREST magnification when retroEffects is enabled, while UI/fonts stay smooth.
		ImageFilterClass vfx{};
		vfx.hasMipmaps = false;
		vfx.isUiOrService = false;
		vfx.retroEffects = true;
		const ResolvedGlFilter glVfx = ResolveImageGlFilter( vfx, GlFilter::Nearest, GlFilter::NearestMipmapNearest );
		CHECK( glVfx.magFilter == GlFilter::Nearest );
		CHECK( glVfx.minFilter == GlFilter::Linear );
		CHECK( glVfx.noAnisotropy );

		// With retroEffects disabled (DF4 smooth preset), VFX stay smooth LINEAR.
		vfx.retroEffects = false;
		const ResolvedGlFilter glVfxSmooth = ResolveImageGlFilter( vfx, GlFilter::Nearest, GlFilter::NearestMipmapNearest );
		CHECK( glVfxSmooth.magFilter == GlFilter::Linear );
		CHECK( glVfxSmooth.minFilter == GlFilter::Linear );

		// Name classifier distinguishes UI/service textures from 3D VFX sprites.
		CHECK( IsUiOrServiceTextureName( "fonts/ergoec" ) );
		CHECK( IsUiOrServiceTextureName( "gfx/2d/crosshair" ) );
		CHECK( IsUiOrServiceTextureName( "rml/hud_bg.png" ) );
		CHECK( IsUiOrServiceTextureName( "*white" ) );
		CHECK( !IsUiOrServiceTextureName( "gfx/effects/bryar_blob" ) );
		CHECK( !IsUiOrServiceTextureName( "gfx/damage/burnmark1" ) );
		CHECK( !IsUiOrServiceTextureName( "effect/explosion_flipbook" ) );

		// FIX-08: Smooth sky/nebula and soft VFX sprite cards always filter linearly.
		CHECK( IsSmoothVfxOrSkyTextureName( "sprites/flare_blue" ) );
		CHECK( IsSmoothVfxOrSkyTextureName( "models/sky/nebula_purple" ) );
		CHECK( IsSmoothVfxOrSkyTextureName( "texture/shaderfx/borg_beam" ) );
		CHECK( !IsSmoothVfxOrSkyTextureName( "textures/borg/wall_panel01" ) );
		CHECK( !IsSmoothVfxOrSkyTextureName( "models/char/munro_torso" ) );

		// REF-03: Smooth-flagged non-mipmapped VFX sprites stay linear even when retroEffects is active.
		ImageFilterClass smoothNoMip{};
		smoothNoMip.hasMipmaps = false;
		smoothNoMip.isNormalMap = true;
		smoothNoMip.retroEffects = true;
		const ResolvedGlFilter res = ResolveImageGlFilter( smoothNoMip, GlFilter::Nearest, GlFilter::NearestMipmapNearest );
		CHECK( res.magFilter == GlFilter::Linear );
		CHECK( res.minFilter == GlFilter::Linear );
	}

	// 4. Pure single-mip GL_NEAREST keeps anisotropy disabled and clamps maxLod.
	{
		const ResolvedVkSampler vk = ResolveVkSamplerParams( GlFilter::Nearest, GlFilter::Nearest, false, 16.0f );
		CHECK( vk.magFilter == FilterMode::Nearest );
		CHECK( vk.minFilter == FilterMode::Nearest );
		CHECK( vk.clampLodSingleMip );
		CHECK( !vk.anisotropyEnable );
	}

	// 5. Bilinear (GL_LINEAR_MIPMAP_NEAREST) preserves 16x anisotropy too.
	{
		const ResolvedVkSampler vk = ResolveVkSamplerParams( GlFilter::Linear, GlFilter::LinearMipmapNearest, false, 16.0f );
		CHECK( vk.magFilter == FilterMode::Linear );
		CHECK( vk.minFilter == FilterMode::Linear );
		CHECK( vk.mipmapMode == MipmapMode::Nearest );
		CHECK( vk.anisotropyEnable );
		CHECK( std::fabs( vk.maxAnisotropy - 16.0f ) < 0.01f );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "vk_sampler_policy_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
