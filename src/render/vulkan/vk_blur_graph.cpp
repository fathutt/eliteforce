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
#include "vk_blur_graph.h"
#include "vk_device_pick.h"

static void vk_blur_graph_barrier( VkCommandBuffer cmd, const VkDependencyInfo *dependency, void * )
{
	vkCmdPipelineBarrier2( cmd, dependency );
}

void vkBlurGraph::imageSize( uint32_t image, uint32_t *width, uint32_t *height ) const
{
	// Image 0 at the chain's size; each blur pair after it halves, clamped to
	// at least 1x1 so tiny windows never create zero-sized render areas.
	*width = vk_blur_mip_extent( m_chain.width, image );
	*height = vk_blur_mip_extent( m_chain.height, image );
}

// One colour attachment, the whole image, nothing loaded: every pixel is
// written by the full-screen quad that follows.
void vkBlurGraph::beginRendering( VkCommandBuffer cmd, uint32_t image ) const
{
	uint32_t width, height;
	imageSize( image, &width, &height );

	vk.renderWidth = width;
	vk.renderHeight = height;
	vk.renderScaleX = vk.renderScaleY = 1.0f;

	VkRenderingAttachmentInfo color;
	Com_Memset( &color, 0, sizeof( color ) );
	color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	color.imageView = m_chain.view[image];
	color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	color.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
	color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

	VkRenderingInfo info;
	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
	info.renderArea.extent.width = width;
	info.renderArea.extent.height = height;
	info.layerCount = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments = &color;

	vkCmdBeginRendering( cmd, &info );
}

void vkBlurGraph::recordExtract( VkCommandBuffer cmd, void *user )
{
	const PassContext *ctx = (const PassContext *)user;
	const vkBlurChain_t &c = ctx->self->m_chain;

	if ( c.zone >= 0 )
		vk_gpu_zone_begin( c.zone );
	ctx->self->beginRendering( cmd, 0 );
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, *c.extract );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, c.sourceDescriptor, 0, NULL );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
	vkCmdEndRendering( cmd );
	if ( c.zone >= 0 )
		vk_gpu_zone_end();
}

void vkBlurGraph::recordBlur( VkCommandBuffer cmd, void *user )
{
	const PassContext *ctx = (const PassContext *)user;
	const vkBlurChain_t &c = ctx->self->m_chain;
	const uint32_t i = ctx->step;

	if ( c.zone >= 0 )
		vk_gpu_zone_begin( c.zone );
	ctx->self->beginRendering( cmd, i + 1 );
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, c.blur[i] );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &c.descriptor[i], 0, NULL );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
	vkCmdEndRendering( cmd );
	if ( c.zone >= 0 )
		vk_gpu_zone_end();
}

