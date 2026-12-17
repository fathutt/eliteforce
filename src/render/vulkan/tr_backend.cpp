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
#include "../../core/profile.h"
#include "tr_allocator.h"
#include "tr_WorldEffects.h"
#include "tr_cluster.h"
#include "vk_draw_state.h"
#include "vk_fx.h"
#include <algorithm>

backEndData_t	*backEndData;
backEndState_t	backEnd;

//bool tr_stencilled = false;
//extern qboolean tr_distortionPrePost;
//extern qboolean tr_distortionNegate; 
//extern void RB_CaptureScreenImage(void);
//extern void RB_DistortionFill(void);

#define	MAC_EVENT_PUMP_MSEC		5

#if 0
//used by RF_DISTORTION
static inline bool R_WorldCoordToScreenCoordFloat( vec3_t worldCoord, float *x, float *y )
{
	int	xcenter, ycenter;
	vec3_t	local, transformed;
	vec3_t	vfwd;
	vec3_t	vright;
	vec3_t	vup;
	float xzi;
	float yzi;

	xcenter = glConfig.vidWidth / 2;
	ycenter = glConfig.vidHeight / 2;

	//AngleVectors (tr.refdef.viewangles, vfwd, vright, vup);
	VectorCopy(tr.refdef.viewaxis[0], vfwd);
	VectorCopy(tr.refdef.viewaxis[1], vright);
	VectorCopy(tr.refdef.viewaxis[2], vup);

	VectorSubtract (worldCoord, tr.refdef.vieworg, local);

	transformed[0] = DotProduct(local,vright);
	transformed[1] = DotProduct(local,vup);
	transformed[2] = DotProduct(local,vfwd);

	// Make sure Z is not negative.
	if(transformed[2] < 0.01)
	{
		return false;
	}

	xzi = xcenter / transformed[2] * (90.0/tr.refdef.fov_x);
	yzi = ycenter / transformed[2] * (90.0/tr.refdef.fov_y);

	*x = xcenter + xzi * transformed[0];
	*y = ycenter - yzi * transformed[1];

	return true;
}

//used by RF_DISTORTION
static inline bool R_WorldCoordToScreenCoord( vec3_t worldCoord, int *x, int *y )
{
	float	xF, yF;
	bool retVal = R_WorldCoordToScreenCoordFloat( worldCoord, &xF, &yF );
	*x = (int)xF;
	*y = (int)yF;
	return retVal;
}

//number of possible surfs we can postrender.
//note that postrenders lack much of the optimization that the standard sort-render crap does,
//so it's slower.
#define MAX_POST_RENDERS	128

typedef struct postRender_s {
	int			fogNum;
	int			entNum;
	int			dlighted;
	int			depthRange;
	drawSurf_t	*drawSurf;
	shader_t	*shader;
	qboolean	eValid;
} postRender_t;

static postRender_t g_postRenders[MAX_POST_RENDERS];
static int g_numPostRenders = 0;
#endif

/*
================
RB_Hyperspace

A player has predicted a teleport, but hasn't arrived yet
================
*/
static void RB_Hyperspace(void) {
	color4ub_t c;

	if ( !backEnd.isHyperspace ) {
		// do initialization shit
	}

	if ( tess.shader != tr.whiteShader ) {
		RB_EndSurface();
		vk_set_2d();
		RB_BeginSurface( tr.whiteShader, 0, 0 );
	}

#ifdef USE_VBO
	VBO_UnBind();
#endif

	vk_set_2d();

	c[0] = c[1] = c[2] = ( backEnd.refdef.time & 255 );
	c[3] = 255;

	RB_AddQuadStamp2( backEnd.refdef.x, backEnd.refdef.y, backEnd.refdef.width, backEnd.refdef.height,
		0.0, 0.0, 0.0, 0.0, c );

	RB_EndSurface();

	tess.numIndexes = 0;
	tess.numVertexes = 0;

	backEnd.isHyperspace = qtrue;
}

void RB_ShadowMapFill( void );

/*
=================
RB_BeginDrawingView

Any mirrored or portaled views have already been drawn, so prepare
to actually render the visible surfaces for this view
=================
*/
static void RB_BeginDrawingView( void ) {

	// sync with gl if needed
	if ( r_finish->integer == 1 && !glState.finishCalled ) {
		vk_queue_wait_idle();

		glState.finishCalled = qtrue;
	} else if ( r_finish->integer == 0 ) {
		glState.finishCalled = qtrue;
	}

	// we will need to change the projection matrix before drawing
	// 2D images again
	backEnd.projection2D = qfalse;

	// force depth range and viewport/scissor updates
	vk.cmd->depth_range = DEPTH_RANGE_COUNT;

	// ensures that depth writes are enabled for the depth clear
	//vk_clear_depthstencil_attachments(r_shadows->integer == 2 ? qtrue : qfalse);
	vk_clear_depthstencil_attachments(qtrue);

	if ( backEnd.refdef.rdflags & RDF_HYPERSPACE ) {
		RB_Hyperspace();

		backEnd.projection2D = qfalse;

		// force depth range and viewport/scissor updates
		vk.cmd->depth_range = DEPTH_RANGE_COUNT;
	} else {
		backEnd.isHyperspace = qfalse;
	}

	glState.faceCulling = -1;		// force face culling to set next time

	// we will only draw a sun if there was sky rendered in this view
	backEnd.skyRenderedThisView = qfalse;
	backEnd.skyDrawCount = 0;

	// The depth of this view has not been resolved yet, and the texture still
	// holds the previous one.
	backEnd.softParticlesReady = qfalse;
	backEnd.aoReady = qfalse;
	backEnd.needSceneColor = qfalse;
	backEnd.sceneColorReady = qfalse;
}

static void RB_PrepareForEntity( int entityNum, float originalTime )
{
	Vk_Depth_Range depthRange = DEPTH_RANGE_NORMAL;

	if ( entityNum != REFENTITYNUM_WORLD )
	{
		backEnd.currentEntity = &backEnd.refdef.entities[entityNum];
		backEnd.refdef.floatTime = originalTime - backEnd.currentEntity->e.shaderTime;

		// set up the transformation matrix
		R_RotateForEntity(backEnd.currentEntity, &backEnd.viewParms, &backEnd.ori );
				
		// No depth at all, very rare but some things for seeing through walls
		if ( backEnd.currentEntity->e.renderfx & RF_NODEPTH )
			depthRange = DEPTH_RANGE_ZERO;
					
		// hack the depth range to prevent view model from poking into walls
		if (backEnd.currentEntity->e.renderfx & RF_DEPTHHACK)
			depthRange = DEPTH_RANGE_WEAPON;
	}
	else
	{
		backEnd.currentEntity = &tr.worldEntity;
		backEnd.refdef.floatTime = originalTime;

		backEnd.ori  = backEnd.viewParms.world;
	}

	// we have to reset the shaderTime as well otherwise image animations on
	// the world (like water) continue with the wrong frame
	tess.shaderTime = backEnd.refdef.floatTime - tess.shader->timeOffset;
	
	vk_set_depthrange( depthRange );
}


// Defined below, next to the pass machinery it belongs to. Needed here because
// the surface loop has to flush what it has accumulated before the depth
// resolve ends the render pass out from under it.
static void RB_DrawItems( int numDrawItems, const DrawItem *drawItems );


/*
=================
RB_EndOpaqueSurfaces

The break between the surfaces that write depth and the surfaces that only read
it, and everything that has to happen exactly once there.

CALLED FROM TWO PLACES, and the second is the whole reason it is a function. It
used to be a block inside the surface loop, fired by a surface whose sort
crosses SOFT_PARTICLE_INSERT_POINT - so in a view with nothing transparent in it
the break never happened at all. That was invisible while the only thing on this
side of it was a copy for soft particles and liquids, because a view with no
transparent surface has no soft particle and no liquid either. Ambient occlusion
is not like that: it is wanted on every view, and a room with no glass in it is
still a room with corners.

So the loop calls it at the transition and the end of the list calls it if the
transition never came; the flag makes the second call a no-op when the first one
happened.
=================
*/
static void RB_EndOpaqueSurfaces( void )
{
	if ( backEnd.softParticlesReady ) {
		return;
	}

	// Once per view, and only in the main pass: the refraction and glow sweeps
	// walk the same list again, and ending a render pass in the middle of
	// either would end one they own.
	if ( vk.renderPassIndex != RENDER_PASS_MAIN || backEnd.refractionFill
		|| backEnd.depthPrepass ) {
		return;
	}

	if ( !vk.sceneDepthActive ) {
		return;
	}

	// The draw items accumulated so far have to reach the command buffer BEFORE
	// the render pass they belong to is ended.
	//
	// This is the part that is easy to get wrong: the surface loop does not
	// record anything as it goes. It fills a Pass with draw items and
	// RB_SubmitRenderPass walks them at the very end, so ending a render pass
	// from inside the loop ends one that nothing has been drawn into yet. The
	// resolve then read an empty depth buffer, every fade came out at one, and
	// the result was pixel-for-pixel the picture with the feature turned off.
	if ( backEndData->currentPass ) {
		RB_DrawItems( backEndData->currentPass->numDrawItems,
			backEndData->currentPass->drawItems );

		backEndData->currentPass->numDrawItems = 0;
	}

	vk_depth_resolve();

	// FX-12: AO now runs in RB_DepthPrepass before the main opaque pass so
	// gen_frag.tmpl can apply it to ambient/IBL only rather than multiplying
	// the entire HDR frame via aoapply.frag.

	backEnd.softParticlesReady = qtrue;
}

// Whether a surface belongs to the refraction sweep rather than the main one:
// its material says so, or its entity does (RF_DISTORTION - the force push and
// pull dome, the personal shield). Nothing does with refraction off. Asked of
// the entity the surface belongs to, which RB_PrepareForEntity has made
// current by the time either path below asks.
static qboolean RB_IsDistortion( const shader_t *shader )
{
	return (qboolean)( vk.refractionActive
		&& ( shader->useDistortion == qtrue
			|| ( backEnd.currentEntity && ( backEnd.currentEntity->e.renderfx & RF_DISTORTION ) ) ) );
}

