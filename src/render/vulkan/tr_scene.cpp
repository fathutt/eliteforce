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
#include "vk_fx.h"
#include "../../core/profile.h"

#include "tr_dfo.h"
#include "tr_thruster_mesh.h"
#include "tr_light_cookie.h"
#include "tr_pbr_specialty.h"

static	int			r_firstSceneDrawSurf;
static	int			r_firstSceneLitSurf;

int					r_numdlights;
static	int			r_firstSceneDlight;

static	int			r_numentities;
static	int			r_firstSceneEntity;

static	int			r_numpolys;
static	int			r_firstScenePoly;

static	int			r_numpolyverts;

int					skyboxportal;
int					drawskyboxportal;
//static int	r_frameCount;	// incremented every frame
/*
====================
R_InitNextFrame

====================
*/
void R_InitNextFrame( void ) {
	backEndData->commands.used = 0;

	r_firstSceneDrawSurf = 0;
	r_firstSceneLitSurf = 0;

	r_numdlights = 0;
	r_firstSceneDlight = 0;

	r_numentities = 0;
	r_firstSceneEntity = 0;

	r_numpolys = 0;
	r_firstScenePoly = 0;

	r_numpolyverts = 0;

	//r_frameCount++;
}

/*
====================
RE_ClearScene

====================
*/
void RE_ClearScene( void ) {
	r_firstSceneDlight = r_numdlights;
	r_firstSceneEntity = r_numentities;
	r_firstScenePoly = r_numpolys;
	RE_ClearFxInstances();

	// The goggles are asked for once per frame, so they have to be forgotten
	// once per frame too.
	tr.refdef.rdflags &= ~( RDF_doLAGoggles | RDF_doFullbright );
	tr.refdef.doLAGoggles = qfalse;
}

/*
===========================================================================

DISCRETE POLYS

===========================================================================
*/

/*
=====================
R_AddPolygonSurfaces

Adds all the scene's polys into this view's drawsurf list
=====================
*/
void R_AddPolygonSurfaces( const trRefdef_t *refdef ) {
	uint32_t	i;
	shader_t	*sh;
	srfPoly_t	*poly;

	for ( i = 0, poly = tr.refdef.polys; (int)i < tr.refdef.numPolys ; i++, poly++ ) {
		sh = R_GetShaderByHandle( poly->hShader );
		R_AddDrawSurf( (surfaceType_t *)poly, REFENTITYNUM_WORLD, sh, poly->fogIndex, 0 );
	}
}

/*
=====================
RE_AddPolyToScene

=====================
*/
void RE_AddPolyToScene( qhandle_t hShader, int numVerts, const polyVert_t *verts, int numPolys ) {
	srfPoly_t		*poly;
	int				i, j;
	int				fogIndex;
	const fog_t		*fog;
	vec3_t			bounds[2];

	if ( !tr.registered ) {
		return;
	}

	// Once, with the shape of the thing that was asked for, and then a count.
	if ( !hShader ) {
		static int reported = 0;
		static int suppressed = 0;

		if ( reported < 4 ) {
			reported++;
			CL_RefPrintf( PRINT_ALL, S_COLOR_YELLOW "WARNING: RE_AddPolyToScene: "
				"no shader for %i poly(s) of %i vert(s) - whatever asked for this "
				"is drawing nothing\n", numPolys, numVerts );
		} else if ( ++suppressed == 1 ) {
			CL_RefPrintf( PRINT_ALL, S_COLOR_YELLOW "WARNING: RE_AddPolyToScene: "
				"further shaderless polys will not be reported\n" );
		}
		return;
	}

	for ( j = 0; j < numPolys; j++ ) {
		if ( r_numpolyverts + numVerts >= max_polyverts || r_numpolys >= max_polys ) {
			static bool warned = false;
			static int lastWarn = 0;
			static int dropped = 0;
			dropped++;
			if ( !warned || abs( tr.refdef.time - lastWarn ) >= 1000 ) {
				CL_RefPrintf( PRINT_WARNING,
					"WARNING: RE_AddPolyToScene: scene overflow dropping polys (polys %i/%i, verts %i+%i/%i, dropped %i)\n",
					r_numpolys, max_polys, r_numpolyverts, numVerts, max_polyverts, dropped );
				warned = true;
				lastWarn = tr.refdef.time;
				dropped = 0;
			}
			return;
		}

		poly = &backEndData->polys[r_numpolys];
		poly->surfaceType = SF_POLY;
		poly->hShader = hShader;
		poly->numVerts = numVerts;
		poly->verts = &backEndData->polyVerts[r_numpolyverts];

		memcpy( poly->verts, &verts[numVerts*j], numVerts * sizeof( *verts ) );

		// done.
		r_numpolys++;
		r_numpolyverts += numVerts;

		// if no world is loaded
		if ( tr.world == nullptr ) {
			fogIndex = 0;
		}
		// see if it is in a fog volume
		else if ( tr.world->numfogs == 1 ) {
			fogIndex = 0;
		} else {
			// find which fog volume the poly is in
			VectorCopy( poly->verts[0].xyz, bounds[0] );
			VectorCopy( poly->verts[0].xyz, bounds[1] );
			for ( i = 1 ; i < poly->numVerts ; i++ ) {
				AddPointToBounds( poly->verts[i].xyz, bounds[0], bounds[1] );
			}
			for ( fogIndex = 1 ; fogIndex < tr.world->numfogs ; fogIndex++ ) {
				fog = &tr.world->fogs[fogIndex];
				if ( bounds[1][0] >= fog->bounds[0][0]
					&& bounds[1][1] >= fog->bounds[0][1]
					&& bounds[1][2] >= fog->bounds[0][2]
					&& bounds[0][0] <= fog->bounds[1][0]
					&& bounds[0][1] <= fog->bounds[1][1]
					&& bounds[0][2] <= fog->bounds[1][2] ) {
					break;
				}
			}
			if ( fogIndex == tr.world->numfogs ) {
				fogIndex = 0;
			}
		}
		poly->fogIndex = fogIndex;
	}
}

//=================================================================================

