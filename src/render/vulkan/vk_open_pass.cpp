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
#include "vk_open_pass.h"

static void vk_open_pass_barrier( VkCommandBuffer cmd, const VkDependencyInfo *dependency, void * )
{
	vkCmdPipelineBarrier2( cmd, dependency );
}

// Whether the pass needs what is already in the attachment. One that does not
// comes in undefined, and the driver may skip keeping it. A depth-stencil image
// has one layout for both aspects, so either one being loaded keeps both.
static bool vk_keeps_contents( const vkPassAttachment_t &a )
{
	return a.loadOp == VK_ATTACHMENT_LOAD_OP_LOAD
		|| ( ( a.aspect & VK_IMAGE_ASPECT_STENCIL_BIT ) && a.stencilLoadOp == VK_ATTACHMENT_LOAD_OP_LOAD );
}

static bool vk_same_attachment( const vkPassAttachment_t &a, const vkPassAttachment_t &b )
{
	// What the graph was compiled from. The load and store ops and the clear
	// value are read at begin() every time, so they may change freely - as long
	// as whether the contents are kept does not.
	return a.image == b.image && a.view == b.view && a.format == b.format && a.aspect == b.aspect
		&& a.baseLayer == b.baseLayer && a.layerCount == b.layerCount
		&& a.layout == b.layout && a.lastStage == b.lastStage && a.lastAccess == b.lastAccess
		&& vk_keeps_contents( a ) == vk_keeps_contents( b )
		&& a.outLayout == b.outLayout && a.outStage == b.outStage && a.outAccess == b.outAccess;
}

static bool vk_has_resolve( const vkOpenPassDesc_t &desc, uint32_t i )
{
	return desc.resolve != nullptr && desc.resolve[i].image != VK_NULL_HANDLE;
}

bool vkOpenPass::stale( const vkOpenPassDesc_t &desc ) const
{
	if ( !m_built || desc.colorCount != m_colorCount || ( desc.depth != nullptr ) != m_hasDepth
		|| desc.width != m_width || desc.height != m_height )
		return true;
	for ( uint32_t i = 0; i < desc.colorCount && i < kMaxColor; i++ ) {
		if ( !vk_same_attachment( desc.color[i], m_color[i] ) )
			return true;
		const bool r = vk_has_resolve( desc, i );
		if ( r != m_hasResolve[i] || ( r && !vk_same_attachment( desc.resolve[i], m_resolve[i] ) ) )
			return true;
	}
	if ( desc.depth && !vk_same_attachment( *desc.depth, m_depth ) )
		return true;
	return false;
}

void vkOpenPass::say( const char *what, const std::string &why )
{
	if ( m_said )
		return;
	m_said = true;
	CL_RefPrintf( PRINT_WARNING, "%s: %s: %s\n", m_name, what, why.c_str() );
}

