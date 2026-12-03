/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// A blur chain on the render graph - the shape bloom and dynamic glow share
// (RG-01, RG-12).
//
// Image 0 is where the chain starts. Either the chain makes it itself - an
// extract pass samples a source image the graph does not own into it - or a
// render pass outside the graph already wrote it (the glow's scene pass).
// Then one full-screen step per further image: step i samples image i and
// writes image i + 1, horizontal on even steps and vertical on odd ones. Every
// step draws with dynamic rendering straight on its image's view; the
// barriers between them are compile()'s.
//
// Every image comes in sampled and goes back out sampled: the blend pass that
// follows the chain samples the vertical results, and the next frame imports
// all of them assuming exactly that - which is also how vk_create_attachments
// creates them.
//
// Compiled once, when the images it names are (re)created; a frame only
// executes it, and allocates nothing.

#ifndef VK_BLUR_GRAPH_H
#define VK_BLUR_GRAPH_H

#include "rg_execute.h"

struct vkBlurChain_t
{
	const char				*name;			// for the graph's pass names and the warnings
	int						zone;			// VKZ_* around each pass, or -1 for none
	uint32_t				images;			// 1 + 2 * VK_NUM_BLUR_PASSES
	const VkImage			*image;			// [images]
	const VkImageView		*view;			// [images]
	const VkDescriptorSet	*descriptor;	// [images]: descriptor k samples image k
	const VkPipeline		*blur;			// [images - 1]: step i writes image i + 1
	VkFormat				format;
	uint32_t				width, height;	// image 0; each horizontal step halves

	// The extract, when the chain makes image 0 itself: its pipeline (by
	// address - pipelines are rebuilt when their settings change), the source
	// it samples and the descriptor that samples it. NULL when a render pass
	// outside the graph wrote image 0.
	const VkPipeline		*extract;
	VkImage					source;
	const VkDescriptorSet	*sourceDescriptor;
};

class vkBlurGraph
{
public:
	// Records the chain into cmd, compiling it first if the images are new.
	// False when it could not: the frame goes without this effect, and the
	// reason has been said once.
	bool run( const vkBlurChain_t &chain, VkCommandBuffer cmd );

private:
	bool stale( const vkBlurChain_t &chain ) const;
	bool build( const vkBlurChain_t &chain );

	struct PassContext
	{
		const vkBlurGraph	*self;
		uint32_t			step;	// 0 is the extract when there is one
	};

	static void recordExtract( VkCommandBuffer cmd, void *user );
	static void recordBlur( VkCommandBuffer cmd, void *user );
	void beginRendering( VkCommandBuffer cmd, uint32_t image ) const;
	void imageSize( uint32_t image, uint32_t *width, uint32_t *height ) const;

	static constexpr uint32_t kMaxImages = 16;

	rg::Graph			m_graph;
	rg::Executor		m_exec;
	vkBlurChain_t		m_chain {};
	PassContext			m_contexts[kMaxImages] {};
	VkImage				m_builtImages[kMaxImages] {};
	VkImageView			m_builtViews[kMaxImages] {};
	uint32_t			m_builtCount = 0;
	uint32_t			m_builtWidth = 0;
	uint32_t			m_builtHeight = 0;
	VkFormat			m_builtFormat = VK_FORMAT_UNDEFINED;
	bool				m_builtExtract = false;
	bool				m_built = false;
	VkImage				m_sourceFor = VK_NULL_HANDLE;
	bool				m_ok = false;
	bool				m_saidRun = false;
};

#endif // VK_BLUR_GRAPH_H
