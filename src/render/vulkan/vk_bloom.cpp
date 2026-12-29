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
#include "vk_film_finish.h"
#include "vk_lut.h"
#include "dffx/dffx_profile.h"
#include "vk_backdrop_blur.h"
#include "tr_underwater.h"
#include "tr_motion_blur.h"
#include "tr_smaa_lut.h"
#include "tr_godrays.h"
#include "rg_execute.h"
#include "vk_device_pick.h"
#include "vk_draw_state.h"
#include "vk_hdr_analysis.h"
#include "vk_screen_graph.h"

/*
FX-08: CoD:AW 5-mip bloom pyramid (extract to 1/2, 4x 13-tap downsample with
Karis average on mip 0 -> 1, 4x additive 3x3 tent upsample back to mip 0) on
the render graph (RG-01, RG-12).
*/
static void vk_tonemap_measure_blits( VkCommandBuffer cmd );

namespace {

static void vk_bloom_graph_barrier( VkCommandBuffer cmd, const VkDependencyInfo *dependency, void * )
{
	vkCmdPipelineBarrier2( cmd, dependency );
}

static float s_dofCocPush[9];
static float s_dofBokehPush[4];
static df3::underwater::PushData s_underwaterPush;
static df3::motion_blur::History s_motionBlurHistory;
static df3::motion_blur::PushData s_motionBlurPush;
static float s_smaaEdgePush[4];
static float s_smaaWeightPush[4];
static float s_smaaBlendPush[4];
static df3::godrays::PushData s_godraysPush;
static float s_godraysBlurPush[4];

// ENG-55: 3D .cube LUT cache & zonal post_process_volume runtime state.
struct LoadedColorLut {
	std::string key;
	image_t *img = nullptr;
	int size = 16;
	bool failed = false;
};
static std::vector<LoadedColorLut> s_colorLutCache;
static df3::lut::PostProcessLevelConfig s_ppConfig;
static df3::lut::PostProcessRuntimeState s_ppState;
static float s_ppLastTimeSec = -1.0f;
static int s_ppLastEvalFrame = -1;
static uint32_t s_lutCacheGen = 0;

static VkDescriptorSet s_activeLutDescA = VK_NULL_HANDLE;
static VkDescriptorSet s_activeLutDescB = VK_NULL_HANDLE;
static VkDescriptorSet s_identityLutDesc = VK_NULL_HANDLE;
static float s_activeLutSizeA = 16.0f;
static float s_activeLutSizeB = 16.0f;
static float s_activeLutIntensity = 0.0f;
static float s_activeLutBlend = 0.0f;
static float s_activeBloomScale[4] = { 1.0f, 0.0f, 0.0f, 0.0f };

static image_t *vk_ensure_identity_lut( void )
{
	if ( tr.identityLutImage && tr.identityLutImage->descriptor_set != VK_NULL_HANDLE ) {
		return tr.identityLutImage;
	}
	return tr.empty3dImage;
}

static bool vk_read_cube_lut_from_vfs( const std::string &normName, df3::lut::Lut3DData &out, std::string &usedPath, std::string &err )
{
	if ( normName.empty() ) {
		return false;
	}
	std::string candidates[4];
	int count = 0;
	const bool hasExt = ( normName.size() >= 5 && normName.compare( normName.size() - 5, 5, ".cube" ) == 0 );
	const bool hasSlash = ( normName.find( '/' ) != std::string::npos );
	if ( !hasSlash ) {
		if ( !hasExt ) {
			candidates[count++] = "luts/" + normName + ".cube";
		}
		candidates[count++] = "luts/" + normName;
	}
	if ( !hasExt ) {
		candidates[count++] = normName + ".cube";
	}
	candidates[count++] = normName;

	for ( int i = 0; i < count; ++i ) {
		void *buf = nullptr;
		const int len = FS_ReadFile( candidates[i].c_str(), &buf );
		if ( len > 0 && buf ) {
			const bool ok = df3::lut::ParseCubeLut(
				std::string_view( static_cast<const char *>( buf ), static_cast<size_t>( len ) ),
				out, err );
			FS_FreeFile( buf );
			usedPath = candidates[i];
			return ok;
		}
		if ( buf ) {
			FS_FreeFile( buf );
		}
	}
	err = "file not found in VFS";
	usedPath = candidates[0];
	return false;
}

static const LoadedColorLut *vk_resolve_color_lut( const std::string &rawName )
{
	const std::string key = df3::lut::NormalizeLutName( rawName );
	if ( key.empty() || key == "neutral" || key == "identity" ) {
		return nullptr;
	}
	for ( const LoadedColorLut &e : s_colorLutCache ) {
		if ( e.key == key ) {
			return ( !e.failed && e.img && e.img->descriptor_set != VK_NULL_HANDLE ) ? &e : nullptr;
		}
	}

	LoadedColorLut entry{};
	entry.key = key;
	df3::lut::Lut3DData parsed{};
	std::string usedPath, err;
	if ( vk_read_cube_lut_from_vfs( key, parsed, usedPath, err ) ) {
		char imgName[MAX_QPATH];
		Com_sprintf( imgName, sizeof( imgName ), "*lut3d_%u_%s", ++s_lutCacheGen, key.c_str() );
		entry.img = R_CreateImage3D( imgName, parsed.rgba8.data(), parsed.size, parsed.size, parsed.size );
		vk_flush_staging_buffer( qfalse );
		entry.size = parsed.size;
		entry.failed = ( entry.img == nullptr || entry.img->descriptor_set == VK_NULL_HANDLE );
	} else {
		entry.failed = true;
		CL_RefPrintf( PRINT_WARNING, "ENG-55: failed to load 3D LUT '%s' (%s): %s\n",
			key.c_str(), usedPath.c_str(), err.c_str() );
	}
	s_colorLutCache.push_back( std::move( entry ) );
	const LoadedColorLut &stored = s_colorLutCache.back();
	return ( !stored.failed && stored.img && stored.img->descriptor_set != VK_NULL_HANDLE ) ? &stored : nullptr;
}

// MIG-01: Resolve .dfm LiquidParams matching viewContents from loaded map shaders,
// falling back to the canonical dfm::DefaultLiquidParams preset.
static df3::dfm::LiquidParams vk_resolve_underwater_liquid_params( int viewContents )
{
	const df3::dfm::LiquidKind kind = df3::underwater::KindFromContents( viewContents );
	liquidType_t want = LIQUID_WATER;
	if ( kind == df3::dfm::LiquidKind::Lava ) {
		want = LIQUID_LAVA;
	} else if ( kind == df3::dfm::LiquidKind::Slime ) {
		want = LIQUID_SLIME;
	}
	for ( int i = 0; i < tr.numShaders; ++i ) {
		const shader_t *sh = tr.shaders[i];
		if ( sh && sh->hasLiquidParams && sh->liquidType == want ) {
			return sh->liquidParams;
		}
	}
	return df3::dfm::DefaultLiquidParams( kind );
}
static float s_tonemapExposure = 1.0f;

static void vk_begin_color_pass( VkCommandBuffer cmd, VkImageView view, uint32_t w, uint32_t h, bool loadExisting )
{
	vk.renderWidth = w;
	vk.renderHeight = h;
	vk.renderScaleX = vk.renderScaleY = 1.0f;

	VkRenderingAttachmentInfo color{};
	color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	color.imageView = view;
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

static void vk_begin_scene_composite_pass( VkCommandBuffer cmd )
{
	vk.renderPassIndex = RENDER_PASS_POST_BLEND;
	vk.renderWidth = glConfig.vidWidth;
	vk.renderHeight = glConfig.vidHeight;
	vk.renderScaleX = vk.renderScaleY = 1.0f;

	VkRenderingAttachmentInfo color{};
	color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

	if ( vk.msaaActive ) {
		color.imageView = vk.msaa_image_view;
		color.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
		color.resolveImageView = vk.color_image_view;
		color.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	} else {
		color.imageView = vk.color_image_view;
	}

	VkRenderingAttachmentInfo depth{};
	depth.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	depth.imageView = vk.depth_image_view;
	depth.imageLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	depth.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	depth.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

	VkRenderingInfo info{};
	info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
	info.renderArea.extent.width = (uint32_t)glConfig.vidWidth;
	info.renderArea.extent.height = (uint32_t)glConfig.vidHeight;
	info.layerCount = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments = &color;
	info.pDepthAttachment = &depth;
	if ( vk_format_has_stencil( vk.depth_format ) ) {
		info.pStencilAttachment = &depth;
	}

	vkCmdBeginRendering( cmd, &info );
}

// MIG-07: Color-only scene pass (no depth/stencil attachment) so Force Sight
// can read vk.depth_image's stencil aspect as a sampled texture while blending
// outlines onto the HDR scene buffer.
static void vk_begin_scene_color_only_pass( VkCommandBuffer cmd )
{
	vk.renderPassIndex = RENDER_PASS_POST_BLEND;
	vk.renderWidth = glConfig.vidWidth;
	vk.renderHeight = glConfig.vidHeight;
	vk.renderScaleX = vk.renderScaleY = 1.0f;

	VkRenderingAttachmentInfo color{};
	color.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
	color.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
	color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

	if ( vk.msaaActive ) {
		color.imageView = vk.msaa_image_view;
		color.resolveMode = VK_RESOLVE_MODE_AVERAGE_BIT;
		color.resolveImageView = vk.color_image_view;
		color.resolveImageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
	} else {
		color.imageView = vk.color_image_view;
	}

	VkRenderingInfo info{};
	info.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
	info.renderArea.extent.width = (uint32_t)glConfig.vidWidth;
	info.renderArea.extent.height = (uint32_t)glConfig.vidHeight;
	info.layerCount = 1;
	info.colorAttachmentCount = 1;
	info.pColorAttachments = &color;

	vkCmdBeginRendering( cmd, &info );
}

enum : uint32_t {
	kPostDof        = 1u << 0,
	kPostBloom      = 1u << 1,
	kPostHdrStats   = 1u << 2,
	kPostMeasure    = 1u << 3,
	kPostTonemap    = 1u << 4,
	kPostForceSight = 1u << 5,
	kPostUnderwater = 1u << 6,
	kPostMotionBlur = 1u << 7,
	kPostSmaa       = 1u << 8,
	kPostGodrays    = 1u << 9,
};

// RG-28: Single unified post-process rg::Graph combining DoF (3 passes),
// CoD:AW 5-mip bloom (10 passes), HDR stats copy (transfer), exposure measure
// (transfer), and tonemap (2 passes) into ONE compiled graph with automatic
// synchronization2 barriers and zero redundant scene-pass reopen/close cycles.
class vkPostProcessGraph
{
public:
	bool run( uint32_t mask, VkCommandBuffer cmd )
	{
		if ( mask == 0u ) {
			return false;
		}
		if ( stale( mask ) ) {
			m_ok = build( mask );
			m_built = true;
			m_saidRun = false;
			if ( !m_ok ) {
				return false;
			}
		}
		if ( !m_ok ) {
			return false;
		}
		if ( !m_exec.execute( m_graph, cmd, vk_bloom_graph_barrier, nullptr ) ) {
			if ( !m_saidRun ) {
				CL_RefPrintf( PRINT_WARNING, "post-process: render graph did not execute: %s\n",
					m_exec.lastError().c_str() );
				m_saidRun = true;
			}
			return false;
		}
		return true;
	}

private:
	enum PassKindTag : uint8_t {
		kPassForceSight,
		kPassUnderwater,
		kPassDofCoc,
		kPassDofBokeh,
		kPassDofComposite,
		kPassMotionBlur,
		kPassGodraysMarch,
		kPassGodraysBlur,
		kPassGodraysApply,
		kPassBloomExtract,
		kPassBloomDown,
		kPassBloomUp,
		kPassBloomBlend,
		kPassHdrStatsCopy,
		kPassTonemapMeasure,
		kPassTonemapCurve,
		kPassTonemapCopy,
		kPassSmaaEdge,
		kPassSmaaWeights,
		kPassSmaaBlend,
	};

	struct PassCtx {
		const vkPostProcessGraph *self;
		PassKindTag kind;
		uint32_t srcMip;
		uint32_t dstMip;
		uint32_t pipeIdx;
	};

	static constexpr uint32_t kMaxPostPasses = 32;

	bool stale( uint32_t mask ) const
	{
		if ( !m_built || m_mask != mask || m_msaa != ( vk.msaaActive ? true : false )
			|| m_vidW != (uint32_t)glConfig.vidWidth || m_vidH != (uint32_t)glConfig.vidHeight
			|| m_capW != (uint32_t)gls.captureWidth || m_capH != (uint32_t)gls.captureHeight
			|| m_colorFormat != vk.color_format || m_bloomFormat != vk.bloom_format
			|| m_colorImg != vk.color_image || m_msaaImg != vk.msaa_image ) {
			return true;
		}
		if ( ( mask & kPostForceSight ) && m_depthImg != vk.depth_image ) {
			return true;
		}
		if ( ( mask & ( kPostDof | kPostUnderwater | kPostMotionBlur | kPostGodrays ) ) && m_sceneDepthImg != vk.scene_depth_image ) {
			return true;
		}
		if ( ( mask & kPostGodrays ) && ( m_godraysRawImg != vk.godrays.raw_image || m_godraysBlurImg != vk.godrays.blur_image ) ) {
			return true;
		}
		if ( ( mask & kPostDof ) && ( m_dofCocImg != vk.dof.coc_image || m_dofBokehImg != vk.dof.bokeh_image ) ) {
			return true;
		}
		if ( mask & kPostBloom ) {
			for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS; i++ ) {
				if ( m_bloomImg[i] != vk.bloom_image[i] || m_bloomView[i] != vk.bloom_image_view[i] ) {
					return true;
				}
			}
		}
		if ( ( mask & kPostMeasure ) && m_lumImg != vk.tonemap.lum_image ) {
			return true;
		}
		if ( ( mask & ( kPostTonemap | kPostUnderwater | kPostMotionBlur | kPostSmaa ) ) && m_tonemapImg != vk.tonemap.image ) {
			return true;
		}
		if ( ( mask & kPostSmaa ) && ( m_smaaEdgesImg != vk.smaa.edges_image || m_smaaWeightsImg != vk.smaa.weights_image ) ) {
			return true;
		}
		return false;
	}

	static void recordPass( VkCommandBuffer cmd, void *user )
	{
		const PassCtx *ctx = (const PassCtx *)user;
		const vkPostProcessGraph *self = ctx->self;

		switch ( ctx->kind ) {
		case kPassForceSight:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_scene_color_only_pass( cmd );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.forcesight_pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout_post_process, 0, 1, &vk.stencil_sample_descriptor, 0, nullptr );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassUnderwater:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_color_pass( cmd, vk.tonemap.image_view,
				(uint32_t)glConfig.vidWidth, (uint32_t)glConfig.vidHeight, false );
			{
				VkDescriptorSet sets[2] = { vk.color_descriptor, vk.scene_depth_descriptor };
				vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.underwater_pipeline );
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
					vk.pipeline_layout_blend, 0, 2, sets, 0, nullptr );
				vkCmdPushConstants( cmd, vk.pipeline_layout_blend,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_underwaterPush ), &s_underwaterPush );
				vkCmdDraw( cmd, 4, 1, 0, 0 );
			}
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassDofCoc:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_color_pass( cmd, vk.dof.coc_image_view, vk.dof.width, vk.dof.height, false );
			{
				VkDescriptorSet sets[2] = { vk.color_descriptor, vk.scene_depth_descriptor };
				vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_coc_pipeline );
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
					vk.pipeline_layout_blend, 0, 2, sets, 0, nullptr );
				vkCmdPushConstants( cmd, vk.pipeline_layout_blend,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_dofCocPush ), s_dofCocPush );
				vkCmdDraw( cmd, 4, 1, 0, 0 );
			}
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassDofBokeh:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_color_pass( cmd, vk.dof.bokeh_image_view, vk.dof.width, vk.dof.height, false );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_bokeh_pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout_post_process, 0, 1, &vk.dof.coc_descriptor, 0, nullptr );
			vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
				VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_dofBokehPush ), s_dofBokehPush );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassDofComposite:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_scene_composite_pass( cmd );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.dof_composite_pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout_post_process, 0, 1, &vk.dof.bokeh_descriptor, 0, nullptr );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassMotionBlur:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_color_pass( cmd, vk.tonemap.image_view,
				(uint32_t)glConfig.vidWidth, (uint32_t)glConfig.vidHeight, false );
			{
				VkDescriptorSet sets[2] = { vk.color_descriptor, vk.scene_depth_descriptor };
				vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.motion_blur_pipeline );
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
					vk.pipeline_layout_blend, 0, 2, sets, 0, nullptr );
				vkCmdPushConstants( cmd, vk.pipeline_layout_blend,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_motionBlurPush ), &s_motionBlurPush );
				vkCmdDraw( cmd, 4, 1, 0, 0 );
			}
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassGodraysMarch:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_color_pass( cmd, vk.godrays.raw_image_view, vk.godrays.width, vk.godrays.height, false );
			{
				VkDescriptorSet lightGridSet = ( tr.lightGridImage != nullptr )
					? tr.lightGridImage->descriptor_set
					: tr.empty3dImage->descriptor_set;
				// P5-9 (ENG-53): bind smooth prefiltered sky IBL (or raw skyCubeImage / emptyCubemap fallback)
				// for sky-tinted Aerial Perspective on distant terrain and horizons.
				image_t *skyEnvImg = tr.emptyCubemap;
				if ( tr.skyCubeIsMap ) {
					if ( tr.skyIblCubemap.prefiltered_image
						&& tr.skyIblCubemap.prefiltered_image->descriptor_set != VK_NULL_HANDLE ) {
						skyEnvImg = tr.skyIblCubemap.prefiltered_image;
					} else if ( tr.skyCubeImage && tr.skyCubeImage->descriptor_set != VK_NULL_HANDLE ) {
						skyEnvImg = tr.skyCubeImage;
					}
				}
				VkDescriptorSet sets[4] = {
					vk.cmd->uniform_descriptor,
					tr.blueNoiseImage->descriptor_set,
					lightGridSet,
					skyEnvImg->descriptor_set
				};
				uint32_t dynOffsets[VK_DESC_UNIFORM_COUNT] = {
					0u,
					vk.cmd->camera_ubo_offset,
					vk.cmd->light_ubo_offset,
					0u,
					0u,
					vk.cmd->fogs_ubo_offset,
					0u
				};
				vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.godrays_march_pipeline );
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
					vk.pipeline_layout_godrays, 0, 4, sets, VK_DESC_UNIFORM_COUNT, dynOffsets );
				vkCmdPushConstants( cmd, vk.pipeline_layout_godrays,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_godraysPush ), &s_godraysPush );
				vkCmdDraw( cmd, 4, 1, 0, 0 );
			}
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassGodraysBlur:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_color_pass( cmd, vk.godrays.blur_image_view, vk.godrays.width, vk.godrays.height, false );
			{
				VkDescriptorSet sets[2] = { vk.godrays.raw_descriptor, vk.scene_depth_descriptor };
				vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.godrays_blur_pipeline );
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
					vk.pipeline_layout_blend, 0, 2, sets, 0, nullptr );
				vkCmdPushConstants( cmd, vk.pipeline_layout_blend,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_godraysBlurPush ), s_godraysBlurPush );
				vkCmdDraw( cmd, 4, 1, 0, 0 );
			}
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassGodraysApply:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_scene_composite_pass( cmd );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.godrays_apply_pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout_post_process, 0, 1, &vk.godrays.blur_descriptor, 0, nullptr );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassBloomExtract:
			vk_gpu_zone_begin( VKZ_BLOOM );
			vk_begin_color_pass( cmd, self->m_bloomView[ctx->dstMip],
				self->m_mipW[ctx->dstMip], self->m_mipH[ctx->dstMip], false );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_extract_pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process,
				0, 1, &vk.color_descriptor, 0, nullptr );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassBloomDown:
			vk_gpu_zone_begin( VKZ_BLOOM );
			{
				const float push[4] = {
					1.0f / (float)self->m_mipW[ctx->srcMip],
					1.0f / (float)self->m_mipH[ctx->srcMip],
					( ctx->srcMip == 0u ) ? 1.0f : 0.0f, // Karis average on mip 0 -> 1
					0.0f,
				};
				vk_begin_color_pass( cmd, self->m_bloomView[ctx->dstMip],
					self->m_mipW[ctx->dstMip], self->m_mipH[ctx->dstMip], false );
				vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_blur_pipeline[ctx->pipeIdx] );
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process,
					0, 1, &vk.bloom_image_descriptor[ctx->srcMip], 0, nullptr );
				vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( push ), push );
				vkCmdDraw( cmd, 4, 1, 0, 0 );
				vkCmdEndRendering( cmd );
			}
			vk_gpu_zone_end();
			break;

		case kPassBloomUp:
			vk_gpu_zone_begin( VKZ_BLOOM );
			{
				const float push[4] = {
					1.0f / (float)self->m_mipW[ctx->srcMip],
					1.0f / (float)self->m_mipH[ctx->srcMip],
					1.0f, // 3x3 tent filter radius in source texels
					0.0f,
				};
				vk_begin_color_pass( cmd, self->m_bloomView[ctx->dstMip],
					self->m_mipW[ctx->dstMip], self->m_mipH[ctx->dstMip], true );
				vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_blur_pipeline[ctx->pipeIdx] );
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.pipeline_layout_post_process,
					0, 1, &vk.bloom_image_descriptor[ctx->srcMip], 0, nullptr );
				vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( push ), push );
				vkCmdDraw( cmd, 4, 1, 0, 0 );
				vkCmdEndRendering( cmd );
			}
			vk_gpu_zone_end();
			break;

		case kPassBloomBlend:
			vk_gpu_zone_begin( VKZ_BLOOM );
			vk_begin_scene_composite_pass( cmd );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.bloom_blend_pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout_post_process, 0, 1, &vk.bloom_image_descriptor[0], 0, nullptr );
			vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
				VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_activeBloomScale ), s_activeBloomScale );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassHdrStatsCopy:
			{
				VkBufferImageCopy copy{};
				copy.bufferOffset = (VkDeviceSize)vk.cmd_index * vk.tonemap.stats_slot_bytes;
				copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
				copy.imageSubresource.mipLevel = 0;
				copy.imageSubresource.baseArrayLayer = 0;
				copy.imageSubresource.layerCount = 1;
				copy.imageExtent.width = vk.tonemap.stats_width;
				copy.imageExtent.height = vk.tonemap.stats_height;
				copy.imageExtent.depth = 1;

				vkCmdCopyImageToBuffer( cmd, vk.color_image,
					VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, vk.tonemap.stats_buffer, 1, &copy );
			}
			break;

		case kPassTonemapMeasure:
			vk_tonemap_measure_blits( cmd );
			break;

		case kPassTonemapCurve:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_color_pass( cmd, vk.tonemap.image_view,
				(uint32_t)glConfig.vidWidth, (uint32_t)glConfig.vidHeight, false );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tonemap_pipeline );
			{
				const bool hasBloom = ( ctx->srcMip != 0 );
				VkDescriptorSet sets[4] = {
					vk.color_descriptor,
					hasBloom ? vk.bloom_image_descriptor[0] : vk.color_descriptor,
					s_activeLutDescA,
					s_activeLutDescB
				};
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
					vk.pipeline_layout_blend, 0, 4, sets, 0, nullptr );

				const bool isWorldView = ( ( backEnd.refdef.rdflags & RDF_NOWORLDMODEL ) == 0 );
				df3::film::FilmFinishInput fi{};
				fi.mode            = ( isWorldView && r_filmFinish ) ? r_filmFinish->integer : 0;
				fi.halation        = r_filmHalation ? r_filmHalation->value : 0.35f;
				fi.grain           = r_filmGrain ? r_filmGrain->value : 0.24f;
				fi.grade           = r_filmGrade ? r_filmGrade->value : 0.35f;
				fi.vignette        = r_filmVignette ? r_filmVignette->value : 0.18f;
				float chromatic = r_filmChromatic ? r_filmChromatic->value : 0.12f;
				const float hitCa = std::max(
					backEnd.refdef.visorHitChromatic,
					r_visorHitChromatic ? r_visorHitChromatic->value : 0.0f );
				if ( isWorldView && ( !r_visorChromatic || r_visorChromatic->integer != 0 ) &&
					 hitCa > 0.001f ) {
					chromatic = std::clamp( chromatic + std::clamp( hitCa, 0.0f, 0.5f ), 0.0f, 1.0f );
				}
				fi.chromatic       = chromatic;
				fi.width           = glConfig.vidWidth;
				fi.height          = glConfig.vidHeight;
				fi.timeSec         = backEnd.refdef.floatTime;
				fi.exposure        = s_tonemapExposure;
				fi.laGoggles       = ( backEnd.refdef.rdflags & RDF_doLAGoggles ) != 0;
				fi.hasBloom        = hasBloom;
				fi.toneMapActive   = ( r_toneMap && r_toneMap->integer != 0 );
				fi.debugViewActive = ( r_debugView && r_debugView->integer != 0 );
				fi.lutIntensity    = isWorldView ? s_activeLutIntensity : 0.0f;
				fi.lutBlend        = s_activeLutBlend;
				fi.lutSizeA        = s_activeLutSizeA;
				fi.lutSizeB        = s_activeLutSizeB;
				if ( isWorldView ) {
					const int dm = r_ditherMode ? r_ditherMode->integer : -1;
					if ( dm >= 0 ) {
						fi.ditherMode = Com_Clampi( 0, 3, dm );
					} else if ( fi.mode > 0 ) {
						fi.ditherMode = static_cast<int>( dffx::GetProfileCaps( dffx::Profile::DF3 ).ditherMode );
					}
				}

				const df3::film::TonemapPushConstants tmPush = df3::film::BuildTonemapPush( fi );
				vkCmdPushConstants( cmd, vk.pipeline_layout_blend,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( tmPush ), &tmPush );
			}
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassTonemapCopy:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_scene_composite_pass( cmd );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.tonemap_blend_pipeline );
			{
				VkDescriptorSet sets[4] = {
					vk.tonemap.descriptor,
					vk.tonemap.descriptor,
					s_identityLutDesc,
					s_identityLutDesc
				};
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
					vk.pipeline_layout_blend, 0, 4, sets, 0, nullptr );
				const df3::film::TonemapPushConstants copyPush{};
				vkCmdPushConstants( cmd, vk.pipeline_layout_blend,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( copyPush ), &copyPush );
			}
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassSmaaEdge:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_color_pass( cmd, vk.smaa.edges_image_view,
				(uint32_t)glConfig.vidWidth, (uint32_t)glConfig.vidHeight, false );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.smaa_edge_pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout_post_process, 0, 1, &vk.tonemap.descriptor, 0, nullptr );
			vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
				VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_smaaEdgePush ), s_smaaEdgePush );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassSmaaWeights:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_color_pass( cmd, vk.smaa.weights_image_view,
				(uint32_t)glConfig.vidWidth, (uint32_t)glConfig.vidHeight, false );
			{
				VkDescriptorSet sets[3] = {
					vk.smaa.edges_descriptor,
					tr.smaaAreaImage->descriptor_set,
					tr.smaaSearchImage->descriptor_set
				};
				vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.smaa_weights_pipeline );
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
					vk.pipeline_layout_blend, 0, 3, sets, 0, nullptr );
				vkCmdPushConstants( cmd, vk.pipeline_layout_blend,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_smaaWeightPush ), s_smaaWeightPush );
				vkCmdDraw( cmd, 4, 1, 0, 0 );
			}
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;

		case kPassSmaaBlend:
			vk_gpu_zone_begin( VKZ_POST );
			vk_begin_scene_composite_pass( cmd );
			{
				VkDescriptorSet sets[2] = { vk.tonemap.descriptor, vk.smaa.weights_descriptor };
				vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.smaa_blend_pipeline );
				vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
					vk.pipeline_layout_blend, 0, 2, sets, 0, nullptr );
				vkCmdPushConstants( cmd, vk.pipeline_layout_blend,
					VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_smaaBlendPush ), s_smaaBlendPush );
				vkCmdDraw( cmd, 4, 1, 0, 0 );
			}
			vkCmdEndRendering( cmd );
			vk_gpu_zone_end();
			break;
		}
	}

	bool build( uint32_t mask )
	{
		m_mask = mask;
		m_msaa = vk.msaaActive ? true : false;
		m_vidW = (uint32_t)glConfig.vidWidth;
		m_vidH = (uint32_t)glConfig.vidHeight;
		m_capW = (uint32_t)gls.captureWidth;
		m_capH = (uint32_t)gls.captureHeight;
		m_colorFormat = vk.color_format;
		m_bloomFormat = vk.bloom_format;
		m_colorImg = vk.color_image;
		m_msaaImg = vk.msaa_image;
		m_depthImg = vk.depth_image;
		m_dofCocImg = vk.dof.coc_image;
		m_dofBokehImg = vk.dof.bokeh_image;
		m_sceneDepthImg = vk.scene_depth_image;
		m_lumImg = vk.tonemap.lum_image;
		m_tonemapImg = vk.tonemap.image;
		m_smaaEdgesImg = vk.smaa.edges_image;
		m_smaaWeightsImg = vk.smaa.weights_image;
		m_godraysRawImg = vk.godrays.raw_image;
		m_godraysBlurImg = vk.godrays.blur_image;

		m_mipW[0] = MAX( 1u, m_capW / 2u );
		m_mipH[0] = MAX( 1u, m_capH / 2u );
		for ( uint32_t i = 1; i < VK_NUM_BLOOM_MIPS; i++ ) {
			m_mipW[i] = MAX( 1u, m_mipW[i - 1] / 2u );
			m_mipH[i] = MAX( 1u, m_mipH[i - 1] / 2u );
		}
		for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS; i++ ) {
			m_bloomImg[i] = vk.bloom_image[i];
			m_bloomView[i] = vk.bloom_image_view[i];
		}

		rg::Graph &g = m_graph;
		g.reset();

		const VkPipelineStageFlags2 fragment = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
		const VkPipelineStageFlags2 colorOut = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
		const VkPipelineStageFlags2 transfer = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
		const VkAccessFlags2 sampled = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
		const VkAccessFlags2 colorWrite = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
		const VkAccessFlags2 colorRW = VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
		const VkAccessFlags2 transferRead = VK_ACCESS_2_TRANSFER_READ_BIT;
		const VkAccessFlags2 transferWrite = VK_ACCESS_2_TRANSFER_WRITE_BIT;
		const VkImageLayout readLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
		const VkImageLayout attachLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;

		rg::TextureDesc sceneDesc{};
		sceneDesc.width = m_vidW;
		sceneDesc.height = m_vidH;
		sceneDesc.format = m_colorFormat;
		sceneDesc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

		const rg::ResourceHandle hScene = g.importTexture( "scene colour", sceneDesc, readLayout,
			colorOut | fragment, colorWrite | sampled );

		rg::ResourceHandle hMsaa = rg::kInvalidHandle;
		if ( m_msaa ) {
			hMsaa = g.importTexture( "scene msaa", sceneDesc, attachLayout, colorOut, colorWrite );
		}

		rg::ResourceHandle hStencil = rg::kInvalidHandle;
		const VkPipelineStageFlags2 depthStage =
			VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
		const VkAccessFlags2 depthRW =
			VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		if ( mask & kPostForceSight ) {
			rg::TextureDesc sDesc{};
			sDesc.width = m_vidW;
			sDesc.height = m_vidH;
			sDesc.format = vk.depth_format;
			sDesc.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
			hStencil = g.importTexture( "scene depth stencil", sDesc,
				VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL,
				depthStage, VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT );
		}

		rg::ResourceHandle hDepth = rg::kInvalidHandle;
		if ( mask & ( kPostDof | kPostUnderwater | kPostMotionBlur | kPostGodrays ) ) {
			rg::TextureDesc dDesc{};
			dDesc.width = m_vidW;
			dDesc.height = m_vidH;
			dDesc.format = VK_FORMAT_R32_SFLOAT;
			dDesc.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
			hDepth = g.importTexture( "scene depth", dDesc, readLayout, colorOut | fragment, colorWrite | sampled );
		}
		rg::ResourceHandle hDofCoc = rg::kInvalidHandle;
		rg::ResourceHandle hDofBokeh = rg::kInvalidHandle;
		rg::ResourceHandle hGodraysRaw = rg::kInvalidHandle;
		rg::ResourceHandle hGodraysBlur = rg::kInvalidHandle;
		rg::ResourceHandle hBloom[VK_NUM_BLOOM_MIPS];
		for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS; i++ ) {
			hBloom[i] = rg::kInvalidHandle;
		}
		rg::ResourceHandle hHdrStats = rg::kInvalidHandle;
		rg::ResourceHandle hLum = rg::kInvalidHandle;
		rg::ResourceHandle hTonemap = rg::kInvalidHandle;
		if ( mask & ( kPostTonemap | kPostUnderwater | kPostMotionBlur | kPostSmaa ) ) {
			rg::TextureDesc tDesc{};
			tDesc.width = m_vidW;
			tDesc.height = m_vidH;
			tDesc.format = m_colorFormat;
			tDesc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
			hTonemap = g.importTexture( "tone map", tDesc, VK_IMAGE_LAYOUT_UNDEFINED,
				VK_ISLAND_SRC_STAGES, VK_ISLAND_SRC_ACCESS );
		}
		rg::ResourceHandle hSmaaEdges = rg::kInvalidHandle;
		rg::ResourceHandle hSmaaWeights = rg::kInvalidHandle;
		if ( mask & kPostSmaa ) {
			rg::TextureDesc eDesc{};
			eDesc.width = m_vidW;
			eDesc.height = m_vidH;
			eDesc.format = VK_FORMAT_R8G8_UNORM;
			eDesc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
			hSmaaEdges = g.importTexture( "smaa edges", eDesc, VK_IMAGE_LAYOUT_UNDEFINED,
				VK_ISLAND_SRC_STAGES, VK_ISLAND_SRC_ACCESS );

			rg::TextureDesc wDesc = eDesc;
			wDesc.format = VK_FORMAT_R8G8B8A8_UNORM;
			hSmaaWeights = g.importTexture( "smaa weights", wDesc, VK_IMAGE_LAYOUT_UNDEFINED,
				VK_ISLAND_SRC_STAGES, VK_ISLAND_SRC_ACCESS );
		}

		rg::PassHandle passes[kMaxPostPasses];
		uint32_t pCount = 0;

		auto writeSceneColorOnly = [&]( rg::PassHandle p ) {
			g.write( p, hScene, colorOut, colorRW, attachLayout );
			if ( m_msaa ) {
				g.write( p, hMsaa, colorOut, colorRW, attachLayout );
			}
		};

		auto writeScene = [&]( rg::PassHandle p ) {
			writeSceneColorOnly( p );
			if ( hStencil != rg::kInvalidHandle ) {
				g.write( p, hStencil, depthStage, depthRW, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL );
			}
		};

		// 0. Force Sight stencil outline & X-ray aura (MIG-07): runs before DoF/Bloom/Tonemap.
		if ( mask & kPostForceSight ) {
			passes[pCount] = g.addPass( "force sight" );
			g.read( passes[pCount], hStencil, fragment, sampled, VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL );
			writeSceneColorOnly( passes[pCount] );
			m_ctx[pCount++] = PassCtx{ this, kPassForceSight, 0, 0, 0 };
		}

		// 0b. Underwater UV warp + Beer-Lambert absorption (MIG-01): pings through hTonemap before DoF/Bloom.
		if ( mask & kPostUnderwater ) {
			passes[pCount] = g.addPass( "underwater" );
			g.read( passes[pCount], hScene, fragment, sampled, readLayout );
			g.read( passes[pCount], hDepth, fragment, sampled, readLayout );
			g.write( passes[pCount], hTonemap, colorOut, colorWrite, attachLayout );
			m_ctx[pCount++] = PassCtx{ this, kPassUnderwater, 0, 0, 0 };

			passes[pCount] = g.addPass( "underwater copy" );
			g.read( passes[pCount], hTonemap, fragment, sampled, readLayout );
			writeScene( passes[pCount] );
			m_ctx[pCount++] = PassCtx{ this, kPassTonemapCopy, 0, 0, 0 };
		}

		// 1. Depth of Field (FX-03): CoC -> bokeh -> composite onto scene
		if ( mask & kPostDof ) {
			rg::TextureDesc dofDesc{};
			dofDesc.width = vk.dof.width;
			dofDesc.height = vk.dof.height;
			dofDesc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
			dofDesc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
			hDofCoc = g.importTexture( "dof coc", dofDesc, VK_IMAGE_LAYOUT_UNDEFINED,
				VK_ISLAND_SRC_STAGES, VK_ISLAND_SRC_ACCESS );
			hDofBokeh = g.importTexture( "dof bokeh", dofDesc, VK_IMAGE_LAYOUT_UNDEFINED,
				VK_ISLAND_SRC_STAGES, VK_ISLAND_SRC_ACCESS );

			passes[pCount] = g.addPass( "dof coc" );
			g.read( passes[pCount], hScene, fragment, sampled, readLayout );
			g.read( passes[pCount], hDepth, fragment, sampled, readLayout );
			g.write( passes[pCount], hDofCoc, colorOut, colorWrite, attachLayout );
			m_ctx[pCount++] = PassCtx{ this, kPassDofCoc, 0, 0, 0 };

			passes[pCount] = g.addPass( "dof bokeh" );
			g.read( passes[pCount], hDofCoc, fragment, sampled, readLayout );
			g.write( passes[pCount], hDofBokeh, colorOut, colorWrite, attachLayout );
			m_ctx[pCount++] = PassCtx{ this, kPassDofBokeh, 0, 0, 0 };

			passes[pCount] = g.addPass( "dof composite" );
			g.read( passes[pCount], hDofBokeh, fragment, sampled, readLayout );
			writeScene( passes[pCount] );
			m_ctx[pCount++] = PassCtx{ this, kPassDofComposite, 0, 0, 0 };
		}

		// 1b. Camera-only motion blur (FX-04): depth reprojection through hTonemap before Bloom.
		if ( mask & kPostMotionBlur ) {
			passes[pCount] = g.addPass( "motion blur" );
			g.read( passes[pCount], hScene, fragment, sampled, readLayout );
			g.read( passes[pCount], hDepth, fragment, sampled, readLayout );
			g.write( passes[pCount], hTonemap, colorOut, colorWrite, attachLayout );
			m_ctx[pCount++] = PassCtx{ this, kPassMotionBlur, 0, 0, 0 };

			passes[pCount] = g.addPass( "motion blur copy" );
			g.read( passes[pCount], hTonemap, fragment, sampled, readLayout );
			writeScene( passes[pCount] );
			m_ctx[pCount++] = PassCtx{ this, kPassTonemapCopy, 0, 0, 0 };
		}

		// 1c. Screen-space sun godrays (VOL-27): half-res raymarch -> bilateral blur -> additive onto HDR scene before Bloom.
		if ( mask & kPostGodrays ) {
			rg::TextureDesc grDesc{};
			grDesc.width = vk.godrays.width;
			grDesc.height = vk.godrays.height;
			grDesc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
			grDesc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
			hGodraysRaw = g.importTexture( "godrays raw", grDesc, VK_IMAGE_LAYOUT_UNDEFINED,
				VK_ISLAND_SRC_STAGES, VK_ISLAND_SRC_ACCESS );
			hGodraysBlur = g.importTexture( "godrays blur", grDesc, VK_IMAGE_LAYOUT_UNDEFINED,
				VK_ISLAND_SRC_STAGES, VK_ISLAND_SRC_ACCESS );

			passes[pCount] = g.addPass( "godrays march" );
			g.read( passes[pCount], hDepth, fragment, sampled, readLayout );
			g.write( passes[pCount], hGodraysRaw, colorOut, colorWrite, attachLayout );
			m_ctx[pCount++] = PassCtx{ this, kPassGodraysMarch, 0, 0, 0 };

			passes[pCount] = g.addPass( "godrays blur" );
			g.read( passes[pCount], hGodraysRaw, fragment, sampled, readLayout );
			g.read( passes[pCount], hDepth, fragment, sampled, readLayout );
			g.write( passes[pCount], hGodraysBlur, colorOut, colorWrite, attachLayout );
			m_ctx[pCount++] = PassCtx{ this, kPassGodraysBlur, 0, 0, 0 };

			passes[pCount] = g.addPass( "godrays apply" );
			g.read( passes[pCount], hGodraysBlur, fragment, sampled, readLayout );
			writeScene( passes[pCount] );
			m_ctx[pCount++] = PassCtx{ this, kPassGodraysApply, 0, 0, 0 };
		}

		// 2. CoD:AW 5-mip Bloom (FX-08): extract -> 4 down -> 4 up -> additive blend
		if ( mask & kPostBloom ) {
			rg::TextureDesc bDesc{};
			bDesc.format = m_bloomFormat;
			bDesc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
			for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS; i++ ) {
				bDesc.width = m_mipW[i];
				bDesc.height = m_mipH[i];
				hBloom[i] = g.importTexture( va( "bloom mip %u", i ), bDesc,
					VK_IMAGE_LAYOUT_UNDEFINED, VK_ISLAND_SRC_STAGES, VK_ISLAND_SRC_ACCESS );
			}

			passes[pCount] = g.addPass( "bloom extract" );
			g.read( passes[pCount], hScene, fragment, sampled, readLayout );
			g.write( passes[pCount], hBloom[0], colorOut, colorWrite, attachLayout );
			m_ctx[pCount++] = PassCtx{ this, kPassBloomExtract, 0, 0, 0 };

			for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS - 1; i++ ) {
				passes[pCount] = g.addPass( va( "bloom down %u", i ) );
				g.read( passes[pCount], hBloom[i], fragment, sampled, readLayout );
				g.write( passes[pCount], hBloom[i + 1], colorOut, colorWrite, attachLayout );
				m_ctx[pCount++] = PassCtx{ this, kPassBloomDown, i, i + 1, i };
			}
			for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS - 1; i++ ) {
				const uint32_t srcMip = ( VK_NUM_BLOOM_MIPS - 1 ) - i;
				const uint32_t dstMip = srcMip - 1;
				passes[pCount] = g.addPass( va( "bloom up %u", i ) );
				g.read( passes[pCount], hBloom[srcMip], fragment, sampled, readLayout );
				g.write( passes[pCount], hBloom[dstMip], colorOut, colorRW, attachLayout );
				m_ctx[pCount++] = PassCtx{ this, kPassBloomUp, srcMip, dstMip, ( VK_NUM_BLOOM_MIPS - 1 ) + i };
			}

			passes[pCount] = g.addPass( "bloom blend" );
			g.read( passes[pCount], hBloom[0], fragment, sampled, readLayout );
			writeScene( passes[pCount] );
			m_ctx[pCount++] = PassCtx{ this, kPassBloomBlend, 0, 0, 0 };
		}

		// 3. HDR stats readback (Transfer pass, zero manual layout transitions)
		if ( mask & kPostHdrStats ) {
			hHdrStats = g.createBuffer( "hdr stats buffer" );
			passes[pCount] = g.addPass( "hdr stats copy", rg::PassKind::Transfer );
			g.read( passes[pCount], hScene, transfer, transferRead, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL );
			g.write( passes[pCount], hHdrStats, transfer, transferWrite, VK_IMAGE_LAYOUT_UNDEFINED );
			g.markOutput( hHdrStats );
			m_ctx[pCount++] = PassCtx{ this, kPassHdrStatsCopy, 0, 0, 0 };
		}

		// 4. Auto-exposure luminance pyramid (Transfer pass)
		if ( mask & kPostMeasure ) {
			rg::TextureDesc lDesc{};
			lDesc.width = TONEMAP_LUM_SIZE;
			lDesc.height = TONEMAP_LUM_SIZE;
			lDesc.format = m_colorFormat;
			lDesc.usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
			hLum = g.importTexture( "luminance", lDesc, VK_IMAGE_LAYOUT_UNDEFINED,
				transfer | fragment, VK_ACCESS_2_NONE );

			passes[pCount] = g.addPass( "exposure measure", rg::PassKind::Transfer );
			g.read( passes[pCount], hScene, transfer, transferRead, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL );
			g.write( passes[pCount], hLum, transfer, transferWrite, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL );
			g.exportTexture( hLum, fragment, sampled, readLayout );
			m_ctx[pCount++] = PassCtx{ this, kPassTonemapMeasure, 0, 0, 0 };
		}

		// 5. Tone mapping & optional spatial SMAA 1x (FX-06).
		// When SMAA is active, it reads the post-tonemap frame directly from hTonemap
		// and neighborhood-blends straight back to hScene, replacing kPassTonemapCopy.
		if ( mask & ( kPostTonemap | kPostSmaa ) ) {
			passes[pCount] = g.addPass( "tone map curve" );
			g.read( passes[pCount], hScene, fragment, sampled, readLayout );
			const bool bindBloom = ( ( mask & kPostBloom ) != 0 );
			if ( bindBloom ) {
				g.read( passes[pCount], hBloom[0], fragment, sampled, readLayout );
			}
			g.write( passes[pCount], hTonemap, colorOut, colorWrite, attachLayout );
			m_ctx[pCount++] = PassCtx{ this, kPassTonemapCurve, bindBloom ? 1u : 0u, 0, 0 };

			if ( mask & kPostSmaa ) {
				passes[pCount] = g.addPass( "smaa edge" );
				g.read( passes[pCount], hTonemap, fragment, sampled, readLayout );
				g.write( passes[pCount], hSmaaEdges, colorOut, colorWrite, attachLayout );
				m_ctx[pCount++] = PassCtx{ this, kPassSmaaEdge, 0, 0, 0 };

				passes[pCount] = g.addPass( "smaa weights" );
				g.read( passes[pCount], hSmaaEdges, fragment, sampled, readLayout );
				g.write( passes[pCount], hSmaaWeights, colorOut, colorWrite, attachLayout );
				m_ctx[pCount++] = PassCtx{ this, kPassSmaaWeights, 0, 0, 0 };

				passes[pCount] = g.addPass( "smaa blend" );
				g.read( passes[pCount], hTonemap, fragment, sampled, readLayout );
				g.read( passes[pCount], hSmaaWeights, fragment, sampled, readLayout );
				writeScene( passes[pCount] );
				m_ctx[pCount++] = PassCtx{ this, kPassSmaaBlend, 0, 0, 0 };
			} else {
				passes[pCount] = g.addPass( "tone map copy" );
				g.read( passes[pCount], hTonemap, fragment, sampled, readLayout );
				writeScene( passes[pCount] );
				m_ctx[pCount++] = PassCtx{ this, kPassTonemapCopy, 0, 0, 0 };
			}
		}

		g.exportTexture( hScene, fragment, sampled, readLayout );
		if ( m_msaa ) {
			g.exportTexture( hMsaa, colorOut, colorRW, attachLayout );
		}
		if ( hStencil != rg::kInvalidHandle ) {
			g.exportTexture( hStencil, depthStage, depthRW, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL );
		}

		if ( !g.compile() ) {
			CL_RefPrintf( PRINT_WARNING, "post-process: render graph did not compile: %s\n", g.lastError().c_str() );
			return false;
		}

		m_exec.reset( g );
		m_exec.bindImage( hScene, m_colorImg, VK_IMAGE_ASPECT_COLOR_BIT );
		if ( m_msaa ) {
			m_exec.bindImage( hMsaa, m_msaaImg, VK_IMAGE_ASPECT_COLOR_BIT );
		}
		if ( hStencil != rg::kInvalidHandle ) {
			m_exec.bindImage( hStencil, m_depthImg, VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT );
		}
		if ( hDepth != rg::kInvalidHandle ) {
			m_exec.bindImage( hDepth, m_sceneDepthImg, VK_IMAGE_ASPECT_COLOR_BIT );
		}
		if ( hDofCoc != rg::kInvalidHandle ) {
			m_exec.bindImage( hDofCoc, m_dofCocImg, VK_IMAGE_ASPECT_COLOR_BIT );
			m_exec.bindImage( hDofBokeh, m_dofBokehImg, VK_IMAGE_ASPECT_COLOR_BIT );
		}
		if ( hGodraysRaw != rg::kInvalidHandle ) {
			m_exec.bindImage( hGodraysRaw, m_godraysRawImg, VK_IMAGE_ASPECT_COLOR_BIT );
			m_exec.bindImage( hGodraysBlur, m_godraysBlurImg, VK_IMAGE_ASPECT_COLOR_BIT );
		}
		for ( uint32_t i = 0; i < VK_NUM_BLOOM_MIPS; i++ ) {
			if ( hBloom[i] != rg::kInvalidHandle ) {
				m_exec.bindImage( hBloom[i], m_bloomImg[i], VK_IMAGE_ASPECT_COLOR_BIT );
			}
		}
		if ( hLum != rg::kInvalidHandle ) {
			m_exec.bindImage( hLum, m_lumImg, VK_IMAGE_ASPECT_COLOR_BIT );
		}
		if ( hTonemap != rg::kInvalidHandle ) {
			m_exec.bindImage( hTonemap, m_tonemapImg, VK_IMAGE_ASPECT_COLOR_BIT );
		}
		if ( hSmaaEdges != rg::kInvalidHandle ) {
			m_exec.bindImage( hSmaaEdges, m_smaaEdgesImg, VK_IMAGE_ASPECT_COLOR_BIT );
			m_exec.bindImage( hSmaaWeights, m_smaaWeightsImg, VK_IMAGE_ASPECT_COLOR_BIT );
		}
		for ( uint32_t p = 0; p < pCount; p++ ) {
			m_exec.setPass( passes[p], recordPass, &m_ctx[p] );
		}
		return true;
	}

	rg::Graph		m_graph;
	rg::Executor	m_exec;
	PassCtx			m_ctx[kMaxPostPasses] {};
	uint32_t		m_mask = 0;
	bool			m_msaa = false;
	uint32_t		m_vidW = 0, m_vidH = 0;
	uint32_t		m_capW = 0, m_capH = 0;
	VkFormat		m_colorFormat = VK_FORMAT_UNDEFINED;
	VkFormat		m_bloomFormat = VK_FORMAT_UNDEFINED;
	VkImage			m_colorImg = VK_NULL_HANDLE;
	VkImage			m_msaaImg = VK_NULL_HANDLE;
	VkImage			m_depthImg = VK_NULL_HANDLE;
	VkImage			m_dofCocImg = VK_NULL_HANDLE;
	VkImage			m_dofBokehImg = VK_NULL_HANDLE;
	VkImage			m_sceneDepthImg = VK_NULL_HANDLE;
	VkImage			m_bloomImg[VK_NUM_BLOOM_MIPS] {};
	VkImageView		m_bloomView[VK_NUM_BLOOM_MIPS] {};
	uint32_t		m_mipW[VK_NUM_BLOOM_MIPS] {};
	uint32_t		m_mipH[VK_NUM_BLOOM_MIPS] {};
	VkImage			m_lumImg = VK_NULL_HANDLE;
	VkImage			m_tonemapImg = VK_NULL_HANDLE;
	VkImage			m_smaaEdgesImg = VK_NULL_HANDLE;
	VkImage			m_smaaWeightsImg = VK_NULL_HANDLE;
	VkImage			m_godraysRawImg = VK_NULL_HANDLE;
	VkImage			m_godraysBlurImg = VK_NULL_HANDLE;
	bool			m_built = false;
	bool			m_ok = false;
	bool			m_saidRun = false;
};

} // namespace

