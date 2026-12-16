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
#include "vk_blur_graph.h"
#include "vk_device_pick.h"
#include "vk_draw_state.h"
#include "vk_hdr_analysis.h"
#include "vk_screen_graph.h"

/*
FX-08: CoD:AW 5-mip bloom pyramid (extract to 1/2, 4x 13-tap downsample with
Karis average on mip 0 -> 1, 4x additive 3x3 tent upsample back to mip 0) on
the render graph (RG-01, RG-12). Dynamic glow keeps its own vkBlurGraph.
*/
namespace {

static void vk_bloom_graph_barrier( VkCommandBuffer cmd, const VkDependencyInfo *dependency, void * )
{
	vkCmdPipelineBarrier2( cmd, dependency );
}

class vkCodBloomGraph
{
public:
	bool run( VkCommandBuffer cmd )
	{
		if ( stale() ) {
			m_ok = build();
			m_built = true;
			m_saidRun = false;
			if ( !m_ok )
				return false;
		}
		if ( !m_ok )
			return false;

		if ( !m_exec.execute( m_graph, cmd, vk_bloom_graph_barrier, nullptr ) ) {
			if ( !m_saidRun ) {
				CL_RefPrintf( PRINT_WARNING, "bloom: render graph did not execute: %s\n", m_exec.lastError().c_str() );
				m_saidRun = true;
			}
			return false;
		}
		return true;
	}

private:
	struct PassCtx {
		const vkCodBloomGraph *self;
		uint32_t kind;   // 0 = extract, 1 = down, 2 = up
		uint32_t srcMip; // source mip index (ignored for extract)
		uint32_t dstMip; // destination mip index
		uint32_t pipeIdx;
	};

	bool stale() const
	{
		if ( !m_built || m_w != (uint32_t)gls.captureWidth || m_h != (uint32_t)gls.captureHeight
			|| m_format != vk.bloom_format || m_source != vk.color_image )
			return true;
		for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS; i++ ) {
			if ( m_images[i] != vk.bloom_image[i] || m_views[i] != vk.bloom_image_view[i] )
				return true;
		}
		return false;
	}

	void beginMip( VkCommandBuffer cmd, uint32_t mip, bool loadExisting ) const
	{
		const uint32_t w = m_mipW[mip];
		const uint32_t h = m_mipH[mip];
		vk.renderWidth = w;
		vk.renderHeight = h;
		vk.renderScaleX = vk.renderScaleY = 1.0f;

		VkRenderingAttachmentInfo color{};
		color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
		color.imageView = m_views[mip];
		color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
		color.loadOp = loadExisting ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

		VkRenderingInfo info{};
		info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
		info.renderArea.extent.width = w;
		info.renderArea.extent.height = h;
		info.layerCount = 1;
		info.colorAttachmentCount = 1;
		info.pColorAttachments = &color;

		vkCmdBeginRendering( cmd, &info );
	}

