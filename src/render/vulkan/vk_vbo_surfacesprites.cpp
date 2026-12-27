/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#include "tr_local.h"
#include "tr_dfw.h"
#include "tr_dfl_decode.h"
#include "tr_surface_sprite_cards.h"

#ifdef USE_VBO_SS

#include <cmath>

extern cvar_t *r_ambientScale;
extern cvar_t *r_directedScale;

// The quad is the index buffer and nothing else. There was a vertex buffer
// beside it holding 0,1,2,3 - the same four numbers - bound at binding 0 and
// declared in the vertex shader, and no stage ever read it: the corner comes
// from gl_VertexIndex, which the indexed draw takes from these indices. FIX-24.
static void vk_create_surface_sprite_quad( void ) {
	// P4-4 (ENG-35): 36-index static IBO covering 1-card (0..5), cross2 (6..17),
	// and star3 (18..35) using disjoint gl_VertexIndex >> 2 card-slot bands.
	if ( !tr.ss.ibo )
		tr.ss.ibo = R_CreateIBO( "surface sprite quad",
			(const byte*)df3::surface_sprites::kCardIndices,
			sizeof(df3::surface_sprites::kCardIndices) );
}

//
// indirect instanced
//
static uint32_t vk_alloc_ss_group( const vk_ss_group_def_t *def ) {
    vk_ss_group_t *group;

    if ( tr.ss.groups_count >= SS_MAX_GROUP ) {
        Com_Error(ERR_DROP, "alloc_pipeline: MAX_VK_PIPELINES reached");
    }
	Com_Memset( &tr.ss.groups[tr.ss.groups_count], 0, sizeof(vk_ss_group_t) );

    group = &tr.ss.groups[tr.ss.groups_count];
    group->def = *def;
	group->num_commands = 0;
	Com_Memset( &group->cmd, 0, sizeof(group->cmd) );

    return tr.ss.groups_count++;
}

static uint32_t vk_find_ss_group_ext( const vk_ss_group_def_t *def ) {
    const vk_ss_group_def_t *cur_def;
    uint32_t index;

    for (index = 0; index < tr.ss.groups_count; index++) {
        cur_def = &tr.ss.groups[index].def;
        if (memcmp(cur_def, def, sizeof(*def)) == 0) {
            goto found;
        }
    }

    index = vk_alloc_ss_group(def);
found:

    return index;
}

#if 0
bool vk_try_merge_surface_sprite_cmd(vk_ss_group_t *group, int firstInstance, int instanceCount)
{
	uint32_t i;
	int new_start, new_end, start, end;

    new_start = firstInstance;
    new_end = firstInstance + instanceCount;

    for ( i = 0; i < group->num_commands; i++ )
	{
        vk_ss_group_cmd_t *cmd = &group->cmd[i];
        start = cmd->firstInstance;
        end = cmd->firstInstance + cmd->numInstances;

        if ( new_end == start ) // merge before
		{
            cmd->firstInstance = new_start;
            cmd->numInstances += instanceCount;
            return true;
        }
		else if ( new_start == end )  // merge after
		{
            cmd->numInstances += instanceCount;
            return true;
        }
		else if ( new_start >= start && new_end <= end ) // skip
		{
            return true;
        }
    }

    return false;
}
#endif

void vk_push_surface_sprites_cmd( const vk_ss_group_def_t *def, int firstInstance, int instanceCount ) 
{
	uint32_t group_id = vk_find_ss_group_ext( def );

	vk_ss_group_t *group = &tr.ss.groups[group_id];
    
#if 0
	if ( vk_try_merge_surface_sprite_cmd( group, firstInstance, instanceCount ) ) 
        return;
#endif

	if ( group->num_commands < SS_MAX_GROUP_CMD ) 
	{
		vk_ss_group_cmd_t *cmd = &group->cmd[group->num_commands++];

		cmd->firstInstance = firstInstance;
		cmd->numInstances = instanceCount;
		return;
	}
}

//
// storage buffer
// 
static void vk_destroy_surface_sprites_ssbo( vk_storage_buffer_t *buffer )
{
	// VMA owns the mapping, so there is no unmap to keep balanced here.
	vk_destroy_buffer_memory( &buffer->buffer, &buffer->allocation );
	buffer->buffer_ptr = nullptr;

	if ( buffer->descriptor )
		vkFreeDescriptorSets(vk.device, vk.descriptor_pool, 1, &buffer->descriptor);

	Com_Memset( buffer, 0, sizeof( *buffer ) );
}

