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
#include "rg_execute.h"

/*
THE BLOOM CHAIN RUNS ON THE RENDER GRAPH - RG-01's first consumer, RG-12's first
passes on dynamic rendering.

The extract and every blur step are graph passes now. Each one begins rendering
straight on the bloom image's view - no VkRenderPass, no VkFramebuffer, and none
of the 1 + 2 * VK_NUM_BLUR_PASSES of each this chain used to create and rebuild
on every swapchain restart - and what happens BETWEEN them is compile()'s: which
image moves from sampled to attachment and back, and which write has to be
visible to which read. Nobody writes an old layout from memory here.

What the graph does not own yet, it imports and exports:

  the scene colour  comes in as the main pass left it - sampled layout, its
                    colour write the last thing that touched it;
  the bloom images  come in sampled, as the last frame left them, and every one
                    of them goes back out sampled: the blend pass samples the
                    vertical results this frame, and next frame imports them all
                    again assuming exactly that.

The blend itself stays in its render pass for now: it draws into the main
framebuffer, and that one moves with the rest of the frame.

Built once, not per frame. The chain's shape only changes when the attachments
do, so the graph is compiled when the bloom images are (re)created and each
frame only executes it - which allocates nothing.
*/
namespace
{
	constexpr uint32_t kBloomImages = 1 + VK_NUM_BLUR_PASSES * 2;

	struct BloomGraph
	{
		rg::Graph		graph;
		rg::Executor	exec;
		VkImage			builtFor = VK_NULL_HANDLE;	// bloom_image[0] it was compiled for
		VkImage			sceneFor = VK_NULL_HANDLE;	// and color_image
		bool			ok = false;
	};
	BloomGraph s_bloom;

	void BloomBarrier( VkCommandBuffer cmd, const VkDependencyInfo *dependency, void * )
	{
		vkCmdPipelineBarrier2( cmd, dependency );
	}

	void BloomSize( uint32_t image, uint32_t *width, uint32_t *height )
	{
		// Image 0 is the extract, at the capture size; each blur pair after it
		// halves - the sizes vk_create_attachments made them.
		*width = gls.captureWidth;
		*height = gls.captureHeight;
		if ( image > 0 ) {
			const uint32_t level = ( image - 1 ) / 2;
			*width = gls.captureWidth / ( 2u << level );
			*height = gls.captureHeight / ( 2u << level );
		}
	}