static void RB_SubmitDrawSurfs( drawSurf_t *drawSurfs, int numDrawSurfs, float originalTime ) 
{
	uint32_t		i; 
	drawSurf_t		*drawSurf;	
	shader_t *shader;
	int entityNum, fogNum, cubemapIndex, reType;

	shader_t	*oldShader = nullptr;
	int			oldEntityNum = -1;
	uint32_t	oldSort = MAX_UINT;
	float		oldShaderSort = -1;
	int			oldFogNum = -1;
	int			oldReType = -1;
	int			oldCubemapIndex = -1;

	qboolean	push_constant;

	for ( i = 0, drawSurf = drawSurfs; i < numDrawSurfs; i++, drawSurf++ )
	{
		R_DecomposeSort( drawSurf->sort, &entityNum, &shader, &cubemapIndex );
		fogNum = drawSurf->fogIndex;

		if ( vk.renderPassIndex == RENDER_PASS_SCREENMAP && entityNum != REFENTITYNUM_WORLD && backEnd.refdef.entities[entityNum].e.renderfx & RF_DEPTHHACK )
			continue;

		if (shader == oldShader &&
			fogNum == oldFogNum &&
			cubemapIndex == oldCubemapIndex &&
			entityNum == oldEntityNum && 
			backEnd.refractionFill == RB_IsDistortion( shader ) )
		{
			// fast path, same as previous sort
			//
			// Asked the same question as the slow path below, entity included.
			// It used to look at the shader alone, so the second and later
			// surfaces of an RF_DISTORTION entity with an ordinary material -
			// the personal shield - took this path in the MAIN sweep, which the
			// first of them had been turned away from. They drew there with the
			// refraction pipeline, sampling vk.refraction_extract_image before
			// this frame had extracted anything: last frame's picture, and
			// since RG-04 wanted to share that memory, another island's.
			rb_surfaceTable[*drawSurf->surface](drawSurf->surface);
			continue;
		}
		//oldSort = drawSurf->sort;

		//
		// change the tess parameters if needed
		// a "entityMergable" shader is a shader that can have surfaces from seperate
		// entities merged into a single batch, like smoke and blood puff sprites
		
		push_constant = qfalse;
		reType = (entityNum == REFENTITYNUM_WORLD) ? -1 : backEnd.refdef.entities[entityNum].e.reType;
		//if (((oldSort ^ drawSurf->sort) & ~QSORT_REFENTITYNUM_MASK) || !shader->entityMergable) {
		if (shader != oldShader ||
			fogNum != oldFogNum ||
			cubemapIndex != oldCubemapIndex 
			|| ( entityNum != oldEntityNum && ( !tess.entityMergable || reType != oldReType ) ) )
		{		
			//if ( oldShader != NULL )
				RB_EndSurface();

			// The scene depth is resolved here, on the way from the surfaces
			// that write depth to the surfaces that only read it. Everything
			// above SOFT_PARTICLE_INSERT_POINT is opaque, alpha-tested, or a
			// decal on something that is; everything from it on is transparent
			// and wants to know what is behind it.
			//
			// Once per view, and only in the main pass: the refraction and glow
			// sweeps walk the same list again, and resolving depth in the
			// middle of either would end a render pass they own.
			if ( vk.sceneDepthActive && !backEnd.softParticlesReady
				&& vk.renderPassIndex == RENDER_PASS_MAIN
				&& !backEnd.refractionFill && !backEnd.depthPrepass
				&& oldShaderSort < SOFT_PARTICLE_INSERT_POINT
				&& shader->sort >= SOFT_PARTICLE_INSERT_POINT )
			{
				// Does anything still to come want the colour of the scene as
				// well? A liquid surface refracts what is behind it, and the
				// list is sorted, so the question is answerable here by looking
				// at the rest of it - which is cheaper than copying a screen on
				// every frame of every map that has no water in it.
				backEnd.needSceneColor = qfalse;

				if ( r_liquids->integer ) {
					int		 j;
					shader_t *s;

					for ( j = i; j < numDrawSurfs; j++ ) {
						int e, c;

						R_DecomposeSort( drawSurfs[j].sort, &e, &s, &c );

						if ( s->liquidType != LIQUID_NONE ) {
							backEnd.needSceneColor = qtrue;
							break;
						}
					}
				}

				// The draw items accumulated so far have to reach the command
				// buffer BEFORE the render pass they belong to is ended.
				//
				// This is the part that is easy to get wrong, and I did: the
				// surface loop does not record anything as it goes. It fills a
				// Pass with draw items and RB_SubmitRenderPass walks them at the
				// very end, so ending a render pass from inside the loop ends
				// one that nothing has been drawn into yet. The resolve then
				// read an empty depth buffer, every fade came out at one, and
				// the result was pixel-for-pixel the picture with the feature
				// turned off.
				RB_EndOpaqueSurfaces();

				oldEntityNum = -1; // force matrix setup
			}

			oldShaderSort = shader->sort;

			RB_BeginSurface( shader, fogNum, cubemapIndex );
			oldShader = shader;
			oldFogNum = fogNum;
			oldReType = reType;
			oldCubemapIndex = cubemapIndex;

			push_constant = qtrue;
		}

		//oldSort = drawSurf->sort;

		//
		// change the modelview matrix if needed
		//
		if ( entityNum != oldEntityNum )
		{
			RB_PrepareForEntity( entityNum, originalTime );

			if ( push_constant ) {
				Com_Memcpy(vk_world.modelview_transform, backEnd.ori.modelViewMatrix, 64);
				vk_update_mvp(NULL);
			}

			oldEntityNum = entityNum;
		}

		// A refracting surface is one the refraction pass will draw - and there
		// is no refraction pass when refraction is off.
		//
		// Without the guard the two halves of this disagree: the surface is
		// still classified as refracting, so it is skipped here, and then the
		// pass that was supposed to draw it never runs. It is not drawn wrongly,
		// it is not drawn AT ALL, and nothing says so. Everything the client
		// marks with RF_DISTORTION vanishes at r_refraction 0 - the force push
		// and pull dome in both games, and now the personal shield.
		//
		// With refraction off they are ordinary surfaces and draw with whatever
		// material they carry, which is what the flag meant before there was a
		// screen-space pass to send it to.
		const qboolean isDistortionShader = RB_IsDistortion( shader );

		if ( backEnd.refractionFill != isDistortionShader ) {
			if ( vk.refractionActive && vk.renderPassIndex != RENDER_PASS_REFRACTION && !backEnd.hasRefractionSurfaces )
				backEnd.hasRefractionSurfaces = qtrue;

			// skip refracted surfaces in main pass, 
			// and non-refracted surfaces in refraction pass 
			continue;	
		}

		// add the triangles for this surface
		rb_surfaceTable[*drawSurf->surface]( drawSurf->surface );
	}

	// draw the contents of the last shader batch
	if ( oldShader != NULL )
		RB_EndSurface();

	// AND THE BREAK, IF IT NEVER CAME. See RB_EndOpaqueSurfaces: the loop fires
	// it on the first transparent surface, and a view with none never reaches
	// that line. Occlusion is wanted on every view.
	RB_EndOpaqueSurfaces();

	// FX-17: draw Vulkan SSBO-instanced FX billboards & ribbons once opaque depth
	// is resolved (scene_depth_texture ready for soft particles).
	RB_DrawFxInstancedBatches();
}

static void vk_update_camera_constants( const trRefdef_t *refdef, const viewParms_t *viewParms ) 
{
	// set
	vkUniformCamera_t uniform = {};

	Com_Memcpy( uniform.viewOrigin, refdef->vieworg, sizeof( vec3_t) );
	uniform.viewOrigin[3] = refdef->floatTime;

	// The world's own view-projection, built exactly the way get_mvp_transform
	// builds a draw's - the same projection matrix with the same row five
	// negated, against the WORLD modelview rather than whatever entity is
	// current. Vulkan's clip space has y downwards where the projection this
	// engine inherited assumes it upwards, and that negation is the whole of the
	// difference; getting it wrong puts a reflection on the wrong side of the
	// screen, which is the kind of thing that looks almost right.
	{
		const float *p = viewParms->projectionMatrix;
		float proj[16];

		Com_Memcpy( proj, p, sizeof( proj ) );
		proj[5] = -p[5];

		myGlMultMatrix( viewParms->world.modelViewMatrix, proj,
			uniform.worldViewProjection );
	}

	vk.cmd->camera_ubo_offset = vk_append_uniform( &uniform, sizeof(uniform), vk.uniform_camera_item_size );
}

// ONE VIEW BUILDS ITS CLUSTER GRID ONCE, NOT TWICE.
//
// The light block is written twice per view - before the shadow atlas is filled
// and again after, because the fill is what decides which slot each light went
// to - and the grid was built on both. Nothing the grid depends on changes
// between the two: the same lights, the same view, the same near and far.
//
// MEASURED, 16x9x16 clusters, two cores:
//
//     32 lights   2.079 ms per build   73728 sphere tests
//     16 lights   1.157               36864
//      8 lights   0.621               18432
//      1 light    0.255                2304
//
// The floor is ClusterCorners, which walks the clusters whatever the light
// count is - so a room with one lamp paid a quarter of a millisecond twice.
// At the full count that is two milliseconds of the 16.7 a frame has at sixty.
//
// PBR-59 / CLF-01: telemetry from the most recent clustered light grid build.
static struct {
	int			active;
	uint32_t	lights;
	uint32_t	nonEmptyClusters;
	uint32_t	totalClusters;
	uint32_t	wordsPerCluster;
} s_clusterStats = { 0, 0, 0, CLUSTER_COUNT, CLUSTER_MASK_WORDS };

void R_ClusterStats_f( void ) {
	CL_RefPrintf( PRINT_ALL,
		"DF3_CLUSTER_STATS: active=%d lights=%u nonempty=%u total=%u words=%u\n",
		s_clusterStats.active,
		s_clusterStats.lights,
		s_clusterStats.nonEmptyClusters,
		s_clusterStats.totalClusters,
		s_clusterStats.wordsPerCluster );
}

static void vk_update_light_constants( const trRefdef_t *refdef, const viewParms_t *viewParms ) {
#ifdef VK_DLIGHT_GPU
	static_assert( sizeof( vkUniformLightEntry_t ) == 48,
		"vkUniformLightEntry_t must match std430 (vec4 + vec3+float + vec4 = 48 B)" );
	static_assert( offsetof( vkUniformLight_t, light ) == 400,
		"vkUniformLight_t header size changed; verify std430 layout in global.h" );
	static_assert( offsetof( vkUniformLight_t, clusterMask ) == 400 + CLUSTER_MAX_LIGHTS_MASK * 48,
		"vkUniformLight_t clusterMask offset must match std430 layout" );

	uint32_t ssbo_offset = 0u;
	vkUniformLight_t *dst = (vkUniformLight_t *)vk_reserve_light_ssbo( &ssbo_offset );
	vk.cmd->light_ubo_offset = ssbo_offset;
	if ( !dst ) {
		return;
	}

	// Zero header only (400 B); light entries [0..n-1] and clusterMask (when active)
	// are written directly into mapped ring memory below.
	Com_Memset( dst, 0, offsetof( vkUniformLight_t, light ) );

	dst->dlight[0] = (float)r_dlightFalloff->integer;

	// PBR-48: DF3 HDR baked lighting (bakerVersion >= 1) already carries the
	// unclipped sun in lightmaps and lightgrid (matches tr_light.cpp); adding
	// the runtime sun again double-counts it (~2.55x) on PBR surfaces.
	if ( r_sunLightWorld->value > 0.0f && tr.world != NULL
		&& tr.world->dflBakerVersion < 1u
		&& ( tr.sunLight[0] != 0.0f || tr.sunLight[1] != 0.0f || tr.sunLight[2] != 0.0f ) )
	{
		const float scale = r_sunLightWorld->value * ( 1.0f / 255.0f );

		VectorCopy( tr.sunDirection, dst->sunDirection );
		dst->sunDirection[3] = 1.0f;

		dst->sunColor[0] = tr.sunLight[0] * scale;
		dst->sunColor[1] = tr.sunLight[1] * scale;
		dst->sunColor[2] = tr.sunLight[2] * scale;
	}

	if ( vk.shadowMap.sunSlot >= 0 && backEnd.sunCascadeCount > 0 )
	{
		int c;

		dst->sunShadow[0] = (float)( vk.shadowMap.sunSlot * SHADOW_FACE_COUNT ) + 1.0f;
		dst->sunShadow[1] = (float)backEnd.sunCascadeCount;

		for ( c = 0; c < backEnd.sunCascadeCount && c < MAX_SUN_CASCADES; c++ ) {
			const float *p = backEnd.viewParms.sunCascadeProj[c];
			float proj[16];

			Com_Memcpy( proj, p, sizeof( proj ) );
			proj[5] = -p[5];

			myGlMultMatrix( backEnd.viewParms.sunCascadeView[c], proj,
				dst->sunCascade[c] );

			dst->sunCascadeBias[c] = ( backEnd.viewParms.sunCascadeDepth[c] > 0.0f )
				? r_shadowMapBias->value / backEnd.viewParms.sunCascadeDepth[c]
				: 0.0f;
		}
	}

	const uint32_t n = MIN( (uint32_t)refdef->num_dlights, (uint32_t)MAX_DLIGHTS );
	dst->num_lights = n;

	if ( vk.shadowMapActive && r_shadowMap->integer && vk.shadowMap.width > 0 ) {
		dst->shadowAtlas[0] = 1.0f / (float)vk.shadowMap.width;
		dst->shadowAtlas[1] = 1.0f / (float)vk.shadowMap.height;
		dst->shadowAtlas[2] = r_shadowMapPCF->value;
		dst->shadowAtlas[3] = ( vk.shadowMap.rows > 0 )
			? 1.0f / (float)vk.shadowMap.rows : 0.0f;

		dst->shadowOffset[0] = r_shadowMapNormalOffset->value;
	}

	for ( uint32_t i = 0; i < n; i++ )
	{
		const dlight_t *light = refdef->dlights + i;

		VectorCopy( light->origin, dst->light[i].origin );
		dst->light[i].origin[3] = 0.0f;
		VectorCopy( light->color, dst->light[i].color );
		dst->light[i].radius = light->radius;

		dst->light[i].shadow[0] = 0.0f;
		dst->light[i].shadow[1] = 0.0f;
		dst->light[i].shadow[2] = 0.0f;
		dst->light[i].shadow[3] = 0.0f;

		if ( light->shadowSlot >= 0 && light->shadowSlot < backEnd.shadowSlotCount ) {
			dst->light[i].shadow[0] = (float)( light->shadowSlot + 1 );
			dst->light[i].shadow[1] = SHADOW_MAP_ZNEAR;
			dst->light[i].shadow[2] = backEnd.shadowSlotFar[light->shadowSlot];
			dst->light[i].shadow[3] = r_shadowMapBias->value;
		}
	}

	s_clusterStats.active = 0;
	s_clusterStats.lights = n;
	s_clusterStats.nonEmptyClusters = 0;
	s_clusterStats.totalClusters = CLUSTER_COUNT;
	s_clusterStats.wordsPerCluster = CLUSTER_MASK_WORDS;

	if ( r_clusteredLights->integer && viewParms != NULL
		&& viewParms->zFar > 0.0f && n > 0 )
	{
		const float zNear = ( viewParms->zNear > 0.0f )
			? viewParms->zNear : r_znear->value;

		if ( viewParms->zFar > zNear ) {
			clusterLight_t lights[MAX_DLIGHTS];

			for ( uint32_t k = 0; k < n; k++ ) {
				vec3_t temp;

				VectorSubtract( refdef->dlights[k].origin,
					viewParms->ori.origin, temp );

				lights[k].origin[0] = DotProduct( temp, viewParms->ori.axis[0] );
				lights[k].origin[1] = DotProduct( temp, viewParms->ori.axis[1] );
				lights[k].origin[2] = DotProduct( temp, viewParms->ori.axis[2] );
				lights[k].radius = refdef->dlights[k].radius;
			}

			ClusterAssignMaskWords( lights, (int)n,
				CLUSTER_TILES_X, CLUSTER_TILES_Y, CLUSTER_SLICES,
				zNear, viewParms->zFar,
				tanf( DEG2RAD( viewParms->fovX ) * 0.5f ),
				tanf( DEG2RAD( viewParms->fovY ) * 0.5f ),
				CLUSTER_MASK_WORDS, dst->clusterMask );

			dst->cluster[0] = zNear;
			dst->cluster[1] = viewParms->zFar;

			const uint32_t activeWords = ( n + 31u ) >> 5;
			uint32_t nonEmpty = 0u;
			for ( uint32_t c = 0; c < CLUSTER_COUNT; c++ ) {
				uint32_t any = 0u;
				const unsigned int *slot = dst->clusterMask + c * CLUSTER_MASK_WORDS;
				for ( uint32_t w = 0; w < activeWords; w++ ) {
					any |= slot[w];
				}
				if ( any != 0u ) {
					nonEmpty++;
				}
			}
			s_clusterStats.active = 1;
			s_clusterStats.nonEmptyClusters = nonEmpty;
		}
	}
#else
	vkUniformLight_t uniform = {};
	uniform.item[0] = 0.0f;
	uniform.item[1] = 1.0f;
	uniform.item[2] = 2.0f;
	uniform.item[3] = 3.0f;

	vk.cmd->light_ubo_offset = vk_append_uniform( &uniform, sizeof(uniform), vk.uniform_light_item_size );
#endif
}