static void vk_destroy_surface_sprites_ssbos( void )
{
	uint32_t i;
	const uint32_t max_ssbos = (MAX_SUB_BSP + 1);

	for ( i = 0; i < max_ssbos; i++ ) 
		vk_destroy_surface_sprites_ssbo( &vk.surface_sprites_ssbo[i] );
}

static void vk_create_surface_sprites_ssbo_descriptor( vk_storage_buffer_t *buffer, int index )
{
	VkDescriptorSetAllocateInfo	alloc;
	VkDescriptorBufferInfo		info;
	VkWriteDescriptorSet		desc;

	alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	alloc.pNext = nullptr;
	alloc.descriptorPool = vk.descriptor_pool;
	alloc.descriptorSetCount = 1;
	alloc.pSetLayouts = &vk.set_layout_storage;
	VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &buffer->descriptor ) );

	info.buffer = buffer->buffer;
	info.offset = 0;
	info.range = sizeof(SurfaceSpriteBlock);

	desc.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	desc.dstSet = buffer->descriptor;
	desc.dstBinding = VK_DESC_UNIFORM_MAIN_BINDING;
	desc.dstArrayElement = 0;
	desc.descriptorCount = 1;
	desc.pNext = nullptr;
	desc.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
	desc.pImageInfo = nullptr;
	desc.pBufferInfo = &info;
	desc.pTexelBufferView = nullptr;

	vkUpdateDescriptorSets(vk.device, 1, &desc, 0, nullptr);
	VK_SET_OBJECT_NAME( buffer->descriptor, va("surface sprite world data: [%d]", index), VK_DEBUG_REPORT_OBJECT_TYPE_DESCRIPTOR_SET_EXT );
}

static qboolean vk_create_surface_sprites_ssbo( const world_t &worldData, const int index )
{
	uint32_t i, j;
	uint32_t num_stages = 0;

	if ( vk.device == VK_NULL_HANDLE )
		return qfalse;

	for ( i = 0; (int)i < tr.numShaders; ++i ) 
	{
		const shader_t *shader = tr.shaders[i];
		
		if ( shader->surface_sprites.num_stages && shader->surface_sprites.ssbo_index == ~0U )
		{
			num_stages += shader->surface_sprites.num_stages;
		}
	}

	if ( num_stages == 0 )
		return qfalse;

	vk_storage_buffer_t *buffer = &vk.surface_sprites_ssbo[index];

	vk_destroy_surface_sprites_ssbo( buffer );	// reset

	vk_create_storage_buffer( buffer, num_stages * vk.surface_sprites_ssbo_item_size, va("surface sprites [%d]", index) );
	vk_create_surface_sprites_ssbo_descriptor( buffer, index );

	size_t stage_offset = 0;
	for ( i = 0; (int)i < tr.numShaders; i++ )
	{
		shader_t *shader = tr.shaders[i];

		if ( !shader->surface_sprites.num_stages )
			continue;

		if ( shader->surface_sprites.ssbo_index != ~0U )
			continue;

		shader->surface_sprites.ssbo_index = index;

		for ( j = 0; (int)j < shader->numUnfoggedPasses; j++ )
		{
			const shaderStage_t *stage = shader->stages[j];

			if ( !stage )
				break;

			if ( !stage->ss || stage->ss->type == SURFSPRITE_NONE )
				continue;

			if ( j > 0 && (stage->stateBits & GLS_DEPTHFUNC_EQUAL) )
				continue;

			SurfaceSpriteBlock block = {};
			surfaceSprite_t *ss = stage->ss;

			block.fxGrow[0]			= ss->fxGrow[0];
			block.fxGrow[1]			= ss->fxGrow[1];
			block.fxDuration		= ss->fxDuration;
			block.fadeStartDistance = ss->fadeDist;
			block.fadeEndDistance	= MAX(ss->fadeDist + 250.f, ss->fadeMax);
			block.fadeScale			= ss->fadeScale;
			block.wind				= ss->wind;
			block.windIdle			= ss->windIdle;
			block.fxAlphaStart		= ss->fxAlphaStart;
			block.fxAlphaEnd		= ss->fxAlphaEnd;

			// ENG-46 (BUG-14): Dominant map sun/moon direction and directional strength
			// for wrap-diffuse & backlit translucency on multi-card grass tufts.
			vec3_t skySunDir = { 0.0f, 0.0f, 1.0f };
			vec3_t skySunCol = { 0.0f, 0.0f, 0.0f };
			qboolean hasSky = R_DfwGetSkyParams( &worldData, skySunDir, skySunCol, nullptr, nullptr, nullptr );
			if ( !hasSky || ( skySunCol[0] <= 1e-4f && skySunCol[1] <= 1e-4f && skySunCol[2] <= 1e-4f ) )
			{
				VectorCopy( tr.sunDirection, skySunDir );
				VectorScale( tr.sunLight, 1.0f / 255.0f, skySunCol );
			}
			const float sunLen = VectorNormalize( skySunDir );
			const float sunStr = ( sunLen > 1e-4f && skySunDir[2] > 0.03f )
				? df3::surface_sprites::ComputeSunDirectionalStrength( skySunCol )
				: 0.0f;
			block.sunLightDir[0] = ( sunLen > 1e-4f ) ? skySunDir[0] : 0.0f;
			block.sunLightDir[1] = ( sunLen > 1e-4f ) ? skySunDir[1] : 0.0f;
			block.sunLightDir[2] = ( sunLen > 1e-4f ) ? skySunDir[2] : 1.0f;
			block.sunLightDir[3] = sunStr;

			// copy to storage buffer
			uint8_t *dst = (uint8_t *)buffer->buffer_ptr + stage_offset;
			Com_Memcpy( dst, &block, sizeof(SurfaceSpriteBlock) );

			ss->ssbo_bits = SS_PACK_SSBO_BITS( shader->surface_sprites.ssbo_index, stage_offset );

			stage_offset += vk.surface_sprites_ssbo_item_size;
		}
	}

	return qtrue;
}

