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

#include <stdio.h>
#include "tr_local.h"
#include "vk_upscale.h"
#include <algorithm>
#include "tr_common.h"
#include "tr_WorldEffects.h"
#include "core/aa_budget.h"

int vkSamples = VK_SAMPLE_COUNT_1_BIT;
int vkMaxSamples = VK_SAMPLE_COUNT_1_BIT;

// vk_set_multisample
void vk_set_multisample( void )
{
	const int requested = r_ext_multisample ? r_ext_multisample->integer : 0;
	const int supersample = ( r_ext_supersample && r_ext_supersample->integer != 0 ) ? 1 : 0;
	int capped = 0;

	// PRF-01: cap MSAA to <= 2x when 2x2 supersampling is enabled so the
	// renderer never stacks 4x pixels * 8x MSAA into a 32x sample budget.
	vkSamples = DF3_AA_ClampMsaaSamples( requested, supersample, vkMaxSamples, &capped );
	vk.msaaActive = ( vkSamples > VK_SAMPLE_COUNT_1_BIT ) ? qtrue : qfalse;

	if ( capped ) {
		CL_RefPrintf( PRINT_ALL,
			"MSAA: requested %dx capped to %dx while r_ext_supersample 1 is active (max %dx effective samples)\n",
			requested, vkSamples, DF3_AA_MAX_EFFECTIVE_SAMPLES );
	}

	// SAID AS THE SET IT IS, and it used to be printed as a number.
	{
		char list[80];
		int  n;

		list[0] = '\0';

		for ( n = VK_SAMPLE_COUNT_1_BIT; n <= VK_SAMPLE_COUNT_64_BIT; n <<= 1 ) {
			if ( vkMaxSamples & n ) {
				Q_strcat( list, sizeof( list ), va( list[0] ? ", %ix" : "%ix", n ) );
			}
		}

		CL_RefPrintf( PRINT_ALL, "MSAA: this device allows %s; using %dx\n",
			list[0] ? list : "1x", vkSamples );
	}

	// ALPHA TO COVERAGE, which is a multisample setting and lives here for that
	// reason rather than for tidiness.
	vk.alphaToCoverageActive = ( r_ext_alpha_to_coverage->integer
		&& vkSamples != VK_SAMPLE_COUNT_1_BIT ) ? qtrue : qfalse;

	if ( r_ext_alpha_to_coverage->integer && !vk.alphaToCoverageActive ) {
		CL_RefPrintf( PRINT_ALL, "alpha to coverage: off - it needs more than "
			"one sample per pixel and this run has one\n" );
	} else {
		CL_RefPrintf( PRINT_ALL, "alpha to coverage: %s\n",
			vk.alphaToCoverageActive ? "on" : "off" );
	}
}

// The same shape as vk_set_multisample above and for the same reason: the value
// was read once, inside vk_initialize, and so the only way to change it was to
// destroy the renderer.
void vk_set_scene_features( void )
{
	vk.refractionActive = r_refraction->integer ? qtrue : qfalse;
	vk.softParticlesActive = r_softParticles->integer ? qtrue : qfalse;
	vk.sceneCopyActive = ( r_softParticles->integer || r_liquids->integer )
		? qtrue : qfalse;

	// The depth half, which is the union of everything that wants it: the copy
	// above needs it, and so does ambient occlusion, which wants the depth
	// without the colour and wants it on every view.
	vk.sceneDepthActive = ( vk.sceneCopyActive || vk.aoActive ) ? qtrue : qfalse;

	CL_RefPrintf( PRINT_ALL, "scene: refraction %s, soft particles %s, scene copy %s\n",
		vk.refractionActive ? "on" : "off",
		vk.softParticlesActive ? "on" : "off",
		vk.sceneCopyActive ? "on" : "off" );
}

// The bloom chain, same shape and same rung as the two beside it.
void vk_set_bloom( void )
{
	vk.bloomActive = r_bloom->integer ? qtrue : qfalse;

	CL_RefPrintf( PRINT_ALL, "bloom: %s\n", vk.bloomActive ? "on" : "off" );
}

// vk_ao_size
void vk_ao_size( void )
{
	vk.aoScale = ( vk.aoActive && r_aoHalf->integer ) ? 2.0f : 1.0f;
	vk.aoWidth = MAX( 1, (int)( glConfig.vidWidth / (int)vk.aoScale ) );
	vk.aoHeight = MAX( 1, (int)( glConfig.vidHeight / (int)vk.aoScale ) );
}

// vk_set_ao
void vk_set_ao( void )
{
	vk.aoActive = r_ambientOcclusion->integer ? qtrue : qfalse;

	// The depth half of the scene break follows it: the occlusion pass reads
	// the resolved depth, and without this the target it reads is one pixel
	// across. Recomputed here as well as in vk_set_scene_features, because
	// either of the two settings can move on its own.
	vk.sceneDepthActive = ( vk.sceneCopyActive || vk.aoActive ) ? qtrue : qfalse;

	vk_ao_size();

	CL_RefPrintf( PRINT_ALL, "ambient occlusion: %s\n",
		vk.aoActive ? va( "on, %i slice(s) of %i step(s), radius %g, %ix%i",
			r_aoSlices->integer, r_aoSteps->integer, r_aoRadius->value,
			vk.aoWidth, vk.aoHeight ) : "off" );
}

// vk_set_anisotropy
void vk_set_anisotropy( void )
{
	// A device that cannot do it at all settles this whatever the cvars say,
	// and saying which of the two decided it is the difference between "the
	// setting did not work" and "this device cannot".
	if ( !vk.samplerAnisotropy || vk.maxAnisotropy <= 1.0f ) {
		vk.anisotropy = 1.0f;
		CL_RefPrintf( PRINT_ALL, "Anisotropy: off, this device has none\n\n" );
	}
	else if ( !r_ext_texture_filter_anisotropic->integer ) {
		vk.anisotropy = 1.0f;
		CL_RefPrintf( PRINT_ALL, "Anisotropy: off (this device allows %d)\n\n",
			(int)vk.maxAnisotropy );
	}
	else {
		vk.anisotropy = MIN( (float)r_ext_max_anisotropy->integer, vk.maxAnisotropy );

		if ( vk.anisotropy < 1.0f ) {
			vk.anisotropy = 1.0f;
		}

		CL_RefPrintf( PRINT_ALL, "Anisotropy: filtering at %dx (asked for %d, this device allows %d)\n\n",
			(int)vk.anisotropy, r_ext_max_anisotropy->integer, (int)vk.maxAnisotropy );
	}

	// AN EMPTY CACHE ALREADY AGREES WITH WHATEVER THIS DECIDED, and saying so
	// here is what stops the first change of any sampler setting in a run from
	// rebuilding a cache that has nothing in it.
	if ( vk.samplers.count == 0 ) {
		vk.samplers.anisotropy = vk.anisotropy;
	}
}

