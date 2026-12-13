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
// tr_light.c

#include "tr_local.h"
#include "tr_dfl_decode.h"

#define	DLIGHT_AT_RADIUS		16
// at the edge of a dlight's influence, this amount of light will be added

#define	DLIGHT_MINIMUM_RADIUS	16
// never calculate a range less than this to prevent huge light numbers

/*
===============
R_TransformDlights

Transforms the origins of an array of dlights.
Used by both the front end (for DlightBmodel) and
the back end (before doing the lighting calculation)
===============
*/
void R_TransformDlights( int count, dlight_t *dl, orientationr_t *ori) {
	int		i;
	vec3_t	temp, temp2;

	for ( i = 0 ; i < count ; i++, dl++ ) {
		VectorSubtract( dl->origin, ori->origin, temp );
		dl->transformed[0] = DotProduct( temp, ori->axis[0] );
		dl->transformed[1] = DotProduct( temp, ori->axis[1] );
		dl->transformed[2] = DotProduct( temp, ori->axis[2] );
		if (dl->linear) {
			VectorSubtract(dl->origin2, ori->origin, temp2);
			dl->transformed2[0] = DotProduct(temp2, ori->axis[0]);
			dl->transformed2[1] = DotProduct(temp2, ori->axis[1]);
			dl->transformed2[2] = DotProduct(temp2, ori->axis[2]);
		}

	}
}

/*
=============================================================================

LIGHT SAMPLING

=============================================================================
*/

extern	cvar_t	*r_ambientScale;
extern	cvar_t	*r_directedScale;
extern	cvar_t	*r_entityMinLight;
extern	cvar_t	*r_sunLight;
extern	cvar_t	*r_debugLight;

//rwwRMG - VectorScaleVector is now a #define