	// One colour attachment, whole image, nothing loaded: every pixel of a
	// bloom image is written by the full-screen quad that follows.
	void BloomBeginRendering( VkCommandBuffer cmd, uint32_t image )
	{
		uint32_t width, height;
		BloomSize( image, &width, &height );

		vk.renderWidth = width;
		vk.renderHeight = height;
		vk.renderScaleX = vk.renderScaleY = 1.0f;

		VkRenderingAttachmentInfo color;
		Com_Memset( &color, 0, sizeof( color ) );
		color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		color.imageView = vk.bloom_image_view[image];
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

	void BloomExtractPass( VkCommandBuffer cmd, void * )
	{
		vk_gpu_zone_begin( VKZ_BLOOM );
		BloomBeginRendering( cmd, 0 );
		vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_extract_pipeline );
		vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.color_descriptor, 0, NULL );
		vkCmdDraw( cmd, 4, 1, 0, 0 );
		vkCmdEndRendering( cmd );
		vk_gpu_zone_end();
	}

	// Blur step i reads bloom image i and writes image i + 1: horizontal on the
	// even steps, vertical on the odd ones, halving at every horizontal.
	void BloomBlurPass( VkCommandBuffer cmd, void *user )
	{
		const uint32_t i = (uint32_t)(uintptr_t)user;

		vk_gpu_zone_begin( VKZ_BLOOM );
		BloomBeginRendering( cmd, i + 1 );
		vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_blur_pipeline[i] );
		vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.bloom_image_descriptor[i], 0, NULL );
		vkCmdDraw( cmd, 4, 1, 0, 0 );
		vkCmdEndRendering( cmd );
		vk_gpu_zone_end();
	}

	bool BloomBuild( void )
	{
		rg::Graph &g = s_bloom.graph;
		g.reset();

		const VkPipelineStageFlags2 fragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		const VkPipelineStageFlags2 colorOut = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
		const VkAccessFlags2 sampled = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
		const VkAccessFlags2 colorWrite = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
		const VkImageLayout read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		const VkImageLayout attachment = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

		rg::TextureDesc desc;
		desc.width = gls.captureWidth;
		desc.height = gls.captureHeight;
		desc.format = vk.bloom_format;	// an import is never aliased; the description is for the reader
		desc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
		const rg::ResourceHandle scene = g.importTexture( "scene colour", desc, read, colorOut, colorWrite );

		rg::ResourceHandle bloom[kBloomImages];
		for ( uint32_t k = 0; k < kBloomImages; k++ ) {
			BloomSize( k, &desc.width, &desc.height );
			desc.format = vk.bloom_format;
			bloom[k] = g.importTexture( va( "bloom %u", k ), desc, read, fragment, sampled );
		}

		rg::PassHandle passes[kBloomImages];
		passes[0] = g.addPass( "bloom extract" );
		g.read( passes[0], scene, fragment, sampled, read );
		g.write( passes[0], bloom[0], colorOut, colorWrite, attachment );
		for ( uint32_t i = 0; i < VK_NUM_BLUR_PASSES * 2; i++ ) {
			passes[i + 1] = g.addPass( va( "bloom blur %u", i ) );
			g.read( passes[i + 1], bloom[i], fragment, sampled, read );
			g.write( passes[i + 1], bloom[i + 1], colorOut, colorWrite, attachment );
		}

		for ( uint32_t k = 0; k < kBloomImages; k++ ) {
			g.exportTexture( bloom[k], fragment, sampled, read );
		}

		if ( !g.compile() ) {
			CL_RefPrintf( PRINT_WARNING, "bloom: the render graph did not compile: %s\n", g.lastError().c_str() );
			return false;
		}

		rg::Executor &ex = s_bloom.exec;
		ex.reset( g );
		ex.bindImage( scene, vk.color_image, VK_IMAGE_ASPECT_COLOR_BIT );
		for ( uint32_t k = 0; k < kBloomImages; k++ ) {
			ex.bindImage( bloom[k], vk.bloom_image[k], VK_IMAGE_ASPECT_COLOR_BIT );
		}
		ex.setPass( passes[0], BloomExtractPass, NULL );
		for ( uint32_t i = 0; i < VK_NUM_BLUR_PASSES * 2; i++ ) {
			ex.setPass( passes[i + 1], BloomBlurPass, (void *)(uintptr_t)i );
		}

		CL_RefPrintf( PRINT_DEVELOPER, "bloom: render graph of %u pass(es) compiled\n", g.passCount() );
		return true;
	}
}

qboolean vk_bloom( void )
{
	uint32_t i;

	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP )
		return qfalse;

	if ( backEnd.doneBloom || !backEnd.doneSurfaces )
		return qfalse;

	// Compiled when the images it names are new - the first frame, and after
	// every vid_restart or resize that recreated the attachments.
	if ( s_bloom.builtFor != vk.bloom_image[0] || s_bloom.sceneFor != vk.color_image ) {
		s_bloom.ok = BloomBuild();
		s_bloom.builtFor = vk.bloom_image[0];
		s_bloom.sceneFor = vk.color_image;
	}
	if ( !s_bloom.ok )
		return qfalse;

	vk_end_render_pass(); // end main

	if ( !s_bloom.exec.execute( s_bloom.graph, vk.cmd->command_buffer, BloomBarrier, NULL ) ) {
		// A graph that compiled and then cannot run is a binding left out -
		// the frame has lost its bloom, and the command buffer is still in a
		// state the blend below can begin a render pass in.
		static qboolean saidOnce = qfalse;
		if ( !saidOnce ) {
			saidOnce = qtrue;
			CL_RefPrintf( PRINT_WARNING, "bloom: %s\n", s_bloom.exec.lastError().c_str() );
		}
	}

	vk_begin_post_blend_render_pass( vk.render_pass.bloom.blend, qfalse ); // begin post-bloom
	{
		VkDescriptorSet dset[VK_NUM_BLUR_PASSES];

		for ( i = 0; i < VK_NUM_BLUR_PASSES; i++ )
			dset[i] = vk.bloom_image_descriptor[(i + 1) * 2];

		// blend downscaled buffers to main fbo
		vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_blend_pipeline );
		vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_blend, 0, ARRAY_LEN(dset), dset, 0, NULL );
		vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );
	}

	if ( vk.cmd->last_pipeline != VK_NULL_HANDLE )
	{
		// restore last pipeline
		vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.cmd->last_pipeline );

		vk_update_mvp( NULL );

		// force depth range and viewport/scissor updates
		vk.cmd->depth_range = DEPTH_RANGE_COUNT;

		uint32_t offsets[VK_DESC_UNIFORM_COUNT], offset_count;

		// restore clobbered descriptor sets
		for ( i = 0; i < VK_NUM_BLUR_PASSES; i++ ) {
			if ( vk.cmd->descriptor_set.current[i] != VK_NULL_HANDLE ) {
				if ( /*i == VK_DESC_STORAGE ||*/ i == VK_DESC_UNIFORM ) {
					offset_count = 0;

					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_MAIN_BINDING];

					// not required for dot storage flare test, chances are slim thats the previous pipeline.
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_CAMERA_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_LIGHT_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_ENTITY_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_BONES_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_FOGS_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_GLOBAL_BINDING];

					vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout, i, 1, &vk.cmd->descriptor_set.current[i], offset_count, offsets );
				}
				else
					vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout, i, 1, &vk.cmd->descriptor_set.current[i], 0, NULL );
			}
		}
	}

	backEnd.doneBloom = qtrue;

	return qtrue;
}


