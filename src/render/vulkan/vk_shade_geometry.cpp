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
#include "vk_draw_state.h"

static VkBuffer shade_bufs[12];	// +4 qtangents, lightdir, bones, weight

static int bind_base;
static int bind_count;

void vk_select_texture( const int index ) 
{
	if (vk.ctmu == index)
		return;

	if ( index >= glConfig.maxActiveTextures )
		Com_Error(ERR_DROP, "%s: texture unit overflow = %i", __func__, index);

	vk.ctmu = index;
}

void vk_set_depthrange( const Vk_Depth_Range depthRange ) 
{
	tess.depthRange = depthRange;
}

VkBuffer vk_get_vertex_buffer( void )
{
	return vk.cmd->vertex_buffer;
}
 
/*
=================
vk_get_2d_viewport

Where the 640x480 virtual screen lands in the render target, in texels.

SPACE2D_SCREEN covers the whole of it: the caller is working in a space that is
already the window's shape, because the client widened it before drawing.

SPACE2D_FRAME keeps the virtual screen's own proportions - it fits by whichever
axis runs out first and centres what is left. That is the difference between an
interface designed at one shape and shown at another, and the same interface
stretched to fit: on 21:9 the stretch is seventy-eight per cent wider than it
was drawn.
=================
*/
/*
=================
vk_ui_scale

r_uiScale, clamped and never zero. Read here rather than at the cvar because
this is on the path of every 2D draw and a division by nothing is not the place
to find out the cvar was unregistered.
=================
*/
float vk_ui_scale( void )
{
	extern cvar_t *r_uiScale;

	if ( !r_uiScale || r_uiScale->value <= 0.0f ) {
		return 1.0f;
	}
	if ( r_uiScale->value < 0.5f ) {
		return 0.5f;
	}
	if ( r_uiScale->value > 2.0f ) {
		return 2.0f;
	}
	return r_uiScale->value;
}

void vk_get_2d_viewport( float *x, float *y, float *w, float *h, float *virtualW )
{
	const float targetW = (float)vk.renderWidth;
	const float targetH = (float)vk.renderHeight;

	if ( backEnd.space2D == SPACE2D_SCREEN ) {
		// The whole target, and a virtual space as wide as the window is. This
		// is the one that has no margins by construction: the space is the
		// shape of the screen, so it covers it exactly.
		*x = 0.0f;
		*y = 0.0f;
		*w = targetW;
		*h = targetH;
		// r_uiScale applies to both axes or the picture is not magnified, it is
		// stretched. Only the vertical extent was divided by it below, so at
		// r_uiScale 2 the head-up display came out twice as tall as it was wide
		// - and the client's own idea of the width (CG_ScreenWidth) already
		// divided, so the two disagreed about where the right-hand edge was.
		*virtualW = ( ( glConfig.virtualWidth > 0.0f )
			? glConfig.virtualWidth : (float)SCREEN_WIDTH ) / vk_ui_scale();
		return;
	}

	*virtualW = (float)SCREEN_WIDTH;

	const float want = (float)SCREEN_WIDTH / (float)SCREEN_HEIGHT;
	const float have = targetW / targetH;

	if ( have > want ) {			// window is wider: bars at the sides
		*h = targetH;
		*w = targetH * want;
		*x = ( targetW - *w ) * 0.5f;
		*y = 0.0f;
	} else {						// window is taller: bars top and bottom
		*w = targetW;
		*h = targetW / want;
		*x = 0.0f;
		*y = ( targetH - *h ) * 0.5f;
	}
}

static void get_mvp_transform( float *mvp )
{
	if (backEnd.projection2D)
	{
		// The virtual screen onto its rectangle of the target, and that
		// rectangle onto normalised device coordinates.
		float vx, vy, vw, vh, virtualW;
		vk_get_2d_viewport( &vx, &vy, &vw, &vh, &virtualW );

		const float targetW = (float)vk.renderWidth;
		const float targetH = (float)vk.renderHeight;

		// r_uiScale magnifies by shrinking the space: half as many units across
		// the same pixels is twice the size on screen. It applies to the
		// head-up display and not to a fitted picture, which is already as big
		// as the window it was fitted to.
		const float virtualH = ( backEnd.space2D == SPACE2D_SCREEN )
			? (float)SCREEN_HEIGHT / vk_ui_scale() : (float)SCREEN_HEIGHT;

		const float mvp0 = 2.0f * ( vw / targetW ) / virtualW;
		const float mvp5 = 2.0f * ( vh / targetH ) / virtualH;

		// The anchoring shift is in virtual units, so it goes through the same
		// scale the coordinates do.
		const float ox = -1.0f + 2.0f * ( vx / targetW ) + mvp0 * backEnd.space2DOffsetX;
		const float oy = -1.0f + 2.0f * ( vy / targetH );

		mvp[0] = mvp0; mvp[1] = 0.0f; mvp[2] = 0.0f; mvp[3] = 0.0f;
		mvp[4] = 0.0f; mvp[5] = mvp5; mvp[6] = 0.0f; mvp[7] = 0.0f;
		mvp[8] = 0.0f; mvp[9] = 0.0f; mvp[10] = 0.0f; mvp[11] = 0.0f;
		mvp[12] = ox; mvp[13] = oy; mvp[14] = 1.0f; mvp[15] = 1.0f;
	}
	else
	{
		const float* p = backEnd.viewParms.projectionMatrix;
		float proj[16];
		Com_Memcpy(proj, p, 64);

		proj[5] = -p[5];
		myGlMultMatrix(vk_world.modelview_transform, proj, mvp);
	}
}

static pushConst push_constants = { 0 };

pushConst *vk_get_push_constant() {
	return &push_constants;
}

void vk_update_mvp( const float *m ) {
	//pushConst push_constants;

	// Specify push constants.
	//
	// sizeof(push_constants) here, not sizeof(the struct): the copy is into the
	// matrix, and the block has more in it than the matrix now. It was written
	// the other way and was harmless only for as long as the two were the same
	// size.
	if (m)
		Com_Memcpy(push_constants.mvp, m, sizeof(push_constants.mvp));
	else
		get_mvp_transform(push_constants.mvp);

	// Every draw carries it, because a debug view that only applied to some of
	// the scene would be worse than none.
	push_constants.renderMode = (float)r_debugView->integer;

	vkCmdPushConstants(vk.cmd->command_buffer, vk.pipeline_layout,
		VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof(push_constants), &push_constants);

#ifdef USE_VK_STATS
	vk.stats.push_size += sizeof(push_constants);
#endif
}

void vk_set_2d( void ) 
{
	if ( backEnd.projection2D ) {
		return;
	}

	backEnd.projection2D = qtrue;

	// A scissor set by the client belongs to the 2D block it was set in and
	// does not survive into the next one.
	vk_clear_2d_scissor();

	vk_update_mvp(NULL);

	// force depth range and viewport/scissor updates
	vk.cmd->depth_range = DEPTH_RANGE_COUNT;

	// set 2D virtual screen size
	// set time for 2D shaders
	backEnd.refdef.time = Sys_Milliseconds2() * Cvar_VariableValue("timescale");
	backEnd.refdef.floatTime = (double)backEnd.refdef.time * 0.001; // -EC-: cast to double

	return;
}

static void vk_bind_index_attr( int index )
{
	if (bind_base == -1) {
		bind_base = index;
		bind_count = 1;
	}
	else {
		bind_count = index - bind_base + 1;
	}
}

static void vk_bind_attr( int index, unsigned int item_size, const void *src ) {
	const uint32_t offset = PAD(vk.cmd->vertex_buffer_offset, 32);
	const uint32_t size = tess.numVertexes * item_size;

	if (offset + size > vk.geometry_buffer_size) {
		// schedule geometry buffer resize
		vk.geometry_buffer_size_new = log2pad(offset + size, 1);
	}
	else {
		vk.cmd->buf_offset[index] = offset;
		Com_Memcpy(vk.cmd->vertex_buffer_ptr + offset, src, size);
		vk.cmd->vertex_buffer_offset = (VkDeviceSize)offset + size;
	}

	vk_bind_index_attr(index);
}

uint32_t vk_tess_index( uint32_t numIndexes, const void *src ) {
	const uint32_t offset = vk.cmd->vertex_buffer_offset;
	const uint32_t size = numIndexes * sizeof(tess.indexes[0]);

	if (offset + size > vk.geometry_buffer_size) {
		// schedule geometry buffer resize
		vk.geometry_buffer_size_new = log2pad(offset + size, 1);
		return ~0U;
	}
	else {
		Com_Memcpy(vk.cmd->vertex_buffer_ptr + offset, src, size);
		vk.cmd->vertex_buffer_offset = (VkDeviceSize)offset + size;
		return offset;
	}
}

void vk_bind_index_buffer( VkBuffer buffer, uint32_t offset, VkIndexType type )
{
	if ( vk.cmd->curr_index_buffer != buffer || vk.cmd->curr_index_offset != offset )
		vkCmdBindIndexBuffer( vk.cmd->command_buffer, buffer, offset, type );

	vk.cmd->curr_index_buffer = buffer;
	vk.cmd->curr_index_offset = offset;
}

#ifdef USE_VBO
void vk_draw_indexed( uint32_t indexCount, uint32_t firstIndex )
{
	vkCmdDrawIndexed( vk.cmd->command_buffer, indexCount, 1, firstIndex, 0, 0 );
}
#endif

void vk_bind_index( void )
{
#ifdef USE_VBO
	if ( tess.vbo_dfw_world ) {
		vk.cmd->num_indexes = 0;
		return;
	}
#endif
}

void vk_bind_index_ext( const int numIndexes, const uint32_t *indexes )
{
	uint32_t offset	= vk_tess_index( numIndexes, indexes );

	if ( offset != ~0U ) {
		vk_bind_index_buffer( vk.cmd->vertex_buffer, offset );
		vk.cmd->num_indexes = numIndexes;
	} else {
		// overflowed
		vk.cmd->num_indexes = 0;
	}
}

#ifdef USE_VBO_SS
static void vk_vbo_bind_geometry_surface_sprites ( uint32_t flags )
{
	VBO_t *vbo = tess.vbo_model;
	shade_bufs[0] = shade_bufs[1] = shade_bufs[2] = shade_bufs[3] = shade_bufs[4] = shade_bufs[5] = vbo->buffer;

	// Binding 0 held the quad mesh and nothing read it - see the note in
	// vk_pipelines.cpp beside the vertex input description. The instance
	// stream starts at binding 1 and keeps its numbers.
	vk.cmd->vbo_offset[1] = vbo->offsets[0];	// xyz
	vk.cmd->vbo_offset[2] = vbo->offsets[1];	// normal
	vk.cmd->vbo_offset[3] = vbo->offsets[2];	// color
	vk.cmd->vbo_offset[4] = vbo->offsets[3];	// width height
	vk.cmd->vbo_offset[5] = vbo->offsets[4];	// skew

	bind_base = 1;
	bind_count = 5;

	// Every entry of shade_bufs is the same buffer here, which matters:
	// RB_AddDrawItemVertexBinding copies the whole array and the backend then
	// binds it from index 0 while taking the offsets from bind_base. That
	// asymmetry is harmless only while the buffers are uniform. FIX-39.
	vkCmdBindVertexBuffers(vk.cmd->command_buffer, bind_base, bind_count, shade_bufs + bind_base, vk.cmd->vbo_offset + bind_base);
}
#endif

static void vk_vbo_bind_geometry_dfo( uint32_t flags )
{
	VBO_t *vbo = tess.vbo_model;
	const uint32_t maxBind = tess.vbo_model_skinned ? 12u : 9u;
	for ( uint32_t i = 0; i < maxBind; ++i ) {
		shade_bufs[i] = vbo->buffer;
		vk.cmd->vbo_offset[i] = vbo->offsets[i];
	}
	bind_base = 0;
	bind_count = (int)maxBind;
}

static uint64_t vk_dfw_uv_offset( const dfwWorldVbo_t *w, const textureBundle_t &bnd )
{
	switch ( bnd.tcGen ) {
	case TCGEN_LIGHTMAP:
		return w->uv1Offset;
	case TCGEN_UV2:
		return w->uv2Offset;
	default:
		return w->uv0Offset;
	}
}

static uint64_t vk_dfw_color_offset( const dfwWorldVbo_t *w, const textureBundle_t &bnd )
{
	if ( backEnd.isGlowPass && !bnd.glow ) {
		return w->colorWhiteOffset;
	}
	const qboolean keepAlpha = ( bnd.alphaGen == AGEN_VERTEX ) ? qtrue : qfalse;
	switch ( bnd.rgbGen ) {
	case CGEN_EXACT_VERTEX:
		return keepAlpha ? w->colorExactOffset : w->colorExactOpaqueOffset;
	case CGEN_VERTEX:
		return keepAlpha ? w->colorVertexOffset : w->colorVertexOpaqueOffset;
	case CGEN_IDENTITY_LIGHTING:
		return w->colorIdentityOffset;
	case CGEN_IDENTITY:
	case CGEN_BAD:
	default:
		return w->colorWhiteOffset;
	}
}

void vk_bind_geometry( uint32_t flags )
{
	bind_base = -1;
	bind_count = 0;

	if ((flags & (TESS_XYZ | TESS_RGBA0 | TESS_ST0 | TESS_ST1 | TESS_ST2 | TESS_NNN | TESS_RGBA1 | TESS_RGBA2 | TESS_TANGENT | TESS_LIGHTDIR)) == 0)
		return;

#ifdef USE_VBO
	if ( tess.vbo_model ) {
		Com_Memset( vk.cmd->vbo_offset, 0, sizeof(vk.cmd->vbo_offset) );

		switch (tess.surfType) {
			case SF_SPRITES:	return vk_vbo_bind_geometry_surface_sprites( flags );
			case SF_DFO:		return vk_vbo_bind_geometry_dfo( flags );
			default:			break;
		}
	}

	if ( tess.vbo_dfw_world && tess.vbo_dfw_world->vbo ) {
		const dfwWorldVbo_t *w = tess.vbo_dfw_world;
		const VkBuffer buf = w->vbo->buffer;
		const shaderStage_t *pStage =
			( tess.xstages && tess.dfw_vbo_stage >= 0 && tess.dfw_vbo_stage < MAX_SHADER_STAGES )
				? tess.xstages[tess.dfw_vbo_stage]
				: NULL;

		shade_bufs[0] = shade_bufs[1] = shade_bufs[2] = shade_bufs[3] = shade_bufs[4] = shade_bufs[5] = shade_bufs[6] = shade_bufs[7] = buf;
#ifdef USE_VK_PBR
		shade_bufs[8] = buf;
		shade_bufs[9] = buf;
#endif

		if (flags & TESS_XYZ) {  // 0
			vk.cmd->vbo_offset[0] = w->xyzOffset;
			vk_bind_index_attr(0);
		}

		if (flags & TESS_RGBA0) { // 1
			vk.cmd->vbo_offset[1] = pStage ? vk_dfw_color_offset( w, pStage->bundle[0] ) : w->colorWhiteOffset;
			vk_bind_index_attr(1);
		}

		if (flags & TESS_ST0) {  // 2
			vk.cmd->vbo_offset[2] = pStage ? vk_dfw_uv_offset( w, pStage->bundle[0] ) : w->uv0Offset;
			vk_bind_index_attr(2);
		}

		if (flags & TESS_ST1) {  // 3
			vk.cmd->vbo_offset[3] = pStage ? vk_dfw_uv_offset( w, pStage->bundle[1] ) : w->uv1Offset;
			vk_bind_index_attr(3);
		}

		if (flags & TESS_ST2) {  // 4
			vk.cmd->vbo_offset[4] = pStage ? vk_dfw_uv_offset( w, pStage->bundle[2] ) : w->uv2Offset;
			vk_bind_index_attr(4);
		}

		if (flags & TESS_NNN) { // 5
			vk.cmd->vbo_offset[5] = w->normalOffset;
			vk_bind_index_attr(5);
		}

		if (flags & TESS_RGBA1) { // 6
			vk.cmd->vbo_offset[6] = pStage ? vk_dfw_color_offset( w, pStage->bundle[1] ) : w->colorWhiteOffset;
			vk_bind_index_attr(6);
		}

		if (flags & TESS_RGBA2) { // 7
			vk.cmd->vbo_offset[7] = pStage ? vk_dfw_color_offset( w, pStage->bundle[2] ) : w->colorWhiteOffset;
			vk_bind_index_attr(7);
		}

		if (flags & TESS_TANGENT) {
			vk.cmd->vbo_offset[8] = w->tangentOffset;
			vk_bind_index_attr(8);
		}

		if (flags & TESS_LIGHTDIR) {
			vk.cmd->vbo_offset[9] = w->lightdirOffset;
			vk_bind_index_attr(9);
		}
	}
	else
#endif // USE_VBO
	{
		shade_bufs[0] = shade_bufs[1] = shade_bufs[2] = shade_bufs[3] = shade_bufs[4] = shade_bufs[5] = shade_bufs[6] = shade_bufs[7] = vk.cmd->vertex_buffer;
#ifdef USE_VK_PBR
		shade_bufs[8] = vk.cmd->vertex_buffer;
		shade_bufs[9] = vk.cmd->vertex_buffer;
#endif

		if (flags & TESS_XYZ)
			vk_bind_attr(0, sizeof(tess.xyz[0]), &tess.xyz[0]);

		if (flags & TESS_RGBA0)
			vk_bind_attr(1, sizeof(color4ub_t), tess.svars.colors[0]);

		if (flags & TESS_ST0)
			vk_bind_attr(2, sizeof(vec2_t), tess.svars.texcoordPtr[0]);

		if (flags & TESS_ST1)
			vk_bind_attr(3, sizeof(vec2_t), tess.svars.texcoordPtr[1]);

		if (flags & TESS_ST2)
			vk_bind_attr(4, sizeof(vec2_t), tess.svars.texcoordPtr[2]);

		if (flags & TESS_NNN)
			vk_bind_attr(5, sizeof(tess.normal[0]), tess.normal);

		if (flags & TESS_RGBA1)
			vk_bind_attr(6, sizeof(color4ub_t), tess.svars.colors[1]);

		if (flags & TESS_RGBA2)
			vk_bind_attr(7, sizeof(color4ub_t), tess.svars.colors[2]);

		if (flags & TESS_TANGENT)
			vk_bind_attr(8, sizeof(tess.qtangent[0]), tess.qtangent);

		if (flags & TESS_LIGHTDIR)
			vk_bind_attr(9, sizeof(tess.lightdir[0]), tess.lightdir);

		//vkCmdBindVertexBuffers(vk.cmd->command_buffer, bind_base, bind_count, shade_bufs, vk.cmd->buf_offset + bind_base);
	}
}

void vk_bind_geometry_buffer( void ) {
	uint32_t first = 0u, count = 0u;
	if ( !DF3_VertexBindSlice( bind_base, bind_count, (int)ARRAY_LEN( shade_bufs ), &first, &count ) ) {
		return;
	}

	if ( tess.vbo_dfw_world || tess.vbo_model ) {
		vkCmdBindVertexBuffers( vk.cmd->command_buffer, first, count, shade_bufs + first, vk.cmd->vbo_offset + first );
		return;
	}

	vkCmdBindVertexBuffers( vk.cmd->command_buffer, first, count, shade_bufs + first, vk.cmd->buf_offset + first );
}


void vk_bind_lighting( int stage, int bundle )
{
	bind_base = -1;
	bind_count = 0;

#ifdef USE_VBO
	if ( tess.vbo_dfw_world && tess.vbo_dfw_world->vbo ) {
		const dfwWorldVbo_t *w = tess.vbo_dfw_world;
		const shaderStage_t *pStage =
			( tess.xstages && stage >= 0 && stage < MAX_SHADER_STAGES ) ? tess.xstages[stage] : NULL;
		Com_Memset( vk.cmd->vbo_offset, 0, sizeof(vk.cmd->vbo_offset) );

		shade_bufs[0] = shade_bufs[1] = shade_bufs[2] = w->vbo->buffer;

		vk.cmd->vbo_offset[0] = w->xyzOffset;
		vk.cmd->vbo_offset[1] = ( pStage && bundle >= 0 && bundle < NUM_TEXTURE_BUNDLES )
									? vk_dfw_uv_offset( w, pStage->bundle[bundle] )
									: w->uv0Offset;
		vk.cmd->vbo_offset[2] = w->normalOffset;

		bind_base = 0;
		bind_count = 3;
	}
	else
#endif // USE_VBO
	{
		shade_bufs[0] = shade_bufs[1] = shade_bufs[2] = vk.cmd->vertex_buffer;

		vk_bind_attr(0, sizeof(tess.xyz[0]), &tess.xyz[0]);
		vk_bind_attr(1, sizeof(vec2_t), tess.svars.texcoordPtr[bundle]);
		vk_bind_attr(2, sizeof(tess.normal[0]), tess.normal);
	}
}

static void vk_write_uniform_descriptor( VkWriteDescriptorSet *desc, VkDescriptorBufferInfo *info, 
	VkBuffer buffer, VkDescriptorSet descriptor, const uint32_t binding, const size_t size )
{
	info[binding].buffer = buffer;
	info[binding].offset = 0;
	info[binding].range = size;

	desc[binding].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	desc[binding].dstSet = descriptor;
	desc[binding].dstBinding = binding;
	desc[binding].dstArrayElement = 0;
	desc[binding].descriptorCount = 1;
	desc[binding].pNext = NULL;
	desc[binding].descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC;
	desc[binding].pImageInfo = NULL;
	desc[binding].pBufferInfo = &info[binding];
	desc[binding].pTexelBufferView = NULL;
}