/*
=====================
RE_AddRefEntityToScene

=====================
*/
void RE_AddRefEntityToScene( const refEntity_t *ent ) {
	if ( !tr.registered ) {
		return;
	}

	if ( r_numentities >= MAX_REFENTITIES ) {
		static bool warned = false;
		static int lastWarn = 0;
		static int dropped = 0;
		dropped++;
		if ( !warned || abs( tr.refdef.time - lastWarn ) >= 1000 ) {
			CL_RefPrintf( PRINT_WARNING,
				"WARNING: RE_AddRefEntityToScene: scene overflow dropping refEntity (limit %i, dropped %i)\n",
				MAX_REFENTITIES, dropped );
			warned = true;
			lastWarn = tr.refdef.time;
			dropped = 0;
		}
		return;
	}

	/*if ( Q_isnan(ent->origin[0]) || Q_isnan(ent->origin[1]) || Q_isnan(ent->origin[2]) ) {
		static qboolean firstTime = qtrue;
		if (firstTime) {
			firstTime = qfalse;
			CL_RefPrintf( PRINT_WARNING, "RE_AddRefEntityToScene passed a refEntity which has an origin with a NaN component\n");
		}
		return;
	}*/

	assert(!ent || ent->renderfx >= 0);


#ifdef _DEBUG
	if (ent->reType == RT_MODEL)
	{
		//assert(ent->hModel || ent->ghoul2 || ent->customShader);
	}
#endif

	if ( (int)ent->reType < 0 || ent->reType >= RT_MAX_REF_ENTITY_TYPE ) {
		Com_Error( ERR_DROP, "RE_AddRefEntityToScene: bad reType %i", ent->reType );
	}

	backEndData->entities[r_numentities].e = *ent;
	backEndData->entities[r_numentities].lightingCalculated = qfalse;

	// ENG-58: Emit phase-locked dynamic light near ion thruster nozzle.
	if ( ent->reType == RT_THRUSTER && ent->shaderTexCoord[1] > 0.0f && ent->coneLength >= 0.25f ) {
		const float throttle = Com_Clamp( 0.05f, 1.5f, ( ent->shaderTexCoord[0] > 0.0f ) ? ent->shaderTexCoord[0] : 0.85f );
		const float flicker = df3::volumetric::EvalThrusterFlicker( tr.refdef.floatTime, ent->shaderTime );
		vec3_t lightPos;
		VectorMA( ent->origin, ent->coneLength * 0.28f * throttle, ent->axis[0], lightPos );
		float lr, lg, lb;
		if ( ent->shaderRGBA[0] || ent->shaderRGBA[1] || ent->shaderRGBA[2] ) {
			lr = ent->shaderRGBA[0] * ( 1.0f / 255.0f );
			lg = ent->shaderRGBA[1] * ( 1.0f / 255.0f );
			lb = ent->shaderRGBA[2] * ( 1.0f / 255.0f );
		} else {
			const df3::volumetric::ThrusterPalette pal = df3::volumetric::GetThrusterPalette( ent->skinNum );
			lr = pal.dlightRgb[0]; lg = pal.dlightRgb[1]; lb = pal.dlightRgb[2];
		}
		const float rad = MAX( ent->radius * 7.5f, ent->coneLength * 1.4f ) * ( 0.6f + 0.4f * throttle ) * flicker;
		const float amp = ( 0.45f + 0.65f * throttle ) * flicker;
		RE_AddLightToScene( lightPos, rad, lr * amp, lg * amp, lb * amp );
	}
	// WHAT THE GAME HANDED US, once per distinct shape - r_debugEntities.
	if ( r_debugEntities && r_debugEntities->integer && ent->reType == RT_MODEL ) {
		static uint32_t seen[32];
		static int      numSeen = 0;

		const float sx = VectorLength( ent->axis[0] );
		const float sy = VectorLength( ent->axis[1] );
		const float sz = VectorLength( ent->axis[2] );

		// The key is deliberately coarse: axis lengths to a hundredth, so that
		// floating point noise in an angle does not read as a new shape, and the
		// scale vector to the same, so 1.0 and 0.999999 are one line and not two.
		uint32_t key = (uint32_t)ent->hModel * 2654435761u;
		key ^= (uint32_t)( sx * 100.0f ) * 40503u;
		key ^= (uint32_t)( sy * 100.0f ) * 40507u;
		key ^= (uint32_t)( sz * 100.0f ) * 40597u;
		key ^= (uint32_t)( ent->modelScale[0] * 100.0f ) * 2246822519u;
		key ^= (uint32_t)ent->frame * 374761393u;

		qboolean isNew = qtrue;
		for ( int i = 0; i < numSeen; i++ ) {
			if ( seen[i] == key ) {
				isNew = qfalse;
				break;
			}
		}

		if ( isNew && numSeen < (int)ARRAY_LEN( seen ) ) {
			seen[numSeen++] = key;
			CL_RefPrintf( PRINT_ALL,
				"entity: %s scale %.3f %.3f %.3f axis %.3f %.3f %.3f "
				"frame %d oldframe %d backlerp %.2f nonNormalized %d origin %.1f %.1f %.1f\n",
				R_GetModelByHandle( ent->hModel ) ? R_GetModelByHandle( ent->hModel )->name : "",
				ent->modelScale[0], ent->modelScale[1], ent->modelScale[2],
				sx, sy, sz,
				ent->frame, ent->oldframe, ent->backlerp,
				ent->nonNormalizedAxes,
				ent->origin[0], ent->origin[1], ent->origin[2] );
		}
	}

	r_numentities++;

	// ENG-58: Emit auto-detected 3D ion thruster plumes AFTER committing this
	// entity's slot so recursive RE_AddRefEntityToScene calls never overwrite
	// backEndData->entities[r_numentities] (or leave an uninitialized tail slot).
	if ( ent->reType == RT_MODEL && ent->hModel > 0 ) {
		R_DfoEmitAutoThrusters( ent );
	}
}

/************************************************************************************************
 * RE_AddMiniRefEntityToScene                                                                   *
 *    Adds a mini ref ent to the scene.  If the input parameter is null, it signifies the end   *
 *    of the chain.  Otherwise, if there is a valid chain parent, it will be added to that.     *
 *    If there is no parent, it will be added as a regular ref ent.                             *
 *                                                                                              *
 * Input                                                                                        *
 *    ent: the mini ref ent to be added                                                         *
 *                                                                                              *
 * Output / Return                                                                              *
 *    none                                                                                      *
 *                                                                                              *
 ************************************************************************************************/

/*
=====================
RE_AddDynamicLightToScene

=====================
*/
static void RE_AddDynamicLightToScene( const vec3_t org, float intensity, float r, float g, float b, int additive ) {
	dlight_t	*dl;

	if ( !tr.registered ) {
		return;
	}
	if ( r_numdlights >= (int)ARRAY_LEN( backEndData->dlights ) ) {
		static bool warned = false;
		static int lastWarn = 0;
		static int dropped = 0;
		dropped++;
		if ( !warned || abs( tr.refdef.time - lastWarn ) >= 1000 ) {
			CL_RefPrintf( PRINT_WARNING,
				"WARNING: RE_AddDynamicLightToScene: scene overflow dropping dlight (limit %i, dropped %i)\n",
				(int)ARRAY_LEN( backEndData->dlights ), dropped );
			warned = true;
			lastWarn = tr.refdef.time;
			dropped = 0;
		}
		return;
	}
	if ( intensity <= 0 ) {
		return;
	}
	r *= r_dlightIntensity->value;
	g *= r_dlightIntensity->value;
	b *= r_dlightIntensity->value;
	intensity *= r_dlightScale->value;

	if (r_dlightSaturation->value != 1.0)
	{
		float luminance = LUMA(r, g, b);
		r = LERP(luminance, r, r_dlightSaturation->value);
		g = LERP(luminance, g, r_dlightSaturation->value);
		b = LERP(luminance, b, r_dlightSaturation->value);
	}

	dl = &backEndData->dlights[r_numdlights++];
	VectorCopy (org, dl->origin);
	dl->radius = intensity;
	dl->color[0] = r;
	dl->color[1] = g;
	dl->color[2] = b;
	dl->additive = additive;
	dl->linear = qfalse;
	dl->cookieType = 0;
	VectorClear( dl->cookieDir );
	dl->cookieScale = 3.0f;
	dl->cookieConeDeg = 0.0f;
	dl->cookieSoftness = 0.25f;
	dl->cookieSpeed = 0.0f;
	dl->cookiePhase = 0.0f;
	dl->cookieContrast = 0.85f;
	dl->volumetricIntensity = 0.0f;
}

