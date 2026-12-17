/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "tr_local.h"
#include "vk_screen_graph.h"

static void vk_screen_graph_barrier( VkCommandBuffer cmd, const VkDependencyInfo *dependency, void * )
{
	vkCmdPipelineBarrier2( cmd, dependency );
}

vkScreenImage_t vk_screen_written( const char *name, VkImage image, VkFormat format, uint32_t width, uint32_t height )
{
	vkScreenImage_t img;
	Com_Memset( &img, 0, sizeof( img ) );
	img.name = name;
	img.image = image;
	img.view = VK_NULL_HANDLE;
	img.format = format;
	img.width = width;
	img.height = height;

	// Left sampled by that pass's final layout, its colour write the last
	// access - so the first read waits for the write, and not for nothing.
	img.layout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	img.lastStage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	img.lastAccess = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;

	img.outLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	img.outStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
	img.outAccess = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;

	img.aspect = VK_IMAGE_ASPECT_COLOR_BIT;
	img.readLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	return img;
}

vkScreenImage_t vk_screen_target( const char *name, VkImage image, VkImageView view, VkFormat format, uint32_t width, uint32_t height )
{
	vkScreenImage_t img = vk_screen_written( name, image, format, width, height );
	img.view = view;

	// Sampled last by whatever read it after the graph ran last frame.
	img.lastStage = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
	img.lastAccess = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
	return img;
}

vkScreenImage_t vk_screen_source( const char *name, VkImage image, VkFormat format, uint32_t width, uint32_t height )
{
	vkScreenImage_t img = vk_screen_written( name, image, format, width, height );
	img.lastStage = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
	return img;
}

// One colour attachment, the whole target, nothing loaded: every pixel is
// written by the full-screen quad the step draws.
void vkScreenGraph::record( VkCommandBuffer cmd, void *user )
{
	const PassContext *ctx = (const PassContext *)user;
	const vkScreenStep_t &step = ctx->self->m_steps[ctx->step];
	const vkScreenImage_t &target = ctx->self->m_images[step.target];

	if ( step.transfer ) {
		if ( step.zone >= 0 )
			vk_gpu_zone_begin( step.zone );
		step.transfer( cmd );
		if ( step.zone >= 0 )
			vk_gpu_zone_end();
		return;
	}

	if ( step.zone >= 0 )
		vk_gpu_zone_begin( step.zone );

	vk.renderWidth = target.width;
	vk.renderHeight = target.height;
	vk.renderScaleX = vk.renderScaleY = 1.0f;

	VkRenderingAttachmentInfo color;
	Com_Memset( &color, 0, sizeof( color ) );
	color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	color.imageView = target.view;
	color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	color.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

	VkRenderingInfo info;
	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
	info.renderArea.extent.width = target.width;
	info.renderArea.extent.height = target.height;
	info.layerCount = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments = &color;

	vkCmdBeginRendering( cmd, &info );
	step.draw( cmd );
	vkCmdEndRendering( cmd );

	if ( step.zone >= 0 )
		vk_gpu_zone_end();
}

bool vkScreenGraph::stale( const vkScreenDesc_t &desc ) const
{
	if ( !m_built || desc.imageCount != m_imageCount || desc.stepCount != m_stepCount )
		return true;

	for ( uint32_t k = 0; k < desc.imageCount; k++ ) {
		const vkScreenImage_t &a = desc.images[k];
		const vkScreenImage_t &b = m_images[k];
		if ( a.image != b.image || a.view != b.view || a.format != b.format
			|| a.width != b.width || a.height != b.height
			|| a.layout != b.layout || a.lastStage != b.lastStage || a.lastAccess != b.lastAccess
			|| a.outLayout != b.outLayout || a.outStage != b.outStage || a.outAccess != b.outAccess
			|| a.aspect != b.aspect || a.readLayout != b.readLayout )
			return true;
	}

	for ( uint32_t i = 0; i < desc.stepCount; i++ ) {
		const vkScreenStep_t &a = desc.steps[i];
		const vkScreenStep_t &b = m_steps[i];
		if ( a.target != b.target || a.readCount != b.readCount || a.draw != b.draw || a.transfer != b.transfer || a.zone != b.zone )
			return true;
		for ( uint32_t r = 0; r < a.readCount && r < ARRAY_LEN( a.reads ); r++ ) {
			if ( a.reads[r] != b.reads[r] )
				return true;
		}
	}

	return false;
}