	static void recordPass( VkCommandBuffer cmd, void *user )
	{
		const PassCtx *ctx = (const PassCtx *)user;
		const vkCodBloomGraph *self = ctx->self;

		vk_gpu_zone_begin( VKZ_BLOOM );
		if ( ctx->kind == 0u ) {
			self->beginMip( cmd, ctx->dstMip, false );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_extract_pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process,
				0, 1, &vk.color_descriptor, 0, NULL );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
		} else if ( ctx->kind == 1u ) {
			const float push[4] = {
				1.0f / (float)self->m_mipW[ctx->srcMip],
				1.0f / (float)self->m_mipH[ctx->srcMip],
				( ctx->srcMip == 0u ) ? 1.0f : 0.0f, // Karis average on mip 0 -> 1
				0.0f,
			};
			self->beginMip( cmd, ctx->dstMip, false );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_blur_pipeline[ctx->pipeIdx] );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process,
				0, 1, &vk.bloom_image_descriptor[ctx->srcMip], 0, NULL );
			vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
				VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( push ), push );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
		} else {
			const float push[4] = {
				1.0f / (float)self->m_mipW[ctx->srcMip],
				1.0f / (float)self->m_mipH[ctx->srcMip],
				1.0f, // 3x3 tent filter radius in source texels
				0.0f,
			};
			self->beginMip( cmd, ctx->dstMip, true );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_blur_pipeline[ctx->pipeIdx] );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process,
				0, 1, &vk.bloom_image_descriptor[ctx->srcMip], 0, NULL );
			vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
				VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( push ), push );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
		}
		vk_gpu_zone_end();
	}

	bool build()
	{
		m_w = (uint32_t)gls.captureWidth;
		m_h = (uint32_t)gls.captureHeight;
		m_format = vk.bloom_format;
		m_source = vk.color_image;

		m_mipW[0] = MAX( 1u, m_w / 2u );
		m_mipH[0] = MAX( 1u, m_h / 2u );
		for ( uint32_t i = 1; i < VK_NUM_BLOOM_MIPS; i++ ) {
			m_mipW[i] = MAX( 1u, m_mipW[i - 1] / 2u );
			m_mipH[i] = MAX( 1u, m_mipH[i - 1] / 2u );
		}
		for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS; i++ ) {
			m_images[i] = vk.bloom_image[i];
			m_views[i] = vk.bloom_image_view[i];
		}

		rg::Graph &g = m_graph;
		g.reset();

		const VkPipelineStageFlags2 fragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		const VkPipelineStageFlags2 colorOut = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
		const VkAccessFlags2 sampled = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
		const VkAccessFlags2 colorWrite = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
		const VkAccessFlags2 colorRW = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
		const VkImageLayout read = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		const VkImageLayout attachment = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

		rg::TextureDesc desc{};
		desc.format = vk.color_format;
		desc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
		desc.width = (uint32_t)glConfig.vidWidth;
		desc.height = (uint32_t)glConfig.vidHeight;
		const rg::ResourceHandle src = g.importTexture( "bloom source", desc, read, colorOut, colorWrite );

		desc.format = m_format;
		rg::ResourceHandle mips[VK_NUM_BLOOM_MIPS];
		for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS; i++ ) {
			desc.width = m_mipW[i];
			desc.height = m_mipH[i];
			mips[i] = g.importTexture( va( "bloom mip %u", i ), desc,
				VK_IMAGE_LAYOUT_UNDEFINED, VK_ISLAND_SRC_STAGES, VK_ISLAND_SRC_ACCESS );
		}

		uint32_t pCount = 0;
		rg::PassHandle passes[1 + ( VK_NUM_BLOOM_MIPS - 1 ) * 2];

		// 1. Extract full-res HDR scene into mip 0 (1/2).
		passes[pCount] = g.addPass( "bloom extract" );
		g.read( passes[pCount], src, fragment, sampled, read );
		g.write( passes[pCount], mips[0], colorOut, colorWrite, attachment );
		m_ctx[pCount] = PassCtx{ this, 0u, 0u, 0u, 0u };
		pCount++;

		// 2. Downsample pyramid 0->1 (Karis), 1->2, 2->3, 3->4.
		for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS - 1; i++ ) {
			passes[pCount] = g.addPass( va( "bloom down %u", i ) );
			g.read( passes[pCount], mips[i], fragment, sampled, read );
			g.write( passes[pCount], mips[i + 1], colorOut, colorWrite, attachment );
			m_ctx[pCount] = PassCtx{ this, 1u, i, i + 1, i };
			pCount++;
		}

		// 3. Additive tent upsample pyramid 4->3, 3->2, 2->1, 1->0.
		for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS - 1; i++ ) {
			const uint32_t srcMip = ( VK_NUM_BLOOM_MIPS - 1 ) - i;
			const uint32_t dstMip = srcMip - 1;
			passes[pCount] = g.addPass( va( "bloom up %u", i ) );
			g.read( passes[pCount], mips[srcMip], fragment, sampled, read );
			g.write( passes[pCount], mips[dstMip], colorOut, colorRW, attachment );
			m_ctx[pCount] = PassCtx{ this, 2u, srcMip, dstMip, ( VK_NUM_BLOOM_MIPS - 1 ) + i };
			pCount++;
		}

		for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS; i++ )
			g.exportTexture( mips[i], fragment, sampled, read );

		if ( !g.compile() ) {
			CL_RefPrintf( PRINT_WARNING, "bloom: render graph did not compile: %s\n", g.lastError().c_str() );
			return false;
		}

		m_exec.reset( g );
		m_exec.bindImage( src, m_source, VK_IMAGE_ASPECT_COLOR_BIT );
		for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS; i++ )
			m_exec.bindImage( mips[i], m_images[i], VK_IMAGE_ASPECT_COLOR_BIT );
		for ( uint32_t p = 0; p < pCount; p++ )
			m_exec.setPass( passes[p], recordPass, &m_ctx[p] );

		return true;
	}

	rg::Graph		m_graph;
	rg::Executor	m_exec;
	PassCtx			m_ctx[1 + ( VK_NUM_BLOOM_MIPS - 1 ) * 2] {};
	VkImage			m_images[VK_NUM_BLOOM_MIPS] {};
	VkImageView		m_views[VK_NUM_BLOOM_MIPS] {};
	uint32_t		m_mipW[VK_NUM_BLOOM_MIPS] {};
	uint32_t		m_mipH[VK_NUM_BLOOM_MIPS] {};
	uint32_t		m_w = 0, m_h = 0;
	VkFormat		m_format = VK_FORMAT_UNDEFINED;
	VkImage			m_source = VK_NULL_HANDLE;
	bool			m_built = false;
	bool			m_ok = false;
	bool			m_saidRun = false;
};

} // namespace

