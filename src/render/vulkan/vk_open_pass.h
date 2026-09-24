/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// A pass on the render graph whose drawing the backend records itself (RG-01,
// RG-12): the shadow map, the scene's passes, the screen map, the cube map
// faces. Their draws are the surface loop, which runs between two calls rather
// than inside a callback, so the pass is left OPEN between them:
//
//   begin()  the barriers that get every attachment into its attachment
//            layout, then vkCmdBeginRendering;
//   end()    vkCmdEndRendering, then the barriers that hand every attachment
//            on in the state the caller promised.
//
// The graph is one pass that writes every attachment, compiled when the images
// change; a frame records the two dependencies it derived and allocates
// nothing. vk_end_render_pass ends whichever kind of pass is open, so the
// surface code that calls it does not need to know.
//
// A colour attachment may resolve into a single-sample image at the end of the
// pass - the multisampled scene into the colour buffer everything after it
// samples. The resolve target is written whole, so it always comes in
// undefined.

#ifndef VK_OPEN_PASS_H
#define VK_OPEN_PASS_H

#include "rg_execute.h"

struct vkPassAttachment_t
{
	const char				*name;
	VkImage					image;
	VkImageView				view;
	VkFormat				format;
	VkImageAspectFlags		aspect;			// colour, or depth with or without stencil

	// The array layers it covers - one face of a cube map; 0 and 0 for all of
	// them. Always the first mip level: an attachment is drawn at one.
	uint32_t				baseLayer;
	uint32_t				layerCount;

	// How it arrives: its layout, and what last touched it outside the graph.
	VkImageLayout			layout;
	VkPipelineStageFlags2	lastStage;
	VkAccessFlags2			lastAccess;

	// What the pass does with it. The stencil ops count only when the aspect
	// has a stencil; a resolve target's ops count not at all.
	VkAttachmentLoadOp		loadOp;
	VkAttachmentStoreOp		storeOp;
	VkAttachmentLoadOp		stencilLoadOp;
	VkAttachmentStoreOp		stencilStoreOp;
	VkClearValue			clear;

	// And what the frame after the pass wants of it.
	VkImageLayout			outLayout;
	VkPipelineStageFlags2	outStage;
	VkAccessFlags2			outAccess;
};

struct vkOpenPassDesc_t
{
	const char					*name;
	uint32_t					width, height;	// the render area, from the origin
	const vkPassAttachment_t	*color;
	uint32_t					colorCount;
	const vkPassAttachment_t	*depth;			// NULL for none

	// [colorCount]: what each colour attachment resolves into, an entry with
	// no image for none; or NULL when nothing resolves.
	const vkPassAttachment_t	*resolve;

	// Multiview: bit i draws into array layer i of every attachment, the
	// pipelines built with the same mask and gl_ViewIndex telling the shaders
	// which - the cube map's prefilter, all six faces in one draw. 0 for an
	// ordinary pass of one layer.
	uint32_t					viewMask;
};

class vkOpenPass
{
public:
	// Records the barriers in and begins rendering, compiling first if the
	// attachments are new. Rendering is begun even when the barriers could not
	// be derived - the draws that follow need a pass to land in, and the
	// validation layer names what went wrong more precisely than a skipped
	// frame would; the reason is said once.
	void begin( const vkOpenPassDesc_t &desc, VkCommandBuffer cmd );

	// Ends rendering and records the barriers out.
	void end( VkCommandBuffer cmd );

	static constexpr uint32_t kMaxColor = 2;

private:
	bool stale( const vkOpenPassDesc_t &desc ) const;
	bool build( const vkOpenPassDesc_t &desc );
	void say( const char *what, const std::string &why );

	rg::Graph			m_graph;
	rg::Executor		m_exec;
	rg::PassHandle		m_pass = rg::kInvalidHandle;
	const char			*m_name = "";
	uint32_t			m_width = 0, m_height = 0;
	vkPassAttachment_t	m_color[kMaxColor] {};
	vkPassAttachment_t	m_resolve[kMaxColor] {};
	bool				m_hasResolve[kMaxColor] {};
	uint32_t			m_colorCount = 0;
	vkPassAttachment_t	m_depth {};
	bool				m_hasDepth = false;
	bool				m_built = false;
	bool				m_ok = false;
	bool				m_said = false;
};

#endif // VK_OPEN_PASS_H