void RE_AddCookieLightToScene( const refCookieLight_t *light ) {
	if ( !light || light->radius <= 0.0f ) {
		return;
	}
	const int prevCount = r_numdlights;
	RE_AddDynamicLightToScene( light->origin, light->radius, light->color[0], light->color[1], light->color[2], qfalse );
	if ( r_numdlights <= prevCount ) {
		return;
	}
	dlight_t *dl = &backEndData->dlights[r_numdlights - 1];
	if ( r_lightCookies && r_lightCookies->integer && light->cookieType > 0 ) {
		dl->cookieType     = light->cookieType;
		VectorCopy( light->dir, dl->cookieDir );
		dl->cookieScale    = light->scale;
		dl->cookieConeDeg  = light->coneDeg;
		dl->cookieSoftness = light->softness;
		dl->cookieSpeed    = light->speed;
		dl->cookiePhase    = light->phase;
		dl->cookieContrast = light->contrast;
	}
	if ( light->volumetric > 0.0f ) {
		dl->volumetricIntensity = light->volumetric;
	} else if ( light->volumetric < 0.0f && dl->cookieType > 0 ) {
		dl->volumetricIntensity = 1.0f;
	}
}

// RE_AddLinearLightToScene USED TO BE HERE, and it had the wrong cvar in it.
//
// A light with a start and an end rather than a point - Quake3e's, inherited by
// the import from EternalJK (7f74e5b5). Nothing in this tree called it: it is
// not in refexport_t, so no game module could reach it, and no engine file
// named it. Neither did RE_AddAdditiveLightToScene below.
//
// And the dead one carried a defect worth writing down rather than deleting in
// silence. Its desaturation read
//
//     if ( r_dlightSaturation->value != 1.0 ) {
//         float luminance = LUMA( r, g, b );
//         r = LERP( luminance, r, r_mapGreyScale->value );
//
// - the condition asks one cvar and the interpolation uses another. Beside it,
// RE_AddDynamicLightToScene has r_dlightSaturation in both places, which is
// what says this is a slip rather than an intention. r_mapGreyScale defaults to
// 0, so the moment anybody moved r_dlightSaturation off 1 every linear light
// would have gone fully grey whatever value was asked for. It is also latched
// and documented as desaturating the map's textures AT LOAD, so reading it per
// light per frame is wrong in kind as well as in effect.
//
// Deleted rather than repaired: repairing a cvar in a function nobody calls
// buys nothing and leaves the reader to wonder which of the two is right. If a
// linear light is ever wanted, it comes back with the right cvar and with a
// lane. The defect belongs upstream too - see RG-20.

/*
=====================
RE_AddLightToScene
=====================
*/
void RE_AddLightToScene( const vec3_t org, float intensity, float r, float g, float b ) {
	RE_AddDynamicLightToScene( org, intensity, r, g, b, qfalse );
}

// RE_AddAdditiveLightToScene used to be here: the same entry with the additive
// flag set. Also unreferenced, also from the import. The flag it passed is
// still carried on dlight_t and set by RE_AddDynamicLightToScene's argument,
// so nothing about additive lights is lost - what is gone is a second name for
// a call nobody made.

