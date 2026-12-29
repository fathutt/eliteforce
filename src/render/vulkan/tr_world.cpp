/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors
Copyright (C) 2026 DF3 Engine contributors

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
#include "tr_surface_sprite_cards.h"
#include "tr_sun_shadow.h"
#include "tr_char_shadows.h"
#include "../../core/jobs.h"

static qboolean R_CullCluster( const dfwCluster_t *cl )
{
	if ( r_nocull->integer )
		return qfalse;

	const int box = R_CullLocalBox( cl->bounds );
	if ( box == CULL_OUT )
	{
		tr.pc.c_box_cull_md3_out++;
		return qtrue;
	}
	if ( box == CULL_CLIP )
		tr.pc.c_box_cull_md3_clip++;
	else
		tr.pc.c_box_cull_md3_in++;
	return qfalse;
}

qboolean R_LightCullBounds( const dlight_t *dl, const vec3_t mins, const vec3_t maxs )
{
	if ( dl->linear )
	{
		if ( dl->transformed[0] - dl->radius > maxs[0] && dl->transformed2[0] - dl->radius > maxs[0] )
			return qtrue;
		if ( dl->transformed[0] + dl->radius < mins[0] && dl->transformed2[0] + dl->radius < mins[0] )
			return qtrue;

		if ( dl->transformed[1] - dl->radius > maxs[1] && dl->transformed2[1] - dl->radius > maxs[1] )
			return qtrue;
		if ( dl->transformed[1] + dl->radius < mins[1] && dl->transformed2[1] + dl->radius < mins[1] )
			return qtrue;

		if ( dl->transformed[2] - dl->radius > maxs[2] && dl->transformed2[2] - dl->radius > maxs[2] )
			return qtrue;
		if ( dl->transformed[2] + dl->radius < mins[2] && dl->transformed2[2] + dl->radius < mins[2] )
			return qtrue;

		return qfalse;
	}

	if ( dl->transformed[0] - dl->radius > maxs[0] )
		return qtrue;
	if ( dl->transformed[0] + dl->radius < mins[0] )
		return qtrue;

	if ( dl->transformed[1] - dl->radius > maxs[1] )
		return qtrue;
	if ( dl->transformed[1] + dl->radius < mins[1] )
		return qtrue;

	if ( dl->transformed[2] - dl->radius > maxs[2] )
		return qtrue;
	if ( dl->transformed[2] + dl->radius < mins[2] )
		return qtrue;

	return qfalse;
}

static void R_AddWorldCluster( dfwCluster_t *cl, int entityNum, qboolean noViewCount = qfalse )
{
	if ( !noViewCount )
	{
		if ( cl->viewCount == tr.viewCount )
			return;
		cl->viewCount = tr.viewCount;
	}

	if ( cl->lodCount == 0 || cl->lods[0].numIndexes == 0 )
		return;

	if ( R_CullCluster( cl ) )
		return;

	int fogIndex = cl->fogIndex;
	const int globalFog = ( tr.world && tr.world->globalFog > 0 ) ? tr.world->globalFog : 0;
	if ( R_GetActiveHeightFog( nullptr ) )
	{
		if ( globalFog > 0 && fogIndex == globalFog )
			fogIndex = 0;
	}
	else if ( fogIndex == 0 && globalFog > 0 )
	{
		fogIndex = globalFog;
	}

	R_AddDrawSurf( &cl->surfaceType, entityNum, cl->shader, fogIndex, cl->cubemapIndex );

#if defined(USE_VBO_SS)
	if ( vk.vboWorldActive && r_surfaceSprites->integer && !( tr.refdef.rdflags & RDF_SKYBOXPORTAL ) )
	{
		for ( uint32_t i = 0, numSprites = cl->surface_sprites.num_stages; i < numSprites; ++i )
		{
			spriteStage_t *sprite_stage = cl->surface_sprites.stage + i;
			if ( !sprite_stage->vbo || !sprite_stage->shader || !sprite_stage->sprite )
				continue;

			vk_ss_group_def_t group;
			Com_Memset( &group, 0, sizeof( group ) );
			group.shader = sprite_stage->shader;
			group.ssbo_bits = sprite_stage->sprite->ssbo_bits;
			group.surf_bits = SS_PACK_SURF_BITS( entityNum, ( sprite_stage->vbo->index - 1 ), sprite_stage->fogIndex );
			group.card_count = df3::surface_sprites::ResolveCardCount(
				sprite_stage->sprite->type,
				sprite_stage->sprite->facing,
				sprite_stage->sprite->cards,
				r_surfaceSpritesCards ? r_surfaceSpritesCards->integer : 2,
				SURFSPRITE_VERTICAL,
				SURFSPRITE_FACING_NORMAL );

			vk_push_surface_sprites_cmd( &group, sprite_stage->firstInstance, sprite_stage->instanceCount );
		}
	}
#endif
}