bool vkOpenPass::build( const vkOpenPassDesc_t &desc )
{
	// Remembered first, as asked for, so a pass that cannot be built is said
	// once and not rebuilt every frame.
	m_name = desc.name;
	m_width = desc.width;
	m_height = desc.height;
	m_colorCount = desc.colorCount;
	m_hasDepth = desc.depth != nullptr;
	for ( uint32_t i = 0; i < desc.colorCount && i < kMaxColor; i++ ) {
		m_color[i] = desc.color[i];
		m_hasResolve[i] = vk_has_resolve( desc, i );
		if ( m_hasResolve[i] )
			m_resolve[i] = desc.resolve[i];
	}
	if ( desc.depth )
		m_depth = *desc.depth;

	if ( desc.colorCount > kMaxColor || ( desc.colorCount == 0 && desc.depth == nullptr ) ) {
		CL_RefPrintf( PRINT_WARNING, "%s: %u colour attachment(s)%s is not a pass this builds\n",
			desc.name, desc.colorCount, desc.depth ? " and a depth" : "" );
		return false;
	}

	rg::Graph &g = m_graph;
	g.reset();

	enum { kColor, kResolve, kDepth };
	rg::ResourceHandle handles[2 * kMaxColor + 1];
	const vkPassAttachment_t *all[2 * kMaxColor + 1];
	int role[2 * kMaxColor + 1];
	uint32_t count = 0;
	for ( uint32_t i = 0; i < m_colorCount; i++ ) {
		all[count] = &m_color[i];
		role[count++] = kColor;
		if ( m_hasResolve[i] ) {
			all[count] = &m_resolve[i];
			role[count++] = kResolve;
		}
	}
	if ( m_hasDepth ) {
		all[count] = &m_depth;
		role[count++] = kDepth;
	}

	for ( uint32_t k = 0; k < count; k++ ) {
		const vkPassAttachment_t &a = *all[k];

		rg::TextureDesc td;
		td.width = desc.width;
		td.height = desc.height;
		td.format = a.format;	// imports are never aliased; the description is for the reader
		td.usage = ( role[k] == kDepth ) ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;

		// A resolve target is written whole; anything else keeps its contents
		// only if the pass loads them.
		const VkImageLayout in = ( role[k] != kResolve && vk_keeps_contents( a ) ) ? a.layout : VK_IMAGE_LAYOUT_UNDEFINED;
		handles[k] = g.importTexture( a.name, td, in, a.lastStage, a.lastAccess );
	}

	m_pass = g.addPass( desc.name );
	for ( uint32_t k = 0; k < count; k++ ) {
		if ( role[k] == kDepth ) {
			g.write( m_pass, handles[k],
				VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT,
				VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
				VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL );
		} else {
			// The resolve is a colour-output write too, in synchronization2.
			g.write( m_pass, handles[k], VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
				VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
				VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL );
		}
	}
	for ( uint32_t k = 0; k < count; k++ )
		g.exportTexture( handles[k], all[k]->outStage, all[k]->outAccess, all[k]->outLayout );

	if ( !g.compile() ) {
		CL_RefPrintf( PRINT_WARNING, "%s: the render graph did not compile: %s\n", desc.name, g.lastError().c_str() );
		return false;
	}

	m_exec.reset( g );
	for ( uint32_t k = 0; k < count; k++ )
		m_exec.bindImage( handles[k], all[k]->image, all[k]->aspect, 1,
			all[k]->layerCount ? all[k]->layerCount : VK_REMAINING_ARRAY_LAYERS, all[k]->baseLayer );

	CL_RefPrintf( PRINT_DEVELOPER, "%s: open pass of %u attachment(s) compiled\n", desc.name, count );
	return true;
}

static void vk_fill_attachment( VkRenderingAttachmentInfo *info, const vkPassAttachment_t &a, VkImageLayout layout )
{
	Com_Memset( info, 0, sizeof( *info ) );
	info->sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	info->imageView = a.view;
	info->imageLayout = layout;
	info->loadOp = a.loadOp;
	info->storeOp = a.storeOp;
	info->clearValue = a.clear;
}

void vkOpenPass::begin( const vkOpenPassDesc_t &desc, VkCommandBuffer cmd )
{
	if ( stale( desc ) ) {
		m_ok = build( desc );
		m_built = true;
		m_said = false;
	}
	if ( m_ok && !m_exec.recordBefore( m_graph, m_pass, cmd, vk_open_pass_barrier, nullptr ) )
		say( "the way in", m_exec.lastError() );

	VkRenderingAttachmentInfo color[kMaxColor];
	VkRenderingAttachmentInfo depth, stencil;
	const uint32_t colorCount = desc.colorCount < kMaxColor ? desc.colorCount : kMaxColor;

	for ( uint32_t i = 0; i < colorCount; i++ ) {
		vk_fill_attachment( &color[i], desc.color[i], VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL );
		if ( vk_has_resolve( desc, i ) ) {
			color[i].resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
			color[i].resolveImageView = desc.resolve[i].view;
			color[i].resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		}
	}

	VkRenderingInfo info;
	Com_Memset( &info, 0, sizeof( info ) );
	info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
	info.renderArea.extent.width = desc.width;
	info.renderArea.extent.height = desc.height;
	info.layerCount = 1;	// ignored when a view mask is given
	info.viewMask = desc.viewMask;
	info.colorAttachmentCount = colorCount;
	info.pColorAttachments = colorCount ? color : nullptr;

	if ( desc.depth ) {
		vk_fill_attachment( &depth, *desc.depth, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL );
		info.pDepthAttachment = &depth;

		// The same view for the stencil when the format has one, with the
		// stencil's own ops; a depth-only format must not name a stencil
		// attachment at all.
		if ( desc.depth->aspect & VK_IMAGE_ASPECT_STENCIL_BIT ) {
			stencil = depth;
			stencil.loadOp = desc.depth->stencilLoadOp;
			stencil.storeOp = desc.depth->stencilStoreOp;
			info.pStencilAttachment = &stencil;
		}
	}

	vkCmdBeginRendering( cmd, &info );
}

void vkOpenPass::end( VkCommandBuffer cmd )
{
	vkCmdEndRendering( cmd );

	if ( m_ok && !m_exec.recordExports( m_graph, cmd, vk_open_pass_barrier, nullptr ) )
		say( "the way out", m_exec.lastError() );
}