void RE_BeginScene( const refdef_t *fd ) {
	static	int		lastTime = 0;


	tr.refdef.x = fd->x;
	tr.refdef.y = fd->y;
	tr.refdef.width = fd->width;
	tr.refdef.height = fd->height;
	tr.refdef.fov_x = fd->fov_x;
	tr.refdef.fov_y = fd->fov_y;

	VectorCopy(fd->vieworg, tr.refdef.vieworg);
	VectorCopy(fd->viewaxis[0], tr.refdef.viewaxis[0]);
	VectorCopy(fd->viewaxis[1], tr.refdef.viewaxis[1]);
	VectorCopy(fd->viewaxis[2], tr.refdef.viewaxis[2]);

	tr.refdef.time = fd->time;
	tr.refdef.frametime = fd->time - lastTime;

	if (fd->rdflags & RDF_SKYBOXPORTAL)
	{
		skyboxportal = 1;
	}
	else
	{
		// pasted this from SP
		// cdr - only change last time for the real render, not the portal
		lastTime = fd->time;
	}

	if (fd->rdflags & RDF_DRAWSKYBOX)
	{
		drawskyboxportal = 1;
	}
	else
	{
		drawskyboxportal = 0;
	}

	if (tr.refdef.frametime > 500)
	{
		tr.refdef.frametime = 500;
	}
	else if (tr.refdef.frametime < 0)
	{
		tr.refdef.frametime = 0;
	}
	// AND THE GOGGLES, which are not the caller's to know about.
	tr.refdef.rdflags = fd->rdflags;
	tr.refdef.viewContents = ( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) ) ? 0 : fd->viewContents;

	// CAM-04: per-frame optical lens DoF parameters live strictly on refdef_t
	// (never on global world cvars). Disabled for skybox portals and 2D/UI scenes.
	if ( fd->dofEnable && fd->dofMaxBlur > 0.05f &&
	     !( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) ) ) {
		tr.refdef.dofEnable     = qtrue;
		tr.refdef.dofFocusDist  = MAX( fd->dofFocusDist, 8.0f );
		tr.refdef.dofFocusRange = MAX( fd->dofFocusRange, 8.0f );
		tr.refdef.dofAperture   = MAX( fd->dofAperture, 0.7f );
		tr.refdef.dofMaxBlur    = MIN( MAX( fd->dofMaxBlur, 0.0f ), 16.0f );
	} else {
		tr.refdef.dofEnable     = qfalse;
		tr.refdef.dofFocusDist  = 0.0f;
		tr.refdef.dofFocusRange = 0.0f;
		tr.refdef.dofAperture   = 0.0f;
		tr.refdef.dofMaxBlur    = 0.0f;
	}

	// REF-04: per-frame height fog & visor impact CA live strictly on refdef_t.
	if ( fd->heightFogEnable && fd->heightFogDensity > 1e-6f &&
	     !( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) ) ) {
		tr.refdef.heightFogEnable     = qtrue;
		tr.refdef.heightFogColor[0]   = Com_Clamp( 0.0f, 1.0f, fd->heightFogColor[0] );
		tr.refdef.heightFogColor[1]   = Com_Clamp( 0.0f, 1.0f, fd->heightFogColor[1] );
		tr.refdef.heightFogColor[2]   = Com_Clamp( 0.0f, 1.0f, fd->heightFogColor[2] );
		tr.refdef.heightFogDensity    = Com_Clamp( 0.0f, 0.1f, fd->heightFogDensity );
		tr.refdef.heightFogFalloff    = Com_Clamp( 0.0f, 0.2f, fd->heightFogFalloff );
		tr.refdef.heightFogPlaneZ     = fd->heightFogPlaneZ;
		tr.refdef.heightFogStartDist  = Com_Clamp( 0.0f, 4096.0f, fd->heightFogStartDist );
		tr.refdef.heightFogMaxOpacity = Com_Clamp( 0.0f, 0.98f, fd->heightFogMaxOpacity );
	} else {
		tr.refdef.heightFogEnable     = qfalse;
		tr.refdef.heightFogDensity    = 0.0f;
	}

	// ARCH-03: per-frame EF2 world farplane fog override on refdef_t (replaces "fog ..." console command).
	if ( fd->farplaneFogOverride && fd->farplaneFogDist > 16.0f &&
	     !( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) ) ) {
		tr.refdef.farplaneFogOverride = qtrue;
		tr.refdef.farplaneFogDist     = fd->farplaneFogDist;
		tr.refdef.farplaneFogColor[0] = Com_Clamp( 0.0f, 1.0f, fd->farplaneFogColor[0] );
		tr.refdef.farplaneFogColor[1] = Com_Clamp( 0.0f, 1.0f, fd->farplaneFogColor[1] );
		tr.refdef.farplaneFogColor[2] = Com_Clamp( 0.0f, 1.0f, fd->farplaneFogColor[2] );
	} else {
		tr.refdef.farplaneFogOverride = qfalse;
		tr.refdef.farplaneFogDist     = 0.0f;
		VectorClear( tr.refdef.farplaneFogColor );
	}
	R_ApplyFarplaneFogOverride( &tr.refdef );

	tr.refdef.visorHitChromatic = !( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) )
		? Com_Clamp( 0.0f, 0.5f, fd->visorHitChromatic )
		: 0.0f;

	// RND-01: per-frame dynamic deck alert mode & 3D tactical scan sonar wave.
	const qboolean allowDeckFx = !( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) ) ? qtrue : qfalse;
	if ( allowDeckFx ) {
		const int cvarAlert = r_deckAlert ? r_deckAlert->integer : -1;
		if ( cvarAlert >= 0 ) {
			tr.refdef.deckAlertMode = Com_Clamp( 0, 3, cvarAlert );
			tr.refdef.deckAlertIntensity = ( tr.refdef.deckAlertMode > 0 ) ? 1.0f : 0.0f;
		} else {
			tr.refdef.deckAlertMode = Com_Clamp( 0, 3, fd->deckAlertMode );
			tr.refdef.deckAlertIntensity = Com_Clamp( 0.0f, 1.0f, fd->deckAlertIntensity );
		}

		const qboolean forceScan = ( r_tacticalScan && r_tacticalScan->integer > 0 ) ? qtrue : qfalse;
		if ( forceScan ) {
			float rad = 0.0f, eff = 0.0f;
			df3::pbr_specialty::EvaluateTacticalScanWave( fd->time * 0.001f, 1.0f, rad, eff );
			tr.refdef.tacticalScanEnable    = qtrue;
			VectorCopy( fd->vieworg, tr.refdef.tacticalScanOrigin );
			tr.refdef.tacticalScanRadius    = rad;
			tr.refdef.tacticalScanIntensity = eff;
			tr.refdef.tacticalScanColor[0]  = 0.14f;
			tr.refdef.tacticalScanColor[1]  = 0.92f;
			tr.refdef.tacticalScanColor[2]  = 1.15f;
		} else if ( fd->tacticalScanEnable && fd->tacticalScanIntensity > 0.001f && fd->tacticalScanRadius > 1.0f ) {
			tr.refdef.tacticalScanEnable    = qtrue;
			VectorCopy( fd->tacticalScanOrigin, tr.refdef.tacticalScanOrigin );
			tr.refdef.tacticalScanRadius    = fd->tacticalScanRadius;
			tr.refdef.tacticalScanIntensity = Com_Clamp( 0.0f, 1.0f, fd->tacticalScanIntensity );
			tr.refdef.tacticalScanColor[0]  = MAX( fd->tacticalScanColor[0], 0.0f );
			tr.refdef.tacticalScanColor[1]  = MAX( fd->tacticalScanColor[1], 0.0f );
			tr.refdef.tacticalScanColor[2]  = MAX( fd->tacticalScanColor[2], 0.0f );
		} else {
			tr.refdef.tacticalScanEnable    = qfalse;
			tr.refdef.tacticalScanRadius    = 0.0f;
			tr.refdef.tacticalScanIntensity = 0.0f;
		}
	} else {
		tr.refdef.deckAlertMode         = 0;
		tr.refdef.deckAlertIntensity    = 0.0f;
		tr.refdef.tacticalScanEnable    = qfalse;
		tr.refdef.tacticalScanRadius    = 0.0f;
		tr.refdef.tacticalScanIntensity = 0.0f;
	}

	// CIN-03: per-frame 3-point space lighting rig for space cinematics & skyportals.
	if ( fd->spaceLightEnable ) {
		tr.refdef.spaceLightEnable = qtrue;
		VectorCopy( fd->spaceKeyDir, tr.refdef.spaceKeyDir );
		VectorCopy( fd->spaceKeyColor, tr.refdef.spaceKeyColor );
		VectorCopy( fd->spaceFillColor, tr.refdef.spaceFillColor );
		VectorCopy( fd->spaceRimColor, tr.refdef.spaceRimColor );
	} else if ( ( fd->rdflags & RDF_SKYBOXPORTAL ) != 0 ) {
		// Default orbital starlight + nebula rim for dark skyportal scenes (only fires in
		// R_SetupEntityLighting when the skyroom lightgrid is near-zero).
		tr.refdef.spaceLightEnable = qfalse;
		VectorSet( tr.refdef.spaceKeyDir, 0.65f, -0.45f, 0.61f );
		VectorSet( tr.refdef.spaceKeyColor, 1.30f, 1.24f, 1.12f );
		VectorSet( tr.refdef.spaceFillColor, 0.24f, 0.30f, 0.44f );
		VectorSet( tr.refdef.spaceRimColor, 0.45f, 0.62f, 0.92f );
	} else {
		tr.refdef.spaceLightEnable = qfalse;
		VectorClear( tr.refdef.spaceKeyDir );
		VectorClear( tr.refdef.spaceKeyColor );
		VectorClear( tr.refdef.spaceFillColor );
		VectorClear( tr.refdef.spaceRimColor );
	}

	// ENV-01: per-frame procedural starfield/warp/airParticles/LUT defaults from cgame campaign manifest
	// (explicit user console cvars r_skyPlanet*/r_skyWarp/r_airParticlesPreset/r_lut always win).
	tr.refdef.skyOrbitalOverride = fd->skyOrbitalOverride;
	Q_strncpyz( tr.refdef.skyOrbitalPreset, fd->skyOrbitalPreset, sizeof( tr.refdef.skyOrbitalPreset ) );
	tr.refdef.skyWarpSpeed = Com_Clamp( 0.0f, 1.0f, fd->skyWarpSpeed );
	if ( DotProduct( fd->skyWarpDir, fd->skyWarpDir ) > 1e-6f ) {
		VectorCopy( fd->skyWarpDir, tr.refdef.skyWarpDir );
	} else {
		VectorSet( tr.refdef.skyWarpDir, 1.0f, 0.0f, 0.0f );
	}
	Q_strncpyz( tr.refdef.airParticlesPreset, fd->airParticlesPreset, sizeof( tr.refdef.airParticlesPreset ) );
	tr.refdef.airParticlesDensity = ( fd->airParticlesDensity > 0.0f ) ? Com_Clamp( 0.0f, 2.0f, fd->airParticlesDensity ) : 1.0f;
	Q_strncpyz( tr.refdef.lutName, fd->lutName, sizeof( tr.refdef.lutName ) );
	tr.refdef.lutIntensity = ( fd->lutIntensity > 0.0f ) ? Com_Clamp( 0.0f, 1.0f, fd->lutIntensity ) : 0.75f;

	// CAM-01: hard editorial cut snaps auto-exposure immediately instead of ramping from previous shot.
	if ( ( fd->rdflags & RDF_CAMERA_CUT ) && !( fd->rdflags & RDF_NOWORLDMODEL ) ) {
		vk.tonemap.exposure_known = qfalse;
	}

	if ( tr.refdef.doLAGoggles ) {
		tr.refdef.rdflags |= ( RDF_doLAGoggles | RDF_doFullbright );
	}

	// copy the areamask data over and note if it has changed, which
	// will force a reset of the visible leafs even if the view hasn't moved
	tr.refdef.areamaskModified = qfalse;
	if (!(tr.refdef.rdflags & RDF_NOWORLDMODEL)) {
		int		areaDiff;
		int		i;

		// compare the area bits
		areaDiff = 0;
		for (i = 0; i < (int)(MAX_MAP_AREA_BYTES / sizeof(int)); i++) {
			areaDiff |= ((int*)tr.refdef.areamask)[i] ^ ((int*)fd->areamask)[i];
			((int*)tr.refdef.areamask)[i] = ((int*)fd->areamask)[i];
		}

		if (areaDiff) {
			// a door just opened or something
			tr.refdef.areamaskModified = qtrue;
		}
	}


	// derived info

	tr.refdef.floatTime = tr.refdef.time * 0.001f;

	tr.refdef.numDrawSurfs = r_firstSceneDrawSurf;
	tr.refdef.drawSurfs = backEndData->drawSurfs;

	tr.refdef.numLitSurfs = r_firstSceneLitSurf;
	tr.refdef.litSurfs = backEndData->litSurfs;

	tr.refdef.num_entities = r_numentities - r_firstSceneEntity;
	tr.refdef.entities = &backEndData->entities[r_firstSceneEntity];

	// ENG-34 / P4-3: Submit static map gobo & volumetric lights parsed from the world's entity lump.
	if ( ( ( r_lightCookies && r_lightCookies->integer ) || ( r_godRaysLights && r_godRaysLights->integer ) )
		&& tr.world && tr.world->numCookieLights > 0
		&& !( fd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) ) )
	{
		for ( int i = 0; i < tr.world->numCookieLights; i++ ) {
			RE_AddCookieLightToScene( &tr.world->cookieLights[i] );
		}
	}

	// RND-01: Dynamic deck alert overhead beacon & closest console screen bounce lights
	// (budget-capped to preserve headroom for gameplay weapon/explosion dlights).
	if ( allowDeckFx ) {
		const df3::pbr_specialty::DeckAlertEval alertEval = df3::pbr_specialty::EvaluateDeckAlert(
			static_cast<df3::pbr_specialty::DeckAlertMode>( tr.refdef.deckAlertMode ),
			tr.refdef.deckAlertIntensity,
			tr.refdef.floatTime );

		if ( alertEval.pulseLightRadius > 1.0f && r_numdlights < MAX_DLIGHTS - 8 ) {
			vec3_t beaconOrg;
			VectorMA( fd->vieworg, 56.0f, fd->viewaxis[0], beaconOrg );
			beaconOrg[2] += 42.0f;
			RE_AddLightToScene( beaconOrg, alertEval.pulseLightRadius,
				alertEval.pulseLightRgb[0], alertEval.pulseLightRgb[1], alertEval.pulseLightRgb[2] );
		}

		const float screenScale = ( r_screenLights ? Com_Clamp( 0.0f, 2.0f, r_screenLights->value ) : 1.0f )
			* alertEval.screenLightScale;
		if ( screenScale > 0.01f && tr.world && tr.world->numScreenLights > 0 && r_numdlights < MAX_DLIGHTS - 16 ) {
			constexpr int kMaxActiveScreenLights = 6;
			constexpr float kMaxScreenDistSq = 560.0f * 560.0f;
			int bestIdx[kMaxActiveScreenLights];
			float bestDistSq[kMaxActiveScreenLights];
			int bestCount = 0;

			for ( int si = 0; si < tr.world->numScreenLights; ++si ) {
				const auto &sl = tr.world->screenLights[si];
				if ( sl.state >= 2 )
					continue;
				const float dx = sl.origin[0] - fd->vieworg[0];
				const float dy = sl.origin[1] - fd->vieworg[1];
				const float dz = sl.origin[2] - fd->vieworg[2];
				const float d2 = dx * dx + dy * dy + dz * dz;
				if ( d2 > kMaxScreenDistSq )
					continue;
				int pos = bestCount;
				if ( bestCount < kMaxActiveScreenLights ) {
					bestCount++;
				} else if ( d2 < bestDistSq[kMaxActiveScreenLights - 1] ) {
					pos = kMaxActiveScreenLights - 1;
				} else {
					continue;
				}
				while ( pos > 0 && d2 < bestDistSq[pos - 1] ) {
					bestIdx[pos] = bestIdx[pos - 1];
					bestDistSq[pos] = bestDistSq[pos - 1];
					--pos;
				}
				bestIdx[pos] = si;
				bestDistSq[pos] = d2;
			}
			for ( int bi = 0; bi < bestCount && r_numdlights < MAX_DLIGHTS - 12; ++bi ) {
				const auto &sl = tr.world->screenLights[bestIdx[bi]];
				float stateScale = 1.0f;
				if ( sl.state == 1 ) {
					const float s = std::sin( tr.refdef.floatTime * 37.0f + static_cast<float>( bestIdx[bi] ) * 3.1f );
					stateScale = ( s > 0.1f ) ? 0.55f : 0.08f;
				}
				RE_AddLightToScene( sl.origin, sl.radius,
					sl.color[0] * screenScale * stateScale * alertEval.crtTintRgb[0],
					sl.color[1] * screenScale * stateScale * alertEval.crtTintRgb[1],
					sl.color[2] * screenScale * stateScale * alertEval.crtTintRgb[2] );
			}
		}
	}

	// The camera light, added last so it is an ordinary member of the list the
	// back end walks - not a special case anywhere downstream.
	//
	// Placed slightly in FRONT of the eye rather than at it. At the eye the
	// light is inside the near plane of its own shadow map and every surface it
	// lights is at grazing incidence to it, which is the one arrangement that
	// makes a shadow map look correct while proving nothing.
	if ( r_headlight->integer && !( fd->rdflags & RDF_NOWORLDMODEL ) )
	{
		vec3_t	org;
		float	fwd = 16.0f, left = 0.0f, up = 0.0f;

		// Three numbers or none. A partly parsed offset would put the light
		// somewhere nobody asked for and look like a bug in the shadow.
		if ( r_headlightOffset->string[0] == '\0'
			|| sscanf( r_headlightOffset->string, "%f %f %f", &fwd, &left, &up ) != 3 )
		{
			fwd = 16.0f;
			left = up = 0.0f;
		}

		VectorMA( fd->vieworg, fwd, fd->viewaxis[0], org );
		VectorMA( org, left, fd->viewaxis[1], org );
		VectorMA( org, up, fd->viewaxis[2], org );

		// The colour, on the same terms as the offset above: three numbers or
		// none. White is the default and what every lane used before there was
		// a choice; a lane that needs to see SHADING rather than a white
		// surface turns it down. See the note beside r_headlightColor.
		{
			float r = 1.0f, g = 1.0f, b = 1.0f;

			if ( r_headlightColor->string[0] == '\0'
				|| sscanf( r_headlightColor->string, "%f %f %f", &r, &g, &b ) != 3 )
			{
				r = g = b = 1.0f;
			}

			const df3::light_cookie::CookieType ctype =
				( r_lightCookies && r_lightCookies->integer && r_headlightCookie && r_headlightCookie->string[0] )
					? df3::light_cookie::ParseCookieName( r_headlightCookie->string )
					: df3::light_cookie::CookieType::None;
			const float hlVol = ( r_headlightVolumetric && r_headlightVolumetric->value > 0.0f )
				? r_headlightVolumetric->value : 0.0f;

			if ( ctype != df3::light_cookie::CookieType::None || hlVol > 0.0f ) {
				refCookieLight_t cl = {};
				VectorCopy( org, cl.origin );
				cl.color[0]   = r;
				cl.color[1]   = g;
				cl.color[2]   = b;
				cl.radius     = r_headlightRadius->value;
				VectorCopy( fd->viewaxis[0], cl.dir );
				cl.cookieType = static_cast<int>( ctype );
				cl.scale      = r_headlightCookieScale ? r_headlightCookieScale->value : 3.0f;
				cl.coneDeg    = r_headlightCookieCone ? r_headlightCookieCone->value : 75.0f;
				cl.softness   = 0.22f;
				cl.speed      = r_headlightCookieSpeed ? r_headlightCookieSpeed->value : 0.0f;
				cl.phase      = 0.0f;
				cl.contrast   = r_headlightCookieContrast ? r_headlightCookieContrast->value : 0.90f;
				cl.volumetric = ( hlVol > 0.0f ) ? hlVol : ( ( ctype != df3::light_cookie::CookieType::None ) ? 1.0f : 0.0f );
				RE_AddCookieLightToScene( &cl );
			} else {
				RE_AddLightToScene( org, r_headlightRadius->value, r, g, b );
			}
		}
	}

	tr.refdef.num_dlights = r_numdlights - r_firstSceneDlight;
	tr.refdef.dlights = &backEndData->dlights[r_firstSceneDlight];

	tr.refdef.numPolys = r_numpolys - r_firstScenePoly;
	tr.refdef.polys = &backEndData->polys[r_firstScenePoly];

	// turn off dynamic lighting globally by clearing all the
	// dlights if it needs to be disabled or if vertex lighting is enabled
	if (r_dynamiclight->integer == 0 || r_vertexLight->integer == 1) {
		tr.refdef.num_dlights = 0;
	}

	// a single frame may have multiple scenes draw inside it --
	// a 3D game view, 3D status bar renderings, 3D menus, etc.
	// They need to be distinguished by the light flare code, because
	// the visibility state for a given surface may be different in
	// each scene / view.
	tr.frameSceneNum++;
	tr.sceneCount++;
}