//
// estimate surface sprite count
//
static void vk_surface_sprites_estimate_in_triangle(const vec3_t *p0, const vec3_t *p1, const vec3_t *p2, float density, uint32_t *count )
{
	const vec2_t p01 = { (*p1)[0] - (*p0)[0], (*p1)[1] - (*p0)[1] };
	const vec2_t p02 = { (*p2)[0] - (*p0)[0], (*p2)[1] - (*p0)[1] };

	const float zarea = fabsf( p02[0] * p01[1] - p02[1] * p01[0] );
	if ( zarea <= 1.0f )
		return;

	const float step = density * Q_rsqrt( zarea );

	for ( float a = 0.0f; a < 1.0f; a += step ) {
		for ( float b = 0.0f, bend = 1.0f - a; b < bend; b += step )
			(*count)++;
	}
}

static uint32_t vk_surface_sprites_estimate( const world_t &worldData, const dfwCluster_t *cl, float density, const shaderStage_t *stage )
{
	(void)stage;
	uint32_t count = 0;
	dfwClusterCpuView_t view;
	if ( !R_DfwGetClusterCpuView( worldData, cl, &view ) )
		return 0;

	for ( uint32_t i = 0; i + 2 < view.numIndexes; i += 3 )
	{
		const uint32_t i0 = view.indices[view.firstIndex + i + 0];
		const uint32_t i1 = view.indices[view.firstIndex + i + 1];
		const uint32_t i2 = view.indices[view.firstIndex + i + 2];
		if ( i0 >= view.totalVertices || i1 >= view.totalVertices || i2 >= view.totalVertices )
			continue;

		vec3_t p0, p1, p2;
		VectorCopy( view.positions + (size_t)i0 * 3, p0 );
		VectorCopy( view.positions + (size_t)i1 * 3, p1 );
		VectorCopy( view.positions + (size_t)i2 * 3, p2 );
		vk_surface_sprites_estimate_in_triangle( &p0, &p1, &p2, density, &count );
	}

	return count;
}

//
// create vertex data - thanks to OpenJK rend2 - tr_bsp.cpp: R_CreateSurfaceSpritesVertexData()
//
// Encode linear HDR light [0..4] into 8-bit UNORM via sqrt(L * 0.25) so
// shadows retain smooth precision without clipping bright sunlight.
// Decoded in surface_sprite_vert.tmpl as (in_color.rgb * in_color.rgb * 4.0).
static inline float vk_ss_srgb_to_linear( float c )
{
	c = Com_Clamp( 0.0f, 1.0f, c );
	return ( c <= 0.04045f ) ? ( c / 12.92f ) : std::pow( ( c + 0.055f ) / 1.055f, 2.4f );
}

static inline byte vk_ss_encode_hdr_light( float linear )
{
	const float clamped = Com_Clamp( 0.0f, 4.0f, linear );
	return (byte)( std::sqrt( clamped * 0.25f ) * 255.0f + 0.5f );
}