static void R_AddShadowCluster( dfwCluster_t *cl, const dlight_t *light, int entityNum )
{
	if ( cl->lightCount == tr.lightCount )
		return;
	cl->lightCount = tr.lightCount;

	if ( cl->lodCount == 0 || cl->lods[0].numIndexes == 0 )
		return;

	if ( R_LightCullBounds( light, cl->bounds[0], cl->bounds[1] ) )
	{
		tr.pc.c_lit_culls++;
		return;
	}

	if ( tr.buildShadowLists )
	{
		uint8_t faceMask = 0x3Fu;
		const bool isSunCascade =
			( ( light >= &tr.viewParms.sunCascade[0] &&
				light < &tr.viewParms.sunCascade[MAX_SUN_CASCADES] ) ||
			  light == &tr.viewParms.dynSunCascade );
		if ( !isSunCascade )
		{
			if ( entityNum == REFENTITYNUM_WORLD )
			{
				faceMask = ShadowCubeFaceMask( light->origin, cl->bounds[0], cl->bounds[1] );
			}
			else
			{
				// Brush submodel bounds are in entity-local space; transform AABB to world
				// via Arvo's method before testing against the world-space light cubemap.
				vec3_t wMin, wMax;
				VectorCopy( tr.ori.origin, wMin );
				VectorCopy( tr.ori.origin, wMax );
				for ( int a = 0; a < 3; a++ )
				{
					for ( int b = 0; b < 3; b++ )
					{
						const float e = tr.ori.axis[b][a] * cl->bounds[0][b];
						const float f = tr.ori.axis[b][a] * cl->bounds[1][b];
						if ( e < f )
						{
							wMin[a] += e;
							wMax[a] += f;
						}
						else
						{
							wMin[a] += f;
							wMax[a] += e;
						}
					}
				}
				faceMask = ShadowCubeFaceMask( light->origin, wMin, wMax );
			}
		}
		R_AddShadowSurf( &cl->surfaceType, entityNum, cl->shader, cl->fogIndex, faceMask );
	}
}

static void R_AddDfwWorldClusterCb( dfwCluster_t *cl )
{
	R_AddWorldCluster( cl, REFENTITYNUM_WORLD );
}

static void R_AddDfwShadowClusterCb( dfwCluster_t *cl )
{
	R_AddShadowCluster( cl, tr.light, REFENTITYNUM_WORLD );
}