void RE_EndScene( void ) {
	// the next scene rendered in this frame will tack on after this one
	r_firstSceneDrawSurf = tr.refdef.numDrawSurfs;
	r_firstSceneLitSurf = tr.refdef.numLitSurfs;
	r_firstSceneEntity = r_numentities;
	r_firstSceneDlight = r_numdlights;
	r_firstScenePoly = r_numpolys;
}

void R_ApplyFarplaneFogOverride( const trRefdef_t *rd ) {
	if ( !rd || !tr.world || !tr.world->fogs ) {
		return;
	}
	if ( rd->rdflags & ( RDF_NOWORLDMODEL | RDF_SKYBOXPORTAL ) ) {
		return;
	}

	if ( rd->farplaneFogOverride && rd->farplaneFogDist > 16.0f ) {
		const bool activating = ( tr.world->farplaneFogActive == qfalse );
		if ( activating ) {
			tr.world->savedGlobalFog = tr.world->globalFog;
		}
		int slot = tr.world->farplaneFogSlot;
		if ( slot <= 0 || slot >= tr.world->numfogs ) {
			if ( tr.world->globalFog > 0 && tr.world->globalFog < tr.world->numfogs ) {
				slot = tr.world->globalFog;
				tr.world->savedGlobalFogData = tr.world->fogs[slot];
				tr.world->hasSavedGlobalFogData = qtrue;
			} else if ( tr.world->dfw != nullptr && tr.world->numfogs < 16 ) {
				// tr_dfw allocates (numfogs + 2) slots so one look-dev/farplane slot is available.
				slot = tr.world->numfogs;
				tr.world->numfogs++;
				tr.world->hasSavedGlobalFogData = qfalse;
			} else if ( tr.world->numfogs > 1 ) {
				slot = 1;
				tr.world->savedGlobalFogData = tr.world->fogs[slot];
				tr.world->hasSavedGlobalFogData = qtrue;
			} else {
				return;
			}
			tr.world->farplaneFogSlot = slot;
		} else if ( activating && tr.world->hasSavedGlobalFogData ) {
			tr.world->savedGlobalFogData = tr.world->fogs[slot];
		}

		tr.world->globalFog = slot;
		tr.world->farplaneFogActive = qtrue;

		const float r = Com_Clamp( 0.0f, 1.0f, rd->farplaneFogColor[0] );
		const float g = Com_Clamp( 0.0f, 1.0f, rd->farplaneFogColor[1] );
		const float b = Com_Clamp( 0.0f, 1.0f, rd->farplaneFogColor[2] );
		const float depth = MAX( 16.0f, rd->farplaneFogDist );

		fog_t &df = tr.world->fogs[slot];
		df.originalBrushNumber = -1;
		df.bounds[0][0] = df.bounds[0][1] = df.bounds[0][2] = MIN_WORLD_COORD;
		df.bounds[1][0] = df.bounds[1][1] = df.bounds[1][2] = MAX_WORLD_COORD;
		df.parms.color[0] = r;
		df.parms.color[1] = g;
		df.parms.color[2] = b;
		df.parms.depthForOpaque = depth;
		df.colorInt = ColorBytes4( r * tr.identityLight, g * tr.identityLight, b * tr.identityLight, 1.0f );
		for ( int c = 0; c < 4; ++c ) {
			const unsigned byteVal = ( df.colorInt >> ( c * 8 ) ) & 255u;
			df.colorRGBA[c] = (unsigned char)byteVal;
			df.color[c] = (float)byteVal / 255.0f;
		}
		df.tcScale = 1.0f / ( depth * 8.0f );
		df.hasSurface = qfalse;
		df.surface[0] = df.surface[1] = df.surface[2] = df.surface[3] = 0.0f;
	} else if ( tr.world->farplaneFogActive ) {
		tr.world->farplaneFogActive = qfalse;
		tr.world->globalFog = tr.world->savedGlobalFog;
		if ( tr.world->hasSavedGlobalFogData &&
		     tr.world->farplaneFogSlot > 0 && tr.world->farplaneFogSlot < tr.world->numfogs ) {
			tr.world->fogs[tr.world->farplaneFogSlot] = tr.world->savedGlobalFogData;
		}
	}
}
/*
@@@@@@@@@@@@@@@@@@@@@
RE_RenderScene

Draw a 3D view into a part of the window, then return
to 2D drawing.

Rendering a scene may require multiple views to be rendered
to handle mirrors,
@@@@@@@@@@@@@@@@@@@@@
*/
void RE_RenderWorldEffects( void );
void RE_RenderScene( const refdef_t *fd ) {

	// AND THE VIEW IT IS ALL SEEN THROUGH - r_debugEntities, once per distinct
	// view. This is the print that closed ARC-17, and the answer was not a
	// defect at all.
	if ( r_debugEntities && r_debugEntities->integer && fd ) {
		static uint32_t seenView[8];
		static int      numSeenView = 0;

		uint32_t key = (uint32_t)( fd->fov_x * 100.0f ) * 2654435761u;
		key ^= (uint32_t)( fd->fov_y * 100.0f ) * 40503u;
		key ^= (uint32_t)( fd->vieworg[0] * 10.0f ) * 40507u;
		key ^= (uint32_t)( fd->vieworg[1] * 10.0f ) * 40597u;
		key ^= (uint32_t)( fd->vieworg[2] * 10.0f ) * 374761393u;
		key ^= (uint32_t)( fd->width * 8191 + fd->height );

		qboolean isNew = qtrue;
		for ( int i = 0; i < numSeenView; i++ ) {
			if ( seenView[i] == key ) {
				isNew = qfalse;
				break;
			}
		}

		if ( isNew && numSeenView < (int)ARRAY_LEN( seenView ) ) {
			seenView[numSeenView++] = key;
			CL_RefPrintf( PRINT_ALL,
				"view: org %.1f %.1f %.1f fov %.2f x %.2f rect %d %d %d %d\n",
				fd->vieworg[0], fd->vieworg[1], fd->vieworg[2],
				fd->fov_x, fd->fov_y,
				fd->x, fd->y, fd->width, fd->height );
		}
	}
	// The whole front end for one view: what is in the scene, where it is, and
	// which of it is worth drawing. See ../qcommon/profile.h.
	DF3_PROFILE_SCOPE( JP_SCENE );

	renderCommand_t	lastRenderCommand;
	viewParms_t		parms;
	int				startTime;
	
	if (!tr.registered) {
		return;
	}

	if (r_norefresh->integer) {
		return;
	}

	startTime = Sys_Milliseconds2() * Cvar_VariableValue("timescale");

	if (!tr.world && !(fd->rdflags & RDF_NOWORLDMODEL)) {
		Com_Error(ERR_DROP, "R_RenderScene: NULL worldmodel");
	}

	if ( !( fd->rdflags & RDF_NOWORLDMODEL ) ) {
		R_SubmitWorldVolumetricEntities( fd );
	}

	RE_BeginScene( fd );

	if ( vk.device == VK_NULL_HANDLE ) {
		RE_EndScene();
		return;
	}

	// setup view parms for the initial view
	//
	// set up viewport
	// The refdef takes 0-at-the-top y coordinates, so
	// convert to GL's 0-at-the-bottom space
	//
	memset(&parms, 0, sizeof(parms));
	parms.viewportX = tr.refdef.x;
	parms.viewportY = glConfig.vidHeight - (tr.refdef.y + tr.refdef.height);
	parms.viewportWidth = tr.refdef.width;
	parms.viewportHeight = tr.refdef.height;

	parms.scissorX = parms.viewportX;
	parms.scissorY = parms.viewportY;
	parms.scissorWidth = parms.viewportWidth;
	parms.scissorHeight = parms.viewportHeight;

	parms.portalView = PV_NONE;

	parms.dlights = tr.refdef.dlights;
	parms.num_dlights = tr.refdef.num_dlights;

	parms.zNear = r_znear->value;

	parms.fovX = tr.refdef.fov_x;
	parms.fovY = tr.refdef.fov_y;

	VectorCopy(fd->vieworg, parms.ori.origin);
	VectorCopy(fd->viewaxis[0], parms.ori.axis[0]);
	VectorCopy(fd->viewaxis[1], parms.ori.axis[1]);
	VectorCopy(fd->viewaxis[2], parms.ori.axis[2]);

	VectorCopy(fd->vieworg, parms.pvsOrigin);

	lastRenderCommand = (renderCommand_t)tr.lastRenderCommand;
	tr.drawSurfCmd = nullptr;
	tr.numDrawSurfCmds = 0;

	R_RenderView(&parms);
	if (tr.needScreenMap)
	{
		if (lastRenderCommand == RC_DRAW_BUFFER) {
			// duplicate all views, including portals
			drawSurfsCommand_t *cmd, *src = nullptr;
			int i;

			for (i = 0; i < tr.numDrawSurfCmds; i++)
			{
				cmd = (drawSurfsCommand_t*)R_GetCommandBuffer(sizeof(*cmd));
				src = tr.drawSurfCmd + i;
				*cmd = *src;
			}

			if (src)
			{
				// first drawsurface
				tr.drawSurfCmd[0].refdef.needScreenMap = qtrue;
				// last drawsurface
				src->refdef.switchRenderPass = qtrue;
			}
		}

		tr.needScreenMap = 0;
	}

	// the next scene rendered in this frame will tack on after this one
	RE_EndScene();

	tr.frontEndMsec += Sys_Milliseconds2()*Cvar_VariableValue( "timescale" ) - startTime;

	RE_RenderWorldEffects();
}