// Half a float, as a float.
//
// The colour buffer is RGBA16F, so the one pixel that comes back is four half
// floats. Sixteen bits: a sign, five of exponent, ten of mantissa, and the two
// special exponents at each end mean what they always mean.
static float vk_half_to_float( uint16_t h )
{
	const uint32_t	sign = (uint32_t)( h & 0x8000 ) << 16;
	const uint32_t	exp = ( h >> 10 ) & 0x1f;
	const uint32_t	mant = h & 0x3ff;
	union { uint32_t u; float f; } out;

	if ( exp == 0 ) {
		// Zero, or a subnormal. Subnormals here are smaller than anything
		// exposure cares about, so they are read as the zero they nearly are.
		out.u = sign;
	}
	else if ( exp == 31 ) {
		// Infinity or not-a-number. Either would poison the average, and a
		// frame that produced one has a bigger problem than its exposure.
		out.u = sign | 0x7f800000;
	}
	else {
		out.u = sign | ( ( exp + 112 ) << 23 ) | ( mant << 13 );
	}

	return out.f;
}


/*
=================
vk_tonemap_exposure

What the curve is multiplied by, worked out from the pixel that came back.

Read at the top of a frame from the slot that frame is about to overwrite, so
what is read was written by a submission whose fence has already been waited on.
That is the difference between reading finished work and reading a race, and it
is why the value is a frame or two old.

The exposure itself is the classic key-value mapping: middle grey divided by the
average. A scene averaging 0.18 is left alone, a darker one is lifted and a
brighter one pushed down. The clamps are what stop a black room from being
amplified into noise and a white one from disappearing.

The adaptation is on the CPU because the number is already here. It is a simple
exponential approach in real time rather than in frames - a bench running at
thirty frames a second and a machine running at two hundred have to adapt at the
same speed, or the lane measures the frame rate.
=================
*/
void vk_tonemap_exposure( void )
{
	const byte	*slot;
	float		lum, target, rate;
	int			msec;

	if ( !vk.tonemapActive || vk.tonemap.readback_ptr == NULL || !r_autoExposure->integer ) {
		vk.tonemap.exposure = r_toneMapExposure->value;
		vk.tonemap.exposure_known = qfalse;
		return;
	}

	slot = vk.tonemap.readback_ptr + (size_t)vk.cmd_index * TONEMAP_READBACK_SLOT;

	{
		uint16_t h[3];

		Com_Memcpy( h, slot, sizeof( h ) );

		// Rec. 709 luminance, the same weights gamma.frag uses for greyscale.
		lum = 0.2126f * vk_half_to_float( h[0] )
			+ 0.7152f * vk_half_to_float( h[1] )
			+ 0.0722f * vk_half_to_float( h[2] );
	}

	if ( !( lum > 0.0f ) ) {
		// Zero on the first frames, before anything has been written, and NaN
		// if something upstream produced one. Neither is a brightness.
		lum = r_autoExposureKey->value;
	}

	target = r_autoExposureKey->value / lum;
	target = MAX( r_autoExposureMin->value, MIN( r_autoExposureMax->value, target ) );

	if ( !vk.tonemap.exposure_known ) {
		vk.tonemap.exposure = target;
		vk.tonemap.exposure_known = qtrue;
		return;
	}

	// In milliseconds of real time, so the speed is a property of the eye and
	// not of the frame rate.
	msec = Sys_Milliseconds2() - vk.tonemap.exposure_msec;
	if ( msec < 0 || msec > 1000 ) {
		msec = 1000;
	}
	vk.tonemap.exposure_msec += msec;

	rate = 1.0f - expf( -(float)msec * 0.001f * r_autoExposureSpeed->value );
	vk.tonemap.exposure += ( target - vk.tonemap.exposure ) * rate;

}