static vkCodBloomGraph s_bloomGraph;

qboolean vk_bloom( void )
{
	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP )
		return qfalse;

	if ( backEnd.doneBloom || !backEnd.doneSurfaces )
		return qfalse;

	vk_end_render_pass(); // end main

	s_bloomGraph.run( vk.cmd->command_buffer );

	vk_begin_post_blend_render_pass( SCENE_PASS_BLOOM_BLEND, qfalse ); // begin post-bloom
	{
		// FX-08: blend the accumulated 5-octave pyramid (mip 0) onto the HDR scene buffer.
		vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_blend_pipeline );
		vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
			vk.pipeline_layout_post_process, 0, 1, &vk.bloom_image_descriptor[0], 0, NULL );
		vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );
	}

	vk_restore_state_after_post_process();

	backEnd.doneBloom = qtrue;

	return qtrue;
}

// FX-03: half-resolution disc bokeh depth of field on vkScreenGraph (RG-12).
// Runs in linear HDR before bloom & tonemap so specular highlights form smooth
// optical bokeh circles and in-focus geometry remains native full-res sharp.
static vkScreenGraph s_dofGraph;
static float s_dofCocPush[9];
static float s_dofBokehPush[4];

static void vk_dof_coc_draw( VkCommandBuffer cmd )
{
	VkDescriptorSet sets[2] = { vk.color_descriptor, vk.scene_depth_descriptor };
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_coc_pipeline );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_blend, 0, 2, sets, 0, NULL );
	vkCmdPushConstants( cmd, vk.pipeline_layout_blend,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_dofCocPush ), s_dofCocPush );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
}

static void vk_dof_bokeh_draw( VkCommandBuffer cmd )
{
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_bokeh_pipeline );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.dof.coc_descriptor, 0, NULL );
	vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_dofBokehPush ), s_dofBokehPush );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
}