// ENG-58 & ENG-59: Per-level misc_thruster & misc_light_cone registry + live preview commands.
namespace {
static df3::volumetric::WorldVolumetricConfig s_worldVolumetrics;
static std::vector<df3::volumetric::WorldThrusterDef> s_previewThrusters;
static std::vector<df3::volumetric::WorldLightConeDef> s_previewLightCones;
static vec3_t s_lastWorldViewOrg = { 0.0f, 0.0f, 0.0f };
static vec3_t s_lastWorldViewFwd = { 1.0f, 0.0f, 0.0f };
static vec3_t s_lastWorldViewRight = { 0.0f, -1.0f, 0.0f };
}

void R_ParseWorldVolumetricEntities( const char *entityString )
{
	s_worldVolumetrics = df3::volumetric::ParseWorldVolumetricEntities( entityString );
	s_previewThrusters.clear();
	s_previewLightCones.clear();
	if ( !s_worldVolumetrics.thrusters.empty() || !s_worldVolumetrics.lightCones.empty() ) {
		CL_RefPrintf( PRINT_DEVELOPER, "ENG-58/59: parsed %zu thruster(s), %zu light cone(s)\n",
			s_worldVolumetrics.thrusters.size(), s_worldVolumetrics.lightCones.size() );
	}
}

