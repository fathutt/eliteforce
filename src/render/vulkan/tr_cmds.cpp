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
#include "tr_dfo.h"

/*
=====================
R_PerformanceCounters
=====================
*/
void R_PerformanceCounters( void ) {
	if ( !r_speeds->integer ) {
		// clear the counters even if we aren't printing
		memset( &tr.pc, 0, sizeof( tr.pc ) );
		memset( &backEnd.pc, 0, sizeof( backEnd.pc ) );
		return;
	}

	if (r_speeds->integer == 1) {
		const float texSize = R_SumOfUsedImages( qfalse )/(8*1048576.0f)*(r_texturebits->integer?r_texturebits->integer:glConfig.colorBits);
		CL_RefPrintf( PRINT_ALL,  "%i/%i shdrs/srfs %i leafs %i vrts %i/%i tris %.2fMB tex\n",
			backEnd.pc.c_shaders, backEnd.pc.c_surfaces, tr.pc.c_leafs, backEnd.pc.c_vertexes,
			backEnd.pc.c_indexes/3, backEnd.pc.c_totalIndexes/3,
			texSize );
	} else if (r_speeds->integer == 2) {
		CL_RefPrintf( PRINT_ALL,  "(patch) %i sin %i sclip  %i sout %i bin %i bclip %i bout\n",
			tr.pc.c_sphere_cull_patch_in, tr.pc.c_sphere_cull_patch_clip, tr.pc.c_sphere_cull_patch_out,
			tr.pc.c_box_cull_patch_in, tr.pc.c_box_cull_patch_clip, tr.pc.c_box_cull_patch_out );
		CL_RefPrintf( PRINT_ALL,  "(md3) %i sin %i sclip  %i sout %i bin %i bclip %i bout\n",
			tr.pc.c_sphere_cull_md3_in, tr.pc.c_sphere_cull_md3_clip, tr.pc.c_sphere_cull_md3_out,
			tr.pc.c_box_cull_md3_in, tr.pc.c_box_cull_md3_clip, tr.pc.c_box_cull_md3_out );
	} else if (r_speeds->integer == 3) {
		CL_RefPrintf( PRINT_ALL,  "viewcluster: %i\n", tr.viewCluster );
	} else if (r_speeds->integer == 4) {
		if ( backEnd.pc.c_dlightVertexes ) {
			CL_RefPrintf( PRINT_ALL,  "dlight srf:%i  culled:%i  verts:%i  tris:%i\n",
				tr.pc.c_dlightSurfaces, tr.pc.c_dlightSurfacesCulled,
				backEnd.pc.c_dlightVertexes, backEnd.pc.c_dlightIndexes / 3 );
		}
	}
	else if (r_speeds->integer == 5 )
	{
		vk_debug("zFar: %.0f\n", tr.viewParms.zFar );
	}
	else if (r_speeds->integer == 6 )
	{
		vk_debug("flare adds:%i tests:%i renders:%i\n",
			backEnd.pc.c_flareAdds, backEnd.pc.c_flareTests, backEnd.pc.c_flareRenders );
	}
	else if (r_speeds->integer == 7) {
		const float texSize = R_SumOfUsedImages(qtrue) / (1048576.0f);
		const float backBuff= glConfig.vidWidth * glConfig.vidHeight * glConfig.colorBits / (8.0f * 1024*1024);
		const float depthBuff= glConfig.vidWidth * glConfig.vidHeight * glConfig.depthBits / (8.0f * 1024*1024);
		const float stencilBuff= glConfig.vidWidth * glConfig.vidHeight * glConfig.stencilBits / (8.0f * 1024*1024);
		CL_RefPrintf( PRINT_ALL,  "Tex MB %.2f + buffers %.2f MB = Total %.2fMB\n",
			texSize, backBuff*2+depthBuff+stencilBuff, texSize+backBuff*2+depthBuff+stencilBuff);
	}

	memset( &tr.pc, 0, sizeof( tr.pc ) );
	memset( &backEnd.pc, 0, sizeof( backEnd.pc ) );
}