qboolean vk_dof( void )
{
	if ( !r_dof || !r_dof->integer || !vk.dofActive || !backEnd.softParticlesReady )
		return qfalse;
	if ( !backEnd.refdef.dofEnable || backEnd.refdef.dofMaxBlur <= 0.05f )
		return qfalse;
	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP )
		return qfalse;
	if ( backEnd.doneDof || !backEnd.doneSurfaces )
		return qfalse;
	if ( vk.dof_coc_pipeline == VK_NULL_HANDLE || vk.dof_bokeh_pipeline == VK_NULL_HANDLE
		|| vk.dof_composite_pipeline == VK_NULL_HANDLE )
		return qfalse;

	const float *p = backEnd.viewParms.projectionMatrix;
	if ( p[11] == 0.0f )
		return qfalse;

	s_dofCocPush[0] = -p[10] / p[11];
	s_dofCocPush[1] = -p[14] / p[11];
	s_dofCocPush[2] = backEnd.refdef.dofFocusDist;
	s_dofCocPush[3] = MAX( backEnd.refdef.dofFocusRange, 1.0f );
	s_dofCocPush[4] = 2.8f / MAX( backEnd.refdef.dofAperture, 0.5f );
	s_dofCocPush[5] = backEnd.refdef.dofMaxBlur;
	s_dofCocPush[6] = 1.0f / (float)MAX( 1, glConfig.vidWidth );
	s_dofCocPush[7] = 1.0f / (float)MAX( 1, glConfig.vidHeight );
	s_dofCocPush[8] = 0.0f;

	s_dofBokehPush[0] = 1.0f / (float)MAX( 1u, vk.dof.width );
	s_dofBokehPush[1] = 1.0f / (float)MAX( 1u, vk.dof.height );
	s_dofBokehPush[2] = backEnd.refdef.dofMaxBlur;
	s_dofBokehPush[3] = 0.0f;

	vk_end_render_pass();

	{
		vkScreenImage_t coc = vk_screen_target( "dof coc", vk.dof.coc_image, vk.dof.coc_image_view,
			VK_FORMAT_R16G16B16A16_SFLOAT, vk.dof.width, vk.dof.height );
		coc.layout = VK_IMAGE_LAYOUT_UNDEFINED;
		coc.lastStage = VK_ISLAND_SRC_STAGES;
		coc.lastAccess = VK_ISLAND_SRC_ACCESS;

		vkScreenImage_t bokeh = vk_screen_target( "dof bokeh", vk.dof.bokeh_image, vk.dof.bokeh_image_view,
			VK_FORMAT_R16G16B16A16_SFLOAT, vk.dof.width, vk.dof.height );
		bokeh.layout = VK_IMAGE_LAYOUT_UNDEFINED;
		bokeh.lastStage = VK_ISLAND_SRC_STAGES;
		bokeh.lastAccess = VK_ISLAND_SRC_ACCESS;

		const vkScreenImage_t images[] = {
			vk_screen_written( "scene colour", vk.color_image, vk.color_format, glConfig.vidWidth, glConfig.vidHeight ),
			vk_screen_written( "scene depth", vk.scene_depth_image, VK_FORMAT_R32_SFLOAT, glConfig.vidWidth, glConfig.vidHeight ),
			coc,
			bokeh,
		};
		const vkScreenStep_t steps[] = {
			{ "dof coc",   VKZ_POST, 2, { 0, 1 }, 2, vk_dof_coc_draw },
			{ "dof bokeh", VKZ_POST, 3, { 2, 0 }, 1, vk_dof_bokeh_draw },
		};
		const vkScreenDesc_t desc = { "dof", images, ARRAY_LEN( images ), steps, ARRAY_LEN( steps ) };
		s_dofGraph.run( desc, vk.cmd->command_buffer );
	}

	vk_begin_post_blend_render_pass( SCENE_PASS_POST_DEPTH, qfalse );
	vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_composite_pipeline );
	vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.dof.bokeh_descriptor, 0, NULL );
	vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );

	vk_restore_state_after_post_process();
	backEnd.doneDof = qtrue;
	return qtrue;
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
static void vk_hdr_stats_consume_slot( uint32_t slot )
{
	if ( slot >= NUM_COMMAND_BUFFERS || !vk.tonemap.stats_pending[slot] || vk.tonemap.stats_ptr == NULL ) {
		return;
	}
	vk.tonemap.stats_pending[slot] = qfalse;

	const uint32_t w = vk.tonemap.stats_width;
	const uint32_t h = vk.tonemap.stats_height;
	const uint32_t bpp = vk_format_bytes_per_pixel( vk.color_format );
	if ( w == 0u || h == 0u || bpp == 0u ) {
		return;
	}

	const byte *data = vk.tonemap.stats_ptr + (size_t)slot * (size_t)vk.tonemap.stats_slot_bytes;
	df3_hdr_stats_t st;
	if ( !DF3_ComputeHdrStats( vk.color_format, data, w * h, r_bloom_threshold->value, &st ) ) {
		return;
	}

	CL_RefPrintf( PRINT_ALL,
		"HDR stats (%ux%u, fmt=%d): >1.0=%.2f%% lum>1.0=%.2f%% >bloom(%.2f)=%.2f%% "
		"lum[p50=%.4f p90=%.4f p99=%.4f mean=%.4f logAvg=%.4f max=%.3f] nan=%u\n",
		w, h, (int)vk.color_format,
		st.frac_gt_1 * 100.0f, st.frac_lum_gt_1 * 100.0f,
		r_bloom_threshold->value, st.frac_gt_threshold * 100.0f,
		st.p50_lum, st.p90_lum, st.p99_lum, st.mean_lum, st.log_avg_lum, st.max_channel,
		st.nan_inf_pixels );
}

void vk_hdr_stats_request_f( void )
{
	vk.tonemap.stats_requested = qtrue;
}

void vk_hdr_stats_shutdown( void )
{
	for ( uint32_t i = 0; i < NUM_COMMAND_BUFFERS; ++i ) {
		vk_hdr_stats_consume_slot( i );
	}
	if ( vk.tonemap.stats_buffer != VK_NULL_HANDLE ) {
		vk_destroy_buffer_memory( &vk.tonemap.stats_buffer, &vk.tonemap.stats_allocation );
		vk.tonemap.stats_ptr = NULL;
		vk.tonemap.stats_slot_bytes = 0;
		vk.tonemap.stats_width = 0;
		vk.tonemap.stats_height = 0;
	}
}