void R_SubmitWorldVolumetricEntities( const refdef_t *fd )
{
	if ( !fd ) {
		return;
	}
	VectorCopy( fd->vieworg, s_lastWorldViewOrg );
	VectorCopy( fd->viewaxis[0], s_lastWorldViewFwd );
	VectorCopy( fd->viewaxis[1], s_lastWorldViewRight );

	auto submitThruster = []( const df3::volumetric::WorldThrusterDef &t ) {
		refEntity_t ent;
		Com_Memset( &ent, 0, sizeof( ent ) );
		ent.reType = RT_THRUSTER;
		VectorCopy( t.origin, ent.origin );
		VectorCopy( t.dir, ent.axis[0] );
		ent.radius = t.radius;
		ent.coneLength = t.length;
		ent.skinNum = t.style;
		ent.shaderTexCoord[0] = t.throttle;
		ent.shaderTexCoord[1] = t.emitDlight ? 1.0f : 0.0f;
		ent.shaderTime = t.seed;
		if ( t.hasCustomColor ) {
			ent.shaderRGBA[0] = (byte)Com_Clamp( 0.0f, 255.0f, t.color[0] * 255.0f );
			ent.shaderRGBA[1] = (byte)Com_Clamp( 0.0f, 255.0f, t.color[1] * 255.0f );
			ent.shaderRGBA[2] = (byte)Com_Clamp( 0.0f, 255.0f, t.color[2] * 255.0f );
			ent.shaderRGBA[3] = 255;
		}
		RE_AddRefEntityToScene( &ent );
	};

	auto submitLightCone = []( const df3::volumetric::WorldLightConeDef &c ) {
		refEntity_t ent;
		Com_Memset( &ent, 0, sizeof( ent ) );
		ent.reType = RT_LIGHT_CONE;
		VectorCopy( c.origin, ent.origin );
		VectorCopy( c.dir, ent.axis[0] );
		ent.radius = c.startRadius;
		ent.oldorigin[0] = c.endRadius;
		ent.coneLength = c.length;
		ent.shaderTexCoord[0] = c.intensity;
		ent.shaderTexCoord[1] = c.dustAmount;
		ent.shaderTime = c.seed;
		ent.shaderRGBA[0] = (byte)Com_Clamp( 0.0f, 255.0f, c.color[0] * 255.0f );
		ent.shaderRGBA[1] = (byte)Com_Clamp( 0.0f, 255.0f, c.color[1] * 255.0f );
		ent.shaderRGBA[2] = (byte)Com_Clamp( 0.0f, 255.0f, c.color[2] * 255.0f );
		ent.shaderRGBA[3] = 255;
		RE_AddRefEntityToScene( &ent );
	};

	for ( const auto &t : s_worldVolumetrics.thrusters ) submitThruster( t );
	for ( const auto &t : s_previewThrusters ) submitThruster( t );
	for ( const auto &c : s_worldVolumetrics.lightCones ) submitLightCone( c );
	for ( const auto &c : s_previewLightCones ) submitLightCone( c );
}

