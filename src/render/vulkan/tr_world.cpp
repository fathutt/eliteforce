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
#include "tr_dfw.h"
#include "../../core/profile.h"
#include "tr_sun_shadow.h"

inline void Q_CastShort2Float( float *f, const short *s )
{
	*f = ((float)*s);
}

/*
=================
R_CullTriSurf

Returns true if the grid is completely culled away.
Also sets the clipped hint bit in tess
=================
*/
static qboolean	R_CullTriSurf( srfTriangles_t *cv ) {
	int 	boxCull;

	boxCull = R_CullLocalBox( cv->bounds );

	if ( boxCull == CULL_OUT ) {
		return qtrue;
	}
	return qfalse;
}

/*
=================
R_CullGrid

Returns true if the grid is completely culled away.
Also sets the clipped hint bit in tess
=================
*/
static qboolean	R_CullGrid( srfGridMesh_t *cv, int entityNum ) {
	int 	boxCull;
	int 	sphereCull;

	if ( r_nocurves->integer ) {
		return qtrue;
	}

	if ( entityNum != REFENTITYNUM_WORLD ) {
		sphereCull = R_CullLocalPointAndRadius( cv->localOrigin, cv->meshRadius );
	} else {
		sphereCull = R_CullPointAndRadius( cv->localOrigin, cv->meshRadius );
	}
	boxCull = CULL_OUT;

	// check for trivial reject
	if ( sphereCull == CULL_OUT )
	{
		tr.pc.c_sphere_cull_patch_out++;
		return qtrue;
	}
	// check bounding box if necessary
	else if ( sphereCull == CULL_CLIP )
	{
		tr.pc.c_sphere_cull_patch_clip++;

		boxCull = R_CullLocalBox( cv->meshBounds );

		if ( boxCull == CULL_OUT )
		{
			tr.pc.c_box_cull_patch_out++;
			return qtrue;
		}
		else if ( boxCull == CULL_IN )
		{
			tr.pc.c_box_cull_patch_in++;
		}
		else
		{
			tr.pc.c_box_cull_patch_clip++;
		}
	}
	else
	{
		tr.pc.c_sphere_cull_patch_in++;
	}

	return qfalse;
}

/*
================
R_CullSurface

Tries to back face cull surfaces before they are lighted or
added to the sorting list.

This will also allow mirrors on both sides of a model without recursion.
================
*/
static qboolean	R_CullSurface( surfaceType_t *surface, shader_t *shader, int entityNum ) {
	srfSurfaceFace_t *sface;
	float			d;

	if ( r_nocull->integer ) {
		return qfalse;
	}

	if ( *surface == SF_GRID ) {
		return R_CullGrid( (srfGridMesh_t *)surface, entityNum );
	}

	if ( *surface == SF_TRIANGLES ) {
		return R_CullTriSurf( (srfTriangles_t *)surface );
	}

	if ( *surface != SF_FACE ) {
		return qfalse;
	}

	if ( shader->cullType == CT_TWO_SIDED ) {
		return qfalse;
	}

	// face culling
	if ( !r_facePlaneCull->integer ) {
		return qfalse;
	}

	sface = ( srfSurfaceFace_t * ) surface;

	if (r_cullRoofFaces->integer)
	{ //Very slow, but this is only intended for taking shots for automap images.
		if (sface->plane.normal[2] > 0.0f &&
			sface->numPoints > 0)
		{ //it's facing up I guess
			static int i;
			static trace_t tr;
			static vec3_t basePoint;
			static vec3_t endPoint;
			static vec3_t nNormal;
			static vec3_t v;

			//The fact that this point is in the middle of the array has no relation to the
			//orientation in the surface outline.
			basePoint[0] = sface->points[sface->numPoints/2][0];
			basePoint[1] = sface->points[sface->numPoints/2][1];
			basePoint[2] = sface->points[sface->numPoints/2][2];
			basePoint[2] += 2.0f;

			//the endpoint will be 8192 units from the chosen point
			//in the direction of the surface normal

			//just go straight up I guess, for now (slight hack)
			VectorSet(nNormal, 0.0f, 0.0f, 1.0f);
			VectorMA(basePoint, 8192.0f, nNormal, endPoint);

			R_EngineBoxTrace( &tr, basePoint, endPoint, NULL, NULL, (CONTENTS_SOLID|CONTENTS_TERRAIN) );

			if (!tr.startsolid &&
				!tr.allsolid &&
				(tr.fraction == 1.0f || (tr.surfaceFlags & SURF_NOIMPACT)))
			{ //either hit nothing or sky, so this surface is near the top of the level I guess. Or the floor of a really tall room, but if that's the case we're just screwed.
				VectorSubtract(basePoint, tr.endpos, v);
				if (tr.fraction == 1.0f || VectorLength(v) < r_roofCullCeilDist->value)
				{ //ignore it if it's not close to the top, unless it just hit nothing
					//Let's try to dig back into the brush based on the negative direction of the plane,
					//and if we pop out on the other side we'll see if it's ground or not.
					i = 4;
					VectorCopy(sface->plane.normal, nNormal);
					VectorInverse(nNormal);

					while (i < 4096)
					{
						VectorMA(basePoint, i, nNormal, endPoint);
						R_EngineBoxTrace( &tr, endPoint, endPoint, NULL, NULL, (CONTENTS_SOLID|CONTENTS_TERRAIN) );
						if (!tr.startsolid &&
							!tr.allsolid &&
							tr.fraction == 1.0f)
						{ //in the clear
							break;
						}
						i++;
					}
					if (i < 4096)
					{ //Make sure we got into clearance
						VectorCopy(endPoint, basePoint);
						basePoint[2] -= 2.0f;

						//just go straight down I guess, for now (slight hack)
						VectorSet(nNormal, 0.0f, 0.0f, -1.0f);
						VectorMA(basePoint, 4096.0f, nNormal, endPoint);

						//trace a second time from the clear point in the inverse normal direction of the surface.
						//If we hit something within a set amount of units, we will assume it's a bridge type object
						//and leave it to be drawn. Otherwise we will assume it is a roof or other obstruction and
						//cull it out.
						R_EngineBoxTrace( &tr, basePoint, endPoint, NULL, NULL, (CONTENTS_SOLID|CONTENTS_TERRAIN) );

						if (!tr.startsolid &&
							!tr.allsolid &&
							(tr.fraction != 1.0f && !(tr.surfaceFlags & SURF_NOIMPACT)))
						{ //if we hit nothing or a noimpact going down then this is probably "ground".
							VectorSubtract(basePoint, tr.endpos, endPoint);
							if (VectorLength(endPoint) > r_roofCullCeilDist->value)
							{ //128 (by default) is our maximum tolerance, above that will be removed
								return qtrue;
							}
						}
					}
				}
			}
		}
	}

	d = DotProduct (tr.ori.viewOrigin, sface->plane.normal);

	// don't cull exactly on the plane, because there are levels of rounding
	// through the BSP, ICD, and hardware that may cause pixel gaps if an
	// epsilon isn't allowed here
	if ( shader->cullType == CT_FRONT_SIDED ) {
		if ( d < sface->plane.dist - 8 ) {
			return qtrue;
		}
	} else {
		if ( d > sface->plane.dist + 8 ) {
			return qtrue;
		}
	}

	return qfalse;
}