void vk_update_uniform_descriptor( VkDescriptorSet descriptor, VkBuffer buffer )
{
	VkDescriptorBufferInfo info[VK_DESC_UNIFORM_COUNT];
	VkWriteDescriptorSet desc[VK_DESC_UNIFORM_COUNT];

	vk_write_uniform_descriptor( desc, info, buffer, descriptor, VK_DESC_UNIFORM_MAIN_BINDING, sizeof(vkUniform_t) );
	vk_write_uniform_descriptor( desc, info, buffer, descriptor, VK_DESC_UNIFORM_CAMERA_BINDING, sizeof(vkUniformCamera_t) );
	vk_write_uniform_descriptor( desc, info, buffer, descriptor, VK_DESC_UNIFORM_LIGHT_BINDING, sizeof(vkUniformLight_t) );
	vk_write_uniform_descriptor( desc, info, buffer, descriptor, VK_DESC_UNIFORM_ENTITY_BINDING, sizeof(vkUniformEntity_t) );
	vk_write_uniform_descriptor( desc, info, buffer, descriptor, VK_DESC_UNIFORM_BONES_BINDING, sizeof(vkUniformBones_t) );
	vk_write_uniform_descriptor( desc, info, buffer, descriptor, VK_DESC_UNIFORM_FOGS_BINDING, sizeof(vkUniformFog_t) );
	vk_write_uniform_descriptor( desc, info, buffer, descriptor, VK_DESC_UNIFORM_GLOBAL_BINDING, sizeof(vkUniformGlobal_t) );

	vkUpdateDescriptorSets(vk.device, VK_DESC_UNIFORM_COUNT, desc, 0, NULL);
}

void vk_create_storage_buffer( vk_storage_buffer_t *out, uint32_t size, const char *name )
{
	VkMemoryRequirements memory_requirements;
	VkMemoryAllocateInfo alloc_info;
	VkBufferCreateInfo desc;
	uint32_t memory_type_bits;
	uint32_t memory_type;

	desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	desc.pNext = NULL;
	desc.flags = 0;
	desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	desc.queueFamilyIndexCount = 0;
	desc.pQueueFamilyIndices = NULL;
	
	Com_Memset( &memory_requirements, 0, sizeof(memory_requirements) );
	
	desc.size = size;
	desc.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;

	{
		void *mapped = NULL;
		if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_WRITE, &out->buffer,
				&out->allocation, &mapped, name ) ) {
			Com_Error( ERR_DROP, "Vulkan: could not allocate storage buffer '%s'", name );
			return;
		}
		out->buffer_ptr = (byte*)mapped;
		Com_Memset( out->buffer_ptr, 0, size );
	}

	VK_SET_OBJECT_NAME( out->buffer, va( "%s buffer", name ), VK_DEBUG_REPORT_OBJECT_TYPE_BUFFER_EXT );
	VK_SET_OBJECT_NAME( out->descriptor, va( "%s buffer descriptor", name ), VK_DEBUG_REPORT_OBJECT_TYPE_DESCRIPTOR_SET_EXT );
}

/*
================
vk_update_sky_cube_descriptor

Point the sky-cube binding of every uniform set at tr.skyCubeImage.

Called from two places for the same reason a descriptor set has to be written
at all: once when the sets are created, because a binding that is in the layout
but was never written is undefined the first time a pipeline reads it, and again
at the end of a map load, because the cube is a property of the map and the sets
outlive maps.

AND IT WAITS FOR THE DEVICE FIRST, WHICH IS NOT BELT AND BRACES.

This said the map load had already drained the queue several times over
uploading images, so nothing could still reference these sets. That is wrong,
and the validation layer said so the moment a lane with a cubemap in it ran:
VUID-vkUpdateDescriptorSets-None-03047, four times, once per command buffer -
"VkDescriptorSet is in use by VkCommandBuffer". The last frame drawn before the
load is still pending when the load finishes.

A descriptor set written while a command buffer that reads it is in flight is
undefined behaviour, not a warning. One vkDeviceWaitIdle per map load costs
nothing measurable and is the only thing that makes the write legal here.

It is also the answer to why a whole sweep is worth running: the water lanes this
was written for have no cubemap and never touched the path that complained.

The image's own descriptor_info rather than a sampler chosen here: R_CreateImage
already decided how a clamped cubemap with one mip is sampled, and a second
opinion about it is how the sky ends up filtered differently from the sky.
================
*/
void vk_update_sky_cube_descriptor( void ) {
	VkWriteDescriptorSet	desc;
	const image_t			*cube;
	uint32_t				i;

	cube = tr.skyCubeImage ? tr.skyCubeImage : tr.emptyCubemap;

	if ( cube == NULL || cube->descriptor_info.imageView == VK_NULL_HANDLE ) {
		return;
	}

	vk_wait_idle();

	desc.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	desc.pNext = NULL;
	desc.dstBinding = VK_DESC_UNIFORM_SKY_CUBE_BINDING;
	desc.dstArrayElement = 0;
	desc.descriptorCount = 1;
	desc.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
	desc.pImageInfo = &cube->descriptor_info;
	desc.pBufferInfo = NULL;
	desc.pTexelBufferView = NULL;

	for ( i = 0; i < NUM_COMMAND_BUFFERS; i++ ) {
		if ( vk.tess[i].uniform_descriptor == VK_NULL_HANDLE )
			continue;

		desc.dstSet = vk.tess[i].uniform_descriptor;
		vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );
	}
}

void vk_update_attachment_descriptors( void ) {

	vk_update_sky_cube_descriptor();

	if ( vk.color_image_view )
	{
		VkDescriptorImageInfo info;
		VkWriteDescriptorSet desc;
		Vk_Sampler_Def sd;

		Com_Memset( &sd, 0, sizeof(sd) );
		sd.gl_mag_filter = sd.gl_min_filter = vk.blitFilter;
		sd.address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
		sd.max_lod_1_0 = qtrue;
		sd.noAnisotropy = qtrue;

		info.sampler = vk_find_sampler( &sd );
		info.imageView = vk.color_image_view;
		info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		desc.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
		desc.dstSet = vk.color_descriptor;
		desc.dstBinding = 0;
		desc.dstArrayElement = 0;
		desc.descriptorCount = 1;
		desc.pNext = NULL;
		desc.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
		desc.pImageInfo = &info;
		desc.pBufferInfo = NULL;
		desc.pTexelBufferView = NULL;

		vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );
		
		// refraction
		//
		// Its own sampler, not the blit one above: this is the only attachment
		// sampled with a level of detail, and the blit sampler is pinned to the
		// top level, which would quietly make every roughness look mirror-sharp.
		if ( vk.refractionActive )
		{
			Vk_Sampler_Def rd;

			Com_Memset( &rd, 0, sizeof( rd ) );
			rd.gl_mag_filter = GL_LINEAR;
			rd.gl_min_filter = GL_LINEAR_MIPMAP_LINEAR;
			rd.address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
			rd.max_lod_1_0 = qfalse;
			rd.noAnisotropy = qtrue;

			info.sampler = vk_find_sampler( &rd );
			info.imageView = vk.refraction_extract_image_view;
			desc.dstSet = vk.refraction_extract_descriptor;
			vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );

			info.sampler = vk_find_sampler( &sd );
		}

		// shadow map
		//
		// Its own sampler, and every field of it is a decision rather than a
		// copy. CLAMP_TO_BORDER with a white border, because a fragment outside
		// the light's view is not in shadow - it is outside, and the depth it
		// would compare against has to be the far plane rather than whatever
		// the edge texel happens to hold. LINEAR because a depth compare
		// sampler filters the RESULT of the comparison rather than the depth,
		// which is the cheapest softening there is; nothing compares against it
		// yet, and this is where that will be switched on.
		if ( vk.shadowMapActive )
		{
			Vk_Sampler_Def shd;

			Com_Memset( &shd, 0, sizeof( shd ) );
			shd.gl_mag_filter = shd.gl_min_filter = GL_LINEAR;
			shd.address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
			shd.max_lod_1_0 = qtrue;
			shd.noAnisotropy = qtrue;
			shd.whiteBorder = qtrue;

			info.sampler = vk_find_sampler( &shd );
			info.imageView = vk.shadowMap.depth_image_view;
			info.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
			desc.dstSet = vk.shadowMap.descriptor;
			vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );

			// AND THE SAME IMAGE ON THE UNIFORM SET, for the path that sums
			// every light in one shader.
			//
			// The same atlas and the same sampler, on a second binding rather
			// than through the set above: that set is VK_DESC_TEXTURE2, which
			// the one-pass-per-light shader has free and the summed one does
			// not - all three of its texture sets belong to the material. See
			// VK_DESC_UNIFORM_SHADOW_BINDING in global.h.
			{
				VkWriteDescriptorSet	uni = desc;
				uint32_t				n;

				uni.dstBinding = VK_DESC_UNIFORM_SHADOW_BINDING;

				for ( n = 0; n < NUM_COMMAND_BUFFERS; n++ ) {
					if ( vk.tess[n].uniform_descriptor == VK_NULL_HANDLE )
						continue;

					uni.dstSet = vk.tess[n].uniform_descriptor;
					vkUpdateDescriptorSets( vk.device, 1, &uni, 0, NULL );
				}
			}

			info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			info.sampler = vk_find_sampler( &sd );
		}
		else if ( tr.whiteImage != NULL )
		{
			// NO ATLAS, AND THE BINDING IS STILL WRITTEN.
			//
			// Every pipeline's layout names this binding, so a set that leaves
			// it empty is VUID-vkCmdDrawIndexed-None-08600 on the first draw
			// that uses the set - and on lavapipe a segfault in a rasteriser
			// worker with a stack that says nothing. The white image is a
			// depth of one everywhere it is read, which the shader treats as
			// "past the far plane" and answers unshadowed; nothing samples it
			// anyway, because every light's slot is nought.
			VkWriteDescriptorSet	uni = desc;
			uint32_t				n;

			uni.dstBinding = VK_DESC_UNIFORM_SHADOW_BINDING;
			uni.pImageInfo = &tr.whiteImage->descriptor_info;

			for ( n = 0; n < NUM_COMMAND_BUFFERS; n++ ) {
				if ( vk.tess[n].uniform_descriptor == VK_NULL_HANDLE )
					continue;

				uni.dstSet = vk.tess[n].uniform_descriptor;
				vkUpdateDescriptorSets( vk.device, 1, &uni, 0, NULL );
			}
		}

		// The resolved depth. The blit sampler: this is read with texelFetch at
		// the pixel it belongs to, so nothing is filtered and the choice is
		// only about what a sampler has to be.
		if ( vk.scene_depth_image_view != VK_NULL_HANDLE )
		{
			info.sampler = vk_find_sampler( &sd );
			info.imageView = vk.scene_depth_image_view;
			desc.dstSet = vk.scene_depth_descriptor;
			vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );
		}

		// The occlusion term, sampled by the blur and by the pass that applies
		// it. The blit sampler for the same reason the tone map uses it: this
		// is a full-screen quad landing on the pixels it came from.
		if ( vk.aoActive && vk.ao.image_view != VK_NULL_HANDLE )
		{
			info.sampler = vk_find_sampler( &sd );
			info.imageView = vk.ao.image_view;
			desc.dstSet = vk.ao.descriptor;
			vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );

			// And the blurred one, which is what everything after the blur
			// reads: the pass that applies it and the debug view alike.
			//
			// LINEAR AND NOT THE BLIT FILTER, and that is the whole of the
			// upsample. The term may be half the width and half the height of
			// the frame it is about to be multiplied into, and both readers
			// sample it by normalised coordinate for exactly that reason - so
			// what the sampler does between texels is what decides whether the
			// stretch is a bilinear one or a picture made of squares. The blit
			// filter is whatever the device left it at and is nearest on most
			// of them.
			//
			// Costs the full-size path nothing: at a scale of one the
			// coordinates land on texel centres and a linear sampler returns
			// the texel itself.
			{
				Vk_Sampler_Def lin = sd;

				lin.gl_mag_filter = lin.gl_min_filter = GL_LINEAR;

				info.sampler = vk_find_sampler( &lin );
			}

			info.imageView = vk.aoBlur.image_view;
			desc.dstSet = vk.aoBlur.descriptor;
			vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );

			// FX-12: bind the blurred AO image on set 0 so forward shaders can
			// apply screen-space occlusion strictly to ambient/IBL terms.
			{
				VkWriteDescriptorSet	uni = desc;
				uint32_t				n;

				uni.dstBinding = VK_DESC_UNIFORM_AO_BINDING;

				for ( n = 0; n < NUM_COMMAND_BUFFERS; n++ ) {
					if ( vk.tess[n].uniform_descriptor == VK_NULL_HANDLE )
						continue;

					uni.dstSet = vk.tess[n].uniform_descriptor;
					vkUpdateDescriptorSets( vk.device, 1, &uni, 0, NULL );
				}
			}

			// And back to the blit sampler for everything after this, which is
			// read by texelFetch and does not care - but leaving a different
			// one in the local would be a trap for the next reader.
			info.sampler = vk_find_sampler( &sd );
		}
		else if ( tr.whiteImage != NULL )
		{
			VkWriteDescriptorSet	uni = desc;
			uint32_t				n;

			uni.dstBinding = VK_DESC_UNIFORM_AO_BINDING;
			uni.pImageInfo = &tr.whiteImage->descriptor_info;

			for ( n = 0; n < NUM_COMMAND_BUFFERS; n++ ) {
				if ( vk.tess[n].uniform_descriptor == VK_NULL_HANDLE )
					continue;

				uni.dstSet = vk.tess[n].uniform_descriptor;
				vkUpdateDescriptorSets( vk.device, 1, &uni, 0, NULL );
			}
		}

		// dof (FX-03): linear sampler so half-res bokeh upsamples smoothly to full-res.
		if ( vk.dofActive && vk.dof.coc_image_view != VK_NULL_HANDLE && vk.dof.bokeh_image_view != VK_NULL_HANDLE )
		{
			Vk_Sampler_Def lin = sd;
			lin.gl_mag_filter = lin.gl_min_filter = GL_LINEAR;
			lin.max_lod_1_0 = qfalse;
			lin.noAnisotropy = qtrue;
			info.sampler = vk_find_sampler( &lin );

			info.imageView = vk.dof.coc_image_view;
			desc.dstSet = vk.dof.coc_descriptor;
			vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );

			info.imageView = vk.dof.bokeh_image_view;
			desc.dstSet = vk.dof.bokeh_descriptor;
			vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );

			info.sampler = vk_find_sampler( &sd );
		}

		// tone map. The blit sampler, because this is a full-screen quad landing
		// on the pixels it came from: one texel in, one texel out.
		if ( vk.tonemapActive )
		{
			info.imageView = vk.tonemap.image_view;
			desc.dstSet = vk.tonemap.descriptor;
			vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );
		}

		// screenmap
		sd.gl_mag_filter = sd.gl_min_filter = GL_LINEAR;
		sd.max_lod_1_0 = qfalse;
		sd.noAnisotropy = qtrue;

		info.sampler = vk_find_sampler( &sd );

		info.imageView = vk.screenMap.color_image_view;
		desc.dstSet = vk.screenMap.color_descriptor;

		vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );

		// bloom images
		if ( vk.bloomActive )
		{
			uint32_t i;
			for (i = 0; i < ARRAY_LEN( vk.bloom_image_descriptor ); i++)
			{
				info.imageView = vk.bloom_image_view[i];
				desc.dstSet = vk.bloom_image_descriptor[i];

				vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );
			}
		}

		// dglow images
		if ( vk.dglowActive )
		{
			uint32_t i;
			for ( i = 0; i < ARRAY_LEN( vk.dglow_image_descriptor ); i++ )
			{
				info.imageView = vk.dglow_image_view[i];
				desc.dstSet = vk.dglow_image_descriptor[i];

				vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );
			}
		}

#ifdef VK_PBR_BRDFLUT
		if( vk.cubemapActive )
		{
			// brdf
			info.imageView = vk.brdflut_image_view;
			desc.dstSet = vk.brdflut_image_descriptor;

			vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );

			// The contents as well as the set: the PBR path pushes this one
			// into the command buffer rather than binding it.
			vk.brdflut_descriptor_info = info;

			// cubemap
			info.imageView = vk.cubeMap.color_image_view[0];
			desc.dstSet = vk.cubeMap.color_descriptor;
			vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );	
		}
#endif

		// The resolved scene depth, on the uniform set rather than on one of its
		// own - see VK_DESC_UNIFORM_SCENE_DEPTH_BINDING in global.h for why.
		//
		// Written whether or not soft particles are on, because when they are
		// off the image is one pixel across and the descriptor still has to
		// point at something. NEAREST because a depth averaged with its
		// neighbour is not the depth of anything.
		if ( vk.scene_depth_image_view != VK_NULL_HANDLE )
		{
			Vk_Sampler_Def dd;
			uint32_t i;

			Com_Memset( &dd, 0, sizeof( dd ) );
			dd.gl_mag_filter = GL_NEAREST;
			dd.gl_min_filter = GL_NEAREST;
			dd.address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
			dd.max_lod_1_0 = qtrue;
			dd.noAnisotropy = qtrue;

			info.sampler = vk_find_sampler( &dd );
			info.imageView = vk.scene_depth_image_view;
			info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
			desc.dstBinding = VK_DESC_UNIFORM_SCENE_DEPTH_BINDING;

			for ( i = 0; i < NUM_COMMAND_BUFFERS; i++ )
			{
				if ( vk.tess[i].uniform_descriptor == VK_NULL_HANDLE )
					continue;

				desc.dstSet = vk.tess[i].uniform_descriptor;
				vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );
			}

			// And the colour at the same break, for liquid surfaces to refract.
			// Linear rather than nearest: this one IS a picture, and a refracted
			// sample lands between pixels by construction.
			{
				Vk_Sampler_Def cd;

				Com_Memset( &cd, 0, sizeof( cd ) );
				cd.gl_mag_filter = GL_LINEAR;
				cd.gl_min_filter = GL_LINEAR;
				cd.address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
				cd.max_lod_1_0 = qtrue;
				cd.noAnisotropy = qtrue;

				info.sampler = vk_find_sampler( &cd );
				info.imageView = vk.scene_color_image_view;
				info.imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
				desc.dstBinding = VK_DESC_UNIFORM_SCENE_COLOR_BINDING;

				for ( i = 0; i < NUM_COMMAND_BUFFERS; i++ )
				{
					if ( vk.tess[i].uniform_descriptor == VK_NULL_HANDLE )
						continue;

					desc.dstSet = vk.tess[i].uniform_descriptor;
					vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );
				}

				info.sampler = vk_find_sampler( &dd );
			}

			desc.dstBinding = 0;

			// The depth attachment itself, for the resolve pass to read. Its
			// layout here is the depth-specific read-only one and not the
			// general shader-read one, because that is the layout the image is
			// actually in at the moment it is sampled - the two have to agree
			// or the read is undefined.
			if ( vk.depth_sample_view != VK_NULL_HANDLE && vk.depth_sample_descriptor != VK_NULL_HANDLE )
			{
				info.imageView = vk.depth_sample_view;
				info.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
				desc.dstSet = vk.depth_sample_descriptor;
				vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );
			}
		}
	}
}

void vk_init_descriptors( void ) {
	VkDescriptorSetAllocateInfo alloc;
	VkDescriptorBufferInfo info;
	VkWriteDescriptorSet desc;
	uint32_t i;

	alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
	alloc.pNext = NULL;
	alloc.descriptorPool = vk.descriptor_pool;
	alloc.descriptorSetCount = 1;
	alloc.pSetLayouts = &vk.set_layout_storage;
	VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.storage.descriptor ) );

	info.buffer = vk.storage.buffer;
	info.offset = 0;
	info.range = sizeof(uint32_t);

	desc.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
	desc.dstSet = vk.storage.descriptor;
	desc.dstBinding = 0;
	desc.dstArrayElement = 0;
	desc.descriptorCount = 1;
	desc.pNext = NULL;
	desc.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER_DYNAMIC;
	desc.pImageInfo = NULL;
	desc.pBufferInfo = &info;
	desc.pTexelBufferView = NULL;

	vkUpdateDescriptorSets( vk.device, 1, &desc, 0, NULL );

	for ( i = 0; i < NUM_COMMAND_BUFFERS; i++ )
	{
		alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		alloc.pNext = NULL;
		alloc.descriptorPool = vk.descriptor_pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &vk.set_layout_uniform;
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.tess[i].uniform_descriptor ) );

		vk_update_uniform_descriptor( vk.tess[i].uniform_descriptor, vk.tess[i].vertex_buffer );
		VK_SET_OBJECT_NAME( vk.tess[i].uniform_descriptor, "uniform descriptor", VK_DEBUG_REPORT_OBJECT_TYPE_DESCRIPTOR_SET_EXT );
	}

	if ( vk.color_image_view )
	{
		alloc.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
		alloc.pNext = NULL;
		alloc.descriptorPool = vk.descriptor_pool;
		alloc.descriptorSetCount = 1;
		alloc.pSetLayouts = &vk.set_layout_sampler;
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.color_descriptor ) );
		
		// THE SAME TRAP THREE MORE TIMES, disarmed before anybody walks into
		// it. See the note on the bloom sets below and the one on dynamic glow
		// below that: this function runs once from vk_initialize, a restart of
		// the targets does not call it, so every "if ( ...Active )" here freezes
		// its answer at start-up. Each of these three is a setting that is going
		// to move onto the targets rung the way bloom just did, and each would
		// then write to a VK_NULL_HANDLE set on the first frame afterwards.
		//
		// Three sets out of a pool that holds thousands. Allocating them is
		// cheaper than remembering, three separate times, that this is why.
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.refraction_extract_descriptor ) );
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.shadowMap.descriptor ) );
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.tonemap.descriptor ) );
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.dof.coc_descriptor ) );
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.dof.bokeh_descriptor ) );

		// bloom images - ALLOCATED WHETHER OR NOT IT IS ON, for the reason
		// spelled out about dynamic glow directly below.
		//
		// The same defect, found the same way, one lane later: r_bloom stopped
		// being latched, the bloom lane switched it on in a running game, and
		// the engine died on the first frame afterwards. This function runs
		// once from vk_initialize and vk_restart_swapchain does not call it, so
		// "is bloom on" was frozen at start-up and the descriptors it needs
		// stayed VK_NULL_HANDLE.
		//
		// Eleven sets out of a pool that holds thousands.
		for ( i = 0; i < ARRAY_LEN( vk.bloom_image_descriptor ); i++ )
			VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.bloom_image_descriptor[i] ) );

		// dglow images - ALLOCATED WHETHER OR NOT IT IS ON.
		//
		// This function runs once, from vk_initialize. vk_restart_swapchain does
		// not call it, which is correct - a descriptor set outlives the
		// attachments it points at and only needs rewriting. But it means the
		// answer to "is dynamic glow on" was frozen at start-up: turning it on
		// afterwards left vk.dglow_image_descriptor[] full of VK_NULL_HANDLE,
		// and vk_update_attachment_descriptors duly wrote to a null set. That is
		// a segfault inside the validation layer, and it is what the dglow lane
		// found on its first run.
		//
		// A descriptor set is a handful of bytes out of a pool that is already
		// sized for the worst case - VK_NUM_BLUR_PASSES * 4 combined image
		// samplers, allocated regardless of which effects are active. Paying for
		// them always is cheaper than the alternative, which is a set that can
		// only be created from a path that has already run.
		//
		// Bloom, refraction and the cubemap are allocated conditionally just
		// above and below, and have the same shape: the day one of them gets a
		// rung of its own, it needs this same line.
		for ( i = 0; i < ARRAY_LEN( vk.dglow_image_descriptor ); i++ )
			VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.dglow_image_descriptor[i] ) );

		alloc.descriptorSetCount = 1;
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.screenMap.color_descriptor ) ); // screenmap

		// depth attachment, read as a texture by the resolve pass
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.depth_sample_descriptor ) );

		// The resolved depth, for the passes downstream of the break that are
		// not generated shaders and so have no uniform set bound.
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.scene_depth_descriptor ) );

		// The occlusion term. Allocated ALWAYS, whatever r_ambientOcclusion
		// says, because this function runs once from vk_initialize and
		// vk_restart_swapchain does not call it - so a set allocated behind a
		// cvar is a set that stays null for the whole run when the cvar is
		// turned on later. That has cost this renderer two crashes already; see
		// the note beside the dynamic glow descriptors above.
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.ao.descriptor ) );
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.aoBlur.descriptor ) );