void vk_hdr_stats_sample( void )
{
	if ( !vk.tonemap.stats_requested && ( !r_hdrStats || r_hdrStats->integer == 0 ) ) {
		return;
	}
	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP || !backEnd.doneSurfaces || backEnd.doneTonemap || backEnd.doneHdrStats ) {
		return;
	}
	if ( vk.color_image == VK_NULL_HANDLE ) {
		return;
	}

	const uint32_t bpp = vk_format_bytes_per_pixel( vk.color_format );
	const uint32_t w = (uint32_t)glConfig.vidWidth;
	const uint32_t h = (uint32_t)glConfig.vidHeight;
	if ( bpp == 0u || w == 0u || h == 0u ) {
		return;
	}

	const VkDeviceSize slot_bytes = (VkDeviceSize)w * (VkDeviceSize)h * (VkDeviceSize)bpp;
	if ( vk.tonemap.stats_buffer == VK_NULL_HANDLE || vk.tonemap.stats_slot_bytes < slot_bytes ) {
		vk_wait_idle();
		vk_hdr_stats_shutdown();

		VkBufferCreateInfo desc;
		void *mapped = NULL;
		Com_Memset( &desc, 0, sizeof( desc ) );
		desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		desc.size = slot_bytes * (VkDeviceSize)NUM_COMMAND_BUFFERS;
		desc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

		if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_READ,
				&vk.tonemap.stats_buffer, &vk.tonemap.stats_allocation, &mapped, "HDR stats readback" ) ) {
			CL_RefPrintf( PRINT_WARNING, "Vulkan: cannot allocate host-readable HDR stats buffer\n" );
			vk.tonemap.stats_requested = qfalse;
			return;
		}
		vk.tonemap.stats_ptr = (byte *)mapped;
		vk.tonemap.stats_slot_bytes = slot_bytes;
	}

	vk.tonemap.stats_width = w;
	vk.tonemap.stats_height = h;
	vk.tonemap.stats_requested = qfalse;
	backEnd.doneHdrStats = qtrue;

	vk_end_render_pass();

	vk_record_image_layout_transition( vk.cmd->command_buffer, vk.color_image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, 0, 0 );

	VkBufferImageCopy copy;
	Com_Memset( &copy, 0, sizeof( copy ) );
	copy.bufferOffset = (VkDeviceSize)vk.cmd_index * vk.tonemap.stats_slot_bytes;
	copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	copy.imageSubresource.mipLevel = 0;
	copy.imageSubresource.baseArrayLayer = 0;
	copy.imageSubresource.layerCount = 1;
	copy.imageExtent.width = w;
	copy.imageExtent.height = h;
	copy.imageExtent.depth = 1;

	vkCmdCopyImageToBuffer( vk.cmd->command_buffer, vk.color_image,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.tonemap.stats_buffer, 1, &copy );

	vk_record_image_layout_transition( vk.cmd->command_buffer, vk.color_image, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, 0 );

	vk.tonemap.stats_pending[vk.cmd_index] = qtrue;

	// Reopen the post-blend pass so callers expecting an open pass (2D HUD or
	// vk_end_frame when r_toneMap == 0) continue seamlessly.
	vk_begin_post_blend_render_pass( SCENE_PASS_POST_DEPTH, qfalse );
	vk_restore_state_after_post_process();
}