static void vk_surface_sprites_create_vertex_data_in_triangle( const world_t &worldData, float density,
	const shaderStage_t *stage, int lmIndex, sprite_t *sprites,
	uint32_t *count, vec4_t *color, bool vertexLit, bool isLitSprite,
	vec3_t *p0, vec3_t *p1, vec3_t *p2,
	vec4_t *c0, vec4_t *c1, vec4_t *c2,
	const vec2_t *lm0, const vec2_t *lm1, const vec2_t *lm2 )
{
	uint32_t i;

	const vec2_t p01 = { (*p1)[0] - (*p0)[0], (*p1)[1] - (*p0)[1] };
	const vec2_t p02 = { (*p2)[0] - (*p0)[0], (*p2)[1] - (*p0)[1] };

	const float zarea = fabsf( p02[0] * p01[1] - p02[1] * p01[0] );
	if ( zarea <= 1.0f )
		return;

	const float step = density * Q_rsqrt( zarea );

	for ( float a = 0.0f; a < 1.0f; a += step ) 
	{
		for ( float b = 0.0f, bend = 1.0f - a; b < bend; b += step ) 
		{
			float x = flrand( 0.0f, 1.0f ) * step + a;
			float y = flrand( 0.0f, 1.0f ) * step + b;
			float z = 1.0f - x - y;

			// Ensure we're inside the triangle bounds.
			if ( x > 1.0f ) continue;
			if ( ( x + y ) > 1.0f ) continue;

			// Calculate position inside triangle.
			// pos = (((p0*x) + p1*y) + p2*z)
			vec4_t cl = { 0 };
			sprite_t sprite = {};
			VectorMA( sprite.position, x, *p0, sprite.position );
			VectorMA( sprite.position, y, *p1, sprite.position );
			VectorMA( sprite.position, z, *p2, sprite.position );
			sprite.position[3] = flrand( 0.0f, 1.0f );

			// x*x + y*y = 1.0
			// => y*y = 1.0 - x*x
			// => y = -/+sqrt(1.0 - x*x)
			float nx = flrand( -1.0f, 1.0f );
			float ny = std::sqrt( 1.0f - nx*nx );
			ny *= irand( 0, 1 ) ? -1 : 1;

			VectorSet(sprite.normal, nx, ny, 0.0f);

			sprite.widthHeight[0] = stage->ss->width*(1.0f + (stage->ss->variance[0] * flrand(0.0f, 1.0f)));
			sprite.widthHeight[1] = stage->ss->height*(1.0f + (stage->ss->variance[1] * flrand(0.0f, 1.0f)));
			if ( stage->ss->facing == SURFSPRITE_FACING_DOWN )
				sprite.widthHeight[1] *= -1.0f;

			sprite.skew[0] = stage->ss->height * stage->ss->vertSkew * flrand(-1.0f, 1.0f);
			sprite.skew[1] = stage->ss->height * stage->ss->vertSkew * flrand(-1.0f, 1.0f);

			if ( isLitSprite )
			{
				vec3_t lit = { 1.0f, 1.0f, 1.0f };
				bool sampledDfl = false;
				float directness = 1.0f;

				// 1. Prefer exact baked .dfl lightmap at the sprite's foot so grass
				//    picks up sharp tree/rock shadows matching the terrain below it.
				if ( lmIndex >= 0 && lm0 && lm1 && lm2 )
				{
					const float lmU = x * (*lm0)[0] + y * (*lm1)[0] + z * (*lm2)[0];
					const float lmV = x * (*lm0)[1] + y * (*lm1)[1] + z * (*lm2)[1];
					if ( R_DfwSampleLightmap( worldData, lmIndex, lmU, lmV, lit ) )
					{
						sampledDfl = true;
						float df = 0.70f;
						if ( R_DfwSampleLightmapDirectFrac( worldData, lmIndex, lmU, lmV, &df ) )
						{
							// Map deluxe.a [0..0.70] into [0.25..1.0] so grass in direct moon/sun
							// gets crisp directional card shading while deep shadows stay gently modelled.
							directness = Com_Clamp( 0.25f + ( df / 0.70f ) * 0.75f, 0.25f, 1.0f );
						}
					}
				}

				// 2. Fallback for nolightmap surfaces (e.g. grasspatchy_sprite) on .dfw/.dfl:
				//    sample the baked HDR lightgrid slightly above the ground.
				if ( !sampledDfl && worldData.lightGridDataHdr && worldData.lightGridArray32 )
				{
					float samplePt[3] = {
						sprite.position[0],
						sprite.position[1],
						sprite.position[2] + fabsf( sprite.widthHeight[1] ) * 0.4f
					};
					float amb255[3] = { 0.0f, 0.0f, 0.0f };
					float dir255[3] = { 0.0f, 0.0f, 0.0f };
					float dirVec[3] = { 0.0f, 0.0f, 1.0f };
					const float hdrAmbientScale = ( worldData.dflBakerVersion >= 1u )
						? ( r_ambientScale->value * ( 1.0f / 0.6f ) )
						: r_ambientScale->value;
					df3::dfl_runtime::SampleHdrLightGrid(
						worldData.lightGridOrigin, worldData.lightGridInverseSize, worldData.lightGridBounds,
						worldData.lightGridDataHdr, static_cast<uint32_t>( worldData.numGridDataElements ),
						worldData.lightGridArray32, static_cast<uint32_t>( worldData.numGridArrayElements ),
						samplePt, styleColors, hdrAmbientScale, r_directedScale->value,
						amb255, dir255, dirVec );
					for ( i = 0; i < 3; ++i )
						lit[i] = ( amb255[i] + dir255[i] * 0.65f ) * ( 1.0f / 255.0f );
					const float ambL = amb255[0] * 0.2126f + amb255[1] * 0.7152f + amb255[2] * 0.0722f;
					const float dirL = dir255[0] * 0.2126f + dir255[1] * 0.7152f + dir255[2] * 0.0722f;
					const float ratio = dirL / ( ambL + dirL + 1e-3f );
					directness = Com_Clamp( 0.25f + ratio * 1.15f, 0.25f, 1.0f );
					sampledDfl = true;
				}

				sprite.normal[2] = directness;

				// 3. Legacy BSP fallback: linearize vertex/constant colour so shadows match HDR.
				if ( !sampledDfl )
				{
					if ( vertexLit )
					{
						VectorMA( cl, x, *c0, cl );
						VectorMA( cl, y, *c1, cl );
						VectorMA( cl, z, *c2, cl );
						VectorScale( cl, tr.identityLight, cl );
						for ( i = 0; i < 3; ++i )
							lit[i] = vk_ss_srgb_to_linear( cl[i] );
					}
					else
					{
						for ( i = 0; i < 3; ++i )
							lit[i] = vk_ss_srgb_to_linear( (*color)[i] );
					}
				}
				else if ( stage->bundle[0].rgbGen == CGEN_CONST )
				{
					for ( i = 0; i < 3; ++i )
						lit[i] *= vk_ss_srgb_to_linear( (*color)[i] );
				}

				for ( i = 0; i < 3; ++i )
					sprite.color[i] = vk_ss_encode_hdr_light( lit[i] );
				sprite.color[3] = 255;
			}
			else
			{
				if ( vertexLit )
				{
					VectorMA( cl, x, *c0, cl );
					VectorMA( cl, y, *c1, cl );
					VectorMA( cl, z, *c2, cl );
					VectorScale( cl, tr.identityLight, cl );
				}
				else
				{
					VectorCopy( *color, cl );
				}
				cl[3] = (*color)[3];
				for ( i = 0; i < 4; ++i )
					sprite.color[i] = (byte)( Com_Clamp( 0.0f, 1.0f, cl[i] ) * 255.0f );
			}

			sprites[(*count)++] = sprite;
		}
	}
}