#ifdef USE_PMLIGHT
qboolean R_LightCullBounds( const dlight_t *dl, const vec3_t mins, const vec3_t maxs )
{
	if (dl->linear) {
		if (dl->transformed[0] - dl->radius > maxs[0] && dl->transformed2[0] - dl->radius > maxs[0])
			return qtrue;
		if (dl->transformed[0] + dl->radius < mins[0] && dl->transformed2[0] + dl->radius < mins[0])
			return qtrue;

		if (dl->transformed[1] - dl->radius > maxs[1] && dl->transformed2[1] - dl->radius > maxs[1])
			return qtrue;
		if (dl->transformed[1] + dl->radius < mins[1] && dl->transformed2[1] + dl->radius < mins[1])
			return qtrue;

		if (dl->transformed[2] - dl->radius > maxs[2] && dl->transformed2[2] - dl->radius > maxs[2])
			return qtrue;
		if (dl->transformed[2] + dl->radius < mins[2] && dl->transformed2[2] + dl->radius < mins[2])
			return qtrue;

		return qfalse;
	}

	if (dl->transformed[0] - dl->radius > maxs[0])
		return qtrue;
	if (dl->transformed[0] + dl->radius < mins[0])
		return qtrue;

	if (dl->transformed[1] - dl->radius > maxs[1])
		return qtrue;
	if (dl->transformed[1] + dl->radius < mins[1])
		return qtrue;

	if (dl->transformed[2] - dl->radius > maxs[2])
		return qtrue;
	if (dl->transformed[2] + dl->radius < mins[2])
		return qtrue;

	return qfalse;
}

static qboolean R_LightCullFace( const srfSurfaceFace_t *face, const dlight_t *dl )
{
	float d = DotProduct(dl->transformed, face->plane.normal) - face->plane.dist;
	if (dl->linear)
	{
		float d2 = DotProduct(dl->transformed2, face->plane.normal) - face->plane.dist;
		if ((d < -dl->radius) && (d2 < -dl->radius))
			return qtrue;
		if ((d > dl->radius) && (d2 > dl->radius))
			return qtrue;
	}
	else
	{
		if ((d < -dl->radius) || (d > dl->radius))
			return qtrue;
	}

	return qfalse;
}

static qboolean R_LightCullSurface( const surfaceType_t *surface, const dlight_t *dl )
{
	switch (*surface) {
	case SF_FACE:
		return R_LightCullFace((const srfSurfaceFace_t*)surface, dl);
	case SF_GRID: {
		const srfGridMesh_t* grid = (const srfGridMesh_t*)surface;
		return R_LightCullBounds(dl, grid->meshBounds[0], grid->meshBounds[1]);
	}
	case SF_TRIANGLES: {
		const srfTriangles_t* tris = (const srfTriangles_t*)surface;
		return R_LightCullBounds(dl, tris->bounds[0], tris->bounds[1]);
	}
	default:
		return qfalse;
	};
}
#endif // USE_PMLIGHT

#ifdef _ALT_AUTOMAP_METHOD
static bool tr_drawingAutoMap = false;
#endif
static float g_playerHeight = 0.0f;

/*
======================
R_AddWorldSurface
======================
*/
static void R_AddWorldSurface( msurface_t *surf, const trRefEntity_t *entity,
	int entityNum, qboolean noViewCount = qfalse )
{
	if ( !noViewCount ) 
	{
		if ( surf->viewCount == tr.viewCount ) {
			return;
		}

		surf->viewCount = tr.viewCount;
		// FIXME: bmodel fog?
	}

	// try to cull before dlighting or adding
#ifdef _ALT_AUTOMAP_METHOD
	if (!tr_drawingAutoMap && R_CullSurface( surf->data, surf->shader ) )
#else
	if ( R_CullSurface( surf->data, surf->shader, entityNum ) )
#endif
	{
		return;
	}

#ifdef USE_PMLIGHT
	{
		surf->vcVisible = tr.viewCount;
		//R_AddDrawSurf( surf->data, surf->shader, surf->fogIndex, 0 );
		R_AddDrawSurf( surf->data, entityNum, surf->shader, surf->fogIndex, surf->cubemapIndex );

#if defined(USE_VBO_SS)
		if ( vk.vboWorldActive && r_surfaceSprites->integer && !( tr.refdef.rdflags & RDF_SKYBOXPORTAL ) )
		{
			for ( uint32_t i = 0, numSprites = surf->surface_sprites.num_stages; i < numSprites; ++i )
			{
				spriteStage_t *sprite_stage = surf->surface_sprites.stage + i;

				vk_ss_group_def_t group;
				Com_Memset(&group, 0, sizeof(group));
				group.shader		= sprite_stage->shader;
				group.ssbo_bits		= sprite_stage->sprite->ssbo_bits;
				group.surf_bits		= SS_PACK_SURF_BITS( entityNum, ( sprite_stage->vbo->index - 1 ), sprite_stage->fogIndex );

				vk_push_surface_sprites_cmd( &group, sprite_stage->firstInstance, sprite_stage->instanceCount );
			}
		}
#endif

		return;
	}
#endif // USE_PMLIGHT


#ifdef _ALT_AUTOMAP_METHOD
	if (tr_drawingAutoMap)
	{
	//	if (g_playerHeight != g_lastHeight ||
	//		!g_lastHeightValid)
		if (*surf->data == SF_FACE)
		{ //only do this if we need to
			bool completelyTransparent = true;
			int i = 0;
			srfSurfaceFace_t *face = (srfSurfaceFace_t *)surf->data;
			byte *indices = (byte *)(face + face->ofsIndices);
			float *point;
			vec3_t color;
			float alpha;
			float e;
			bool polyStarted = false;

			while (i < face->numIndices)
			{
				point = &face->points[indices[i]][0];

				//base the color on the elevation... for now, just check the first point height
				if (point[2] < g_playerHeight)
				{
					e = point[2]-g_playerHeight;
				}
				else
				{
					e = g_playerHeight-point[2];
				}
				if (e < 0.0f)
				{
					e = -e;
				}

				//set alpha and color based on relative height of point
				alpha = e/256.0f;
				e /= 512.0f;

				//cap color
				if (e > 1.0f)
				{
					e = 1.0f;
				}
				else if (e < 0.0f)
				{
					e = 0.0f;
				}
				VectorSet(color, e, 1.0f-e, 0.0f);

				//cap alpha
				if (alpha > 1.0f)
				{
					alpha = 1.0f;
				}
				else if (alpha < 0.0f)
				{
					alpha = 0.0f;
				}

				if (alpha != 1.0f)
				{ //this point is not entirely alpha'd out, so still draw the surface
					completelyTransparent = false;
				}

				if (!completelyTransparent)
				{
					if (!polyStarted)
					{
						qglBegin(GL_POLYGON);
						polyStarted = true;
					}

					qglColor4f(color[0], color[1], color[2], 1.0f-alpha);
					qglVertex3f(point[i], point[i], point[2]);
				}

				i++;
			}

			if (polyStarted)
			{
				qglEnd();
			}
		}
	}
	else
#endif
	{
		R_AddDrawSurf( surf->data, entityNum, surf->shader, surf->fogIndex, 0 );
	}
}