static vkPostProcessGraph s_postGraph;


// vk_tonemap_exposure
static void vk_hdr_stats_consume_slot( uint32_t slot )
{
	if ( slot >= NUM_COMMAND_BUFFERS || !vk.tonemap.stats_pending[slot] || vk.tonemap.stats_ptr == nullptr ) {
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
		vk.tonemap.stats_ptr = nullptr;
		vk.tonemap.stats_slot_bytes = 0;
		vk.tonemap.stats_width = 0;
		vk.tonemap.stats_height = 0;
	}
}

static qboolean vk_hdr_stats_prepare( void )
{
	if ( !vk.tonemap.stats_requested && ( !r_hdrStats || r_hdrStats->integer == 0 ) ) {
		return qfalse;
	}
	if ( backEnd.doneTonemap || backEnd.doneHdrStats || vk.color_image == VK_NULL_HANDLE ) {
		return qfalse;
	}

	const uint32_t bpp = vk_format_bytes_per_pixel( vk.color_format );
	const uint32_t w = (uint32_t)glConfig.vidWidth;
	const uint32_t h = (uint32_t)glConfig.vidHeight;
	if ( bpp == 0u || w == 0u || h == 0u ) {
		return qfalse;
	}

	const VkDeviceSize slot_bytes = (VkDeviceSize)w * (VkDeviceSize)h * (VkDeviceSize)bpp;
	if ( vk.tonemap.stats_buffer == VK_NULL_HANDLE || vk.tonemap.stats_slot_bytes < slot_bytes ) {
		vk_wait_idle();
		vk_hdr_stats_shutdown();

		VkBufferCreateInfo desc;
		void *mapped = nullptr;
		Com_Memset( &desc, 0, sizeof( desc ) );
		desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		desc.size = slot_bytes * (VkDeviceSize)NUM_COMMAND_BUFFERS;
		desc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

		if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_READ,
				&vk.tonemap.stats_buffer, &vk.tonemap.stats_allocation, &mapped, "HDR stats readback" ) ) {
			CL_RefPrintf( PRINT_WARNING, "Vulkan: cannot allocate host-readable HDR stats buffer\n" );
			vk.tonemap.stats_requested = qfalse;
			return qfalse;
		}
		vk.tonemap.stats_ptr = (byte *)mapped;
		vk.tonemap.stats_slot_bytes = slot_bytes;
	}

	vk.tonemap.stats_width = w;
	vk.tonemap.stats_height = h;
	vk.tonemap.stats_requested = qfalse;
	return qtrue;
}