bool vkBlurGraph::build( const vkBlurChain_t &chain )
{
	m_chain = chain;
	if ( chain.images < 2 || chain.images > kMaxImages ) {
		CL_RefPrintf( PRINT_WARNING, "%s: a blur chain of %u image(s) is not one this builds\n", chain.name, chain.images );
		return false;
	}

	rg::Graph &g = m_graph;
	g.reset();

	const VkPipelineStageFlags2 fragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
	const VkPipelineStageFlags2 colorOut = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
	const VkAccessFlags2 sampled = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
	const VkAccessFlags2 colorWrite = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
	const VkImageLayout read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
	const VkImageLayout attachment = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

	rg::TextureDesc desc;
	desc.format = chain.format;	// imports are never aliased; the description is for the reader
	desc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;

	// Where image 0 comes from decides how it is imported: sampled last frame
	// when the chain writes it itself, or just written by the scene pass
	// outside the graph - left sampled by that pass's final layout, its colour
	// write the last access.
	const bool extracts = chain.extract != NULL;

	rg::ResourceHandle source = rg::kInvalidHandle;
	if ( extracts ) {
		desc.width = chain.width;
		desc.height = chain.height;
		source = g.importTexture( va( "%s source", chain.name ), desc, read, colorOut, colorWrite );
	}

	rg::ResourceHandle images[kMaxImages];
	for ( uint32_t k = 0; k < chain.images; k++ ) {
		imageSize( k, &desc.width, &desc.height );
		if ( k == 0 && !extracts ) {
			images[k] = g.importTexture( va( "%s %u", chain.name, k ), desc, read, colorOut, colorWrite );
		} else {
			// Written whole before anything reads it, so nothing in it is
			// wanted: in from UNDEFINED, after whatever read or wrote this
			// aliased memory last (vk_attachments.cpp, RG-04).
			images[k] = g.importTexture( va( "%s %u", chain.name, k ), desc, VK_IMAGE_LAYOUT_UNDEFINED,
				VK_ISLAND_SRC_STAGES, VK_ISLAND_SRC_ACCESS );
		}
	}

	rg::PassHandle passes[kMaxImages];
	rg::PassHandle extractPass = rg::kInvalidHandle;
	if ( extracts ) {
		extractPass = g.addPass( va( "%s extract", chain.name ) );
		g.read( extractPass, source, fragment, sampled, read );
		g.write( extractPass, images[0], colorOut, colorWrite, attachment );
	}
	for ( uint32_t i = 0; i + 1 < chain.images; i++ ) {
		passes[i] = g.addPass( va( "%s blur %u", chain.name, i ) );
		g.read( passes[i], images[i], fragment, sampled, read );
		g.write( passes[i], images[i + 1], colorOut, colorWrite, attachment );
	}

	for ( uint32_t k = 0; k < chain.images; k++ )
		g.exportTexture( images[k], fragment, sampled, read );

	if ( !g.compile() ) {
		CL_RefPrintf( PRINT_WARNING, "%s: the render graph did not compile: %s\n", chain.name, g.lastError().c_str() );
		return false;
	}

	rg::Executor &ex = m_exec;
	ex.reset( g );
	if ( extracts ) {
		ex.bindImage( source, chain.source, VK_IMAGE_ASPECT_COLOR_BIT );
		m_contexts[0] = PassContext{ this, 0 };
		ex.setPass( extractPass, recordExtract, &m_contexts[0] );
	}
	for ( uint32_t k = 0; k < chain.images; k++ )
		ex.bindImage( images[k], chain.image[k], VK_IMAGE_ASPECT_COLOR_BIT );
	for ( uint32_t i = 0; i + 1 < chain.images; i++ ) {
		m_contexts[i + 1] = PassContext{ this, i };
		ex.setPass( passes[i], recordBlur, &m_contexts[i + 1] );
	}

	CL_RefPrintf( PRINT_DEVELOPER, "%s: render graph of %u pass(es) compiled\n", chain.name, (unsigned)g.order().size() );
	return true;
}

bool vkBlurGraph::stale( const vkBlurChain_t &chain ) const
{
	const bool extracts = chain.extract != NULL;
	const VkImage source = extracts ? chain.source : VK_NULL_HANDLE;

	if ( !m_built || m_builtCount != chain.images || m_builtWidth != chain.width
		|| m_builtHeight != chain.height || m_builtFormat != chain.format
		|| m_builtExtract != extracts || m_sourceFor != source ) {
		return true;
	}

	for ( uint32_t k = 0; k < chain.images && k < kMaxImages; k++ ) {
		if ( m_builtImages[k] != chain.image[k] || m_builtViews[k] != chain.view[k] ) {
			return true;
		}
	}

	return false;
}

bool vkBlurGraph::run( const vkBlurChain_t &chain, VkCommandBuffer cmd )
{
	// Compiled when any image, view, format, or size changes - handles driver
	// handle reuse across resize / vid_restart (FND-121).
	if ( stale( chain ) ) {
		const bool extracts = chain.extract != NULL;
		m_ok = build( chain );
		m_built = true;
		m_builtCount = chain.images;
		m_builtWidth = chain.width;
		m_builtHeight = chain.height;
		m_builtFormat = chain.format;
		m_builtExtract = extracts;
		m_sourceFor = extracts ? chain.source : VK_NULL_HANDLE;
		for ( uint32_t k = 0; k < chain.images && k < kMaxImages; k++ ) {
			m_builtImages[k] = chain.image[k];
			m_builtViews[k] = chain.view[k];
		}
		m_saidRun = false;
	}
	if ( !m_ok )
		return false;

	if ( !m_exec.execute( m_graph, cmd, vk_blur_graph_barrier, NULL ) ) {
		// A graph that compiled and then cannot run is a binding left out. The
		// failure comes before a pass is called, so nothing is left open.
		if ( !m_saidRun ) {
			m_saidRun = true;
			CL_RefPrintf( PRINT_WARNING, "%s: %s\n", chain.name, m_exec.lastError().c_str() );
		}
		return false;
	}
	return true;
}