static void vk_update_entity_light_constants( vkUniformEntity_t &uniform, const trRefEntity_t *refEntity ) 
{
	static const float normalizeFactor = 1.0f / 255.0f;

	VectorScale(refEntity->ambientLight, normalizeFactor, uniform.ambientLight);
	VectorScale(refEntity->directedLight, normalizeFactor, uniform.directedLight);
	VectorCopy(refEntity->lightDir, uniform.localLightOrigin);

	uniform.localLightOrigin[3] = 0.0f;
}

static void vk_update_entity_matrix_constants( vkUniformEntity_t &uniform, const trRefEntity_t *refEntity ) 
{
	orientationr_t ori;

	// backend ref cant be right
	/*if ( refEntity == &tr.worldEntity ) {
		ori = backEnd.viewParms.world;
		Matrix16Identity( uniform.modelMatrix );
	}else{
		R_RotateForEntity( refEntity, &backEnd.viewParms, &ori );
		Matrix16Copy( ori.modelMatrix, uniform.modelMatrix );
	}*/

	R_RotateForEntity(refEntity, &backEnd.viewParms, &ori);
	Matrix16Copy(ori.modelMatrix, uniform.modelMatrix);
	VectorCopy(ori.viewOrigin, uniform.localViewOrigin);

	Com_Memcpy( &uniform.localViewOrigin, ori.viewOrigin, sizeof( vec3_t) );
	uniform.localViewOrigin[3] = 0.0f;
}

static void vk_update_entity_constants( const trRefdef_t *refdef ) {
	uint32_t i;
	Com_Memset( vk.cmd->entity_ubo_offset, 0, sizeof(vk.cmd->entity_ubo_offset) );

	for ( i = 0; i < refdef->num_entities; i++ ) {
		trRefEntity_t *ent = &refdef->entities[i];

		R_SetupEntityLighting( refdef, ent );

		vkUniformEntity_t uniform = {};
		vk_update_entity_light_constants( uniform, ent );
		vk_update_entity_matrix_constants( uniform, ent );

		vk.cmd->entity_ubo_offset[i] = vk_append_uniform( &uniform, sizeof(uniform), vk.uniform_entity_item_size );
	}

	const trRefEntity_t *ent = &tr.worldEntity;
	vkUniformEntity_t uniform = {};
	vk_update_entity_light_constants( uniform, ent );
	vk_update_entity_matrix_constants( uniform, ent );

	vk.cmd->entity_ubo_offset[REFENTITYNUM_WORLD] = vk_append_uniform( &uniform, sizeof(uniform), vk.uniform_entity_item_size );
}

static void vk_update_fog_constants(const trRefdef_t* refdef)
{
	uint32_t i;
	size_t size;
	vkUniformFog_t uniform = {};

	uniform.num_fogs = tr.world ? ( tr.world->numfogs - 1 ) : 0;

	// Where the light volume is, for the fog march. Step count zero is how the
	// shader is told there is nothing to march through - a map with no light
	// grid, or the cvar turned off - and it takes the ordinary path then.
	if ( tr.lightGridImage != NULL && r_volumetricFog->integer ) {
		VectorCopy( tr.lightGridImageOrigin, uniform.lightGridOrigin );
		VectorCopy( tr.lightGridImageScale, uniform.lightGridScale );
		uniform.lightGridOrigin[3] = r_volumetricFogScale->value;
		uniform.lightGridScale[3] = (float)r_volumetricFogSamples->integer;
	}

	// Three vec4s of header now, not one: the count and the two rows that place
	// the light volume. Only this many bytes are uploaded, so a field added
	// above the fog array and not counted here arrives as whatever the last
	// caller left behind.
	size = sizeof(vec4_t) * 3;

	for ( i = 0; i < MIN(uniform.num_fogs, 16); ++i )
	{
		const fog_t *fog = tr.world->fogs + i + 1;
		vkUniformFogEntry_t *fogData = uniform.fogs + i;

		VectorCopy4( fog->surface, fogData->plane );
		VectorCopy4( fog->color, fogData->color );
		fogData->depthToOpaque = sqrtf(-logf(1.0f / 255.0f)) / fog->parms.depthForOpaque;
		fogData->hasPlane = fog->hasSurface;
	}

	size += (i * sizeof(vkUniformFogEntry_t));

	vk.cmd->fogs_ubo_offset = vk_append_uniform( &uniform, size, vk.uniform_fogs_item_size );
}

static void RB_UpdateUniformConstants( const trRefdef_t *refdef, const viewParms_t *viewParms ) 
{
	vk_update_camera_constants( refdef, viewParms );
	// Light SSBO is populated once per view right after RB_ShadowMapFill so shadow
	// slots are final; keep offset at 0 (valid aligned base) during depth/shadow fill.
	vk.cmd->light_ubo_offset = 0u;
	vk_update_entity_constants( refdef );
	vk_update_fog_constants( refdef );
}