void vk_tonemap_exposure( void )
{
	const byte	*slot;
	float		target, rate;
	int			msec;

	vk_hdr_stats_consume_slot( vk.cmd_index );

	if ( !vk.tonemapActive || vk.tonemap.readback_ptr == nullptr || !r_autoExposure->integer ) {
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


// vk_tonemap_measure
// The blits, the chain and the read-back, as a transfer step on the unified
// post-process render graph (RG-28). The level-by-level layouts are the step's
// own; it leaves every level a transfer destination, where the graph expects it.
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

// vk_restore_state_after_post_process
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

	vk_update_mvp( nullptr );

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
				vk.pipeline_layout, i, 1, &ds, 0, nullptr );
		}
		vk.cmd->bound_descriptor_sets[i] = ds;
	}
}

// AO pass callbacks driven by the unified mid-frame rg::Graph in vk_frame.cpp (RG-28).
// ENG-65: 24 floats (96B <= 128B floor) carrying GTAO params + camera world basis.
static float s_aoPush[24];

qboolean vk_ao_prepare_push( void )
{
	if ( !vk.aoActive || !r_ambientOcclusion->integer ) {
		return qfalse;
	}
	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP ) {
		return qfalse;
	}
	if ( vk.ao_pipeline == VK_NULL_HANDLE || vk.ao.image == VK_NULL_HANDLE ) {
		return qfalse;
	}

	const float *p = backEnd.viewParms.projectionMatrix;
	if ( p[11] == 0.0f || p[0] == 0.0f || p[5] == 0.0f ) {
		return qfalse;
	}

	s_aoPush[0] = -p[10] / p[11];
	s_aoPush[1] = -p[14] / p[11];
	s_aoPush[2] = 1.0f / p[0];
	s_aoPush[3] = 1.0f / p[5];
	s_aoPush[4] = r_aoRadius->value;
	s_aoPush[5] = r_aoStrength->value;
	s_aoPush[6] = (float)r_aoSlices->integer;
	s_aoPush[7] = (float)r_aoSteps->integer;
	s_aoPush[8] = vk.aoScale;
	s_aoPush[9] = 0.0f;
	s_aoPush[10] = 0.0f;
	s_aoPush[11] = 0.0f;
	// Camera basis matching ao.frag view_position (x=+right, y=-up, z=+forward).
	const orientationr_t &ori = backEnd.viewParms.ori;
	s_aoPush[12] = -ori.axis[1][0];
	s_aoPush[13] = -ori.axis[1][1];
	s_aoPush[14] = -ori.axis[1][2];
	s_aoPush[15] = 0.0f;
	s_aoPush[16] = -ori.axis[2][0];
	s_aoPush[17] = -ori.axis[2][1];
	s_aoPush[18] = -ori.axis[2][2];
	s_aoPush[19] = 0.0f;
	s_aoPush[20] =  ori.axis[0][0];
	s_aoPush[21] =  ori.axis[0][1];
	s_aoPush[22] =  ori.axis[0][2];
	s_aoPush[23] = 0.0f;
	return qtrue;
}