static void R_SetupSunCascades( void )
{
	float	splits[MAX_SUN_CASCADES + 1];
	float	corners[8][3];
	float	centre[3];
	float	radius;
	float	range, pad;
	int		count, i;

	tr.viewParms.num_sunCascades = 0;
	tr.viewParms.hasDynSunShadow = qfalse;
	tr.viewParms.dynSunCascade.shadowHead = nullptr;
	tr.viewParms.dynSunCascade.shadowTail = nullptr;

	if ( !tr.buildShadowLists || vk.shadowMap.sunSlot < 0 )
		return;

	if ( r_sunLightWorld->value <= 0.0f || tr.world == nullptr )
		return;

	// ENG-44 (BUG-12): On baked HDR maps (dflBakerVersion >= 1), static world
	// shadows are already baked into lightmaps. Reserve free sunSlot tile #4
	// (base + MAX_SUN_CASCADES) for a tight, texel-snapped dynamic-only ortho
	// shadow map receiving characters, dynamic .dfo props, and moving bmodels.
	if ( tr.world->dflBakerVersion >= 1u && r_characterShadows && r_characterShadows->integer )
	{
		vec3_t skySunDir = { 0.0f, 0.0f, 0.0f };
		vec3_t skySunColor = { 0.0f, 0.0f, 0.0f };
		qboolean hasSun = R_DfwGetSkyParams( tr.world, skySunDir, skySunColor, nullptr, nullptr, nullptr );
		if ( !hasSun || ( skySunColor[0] <= 1e-4f && skySunColor[1] <= 1e-4f && skySunColor[2] <= 1e-4f ) )
		{
			VectorCopy( tr.sunDirection, skySunDir );
			VectorScale( tr.sunLight, 1.0f / 255.0f, skySunColor );
		}

		const float dirLen = VectorNormalize( skySunDir );
		const float strength = ( dirLen > 1e-4f && skySunDir[2] > 0.03f )
			? df3::char_shadows::ComputeBakedDynamicShadowStrength( skySunColor )
			: 0.0f;

		if ( strength > 0.01f )
		{
			vec3_t focusPos;
			VectorMA( tr.viewParms.ori.origin, 120.0f, tr.viewParms.ori.axis[0], focusPos );

			dlight_t *dynDl = &tr.viewParms.dynSunCascade;
			Com_Memset( dynDl, 0, sizeof( *dynDl ) );
			df3::char_shadows::FitDynamicSunShadowBox(
				focusPos, skySunDir, 480.0f, (int)vk.shadowMap.tile, 1024.0f,
				tr.viewParms.dynSunView, tr.viewParms.dynSunProj, &tr.viewParms.dynSunDepth,
				dynDl->origin, dynDl->origin2, &dynDl->radius );
			VectorCopy( dynDl->origin, dynDl->transformed );
			VectorCopy( dynDl->origin2, dynDl->transformed2 );
			dynDl->linear = qtrue;
			dynDl->shadowSlot = -1;

			VectorCopy( skySunDir, tr.viewParms.dynSunDir );
			tr.viewParms.dynSunStrength = strength;
			tr.viewParms.hasDynSunShadow = qtrue;
		}
	}

	// PBR-48 + VOL-27: DF3 HDR baked lighting (bakerVersion >= 1) already carries
	// the sun on opaque surfaces; skip runtime sun cascades unless godrays need them.
	if ( tr.world->dflBakerVersion >= 1u && !( r_godRays && r_godRays->integer ) )
		return;

	if ( tr.sunLight[0] == 0.0f && tr.sunLight[1] == 0.0f && tr.sunLight[2] == 0.0f )
		return;

	count = r_sunShadowCascades->integer;
	if ( count < 1 )
		count = 1;
	if ( count > MAX_SUN_CASCADES )
		count = MAX_SUN_CASCADES;

	range = r_sunShadowRange->value;
	if ( range < tr.viewParms.zNear * 4.0f )
		range = tr.viewParms.zNear * 4.0f;

	if ( tr.viewParms.zFar > 0.0f && range > tr.viewParms.zFar )
		range = tr.viewParms.zFar;

	pad = r_sunShadowPad->value;

	SunShadowSplits( tr.viewParms.zNear, range, count,
		r_sunShadowLambda->value, splits );

	for ( i = 0; i <= count; i++ )
		tr.viewParms.sunCascadeSplit[i] = splits[i];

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

		SunShadowFit( corners, tr.sunDirection, (int)vk.shadowMap.tile, pad,
			1, tr.viewParms.sunCascadeView[i], tr.viewParms.sunCascadeProj[i],
			centre, &radius );

		depth = 2.0f * radius + pad;
		tr.viewParms.sunCascadeDepth[i] = depth;

		if ( depth > tr.viewParms.sunCascadeFar )
			tr.viewParms.sunCascadeFar = depth;

		Com_Memset( dl, 0, sizeof( *dl ) );
		SunShadowCullBounds( centre, tr.sunDirection, radius, pad,
			dl->origin, dl->origin2, &dl->radius );
		VectorCopy( dl->origin, dl->transformed );
		VectorCopy( dl->origin2, dl->transformed2 );
		dl->linear = qtrue;
		dl->shadowSlot = -1;

		tr.lightCount++;
		tr.light = dl;

		R_DfwCollectLightSurfaces( tr.world, tr.light, R_AddDfwShadowClusterCb );
	}

	tr.viewParms.num_sunCascades = count;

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

