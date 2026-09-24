/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Full-screen passes on the render graph, one colour target each (RG-01,
// RG-12): the tone map, the occlusion term and its blur, the screenshot
// capture.
//
// The caller names the images - how each one arrives and how the frame after
// the graph wants it - and the steps: which image a step renders into and
// which it samples. Every step draws with dynamic rendering straight on its
// target's view, nothing loaded, and the barriers between the steps and on
// the way in and out are compile()'s. The draw callback binds, pushes and
// draws; the rendering is begun and ended around it.
//
// Compiled once, when the images it names are (re)created or the steps
// change; a frame only executes it, and allocates nothing.
//
// The blur chains keep their own vkBlurGraph: the same idea, with the chain's
// shape - halving sizes, one pipeline per step - built in.

#ifndef VK_SCREEN_GRAPH_H
#define VK_SCREEN_GRAPH_H

#include "rg_execute.h"

struct vkScreenImage_t
{
	const char				*name;
	VkImage					image;
	VkImageView				view;			// only a target needs one
	VkFormat				format;
	uint32_t				width, height;

	// How it arrives: its layout, and what last touched it outside the graph.
	VkImageLayout			layout;
	VkPipelineStageFlags2	lastStage;
	VkAccessFlags2			lastAccess;

	// And what the frame after the graph wants of it.
	VkImageLayout			outLayout;
	VkPipelineStageFlags2	outStage;
	VkAccessFlags2			outAccess;

	// What its barriers name, and the layout a step samples it in. Colour and
	// SHADER_READ_ONLY from both helpers below; a depth buffer read as a
	// texture sets both (vk_depth_resolve).
	VkImageAspectFlags		aspect;
	VkImageLayout			readLayout;
};

struct vkScreenStep_t
{
	const char	*name;
	int			zone;					// VKZ_* around the step, or -1 for none
	uint32_t	target;					// index into the images
	uint32_t	reads[2];				// indices into the images, sampled
	uint32_t	readCount;
	void		( *draw )( VkCommandBuffer cmd );
};

struct vkScreenDesc_t
{
	const char				*name;		// for the warnings
	const vkScreenImage_t	*images;
	uint32_t				imageCount;
	const vkScreenStep_t	*steps;
	uint32_t				stepCount;
};

// An image a render pass outside the graph has just written and left sampled:
// the scene's colour after the main pass, the resolved depth. Handed on
// sampled.
vkScreenImage_t vk_screen_written( const char *name, VkImage image, VkFormat format, uint32_t width, uint32_t height );

// An image the graph renders into and the frame samples afterwards - the pass
// that follows this frame and the graph itself the next. Arrives and leaves
// sampled, which is also how vk_create_attachments makes it.
vkScreenImage_t vk_screen_target( const char *name, VkImage image, VkImageView view, VkFormat format, uint32_t width, uint32_t height );

class vkScreenGraph
{
public:
	// Records the steps into cmd, compiling first if the images or the steps
	// are new. False when it could not: the frame goes without them, and the
	// reason has been said once.
	bool run( const vkScreenDesc_t &desc, VkCommandBuffer cmd );

	static constexpr uint32_t kMaxImages = 4;
	static constexpr uint32_t kMaxSteps = 4;

private:
	bool stale( const vkScreenDesc_t &desc ) const;
	bool build( const vkScreenDesc_t &desc );

	struct PassContext
	{
		const vkScreenGraph	*self;
		uint32_t			step;
	};

	static void record( VkCommandBuffer cmd, void *user );

	rg::Graph			m_graph;
	rg::Executor		m_exec;
	const char			*m_name = "";
	vkScreenImage_t		m_images[kMaxImages] {};
	vkScreenStep_t		m_steps[kMaxSteps] {};
	uint32_t			m_imageCount = 0;
	uint32_t			m_stepCount = 0;
	PassContext			m_contexts[kMaxSteps] {};
	bool				m_built = false;
	bool				m_ok = false;
	bool				m_saidRun = false;
};

#endif // VK_SCREEN_GRAPH_H