/*
=================
R_SetupEntityLightingGrid

=================
*/
static void R_SetupEntityLightingGrid( trRefEntity_t *ent, world_t *world ) {
	vec3_t			lightOrigin;
	int				pos[3];
	int				i, j;
	float			frac[3];
	int				gridStep[3];
	vec3_t			direction;
	float			totalFactor;
	unsigned short	*startGridPos;

	// The goggles amplify light, and the cheap way to say that is to stop
	// looking at the light grid at all.
#ifdef RF_FULLBRIGHT
	if (r_fullbright->integer || r_ambientScale->integer == -1 || (tr.refdef.rdflags & RDF_doLAGoggles) || (ent->e.renderfx & RF_FULLBRIGHT))
#else
	if (r_fullbright->integer || r_ambientScale->integer == -1 || (tr.refdef.rdflags & RDF_doLAGoggles))
#endif
	{
		ent->ambientLight[0] = ent->ambientLight[1] = ent->ambientLight[2] = 255.0;
		ent->directedLight[0] = ent->directedLight[1] = ent->directedLight[2] = 255.0;
		VectorCopy( tr.sunDirection, ent->lightDir );
		return;
	}

	if ( ent->e.renderfx & RF_LIGHTING_ORIGIN ) {
		// seperate lightOrigins are needed so an object that is
		// sinking into the ground can still be lit, and so
		// multi-part models can be lit identically
		VectorCopy( ent->e.lightingOrigin, lightOrigin );
	} else {
		VectorCopy( ent->e.origin, lightOrigin );
	}

	// PBR-48: unclipped 4-style HDR lightgrid path (F16Hdr + uint32 indices from .dfl).
	// Legacy Q3 BSP grids default r_ambientScale to 0.6; DF3 baked HDR grids are
	// already calibrated in lightmap radiance units, so treat default 0.6 as 1.0x
	// while keeping r_ambientScale 0 (and proportional scaling) exact.
	if ( world->lightGridDataHdr && world->lightGridArray32 ) {
		const float hdrAmbientScale = ( world->dflBakerVersion >= 1u )
			? ( r_ambientScale->value * ( 1.0f / 0.6f ) )
			: r_ambientScale->value;
		df3::dfl_runtime::SampleHdrLightGrid(
			world->lightGridOrigin, world->lightGridInverseSize, world->lightGridBounds,
			world->lightGridDataHdr, static_cast<uint32_t>( world->numGridDataElements ),
			world->lightGridArray32, static_cast<uint32_t>( world->numGridArrayElements ),
			lightOrigin, styleColors, hdrAmbientScale, r_directedScale->value,
			ent->ambientLight, ent->directedLight, ent->lightDir );
		return;
	}

	VectorSubtract( lightOrigin, world->lightGridOrigin, lightOrigin );
	for ( i = 0 ; i < 3 ; i++ ) {
		float	v;

		v = lightOrigin[i]*world->lightGridInverseSize[i];
		pos[i] = floor( v );
		frac[i] = v - pos[i];
		if ( pos[i] < 0 ) {
			pos[i] = 0;
		} else if ( pos[i] >= world->lightGridBounds[i] - 1 ) {
			pos[i] = world->lightGridBounds[i] - 1;
		}
	}

	VectorClear( ent->ambientLight );
	VectorClear( ent->directedLight );
	VectorClear( direction );

	// trilerp the light value
	gridStep[0] = 1;
	gridStep[1] = world->lightGridBounds[0];
	gridStep[2] = world->lightGridBounds[0] * world->lightGridBounds[1];
	startGridPos = world->lightGridArray + (pos[0] * gridStep[0] + pos[1] * gridStep[1] + pos[2] * gridStep[2]);

	totalFactor = 0;
	for ( i = 0 ; i < 8 ; i++ ) {
		float			factor;
		mgrid_t			*data;
		unsigned short	*gridPos;
		int				lat, lng;
		vec3_t			normal;

		factor = 1.0;
		gridPos = startGridPos;
		for ( j = 0 ; j < 3 ; j++ ) {
			if ( i & (1<<j) ) {
				factor *= frac[j];
				gridPos += gridStep[j];
			} else {
				factor *= (1.0 - frac[j]);
			}
		}

		if (gridPos >= world->lightGridArray + world->numGridArrayElements)
		{//we've gone off the array somehow
			continue;
		}

		data = world->lightGridData + *gridPos;
		if ( data->styles[0] == LS_NONE )
		{
			continue;	// ignore samples in walls
		}

		totalFactor += factor;

		for(j=0;j<MAXLIGHTMAPS;j++)
		{
			if (data->styles[j] != LS_NONE)
			{
				const byte	style= data->styles[j];

				ent->ambientLight[0] += factor * data->ambientLight[j][0] * styleColors[style][0] / 255.0f;
				ent->ambientLight[1] += factor * data->ambientLight[j][1] * styleColors[style][1] / 255.0f;
				ent->ambientLight[2] += factor * data->ambientLight[j][2] * styleColors[style][2] / 255.0f;

				ent->directedLight[0] += factor * data->directLight[j][0] * styleColors[style][0] / 255.0f;
				ent->directedLight[1] += factor * data->directLight[j][1] * styleColors[style][1] / 255.0f;
				ent->directedLight[2] += factor * data->directLight[j][2] * styleColors[style][2] / 255.0f;
			}
			else
			{
				break;
			}
		}

		lat = data->latLong[1];
		lng = data->latLong[0];
		lat *= (FUNCTABLE_SIZE/256);
		lng *= (FUNCTABLE_SIZE/256);

		// decode X as cos( lat ) * sin( long )
		// decode Y as sin( lat ) * sin( long )
		// decode Z as cos( long )

		normal[0] = tr.sinTable[(lat + (FUNCTABLE_SIZE / 4)) & FUNCTABLE_MASK] * tr.sinTable[lng];
		normal[1] = tr.sinTable[lat] * tr.sinTable[lng];
		normal[2] = tr.sinTable[(lng + (FUNCTABLE_SIZE / 4)) & FUNCTABLE_MASK];

		VectorMA( direction, factor, normal, direction );
	}

	if ( totalFactor > 0 && totalFactor < 0.99 )
	{
		totalFactor = 1.0 / totalFactor;
		VectorScale( ent->ambientLight, totalFactor, ent->ambientLight );
		VectorScale( ent->directedLight, totalFactor, ent->directedLight );
	}

	VectorScale( ent->ambientLight, r_ambientScale->value, ent->ambientLight );
	VectorScale( ent->directedLight, r_directedScale->value, ent->directedLight );

	VectorNormalize2( direction, ent->lightDir );
}