/*
=============================================================
	PM LIGHTING
=============================================================
*/
#ifdef USE_PMLIGHT
static void R_AddLitSurface( msurface_t *surf, const dlight_t *light, int entityNum )
{
	// since we're not worried about offscreen lights casting into the frustum (ATM !!!)
	// only add the "lit" version of this surface if it was already added to the view
	//if ( surf->viewCount != tr.viewCount )
	//	return;

	// Once per light, whichever list this ends up on. The marker and the light
	// cull moved above the two tests below when the caster list arrived: a
	// surface that fails them is still finished with for this light, and the
	// light cull is the one test both lists want.
	if (surf->lightCount == tr.lightCount)
		return;

	surf->lightCount = tr.lightCount;

	if (R_LightCullSurface(surf->data, light)) {
		tr.pc.c_lit_culls++;
		return;
	}

	// A CASTER, and neither of the tests below applies to one.
	//
	// Not the camera's frustum: what blocks the light is decided by where the
	// light is, and a wall between the lamp and the floor casts a shadow the
	// camera can see whether or not the wall itself is on screen. That was
	// SHD-09, and until it was fixed a shadow vanished when its caster left the
	// edge of the frame - which reads as a sampling defect and is not one.
	//
	// And not lightingStage: that asks whether a surface can be LIT, which a
	// blank wall cannot, and a blank wall blocks light exactly as well as a
	// painted one.
	if (tr.buildShadowLists) {
		R_AddShadowSurf(surf->data, entityNum, surf->shader, surf->fogIndex);
	}

	// surfaces that were faceculled will still have the current viewCount in vcBSP
	// because that's set to indicate that it's BEEN vis tested at all, to avoid
	// repeated vis tests, not whether it actually PASSED the vis test or not
	// only light surfaces that are GENUINELY visible, as opposed to merely in a visible LEAF
	if (surf->vcVisible != tr.viewCount) {
		return;
	}

	if (surf->shader->lightingStage < 0) {
		return;
	}

	R_AddLitSurf(surf->data, entityNum, surf->shader, surf->fogIndex);
}


// THE SUN'S CASCADES, GATHERED THE SAME WAY A LAMP'S CASTERS ARE.
//
// Everything here is already written. SunShadowFit hands back a centre and a
// radius, which is a sphere; R_RecursiveLightNode culls the world against an
// origin and a radius, which is the same sphere; and R_AddLitSurface puts what
// survives on shadowHead. So a cascade is a dlight_t with those two fields
// filled in, and not one line of the walk changes.
//
// WHAT A CASCADE IS NOT is an entry in tr.viewParms.dlights. Everything
// downstream of that array LIGHTS a surface with what it finds there, and these
// must light nothing at all - the sun reaches the picture once, as a direction
// in the light UBO. Four lamps hanging in the air wherever the camera happened
// to be looking is what putting them in that array would draw.
//
// TWO HONEST LIMITS, both worth writing down rather than discovering:
//
// The walk is over PVS-visible nodes, because R_RecursiveLightNode tests
// visframe. A caster outside the camera's potentially visible set casts
// nothing. That is the same limit every dynamic light in this renderer already
// has, and the volume is fitted to the camera's own frustum, so what it costs
// is a caster standing in a room the player cannot see that would have thrown
// a shadow into one they can.
//
// And the gather is the sphere, not the sphere plus everything between it and
// the sun. r_sunShadowPad pulls the near plane back so that such a caster is
// not CLIPPED, but nothing puts it in the list in the first place unless its
// own bounds reach the sphere. A tall wall does; a thin ledge a long way up
// does not.
static void R_RecursiveLightNode( const mnode_t *node );

static void R_SetupSunCascades( void )
{
	float	splits[MAX_SUN_CASCADES + 1];
	float	corners[8][3];
	float	centre[3];
	float	radius;
	float	range, pad;
	int		count, i;

	tr.viewParms.num_sunCascades = 0;

	if ( !tr.buildShadowLists || vk.shadowMap.sunSlot < 0 )
		return;

	if ( r_sunLightWorld->value <= 0.0f || tr.world == NULL )
		return;

	// PBR-48: DF3 HDR baked lighting (bakerVersion >= 1) already carries the sun;
	// skip runtime sun cascades to match vk_update_light_constants and tr_light.cpp.
	if ( tr.world->dflBakerVersion >= 1u )
		return;

	// The same test the light UBO makes, and for the same reason: tr.sunLight
	// is never defaulted, so a map with no q3map_sun leaves it at zero and has
	// no sun to cast anything.
	if ( tr.sunLight[0] == 0.0f && tr.sunLight[1] == 0.0f && tr.sunLight[2] == 0.0f )
		return;

	count = r_sunShadowCascades->integer;

	if ( count < 1 )
		count = 1;
	if ( count > MAX_SUN_CASCADES )
		count = MAX_SUN_CASCADES;

	// NOT tr.viewParms.zFar, which in these maps is tens of thousands of units
	// of clipping distance rather than a distance anything stands at. Stretched
	// to it, three of the four cascades would cover empty air.
	range = r_sunShadowRange->value;

	if ( range < tr.viewParms.zNear * 4.0f )
		range = tr.viewParms.zNear * 4.0f;

	// CLAMPED TO zFar ONLY IF THERE IS ONE, and at this point in the frame
	// there usually is not.
	//
	// zFar is worked out from the visible bounds, and the walk that collects
	// those bounds is the one this function is called at the end of - so on the
	// first view of a frame it is still nought. Clamping to it unconditionally
	// made every cascade four units deep, four times over: the log said "4
	// slice(s) out to 0 units, splits 4 4 4 4 4" and the fill dutifully drew
	// four empty tiles. Nothing errored; there was simply no shadow, which is
	// the same picture as not having written any of this.
	if ( tr.viewParms.zFar > 0.0f && range > tr.viewParms.zFar )
		range = tr.viewParms.zFar;

	pad = r_sunShadowPad->value;

	SunShadowSplits( tr.viewParms.zNear, range, count,
		r_sunShadowLambda->value, splits );

	for ( i = 0; i <= count; i++ )
		tr.viewParms.sunCascadeSplit[i] = splits[i];

	// The furthest the orthographic projection can see, which the debug view
	// and the shader both need in order to turn its depth back into a distance.
	// Every cascade is built with the same near plane of nought, so one number
	// covers them all only if it is the biggest - and it is, because the last
	// cascade is the largest sphere.
	tr.viewParms.sunCascadeFar = 0.0f;

	for ( i = 0; i < count; i++ )
	{
		dlight_t	*dl = &tr.viewParms.sunCascade[i];
		float		depth;

		SunShadowSliceCorners( tr.viewParms.ori.origin,
			tr.viewParms.ori.axis[0], tr.viewParms.ori.axis[1],
			tr.viewParms.ori.axis[2],
			tr.viewParms.fovX, tr.viewParms.fovY,
			splits[i], splits[i + 1], corners );

		// 1: depth runs backwards (vk_local.h), and the cascades are drawn with
		// the same pipelines as everything else, so the same compare.
		SunShadowFit( corners, tr.sunDirection, (int)vk.shadowMap.tile, pad,
			1, tr.viewParms.sunCascadeView[i], tr.viewParms.sunCascadeProj[i],
			centre, &radius );

		depth = 2.0f * radius + pad;
		tr.viewParms.sunCascadeDepth[i] = depth;

		if ( depth > tr.viewParms.sunCascadeFar )
			tr.viewParms.sunCascadeFar = depth;

		Com_Memset( dl, 0, sizeof( *dl ) );
		VectorCopy( centre, dl->origin );
		VectorCopy( centre, dl->origin2 );
		VectorCopy( centre, dl->transformed );
		VectorCopy( centre, dl->transformed2 );
		dl->radius = radius;
		dl->linear = qfalse;
		dl->shadowSlot = -1;

		// The marker the whole walk dedupes on. One per cascade, because a
		// surface in two cascades has to be drawn into both - it is a caster in
		// each - and sharing the counter would put it in the first one only.
		tr.lightCount++;
		tr.light = dl;

		R_RecursiveLightNode( tr.world->nodes );
	}

	tr.viewParms.num_sunCascades = count;

	// Once per process, and it separates the same three failures the line above
	// the dlight loop separates: nothing collected, collected and never drawn,
	// drawn and nothing in front of the sun.
	{
		static qboolean	reported = qfalse;

		if ( !reported ) {
			const litSurf_t	*surf;
			int				casters = 0;

			reported = qtrue;

			for ( surf = tr.viewParms.sunCascade[0].shadowHead; surf; surf = surf->next )
				casters++;

			CL_RefPrintf( PRINT_ALL, "sun cascades: %i slice(s) out to %.0f units, "
				"%i caster(s) in the nearest, splits", count, range, casters );

			for ( i = 0; i <= count; i++ )
				CL_RefPrintf( PRINT_ALL, " %.0f", splits[i] );

			CL_RefPrintf( PRINT_ALL, "\n" );
		}
	}
}