void vk_ao_record_draw( VkCommandBuffer cmd )
{
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.ao_pipeline );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.scene_depth_descriptor, 0, nullptr );
	vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( s_aoPush ), s_aoPush );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
}

void vk_ao_record_blur( VkCommandBuffer cmd )
{
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.ao_blur_pipeline );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.ao.descriptor, 0, nullptr );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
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
		vk.pipeline_layout_post_process, 0, 1, &vk.aoBlur.descriptor, 0, nullptr );

	// The same stretch the pass that applies the term uses. A debug view drawn
	// at a different size from the term the frame is multiplied by would be a
	// picture of something nobody sees - and this view is what every check in
	// the bench photographs.
	const float debugPush[2] = { vk.aoScale, (float)r_aoDebug->integer };
	vkCmdPushConstants( vk.cmd->command_buffer, vk.pipeline_layout_post_process,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( debugPush ), debugPush );
	vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );

	// Everything the pass clobbered, put back: the drawing that follows is the
	// interface, and it expects to find the state it left.
	vk_restore_state_after_post_process();
}

// vk_shadowmap_debug
// vk_shadow_debug_side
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
		vk.pipeline_layout_post_process, 0, 1, &vk.shadowMap.descriptor, 0, nullptr );
	vkCmdPushConstants( vk.cmd->command_buffer, vk.pipeline_layout_post_process,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( push ), push );
	vkCmdDraw( vk.cmd->command_buffer, 4, 1, 0, 0 );

	// Everything clobbered, put back - the same helper as vk_bloom and
	// vk_tonemap. It also forces the viewport and depth range to be set again,
	// which this pass did not need but costs one state set.
	vk_restore_state_after_post_process();
}