/*
====================
R_IssueRenderCommands
====================
*/
void R_IssueRenderCommands( qboolean runPerformanceCounters ) {
	renderCommandList_t	*cmdList;

	cmdList = &backEndData->commands;
	assert(cmdList);
	// add an end-of-list command
	byteAlias_t *ba = (byteAlias_t *)&cmdList->cmds[cmdList->used];
	ba->ui = RC_END_OF_LIST;


	// clear it out, in case this is a sync and not a buffer flip
	cmdList->used = 0;

	if (backEnd.screenshotMask == 0) {
		if (WIN_VK_IsMinimized())
			return; // skip backend when minimized
		//if (backEnd.throttle)
		//	return; // or throttled on demand
	}
	else {
		if (WIN_VK_IsMinimized() && !R_CanMinimize()) {
			backEnd.screenshotMask = 0;
			return;
		}
	}

	// actually start the commands going
	if ( !r_skipBackEnd->integer ) {
		// let it start on the new batch
		RB_ExecuteRenderCommands( cmdList->cmds );
	}

	// at this point, the back end thread is idle, so it is ok
	// to look at it's performance counters
	if ( runPerformanceCounters ) {
		R_PerformanceCounters();
	}
}

/*
============
R_GetCommandBufferReserved

make sure there is enough command space
============
*/
static void* R_GetCommandBufferReserved( int bytes, int reservedBytes ) {
	renderCommandList_t* cmdList;

	cmdList = &backEndData->commands;
	bytes = PAD(bytes, sizeof(void*));

	// always leave room for the end of list command
	if (cmdList->used + bytes + sizeof(int) + reservedBytes > MAX_RENDER_COMMANDS) {
		if (bytes > MAX_RENDER_COMMANDS - sizeof(int)) {
			Com_Error(ERR_FATAL, "R_GetCommandBuffer: bad size %i", bytes);
		}
		// if we run out of room, just start dropping commands
		return nullptr;
	}

	cmdList->used += bytes;

	return cmdList->cmds + cmdList->used - bytes;

}
/*
============
R_GetCommandBuffer

make sure there is enough command space
============
*/
void *R_GetCommandBuffer( int bytes ) {
	tr.lastRenderCommand = RC_END_OF_LIST;

	return R_GetCommandBufferReserved(bytes, PAD(sizeof(swapBuffersCommand_t), sizeof(void*)));
}

/*
=============
R_AddDrawSurfCmd

=============
*/
void	R_AddDrawSurfCmd( drawSurf_t *drawSurfs, int numDrawSurfs ) {
	drawSurfsCommand_t	*cmd;

	cmd = (drawSurfsCommand_t *) R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_DRAW_SURFS;

	cmd->drawSurfs = drawSurfs;
	cmd->numDrawSurfs = numDrawSurfs;

	cmd->refdef = tr.refdef;
	cmd->viewParms = tr.viewParms;

	tr.numDrawSurfCmds++;
	if (tr.drawSurfCmd == nullptr) {
		tr.drawSurfCmd = cmd;
	}
}

#ifdef VK_CUBEMAP
/*
=============
R_AddConvolveCubemapsCmd

=============
*/
void R_AddConvolveCubemapCmd( cubemap_t *cubemap , int cubemapId ) {
	convolveCubemapCommand_t	*cmd;
	
	cmd = (convolveCubemapCommand_t *)R_GetCommandBuffer( sizeof( *cmd ));
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_CONVOLVECUBEMAP;
	
	cmd->cubemap = cubemap;
	cmd->cubemapId = cubemapId;
}
#endif

/*
=============
RE_SetColor

Passing NULL will set the color to white
=============
*/
void RE_SetColor( const float *rgba ) {
	setColorCommand_t	*cmd;

	if ( !tr.registered ) {
		return;
	}
	cmd = (setColorCommand_t *) R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_SET_COLOR;
	if ( !rgba ) {
		static float colorWhite[4] = { 1, 1, 1, 1 };

		rgba = colorWhite;
	}

	cmd->color[0] = rgba[0];
	cmd->color[1] = rgba[1];
	cmd->color[2] = rgba[2];
	cmd->color[3] = rgba[3];
}

/*
=============
RE_StretchPic
=============
*/