static void R_AddDfwWorldSurfCb( msurface_t *surf ) {
	R_AddWorldSurface( surf, nullptr, REFENTITYNUM_WORLD );
}

static void R_AddDfwLitSurfCb( msurface_t *surf ) {
	R_AddLitSurface( surf, tr.light, REFENTITYNUM_WORLD );
}

static void R_RecursiveLightNode( const mnode_t *node )
{
	if ( tr.world && tr.world->dfw ) {
		R_DfwCollectLightSurfaces( tr.world, tr.light, R_AddDfwLitSurfCb );
		return;
	}
	qboolean	children[2];
	msurface_t	**mark;
	msurface_t	*surf;
	float d;
	int c;

	do {
		// if the node wasn't marked as potentially visible, exit
		if (node->visframe != tr.visCount)
			return;

		if (node->contents != CONTENTS_NODE)
			break;

		children[0] = children[1] = qfalse;

		d = DotProduct(tr.light->origin, node->plane->normal) - node->plane->dist;
		if (d > -tr.light->radius) {
			children[0] = qtrue;
		}
		if (d < tr.light->radius) {
			children[1] = qtrue;
		}

		if (tr.light->linear) {
			d = DotProduct(tr.light->origin2, node->plane->normal) - node->plane->dist;
			if (d > -tr.light->radius) {
				children[0] = qtrue;
			}
			if (d < tr.light->radius) {
				children[1] = qtrue;
			}
		}

		if (children[0] && children[1]) {
			R_RecursiveLightNode(node->children[0]);
			node = node->children[1];
		}
		else if (children[0]) {
			node = node->children[0];
		}
		else if (children[1]) {
			node = node->children[1];
		}
		else {
			return;
		}

	} while (1);

	tr.pc.c_lit_leafs++;

	// add the individual surfaces
	c = node->nummarksurfaces;
	mark = node->firstmarksurface;
	while (c--) {
		// the surface may have already been added if it spans multiple leafs
		surf = *mark;
		R_AddLitSurface( surf, tr.light, REFENTITYNUM_WORLD );
		mark++;
	}
}
#endif // USE_PMLIGHT

/*
=============================================================

	BRUSH MODELS

=============================================================
*/

/*
=================
R_AddBrushModelSurfaces
=================
*/
void R_AddBrushModelSurfaces ( trRefEntity_t *ent, int entityNum ) {
	bmodel_t		*bmodel;
	int				clip;
	const model_t	*pModel;
	dlight_t		*dl;
	int				i, s;

	pModel = R_GetModelByHandle( ent->e.hModel );

	bmodel = pModel->data.bmodel;

	clip = R_CullLocalBox( bmodel->bounds );
	if ( clip == CULL_OUT ) {
		return;
	}

#ifdef USE_PMLIGHT
	for ( s = 0; s < bmodel->numSurfaces; s++ ) {
		R_AddWorldSurface( bmodel->firstSurface + s, ent, entityNum, qtrue );
	}

#ifdef VK_DLIGHT_GPU
	// Same bargain as the world walk above: on the summed-lights path this loop
	// builds the caster list and nothing else, so it is worth running only when
	// something is going to read that list. A door swinging between a lamp and
	// the floor is a caster like any other.
	if ( vk.useGPUDLight && !tr.buildShadowLists )
		return;
#endif

	R_TransformDlights( tr.viewParms.num_dlights, tr.viewParms.dlights, &tr.ori );

	for ( i = 0; i < tr.viewParms.num_dlights; i++ ) {
		dl = &tr.viewParms.dlights[i];

		if ( !R_LightCullBounds( dl, bmodel->bounds[0], bmodel->bounds[1] ) ) {
			tr.lightCount++;
			tr.light = dl;

			for ( s = 0; s < bmodel->numSurfaces; s++ ) {
				R_AddLitSurface( bmodel->firstSurface + s, dl, entityNum );
			}
		}
	}
#endif
}

float GetQuadArea( vec3_t v1, vec3_t v2, vec3_t v3, vec3_t v4 )
{
	vec3_t	vec1, vec2, dis1, dis2;

	// Get area of tri1
	VectorSubtract( v1, v2, vec1 );
	VectorSubtract( v1, v4, vec2 );
	CrossProduct( vec1, vec2, dis1 );
	VectorScale( dis1, 0.25f, dis1 );

	// Get area of tri2
	VectorSubtract( v3, v2, vec1 );
	VectorSubtract( v3, v4, vec2 );
	CrossProduct( vec1, vec2, dis2 );
	VectorScale( dis2, 0.25f, dis2 );

	// Return addition of disSqr of each tri area
	return ( dis1[0] * dis1[0] + dis1[1] * dis1[1] + dis1[2] * dis1[2] +
				dis2[0] * dis2[0] + dis2[1] * dis2[1] + dis2[2] * dis2[2] );
}