// Executes all active post-process stages (DoF, bloom, HDR stats readback,
// exposure measure, tonemap) inside ONE compiled rg::Graph with a single
// render-pass break. Returns qtrue when it closed the scene pass and left it
// closed (reopenFor2D == qfalse).
qboolean vk_run_post_process( qboolean reopenFor2D )
{
	if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP || !backEnd.doneSurfaces ) {
		return qfalse;
	}

	uint32_t mask = 0u;

	// ENG-55 / ENG-64: Ensure zonal post_process_volume morphing is current for this view.
	const bool isRealWorldView = !( backEnd.refdef.rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) )
		&& backEnd.viewParms.portalView == PV_NONE;
	if ( isRealWorldView ) {
		R_UpdatePostProcessStateForView();
		s_activeBloomScale[0] = s_ppState.bloomScale;
	} else {
		s_activeBloomScale[0] = 1.0f;
	}

	if ( !backEnd.doneForceSight && ( backEnd.refdef.rdflags & RDF_ForceSightOn )
		&& backEnd.hasForceSight && vk.stencil_sample_view != VK_NULL_HANDLE
		&& vk.stencil_sample_descriptor != VK_NULL_HANDLE
		&& vk.forcesight_pipeline != VK_NULL_HANDLE ) {
		mask |= kPostForceSight;
	}

	if ( !backEnd.doneUnderwater
		&& ( backEnd.refdef.viewContents & df3::underwater::kContentsAnyLiquid )
		&& vk.tonemapActive && vk.underwater_pipeline != VK_NULL_HANDLE
		&& vk.tonemap_blend_pipeline != VK_NULL_HANDLE
		&& vk.scene_depth_descriptor != VK_NULL_HANDLE ) {
		const df3::dfm::LiquidParams lp = vk_resolve_underwater_liquid_params( backEnd.refdef.viewContents );
		if ( df3::underwater::BuildPushData( backEnd.refdef.viewContents, lp,
				backEnd.refdef.floatTime, backEnd.viewParms.projectionMatrix,
				backEnd.softParticlesReady ? true : false, s_underwaterPush ) ) {
			mask |= kPostUnderwater;
		}
	}

	if ( !backEnd.doneDof && r_dof && r_dof->integer && vk.dofActive && backEnd.softParticlesReady
		&& backEnd.refdef.dofEnable && backEnd.refdef.dofMaxBlur > 0.05f
		&& vk.dof_coc_pipeline != VK_NULL_HANDLE && vk.dof_bokeh_pipeline != VK_NULL_HANDLE
		&& vk.dof_composite_pipeline != VK_NULL_HANDLE ) {
		const float *p = backEnd.viewParms.projectionMatrix;
		if ( p[11] != 0.0f ) {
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
			mask |= kPostDof;
		}
	}

	// FX-04: Always track camera ViewProj on real world views so enabling r_motionBlur
	// or recovering from a cut has fresh history without a stale-matrix spike.
	if ( !backEnd.doneMotionBlur && !( backEnd.refdef.rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) )
		&& backEnd.viewParms.portalView == PV_NONE ) {
		float proj[16];
		float currVP[16];
		Com_Memcpy( proj, backEnd.viewParms.projectionMatrix, sizeof( proj ) );
		proj[5] = -proj[5];
		myGlMultMatrix( backEnd.viewParms.world.modelViewMatrix, proj, currVP );

		const bool isCut = ( backEnd.refdef.rdflags & RDF_CAMERA_CUT ) != 0;
		const float mbStrength = ( r_motionBlur && r_motionBlur->value > 0.001f ) ? r_motionBlur->value : 0.0f;
		if ( df3::motion_blur::BuildPushData( currVP, s_motionBlurHistory, isCut, mbStrength, s_motionBlurPush )
			&& backEnd.softParticlesReady && vk.tonemapActive
			&& vk.motion_blur_pipeline != VK_NULL_HANDLE
			&& vk.tonemap_blend_pipeline != VK_NULL_HANDLE
			&& vk.scene_depth_descriptor != VK_NULL_HANDLE ) {
			mask |= kPostMotionBlur;
		}
	}

	// VOL-27 / P4-3 (ENG-36): Unified half-res linear HDR Volumetric Height Fog
	// + Sun Godrays + Local Shadow/Cookie Light Shafts. Works on both outdoor
	// maps and enclosed interiors with zero sun.
	if ( !backEnd.doneGodRays
		&& vk.godraysActive && backEnd.softParticlesReady
		&& !( backEnd.refdef.rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) )
		&& backEnd.viewParms.portalView == PV_NONE
		&& vk.godrays_march_pipeline != VK_NULL_HANDLE
		&& vk.godrays_blur_pipeline != VK_NULL_HANDLE
		&& vk.godrays_apply_pipeline != VK_NULL_HANDLE
		&& vk.scene_depth_descriptor != VK_NULL_HANDLE
		&& tr.blueNoiseImage != nullptr
		&& tr.empty3dImage != nullptr
		&& tr.emptyCubemap != nullptr ) {
		const bool wantHeightFog = ( R_GetActiveHeightFog( nullptr, &backEnd.refdef ) != qfalse );
		const bool wantSunShafts = ( r_godRays && r_godRays->integer != 0
			&& r_godRaysIntensity && r_godRaysIntensity->value > 0.001f
			&& backEnd.sunCascadeCount > 0 );
		bool wantLocalShafts = false;
		if ( r_godRaysLights && r_godRaysLights->integer != 0
			&& r_godRaysLightsIntensity && r_godRaysLightsIntensity->value > 0.001f
			&& backEnd.refdef.num_dlights > 0 ) {
			const int nLights = MIN( backEnd.refdef.num_dlights, MAX_DLIGHTS );
			for ( int li = 0; li < nLights; ++li ) {
				const dlight_t *dl = &backEnd.refdef.dlights[li];
				if ( dl->volumetricIntensity > 0.001f || ( wantHeightFog && dl->shadowSlot >= 0 ) ) {
					wantLocalShafts = true;
					break;
				}
			}
		}

		if ( wantSunShafts || wantHeightFog || wantLocalShafts ) {
			float proj[16];
			float currVP[16];
			Com_Memcpy( proj, backEnd.viewParms.projectionMatrix, sizeof( proj ) );
			proj[5] = -proj[5];
			myGlMultMatrix( backEnd.viewParms.world.modelViewMatrix, proj, currVP );

			float maxDist = ( backEnd.viewParms.sunCascadeFar > 256.0f )
				? MIN( backEnd.viewParms.sunCascadeFar, 2560.0f ) : 2048.0f;
			if ( wantHeightFog ) {
				const float fogFar = ( tr.distanceCull > 2048.0f ) ? tr.distanceCull : 4096.0f;
				maxDist = MIN( MAX( maxDist, fogFar ), 16384.0f );
			}
			const float sunInt = wantSunShafts ? r_godRaysIntensity->value : 0.0f;
			if ( df3::godrays::BuildAtmospherePushData( currVP, backEnd.viewParms.projectionMatrix,
					backEnd.viewParms.ori.origin, tr.sunDirection, tr.sunLight,
					sunInt, maxDist, wantHeightFog, wantLocalShafts, s_godraysPush ) ) {
				s_godraysBlurPush[0] = 1.0f / (float)MAX( 1u, vk.godrays.width );
				s_godraysBlurPush[1] = 1.0f / (float)MAX( 1u, vk.godrays.height );
				s_godraysBlurPush[2] = s_godraysPush.depthStepParams[0]; // projB
				s_godraysBlurPush[3] = s_godraysPush.depthStepParams[1]; // projC
				mask |= kPostGodrays;
			}
		}
	}

	if ( vk.bloomActive && !backEnd.doneBloom ) {
		mask |= kPostBloom;
	}

	if ( vk_hdr_stats_prepare() ) {
		mask |= kPostHdrStats;
	}

	const qboolean wantTonemap = ( r_toneMap->integer != 0 ) ? qtrue : qfalse;
	const qboolean wantLAGoggles = ( backEnd.refdef.rdflags & RDF_doLAGoggles ) ? qtrue : qfalse;
	const qboolean wantSmaa = ( r_smaa && r_smaa->integer != 0 && vk.smaaActive && vk.tonemapActive
		&& vk.smaa_edge_pipeline != VK_NULL_HANDLE && vk.smaa_weights_pipeline != VK_NULL_HANDLE
		&& vk.smaa_blend_pipeline != VK_NULL_HANDLE
		&& tr.smaaAreaImage != nullptr && tr.smaaSearchImage != nullptr ) ? qtrue : qfalse;
	if ( vk.tonemapActive && ( wantTonemap || wantLAGoggles || wantSmaa ) && !backEnd.doneTonemap ) {
		if ( wantTonemap && r_autoExposure->integer && vk.tonemap.lum_image != VK_NULL_HANDLE ) {
			mask |= kPostMeasure;
		}
		s_tonemapExposure = wantTonemap
			? ( vk.tonemap.exposure * (float)( 1 << tr.overbrightBits )
				* ( isRealWorldView ? std::pow( 2.0f, s_ppState.exposureBias ) : 1.0f ) )
			: 1.0f;
		if ( wantTonemap || wantLAGoggles ) {
			mask |= kPostTonemap;
		}
		if ( wantSmaa ) {
			const float invW = 1.0f / (float)MAX( 1, glConfig.vidWidth );
			const float invH = 1.0f / (float)MAX( 1, glConfig.vidHeight );
			const df3::smaa::QualityParams qp = df3::smaa::GetQualityParams( r_smaa_quality ? r_smaa_quality->integer : 2 );
			s_smaaEdgePush[0] = invW;   s_smaaEdgePush[1] = invH;
			s_smaaEdgePush[2] = qp.threshold; s_smaaEdgePush[3] = 0.0f;
			s_smaaWeightPush[0] = invW; s_smaaWeightPush[1] = invH;
			s_smaaWeightPush[2] = qp.maxSearchSteps; s_smaaWeightPush[3] = qp.cornerRounding;
			s_smaaBlendPush[0] = invW;  s_smaaBlendPush[1] = invH;
			s_smaaBlendPush[2] = 0.0f;  s_smaaBlendPush[3] = 0.0f;
			mask |= kPostSmaa;
		}
	}

	if ( mask == 0u ) {
		return qfalse;
	}

	vk_end_render_pass();

	// ENG-55: Resolve 3D .cube LUT descriptors strictly outside any active render pass
	// so one-shot 3D image uploads never conflict with dynamic rendering.
	if ( mask & ( kPostTonemap | kPostSmaa | kPostUnderwater | kPostMotionBlur ) ) {
		image_t *idImg = vk_ensure_identity_lut();
		s_identityLutDesc = ( idImg && idImg->descriptor_set != VK_NULL_HANDLE )
			? idImg->descriptor_set : tr.empty3dImage->descriptor_set;
		s_activeLutDescA = s_identityLutDesc;
		s_activeLutDescB = s_identityLutDesc;
		s_activeLutSizeA = idImg ? (float)idImg->depth : 16.0f;
		s_activeLutSizeB = s_activeLutSizeA;
		s_activeLutIntensity = 0.0f;
		s_activeLutBlend = 0.0f;

		const float masterLutInt = r_lutIntensity ? Com_Clamp( 0.0f, 1.0f, r_lutIntensity->value ) : 1.0f;
		if ( isRealWorldView && wantTonemap && masterLutInt > 0.0001f ) {
			const std::string cvarOverride = ( r_lut && r_lut->string[0] )
				? df3::lut::NormalizeLutName( r_lut->string ) : std::string();
			std::string nameA = cvarOverride.empty() ? s_ppState.lutA : cvarOverride;
			std::string nameB = cvarOverride.empty() ? s_ppState.lutB : std::string();
			float blend = cvarOverride.empty() ? s_ppState.lutBlend : 0.0f;
			float strength = cvarOverride.empty() ? s_ppState.lutStrength : 1.0f;
			if ( cvarOverride.empty() && nameA.empty() && backEnd.refdef.lutName[0] != '\0' ) {
				nameA = df3::lut::NormalizeLutName( backEnd.refdef.lutName );
				strength = ( backEnd.refdef.lutIntensity > 0.0f )
					? Com_Clamp( 0.0f, 1.0f, backEnd.refdef.lutIntensity ) : 0.75f;
			}

			const LoadedColorLut *lutA = vk_resolve_color_lut( nameA );
			const LoadedColorLut *lutB = ( blend > 0.0001f ) ? vk_resolve_color_lut( nameB ) : nullptr;
			if ( lutA ) {
				s_activeLutDescA = lutA->img->descriptor_set;
				s_activeLutSizeA = (float)lutA->size;
			}
			if ( lutB ) {
				s_activeLutDescB = lutB->img->descriptor_set;
				s_activeLutSizeB = (float)lutB->size;
			}
			if ( lutA || lutB ) {
				s_activeLutIntensity = Com_Clamp( 0.0f, 1.0f, strength * masterLutInt );
				s_activeLutBlend = Com_Clamp( 0.0f, 1.0f, blend );
			}
		}
	}

	if ( s_postGraph.run( mask, vk.cmd->command_buffer ) ) {
		if ( mask & kPostForceSight ) {
			backEnd.doneForceSight = qtrue;
		}
		if ( mask & kPostUnderwater ) {
			backEnd.doneUnderwater = qtrue;
		}
		if ( mask & kPostDof ) {
			backEnd.doneDof = qtrue;
		}
		if ( mask & kPostMotionBlur ) {
			backEnd.doneMotionBlur = qtrue;
		}
		if ( mask & kPostGodrays ) {
			backEnd.doneGodRays = qtrue;
		}
		if ( mask & kPostBloom ) {
			backEnd.doneBloom = qtrue;
		}
		if ( mask & kPostHdrStats ) {
			backEnd.doneHdrStats = qtrue;
			vk.tonemap.stats_pending[vk.cmd_index] = qtrue;
		}
		if ( mask & ( kPostTonemap | kPostSmaa ) ) {
			if ( wantTonemap ) {
				backEnd.doneOverbright = qtrue;
			}
			backEnd.doneTonemap = qtrue;
		}
	}

	if ( reopenFor2D ) {
		vk_begin_post_blend_render_pass( SCENE_PASS_POST_DEPTH, qfalse );
		vk_restore_state_after_post_process();
		return qfalse;
	}

	vk.cmd->last_pipeline = VK_NULL_HANDLE;
	vk_invalidate_dynamic_draw_state();
	vk_clear_descriptor_cache();
	return qtrue;
}

