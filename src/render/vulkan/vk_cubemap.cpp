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
#include "vk_open_pass.h"

enum Target { IRRADIANCE = 0, PREFILTEREDENV = 1 };

typedef struct {
	uint32_t target;

	VkFormat format;
	uint32_t size;
	uint32_t mipLevels;
	
	VkPipeline			pipeline;
	VkPipelineLayout	pipeline_layout;

	struct {
		VkShaderModule	*vs_module;
		VkShaderModule	*fs_module;	
	} shaders;

	struct {
		VkImage			image;
		VkImageView		view;
		VmaAllocation	allocation;
	} offscreen;

	// The pass that draws all six faces at once, a mip level at a time, with
	// dynamic rendering on the render graph (RG-12): multiview, one view per
	// face, gl_ViewIndex picking it in the vertex shader (RG-09).
	vkOpenPass			pass;
} filterDef;

static filterDef prefilters[2];

// Every face of a cube map a view of its own: bits 0 to 5.
static const uint32_t VK_CUBE_FACES_VIEW_MASK = 0x3Fu;

static void set_shader_stage_desc( VkPipelineShaderStageCreateInfo *desc, VkShaderStageFlagBits stage, VkShaderModule shader_module, const char *entry ) {
    desc->sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    desc->pNext = nullptr;
    desc->flags = 0;
    desc->stage = stage;
    desc->module = shader_module;
    desc->pName = entry;
    desc->pSpecializationInfo = nullptr;
}

static void vk_create_prefilter_framebuffer( filterDef *def ) {
	VkCommandBuffer			command_buffer;

	// create offscreen image to copy from
	{
		VkImageCreateInfo desc{};
		desc.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		desc.imageType = VK_IMAGE_TYPE_2D;
		desc.flags = VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
		desc.format = def->format;
		desc.extent.width = def->size;
		desc.extent.height = def->size;
		desc.extent.depth = 1;
		desc.mipLevels = 1;
		desc.arrayLayers = 6;
		desc.samples = VK_SAMPLE_COUNT_1_BIT;
		desc.tiling = VK_IMAGE_TILING_OPTIMAL;
		desc.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

		desc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
		desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
		VK_CHECK( vkCreateImage( vk.device, &desc, nullptr, &def->offscreen.image ) );
	}

	if ( !vk_alloc_image_memory( def->offscreen.image, qfalse, &def->offscreen.allocation,
			"cubemap prefilter offscreen" ) ) {
		Com_Error( ERR_DROP, "Vulkan: could not allocate the cubemap prefilter target" );
		return;
	}

	// create image view
	{
		VkImageViewCreateInfo desc{};
		desc.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		desc.viewType = VK_IMAGE_VIEW_TYPE_CUBE;
		desc.format = def->format;
		desc.flags = 0;
		desc.subresourceRange = {};
		desc.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		desc.subresourceRange.baseMipLevel = 0;
		desc.subresourceRange.levelCount = 1;
		desc.subresourceRange.baseArrayLayer = 0;
		desc.subresourceRange.layerCount = 6;
		desc.image = def->offscreen.image;
		VK_CHECK( vkCreateImageView( vk.device, &desc, nullptr, &def->offscreen.view ) );
	}

	command_buffer = vk_begin_command_buffer();
	vk_record_image_layout_transition( command_buffer, def->offscreen.image, VK_IMAGE_ASPECT_COLOR_BIT, 
		VK_IMAGE_LAYOUT_UNDEFINED, 
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		0 ,0 );
	vk_end_command_buffer( command_buffer, __func__ );
}