/*
=============================================================

	INLINE SUBMODELS (*1..*N)

=============================================================
*/

void R_AddBrushModelSurfaces( trRefEntity_t *ent, int entityNum )
{
	if ( !tr.world || !tr.world->clusters )
		return;

	const model_t *pModel = R_GetModelByHandle( ent->e.hModel );
	bmodel_t *bmodel = pModel->data.bmodel;
	if ( !bmodel || bmodel->numClusters <= 0 )
		return;

	if ( R_CullLocalBox( bmodel->bounds ) == CULL_OUT )
		return;

	for ( int s = 0; s < bmodel->numClusters; s++ )
	{
		const int idx = bmodel->firstCluster + s;
		if ( idx >= 0 && idx < tr.world->numWorldClusters )
			R_AddWorldCluster( &tr.world->clusters[idx], entityNum, qtrue );
	}

	if ( !tr.buildShadowLists )
		return;

	R_TransformDlights( tr.viewParms.num_dlights, tr.viewParms.dlights, &tr.ori );

	for ( uint32_t i = 0; i < tr.viewParms.num_dlights; i++ )
	{
		dlight_t *dl = &tr.viewParms.dlights[i];

		if ( !R_LightCullBounds( dl, bmodel->bounds[0], bmodel->bounds[1] ) )
		{
			tr.lightCount++;
			tr.light = dl;

			for ( int s = 0; s < bmodel->numClusters; s++ )
			{
				const int idx = bmodel->firstCluster + s;
				if ( idx >= 0 && idx < tr.world->numWorldClusters )
					R_AddShadowCluster( &tr.world->clusters[idx], dl, entityNum );
			}
		}
	}

	// ENG-44: Moving inline brush entities (doors, lifts, platforms) also cast
	// sun shadows into active cascades and the baked-map dynamic sun tile.
	if ( tr.viewParms.num_sunCascades > 0 )
	{
		R_TransformDlights( tr.viewParms.num_sunCascades, tr.viewParms.sunCascade, &tr.ori );
		for ( int c = 0; c < tr.viewParms.num_sunCascades; c++ )
		{
			dlight_t *dl = &tr.viewParms.sunCascade[c];
			if ( !R_LightCullBounds( dl, bmodel->bounds[0], bmodel->bounds[1] ) )
			{
				tr.lightCount++;
				tr.light = dl;
				for ( int s = 0; s < bmodel->numClusters; s++ )
				{
					const int idx = bmodel->firstCluster + s;
					if ( idx >= 0 && idx < tr.world->numWorldClusters )
						R_AddShadowCluster( &tr.world->clusters[idx], dl, entityNum );
				}
			}
		}
	}

	if ( tr.viewParms.hasDynSunShadow )
	{
		dlight_t *dl = &tr.viewParms.dynSunCascade;
		R_TransformDlights( 1, dl, &tr.ori );
		if ( !R_LightCullBounds( dl, bmodel->bounds[0], bmodel->bounds[1] ) )
		{
			tr.lightCount++;
			tr.light = dl;
			for ( int s = 0; s < bmodel->numClusters; s++ )
			{
				const int idx = bmodel->firstCluster + s;
				if ( idx >= 0 && idx < tr.world->numWorldClusters )
					R_AddShadowCluster( &tr.world->clusters[idx], dl, entityNum );
			}
		}
	}
}