static void vk_backdrop_barrier( VkCommandBuffer cmd, VkImage image,
	VkImageLayout oldLayout, VkImageLayout newLayout,
	VkPipelineStageFlags2 srcStage, VkAccessFlags2 srcAccess,
	VkPipelineStageFlags2 dstStage, VkAccessFlags2 dstAccess )
{
	VkImageMemoryBarrier2 b{};
	b.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
	b.srcStageMask = srcStage;
	b.srcAccessMask = srcAccess;
	b.dstStageMask = dstStage;
	b.dstAccessMask = dstAccess;
	b.oldLayout = oldLayout;
	b.newLayout = newLayout;
	b.srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
	b.image = image;
	b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	b.subresourceRange.levelCount = 1;
	b.subresourceRange.layerCount = 1;

	VkDependencyInfo dep{};
	dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
	dep.imageMemoryBarrierCount = 1;
	dep.pImageMemoryBarriers = &b;
	vkCmdPipelineBarrier2( cmd, &dep );
}

// UI-69: Dual Kawase menu backdrop blur + freeze-frame composite.
// When capture == qtrue: captures the post-tonemapped scene color into the
// half-res..1/32 RGBA8 pyramid, runs Dual Kawase down+up passes, and composites
// back onto vk.color_image. When capture == qfalse and a freeze-frame is held:
// composites the already-blurred level 0 directly onto vk.color_image (0 3D draws).
void vk_run_backdrop_blur( qboolean capture, float strength )
{
	if ( strength <= 0.0f ) {
		vk.backdropBlur.captured = qfalse;
		return;
	}

	if ( vk.backdropBlur.level_count == 0
		|| vk.kawase_down_pipeline == VK_NULL_HANDLE
		|| vk.kawase_up_pipeline == VK_NULL_HANDLE
		|| vk.kawase_composite_pipeline == VK_NULL_HANDLE
		|| vk.color_image == VK_NULL_HANDLE ) {
		return;
	}

	const df3::backdrop_blur::Chain chain = df3::backdrop_blur::ComputeChain(
		(uint32_t)glConfig.vidWidth, (uint32_t)glConfig.vidHeight,
		strength, vk.backdropBlur.level_count );
	if ( chain.levelCount == 0 ) {
		return;
	}

	// If capturing a live 3D frame, ensure tonemap/bloom finished first.
	if ( capture && backEnd.doneSurfaces && !backEnd.doneTonemap ) {
		vk_run_post_process( qtrue );
	}

	// Switch to 2D projection state before ending the active scene pass.
	if ( !backEnd.projection2D ) {
		vk_set_2d();
	}

	// vk_end_render_pass() leaves vk.color_image in SHADER_READ_ONLY_OPTIMAL,
	// vk.msaa_image (if active) in COLOR_ATTACHMENT_OPTIMAL, and vk.depth_image
	// in DEPTH_STENCIL_ATTACHMENT_OPTIMAL.
	vk_end_render_pass();
	VkCommandBuffer cmd = vk.cmd->command_buffer;

	if ( capture || !vk.backdropBlur.captured ) {
		// Downsample chain: color_image (already SHADER_READ_ONLY_OPTIMAL) -> blur[0] -> ... -> blur[N-1].
		for ( uint32_t i = 0; i < chain.levelCount; ++i ) {
			const uint32_t dstW = vk.backdropBlur.width[i];
			const uint32_t dstH = vk.backdropBlur.height[i];
			const uint32_t srcW = ( i == 0 ) ? (uint32_t)glConfig.vidWidth : vk.backdropBlur.width[i - 1];
			const uint32_t srcH = ( i == 0 ) ? (uint32_t)glConfig.vidHeight : vk.backdropBlur.height[i - 1];
			VkDescriptorSet srcDesc = ( i == 0 ) ? vk.color_descriptor : vk.backdropBlur.descriptor[i - 1];

			vk_backdrop_barrier( cmd, vk.backdropBlur.image[i],
				VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
				VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
				VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT );

			vk_begin_color_pass( cmd, vk.backdropBlur.image_view[i], dstW, dstH, false );
			VkViewport vp{ 0.0f, 0.0f, (float)dstW, (float)dstH, 0.0f, 1.0f };
			VkRect2D sc{ { 0, 0 }, { dstW, dstH } };
			vkCmdSetViewport( cmd, 0, 1, &vp );
			vkCmdSetScissor( cmd, 0, 1, &sc );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.kawase_down_pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout_post_process, 0, 1, &srcDesc, 0, nullptr );
			const float push[4] = { 1.0f / (float)MAX( 1u, srcW ), 1.0f / (float)MAX( 1u, srcH ), chain.offset, 0.0f };
			vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
				VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( push ), push );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );

			vk_backdrop_barrier( cmd, vk.backdropBlur.image[i],
				VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
				VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
				VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT );
		}

		// Upsample chain: blur[N-1] -> ... -> blur[0].
		for ( int i = (int)chain.levelCount - 2; i >= 0; --i ) {
			const uint32_t dstW = vk.backdropBlur.width[i];
			const uint32_t dstH = vk.backdropBlur.height[i];
			const uint32_t srcW = vk.backdropBlur.width[i + 1];
			const uint32_t srcH = vk.backdropBlur.height[i + 1];
			VkDescriptorSet srcDesc = vk.backdropBlur.descriptor[i + 1];

			vk_backdrop_barrier( cmd, vk.backdropBlur.image[i],
				VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
				VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
				VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT );

			vk_begin_color_pass( cmd, vk.backdropBlur.image_view[i], dstW, dstH, false );
			VkViewport vp{ 0.0f, 0.0f, (float)dstW, (float)dstH, 0.0f, 1.0f };
			VkRect2D sc{ { 0, 0 }, { dstW, dstH } };
			vkCmdSetViewport( cmd, 0, 1, &vp );
			vkCmdSetScissor( cmd, 0, 1, &sc );
			vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.kawase_up_pipeline );
			vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
				vk.pipeline_layout_post_process, 0, 1, &srcDesc, 0, nullptr );
			const float push[4] = { 1.0f / (float)MAX( 1u, srcW ), 1.0f / (float)MAX( 1u, srcH ), chain.offset, 0.0f };
			vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
				VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( push ), push );
			vkCmdDraw( cmd, 4, 1, 0, 0 );
			vkCmdEndRendering( cmd );

			vk_backdrop_barrier( cmd, vk.backdropBlur.image[i],
				VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
				VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
				VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT );
		}

		vk.backdropBlur.captured = qtrue;
		vk.backdropBlur.pass_count += chain.downsamplePasses + chain.upsamplePasses;
		CL_RefPrintf( PRINT_DEVELOPER,
			"UI-69: backdrop blur captured (%u level(s), %u pass(es), total=%u)\n",
			chain.levelCount, chain.downsamplePasses + chain.upsamplePasses,
			vk.backdropBlur.pass_count );
	}

	// Transition vk.color_image: SHADER_READ_ONLY_OPTIMAL -> COLOR_ATTACHMENT_OPTIMAL for composite.
	vk_backdrop_barrier( cmd, vk.color_image,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
		VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT );

	// Final full-res upsample composite: blur[0] -> vk.color_image (or msaa -> color_image).
	vk_begin_scene_composite_pass( cmd );
	vkCmdBindPipeline( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, vk.kawase_composite_pipeline );
	vkCmdBindDescriptorSets( cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
		vk.pipeline_layout_post_process, 0, 1, &vk.backdropBlur.descriptor[0], 0, nullptr );
	const float compPush[4] = {
		1.0f / (float)MAX( 1u, vk.backdropBlur.width[0] ),
		1.0f / (float)MAX( 1u, vk.backdropBlur.height[0] ),
		chain.offset, 0.0f
	};
	vkCmdPushConstants( cmd, vk.pipeline_layout_post_process,
		VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof( compPush ), compPush );
	vkCmdDraw( cmd, 4, 1, 0, 0 );
	vkCmdEndRendering( cmd );

	// Transition vk.color_image back to SHADER_READ_ONLY_OPTIMAL expected by vk_begin_post_blend_render_pass.
	vk_backdrop_barrier( cmd, vk.color_image,
		VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,
		VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT );

	backEnd.doneOverbright = qtrue;
	backEnd.doneTonemap = qtrue;

	// Reopen 2D pass so RmlUi renders cleanly on top of the blurred freeze-frame.
	vk_begin_post_blend_render_pass( SCENE_PASS_POST_DEPTH, qfalse );
	vk_restore_state_after_post_process();
}