/*static Matrix4f orthographic(float left, float right, float bottom, float top, float near, float far) {
	Matrix4f ortho = new Matrix4f();

	float tx = -(right + left) / (right - left);
	float ty = -(top + bottom) / (top - bottom);
	float tz = -(far + near) / (far - near);

	ortho.m00 = 2f / (right - left);
	ortho.m11 = 2f / (top - bottom);
	ortho.m22 = -2f / (far - near);
	ortho.m03 = tx;
	ortho.m13 = ty;
	ortho.m23 = tz;

	return ortho;
}*/

void RE_StretchPic ( float x, float y, float w, float h,
					  float s1, float t1, float s2, float t2, qhandle_t hShader ) {
	stretchPicCommand_t	*cmd;

	cmd = (stretchPicCommand_t *) R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}

	cmd->commandId = RC_STRETCH_PIC;
	cmd->shader = R_GetShaderByHandle( hShader );
	cmd->x = x;
	cmd->y = y;
	cmd->w = w;
	cmd->h = h;
	cmd->s1 = s1;
	cmd->t1 = t1;
	cmd->s2 = s2;
	cmd->t2 = t2;
}

// RE_LAGoggles
void RE_LAGoggles( void )
{
	fog_t	*fog;

	if ( !tr.world ) {
		return;
	}

	tr.refdef.rdflags |= ( RDF_doLAGoggles | RDF_doFullbright );
	tr.refdef.doLAGoggles = qtrue;

	fog = &tr.world->fogs[tr.world->numfogs];

	fog->parms.color[0] = 0.75f;
	fog->parms.color[1] = 0.42f + Q_flrand( 0.0f, 1.0f ) * 0.025f;
	fog->parms.color[2] = 0.07f;
	fog->parms.depthForOpaque = 10000;
	fog->colorInt = ColorBytes4( fog->parms.color[0], fog->parms.color[1], fog->parms.color[2], 1.0f );
	fog->tcScale = 2.0f / ( fog->parms.depthForOpaque * ( 1.0f + cos( tr.refdef.floatTime ) * 0.1f ) );
}

/*
=============
RE_Scissor

Clip the 2D drawing that follows to a box. It lasts until the next time the
backend enters 2D, which is once a frame, so the client sets it again every
frame it wants it - the same lifetime the OpenGL renderer gave it by resetting
the scissor whenever it set up the 2D projection.

x < 0 means the whole screen.
=============
*/
/*
=============
RE_Set2DSpace

Which rectangle of the window the next 2D drawing is laid out in. See
space2D_t: FRAME for anything composed as a picture, SCREEN for the head-up
display. It stays set until changed and is reset to FRAME at the start of every
frame, so a caller that does not care never has to say anything.
=============
*/
void RE_Set2DSpace( int space, float offsetX ) {
	space2DCommand_t	*cmd;

	if ( !tr.registered ) {
		return;
	}

	cmd = (space2DCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}

	cmd->commandId = RC_2D_SPACE;
	cmd->space = space;
	cmd->offsetX = offsetX;
}

// RE_Get2DSpace
void RE_Get2DSpace( float *width, float *height ) {
	const float scale = vk_ui_scale();

	if ( width ) {
		*width = ( ( glConfig.virtualWidth > 0.0f )
			? glConfig.virtualWidth : (float)SCREEN_WIDTH ) / scale;
	}

	if ( height ) {
		*height = (float)SCREEN_HEIGHT / scale;
	}
}

void RE_Scissor( float x, float y, float w, float h ) {
	scissorCommand_t	*cmd;

	if ( !tr.registered ) {
		return;
	}

	cmd = (scissorCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}

	cmd->commandId = RC_SCISSOR;
	cmd->x = x;
	cmd->y = y;
	cmd->w = w;
	cmd->h = h;
}

void RE_DrawBackdropBlur( qboolean capture, float strength ) {
	backdropBlurCommand_t	*cmd;

	if ( !tr.registered ) {
		return;
	}

	cmd = (backdropBlurCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}

	cmd->commandId = RC_BACKDROP_BLUR;
	cmd->capture = capture;
	cmd->strength = strength;
}