/*
=================
vk_tonemap_measure

The scene shrunk to one pixel, and that pixel sent to the CPU.

Nine blits, each a filtered halving, which is the cheapest average there is: the
hardware is doing a box filter per level and the last level is the mean of the
whole frame. The layout dance per level is the same one R_ExtractRefraction does
and for the same reason - level i-1 has to become a transfer source while level
i is still a transfer destination.

The pixel goes into one slot of a host-visible buffer, one slot per frame in
flight, and is read at the top of the frame that reuses that slot - after its
fence has been waited on. That is what makes this a read of FINISHED work rather
than a race, and it is why the value the curve uses is a few frames old. For
exposure that is not a defect: eyes take a moment too.

A linear average and not a log average, which is the classic Reinhard recipe and
is better. It is not here yet because it needs a pass and a shader of its own to
take the logarithm before the halvings start, and the difference only shows on a
scene with a small very bright thing in it - which this engine does not have
until emissive materials do. Written down rather than done.
=================
*/
static void vk_tonemap_measure( void )
{
	uint32_t	level;
	int32_t		w = TONEMAP_LUM_SIZE;
	int32_t		h = TONEMAP_LUM_SIZE;
	VkImageBlit	blit;
	VkBufferImageCopy	copy;

	vk_record_image_layout_transition( vk.cmd->command_buffer, vk.color_image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 0 );

	vk_record_image_layout_transition( vk.cmd->command_buffer, vk.tonemap.lum_image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, 0 );

	blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	blit.srcSubresource.mipLevel = 0;
	blit.srcSubresource.baseArrayLayer = 0;
	blit.srcSubresource.layerCount = 1;
	blit.srcOffsets[0] = { 0, 0, 0 };
	blit.srcOffsets[1] = { (int32_t)glConfig.vidWidth, (int32_t)glConfig.vidHeight, 1 };
	blit.dstSubresource = blit.srcSubresource;
	blit.dstOffsets[0] = { 0, 0, 0 };
	blit.dstOffsets[1] = { w, h, 1 };

	vkCmdBlitImage( vk.cmd->command_buffer,
		vk.color_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		vk.tonemap.lum_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		1, &blit, VK_FILTER_LINEAR );

	for ( level = 1; level < vk.tonemap.lum_mips; level++ )
	{
		const int32_t	nw = MAX( w >> 1, 1 );
		const int32_t	nh = MAX( h >> 1, 1 );
		VkImageBlit		mip;

		vk_record_mip_layout_transition( vk.cmd->command_buffer, vk.tonemap.lum_image, level - 1,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL );

		mip.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		mip.srcSubresource.mipLevel = level - 1;
		mip.srcSubresource.baseArrayLayer = 0;
		mip.srcSubresource.layerCount = 1;
		mip.srcOffsets[0] = { 0, 0, 0 };
		mip.srcOffsets[1] = { w, h, 1 };
		mip.dstSubresource = mip.srcSubresource;
		mip.dstSubresource.mipLevel = level;
		mip.dstOffsets[0] = { 0, 0, 0 };
		mip.dstOffsets[1] = { nw, nh, 1 };

		vkCmdBlitImage( vk.cmd->command_buffer,
			vk.tonemap.lum_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			vk.tonemap.lum_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			1, &mip, VK_FILTER_LINEAR );

		vk_record_mip_layout_transition( vk.cmd->command_buffer, vk.tonemap.lum_image, level - 1,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL );

		w = nw;
		h = nh;
	}

	// The last level, out to the CPU.
	vk_record_mip_layout_transition( vk.cmd->command_buffer, vk.tonemap.lum_image, vk.tonemap.lum_mips - 1,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL );

	Com_Memset( &copy, 0, sizeof( copy ) );
	copy.bufferOffset = (VkDeviceSize)vk.cmd_index * TONEMAP_READBACK_SLOT;
	copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	copy.imageSubresource.mipLevel = vk.tonemap.lum_mips - 1;
	copy.imageSubresource.baseArrayLayer = 0;
	copy.imageSubresource.layerCount = 1;
	copy.imageExtent.width = 1;
	copy.imageExtent.height = 1;
	copy.imageExtent.depth = 1;

	vkCmdCopyImageToBuffer( vk.cmd->command_buffer, vk.tonemap.lum_image,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.tonemap.readback, 1, &copy );

	vk_record_mip_layout_transition( vk.cmd->command_buffer, vk.tonemap.lum_image, vk.tonemap.lum_mips - 1,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL );

	vk_record_image_layout_transition( vk.cmd->command_buffer, vk.tonemap.lum_image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 0 );

	vk_record_image_layout_transition( vk.cmd->command_buffer, vk.color_image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 0 );
}