// ENG-55: Level post-process entity parser, 3D LUT cache lifecycle, and fog modifier hook.
void R_ParsePostProcessEntities( const char *entityString )
{
	s_ppConfig = df3::lut::ParsePostProcessEntityString( entityString );
	s_ppState = df3::lut::PostProcessRuntimeState{};
	s_ppLastTimeSec = -1.0f;
	s_ppLastEvalFrame = -1;
	if ( !s_ppConfig.worldDefault.lutName.empty() || !s_ppConfig.worldDefault.airParticlesPreset.empty() || !s_ppConfig.volumes.empty() ) {
		CL_RefPrintf( PRINT_DEVELOPER, "ENG-55: post-process world LUT='%s' (%.2f), air='%s' (%.2f), %zu volume(s)\n",
			s_ppConfig.worldDefault.lutName.c_str(), s_ppConfig.worldDefault.lutStrength,
			s_ppConfig.worldDefault.airParticlesPreset.c_str(), s_ppConfig.worldDefault.airParticlesDensity,
			s_ppConfig.volumes.size() );
	}
}

void R_UpdatePostProcessStateForView( void )
{
	const bool isRealWorldView = !( backEnd.refdef.rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) )
		&& backEnd.viewParms.portalView == PV_NONE;
	if ( !isRealWorldView ) {
		return;
	}
	const float nowSec = backEnd.refdef.floatTime;
	if ( s_ppState.initialized && s_ppLastEvalFrame == tr.frameCount && s_ppLastTimeSec == nowSec ) {
		return;
	}
	const bool isCut = ( backEnd.refdef.rdflags & RDF_CAMERA_CUT ) != 0;
	const float dtSec = ( s_ppLastTimeSec >= 0.0f && nowSec >= s_ppLastTimeSec )
		? ( nowSec - s_ppLastTimeSec ) : 0.0f;
	s_ppLastTimeSec = nowSec;
	s_ppLastEvalFrame = tr.frameCount;

	if ( r_postProcessVolumes && r_postProcessVolumes->integer != 0 ) {
		df3::lut::EvaluatePostProcessState( s_ppConfig, backEnd.viewParms.ori.origin,
			dtSec, isCut || !s_ppState.initialized, s_ppState );
	} else {
		df3::lut::PostProcessLevelConfig globalOnly{};
		globalOnly.worldDefault = s_ppConfig.worldDefault;
		df3::lut::EvaluatePostProcessState( globalOnly, backEnd.viewParms.ori.origin,
			dtSec, true, s_ppState );
	}
}