void RE_GetBModelVerts( int bmodelIndex, vec3_t *verts, vec3_t normal )
{
	const model_t *pModel = R_GetModelByHandle( bmodelIndex );
	const bmodel_t *bmodel = ( pModel && pModel->type == MOD_BRUSH ) ? pModel->data.bmodel : nullptr;
	if ( !bmodel || !verts )
		return;

	const vec3_t &mn = bmodel->bounds[0];
	const vec3_t &mx = bmodel->bounds[1];
	const float dx = mx[0] - mn[0];
	const float dy = mx[1] - mn[1];
	const float dz = mx[2] - mn[2];

	// Pick the largest AABB face axis, choosing the side facing the camera.
	const float areaYZ = dy * dz;
	const float areaXZ = dx * dz;
	const float areaXY = dx * dy;

	vec3_t faceNormal = { 0, 0, 1 };
	if ( areaYZ >= areaXZ && areaYZ >= areaXY )
	{
		const float sign = ( tr.refdef.viewaxis[0][0] <= 0.0f ) ? 1.0f : -1.0f;
		const float x = ( sign > 0.0f ) ? mx[0] : mn[0];
		VectorSet( faceNormal, sign, 0.0f, 0.0f );
		VectorSet( verts[0], x, mn[1], mn[2] );
		VectorSet( verts[1], x, mx[1], mn[2] );
		VectorSet( verts[2], x, mx[1], mx[2] );
		VectorSet( verts[3], x, mn[1], mx[2] );
	}
	else if ( areaXZ >= areaXY )
	{
		const float sign = ( tr.refdef.viewaxis[0][1] <= 0.0f ) ? 1.0f : -1.0f;
		const float y = ( sign > 0.0f ) ? mx[1] : mn[1];
		VectorSet( faceNormal, 0.0f, sign, 0.0f );
		VectorSet( verts[0], mn[0], y, mn[2] );
		VectorSet( verts[1], mx[0], y, mn[2] );
		VectorSet( verts[2], mx[0], y, mx[2] );
		VectorSet( verts[3], mn[0], y, mx[2] );
	}
	else
	{
		const float sign = ( tr.refdef.viewaxis[0][2] <= 0.0f ) ? 1.0f : -1.0f;
		const float z = ( sign > 0.0f ) ? mx[2] : mn[2];
		VectorSet( faceNormal, 0.0f, 0.0f, sign );
		VectorSet( verts[0], mn[0], mn[1], z );
		VectorSet( verts[1], mx[0], mn[1], z );
		VectorSet( verts[2], mx[0], mx[1], z );
		VectorSet( verts[3], mn[0], mx[1], z );
	}

	if ( normal )
		VectorCopy( faceNormal, normal );
}

void RE_ExtinguishScreenLightAt( const vec3_t origin, float radius )
{
	if ( !tr.world || !origin || radius <= 0.0f )
		return;

	const float rSq = radius * radius;
	if ( tr.world->screenLights && tr.world->numScreenLights > 0 )
	{
		for ( int i = 0; i < tr.world->numScreenLights; ++i )
		{
			auto &sl = tr.world->screenLights[i];
			const float dx = sl.origin[0] - origin[0];
			const float dy = sl.origin[1] - origin[1];
			const float dz = sl.origin[2] - origin[2];
			if ( dx * dx + dy * dy + dz * dz <= rSq )
			{
				sl.state = 2;
				if ( tr.world->clusters && sl.clusterIndex < (uint32_t)tr.world->numWorldClusters )
				{
					tr.world->clusters[sl.clusterIndex].crtState = 2;
				}
			}
		}
	}

	if ( tr.world->clusters && tr.world->numWorldClusters > 0 )
	{
		for ( int ci = 0; ci < tr.world->numWorldClusters; ++ci )
		{
			dfwCluster_t &cl = tr.world->clusters[ci];
			if ( !cl.shader || !cl.shader->isCrtScreen )
				continue;
			float dSq = 0.0f;
			for ( int k = 0; k < 3; ++k )
			{
				if ( origin[k] < cl.bounds[0][k] )
				{
					const float d = cl.bounds[0][k] - origin[k];
					dSq += d * d;
				}
				else if ( origin[k] > cl.bounds[1][k] )
				{
					const float d = origin[k] - cl.bounds[1][k];
					dSq += d * d;
				}
			}
			if ( dSq <= rSq )
			{
				cl.crtState = 2;
			}
		}
	}
}