/*
=================
vk_restore_state_after_post_process

Everything a full-screen pass clobbers, put back.

A post-process pass binds its own pipeline, its own descriptor set and its own
render pass, and what follows it is DRAWING - the surface loop, or the interface
- which does not re-bind what it never unbound. The renderer's own record of
what is bound is in vk.cmd, so this is not a guess: it is the state the drawing
believes it is in, restored to the command buffer.

Written out three times in this file before it was a function, once per pass,
and the third copy was written by reading the second.
=================
*/
static void vk_restore_state_after_post_process( void )
{
	uint32_t i;

	if ( vk.cmd->last_pipeline == VK_NULL_HANDLE ) {
		return;
	}

	vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.cmd->last_pipeline );

	vk_update_mvp( NULL );

	vk.cmd->depth_range = DEPTH_RANGE_COUNT;

	for ( i = 0; i < VK_DESC_COUNT; i++ ) {
		if ( vk.cmd->descriptor_set.current[i] == VK_NULL_HANDLE ) {
			continue;
		}

		if ( i == VK_DESC_UNIFORM ) {
			uint32_t offsets[VK_DESC_UNIFORM_COUNT], offset_count = 0;

			offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_MAIN_BINDING];
			offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_CAMERA_BINDING];
			offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_LIGHT_BINDING];
			offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_ENTITY_BINDING];
			offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_BONES_BINDING];
			offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_FOGS_BINDING];
			offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_GLOBAL_BINDING];

			vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout, i, 1, &vk.cmd->descriptor_set.current[i], offset_count, offsets );
		}
		else {
			vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout, i, 1, &vk.cmd->descriptor_set.current[i], 0, NULL );
		}
	}
}