// vk_set_shadowmap
void vk_set_shadowmap( void )
{
	// A device with no sampleable depth format has no shadow map, whatever the
	// size says. This is a device property and not a setting, so it is answered
	// here rather than remembered - the same reason vk_set_dynamic_glow re-reads
	// maxActiveTextures.
	const int asked = r_shadowMapSize->integer;
	int tile = asked;
	int ceiling;

	vk.shadowMapActive = (qboolean)( vk.shadow_format != VK_FORMAT_UNDEFINED );

	// HOW MANY LIGHTS THE ATLAS HOLDS, and the grid that follows from it.
	vk.shadowMap.lights = (uint32_t)r_shadowMapLights->integer;

	if ( vk.shadowMap.lights < 1 )
		vk.shadowMap.lights = 1;
	if ( vk.shadowMap.lights > MAX_SHADOW_LIGHTS )
		vk.shadowMap.lights = MAX_SHADOW_LIGHTS;

	// AND ONE MORE BLOCK FOR THE SUN, when it is asked for.
	//
	// Latched, like r_shadowMapLights and for the same reason: this decides how
	// tall the image is and the image is made once. A cvar that could change it
	// afterwards would describe a grid that is not there, and the tile
	// arithmetic would go on being right about the wrong picture.
	vk.shadowMap.blocks = vk.shadowMap.lights;
	vk.shadowMap.sunSlot = -1;

	if ( r_sunShadow->integer ) {
		vk.shadowMap.sunSlot = (int)vk.shadowMap.blocks;
		vk.shadowMap.blocks++;
	}

	vk.shadowMap.cols = SHADOW_TILE_COLS;
	vk.shadowMap.rows = SHADOW_TILE_ROWS * vk.shadowMap.blocks;

	ceiling = glConfig.maxTextureSize
		/ (int)MAX( vk.shadowMap.cols, vk.shadowMap.rows );

	if ( tile < 64 ) {
		tile = 64;
	}
	if ( tile > ceiling ) {
		tile = ceiling;
	}

	vk.shadowMap.tile = tile;
	vk.shadowMap.width = vk.shadowMap.tile * vk.shadowMap.cols;
	vk.shadowMap.height = vk.shadowMap.tile * vk.shadowMap.rows;
	vk.shadowMap.currentTile = 0;

	if ( !vk.shadowMapActive ) {
		CL_RefPrintf( PRINT_ALL,
			"Vulkan: shadow map unavailable, no sampleable depth format\n" );
		return;
	}

	// THE RANGE IS PRINTED WHETHER OR NOT IT BIT, and the ask is printed when it
	// did, for the reason the sample-count line was rewritten the same week: a
	CL_RefPrintf( PRINT_ALL, "Vulkan: shadow map %ix%i (%i tiles of %i for %i "
		"light(s) and %i sun block(s)), %s, this device allows tiles from 64 to %i%s\n",
		vk.shadowMap.width, vk.shadowMap.height,
		vk.shadowMap.cols * vk.shadowMap.rows, vk.shadowMap.tile,
		vk.shadowMap.lights, vk.shadowMap.sunSlot >= 0 ? 1 : 0,
		vk.shadow_format == VK_FORMAT_D32_SFLOAT ? "D32" : "D16",
		ceiling,
		tile != asked ? va( " - %i was asked for", asked ) : "" );
}

/*
================
vk_set_render_size

How big the picture is DRAWN, which is not how big the window is.

Three settings decide it and all three were latched, which was worse than
useless: the block they live in sits inside "if ( glConfig.vidWidth == 0 )" in
vk_create_window, and that is true exactly once, when the window is made.
vid_restart keeps the window, so it never ran again - r_renderScale,
r_renderWidth, r_renderHeight and r_ext_supersample could not be changed by the
restart they charged for. The only way to move any of them was to quit the game
and start it again. The latch was not a cost, it was a lie.

The order matters and is the order it was written in:

  the window          gls.windowWidth and gls.windowHeight, which is what the
                      operating system gave us and the only input here;
  r_renderScale       replaces the render target's size outright - draw small
                      and blit big, which is where the blit filter and the
                      black bars in vk_set_render_scale come from;
  the capture size    is taken HERE, before supersampling, because a screenshot
                      is a picture of the scene at the size the game thinks it
                      is drawing;
  r_ext_supersample   doubles both sides afterwards, so the extra pixels are
                      spent and then thrown away on the blit.

glConfig.virtualWidth comes off the WINDOW and not off the render target, and
that is not an oversight: it is the width of the head-up display's 2D space in
the units its height has always been measured in, and an element pinned to the
right edge is pinned to the edge of the monitor.
================
*/
void vk_set_render_size( void )
{
	glConfig.vidWidth = gls.windowWidth;
	glConfig.vidHeight = gls.windowHeight;

	glConfig.virtualWidth = ( gls.windowHeight > 0 )
		? (float)SCREEN_HEIGHT * (float)gls.windowWidth / (float)gls.windowHeight
		: (float)SCREEN_WIDTH;

	if ( r_renderScale->integer ) {
		glConfig.vidWidth = r_renderWidth->integer;
		glConfig.vidHeight = r_renderHeight->integer;
	} else if ( !r_ext_supersample->integer && r_upscale && r_upscale->integer > 0 ) {
		const df3::upscale::RenderSize rs = df3::upscale::ComputeRenderSize(
			(uint32_t)gls.windowWidth,
			(uint32_t)gls.windowHeight,
			df3::upscale::ClampMode( r_upscale->integer ),
			r_upscaleScale ? r_upscaleScale->value : 1.0f,
			false,
			false );
		glConfig.vidWidth = (int)rs.width;
		glConfig.vidHeight = (int)rs.height;
	}

	gls.captureWidth = glConfig.vidWidth;
	gls.captureHeight = glConfig.vidHeight;

	if ( r_ext_supersample->integer ) {
		glConfig.vidWidth *= 2;
		glConfig.vidHeight *= 2;
	}

	// All three numbers, because on the bench this line is the only thing there
	// is to ask - and because two of the three are equal in the default case,
	// which is exactly the case where a wrong one would not show.
	CL_RefPrintf( PRINT_ALL, "render size: window %ix%i, target %ix%i, capture %ix%i\n",
		gls.windowWidth, gls.windowHeight,
		glConfig.vidWidth, glConfig.vidHeight,
		gls.captureWidth, gls.captureHeight );
}

// vk_set_blit
void vk_set_blit( void )
{
	vk.xscale2D = glConfig.vidWidth * ( 1.0 / 640.0 );
	vk.yscale2D = glConfig.vidHeight * ( 1.0 / 480.0 );

	vk.windowAdjusted = qfalse;
	vk.blitFilter = GL_NEAREST;
	vk.blitX0 = vk.blitY0 = 0;

	vk_set_render_scale();
}

// Not static any more: the resize path in RE_BeginFrame has to run it again.
// It was called exactly once, from vk_initialize, at a moment when the window
// and the render target are the same size by construction - so everything it
// works out was frozen at the size the game was launched at.
void vk_set_render_scale( void )
{
	if (gls.windowWidth != glConfig.vidWidth || gls.windowHeight != glConfig.vidHeight)
	{
		if (r_renderScale->integer > 0)
		{
			int scaleMode = r_renderScale->integer - 1;
			if (scaleMode & 1)
			{
				// preserve aspect ratio (black bars on sides)
				float windowAspect = (float)gls.windowWidth / (float)gls.windowHeight;
				float renderAspect = (float)glConfig.vidWidth / (float)glConfig.vidHeight;
				if (windowAspect >= renderAspect)
				{
					float scale = (float)gls.windowHeight / (float)glConfig.vidHeight;
					int bias = (gls.windowWidth - scale * (float)glConfig.vidWidth) / 2;
					vk.blitX0 += bias;
				}
				else
				{
					float scale = (float)gls.windowWidth / (float)glConfig.vidWidth;
					int bias = (gls.windowHeight - scale * (float)glConfig.vidHeight) / 2;
					vk.blitY0 += bias;
				}
			}
			// linear filtering
			if (scaleMode & 2)
				vk.blitFilter = GL_LINEAR;
			else
				vk.blitFilter = GL_NEAREST;
		}

		vk.windowAdjusted = qtrue;
	}

	if (r_ext_supersample->integer && !r_renderScale->integer)
	{
		vk.blitFilter = GL_LINEAR;
	}
}

void get_viewport_rect( VkRect2D *r )
{
	// The shadow atlas is not the screen and does not know where the camera's
	// viewport is: it is a grid of square tiles, and every draw in a face's sweep
	// covers all of ONE tile and none of its neighbours. Answered here rather
	// than by the caller because there are two callers - vk_update_depth_range
	// and RB_DrawItems - and a rule that lives in one of them is a rule the other
	// one breaks.
	if ( vk.renderPassIndex == RENDER_PASS_SHADOW )
	{
		r->offset.x = ( vk.shadowMap.currentTile % vk.shadowMap.cols ) * vk.shadowMap.tile;
		r->offset.y = ( vk.shadowMap.currentTile / vk.shadowMap.cols ) * vk.shadowMap.tile;
		r->extent.width = vk.shadowMap.tile;
		r->extent.height = vk.shadowMap.tile;
		return;
	}

	if (backEnd.projection2D)
	{
		r->offset.x = 0;
		r->offset.y = 0;
		r->extent.width = vk.renderWidth;
		r->extent.height = vk.renderHeight;
	}
	else
	{
		r->offset.x = backEnd.viewParms.viewportX * vk.renderScaleX;
		r->offset.y = vk.renderHeight - (backEnd.viewParms.viewportY + backEnd.viewParms.viewportHeight) * vk.renderScaleY;
		r->extent.width = (float)backEnd.viewParms.viewportWidth * vk.renderScaleX;
		r->extent.height = (float)backEnd.viewParms.viewportHeight * vk.renderScaleY;
	}
}