void RE_GetBModelVerts( int bmodelIndex, vec3_t *verts, vec3_t normal )
{
	msurface_t			*surfs;
	srfSurfaceFace_t	*face;
	bmodel_t			*bmodel;
	model_t				*pModel;
	int					i;
	//	Not sure if we really need to track the best two candidates
	int					maxDist[2]={0,0};
	int					maxIndx[2]={0,0};
	int					dist = 0;
	float				dot1, dot2;

	pModel = R_GetModelByHandle( bmodelIndex );
	bmodel = pModel->data.bmodel;

	// Loop through all surfaces on the brush and find the best two candidates
	for ( i = 0 ; i < bmodel->numSurfaces; i++ )
	{
		surfs = bmodel->firstSurface + i;
		face = ( srfSurfaceFace_t *)surfs->data;

		// It seems that the safest way to handle this is by finding the area of the faces
		dist = GetQuadArea( face->points[0], face->points[1], face->points[2], face->points[3] );

		// Check against the highest max
		if ( dist > maxDist[0] )
		{
			// Shuffle our current maxes down
			maxDist[1] = maxDist[0];
			maxIndx[1] = maxIndx[0];

			maxDist[0] = dist;
			maxIndx[0] = i;
		}
		// Check against the second highest max
		else if ( dist >= maxDist[1] )
		{
			// just stomp the old
			maxDist[1] = dist;
			maxIndx[1] = i;
		}
	}

	// Hopefully we've found two best case candidates.  Now we should see which of these faces the viewer
	surfs = bmodel->firstSurface + maxIndx[0];
	face = ( srfSurfaceFace_t *)surfs->data;
	dot1 = DotProduct( face->plane.normal, tr.refdef.viewaxis[0] );

	surfs = bmodel->firstSurface + maxIndx[1];
	face = ( srfSurfaceFace_t *)surfs->data;
	dot2 = DotProduct( face->plane.normal, tr.refdef.viewaxis[0] );

	if ( dot2 < dot1 && dot2 < 0.0f )
	{
		i = maxIndx[1]; // use the second face
	}
	else if ( dot1 < dot2 && dot1 < 0.0f )
	{
		i = maxIndx[0]; // use the first face
	}
	else
	{ // Possibly only have one face, so may as well use the first face, which also should be the best one
		//i = rand() & 1; // ugh, we don't know which to use.  I'd hope this would never happen
		i = maxIndx[0]; // use the first face
	}

	surfs = bmodel->firstSurface + i;
	face = ( srfSurfaceFace_t *)surfs->data;

	for ( int t = 0; t < 4; t++ )
	{
		VectorCopy(	face->points[t], verts[t] );
	}
}

/*
=============================================================

	WORLD MODEL

=============================================================
*/

/*
=============================================================
WIREFRAME AUTOMAP GENERATION SYSTEM - BEGIN
=============================================================
*/
#ifndef _ALT_AUTOMAP_METHOD
typedef struct wireframeSurfPoint_s
{
	vec3_t					xyz;
	float					alpha;
	vec3_t					color;
} wireframeSurfPoint_t;

typedef struct wireframeMapSurf_s
{
	bool					completelyTransparent;

	int						numPoints;
	wireframeSurfPoint_t	*points;

	wireframeMapSurf_s		*next;
} wireframeMapSurf_t;

typedef struct wireframeMap_s
{
    wireframeMapSurf_t		*surfs;
} wireframeMap_t;

static wireframeMap_t g_autoMapFrame;
static wireframeMapSurf_t **g_autoMapNextFree = NULL;
static bool g_autoMapValid = false; //set to true of g_autoMapFrame is valid.

//get the next available wireframe automap surface. -rww
static inline wireframeMapSurf_t *R_GetNewWireframeMapSurf( void )
{
	wireframeMapSurf_t **next = &g_autoMapFrame.surfs;

	if (g_autoMapNextFree)
	{ //save us the time of going through the entire linked list from root
		next = g_autoMapNextFree;
	}

	while (*next)
	{ //iterate through until we find the next unused one
		next = &(*next)->next;
	}

	//allocate memory for it and pass it back
	(*next) = (wireframeMapSurf_t *)R_Z_Malloc(sizeof(wireframeMapSurf_t), TAG_ALL, qtrue);
	g_autoMapNextFree = &(*next)->next;
	return (*next);
}

//evaluate a surface, see if it is valid for being part of the
//wireframe map render. -rww
static inline void R_EvaluateWireframeSurf( msurface_t *surf )
{
	if (*surf->data == SF_FACE)
	{
		srfSurfaceFace_t *face = (srfSurfaceFace_t *)surf->data;
		float *points = &face->points[0][0];
		int numPoints = face->numIndices;
		int *indices = (int *)((byte *)face + face->ofsIndices);
		//byte *indices = (byte *)(face + face->ofsIndices);

		if (points && numPoints > 0)
		{ //we can add it
			int i = 0;
			wireframeMapSurf_t *nextSurf = R_GetNewWireframeMapSurf();

#if 0 //doing in realtime now
			float e;

			//base the color on the elevation... for now, just check the first point height
			if (points[2] < 0.0f)
			{
				e = -points[2];
			}
			else
			{
				e = points[2];
			}
			e /= 2048.0f;
			if (e > 1.0f)
			{
				e = 1.0f;
			}
			else if (e < 0.0f)
			{
				e = 0.0f;
			}
			VectorSet(color, e, 1.0f-e, 0.0f);
#endif

			//now go through the indices and add a point for each
			nextSurf->points = (wireframeSurfPoint_t *)R_Z_Malloc(sizeof(wireframeSurfPoint_t)*face->numIndices, TAG_ALL, qtrue);
			nextSurf->numPoints = face->numIndices;
			while (i < face->numIndices)
			{
				points = &face->points[indices[i]][0];
				VectorCopy(points, nextSurf->points[i].xyz);

				i++;
			}
		}
	}
	else if (*surf->data == SF_TRIANGLES)
	{
		//srfTriangles_t *surfTri = (srfTriangles_t *)surf->data;
		return; //not handled
	}
	else if (*surf->data == SF_GRID)
	{
		//srfGridMesh_t *gridMesh = (srfGridMesh_t *)surf->data;
		return; //not handled
	}
	else
	{ //...unknown type?
		return;
	}
}

#if 0
//see if any surfaces on the node are facing opposite directions
//using plane normals. -rww
static inline bool R_NodeHasOppositeFaces(mnode_t *node)
{
	int c, d;
	msurface_t *surf, *surf2, **mark, **mark2;
	srfSurfaceFace_t *face, *face2;
	vec3_t normalDif;

	mark = node->firstmarksurface;
	c = node->nummarksurfaces;

	while (c--)
	{
		surf = *mark;

		if (*surf->data != SF_FACE)
		{ //if this node is not entirely comprised of faces, I guess we shouldn't check it?
			return false;
		}

		face = (srfSurfaceFace_t *)surf->data;

		//go through other surfs and compare against this surf
		d = node->nummarksurfaces;
		mark2 = node->firstmarksurface;
		while (d--)
		{
			surf2 = *mark2;

			if (*surf2->data != SF_FACE)
			{
				return false;
			}
			face2 = (srfSurfaceFace_t *)surf2->data;
			//see if this normal has a drastic angular change
			VectorSubtract(face->plane.normal, face2->plane.normal, normalDif);
			if (VectorLength(normalDif) >= 1.8f)
			{
				return true;
			}

			mark2++;
		}
		mark++;
	}

	return false;
}
#endif

//recursively called for each node to go through the surfaces on that
//node and generate the wireframe map. -rww
static inline void R_RecursiveWireframeSurf( mnode_t *node )
{
	int c;
	msurface_t *surf, **mark;

	if (!node)
	{
		return;
	}

	while (1)
	{
		if (!node ||
			node->visframe != tr.visCount)
		{ //not valid, stop this chain of recursion
			return;
		}

		if ( node->contents != -1 )
		{
			break;
		}

		R_RecursiveWireframeSurf(node->children[0]);

		node = node->children[1];
	}

	// add the individual surfaces
	mark = node->firstmarksurface;
	c = node->nummarksurfaces;
	while (c--)
	{
		// the surface may have already been added if it
		// spans multiple leafs
		surf = *mark;
		R_EvaluateWireframeSurf(surf);
		mark++;
	}
}