#ifdef VK_PBR_BRDFLUT
		if( vk.cubemapActive )
			VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.brdflut_image_descriptor ) );
#endif

		// cubemap
		VK_CHECK( vkAllocateDescriptorSets( vk.device, &alloc, &vk.cubeMap.color_descriptor ) );

		vk_update_attachment_descriptors();
	}
}

// One VMA allocation per command buffer, mapped for the lifetime of the buffer.
// Upstream created all NUM_COMMAND_BUFFERS buffers, took the requirements of the
// last one, allocated a single block for all of them and bound them at manual
// offsets - which is only correct while every buffer has identical requirements.
void vk_create_vertex_buffer( VkDeviceSize size )
{
	VkBufferCreateInfo desc;
	int i;

	vk_debug("Create geometry buffer: vk.cmd->vertex_buffer \n");

	desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	desc.pNext = NULL;
	desc.flags = 0;
	desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	desc.queueFamilyIndexCount = 0;
	desc.pQueueFamilyIndices = NULL;

	for (i = 0; i < NUM_COMMAND_BUFFERS; i++) {
		void *data = NULL;

		desc.size = size;
		desc.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT;

		if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_WRITE, &vk.tess[i].vertex_buffer,
				&vk.tess[i].vertex_buffer_allocation, &data, "geometry buffer" ) ) {
			Com_Error( ERR_DROP, "Vulkan: could not allocate a %i KiB geometry buffer", (int)( size / 1024 ) );
			return;
		}

		vk.tess[i].vertex_buffer_ptr = (byte*)data;
		vk.tess[i].vertex_buffer_offset = 0;
	}

	vk.geometry_buffer_size = size;
	vk.geometry_buffer_size_new = 0;

	Com_Memset(&vk.stats, 0, sizeof(vk.stats));
}

void vk_create_indirect_buffer( VkDeviceSize size )
{
	VkBufferCreateInfo desc;
	int i;

	vk_debug("Create indirect buffer: vk.cmd->indirect_buffer \n");

	desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
	desc.pNext = NULL;
	desc.flags = 0;
	desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
	desc.queueFamilyIndexCount = 0;
	desc.pQueueFamilyIndices = NULL;

	for (i = 0; i < NUM_COMMAND_BUFFERS; i++) {
		void *data = NULL;

		desc.size = size;
		desc.usage = VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT;

		if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_WRITE, &vk.tess[i].indirect_buffer,
				&vk.tess[i].indirect_buffer_allocation, &data, "indirect buffer" ) ) {
			Com_Error( ERR_DROP, "Vulkan: could not allocate a %i KiB indirect buffer", (int)( size / 1024 ) );
			return;
		}

		vk.tess[i].indirect_buffer_ptr = (byte*)data;
		vk.tess[i].indirect_buffer_offset = 0;
	}

	vk.indirect_buffer_size = size;
	vk.indirect_buffer_size_new = 0;
}

void vk_reset_descriptor( int index )
{
	vk.cmd->descriptor_set.current[index] = VK_NULL_HANDLE;
}

void vk_clear_descriptor_cache( void )
{
	Com_Memset( &vk.cmd->descriptor_set, 0, sizeof( vk.cmd->descriptor_set ) );
	vk.cmd->descriptor_set.start = ~0U;
	vk.cmd->descriptor_set.end = 0;
	vk.cmd->bound_layout = VK_NULL_HANDLE;
	Com_Memset( vk.cmd->bound_descriptor_sets, 0, sizeof( vk.cmd->bound_descriptor_sets ) );
}

void vk_update_descriptor( int tmu, VkDescriptorSet curDesSet )
{
	// A set the pipeline layout does not have cannot be bound. On a device that
	// reports the Vulkan minimum of eight bound sets the layout has four, and
	// the PBR descriptors above that were being handed to vkCmdBindDescriptorSets
	// anyway - twenty-one spec violations per frame, invisible on a desktop GPU
	// with a limit of 32 and found by running headless under the validation
	// layers. Nothing reads them in that configuration either: the shaders that
	// would are not the ones built when the sets are missing.
	if ( tmu >= (int)vk.descriptorSetCount ) {
		return;
	}

	if (vk.cmd->descriptor_set.current[tmu] != curDesSet) {
		vk.cmd->descriptor_set.start = 
			(tmu < vk.cmd->descriptor_set.start) ? tmu : vk.cmd->descriptor_set.start;
		vk.cmd->descriptor_set.end = 
			(tmu > vk.cmd->descriptor_set.end) ? tmu : vk.cmd->descriptor_set.end;
	}

	vk.cmd->descriptor_set.current[tmu] = curDesSet;
}

#ifdef USE_VK_PBR
// One of the five physically-based textures for the next draw.
//
// The five used to be five descriptor SETS, one image apiece, which is what put
// the layout at ten sets and switched the whole path off on every device that
// reports the common limit of eight - including the software rasteriser this
// project runs headless, so nothing in this branch had ever been through the
// validation layer. They are one set with five bindings now, pushed into the
// command buffer at draw time.
//
// Pushed rather than allocated because no set could be cached anyway: four of
// the five belong to the material and the fifth, the cubemap, changes per
// surface.
void vk_update_pbr_descriptor( int binding, const image_t *image )
{
	if ( !vk.pushDescriptorAvailable ) {
		return;
	}
	if ( binding < 0 || binding >= VK_DESC_PBR_BINDING_COUNT || image == NULL ) {
		return;
	}

	// The image, and nothing copied out of it. An image_t outlives its
	// VkImageView - the view is remade whenever the texture is reloaded and
	// again on every vid_restart - so anything cached here goes stale without
	// saying so, and a stale VkImageView is indistinguishable from a good one
	// until a driver reads it. Everything the push needs is read from the image
	// at push time.
	vk.cmd->pbr_source[binding] = image;
	vk.cmd->pbr_raw_set[binding] = qfalse;
	vk.cmd->pbr_dirty = qtrue;
}

// The BRDF lookup table is not an image_t - it is created with the attachments
// and has no entry in the texture list - so it arrives as a descriptor and has
// no view to read back. It is also created once per renderer life and never
// reloaded, which is the property the image case does not have.
void vk_update_pbr_descriptor_raw( int binding, const VkDescriptorImageInfo *info )
{
	if ( !vk.pushDescriptorAvailable ) {
		return;
	}
	if ( binding < 0 || binding >= VK_DESC_PBR_BINDING_COUNT ) {
		return;
	}

	vk.cmd->pbr_raw[binding] = *info;
	vk.cmd->pbr_raw_set[binding] = qtrue;
	vk.cmd->pbr_source[binding] = NULL;
	vk.cmd->pbr_dirty = qtrue;
}
#endif

void vk_update_descriptor_offset( int index, uint32_t offset )
{
	vk.cmd->descriptor_set.offset[index] = offset;
}

void vk_bind_descriptor_sets( void ) 
{
	uint32_t offsets[VK_DESC_UNIFORM_COUNT], offset_count;
	uint32_t start, end, count, i;

	const uint32_t desc_count = (uint32_t)vk.descriptorSetCount;
	const bool layout_changed = ( vk.cmd->bound_layout != vk.pipeline_layout );

	uint64_t item_handles[DF3_DRAW_DESC_MAX_SETS] = {};
	uint64_t bound_handles[DF3_DRAW_DESC_MAX_SETS] = {};
	for ( uint32_t s = 0; s < desc_count && s < VK_DESC_COUNT && s < DF3_DRAW_DESC_MAX_SETS; ++s ) {
		item_handles[s] = (uint64_t)vk.cmd->descriptor_set.current[s];
		bound_handles[s] = (uint64_t)vk.cmd->bound_descriptor_sets[s];
	}

	const df3_desc_bind_plan_t plan = DF3_PlanDescriptorBind(
		vk.cmd->descriptor_set.start,
		vk.cmd->descriptor_set.end,
		desc_count,
		layout_changed,
		item_handles,
		bound_handles,
		true,
		true );

	if ( !plan.should_bind ) {
#ifdef USE_VK_PBR
		if ( vk.cmd->pbr_dirty ) {
			vk_push_pbr_descriptor( vk.pipeline_layout,
				vk.cmd->pbr_source, vk.cmd->pbr_raw, vk.cmd->pbr_raw_set );
			vk.cmd->pbr_dirty = qfalse;
		}
#endif
		return;
	}

	start = plan.start;
	count = plan.count;
	end = start + count - 1u;

	offset_count = 0;
	if ( start == VK_DESC_UNIFORM ) { // uniform offset or storage offset
		const uint32_t cap = (uint32_t)vk.geometry_buffer_size;
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_MAIN_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_CAMERA_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_LIGHT_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_ENTITY_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_BONES_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_FOGS_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_GLOBAL_BINDING], cap );
	}

	for ( i = start; i <= end; i++ ) {
		if ( vk.cmd->descriptor_set.current[i] != VK_NULL_HANDLE ) {
			continue;
		}

		vk.cmd->descriptor_set.current[i] = ( i == VK_DESC_UNIFORM )
			? vk.cmd->uniform_descriptor
			: tr.whiteImage->descriptor_set;
	}

	vkCmdBindDescriptorSets(vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout, start, count, vk.cmd->descriptor_set.current + start, offset_count, offsets);

	if ( layout_changed ) {
		vk.cmd->bound_layout = vk.pipeline_layout;
		Com_Memset( vk.cmd->bound_descriptor_sets, 0, sizeof( vk.cmd->bound_descriptor_sets ) );
	}
	for ( i = start; i <= end && i < VK_DESC_COUNT; i++ ) {
		vk.cmd->bound_descriptor_sets[i] = vk.cmd->descriptor_set.current[i];
	}

	vk.cmd->descriptor_set.end = 0;
	vk.cmd->descriptor_set.start = ~0U;

#ifdef USE_VK_PBR
	if ( vk.cmd->pbr_dirty ) {
		vk_push_pbr_descriptor( vk.pipeline_layout,
			vk.cmd->pbr_source, vk.cmd->pbr_raw, vk.cmd->pbr_raw_set );

		vk.cmd->pbr_dirty = qfalse;
	}
#endif
}

#ifdef USE_VK_PBR
// The physically-based set, written straight into the command buffer.
//
// It takes its five images as arguments rather than reading vk.cmd, and that is
// the whole point of it existing separately: there are TWO paths to a draw in
// this back end and only one of them was pushing this set.
//
// vk_bind_descriptor_sets is the immediate path. The other is DrawItem -
// RB_AddDrawItemUniformBinding records the bound sets into the item and
// RB_BindDescriptorSets binds them again later - and it recorded sets zero to
// four, because those are the ones vk.cmd->descriptor_set holds. A pushed set
// is not in there. So every Ghoul2 mesh drawn through the item path ran a
// pipeline that statically uses set five with nothing bound to set five.
//
// What that costs: on lavapipe, a segmentation fault in a rasteriser worker
// thread, with the main thread sitting in vk_present_frame - which is the same
// signature the vid_restart crash has. The validation layer names it exactly:
//
//   VUID-vkCmdDrawIndexedIndirect-None-08600: the VkPipeline statically uses
//   descriptor set (index #5) which is not compatible with the currently bound
//   descriptor set's pipeline layout
//
// It needed real assets to show. The bench's own model has no normal map, so
// the shader permutation that reads set five was never generated here until a
// model with normalMap and rmoMap was put in front of it.
//
// Every binding is filled every time: a push descriptor set has no state
// between draws, so a binding left out is a binding the shader reads and
// nothing wrote.
void vk_push_pbr_descriptor( VkPipelineLayout layout,
	const image_t * const *sources, const VkDescriptorImageInfo *raw,
	const qboolean *raw_set )
{
	VkWriteDescriptorSet	writes[VK_DESC_PBR_BINDING_COUNT];
	VkDescriptorImageInfo	images[VK_DESC_PBR_BINDING_COUNT];
	uint32_t				i;

	if ( !vk.pushDescriptorAvailable ) {
		return;
	}

	// Only the layout that has the set. The surface-sprite layout is a
	// different one and pushing set five into it is a spec violation of its
	// own.
	if ( layout != vk.pipeline_layout ) {
		return;
	}

	{
		for ( i = 0; i < VK_DESC_PBR_BINDING_COUNT; i++ ) {
			// Every binding, built here, from something that is current.
			//
			// A pushed set holds no state between draws, so "the caller only
			// sets the ones its material has" - which is what the five-set
			// arrangement allowed, because a set left alone kept whatever was
			// bound before - becomes an image info full of zeroes and a null
			// handle handed to the driver. The validation layer said so nine
			// hundred and twenty-four times on the first run.
			//
			// The obvious repair was to carry the last image info per binding
			// and fill in only the ones that were never set. That is wrong in a
			// way that took a segmentation fault to see: "never set" was being
			// asked as imageView == VK_NULL_HANDLE, and a view destroyed by a
			// vid_restart is not null, it is a handle to something that is
			// gone. The first screen wipe after a restart pushed one and the
			// validation layer died reading it.
			//
			// So nothing is carried. A binding is an image whose view is read
			// now, or the raw descriptor for the BRDF table, or the fallback -
			// white for the flat maps, the empty cubemap for the cube one,
			// which is what the call sites use for their own "not present".
			// A SAMPLER as well as a view, on every branch.
			//
			// A combined image sampler needs both, and only the view was ever
			// checked. An image_t carries the sampler it ended up with in
			// descriptor_info, filled by vk_update_descriptor_set - and an
			// image that has not been through that function yet, or a cubemap
			// created with no data, has a view and a null sampler. Pushing one
			// is VUID-VkWriteDescriptorSet-descriptorType-02996 and, on
			// lavapipe, a segmentation fault a few draws later.
			//
			// Nothing was ever checking it because nothing ever pushed this set
			// outside the immediate path, where the images always came from a
			// material that had finished loading.
			const image_t *fallback = ( i == VK_DESC_PBR_CUBEMAP_BINDING || i == VK_DESC_PBR_IRRADIANCE_BINDING )
				? tr.emptyCubemap : tr.whiteImage;

			if ( sources[i] != NULL && sources[i]->view != VK_NULL_HANDLE
				&& sources[i]->descriptor_info.sampler != VK_NULL_HANDLE ) {
				images[i] = sources[i]->descriptor_info;
				images[i].imageView = sources[i]->view;
			} else if ( raw_set[i] && raw[i].imageView != VK_NULL_HANDLE
				&& raw[i].sampler != VK_NULL_HANDLE ) {
				images[i] = raw[i];
			} else if ( fallback != NULL && fallback->view != VK_NULL_HANDLE
				&& fallback->descriptor_info.sampler != VK_NULL_HANDLE ) {
				images[i] = fallback->descriptor_info;
				images[i].imageView = fallback->view;
			} else {
				// Nothing usable for this binding, so push nothing at all. A
				// set with a hole in it is worse than no push: the driver reads
				// the hole. The draw that wanted it will be wrong, and it will
				// be wrong visibly rather than fatally.
				return;
			}

			writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
			writes[i].pNext = NULL;
			writes[i].dstSet = VK_NULL_HANDLE;	// ignored for a pushed set
			writes[i].dstBinding = i;
			writes[i].dstArrayElement = 0;
			writes[i].descriptorCount = 1;
			writes[i].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[i].pImageInfo = &images[i];
			writes[i].pBufferInfo = NULL;
			writes[i].pTexelBufferView = NULL;
		}

		vkCmdPushDescriptorSetKHR( vk.cmd->command_buffer,
			VK_PIPELINE_BIND_POINT_GRAPHICS, layout,
			VK_DESC_PBR, VK_DESC_PBR_BINDING_COUNT, writes );
	}
}
#endif

void vk_bind_pipeline( uint32_t pipeline ) {
	VkPipeline vkpipe;

	vk_pipeline_bound( pipeline );

	vkpipe = vk_gen_pipeline(pipeline);

	// A pipeline that is not there is not a pipeline to bind. vk_gen_pipeline
	// answers VK_NULL_HANDLE for an index past the end of the table and for a
	// pipeline whose creation did not produce one, and vkCmdBindPipeline with
	// a null handle is undefined behaviour that the NVIDIA driver takes
	// literally: it dereferences it and the process is gone, inside the driver,
	// with a stack that says nothing about which surface asked for it.
	//
	// Found on hardware, twice in one session and from two directions:
	// r_depthPrepass 1 crashed on the first frame of a map, and so did
	// vid_restart. Both stacks were identical - vk_bind_pipeline, then
	// nvoglv64 reading address zero.
	//
	// Skipping the draw is not a fix for whatever produced no pipeline. It is
	// the difference between a missing surface with a line in the console and
	// a crash to the desktop, and it makes the thing that IS wrong findable:
	// the message names the index, which is what a bisect needs.
	//
	// And skipping the BIND is not skipping the draw, which is what the first
	// version of this did. The caller goes on and issues its vkCmdDrawIndexed
	// with whatever pipeline was bound last, or with none at all - which is the
	// same undefined behaviour one step further along, and the validation layer
	// says so: VUID-vkCmdDrawIndexed-None-08606, a draw with no graphics
	// pipeline bound. The flag below is what the draw reads.
	if ( vkpipe == VK_NULL_HANDLE ) {
		static uint32_t	complainedAbout = ~0U;

		if ( complainedAbout != pipeline ) {
			complainedAbout = pipeline;
			Com_Printf( S_COLOR_YELLOW "vk_bind_pipeline: pipeline %u has no handle "
				"for render pass %d - the surface using it will not be drawn\n",
				pipeline, (int)vk.renderPassIndex );
		}
		vk.cmd->pipeline_missing = qtrue;
		return;
	}

	vk.cmd->pipeline_missing = qfalse;

	if (vkpipe != vk.cmd->last_pipeline) {
		vkCmdBindPipeline(vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vkpipe);
		vk.cmd->last_pipeline = vkpipe;
	}

	vk_world.dirty_depth_attachment |= (vk.pipelines[pipeline].def.state_bits & GLS_DEPTHMASK_TRUE);
}

static void vk_update_depth_range( Vk_Depth_Range depth_range )
{
	if ( vk.cmd->depth_range == depth_range )
		return;

	// configure pipeline's dynamic state
	VkViewport viewport;

	vk.cmd->depth_range = depth_range;

	get_viewport( &viewport, depth_range);
	vkCmdSetViewport( vk.cmd->command_buffer, 0, 1, &viewport );
}

/*
=================
vk_update_scissor

The scissor is its own piece of state, cached on its own value.

It used to live inside vk_update_depth_range, behind that function's early
return - so a scissor set while the depth range stayed the same never reached
vkCmdSetScissor at all. Nothing noticed for as long as the only caller was the
game's HUD, which sets a rectangle immediately after entering 2D, and entering
2D is exactly what forces the depth range to be re-sent.

The first caller that clipped inside a 2D block was a list on an interface
screen that had to scroll, and it clipped nothing whatever. Measured before the
fix: shrinking the rectangle by forty units on every side changed not one pixel
of the frame.

A cache is keyed on the thing it caches. This one was keyed on its neighbour.
=================
*/
static void vk_update_scissor( void )
{
	VkRect2D scissor_rect;

	get_scissor_rect( &scissor_rect );

	if ( memcmp( &vk.cmd->scissor_rect, &scissor_rect, sizeof( scissor_rect ) ) != 0 ) {
		vkCmdSetScissor( vk.cmd->command_buffer, 0, 1, &scissor_rect );
		vk.cmd->scissor_rect = scissor_rect;
	}
}