static uint32_t vk_surface_sprites_create_vertex_data( const world_t &worldData, const dfwCluster_t *cl, float density, 
	const shaderStage_t *stage, sprite_t *sprites )
{
	vec4_t color = { 1.0, 1.0, 1.0, 1.0 };
	if (stage->bundle[0].rgbGen == CGEN_CONST)
	{
		// ENG-46 (BUG-14): constantColor holds 0..255 bytes; normalize to [0..1].
		df3::surface_sprites::ResolveConstSpriteColor( stage->bundle[0].constantColor, color );
	}
	bool vertexLit = (
		stage->bundle[0].rgbGen == CGEN_VERTEX ||
		stage->bundle[0].rgbGen == CGEN_EXACT_VERTEX);
	const bool isAdditive =
		( stage->stateBits & ( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS ) ) == ( GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE );
	const bool isLitSprite =
		stage->ss->type != SURFSPRITE_EFFECT &&
		stage->ss->type != SURFSPRITE_WEATHERFX &&
		!isAdditive;
	const int lmIndex = cl->shader ? cl->shader->lightmapIndex[0] : LIGHTMAP_NONE;

	dfwClusterCpuView_t view;
	if ( !R_DfwGetClusterCpuView( worldData, cl, &view ) )
		return 0;

	uint32_t count = 0;
	for ( uint32_t i = 0; i + 2 < view.numIndexes; i += 3 )
	{
		const uint32_t i0 = view.indices[view.firstIndex + i + 0];
		const uint32_t i1 = view.indices[view.firstIndex + i + 1];
		const uint32_t i2 = view.indices[view.firstIndex + i + 2];
		if ( i0 >= view.totalVertices || i1 >= view.totalVertices || i2 >= view.totalVertices )
			continue;

		vec3_t p0, p1, p2;
		vec4_t c0, c1, c2;
		vec2_t lm0, lm1, lm2;

		VectorCopy( view.positions + (size_t)i0 * 3, p0 );
		VectorCopy( view.positions + (size_t)i1 * 3, p1 );
		VectorCopy( view.positions + (size_t)i2 * 3, p2 );

		lm0[0] = view.uv1[(size_t)i0 * 2 + 0]; lm0[1] = view.uv1[(size_t)i0 * 2 + 1];
		lm1[0] = view.uv1[(size_t)i1 * 2 + 0]; lm1[1] = view.uv1[(size_t)i1 * 2 + 1];
		lm2[0] = view.uv1[(size_t)i2 * 2 + 0]; lm2[1] = view.uv1[(size_t)i2 * 2 + 1];

		for ( int j = 0; j < 4; j++ )
		{
			c0[j] = view.colors[(size_t)i0 * 4 + j] / 255.0f;
			c1[j] = view.colors[(size_t)i1 * 4 + j] / 255.0f;
			c2[j] = view.colors[(size_t)i2 * 4 + j] / 255.0f;
		}

		vk_surface_sprites_create_vertex_data_in_triangle( worldData, density, stage, lmIndex, sprites, &count, &color, vertexLit, isLitSprite, &p0, &p1, &p2, &c0, &c1, &c2, &lm0, &lm1, &lm2 );
	}

	return count;
}