//generates a wireframe model of the map for the automap view -rww
static void R_GenerateWireframeMap( mnode_t *baseNode )
{
	int i;

	//initialize data to all 0
	memset(&g_autoMapFrame, 0, sizeof(g_autoMapFrame));

	//take the hit for this frame, mark all of these things as visible
	//so we know which are valid for automap generation, but only the
	//ones that are facing outside the world! (well, ideally.)
	for (i = 0; i < tr.world->numnodes; i++)
	{
		if (tr.world->nodes[i].contents != CONTENTS_SOLID)
		{
#if 0 //doesn't work, I take it surfs on nodes are not related to surfs on brushes
			if (!R_NodeHasOppositeFaces(&tr.world->nodes[i]))
#endif
			{
				tr.world->nodes[i].visframe = tr.visCount;
			}
		}
	}

	//now start the recursive evaluation
	R_RecursiveWireframeSurf(baseNode);
}

//clear out the wireframe map data -rww
void R_DestroyWireframeMap( void )
{
	wireframeMapSurf_t *next;
	wireframeMapSurf_t *last;

	if (!g_autoMapValid)
	{ //not valid to begin with
		return;
	}

	next = g_autoMapFrame.surfs;
	while (next)
	{
		//free memory allocated for points on this surface
		R_Z_Free(next->points);

		//get the next surface
		last = next;
		next = next->next;

		//free memory for this surface
		R_Z_Free(last);
	}

	//invalidate everything
	memset(&g_autoMapFrame, 0, sizeof(g_autoMapFrame));
	g_autoMapValid = false;
	g_autoMapNextFree = NULL;
}

//save 3d automap data to file -rww
qboolean R_WriteWireframeMapToFile( void )
{
	fileHandle_t f;
	int requiredSize = 0;
	wireframeMapSurf_t *surf = g_autoMapFrame.surfs;
	byte *out, *rOut;

	//let's go through and see how much space we're going to need to stuff all this
	//data into
    while (surf)
	{
		//memory for each point
		requiredSize += sizeof(wireframeSurfPoint_t)*surf->numPoints;

		//memory for numPoints
		requiredSize += sizeof(int);

		surf = surf->next;
	}

	if (requiredSize <= 0)
	{ //nothing to do..?
		return qfalse;
	}


	f = FS_FOpenFileWrite("blahblah.bla", qtrue);
	if (!f)
	{ //can't create?
		return qfalse;
	}

	//allocate the memory we will need
    out = (byte *)R_Z_Malloc(requiredSize, TAG_ALL, qtrue);
	rOut = out;

	//now go through and put the data into the memory
	surf = g_autoMapFrame.surfs;
    while (surf)
	{
		memcpy(out, surf, (sizeof(wireframeSurfPoint_t)*surf->numPoints) + sizeof(int));

		//memory for each point
		out += sizeof(wireframeSurfPoint_t)*surf->numPoints;

		//memory for numPoints
		out += sizeof(int);

		surf = surf->next;
	}

	//now write the buffer, and close
	FS_Write(rOut, requiredSize, f);
	R_Z_Free(rOut);
	FS_FCloseFile(f);

	return qtrue;
}

//load 3d automap data from file -rww
qboolean R_GetWireframeMapFromFile( void )
{
	wireframeMapSurf_t *surfs, *rSurfs;
	wireframeMapSurf_t *newSurf;
	fileHandle_t f;
	int i = 0;
	int len;
	int stepBytes;

	len = FS_FOpenFileRead("blahblah.bla", &f, qfalse);
	if (!f || len <= 0)
	{ //it doesn't exist
		return qfalse;
	}

	surfs = (wireframeMapSurf_t *)R_Z_Malloc(len, TAG_ALL, qtrue);
	rSurfs = surfs;
	FS_Read(surfs, len, f);

	while (i < len)
	{
		newSurf = R_GetNewWireframeMapSurf();
		newSurf->points = (wireframeSurfPoint_t *)R_Z_Malloc(sizeof(wireframeSurfPoint_t)*surfs->numPoints, TAG_ALL, qtrue);

		//copy the surf data into the new surf
		//note - the surfs->points pointer is NOT pointing to valid memory, a pointer to that
		//pointer is actually what we want to use as the location of the point offsets.
		memcpy(newSurf->points, &surfs->points, sizeof(wireframeSurfPoint_t)*surfs->numPoints);
		newSurf->numPoints = surfs->numPoints;

		//the size of the point data, plus an int (the number of points)
		stepBytes = (sizeof(wireframeSurfPoint_t)*surfs->numPoints) + sizeof(int);
		i += stepBytes;

		//increment the pointer to the start of the next surface
		surfs = (wireframeMapSurf_t *)((byte *)surfs+stepBytes);
	}

	//it should end up being equal, if not something was wrong with this file.
	assert(i == len);

	FS_FCloseFile(f);
	R_Z_Free(rSurfs);
	return qtrue;
}

//create everything, after destroying any existing data -rww
qboolean R_InitializeWireframeAutomap( void )
{
	if (r_autoMapDisable && r_autoMapDisable->integer)
	{
		return qfalse;
	}

	if (tr.world &&
		tr.world->nodes)
	{
		R_DestroyWireframeMap();
#if 0 //file load-save
		if (!R_GetWireframeMapFromFile())
		{ //first try loading the data from a file. If there is none, generate it.
			R_GenerateWireframeMap(tr.world->nodes);

			//now write it to file, since we have generated it successfully.
			R_WriteWireframeMapToFile();
		}
#else //always generate
		R_GenerateWireframeMap(tr.world->nodes);
#endif
		g_autoMapValid = true;
	}

	return (qboolean)g_autoMapValid;
}
#endif //0
/*
=============================================================
WIREFRAME AUTOMAP GENERATION SYSTEM - END
=============================================================
*/

void R_AutomapElevationAdjustment( float newHeight )
{
	g_playerHeight = newHeight;
}

#ifdef _ALT_AUTOMAP_METHOD
//adjust the player height for gradient elevation colors -rww
qboolean R_InitializeWireframeAutomap(void)
{ //yoink
	return qtrue;
}
#endif

//draw the automap with the given transformation matrix -rww
#define QUADINFINITY			16777216
//static float g_lastHeight = 0.0f;
//static bool g_lastHeightValid = false;

const void *R_DrawWireframeAutomap( const void *data )
{
	const drawBufferCommand_t *cmd = (const drawBufferCommand_t *)data;
	//float e = 0.0f;
	//wireframeMapSurf_t *s = g_autoMapFrame.surfs;

	// TEMP
	return (const void*)(cmd + 1);
	
	
	if (!r_autoMap || !r_autoMap->integer)
	{
		return (const void *)(cmd + 1);
	}

#ifndef _ALT_AUTOMAP_METHOD
	if (!g_autoMapValid)
	{ //data is not valid, don't draw
		return (const void *)(cmd + 1);
	}
#endif

	return (const void *)(cmd + 1);
}