void vk_draw_geometry( Vk_Depth_Range depth_range, qboolean indexed )
{
	// geometry buffer overflow happened this frame
	if ( vk.geometry_buffer_size_new )
		return;

	vk_bind_descriptor_sets();

	// configure pipeline's dynamic state
	vk_update_depth_range( depth_range );
	vk_update_scissor();

	if ( tess.shader->polygonOffset ) {
		// Negated: depth runs backwards (vk_local.h), so "towards the eye" is a
		// larger value. The pipeline's own bias factors are overridden by this.
		const float unitsScale = ( vk.depth_format == VK_FORMAT_D32_SFLOAT ||
								   vk.depth_format == VK_FORMAT_D32_SFLOAT_S8_UINT ) ? 16.0f : 1.0f;
		vkCmdSetDepthBias( vk.cmd->command_buffer, -r_offsetUnits->value * unitsScale, 0.0f, -r_offsetFactor->value );
	}

	// issue draw call(s)
#ifdef USE_VBO
	if ( tess.vbo_dfw_world && tess.ibo_model && tess.multiDrawPrimitives > 0 ) {
		vk_bind_index_buffer( tess.ibo_model->buffer, 0 );
		for ( int i = 0; i < tess.multiDrawPrimitives; ++i ) {
			const uint32_t firstIndex = (uint32_t)(uintptr_t)tess.multiDrawFirstIndex[i];
			vkCmdDrawIndexed( vk.cmd->command_buffer, (uint32_t)tess.multiDrawNumIndexes[i], 1, firstIndex, 0, 0 );
		}
	}
	else
#endif
	{
		if (indexed)
			vkCmdDrawIndexed( vk.cmd->command_buffer, vk.cmd->num_indexes, 1, 0, 0, 0 );
		else
			vkCmdDraw( vk.cmd->command_buffer, tess.numVertexes, 1, 0, 0 );
	}
}

void vk_draw_dot( uint32_t storage_offset )
{
	// geometry buffer overflow happened this frame
	if ( vk.geometry_buffer_size_new )
		return;

	vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_storage, VK_DESC_STORAGE, 1, &vk.storage.descriptor, 1, &storage_offset );
	// Binding pipeline_layout_storage disturbs main-layout descriptor sets on
	// the command buffer; invalidate the bound-layout tracker so the next draw
	// rebinds set #0 cleanly (avoids VUID-vkCmdDrawIndexed-None-08600).
	vk.cmd->bound_layout = VK_NULL_HANDLE;
	Com_Memset( vk.cmd->bound_descriptor_sets, 0, sizeof( vk.cmd->bound_descriptor_sets ) );

	// configure pipeline's dynamic state
	vk_update_depth_range( DEPTH_RANGE_NORMAL );
	vk_update_scissor();

	vkCmdDraw( vk.cmd->command_buffer, tess.numVertexes, 1, 0, 0 );
}

void ComputeColors( const int b, color4ub_t *dest, const shaderStage_t *pStage, int forceRGBGen )
{
	int			i;
	qboolean killGen = qfalse;
	alphaGen_t forceAlphaGen = pStage->bundle[b].alphaGen;//set this up so we can override below

	if (!tess.numVertexes)
		return;

#ifdef RF_ALPHA_FADE
	// The other half of RF_ALPHA_FADE: the blend override in vk_tess_end is
	// useless unless the alpha it blends with comes from the entity rather than
	// from whatever the shader computes.
	if ( backEnd.currentEntity != NULL &&
		( backEnd.currentEntity->e.renderfx & RF_ALPHA_FADE ) &&
		backEnd.currentEntity->e.shaderRGBA[3] < 255 )
	{
		forceAlphaGen = AGEN_ENTITY;
	}
#endif

	if (tess.shader != tr.markerShader &&
		(backEnd.currentEntity->e.renderfx & (RF_DISINTEGRATE1 | RF_DISINTEGRATE2)))
	{
		RB_CalcDisintegrateColors( (unsigned char*) dest );
		RB_CalcDisintegrateVertDeform();

		// We've done some custom alpha and color stuff, so we can skip the rest.  Let it do fog though
		killGen = qtrue;
	}

	if ( pStage->bundle[0].rgbGen == CGEN_LIGHTMAPSTYLE )
		forceRGBGen = CGEN_LIGHTMAPSTYLE;

	//
	// rgbGen
	//
	if (!forceRGBGen)
	{
		forceRGBGen = pStage->bundle[b].rgbGen;
	}

	// does not work for rotated models, technically, this should also be a CGEN type.
	// But that would entail adding new shader commands....which is too much work for one thing
	if (backEnd.currentEntity->e.renderfx & RF_VOLUMETRIC) 
	{
		int			i;
		float* normal, dot;
		unsigned char* color;
		int			numVertexes;

		normal = tess.normal[0];
		color = tess.svars.colors[0][0];

		numVertexes = tess.numVertexes;

		for (i = 0; i < numVertexes; i++, normal += 4, color += 4)
		{
			dot = DotProduct(normal, backEnd.refdef.viewaxis[0]);

			dot *= dot * dot * dot;

			if (dot < 0.2f) // so low, so just clamp it
			{
				dot = 0.0f;
			}

			color[0] = color[1] = color[2] = color[3] = Q_ftol(backEnd.currentEntity->e.shaderRGBA[0] * (1 - dot));
		}

		killGen = qtrue;
	}

	if (killGen)
	{
		goto avoidGen;
	}

	//
	// rgbGen
	//
	switch (forceRGBGen)
	{
	case CGEN_IDENTITY:
		Com_Memset(dest, 0xff, tess.numVertexes * 4);
		break;
	default:
	case CGEN_IDENTITY_LIGHTING:
		Com_Memset(dest, tr.identityLightByte, tess.numVertexes * 4);
		break;
	case CGEN_LIGHTING_DIFFUSE:
#ifdef USE_VK_PBR
		// When this stage's pipeline uses LIGHTDEF_USE_LIGHT_VECTOR (per-pixel
		// lighting in gen_frag.tmpl), lighting is computed in the fragment
		// shader from u_entity + u_lights; baking RB_CalcDiffuseColor into
		// in_color0 would double-multiply lighting on .dfo models.
		if ( tess.surfType == SF_DFO && ( pStage->tessFlags & TESS_NNN ) && !( pStage->tessFlags & TESS_LIGHTDIR ) )
		{
			Com_Memset( dest, 0xff, tess.numVertexes * 4 );
			break;
		}
#endif
		RB_CalcDiffuseColor( (unsigned char*) dest );
		break;
	case CGEN_LIGHTING_DIFFUSE_ENTITY:
#ifdef USE_VK_PBR
		if ( tess.surfType == SF_DFO && ( pStage->tessFlags & TESS_NNN ) && !( pStage->tessFlags & TESS_LIGHTDIR ) )
		{
			const uint32_t rgba = *(const uint32_t *)backEnd.currentEntity->e.shaderRGBA;
			for ( i = 0; i < tess.numVertexes; i++ )
			{
				*(uint32_t *)dest[i] = rgba;
			}
			if ( forceAlphaGen == AGEN_IDENTITY &&
				 backEnd.currentEntity->e.shaderRGBA[3] == 0xff )
			{
				forceAlphaGen = AGEN_SKIP;
			}
			break;
		}
#endif
		RB_CalcDiffuseEntityColor( (unsigned char*) dest );
		if (forceAlphaGen == AGEN_IDENTITY &&
			backEnd.currentEntity->e.shaderRGBA[3] == 0xff
			)
		{
			forceAlphaGen = AGEN_SKIP;	//already got it in this set since it does all 4 components
		}
		break;
	case CGEN_EXACT_VERTEX:
		Com_Memcpy(dest, tess.vertexColors, tess.numVertexes * sizeof(tess.vertexColors[0]));
		break;
	case CGEN_CONST:
		for (i = 0; i < tess.numVertexes; i++) {
			*(int *)dest[i] = *(int *)pStage->bundle[b].constantColor;
		}
		break;
	case CGEN_VERTEX:
		if (tr.identityLight == 1)
		{
			Com_Memcpy(dest, tess.vertexColors, tess.numVertexes * sizeof(tess.vertexColors[0]));
		}
		else
		{
			for ( i = 0; i < tess.numVertexes; i++ )
			{
				dest[i][0] = tess.vertexColors[i][0] * tr.identityLight;
				dest[i][1] = tess.vertexColors[i][1] * tr.identityLight;
				dest[i][2] = tess.vertexColors[i][2] * tr.identityLight;
				dest[i][3] = tess.vertexColors[i][3];
			}
		}
		break;
	case CGEN_ONE_MINUS_VERTEX:
		if (tr.identityLight == 1)
		{
			for (i = 0; i < tess.numVertexes; i++)
			{
				dest[i][0] = 255 - tess.vertexColors[i][0];
				dest[i][1] = 255 - tess.vertexColors[i][1];
				dest[i][2] = 255 - tess.vertexColors[i][2];
			}
		}
		else
		{
			for (i = 0; i < tess.numVertexes; i++)
			{
				dest[i][0] = (255 - tess.vertexColors[i][0]) * tr.identityLight;
				dest[i][1] = (255 - tess.vertexColors[i][1]) * tr.identityLight;
				dest[i][2] = (255 - tess.vertexColors[i][2]) * tr.identityLight;
			}
		}
		break;
	case CGEN_FOG:
	{
		const fog_t *fog;

		fog = tr.world->fogs + tess.fogNum;

		for (i = 0; i < tess.numVertexes; i++) {
			*(int *)&dest[i] = fog->colorInt;
		}
	}
	break;
	case CGEN_WAVEFORM:
		RB_CalcWaveColor(&pStage->bundle[b].rgbWave, (unsigned char*) dest);
		break;
	case CGEN_ENTITY:
		RB_CalcColorFromEntity( (unsigned char*) dest );
		if (forceAlphaGen == AGEN_IDENTITY && backEnd.currentEntity->e.shaderRGBA[3] == 0xff)
		{
			forceAlphaGen = AGEN_SKIP;	//already got it in this set since it does all 4 components
		}
		break;
	case CGEN_ONE_MINUS_ENTITY:
		RB_CalcColorFromOneMinusEntity( (unsigned char*) dest );
		break;
	case CGEN_LIGHTMAPSTYLE:
		for (i = 0; i < tess.numVertexes; i++)
		{
			*(int *)dest[i] = *(int *)styleColors[pStage->lightmapStyle[b%2]]; 
		}
		break;
	}

	//
	// alphaGen
	//
	switch ( forceAlphaGen )
	{
	case AGEN_SKIP:
		break;
	case AGEN_IDENTITY:
		if (forceRGBGen != CGEN_IDENTITY) {
			if ((forceRGBGen == CGEN_VERTEX && tr.identityLight != 1) ||
				forceRGBGen != CGEN_VERTEX) {
				for (i = 0; i < tess.numVertexes; i++) {
					dest[i][3] = 0xff;
				}
			}
		}
		break;
	case AGEN_CONST:
		if (forceRGBGen != CGEN_CONST) {
			for (i = 0; i < tess.numVertexes; i++) {
				dest[i][3] = pStage->bundle[b].constantColor[3];
			}
		}
		break;
	case AGEN_WAVEFORM:
		RB_CalcWaveAlpha(&pStage->bundle[b].alphaWave, (unsigned char*) dest );
		break;
	case AGEN_LIGHTING_SPECULAR:
		RB_CalcSpecularAlpha( (unsigned char*) dest );
		break;
	case AGEN_ENTITY:
		RB_CalcAlphaFromEntity( (unsigned char*) dest );
		break;
	case AGEN_ONE_MINUS_ENTITY:
		RB_CalcAlphaFromOneMinusEntity( (unsigned char*) dest );
		break;
	case AGEN_VERTEX:
		if (forceRGBGen != CGEN_VERTEX) {
			for (i = 0; i < tess.numVertexes; i++) {
				dest[i][3] = tess.vertexColors[i][3];
			}
		}
		break;
	case AGEN_ONE_MINUS_VERTEX:
		for (i = 0; i < tess.numVertexes; i++)
		{
			dest[i][3] = 255 - tess.vertexColors[i][3];
		}
		break;
	case AGEN_PORTAL:
	{
		for (i = 0; i < tess.numVertexes; i++)
		{
			unsigned char alpha;
			float len;
			vec3_t v;

			VectorSubtract(tess.xyz[i], backEnd.viewParms.ori.origin, v);
			len = VectorLength( v ) * tess.shader->portalRangeR;

			if ( len > 1 )
			{
				alpha = 0xff;
			}
			else
			{
				alpha = len * 0xff;
			}

			dest[i][3] = alpha;
		}
	}
	break;
	case AGEN_BLEND:
		if (forceRGBGen != CGEN_VERTEX)
		{
			for (i = 0; i < tess.numVertexes; i++)
			{
				dest[i][3] = tess.vertexAlphas[i][pStage->index]; //rwwRMG - added support
			}
		}
		break;
	default:
		break;
	}
avoidGen:
	//
	// fog adjustment for colors to fade out as fog increases
	//
	if (tess.fogNum)
	{
		switch (pStage->bundle[b].adjustColorsForFog)
		{
		case ACFF_MODULATE_RGB:
			RB_CalcModulateColorsByFog( (unsigned char*) dest );
			break;
		case ACFF_MODULATE_ALPHA:
			RB_CalcModulateAlphasByFog( (unsigned char*) dest );
			break;
		case ACFF_MODULATE_RGBA:
			RB_CalcModulateRGBAsByFog( (unsigned char*) dest );
			break;
		case ACFF_NONE:
			break;
		}
	}
}

void *vk_reserve_uniform( size_t size, uint32_t *offset ) {
	uint32_t ring = (uint32_t)vk.cmd->vertex_buffer_offset;
	uint32_t new_size = (uint32_t)vk.geometry_buffer_size_new;
	uint32_t out_off = 0u;

	if ( !DF3_UniformRingReserve( &ring, (uint32_t)vk.uniform_alignment, (uint32_t)size,
			(uint32_t)vk.geometry_buffer_size, &out_off, &new_size ) ) {
		vk.geometry_buffer_size_new = new_size;
		if ( offset ) {
			*offset = 0u;
		}
		return NULL;
	}

	vk.cmd->vertex_buffer_offset = ring;
	if ( offset ) {
		*offset = out_off;
	}
	return (void *)(vk.cmd->vertex_buffer_ptr + out_off);
}

uint32_t vk_append_uniform( const void *uniform, size_t size, uint32_t min_offset ) {
	uint32_t ring = (uint32_t)vk.cmd->vertex_buffer_offset;
	uint32_t new_size = (uint32_t)vk.geometry_buffer_size_new;
	uint32_t out_off = 0u;

	if ( !DF3_UniformRingReserve( &ring, (uint32_t)vk.uniform_alignment, min_offset,
			(uint32_t)vk.geometry_buffer_size, &out_off, &new_size ) ) {
		vk.geometry_buffer_size_new = new_size;
		return 0u;
	}

	Com_Memcpy( vk.cmd->vertex_buffer_ptr + out_off, uniform, size );
	vk.cmd->vertex_buffer_offset = ring;

	return out_off;
}

static uint32_t vk_push_uniform( const vkUniform_t *uniform ) 
{
	const uint32_t offset = vk_append_uniform( uniform, sizeof(*uniform), (uint32_t)vk.uniform_item_size );

	vk_reset_descriptor( VK_DESC_UNIFORM );
	vk_update_descriptor( VK_DESC_UNIFORM, vk.cmd->uniform_descriptor );
	vk_update_descriptor_offset( VK_DESC_UNIFORM_MAIN_BINDING, offset );

	return offset;
}

uint32_t vk_push_uniform_global( const vkUniformGlobal_t *uniform ) {
	uint32_t ring = (uint32_t)vk.cmd->vertex_buffer_offset;
	uint32_t new_size = (uint32_t)vk.geometry_buffer_size_new;
	uint32_t out_off = 0u;

	if ( !DF3_UniformRingReserve( &ring, (uint32_t)vk.uniform_alignment, (uint32_t)vk.uniform_global_item_size,
			(uint32_t)vk.geometry_buffer_size, &out_off, &new_size ) ) {
		vk.geometry_buffer_size_new = new_size;
		vk_update_descriptor_offset( VK_DESC_UNIFORM_GLOBAL_BINDING, 0u );
		return 0u;
	}

	Com_Memcpy( vk.cmd->vertex_buffer_ptr + out_off, uniform, sizeof(*uniform) );
	vk.cmd->vertex_buffer_offset = ring;

	vk_update_descriptor_offset( VK_DESC_UNIFORM_GLOBAL_BINDING, out_off );

	return out_off;
}

uint32_t vk_push_uniform_bones( const float *matrices, uint32_t numBones ) {
	uint32_t offset = 0u;
	void *dst = vk_reserve_uniform( sizeof(vkUniformBones_t), &offset );
	if ( !dst ) {
		vk.cmd->bones_ubo_offset = 0u;
		return 0u;
	}

	if ( numBones > VK_MAX_BONES ) {
		numBones = VK_MAX_BONES;
	}

	if ( matrices && numBones > 0u ) {
		Com_Memcpy( dst, matrices, (size_t)numBones * 12u * sizeof(float) );
	} else {
		float ident[12] = {
			1.0f, 0.0f, 0.0f, 0.0f,
			0.0f, 1.0f, 0.0f, 0.0f,
			0.0f, 0.0f, 1.0f, 0.0f,
		};
		Com_Memcpy( dst, ident, sizeof(ident) );
	}

	vk.cmd->bones_ubo_offset = offset;
	return offset;
}

VkDrawIndexedIndirectCommand *vk_reserve_draw_indexed_indirect( uint32_t count, uint32_t *offset )
{
	uint32_t size = count * sizeof(VkDrawIndexedIndirectCommand);

	*offset = vk.cmd->indirect_buffer_offset;

	if (*offset + size > vk.indirect_buffer_size)
		return NULL;

	vk.cmd->indirect_buffer_offset += size;

	return (VkDrawIndexedIndirectCommand *)(vk.cmd->indirect_buffer_ptr + *offset);
}

#if 0
uint32_t vk_push_indirect( int count, const void *data ) 
{
	const uint32_t offset = vk.cmd->indirect_buffer_offset;	// no alignment for indirect buffer?
	const uint32_t size = count * sizeof(VkDrawIndexedIndirectCommand);

	if (offset + size > vk.indirect_buffer_size) {
		// schedule geometry buffer resize
		vk.indirect_buffer_size_new = log2pad(offset + size, 1);
		Com_Printf("resize"); //hmmm
	}
	else {
		Com_Memcpy(vk.cmd->indirect_buffer_ptr + offset, data, size);
		vk.cmd->indirect_buffer_offset = (VkDeviceSize)offset + size;
	}

	return offset;
}
#endif

/*
========================
RB_CalcFogProgramParms
========================
*/
const fogProgramParms_t *RB_CalcFogProgramParms( void )
{
	static fogProgramParms_t parm;
	const fog_t* fog;
	vec3_t		local;

	Com_Memset(parm.fogDepthVector, 0, sizeof(parm.fogDepthVector));

	fog = tr.world->fogs + tess.fogNum;

	// all fogging distance is based on world Z units
	VectorSubtract(backEnd.ori.origin, backEnd.viewParms.ori.origin, local);
	parm.fogDistanceVector[0] = -backEnd.ori.modelViewMatrix[2];
	parm.fogDistanceVector[1] = -backEnd.ori.modelViewMatrix[6];
	parm.fogDistanceVector[2] = -backEnd.ori.modelViewMatrix[10];
	parm.fogDistanceVector[3] = DotProduct(local, backEnd.viewParms.ori.axis[0]);

	// scale the fog vectors based on the fog's thickness
	parm.fogDistanceVector[0] *= fog->tcScale;
	parm.fogDistanceVector[1] *= fog->tcScale;
	parm.fogDistanceVector[2] *= fog->tcScale;
	parm.fogDistanceVector[3] *= fog->tcScale;

	// rotate the gradient vector for this orientation
	if (fog->hasSurface) {
		parm.fogDepthVector[0] = fog->surface[0] * backEnd.ori.axis[0][0] +
			fog->surface[1] * backEnd.ori.axis[0][1] + fog->surface[2] * backEnd.ori.axis[0][2];
		parm.fogDepthVector[1] = fog->surface[0] * backEnd.ori.axis[1][0] +
			fog->surface[1] * backEnd.ori.axis[1][1] + fog->surface[2] * backEnd.ori.axis[1][2];
		parm.fogDepthVector[2] = fog->surface[0] * backEnd.ori.axis[2][0] +
			fog->surface[1] * backEnd.ori.axis[2][1] + fog->surface[2] * backEnd.ori.axis[2][2];
		parm.fogDepthVector[3] = -fog->surface[3] + DotProduct(backEnd.ori.origin, fog->surface);

		parm.eyeT = DotProduct(backEnd.ori.viewOrigin, parm.fogDepthVector) + parm.fogDepthVector[3];
	}
	else {
		parm.eyeT = 1.0f; // non-surface fog always has eye inside
	}

	// see if the viewpoint is outside
	// this is needed for clipping distance even for constant fog
	if (parm.eyeT < 0) {
		parm.eyeOutside = qtrue;
	}
	else {
		parm.eyeOutside = qfalse;
	}

	parm.fogDistanceVector[3] += 1.0 / 512;
	parm.fogColor = fog->color;

	return &parm;
}