void vk_tonemap_exposure( void )
{
	const byte	*slot;
	float		target, rate;
	int			msec;

	vk_hdr_stats_consume_slot( vk.cmd_index );

	if ( !vk.tonemapActive || vk.tonemap.readback_ptr == NULL || !r_autoExposure->integer ) {
		vk.tonemap.exposure = r_toneMapExposure->value;
		vk.tonemap.exposure_known = qfalse;
		return;
	}

	slot = vk.tonemap.readback_ptr + (size_t)vk.cmd_index * TONEMAP_READBACK_SLOT;

	const df3_exposure_params_t params = DF3_DefaultExposureParams(
		r_autoExposureKey->value, r_autoExposureMin->value, r_autoExposureMax->value );
	const df3_exposure_result_t res = DF3_ComputeLogHistogramExposure(
		vk.color_format, slot, TONEMAP_HIST_PIXELS, params );

	if ( res.valid ) {
		target = res.target_exposure;
	} else {
		// Unwritten buffer on the first frames: stay neutral until valid data arrives.
		target = MAX( r_autoExposureMin->value, MIN( r_autoExposureMax->value, 1.0f ) );
	}

	if ( !vk.tonemap.exposure_known ) {
		vk.tonemap.exposure = target;
		vk.tonemap.exposure_msec = Sys_Milliseconds2();
		vk.tonemap.exposure_known = qtrue;
		return;
	}

	// In milliseconds of real time, so the speed is a property of the eye and
	// not of the frame rate.
	{
		const int now = Sys_Milliseconds2();
		msec = now - vk.tonemap.exposure_msec;
		if ( msec < 0 || msec > 1000 ) {
			msec = 1000;
		}
		vk.tonemap.exposure_msec = now;
	}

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
static vkScreenGraph s_measureGraph;

// The blits, the chain and the read-back, as a transfer step on the render
// graph (RG-10). The level-by-level layouts are the step's own; it leaves every
// level a transfer destination, which is where the graph expects it.
static void vk_tonemap_measure_blits( VkCommandBuffer cmd )
{
	uint32_t	level;
	int32_t		w = TONEMAP_LUM_SIZE;
	int32_t		h = TONEMAP_LUM_SIZE;
	VkImageBlit	blit;
	VkBufferImageCopy	copy;

	blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	blit.srcSubresource.mipLevel = 0;
	blit.srcSubresource.baseArrayLayer = 0;
	blit.srcSubresource.layerCount = 1;
	blit.srcOffsets[0] = { 0, 0, 0 };
	blit.srcOffsets[1] = { (int32_t)glConfig.vidWidth, (int32_t)glConfig.vidHeight, 1 };
	blit.dstSubresource = blit.srcSubresource;
	blit.dstOffsets[0] = { 0, 0, 0 };
	blit.dstOffsets[1] = { w, h, 1 };

	vkCmdBlitImage( cmd,
		vk.color_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		vk.tonemap.lum_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		1, &blit, VK_FILTER_LINEAR );

	const uint32_t target_mip = MIN( (uint32_t)TONEMAP_HIST_MIP, vk.tonemap.lum_mips - 1u );

	for ( level = 1; level <= target_mip; level++ )
	{
		const int32_t	nw = MAX( w >> 1, 1 );
		const int32_t	nh = MAX( h >> 1, 1 );
		VkImageBlit		mip;

		vk_record_mip_layout_transition( cmd, vk.tonemap.lum_image, level - 1,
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

		vkCmdBlitImage( cmd,
			vk.tonemap.lum_image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
			vk.tonemap.lum_image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			1, &mip, VK_FILTER_LINEAR );

		vk_record_mip_layout_transition( cmd, vk.tonemap.lum_image, level - 1,
			VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL );

		w = nw;
		h = nh;
	}

	// Copy the 64x64 mip out to the CPU for trimmed log2-luminance histogram (PBR-32).
	vk_record_mip_layout_transition( cmd, vk.tonemap.lum_image, target_mip,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL );

	Com_Memset( &copy, 0, sizeof( copy ) );
	copy.bufferOffset = (VkDeviceSize)vk.cmd_index * TONEMAP_READBACK_SLOT;
	copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	copy.imageSubresource.mipLevel = target_mip;
	copy.imageSubresource.baseArrayLayer = 0;
	copy.imageSubresource.layerCount = 1;
	copy.imageExtent.width = (uint32_t)w;
	copy.imageExtent.height = (uint32_t)h;
	copy.imageExtent.depth = 1;

	vkCmdCopyImageToBuffer( cmd, vk.tonemap.lum_image,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.tonemap.readback, 1, &copy );

	vk_record_mip_layout_transition( cmd, vk.tonemap.lum_image, target_mip,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL );
}

static void vk_tonemap_measure( void )
{
	// Rewritten whole every time, every level; nothing in it is wanted.
	vkScreenImage_t lum = vk_screen_written( "luminance", vk.tonemap.lum_image, vk.color_format,
		TONEMAP_LUM_SIZE, TONEMAP_LUM_SIZE );
	lum.layout = VK_IMAGE_LAYOUT_UNDEFINED;
	lum.lastStage = VK_PIPELINE_STAGE_2_TRANSFER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
	lum.lastAccess = VK_ACCESS_2_NONE;

	const vkScreenImage_t images[] = {
		vk_screen_source( "scene colour", vk.color_image, vk.color_format, glConfig.vidWidth, glConfig.vidHeight ),
		lum,
	};
	const vkScreenStep_t steps[] = {
		{ "exposure measure", -1, 1, { 0, 0 }, 1, NULL, vk_tonemap_measure_blits },
	};
	const vkScreenDesc_t desc = { "exposure measure", images, ARRAY_LEN( images ), steps, ARRAY_LEN( steps ) };

	s_measureGraph.run( desc, vk.cmd->command_buffer );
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
void vk_restore_state_after_post_process( void )
{
	uint32_t i;

	// Post-process passes bind their own pipeline layouts, invalidating all
	// main-layout descriptor sets on the GPU command buffer (FIX-22).
	vk.cmd->bound_layout = VK_NULL_HANDLE;
	Com_Memset( vk.cmd->bound_descriptor_sets, 0, sizeof( vk.cmd->bound_descriptor_sets ) );

	if ( vk.cmd->last_pipeline == VK_NULL_HANDLE ) {
		vk_invalidate_dynamic_draw_state();
		vk_clear_descriptor_cache();
		return;
	}

	vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.cmd->last_pipeline );
	vk_reapply_dynamic_draw_state();

	vk_update_mvp( NULL );

	vk.cmd->depth_range = DEPTH_RANGE_COUNT;

	// As many sets as the main layout has - VK_DESC_COUNT, or four on a
	// device that binds no more (vk_init.cpp). Binding past the layout is invalid.
	vk.cmd->bound_layout = vk.pipeline_layout;
	for ( i = 0; i < vk.descriptorSetCount; i++ ) {
		VkDescriptorSet ds = vk.cmd->descriptor_set.current[i];
		if ( ds == VK_NULL_HANDLE ) {
			if ( i == VK_DESC_UNIFORM && vk.cmd->uniform_descriptor != VK_NULL_HANDLE ) {
				ds = vk.cmd->uniform_descriptor;
			} else {
				continue;
			}
		}

		if ( i == VK_DESC_UNIFORM ) {
			uint32_t offsets[VK_DESC_UNIFORM_COUNT], offset_count = 0;
			const uint32_t cap = (uint32_t)vk.geometry_buffer_size;

			offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_MAIN_BINDING], cap );
			offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_CAMERA_BINDING], cap );
			offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_LIGHT_BINDING], cap );
			offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_ENTITY_BINDING], cap );
			offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_BONES_BINDING], cap );
			offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_FOGS_BINDING], cap );
			offsets[offset_count++] = DF3_SanitizeDynamicOffset( vk.cmd->descriptor_set.offset[VK_DESC_UNIFORM_GLOBAL_BINDING], cap );

			vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout, i, 1, &ds, offset_count, offsets );
		}
		else {
			vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout, i, 1, &ds, 0, NULL );
		}
		vk.cmd->bound_descriptor_sets[i] = ds;
	}
}