void get_viewport( VkViewport *viewport, Vk_Depth_Range depth_range ) {
	VkRect2D r;

	get_viewport_rect(&r);

	viewport->x = (float)r.offset.x;
	viewport->y = (float)r.offset.y;
	viewport->width = (float)r.extent.width;
	viewport->height = (float)r.extent.height;

	switch (depth_range) {
		default:
		//case DEPTH_RANGE_NORMAL:
			viewport->minDepth = 0.0f;
			viewport->maxDepth = 1.0f;
			break;
		case DEPTH_RANGE_ZERO:
			viewport->minDepth = 1.0f;
			viewport->maxDepth = 1.0f;
			break;
		case DEPTH_RANGE_ONE:
			viewport->minDepth = 0.0f;
			viewport->maxDepth = 0.0f;
			break;
		case DEPTH_RANGE_WEAPON:
			viewport->minDepth = 0.7f;	// the mirror of 0 .. 0.3; it was 0.6, a slice a third wider
			viewport->maxDepth = 1.0f;
			break;
	}
}

// The single-player scissor rectangle, in render-target pixels, or inactive.
// It lives here because get_scissor_rect below is its only reader, and it is
// cleared on every entry into 2D - see vk_set_2d.
static qboolean	vk_scissor2DActive = qfalse;
static VkRect2D	vk_scissor2D;

void vk_clear_2d_scissor( void ) {
	vk_scissor2DActive = qfalse;
}

// Virtual 640x480 in, render-target pixels out: the same mapping the 2D
// projection applies to everything else the client draws with these numbers.
void vk_set_2d_scissor( float x, float y, float w, float h ) {
	if ( x < 0.0f ) {
		vk_scissor2DActive = qfalse;
		return;
	}

	// The same mapping the 2D projection uses, or the scissor clips a different
	// rectangle from the one the caller can see - which on a wide screen means
	// the menu is cut off inside its own frame.
	float vx, vy, vw, vh, virtualW;
	vk_get_2d_viewport( &vx, &vy, &vw, &vh, &virtualW );

	const float sx = vw / virtualW;
	const float sy = vh / (float)SCREEN_HEIGHT;

	int x0 = (int)( vx + x * sx );
	int y0 = (int)( vy + y * sy );
	int x1 = (int)( vx + ( x + w ) * sx );
	int y1 = (int)( vy + ( y + h ) * sy );

	const int maxX = (int)vk.renderWidth;
	const int maxY = (int)vk.renderHeight;

	x0 = ( x0 < 0 ) ? 0 : ( ( x0 > maxX ) ? maxX : x0 );
	x1 = ( x1 < x0 ) ? x0 : ( ( x1 > maxX ) ? maxX : x1 );
	y0 = ( y0 < 0 ) ? 0 : ( ( y0 > maxY ) ? maxY : y0 );
	y1 = ( y1 < y0 ) ? y0 : ( ( y1 > maxY ) ? maxY : y1 );

	vk_scissor2D.offset.x = x0;
	vk_scissor2D.offset.y = y0;
	vk_scissor2D.extent.width = (uint32_t)( x1 - x0 );
	vk_scissor2D.extent.height = (uint32_t)( y1 - y0 );
	vk_scissor2DActive = qtrue;
}

void get_scissor_rect( VkRect2D *r ) {

	// Same reason, and before every other question: a portal view or a 2D
	// scissor left over from the interface would clip the light's depth to a
	// rectangle of the screen, which the shadow map has no notion of.
	if ( vk.renderPassIndex == RENDER_PASS_SHADOW )
	{
		get_viewport_rect( r );
		return;
	}

	// Only 2D drawing is clipped: the client sets this between pictures, and a
	// 3D view arriving in the middle of a 2D block has its own scissor.
	if (backEnd.projection2D && vk_scissor2DActive)
	{
		*r = vk_scissor2D;
		return;
	}

	if (backEnd.viewParms.portalView != PV_NONE)
	{
		r->offset.x = backEnd.viewParms.scissorX;
		r->offset.y = glConfig.vidHeight - backEnd.viewParms.scissorY - backEnd.viewParms.scissorHeight;
		r->extent.width = backEnd.viewParms.scissorWidth;
		r->extent.height = backEnd.viewParms.scissorHeight;
	}
	else
	{
		get_viewport_rect(r);

		if (r->offset.x < 0)
			r->offset.x = 0;
		if (r->offset.y < 0)
			r->offset.y = 0;

		if ((int)(r->offset.x + r->extent.width) > glConfig.vidWidth)
			r->extent.width = glConfig.vidWidth - r->offset.x;
		if ((int)(r->offset.y + r->extent.height) > glConfig.vidHeight)
			r->extent.height = glConfig.vidHeight - r->offset.y;
	}
}

static void vk_render_splash( void )
{
	VkCommandBufferBeginInfo	begin_info;
	VkPresentInfoKHR			present_info;
	VkPipelineStageFlags		wait_dst_stage_mask;
	VkImage						imageBuffer;
	image_t						*splashImage;
	VkImageBlit					imageBlit;
	float						ratio;

	ratio = ( (float)( SCREEN_WIDTH * glConfig.vidHeight ) / (float)( SCREEN_HEIGHT * glConfig.vidWidth ) );

	if ( cl_ratioFix->integer && ratio >= 0.74f && ratio <= 0.76f ){
		splashImage = R_FindImageFile( "menu/splash_16_9", IMGFLAG_CLAMPTOEDGE, 0 );

		if ( !splashImage ){
			splashImage = R_FindImageFile( "menu/splash", IMGFLAG_CLAMPTOEDGE, 0 );
		}
	}
	else{
		splashImage = R_FindImageFile( "menu/splash", IMGFLAG_CLAMPTOEDGE, 0 );
	}

	if( !splashImage ){
		return;
	}

	//VK_CHECK( vkWaitForFences( vk.device, 1, &vk.cmd->rendering_finished_fence, VK_TRUE, 1e10 ) );
	//VK_CHECK( vkResetFences( vk.device, 1, &vk.cmd->rendering_finished_fence ) );

	// Drain async image pipe before flushing staging so splashImage is uploaded
	// and resident in SHADER_READ_ONLY_OPTIMAL before blitting (H-09).
	R_ImagePipeDrain();
	vk_flush_staging_buffer( qfalse );

	vkAcquireNextImageKHR( vk.device, vk.swapchain, 1 * 1000000000ULL, vk.cmd->image_acquired, VK_NULL_HANDLE, &vk.cmd->swapchain_image_index );
	imageBuffer = vk.swapchain_images[vk.cmd->swapchain_image_index];

	// begin the command buffer
	Com_Memset( &begin_info, 0, sizeof(begin_info) );
	begin_info.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
	begin_info.pNext = nullptr;
	begin_info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	begin_info.pInheritanceInfo = nullptr;
	VK_CHECK( vkBeginCommandBuffer( vk.cmd->command_buffer, &begin_info ) );

	vk_record_image_layout_transition( vk.cmd->command_buffer, splashImage->handle, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		0, 0 );

	vk_record_image_layout_transition( vk.cmd->command_buffer, imageBuffer, VK_IMAGE_ASPECT_COLOR_BIT, 
		VK_IMAGE_LAYOUT_UNDEFINED,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
		0, 0 );

	// The splash is a blit straight to the swapchain, so none of the 2D
	// machinery applies to it - not the fitted frame the interface is drawn in,
	// not the black bars the client fills beside it.
	const int availX0 = vk.blitX0;
	const int availY0 = vk.blitY0;
	const int availW = gls.windowWidth - 2 * vk.blitX0;
	const int availH = gls.windowHeight - 2 * vk.blitY0;

	int dstW = availW;
	int dstH = availH;

	if ( splashImage->width > 0 && splashImage->height > 0 && availW > 0 && availH > 0 ) {
		const float want = (float)splashImage->width / (float)splashImage->height;
		const float have = (float)availW / (float)availH;

		if ( have > want ) {
			dstH = availH;
			dstW = (int)( (float)availH * want + 0.5f );
		} else {
			dstW = availW;
			dstH = (int)( (float)availW / want + 0.5f );
		}
	}

	const int dstX0 = availX0 + ( availW - dstW ) / 2;
	const int dstY0 = availY0 + ( availH - dstH ) / 2;

	// The swapchain image came from UNDEFINED, so whatever the blit does not
	// cover is undefined memory. Without this the margins are not black bars,
	// they are whatever was in that buffer.
	{
		VkClearColorValue		black = {{ 0.0f, 0.0f, 0.0f, 1.0f }};
		VkImageSubresourceRange	whole;

		Com_Memset( &whole, 0, sizeof( whole ) );
		whole.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
		whole.levelCount = 1;
		whole.layerCount = 1;

		vkCmdClearColorImage( vk.cmd->command_buffer, imageBuffer,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &whole );
	}

	Com_Memset( &imageBlit, 0, sizeof(imageBlit) );
	imageBlit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	imageBlit.srcSubresource.mipLevel = 0;
	imageBlit.srcSubresource.baseArrayLayer = 0;
	imageBlit.srcSubresource.layerCount = 1;
	imageBlit.srcOffsets[0] = { 0, 0, 0 };
	imageBlit.srcOffsets[1] = { splashImage->width, splashImage->height, 1 };
	imageBlit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	imageBlit.dstSubresource.mipLevel = 0;
	imageBlit.dstSubresource.baseArrayLayer = 0;
	imageBlit.dstSubresource.layerCount = 1;
	imageBlit.dstOffsets[0] = { dstX0, dstY0, 0 };
	imageBlit.dstOffsets[1] = { dstX0 + dstW, dstY0 + dstH, 1 };

	vkCmdBlitImage( vk.cmd->command_buffer, splashImage->handle,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, imageBuffer,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1,
		&imageBlit, VK_FILTER_LINEAR );

	vk_record_image_layout_transition( vk.cmd->command_buffer, splashImage->handle, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
		VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		0, 0 );

	vk_record_image_layout_transition( vk.cmd->command_buffer, imageBuffer, VK_IMAGE_ASPECT_COLOR_BIT,
		VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 
		VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
		0, 0 );

	// we can end the command buffer now
	VK_CHECK( vkEndCommandBuffer( vk.cmd->command_buffer ) );

	wait_dst_stage_mask = VK_PIPELINE_STAGE_TRANSFER_BIT;

	// On the timeline like every submission (RG-07), and the slot remembers the
	// value: this used to be the one submission with neither a fence nor a
	// semaphore anyone waited on, so the next vk_begin_frame on the same slot
	// re-recorded a command buffer the queue might still have been executing.
	vk.cmd->submitted = vk_queue_submit( vk.cmd->command_buffer,
		&vk.cmd->image_acquired, &wait_dst_stage_mask, 1,
		&vk.swapchain_rendering_finished[ vk.cmd->swapchain_image_index ], 1,
		vk.uploadValue, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT );
	vk.cmd->waitForFence = qtrue;

	present_info.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
	present_info.pNext = nullptr;
	present_info.waitSemaphoreCount = 1;
	present_info.pWaitSemaphores = &vk.swapchain_rendering_finished[ vk.cmd->swapchain_image_index ];
	present_info.swapchainCount = 1;
	present_info.pSwapchains = &vk.swapchain;
	present_info.pImageIndices = &vk.cmd->swapchain_image_index;
	present_info.pResults = nullptr;
	vkQueuePresentKHR( vk.queue, &present_info );
	//VK_CHECK( vkResetFences( vk.device, 1, &vk.cmd->rendering_finished_fence ) );
	return;
}