void R_GetPostProcessAirParticles(
	const char **outPresetA,
	const char **outPresetB,
	float *outBlend,
	float *outDensity,
	float outColorSrgb[3],
	float *outColorWeight )
{
	if ( outPresetA ) {
		*outPresetA = s_ppState.initialized ? s_ppState.airParticlesA.c_str() : "";
	}
	if ( outPresetB ) {
		*outPresetB = s_ppState.initialized ? s_ppState.airParticlesB.c_str() : "";
	}
	if ( outBlend ) {
		*outBlend = s_ppState.initialized ? s_ppState.airParticlesBlend : 0.0f;
	}
	if ( outDensity ) {
		*outDensity = s_ppState.initialized ? s_ppState.airParticlesDensity : 1.0f;
	}
	if ( outColorSrgb ) {
		outColorSrgb[0] = s_ppState.airParticlesColor[0];
		outColorSrgb[1] = s_ppState.airParticlesColor[1];
		outColorSrgb[2] = s_ppState.airParticlesColor[2];
	}
	if ( outColorWeight ) {
		*outColorWeight = s_ppState.initialized ? s_ppState.airParticlesColorWeight : 0.0f;
	}
}

void R_ResetColorLutCache( void )
{
	s_colorLutCache.clear();
	s_activeLutDescA = VK_NULL_HANDLE;
	s_activeLutDescB = VK_NULL_HANDLE;
	s_identityLutDesc = VK_NULL_HANDLE;
}

void R_GetPostProcessFogMod( float *outDensityScale, float outColorSrgb[3], float *outColorWeight )
{
	if ( outDensityScale ) {
		*outDensityScale = s_ppState.initialized ? s_ppState.heightFogScale : 1.0f;
	}
	if ( outColorSrgb ) {
		outColorSrgb[0] = s_ppState.heightFogColor[0];
		outColorSrgb[1] = s_ppState.heightFogColor[1];
		outColorSrgb[2] = s_ppState.heightFogColor[2];
	}
	if ( outColorWeight ) {
		*outColorWeight = s_ppState.initialized ? s_ppState.heightFogColorWeight : 0.0f;
	}
}

int RE_ReloadColorLuts( void )
{
	int reloaded = 0;
	if ( ( r_nullGpu && r_nullGpu->integer ) || vk.device == VK_NULL_HANDLE ) {
		s_colorLutCache.clear();
		return 0;
	}
	vk_wait_idle();
	for ( LoadedColorLut &entry : s_colorLutCache ) {
		df3::lut::Lut3DData parsed{};
		std::string usedPath, err;
		if ( vk_read_cube_lut_from_vfs( entry.key, parsed, usedPath, err ) ) {
			if ( entry.img && !entry.failed && entry.size == parsed.size ) {
				vk_upload_image_data( entry.img, 0, 0, parsed.size, parsed.size, 1,
					parsed.rgba8.data(), parsed.size * parsed.size * parsed.size * 4, qfalse, 0 );
			} else {
				char imgName[MAX_QPATH];
				Com_sprintf( imgName, sizeof( imgName ), "*lut3d_%u_%s", ++s_lutCacheGen, entry.key.c_str() );
				entry.img = R_CreateImage3D( imgName, parsed.rgba8.data(), parsed.size, parsed.size, parsed.size );
				entry.size = parsed.size;
				entry.failed = ( entry.img == nullptr || entry.img->descriptor_set == VK_NULL_HANDLE );
			}
			if ( !entry.failed ) {
				++reloaded;
			}
		} else {
			CL_RefPrintf( PRINT_WARNING, "ENG-55: hot-reload failed for LUT '%s': %s\n",
				entry.key.c_str(), err.c_str() );
		}
	}
	if ( reloaded > 0 ) {
		vk_flush_staging_buffer( qfalse );
	}
	return reloaded;
}

int R_GetActiveRetroEffectsTier( void )
{
	if ( r_retroEffects && r_retroEffects->integer >= 0 ) {
		return Com_Clampi( 0, 3, r_retroEffects->integer );
	}
	// Auto mode (-1): read active generation's retro pixel tier from shared dffx::ProfileCaps.
	return static_cast<int>( dffx::GetProfileCaps( dffx::Profile::DF3 ).retroPixelTier );
}