//
// build surface sprite instance buffer
//
static void vk_flush_surface_sprites_instances( int index, sprite_t *instances, uint32_t *instance_count, spriteStage_t **batch, uint32_t *surf_count )
{
	if ( *instance_count == 0 || *surf_count == 0 )
		return;

	uint32_t i;
	sprite_t attr = {};
	int stride = 0;	

	VBO_t *vbo = R_CreateVBO( va("ssprite instances [%d]", index), (byte *)instances, sizeof(sprite_t) * (*instance_count) );

	vbo->offsets[0] = stride; stride += sizeof(attr.position);
	vbo->offsets[1] = stride; stride += sizeof(attr.normal);
	vbo->offsets[2] = stride; stride += sizeof(attr.color);
	vbo->offsets[3] = stride; stride += sizeof(attr.widthHeight);
	vbo->offsets[4] = stride; stride += sizeof(attr.skew);

	for ( i = 0; i < *surf_count; ++i )
	{
		batch[i]->vbo = vbo;
	}
	
	*instance_count = 0;
	*surf_count = 0;
}

//
// surface sprites can be affected by weather stage settings 'ssFXWeather'
//
static float vk_adjust_surface_sprites_stage_for_weather( int type, float density )
{	
	// cannot account for R_IsRaining() || R_IsPuffing() during preload.
	// 	
	// no weather affecting this stage
	if ( type != SURFSPRITE_WEATHERFX )
		return density;

	// weatherfx stages are not rendered/enabled
	if ( r_surfaceWeather->value < 0.01 )
		return 0.0f;

	// ~sunny, lets worry about this later :)
	return 0.0f;
}

static void vk_estimate_surface_sprite_count( const world_t &worldData, uint32_t *num_instances, uint32_t *num_surfs  )
{
	int i;
	uint32_t j;
	dfwCluster_t *clusters = worldData.clusters;
	float density;

	for ( i = 0; i < worldData.numWorldClusters; ++i )
	{
		dfwCluster_t *cl = clusters + i;
		const shader_t *shader = cl->shader;

		if ( !shader || !shader->surface_sprites.num_stages )
			continue;

		for ( j = 0; j < (uint32_t)shader->numUnfoggedPasses; j++ )
		{
			const shaderStage_t *stage = shader->stages[j];

			if ( !stage )
				break;

			if ( !stage->ss || stage->ss->type == SURFSPRITE_NONE )
				continue;

			if ( j > 0 && (stage->stateBits & GLS_DEPTHFUNC_EQUAL) )
				continue;

			density = vk_adjust_surface_sprites_stage_for_weather( stage->ss->type, stage->ss->density );

			if ( density == 0.0f )
				continue;

			(*num_instances) += vk_surface_sprites_estimate( worldData, cl, density, stage );
			(*num_surfs)++;
		}
	}
}