/*
=============
RE_RotatePic
=============
*/
void RE_RotatePic ( float x, float y, float w, float h,
					  float s1, float t1, float s2, float t2,float a, qhandle_t hShader ) {
	rotatePicCommand_t	*cmd;

	cmd = (rotatePicCommand_t *) R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}

	cmd->commandId = RC_ROTATE_PIC;
	cmd->shader = R_GetShaderByHandle( hShader );
	cmd->x = x;
	cmd->y = y;
	cmd->w = w;
	cmd->h = h;
	cmd->s1 = s1;
	cmd->t1 = t1;
	cmd->s2 = s2;
	cmd->t2 = t2;
	cmd->a = a;
}

/*
=============
RE_RotatePic2
=============
*/
void RE_RotatePic2 ( float x, float y, float w, float h,
					  float s1, float t1, float s2, float t2,float a, qhandle_t hShader ) {
	rotatePicCommand_t	*cmd;

	cmd = (rotatePicCommand_t *) R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}

	cmd->commandId = RC_ROTATE_PIC2;
	cmd->shader = R_GetShaderByHandle( hShader );
	cmd->x = x;
	cmd->y = y;
	cmd->w = w;
	cmd->h = h;
	cmd->s1 = s1;
	cmd->t1 = t1;
	cmd->s2 = s2;
	cmd->t2 = t2;
	cmd->a = a;
}