bool vkScreenGraph::build( const vkScreenDesc_t &desc )
{
	m_name = desc.name;
	m_imageCount = 0;
	m_stepCount = 0;

	if ( desc.imageCount == 0 || desc.imageCount > kMaxImages || desc.stepCount == 0 || desc.stepCount > kMaxSteps ) {
		CL_RefPrintf( PRINT_WARNING, "%s: %u image(s) and %u step(s) is not a graph this builds\n",
			desc.name, desc.imageCount, desc.stepCount );
		return false;
	}

	for ( uint32_t i = 0; i < desc.stepCount; i++ ) {
		const vkScreenStep_t &s = desc.steps[i];
		bool bad = s.target >= desc.imageCount || s.readCount > ARRAY_LEN( s.reads )
			|| ( s.draw == nullptr ) == ( s.transfer == nullptr )
			|| ( s.draw != nullptr && desc.images[s.target].view == VK_NULL_HANDLE )
			|| desc.images[s.target].aspect != VK_IMAGE_ASPECT_COLOR_BIT;
		for ( uint32_t r = 0; !bad && r < s.readCount; r++ )
			bad = s.reads[r] >= desc.imageCount || s.reads[r] == s.target;
		if ( bad ) {
			CL_RefPrintf( PRINT_WARNING, "%s: step \"%s\" names an image it cannot use\n", desc.name, s.name );
			return false;
		}
	}

	for ( uint32_t k = 0; k < desc.imageCount; k++ )
		m_images[k] = desc.images[k];
	for ( uint32_t i = 0; i < desc.stepCount; i++ )
		m_steps[i] = desc.steps[i];
	m_imageCount = desc.imageCount;
	m_stepCount = desc.stepCount;

	rg::Graph &g = m_graph;
	g.reset();

	rg::ResourceHandle images[kMaxImages];
	for ( uint32_t k = 0; k < m_imageCount; k++ ) {
		const vkScreenImage_t &img = m_images[k];
		rg::TextureDesc td;
		td.width = img.width;
		td.height = img.height;
		td.format = img.format;	// imports are never aliased; the description is for the reader
		td.usage = ( img.aspect & VK_IMAGE_ASPECT_COLOR_BIT ) ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT : VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
		td.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
		images[k] = g.importTexture( img.name, td, img.layout, img.lastStage, img.lastAccess );
	}

	rg::PassHandle passes[kMaxSteps];
	for ( uint32_t i = 0; i < m_stepCount; i++ ) {
		const vkScreenStep_t &s = m_steps[i];
		passes[i] = g.addPass( s.name );
		if ( s.transfer ) {
			for ( uint32_t r = 0; r < s.readCount; r++ )
				g.read( passes[i], images[s.reads[r]], VK_PIPELINE_STAGE_2_TRANSFER_BIT,
					VK_ACCESS_2_TRANSFER_READ_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL );
			g.write( passes[i], images[s.target], VK_PIPELINE_STAGE_2_TRANSFER_BIT,
				VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL );
			continue;
		}
		for ( uint32_t r = 0; r < s.readCount; r++ )
			g.read( passes[i], images[s.reads[r]], VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
				VK_ACCESS_2_SHADER_SAMPLED_READ_BIT, m_images[s.reads[r]].readLayout );
		g.write( passes[i], images[s.target], VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
			VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL );
	}

	for ( uint32_t k = 0; k < m_imageCount; k++ )
		g.exportTexture( images[k], m_images[k].outStage, m_images[k].outAccess, m_images[k].outLayout );

	if ( !g.compile() ) {
		CL_RefPrintf( PRINT_WARNING, "%s: the render graph did not compile: %s\n", desc.name, g.lastError().c_str() );
		return false;
	}

	rg::Executor &ex = m_exec;
	ex.reset( g );
	for ( uint32_t k = 0; k < m_imageCount; k++ ) {
		if ( m_images[k].image != VK_NULL_HANDLE )
			ex.bindImage( images[k], m_images[k].image, m_images[k].aspect );
	}
	for ( uint32_t i = 0; i < m_stepCount; i++ ) {
		m_contexts[i] = PassContext{ this, i };
		ex.setPass( passes[i], record, &m_contexts[i] );
	}

	CL_RefPrintf( PRINT_DEVELOPER, "%s: render graph of %u pass(es) compiled\n", desc.name, (unsigned)g.order().size() );
	return true;
}

bool vkScreenGraph::run( const vkScreenDesc_t &desc, VkCommandBuffer cmd )
{
	// Compiled when the images it names are new - the first frame, and after
	// every vid_restart or resize that recreated the attachments - or when the
	// caller asks for different steps.
	if ( stale( desc ) ) {
		m_ok = build( desc );
		m_built = true;
		m_saidRun = false;
		if ( !m_ok ) {
			// Remembered as it was asked for, so a graph that cannot be built
			// is said once and not rebuilt every frame.
			m_imageCount = desc.imageCount <= kMaxImages ? desc.imageCount : 0;
			m_stepCount = desc.stepCount <= kMaxSteps ? desc.stepCount : 0;
			for ( uint32_t k = 0; k < m_imageCount; k++ )
				m_images[k] = desc.images[k];
			for ( uint32_t i = 0; i < m_stepCount; i++ )
				m_steps[i] = desc.steps[i];
		}
	}
	if ( !m_ok )
		return false;

	if ( !m_exec.execute( m_graph, cmd, vk_screen_graph_barrier, nullptr ) ) {
		// A graph that compiled and then cannot run is a binding left out. The
		// failure comes before a pass is called, so nothing is left open.
		if ( !m_saidRun ) {
			m_saidRun = true;
			CL_RefPrintf( PRINT_WARNING, "%s: %s\n", m_name, m_exec.lastError().c_str() );
		}
		return false;
	}
	return true;
}