static uint32_t UpdateHash( const char *text, uint32_t hash )
{
	for ( int i = 0; text[i]; ++i )
	{
		char letter = tolower((unsigned char)text[i]);
		if (letter == '.') break;				// don't include extension
		if (letter == '\\') letter = '/';		// damn path names
		if (letter == PATH_SEP) letter = '/';		// damn path names

		hash += (uint32_t)(letter)*(i+119);
	}

	return (hash ^ (hash >> 10) ^ (hash >> 20));
}

static spriteStage_t* vk_build_surface_sprite_stage( const int index, dfwCluster_t *surf, const shaderStage_t *stage, uint32_t sprite_index, 
	uint32_t num_instances, uint32_t num_surf_instances )
{
	uint32_t i;
	const shader_t *shader = surf->shader;

	spriteStage_t *sprite_stage		= surf->surface_sprites.stage + sprite_index;
	sprite_stage->sprite			= stage->ss;
	sprite_stage->firstInstance		= num_instances;		// offset, total instances until now
	sprite_stage->instanceCount		= num_surf_instances;	// instances to add to total
	sprite_stage->vbo				= nullptr;
	sprite_stage->fogIndex			= surf->fogIndex;

	const surfaceSprite_t *surfaceSprite = stage->ss;
	const textureBundle_t *bundle = &stage->bundle[0];

	// create shader for this stage
	uint32_t hash = 0;
	for ( i = 0; bundle->image[i]; ++i )
		hash = UpdateHash( bundle->image[i++]->imgName, hash ); // ~sunny, i++ twice?

	sprite_stage->shader = R_CreateShaderFromTextureBundle( va("*ss_%d_%08x\n", index, hash), bundle, stage->stateBits );
	sprite_stage->shader->cullType = shader->cullType;
	sprite_stage->shader->sort = SS_BANNER;

	//
	// pipeline
	//
	Vk_Pipeline_Def	def;
	shaderStage_t *firstStage = sprite_stage->shader->stages[0];

	vk_get_pipeline_def( firstStage->vk_pipeline[0], &def );

	def.face_culling = CT_TWO_SIDED;

	// This is a surface sprite, whatever else it is. Every test below is about
	// WHICH KIND, and a plain vertical sprite answers no to all of them - which
	// used to leave the word at zero and the pipeline built against the wrong
	// layout. See SSDEF_IS_SPRITE in tr_local.h.
	def.surface_sprite_flags |= SSDEF_IS_SPRITE;

	if ( surfaceSprite->type == SURFSPRITE_ORIENTED )
		def.surface_sprite_flags |= SSDEF_FACE_CAMERA;

	if ( surfaceSprite->facing == SURFSPRITE_FACING_UP )
		def.surface_sprite_flags |= SSDEF_FACE_UP;

	if ( surfaceSprite->facing == SURFSPRITE_FACING_NORMAL )
		def.surface_sprite_flags |= SSDEF_FLATTENED;

	if ( surfaceSprite->type == SURFSPRITE_EFFECT || surfaceSprite->type == SURFSPRITE_WEATHERFX)
		def.surface_sprite_flags |= SSDEF_FX_SPRITE;

	if ( (firstStage->stateBits & (GLS_SRCBLEND_BITS|GLS_DSTBLEND_BITS)) == (GLS_SRCBLEND_ONE|GLS_DSTBLEND_ONE) )
		def.surface_sprite_flags |= SSDEF_ADDITIVE;

	if ( surf->fogIndex > 0 && r_drawfog->integer )
		def.surface_sprite_flags |= SSDEF_USE_FOG;

	def.mirror = qfalse;
	firstStage->vk_pipeline[0] = vk_find_pipeline_ext( 0, &def, qfalse );
	def.mirror = qtrue;
	firstStage->vk_mirror_pipeline[0] = vk_find_pipeline_ext(0, &def, qfalse);

#ifdef USE_FOG_COLLAPSE
	// single-stage, combined fog pipelines
	//if ( tr.numFogs > 0 ) {
	if ( tr.world->numfogs > 0 ) {
		Vk_Pipeline_Def fogDef;
		Vk_Pipeline_Def def_mirror;

		vk_get_pipeline_def( firstStage->vk_pipeline[0], &fogDef );
		vk_get_pipeline_def( firstStage->vk_mirror_pipeline[0], &def_mirror );

		fogDef.fog_stage = 1;
		def_mirror.fog_stage = 1;
		//def.acff = firstStage->bundle[0].adjustColorsForFog;
		//def_mirror.acff = firstStage->bundle[0].adjustColorsForFog;

		firstStage->vk_pipeline[1] = vk_find_pipeline_ext( 0, &fogDef, qfalse );
		firstStage->vk_mirror_pipeline[1] = vk_find_pipeline_ext( 0, &def_mirror, qfalse );
	}

	return sprite_stage;
}