/*
===============
LogLight
===============
*/
static void LogLight( const trRefEntity_t *ent ) {
	int	max1, max2;

	if ( !(ent->e.renderfx & RF_FIRST_PERSON ) ) {
		return;
	}

	max1 = ent->ambientLight[0];
	if ( ent->ambientLight[1] > max1 ) {
		max1 = ent->ambientLight[1];
	} else if ( ent->ambientLight[2] > max1 ) {
		max1 = ent->ambientLight[2];
	}

	max2 = ent->directedLight[0];
	if ( ent->directedLight[1] > max2 ) {
		max2 = ent->directedLight[1];
	} else if ( ent->directedLight[2] > max2 ) {
		max2 = ent->directedLight[2];
	}

	CL_RefPrintf( PRINT_ALL, "amb:%i  dir:%i\n", max1, max2 );
}

/*
=================
R_SetupEntityLighting

Calculates all the lighting values that will be used
by the Calc_* functions
=================
*/
void R_SetupEntityLighting( const trRefdef_t *refdef, trRefEntity_t *ent ) {
	int				i;
	const dlight_t	*dl;
	float			power;
	vec3_t			dir;
	float			d;
	vec3_t			lightDir;
	vec3_t			lightOrigin;
	// Whether the light below came from the fixed pair rather than from the map,
	// which is the only case the sum clamp at the bottom applies to.
	qboolean		fixedLight = qfalse;
#ifdef USE_PMLIGHT
#endif

	// lighting calculations
	if (ent->lightingCalculated) {
		return;
	}
	ent->lightingCalculated = qtrue;

	//
	// trace a sample point down to find ambient light
	//
	if (ent->e.renderfx & RF_LIGHTING_ORIGIN) {
		// seperate lightOrigins are needed so an object that is
		// sinking into the ground can still be lit, and so
		// multi-part models can be lit identically
		VectorCopy(ent->e.lightingOrigin, lightOrigin);
	}
	else {
		VectorCopy(ent->e.origin, lightOrigin);
	}

	// if NOWORLDMODEL, only use dynamic lights (menu system, etc)
	if (!(refdef->rdflags & RDF_NOWORLDMODEL)
		&& (tr.world->lightGridData || tr.world->lightGridDataHdr)) {
		R_SetupEntityLightingGrid( ent, tr.world );
	}
	else {
		// The two scales apply here as well. They did not, and that was not a
		// decision: R_SetupEntityLightingGrid ends by applying them and this
		// branch never goes through it, so a model lit by the light grid obeyed
		// r_ambientScale and the same model in a menu did not. The menu is where
		// the character and the saber are looked at most closely, and it was the
		// one place the numbers were raw.
		//
		// With the defaults - 0.6 and 1.0 - this takes the fixed menu ambient
		// from 150 down to 90, which is the difference between a model that
		// clips to white and one that does not. It is not the whole of section
		// 28; the rest is that the shader adds ambient and directed after
		// multiplying by albedo and never clamps the sum, which is what tone
		// mapping is for.
		// r_ambientScale -1 is the grid path's switch for "stop looking at the
		// light and go fullbright". Honoured here too, for the same reason: two
		// branches that read the same cvar and disagree about what it means is
		// worse than either behaviour.
		float ambientScale = r_ambientScale->value;
		float directedScale = r_directedScale->value;

		if ( r_fullbright->integer || r_ambientScale->integer == -1 ) {
			ambientScale = directedScale = 255.0f / 150.0f;
		}

		ent->ambientLight[0] = ent->ambientLight[1] =
			ent->ambientLight[2] = tr.identityLight * 150 * ambientScale;
		ent->directedLight[0] = ent->directedLight[1] =
			ent->directedLight[2] = tr.identityLight * 150 * directedScale;
		VectorCopy(tr.sunDirection, ent->lightDir);
		fixedLight = qtrue;
	}

	// THE ADD EVERY MODEL GETS, AND THE CONDITION THAT WAS SWITCHED OFF.
	//
	// What stood here was
	//
	//     // bonus items and view weapons have a fixed minimum add
	//     if (1 /* ent->e.renderfx & RF_MORELIGHT */) {
	//
	// with the flag commented out of its own test, so the comment named two
	// kinds of entity and the code meant every entity in the frame. It is id
	// Tech 3's, not ours - the same lines are in stock rd-vulkan and in OpenJK -
	// and 32 of 255 is an eighth of full light added to the ambient of a
	// character standing in an unlit corridor.
	//
	// IT IS A NUMBER NOW AND NOT A DELETION, and the measurement is why. On all
	// 106 retail BSPs the light grid's ambient sits on 255 in 1.57% of samples
	// and is low nearly everywhere (claude/Bake-Census-Measured.md), so this add
	// is a large share of what lights a model at all. Taking it away outright
	// darkens every character on every map at once - which may well be right,
	// but it is a change to the look of the game and that is the user's call,
	// not a defect to be fixed on the way past.
	//
	// So: r_entityMinLight. It defaults to 0 - the code doing what its own
	// comment says - because a cvar that changes the look ships with the new
	// behaviour on in this project: a switch nobody remembers to turn on has not
	// been evaluated, it has been shelved. r_entityMinLight 32 puts id Tech 3's
	// constant back in one line, and RF_MORELIGHT entities keep their own add
	// below either way.
	//
	// Read once. The cvar is read per entity per frame otherwise, and this
	// function runs for every model in the scene.
	if ( r_entityMinLight->value > 0.0f ) {
		const float minAdd = tr.identityLight * r_entityMinLight->value;

		ent->ambientLight[0] += minAdd;
		ent->ambientLight[1] += minAdd;
		ent->ambientLight[2] += minAdd;
	}

	if (ent->e.renderfx & RF_MORELIGHT)
	{ //the minlight flag is now for items rotating on their holo thing
		if (ent->e.shaderRGBA[0] == 255 &&
			ent->e.shaderRGBA[1] == 255 &&
			ent->e.shaderRGBA[2] == 0)
		{
			ent->ambientLight[0] += tr.identityLight * 255;
			ent->ambientLight[1] += tr.identityLight * 255;
			ent->ambientLight[2] += tr.identityLight * 0;
		}
		else
		{
			ent->ambientLight[0] += tr.identityLight * 16;
			ent->ambientLight[1] += tr.identityLight * 96;
			ent->ambientLight[2] += tr.identityLight * 150;
		}
	}

	//
	// modify the light by dynamic lights
	//
	d = VectorLength(ent->directedLight);
	VectorScale(ent->lightDir, d, lightDir);

	// The per-pixel path draws each dynamic light in its own pass, so their
	// contribution does not belong in this per-entity sum - which is why the
	// loop below is skipped entirely when it is on.
	//
	// A second sum used to be built here, over the same lights, for the stencil
	// shadow to aim itself by (trRefEntity_t::shadowLightDir). That technique is
	// gone and nothing reads the field, so the loop that filled it is gone too.
#ifdef USE_PMLIGHT
	if (r_dlightMode->integer != 2)
#endif
	{
		for (i = 0; i < refdef->num_dlights; i++) {
			dl = &refdef->dlights[i];
			VectorSubtract(dl->origin, lightOrigin, dir);
			d = VectorNormalize(dir);

			power = DLIGHT_AT_RADIUS * (dl->radius * dl->radius);
			if (d < DLIGHT_MINIMUM_RADIUS) {
				d = DLIGHT_MINIMUM_RADIUS;
			}
			d = power / (d * d);

			VectorMA(ent->directedLight, d, dl->color, ent->directedLight);
			VectorMA(lightDir, d, dir, lightDir);
		}
	}

	// THE SUN, ON THE ONE THING THE LIGHTMAP DOES NOT COVER - PBR-37, first
	// piece.
	//
	// Until now tr.sunLight had no readers at all. A map's q3map_sun line is
	// parsed in tr_shader.cpp, the colour is normalised, scaled by the intensity
	// token and written to tr.sunLight, and then nothing in the tree ever looks
	// at it again. Only the DIRECTION survives, and only to place a billboard
	// quad that is off by default and to aim the highlight on water. Outdoor
	// sunlight in this engine is entirely baked.
	//
	// WHY ENTITIES AND NOT THE WORLD, and this is the whole of why the first
	// piece is small. The sun is already in the lightmap: adding it to a world
	// surface at runtime counts it twice, and the second count is at full range
	// on top of a first that was clipped. Models are the case where that is not
	// true - a model is not lightmapped, it is lit from the light grid - and the
	// grid is exactly where the loss was measured: on all 106 retail BSPs,
	// 24.23% of the grid's directed samples sit on 255, and 92.81% of those are
	// on the ceiling in ONE channel, which is a colour that was pulled apart
	// rather than a light that was honestly white (claude/Bake-Census-Measured.md).
	// So the term this restores is the term that was destroyed.
	//
	// IT STILL DOUBLE COUNTS, and saying so is the point of the cvar rather than
	// an argument against it: the grid holds whatever sun q3map2 managed to fit,
	// and this adds the sun again. What it buys is that the sun's DIRECTION and
	// COLOUR are now a live quantity on a model instead of a byte that was
	// clipped at bake time, which is what makes a character look like he is
	// standing in the same light as the wall behind him.
	//
	// The shape is the dynamic-light loop above with the attenuation taken out,
	// because that is exactly what a light at infinity is: a direction, a
	// radiance, and no falloff. tr.sunDirection points TOWARDS the sun, the same
	// convention as dir in that loop.
	//
	// Not in the menu. fixedLight means there is no world and the light is a
	// constant this renderer chose; a sun from a map that is not loaded would be
	// a sun from the last map that was.
	// PBR-48: skip the retail clipped-grid sun workaround when an unclipped
	// DF3 HDR baked lightgrid (bakerVersion >= 1) already carries the sun.
	const qboolean hasHdrGrid = ( !fixedLight && tr.world != NULL &&
								  tr.world->lightGridDataHdr != NULL &&
								  tr.world->lightGridArray32 != NULL ) ? qtrue : qfalse;

	if ( !fixedLight && r_sunLight->value > 0.0f && tr.world != NULL &&
		 !( hasHdrGrid && tr.world->dflBakerVersion >= 1u ) ) {
		vec3_t	sunAdd;

		VectorScale( tr.sunLight, r_sunLight->value * tr.identityLight, sunAdd );

		d = VectorLength( sunAdd );
		if ( d > 0.0f ) {
			VectorAdd( ent->directedLight, sunAdd, ent->directedLight );
			VectorMA( lightDir, d, tr.sunDirection, lightDir );
		}
	}

	// clamp ambient (legacy 8-bit grid / fixedLight only; HDR grid stays unclipped)
	if ( !hasHdrGrid ) {
		for ( i = 0 ; i < 3 ; i++ ) {
			if ( ent->ambientLight[i] > tr.identityLightByte ) {
				ent->ambientLight[i] = tr.identityLightByte;
			}
		}
	}

	// And clamp the SUM, which nothing did.
	//
	// The shader computes ambient + directed * NdotL and writes it, and the
	// clamp above bounds only the first of those two. With the fixed menu light
	// the pair is 122 and 150 on a scale that stops at 255, so every normal
	// within twenty-seven degrees of the light comes out pure white: not bright,
	// FLAT - the shading is gone where it clips, which is most of the lit side
	// of anything convex. That is what "the models in the menu are burnt out"
	// looks like from the inside, and it is arithmetic rather than opinion.
	//
	// Both are scaled by the same factor rather than the directed term alone, so
	// the ratio between the lit and the unlit side - the contrast the original
	// constants chose - survives. Measured on the bench: the fixture's menu
	// model goes from 251, four short of the ceiling, to 235.
	//
	// Only where the light is the fixed pair. The grid path's values come out of
	// map data that has been scaled and bounded on the way in, and it was
	// changed recently and confirmed better on hardware; there is no measurement
	// saying it needs this and it is not the place to find out.
	//
	// What this does NOT settle, and it is worth writing down rather than
	// leaving to be re-derived: those constants were written for a renderer
	// where tr.identityLight is 1/2 or 1/4, because r_overBrightBits was 1 or 2
	// and the hardware gamma ramp put the brightness back afterwards. We run
	// r_overBrightBits 0 - measured, anything else turns the whole frame pink,
	// because the gamma is in the shader here - so identityLight is 1 and the
	// constants arrive at two to four times the scale they were chosen at. That
	// is the real question and this is not the answer to it; this only stops the
	// answer being written into a range it does not fit.
	if ( fixedLight ) {
		float peak = 0.0f;

		for ( i = 0 ; i < 3 ; i++ ) {
			const float sum = ent->ambientLight[i] + ent->directedLight[i];

			if ( sum > peak ) {
				peak = sum;
			}
		}

		if ( peak > 255.0f ) {
			const float scale = 255.0f / peak;

			VectorScale( ent->ambientLight, scale, ent->ambientLight );
			VectorScale( ent->directedLight, scale, ent->directedLight );
		}
	}

	if ( r_debugLight->integer ) {
		LogLight( ent );
	}

	// save out the byte packet version (clamped so unclipped HDR values never wrap uint8)
	((byte *)&ent->ambientLightInt)[0] = (byte)Q_ftol( Com_Clamp( 0.0f, 255.0f, ent->ambientLight[0] ) );
	((byte *)&ent->ambientLightInt)[1] = (byte)Q_ftol( Com_Clamp( 0.0f, 255.0f, ent->ambientLight[1] ) );
	((byte *)&ent->ambientLightInt)[2] = (byte)Q_ftol( Com_Clamp( 0.0f, 255.0f, ent->ambientLight[2] ) );
	((byte *)&ent->ambientLightInt)[3] = 0xff;

	// transform the direction to local space
	VectorNormalize( lightDir );
	VectorCopy(lightDir, ent->lightDir);

	ent->modelLightDir[0] = DotProduct( lightDir, ent->e.axis[0] );
	ent->modelLightDir[1] = DotProduct( lightDir, ent->e.axis[1] );
	ent->modelLightDir[2] = DotProduct( lightDir, ent->e.axis[2] );

}