static void vk_create_prefilter_pipeline( filterDef *def ) 
{
	VkPipelineShaderStageCreateInfo			shader_stages[2];
	VkPipelineVertexInputStateCreateInfo	vertex_input_state{};
	VkPipelineInputAssemblyStateCreateInfo	input_assembly_state;
	VkPipelineViewportStateCreateInfo		viewport_state{};
	VkPipelineRasterizationStateCreateInfo	rasterization_state{};
	VkPipelineMultisampleStateCreateInfo	multisample_state{};
	VkPipelineDepthStencilStateCreateInfo	depth_stencil_state{};
	VkPipelineColorBlendAttachmentState		attachment_blend_state{};
	VkPipelineColorBlendStateCreateInfo		blend_state{};
	VkPipelineDynamicStateCreateInfo		dynamic_state;
	VkDynamicState							dynamic_state_array[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkGraphicsPipelineCreateInfo			create_info{};
	VkPipelineLayoutCreateInfo				pipeline_layout;
	VkPushConstantRange						push_range;

	push_range.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
	push_range.offset = 0;

	pipeline_layout.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
	pipeline_layout.pNext = nullptr;
	pipeline_layout.flags = 0;
	pipeline_layout.setLayoutCount = 1;
	pipeline_layout.pSetLayouts = &vk.set_layout_sampler;

	if ( def->target == PREFILTEREDENV ) {
		push_range.size = sizeof(float);
		pipeline_layout.pushConstantRangeCount = 1;
		pipeline_layout.pPushConstantRanges = &push_range;
	} else {
		pipeline_layout.pushConstantRangeCount = 0;
		pipeline_layout.pPushConstantRanges = nullptr;
	}

	VK_CHECK( vkCreatePipelineLayout( vk.device, &pipeline_layout, nullptr, &def->pipeline_layout ) );
	
	input_assembly_state.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    input_assembly_state.pNext = nullptr;
    input_assembly_state.flags = 0;
    input_assembly_state.primitiveRestartEnable = VK_FALSE;	
	input_assembly_state.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

	rasterization_state.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
	rasterization_state.polygonMode = VK_POLYGON_MODE_FILL;
	rasterization_state.cullMode = VK_CULL_MODE_NONE;
	rasterization_state.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
	rasterization_state.lineWidth = 1.0f;

	attachment_blend_state.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
	attachment_blend_state.blendEnable = VK_FALSE;

	blend_state.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
	blend_state.attachmentCount = 1;
	blend_state.pAttachments = &attachment_blend_state;

	depth_stencil_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
	depth_stencil_state.depthTestEnable = VK_FALSE;
	depth_stencil_state.depthWriteEnable = VK_FALSE;
	depth_stencil_state.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
	depth_stencil_state.front = depth_stencil_state.back;
	depth_stencil_state.back.compareOp = VK_COMPARE_OP_ALWAYS;

	viewport_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
	viewport_state.viewportCount = 1;
	viewport_state.scissorCount = 1;

	multisample_state.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
	multisample_state.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
				
	dynamic_state.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamic_state.pNext = nullptr;
    dynamic_state.flags = 0;  
	dynamic_state.dynamicStateCount = ARRAY_LEN( dynamic_state_array );
    dynamic_state.pDynamicStates = dynamic_state_array;
	
	vertex_input_state.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
	vertex_input_state.vertexBindingDescriptionCount = 0;
	vertex_input_state.pVertexBindingDescriptions = nullptr;
	vertex_input_state.vertexAttributeDescriptionCount = 0;
	vertex_input_state.pVertexAttributeDescriptions = nullptr;

	set_shader_stage_desc( shader_stages + 0, VK_SHADER_STAGE_VERTEX_BIT, *def->shaders.vs_module, "main" );
	set_shader_stage_desc( shader_stages + 1, VK_SHADER_STAGE_FRAGMENT_BIT, *def->shaders.fs_module, "main" );

	create_info.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
	create_info.layout = def->pipeline_layout;
	// No render pass: the attachment format instead (RG-12).
	VkPipelineRenderingCreateInfo rendering_info{};
	rendering_info.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
	rendering_info.colorAttachmentCount = 1;
	rendering_info.pColorAttachmentFormats = &def->format;
	// All six faces in one draw, one view each (RG-09).
	rendering_info.viewMask = VK_CUBE_FACES_VIEW_MASK;
	create_info.pNext = &rendering_info;
	create_info.renderPass = VK_NULL_HANDLE;
	create_info.pInputAssemblyState = &input_assembly_state;
	create_info.pVertexInputState = &vertex_input_state;
	create_info.pRasterizationState = &rasterization_state;
	create_info.pColorBlendState = &blend_state;
	create_info.pMultisampleState = &multisample_state;
	create_info.pViewportState = &viewport_state;
	create_info.pDepthStencilState = &depth_stencil_state;
	create_info.pDynamicState = &dynamic_state;
	create_info.stageCount = ARRAY_LEN(shader_stages);
	create_info.pStages = shader_stages;

	VK_CHECK( vkCreateGraphicsPipelines( vk.device, vk.pipelineCache, 1, &create_info, nullptr, &def->pipeline ) );	
}

void vk_create_cubemap_prefilter( void )
{
	if ( !vk.cubemapActive )
		return;

	uint32_t	i;
	filterDef	*def;

	for ( i = 0; i < PREFILTEREDENV + 1; i++ ) 
	{
		def = &prefilters[i];

		def->target = i;
		def->shaders.vs_module = &vk.shaders.filtercube_vs;

		switch ( def->target ) {
			case IRRADIANCE:
				def->format = VK_FORMAT_R32G32B32A32_SFLOAT;
				def->size = 64;
				def->shaders.fs_module = &vk.shaders.irradiancecube_fs;
				def->mipLevels = static_cast<uint32_t>(floor(log2(def->size))) + 1;
				break;
			case PREFILTEREDENV:
				def->format = VK_FORMAT_R16G16B16A16_SFLOAT;
				def->size = 256;
				def->shaders.fs_module = &vk.shaders.prefilterenvmap_fs;
				def->mipLevels = static_cast<uint32_t>(floor(log2(def->size))) + 1;
				break;
		};

		vk_create_prefilter_framebuffer( def );
		vk_create_prefilter_pipeline( def );
	}
}

void vk_destroy_cubemap_prefilter( void ){

	uint32_t	i;
	filterDef	*def;

	for ( i = 0; i < PREFILTEREDENV + 1; i++ ) 
	{
		def = &prefilters[i];

		vk_free_image_memory( &def->offscreen.allocation );
		vkDestroyImageView( vk.device, def->offscreen.view, nullptr );
		vkDestroyImage( vk.device, def->offscreen.image, nullptr );
		vkDestroyPipeline( vk.device, def->pipeline, nullptr );
		vkDestroyPipelineLayout( vk.device, def->pipeline_layout, nullptr );

		// The handles only; the pass keeps its graph, and a new image recompiles it.
		def->offscreen.image = VK_NULL_HANDLE;
		def->offscreen.view = VK_NULL_HANDLE;
		def->offscreen.allocation = VK_NULL_HANDLE;
		def->pipeline = VK_NULL_HANDLE;
		def->pipeline_layout = VK_NULL_HANDLE;
	}
}

static void vk_copy_to_cubemap( VkCommandBuffer cmd, filterDef *def, VkImage *image, uint32_t mipLevel, uint32_t size ) 
{	
	VkImageCopy region;
	
	// change image layout for all offscreen faces to transfer source
	vk_record_image_layout_transition( cmd, def->offscreen.image, VK_IMAGE_ASPECT_COLOR_BIT, 
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		0 ,0 );

	Com_Memset( &region, 0, sizeof( VkImageCopy ) );
	region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.srcSubresource.baseArrayLayer = 0;
	region.srcSubresource.mipLevel = 0;
	region.srcSubresource.layerCount = 6;
	region.srcOffset = { 0, 0, 0 };

	region.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.dstSubresource.baseArrayLayer = 0;
	region.dstSubresource.mipLevel = mipLevel;
	region.dstSubresource.layerCount = 6;
	region.dstOffset = { 0, 0, 0 };

	region.extent.width = region.extent.height = size;
	region.extent.depth = 1;

	vkCmdCopyImage( cmd, def->offscreen.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, *image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region );

	vk_record_image_layout_transition( cmd, def->offscreen.image, VK_IMAGE_ASPECT_COLOR_BIT, 
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		0 ,0 );
}

static void vk_convolve_cubemap_cmd( VkCommandBuffer cmd, cubemap_t *cube, VkDescriptorSet src_descriptor )
{
	VkViewport	viewport;
	VkRect2D	scissor_rect;
	image_t		*cubemap = nullptr;
	uint32_t	i, j;
	filterDef	*def;

	for ( i = 0; i < PREFILTEREDENV + 1; i++ ) 
	{
		def = &prefilters[i];

		switch ( def->target ) {
			case IRRADIANCE: cubemap = cube->irradiance_image; break;
			case PREFILTEREDENV: cubemap = cube->prefiltered_image; break;
		};

		if ( !cubemap )
			continue;

		// All six faces of the offscreen target, cleared on the way in and handed
		// on sampled - which is where vk_copy_to_cubemap expects to find it.
		vkPassAttachment_t target;
		Com_Memset( &target, 0, sizeof( target ) );
		target.name = def->target == IRRADIANCE ? "irradiance" : "prefiltered environment";
		target.image = def->offscreen.image;
		target.view = def->offscreen.view;
		target.format = def->format;
		target.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
		target.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		target.lastStage = VK_PIPELINE_STAGE_2_TRANSFER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		target.lastAccess = VK_ACCESS_2_NONE;
		target.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
		target.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
		target.clear.color = { { 0.75f, 0.75f, 0.75f, 0.0f } };
		target.outLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		target.outStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		target.outAccess = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;

		vkOpenPassDesc_t pass;
		Com_Memset( &pass, 0, sizeof( pass ) );
		pass.name = target.name;
		pass.width = def->size;
		pass.height = def->size;
		pass.color = &target;
		pass.colorCount = 1;
		pass.viewMask = VK_CUBE_FACES_VIEW_MASK;

		Com_Memset( &viewport, 0, sizeof( viewport ) );
		viewport.width = viewport.height = (float)def->size;
		viewport.minDepth = 0.0f;
		viewport.maxDepth = 1.0f;

		Com_Memset( &scissor_rect, 0, sizeof( scissor_rect ) );
		scissor_rect.extent.width = scissor_rect.extent.height = def->size;

		// change image layout for all cubemap faces to transfer destination
		vk_record_image_layout_transition( cmd, cubemap->handle, VK_IMAGE_ASPECT_COLOR_BIT, 
			VK_IMAGE_LAYOUT_UNDEFINED, 
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			0 ,0 );
			
		for ( j = 0; j < def->mipLevels; j++ ) {
			vkCmdSetViewport( cmd, 0, 1, &viewport );
			vkCmdSetScissor( cmd, 0, 1, &scissor_rect );

			// render scene from cube face's point of view
			def->pass.begin( pass, cmd );

			if ( def->target == PREFILTEREDENV ) {
				float roughness = (float)j / (float)(def->mipLevels - 1);
				vkCmdPushConstants( cmd, def->pipeline_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(roughness), &roughness );
			}

			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, def->pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, def->pipeline_layout, 0, 1, &src_descriptor, 0, nullptr );
			vkCmdDraw( cmd, 3, 1, 0, 0 );
			def->pass.end( cmd );

			vk_copy_to_cubemap( cmd, def, &cubemap->handle, j, static_cast<uint32_t>(viewport.width) );
		
			viewport.width /= 2;
			viewport.height /= 2;
		}

		vk_record_image_layout_transition( cmd, cubemap->handle, VK_IMAGE_ASPECT_COLOR_BIT, 
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 
			VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
			0 ,0 );
	}
}