void RB_BindDescriptorSets( const DrawItem& drawItem ) 
{
	uint32_t offsets[VK_DESC_UNIFORM_COUNT + 1], offset_count;
	uint32_t start, count;

	// An item that marked no descriptor sets binds none, and that is worth
	// saying out loud rather than returning from quietly.
	//
	// A DrawItem records the range of sets that were MARKED since the previous
	// item, not the ones that are current, and vk_update_descriptor only marks
	// a set when it CHANGES. So an item whose textures happen to match the
	// previous item's marks nothing and inherits nothing - because the items
	// are replayed later, and RB_BindDescriptorSets binding nothing means the
	// pipeline runs against whatever the last vkCmdBindDescriptorSets left, or
	// against nothing at all when the renderer has just been rebuilt.
	//
	// This is what the vid_restart crash was. Both sky items were the only ones
	// in the renderer that did not ask for their uniform set, so they recorded
	// an empty range - twenty draws a run, in ordinary runs too. They got away
	// with it because the cubemap sky pipeline does not exist in the ordinary
	// case and the draw is skipped; a renderer rebuilt by vid_restart has it,
	// and then the draw goes out with set zero unbound. The validation layer:
	// VUID-vkCmdDrawIndexed-None-08600, "uses set #0 but that set is not
	// bound". Lavapipe answers that with a segmentation fault in a rasteriser
	// thread, main thread in vk_present_frame.
	//
	// Once per run, at ordinary print level and not behind a developer flag,
	// because a diagnostic nobody turns on is not a diagnostic - this project
	// has paid for that lesson twice. It fires zero times today: the fog item
	// is the only other one that does not reset its uniform set and it always
	// marks its own texture. If it ever fires, the identifier names the caller.
	const VkPipelineLayout bind_layout = vk_pipeline_layout( drawItem.pipeline );
	const uint32_t desc_count = ( bind_layout == vk.pipeline_layout_surface_sprite )
		? 4u
		: (uint32_t)vk.descriptorSetCount;
	const bool layout_changed = ( vk.cmd->bound_layout != bind_layout );

	uint64_t item_handles[DF3_DRAW_DESC_MAX_SETS] = {};
	uint64_t bound_handles[DF3_DRAW_DESC_MAX_SETS] = {};
	for ( uint32_t s = 0; s < desc_count && s < VK_DESC_COUNT && s < DF3_DRAW_DESC_MAX_SETS; ++s ) {
		item_handles[s] = (uint64_t)drawItem.descriptor_set.current[s];
		bound_handles[s] = (uint64_t)vk.cmd->bound_descriptor_sets[s];
	}

	const df3_desc_bind_plan_t plan = DF3_PlanDescriptorBind(
		drawItem.descriptor_set.start,
		drawItem.descriptor_set.end,
		desc_count,
		layout_changed,
		item_handles,
		bound_handles,
		true,
		true );

	if ( !plan.should_bind ) {
		if ( drawItem.descriptor_set.start == ~0U && vk.cmd->bound_layout == VK_NULL_HANDLE ) {
			static qboolean said = qfalse;
			if ( !said ) {
				said = qtrue;
				CL_RefPrintf( PRINT_WARNING, "WARNING: draw item %d bound no descriptor "
					"sets; it will run against whatever was bound last, or against "
					"nothing after a renderer restart\n", drawItem.identifier );
			}
		}
		return;
	}

	start = plan.start;
	count = plan.count;

	VkDescriptorSet bind_sets[DF3_DRAW_DESC_MAX_SETS];
	for ( uint32_t s = 0; s < count; ++s ) {
		const uint32_t slot = start + s;
		VkDescriptorSet ds = drawItem.descriptor_set.current[slot];
		if ( ds == VK_NULL_HANDLE ) {
			ds = ( slot == VK_DESC_UNIFORM )
				? vk.cmd->uniform_descriptor
				: ( tr.whiteImage ? tr.whiteImage->descriptor_set : VK_NULL_HANDLE );
		}
		bind_sets[s] = ds;
	}

	offset_count = 0;
	if ( start == VK_DESC_UNIFORM ) { // uniform offset or storage offset
		const uint32_t cap = (uint32_t)vk.geometry_buffer_size;
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( drawItem.descriptor_set.offset[VK_DESC_UNIFORM_MAIN_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( drawItem.descriptor_set.offset[VK_DESC_UNIFORM_CAMERA_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( drawItem.descriptor_set.offset[VK_DESC_UNIFORM_LIGHT_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( drawItem.descriptor_set.offset[VK_DESC_UNIFORM_ENTITY_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( drawItem.descriptor_set.offset[VK_DESC_UNIFORM_BONES_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( drawItem.descriptor_set.offset[VK_DESC_UNIFORM_FOGS_BINDING], cap );
		offsets[offset_count++] = DF3_SanitizeDynamicOffset( drawItem.descriptor_set.offset[VK_DESC_UNIFORM_GLOBAL_BINDING], cap );

		if ( bind_layout == vk.pipeline_layout_surface_sprite ) {
			offsets[offset_count] = drawItem.descriptor_set.offset[offset_count];
			offset_count++;
		}
	}

	vkCmdBindDescriptorSets( vk.cmd->command_buffer, VK_PIPELINE_BIND_POINT_GRAPHICS,
		bind_layout, start, count, bind_sets, offset_count, offsets );

	if ( layout_changed ) {
		vk.cmd->bound_layout = bind_layout;
		Com_Memset( vk.cmd->bound_descriptor_sets, 0, sizeof( vk.cmd->bound_descriptor_sets ) );
	}
	for ( uint32_t s = 0; s < count; ++s ) {
		const uint32_t slot = start + s;
		if ( slot < VK_DESC_COUNT ) {
			vk.cmd->bound_descriptor_sets[slot] = bind_sets[s];
		}
	}

#ifdef USE_VK_PBR
	// And set five, which is pushed rather than bound and which this function
	// did not push for eleven months.
	//
	// A pipeline built with normal mapping statically uses it. Nothing bound it
	// here, so on lavapipe a rasteriser worker read an unbound descriptor and
	// took the process with it - main thread in vk_present_frame, which is the
	// same signature as the vid_restart crash. The validation layer says it in
	// one line: VUID-vkCmdDrawIndexedIndirect-None-08600, "statically uses
	// descriptor set (index #5) which is not compatible".
	//
	// It survived because nothing on this bench had a normal map. The fixture's
	// own model has none, so the permutation that reads set five was never
	// generated here; it took a retail model with normalMap and rmoMap in its
	// material to produce one. Every other lane was measuring a renderer whose
	// physically-based path never ran a single draw.
	if ( drawItem.pbr_used ) {
		vk_push_pbr_descriptor( bind_layout,
			drawItem.pbr_source, drawItem.pbr_raw, drawItem.pbr_raw_set );
	}
#endif
}

static Pass *RB_CreatePass( Allocator& allocator, int capacity )
{
	Pass *pass = df3Alloc<Pass>( *backEndData->perFrameMemory );
	*pass = {};
	pass->maxDrawItems = capacity;
	pass->drawItems = df3AllocArray<DrawItem>( allocator, pass->maxDrawItems );
	return pass;
}

static void RB_DrawItems( int numDrawItems, const DrawItem *drawItems ) 
{
	uint32_t i;
	VkViewport viewport;
	VkRect2D scissor_rect;

	// FND-74: if the per-frame uniform/geometry ring overflowed and requested
	// growth, skip issuing draws against truncated data until vk_end_frame
	// reallocates the buffer (matches vk_draw_geometry).
	if ( vk.geometry_buffer_size_new != 0 ) {
		return;
	}

	for ( i = 0; i < (uint32_t)numDrawItems; ++i )
	{
		const DrawItem& drawItem = drawItems[i];

		RB_BindDescriptorSets( drawItem );

		vk_bind_pipeline( drawItem.pipeline );

		// Nothing to draw with. vk_bind_pipeline has said which index and why;
		// everything below issues commands against a pipeline that is not
		// bound, and the first of them is a draw.
		if ( vk.cmd->pipeline_missing ) {
			continue;
		}

		uint32_t vtx_first = 0u, vtx_count = 0u;
		if ( DF3_VertexBindSlice( drawItem.bind_base, drawItem.bind_count, (int)ARRAY_LEN( drawItem.shade_buffers ), &vtx_first, &vtx_count ) ) {
			vkCmdBindVertexBuffers( vk.cmd->command_buffer,
				vtx_first, vtx_count,
				drawItem.shade_buffers + vtx_first,
				drawItem.shade_offset + vtx_first );
		}

		// THE SCISSOR IS ITS OWN STATE, and it used to be checked inside the
		// depth-range check - which meant a clipping rectangle set between two
		// draws at the same depth range never reached vkCmdSetScissor at all.
		//
		// Nothing noticed for as long as the only caller was the game's HUD,
		// which sets its rectangle immediately after entering 2D, and entering
		// 2D forces the depth range to be re-sent. The first caller that
		// clipped INSIDE a 2D block was a list on an interface screen that had
		// to scroll, and it clipped nothing whatever: measured, shrinking the
		// rectangle by forty units on every side changed not one pixel.
		//
		// A cache is keyed on the thing it caches. This one was keyed on its
		// neighbour.
		get_scissor_rect(&scissor_rect);

		if (memcmp(&vk.cmd->scissor_rect, &scissor_rect, sizeof(scissor_rect)) != 0) {
			vkCmdSetScissor(vk.cmd->command_buffer, 0, 1, &scissor_rect);
			vk.cmd->scissor_rect = scissor_rect;
		}

		if ( vk.cmd->depth_range != drawItem.depthRange ) 
		{
			vk.cmd->depth_range = drawItem.depthRange;

			get_viewport(&viewport, drawItem.depthRange);
			vkCmdSetViewport(vk.cmd->command_buffer, 0, 1, &viewport);
		}

		// Negated: depth runs backwards (vk_local.h), so "towards the eye" is a
		// larger value. The pipeline's own bias factors are overridden by this.
		// On D32_SFLOAT reversed-Z, 1 ULP at mid/far distance is ~256x smaller than
		// legacy D24_UNORM; scale constant bias so coplanar decals do not z-fight.
		if ( drawItem.polygonOffset ) {
			const float unitsScale = ( vk.depth_format == VK_FORMAT_D32_SFLOAT ||
									   vk.depth_format == VK_FORMAT_D32_SFLOAT_S8_UINT ) ? 16.0f : 1.0f;
			vkCmdSetDepthBias( vk.cmd->command_buffer, -r_offsetUnits->value * unitsScale, 0.0f, -r_offsetFactor->value );
		}

		// push constants
		// use push constants for materials as well?
		vk_update_mvp( drawItem.mvp );

		// DBG-01: prove that each debug view mode reaches a real PER_PIXEL_LIGHTING
		// PBR draw with the matching renderMode value in push constants.
		{
			static int s_dvLoggedMode = 0;
			const int dvMode = r_debugView ? r_debugView->integer : 0;
			if ( dvMode <= 0 ) {
				s_dvLoggedMode = 0;
			} else if ( dvMode != s_dvLoggedMode
				&& drawItem.pipeline < vk.pipelines_count
				&& vk.pipelines[drawItem.pipeline].def.vk_light_flags != 0
				&& !vk.pipelines[drawItem.pipeline].def.depth_only ) {
				const int pushed = (int)vk_get_push_constant()->renderMode;
				CL_RefPrintf( PRINT_ALL, "debugview_state: mode=%d name=%s pushed=%d pbr_draws=1\n",
					dvMode, R_DebugViewName( dvMode ), pushed );
				s_dvLoggedMode = dvMode;
			}
		}
		
		// model vbo
		if ( drawItem.ibo != nullptr ) 
		{		
			if ( drawItem.indexedIndirect ) {

				// ~sunny, bit of a hack
				if ( drawItem.pipeline_layout == vk.pipeline_layout_surface_sprite )
					vk_bind_index_buffer( drawItem.ibo->buffer, 0, VK_INDEX_TYPE_UINT16 );
				else
					vk_bind_index_buffer( drawItem.ibo->buffer, 0 );

				vkCmdDrawIndexedIndirect( 
					vk.cmd->command_buffer, 
					vk.cmd->indirect_buffer,
					drawItem.draw.params.indexedIndirect.offset,
					drawItem.draw.params.indexedIndirect.numDraws,
					sizeof(VkDrawIndexedIndirectCommand)
					);
				continue;
			}

			vk_bind_index_buffer( drawItem.ibo->buffer,  drawItem.draw.params.indexed.index_offset );
			vkCmdDrawIndexed( vk.cmd->command_buffer, drawItem.draw.params.indexed.num_indexes, 1, 0, 0, 0 );
		}

		// draw from vertex buffer
		else 
		{
			if ( drawItem.indexed ) {
				vk_bind_index_buffer( vk.cmd->vertex_buffer, drawItem.draw.params.indexed.index_offset );
				vkCmdDrawIndexed( vk.cmd->command_buffer, drawItem.draw.params.indexed.num_indexes, 1, 0, 0, 0 ) ;
				continue;
			}

			const uint32_t instCount = drawItem.draw.params.arrays.instance_count
				? drawItem.draw.params.arrays.instance_count : 1u;
			vkCmdDraw( vk.cmd->command_buffer, drawItem.draw.params.arrays.num_vertexes,
				instCount, 0, drawItem.draw.params.arrays.first_instance );
		}
	}
}

void RB_AddDrawItem( Pass *pass, const DrawItem& drawItem )
{
	// there will be no pass if we are drawing a 2D object, 
	// flare, shadow or debug item.
	if ( pass )
	{
		if ( pass->numDrawItems >= pass->maxDrawItems )
		{
			assert(!"Ran out of space for pass");
			return;
		}

		pass->drawItems[pass->numDrawItems++] = drawItem;
		return;
	}

	RB_DrawItems( 1, &drawItem ); // draw immidiate	
}

static void RB_SubmitRenderPass( Pass& renderPass, Allocator& allocator )
{
	RB_DrawItems ( renderPass.numDrawItems, renderPass.drawItems );
}

/*
==================
RB_RenderDrawSurfList
==================
*/
/*
=================
RB_DepthPrepass

Draw the opaque half of the list into depth alone, before anything is shaded.

Nothing about the picture changes: the same geometry writes the same depth it
would have written anyway, just earlier and with colour masked off. What changes
is that by the time the main sweep runs, the depth buffer already holds the
nearest opaque surface for most of the screen, so the hardware can throw away
occluded fragments before their shader runs. On a PBR fragment shader that is
the difference between shading a pixel once and shading it as many times as
there are walls behind it.

It is the ordinary surface loop, run twice. That is the expensive way to do it
and it is the only way that is certainly right: a pre-pass with its own
position-only vertex shader has to reimplement skinning, deforms and every
entity transform, and the moment it disagrees by a bit the main pass fails its
depth test and the surface disappears. Running the real path means the two
cannot disagree, because they are the same code.

Not free, and worth saying plainly: the front end's work is done once, but every
surface is tessellated and every stage's texture coordinates and colours are
computed a second time for a pass that throws the colour away. World geometry
lives in a VBO and does not pay this; models do. That is the reason this is off
by default until it has been measured on hardware that has a hardware early-Z to
gain from - lavapipe, which is what the smoke test runs on, has nothing to gain
and would only show the cost.
=================
*/
static void RB_DepthPrepass( drawSurf_t *drawSurfs, int numDrawSurfs, float originalTime )
{
	void *allocMark;

	// A glow pass draws a filtered subset into its own attachment, and a
	// refraction fill deliberately leaves the refracted surfaces out. Neither is
	// the pass whose depth the scene is built on, and laying depth down in front
	// of either would only remove surfaces from it.
	if ( backEnd.refractionFill ) {
		return;
	}

	// FX-12: when screen-space AO is enabled for the primary world view, run
	// the depth pre-pass automatically so GTAO+blur can be computed BEFORE
	// opaque shading and sampled on ambient/IBL terms only.
	const qboolean wantAoPrepass = (qboolean)(
		vk.aoActive && r_ambientOcclusion->integer != 0
		&& vk.sceneDepthActive
		&& vk.renderPassIndex == RENDER_PASS_MAIN
		&& !( backEnd.refdef.rdflags & RDF_SKYBOXPORTAL )
		&& !( backEnd.refdef.rdflags & RDF_NOWORLDMODEL )
		&& backEnd.viewParms.portalView == PV_NONE );

	if ( !r_depthPrepass->integer && !wantAoPrepass ) {
		return;
	}

	allocMark = backEndData->perFrameMemory->Mark();
	backEndData->currentPass = RB_CreatePass( *backEndData->perFrameMemory, numDrawSurfs );

	backEnd.depthPrepass = qtrue;
	backEnd.currentEntity = &tr.worldEntity;

	RB_SubmitDrawSurfs( drawSurfs, numDrawSurfs, originalTime );

	RB_SubmitRenderPass( *backEndData->currentPass, *backEndData->perFrameMemory );

	backEnd.depthPrepass = qfalse;

	backEndData->perFrameMemory->ResetTo( allocMark );
	backEndData->currentPass = nullptr;

	backEnd.refdef.floatTime = originalTime;

	// The sweep walked entities, so both of these are wherever the last one left
	// them. The main sweep starts from the world and will set its own, but it
	// compares against what it thinks is current before doing so.
	Com_Memcpy( vk_world.modelview_transform, backEnd.viewParms.world.modelViewMatrix, 64 );
	vk_set_depthrange( DEPTH_RANGE_NORMAL );

	if ( wantAoPrepass ) {
		vk_depth_resolve_and_ao( qtrue );
		backEnd.aoReady = qtrue;
	}
}

static void RB_RenderDrawSurfList( drawSurf_t *drawSurfs, int numDrawSurfs )
{
	// The surfaces themselves, so the part that scales with the scene can be
	// told from the part that does not. Nested - it is called several times a
	// frame, for the fill and then for the view - so the zone counts depth and
	// the calls column says how many times.
	DF3_PROFILE_SCOPE( JP_DRAWSURFS );

	void *allocMark = nullptr;


	const int estimatedNumShaderStages = 4;

	// save original time for entity shader offsets
	float originalTime = backEnd.refdef.floatTime;

	RB_DepthPrepass( drawSurfs, numDrawSurfs, originalTime );

	allocMark = backEndData->perFrameMemory->Mark();
	backEndData->currentPass = RB_CreatePass( *backEndData->perFrameMemory,
		numDrawSurfs * estimatedNumShaderStages );

	backEnd.currentEntity	= &tr.worldEntity;
	backEnd.pc.c_surfaces	+= numDrawSurfs;

	RB_SubmitDrawSurfs( drawSurfs, numDrawSurfs, originalTime );

	RB_SubmitRenderPass(
		*backEndData->currentPass,
		*backEndData->perFrameMemory );

	backEndData->perFrameMemory->ResetTo( allocMark );
	backEndData->currentPass = nullptr;

	backEnd.refdef.floatTime = originalTime;

	// go back to the world modelview matrix
	Com_Memcpy( vk_world.modelview_transform, backEnd.viewParms.world.modelViewMatrix, 64 );
	
	vk_set_depthrange( DEPTH_RANGE_NORMAL );
}

/*
=============
RE_StretchRaw

FIXME: not exactly backend
Stretches a raw 32 bit power of 2 bitmap image over the given screen rectangle.
Used for cinematics.
=============
*/
void RE_StretchRaw ( int x, int y, int w, int h, int cols, int rows, const byte *data, int client, qboolean dirty )
{
	int			i, j;
	int			start, end;

	if (!tr.registered) {
		return;
	}

	start = 0;
	if (r_speeds->integer) {
		start = Sys_Milliseconds2() * Cvar_VariableValue("timescale");
	}

	// make sure rows and cols are powers of 2
	for (i = 0; (1 << i) < cols; i++)
	{
		;
	}
	for (j = 0; (1 << j) < rows; j++)
	{
		;
	}

	if ((1 << i) != cols || (1 << j) != rows) {
		Com_Error(ERR_DROP, "Draw_StretchRaw: size not a power of 2: %i by %i", cols, rows);
	}

	RE_UploadCinematic( cols, rows, (byte*)data, client, dirty ); 

	if (r_speeds->integer) {
		end = Sys_Milliseconds2() * Cvar_VariableValue("timescale");
		CL_RefPrintf(PRINT_ALL, "RE_UploadCinematic( %i, %i ): %i msec\n", cols, rows, end - start);
	}

	tr.cinematicShader->stages[0]->bundle[0].image[0] = tr.scratchImage[client];
	RE_StretchPic(x, y, w, h, 0.5f / cols, 0.5f / rows, 1.0f - 0.5f / cols, 1.0f - 0.5 / rows, tr.cinematicShader->index);
}

/*
=============
RB_SetColor

=============
*/
const void	*RB_SetColor( const void *data ) {
	const setColorCommand_t	*cmd;

	cmd = (const setColorCommand_t *)data;

	backEnd.color2D[0] = cmd->color[0] * 255;
	backEnd.color2D[1] = cmd->color[1] * 255;
	backEnd.color2D[2] = cmd->color[2] * 255;
	backEnd.color2D[3] = cmd->color[3] * 255;

	return (const void *)(cmd + 1);
}

/*
=============
RB_StretchPic
=============
*/
const void *RB_StretchPic ( const void *data ) {
	// The interface. cg_draw2d is off in every measured run, so this should be
	// nothing - and a zone that reports nothing is how that gets established
	// rather than assumed.
	DF3_PROFILE_SCOPE( JP_UI2D );

	const stretchPicCommand_t	*cmd;
	shader_t *shader;

	cmd = (const stretchPicCommand_t *)data;
	
	shader = cmd->shader;
	if ( shader != tess.shader ) {
		RB_EndSurface();
		backEnd.currentEntity = &backEnd.entity2D;
		vk_set_2d(); // set correct shader time before RB_BeginSurface() on 3D->2D transition
		RB_BeginSurface( shader, 0, 0 );
	}

#ifdef USE_VBO
	VBO_UnBind();
#endif

	vk_set_2d();

	vk_run_post_process( qtrue );
	vk_shadowmap_debug();

	RB_AddQuadStamp2( cmd->x, cmd->y, cmd->w, cmd->h, cmd->s1, cmd->t1,
		cmd->s2, cmd->t2, backEnd.color2D );

	return (const void *)(cmd + 1);
}

/*
=============
RB_Set2DSpace

Changing the space changes the projection, so anything already batched has to be
drawn under the old one first. Dropping projection2D is what makes the next draw
push the new one: vk_set_2d does nothing while it is already set.
=============
*/
static const void *RB_Set2DSpace( const void *data )
{
	const space2DCommand_t *cmd = (const space2DCommand_t *)data;

	if ( backEnd.space2D != cmd->space || backEnd.space2DOffsetX != cmd->offsetX ) {
		if ( tess.numIndexes ) {
			RB_EndSurface();
		}
		backEnd.space2D = cmd->space;
		backEnd.space2DOffsetX = cmd->offsetX;
		backEnd.projection2D = qfalse;
	}

	return (const void *)( cmd + 1 );
}

/*
=============
RB_Scissor

The scissor is read when the next draw picks its rectangle, so what is left to
do here is end the batch in flight: the pictures already in it were meant to be
clipped by the old rectangle, not this one.
=============
*/
const void *RB_Scissor( const void *data ) {
	const scissorCommand_t	*cmd;

	cmd = (const scissorCommand_t *)data;

	RB_EndSurface();

	// vk_set_2d clears the scissor, so it has to happen before the new one is
	// set and not after.
	vk_set_2d();
	vk_set_2d_scissor( cmd->x, cmd->y, cmd->w, cmd->h );

	// Pick the batch back up where it was, so the next picture does not have to
	// notice that anything happened. Nothing is in flight before the first one.
	if ( tess.shader ) {
		RB_BeginSurface( tess.shader, tess.fogNum, 0 );
	}

	return (const void *)(cmd + 1);
}

/*
=============
RB_DrawRotatePic
=============
*/
const void *RB_RotatePic ( const void *data )
{
	const rotatePicCommand_t	*cmd;
	image_t *image;
	shader_t *shader;

	cmd = (const rotatePicCommand_t *)data;

	shader = cmd->shader;
	image = shader->stages[0]->bundle[0].image[0];

	if ( image ) {
		shader = cmd->shader;
		if ( shader != tess.shader ) {
			RB_EndSurface();
			backEnd.currentEntity = &backEnd.entity2D;
			vk_set_2d(); // set correct shader time before RB_BeginSurface() on 3D->2D transition
			RB_BeginSurface( shader, 0, 0 );
		}

		vk_set_2d();

		RB_CHECKOVERFLOW( 4, 6 );
		int numVerts = tess.numVertexes;
		int numIndexes = tess.numIndexes;

		float angle = DEG2RAD( cmd-> a );
		float s = sinf( angle );
		float c = cosf( angle );

		matrix3_t m = {
			{ c, s, 0.0f },
			{ -s, c, 0.0f },
			{ cmd->x + cmd->w, cmd->y, 1.0f }
		};

		tess.numVertexes += 4;
		tess.numIndexes += 6;

		tess.indexes[ numIndexes + 0 ] = numVerts + 3;
		tess.indexes[ numIndexes + 1 ] = numVerts + 0;
		tess.indexes[ numIndexes + 2 ] = numVerts + 2;
		tess.indexes[ numIndexes + 3 ] = numVerts + 2;
		tess.indexes[ numIndexes + 4 ] = numVerts + 0;
		tess.indexes[ numIndexes + 5 ] = numVerts + 1;

		byteAlias_t *baDest = NULL, *baSource = (byteAlias_t *)&backEnd.color2D;
		baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 0]; baDest->ui = baSource->ui;
		baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 1]; baDest->ui = baSource->ui;
		baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 2]; baDest->ui = baSource->ui;
		baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 3]; baDest->ui = baSource->ui;

		tess.xyz[ numVerts + 0 ][0] = m[0][0] * (-cmd->w) + m[2][0];
		tess.xyz[ numVerts + 0 ][1] = m[0][1] * (-cmd->w) + m[2][1];
		tess.xyz[ numVerts + 0 ][2] = 0;

		tess.xyz[ numVerts + 1 ][0] = m[2][0];
		tess.xyz[ numVerts + 1 ][1] = m[2][1];
		tess.xyz[ numVerts + 1 ][2] = 0;

		tess.xyz[ numVerts + 2 ][0] = m[1][0] * (cmd->h) + m[2][0];
		tess.xyz[ numVerts + 2 ][1] = m[1][1] * (cmd->h) + m[2][1];
		tess.xyz[ numVerts + 2 ][2] = 0;

		tess.xyz[ numVerts + 3 ][0] = m[0][0] * (-cmd->w) + m[1][0] * (cmd->h) + m[2][0];
		tess.xyz[ numVerts + 3 ][1] = m[0][1] * (-cmd->w) + m[1][1] * (cmd->h) + m[2][1];
		tess.xyz[ numVerts + 3 ][2] = 0;

		tess.texCoords[0][ numVerts + 0 ][0] = cmd->s1;
		tess.texCoords[0][ numVerts + 0 ][1] = cmd->t1;
		tess.texCoords[0][ numVerts + 1 ][0] = cmd->s2;
		tess.texCoords[0][ numVerts + 1 ][1] = cmd->t1;
		tess.texCoords[0][ numVerts + 2 ][0] = cmd->s2;
		tess.texCoords[0][ numVerts + 2 ][1] = cmd->t2;
		tess.texCoords[0][ numVerts + 3 ][0] = cmd->s1;
		tess.texCoords[0][ numVerts + 3 ][1] = cmd->t2;

		return (const void *)(cmd + 1);

	}

	return (const void *)(cmd + 1);
}

/*
=============
RB_DrawRotatePic2
=============
*/
const void *RB_RotatePic2 ( const void *data )
{
	const rotatePicCommand_t	*cmd;
	image_t *image;
	shader_t *shader;

	cmd = (const rotatePicCommand_t *)data;

	shader = cmd->shader;

	if ( shader->numUnfoggedPasses )
	{
		image = shader->stages[0]->bundle[0].image[0];

		if ( image )
		{
			shader = cmd->shader;
			if ( shader != tess.shader ) {
				RB_EndSurface();
				backEnd.currentEntity = &backEnd.entity2D;
				vk_set_2d(); // set correct shader time before RB_BeginSurface() on 3D->2D transition
				RB_BeginSurface( shader, 0, 0 );
			}

			vk_set_2d();

			RB_CHECKOVERFLOW( 4, 6 );
			int numVerts = tess.numVertexes;
			int numIndexes = tess.numIndexes;

			float angle = DEG2RAD( cmd-> a );
			float s = sinf( angle );
			float c = cosf( angle );

			matrix3_t m = {
				{ c, s, 0.0f },
				{ -s, c, 0.0f },
				{ cmd->x, cmd->y, 1.0f }
			};

			tess.numVertexes += 4;
			tess.numIndexes += 6;

			tess.indexes[ numIndexes + 0 ] = numVerts + 3;
			tess.indexes[ numIndexes + 1 ] = numVerts + 0;
			tess.indexes[ numIndexes + 2 ] = numVerts + 2;
			tess.indexes[ numIndexes + 3 ] = numVerts + 2;
			tess.indexes[ numIndexes + 4 ] = numVerts + 0;
			tess.indexes[ numIndexes + 5 ] = numVerts + 1;

			byteAlias_t *baDest = NULL, *baSource = (byteAlias_t *)&backEnd.color2D;
			baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 0]; baDest->ui = baSource->ui;
			baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 1]; baDest->ui = baSource->ui;
			baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 2]; baDest->ui = baSource->ui;
			baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 3]; baDest->ui = baSource->ui;

			tess.xyz[ numVerts + 0 ][0] = m[0][0] * (-cmd->w * 0.5f) + m[1][0] * (-cmd->h * 0.5f) + m[2][0];
			tess.xyz[ numVerts + 0 ][1] = m[0][1] * (-cmd->w * 0.5f) + m[1][1] * (-cmd->h * 0.5f) + m[2][1];
			tess.xyz[ numVerts + 0 ][2] = 0;

			tess.xyz[ numVerts + 1 ][0] = m[0][0] * (cmd->w * 0.5f) + m[1][0] * (-cmd->h * 0.5f) + m[2][0];
			tess.xyz[ numVerts + 1 ][1] = m[0][1] * (cmd->w * 0.5f) + m[1][1] * (-cmd->h * 0.5f) + m[2][1];
			tess.xyz[ numVerts + 1 ][2] = 0;

			tess.xyz[ numVerts + 2 ][0] = m[0][0] * (cmd->w * 0.5f) + m[1][0] * (cmd->h * 0.5f) + m[2][0];
			tess.xyz[ numVerts + 2 ][1] = m[0][1] * (cmd->w * 0.5f) + m[1][1] * (cmd->h * 0.5f) + m[2][1];
			tess.xyz[ numVerts + 2 ][2] = 0;

			tess.xyz[ numVerts + 3 ][0] = m[0][0] * (-cmd->w * 0.5f) + m[1][0] * (cmd->h * 0.5f) + m[2][0];
			tess.xyz[ numVerts + 3 ][1] = m[0][1] * (-cmd->w * 0.5f) + m[1][1] * (cmd->h * 0.5f) + m[2][1];
			tess.xyz[ numVerts + 3 ][2] = 0;

			tess.texCoords[0][ numVerts + 0 ][0] = cmd->s1;
			tess.texCoords[0][ numVerts + 0 ][1] = cmd->t1;
			tess.texCoords[0][ numVerts + 1 ][0] = cmd->s2;
			tess.texCoords[0][ numVerts + 1 ][1] = cmd->t1;
			tess.texCoords[0][ numVerts + 2 ][0] = cmd->s2;
			tess.texCoords[0][ numVerts + 2 ][1] = cmd->t2;
			tess.texCoords[0][ numVerts + 3 ][0] = cmd->s1;
			tess.texCoords[0][ numVerts + 3 ][1] = cmd->t2;

			return (const void *)(cmd + 1);
		}
	}

	return (const void *)(cmd + 1);
}

/*
=================
RB_ShadowRank

How much a light is worth a slot in the atlas, when there are more lights in
view than there are slots.

Radius over distance, which is the angle the light's reach covers from where the
camera is standing, near enough. It is the right question for this because a
shadow is a thing on the SCREEN: a lamp with a reach of a thousand units at the
far end of a hangar occupies less of the picture than a torch two metres away,
and casts a shadow that fewer pixels can see.

Not brightness. A bright light behind the camera is worth nothing and would
outrank the one overhead.
=================
*/
static float RB_ShadowRank( const dlight_t *dl )
{
	vec3_t	d;

	VectorSubtract( dl->origin, backEnd.viewParms.ori.origin, d );

	return dl->radius / ( VectorLength( d ) + 1.0f );
}

/*
=================
RB_ShadowMapTile

One tile of the atlas: the surfaces on this list, drawn from wherever the two
matrices say, into wherever the tile number says.

WHAT IT DOES NOT DECIDE is where that is. It used to build the matrices itself,
from an origin, a face and a radius, and that made it a function about a point
light - which the sun is not, and cannot be made into. So the two matrices come
in already made: R_SetupShadowMatrices builds them for a lamp's face and
SunShadowFit builds them for a cascade, and this draws either without knowing
which it has.

It is the depth pre-pass with the camera moved. Every reason that one gives for
running the ordinary surface loop rather than a position-only shader applies
here twice over: a shadow map that disagrees with the main pass about where a
vertex is does not produce a missing surface, it produces a shadow in the wrong
place, which looks like a bug in the sampling and is not. So the matrices are
swapped, backEnd.depthPrepass is set, and the same code runs.

SIX faces per light and not one, which is the whole of SHD-05. A point light has
no direction; the single face used to point at the camera, and everything
outside its ninety degrees came back unshadowed - for a lamp near a floor, most
of the floor. The cost is honest and it is six times the tessellation of this
light's surfaces: the geometry is walked once per face. Trimming that to the
faces a surface can actually land in is worth doing and is not done here.

What it draws is dl->shadowHead, which is a different list from the one the
lighting pass walks and is built by different rules: a caster does not have to
be in the camera's frustum, and does not have to have a lighting stage. It used
to draw dl->head, and then a wall between the light and the floor cast nothing
as soon as the wall itself left the edge of the frame - a shadow that comes and
goes with the camera reads as a sampling defect and is not one. See
R_AddLitSurface for where the two lists part.
=================
*/
static void RB_ShadowMapTile( dlight_t *dl, uint32_t tile, int face,
	const float lightView[16], const float lightProjection[16],
	int litCount, float originalTime )
{
	void			*allocMark;
	const litSurf_t	*litSurf;
	shader_t		*shader;
	shader_t		*oldShader = NULL;
	int				entityNum, fogNum;
	int				oldEntityNum = -1;
	uint32_t		oldSort = MAX_UINT;

	// The light becomes the camera for the length of this sweep. Everything
	// downstream reads these two and nothing reads the light directly, which
	// is what makes entity transforms, skinning and deforms come out right
	// without any of them being told what is going on.
	Com_Memcpy( backEnd.viewParms.projectionMatrix, lightProjection, 64 );
	Com_Memcpy( backEnd.viewParms.world.modelViewMatrix, lightView, 64 );
	backEnd.ori = backEnd.viewParms.world;
	Com_Memcpy( vk_world.modelview_transform, lightView, 64 );

	backEnd.currentEntity = &tr.worldEntity;

	allocMark = backEndData->perFrameMemory->Mark();
	backEndData->currentPass = RB_CreatePass( *backEndData->perFrameMemory, litCount + 1 );

	const uint8_t faceBit = ( face >= 0 ) ? (uint8_t)( 1u << face ) : 0xFFu;
	for ( litSurf = dl->shadowHead; litSurf; litSurf = litSurf->next )
	{
		if ( !( litSurf->faceMask & faceBit ) )
			continue;

		if ( litSurf->sort == oldSort ) {
			rb_surfaceTable[*litSurf->surface]( litSurf->surface );
			continue;
		}

		R_DecomposeLitSort( litSurf->sort, &entityNum, &shader );
		fogNum = litSurf->fogIndex;

		if ( ( ( oldSort ^ litSurf->sort ) & ~QSORT_ENTITYNUM_MASK ) || !tess.entityMergable )
		{
			if ( oldShader != NULL )
				RB_EndSurface();

			RB_BeginSurface( shader, fogNum, 0 );
			oldShader = shader;
		}

		oldSort = litSurf->sort;

		if ( entityNum != oldEntityNum )
		{
			RB_PrepareForEntity( entityNum, originalTime );

			Com_Memcpy( vk_world.modelview_transform, backEnd.ori.modelViewMatrix, 64 );
			vk_update_mvp( NULL );

			oldEntityNum = entityNum;
		}

		rb_surfaceTable[*litSurf->surface]( litSurf->surface );
	}

	if ( oldShader != NULL )
		RB_EndSurface();

	// The items carry the matrices they were built with, so the drawing can
	// happen whenever - but the VIEWPORT is dynamic state read at submit
	// time, and this is what tells get_viewport_rect which tile.
	//
	// SIX TILES PER LIGHT, laid out downwards: light s owns rows s*2 and s*2+1,
	// so its faces are tiles s*6 through s*6+5 and the row-major arithmetic in
	// get_viewport_rect needs no second thought. The shader unpicks the same
	// sum from the other end.
	vk.shadowMap.currentTile = tile;
	vk.cmd->depth_range = DEPTH_RANGE_COUNT;

	RB_SubmitRenderPass( *backEndData->currentPass, *backEndData->perFrameMemory );

	backEndData->perFrameMemory->ResetTo( allocMark );
	backEndData->currentPass = NULL;
}

/*
=================
RB_ShadowMapFill

The whole atlas, once a frame, for as many lights as it holds.

ONCE A FRAME AND NOT ONCE A LIGHT, and that is the change PBR-24 turned on. The
atlas used to be refilled inside the lighting pass, immediately before each
light was drawn: one light's depth was in it at a time, and whatever was in it
belonged to whoever was being drawn. That works exactly as long as the lights
are drawn one pass each - and the path this renderer actually runs sums them all
in one fragment shader, where there is no "whoever is being drawn" to refill
for. So the atlas grew rows, the fill moved to the front of the frame, and every
light carries the slot it was written to.

ALL OF IT INSIDE ONE RENDER PASS. Beginning the shadow pass clears the whole
image, so a pass per light would clear the previous light's tiles - which is the
same reason the six faces were already in one pass and is now a reason with four
times the teeth.

BEFORE THE OPAQUE SURFACES, because that is when the summed-lights path needs
it: there the light reaches the frame during the ordinary geometry draw, so an
atlas filled after it is an atlas filled too late. The one-pass-per-light path
does not mind - it draws its lights later still - so both are served by the
earlier of the two positions.
=================
*/
void RB_ShadowMapFill( void )
{
	dlight_t		*chosen[MAX_SHADOW_LIGHTS];
	int				casters[MAX_SHADOW_LIGHTS];
	float			rank[MAX_SHADOW_LIGHTS];
	float			savedProjection[16];
	orientationr_t	savedWorld;
	orientationr_t	savedOri;
	trRefEntity_t	*savedEntity;
	float			originalTime;
	int				slots, count, sunCount, i, slot, face;

	// Cleared first, and every early return below leaves it cleared: the atlas
	// still holds the PREVIOUS frame's depth, and a pass that samples it
	// believing it is this frame's draws a shadow of the wrong shape in the
	// wrong place. No shadow is a worse picture; the wrong shadow is a bug
	// report.
	backEnd.shadowSlotCount = 0;
	backEnd.sunCascadeCount = 0;

	if ( !vk.shadowMapActive || !r_shadowMap->integer )
		return;

	// A view drawn into something other than the screen has its own pass and its
	// own framebuffer, and ending it here to start a third would leave it ended.
	// The screen map and the cubemap faces are small and secondary; neither is
	// worth a shadow.
	if ( vk.renderPassIndex != RENDER_PASS_MAIN || ( backEnd.refdef.rdflags & RDF_SKYBOXPORTAL ) )
		return;

	slots = (int)vk.shadowMap.lights;

	if ( slots > MAX_SHADOW_LIGHTS )
		slots = MAX_SHADOW_LIGHTS;

	// WHICH LIGHTS, and the answer has to be given here rather than by taking
	// the first few: the order the front end produced them in is the order the
	// game happened to add them, so "the first two" is a torch in somebody's
	// hand one frame and a muzzle flash across the room the next, and a shadow
	// that appears and vanishes with the order of a list is worse than no
	// shadow. Ranked, the same two lights keep their slots while they are the
	// two that matter.
	count = 0;

	for ( i = 0; i < backEnd.viewParms.num_dlights; i++ ) {
		dlight_t	*dl = &backEnd.viewParms.dlights[i];
		float		r;
		int			at;

		dl->shadowSlot = -1;

		if ( dl->shadowHead == NULL )
			continue;

		r = RB_ShadowRank( dl );

		// Insertion, because the list is at most four long and a sort would be
		// more code than the loop it replaces.
		for ( at = count; at > 0 && rank[at - 1] < r; at-- ) {
			if ( at < slots ) {
				chosen[at] = chosen[at - 1];
				rank[at] = rank[at - 1];
			}
		}

		if ( at < slots ) {
			chosen[at] = dl;
			rank[at] = r;

			if ( count < slots )
				count++;
		}
	}

	// NO LAMP WITH A CASTER IS NO LONGER NOTHING TO DO. The sun has its own
	// block and its own lists, and an outdoor map with no dynamic light in it
	// at all is exactly where the sun's shadow is the only shadow there is.
	sunCount = ( vk.shadowMap.sunSlot >= 0 )
		? backEnd.viewParms.num_sunCascades : 0;

	if ( count == 0 && sunCount == 0 )
		return;

	originalTime = backEnd.refdef.floatTime;

	Com_Memcpy( savedProjection, backEnd.viewParms.projectionMatrix, 64 );
	savedWorld = backEnd.viewParms.world;
	savedOri = backEnd.ori;
	savedEntity = backEnd.currentEntity;

	// One item per batch and never more batches than surfaces, because the
	// pre-pass stops after the first stage of each. Counted rather than guessed:
	// RB_AddDrawItem silently drops everything past the capacity, which would
	// show up as a shadow map missing whichever surfaces happened to be last.
	for ( slot = 0; slot < count; slot++ ) {
		const litSurf_t	*litSurf;
		int				n = 0;

		for ( litSurf = chosen[slot]->shadowHead; litSurf; litSurf = litSurf->next )
			n++;

		casters[slot] = n;

		chosen[slot]->shadowSlot = slot;
		backEnd.shadowSlotFar[slot] = ( chosen[slot]->radius > SHADOW_MAP_ZNEAR * 2.0f )
			? chosen[slot]->radius : SHADOW_MAP_ZNEAR * 2.0f;
	}

	// Once per process. A picture of the shadow map cannot tell "the fill ran
	// and this light touches nothing" from "the fill never ran", and those are
	// different defects; this is the line that separates them.
	{
		static qboolean	reported = qfalse;

		if ( !reported ) {
			reported = qtrue;
			Com_Printf( "Vulkan: shadow map fill, %i caster(s) from the first light,"
				" %i face(s), %i light(s) of %i slot(s), %i sun cascade(s)\n",
				count > 0 ? casters[0] : 0, SHADOW_FACE_COUNT, count, slots,
				sunCount );
		}
	}

	backEnd.depthPrepass = qtrue;
	backEnd.shadowPass = qtrue;

	vk_end_render_pass();
	vk_begin_shadow_render_pass();

	for ( slot = 0; slot < count; slot++ ) {
		for ( face = 0; face < SHADOW_FACE_COUNT; face++ ) {
			float	lightView[16];
			float	lightProjection[16];

			R_SetupShadowMatrices( chosen[slot]->origin, face,
				chosen[slot]->radius, lightView, lightProjection );

			// SIX TILES PER BLOCK, laid out downwards: block s owns rows s*2
			// and s*2+1, so its faces are tiles s*6 through s*6+5 and the
			// row-major arithmetic in get_viewport_rect needs no second
			// thought. The shader unpicks the same sum from the other end.
			RB_ShadowMapTile( chosen[slot], (uint32_t)( slot * SHADOW_FACE_COUNT + face ), face,
				lightView, lightProjection, casters[slot], originalTime );
		}
	}

	// AND THE SUN, IN THE BLOCK AFTER THE LAST LAMP.
	//
	// Inside the same render pass as the lamps, and that is not tidiness: this
	// pass CLEARS the whole image when it begins, so a second pass for the sun
	// would clear every tile the loop above just filled. It is the same reason
	// the six faces of one light were in one pass before there were two lights.
	//
	// Four tiles of the sun's six, and the other two stay at the clear value.
	// A block is the unit because rows come in twos; four cascades is what
	// MAX_SUN_CASCADES says and why.
	backEnd.sunCascadeCount = 0;

	if ( sunCount > 0 )
	{
		const int	base = vk.shadowMap.sunSlot * SHADOW_FACE_COUNT;

		for ( i = 0; i < sunCount; i++ ) {
			const litSurf_t	*litSurf;
			int				n = 0;

			for ( litSurf = backEnd.viewParms.sunCascade[i].shadowHead; litSurf; litSurf = litSurf->next )
				n++;

			RB_ShadowMapTile( &backEnd.viewParms.sunCascade[i], (uint32_t)( base + i ), -1,
				backEnd.viewParms.sunCascadeView[i],
				backEnd.viewParms.sunCascadeProj[i], n, originalTime );
		}

		backEnd.sunCascadeCount = sunCount;
	}

	vk_end_render_pass();
	vk_begin_post_blend_render_pass( SCENE_PASS_POST_DEPTH, qfalse );
	vk.renderPassIndex = RENDER_PASS_MAIN;

	backEnd.depthPrepass = qfalse;
	backEnd.shadowPass = qfalse;

	// The atlas now holds these lights, and the slots beside them describe it.
	backEnd.shadowSlotCount = count;

	Com_Memcpy( backEnd.viewParms.projectionMatrix, savedProjection, 64 );
	backEnd.viewParms.world = savedWorld;
	backEnd.ori = savedOri;
	backEnd.currentEntity = savedEntity;
	backEnd.refdef.floatTime = originalTime;

	Com_Memcpy( vk_world.modelview_transform, backEnd.viewParms.world.modelViewMatrix, 64 );

	// Everything the pass switch clobbered, put back, and for the same reason
	// vk_tonemap does it: what follows is the rest of the scene, and it expects
	// the state it left. The descriptor cache is cleared rather than replayed
	// because vk_update_descriptor only marks what CHANGES - so a set that was
	// current before the break is not re-bound after it, and the first draw goes
	// out against nothing.
	vk.cmd->last_pipeline = VK_NULL_HANDLE;
	vk_invalidate_dynamic_draw_state();
	vk.cmd->depth_range = DEPTH_RANGE_COUNT;
	vk_clear_descriptor_cache();

	vk_update_mvp( NULL );
}

/*
=============
RB_DrawSurfs

=============
*/
const void	*RB_DrawSurfs( const void *data ) {
	// ONE VIEW, WHOLE. drawsurfs inside it is only the loop over the surfaces;
	// the difference between the two is what a view costs before a single
	// surface is recorded - render passes begun and ended, the depth prepass,
	// the glow pass, the resolves, and the uniform blocks written for all of
	// them. record came back at 1.69 ms with drawsurfs at 0.16, acquire at
	// 0.013 and the shadow fill at nought, so 1.4 ms of it is somewhere and
	// this is the first place to look.
	DF3_PROFILE_SCOPE( JP_VIEW );

	const drawSurfsCommand_t	*cmd;

	RB_EndSurface(); // finish any 2D drawing if needed

	cmd = (const drawSurfsCommand_t *)data;

	backEnd.refdef = cmd->refdef;
	backEnd.viewParms = cmd->viewParms;

	backEnd.hasRefractionSurfaces = qfalse;
	backEnd.hasForceSight = qfalse;

#ifdef USE_VBO
	VBO_UnBind();
#endif

	RB_UpdateUniformConstants( &backEnd.refdef, &backEnd.viewParms );

	// clear the z buffer, set the modelview, etc
	RB_BeginDrawingView();

	{
		DF3_PROFILE_SCOPE( JP_SHADOWFILL );
		RB_ShadowMapFill();
	}

	// PBR-59: single SSBO upload + fast CPU AABB cluster build once shadow slots are known.
	vk_update_light_constants( &backEnd.refdef, &backEnd.viewParms );

#ifdef VK_CUBEMAP
	if ( backEnd.viewParms.targetCube != nullptr ) 
	{
		vk_end_render_pass();
		vk_begin_cubemap_render_pass();

		RB_RenderDrawSurfList( cmd->drawSurfs, cmd->numDrawSurfs );

		backEnd.doneSurfaces = qtrue; // for bloom

		return (const void*)(cmd + 1);
	}
#endif

	RB_RenderDrawSurfList( cmd->drawSurfs, cmd->numDrawSurfs );

#ifdef USE_VBO
	VBO_UnBind();
#endif

	RB_DrawSun( 0.1f, tr.sunShader );
	RB_RenderFlares();

	// draw main system development information (surface outlines, etc)
	R_DebugGraphics();

	if ( cmd->refdef.switchRenderPass ) {
		vk_end_render_pass();
		vk_begin_main_render_pass();
		backEnd.screenMapDone = qtrue;
	}

	// refraction / distortion pass
	if ( backEnd.hasRefractionSurfaces ) {
		vk_end_render_pass();
	
		// extract/copy offscreen color attachment to make it usable as input
		vk_refraction_extract();

		backEnd.refractionFill = qtrue;	
		vk_begin_post_refraction_extract_render_pass();

		RB_RenderDrawSurfList( cmd->drawSurfs, cmd->numDrawSurfs );
		backEnd.refractionFill = qfalse;
	}

	//TODO Maybe check for rdf_noworld stuff but q3mme has full 3d ui
	backEnd.doneSurfaces = qtrue; // for bloom

	return (const void*)(cmd + 1);
}

/*
=============
RB_DrawBuffer

=============
*/
const void	*RB_DrawBuffer( const void *data ) {
	const drawBufferCommand_t	*cmd;

	cmd = (const drawBufferCommand_t *)data;

	// WAITING FOR THE CARD, INSIDE THE BACK END, and that is why it is timed
	// separately.
	//
	// vk_begin_frame waits on the fence of the submission that is about to be
	// overwritten and acquires the next swapchain image. Neither is recording;
	// both are the processor standing still. They sit inside RB_DrawBuffer,
	// which sits inside RB_ExecuteRenderCommands, so every nanosecond of them
	// was being reported as record - and record came back at 1.6 ms while the
	// surface loop inside it was 0.15 and the shadow fill was nought.
	{
		DF3_PROFILE_SCOPE( JP_ACQUIRE );
		vk_begin_frame();
	}

	vk_set_depthrange(DEPTH_RANGE_NORMAL);

	// force depth range and viewport/scissor updates
	vk.cmd->depth_range = DEPTH_RANGE_COUNT;

	// Single-player clears to the colour of the fog it is standing in, so that
	// anything the world does not cover - a gap in the geometry, the far plane -
	// is the colour the fog would have made it anyway rather than a hole.
	//
	// tr.refdef and not backEnd.refdef: this command runs before the one that
	// hands the scene to the back end, so backEnd.refdef here is still last
	// frame's. The front end has finished by now, so tr.refdef is the scene
	// that is about to be drawn. rd-vanilla reads one of each in this test,
	// which is how a menu frame can be cleared with the last level's fog.
	//
	const fog_t *clearFog = NULL;

	if ( !( tr.refdef.rdflags & RDF_NOWORLDMODEL ) && tr.world ) {
		if ( tr.refdef.rdflags & RDF_doLAGoggles ) {
			clearFog = &tr.world->fogs[tr.world->numfogs];

			// Said HERE and not where the goggles are switched on, once per
			// level. The difference matters: a line printed by the function
			// that sets the flag proves the game asked, and nothing more.
			// Measured - with the flag deliberately not set, that line still
			// appeared and the frame still changed, because the overlay the
			// game draws on top is most of what a picture of this is. A line
			// printed where the flag is READ cannot survive that.
			static const world_t *saidFor = NULL;

			if ( saidFor != tr.world ) {
				saidFor = tr.world;
				CL_RefPrintf( PRINT_ALL, "LA goggles: clearing to fog %i, amber %.2f %.2f %.2f\n",
					tr.world->numfogs, clearFog->parms.color[0],
					clearFog->parms.color[1], clearFog->parms.color[2] );
			}
		}
		// Not during the menus: wait for a real scene, or the map's fog colour
		// shows up behind the main menu.
		else if ( tr.world->globalFog != -1 && tr.sceneCount ) {
			clearFog = &tr.world->fogs[tr.world->globalFog];
		}
	}

	if ( clearFog && vk.clearAttachment ) {
		const vec4_t color = { clearFog->parms.color[0], clearFog->parms.color[1], clearFog->parms.color[2], 1.0f };

		backEnd.projection2D = qtrue; // to ensure we have viewport that occupies entire window
		vk_clear_color_attachments( color );
		backEnd.projection2D = qfalse;
	}
	else if ( r_clear->integer && vk.clearAttachment ) {
		const vec4_t color = { 1, 0, 0.5, 1 };

		backEnd.projection2D = qtrue; // to ensure we have viewport that occupies entire window
		vk_clear_color_attachments( color );
		backEnd.projection2D = qfalse;
	}
	return (const void *)(cmd + 1);
}

/*
=============
RB_SwapBuffers

=============
*/
const void	*RB_SwapBuffers( const void *data ) {
	// The end of the frame: the post-processing chain, the submit and the
	// present. submit and present are inside it and are timed separately, so
	// the difference is what the chain costs to record.
	DF3_PROFILE_SCOPE( JP_SWAP );

	const swapBuffersCommand_t	*cmd;

	// finish any 2D drawing if needed
	RB_EndSurface();

	R_DfoBeginFrame();

	// texture swapping test
	if ( r_showImages->integer ) {
		RB_ShowImages(tr.images.items, tr.images.count);
	}

	cmd = (const swapBuffersCommand_t *)data;

	tr.needScreenMap = 0;

	// BEN-33: mid-frame *scratch0 create + dirty re-upload + resize exercise
	// while a Vulkan frame & render pass are open, binding and drawing the old
	// image before retiring it via resize so validation layers verify safe
	// deferred retirement (FIX-16 / VUID-vkDestroyImage-image-01000).
	if ( tr.testCinematicUploadPending ) {
		tr.testCinematicUploadPending = qfalse;
		if ( vk.active && vk.frame_count > 0 && tr.cinematicShader ) {
			auto drawScratchQuad = [&]() {
				tr.cinematicShader->stages[0]->bundle[0].image[0] = tr.scratchImage[0];
				vk_set_2d();
				RB_BeginSurface( tr.cinematicShader, 0, 0 );
				const int n = tess.numVertexes;
				const int idx = tess.numIndexes;
				tess.xyz[n + 0][0] = 0.0f;  tess.xyz[n + 0][1] = 0.0f;  tess.xyz[n + 0][2] = 0.0f;
				tess.xyz[n + 1][0] = 16.0f; tess.xyz[n + 1][1] = 0.0f;  tess.xyz[n + 1][2] = 0.0f;
				tess.xyz[n + 2][0] = 16.0f; tess.xyz[n + 2][1] = 16.0f; tess.xyz[n + 2][2] = 0.0f;
				tess.xyz[n + 3][0] = 0.0f;  tess.xyz[n + 3][1] = 16.0f; tess.xyz[n + 3][2] = 0.0f;
				tess.texCoords[n + 0][0][0] = 0.0f; tess.texCoords[n + 0][0][1] = 0.0f;
				tess.texCoords[n + 1][0][0] = 1.0f; tess.texCoords[n + 1][0][1] = 0.0f;
				tess.texCoords[n + 2][0][0] = 1.0f; tess.texCoords[n + 2][0][1] = 1.0f;
				tess.texCoords[n + 3][0][0] = 0.0f; tess.texCoords[n + 3][0][1] = 1.0f;
				for ( int v = 0; v < 4; ++v ) {
					tess.vertexColors[n + v][0] = 255;
					tess.vertexColors[n + v][1] = 255;
					tess.vertexColors[n + v][2] = 255;
					tess.vertexColors[n + v][3] = 255;
				}
				tess.indexes[idx + 0] = n + 0;
				tess.indexes[idx + 1] = n + 3;
				tess.indexes[idx + 2] = n + 2;
				tess.indexes[idx + 3] = n + 0;
				tess.indexes[idx + 4] = n + 2;
				tess.indexes[idx + 5] = n + 1;
				tess.numVertexes += 4;
				tess.numIndexes += 6;
				RB_EndSurface();
			};

			std::vector<byte> buf64a( 64 * 64 * 4, 0x40 );
			std::vector<byte> buf64b( 64 * 64 * 4, 0x80 );
			std::vector<byte> buf128( 128 * 128 * 4, 0xC0 );

			RE_UploadCinematic( 64, 64, buf64a.data(), 0, qtrue );
			drawScratchQuad();
			RE_UploadCinematic( 64, 64, buf64b.data(), 0, qtrue );
			drawScratchQuad();
			RE_UploadCinematic( 128, 128, buf128.data(), 0, qtrue );
			drawScratchQuad();

			CL_RefPrintf( PRINT_ALL, "scratch0_test: 64x64 -> 64x64 -> 128x128 ok\n" );
		}
	}

	// The last surface of the frame has been ended above, so the wireframe
	// count is complete. See R_TrisCount_f.
	R_TrisCountEndFrame();

	vk_end_frame();

	if ( backEnd.doneSurfaces && !glState.finishCalled ) {
		vk_queue_wait_idle();
	}

	if (backEnd.screenshotMask && vk.cmd->waitForFence) {
		if (backEnd.screenshotMask & SCREENSHOT_TGA && backEnd.screenshotTGA[0]) {
			R_TakeScreenshot(0, 0, gls.captureWidth, gls.captureHeight, backEnd.screenshotTGA);
			if (!backEnd.screenShotTGAsilent) {
				CL_RefPrintf(PRINT_ALL, "Wrote %s\n", backEnd.screenshotTGA);
			}
		}
		if (backEnd.screenshotMask & SCREENSHOT_JPG && backEnd.screenshotJPG[0]) {
			R_TakeScreenshotJPEG(0, 0, gls.captureWidth, gls.captureHeight, backEnd.screenshotJPG);
			if (!backEnd.screenShotJPGsilent) {
				CL_RefPrintf(PRINT_ALL, "Wrote %s\n", backEnd.screenshotJPG);
			}
		}
		if (backEnd.screenshotMask & SCREENSHOT_PNG && backEnd.screenshotPNG[0]) {
			R_TakeScreenshotPNG(0, 0, gls.captureWidth, gls.captureHeight, backEnd.screenshotPNG);
			if (!backEnd.screenShotPNGsilent) {
				CL_RefPrintf(PRINT_ALL, "Wrote %s\n", backEnd.screenshotPNG);
			}
		}
		if (backEnd.screenshotMask & SCREENSHOT_AVI) {
		}

		backEnd.screenshotJPG[0] = '\0';
		backEnd.screenshotTGA[0] = '\0';
		backEnd.screenshotPNG[0] = '\0';
		backEnd.screenshotMask = 0;
	}

	vk_present_frame();

	backEnd.projection2D = qfalse;
	backEnd.doneSurfaces = qfalse;
	backEnd.doneBloom = qfalse;
	backEnd.doneDof = qfalse;
	backEnd.doneForceSight = qfalse;
	backEnd.doneUnderwater = qfalse;
	backEnd.doneMotionBlur = qfalse;
	backEnd.doneGodRays = qfalse;
	backEnd.doneTonemap = qfalse;
	backEnd.doneHdrStats = qfalse;
	backEnd.doneOverbright = qfalse;
	//backEnd.drawConsole = qfalse;

	return (const void *)(cmd + 1);
}

const void	*RB_WorldEffects( const void *data )
{
	const drawBufferCommand_t	*cmd;

	cmd = (const drawBufferCommand_t *)data;

	// Always flush the tess buffer
	if ( tess.shader && tess.numIndexes )
		RB_EndSurface();

	RB_RenderWorldEffects();

	if ( tess.shader )
		RB_BeginSurface( tess.shader, tess.fogNum, 0 );

	return (const void *)(cmd + 1);
}

/*
=============
RB_ClearColor
=============
*/
static const void *RB_ClearColor( const void *data )
{
	const clearColorCommand_t* cmd = (const clearColorCommand_t*)data;

	backEnd.projection2D = qtrue;

	if ( r_fastsky->integer )
		vk_clear_color_attachments( (float*)tr.clearColor );
	else
		vk_clear_color_attachments( (float*)tr.world->fogs[tr.world->globalFog].color );

	backEnd.projection2D = qfalse;

	return (const void*)(cmd + 1);
}

#ifdef VK_CUBEMAP
/*
=============
RB_PrefilterEnvMap
=============
*/
static const void *RB_PrefilterEnvMap( const void *data )
{
	const convolveCubemapCommand_t *cmd = (const convolveCubemapCommand_t *)data;

	// finish any 2D drawing if needed
	if ( tess.numIndexes )
		RB_EndSurface();

	vk_set_2d();

	Com_Printf("prefilter cubemaps\n");

	if ( !cmd->cubemap->prefiltered_image )
		cmd->cubemap->prefiltered_image = R_CreateImage( 
			va("cubemap prefitlered - %s", cmd->cubemap->name ), 
			NULL, REF_CUBEMAP_SIZE, REF_CUBEMAP_SIZE, 
			IMGFLAG_CUBEMAP | IMGFLAG_MIPMAP, 
			VK_FORMAT_R16G16B16A16_SFLOAT, 0 );
	
	if ( !cmd->cubemap->irradiance_image )
		cmd->cubemap->irradiance_image = R_CreateImage( 
			va("cubemap irradiance - %s", cmd->cubemap->name ), 
			NULL, REF_CUBEMAP_IRRADIANCE_SIZE, REF_CUBEMAP_IRRADIANCE_SIZE, 
			IMGFLAG_CUBEMAP | IMGFLAG_MIPMAP, 
			VK_FORMAT_R32G32B32A32_SFLOAT, 0 );

#ifdef _DEBUG
	assert( cmd->cubemap->irradiance_image );
	assert( cmd->cubemap->prefiltered_image );
#endif

	vk_generate_cubemaps( cmd->cubemap );

	return (const void *)(cmd + 1);
}
#endif
/*
====================
RB_ExecuteRenderCommands
====================
*/
extern const void *R_DrawWireframeAutomap( const void *data ); //tr_world.cpp
void RB_ExecuteRenderCommands( const void *data ) {
	if ( vk.device == VK_NULL_HANDLE ) {
		R_DfoBeginFrame();
		backEnd.doneSurfaces = qfalse;
		backEnd.pc.msec = 0;
		return;
	}

	// The back end: turning the sorted list into recorded commands.
	DF3_PROFILE_SCOPE( JP_RECORD );

	int		t1, t2;

	t1 = Sys_Milliseconds2()*Cvar_VariableValue( "timescale" );

	while ( 1 ) {
		data = PADP(data, sizeof(void *));

		switch ( *(const int *)data ) {
		case RC_SET_COLOR:
			data = RB_SetColor( data );
			break;
		case RC_STRETCH_PIC:
			data = RB_StretchPic( data );
			break;
		case RC_MESH_2D:
			data = RB_Mesh2D( data );
			break;
		case RC_SCISSOR:
			data = RB_Scissor( data );
			break;
		case RC_2D_SPACE:
			data = RB_Set2DSpace( data );
			break;
		case RC_DISSOLVE:
			data = RB_Dissolve( data );
			break;
		case RC_ROTATE_PIC:
			data = RB_RotatePic( data );
			break;
		case RC_ROTATE_PIC2:
			data = RB_RotatePic2( data );
			break;
		case RC_DRAW_SURFS:
			data = RB_DrawSurfs( data );
			break;
		case RC_DRAW_BUFFER:
			data = RB_DrawBuffer( data );
			break;
		case RC_SWAP_BUFFERS:
			data = RB_SwapBuffers( data );
			break;
		case RC_VIDEOFRAME:
			data = (const void *)( (const videoFrameCommand_t *)data + 1 );
			break;
		case RC_WORLD_EFFECTS:
			data = RB_WorldEffects( data );
			break;
		case RC_AUTO_MAP:
			data = R_DrawWireframeAutomap(data);
			break;
#ifdef VK_CUBEMAP
		case RC_CONVOLVECUBEMAP:
			data = RB_PrefilterEnvMap( data );
			break;
#endif
		case RC_CLEARCOLOR:
			data = RB_ClearColor(data);
			break;
		case RC_END_OF_LIST:
		default:
			// stop rendering
			vk_end_frame();
			t2 = Sys_Milliseconds2()*Cvar_VariableValue( "timescale" );
			backEnd.pc.msec = t2 - t1;
			return;
		}
	}

}