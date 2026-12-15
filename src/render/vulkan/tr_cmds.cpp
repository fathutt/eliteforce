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
		return NULL;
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
	if (tr.drawSurfCmd == NULL) {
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

/*
=============
RE_LAGoggles

Single-player's light amplification goggles, for this frame only: everything is
lit flat and everything is fogged AMBER. The comment here said green for as long
as it existed; the numbers below are 0.75 red, 0.42 green, 0.07 blue, and the
numbers are the source of truth.

The colour is a fog rather than a tint over the finished picture, which is what
makes it read as being inside the effect rather than in front of it - distance
still fades, and the fog slot it uses is the spare one past the end of the map's
own fogs. depthForOpaque is deliberately enormous: the fog is there to colour
the view, not to hide it.

That last point has a consequence worth knowing before measuring this: at ten
thousand units to opacity, a small room accumulates almost none of it. The fog
is invisible at fixture distances and needs a long sightline to show at all.

The tcScale wobble is the amplifier being imperfect. It is a function of time,
so it is recomputed on every frame the goggles are asked for.
=============
*/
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

/*
=============
RE_Get2DSpace

How big SPACE2D_SCREEN is, in the units a caller drawing into it uses.

The height is not SCREEN_HEIGHT and that is the whole reason this exists.
r_uiScale magnifies the interface by SHRINKING the space it is laid out in -
half as many units across the same pixels is twice the size on screen - and the
division lives in the renderer, in vk_get_2d_viewport, because that is where the
projection is built. Anyone outside who takes glconfig_t::virtualWidth and calls
it the width is right at scale one and wrong everywhere else.

Both numbers come back, because a caller that wanted only the width would
compute the height as SCREEN_HEIGHT and reintroduce the same defect on the other
axis.
=============
*/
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

void RE_RenderAutoMap( void )
{
	drawBufferCommand_t	*cmd;

	cmd = (drawBufferCommand_t *)R_GetCommandBuffer( sizeof( *cmd ) );
	if ( !cmd )
	{
		return;
	}
	cmd->commandId = RC_AUTO_MAP;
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

	tr.frameCount++;
	tr.frameSceneNum = 0;

	if ( vk.device == VK_NULL_HANDLE ) {
		return;
	}

	// SETTINGS THAT USED TO NEED vid_restart, AND THE LADDER OF WHAT THEY COST.
	//
	// vid_restart tears down and rebuilds everything - the Vulkan device, the
	// swapchain, every pipeline, every texture, the UI and the client game -
	// and reloads the level on the way. It is the only answer this renderer has
	// to a changed setting, so a player who moves one slider pays for all of it
	// and watches a black screen while he does. Almost none of that is required
	// by almost any of those settings.
	//
	// What each rung actually costs, cheapest first:
	//
	//   NOTHING          the value is read per frame anyway - r_gamma,
	//                    r_textureMode, r_fastsky. Handled below, and they are
	//                    the proof that the rest of this is possible.
	//
	//   SWAPCHAIN        the presentation surface and nothing behind it -
	//                    vertical sync, and later the window size.
	//                    vk_restart_presentation.
	//
	//   TARGETS          attachments, render passes and pipelines - multisample
	//                    count, dynamic glow resolution. The device survives.
	//
	//   TEXTURES         samplers and a reload of the image set - r_picmip,
	//                    r_texturebits, compression. Neither the device nor the
	//                    pipelines care.
	//
	//   EVERYTHING       the device itself: which physical device, which
	//                    extensions. The only rung that genuinely needs what
	//                    vid_restart does.
	//
	// The swapchain rung is implemented. The rest are named rather than done,
	// because naming them is what makes the next one a small change instead of
	// a redesign, and because each needs its own lane before it can be trusted.
	//
	// r_swapInterval first, and not arbitrarily: ON VULKAN THIS CVAR DOES
	// NOTHING AT ALL TODAY. The window layer's handler for it sits inside a
	// GRAPHICS_API_OPENGL branch, and the Vulkan present mode is chosen in
	// vk_create_swapchain from the cvar's value at the moment the swapchain is
	// built. The setting has been dead since the renderer was transplanted:
	// turning vertical sync on did nothing and turning it off did nothing,
	// whatever the menu showed.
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
	//
	// vk_restart_swapchain and not vk_restart_presentation, and the difference
	// from vertical sync above is the reason both exist. A present-mode change
	// leaves the extent alone, so the attachments - depth, multisample, the
	// resolve target - are all still the right size. A RESIZE does not: every
	// one of them is created at the swapchain's extent, and so are the render
	// passes and the pipelines built against them. That is exactly the job
	// vk_restart_swapchain already does for a surface that went out of date.
	//
	// Still not vid_restart. The device survives, every texture survives, the
	// user interface and the client game are not torn down and the level is not
	// reloaded - which is the whole difference between a window that resizes and
	// a black screen with a loading bar.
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
			//
			// gls.windowWidth was set once, at startup, to the size the window
			// was launched at, and vk_create_swapchain clamps the extent up to
			// it - a clamp written for MINIMISATION, with a note beside it
			// saying something more dynamic would be needed if windowed
			// resizing were ever implemented. This is that: the floor is now
			// the size the window is MEANT to be, so a minimised window still
			// clamps up to that instead of to zero.
			gls.windowWidth = glConfig.vidWidth;
			gls.windowHeight = glConfig.vidHeight;

			// And everything vk_initialize works out FROM those two numbers,
			// which until now was worked out exactly once and never again.
			//
			// vk_set_render_size decides how big the picture is DRAWN, which is
			// not how big the window is: r_renderScale draws small and blits
			// big, r_ext_supersample draws twice as big and shrinks. It also
			// carries the capture size - what a screenshot is a picture of and
			// how big the capture attachment is made - and the interface's own
			// idea of how wide the screen is. Every one of those was worked out
			// once, in vk_create_window, inside a branch that is true only when
			// the window is being created.
			//
			// That is what the resize lane was catching. The window resized, the
			// swapchain resized, the attachments resized, and the screenshot
			// came back at the launch size, because the number the capture path
			// reads had not moved - and a blit asking for that many pixels out
			// of an attachment that no longer has them is the vkCmdBlitImage
			// complaint the validation layer kept printing.
			//
			// vk_set_blit then puts the target inside the window: vk.blitX0,
			// vk.blitY0, the filter, the flag every viewport calculation reads,
			// and the 2D scale that turns 640x480 interface coordinates into
			// pixels. Quake3e, which this renderer descends from, keeps the
			// window and the render target deliberately separate; we inherited
			// the whole mechanism and then only ever ran it at startup, when the
			// two are equal by construction.
			//
			// The floor under the swapchain extent has to move with the window
			// too, and forgetting it was the rest of what the resize lane
			// caught:
			//
			//   resizing the window to 800 600
			//   vkCreateSwapchainKHR(): imageExtent (1280, 720), outside the
			//   bounds returned by vkGetPhysicalDeviceSurfaceCapabilities():
			//   currentExtent = (800,600)
			//
			// The clamp is there for MINIMISATION - a minimised window reports
			// an extent of zero and a swapchain of zero crashes the driver - so
			// moving the floor rather than removing it keeps what it was for.
			vk_set_render_size();
			vk_set_blit();

			vk_restart_swapchain( __func__ );
			R_Set2DRatio();
		}
	}

	// Multisampling - the TARGETS rung. Costlier than the two above and still
	// nothing like vid_restart.
	//
	// The sample count is baked into every pipeline (rasterizationSamples) and
	// into the attachments the render passes describe, so all three have to be
	// rebuilt - which is exactly what vk_restart_swapchain does and why it
	// exists. The device survives, every texture survives, the interface and the
	// client game are not torn down, and the level is not reloaded.
	//
	// vk_set_multisample first, because the number the pipelines are about to be
	// built with is worked out there - and worked out from what the DEVICE
	// allows, not from what the cvar says. On a device that supports less, those
	// are different numbers.
	// r_ext_alpha_to_coverage rides with it, and that is not a convenience: it
	// can only do anything when there is more than one sample per pixel, so the
	// two are one state and vk_set_multisample works out both. It was latched
	// as well, and read where a pipeline is created - the same place the sample
	// count is read, and the same rung for the same reason.
	if ( r_ext_multisample->modified || r_ext_alpha_to_coverage->modified ) {
		r_ext_multisample->modified = qfalse;
		r_ext_alpha_to_coverage->modified = qfalse;

		vk_set_multisample();
		vk_restart_swapchain( __func__ );
	}

	// Dynamic glow, which is the same rung and finishes it.
	//
	// vk.dglowActive decides whether a whole family of attachments exists - the
	// extract target, its multisample twin and the blur chain - and therefore
	// whether the render passes that name them and the pipelines built against
	// those passes exist. Turning it on with nothing rebuilt is a set of render
	// passes referring to attachments that were never created.
	//
	// r_DynamicGlowWidth and r_DynamicGlowHeight are not here, and that is not
	// an omission: nothing in this renderer reads either of them. The glow
	// targets are sized from gls.captureWidth. They were latched, which charged
	// a video restart for a value that would then be ignored; they are not
	// latched any more. See their registration in tr_init.cpp.
	if ( r_DynamicGlow->modified ) {
		r_DynamicGlow->modified = qfalse;

		vk_set_dynamic_glow();
		vk_restart_swapchain( __func__ );
	}

	// Bloom, which is the same rung again and used to be latched.
	//
	// It cost a vid_restart - the device destroyed and rebuilt, every texture
	// re-uploaded, the interface and the client game torn down and the level
	// reloaded - to switch on a blur chain. What it actually needs is the same
	// three things dynamic glow needs: the attachments, the render passes that
	// name them and the pipelines built against those passes.
	//
	// r_bloom_threshold and r_bloom_intensity go with it. They are read where a
	// pipeline is created - vk_pipelines.cpp bakes them into the extract and
	// blend stages - so they are the same rung and not a cheaper one, and
	// leaving them latched while r_bloom was not would have been the worst of
	// both: two settings for one effect, applying at different moments.
	if ( r_bloom->modified || r_bloom_threshold->modified
		|| r_bloom_intensity->modified ) {
		r_bloom->modified = qfalse;
		r_bloom_threshold->modified = qfalse;
		r_bloom_intensity->modified = qfalse;

		vk_set_bloom();
		vk_restart_swapchain( __func__ );
	}

	// The scene's own attachments, same rung again.
	//
	// r_refraction and r_softParticles were latched; r_liquids never was, and
	// that was the worse of the two states - turning liquids on in a session
	// that started without them gave water with no body, because the copy the
	// liquid shader refracts and measures its thickness against had never been
	// made. All three decide whether an attachment exists, so all three belong
	// here.
	if ( r_refraction->modified || r_softParticles->modified
		|| r_liquids->modified ) {
		r_refraction->modified = qfalse;
		r_softParticles->modified = qfalse;
		r_liquids->modified = qfalse;

		vk_set_scene_features();
		vk_restart_swapchain( __func__ );
	}

	// The shadow map's size, same rung and the smallest one on it.
	//
	// One depth image, the render pass that fills it and the pipelines built
	// against that pass - and it was latched, so moving the shadow resolution
	// used to cost the device, every texture, the interface, the client game
	// and a level reload.
	//
	// vk_set_shadowmap first, and for the same reason vk_set_multisample goes
	// first above: what the player asked for and what the atlas is going to be
	// are different numbers whenever the device's texture ceiling says so, and
	// the number the attachment is about to be created with is worked out
	// there.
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
	//
	// r_renderScale draws the scene at a size of its own and blits it to the
	// window; r_renderWidth and r_renderHeight are that size; r_ext_supersample
	// draws at twice the width and height and shrinks on the blit. All four
	// were latched, and the latch did not work: the block that reads them lives
	// inside "if ( glConfig.vidWidth == 0 )" in vk_create_window, which is true
	// exactly once, when the window is made. vid_restart keeps the window - so
	// the restart these four charged for could not apply them, and the only way
	// to move any of them was to quit the game and start it again.
	//
	// So this is not "a cheaper rung than vid_restart" the way the four above
	// are. It is the first rung these settings have ever had.
	//
	// Same three steps as the resize path, because it is the same question
	// asked from the other side: there the window changed and the render target
	// follows, here the render target changed and the window did not.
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
	//
	// The four above change the shape of the render target or the contents of a
	// texture. r_subdivisions changes neither: it decides how many triangles a
	// curved surface is made of, and that work happens once, while the BSP is
	// being read. So the swapchain, the render passes, the pipelines and every
	// texture are all still correct, and what has to happen is that the world's
	// GEOMETRY is built again.
	//
	// R_ReTessellateWorld does that from control points kept at load for this
	// purpose. The device survives, the textures survive, the interface and the
	// game are not torn down and the level is not reloaded - which is the whole
	// difference between a slider and a black screen with a loading bar.
	//
	// Nothing happens with no map loaded, and that is not a guard against a
	// crash: r_subdivisions genuinely means nothing then, and the next map to
	// load will read the cvar itself.
	if ( r_subdivisions->modified ) {
		r_subdivisions->modified = qfalse;

		if ( tr.world ) {
			R_ReTessellateWorld();
		}
	}

	// THE SAMPLERS RUNG, and it is the cheapest one on this ladder that is not
	// free.
	//
	// Nothing the swapchain owns is rebuilt: not an attachment, not a render
	// pass, not a pipeline, not a texture. What changes is a field in
	// VkSamplerCreateInfo, and the samplers are a cache of at most thirty-two -
	// so the whole of it is vk_destroy_samplers plus one descriptor write per
	// mipmapped image, which is what r_textureMode has done, unlatched, since
	// before this ladder existed.
	//
	// Both cvars were latched anyway, so changing the filtering quality cost
	// the device, every texture, the interface, the client game and a level
	// reload. That is a vid_restart to write one float thirty-two times.
	//
	// vk_texture_mode does the work because it is the same work: the sampler
	// cache is keyed on Vk_Sampler_Def, which carries neither the filter mode
	// nor the anisotropy, so either one changing means the same rebuild. Its
	// early-out now has three terms instead of two.
	if ( r_ext_texture_filter_anisotropic->modified
		|| r_ext_max_anisotropy->modified ) {
		r_ext_texture_filter_anisotropic->modified = qfalse;
		r_ext_max_anisotropy->modified = qfalse;

		vk_set_anisotropy();
		vk_texture_mode( r_textureMode->string, qfalse );
	}

	// The TEXTURES rung, and it is a different KIND of rung from the three
	// above rather than a bigger one.
	//
	// Vertical sync, the window size, the sample count and dynamic glow all
	// change the shape of the render target, so the answer is to rebuild the
	// things built against it. None of these does. They are applied when a
	// texture is UPLOADED - picmip shifts the dimensions, texturebits and the
	// compressed format decide the internal format - and nothing keeps the
	// original bytes afterwards. So the swapchain, the render passes and every pipeline are
	// all still correct, and what has to happen is that the images are read
	// from disk again.
	//
	// R_ReloadImages does that in place: vk_create_image replaces the VkImage
	// behind an existing image_t and rewrites its descriptor, so every shader
	// stage, model and skin that points at it keeps pointing at it. That
	// machinery was built to stop a crash when a cinematic changed size
	// mid-level; this is the same operation a few hundred times over.
	//
	// r_detailtextures is NOT here. It is read by FinishShader when a stage is
	// parsed, not when an image is uploaded, so answering it means re-parsing
	// shaders - a rung of its own, and a bigger one.
	// r_colorMipLevels and r_simpleMipMaps join them, and they belong here for
	// the same reason the rest do: both are read while a texture is being
	// UPLOADED, one tinting each generated mip level and the other choosing the
	// filter the levels are built with, and neither leaves anything behind that
	// could be undone without the file. They were latched, which charged a
	// video restart for a decision that is remade every time an image is read.
	if ( r_picmip->modified || r_texturebits->modified
		|| r_ext_compressed_textures->modified
		|| r_smartpicmip->modified || r_roundImagesDown->modified
		|| r_nomip->modified || r_colorMipLevels->modified
		|| r_simpleMipMaps->modified )
	{
		r_picmip->modified = qfalse;
		r_texturebits->modified = qfalse;
		r_ext_compressed_textures->modified = qfalse;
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
	//
	// The colour depends on three things: that cvar, the map's global fog, and
	// - since the report about a grey sheet between states - whether there is a
	// map at all. The first two change at moments somebody remembered to write
	// down; the third changes when a level is dropped, which happens in a dozen
	// places and through Hunk_Clear in most of them. A value recomputed once a
	// frame cannot go stale in any of them, and what it costs is a compare and
	// a copy of four floats.
	vk_set_clearcolor();
	r_fastsky->modified = qfalse;

	// Surface sprites - grass and foliage - and this block is older than the
	// ladder it now belongs to.
	//
	// It has always emptied the group list when the setting changed, which is
	// the whole of what has to happen: every other read of the cvar is inside a
	// frame. R_AddWorldSurface asks it per surface per frame and the backend
	// asks it before it draws. So the cvar was latched for nothing at all - a
	// video restart charged for a value re-read fifty times a second - and it
	// is not latched any more.
	//
	// And it says so, because there is nothing else to ask. The fixture has no
	// sprite-bearing surface, so the grass being on or off is not in any frame
	// this bench takes; the line is the only thing a lane can hold.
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