/*
=================
vk_ao

The occlusion term, computed once per frame from the resolved depth.

WHERE IT RUNS is the whole of why it works. Occlusion at a fragment is a
statement about that fragment's NEIGHBOURS, and a fragment shader running while
the depth buffer is still being written cannot read them. So it runs at the
break the renderer already has: after the opaque surfaces are drawn and the
depth has been resolved into something a plain sampler can read, and before the
transparent ones. vk_depth_resolve is called from the same place for the same
reason, and this follows it.

The transparent surfaces are deliberately not in it. A pane of glass does not
occlude what is behind it, and a depth buffer that had it in would say it does.

Two channels out: the visibility, and the view-space distance of the pixel so
that the blur can tell one surface from another.
=================
*/
void vk_ao( void )
{
	float push[9];

	if ( !vk.aoActive || !r_ambientOcclusion->integer ) {
		return;
	}

	// The screen map is a second, smaller view rendered for the automap and the
	// like; it has its own attachments and none of them is this one.
	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP ) {
		return;
	}

	if ( vk.ao_pipeline == VK_NULL_HANDLE || vk.framebuffers.ao == VK_NULL_HANDLE ) {
		return;
	}

	// The two numbers that turn a depth-buffer value back into a distance, and
	// the two that turn a normalised coordinate into an x and a y at that
	// distance. Taken from the projection the scene was drawn with rather than
	// recomputed, so that this pass and the geometry agree by construction.
	{
		const float *p = backEnd.viewParms.projectionMatrix;

		if ( p[11] == 0.0f || p[0] == 0.0f || p[5] == 0.0f ) {
			return;
		}

		push[0] = -p[10] / p[11];
		push[1] = -p[14] / p[11];
		push[2] = 1.0f / p[0];
		push[3] = 1.0f / p[5];
	}

	push[4] = r_aoRadius->value;
	push[5] = r_aoStrength->value;
	push[6] = (float)r_aoSlices->integer;
	push[7] = (float)r_aoSteps->integer;

	// And the ratio between this pass's pixels and the frame's, which is the
	// only thing in the shader that knows the target may be smaller.
	push[8] = vk.aoScale;

	vk_end_render_pass();

	vk_begin_ao_render_pass();
	vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.ao_pipeline );
	vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.scene_depth_descriptor, 0, NULL );
	vkCmdPushConstants( vk.cmd->command_buffer, vk.pipeline_layout_post_process,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( push ), push );
	vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );
	vk_end_render_pass();

	// AND THE SAME TERM AVERAGED WITH ITS NEIGHBOURS, in the gap the pass above
	// is already standing in.
	//
	// Twenty-five neighbours, each of which marched its own set of slice
	// directions, are twenty-five independent estimates of one integral - so
	// this is not a smoothing filter, it is the measurement taken twenty-five
	// times. See the note at the top of aoblur.frag for what it must NOT
	// average and why the distance rides in the second channel.
	if ( vk.ao_blur_pipeline != VK_NULL_HANDLE && vk.framebuffers.ao_blur != VK_NULL_HANDLE ) {
		vk_begin_ao_blur_render_pass();
		vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.ao_blur_pipeline );
		vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
			vk.pipeline_layout_post_process, 0, 1, &vk.ao.descriptor, 0, NULL );
		vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );
		vk_end_render_pass();
	}

	// And back to the scene, through the pass that loads what is already there
	// and keeps the depth - the same one the tone map and the bloom come back
	// through, and for the same reason: the transparent surfaces have not been
	// drawn yet and they need the depth this frame wrote.
	vk_begin_post_blend_render_pass( vk.render_pass.post_depth, qfalse );

	// AND MULTIPLIED INTO THE FRAME, here, before anything transparent is drawn
	// over it.
	//
	// Two things follow from the position and both are the point: a pane of
	// glass is not darkened by the corner behind it, because it has not been
	// drawn yet; and the head-up display is not darkened at all, because it is
	// drawn later still and in another pass.
	//
	// Not when the term is being shown INSTEAD of the frame - vk_ao_debug
	// paints the whole screen with it at the end, and multiplying it in as well
	// would square it.
	if ( vk.ao_apply_pipeline != VK_NULL_HANDLE && !r_aoDebug->integer
		&& r_aoAmount->value > 0.0f ) {
		// The mix, and the ratio the term has to be stretched by on its way
		// into a frame that may have four times as many pixels as it does.
		const float apply[2] = { r_aoAmount->value, vk.aoScale };

		vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.ao_apply_pipeline );
		vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
			vk.pipeline_layout_post_process, 0, 1, &vk.aoBlur.descriptor, 0, NULL );
		vkCmdPushConstants( vk.cmd->command_buffer, vk.pipeline_layout_post_process,
			VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( apply ), apply );
		vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );

		// The surface loop resumes after this and expects the pipeline and the
		// descriptors it left. Same list and same reason as vk_tonemap and the
		// debug view: what follows is DRAWING, not a post-process, and it does
		// not re-bind what it never unbound.
		vk_restore_state_after_post_process();
	}
}

// The term on its own, over the whole frame, when r_aoDebug says so.
//
// Drawn at the end of the frame rather than where the term is computed, so that
// what it replaces is the finished picture: a debug view that painted over the
// scene before the transparent surfaces were drawn would have them on top of it
// and would read as a broken term.
void vk_ao_debug( void )
{
	if ( !vk.aoActive || !r_aoDebug->integer ) {
		return;
	}

	if ( vk.ao_debug_pipeline == VK_NULL_HANDLE ) {
		return;
	}

	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP ) {
		return;
	}

	vk_end_render_pass();

	vk_begin_post_blend_render_pass( vk.render_pass.post_depth, qfalse );
	vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.ao_debug_pipeline );
	vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.aoBlur.descriptor, 0, NULL );

	// The same stretch the pass that applies the term uses. A debug view drawn
	// at a different size from the term the frame is multiplied by would be a
	// picture of something nobody sees - and this view is what every check in
	// the bench photographs.
	vkCmdPushConstants( vk.cmd->command_buffer, vk.pipeline_layout_post_process,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( vk.aoScale ), &vk.aoScale );
	vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );

	// Everything the pass clobbered, put back: the drawing that follows is the
	// interface, and it expects to find the state it left.
	vk_restore_state_after_post_process();
}