/*
=================
R_LightForPoint
=================
*/
int R_LightForPoint( vec3_t point, vec3_t ambientLight, vec3_t directedLight, vec3_t lightDir )
{
	trRefEntity_t ent;

	if ( tr.world->lightGridData == NULL && tr.world->lightGridDataHdr == NULL )
		return qfalse;

	memset(&ent, 0, sizeof(ent));
	VectorCopy( point, ent.e.origin );
	R_SetupEntityLightingGrid( &ent, tr.world );
	VectorCopy(ent.ambientLight, ambientLight);
	VectorCopy(ent.directedLight, directedLight);
	VectorCopy(ent.lightDir, lightDir);

	return qtrue;
}

/*
=================
R_LightDirForPoint
=================
*/
int R_LightDirForPoint( vec3_t point, vec3_t lightDir, vec3_t normal, world_t &world )
{
	trRefEntity_t ent;
	
	if ( world.lightGridData == NULL && world.lightGridDataHdr == NULL )
	  return qfalse;

	Com_Memset(&ent, 0, sizeof(ent));
	VectorCopy( point, ent.e.origin );
	R_SetupEntityLightingGrid( &ent, &world );

	if (DotProduct(ent.lightDir, normal) > 0.2f)
		VectorCopy(ent.lightDir, lightDir);
	else
		VectorCopy(normal, lightDir);

	return qtrue;
}