// SAID ONCE, WHEN IT CHANGES, and the reason it is said at all is that nothing
// can see it.
static void vk_say_clearcolor( const char *why )
{
	static vec4_t said = { -1.0f, -1.0f, -1.0f, -1.0f };

	if ( memcmp( said, tr.clearColor, sizeof( vec4_t ) ) == 0 ) {
		return;
	}

	Com_Memcpy( said, tr.clearColor, sizeof( vec4_t ) );

	CL_RefPrintf( PRINT_ALL, "clear colour: %.2f %.2f %.2f, %s\n",
		tr.clearColor[0], tr.clearColor[1], tr.clearColor[2], why );
}

void vk_set_clearcolor( void ) {
	// Default to deep space black in linear HDR (0.0003 linear ~= #06090a after sRGB encoding)
	// so open shafts and space voids do not wash out to light grey.
	vec4_t clr = { 0.0003f, 0.0005f, 0.0006f, 1.0f };

	// NOT THAT GREY WHEN THERE IS NO WORLD, and the grey is not decoration.
	if ( tr.world == nullptr && r_fastsky->integer == 0 ) {
		Com_Memcpy( tr.clearColor, colorBlack, sizeof( vec4_t ) );
		vk_say_clearcolor( "there is no map" );
		return;
	}

	if ( r_fastsky->integer ) 
	{
		vec4_t *out;

		switch( r_fastsky->integer ){
			case 1: out = &colorBlack; break;
			case 2: out = &colorRed; break;
			case 3: out = &colorGreen; break;
			case 4: out = &colorBlue; break;
			case 5: out = &colorYellow; break;
			case 6: out = &colorOrange; break;
			case 7: out = &colorMagenta; break;
			case 8: out = &colorCyan; break;
			case 9: out = &colorWhite; break;
			case 10: out = &colorLtGrey; break;
			case 11: out = &colorMdGrey; break;
			case 12: out = &colorDkGrey; break;
			case 13: out = &colorLtBlue; break;
			case 14: out = &colorDkBlue; break;
			default: out = &colorBlack;
		}

		Com_Memcpy(  tr.clearColor, *out, sizeof( vec4_t ) );
		vk_say_clearcolor( "r_fastsky says so" );
		return;
	}

	if ( tr.world && tr.world->globalFog != -1 ) 
	{
		const fog_t	*fog = &tr.world->fogs[tr.world->globalFog];
		Com_Memcpy(clr, (float*)fog->color, sizeof(vec3_t));

		Com_Memcpy( tr.clearColor, clr, sizeof( vec4_t ) );
		vk_say_clearcolor( "the map's global fog" );
		return;
	}

	Com_Memcpy( tr.clearColor, clr, sizeof( vec4_t ) );
	vk_say_clearcolor( "and a map with nothing to say about it" );
}

void vk_create_window( void ) {
	//R_Set2DRatio();

	if ( r_nullGpu && r_nullGpu->integer ) {
		if ( glConfig.vidWidth == 0 ) {
			windowDesc_t windowDesc = { GRAPHICS_API_VULKAN };

			vidWindow = WIN_Init( &windowDesc, &glConfig );

			gls.windowWidth = glConfig.vidWidth;
			gls.windowHeight = glConfig.vidHeight;
			vk_set_render_size();
			gls.initTime = Sys_Milliseconds2();
			CL_RefPrintf( PRINT_ALL, "renderer: null-gpu (no window, no Vulkan device)\n" );
		}

		glState.glStateBits = GLS_DEPTHTEST_DISABLE | GLS_DEPTHMASK_TRUE;
		tr.inited = qtrue;
		return;
	}

	if (glConfig.vidWidth == 0)
	{
		windowDesc_t windowDesc = { GRAPHICS_API_VULKAN };

		vidWindow = WIN_Init(&windowDesc, &glConfig);

		gls.windowWidth = glConfig.vidWidth;
		gls.windowHeight = glConfig.vidHeight;

		vk_set_render_size();

		vk_initialize();

		gls.initTime = Sys_Milliseconds2();
	}

	// Everything Vulkan, again, whenever there is not a live one.
	if ( !vk.active ) {
		vk_initialize();
		gls.initTime = Sys_Milliseconds2();
	}
	if ( vk.active ) {
		vk_init_descriptors();
	}
	else {
		Com_Error( ERR_FATAL, "Vulkan initialization did not produce a device" );
	}

	glState.glStateBits = GLS_DEPTHTEST_DISABLE | GLS_DEPTHMASK_TRUE;

	tr.inited = qtrue;
}

// TWO BLOCK FORMATS, NOT ONE, AND THE SECOND ONE IS THE WHOLE POINT.
static qboolean vk_format_can_sample( VkFormat fmt )
{
	VkFormatProperties formatProps;
	vkGetPhysicalDeviceFormatProperties( vk.physical_device, fmt, &formatProps );
	return ( ( formatProps.optimalTilingFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT ) != 0 )
		? qtrue : qfalse;
}

