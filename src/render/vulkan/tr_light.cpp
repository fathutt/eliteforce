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
#include "tr_char_shadows.h"
#include "tr_pbr_specialty.h"
#include "tr_dfw.h"
#include "core/surfaceflags.h"

#define	DLIGHT_AT_RADIUS		16
// at the edge of a dlight's influence, this amount of light will be added

#define	DLIGHT_MINIMUM_RADIUS	16
// never calculate a range less than this to prevent huge light numbers

// ENG-52 (BUG-16): Fast temporally-damped chest+head sun-visibility probe for
// skeletal characters on baked HDR maps. Prevents coarse 64x64x128 lightgrid cells
// from leaking warm direct sunlight onto NPCs standing inside building shadows.
namespace {

struct CharSunVisSlot {
	const void *key = nullptr;
	float       vis = 1.0f;
	int         lastTimeMs = 0;
};

constexpr int kCharSunVisSlots = 64;
CharSunVisSlot g_charSunVisCache[kCharSunVisSlots];
const world_t *g_charSunVisWorld = nullptr;

float QueryCharacterSunVisibility( const world_t *world, const trRefEntity_t *ent,
	const vec3_t lightOrigin, const vec3_t sunDir, int timeMs )
{
	if ( world != g_charSunVisWorld ) {
		for ( int i = 0; i < kCharSunVisSlots; ++i ) {
			g_charSunVisCache[i] = CharSunVisSlot{};
		}
		g_charSunVisWorld = world;
	}

	auto traceLit = [&]( float zOff ) -> bool {
		vec3_t start, end;
		VectorCopy( lightOrigin, start );
		start[2] += zOff;
		VectorMA( start, 4096.0f, sunDir, end );
		trace_t hit;
		CM_BoxTrace( &hit, start, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID );
		if ( hit.startsolid || hit.allsolid ) {
			return false;
		}
		return ( hit.fraction >= 1.0f ) || ( ( hit.surfaceFlags & SURF_SKY ) != 0 );
	};

	const float targetVis = ( traceLit( 12.0f ) ? 0.5f : 0.0f ) + ( traceLit( 28.0f ) ? 0.5f : 0.0f );
	const void *key = ent->e.dfoEntityKey
		? reinterpret_cast<const void *>( static_cast<uintptr_t>( ent->e.dfoEntityKey ) )
		: nullptr;
	if ( !key ) {
		return targetVis;
	}

	int slotIdx = -1;
	int oldestIdx = 0;
	int oldestTime = g_charSunVisCache[0].lastTimeMs;
	for ( int i = 0; i < kCharSunVisSlots; ++i ) {
		if ( g_charSunVisCache[i].key == key ) {
			slotIdx = i;
			break;
		}
		if ( g_charSunVisCache[i].key == nullptr ) {
			slotIdx = i;
			break;
		}
		if ( g_charSunVisCache[i].lastTimeMs < oldestTime ) {
			oldestTime = g_charSunVisCache[i].lastTimeMs;
			oldestIdx = i;
		}
	}
	if ( slotIdx < 0 ) {
		slotIdx = oldestIdx;
	}

	CharSunVisSlot &slot = g_charSunVisCache[slotIdx];
	if ( slot.key != key || timeMs < slot.lastTimeMs || ( timeMs - slot.lastTimeMs ) > 500 ) {
		slot.key = key;
		slot.vis = targetVis;
		slot.lastTimeMs = timeMs;
		return slot.vis;
	}

	const float dtSec = static_cast<float>( timeMs - slot.lastTimeMs ) * 0.001f;
	slot.vis = df3::char_shadows::StepDampedVisibility( slot.vis, targetVis, dtSec );
	slot.lastTimeMs = timeMs;
	return slot.vis;
}

} // namespace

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
		// ENG-45 (BUG-13): Large static .dfo props (boulders, cliffs, structures)
		// sample exterior surface probes across their world AABB so their own
		// closed shell never forces LS_NONE self-occlusion at the buried origin.
		if ( !( ent->e.renderfx & RF_LIGHTING_ORIGIN ) && ent->e.hModel > 0 ) {
			const model_t *mod = R_GetModelByHandle( ent->e.hModel );
			if ( mod && mod->type == MOD_DFO ) {
				vec3_t localMin, localMax, wMin, wMax;
				R_ModelBounds( ent->e.hModel, localMin, localMax );
				df3::char_shadows::ComputeEntityWorldAabb(
					ent->e.origin, ent->e.axis, localMin, localMax, wMin, wMax );
				df3::dfl_runtime::SampleHdrLightGridBounds(
					world->lightGridOrigin, world->lightGridInverseSize, world->lightGridBounds,
					world->lightGridDataHdr, static_cast<uint32_t>( world->numGridDataElements ),
					world->lightGridArray32, static_cast<uint32_t>( world->numGridArrayElements ),
					wMin, wMax, styleColors, hdrAmbientScale, r_directedScale->value,
					ent->ambientLight, ent->directedLight, ent->lightDir );
				return;
			}
		}
		df3::dfl_runtime::SampleHdrLightGrid(
			world->lightGridOrigin, world->lightGridInverseSize, world->lightGridBounds,
			world->lightGridDataHdr, static_cast<uint32_t>( world->numGridDataElements ),
			world->lightGridArray32, static_cast<uint32_t>( world->numGridArrayElements ),
			lightOrigin, styleColors, hdrAmbientScale, r_directedScale->value,
			ent->ambientLight, ent->directedLight, ent->lightDir );
		df3::dfl_runtime::CompressHdrEntityLight( ent->ambientLight, ent->directedLight );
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
	float			d;
	vec3_t			lightDir;
	vec3_t			lightOrigin;
	// Whether the light below came from the fixed pair rather than from the map,
	// which is the only case the sum clamp at the bottom applies to.
	qboolean		fixedLight = qfalse;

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
		// The two scales apply here as well.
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
	if ( r_entityMinLight->value > 0.0f ) {
		const float minAdd = tr.identityLight * r_entityMinLight->value;

		ent->ambientLight[0] += minAdd;
		ent->ambientLight[1] += minAdd;
		ent->ambientLight[2] += minAdd;
	}

	// CIN-03: 3-point space lighting rig for space cinematics, skyportals, and orbital ships
	// (prevents diffuse-lit ships/stations in empty skyrooms from rendering black).
	const qboolean wantSpaceRig = ( refdef->spaceLightEnable
		|| ( ( refdef->rdflags & RDF_SKYBOXPORTAL ) != 0 )
		|| ( ( ent->e.renderfx & RF_SPACE_LIGHT ) != 0 ) ) ? qtrue : qfalse;
	if ( wantSpaceRig ) {
		df3::pbr_specialty::SpaceLightRigInput rig{};
		rig.explicitEnable = ( refdef->spaceLightEnable != qfalse );
		rig.isSkyPortal    = ( ( refdef->rdflags & RDF_SKYBOXPORTAL ) != 0 )
			|| ( ( ent->e.renderfx & RF_SPACE_LIGHT ) != 0 );
		if ( VectorLength( refdef->spaceKeyDir ) > 1e-3f ) {
			VectorCopy( refdef->spaceKeyDir, rig.keyDir );
			VectorCopy( refdef->spaceKeyColor, rig.keyColor );
			VectorCopy( refdef->spaceFillColor, rig.fillColor );
			VectorCopy( refdef->spaceRimColor, rig.rimColor );
		}
		if ( df3::pbr_specialty::ApplySpaceThreePointLight( rig, ent->ambientLight, ent->directedLight, ent->lightDir ) ) {
			fixedLight = qtrue;
		}
	}

	// Legacy RF_MORELIGHT cyan ambient injection (+16/+96/+150) removed:
	// in linear HDR it turned cutscene actors with SET_MORELIGHT into cyan floodlights;
	// proper baked GI + lightgrid now illuminates characters naturally.

	//
	// modify the light by dynamic lights
	//
	d = VectorLength(ent->directedLight);
	VectorScale(ent->lightDir, d, lightDir);

	// Dynamic lights are evaluated per-pixel on the GPU SSBO path (PBR-59),
	// so they are not folded into the per-entity lightgrid vector here.

	// THE SUN, ON THE ONE THING THE LIGHTMAP DOES NOT COVER - PBR-37, first
	// piece.
	const qboolean hasHdrGrid = ( !fixedLight && tr.world != nullptr &&
								  tr.world->lightGridDataHdr != nullptr &&
								  tr.world->lightGridArray32 != nullptr ) ? qtrue : qfalse;

	// ENG-52 (BUG-16) / REF-04: On baked HDR maps with a sky sun/moon, suppress coarse
	// lightgrid sun-leak onto direct-pose skeletal characters standing in building shadows.
	if ( hasHdrGrid && tr.world->dflBakerVersion >= 1u &&
		 ent->e.dfoSkinMatrices != nullptr && ( ent->e.renderfx & RF_LIGHTING_ORIGIN ) &&
		 !( ent->e.renderfx & RF_FIRST_PERSON ) )
	{
		vec3_t skySunDir, skySunColor;
		if ( R_DfwGetSkyParams( tr.world, skySunDir, skySunColor, nullptr, nullptr, nullptr ) ) {
			const float sunMax = std::max( skySunColor[0], std::max( skySunColor[1], skySunColor[2] ) );
			if ( sunMax > 1e-4f && VectorNormalize( skySunDir ) > 1e-4f ) {
				const float sunVis = QueryCharacterSunVisibility( tr.world, ent, lightOrigin, skySunDir, refdef->time );
				const float dirMul = df3::char_shadows::ComputeSunOcclusionDirectedMul( ent->lightDir, skySunDir, sunVis );
				if ( dirMul < 0.999f ) {
					VectorScale( ent->directedLight, dirMul, ent->directedLight );
					VectorScale( ent->lightDir, VectorLength( ent->directedLight ), lightDir );
				}
			}
		}
	}

	if ( !fixedLight && r_sunLight->value > 0.0f && tr.world != nullptr &&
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

	if ( tr.world->lightGridData == nullptr && tr.world->lightGridDataHdr == nullptr )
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
	
	if ( world.lightGridData == nullptr && world.lightGridDataHdr == nullptr )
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