void R_BuildSurfaceSpritesVBO( const world_t &worldData, int index ) 
{
	uint32_t i, j;

	if ( !r_surfaceSprites->integer || vk.device == VK_NULL_HANDLE )
		return;

	// storage buffer
	if ( !vk_create_surface_sprites_ssbo( worldData, index ) )
		return;

	// create instance mesh
	vk_create_surface_sprite_quad();

	// estimate size (overallocated)
	uint32_t num_surfs				= 0;
	uint32_t num_instances			= 0;
	uint32_t estimate_num_surfs		= 0;
	uint32_t estimate_num_instances = 0;
	vk_estimate_surface_sprite_count( worldData, &estimate_num_instances, &estimate_num_surfs );

	sprite_t *sprite_instances = (sprite_t *)R_Hunk_AllocateTempMemory( sizeof(sprite_t) * estimate_num_instances );
	spriteStage_t **sprites_surf = (spriteStage_t **)R_Hunk_AllocateTempMemory( sizeof(spriteStage_t *) * estimate_num_surfs );

	dfwCluster_t *clusters = worldData.clusters;
	float density;

	for ( i = 0; i < (uint32_t)worldData.numWorldClusters; ++i )
	{
		dfwCluster_t *surf = clusters + i;
		const shader_t *shader = surf->shader;

		if ( !shader || !shader->surface_sprites.num_stages )
			continue;

		surf->surface_sprites.num_stages = shader->surface_sprites.num_stages;
		// ~sunny, is this freed later?
		surf->surface_sprites.stage = (spriteStage_t *)R_Hunk_Alloc( sizeof(spriteStage_t) * surf->surface_sprites.num_stages, h_low );
		
		uint32_t sprite_index = 0;

		for ( j = 0; j < (uint32_t)shader->numUnfoggedPasses; j++ )
		{
			const shaderStage_t *stage = shader->stages[j];

			if ( !stage )
				break;

			if ( !stage->ss || stage->ss->type == SURFSPRITE_NONE )
				continue;

			if ( j > 0 && (stage->stateBits & GLS_DEPTHFUNC_EQUAL) )
			{
				CL_RefPrintf(PRINT_WARNING, "depthFunc equal is not supported on surface sprites in rend2/vulkan. Skipping stage\n");
				continue;
			}

			density = vk_adjust_surface_sprites_stage_for_weather( stage->ss->type, stage->ss->density );

			if ( density == 0.0f )
				continue;

			uint32_t num_surf_instances = vk_surface_sprites_create_vertex_data( worldData, surf, density, stage, &sprite_instances[num_instances] );

			if ( !num_surf_instances ) 
				continue;

			if ( (num_instances + num_surf_instances) > estimate_num_instances ) 
				Com_Error( ERR_DROP, "Too many sprite instances: %d > %d", num_instances + num_surf_instances, estimate_num_instances );

			if ( num_surfs > estimate_num_surfs )
				Com_Error(ERR_DROP, "sprites surf overflow");

			sprites_surf[num_surfs++] = vk_build_surface_sprite_stage( 
				index,
				surf, 
				stage, 
				sprite_index, 
				num_instances, 
				num_surf_instances 
			);

			num_instances += num_surf_instances;
			++sprite_index;
		}

		surf->surface_sprites.num_stages = sprite_index;
#endif // USE_FOG_COLLAPSE
	}

	Com_Printf( S_COLOR_MAGENTA "world: %d - max estimated sprites: %d actual sprites: %d - num surfs %d \n", 
		index, estimate_num_instances, num_instances, num_surfs );

	vk_flush_surface_sprites_instances( index, sprite_instances, &num_instances, sprites_surf, &num_surfs );

	R_Hunk_FreeTempMemory( sprite_instances );
	R_Hunk_FreeTempMemory( sprites_surf );
}

void vk_clean_surface_sprites( void )
{
	vk_destroy_surface_sprites_ssbos();
	
	// instance quad mesh
	tr.ss.ibo = nullptr;

	tr.ss.groups_count = 0;
	Com_Memset( tr.ss.groups, 0, ARRAY_LEN(tr.ss.groups) * sizeof(vk_ss_group_t) );
}
#endif // USE_VBO_SS