qboolean vk_ktx2_format_supported( uint32_t vkFormat )
{
	if ( vk.device == VK_NULL_HANDLE ) {
		return qtrue;
	}
	switch ( (VkFormat)vkFormat ) {
	case VK_FORMAT_R8G8B8A8_UNORM:
	case VK_FORMAT_R8G8B8A8_SRGB:
	case VK_FORMAT_R16G16B16A16_SFLOAT:
		return qtrue;
	case VK_FORMAT_BC4_UNORM_BLOCK:
	case VK_FORMAT_BC4_SNORM_BLOCK:
		return vk.bc4_supported;
	case VK_FORMAT_BC5_UNORM_BLOCK:
	case VK_FORMAT_BC5_SNORM_BLOCK:
		return vk.bc5_supported;
	case VK_FORMAT_BC6H_UFLOAT_BLOCK:
	case VK_FORMAT_BC6H_SFLOAT_BLOCK:
		return vk.bc6h_supported;
	case VK_FORMAT_BC7_UNORM_BLOCK:
	case VK_FORMAT_BC7_SRGB_BLOCK:
		return vk.bc7_supported;
	default:
		return qfalse;
	}
}

static void vk_initTextureCompression( void )
{
	vk.bc4_supported  = ( vk_format_can_sample( VK_FORMAT_BC4_UNORM_BLOCK ) &&
	                      vk_format_can_sample( VK_FORMAT_BC4_SNORM_BLOCK ) ) ? qtrue : qfalse;
	vk.bc5_supported  = ( vk_format_can_sample( VK_FORMAT_BC5_UNORM_BLOCK ) &&
	                      vk_format_can_sample( VK_FORMAT_BC5_SNORM_BLOCK ) ) ? qtrue : qfalse;
	vk.bc6h_supported = ( vk_format_can_sample( VK_FORMAT_BC6H_UFLOAT_BLOCK ) &&
	                      vk_format_can_sample( VK_FORMAT_BC6H_SFLOAT_BLOCK ) ) ? qtrue : qfalse;
	vk.bc7_supported  = ( vk_format_can_sample( VK_FORMAT_BC7_UNORM_BLOCK ) &&
	                      vk_format_can_sample( VK_FORMAT_BC7_SRGB_BLOCK ) ) ? qtrue : qfalse;

	CL_RefPrintf( PRINT_ALL, "...KTX2 BCn support: BC4=%s BC5=%s BC6H=%s BC7=%s\n",
		vk.bc4_supported ? "yes" : "no",
		vk.bc5_supported ? "yes" : "no",
		vk.bc6h_supported ? "yes" : "no",
		vk.bc7_supported ? "yes" : "no" );
}

// Named here because both halves of this file use it and it is defined with the
// shutdown, where the reason for it is written down.
static void vk_shutdown_step( const char *what );

// Are the four settings the device is made of still what it was made with?
//
// The first call answers no by construction - the recorded values are zero and
// nothing sensible is zero for all four - which is right: there is no device
// on the first call either, so nothing is destroyed by it.
static qboolean vk_device_settings_changed( void )
{
	const int now[4] = {
		r_device->integer,
		r_hdr->integer,
		r_uploadQueue->integer,
		r_presentBits->integer
	};
	int i;

	for ( i = 0; i < 4; i++ ) {
		if ( now[i] != vk.deviceSettings[i] ) {
			CL_RefPrintf( PRINT_ALL, "Vulkan: the device was made with "
				"%i %i %i %i and this run wants %i %i %i %i\n",
				vk.deviceSettings[0], vk.deviceSettings[1],
				vk.deviceSettings[2], vk.deviceSettings[3],
				now[0], now[1], now[2], now[3] );
			return qtrue;
		}
	}

	return qfalse;
}