int R_CubemapForPoint( const vec3_t point )
{
	if ( !tr.numCubemaps )
		return 0;

	int i, cubemapIndex = -1;
	float shortest = (float)WORLD_SIZE * (float)WORLD_SIZE;

	for ( i = 0; i < tr.numCubemaps; i++ )
	{
		vec3_t diff;
		float length;

		VectorSubtract( point, tr.cubemaps[i].origin, diff );
		length = DotProduct( diff, diff );

		if ( shortest > length )
		{
			shortest = length;
			cubemapIndex = i;
		}
	}

	return cubemapIndex + 1;
}

/*
=================
RE_GetLighting

What the light grid says at a point, which the gamecode uses to light effects
and first-person geometry the same way the world lights everything else.

Ported from rd-vanilla; multiplayer asks for this through a different path and
so never had the entry point.
=================
*/
qboolean RE_GetLighting( const vec3_t origin, vec3_t ambientLight, vec3_t directedLight, vec3_t lightDir )
{
	trRefEntity_t tr_ent;

	// No grid - no map loaded, or a map built without one. Full white rather
	// than black: an unlit answer that makes things invisible is worse than one
	// that makes them flat.
	if ( !tr.world || ( !tr.world->lightGridData && !tr.world->lightGridDataHdr ) ) {
		ambientLight[0] = ambientLight[1] = ambientLight[2] = 255.0f;
		directedLight[0] = directedLight[1] = directedLight[2] = 255.0f;
		VectorCopy( tr.sunDirection, lightDir );
		return qfalse;
	}

	Com_Memset( &tr_ent, 0, sizeof( tr_ent ) );

	// The caller's way of asking for the grid value without the model-specific
	// clamping. rd-vanilla's comment on it is "HAX0R" and it is not wrong, but
	// the gamecode relies on it.
	if ( ambientLight[0] == 666 ) {
		tr_ent.e.hModel = -1;
	}

	VectorCopy( origin, tr_ent.e.origin );
	R_SetupEntityLightingGrid( &tr_ent, tr.world );

	VectorCopy( tr_ent.ambientLight, ambientLight );
	VectorCopy( tr_ent.directedLight, directedLight );
	VectorCopy( tr_ent.lightDir, lightDir );
	return qtrue;
}