#ifdef USE_PMLIGHT
/*
=================
vk_set_shadow_params

The matrix a fragment needs to ask the shadow map about itself, and the three
numbers that go with it.

Object space in, because that is the space the whole light path works in: the
vertex shader has in_position untransformed and R_TransformDlights has already
brought the light to meet it. So the matrix is the light's projection and view
with the CURRENT entity's model matrix folded in - and myGlMultMatrix computes
b * a, which is why the arguments read backwards.

Switched off unless this light HAS A SLOT in the atlas. It used to be switched
off unless the light was the one the map had just been filled from, which was
the same question while the map held one light and was refilled for each: it
holds several now, filled once at the front of the frame, so what matters is
whether this one got a place in it. A light that did not is drawn unshadowed -
which is what every light past the first was before the atlas grew rows.
=================
*/
static void vk_set_shadow_params( vkUniform_t *uniform, const dlight_t *dl ) {
	Com_Memset( uniform->shadowRotation, 0, sizeof( uniform->shadowRotation ) );
	Com_Memset( uniform->shadowParams, 0, sizeof( uniform->shadowParams ) );
	Com_Memset( uniform->shadowParams2, 0, sizeof( uniform->shadowParams2 ) );
	Com_Memset( uniform->shadowParams3, 0, sizeof( uniform->shadowParams3 ) );

	if ( !vk.shadowMapActive || !r_shadowMap->integer )
		return;

	if ( dl == NULL || dl->shadowSlot < 0 || dl->shadowSlot >= backEnd.shadowSlotCount )
		return;

	// The entity's own placement, straight through: the shader reads the
	// rotation out of it and leaves the translation alone, because what it turns
	// is a DIFFERENCE of two points in object space and a difference has no
	// origin to move.
	Com_Memcpy( uniform->shadowRotation, backEnd.ori.modelMatrix, sizeof( uniform->shadowRotation ) );

	uniform->shadowParams[0] = 1.0f;
	uniform->shadowParams[1] = r_shadowMapBias->value;
	uniform->shadowParams[2] = SHADOW_MAP_ZNEAR;
	uniform->shadowParams[3] = backEnd.shadowSlotFar[dl->shadowSlot];

	uniform->shadowParams2[0] = r_shadowMapNormalOffset->value;
	uniform->shadowParams2[1] = r_shadowMapPCF->value;
	uniform->shadowParams2[2] = ( vk.shadowMap.width > 0 )
		? 1.0f / (float)vk.shadowMap.width : 0.0f;
	uniform->shadowParams2[3] = ( vk.shadowMap.height > 0 )
		? 1.0f / (float)vk.shadowMap.height : 0.0f;

	uniform->shadowParams3[0] = (float)dl->shadowSlot;
	uniform->shadowParams3[1] = ( vk.shadowMap.rows > 0 )
		? 1.0f / (float)vk.shadowMap.rows : 0.0f;
}

static void vk_set_light_params( vkUniform_t *uniform, const dlight_t *dl ) {
	float radius;

	// The lamp's colour, and nothing else.
	//
	// This used to have a branch: without hardware gamma and without an FBO it
	// scaled the colour by 2 * r_intensity^r_gamma - a texture upload setting
	// raised to the power of a display setting, applied to a LIGHT. With the
	// defaults that is the number two wearing a costume, and the branch was
	// unreachable anyway, because vk.fboActive is set at startup and never
	// cleared. Gone with the gamma table it belonged to.
	VectorCopy(dl->color, uniform->lightColor);

	radius = dl->radius;

	// vertex data
	VectorCopy(backEnd.ori.viewOrigin, uniform->eyePos); uniform->eyePos[3] = 0.0f;
	VectorCopy(dl->transformed, uniform->lightPos); uniform->lightPos[3] = 0.0f;

	// fragment data
	uniform->lightColor[3] = 1.0f / Square(radius);

	if (dl->linear)
	{
		vec4_t ab;
		VectorSubtract(dl->transformed2, dl->transformed, ab);
		ab[3] = 1.0f / DotProduct(ab, ab);
		VectorCopy4(ab, uniform->lightVector);
	}
}
#endif

static void vk_set_fog_params( vkUniform_t *uniform, int *fogStage )
{
	if (tess.fogNum && tess.shader->fogPass) {
		if ( vk.hw_fog ) {
			// re-use these bits
			uniform->fog.fogDistanceVector[0] = tr.world ? (tr.world->globalFog - 1) : -1;
			uniform->fog.fogDistanceVector[1] = tess.fogNum ? (tess.fogNum - 1) : -1;
			uniform->fog.fogDistanceVector[2] = backEnd.isGlowPass ? 0.0f : 1.0f;
			//Com_Memcpy( uniform->fog.fogEyeT, backEnd.refdef.vieworg, sizeof( vec3_t) );
			*fogStage = 1;
			return;
		}
		
		const fogProgramParms_t *fp = RB_CalcFogProgramParms();
		// vertex data
		VectorCopy4(fp->fogDistanceVector, uniform->fog.fogDistanceVector);
		VectorCopy4(fp->fogDepthVector, uniform->fog.fogDepthVector);
		uniform->fog.fogEyeT[0] = fp->eyeT;
		if (fp->eyeOutside) {
			uniform->fog.fogEyeT[1] = 0.0; // fog eye out
		}
		else {
			uniform->fog.fogEyeT[1] = 1.0; // fog eye in
		}
		// fragment data
		if ( backEnd.isGlowPass )
			VectorCopy4( colorBlack, uniform->fog.fogColor );
		else
			VectorCopy4( fp->fogColor, uniform->fog.fogColor );

		*fogStage = 1;
	}
	else {
		*fogStage = 0;
	}
}

/*
===================
RB_FogPass
Blends a fog texture on top of everything else
===================
*/
static vkUniform_t			uniform;
static vkUniformGlobal_t	uniform_global;

static void RB_FogPass( void ) 
{
	const int sh = tess.vbo_model ? ( tess.vbo_model_skinned ? 1 : 2 ) : 0;

	// The volumetric variant only exists when the exponential fog path is the
	// one built, and only when the map handed us a light volume to march. Both
	// are decided here rather than at pipeline creation so the cvar is live.
	const int fogShader = ( vk.hw_fog == 1 && r_volumetricFog->integer
		&& tr.lightGridImage != NULL ) ? 1 : 0;

	uint32_t pipeline = vk.std_pipeline.fog_pipelines[sh][fogShader][tess.shader->fogPass - 1][tess.shader->cullType][tess.shader->polygonOffset];

#ifdef USE_FOG_ONLY
	int fog_stage;
	
	//vk_bind_pipeline( pipeline );
	vk_set_fog_params( &uniform, &fog_stage );
	vk_push_uniform( &uniform );
	vk_update_descriptor( VK_DESC_FOG_ONLY, tr.fogImage->descriptor_set );

	// The light volume, on the texture set the fog pass leaves empty. Bound
	// whenever it exists rather than only when the volumetric pipeline is
	// chosen: leaving a set unwritten does not leave it empty, it leaves
	// whatever the last draw put there, and that is a two-dimensional image in
	// a slot the shader may declare as a volume.
	if ( fogShader ) {
		vk_update_descriptor( VK_DESC_TEXTURE0, tr.lightGridImage->descriptor_set );
	}
	//vk_draw_geometry( DEPTH_RANGE_NORMAL, qtrue );

	// create draw item
	{
		DrawItem item = {};
		item.pipeline = pipeline;
		item.pipeline_layout = vk.pipeline_layout;
		item.depthRange = DEPTH_RANGE_NORMAL;
		item.polygonOffset = tess.shader->polygonOffset;
		item.identifier = 18;
		item.reset_uniform = qfalse;

		RB_AddDrawItemIndexBinding( item );
		RB_AddDrawItemVertexBinding( item );
		RB_AddDrawItemUniformBinding( item, backEnd.currentEntity );

		RB_AddDrawItem( backEndData->currentPass, item );
	}

#else
	const fog_t *fog;
	int			i;

	fog = tr.world->fogs + tess.fogNum;

	for (i = 0; i < tess.numVertexes; i++) {
		*(int*)&tess.svars.colors[0][i] = fog->colorInt;
	}

	RB_CalcFogTexCoords((float*)tess.svars.texcoords[0]);
	tess.svars.texcoordPtr[0] = tess.svars.texcoords[0];
	vk_bind(tr.fogImage);

	vk_bind_pipeline(pipeline);
	vk_bind_geometry(TESS_ST0 | TESS_RGBA0);
	vk_draw_geometry(DEPTH_RANGE_NORMAL, qtrue);
#endif
}

void vk_bind( image_t *image ) {
	if (!image) {
		vk_debug("vk_bind: NULL image\n");
		image = tr.defaultImage;
	}

	image->frameUsed = tr.frameCount;

	vk_update_descriptor( vk.ctmu + VK_DESC_TEXTURE_BASE, image->descriptor_set );
}

void R_BindAnimatedImage( const textureBundle_t *bundle ) {

	int64_t index;

	if ( bundle->isVideoMap ) {
		CIN_RunCinematic( bundle->videoMapHandle );
		CIN_UploadCinematic( bundle->videoMapHandle );
		return;
	}
	if ( bundle->isScreenMap ) {
		if ( !backEnd.screenMapDone ) {
			vk_bind( tr.blackImage );
		}
		else {

			vk_update_descriptor( vk.ctmu + VK_DESC_TEXTURE_BASE, vk.screenMap.color_descriptor );
		}
		return;
	}

	if ( ( r_fullbright->value || ( tr.refdef.rdflags & RDF_doFullbright ) ) && bundle->isLightmap )
	{
		vk_bind( tr.whiteImage );
		return;
	}

	if ( bundle->numImageAnimations <= 1 ) {
		vk_bind(bundle->image[0]);
		return;
	}

#ifdef RF_SETANIMINDEX
	if ( backEnd.currentEntity->e.renderfx & RF_SETANIMINDEX )
	{
		index = backEnd.currentEntity->e.skinNum;
	}
	else
#endif
	{
		// it is necessary to do this messy calc to make sure animations line up
		// exactly with waveforms of the same frequency
		index = Q_ftol( tess.shaderTime * bundle->imageAnimationSpeed * FUNCTABLE_SIZE );
		index >>= FUNCTABLE_SIZE2;

		if ( index < 0 ) {
			index = 0;	// may happen with shader time offsets
		}
	}

	if ( bundle->oneShotAnimMap )
	{
		if ( index >= bundle->numImageAnimations )
		{
			// stick on last frame
			index = bundle->numImageAnimations - 1;
		}
	}
	else
	{
		// loop
		index %= bundle->numImageAnimations;
	}

	vk_bind( bundle->image[index] );
}

void ComputeTexCoords( const int b, const textureBundle_t *bundle ) {
	int	i;
	int tm;
	vec2_t* src, * dst;

	if (!tess.numVertexes)
		return;

	src = dst = tess.svars.texcoords[b];

	//
	// generate the texture coordinates
	//
	switch (bundle->tcGen)
	{
	case TCGEN_IDENTITY:
		src = tess.texCoords00;
		break;
	case TCGEN_TEXTURE:
		src = tess.texCoords[0];
		break;
	case TCGEN_UV2:
		src = tess.texCoords[5];
		break;
	case TCGEN_LIGHTMAP:
		src = tess.texCoords[1];
		break;
	case TCGEN_LIGHTMAP1:
		src = tess.texCoords[2];
		break;
	case TCGEN_LIGHTMAP2:
		src = tess.texCoords[3];
		break;
	case TCGEN_LIGHTMAP3:
		src = tess.texCoords[4];
		break;
	case TCGEN_VECTOR:
		for (i = 0; i < tess.numVertexes; i++) {
			dst[i][0] = DotProduct(tess.xyz[i], bundle->tcGenVectors[0]);
			dst[i][1] = DotProduct(tess.xyz[i], bundle->tcGenVectors[1]);
		}
		break;
	case TCGEN_FOG:
		RB_CalcFogTexCoords((float*)dst);
		break;
	case TCGEN_ENVIRONMENT_MAPPED:
		RB_CalcEnvironmentTexCoords((float*)dst);
		break;
	//case TCGEN_ENVIRONMENT_MAPPED_FP:
	//	RB_CalcEnvironmentTexCoordsFP((float*)dst, bundle->isScreenMap);
	//	break;
	case TCGEN_BAD:
		return;
	}

	//
	// alter texture coordinates
	//
	for (tm = 0; tm < bundle->numTexMods; tm++) {
		switch (bundle->texMods[tm].type)
		{
		case TMOD_NONE:
			tm = TR_MAX_TEXMODS; // break out of for loop
			break;

		case TMOD_TURBULENT:
			RB_CalcTurbulentTexCoords(&bundle->texMods[tm].wave, (float*)src, (float*)dst);
			src = dst;
			break;

		case TMOD_ENTITY_TRANSLATE:
			RB_CalcScrollTexCoords(backEnd.currentEntity->e.shaderTexCoord, (float*)src, (float*)dst);
			src = dst;
			break;

		case TMOD_SCROLL:
			RB_CalcScrollTexCoords(bundle->texMods[tm].translate, (float*)src, (float*)dst);
			src = dst;
			break;

		case TMOD_SCALE:
			RB_CalcScaleTexCoords(bundle->texMods[tm].translate, (float*)src, (float*)dst);
			src = dst;
			break;

		case TMOD_STRETCH:
			RB_CalcStretchTexCoords(&bundle->texMods[tm].wave, (float*)src, (float*)dst);
			src = dst;
			break;

		case TMOD_TRANSFORM:
			RB_CalcTransformTexCoords(&bundle->texMods[tm], (float*)src, (float*)dst);
			src = dst;
			break;

		case TMOD_ROTATE:
			RB_CalcRotateTexCoords(bundle->texMods[tm].translate[0], (float*)src, (float*)dst);
			src = dst;
			break;

		default:
			Com_Error(ERR_DROP, "ERROR: unknown texmod '%d' in shader '%s'", bundle->texMods[tm].type, tess.shader->name);
			break;
		}
	}

	/*if (r_mergeLightmaps->integer && bundle->isLightmap && bundle->tcGen != TCGEN_LIGHTMAP) {
		// adjust texture coordinates to map on proper lightmap
		for (i = 0; i < tess.numVertexes; i++) {
			dst[i][0] = (src[i][0] * tr.lightmapScale[0]) + tess.shader->lightmapOffset[0];
			dst[i][1] = (src[i][1] * tr.lightmapScale[1]) + tess.shader->lightmapOffset[1];
		}
		src = dst;
	}*/

	tess.svars.texcoordPtr[b] = src;
}

static void vk_compute_tex_mods( const textureBundle_t *bundle, float *outMatrix, float *outOffTurb ) {
	int tm;
	float matrix[6], currentmatrix[6];

	matrix[0] = 1.0f; matrix[2] = 0.0f; matrix[4] = 0.0f;
	matrix[1] = 0.0f; matrix[3] = 1.0f; matrix[5] = 0.0f;

	currentmatrix[0] = 1.0f; currentmatrix[2] = 0.0f; currentmatrix[4] = 0.0f;
	currentmatrix[1] = 0.0f; currentmatrix[3] = 1.0f; currentmatrix[5] = 0.0f;

	outMatrix[0] = 1.0f; outMatrix[2] = 0.0f;
	outMatrix[1] = 0.0f; outMatrix[3] = 1.0f;

	outOffTurb[0] = 0.0f; outOffTurb[1] = 0.0f; outOffTurb[2] = 0.0f; outOffTurb[3] = 0.0f;

	for ( tm = 0; tm < bundle->numTexMods ; tm++ ) {
		switch ( bundle->texMods[tm].type )
		{
			
		case TMOD_NONE:
			tm = TR_MAX_TEXMODS;		// break out of for loop
			break;

		case TMOD_TURBULENT:
			RB_CalcTurbulentFactors(&bundle->texMods[tm].wave, &outOffTurb[2], &outOffTurb[3]);
			break;

		case TMOD_ENTITY_TRANSLATE:
			RB_CalcScrollTexMatrix( backEnd.currentEntity->e.shaderTexCoord, matrix );
			break;

		case TMOD_SCROLL:
			RB_CalcScrollTexMatrix( bundle->texMods[tm].translate, matrix );
			break;

		case TMOD_SCALE:
			RB_CalcScaleTexMatrix( bundle->texMods[tm].translate, matrix );
			break;
		
		case TMOD_STRETCH:
			RB_CalcStretchTexMatrix( &bundle->texMods[tm].wave,  matrix );
			break;

		case TMOD_TRANSFORM:
			RB_CalcTransformTexMatrix( &bundle->texMods[tm], matrix );
			break;

		case TMOD_ROTATE:
			RB_CalcRotateTexMatrix( bundle->texMods[tm].translate[0], matrix );
			break;

		default:
			Com_Error( ERR_DROP, "ERROR: unknown texmod '%d' in shader '%s'", bundle->texMods[tm].type, tess.shader->name );
			break;
		}

		switch ( bundle->texMods[tm].type )
		{	
		case TMOD_NONE:
		case TMOD_TURBULENT:
		default:
			break;

		case TMOD_ENTITY_TRANSLATE:
		case TMOD_SCROLL:
		case TMOD_SCALE:
		case TMOD_STRETCH:
		case TMOD_TRANSFORM:
		case TMOD_ROTATE:
			outMatrix[0] = matrix[0] * currentmatrix[0] + matrix[2] * currentmatrix[1];
			outMatrix[1] = matrix[1] * currentmatrix[0] + matrix[3] * currentmatrix[1];

			outMatrix[2] = matrix[0] * currentmatrix[2] + matrix[2] * currentmatrix[3];
			outMatrix[3] = matrix[1] * currentmatrix[2] + matrix[3] * currentmatrix[3];

			outOffTurb[0] = matrix[0] * currentmatrix[4] + matrix[2] * currentmatrix[5] + matrix[4];
			outOffTurb[1] = matrix[1] * currentmatrix[4] + matrix[3] * currentmatrix[5] + matrix[5];

			currentmatrix[0] = outMatrix[0];
			currentmatrix[1] = outMatrix[1];
			currentmatrix[2] = outMatrix[2];
			currentmatrix[3] = outMatrix[3];
			currentmatrix[4] = outOffTurb[0];
			currentmatrix[5] = outOffTurb[1];
			break;
		}
	}
}

// vk_set_attr_color used to sit here under "#if 0 // skip ghoul2 vbo glsl
// in_colors for now", copying tess.vertexColors into a vertex attribute for the
// Ghoul2 VBO path. It is gone, and it is not a thing to come back to: there is
// nothing to copy. Neither the Ghoul2 mesh nor MD3 carries a colour per vertex,
// which is exactly why gen_vert.tmpl declares no in_color0 under USE_VBO_MODEL
// and why CalcColor has to supply the missing factor itself. See RG-14 and the
// comment in shaders/glsl/common/color.glsl.
//
// AND IT TOOK THE #endif OF THE GUARD ABOVE IT WITH IT. The dead block opened
// with
//
//     #ifdef USE_VBO_GHOUL2
//     #if 0 // skip ghoul2 vbo glsl in_colors for now
//
// and the #endif twenty lines later closed the INNER one, so the #ifdef ran on
// to line 2911 and swallowed the three functions below - vk_compute_tex_coords,
// vk_compute_colors and vk_compute_deform. Their callers are not guarded at
// all: vk_bind_pipeline_shader calls all three behind a run-time
// "if ( tess.vbo_model )". So USE_VBO, which reads like a switch and turns
// USE_VBO_GHOUL2 off with it, cannot be turned off - the build loses the
// definitions and keeps the calls.
//
// The guard is removed rather than moved, because it was wrong in intent as
// well as in extent: this block is the uniform-driven shading path for EVERY
// VBO model, and USE_VBO_MDV would reach it with USE_VBO_GHOUL2 off. Whether
// this tree can build without USE_VBO at all is a separate question and has a
// backlog row of its own; what is fixed here is that the answer no longer
// depends on a stray #endif.

static void vk_compute_tex_coords( const textureBundle_t *bundle, vktcMod_t *tcMod, vktcGen_t *tcGen ) {
	vk_compute_tex_mods( bundle, tcMod->matrix, tcMod->offTurb ); 

	tcGen->type = bundle->tcGen;
	
	if ( bundle->tcGen == TCGEN_VECTOR )
	{
		VectorCopy( bundle->tcGenVectors[0], tcGen->vector0 );
		VectorCopy( bundle->tcGenVectors[1], tcGen->vector1 );
	}
}

