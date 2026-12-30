/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "vk_fx.h"
#include "vk_local.h"
#include "dffx/dffx_profile.h"

#include <cmath>
#include <cstring>
#include <vector>

namespace {

df3::fx::FxBatcher s_fxBatcher;
std::vector<df3::fx::GpuFxInstance> s_fxFlat;
std::vector<df3::fx::FxDrawBatch> s_fxBatches;

df3::fx::FxBlend ResolveShaderBlend( const shader_t *sh, int flags ) {
	const int blendOverride = ( flags >> 2 ) & 3;
	if ( blendOverride == 1 ) return df3::fx::FxBlend::Alpha;
	if ( blendOverride == 2 ) return df3::fx::FxBlend::Additive;
	if ( blendOverride == 3 ) return df3::fx::FxBlend::Premul;

	if ( sh && sh->stages[0] ) {
		const unsigned bits = sh->stages[0]->stateBits & GLS_BLEND_BITS;
		if ( bits == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE ) ) {
			return df3::fx::FxBlend::Additive;
		}
		if ( bits == ( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE ) ) {
			return df3::fx::FxBlend::AlphaAdditive;
		}
		if ( bits == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA ) ) {
			return df3::fx::FxBlend::Premul;
		}
		if ( bits == ( GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA ) ) {
			return df3::fx::FxBlend::Alpha;
		}
	}
	return df3::fx::FxBlend::Additive;
}

image_t *ResolveShaderImage( const shader_t *sh ) {
	if ( sh && sh->stages[0] ) {
		const textureBundle_t &b = sh->stages[0]->bundle[0];
		if ( b.numImageAnimations > 0 && b.image[0] != nullptr ) {
			const int count = ( b.numImageAnimations > MAX_IMAGE_ANIMATIONS )
				? MAX_IMAGE_ANIMATIONS : b.numImageAnimations;
			int idx = 0;
			if ( count > 1 && b.imageAnimationSpeed > 0.0f ) {
				const double phase = std::fmod(
					static_cast<double>( backEnd.refdef.floatTime ) * static_cast<double>( b.imageAnimationSpeed ),
					static_cast<double>( count ) );
				idx = static_cast<int>( phase );
				if ( idx < 0 ) {
					idx += count;
				}
				if ( idx >= count ) {
					idx %= count;
				}
			}
			if ( b.image[idx] != nullptr ) {
				return b.image[idx];
			}
		}
		if ( b.image[0] != nullptr ) {
			return b.image[0];
		}
	}
	return tr.whiteImage;
}

void FillSoftParticleGlobal( vkUniformGlobal_t &g, qboolean isAdditive, qboolean premulAlpha ) {
	Com_Memset( &g, 0, sizeof( g ) );
	const float *p = backEnd.viewParms.projectionMatrix;
	if ( p[11] != 0.0f ) {
		g.viewDepth[0] = -p[10] / p[11];
		g.viewDepth[1] = -p[14] / p[11];
	}
	if ( vk.sceneDepthActive && backEnd.softParticlesReady && r_softParticles && r_softParticles->integer ) {
		g.softParticle[0] = r_softParticleScale ? r_softParticleScale->value : 16.0f;
		g.softParticleNear[0] = r_softParticleNear ? r_softParticleNear->value : 0.0f;
	}
	// z = premultiply RGB by alpha in fragment shader when hardware blend ignores src.a (ONE/ONE, ONE/1-SA).
	g.softParticle[2] = premulAlpha ? 1.0f : 0.0f;
	g.softParticle[3] = isAdditive ? 1.0f : 0.0f;
	// w = active dffx retro pixel grid for 3D VFX sprites (ENG-56 / M-05).
	const dffx::ProfileCaps fxCaps = dffx::GetProfileCapsForRetroTier( R_GetActiveRetroEffectsTier() );
	g.softParticleNear[3] = static_cast<float>( fxCaps.fxPixelGrid );
}

void BuildWorldViewProj( float outMvp[16] ) {
	float proj[16];
	Com_Memcpy( proj, backEnd.viewParms.projectionMatrix, sizeof( proj ) );
	proj[5] = -proj[5];
	myGlMultMatrix( backEnd.viewParms.world.modelViewMatrix, proj, outMvp );
}

} // namespace

void RE_ClearFxInstances( void )
{
	s_fxBatcher.Clear();
}

void RE_AddFxInstances( qhandle_t hShader, const refFxInstance_t *instances, int count, int flags )
{
	if ( !tr.registered || !instances || count <= 0 ) {
		return;
	}

	static_assert( sizeof( refFxInstance_t ) == sizeof( df3::fx::GpuFxInstance ),
		"refFxInstance_t and GpuFxInstance must have identical 80-byte layout" );

	const shader_t *sh = R_GetShaderByHandle( hShader );
	df3::fx::FxBatchKey key{};
	key.shaderHandle = hShader;
	key.blend = static_cast<uint8_t>( ResolveShaderBlend( sh, flags ) );
	key.depthHack = ( flags & 1 ) ? 1u : 0u;
	key.portal = ( flags & 2 ) ? 1u : 0u;

	s_fxBatcher.Add(
		key,
		reinterpret_cast<const df3::fx::GpuFxInstance *>( instances ),
		static_cast<uint32_t>( count ) );
}