void R_ThrusterCommand_f( void )
{
	const int argc = Cmd_Argc();
	if ( argc < 2 || !Q_stricmp( Cmd_Argv( 1 ), "status" ) ) {
		CL_RefPrintf( PRINT_ALL, "thruster: %zu map, %zu preview\n",
			s_worldVolumetrics.thrusters.size(), s_previewThrusters.size() );
		CL_RefPrintf( PRINT_ALL, "usage: thruster <add [ion_blue|ion_cyan|afterburner_orange|heavy_amber|crimson_plasma] [radius] [length] [throttle]|clear>\n" );
		return;
	}
	const char *sub = Cmd_Argv( 1 );
	if ( !Q_stricmp( sub, "clear" ) ) {
		s_previewThrusters.clear();
		CL_RefPrintf( PRINT_ALL, "thruster: cleared preview thrusters\n" );
		return;
	}
	if ( !Q_stricmp( sub, "add" ) ) {
		df3::volumetric::WorldThrusterDef t{};
		VectorMA( s_lastWorldViewOrg, 140.0f, s_lastWorldViewFwd, t.origin );
		VectorCopy( s_lastWorldViewRight, t.dir );
		if ( VectorNormalize( t.dir ) < 1e-4f ) {
			t.dir[0] = 1.0f; t.dir[1] = 0.0f; t.dir[2] = 0.0f;
		}
		t.style = ( argc >= 3 ) ? df3::volumetric::ParseThrusterStyleName( Cmd_Argv( 2 ) ) : 0;
		t.radius = ( argc >= 4 ) ? Com_Clamp( 2.0f, 256.0f, std::strtof( Cmd_Argv( 3 ), nullptr ) ) : 18.0f;
		t.length = ( argc >= 5 ) ? Com_Clamp( 4.0f, 1024.0f, std::strtof( Cmd_Argv( 4 ), nullptr ) ) : 110.0f;
		t.throttle = ( argc >= 6 ) ? Com_Clamp( 0.05f, 1.5f, std::strtof( Cmd_Argv( 5 ), nullptr ) ) : 0.95f;
		t.seed = (float)( s_previewThrusters.size() + 1 ) * 1.73f;
		s_previewThrusters.push_back( t );
		CL_RefPrintf( PRINT_ALL, "thruster: spawned preview #%zu (style=%i, r=%.1f, len=%.1f, throttle=%.2f)\n",
			s_previewThrusters.size(), t.style, t.radius, t.length, t.throttle );
	}
}

void R_LightConeCommand_f( void )
{
	const int argc = Cmd_Argc();
	if ( argc < 2 || !Q_stricmp( Cmd_Argv( 1 ), "status" ) ) {
		CL_RefPrintf( PRINT_ALL, "lightcone: %zu map, %zu preview\n",
			s_worldVolumetrics.lightCones.size(), s_previewLightCones.size() );
		CL_RefPrintf( PRINT_ALL, "usage: lightcone <add [startR] [endR] [length] [intensity]|clear>\n" );
		return;
	}
	const char *sub = Cmd_Argv( 1 );
	if ( !Q_stricmp( sub, "clear" ) ) {
		s_previewLightCones.clear();
		CL_RefPrintf( PRINT_ALL, "lightcone: cleared preview light cones\n" );
		return;
	}
	if ( !Q_stricmp( sub, "add" ) ) {
		df3::volumetric::WorldLightConeDef c{};
		VectorMA( s_lastWorldViewOrg, 160.0f, s_lastWorldViewFwd, c.origin );
		c.origin[2] += 110.0f;
		c.dir[0] = 0.0f; c.dir[1] = 0.0f; c.dir[2] = -1.0f;
		c.startRadius = ( argc >= 3 ) ? Com_Clamp( 1.0f, 256.0f, std::strtof( Cmd_Argv( 2 ), nullptr ) ) : 12.0f;
		c.endRadius = ( argc >= 4 ) ? Com_Clamp( 2.0f, 512.0f, std::strtof( Cmd_Argv( 3 ), nullptr ) ) : 92.0f;
		c.length = ( argc >= 5 ) ? Com_Clamp( 8.0f, 2048.0f, std::strtof( Cmd_Argv( 4 ), nullptr ) ) : 210.0f;
		c.intensity = ( argc >= 6 ) ? Com_Clamp( 0.02f, 2.5f, std::strtof( Cmd_Argv( 5 ), nullptr ) ) : 0.42f;
		c.seed = (float)( s_previewLightCones.size() + 1 ) * 2.31f;
		s_previewLightCones.push_back( c );
		CL_RefPrintf( PRINT_ALL, "lightcone: spawned preview #%zu (r=%.1f->%.1f, len=%.1f, int=%.2f)\n",
			s_previewLightCones.size(), c.startRadius, c.endRadius, c.length, c.intensity );
	}
}