static void vk_compute_colors( const int b, const shaderStage_t *pStage, int forceRGBGen ){	
	if ( backEnd.currentEntity->e.renderfx & RF_VOLUMETRIC ) 
		return;

	float *baseColor, *vertColor;

	int rgbGen = forceRGBGen;
	int alphaGen = pStage->bundle[b].alphaGen;

#ifdef RF_ALPHA_FADE
	if ( backEnd.currentEntity && ( backEnd.currentEntity->e.renderfx & RF_ALPHA_FADE ) &&
		 backEnd.currentEntity->e.shaderRGBA[3] < 255 ) {
		alphaGen = AGEN_ENTITY;
	}
#endif

	baseColor = (float*)uniform_global.bundle[b].baseColor;
	vertColor = (float*)uniform_global.bundle[b].vertColor;

	baseColor[0] = baseColor[1] = baseColor[2] = baseColor[3] = 1.0f;  	
   	vertColor[0] = vertColor[1] = vertColor[2] = vertColor[3] = 0.0f;

	if ( !forceRGBGen )
		rgbGen = pStage->bundle[b].rgbGen;

	switch ( rgbGen) {
		case CGEN_IDENTITY_LIGHTING: 
			baseColor[0] = baseColor[1] = baseColor[2] = tr.identityLight;
			break;
		case CGEN_EXACT_VERTEX:
			baseColor[0] = baseColor[1] = baseColor[2] = baseColor[3] = 0.0f;
			vertColor[0] = vertColor[1] = vertColor[2] = vertColor[3] = 1.0f;
			break;
		case CGEN_CONST:
			baseColor[0] = pStage->bundle[b].constantColor[0] / 255.0f;
			baseColor[1] = pStage->bundle[b].constantColor[1] / 255.0f;
			baseColor[2] = pStage->bundle[b].constantColor[2] / 255.0f;
			baseColor[3] = pStage->bundle[b].constantColor[3] / 255.0f;
			break;
		case CGEN_VERTEX:
			baseColor[0] = baseColor[1] = baseColor[2] = baseColor[3] = 0.0f;
			vertColor[0] = vertColor[1] = vertColor[2] = tr.identityLight;
			vertColor[3] = 1.0f;
			break;
		case CGEN_ONE_MINUS_VERTEX:
			baseColor[0] = baseColor[1] = baseColor[2] = tr.identityLight;
			vertColor[0] = vertColor[1] = vertColor[2] = -tr.identityLight;
			break;
		case CGEN_FOG:
			{
				fog_t *fog = tr.world->fogs + tess.fogNum;
				VectorCopy4(fog->color, baseColor);
			}
			break;
		case CGEN_WAVEFORM:
			baseColor[0] = baseColor[1] = baseColor[2] = RB_CalcWaveColorSingle( &pStage->bundle[b].rgbWave );
			break;
		case CGEN_ENTITY:
		case CGEN_LIGHTING_DIFFUSE_ENTITY:
			if ( backEnd.currentEntity )
			{
				baseColor[0] = ((unsigned char *)backEnd.currentEntity->e.shaderRGBA)[0] / 255.0f;
				baseColor[1] = ((unsigned char *)backEnd.currentEntity->e.shaderRGBA)[1] / 255.0f;
				baseColor[2] = ((unsigned char *)backEnd.currentEntity->e.shaderRGBA)[2] / 255.0f;
				baseColor[3] = ((unsigned char *)backEnd.currentEntity->e.shaderRGBA)[3] / 255.0f;

				//vertColor[0] = vertColor[1] = vertColor[2] = tr.identityLight;
				//vertColor[3] = 1.0f;

				if ( alphaGen == AGEN_IDENTITY && backEnd.currentEntity->e.shaderRGBA[3] == 255 )
					alphaGen = AGEN_SKIP;
			}
			break;
		case CGEN_ONE_MINUS_ENTITY:
			if ( backEnd.currentEntity )
			{
				baseColor[0] = 1.0f - ((unsigned char *)backEnd.currentEntity->e.shaderRGBA)[0] / 255.0f;
				baseColor[1] = 1.0f - ((unsigned char *)backEnd.currentEntity->e.shaderRGBA)[1] / 255.0f;
				baseColor[2] = 1.0f - ((unsigned char *)backEnd.currentEntity->e.shaderRGBA)[2] / 255.0f;
				baseColor[3] = 1.0f - ((unsigned char *)backEnd.currentEntity->e.shaderRGBA)[3] / 255.0f;
			}
			break;
		case CGEN_LIGHTMAPSTYLE:
			VectorScale4 (styleColors[pStage->lightmapStyle[b%2]], 1.0f / 255.0f, baseColor);
			break;
		case CGEN_IDENTITY:
		case CGEN_LIGHTING_DIFFUSE:
		case CGEN_BAD:
			break;
		default:
			break;
	}

	switch ( alphaGen ) {
		case AGEN_SKIP:
			break;
		case AGEN_CONST:
			if ( rgbGen != CGEN_CONST ) {
				baseColor[3] = pStage->bundle[b].constantColor[3] / 255.0f;
				vertColor[3] = 0.0f;
			}
			break;
		case AGEN_WAVEFORM:
			baseColor[3] = RB_CalcWaveAlphaSingle( &pStage->bundle[b].alphaWave );
			vertColor[3] = 0.0f;
			break;
		case AGEN_ENTITY:
			if ( backEnd.currentEntity )
				baseColor[3] = ((unsigned char *)backEnd.currentEntity->e.shaderRGBA)[3] / 255.0f;

			vertColor[3] = 0.0f;
			break;
		case AGEN_ONE_MINUS_ENTITY:
			if ( backEnd.currentEntity )
				baseColor[3] = 1.0f - ((unsigned char *)backEnd.currentEntity->e.shaderRGBA)[3] / 255.0f;

			vertColor[3] = 0.0f;
			break;
		case AGEN_VERTEX:
			if ( rgbGen != CGEN_VERTEX ) {
				baseColor[3] = 0.0f;
				vertColor[3] = 1.0f;			
			}
			break;
		case AGEN_ONE_MINUS_VERTEX:
			baseColor[3] = 1.0f;
			vertColor[3] = -1.0f;
			break;
		case AGEN_IDENTITY:
		case AGEN_LIGHTING_SPECULAR:
		case AGEN_PORTAL:
			// done entirely in vertex program
			baseColor[3] = 1.0f;
			vertColor[3] = 0.0f;
			break;
		default:
			break;
	}

	if ( backEnd.currentEntity && backEnd.currentEntity->e.renderfx & RF_FORCE_ENT_ALPHA ) {
		baseColor[3] = backEnd.currentEntity->e.shaderRGBA[3] / 255.0f; 
		vertColor[3] = 0.0f;
	}

	// Do not multiply by (1 << tr.overbrightBits) here: tonemap/gamma already
	// applies screen-wide overbright, matching the CPU ComputeColors path.

	uniform_global.bundle[b].rgbGen = (uint32_t)rgbGen;
	uniform_global.bundle[b].alphaGen = (uint32_t)alphaGen;

	if ( alphaGen == AGEN_PORTAL )
		uniform_global.portalRange = tess.shader->portalRange;
}

static void vk_compute_deform( void ) {
	int		type = DEFORM_NONE;
	int		waveFunc = GF_NONE;
	vkDeform_t	*info;

	info = &uniform_global.deform;

	Com_Memset( info + 0, 0, sizeof(float) * 12 );

	if ( backEnd.currentEntity->e.renderfx & RF_DISINTEGRATE2 ) {
		info->type = (float)DEFORM_DISINTEGRATION;
		return;
	}

	if ( tess.shader->numDeforms && !ShaderRequiresCPUDeforms( tess.shader ) ) {
		// only support the first one
		deformStage_t *ds = tess.shader->deforms[ 0 ];

		switch ( ds->deformation ) {
			case DEFORM_WAVE:
				type = DEFORM_WAVE;
				waveFunc = ds->deformationWave.func;

				info->base = ds->deformationWave.base;
				info->amplitude = ds->deformationWave.amplitude;
				info->phase = ds->deformationWave.phase;
				info->frequency = ds->deformationWave.frequency;
				info->vector[0] = ds->deformationSpread;
				info->vector[1] = 0.0f;
				info->vector[2] = 0.0f;
				break;
			case DEFORM_BULGE:
				type = DEFORM_BULGE;

				info->base = 0.0f;
				info->amplitude = ds->bulgeHeight; // amplitude
				info->phase = ds->bulgeWidth;  // phase
				info->frequency = ds->bulgeSpeed;  // frequency
				info->vector[0] = 0.0f;
				info->vector[1] = 0.0f;
				info->vector[2] = 0.0f;

				if ( ds->bulgeSpeed == 0.0f && ds->bulgeWidth == 0.0f )
					type = DEFORM_BULGE_UNIFORM;

				break;
			case DEFORM_MOVE:
				type = DEFORM_MOVE;
				waveFunc = ds->deformationWave.func;

				info->base = ds->deformationWave.base;
				info->amplitude = ds->deformationWave.amplitude;
				info->phase = ds->deformationWave.phase;
				info->frequency = ds->deformationWave.frequency;
				info->vector[0] = ds->moveVector[0];
				info->vector[1] = ds->moveVector[1];
				info->vector[2] = ds->moveVector[2];
				break;
			case DEFORM_NORMALS:
				type = DEFORM_NORMALS;

				info->base = 0.0f;
				info->amplitude = ds->deformationWave.amplitude; // amplitude
				info->phase = 0.0f;  // phase
				info->frequency = ds->deformationWave.frequency;  // frequency
				info->vector[0] = 0.0f;
				info->vector[1] = 0.0f;
				info->vector[2] = 0.0f;
				break;
			default:
				break;
		}
	}

	if ( type != DEFORM_NONE ) {
		info->time = tess.shaderTime;
		info->type = type;
		info->func = waveFunc;	
	}
}

static void vk_compute_disintegration( int *forceRGBGen )
{
	vkDisintegration_t	*info;

	if ( backEnd.currentEntity->e.renderfx & RF_DISINTEGRATE1 )
		*forceRGBGen = (int)CGEN_DISINTEGRATION_1;
	else
		*forceRGBGen = (int)CGEN_DISINTEGRATION_2;

	info = &uniform_global.disintegration;

	info->origin[0] = backEnd.currentEntity->e.oldorigin[0];
	info->origin[1] = backEnd.currentEntity->e.oldorigin[1];
	info->origin[2] = backEnd.currentEntity->e.oldorigin[2];
	info->threshold = ( backEnd.refdef.time - backEnd.currentEntity->e.endTime ) * 0.045f;
	info->threshold *= info->threshold;
}

#ifdef USE_PMLIGHT
void vk_lighting_pass( void )
{
	static uint32_t uniform_offset;
	static int fog_stage;
	uint32_t pipeline;
	const shaderStage_t *pStage;
	cullType_t cull;
	int abs_light;

	if (tess.shader->lightingStage < 0)
		return;

	pStage = tess.xstages[tess.shader->lightingStage];

	// we may need to update programs for fog transitions
	if (tess.dlightUpdateParams) {
		vk_set_fog_params(&uniform, &fog_stage);
		vk_set_light_params(&uniform, tess.light);
		vk_set_shadow_params(&uniform, tess.light);

		uniform_offset = vk_push_uniform(&uniform);

		tess.dlightUpdateParams = qfalse;
	}

	if (uniform_offset == ~0)
		return; // no space left...

	cull = tess.shader->cullType;
	if (backEnd.viewParms.portalView == PV_MIRROR) {
		switch (cull) {
		case CT_FRONT_SIDED: cull = CT_BACK_SIDED; break;
		case CT_BACK_SIDED: cull = CT_FRONT_SIDED; break;
		default: break;
		}
	}

	abs_light = /* (pStage->stateBits & GLS_ATEST_BITS) && */ (cull == CT_TWO_SIDED) ? 1 : 0;

	if (fog_stage)
		vk_update_descriptor( VK_DESC_FOG_DLIGHT, tr.fogImage->descriptor_set );

	// Every time, not only when the map is being sampled. light_frag declares
	// the sampler unconditionally, so every variant STATICALLY USES this set and
	// a draw that leaves it unbound is undefined behaviour the validation layer
	// names and lavapipe crashes on. The white image stands in when there is no
	// map; nothing reads it, because shadowParams says so.
	vk_update_descriptor( VK_DESC_TEXTURE2,
		( vk.shadowMapActive && vk.shadowMap.descriptor != VK_NULL_HANDLE )
			? vk.shadowMap.descriptor : tr.whiteImage->descriptor_set );

	if (tess.light->linear)
		pipeline = vk.std_pipeline.dlight1_pipelines_x[cull][tess.shader->polygonOffset][fog_stage][abs_light];
	else
		pipeline = vk.std_pipeline.dlight_pipelines_x[cull][tess.shader->polygonOffset][fog_stage][abs_light];

	vk_select_texture(0);
	R_BindAnimatedImage(&pStage->bundle[tess.shader->lightingBundle]);

#ifdef USE_VBO
	if ( tess.vbo_dfw_world == nullptr )
#endif
	{
		ComputeTexCoords(tess.shader->lightingBundle, &pStage->bundle[tess.shader->lightingBundle]);
	}
	
	vk_bind_pipeline(pipeline);
	vk_bind_index();
	vk_bind_lighting( tess.shader->lightingStage, tess.shader->lightingBundle );
	vk_bind_geometry_buffer();
	vk_draw_geometry( tess.depthRange, qtrue );
}
#endif // USE_PMLIGHT

void ForceAlpha(unsigned char *dstColors, int TR_ForceEntAlpha)
{
	int	i;

	dstColors += 3;

	for ( i = 0; i < tess.numVertexes; i++, dstColors += 4 )
	{
		*dstColors = TR_ForceEntAlpha;
	}
}

static int compare_cmds(const void *a, const void *b)
{
    const vk_ss_group_cmd_t *cmd_a = (const vk_ss_group_cmd_t *)a;
    const vk_ss_group_cmd_t *cmd_b = (const vk_ss_group_cmd_t *)b;

    return cmd_a->firstInstance - cmd_b->firstInstance;
}

void vk_merge_surface_sprite_commands(vk_ss_group_t *group)
{
    // sort by firstInstance
    qsort(group->cmd, group->num_commands, sizeof(vk_ss_group_cmd_t), compare_cmds);

    int write = 0;

    for ( int read = 1; read < group->num_commands; read++ ) 
	{
        vk_ss_group_cmd_t *a = &group->cmd[write];
        vk_ss_group_cmd_t *b = &group->cmd[read];

        int a_start = a->firstInstance;
        int a_end   = a->firstInstance + a->numInstances;

        int b_start = b->firstInstance;
        int b_end   = b->firstInstance + b->numInstances;
		
		// merge b into a when adjacent
        if ( b_start <= a_end ) 
		{ 
			a->firstInstance = MIN( b_start, a_start );
			a->numInstances = MAX( b_end, a_end ) - a->firstInstance;
        }
		else 
		{ 
            if ( ++write != read )
                group->cmd[write] = *b;
        }
    }

    group->num_commands = write + 1;
}

#ifdef USE_VBO_SS
void RB_SurfaceSpritesVBO( srfSprites_t *surf )
{
	if ( !r_surfaceSprites->integer )
		return;

	if ( backEnd.depthPrepass || backEnd.isGlowPass || backEnd.refractionFill ||
		 ( backEnd.refdef.rdflags & RDF_SKYBOXPORTAL ) )
		return;

	if ( !tr.ss.groups_count )
		return;

	RB_EndSurface();

	int current_ent = -1;
	uint32_t i, j;
	float push_constants[16] = { 0 };

	for ( i = 0; i < tr.ss.groups_count; i++ )
	{
		vk_ss_group_t *group = &tr.ss.groups[i];

		if ( !group->num_commands )
			continue;

		tess.shader = group->def.shader;
		shaderStage_t *firstStage = tess.shader->stages[0];	
		static int fog_stage;

		tess.surfType = SF_SPRITES;
		tess.vbo_model = tr.vbos[SS_UNPACK_VBO(group->def.surf_bits)];
		tess.fogNum = SS_UNPACK_FOG(group->def.surf_bits);

		vk_set_fog_params( &uniform, &fog_stage );
		
		DrawItem item = { 0 };

		if ( backEnd.viewParms.portalView == PV_MIRROR ) {
			item.pipeline = firstStage->vk_mirror_pipeline[fog_stage];
		}
		else {
			item.pipeline = firstStage->vk_pipeline[fog_stage];
		}
		item.pipeline_layout = vk.pipeline_layout_surface_sprite;

		vk_select_texture(0);
		R_BindAnimatedImage( &firstStage->bundle[0] );
		vk_bind_geometry( TESS_XYZ | TESS_NNN | TESS_RGBA0 | TESS_RGBA1 );
		RB_AddDrawItemVertexBinding( item );

		const int entity_num = (int)SS_UNPACK_ENT(group->def.surf_bits);

		if ( entity_num != current_ent )
		{
			current_ent = entity_num;

			if ( entity_num == REFENTITYNUM_WORLD )
			{
				get_mvp_transform( push_constants );
			}
			else 
			{
				orientationr_t ori;
				trRefEntity_t *ent = &tr.refdef.entities[entity_num];
	
				R_RotateForEntity( ent, &backEnd.viewParms, &ori );

				const float* p = backEnd.viewParms.projectionMatrix;
				float proj[16];
				Com_Memcpy(proj, p, 64);
				proj[5] = -p[5];

				myGlMultMatrix( ori.modelViewMatrix, proj, push_constants );
			}
		}
		Com_Memcpy( item.mvp, push_constants, sizeof(float)*16);

		item.depthRange = DEPTH_RANGE_NORMAL;
		item.polygonOffset = qfalse;
		item.identifier = 25;

		item.descriptor_set.offset[0] = vk_push_uniform(&uniform);
		item.descriptor_set.offset[1] = vk.cmd->camera_ubo_offset;
		item.descriptor_set.offset[2] = vk.cmd->light_ubo_offset;
		item.descriptor_set.offset[3] = 0; // entity
		item.descriptor_set.offset[4] = 0; // bones
		item.descriptor_set.offset[5] = vk.cmd->fogs_ubo_offset;
		item.descriptor_set.offset[6] = 0; // global (drawcall)
		item.descriptor_set.offset[7] = SS_UNPACK_SSBO_OFFSET(group->def.ssbo_bits);

		item.descriptor_set.current[0] = vk.cmd->uniform_descriptor;
		item.descriptor_set.current[1] = vk.surface_sprites_ssbo[SS_UNPACK_SSBO_INDEX(group->def.ssbo_bits)].descriptor;
		item.descriptor_set.current[2] = vk.cmd->descriptor_set.current[VK_DESC_TEXTURE0];
		item.descriptor_set.current[3] = fog_stage ? tr.fogImage->descriptor_set : VK_NULL_HANDLE;

		uint32_t set_count = fog_stage ? 4: 3;
		item.descriptor_set.start = 0;
		item.descriptor_set.end = (set_count - 1);

		item.ibo = tr.ss.ibo;
		item.indexedIndirect = qtrue;		// change type
		item.draw.params.indexedIndirect.numDraws = group->num_commands;

		// ~sunny, this worth cpu cycles? 
		// eg. t2_dpred issues alot of tiny ss drawsurfs
		if ( group->num_commands > 10 && r_surfaceSprites->integer == 2 ) 
			vk_merge_surface_sprite_commands( group ); 

		VkDrawIndexedIndirectCommand *cmd = vk_reserve_draw_indexed_indirect( group->num_commands, &item.draw.params.indexedIndirect.offset );

		if ( !cmd )
			break;

		for ( j = 0; j < group->num_commands; j++ )
		{
			const vk_ss_group_cmd_t* group_cmd = &group->cmd[j];

			cmd[j].indexCount		= 6;
			cmd[j].instanceCount	= group_cmd->numInstances;
			cmd[j].firstIndex		= 0;
			cmd[j].vertexOffset		= 0;
			cmd[j].firstInstance	= group_cmd->firstInstance;
		}

		RB_AddDrawItem( backEndData->currentPass, item );
	}

	tess.numVertexes = 0;
	tess.numIndexes = 0;
	tess.multiDrawPrimitives = 0;

	tess.vbo_dfw_world = nullptr;
	tess.vbo_model = nullptr;
	tess.ibo_model = nullptr;

	vk_clear_descriptor_cache();

	if ( backEnd.viewParms.portalView == PV_NONE && !( backEnd.refdef.rdflags & RDF_SKYBOXPORTAL ) )
		tr.ss.groups_count = 0;
}
#endif

void RB_AddDrawItemUniformBinding( DrawItem &item, const trRefEntity_t *refEntity ) 
{
	uint32_t i;

	// fog or env will have this slot bound
	if ( item.reset_uniform ) 
	{
		vk_reset_descriptor( VK_DESC_UNIFORM );	// to set start/end
		vk_update_descriptor( VK_DESC_UNIFORM, vk.cmd->uniform_descriptor );
		vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM] = 0;
	}

	const uint32_t cap = (uint32_t)vk.geometry_buffer_size;
	vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_MAIN_BINDING] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_MAIN_BINDING], cap );
	vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_CAMERA_BINDING] = DF3_SanitizeDynamicOffset( vk.cmd->camera_ubo_offset, cap );
	vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_LIGHT_BINDING] = DF3_SanitizeDynamicOffset( vk.cmd->light_ubo_offset, cap );
	vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_FOGS_BINDING] = DF3_SanitizeDynamicOffset( vk.cmd->fogs_ubo_offset, cap );
	vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_GLOBAL_BINDING] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_GLOBAL_BINDING], cap );

	if ( backEnd.currentEntity ) 
	{
		if ( backEnd.currentEntity == &backEnd.entity2D ) 
		{
			vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_ENTITY_BINDING] = DF3_SanitizeDynamicOffset( vk.cmd->entity_ubo_offset[REFENTITYNUM_WORLD], cap );
			vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_BONES_BINDING] = 0;
		}
		else if ( backEnd.currentEntity == &tr.worldEntity ) 
		{
			vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_ENTITY_BINDING] = DF3_SanitizeDynamicOffset( vk.cmd->entity_ubo_offset[REFENTITYNUM_WORLD], cap );
			vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_BONES_BINDING] = 0;
		}
		else 
		{
			const int refEntityNum = backEnd.currentEntity - backEnd.refdef.entities;

			vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_ENTITY_BINDING] = DF3_SanitizeDynamicOffset( vk.cmd->entity_ubo_offset[refEntityNum], cap );
			vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_BONES_BINDING] = DF3_SanitizeDynamicOffset( vk.cmd->bones_ubo_offset, cap );
		}
	}

	// Ensure set 0 and set 1 (VK_DESC_TEXTURE0) always hold valid handles on
	// every recorded item so no pipeline statically using set 1 can ever draw
	// against an unbound or null slot (FIX-22).
	if ( vk.cmd->descriptor_set.current[VK_DESC_UNIFORM] == VK_NULL_HANDLE ) {
		vk_update_descriptor( VK_DESC_UNIFORM, vk.cmd->uniform_descriptor );
	}
	if ( VK_DESC_TEXTURE0 < (int)vk.descriptorSetCount &&
			vk.cmd->descriptor_set.current[VK_DESC_TEXTURE0] == VK_NULL_HANDLE &&
			tr.whiteImage != NULL ) {
		vk_update_descriptor( VK_DESC_TEXTURE0, tr.whiteImage->descriptor_set );
	}
		
	{
		// fill NULL descriptor gaps inclusively
		if ( vk.cmd->descriptor_set.start != ~0U )
		{
			for ( i = vk.cmd->descriptor_set.start; i <= vk.cmd->descriptor_set.end && i < vk.descriptorSetCount; i++ ) {
				if ( vk.cmd->descriptor_set.current[i] == VK_NULL_HANDLE ) {
					vk.cmd->descriptor_set.current[i] = ( i == VK_DESC_UNIFORM )
						? vk.cmd->uniform_descriptor
						: tr.whiteImage->descriptor_set;
				}
			}
		}

		Com_Memcpy( &item.descriptor_set, &vk.cmd->descriptor_set, sizeof(vk.cmd->descriptor_set));

#ifdef USE_VK_PBR
		// The pushed set travels with the item, because the item is executed
		// after every other item has been recorded and vk.cmd holds whatever
		// the LAST of them set. Copying it here is what makes each mesh get its
		// own normal and physical maps rather than the final mesh's.
		Com_Memcpy( item.pbr_source, vk.cmd->pbr_source, sizeof(item.pbr_source) );
		Com_Memcpy( item.pbr_raw, vk.cmd->pbr_raw, sizeof(item.pbr_raw) );
		Com_Memcpy( item.pbr_raw_set, vk.cmd->pbr_raw_set, sizeof(item.pbr_raw_set) );

		item.pbr_used = qfalse;
		for ( i = 0; i < VK_DESC_PBR_BINDING_COUNT; i++ ) {
			if ( vk.cmd->pbr_source[i] != NULL || vk.cmd->pbr_raw_set[i] ) {
				item.pbr_used = qtrue;
				break;
			}
		}
#endif
	}

	vk.cmd->descriptor_set.end = 0;
	vk.cmd->descriptor_set.start = ~0U;
}