void RB_DrawFxInstancesDirect(
	image_t *image,
	const df3::fx::GpuFxInstance *instances,
	uint32_t count,
	df3::fx::FxBlend blend,
	qboolean depthHack )
{
	if ( !instances || count == 0 || !backEndData ) {
		return;
	}
	if ( backEnd.depthPrepass || backEnd.refractionFill || vk.renderPassIndex != RENDER_PASS_MAIN ) {
		return;
	}

	uint32_t firstInst = 0;
	const uint32_t uploaded = vk_upload_fx_instances( instances, count, &firstInst );
	if ( uploaded == 0 ) {
		return;
	}

	const uint32_t blendIdx = static_cast<uint32_t>( blend ) & 3u;
	const uint32_t dhIdx = depthHack ? 1u : 0u;
	const uint32_t pipeline = vk.std_pipeline.fx_particle_pipeline[blendIdx][dhIdx];
	if ( !pipeline ) {
		return;
	}

	vk_select_texture( 0 );
	vk_bind( image ? image : tr.whiteImage );

	const qboolean isAdditive = ( blend == df3::fx::FxBlend::Additive || blend == df3::fx::FxBlend::AlphaAdditive ) ? qtrue : qfalse;
	const qboolean premulAlpha = ( blend == df3::fx::FxBlend::Additive || blend == df3::fx::FxBlend::Premul ) ? qtrue : qfalse;
	vkUniformGlobal_t fxGlobal;
	FillSoftParticleGlobal( fxGlobal, isAdditive, premulAlpha );
	vk_push_uniform_global( &fxGlobal );

	DrawItem item = {};
	item.pipeline = pipeline;
	item.pipeline_layout = vk.pipeline_layout;
	item.depthRange = depthHack ? DEPTH_RANGE_WEAPON : DEPTH_RANGE_NORMAL;
	item.polygonOffset = qfalse;
	item.identifier = 9;
	item.indexed = qfalse;
	item.draw.params.arrays.num_vertexes = 6;
	item.draw.params.arrays.instance_count = uploaded;
	item.draw.params.arrays.first_instance = firstInst;
	item.reset_uniform = qtrue;

	RB_AddDrawItemUniformBinding( item, &tr.worldEntity );
	BuildWorldViewProj( item.mvp );
	RB_AddDrawItem( backEndData->currentPass, item );
}

void RB_DrawFxInstancedBatches( void )
{
	if ( s_fxBatcher.QueuedCount() == 0 || !backEndData || !backEndData->currentPass ) {
		return;
	}
	if ( backEnd.depthPrepass || backEnd.refractionFill || vk.renderPassIndex != RENDER_PASS_MAIN ) {
		return;
	}

	const bool isPortal = ( backEnd.refdef.rdflags & RDF_SKYBOXPORTAL ) != 0;
	const uint32_t total = s_fxBatcher.BuildBatches( isPortal, s_fxFlat, s_fxBatches );
	if ( total == 0 || s_fxBatches.empty() ) {
		return;
	}

	uint32_t baseInst = 0;
	const uint32_t uploaded = vk_upload_fx_instances( s_fxFlat.data(), total, &baseInst );
	if ( uploaded == 0 ) {
		return;
	}

	float wvp[16];
	BuildWorldViewProj( wvp );

	int lastGlobalKey = -1;
	for ( const df3::fx::FxDrawBatch &batch : s_fxBatches ) {
		if ( batch.firstOffset >= uploaded ) {
			break;
		}
		const uint32_t avail = uploaded - batch.firstOffset;
		const uint32_t drawCount = ( batch.count <= avail ) ? batch.count : avail;
		if ( drawCount == 0 ) {
			continue;
		}

		const shader_t *sh = R_GetShaderByHandle( batch.key.shaderHandle );
		image_t *img = ResolveShaderImage( sh );
		const uint32_t blendIdx = batch.key.blend & 3u;
		const uint32_t dhIdx = batch.key.depthHack ? 1u : 0u;
		const uint32_t pipeline = vk.std_pipeline.fx_particle_pipeline[blendIdx][dhIdx];
		if ( !pipeline ) {
			continue;
		}

		const int isAdditive = ( blendIdx == static_cast<uint32_t>( df3::fx::FxBlend::Additive ) ||
								 blendIdx == static_cast<uint32_t>( df3::fx::FxBlend::AlphaAdditive ) ) ? 1 : 0;
		const int premulAlpha = ( blendIdx == static_cast<uint32_t>( df3::fx::FxBlend::Additive ) ||
								  blendIdx == static_cast<uint32_t>( df3::fx::FxBlend::Premul ) ) ? 1 : 0;
		const int globalKey = ( isAdditive << 1 ) | premulAlpha;
		if ( globalKey != lastGlobalKey ) {
			vkUniformGlobal_t fxGlobal;
			FillSoftParticleGlobal( fxGlobal, isAdditive ? qtrue : qfalse, premulAlpha ? qtrue : qfalse );
			vk_push_uniform_global( &fxGlobal );
			lastGlobalKey = globalKey;
		}

		vk_select_texture( 0 );
		vk_bind( img );

		DrawItem item = {};
		item.pipeline = pipeline;
		item.pipeline_layout = vk.pipeline_layout;
		item.depthRange = dhIdx ? DEPTH_RANGE_WEAPON : DEPTH_RANGE_NORMAL;
		item.polygonOffset = qfalse;
		item.identifier = 9;
		item.indexed = qfalse;
		item.draw.params.arrays.num_vertexes = 6;
		item.draw.params.arrays.instance_count = drawCount;
		item.draw.params.arrays.first_instance = baseInst + batch.firstOffset;
		item.reset_uniform = qtrue;

		RB_AddDrawItemUniformBinding( item, &tr.worldEntity );
		Com_Memcpy( item.mvp, wvp, sizeof( item.mvp ) );
		RB_AddDrawItem( backEndData->currentPass, item );
	}
}