void vk_initialize( void )
{
	VkPhysicalDeviceProperties props;
	uint32_t i;

	// First, so a fault anywhere below is reported rather than guessed at.
	vk_install_crash_handler();

	// THE DEVICE IS MADE ONCE AND KEPT, and everything below is made on it.
	if ( vk.device != VK_NULL_HANDLE && vk_device_settings_changed() ) {
		vk_shutdown_step( "a setting the device is made of has changed" );
		vk_destroy_device( qfalse );
	}

	if ( vk.device == VK_NULL_HANDLE ) {
		vk_init_library();
	}
	else {
		CL_RefPrintf( PRINT_ALL, "Vulkan: rebuilding on the device already there\n" );

		// AND THE FORMATS AGAIN, because they are not facts about the machine.
		vk_select_surface_format( vk.physical_device, vk.surface );
		vk_setup_surface_formats( vk.physical_device );
	}

	// Read once, here, because everything the queue owns is created below and
	// destroyed with the device. r_uploadQueue is latched, so this is the value
	// the whole run sees; changing it takes a restart, which is what latched
	// means and what the cvar's help says.
	vk.useUploadQueue = (qboolean)( r_uploadQueue->integer != 0 );

	// WRITTEN DOWN, so the next restart can tell whether it may keep this
	// device. Above the boundary marker, so a restart does not wipe them.
	vk.deviceSettings[0] = r_device->integer;
	vk.deviceSettings[1] = r_hdr->integer;
	vk.deviceSettings[2] = r_uploadQueue->integer;
	vk.deviceSettings[3] = r_presentBits->integer;

	// Said out loud every run, for the same reason the validation-layer line is:
	// this switch exists to be tried on a machine that cannot be asked
	// questions, and a report that does not say which way it was set is a report
	// about nothing.
	CL_RefPrintf( PRINT_ALL, "Vulkan: texture upload queue is %s\n",
		vk.useUploadQueue ? "on" : "off" );

	vkGetDeviceQueue( vk.device, vk.queue_family_index, 0, &vk.queue );

	vk_get_vulkan_properties(&props);

	// Command buffer
	vk.cmd_index = 0;
	//vk.cmd = vk.tess + vk.cmd_index;
	vk.cmd = &vk.tess[vk.cmd_index];

	// THE CARD'S CLOCK, asked for once.
	vk.timestampPeriod = props.limits.timestampPeriod;
	vk.timestampValidBits = 0;
	vk.timestampPool = VK_NULL_HANDLE;

	{
		uint32_t familyCount = 0;

		vkGetPhysicalDeviceQueueFamilyProperties( vk.physical_device, &familyCount, nullptr );

		if ( familyCount > 0 ) {
			VkQueueFamilyProperties *families = (VkQueueFamilyProperties *)
				R_Hunk_AllocateTempMemory( familyCount * sizeof( *families ) );

			vkGetPhysicalDeviceQueueFamilyProperties( vk.physical_device, &familyCount, families );

			if ( vk.queue_family_index < familyCount ) {
				vk.timestampValidBits = (int)families[vk.queue_family_index].timestampValidBits;
			}

			R_Hunk_FreeTempMemory( families );
		}
	}

	if ( vk.timestampValidBits > 0 && vk.timestampPeriod > 0.0f ) {
		VkQueryPoolCreateInfo qp;

		Com_Memset( &qp, 0, sizeof( qp ) );
		qp.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
		qp.queryType = VK_QUERY_TYPE_TIMESTAMP;
		// The frame pair plus every zone's slots, per command buffer. The
		// arithmetic is in vk_gpu_zones.h and the test walks every index of
		// every block to prove nothing lands on anything else.
		qp.queryCount = (uint32_t)( NUM_COMMAND_BUFFERS
			* VkGpu_QueriesPerBuffer( VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS ) );

		if ( vkCreateQueryPool( vk.device, &qp, nullptr, &vk.timestampPool ) != VK_SUCCESS ) {
			vk.timestampPool = VK_NULL_HANDLE;
		}
	}

	CL_RefPrintf( PRINT_ALL, "DF3: gpu timer %s (period %.2f ns, %i valid bit(s), %i zone(s) x %i slot(s))\n",
		vk.timestampPool ? "on" : "off",
		vk.timestampPeriod, vk.timestampValidBits,
		VK_GPU_ZONE_COUNT, VK_GPU_ZONE_SLOTS );

	// Memory alignment
	vk.uniform_alignment = props.limits.minUniformBufferOffsetAlignment;
	vk.storage_alignment = MAX( props.limits.minStorageBufferOffsetAlignment, (VkDeviceSize)sizeof(uint32_t) );
	vk.uniform_item_size		= PAD( sizeof(vkUniform_t),			(size_t)vk.uniform_alignment );
	vk.uniform_camera_item_size = PAD( sizeof(vkUniformCamera_t),	(size_t)vk.uniform_alignment );
	vk.uniform_light_item_size	= PAD( sizeof(vkUniformLight_t),	(size_t)vk.storage_alignment );
	vk.uniform_entity_item_size = PAD( sizeof(vkUniformEntity_t),	(size_t)vk.uniform_alignment );
	vk.uniform_global_item_size = PAD( sizeof(vkUniformGlobal_t),	(size_t)vk.uniform_alignment );
	vk.uniform_fogs_item_size	= PAD( sizeof(vkUniformFog_t),		(size_t)vk.uniform_alignment );

	vk.surface_sprites_ssbo_item_size = (uint32_t)PAD( sizeof(SurfaceSpriteBlock), (size_t)props.limits.minStorageBufferOffsetAlignment );

	vk.defaults.geometry_size = VERTEX_BUFFER_SIZE;
	vk.defaults.staging_size = STAGING_BUFFER_SIZE;

	// get memory size & defaults
	{
		VkPhysicalDeviceMemoryProperties memProps;
		VkDeviceSize maxDedicatedSize = 0;
		VkDeviceSize maxBARSize = 0;
		vkGetPhysicalDeviceMemoryProperties( vk.physical_device, &memProps );
		for ( i = 0; i < memProps.memoryTypeCount; i++ ) {
			if ( memProps.memoryTypes[i].propertyFlags == VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ) {
				maxDedicatedSize = memProps.memoryHeaps[memProps.memoryTypes[i].heapIndex].size;
			}
			else if ( memProps.memoryTypes[i].propertyFlags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ) {
				if ( maxDedicatedSize == 0 || memProps.memoryHeaps[memProps.memoryTypes[i].heapIndex].size > maxDedicatedSize ) {
					maxDedicatedSize = memProps.memoryHeaps[memProps.memoryTypes[i].heapIndex].size;
				}
			}
			if ( memProps.memoryTypes[i].propertyFlags == (VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ) {
				maxBARSize = memProps.memoryHeaps[memProps.memoryTypes[i].heapIndex].size;
			}
			else if ( (memProps.memoryTypes[i].propertyFlags & (VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)) == (VK_MEMORY_PROPERTY_HOST_COHERENT_BIT | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) ) {
				if ( maxBARSize == 0 ) {
					maxBARSize = memProps.memoryHeaps[memProps.memoryTypes[i].heapIndex].size;
				}
			}
		}

		if ( maxDedicatedSize != 0 ) {
			CL_RefPrintf( PRINT_ALL, "...device memory size: %iMB\n", (int)((maxDedicatedSize + (1024 * 1024) - 1) / (1024 * 1024)) );
		}
		if ( maxBARSize != 0 ) {
			if ( maxBARSize >= 128 * 1024 * 1024 ) {
				// user larger buffers to avoid potential reallocations
				vk.defaults.geometry_size = VERTEX_BUFFER_SIZE_HI;
				vk.defaults.staging_size = STAGING_BUFFER_SIZE_HI;
			}
#ifdef _DEBUG
			CL_RefPrintf( PRINT_ALL, "...BAR memory size: %iMB\n", (int)((maxBARSize + (1024 * 1024) - 1) / (1024 * 1024)) );
#endif
		}
	}

	// What the device will actually make, bounded by what this renderer's own
	// image processing can address.
	glConfig.maxTextureSize = MIN( props.limits.maxImageDimension2D, MAX_TEXTURE_SIZE );

	// maxActiveTextures must not exceed MAX_TEXTURE_UNITS
	if ( props.limits.maxPerStageDescriptorSamplers != 0xFFFFFFFF )
		glConfig.maxActiveTextures = props.limits.maxPerStageDescriptorSamplers;
	else
		glConfig.maxActiveTextures = props.limits.maxBoundDescriptorSets;

	if ( glConfig.maxActiveTextures > MAX_TEXTURE_UNITS )
		glConfig.maxActiveTextures = MAX_TEXTURE_UNITS;

	vk.maxBoundDescriptorSets = props.limits.maxBoundDescriptorSets;

	// How many descriptor sets the main pipeline layout will actually have. The
	// Vulkan minimum is eight and the full set is ten, so on a device at the
	// minimum - lavapipe, and some integrated parts - the layout is built with
	// four and everything past the third set does not exist. Recorded here, at
	// the limit it comes from, because two other places have to agree with it.
	vk.descriptorSetCount = ( vk.maxBoundDescriptorSets >= VK_DESC_COUNT ) ? VK_DESC_COUNT : 4;

	if ( r_ext_texture_env_add->integer != 0 )
		glConfig.textureEnvAddAvailable = qtrue;
	else
		glConfig.textureEnvAddAvailable = qfalse;

	vk.maxAnisotropy = props.limits.maxSamplerAnisotropy;
	vk.maxLod = 1 + Q_log2( glConfig.maxTextureSize );

	// Two fields single-player's glconfig_t has and multiplayer's does not.
	// Nothing outside the renderer reads either one today, but glconfig is a
	// struct the engine and the gamecode share: leaving fields uninitialised in
	// it is how a value that is never wrong becomes a value that is wrong once.
	glConfig.textureFilterAnisotropicAvailable = vk.samplerAnisotropy;
	// Vulkan has separate front and back stencil state in core, so the
	// two-sided path the single-player renderer probes for glStencilOpSeparate
	// to enable is simply always available here.
	glConfig.doStencilShadowsInOneDrawcall = qtrue;

	CL_RefPrintf( PRINT_ALL, "\nVK_MAX_TEXTURE_SIZE: %d\n", glConfig.maxTextureSize );
	CL_RefPrintf( PRINT_ALL, "VK_MAX_TEXTURE_UNITS: %d\n", glConfig.maxActiveTextures );

	R_InitImageScratch();
	vk_initTextureCompression();

	vk_set_blit();

	vk.fboActive = qtrue;

	vk_set_scene_features();

	// The tone map's target, made whether or not a curve is switched on.
	vk.tonemapActive = qtrue;

	// The shadow map exists unless the device cannot sample a depth image at
	// all. There is no cvar to switch it off, and there should not be one yet:
	// nothing draws into it, so what a cvar would be switching off is a
	// megabyte - and the moment there IS something to switch off, the honest
	// knob is "how many lights cast shadows" and not "does the target exist".
	vk_set_shadowmap();

	// Latched, and one cvar for all three: they are the same lever, and a
	// bisect that has to remember which of three names to try is a worse lever.
	vk.vboWorldActive = r_vbo->integer ? qtrue : qfalse;
	vk.vboGhoul2Active = vk.vboWorldActive;
	vk.vboMdvActive = vk.vboWorldActive;
	if ( vk.model_vbo_generation == 0 ) {
		vk.model_vbo_generation = 1;
	}
	
	// ALWAYS, AND THERE IS NO SETTING FOR EITHER ANY MORE.
	vk.normalMappingActive = qtrue;
	vk.specularMappingActive = qtrue;

	// There is one lighting path, and a device that cannot carry it is refused.
	if ( !vk.pushDescriptorAvailable ) {
		Com_Error( ERR_FATAL, "DF3 cannot run on this device: it has no %s, which is what "
			"lets the five material textures share one descriptor set",
			VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME );
	}
	if ( vk.maxBoundDescriptorSets < VK_DESC_COUNT ) {
		Com_Error( ERR_FATAL, "DF3 cannot run on this device: it reports maxBoundDescriptorSets %i, "
			"and the renderer needs %i", (int)vk.maxBoundDescriptorSets, VK_DESC_COUNT );
	}

#if defined(DF3_VK_TRACE)
	// So a report can state which package produced it. A trace build and a
	// plain release build are otherwise indistinguishable from the outside,
	// and one of them answers questions the other cannot.
	// "next to the executable" is what this line used to say and it was not
	// true: vk_debug.cpp opens "./vk_log.log", which is the WORKING directory.
	// The two coincide when a player launches the game from its own folder and
	// part company everywhere else - a lane running out of a temporary tree, a
	// developer starting the binary from the checkout. A message that names the
	// wrong place is worse than no message, because it sends the reader looking.
	CL_RefPrintf( PRINT_ALL, "DF3: trace build, writing vk_log.log into the working directory\n" );
#endif

	// Still said out loud, although there is only one path now: this line is
	// what tools/verify/verify.py keys on, and a package built before BND-02
	// can still report the other one.
	CL_RefPrintf( PRINT_ALL, "DF3: lighting path = PBR (maxBoundDescriptorSets %i)\n",
		vk.maxBoundDescriptorSets );

#ifdef VK_CUBEMAP
	if ( r_cubeMapping->integer )
		vk.cubemapActive = qtrue;
#endif

	// MSAA
	vkMaxSamples = MIN( props.limits.sampledImageColorSampleCounts, props.limits.sampledImageDepthSampleCounts);

	vk_set_multisample();

	vk_set_anisotropy();

	vk_set_ao();
		
	vk_set_bloom();

	// Which fog fragment shaders get built: the exponential ones unless the user
	// asked for the legacy path outright.
	vk.hw_fog = ( r_drawfog->integer == 1 ) ? 0 : 1;

	// Screenmap
	// The same set, asked the same way. MIN against a bit mask gave four here
	// by luck - the mask of any device that does four is at least seven - and
	// would have given the wrong answer on a device whose set has a hole in it.
	vk.screenMapSamples = ( vkMaxSamples & VK_SAMPLE_COUNT_4_BIT )
		? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
	vk.screenMapWidth = (float)glConfig.vidWidth / 16.0;
	vk.screenMapHeight = (float)glConfig.vidHeight / 16.0;	

	if ( vk.screenMapWidth < 4 )
		vk.screenMapWidth = 4;	
	
	if ( vk.screenMapHeight < 4 )
		vk.screenMapHeight = 4;

	// do early texture mode setup to avoid redundant descriptor updates in GL_SetDefaultState()
	vk.samplers.filter_min = -1;
	vk.samplers.filter_max = -1;
	vk_texture_mode( r_textureMode->string, qtrue );
	r_textureMode->modified = qfalse;

	// Before anything allocates. The geometry, indirect and storage buffers
	// below all go through VMA, so an allocator created after them is an
	// allocator that does not exist when they run - which cost an access
	// violation on the first hardware launch of this renderer.
	vk_create_allocator();

	vk_create_sync_primitives();
	vk_create_command_pool();
	vk_create_command_buffer();
	vk_create_descriptor_layout();
	vk_create_pipeline_layout();

	vk.geometry_buffer_size_new = vk.defaults.geometry_size;
	vk.indirect_buffer_size_new = sizeof(VkDrawIndexedIndirectCommand) * 1024 * 1024;
	vk_create_vertex_buffer( vk.geometry_buffer_size_new );
	vk_create_indirect_buffer( vk.indirect_buffer_size_new );
	vk_create_instance_ssbo( 32768 );
	vk_create_fx_ssbo( 32768 );
	vk_create_morph_ssbo( 262144 );
	vk_create_shader_modules();

	vk_create_pipeline_cache();

	vk.renderPassIndex = RENDER_PASS_MAIN; // default render pass
	vk.initSwapchainLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

	const int preSwapW = gls.windowWidth;
	const int preSwapH = gls.windowHeight;
	vk_create_swapchain( vk.physical_device, vk.device, vk.surface, vk.present_format, &vk.swapchain );
	if ( gls.windowWidth != preSwapW || gls.windowHeight != preSwapH ) {
		vk_set_render_size();
		vk_set_blit();
		vk.screenMapWidth = MAX( 4, (int)( (float)glConfig.vidWidth / 16.0f ) );
		vk.screenMapHeight = MAX( 4, (int)( (float)glConfig.vidHeight / 16.0f ) );
		R_Set2DRatio();
	}
	//vk_texture_mode( r_textureMode->string, qtrue );
	vk_render_splash();
	vk_create_attachments();

#ifdef VK_CUBEMAP
	vk_create_cubemap_prefilter();
#endif

	// Preallocate it, whichever size was chosen. It used to happen only for the
	// larger one, so on every other device the first texture of the first map
	// paid for the allocation and then every subsequent one paid a fence wait
	// per two megabytes - see the note on STAGING_BUFFER_SIZE.
	vk_alloc_staging_buffer( vk.defaults.staging_size );

	// One pixel per frame in flight, on its way back from the GPU. It is
	// persistently mapped and never unmapped: the whole point is to read it at
	// the top of a frame without asking anybody for anything.
	if ( vk.tonemapActive ) {
		VkBufferCreateInfo	desc;
		void				*data;

		Com_Memset( &desc, 0, sizeof( desc ) );
		desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		desc.size = (VkDeviceSize)NUM_COMMAND_BUFFERS * TONEMAP_READBACK_SLOT;
		desc.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
		desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

		if ( vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_READ, &vk.tonemap.readback,
				&vk.tonemap.readback_allocation, &data, "tone map readback" ) ) {
			vk.tonemap.readback_ptr = (byte *)data;
			Com_Memset( vk.tonemap.readback_ptr, 0, (size_t)desc.size );
		}
		else {
			// Not fatal: without it there is no automatic exposure, and the
			// curve still works from r_toneMapExposure.
			CL_RefPrintf( PRINT_WARNING, "Vulkan: no host-readable memory for automatic exposure\n" );
			vk.tonemap.readback = VK_NULL_HANDLE;
		}
	}

	vk.tonemap.exposure = 1.0f;
	vk.tonemap.exposure_known = qfalse;

	vk.active = qtrue;
}