void RB_AddDrawItemVertexBinding( DrawItem &item ) 
{
	// only set appropiate data please, fix this. acceptable for now
	const pushConst *constants = vk_get_push_constant();
	Com_Memcpy( item.mvp, constants->mvp, sizeof(float)*16);

	Com_Memcpy( &item.shade_buffers, shade_bufs, sizeof(shade_bufs));

	if ( tess.vbo_dfw_world || tess.vbo_model )
		Com_Memcpy( &item.shade_offset, &vk.cmd->vbo_offset, sizeof(vk.cmd->vbo_offset));
	else
		Com_Memcpy( &item.shade_offset, &vk.cmd->buf_offset, sizeof(vk.cmd->buf_offset));

	item.bind_base = bind_base;
	item.bind_count = bind_count;
}

//static std::vector<VkDrawIndexedIndirectCommand> indirectCommands;

void RB_AddDrawItemIndexBinding( DrawItem &item ) 
{
	// static model or direct .dfw world VBO/IBO (MDL-14 / WLD-08)
	if ( tess.vbo_model || tess.vbo_dfw_world ) 
	{
		item.ibo = tess.ibo_model;

		if ( tess.multiDrawPrimitives ) 
		{
			// draw indexed indirect
			if ( tess.multiDrawPrimitives > 1 ) 
			{
				int i;
				size_t *index;

				item.indexedIndirect = qtrue;		// change type
				item.draw.params.indexedIndirect.numDraws = tess.multiDrawPrimitives;

				VkDrawIndexedIndirectCommand *cmd = vk_reserve_draw_indexed_indirect( tess.multiDrawPrimitives, &item.draw.params.indexedIndirect.offset );
				if ( !cmd ) {
					item.indexedIndirect = qfalse;
					item.draw.params.indexed.num_indexes = 0;
					return;
				}

				for ( i = 0; i < tess.multiDrawPrimitives; i++ ) 
				{
					index = (size_t*)tess.multiDrawFirstIndex + i;

					cmd[i].indexCount		= tess.multiDrawNumIndexes[i];
					cmd[i].instanceCount	= 1;
					cmd[i].firstIndex		= (uint32_t)(*index);
					cmd[i].vertexOffset		= 0;
					cmd[i].firstInstance	= 0;
				}

				return;
			}

			// draw regular indexed
			item.indexed = qtrue;
			item.draw.params.indexed.num_indexes = tess.multiDrawNumIndexes[0];
			item.draw.params.indexed.index_offset = (glIndex_t)(size_t)(tess.multiDrawFirstIndex[0]) * sizeof(uint32_t);
		}
	}

	else 
	{
		uint32_t offset	= vk_tess_index( tess.numIndexes, tess.indexes );

		if ( offset != ~0U ) {
			item.indexed = qtrue;
			item.draw.params.indexed.index_offset = offset;
			item.draw.params.indexed.num_indexes = tess.numIndexes;

			return;
		}

		// overflowed
		item.draw.params.indexed.num_indexes = 0;
	}
}