/*
=================
vk_shadowmap_debug

The shadow map, drawn small in the corner of the frame.

Not a leftover and not a convenience. A depth attachment is invisible to every
screenshot this project takes - the bench reads vk.color_image, and the map is
neither in it nor in any format a blit could put there - so without this the four
steps that follow would each rest on a claim nothing could check. It is the same
lesson the tone curve taught the hard way, arrived at before the hard way this
time.

It goes through the same two-step shape everything else here does, for the same
Vulkan reason: the frame is written by a render pass, so drawing over it means
ending that pass and starting another that loads what was there. The corner is a
viewport, not a scissor, because a viewport SCALES - the map is 1024 across and
the box is a fifth of the screen.
=================
*/
/*
=================
vk_shadow_debug_side

The HEIGHT of the corner box, in pixels: a fifth of the shorter edge of the
window, so the box is the same size whatever shape the window is and small
enough that every other check written against this frame still sees the picture
it was written against outside it.

A function rather than a number because it is needed in two places that must
agree - the pipeline, which bakes the viewport, and the lane, which reads the
box - and a constant copied into both is a constant that comes apart.
=================
*/
uint32_t vk_shadow_debug_side( void )
{
	uint32_t side = ( glConfig.vidWidth < glConfig.vidHeight
		? glConfig.vidWidth : glConfig.vidHeight ) / 5;

	return ( side < 16 ) ? 16 : side;
}

// And the width, which is not the same number any more: the atlas is three
// tiles across and two down, so a square box would show it squashed. Derived
// from the grid rather than from the image, so that it stays right if the grid
// grows a row for a second light.
uint32_t vk_shadow_debug_width( void )
{
	return vk_shadow_debug_side() * SHADOW_TILE_COLS / SHADOW_TILE_ROWS;
}

void vk_shadowmap_debug( void )
{
	uint32_t	i;
	float		push[4];
	int			slot;

	if ( !vk.shadowMapActive || !r_shadowMapDebug->integer )
		return;

	if ( vk.shadowmap_debug_pipeline == VK_NULL_HANDLE )
		return;

	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP )
		return;

	if ( !backEnd.doneSurfaces )
		return;

	// ONE SLOT OF THE ATLAS, chosen by the setting.
	//
	// A slot nothing was written to is not drawn at all, and that is the point
	// of asking: "the second light has no shadow" and "there is no second
	// light" are different answers, and a view that showed an empty grid for
	// both would not tell them apart.
	slot = r_shadowMapDebug->integer - 1;

	if ( slot < 0 )
		return;

	if ( slot == vk.shadowMap.sunSlot ) {
		// THE SUN'S BLOCK, AND ITS DEPTH IS NOT A LIGHT'S DEPTH.
		//
		// A cascade is orthographic, so its depth already runs evenly across
		// the volume's own thickness and the stretch that undoes a perspective
		// divide would be wrong on it - wrong evenly, which is the hardest kind
		// to disbelieve in a grey picture. A near plane of nought is how the
		// shader is told; see the note on the push constant.
		if ( backEnd.sunCascadeCount <= 0 )
			return;

		push[0] = 0.0f;
		push[1] = backEnd.viewParms.sunCascadeFar;
	} else {
		if ( slot >= backEnd.shadowSlotCount )
			return;

		// The same pair R_SetupShadowMatrices used. The near plane is fixed
		// there; the far plane is this slot's light's radius, which is why it
		// is kept per slot: one lamp reaching two hundred units and another
		// reaching a thousand are two different projections to undo.
		push[0] = 4.0f;
		push[1] = backEnd.shadowSlotFar[slot];
	}

	vk_end_render_pass();
	vk_begin_post_blend_render_pass( vk.render_pass.post_depth, qfalse );

	// Where this slot's rows are in the whole image, as an offset and a scale
	// down it. The quad covers the atlas; these two cut it down to the six
	// tiles that belong to one light.
	push[2] = (float)slot / (float)vk.shadowMap.blocks;
	push[3] = 1.0f / (float)vk.shadowMap.blocks;

	vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.shadowmap_debug_pipeline );
	vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.shadowMap.descriptor, 0, NULL );
	vkCmdPushConstants( vk.cmd->command_buffer, vk.pipeline_layout_post_process,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( push ), push );
	vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );

	// Everything clobbered, put back. Same list and same reason as vk_bloom and
	// vk_tonemap. The viewport is NOT on the list: this pipeline carries its own
	// and never touched the dynamic state the rest of the renderer uses.
	if ( vk.cmd->last_pipeline != VK_NULL_HANDLE )
	{
		vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.cmd->last_pipeline );

		vk_update_mvp( NULL );

		for ( i = 0; i < VK_DESC_COUNT; i++ ) {
			if ( vk.cmd->descriptor_set.current[i] != VK_NULL_HANDLE ) {
				if ( i == VK_DESC_UNIFORM ) {
					uint32_t offsets[VK_DESC_UNIFORM_COUNT], offset_count = 0;

					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_MAIN_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_CAMERA_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_LIGHT_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_ENTITY_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_BONES_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_FOGS_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_GLOBAL_BINDING];

					vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout, i, 1, &vk.cmd->descriptor_set.current[i], offset_count, offsets );
				}
				else {
					vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout, i, 1, &vk.cmd->descriptor_set.current[i], 0, NULL );
				}
			}
		}
	}
}