// The occlusion term and its blur, on the render graph (RG-12). The numbers the
// first step pushes are worked out in vk_ao, every frame, and read here.
static vkScreenGraph s_aoGraph;
static float s_aoPush[9];

static void vk_ao_draw( VkCommandBuffer cmd )
{
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.ao_pipeline );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.scene_depth_descriptor, 0, NULL );
	vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_aoPush ), s_aoPush );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
}

static void vk_ao_blur_draw( VkCommandBuffer cmd )
{
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.ao_blur_pipeline );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.ao.descriptor, 0, NULL );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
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
	float *push = s_aoPush;

	if ( !vk.aoActive || !r_ambientOcclusion->integer ) {
		return;
	}

	// The screen map is a second, smaller view rendered for the automap and the
	// like; it has its own attachments and none of them is this one.
	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP ) {
		return;
	}

	if ( vk.ao_pipeline == VK_NULL_HANDLE || vk.ao.image == VK_NULL_HANDLE ) {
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

	// THE TERM, AND THE SAME TERM AVERAGED WITH ITS NEIGHBOURS, on the render
	// graph with dynamic rendering (RG-12): the first step samples the resolved
	// depth into vk.ao, the second samples that into vk.aoBlur.
	//
	// Twenty-five neighbours, each of which marched its own set of slice
	// directions, are twenty-five independent estimates of one integral - so
	// the blur is not a smoothing filter, it is the measurement taken twenty-five
	// times. See the note at the top of aoblur.frag for what it must NOT
	// average and why the distance rides in the second channel.
	//
	// Both steps at the occlusion target's own size and not the frame's - see
	// vk_ao_size. A graph that cannot run leaves both images as they were, and
	// the multiply below applies last frame's term: a smaller fault than a
	// frame with an unended render pass.
	{
		const vkScreenImage_t images[] = {
			vk_screen_written( "scene depth", vk.scene_depth_image, VK_FORMAT_R32_SFLOAT, glConfig.vidWidth, glConfig.vidHeight ),
			vk_screen_target( "ambient occlusion", vk.ao.image, vk.ao.image_view, VK_FORMAT_R16G16_SFLOAT, vk.aoWidth, vk.aoHeight ),
			vk_screen_target( "ambient occlusion blur", vk.aoBlur.image, vk.aoBlur.image_view, VK_FORMAT_R16G16_SFLOAT, vk.aoWidth, vk.aoHeight ),
		};
		const vkScreenStep_t steps[] = {
			{ "ambient occlusion", VKZ_AO, 1, { 0, 0 }, 1, vk_ao_draw },
			{ "ambient occlusion blur", VKZ_AO, 2, { 1, 0 }, 1, vk_ao_blur_draw },
		};

		// Without its pipeline the blur is left out and vk.aoBlur keeps what it
		// had, as it did before the graph.
		const vkScreenDesc_t desc = { "ambient occlusion", images, ARRAY_LEN( images ),
			steps, vk.ao_blur_pipeline != VK_NULL_HANDLE ? 2u : 1u };

		s_aoGraph.run( desc, vk.cmd->command_buffer );
	}

	// Back to the scene pass, keeping RENDER_PASS_MAIN and loading depth laid
	// down by RB_DepthPrepass. Must use vk_begin_post_depth_extract_render_pass
	// (not vk_begin_post_blend_render_pass, which sets RENDER_PASS_POST_BLEND
	// and would prevent RB_EndOpaqueSurfaces / soft particles from running).
	// FX-12: aoapply.frag (DST_COLOR * ZERO over the whole HDR frame) is no
	// longer run here; gen_frag.tmpl samples vk.aoBlur via VK_DESC_UNIFORM_AO_BINDING
	// and applies it only to ambient/IBL terms without touching direct light.
	vk_begin_post_depth_extract_render_pass();
	vk_clear_descriptor_cache();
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

	vk_begin_post_blend_render_pass( SCENE_PASS_POST_DEPTH, qfalse );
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
	vk_begin_post_blend_render_pass( SCENE_PASS_POST_DEPTH, qfalse );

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

	// Everything clobbered, put back - the same helper as vk_bloom and
	// vk_tonemap. It also forces the viewport and depth range to be set again,
	// which this pass did not need but costs one state set.
	vk_restore_state_after_post_process();
}