// A line per teardown step, so the log names the one that did not come back.
static void vk_shutdown_step( const char *what )
{
	CL_RefPrintf( PRINT_ALL, "vk_shutdown: %s\n", what );
}

// Shutdown vulkan subsystem by releasing resources acquired by Vk_Instance.
//
// THREE SHUTDOWNS, and the difference between them is what survives.
//
//   VK_SHUTDOWN_RESTART   everything built on the device goes, the device
//                         stays. What vid_restart wants: a setting that
//                         changes a pipeline has no business destroying the
//                         machine the pipeline runs on.
//   VK_SHUTDOWN_DEVICE    the device goes too. Needed for the four settings
//                         the device itself is made out of - r_device, r_hdr,
//                         r_uploadQueue, r_presentBits - and for nothing else.
//   VK_SHUTDOWN_QUIT      the process is ending. Everything of ours goes and
//                         the driver is left alone; see the note beside the
//                         last three calls, which is where that is the
//                         difference between a clean exit and a crash report.
void vk_shutdown( vk_shutdown_t how )
{
    CL_RefPrintf( PRINT_ALL, "vk_shutdown()\n" );

	if (!vkQueuePresentKHR) {// not fully initialized
		goto __cleanup;
	}

	// Nothing below may run while the GPU is still reading any of it, and the
	// wait that used to cover this was several calls up the stack and guarded by
	// USE_VBO - a define that has nothing to do with whether the device is busy.
	// Cheap, unconditional, and it belongs at the top of a teardown rather than
	// wherever the last person happened to need it.
	vk_wait_idle();

	vk_destroy_pipelines( qtrue ); // reset counter
	vk_destroy_attachments();
	vk_shutdown_step( "destroying the swapchain" );
	vk_destroy_swapchain();
#ifdef VK_CUBEMAP	
	vk_destroy_cubemap_prefilter();
#endif

	vk_destroy_pipeline_cache();

	if ( vk.timestampPool != VK_NULL_HANDLE ) {
		vkDestroyQueryPool( vk.device, vk.timestampPool, nullptr );
		vk.timestampPool = VK_NULL_HANDLE;
	}

	vkDestroyCommandPool(vk.device, vk.command_pool, nullptr);

	vk_release_retired_images_all();
	vk_destroy_image_descriptor_pools();
	vkDestroyDescriptorPool(vk.device, vk.descriptor_pool, nullptr);
	vk.descriptor_pool = VK_NULL_HANDLE;

	vkDestroyDescriptorSetLayout(vk.device, vk.set_layout_sampler, nullptr);
	vkDestroyDescriptorSetLayout(vk.device, vk.set_layout_uniform, nullptr);
	vkDestroyDescriptorSetLayout(vk.device, vk.set_layout_storage, nullptr);
#ifdef USE_VK_PBR
	if ( vk.set_layout_pbr != VK_NULL_HANDLE ) {
		vkDestroyDescriptorSetLayout( vk.device, vk.set_layout_pbr, nullptr );
		vk.set_layout_pbr = VK_NULL_HANDLE;
	}
#endif

	vkDestroyPipelineLayout(vk.device, vk.pipeline_layout, nullptr);
#ifdef USE_VBO_SS
	vkDestroyPipelineLayout(vk.device, vk.pipeline_layout_surface_sprite, nullptr);
#endif
	vkDestroyPipelineLayout(vk.device, vk.pipeline_layout_post_process, nullptr);
	vkDestroyPipelineLayout(vk.device, vk.pipeline_layout_blend, nullptr);
	vkDestroyPipelineLayout(vk.device, vk.pipeline_layout_godrays, nullptr);
#ifdef USE_VK_PBR
	vkDestroyPipelineLayout(vk.device, vk.pipeline_layout_brdflut, nullptr);
#endif

#ifdef USE_VBO	
	vk_release_model_vbo();
#endif

	vk_clean_staging_buffer();

	vk_hdr_stats_shutdown();

	if ( vk.tonemap.readback != VK_NULL_HANDLE ) {
		vk_destroy_buffer_memory( &vk.tonemap.readback, &vk.tonemap.readback_allocation );
		vk.tonemap.readback_ptr = nullptr;
	}

	vk_release_geometry_buffers();
	vk_release_indirect_buffers();
	vk_release_instance_ssbos();
	vk_release_fx_ssbos();
	vk_release_morph_ssbos();

	vk_destroy_samplers();

    vk_destroy_sync_primitives();
   
#ifdef USE_VBO_SS
	vk_clean_surface_sprites();
#endif

    vk_destroy_shader_modules();

	R_DestroyImageScratch();

	// Last, and it is the mirror of vk_create_allocator() being first. Every
	// release above goes through VMA, so an allocator destroyed before them is
	// an allocator they use after it is gone: the whole block of buffer
	// releases ran against freed memory and the process died on exit with an
	// access violation, after a clean run, with the log ending mid-shutdown.
	vk_destroy_allocator();

__cleanup:
	// The crash handler deliberately stays installed - see vk_crash.cpp. Taking
	// it down here is what made vid_restart crash silently: everything below
	// runs without a reporter, and so does the whole of the next start-up until
	// vk_initialize puts it back.

	// A RESTART STOPS HERE, with the device still alive.
	if ( how == VK_SHUTDOWN_RESTART ) {
		const size_t keep = offsetof( Vk_Instance, restart_boundary );

		vk_shutdown_step( "keeping the device for the restart" );

		Com_Memset( (byte *)&vk + keep, 0, sizeof( vk ) - keep );
		Com_Memset( &vk_world, 0, sizeof( vk_world ) );
		return;
	}

	// THE DRIVER IS NOT TAKEN DOWN WHEN THE PROCESS IS ENDING, and that is not
	// laziness. It is the one thing that stops a measured crash.
	//
	// vkDestroyDevice faults inside the NVIDIA driver, in its presentation
	// code, on a machine where everything of ours is already gone: the
	// validation layer is silent for the whole run and the census reports
	// nothing alive one line earlier. The trigger was found by measurement and
	// it is one pixel wide - a window that covers the display EXACTLY, with a
	// tearing-capable present mode, presented for about ten seconds:
	//
	//     5120x1440 window on a 5120x1440 desktop, IMMEDIATE   crashes
	//     5119x1440 window on the same desktop, IMMEDIATE      clean
	//     5120x1440, MAILBOX                                   crashes
	//     5120x1440, FIFO                                      clean
	//     the same at 2560x1440 or 1280x720                    clean
	//     under two seconds rather than twelve                 clean
	//
	// That is the driver deciding to present by flipping pages rather than by
	// copying, which Windows only offers to a window that owns the whole
	// output, and only once it has been presenting steadily for a few seconds.
	// Once it has been in that state the device cannot be destroyed any more,
	// and switching back to FIFO first does not undo it.
	//
	// FIVE THINGS WERE TRIED AND NONE OF THEM HELPED, so that nobody repeats
	// them: acquiring every swapchain image back before destroying the
	// swapchain (two of three come back, the one on screen never does);
	// destroying the surface before the device; waiting half a second;
	// hiding the window first; destroying the swapchain last, immediately
	// before the device.
	//
	// So on the way out the device, the surface and the instance are left to
	// the operating system, which reclaims them whatever we do. Nothing of ours
	// is skipped - everything above still runs, the census still reports, and a
	// leak of ours would still be named. What is skipped is three calls into a
	// driver that is about to be unmapped anyway.
	//
	// Normal vid_restart uses VK_SHUTDOWN_RESTART and keeps VkDevice alive.
	// The rare VK_SHUTDOWN_DEVICE path (r_device/r_hdr/r_uploadQueue/r_presentBits)
	// exits fullscreen/borderless before vkDestroyDevice via FIX-33 below.
	if ( how == VK_SHUTDOWN_QUIT ) {
#ifdef USE_VK_CENSUS
		if ( vk.device != VK_NULL_HANDLE ) {
			vk_census_report();
		}
		vk_census_shutdown();
#endif
		vk_shutdown_step( "leaving the device to the operating system" );

		Com_Memset(&vk, 0, sizeof(vk));
		Com_Memset(&vk_world, 0, sizeof(vk_world));
		return;
	}

	vk_destroy_device( qtrue );
}