/*
=================
vk_tonemap

The curve, applied between the world and the interface.

Two passes and one shader module. The first carries the scene out to
vk.tonemap.image with the curve on it; the second brings it back with the curve
off, which makes it a copy. That shape is not a preference: a render pass may
not read the image it is writing, and this is the same two-step vk_bloom above
already uses - which is also why neither of them needs a barrier written by
hand. The render passes' initial and final layouts are the barriers.

WHERE it runs is the whole point, and there are two reasons for it rather than
one. The interface is drawn into the same buffer as the world, so a curve at the
final blit would dull the head-up display along with the sky. And screenshots
are read out of the colour buffer BEFORE the final blit - so a curve applied
there is invisible to every lane in this project, which is a fine way to ship
something that does not work and never find out.

It follows the bloom, which is right: bloom is a property of the light in the
scene and the curve is what turns light into a picture. Doing it the other way
round would blur the picture instead of the light.
=================
*/
qboolean vk_tonemap( void )
{
	uint32_t i;

	// The target exists because r_toneMap was set at launch; whether the curve
	// runs right now is r_toneMap right now. At zero the two passes below would
	// be a copy of the frame onto itself, and paying for that so the cvar can
	// be flipped without a restart is the wrong trade - the picture with the
	// curve off has to be the picture with no tone mapping at all, or the lane
	// that compares them is measuring a copy.
	if ( !vk.tonemapActive || r_toneMap->integer == 0 )
		return qfalse;

	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP )
		return qfalse;

	if ( backEnd.doneTonemap || !backEnd.doneSurfaces )
		return qfalse;

	vk_end_render_pass();

	if ( r_autoExposure->integer ) {
		vk_tonemap_measure();
	}

	// out, with the curve
	//
	// THE OVERBRIGHT GOES IN HERE, with the exposure, and gamma.frag is told
	// to leave it alone for this frame. It used to be applied after the curve,
	// on the finished picture, where a multiply can only throw away what the
	// curve had just fitted - see the note in tonemap.frag for the numbers.
	// One multiply, on the side of the curve a brightness control belongs on.
	{
		const float exposure = vk.tonemap.exposure * (float)( 1 << tr.overbrightBits );

		vk_begin_tonemap_render_pass();
		vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tonemap_pipeline );
		vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.color_descriptor, 0, NULL );
		vkCmdPushConstants( vk.cmd->command_buffer, vk.pipeline_layout_post_process,
			VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( float ), &exposure );
		vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );
		vk_end_render_pass();
	}

	// And said out loud, so the frame after this one knows not to do it again.
	backEnd.doneOverbright = qtrue;

	// and back
	vk_begin_post_blend_render_pass( vk.render_pass.post_depth, qfalse );
	vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tonemap_blend_pipeline );
	vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.tonemap.descriptor, 0, NULL );
	vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );

	// Everything the two passes above clobbered, put back. Same list and same
	// reason as vk_bloom - the drawing that follows is the interface, and it
	// expects to find the state it left.
	if ( vk.cmd->last_pipeline != VK_NULL_HANDLE )
	{
		vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.cmd->last_pipeline );

		vk_update_mvp( NULL );

		vk.cmd->depth_range = DEPTH_RANGE_COUNT;

		for ( i = 0; i < VK_DESC_COUNT; i++ ) {
			if ( vk.cmd->descriptor_set.current[i] != VK_NULL_HANDLE ) {
				if ( i == VK_DESC_UNIFORM ) {
					uint32_t offsets[VK_DESC_UNIFORM_COUNT], offset_count = 0;

					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_MAIN_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_CAMERA_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_LIGHT_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_ENTITY_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_BONES_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_FOGS_BINDING];
					offsets[offset_count++] = vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_GLOBAL_BINDING];

					vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout, i, 1, &vk.cmd->descriptor_set.current[i], offset_count, offsets );
				}
				else {
					vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout, i, 1, &vk.cmd->descriptor_set.current[i], 0, NULL );
				}
			}
		}
	}

	backEnd.doneTonemap = qtrue;

	return qtrue;
}
