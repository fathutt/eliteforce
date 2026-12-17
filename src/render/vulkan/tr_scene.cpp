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
#include "tr_saber.h"
#include "core/matcomp.h"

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

	for ( i = 0, poly = tr.refdef.polys; i < tr.refdef.numPolys ; i++, poly++ ) {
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
	//
	// This line used to be printed TWICE per call - the same statement copied -
	// and unthrottled at PRINT_ALL, which on this bench is thirty lines a run
	// and on a busy frame is a log made of one message. It also said nothing:
	// "NULL poly shader" names no caller, no size, no count, and the renderer
	// genuinely cannot name the caller, so what it CAN say is what it was
	// handed and how often.
	//
	// Chased once with a conditional breakpoint, and the answer is worth
	// keeping: CG_AddPacketEntities -> CG_Player -> CG_PlayerShadow ->
	// _PlayerShadow -> CG_ImpactMark, three verts at a time. The player's blob
	// shadow. cgs.media.shadowMarkShader is RegisterShader("markShadow"), which
	// returns ZERO for a shader that is not there - by design, that is what
	// RE_RegisterShaderLightMap does with a defaultShader - and the gamecode
	// passes it straight through without looking. On retail the shader exists
	// and none of this happens; here it does not, which means this bench has
	// never drawn a player shadow once.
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
		if ( tr.world == NULL ) {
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

	// not adding these flags yet
	// if ( (int)ent->reType < 0 || ent->reType >= RT_MAX_SP_REF_ENTITY_TYPE || ent->reType == RT_MAX_MP_REF_ENTITY_TYPE ) {

	if ( (int)ent->reType < 0 || ent->reType >= RT_MAX_REF_ENTITY_TYPE ) {
		Com_Error( ERR_DROP, "RE_AddRefEntityToScene: bad reType %i", ent->reType );
	}

	backEndData->entities[r_numentities].e = *ent;
	backEndData->entities[r_numentities].lightingCalculated = qfalse;

	// MIG-19 (+ FX-14): Emit phase-locked dynamic light from RT_SABER midpoint
	// using the exact same deterministic flicker scalar as RB_SurfaceSaber.
	if ( ent->reType == RT_SABER && ent->shaderTexCoord[0] > 0.0f && ent->saberLength >= 0.25f ) {
		vec3_t mid;
		VectorMA( ent->origin, ent->saberLength * 0.5f, ent->axis[0], mid );
		const float flicker = df3::saber::EvalFlicker( tr.refdef.floatTime, ent->shaderTime );
		const df3::saber::PaletteEntry pal = df3::saber::GetPalette( ent->skinNum );
		const float radius = ent->saberLength * 3.0f * flicker;
		const float scale = 0.72f * flicker;
		RE_AddLightToScene( mid, radius, pal.dlightRgb[0] * scale, pal.dlightRgb[1] * scale, pal.dlightRgb[2] * scale );
	}

	// WHAT THE GAME HANDED US, once per distinct shape - r_debugEntities.
	//
	// Written for ARC-17 and it answered it, though not the way it was pointed:
	// the same model, in the same generated map, was drawn half again as large
	// in one game as in the other, and three passes of reading the two game
	// trees had found nothing that multiplies by 1.5. This print eliminated the
	// entity - both games hand over the identical refEntity, zero modelScale,
	// unit axes, same frame, same world origin - which is what sent the search
	// to the view, where the answer was. See the note over the view print below.
	//
	// The habit is the keepable part: a difference that reading cannot find is a
	// difference to print, and a print that comes back NEGATIVE is worth as much
	// as one that comes back positive, because it removes a family of guesses
	// rather than one of them.
	//
	// ONCE PER DISTINCT SHAPE, and that is what makes it usable rather than a
	// flood. This runs for every entity of every frame; a line each would be
	// thousands a second and would push the interesting one out of any log. So
	// the model, the scale, the axis lengths and the frame are folded into one
	// key, and a key that has been printed is not printed again. Thirty-two of
	// them is more distinct shapes than any fixture here has, and when it fills
	// it simply stops - a diagnostic that starts dropping lines is better than
	// one that starts costing frames.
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

	if (ent->ghoul2)
	{
		CGhoul2Info_v	&ghoul2 = *((CGhoul2Info_v *)ent->ghoul2);

		// A Ghoul2 entity that reached the scene with no model behind it. It is
		// still counted in r_numentities and still walked by the back end - it
		// simply draws nothing. That is what an INVISIBLE CHARACTER looks like
		// from in here, and it is the first thing to check when one is reported.
		//
		// The message used to be the sentence alone, which said that something
		// somewhere was empty and nothing else. On a real map it appears dozens
		// of times a frame and there is no way to tell which character it is.
		// The name is in the instance, so print it: mFileName is what
		// G2API_InitGhoul2Model was asked for, and an empty one means the
		// instance was never given a model at all rather than given one that
		// failed to load - two different bugs that produced one message.
		//
		// Rate-limited to once a second, because this is per entity per frame.
		//
		// AND THE SIZE IS CHECKED, because "ent->ghoul2" is a POINTER TO the
		// vector and says nothing about what is in it. A CGhoul2Info_v holds an
		// int handle, mItem, and zero means no array was ever allocated; the
		// pointer to such a vector is perfectly good. So an entity carrying an
		// EMPTY instance walked straight into ghoul2[0].
		//
		// That is the exact case this message was written to describe - an
		// instance that was never given a model at all - so the code reporting
		// the empty case was the code that could not survive it. In a debug
		// build it is "Assertion `mItem' failed" and an abort; in a release one
		// the assert is gone and Array() dereferences a handle the array does
		// not own.
		//
		// size() already answers correctly for an unallocated vector - it tests
		// IsValid() and returns 0 - so the guard costs one comparison. FIX-40.
		if (ghoul2.size() > 0 && !ghoul2[0].mModel)
		{
			static int lastComplaint = -10000;

			if ( abs( tr.refdef.time - lastComplaint ) >= 1000 )
			{
				lastComplaint = tr.refdef.time;
				CL_RefPrintf( PRINT_ALL,
					"Ghoul2 instance with no model: \"%s\" (entity %i)\n",
					ghoul2[0].mFileName[0] ? ghoul2[0].mFileName : "<none requested>",
					r_numentities );
			}
		}
	}

	r_numentities++;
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
#if 0
#endif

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
	//
	// RE_LAGoggles is called by the game just before it renders the scene, and
	// it works by OR-ing two bits into tr.refdef.rdflags. This line is an
	// assignment, so for as long as it has existed it has thrown both of them
	// away again a few microseconds later: the light amplification goggles set
	// fullbright and a fog to clear the frame to, and neither ever reached the
	// backend. What survived is the separate doLAGoggles flag, which is why the
	// fog NUMBER was right and nothing else was - the half that had an
	// independent variable worked and the half carried in these bits did not.
	//
	// Derived from that surviving flag rather than merged with the old value:
	// the bits mean "this scene", the flag means "this scene", and one source
	// cannot disagree with itself. RE_ClearScene clears the flag once a frame.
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
		for (i = 0; i < MAX_MAP_AREA_BYTES / sizeof(int); i++) {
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

			RE_AddLightToScene( org, r_headlightRadius->value, r, g, b );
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
void RE_RenderAutoMap( void );
void RE_RenderScene( const refdef_t *fd ) {

	// AND THE VIEW IT IS ALL SEEN THROUGH - r_debugEntities, once per distinct
	// view. This is the print that closed ARC-17, and the answer was not a
	// defect at all.
	//
	//     Academy   view: org 0.0 -80.0 12.2  fov 96.42 x 64.37
	//     Outcast   view: org 0.0   0.0 -3.5  fov 96.42 x 64.37
	//
	// Same field of view, same viewport, eye eighty units apart along the line
	// of sight. cg_thirdPerson defaults to 1 in Academy and 0 in Outcast, and
	// cg_thirdPersonRange is 80 in both: one game watches from behind the
	// player's shoulder and the other from his eyes. The fixture prop stands at
	// y=160, so it is 240 units away in Academy and 160 in Outcast, and 240/160
	// is exactly the 1.5 the pixel counts showed - 5700 against 12882, area
	// 2.26 against 1.5 squared.
	//
	// Worth keeping because of what it cost to find. The picture taken to settle
	// it showed the two rooms as identical and that reading was WRONG: a wall
	// far enough away barely moves when the eye shifts eighty units, while a
	// prop at 160 changes by half again. An eye cannot see a camera move; this
	// can.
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
	tr.drawSurfCmd = NULL;
	tr.numDrawSurfCmds = 0;

	R_RenderView(&parms);
	if (tr.needScreenMap)
	{
		if (lastRenderCommand == RC_DRAW_BUFFER) {
			// duplicate all views, including portals
			drawSurfsCommand_t *cmd, *src = NULL;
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

#ifdef RDF_AUTOMAP
	if ( tr.refdef.rdflags & RDF_AUTOMAP )
	{
		RE_RenderAutoMap();
	}
#endif
}

#if 0 //rwwFIXMEFIXME: Disable this before release!!!!!! I am just trying to find a crash bug.
int R_GetRNumEntities(void)
{
	return r_numentities;
}

void R_SetRNumEntities(int num)
{
	r_numentities = num;
}
#endif