void vk_generate_cubemaps( cubemap_t *cube ) 
{
	VkCommandBuffer command_buffer;

	vk_end_render_pass();

	command_buffer = vk_begin_command_buffer();
	vk_record_image_layout_transition( command_buffer, vk.cubeMap.color_image, VK_IMAGE_ASPECT_COLOR_BIT, 
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		0 ,0 );
	vk_end_command_buffer( command_buffer, __func__ );

	vk_convolve_cubemap_cmd( vk.cmd->command_buffer, cube, vk.cubeMap.color_descriptor );

	vk_begin_main_render_pass();
}

/*
================
vk_convolve_sky_ibl

SKY-12: Convolve tr.skyCubeImage once at map load into tr.skyIblCubemap
(irradiance + GGX prefiltered env) so worlds without local probes get real
sky-driven specular & diffuse IBL instead of tr.emptyCubemap.
================
*/
void vk_convolve_sky_ibl( image_t *skyCube )
{
	if ( vk.device == VK_NULL_HANDLE || !vk.cubemapActive ) {
		Com_Memset( &tr.skyIblCubemap, 0, sizeof( tr.skyIblCubemap ) );
		return;
	}
	if ( skyCube == nullptr || skyCube == tr.emptyCubemap || skyCube->descriptor_set == VK_NULL_HANDLE ) {
		Com_Memset( &tr.skyIblCubemap, 0, sizeof( tr.skyIblCubemap ) );
		return;
	}

	vk_wait_idle();

	if ( !tr.skyIblCubemap.prefiltered_image ) {
		tr.skyIblCubemap.prefiltered_image = R_CreateImage(
			"*skyIblPrefiltered", nullptr, REF_CUBEMAP_SIZE, REF_CUBEMAP_SIZE,
			IMGFLAG_CUBEMAP | IMGFLAG_MIPMAP | IMGFLAG_CLAMPTOEDGE | IMGFLAG_NO_COMPRESSION,
			VK_FORMAT_R16G16B16A16_SFLOAT, 0 );
	}
	if ( !tr.skyIblCubemap.irradiance_image ) {
		tr.skyIblCubemap.irradiance_image = R_CreateImage(
			"*skyIblIrradiance", nullptr, REF_CUBEMAP_IRRADIANCE_SIZE, REF_CUBEMAP_IRRADIANCE_SIZE,
			IMGFLAG_CUBEMAP | IMGFLAG_MIPMAP | IMGFLAG_CLAMPTOEDGE | IMGFLAG_NO_COMPRESSION,
			VK_FORMAT_R32G32B32A32_SFLOAT, 0 );
	}
	if ( !tr.skyIblCubemap.prefiltered_image || !tr.skyIblCubemap.irradiance_image ) {
		Com_Memset( &tr.skyIblCubemap, 0, sizeof( tr.skyIblCubemap ) );
		return;
	}

	Q_strncpyz( tr.skyIblCubemap.name, "*skyIbl", sizeof( tr.skyIblCubemap.name ) );

	VkCommandBuffer cmd = vk_begin_command_buffer();
	vk_convolve_cubemap_cmd( cmd, &tr.skyIblCubemap, skyCube->descriptor_set );
	vk_end_command_buffer( cmd, __func__ );

	CL_RefPrintf( PRINT_ALL, "SKY-12: convolved global sky IBL from %s (%dx%d prefiltered, %dx%d irradiance)\n",
		skyCube->imgName, REF_CUBEMAP_SIZE, REF_CUBEMAP_SIZE,
		REF_CUBEMAP_IRRADIANCE_SIZE, REF_CUBEMAP_IRRADIANCE_SIZE );
}