/*
================
R_RecursiveWorldNode
================
*/
static void R_RecursiveWorldNode( mnode_t *node, int planeBits ) {

	do
	{
#ifdef _ALT_AUTOMAP_METHOD
		if (tr_drawingAutoMap)
		{
			node->visframe = tr.visCount;
		}
#endif

		// if the node wasn't marked as potentially visible, exit
		if (node->visframe != tr.visCount)
		{
			return;
		}

		// if the bounding volume is outside the frustum, nothing
		// inside can be visible OPTIMIZE: don't do this all the way to leafs?

#ifdef _ALT_AUTOMAP_METHOD
		if ( !r_nocull->integer && !tr_drawingAutoMap )
#else
		if (!r_nocull->integer)
#endif
		{
			int		r;

			if ( planeBits & 1 ) {
				r = BoxOnPlaneSide(node->mins, node->maxs, &tr.viewParms.frustum[0]);
				if (r == 2) {
					return;						// culled
				}
				if ( r == 1 ) {
					planeBits &= ~1;			// all descendants will also be in front
				}
			}

			if ( planeBits & 2 ) {
				r = BoxOnPlaneSide(node->mins, node->maxs, &tr.viewParms.frustum[1]);
				if (r == 2) {
					return;						// culled
				}
				if ( r == 1 ) {
					planeBits &= ~2;			// all descendants will also be in front
				}
			}

			if ( planeBits & 4 ) {
				r = BoxOnPlaneSide(node->mins, node->maxs, &tr.viewParms.frustum[2]);
				if (r == 2) {
					return;						// culled
				}
				if ( r == 1 ) {
					planeBits &= ~4;			// all descendants will also be in front
				}
			}

			if ( planeBits & 8 ) {
				r = BoxOnPlaneSide(node->mins, node->maxs, &tr.viewParms.frustum[3]);
				if (r == 2) {
					return;						// culled
				}
				if ( r == 1 ) {
					planeBits &= ~8;			// all descendants will also be in front
				}
			}

		}

		if ( node->contents != -1 ) {
			break;
		}

		// recurse down the children, front side first
		R_RecursiveWorldNode (node->children[0], planeBits );

		// tail recurse
		node = node->children[1];

	} while ( 1 );

	{
		// leaf node, so add mark surfaces
		int			c;
		msurface_t	*surf, **mark;

		tr.pc.c_leafs++;

		// add to z buffer bounds
		if ( node->mins[0] < tr.viewParms.visBounds[0][0] ) {
			tr.viewParms.visBounds[0][0] = node->mins[0];
		}
		if ( node->mins[1] < tr.viewParms.visBounds[0][1] ) {
			tr.viewParms.visBounds[0][1] = node->mins[1];
		}
		if ( node->mins[2] < tr.viewParms.visBounds[0][2] ) {
			tr.viewParms.visBounds[0][2] = node->mins[2];
		}

		if ( node->maxs[0] > tr.viewParms.visBounds[1][0] ) {
			tr.viewParms.visBounds[1][0] = node->maxs[0];
		}
		if ( node->maxs[1] > tr.viewParms.visBounds[1][1] ) {
			tr.viewParms.visBounds[1][1] = node->maxs[1];
		}
		if ( node->maxs[2] > tr.viewParms.visBounds[1][2] ) {
			tr.viewParms.visBounds[1][2] = node->maxs[2];
		}

		// add the individual surfaces
		mark = node->firstmarksurface;
		c = node->nummarksurfaces;
		while (c--) {
			// the surface may have already been added if it
			// spans multiple leafs
			surf = *mark;
			R_AddWorldSurface( surf, nullptr, REFENTITYNUM_WORLD );
			mark++;
		}
	}

}

/*
===============
R_PointInLeaf
===============
*/
static mnode_t *R_PointInLeaf( const vec3_t p ) {
	mnode_t			*node;
	float			d;
	const cplane_t	*plane;

	if ( !tr.world ) {
		Com_Error (ERR_DROP, "R_PointInLeaf: bad model");
	}

	node = tr.world->nodes;
	while( 1 ) {
		if (node->contents != -1) {
			break;
		}
		plane = node->plane;
		d = DotProduct (p,plane->normal) - plane->dist;
		if (d > 0) {
			node = node->children[0];
		} else {
			node = node->children[1];
		}
	}

	return node;
}

/*
==============
R_ClusterPVS
==============
*/
static const byte *R_ClusterPVS ( int cluster ) {
	if (!tr.world || !tr.world->vis || cluster < 0 || cluster >= tr.world->numClusters ) {
		return tr.world->novis;
	}

	return tr.world->vis + cluster * tr.world->clusterBytes;
}

/*
=================
R_inPVS
=================
*/
qboolean R_inPVS( const vec3_t p1, const vec3_t p2, byte *mask ) {
	const mnode_t	*leaf;

	// The leaf lookup used to go out to the clipmap, through two refimport
	// entries single-player does not have. It does not need to: the renderer
	// has the same BSP loaded and rd-vanilla answers this from its own tree.
	// Two fewer engine calls, and the same answer.
	//
	// mask is ignored, as it was before - the caller's snapshot mask is not the
	// right one for this question, which is what the comment that used to sit
	// here said before overwriting it.
	(void)mask;

	if ( tr.world && tr.world->dfw ) {
		int c1 = R_DfwPointCluster( tr.world, p1 );
		if ( c1 < 0 )
			return qfalse;
		mask = CM_ClusterPVS( c1 );
		int c2 = R_DfwPointCluster( tr.world, p2 );
		if ( c2 < 0 )
			return qfalse;
		if ( mask && !( mask[c2 >> 3] & ( 1 << ( c2 & 7 ) ) ) )
			return qfalse;
		return qtrue;
	}

	// A point inside a solid leaf has cluster -1, and -1 >> 3 is -1 in C: the
	// row would be read one byte BEFORE its start. Both points need the guard,
	// not just one - the answer is supposed to be the same whichever way round
	// the caller passes them, and a one-sided check breaks that as well.
	leaf = R_PointInLeaf( p1 );
	if ( leaf->cluster < 0 )
		return qfalse;

	mask = CM_ClusterPVS( leaf->cluster );

	leaf = R_PointInLeaf( p2 );
	if ( leaf->cluster < 0 )
		return qfalse;

	if ( mask && !( mask[leaf->cluster >> 3] & ( 1 << ( leaf->cluster & 7 ) ) ) )
		return qfalse;

	return qtrue;
}