// THE DEVICE, THE SURFACE, THE INSTANCE AND THE LOADER, which is the half of
// this file vk_init_library made.
void vk_destroy_device( qboolean deinit )
{
	if (vk.device != VK_NULL_HANDLE) {
#ifdef USE_VK_OBJECT_TRACKER
		vk_dump_tracked_objects();
#endif // USE_VK_OBJECT_TRACKER
#ifdef USE_VK_CENSUS
		// While the device is still alive, because a report is worth nothing if
		// the call it precedes is the one that kills the process - and that is
		// exactly the call being chased here.
		vk_census_report();
#endif
		vk_shutdown_step( "destroying the device" );
		// FIX-33: NVIDIA independent-flip teardown workaround on VK_SHUTDOWN_DEVICE.
		if ( vk.physical_device != VK_NULL_HANDLE ) {
			VkPhysicalDeviceProperties devProps;
			Com_Memset( &devProps, 0, sizeof( devProps ) );
			vkGetPhysicalDeviceProperties( vk.physical_device, &devProps );
			if ( devProps.vendorID == 0x10DE ) {
				if ( WIN_VK_ExitBorderlessForDeviceReset() && !deinit &&
					r_fullscreenRenderer && r_fullscreenRenderer->integer != 0 ) {
					r_fullscreenRenderer->modified = qtrue;
				}
			}
		}
		vkDestroyDevice(vk.device, nullptr);
		// Cleared as it is destroyed, and so is everything below. A handle left
		// in place after the object behind it is gone is a handle something can
		// be asked to destroy a second time, and the second destroy walks freed
		// driver memory - which is the shape of the fault being chased here.
		vk.device = VK_NULL_HANDLE;
	}

#ifdef USE_VK_CENSUS
	// Outside the device block on purpose. A shutdown that never had a device
	// never installed the hook, and one that did has to put volk's globals back
	// before the next volkLoadDevice - otherwise the following install saves a
	// thunk as the real entry point and every create calls itself for ever.
	vk_census_shutdown();
#endif

	if (vk.surface != VK_NULL_HANDLE) {
		vk_shutdown_step( "destroying the surface" );
		vkDestroySurfaceKHR(vk.instance, vk.surface, nullptr);
		vk.surface = VK_NULL_HANDLE;
	}

#ifdef USE_VK_VALIDATION
	#ifdef USE_DEBUG_REPORT
		if (vkDestroyDebugReportCallbackEXT && vk.debug_callback)
			vkDestroyDebugReportCallbackEXT(vk.instance, vk.debug_callback, nullptr);
	#endif
	#ifdef USE_DEBUG_UTILS
		if (vkDestroyDebugUtilsMessengerEXT && vk.debug_utils_messenger)
			vkDestroyDebugUtilsMessengerEXT(vk.instance, vk.debug_utils_messenger, NULL);
	#endif
#endif

	if (vk.instance != VK_NULL_HANDLE) {
		vk_shutdown_step( "destroying the instance" );
		vkDestroyInstance(vk.instance, nullptr);
		vk.instance = VK_NULL_HANDLE;
	}

	vk_shutdown_step( "done" );

	Com_Memset(&vk, 0, sizeof(vk));
	Com_Memset(&vk_world, 0, sizeof(vk_world));

	if ( deinit ) {
		vk_deinit_library();
	}
}