/*
=================
R_inPVS
=================
*/
qboolean R_inPVS( const vec3_t p1, const vec3_t p2, byte *mask )
{
	(void)mask;
	if ( !tr.world || !tr.world->dfw )
		return qfalse;

	const int c1 = R_DfwPointCluster( tr.world, p1 );
	if ( c1 < 0 )
		return qfalse;
	const byte *pvs = CM_ClusterPVS( c1 );
	const int c2 = R_DfwPointCluster( tr.world, p2 );
	if ( c2 < 0 )
		return qfalse;
	if ( pvs && !( pvs[c2 >> 3] & ( 1 << ( c2 & 7 ) ) ) )
		return qfalse;
	return qtrue;
}

static void R_MarkLeaves( void )
{
	if ( !tr.world || !tr.world->dfw )
		return;
	if ( !r_lockpvs->integer )
	{
		const int dfwCluster = R_DfwPointCluster( tr.world, tr.viewParms.pvsOrigin );
		tr.viewCluster = dfwCluster;
		if ( r_showcluster->modified || r_showcluster->integer )
		{
			r_showcluster->modified = qfalse;
			if ( r_showcluster->integer )
				CL_RefPrintf( PRINT_ALL, "dfw cluster:%i\n", dfwCluster );
		}
	}
}

/*
=============
R_AddWorldSurfaces
=============
*/
void R_AddWorldSurfaces( viewParms_t *viewParms, trRefdef_t *refdef )
{
	(void)viewParms;
	(void)refdef;
	DF3_PROFILE_SCOPE( JP_CULL );

	if ( !r_drawworld->integer )
		return;

	if ( tr.refdef.rdflags & RDF_NOWORLDMODEL )
		return;

	if ( !tr.world || !tr.world->dfw )
		return;

	R_MarkLeaves();

	ClearBounds( tr.viewParms.visBounds[0], tr.viewParms.visBounds[1] );

	if ( tr.refdef.num_dlights > MAX_DLIGHTS )
		tr.refdef.num_dlights = MAX_DLIGHTS;

	R_DfwAddWorldSurfaces( tr.world, R_AddDfwWorldClusterCb );
	R_DfwAddInstanceSurfaces( tr.world );

	tr.buildShadowLists = ( vk.shadowMapActive && r_shadowMap->integer
		&& tr.viewParms.portalView == PV_NONE
		&& !( tr.refdef.rdflags & RDF_SKYBOXPORTAL ) ) ? qtrue : qfalse;

	if ( !tr.buildShadowLists )
		return;

	R_TransformDlights( tr.viewParms.num_dlights, tr.viewParms.dlights, &tr.viewParms.world );
	for ( uint32_t i = 0; i < tr.viewParms.num_dlights; i++ )
	{
		dlight_t *dl = &tr.viewParms.dlights[i];
		dl->shadowHead = dl->shadowTail = nullptr;
		if ( R_CullDlight( dl ) == CULL_OUT )
		{
			tr.pc.c_light_cull_out++;
			continue;
		}
		tr.pc.c_light_cull_in++;
		tr.lightCount++;
		tr.light = dl;
		R_DfwCollectLightSurfaces( tr.world, dl, R_AddDfwShadowClusterCb );

		{
			static qboolean reported = qfalse;
			if ( !reported )
			{
				const litSurf_t *surf;
				int casters = 0;
				reported = qtrue;
				for ( surf = dl->shadowHead; surf; surf = surf->next )
					casters++;
				CL_RefPrintf( PRINT_ALL, "shadow lists: %i caster(s) from the "
					"first light, lights summed on the GPU\n", casters );
			}
		}
	}

	R_SetupSunCascades();
}