void RB_StageIteratorGeneric( void )
{
	const shaderStage_t		*pStage;
	Vk_Pipeline_Def			def;
	uint32_t				stage = 0;
	uint32_t				pipeline;
	int						tess_flags, i;
	int						fog_stage = 0;
	qboolean				fogCollapse;
	qboolean				is_ghoul2_vbo;
	qboolean				is_mdv_vbo;

	is_ghoul2_vbo = qfalse;
	is_mdv_vbo = qfalse;

	// A surface that does not own the depth of the pixels it covers is not in
	// the pre-pass at all. Decided once, when the shader was finished; see
	// ComputeDepthPrepass.
	if ( backEnd.depthPrepass && tess.shader->depthPrepass == DEPTHPREPASS_SKIP ) {
		return;
	}

	if ( tess.vbo_model ) {
		is_ghoul2_vbo = tess.vbo_model_skinned;
		is_mdv_vbo = tess.vbo_model_skinned ? qfalse : qtrue;
		vk.cmd->bones_ubo_offset = tess.vbo_model_skinned ? tess.vbo_model_bones_offset : 0u;
	}

#ifdef USE_VBO
	if ( !tess.vbo_model && !tess.vbo_dfw_world )
#endif
	{
		RB_DeformTessGeometry();
	}

#ifdef USE_PMLIGHT
	if ( tess.dlightPass ) {
		vk_lighting_pass();
		return;
	}
#endif

	if ( !tess.vbo_model && !tess.vbo_dfw_world ) {
		vk_bind_index();
	}

	tess_flags = tess.shader->tessFlags;

	fogCollapse = qfalse;

#ifdef USE_FOG_COLLAPSE
	// Fog is colour. It neither moves a vertex nor decides whether one is there,
	// so in the pre-pass it would only cost a second set of pipelines that draw
	// the same depth.
	if ( !backEnd.depthPrepass &&
		tess.fogNum && tess.shader->fogPass && tess.shader->fogCollapse && r_drawfog->value >= 2 ) {
		vk_set_fog_params( &uniform, &fog_stage );

		fogCollapse = qtrue;
	}
#endif

	Com_Memset( &uniform_global, 0, sizeof(uniform_global) );
	
	if ( backEnd.currentEntity != &tr.worldEntity ) 
		vk_compute_deform();

	// Liquid surfaces. Decided per draw rather than at shader load, so that
	// r_liquids turns the new path off inside a running frame and the two can be
	// photographed against each other without a map reload.
	//
	// Not in the glow or refraction sweeps or the depth pre-pass: those walk the
	// same list again for their own reasons and none of them wants the water.
	//
	// And only in a view that made its own copy of the colour. One that did
	// not - a cube map face, the screen map, a view without the depth break -
	// would read what that memory holds now, and since RG-04 it shares it
	// with the bloom and the tone map: not an older picture but none at all.
	// Such a view draws the material the surface carries, as r_liquids 0 does.
	const qboolean liquidPass =
		( tess.shader->liquidType != LIQUID_NONE && r_liquids->integer
			&& !backEnd.isGlowPass && !backEnd.refractionFill
			&& !backEnd.depthPrepass
			&& backEnd.sceneColorReady ) ? qtrue : qfalse;

	for ( stage = 0; stage < MAX_SHADER_STAGES; stage++ )
	{
		int			forceRGBGen = 0;
		qboolean	is_refraction = qfalse;
		qboolean	is_liquid = qfalse;

		pStage = tess.xstages[stage];

		if ( !pStage || !pStage->active )
			break;

#ifdef USE_VBO
		tess.dfw_vbo_stage = (int)stage;
#endif

		// we check for surfacesprites AFTER drawing everything else
		if ( pStage->ss && pStage->ss->type )
			continue;

		// A LIQUID IS ONE PASS, and every other stage of the material is
		// dropped rather than drawn over it.
		//
		// This was the defect that made the finished water invisible on every
		// retail map: the path ran on stage zero and the material's remaining
		// stages then drew the old water on top of the new one. Forty-two of
		// Academy's fifty-five liquid materials have more than one stage, and on
		// several of them stage zero is not even the water - see FindLiquidStage
		// for the counts and for textures/common/water2_water written out.
		if ( liquidPass && stage != tess.shader->liquidStage ) {
			continue;
		}

		// vertexLightmap isnt used rn
		if ( stage && r_lightmap->integer && !( pStage->bundle[0].isLightmap || pStage->bundle[1].isLightmap || pStage->bundle[0].vertexLightmap ) )
			break;

		if ( backEnd.currentEntity ) {
			assert( backEnd.currentEntity->e.renderfx >= 0 );

			if ( ( is_ghoul2_vbo || is_mdv_vbo ) && backEnd.currentEntity->e.renderfx & ( RF_DISINTEGRATE1 | RF_DISINTEGRATE2 ) )
				vk_compute_disintegration( &forceRGBGen );

			//want to use RGBGen from ent
			else if ( backEnd.currentEntity->e.renderfx & RF_RGB_TINT )
				forceRGBGen = CGEN_ENTITY;
		}

		tess_flags |= pStage->tessFlags;

		// refraction
		//
		// Only when there IS a refraction pass. The pipeline this leads to
		// samples vk.refraction_extract_image, and with r_refraction off that
		// image and its descriptor were never created - so a surface that
		// reached here anyway was drawn with a descriptor set that does not
		// exist. Measured the first time the personal shield ran at
		// r_refraction 0: 792 VUID-vkCmdDrawIndexed-None-08600 and as many
		// VUID-vkCmdBindDescriptorSets-pDescriptorSets-06563 in one run.
		//
		// Off, the surface is an ordinary one and draws with the material it
		// carries, which is what the flag meant before there was a
		// screen-space pass to send it to.
#ifdef RF_DISTORTION
		if ( vk.refractionActive &&
			( tess.shader->useDistortion == qtrue || backEnd.currentEntity->e.renderfx & RF_DISTORTION ) )
#else
		if ( vk.refractionActive && tess.shader->useDistortion == qtrue )
#endif
		{
			is_refraction = qtrue;
		}

		if ( liquidPass ) {
			is_liquid = qtrue;

			// The two bands of the wave field, which the liquid shader reads
			// instead of computing a sum of sines. Bound here rather than in the
			// bundle loop below because they are not the material's textures -
			// every liquid in the game uses these two, whatever it is made of.
			vk_update_descriptor( VK_DESC_TEXTURE1,
				tr.waterSwellImage->descriptor_set );
			vk_update_descriptor( VK_DESC_TEXTURE2,
				tr.waterRippleImage->descriptor_set );
		}

		for ( i = 0; i < pStage->numTexBundles; i++ ) {
			if ( pStage->bundle[i].image[0] != NULL )  {
				vk_select_texture( i );

				if ( backEnd.isGlowPass ) 
				{
					// use blackimage for non glow bundles during a glowPass
					if ( !pStage->bundle[i].glow ) 
					{
						vk_bind( tr.blackImage );
						if ( tess.vbo_model ) {
							uniform_global.bundle[i].baseColor[0] = 1.0f;
							uniform_global.bundle[i].baseColor[1] = 1.0f;
							uniform_global.bundle[i].baseColor[2] = 1.0f;
							uniform_global.bundle[i].baseColor[3] = 1.0f;
							uniform_global.bundle[i].vertColor[0] = 0.0f;
							uniform_global.bundle[i].vertColor[1] = 0.0f;
							uniform_global.bundle[i].vertColor[2] = 0.0f;
							uniform_global.bundle[i].vertColor[3] = 0.0f;
						} else if ( !tess.vbo_dfw_world ) {
							Com_Memset( tess.svars.colors[i], 0xff, tess.numVertexes * 4 );
						}
						continue;
					}

					// edge case: ensure tessflags bits are set, could be optimized out if equalTC or equalRGB in
					// tr_shader: try to avoid redundant per-stage computations.
					// could result in stale tc or rgb data.
					if ( stage && !tess.xstages[stage -1]->bundle[i].glow && !(tess_flags & TESS_ENV) )
						tess_flags |= TESS_RGBA0 | TESS_ST0;
				}

				R_BindAnimatedImage( &pStage->bundle[i] );

				if ( tess.vbo_model ) {
					vk_compute_colors( i, pStage, forceRGBGen );

					if ( is_refraction && i >= 1 )
						continue;

					vk_compute_tex_coords( &pStage->bundle[i], &uniform_global.bundle[i].tcMod, &uniform_global.bundle[i].tcGen );
					uniform_global.bundle[i].numTexMods = pStage->bundle[i].numTexMods;

					continue;
				}

				if ( tess.vbo_dfw_world ) {
					continue;
				}

				if ( tess_flags & (TESS_ST0 << i) )
					ComputeTexCoords(i, &pStage->bundle[i]);

				if ( (tess_flags & (TESS_RGBA0 << i)) || forceRGBGen )
					ComputeColors( i, tess.svars.colors[i], pStage, forceRGBGen );
			}
		}
	
		// reject this stage if it's not a glow stage but we are doing a glow pass.
		if ( backEnd.isGlowPass && !pStage->glow )
			continue;

		vk_select_texture( 0 );

		if ( r_lightmap->integer && pStage->bundle[1].isLightmap ) {
			//vk_select_texture(0);
			vk_bind( tr.whiteImage ); // replace diffuse texture with a white one thus effectively render only lightmap
		}

		if ( backEnd.viewParms.portalView == PV_MIRROR ) {
			pipeline = pStage->vk_mirror_pipeline[fog_stage];
		}
		else {
			pipeline = pStage->vk_pipeline[fog_stage];
		}

		Com_Memset( &def, 0, sizeof(Vk_Pipeline_Def) );

		// for 2D flipped images
		if ( backEnd.projection2D ) {
			if ( !pStage->vk_2d_pipeline ) {
				vk_get_pipeline_def(pStage->vk_pipeline[0], &def);

				// use an excisting pipeline with the same def or create a new one.
				def.face_culling = CT_TWO_SIDED;
				def.vk_light_flags = 0;
				tess.xstages[stage]->vk_2d_pipeline = vk_find_pipeline_ext(0, &def, qfalse);
			}

			pipeline = pStage->vk_2d_pipeline;
		}
		else if ( backEnd.currentEntity ) {
			if ( backEnd.viewParms.portalView == PV_MIRROR )
				vk_get_pipeline_def(pStage->vk_mirror_pipeline[fog_stage], &def);
			else{
				vk_get_pipeline_def(pStage->vk_pipeline[fog_stage], &def);
			}
			// we want to be able to rip a hole in the thing being disintegrated,
			// and by doing the depth-testing it avoids some kinds of artefacts, but will probably introduce others?
			if ( backEnd.currentEntity->e.renderfx & RF_DISINTEGRATE1 )
				def.state_bits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHMASK_TRUE | GLS_ATEST_GE_C0;

#ifdef RF_ALPHA_FADE
			// Single-player: fade the model out using the entity alpha,
			// whatever blend the shader asked for. Only while it is actually
			// translucent - at full alpha the shader's own blend is correct and
			// swapping it would cost a pipeline for nothing. The surfaces are
			// already sorted last by the post-render bit in the sort key, which
			// is what makes fading over the scene behind them work.
			if ( ( backEnd.currentEntity->e.renderfx & RF_ALPHA_FADE ) &&
				backEnd.currentEntity->e.shaderRGBA[3] < 255 )
			{
				def.state_bits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
			}
#endif

			// only force blend on the internal distortion shader
			if ( tess.shader == tr.distortionShader )
				def.state_bits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA | GLS_DEPTHMASK_TRUE;
			
			//want to use RGBGen from ent
			// "forceRGBGen override" requires +cl glsl shader, substitute if identity shader is set.
			if ( forceRGBGen && !(tess_flags & TESS_RGBA0) )
			{
				tess_flags |= TESS_RGBA0;
				def.shader_type = !pStage->mtEnv ? TYPE_SINGLE_TEXTURE : 
					( pStage->mtEnv3 ? TYPE_MULTI_TEXTURE_ADD3 : TYPE_MULTI_TEXTURE_ADD2);
			}

			// liquid (VOL-23: force alpha-composite blend because liquid_frag.tmpl
			// already samples scene_color_texture and composites behind + reflection;
			// inheriting legacy Q3 `blend one src_alpha` / `one one` caused double-add
			// "glowing hologram" water).
			if ( is_liquid )
			{
				def.shader_type = TYPE_LIQUID;
				def.state_bits = ( def.state_bits & ~( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS | GLS_DEPTHMASK_TRUE ) )
					| GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
				tess_flags |= TESS_NNN;
			}

			// refraction
			if ( is_refraction ) 
			{
				def.shader_type = TYPE_REFRACTION;
				def.face_culling = CT_TWO_SIDED;
				tess_flags |= TESS_NNN;

				if ( tess.shader->hasGlassParams ) {
					// PBR-60: physical glass composites refracted scene + Fresnel IBL
					// internally and outputs alpha = 1.0 (no double-blend with background).
					def.state_bits = ( def.state_bits & ~( GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS | GLS_DEPTHMASK_TRUE ) )
						| GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
				}
				// The client's inverse blend. It was written for the alternate
				// saber trail, and it is the one thing in the old distortion
				// that is a blend mode rather than a number, so it stays one.
				else if ( tr_distortionNegate )
					def.state_bits = GLS_SRCBLEND_ZERO | GLS_DSTBLEND_ONE_MINUS_SRC_COLOR;
			}
			
			if ( backEnd.currentEntity->e.renderfx & RF_FORCE_ENT_ALPHA ) {
				if ( !tess.vbo_model )
					ForceAlpha( (unsigned char *) tess.svars.colors, backEnd.currentEntity->e.shaderRGBA[3] );
				
				def.state_bits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;
				// depth write, so faces through the model will be stomped over by nearer ones. this works because
				// we draw RF_FORCE_ENT_ALPHA stuff after everything else, including standard alpha surfs.
#ifdef RF_ALPHA_DEPTH
				if ( backEnd.currentEntity->e.renderfx & RF_ALPHA_DEPTH ) 
					def.state_bits |= GLS_DEPTHMASK_TRUE;
#endif
			}

			def.vbo_ghoul2 = is_ghoul2_vbo;
			def.vbo_mdv = is_mdv_vbo;
			if ( ( is_ghoul2_vbo || is_mdv_vbo ) && def.shader_type == TYPE_SINGLE_TEXTURE_IDENTITY ) {
				def.shader_type = TYPE_SINGLE_TEXTURE;
			}

			// Keep per-pixel lighting flags (LIGHTDEF_USE_LIGHT_VECTOR / PBR /
			// GPU dlights) active on unified SF_DFO models and inline brush models
			// (SF_DFW_CLUSTER), which supply normals + tangents.
			const qboolean isBrushEntity =
				( backEnd.currentEntity->e.hModel > 0 && backEnd.currentEntity->e.hModel < tr.numModels &&
				  tr.models[backEnd.currentEntity->e.hModel] &&
				  tr.models[backEnd.currentEntity->e.hModel]->type == MOD_BRUSH ) ? qtrue : qfalse;
			if ( backEnd.currentEntity != &tr.worldEntity && !tess.vbo_model &&
				 tess.surfType != SF_DFO && !( isBrushEntity && tess.surfType == SF_DFW_CLUSTER ) )
				def.vk_light_flags = 0;
		
			pipeline = vk_find_pipeline_ext( 0, &def, qfalse );
		}

		// Whatever pipeline the stage arrived at, the pre-pass wants that exact
		// one with colour switched off. Pulling the def back out and re-resolving
		// - rather than building a depth pipeline from scratch - is what keeps
		// the vertex side identical: same shader type, same bindings, same
		// skinning, so vk_bind_geometry below feeds it what it expects and the
		// depth it writes is the depth the main pass will find.
		if ( backEnd.depthPrepass ) {
			vk_get_pipeline_def( pipeline, &def );
			def.depth_only = qtrue;
			// Depth and shadow passes never output colour and must not bind
			// the lit/PBR fragment variant (which statically references
			// shadow_atlas while RENDER_PASS_SHADOW is writing to it --
			// VUID-VkDescriptorImageInfo-imageLayout-00344 on alpha-tested casters).
			def.vk_light_flags = 0;
			def.vk_pbr_flags = 0;
			pipeline = vk_find_pipeline_ext( 0, &def, qfalse );
		}

		Com_Memset( uniform_global.glassTint, 0, sizeof( uniform_global.glassTint ) );
		Com_Memset( uniform_global.glassParams, 0, sizeof( uniform_global.glassParams ) );
		Com_Memset( uniform_global.glassSunDir, 0, sizeof( uniform_global.glassSunDir ) );
		Com_Memset( uniform_global.glassSunColor, 0, sizeof( uniform_global.glassSunColor ) );

		if ( is_refraction )
		{
			// bind extracted color image copy / blit
			vk_update_descriptor( VK_DESC_TEXTURE0, vk.refraction_extract_descriptor );

			Com_Memset( &uniform.refraction, 0, sizeof(uniform.refraction) );

			if ( !tess.vbo_model )
				vk_compute_tex_coords( &pStage->bundle[0], &uniform.refraction.tcMod, &uniform.refraction.tcGen ); 

			if ( tess.shader->hasGlassParams )
			{
				const df3::dfm::GlassParams &gp = tess.shader->glassParams;
				const qboolean hasPhys = ( pStage->vk_pbr_flags & ( PBR_HAS_PHYSICALMAP | PBR_HAS_SPECULARMAP ) ) ? qtrue : qfalse;
				const qboolean hasNorm = ( pStage->vk_pbr_flags & PBR_HAS_NORMALMAP ) ? qtrue : qfalse;

				uniform_global.refraction[0] = gp.thickness * r_refractionScale->value;
				uniform_global.refraction[1] = 1.0f;
				uniform_global.refraction[2] = (float)( vk.refraction_extract_mips - 1 );
				uniform_global.refraction[3] = r_refractionChromatic->value * 0.35f;

				VectorCopy( gp.tint, uniform_global.glassTint );
				uniform_global.glassTint[3] = 1.0f;

				uniform_global.glassParams[0] = MAX( gp.ior, 1.01f );
				uniform_global.glassParams[1] = Com_Clamp( 0.0f, 1.0f, gp.roughness );
				uniform_global.glassParams[2] = MAX( gp.fresnel, 0.0f );
				uniform_global.glassParams[3] = Com_Clamp( 0.0f, 1.0f, gp.opacity );

				const qboolean hasMapSun = ( ( tr.sunLight[0] > 0.0f || tr.sunLight[1] > 0.0f || tr.sunLight[2] > 0.0f )
					&& VectorLength( tr.sunDirection ) > 0.5f ) ? qtrue : qfalse;
				if ( ( hasMapSun || tr.sunShader != NULL ) && VectorLength( tr.sunDirection ) > 0.5f ) {
					VectorCopy( tr.sunDirection, uniform_global.glassSunDir );
				} else {
					VectorSet( uniform_global.glassSunDir, 0.35f, 0.25f, 0.90f );
					VectorNormalize( uniform_global.glassSunDir );
				}
				uniform_global.glassSunDir[3] = MAX( gp.specular, 0.0f );

				if ( hasMapSun ) {
					const float maxC = MAX( tr.sunLight[0], MAX( tr.sunLight[1], tr.sunLight[2] ) );
					const float inv = ( maxC > 1e-4f ) ? ( 2.5f / maxC ) : 0.0f;
					uniform_global.glassSunColor[0] = tr.sunLight[0] * inv;
					uniform_global.glassSunColor[1] = tr.sunLight[1] * inv;
					uniform_global.glassSunColor[2] = tr.sunLight[2] * inv;
				} else {
					VectorSet( uniform_global.glassSunColor, 1.2f, 1.25f, 1.35f );
				}
				// Encode normalMap presence (> 0.5) and physicalMap presence (+2.0) in glassSunColor.w.
				uniform_global.glassSunColor[3] = ( hasNorm ? 1.0f : 0.0f ) + ( hasPhys ? 2.0f : 0.0f );
			}
			else
			{
				// How far the ray is bent, in the units the surface is modelled in.
				// The base is what the shader used to arrive at on its own, so a
				// scale of one is the effect the renderer was already trying to
				// draw; the client's stretch multiplies it, and zero from the client
				// means it has no opinion.
				const float stretch = ( tr_distortionStretch != 0.0f ) ? tr_distortionStretch : 1.0f;

				uniform_global.refraction[0] = REFRACTION_BASE_THICKNESS * r_refractionScale->value * stretch;
				uniform_global.refraction[1] = tr_distortionAlpha;
				uniform_global.refraction[3] = r_refractionChromatic->value;

				// How blurred a rough surface may transmit. Only a surface that has
				// a physical map has a roughness worth reading - without one the map
				// is white, which reads as fully rough and would blur every pane of
				// glass in the game to nothing. Zero here is the shader's own switch
				// for "sample the sharp level and do not touch the physical map".
				// This is the PBR half of the two rendering modes; the non-PBR half
				// refracts sharply on purpose.
				if ( pStage->vk_pbr_flags & ( PBR_HAS_PHYSICALMAP | PBR_HAS_SPECULARMAP ) )
					uniform_global.refraction[2] = (float)( vk.refraction_extract_mips - 1 );
				else
					uniform_global.refraction[2] = 0.0f;
			}
		}

		VectorCopy4( pStage->normalScale, uniform_global.normalScale );
		// GEO-03: normalScale.z carries parallax bias, normalScale.w carries
		// parallax depth strictly when r_parallaxMapping is on and the stage
		// provides a normal+height map (PHYS_NORMALHEIGHT, height in .r via swizzle).
		uniform_global.normalScale[2] = pStage->parallaxBias + r_forceParallaxBias->value;
		uniform_global.normalScale[3] = ( r_parallaxMapping->integer && pStage->normalMapType == PHYS_NORMALHEIGHT )
			? pStage->normalScale[3]
			: 0.0f;
		VectorCopy4( pStage->specularScale, uniform_global.specularScale );

		// PBR-12: per-pixel wrap + backlit SSS parameters (0 = disabled).
		if ( tess.shader->hasSssParams && tess.shader->sssParams.strength > 0.0f ) {
			VectorCopy( tess.shader->sssParams.color, uniform_global.sssParams );
			uniform_global.sssParams[3] = Com_Clamp( 0.0f, 1.0f, tess.shader->sssParams.strength );
		} else {
			Com_Memset( uniform_global.sssParams, 0, sizeof( uniform_global.sssParams ) );
		}

		// Liquid parameters (VOL-05 + VOL-23). Driven by material LiquidParams
		// (preset by kind + direct .dfm overrides); graphics cvars r_liquidSsr and
		// r_liquidSkyReflect control quality, while 0 on r_liquidWaveSpeed /
		// r_liquidNormalScale / r_liquidFoam / r_liquidRefract acts as a debug off switch.
		if ( is_liquid )
		{
			const df3::dfm::LiquidParams lp = tess.shader->hasLiquidParams
				? tess.shader->liquidParams
				: df3::dfm::DefaultLiquidParams( R_ToDfmLiquidKind( tess.shader->liquidType ) );
			const qboolean isLava = ( tess.shader->liquidType == LIQUID_LAVA ) ? qtrue : qfalse;

			const float waveSpeed   = ( r_liquidWaveSpeed->value <= 0.0f )   ? 0.0f : lp.waveSpeed;
			const float normalScale = ( r_liquidNormalScale->value <= 0.0f ) ? 0.0f : lp.normalScale;
			const float foamWidth   = ( r_liquidFoam->value <= 0.0f )        ? 0.0f : lp.foam;
			const float refractBend = ( r_liquidRefract->value <= 0.0f )     ? 0.0f : lp.refract;
			const float fresnel     = ( r_liquidFresnel->value <= 0.0f )     ? 0.0f : lp.fresnel;

			uniform_global.liquid[0] = backEnd.refdef.floatTime;
			uniform_global.liquid[1] = MAX( lp.waveScale, 1.0f );
			uniform_global.liquid[2] = waveSpeed;
			uniform_global.liquid[3] = normalScale;

			const qboolean hasMapSun = ( ( tr.sunLight[0] > 0.0f || tr.sunLight[1] > 0.0f || tr.sunLight[2] > 0.0f )
				&& VectorLength( tr.sunDirection ) > 0.5f ) ? qtrue : qfalse;
			if ( ( hasMapSun || tr.sunShader != NULL ) && VectorLength( tr.sunDirection ) > 0.5f ) {
				VectorCopy( tr.sunDirection, uniform_global.liquidLight );
			} else {
				VectorSet( uniform_global.liquidLight, 0.0f, 0.0f, 1.0f );
			}
			uniform_global.liquidLight[3] = MAX( lp.specExp, 1.0f );

			// Fallback grazing sky colour when the map has no sky cubemap.
			VectorSet( uniform_global.liquidSky, 0.55f, 0.68f, 0.85f );
			uniform_global.liquidSky[3] = fresnel;

			// Quality toggles from graphics settings (disabled for opaque lava).
			const float skyRefl = isLava ? 0.0f : r_liquidSkyReflect->value;
			VectorSet( uniform_global.liquidSkyTint, skyRefl, skyRefl, skyRefl );
			uniform_global.liquidSkyTint[3] = tr.skyCubeIsMap ? 1.0f : 0.0f;

			uniform_global.liquidSsr[0] = isLava ? 0.0f : r_liquidSsr->value;
			uniform_global.liquidSsr[1] = 0.0f;
			uniform_global.liquidSsr[2] = 0.0f;
			uniform_global.liquidSsr[3] = 0.0f;

			{
				const float clarity = MAX( lp.clarity, 1.0f );
				uniform_global.liquidBody[0] = lp.absorb[0] / clarity;
				uniform_global.liquidBody[1] = lp.absorb[1] / clarity;
				uniform_global.liquidBody[2] = lp.absorb[2] / clarity;
				uniform_global.liquidBody[3] = foamWidth;
			}

			VectorCopy( lp.deepColor, uniform_global.liquidDeep );
			uniform_global.liquidDeep[3] = 0.0f;

			VectorCopy( lp.foamColor, uniform_global.liquidFoam );
			uniform_global.liquidFoam[3] = ( foamWidth > 0.0f ) ? 1.0f : 0.0f;

			uniform_global.liquidCaustic[0] = 0.0f;
			uniform_global.liquidCaustic[1] = 0.0f;
			uniform_global.liquidCaustic[2] =
				( tess.shader->liquidType == LIQUID_FALL ) ? 1.0f : 0.0f;
			uniform_global.liquidCaustic[3] = 0.0f;

			uniform_global.liquidRefract[0] = refractBend;
			uniform_global.liquidRefract[1] = ( r_liquidBlur->value <= 0.0f ) ? 0.0f : lp.blur;
			uniform_global.liquidRefract[2] = ( r_liquidEdge->value <= 0.0f ) ? 0.0f : lp.edgeFade;
			uniform_global.liquidRefract[3] = 0.0f;

			// VOL-05: self-emission for slime/lava.
			VectorCopy( lp.emissive, uniform_global.liquidEmissive );
			uniform_global.liquidEmissive[3] = lp.emissiveContrast;

			// VOL-23: sun highlight colour applied under Fresnel (normalized from
			// map sunLight so it stays consistent across Q3 0..255 and DFW HDR,
			// or muted indoor fallback when no sun is present).
			if ( hasMapSun ) {
				const float maxC = MAX( tr.sunLight[0], MAX( tr.sunLight[1], tr.sunLight[2] ) );
				const float inv = ( maxC > 1e-4f ) ? ( 1.5f / maxC ) : 0.0f;
				uniform_global.liquidSunColor[0] = tr.sunLight[0] * inv;
				uniform_global.liquidSunColor[1] = tr.sunLight[1] * inv;
				uniform_global.liquidSunColor[2] = tr.sunLight[2] * inv;
			} else {
				VectorSet( uniform_global.liquidSunColor, 0.35f, 0.42f, 0.50f );
			}
			uniform_global.liquidSunColor[3] = isLava ? 1.0f : 0.0f;
		}

		// Soft particles. Off unless the scene depth for this view has actually
		// been resolved, which happens on the way from the surfaces that write
		// depth to the surfaces that only read it.
		Com_Memset( uniform_global.softParticle, 0, sizeof( uniform_global.softParticle ) );
		Com_Memset( uniform_global.softParticleNear, 0, sizeof( uniform_global.softParticleNear ) );

		// How to read the scene depth texture, for everything that reads it.
		//
		//     d = ( p10 * z + p14 ) / ( p11 * z )   ->   dist = c / ( d + b )
		//
		// with b = -p10/p11 and c = -p14/p11. Taken from the matrix rather than
		// from zNear and zFar so that reversed depth, the oblique near plane
		// portals use, and anything else that rewrites those entries all come
		// out right without this code knowing about them.
		{
			const float *p = backEnd.viewParms.projectionMatrix;

			if ( p[11] != 0.0f ) {
				uniform_global.viewDepth[0] = -p[10] / p[11];
				uniform_global.viewDepth[1] = -p[14] / p[11];
			} else {
				uniform_global.viewDepth[0] = 0.0f;
				uniform_global.viewDepth[1] = 0.0f;
			}

			// Whether the texture holds this view yet. A surface drawn before
			// the resolve would be reading the previous frame.
			uniform_global.viewDepth[2] = ( backEnd.softParticlesReady && !backEnd.isGlowPass ) ? 1.0f : 0.0f;

			// FX-12: screen-space AO weight for opaque world surfaces (0 for 2D,
			// sky, transparents, glow, depth pre-pass, or when r_aoDebug is on).
			{
				const qboolean applyAo = (qboolean)(
					backEnd.aoReady && !backEnd.isGlowPass && !backEnd.projection2D
					&& !backEnd.depthPrepass && !r_aoDebug->integer
					&& r_aoAmount->value > 0.0f
					&& ( pStage->stateBits & GLS_BLEND_BITS ) == 0 );
				uniform_global.viewDepth[3] = applyAo ? r_aoAmount->value : 0.0f;
				uniform_global.softParticleNear[1] = ( vk.aoScale > 0.0f ) ? vk.aoScale : 1.0f;
			}
		}

		// Not on the interface, and the crosshair check is what said so.
		//
		// The 2D pass draws with the same shader and the same blend modes, and
		// backEnd.softParticlesReady is still set from the scene that was drawn
		// a moment earlier - so the crosshair, which sits at a depth that means
		// nothing, was being faded against the world behind it. The far fade
		// alone did not show it because the scene depth there is far away and
		// the fade came out at one; the near fade does, because a 2D fragment's
		// distance from the eye is a fraction of a unit.
		if ( backEnd.softParticlesReady && !backEnd.isGlowPass && !backEnd.projection2D
			&& ( r_softParticleScale->value > 0.0f || r_softParticleNear->value > 0.0f )
			&& ( pStage->stateBits & GLS_BLEND_BITS ) != 0 )
		{
			// The two numbers that read the depth texture live in viewDepth and
			// are filled above, for every consumer rather than for this one.
			if ( uniform_global.viewDepth[1] != 0.0f )
			{
				uniform_global.softParticle[0] = r_softParticleScale->value;
				uniform_global.softParticleNear[0] = r_softParticleNear->value;

				// Which channel the fade belongs on. An additive stage ignores
				// alpha entirely - fire and sparks are drawn ONE, ONE - so
				// fading alpha there does nothing at all, and the visible
				// quantity is the colour. Everything else blends against alpha.
				{
					const uint32_t dst = pStage->stateBits & GLS_DSTBLEND_BITS;

					uniform_global.softParticle[3] = ( dst == GLS_DSTBLEND_ONE ) ? 1.0f : 0.0f;
				}
			}
		}

		// THE PHYSICAL DESCRIPTORS ARE BOUND ONLY WHERE THERE ARE ANY.
		//
		// This block was not guarded and everything it calls is: the two
		// vk_update_pbr_descriptor entries are defined under USE_VK_PBR, and so
		// are tr.cubemaps and the VK_DESC_PBR_* bindings. So USE_VK_PBR could
		// not be turned off - the build lost the definitions and kept the
		// calls. Same shape as RG-14, found by tools/ci/check_guards.py.
		//
		// The guard goes on the CALLS rather than on the definitions, which is
		// the opposite of the fix in vk_vbo.cpp beside it, and the reason is
		// what the code is: a buffer builder has nothing to do with Ghoul2 and
		// belongs outside that switch, while binding a normal map to a physical
		// pipeline is exactly what USE_VK_PBR means. Move THIS out and it would
		// not compile - the types it names do not exist without it.
		//
		// removed glow handling statement, this results in unnecessary glow pass binds?
#ifdef USE_VK_PBR
		{
			qboolean has_cubemap = ( tr.numCubemaps && tess.cubemapIndex > 0) ? qtrue : qfalse;

			if ( def.vk_light_flags )
				vk_update_pbr_descriptor_raw( VK_DESC_PBR_BRDFLUT_BINDING, &vk.brdflut_descriptor_info );

			if ( pStage->vk_pbr_flags & PBR_HAS_NORMALMAP )
				vk_update_pbr_descriptor( VK_DESC_PBR_NORMAL_BINDING, pStage->normalMap );
			else if ( is_refraction )
				vk_update_pbr_descriptor( VK_DESC_PBR_NORMAL_BINDING, tr.whiteImage );

			if ( pStage->vk_pbr_flags & PBR_HAS_PHYSICALMAP || pStage->vk_pbr_flags & PBR_HAS_SPECULARMAP )
				vk_update_pbr_descriptor( VK_DESC_PBR_PHYSICAL_BINDING, pStage->physicalMap );
			else
			{
				vk_update_pbr_descriptor( VK_DESC_PBR_PHYSICAL_BINDING, tr.whiteImage );
				
				uniform_global.specularScale[0] = 0.0f;
				uniform_global.specularScale[1] = 0.5f;
				uniform_global.specularScale[2] = 1.0f;
				uniform_global.specularScale[3] =
					( pStage->specularScale[3] > 0.0f ) ? pStage->specularScale[3] : 0.99f;
			}

			const cubemap_t *cm = nullptr;
			if ( backEnd.viewParms.targetCube == nullptr ) {
				if ( has_cubemap )
					cm = &tr.cubemaps[tess.cubemapIndex - 1];
#ifdef VK_CUBEMAP
				else if ( tr.skyIblCubemap.prefiltered_image != nullptr )
					cm = &tr.skyIblCubemap;
#endif
			}
			if ( cm == nullptr || cm->prefiltered_image == nullptr ) {
				vk_update_pbr_descriptor( VK_DESC_PBR_CUBEMAP_BINDING, tr.emptyCubemap );
				vk_update_pbr_descriptor( VK_DESC_PBR_IRRADIANCE_BINDING, tr.emptyCubemap );
			} else {
				vk_update_pbr_descriptor( VK_DESC_PBR_CUBEMAP_BINDING, cm->prefiltered_image );
				vk_update_pbr_descriptor( VK_DESC_PBR_IRRADIANCE_BINDING,
					cm->irradiance_image ? cm->irradiance_image : tr.emptyCubemap );
			}
		
			if ( def.vk_light_flags & LIGHTDEF_USE_LIGHTMAP && def.vk_pbr_flags & PBR_HAS_DELUXEMAP )
				vk_update_pbr_descriptor( VK_DESC_PBR_DELUXE_BINDING, pStage->bundle[1].deluxeMap );
			else
				vk_update_pbr_descriptor( VK_DESC_PBR_DELUXE_BINDING, tr.whiteImage );
		}
#endif // USE_VK_PBR

		Vk_Depth_Range depthRange = tess.depthRange;

#ifdef USE_VK_IMGUI
		// ImGui outline surface/shader 
		if ( tess.shader == tr.outlineShader ) {
			pipeline = vk.std_pipeline.inspector_object_debug_pipeline;
			depthRange = DEPTH_RANGE_ZERO;
		}
#endif

		vk_bind_geometry( tess_flags );

		// create draw item
		{
			DrawItem item = {};
			item.pipeline = pipeline;
			item.pipeline_layout = vk.pipeline_layout;
			item.depthRange = depthRange;
			item.polygonOffset = tess.shader->polygonOffset;
			item.identifier = 23;
			item.reset_uniform = qtrue;

			{
				if ( fogCollapse ) {
					VectorCopy( backEnd.ori.viewOrigin, uniform.eyePos );
					vk_push_uniform( &uniform );
					vk_update_descriptor( VK_DESC_FOG_COLLAPSE, tr.fogImage->descriptor_set );

					item.reset_uniform = qfalse;
				}
				else if ( tess_flags & TESS_VPOS ) {
					VectorCopy( backEnd.ori.viewOrigin, uniform.eyePos );
					vk_push_uniform( &uniform );
					tess_flags &= ~TESS_VPOS;

					item.reset_uniform = qfalse;
				}
				else if ( is_refraction ) {
					vk_push_uniform( &uniform );
					item.reset_uniform = qfalse;
				}

				vk_push_uniform_global( &uniform_global );
			}

			RB_AddDrawItemIndexBinding( item );
			RB_AddDrawItemVertexBinding( item );
			RB_AddDrawItemUniformBinding( item, backEnd.currentEntity );

			RB_AddDrawItem( backEndData->currentPass, item );
		}

		// allow skipping out to show just lightmaps during development
		if ( r_lightmap->integer && ( pStage->bundle[0].isLightmap || pStage->bundle[1].isLightmap ) )
			break;

		tess_flags = 0;

		// One stage is the whole of the pre-pass. Later stages add colour to a
		// surface whose extent the first one already fixed, so drawing them
		// would write the same depth a second time.
		if ( backEnd.depthPrepass ) {
			break;
		}
	}

	if (tess_flags) // fog-only shaders?
		vk_bind_geometry(tess_flags);

	// now do fog
	if ( !backEnd.depthPrepass &&
		tr.world && r_drawfog->value && tess.fogNum && tess.shader->fogPass && !fogCollapse ) {
#ifdef USE_VBO
		if ( tess.vbo_dfw_world ) {
			vk_bind_geometry( TESS_XYZ );
		}
#endif
		RB_FogPass();
	}

	// Surface sprites are not drawn here: the VBO path draws them
	// (RB_SurfaceSpritesVBO, one instanced draw per group). The CPU path that
	// used to follow this point - copying the whole tess into a second buffer
	// and generating the sprites vertex by vertex - had been unreachable behind
	// a bare return for a long time and is gone with tr_surfacesprites.cpp (RG-23).
}