// The curve's pass, on the render graph (RG-12). The exposure is worked out in
// vk_tonemap, every frame, and read here.
static vkScreenGraph s_tonemapGraph;
static float s_tonemapExposure;

static void vk_tonemap_draw( VkCommandBuffer cmd )
{
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tonemap_pipeline );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.color_descriptor, 0, NULL );
	vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( float ), &s_tonemapExposure );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
}

/*
=================
vk_tonemap

The curve, applied between the world and the interface.

Two passes and one shader module. The first carries the scene out to
vk.tonemap.image with the curve on it; the second brings it back with the curve
off, which makes it a copy. That shape is not a preference: a pass may not
read the image it is writing, and this is the same two-step vk_bloom above
already uses. Neither step has a barrier written by hand: the first is on the
render graph, which derives them (RG-12), and the second goes through the main
framebuffer's render pass, whose layouts are its own.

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
		s_tonemapExposure = vk.tonemap.exposure * (float)( 1 << tr.overbrightBits );

		// The curve's target is written whole, so it comes in from UNDEFINED:
		// it shares memory with the other islands (vk_attachments.cpp, RG-04).
		vkScreenImage_t curve = vk_screen_target( "tone map", vk.tonemap.image, vk.tonemap.image_view, vk.color_format, glConfig.vidWidth, glConfig.vidHeight );
		curve.layout = VK_IMAGE_LAYOUT_UNDEFINED;
		curve.lastStage = VK_ISLAND_SRC_STAGES;
		curve.lastAccess = VK_ISLAND_SRC_ACCESS;

		const vkScreenImage_t images[] = {
			vk_screen_written( "scene colour", vk.color_image, vk.color_format, glConfig.vidWidth, glConfig.vidHeight ),
			curve,
		};
		const vkScreenStep_t steps[] = {
			{ "tone map", VKZ_POST, 1, { 0, 0 }, 1, vk_tonemap_draw },
		};
		const vkScreenDesc_t desc = { "tone map", images, ARRAY_LEN( images ), steps, ARRAY_LEN( steps ) };

		// A graph that cannot run leaves the tone map's image as it was, and
		// the pass below copies last frame's picture back: a smaller fault than
		// a frame with an unended render pass.
		s_tonemapGraph.run( desc, vk.cmd->command_buffer );
	}

	// And said out loud, so the frame after this one knows not to do it again.
	backEnd.doneOverbright = qtrue;

	// and back
	vk_begin_post_blend_render_pass( SCENE_PASS_POST_DEPTH, qfalse );
	vkCmdBindPipeline( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tonemap_blend_pipeline );
	vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process, 0, 1, &vk.tonemap.descriptor, 0, NULL );
	vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );

	// Everything the two passes above clobbered, put back. Same list and same
	// reason as vk_bloom - the drawing that follows is the interface, and it
	// expects to find the state it left.
	vk_restore_state_after_post_process();

	backEnd.doneTonemap = qtrue;

	return qtrue;
}