void RE_RenderWorldEffects( void )
{
	drawBufferCommand_t	*cmd;

	cmd = (drawBufferCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_WORLD_EFFECTS;
}

/*
====================
RE_BeginFrame

If running in stereo, RE_BeginFrame will be called twice
for each RE_EndFrame
====================
*/
void RE_BeginFrame( stereoFrame_t stereoFrame ) {
	drawBufferCommand_t	*cmd;

	if ( !tr.registered ) {
		return;
	}

	
	glState.finishCalled = qfalse;

	R_DfoBeginFrame();

	backEnd.doneBloom = qfalse;
	backEnd.doneDof = qfalse;
	backEnd.doneForceSight = qfalse;
	backEnd.doneUnderwater = qfalse;
	backEnd.doneMotionBlur = qfalse;
	backEnd.doneGodRays = qfalse;

	tr.frameCount++;
	tr.frameSceneNum = 0;

	if ( vk.device == VK_NULL_HANDLE ) {
		return;
	}

	// SETTINGS THAT USED TO NEED vid_restart, AND THE LADDER OF WHAT THEY COST.
	if ( r_swapIntervalRenderer->modified ) {
		r_swapIntervalRenderer->modified = qfalse;

		CL_RefPrintf( PRINT_ALL, "vertical sync set to %i\n",
			r_swapIntervalRenderer->integer );

		// vk_restart_presentation and not vk_restart_swapchain, and that is the
		// whole rung. The general restart rebuilds every pipeline as well,
		// because it exists for a surface that may have changed format or size;
		// a present-mode change changes neither.
		vk_restart_presentation( __func__ );
	}

	// The window size, which is the second rung and the one a player actually
	// moves. r_mode and the custom width and height stopped being latched when
	// WIN_Resize was written; noticing them here is what makes that safe.
	if ( r_fullscreenRenderer->modified ) {
		r_fullscreenRenderer->modified = qfalse;

		if ( WIN_SetFullscreen( &glConfig, (qboolean)( r_fullscreenRenderer->integer != 0 ) ) ) {
			gls.windowWidth = glConfig.vidWidth;
			gls.windowHeight = glConfig.vidHeight;

			vk_set_render_size();
			vk_set_blit();

			vk_restart_swapchain( __func__ );
			R_Set2DRatio();
		}
	}

	if ( r_modeRenderer->modified || r_customwidthRenderer->modified
		|| r_customheightRenderer->modified ) {
		r_modeRenderer->modified = qfalse;
		r_customwidthRenderer->modified = qfalse;
		r_customheightRenderer->modified = qfalse;

		// WIN_Resize answers false for a size that is already the size it is, so
		// setting r_customwidth to what it already was costs nothing.
		if ( WIN_Resize( &glConfig ) ) {
			// THE WINDOW, and everything below is worked out from it.
			gls.windowWidth = glConfig.vidWidth;
			gls.windowHeight = glConfig.vidHeight;

			// And everything vk_initialize works out FROM those two numbers,
			// which until now was worked out exactly once and never again.
			vk_set_render_size();
			vk_set_blit();

			vk_restart_swapchain( __func__ );
			R_Set2DRatio();
		}
	}

	// Multisampling - the TARGETS rung. Costlier than the two above and still
	// nothing like vid_restart.
	if ( r_ext_multisample->modified || r_ext_alpha_to_coverage->modified ) {
		r_ext_multisample->modified = qfalse;
		r_ext_alpha_to_coverage->modified = qfalse;

		vk_set_multisample();
		vk_restart_swapchain( __func__ );
	}

	// Bloom, which is the same rung again and used to be latched.
	if ( r_bloom->modified || r_bloom_threshold->modified
		|| r_bloom_intensity->modified ) {
		r_bloom->modified = qfalse;
		r_bloom_threshold->modified = qfalse;
		r_bloom_intensity->modified = qfalse;

		vk_set_bloom();
		vk_restart_swapchain( __func__ );
	}

	// The scene's own attachments, same rung again.
	if ( r_refraction->modified || r_softParticles->modified
		|| r_liquids->modified ) {
		r_refraction->modified = qfalse;
		r_softParticles->modified = qfalse;
		r_liquids->modified = qfalse;

		vk_set_scene_features();
		vk_restart_swapchain( __func__ );
	}

	// The shadow map's size, same rung and the smallest one on it.
	if ( r_shadowMapSize->modified || r_shadowMapLights->modified ) {
		r_shadowMapSize->modified = qfalse;
		r_shadowMapLights->modified = qfalse;

		vk_set_shadowmap();
		vk_restart_swapchain( __func__ );
	}

	// Ambient occlusion, same rung again: r_ambientOcclusion decides whether an
	// attachment, a render pass and a pipeline exist, and r_aoHalf decides how
	// big that attachment is. Everything else about it - the radius, the
	// exponent, the slice and step counts, the debug view - is read in the frame
	// and costs nothing to change, so none of those is here.
	if ( r_ambientOcclusion->modified || r_aoHalf->modified ) {
		r_ambientOcclusion->modified = qfalse;
		r_aoHalf->modified = qfalse;

		vk_set_ao();
		vk_restart_swapchain( __func__ );
	}

	// HOW BIG THE PICTURE IS DRAWN, which is the same rung and the one with the
	// worst starting position of the five.
	if ( r_ext_supersample->modified || r_renderScale->modified
		|| r_renderWidth->modified || r_renderHeight->modified ) {
		r_ext_supersample->modified = qfalse;
		r_renderScale->modified = qfalse;
		r_renderWidth->modified = qfalse;
		r_renderHeight->modified = qfalse;

		vk_set_render_size();
		vk_set_blit();
		vk_restart_swapchain( __func__ );
		R_Set2DRatio();
	}

	// THE WORLD rung, and it is a fifth kind rather than a bigger fourth.
	if ( r_subdivisions->modified ) {
		r_subdivisions->modified = qfalse;
	}

	// THE SAMPLERS RUNG, and it is the cheapest one on this ladder that is not
	// free.
	if ( r_ext_texture_filter_anisotropic->modified
		|| r_ext_max_anisotropy->modified ) {
		r_ext_texture_filter_anisotropic->modified = qfalse;
		r_ext_max_anisotropy->modified = qfalse;

		vk_set_anisotropy();
		vk_texture_mode( r_textureMode->string, qfalse );
	}

	// The TEXTURES rung, and it is a different KIND of rung from the three
	// above rather than a bigger one.
	if ( r_picmip->modified || r_texturebits->modified
		|| r_smartpicmip->modified || r_roundImagesDown->modified
		|| r_nomip->modified || r_colorMipLevels->modified
		|| r_simpleMipMaps->modified )
	{
		r_picmip->modified = qfalse;
		r_texturebits->modified = qfalse;
		r_smartpicmip->modified = qfalse;
		r_roundImagesDown->modified = qfalse;
		r_nomip->modified = qfalse;
		r_colorMipLevels->modified = qfalse;
		r_simpleMipMaps->modified = qfalse;

		R_SetColorMappings();

		R_ReloadImages();
	}

	//
	// texturemode stuff
	//
	if ( r_textureMode->modified ) {
		vk_texture_mode( r_textureMode->string, qfalse );
		r_textureMode->modified = qfalse;
		vk_update_post_process_pipelines();
	}

	//
	// gamma stuff
	//
	if ( r_gamma->modified || r_greyscale->modified || r_dither->modified
		|| r_toneMap->modified || r_toneMapExposure->modified ) {
		r_gamma->modified = qfalse;
		r_greyscale->modified = qfalse;
		r_toneMap->modified = qfalse;
		r_toneMapExposure->modified = qfalse;
		r_dither->modified = qfalse;

		R_SetColorMappings();
		vk_update_post_process_pipelines();
	}

	if ( cl_ratioFix->modified ) {
		R_Set2DRatio();
		cl_ratioFix->modified = qfalse;
	}

	// EVERY FRAME, and it used to be only when r_fastsky changed.
	vk_set_clearcolor();
	r_fastsky->modified = qfalse;

	// Surface sprites - grass and foliage - and this block is older than the
	// ladder it now belongs to.
	if ( r_surfaceSprites->modified ) 
	{
		tr.ss.groups_count = 0;
		r_surfaceSprites->modified = qfalse;

		CL_RefPrintf( PRINT_ALL, "surface sprites: %s\n",
			r_surfaceSprites->integer
				? ( r_surfaceSprites->integer >= 2 ? "on, draws merged" : "on" )
				: "off" );
	}

	//
	// draw buffer stuff
	//
	cmd = (drawBufferCommand_t *) R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_DRAW_BUFFER;
	tr.lastRenderCommand = RC_DRAW_BUFFER;

	cmd->buffer = 0;

#ifndef USE_BUFFER_CLEAR
	if ( vk.clearAttachment && ( r_fastsky->integer || ( tr.world && tr.world->globalFog != -1 ) ) ) {
		clearColorCommand_t *clrcmd;
		if ( ( clrcmd = (clearColorCommand_t*)R_GetCommandBuffer( sizeof( *clrcmd ) ) ) == nullptr )
			return;
		clrcmd->commandId = RC_CLEARCOLOR;
	}
#endif // USE_BUFFER_CLEAR
}

/*
=============
RE_EndFrame

Returns the number of msec spent in the back end
=============
*/
void RE_EndFrame( int *frontEndMsec, int *backEndMsec ) {
	swapBuffersCommand_t	*cmd;

	if ( !tr.registered ) {
		return;
	}
	if ( vk.device == VK_NULL_HANDLE ) {
		R_InitNextFrame();
		if ( frontEndMsec ) {
			*frontEndMsec = tr.frontEndMsec;
		}
		tr.frontEndMsec = 0;
		if ( backEndMsec ) {
			*backEndMsec = 0;
		}
		backEnd.pc.msec = 0;
		return;
	}
	cmd = (swapBuffersCommand_t *) R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_SWAP_BUFFERS;

	R_IssueRenderCommands( qtrue );

	// use the other buffers next frame, because another CPU
	// may still be rendering into the current ones
	R_InitNextFrame();

	if ( frontEndMsec ) {
		*frontEndMsec = tr.frontEndMsec;
	}
	tr.frontEndMsec = 0;
	if ( backEndMsec ) {
		*backEndMsec = backEnd.pc.msec;
	}
	backEnd.pc.msec = 0;
}

/*
=============
RE_TakeVideoFrame
=============
*/
void RE_TakeVideoFrame( int width, int height, byte *captureBuffer, byte *encodeBuffer, qboolean motionJpeg )
{
	videoFrameCommand_t *cmd;

	if ( !tr.registered )
		return;
#if 0
	cmd = (videoFrameCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd )
		return;

	cmd->commandId = RC_VIDEOFRAME;
#endif

	backEnd.screenshotMask |= SCREENSHOT_AVI;
	cmd = &backEnd.vcmd;

	cmd->width = width;
	cmd->height = height;
	cmd->captureBuffer = captureBuffer;
	cmd->encodeBuffer = encodeBuffer;
	cmd->motionJpeg = motionJpeg;
}

qboolean R_CanMinimize( void )
{
	if (vk.offscreenRender)
		return qtrue;

	return qfalse;
}