/*
===============
R_MarkLeaves

Mark the leaves and nodes that are in the PVS for the current
cluster
===============
*/
static void R_MarkLeaves ( void ) {
	const byte	*vis;
	mnode_t	*leaf, *parent;
	int		i;
	int		cluster;

	if ( tr.world && tr.world->dfw ) {
		if ( !r_lockpvs->integer ) {
			const int dfwCluster = R_DfwPointCluster( tr.world, tr.viewParms.pvsOrigin );
			tr.viewCluster = dfwCluster;
			if ( r_showcluster->modified || r_showcluster->integer ) {
				r_showcluster->modified = qfalse;
				if ( r_showcluster->integer ) {
					CL_RefPrintf( PRINT_ALL, "dfw cluster:%i\n", dfwCluster );
				}
			}
		}
		return;
	}

	// lockpvs lets designers walk around to determine the
	// extent of the current pvs
	if ( r_lockpvs->integer ) {
		return;
	}

	// current viewcluster
	leaf = R_PointInLeaf( tr.viewParms.pvsOrigin );
	cluster = leaf->cluster;

	// if the cluster is the same and the area visibility matrix
	// hasn't changed, we don't need to mark everything again

	// if r_showcluster was just turned on, remark everything
	if ( tr.viewCluster == cluster && !tr.refdef.areamaskModified
		&& !r_showcluster->modified ) {
		return;
	}

	if ( r_showcluster->modified || r_showcluster->integer ) {
		r_showcluster->modified = qfalse;
		if ( r_showcluster->integer ) {
			CL_RefPrintf( PRINT_ALL, "cluster:%i  area:%i\n", cluster, leaf->area );
		}
	}

	tr.visCount++;
	tr.viewCluster = cluster;

	if ( r_novis->integer || tr.viewCluster == -1 ) {
		for (i=0 ; i<tr.world->numnodes ; i++) {
			if (tr.world->nodes[i].contents != CONTENTS_SOLID) {
				tr.world->nodes[i].visframe = tr.visCount;
			}
		}
		return;
	}

	vis = R_ClusterPVS (tr.viewCluster);

	for (i=0,leaf=tr.world->nodes ; i<tr.world->numnodes ; i++, leaf++) {
		cluster = leaf->cluster;
		if ( cluster < 0 || cluster >= tr.world->numClusters ) {
			continue;
		}

		// check general pvs
		if ( !(vis[cluster>>3] & (1<<(cluster&7))) ) {
			continue;
		}

		// check for door connection
		if ( (tr.refdef.areamask[leaf->area>>3] & (1<<(leaf->area&7)) ) ) {
			continue;		// not visible
		}

		parent = leaf;
		do {
			if (parent->visframe == tr.visCount)
				break;
			parent->visframe = tr.visCount;
			parent = parent->parent;
		} while (parent);
	}
}

/*
=============
R_AddWorldSurfaces
=============
*/
void R_AddWorldSurfaces ( viewParms_t *viewParms, trRefdef_t *refdef ) {
	// The walk of the BSP, which is where culling actually happens. Nested
	// inside the scene zone above on purpose: the profiler counts depth, so a
	// view drawn through a portal adds to both rather than replacing either.
	DF3_PROFILE_SCOPE( JP_CULL );

#ifdef USE_PMLIGHT
	dlight_t* dl;
	int i;
#endif

	if ( !r_drawworld->integer ) {
		return;
	}

	if ( tr.refdef.rdflags & RDF_NOWORLDMODEL ) {
		return;
	}

	// determine which leaves are in the PVS / areamask
	R_MarkLeaves ();

	// clear out the visible min/max
	ClearBounds( tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );

	// perform frustum culling and add all the potentially visible surfaces
	// The name, not the number. These two lines used to read 32, which is what
	// MAX_DLIGHTS happens to be today - so the clamp is correct right now and
	// would silently stay at 32 after the constant is raised. That is the
	// failure mode backlog section 4 is aimed at: "we raised it and nothing
	// changed". Quake3e spells the name in both places; so do we.
	if ( tr.refdef.num_dlights > MAX_DLIGHTS ) {
		tr.refdef.num_dlights = MAX_DLIGHTS;
	}

	if ( tr.world->dfw ) {
		R_DfwAddWorldSurfaces( tr.world, R_AddDfwWorldSurfCb );
	} else {
		R_RecursiveWorldNode( tr.world->nodes, 15 );
	}

#ifdef USE_PMLIGHT
	// "transform" all the dlights so that dl->transformed is actually populated
	// (even though HERE it's == dl->origin) so we can always use R_LightCullBounds
	// instead of having copypasted versions for both world and local cases

	// Only the main view fills the shadow map - the screen map and the cubemap
	// faces are small and secondary, and RB_ShadowMapPass turns itself off for
	// them - so building caster lists for those views would be work nobody
	// reads. The condition is the same one the pass tests, said in the one
	// place the front end can see it.
	tr.buildShadowLists = ( vk.shadowMapActive && r_shadowMap->integer
		&& tr.viewParms.portalView == PV_NONE
		&& !( tr.refdef.rdflags & RDF_SKYBOXPORTAL ) ) ? qtrue : qfalse;

#ifdef VK_DLIGHT_GPU
	// THE WALK IS ABOUT TWO LISTS AND THE GPU PATH WANTS ONE OF THEM.
	//
	// This used to return here outright, and that was the whole of PBR-24: on
	// the path where the lights are summed in the fragment shader there is no
	// list of lit surfaces to build, so the walk looked like pure waste and was
	// skipped - and the CASTER list went with it. The shadow atlas was created,
	// the pass that fills it found dl->shadowHead empty on every light, and the
	// floor under a lamp came out flat grey while every line in the log said
	// shadows were on.
	//
	// The two lists were always separate: R_AddLitSurf returns immediately on
	// this path, so what follows builds the caster list and NOTHING else. What
	// is paid for is one walk of the world per light, and it is paid only when
	// the shadow map is on - which is the honest bargain, because a shadow map
	// cannot be filled without knowing what is in front of the light, and the
	// summed-lights path knows only where the lights are.
	//
	// So the return stays, and what it is conditional on changes: no shadow
	// lists to build means there is nothing here for this path to do.
	if ( vk.useGPUDLight && !tr.buildShadowLists )
		return;
#endif

	R_TransformDlights(tr.viewParms.num_dlights, tr.viewParms.dlights, &tr.viewParms.world);
	for (i = 0; i < tr.viewParms.num_dlights; i++)
	{
		dl = &tr.viewParms.dlights[i];
		dl->head = dl->tail = NULL;
		dl->shadowHead = dl->shadowTail = NULL;
		if (R_CullDlight(dl) == CULL_OUT) {
			tr.pc.c_light_cull_out++;
			continue;
		}
		tr.pc.c_light_cull_in++;
		tr.lightCount++;
		tr.light = dl;
		R_RecursiveLightNode(tr.world->nodes);

		// ONCE PER PROCESS, AND IT SEPARATES TWO FAILURES THAT LOOK THE SAME
		// FROM OUTSIDE.
		//
		// The back end prints its own line when it FILLS the atlas, and for
		// eight days that line said everything was fine while the picture had
		// no shadows in it - because the list this walk builds was never built
		// at all and the fill quietly did nothing. A frame with no shadow in it
		// cannot tell "nothing was collected" from "it was collected and the
		// pass never ran" from "it ran and nothing is in front of this light",
		// and those are three different defects in three different files.
		//
		// So the front end says what it collected, here, where it collected it.
		if ( tr.buildShadowLists ) {
			static qboolean	reported = qfalse;

			if ( !reported ) {
				const litSurf_t	*surf;
				int				casters = 0;

				reported = qtrue;

				for ( surf = dl->shadowHead; surf; surf = surf->next )
					casters++;

				CL_RefPrintf( PRINT_ALL, "shadow lists: %i caster(s) from the "
					"first light, lights summed %s\n", casters,
					vk.useGPUDLight ? "on the GPU" : "one pass each" );
			}
		}
	}

	// AFTER the lamps, because it uses tr.lightCount and the lamps are counting
	// on it too - and because a cascade is not one of them and must not be
	// walked by the loop above under any circumstances.
	R_SetupSunCascades();
#endif // USE_PMLIGHT
}
