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
#include "tr_sky_projection.h"
#include "tr_sky_horizon.h"
#include "tr_sky_orbital.h"
#include "asset/dfl.h"
#include "asset/dfw.h"
#include <cstdlib>

#define CLOUD_SUBDIVISIONS		8
#define HALF_CLOUD_SUBDIVISIONS	(CLOUD_SUBDIVISIONS/2)

static float s_cloudTexCoords[6][CLOUD_SUBDIVISIONS + 1][CLOUD_SUBDIVISIONS + 1][2];
static const int sky_texorder[6] = { 0, 2, 1, 3, 4, 5 };
static vec3_t	s_cloudPoints[CLOUD_SUBDIVISIONS + 1][CLOUD_SUBDIVISIONS + 1];

/*
===================================================================================

CLOUD DOME VERTEX GENERATION (sky box itself uses a 1-draw fullscreen triangle)

===================================================================================
*/

static void MakeCloudVec( float s, float t, int axis, vec3_t outXYZ )
{
	const float boxSize = backEnd.viewParms.zFar / 1.75f;		// div sqrt(3)

	SkyVecForST( axis, s, t, outXYZ );
	VectorScale( outXYZ, boxSize, outXYZ );
}

static qboolean CullPoints( vec4_t v[], const int count )
{
	const cplane_t	*frust;
	int				i, j;
	float			dist;

	for (i = 0; i < 5; i++) {
		frust = &backEnd.viewParms.frustum[i];
		for (j = 0; j < count; j++) {
			dist = DotProduct(v[j], frust->normal) - frust->dist;
			if (dist >= 0) {
				break;
			}
		}
		if (j == count) {
			return qtrue;
		}
	}

	return qfalse;
}

static qboolean CullCloudSide( const int mins[2], const int maxs[2] )
{
	int s, t;
	vec4_t v[4];

	if (r_nocull->integer)
		return qfalse;

	s = mins[0] + HALF_CLOUD_SUBDIVISIONS;
	t = mins[1] + HALF_CLOUD_SUBDIVISIONS;
	VectorAdd(s_cloudPoints[t][s], backEnd.viewParms.ori.origin, v[0]);

	s = mins[0] + HALF_CLOUD_SUBDIVISIONS;
	t = maxs[1] + HALF_CLOUD_SUBDIVISIONS;
	VectorAdd(s_cloudPoints[t][s], backEnd.viewParms.ori.origin, v[1]);

	s = maxs[0] + HALF_CLOUD_SUBDIVISIONS;
	t = mins[1] + HALF_CLOUD_SUBDIVISIONS;
	VectorAdd(s_cloudPoints[t][s], backEnd.viewParms.ori.origin, v[2]);

	s = maxs[0] + HALF_CLOUD_SUBDIVISIONS;
	t = maxs[1] + HALF_CLOUD_SUBDIVISIONS;
	VectorAdd(s_cloudPoints[t][s], backEnd.viewParms.ori.origin, v[3]);

	return CullPoints(v, 4);
}

static void FillCloudSide( const int mins[2], const int maxs[2], float skyTexCoords[CLOUD_SUBDIVISIONS + 1][CLOUD_SUBDIVISIONS + 1][2] )
{
	const int vertexStart = tess.numVertexes;
	const int tHeight = maxs[1] - mins[1] + 1;
	const int sWidth = maxs[0] - mins[0] + 1;
	int s, t;

	if (CullCloudSide(mins, maxs))
		return;

	if (tess.numVertexes + tHeight * sWidth > SHADER_MAX_VERTEXES)
		Com_Error(ERR_DROP, "SHADER_MAX_VERTEXES hit in %s()", __func__);

	if (tess.numIndexes + (tHeight - 1) * (sWidth - 1) * 6 > SHADER_MAX_INDEXES)
		Com_Error(ERR_DROP, "SHADER_MAX_INDEXES hit in %s()", __func__);

	for (t = mins[1] + HALF_CLOUD_SUBDIVISIONS; t <= maxs[1] + HALF_CLOUD_SUBDIVISIONS; t++)
	{
		for (s = mins[0] + HALF_CLOUD_SUBDIVISIONS; s <= maxs[0] + HALF_CLOUD_SUBDIVISIONS; s++)
		{
			VectorAdd(s_cloudPoints[t][s], backEnd.viewParms.ori.origin, tess.xyz[tess.numVertexes]);
			tess.texCoords[0][tess.numVertexes][0] = skyTexCoords[t][s][0];
			tess.texCoords[0][tess.numVertexes][1] = skyTexCoords[t][s][1];
			tess.numVertexes++;
		}
	}

	for (t = 0; t < tHeight - 1; t++)
	{
		for (s = 0; s < sWidth - 1; s++)
		{
			tess.indexes[tess.numIndexes++] = vertexStart + s + t * sWidth;
			tess.indexes[tess.numIndexes++] = vertexStart + s + (t + 1) * sWidth;
			tess.indexes[tess.numIndexes++] = vertexStart + s + 1 + t * sWidth;

			tess.indexes[tess.numIndexes++] = vertexStart + s + (t + 1) * sWidth;
			tess.indexes[tess.numIndexes++] = vertexStart + s + 1 + (t + 1) * sWidth;
			tess.indexes[tess.numIndexes++] = vertexStart + s + 1 + t * sWidth;
		}
	}
}

static uint32_t	sky_fullscreen_pipeline;
static qboolean	sky_fullscreen_pipeline_built;

// SKY-01: fullscreen single-triangle pipeline sampling the sky cubemap by
// reconstructed world-space ray direction. Checked with memcmp so vid_restart
// cannot leave a stale pipeline index behind.
static uint32_t R_SkyFullscreenPipeline( void )
{
	Vk_Pipeline_Def def;

	Com_Memset( &def, 0, sizeof( def ) );
	def.shader_type = TYPE_SKY_FULLSCREEN;
	def.face_culling = CT_TWO_SIDED;

	if ( sky_fullscreen_pipeline_built ) {
		Vk_Pipeline_Def current;

		vk_get_pipeline_def( sky_fullscreen_pipeline, &current );

		if ( memcmp( &current, &def, sizeof( def ) ) == 0 ) {
			return sky_fullscreen_pipeline;
		}
	}

	sky_fullscreen_pipeline = vk_find_pipeline_ext( 0, &def, qtrue );
	sky_fullscreen_pipeline_built = qtrue;

	return sky_fullscreen_pipeline;
}

static uint32_t	sky_horizon_pipeline;
static qboolean	sky_horizon_pipeline_built;

// SKY-10: fullscreen single-triangle pipeline for 2.5D cylindrical distant
// horizon rings, composited premultiplied-alpha over the sky cubemap at
// DEPTH_RANGE_ONE (zero zFar inflation).
static uint32_t R_SkyHorizonPipeline( void )
{
	Vk_Pipeline_Def def;

	Com_Memset( &def, 0, sizeof( def ) );
	def.shader_type = TYPE_SKY_HORIZON;
	def.face_culling = CT_TWO_SIDED;
	def.state_bits = GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA;

	if ( sky_horizon_pipeline_built ) {
		Vk_Pipeline_Def current;

		vk_get_pipeline_def( sky_horizon_pipeline, &current );

		if ( memcmp( &current, &def, sizeof( def ) ) == 0 ) {
			return sky_horizon_pipeline;
		}
	}

	sky_horizon_pipeline = vk_find_pipeline_ext( 0, &def, qtrue );
	sky_horizon_pipeline_built = qtrue;

	return sky_horizon_pipeline;
}

static uint32_t	sky_orbital_pipeline;
static qboolean	sky_orbital_pipeline_built;

// SKY-15: fullscreen single-triangle pipeline for procedural orbital planet sky.
static uint32_t R_SkyOrbitalPipeline( void )
{
	Vk_Pipeline_Def def;

	Com_Memset( &def, 0, sizeof( def ) );
	def.shader_type = TYPE_SKY_ORBITAL;
	def.face_culling = CT_TWO_SIDED;
	def.state_bits = 0;

	if ( sky_orbital_pipeline_built ) {
		Vk_Pipeline_Def current;

		vk_get_pipeline_def( sky_orbital_pipeline, &current );

		if ( memcmp( &current, &def, sizeof( def ) ) == 0 ) {
			return sky_orbital_pipeline;
		}
	}

	sky_orbital_pipeline = vk_find_pipeline_ext( 0, &def, qtrue );
	sky_orbital_pipeline_built = qtrue;

	return sky_orbital_pipeline;
}

static bool ParseVec3String( const char *s, float out[3] )
{
	if ( s == nullptr || s[0] == '\0' ) {
		return false;
	}
	const char *p = s;
	float v[3] = { 0.0f, 0.0f, 0.0f };
	for ( int i = 0; i < 3; ++i ) {
		char *end = nullptr;
		v[i] = std::strtof( p, &end );
		if ( end == p ) {
			return false;
		}
		p = end;
	}
	const float lenSq = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
	if ( lenSq <= 1e-8f ) {
		return false;
	}
	out[0] = v[0];
	out[1] = v[1];
	out[2] = v[2];
	return true;
}

static bool ResolveActiveOrbitalParams( df3::sky_orbital::OrbitalParams &out )
{
	if ( r_skyPlanet && r_skyPlanet->integer < 0 ) {
		return false;
	}

	dfw::OrbitalPlanetData dfwOrb{};
	const bool hasDfw = ( R_DfwGetSkyOrbital( tr.world, &dfwOrb ) != qfalse );
	const bool hasRefdef = ( backEnd.refdef.skyOrbitalOverride != qfalse && backEnd.refdef.skyOrbitalPreset[0] != '\0' );
	const bool warpForced = ( r_skyWarp && r_skyWarp->value > 0.001f ) ||
		( backEnd.refdef.skyWarpSpeed > 0.001f ) ||
		( ( backEnd.refdef.rdflags & RDF_HYPERSPACE ) != 0 );
	const bool forced = ( r_skyPlanet && r_skyPlanet->integer > 0 );
	if ( !hasDfw && !hasRefdef && !forced && !warpForced ) {
		return false;
	}

	if ( hasDfw ) {
		out = df3::sky_orbital::OrbitalParams{};
		VectorCopy( dfwOrb.dir, out.dir );
		out.angularRadiusDeg = dfwOrb.angularRadiusDeg;
		out.atmoRatio = dfwOrb.atmoRatio;
		VectorCopy( dfwOrb.atmoColor, out.atmoColor );
		out.atmoThickness = dfwOrb.atmoThickness;
		VectorCopy( dfwOrb.surfaceColorA, out.surfaceColorA );
		VectorCopy( dfwOrb.surfaceColorB, out.surfaceColorB );
		VectorCopy( dfwOrb.nightColor, out.nightColor );
		out.cloudCoverage = dfwOrb.cloudCoverage;
		out.spinSpeed = dfwOrb.spinSpeed;
		out.starDensity = dfwOrb.starDensity;
		VectorCopy( dfwOrb.ringNormal, out.ringNormal );
		out.ringInner = dfwOrb.ringInner;
		out.ringOuter = dfwOrb.ringOuter;
		out.style = dfwOrb.style;

		vec3_t dfwSunDir = { 0.0f, 0.0f, 0.0f };
		vec3_t dfwSunCol = { 0.0f, 0.0f, 0.0f };
		if ( R_DfwGetSkyParams( tr.world, dfwSunDir, dfwSunCol, nullptr, nullptr, nullptr ) ) {
			if ( VectorLength( dfwSunDir ) > 0.2f ) {
				VectorCopy( dfwSunDir, out.sunDir );
			}
			if ( dfwSunCol[0] > 0.0f || dfwSunCol[1] > 0.0f || dfwSunCol[2] > 0.0f ) {
				VectorCopy( dfwSunCol, out.sunColor );
			}
		}
		// P5-8: Dedicated sky_planet_sun overrides sky.sunDir for planet phase lighting
		// (r_skyPlanetSunDir below still takes priority as a live debug override).
		if ( DotProduct( dfwOrb.sunDir, dfwOrb.sunDir ) > 1e-6f ) {
			VectorCopy( dfwOrb.sunDir, out.sunDir );
		}
	} else if ( hasRefdef && df3::sky_orbital::ResolvePreset( backEnd.refdef.skyOrbitalPreset, out ) ) {
		// Resolved from per-episode / hub refdef skyOrbitalPreset (ENV-01).
	} else if ( warpForced && !forced ) {
		df3::sky_orbital::ResolvePreset( "warp_cruise", out );
	} else {
		df3::sky_orbital::ResolvePreset( "gas_amber", out );
	}

	if ( r_skyPlanetPreset && r_skyPlanetPreset->string[0] != '\0' ) {
		df3::sky_orbital::OrbitalParams preset{};
		if ( df3::sky_orbital::ResolvePreset( r_skyPlanetPreset->string, preset ) ) {
			out = preset;
		}
	}

	float parsed[3] = { 0.0f, 0.0f, 0.0f };
	if ( r_skyPlanetDir && ParseVec3String( r_skyPlanetDir->string, parsed ) ) {
		VectorCopy( parsed, out.dir );
	}
	if ( r_skyPlanetRadius && r_skyPlanetRadius->value > 0.0f ) {
		out.angularRadiusDeg = Com_Clamp( 2.0f, 80.0f, r_skyPlanetRadius->value );
	}
	if ( r_skyPlanetSunDir && ParseVec3String( r_skyPlanetSunDir->string, parsed ) ) {
		VectorCopy( parsed, out.sunDir );
	}
	if ( r_skyPlanetSpin && r_skyPlanetSpin->value >= 0.0f ) {
		out.spinSpeed = r_skyPlanetSpin->value;
	}
	if ( r_skyPlanetRings && r_skyPlanetRings->value >= 0.0f ) {
		if ( r_skyPlanetRings->value < 0.01f ) {
			out.ringOuter = 0.0f;
		} else if ( r_skyPlanetRings->value > 1.35f ) {
			out.ringInner = 1.35f;
			out.ringOuter = r_skyPlanetRings->value;
			const float rnSq = DotProduct( out.ringNormal, out.ringNormal );
			if ( rnSq < 0.25f ) {
				out.ringNormal[0] = -0.18f;
				out.ringNormal[1] = 0.36f;
				out.ringNormal[2] = 0.915f;
			}
		}
	}

	// ENV-01: resolve GPU warp starfield streak speed & travel axis (manual cvar > hyperspace > refdef > preset).
	if ( backEnd.refdef.skyWarpSpeed > 0.001f ) {
		out.warpSpeed = Com_Clamp( 0.0f, 1.0f, backEnd.refdef.skyWarpSpeed );
		if ( DotProduct( backEnd.refdef.skyWarpDir, backEnd.refdef.skyWarpDir ) > 1e-6f ) {
			VectorCopy( backEnd.refdef.skyWarpDir, out.warpDir );
		}
	}
	if ( ( backEnd.refdef.rdflags & RDF_HYPERSPACE ) != 0 ) {
		out.warpSpeed = std::max( out.warpSpeed, 0.92f );
	}
	if ( r_skyWarp && r_skyWarp->value >= 0.0f ) {
		out.warpSpeed = Com_Clamp( 0.0f, 1.0f, r_skyWarp->value );
	}
	if ( r_skyWarpDir && ParseVec3String( r_skyWarpDir->string, parsed ) ) {
		VectorCopy( parsed, out.warpDir );
	}

	df3::sky_orbital::NormalizeOrDefault( out.dir, out.dir, 0.70f, -0.35f, -0.25f );
	df3::sky_orbital::NormalizeOrDefault( out.sunDir, out.sunDir, -0.55f, 0.65f, 0.52f );
	df3::sky_orbital::NormalizeOrDefault( out.warpDir, out.warpDir, 1.0f, 0.0f, 0.0f );
	return true;
}

static void PopulateSkyOrbitalUniforms( vkUniformGlobal_t &skyGlobal,
	const df3::sky_orbital::OrbitalParams &p, bool isGroundOverlay )
{
	float center[3] = { 0.0f, 0.0f, 0.0f };
	df3::sky_orbital::ComputePlanetCenter( p.dir, p.hasPlanet ? p.angularRadiusDeg : 0.0f, center );
	skyGlobal.skyOrbitalPlanet[0] = center[0];
	skyGlobal.skyOrbitalPlanet[1] = center[1];
	skyGlobal.skyOrbitalPlanet[2] = center[2];
	skyGlobal.skyOrbitalPlanet[3] = Com_Clamp( 1.015f, 1.25f, p.atmoRatio );

	skyGlobal.skyOrbitalAtmo[0] = p.atmoColor[0];
	skyGlobal.skyOrbitalAtmo[1] = p.atmoColor[1];
	skyGlobal.skyOrbitalAtmo[2] = p.atmoColor[2];
	skyGlobal.skyOrbitalAtmo[3] = Com_Clamp( 0.0f, 2.0f, p.atmoThickness );

	skyGlobal.skyOrbitalSurfA[0] = p.surfaceColorA[0];
	skyGlobal.skyOrbitalSurfA[1] = p.surfaceColorA[1];
	skyGlobal.skyOrbitalSurfA[2] = p.surfaceColorA[2];
	skyGlobal.skyOrbitalSurfA[3] = static_cast<float>( p.style );

	skyGlobal.skyOrbitalSurfB[0] = p.surfaceColorB[0];
	skyGlobal.skyOrbitalSurfB[1] = p.surfaceColorB[1];
	skyGlobal.skyOrbitalSurfB[2] = p.surfaceColorB[2];
	skyGlobal.skyOrbitalSurfB[3] = Com_Clamp( 0.0f, 1.0f, p.cloudCoverage );

	skyGlobal.skyOrbitalNight[0] = p.nightColor[0];
	skyGlobal.skyOrbitalNight[1] = p.nightColor[1];
	skyGlobal.skyOrbitalNight[2] = p.nightColor[2];
	skyGlobal.skyOrbitalNight[3] = backEnd.refdef.floatTime * p.spinSpeed;

	skyGlobal.skyOrbitalRing[0] = p.ringNormal[0];
	skyGlobal.skyOrbitalRing[1] = p.ringNormal[1];
	skyGlobal.skyOrbitalRing[2] = p.ringNormal[2];
	skyGlobal.skyOrbitalRing[3] = p.ringOuter;

	skyGlobal.skyOrbitalExtra[0] = p.ringInner;
	skyGlobal.skyOrbitalExtra[1] = Com_Clamp( 0.0f, 2.0f, p.starDensity );
	skyGlobal.skyOrbitalExtra[2] = Com_Clamp( 0.02f, 0.5f, p.terminatorSoft );
	skyGlobal.skyOrbitalExtra[3] = isGroundOverlay ? 1.0f : 0.0f;

	skyGlobal.skyWarpParams[0] = p.warpDir[0];
	skyGlobal.skyWarpParams[1] = p.warpDir[1];
	skyGlobal.skyWarpParams[2] = p.warpDir[2];
	skyGlobal.skyWarpParams[3] = Com_Clamp( 0.0f, 1.0f, p.warpSpeed );

	skyGlobal.skyNebulaTint[0] = p.nebulaTint[0];
	skyGlobal.skyNebulaTint[1] = p.nebulaTint[1];
	skyGlobal.skyNebulaTint[2] = p.nebulaTint[2];
	skyGlobal.skyNebulaTint[3] = backEnd.refdef.floatTime;
}

static void DrawSkyOrbital( const df3::sky_orbital::OrbitalParams &p )
{
	vk_select_texture( 0 );
	vk_bind( tr.whiteImage );

	vkUniformGlobal_t skyGlobal;
	Com_Memset( &skyGlobal, 0, sizeof( skyGlobal ) );

	VectorCopy( p.sunDir, skyGlobal.skySunDir );
	skyGlobal.skySunDir[3] = 0.015f;
	VectorCopy( p.sunColor, skyGlobal.skySunColor );
	skyGlobal.skySunColor[3] = 1.0f;

	PopulateSkyOrbitalUniforms( skyGlobal, p, false );

	vk_push_uniform_global( &skyGlobal );

	DrawItem item = {};
	item.pipeline = R_SkyOrbitalPipeline();
	item.pipeline_layout = vk.pipeline_layout;
	item.depthRange = r_showsky->integer ? DEPTH_RANGE_ZERO : DEPTH_RANGE_ONE;
	item.polygonOffset = qfalse;
	item.identifier = 7;
	item.indexed = qfalse;
	item.draw.params.arrays.num_vertexes = 3;
	item.reset_uniform = qtrue;

	RB_AddDrawItemUniformBinding( item, backEnd.currentEntity );
	{
		float proj[16];
		Com_Memcpy( proj, backEnd.viewParms.projectionMatrix, sizeof( proj ) );
		proj[5] = -proj[5];
		SkyBuildFullscreenRayMatrix(
			backEnd.viewParms.world.modelViewMatrix,
			proj,
			item.mvp );
	}

	RB_AddDrawItem( backEndData->currentPass, item );

	backEnd.skyDrawCount++;
	tess.numVertexes = 0;
	tess.numIndexes = 0;
}

void R_SkyPlanetCommand_f( void )
{
	const int argc = Cmd_Argc();
	if ( argc < 2 || !Q_stricmp( Cmd_Argv( 1 ), "status" ) ) {
		df3::sky_orbital::OrbitalParams p{};
		const bool active = ResolveActiveOrbitalParams( p );
		CL_RefPrintf( PRINT_ALL,
			"skyplanet: %s (r_skyPlanet=%i, preset=\"%s\", dir=%.2f %.2f %.2f, radius=%.1f deg, rings=%.2f)\n",
			active ? "active" : "inactive",
			r_skyPlanet ? r_skyPlanet->integer : 0,
			r_skyPlanetPreset ? r_skyPlanetPreset->string : "",
			p.dir[0], p.dir[1], p.dir[2],
			p.angularRadiusDeg,
			p.ringOuter );
		CL_RefPrintf( PRINT_ALL,
			"usage: skyplanet <status|off|auto|preset|overlay <gas_amber|gas_crimson|ice_moon|ecumenopolis|gas_teal|arid_red|terrestrial>|dir <x> <y> <z>|radius <deg>|sun <x> <y> <z>|rings <outerR>>\n" );
		return;
	}

	const char *sub = Cmd_Argv( 1 );
	if ( !Q_stricmp( sub, "off" ) ) {
		Cvar_Set( "r_skyPlanet", "-1" );
		CL_RefPrintf( PRINT_ALL, "skyplanet: disabled\n" );
	} else if ( !Q_stricmp( sub, "auto" ) ) {
		Cvar_Set( "r_skyPlanet", "0" );
		Cvar_Set( "r_skyPlanetPreset", "" );
		Cvar_Set( "r_skyPlanetDir", "" );
		Cvar_Set( "r_skyPlanetRadius", "0" );
		Cvar_Set( "r_skyPlanetSunDir", "" );
		Cvar_Set( "r_skyPlanetSpin", "-1" );
		Cvar_Set( "r_skyPlanetRings", "-1" );
		CL_RefPrintf( PRINT_ALL, "skyplanet: reset to DFW auto\n" );
	} else if ( ( !Q_stricmp( sub, "preset" ) || !Q_stricmp( sub, "overlay" ) ) && argc >= 3 ) {
		df3::sky_orbital::OrbitalParams tmp{};
		if ( !df3::sky_orbital::ResolvePreset( Cmd_Argv( 2 ), tmp ) ) {
			CL_RefPrintf( PRINT_ALL, "skyplanet: unknown preset \"%s\"\n", Cmd_Argv( 2 ) );
			return;
		}
		const bool isOverlay = !Q_stricmp( sub, "overlay" );
		Cvar_Set( "r_skyPlanet", isOverlay ? "2" : "1" );
		Cvar_Set( "r_skyPlanetPreset", Cmd_Argv( 2 ) );
		CL_RefPrintf( PRINT_ALL, "skyplanet: %s %s\n", isOverlay ? "overlay" : "preset", Cmd_Argv( 2 ) );
	} else if ( !Q_stricmp( sub, "dir" ) && argc >= 5 ) {
		if ( !r_skyPlanet || r_skyPlanet->integer <= 0 ) Cvar_Set( "r_skyPlanet", "1" );
		Cvar_Set( "r_skyPlanetDir", va( "%s %s %s", Cmd_Argv( 2 ), Cmd_Argv( 3 ), Cmd_Argv( 4 ) ) );
		CL_RefPrintf( PRINT_ALL, "skyplanet: dir %s %s %s\n", Cmd_Argv( 2 ), Cmd_Argv( 3 ), Cmd_Argv( 4 ) );
	} else if ( !Q_stricmp( sub, "radius" ) && argc >= 3 ) {
		if ( !r_skyPlanet || r_skyPlanet->integer <= 0 ) Cvar_Set( "r_skyPlanet", "1" );
		Cvar_Set( "r_skyPlanetRadius", Cmd_Argv( 2 ) );
		CL_RefPrintf( PRINT_ALL, "skyplanet: radius %s deg\n", Cmd_Argv( 2 ) );
	} else if ( !Q_stricmp( sub, "sun" ) && argc >= 5 ) {
		if ( !r_skyPlanet || r_skyPlanet->integer <= 0 ) Cvar_Set( "r_skyPlanet", "1" );
		Cvar_Set( "r_skyPlanetSunDir", va( "%s %s %s", Cmd_Argv( 2 ), Cmd_Argv( 3 ), Cmd_Argv( 4 ) ) );
		CL_RefPrintf( PRINT_ALL, "skyplanet: sun %s %s %s\n", Cmd_Argv( 2 ), Cmd_Argv( 3 ), Cmd_Argv( 4 ) );
	} else if ( !Q_stricmp( sub, "rings" ) && argc >= 3 ) {
		if ( !r_skyPlanet || r_skyPlanet->integer <= 0 ) Cvar_Set( "r_skyPlanet", "1" );
		Cvar_Set( "r_skyPlanetRings", Cmd_Argv( 2 ) );
		CL_RefPrintf( PRINT_ALL, "skyplanet: rings %s\n", Cmd_Argv( 2 ) );
	} else if ( !Q_stricmp( sub, "warp" ) && argc >= 3 ) {
		Cvar_Set( "r_skyWarp", Cmd_Argv( 2 ) );
		CL_RefPrintf( PRINT_ALL, "skyplanet: warp speed %s\n", Cmd_Argv( 2 ) );
	} else {
		CL_RefPrintf( PRINT_ALL, "skyplanet: unrecognized arguments (run 'skyplanet status' for usage)\n" );
	}
}

static void DrawSkyHorizonRings( void )
{
	const dfwHorizonRing_t *rings = nullptr;
	const uint32_t ringCount = R_DfwGetHorizonRings( tr.world, &rings );
	if ( ringCount == 0 || rings == nullptr ) {
		return;
	}

	vec3_t dfwSunDir = { 0.0f, 0.0f, 0.0f };
	vec3_t dfwSunCol = { 0.0f, 0.0f, 0.0f };
	vec3_t dfwZenith = { 0.0f, 0.0f, 0.0f };
	vec3_t dfwHorizon = { 0.45f, 0.58f, 0.72f };
	float dfwCloudHeight = 512.0f;
	const qboolean hasDfwSky = R_DfwGetSkyParams(
		tr.world, dfwSunDir, dfwSunCol, dfwZenith, dfwHorizon, &dfwCloudHeight );

	vec3_t sunDir = { 0.40f, 0.75f, 0.53f };
	vec3_t sunCol = { 1.0f, 0.96f, 0.90f };
	qboolean hasSun = qfalse;
	if ( hasDfwSky && VectorLength( dfwSunDir ) > 0.2f &&
		 ( dfwSunCol[0] > 0.0f || dfwSunCol[1] > 0.0f || dfwSunCol[2] > 0.0f ) ) {
		VectorCopy( dfwSunDir, sunDir );
		VectorNormalize( sunDir );
		VectorCopy( dfwSunCol, sunCol );
		hasSun = qtrue;
	} else if ( VectorLength( tr.sunDirection ) > 0.5f &&
				( tr.sunLight[0] > 0.0f || tr.sunLight[1] > 0.0f || tr.sunLight[2] > 0.0f ) ) {
		VectorCopy( tr.sunDirection, sunDir );
		VectorNormalize( sunDir );
		VectorScale( tr.sunLight, 1.0f / 255.0f, sunCol );
		hasSun = qtrue;
	} else {
		VectorNormalize( sunDir );
	}

	const float maxCol = MAX( sunCol[0], MAX( sunCol[1], sunCol[2] ) );
	if ( maxCol > 1e-4f ) {
		sunCol[0] /= maxCol;
		sunCol[1] /= maxCol;
		sunCol[2] /= maxCol;
	}

	float rayMvp[16];
	{
		float proj[16];
		Com_Memcpy( proj, backEnd.viewParms.projectionMatrix, sizeof( proj ) );
		proj[5] = -proj[5];
		SkyBuildFullscreenRayMatrix(
			backEnd.viewParms.world.modelViewMatrix,
			proj,
			rayMvp );
	}

	const uint32_t pipeline = R_SkyHorizonPipeline();
	const Vk_Depth_Range depthRange = r_showsky->integer ? DEPTH_RANGE_ZERO : DEPTH_RANGE_ONE;

	// Rings are pre-sorted back-to-front by radius descending at map load.
	for ( uint32_t i = 0; i < ringCount; ++i ) {
		const dfwHorizonRing_t &ring = rings[i];
		if ( ring.texture == nullptr || ring.radius <= 0.0f ) {
			continue;
		}

		vk_select_texture( 0 );
		vk_bind( ring.texture );
		vk_select_texture( 1 );
		vk_bind( ring.emissive != nullptr ? ring.emissive : tr.blackImage );
		vk_select_texture( 0 );

		vkUniformGlobal_t hGlobal;
		Com_Memset( &hGlobal, 0, sizeof( hGlobal ) );
		VectorCopy( sunDir, hGlobal.skySunDir );
		VectorCopy( sunCol, hGlobal.skySunColor );

		float scaledOrg[3] = {};
		df3::sky_horizon::ComputeScaledOrigin(
			backEnd.viewParms.ori.origin,
			ring.parallaxFactor,
			ring.radius,
			scaledOrg );
		const float bandHeight = df3::sky_horizon::ComputeBandHeight(
			ring.radius, ring.texture->width, ring.texture->height );

		hGlobal.skyHorizonOrigin[0] = scaledOrg[0];
		hGlobal.skyHorizonOrigin[1] = scaledOrg[1];
		hGlobal.skyHorizonOrigin[2] = scaledOrg[2];
		hGlobal.skyHorizonOrigin[3] = ring.radius;

		hGlobal.skyHorizonParams[0] = ring.heightOffset;
		hGlobal.skyHorizonParams[1] = bandHeight;
		hGlobal.skyHorizonParams[2] = ring.fogDensityScale;
		hGlobal.skyHorizonParams[3] = ( ring.emissive != nullptr ) ? 1.0f : 0.0f;

		hGlobal.skyHorizonFog[0] = dfwHorizon[0];
		hGlobal.skyHorizonFog[1] = dfwHorizon[1];
		hGlobal.skyHorizonFog[2] = dfwHorizon[2];
		hGlobal.skyHorizonFog[3] = hasSun ? 1.0f : 0.0f;

		vk_push_uniform_global( &hGlobal );

		DrawItem item = {};
		item.pipeline = pipeline;
		item.pipeline_layout = vk.pipeline_layout;
		item.depthRange = depthRange;
		item.polygonOffset = qfalse;
		item.identifier = 7;
		item.indexed = qfalse;
		item.draw.params.arrays.num_vertexes = 3;
		item.reset_uniform = qtrue;

		RB_AddDrawItemUniformBinding( item, backEnd.currentEntity );
		Com_Memcpy( item.mvp, rayMvp, sizeof( item.mvp ) );
		RB_AddDrawItem( backEndData->currentPass, item );
		backEnd.skyDrawCount++;
	}
}

/*
================
DrawSkyFullscreen

SKY-01: one fullscreen triangle (3 vertices generated from gl_VertexIndex, no
vertex/index buffers, 0 ClipSkyPolygon calls, 1 draw call per view).
================
*/
static void DrawSkyFullscreen( image_t *cube )
{
	if ( cube == nullptr ) {
		return;
	}

	vk_select_texture( 0 );
	vk_bind( cube );

	// SKY-11 + PBR-51: upload per-view sky dome parameters (2.5D drifting clouds
	// and analytical HDR sun disc + Mie corona) via vkUniformGlobal_t.
	{
		vkUniformGlobal_t skyGlobal;
		Com_Memset( &skyGlobal, 0, sizeof( skyGlobal ) );

		vec3_t dfwSunDir = { 0.0f, 0.0f, 0.0f };
		vec3_t dfwSunCol = { 0.0f, 0.0f, 0.0f };
		vec3_t dfwZenith = { 0.0f, 0.0f, 0.0f };
		vec3_t dfwHorizon = { 0.0f, 0.0f, 0.0f };
		float dfwCloudHeight = 512.0f;
		const qboolean hasDfwSky = R_DfwGetSkyParams(
			tr.world, dfwSunDir, dfwSunCol, dfwZenith, dfwHorizon, &dfwCloudHeight );

		vec3_t sunDir = { 0.40f, 0.75f, 0.53f };
		vec3_t sunCol = { 1.0f, 0.96f, 0.90f };
		qboolean hasSun = qfalse;
		if ( hasDfwSky && VectorLength( dfwSunDir ) > 0.2f &&
			 ( dfwSunCol[0] > 0.0f || dfwSunCol[1] > 0.0f || dfwSunCol[2] > 0.0f ) ) {
			VectorCopy( dfwSunDir, sunDir );
			VectorNormalize( sunDir );
			VectorCopy( dfwSunCol, sunCol );
			hasSun = qtrue;
		} else if ( VectorLength( tr.sunDirection ) > 0.5f &&
					( tr.sunLight[0] > 0.0f || tr.sunLight[1] > 0.0f || tr.sunLight[2] > 0.0f ) ) {
			VectorCopy( tr.sunDirection, sunDir );
			VectorNormalize( sunDir );
			VectorScale( tr.sunLight, 1.0f / 255.0f, sunCol );
			hasSun = qtrue;
		} else {
			VectorNormalize( sunDir );
		}

		// Normalise sun tint so the peak channel is 1.0 (shader scales HDR radiance).
		const float maxCol = MAX( sunCol[0], MAX( sunCol[1], sunCol[2] ) );
		if ( maxCol > 1e-4f ) {
			sunCol[0] /= maxCol;
			sunCol[1] /= maxCol;
			sunCol[2] /= maxCol;
		}

		const int sunMode = r_skySun ? r_skySun->integer : 1;
		const int cloudMode = r_skyClouds ? r_skyClouds->integer : 1;
		// Never superimpose procedural daytime clouds or sun disc over explicit shader
		// cubemaps (e.g. EF1/EF2 space skies env/stars, env/junk, env/bsky).
		const qboolean usingShaderCube = ( tess.shader && tess.shader->sky && tess.shader->sky->cube == cube ) ? qtrue : qfalse;

		if ( ( sunMode == 1 && hasDfwSky && hasSun && !usingShaderCube ) || sunMode >= 2 ) {
			VectorCopy( sunDir, skyGlobal.skySunDir );
			skyGlobal.skySunDir[3] = 0.015f; // ~0.86 deg solar disc half-angle
			VectorCopy( sunCol, skyGlobal.skySunColor );
			skyGlobal.skySunColor[3] = 1.0f; // Mie corona & aureole scale
		}

		if ( ( cloudMode == 1 && hasDfwSky && !usingShaderCube ) || cloudMode >= 2 ) {
			if ( skyGlobal.skySunDir[3] == 0.0f ) {
				VectorCopy( sunDir, skyGlobal.skySunDir );
				VectorCopy( sunCol, skyGlobal.skySunColor );
			}
			skyGlobal.skyCloudParams[0] = 0.34f; // subtle high-altitude coverage
			skyGlobal.skyCloudParams[1] = backEnd.refdef.floatTime;
			skyGlobal.skyCloudParams[2] = ( dfwCloudHeight > 64.0f ) ? Com_Clamp( 0.45f, 1.6f, 512.0f / dfwCloudHeight * 0.78f ) : 0.78f;
			skyGlobal.skyCloudParams[3] = 1.15f; // silver-lining scattering weight
		}

		// ENG-57: Optional orbital planet / moon composited behind host sky clouds
		// when r_skyPlanet == 2 (or DFW sky_orbital with starDensity <= 0.001 on a skybox map).
		df3::sky_orbital::OrbitalParams overlayOrb{};
		if ( ResolveActiveOrbitalParams( overlayOrb ) ) {
			const bool wantOverlay = ( r_skyPlanet && r_skyPlanet->integer == 2 )
				|| ( ( !r_skyPlanet || r_skyPlanet->integer == 0 ) && overlayOrb.starDensity <= 0.001f );
			if ( wantOverlay ) {
				if ( skyGlobal.skySunDir[3] == 0.0f ) {
					VectorCopy( overlayOrb.sunDir, skyGlobal.skySunDir );
					VectorCopy( overlayOrb.sunColor, skyGlobal.skySunColor );
				}
				PopulateSkyOrbitalUniforms( skyGlobal, overlayOrb, true );
			}
		}

		vk_push_uniform_global( &skyGlobal );
	}

	{
		DrawItem item = {};
		item.pipeline = R_SkyFullscreenPipeline();
		item.pipeline_layout = vk.pipeline_layout;
		item.depthRange = r_showsky->integer ? DEPTH_RANGE_ZERO : DEPTH_RANGE_ONE;
		item.polygonOffset = qfalse;
		item.identifier = 7;
		item.indexed = qfalse;
		item.draw.params.arrays.num_vertexes = 3;
		item.reset_uniform = qtrue;

		RB_AddDrawItemUniformBinding( item, backEnd.currentEntity );
		// Vulkan clip space has +Y downward, matching get_mvp_transform and
		// vk_update_camera_constants (proj[5] = -p[5]). Without this flip the
		// fullscreen ray matrix samples the sky cubemap upside down.
		{
			float proj[16];
			Com_Memcpy( proj, backEnd.viewParms.projectionMatrix, sizeof( proj ) );
			proj[5] = -proj[5];
			SkyBuildFullscreenRayMatrix(
				backEnd.viewParms.world.modelViewMatrix,
				proj,
				item.mvp );
		}

		RB_AddDrawItem( backEndData->currentPass, item );
	}

	backEnd.skyDrawCount++;
	tess.numVertexes = 0;
	tess.numIndexes = 0;
}

static void FillCloudBox( void )
{
	const int mins[2] = { -HALF_CLOUD_SUBDIVISIONS, -HALF_CLOUD_SUBDIVISIONS };
	const int maxs[2] = {  HALF_CLOUD_SUBDIVISIONS,  HALF_CLOUD_SUBDIVISIONS };
	int i;

	for ( i = 0; i < 6; i++ ) {
		int s, t;

		// Do not draw clouds beneath the viewer.
		if ( i == 5 ) {
			continue;
		}

		for ( t = 0; t <= CLOUD_SUBDIVISIONS; t++ ) {
			for ( s = 0; s <= CLOUD_SUBDIVISIONS; s++ ) {
				MakeCloudVec(
					( s - HALF_CLOUD_SUBDIVISIONS ) / (float)HALF_CLOUD_SUBDIVISIONS,
					( t - HALF_CLOUD_SUBDIVISIONS ) / (float)HALF_CLOUD_SUBDIVISIONS,
					i,
					s_cloudPoints[t][s] );
			}
		}

		FillCloudSide( mins, maxs, s_cloudTexCoords[i] );
	}
}

/*
** R_BuildCloudData
*/
static void R_BuildCloudData( const shaderCommands_t *input )
{
	const shader_t *shader = input->shader;

	tess.numIndexes = 0;
	tess.numVertexes = 0;

	if ( shader->sky && shader->sky->cloudHeight && tess.xstages[0] ) {
		FillCloudBox();
	}
}

/*
** R_InitSkyTexCoords
** Called when a sky shader is parsed
*/
void R_InitSkyTexCoords( float heightCloud )
{
	int i, s, t;
	float radiusWorld = 4096;
	float p;
	float sRad, tRad;
	vec3_t skyVec;
	vec3_t v;

	// init zfar so MakeCloudVec works even though
	// a world hasn't been bounded
	backEnd.viewParms.zFar = 1024;

	for (i = 0; i < 6; i++)
	{
		for (t = 0; t <= CLOUD_SUBDIVISIONS; t++)
		{
			for (s = 0; s <= CLOUD_SUBDIVISIONS; s++)
			{
				MakeCloudVec((s - HALF_CLOUD_SUBDIVISIONS) / (float)HALF_CLOUD_SUBDIVISIONS,
					(t - HALF_CLOUD_SUBDIVISIONS) / (float)HALF_CLOUD_SUBDIVISIONS,
					i,
					skyVec);

				// compute parametric value 'p' that intersects with cloud layer
				p = (1.0f / (2 * DotProduct(skyVec, skyVec))) *
					(-2 * skyVec[2] * radiusWorld +
						2 * sqrt(Square(skyVec[2]) * Square(radiusWorld) +
							2 * Square(skyVec[0]) * radiusWorld * heightCloud +
							Square(skyVec[0]) * Square(heightCloud) +
							2 * Square(skyVec[1]) * radiusWorld * heightCloud +
							Square(skyVec[1]) * Square(heightCloud) +
							2 * Square(skyVec[2]) * radiusWorld * heightCloud +
							Square(skyVec[2]) * Square(heightCloud)));

				// compute intersection point based on p
				VectorScale(skyVec, p, v);
				v[2] += radiusWorld;

				// compute vector from world origin to intersection point 'v'
				VectorNormalize(v);

				sRad = Q_acos(v[0]);
				tRad = Q_acos(v[1]);

				s_cloudTexCoords[i][t][s][0] = sRad;
				s_cloudTexCoords[i][t][s][1] = tRad;
			}
		}
	}
}

/*
** RB_DrawSun
*/
void RB_DrawSun( float scale, shader_t *shader ) {
	float		size;
	float		dist;
	vec3_t		origin, vec1, vec2;
	color4ub_t	sunColor = { 255, 255, 255, 255 };

	if ( !r_drawSun->integer )
		return;

	if ( !backEnd.skyRenderedThisView )
		return;

	vk_update_mvp( nullptr );

	dist = backEnd.viewParms.zFar / 1.75;		// div sqrt(3)
	size = dist * scale;

	VectorMA( backEnd.viewParms.ori.origin, dist, tr.sunDirection, origin );
	PerpendicularVector( vec1, tr.sunDirection );
	CrossProduct( tr.sunDirection, vec1, vec2 );

	VectorScale( vec1, size, vec1 );
	VectorScale( vec2, size, vec2 );

	// farthest depth range
	vk_set_depthrange( DEPTH_RANGE_ONE );

	RB_BeginSurface( shader, 0, 0 );

	RB_AddQuadStamp( origin, vec1, vec2, sunColor );

	// Reset currentEntity to world so that any previously referenced entities
	// don't have influence on the rendering of the sun (i.e. RF_ renderer flags).
	backEnd.currentEntity = &tr.worldEntity;
	backEnd.ori = backEnd.viewParms.world;

	RB_EndSurface();

	// back to normal depth range
	vk_set_depthrange( DEPTH_RANGE_NORMAL );
}

// R_BuildSkyCubemap
image_t *R_BuildSkyCubemap( const char *baseName )
{
	static const char *suf[6] = { "rt", "bk", "lf", "ft", "up", "dn" };

	byte	*pics[6] = { nullptr };
	int		widths[6] = { 0 }, heights[6] = { 0 }, present[6] = { 0 };
	char	pathname[MAX_QPATH];
	char	err[128] = "";
	int		i, size = 0, face, x, y;
	byte	*faceData;
	image_t	*cube = nullptr;

	if ( baseName == nullptr || baseName[0] == '\0' ) {
		CL_RefPrintf( PRINT_WARNING, "SKY-01: R_BuildSkyCubemap called with empty baseName\n" );
		return nullptr;
	}

	int numPresent = 0;
	for ( i = 0; i < 6; i++ ) {
		Com_sprintf( pathname, sizeof( pathname ), "%s_%s", baseName, suf[i] );
		R_LoadImage( pathname, &pics[i], &widths[i], &heights[i] );
		present[i] = ( pics[i] != nullptr ) ? 1 : 0;
		numPresent += present[i];
	}

	if ( numPresent == 0 ) {
		CL_RefPrintf( PRINT_WARNING, "SKY-01: sky cubemap '%s' missing all 6 faces; skybox disabled\n", baseName );
		goto done;
	}

	// Resample any non-uniform retail skybox face (e.g. EF1 env/camelot_dn.png) to the
	// largest square face dimension so Vulkan cubemap creation never drops the level.
	{
		int targetDim = 0;
		for ( i = 0; i < 6; i++ ) {
			if ( pics[i] ) {
				if ( widths[i] > targetDim ) targetDim = widths[i];
				if ( heights[i] > targetDim ) targetDim = heights[i];
			}
		}
		if ( targetDim > 0 ) {
			for ( i = 0; i < 6; i++ ) {
				if ( pics[i] && ( widths[i] != targetDim || heights[i] != targetDim ) ) {
					byte *dst = (byte *)R_ImageAllocPixels( (size_t)targetDim * (size_t)targetDim * 4u );
					if ( dst ) {
						const int sw = widths[i], sh = heights[i];
						for ( int dy = 0; dy < targetDim; ++dy ) {
							const int sy = std::min( sh - 1, ( dy * sh ) / targetDim );
							for ( int dx = 0; dx < targetDim; ++dx ) {
								const int sx = std::min( sw - 1, ( dx * sw ) / targetDim );
								const byte *sp = pics[i] + ( (size_t)sy * (size_t)sw + (size_t)sx ) * 4u;
								byte *dp = dst + ( (size_t)dy * (size_t)targetDim + (size_t)dx ) * 4u;
								dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = sp[3];
							}
						}
						R_ImageFreePixels( pics[i] );
						pics[i] = dst;
						widths[i] = targetDim;
						heights[i] = targetDim;
					}
				}
			}
		}
	}

	if ( !SkyValidateCubemapFaces( widths, heights, present, &size, err, sizeof( err ) ) ) {
		for ( i = 0; i < 6; i++ ) {
			if ( pics[i] != nullptr ) {
				R_ImageFreePixels( pics[i] );
				pics[i] = nullptr;
			}
		}
		Com_Error( ERR_DROP, "SKY-01: sky cubemap '%s' invalid: %s", baseName, err );
	}

	// One mip. The sky is drawn at roughly one texel per pixel and never gets
	// far enough away to want a smaller one, and a mip chain that nothing fills
	cube = R_CreateImage( va( "*skycube_%s", baseName ), nullptr, size, size,
		IMGFLAG_CUBEMAP | IMGFLAG_CLAMPTOEDGE | IMGFLAG_NO_COMPRESSION,
		VK_FORMAT_R8G8B8A8_SRGB, 0 );

	if ( cube == nullptr ) {
		goto done;
	}

	cube->width = cube->uploadWidth = size;
	cube->height = cube->uploadHeight = size;
	cube->layers = 6;
	vk_create_image( cube, size, size, 1 );

	faceData = (byte *)R_Malloc( size * size * 4, TAG_TEMP_WORKSPACE, qfalse );

	for ( face = 0; face < 6; face++ ) {
		for ( y = 0; y < size; y++ ) {
			for ( x = 0; x < size; x++ ) {
				float	u, v;
				int		axis, sx, sy;
				const byte *src;
				byte	*dst = faceData + ( y * size + x ) * 4;

				// The middle of the texel, in the cube's own [-1,1].
				const float cs = ( ( x + 0.5f ) / (float)size ) * 2.0f - 1.0f;
				const float ct = ( ( y + 0.5f ) / (float)size ) * 2.0f - 1.0f;

				// A cube face and a sky face are NOT the same parameterisation.
				// They agree on +Y and on nothing else, which is why this goes
				// through the shared mapping rather than the box's own table:
				// filling the layers with the box's table draws a sky that is
				// correct straight ahead and rotated or mirrored at every edge.
				if ( !SkyCubeSourceForTexel( face, cs, ct, &axis, &u, &v ) ) {
					dst[0] = dst[1] = dst[2] = 0;
					dst[3] = 255;
					continue;
				}

				// Which image, and where in it. sky_texorder is the reason a
				// direction along +Y reads "bk" and not "lf".
				{
					const int img = sky_texorder[axis];

					// The texel u falls in, not the texel nearest u scaled onto
					// the last index: with equal sizes the second of those
					// shrinks the source by one texel across the face and puts
					// the error at the edges, which is the one place the
					// cubemap was supposed to improve on.
					sx = (int)( u * widths[img] );
					sy = (int)( v * heights[img] );

					if ( sx < 0 ) sx = 0; else if ( sx >= widths[img] ) sx = widths[img] - 1;
					if ( sy < 0 ) sy = 0; else if ( sy >= heights[img] ) sy = heights[img] - 1;

					src = pics[img] + ( sy * widths[img] + sx ) * 4;
				}

				dst[0] = src[0];
				dst[1] = src[1];
				dst[2] = src[2];
				dst[3] = 255;
			}
		}

		vk_upload_image_data( cube, 0, 0, size, size, 1, faceData,
			size * size * 4, ( face != 0 ) ? qtrue : qfalse, face );
	}

	R_Free( faceData );

done:
	for ( i = 0; i < 6; i++ ) {
		if ( pics[i] != nullptr ) {
			R_ImageFreePixels( pics[i] );
		}
	}

	if ( cube != nullptr ) {
		CL_RefPrintf( PRINT_DEVELOPER, "sky cubemap %s: %d x %d per face\n",
			baseName, size, size );
	}

	return cube;
}

void R_SkyBuildCubemap( struct shader_s *sh, const char *baseName )
{
	if ( sh == nullptr || sh->sky == nullptr ) {
		return;
	}

	sh->sky->cube = R_BuildSkyCubemap( baseName );
}

/*
================
R_BuildGradientSkyCubemap

SKY-09: fills an HDR RGBA16F cubemap from FMT-03 SkyData gradient + sun
parameters so fullscreen sky, water reflections, and IBL all share one cube.
================
*/
image_t *R_BuildGradientSkyCubemap( const char *name, const float zenith[3],
	const float horizon[3], const float sunDir[3], const float sunColor[3],
	const dfw::OrbitalPlanetData *orbital )
{
	constexpr int kSize = 256;
	image_t *cube = R_CreateImage( name, nullptr, kSize, kSize,
		IMGFLAG_CUBEMAP | IMGFLAG_CLAMPTOEDGE | IMGFLAG_NO_COMPRESSION,
		VK_FORMAT_R16G16B16A16_SFLOAT, 0 );
	if ( cube == nullptr ) {
		CL_RefPrintf( PRINT_WARNING, "SKY-09: failed to allocate gradient sky cubemap '%s'\n", name );
		return nullptr;
	}

	cube->width = cube->uploadWidth = kSize;
	cube->height = cube->uploadHeight = kSize;
	cube->layers = 6;
	vk_create_image( cube, kSize, kSize, 1 );

	// P5-8: When the level uses SKY-15 orbital planet sky, resolve its full
	// planet parameters (respecting sky_planet_sun and startup r_skyPlanet* overrides)
	// so water reflections and convolved sky IBL capture the planet disc and halo.
	bool bakeOrbital = ( orbital != nullptr ) && !( r_skyPlanet && r_skyPlanet->integer < 0 );
	df3::sky_orbital::OrbitalParams orbParams{};
	if ( bakeOrbital ) {
		VectorCopy( orbital->dir, orbParams.dir );
		orbParams.angularRadiusDeg = orbital->angularRadiusDeg;
		orbParams.atmoRatio = orbital->atmoRatio;
		VectorCopy( orbital->atmoColor, orbParams.atmoColor );
		orbParams.atmoThickness = orbital->atmoThickness;
		VectorCopy( orbital->surfaceColorA, orbParams.surfaceColorA );
		VectorCopy( orbital->surfaceColorB, orbParams.surfaceColorB );
		VectorCopy( orbital->nightColor, orbParams.nightColor );
		orbParams.cloudCoverage = orbital->cloudCoverage;
		orbParams.spinSpeed = orbital->spinSpeed;
		orbParams.starDensity = orbital->starDensity;
		VectorCopy( orbital->ringNormal, orbParams.ringNormal );
		orbParams.ringInner = orbital->ringInner;
		orbParams.ringOuter = orbital->ringOuter;
		orbParams.style = orbital->style;
		if ( VectorLength( sunDir ) > 0.2f ) {
			VectorCopy( sunDir, orbParams.sunDir );
		}
		if ( sunColor[0] > 0.0f || sunColor[1] > 0.0f || sunColor[2] > 0.0f ) {
			VectorCopy( sunColor, orbParams.sunColor );
		}
		if ( DotProduct( orbital->sunDir, orbital->sunDir ) > 1e-6f ) {
			VectorCopy( orbital->sunDir, orbParams.sunDir );
		}
		float parsed[3] = { 0.0f, 0.0f, 0.0f };
		if ( r_skyPlanetDir && ParseVec3String( r_skyPlanetDir->string, parsed ) ) {
			VectorCopy( parsed, orbParams.dir );
		}
		if ( r_skyPlanetRadius && r_skyPlanetRadius->value > 0.0f ) {
			orbParams.angularRadiusDeg = Com_Clamp( 2.0f, 80.0f, r_skyPlanetRadius->value );
		}
		if ( r_skyPlanetSunDir && ParseVec3String( r_skyPlanetSunDir->string, parsed ) ) {
			VectorCopy( parsed, orbParams.sunDir );
		}
		df3::sky_orbital::NormalizeOrDefault( orbParams.dir, orbParams.dir, 0.70f, -0.35f, -0.25f );
		df3::sky_orbital::NormalizeOrDefault( orbParams.sunDir, orbParams.sunDir, -0.55f, 0.65f, 0.52f );
	}

	const float zeroSun[3] = { 0.0f, 0.0f, 0.0f };
	uint16_t *faceData = (uint16_t *)R_Malloc( kSize * kSize * 4 * sizeof( uint16_t ), TAG_TEMP_WORKSPACE, qfalse );
	const uint16_t oneHalf = dfl::FloatToHalf( 1.0f );

	for ( int face = 0; face < 6; face++ ) {
		for ( int y = 0; y < kSize; y++ ) {
			const float ct = ( ( y + 0.5f ) / (float)kSize ) * 2.0f - 1.0f;
			for ( int x = 0; x < kSize; x++ ) {
				const float cs = ( ( x + 0.5f ) / (float)kSize ) * 2.0f - 1.0f;
				float dir[3], rgb[3];
				SkyCubeVecForST( face, cs, ct, dir );
				if ( bakeOrbital ) {
					float baseRgb[3];
					SkyEvalGradientColor( dir, zenith, horizon, sunDir, zeroSun, baseRgb );
					df3::sky_orbital::EvalOrbitalSkySample( dir, orbParams, baseRgb, rgb );
				} else {
					SkyEvalGradientColor( dir, zenith, horizon, sunDir, sunColor, rgb );
				}

				uint16_t *dst = faceData + ( y * kSize + x ) * 4;
				dst[0] = dfl::FloatToHalf( rgb[0] );
				dst[1] = dfl::FloatToHalf( rgb[1] );
				dst[2] = dfl::FloatToHalf( rgb[2] );
				dst[3] = oneHalf;
			}
		}
		vk_upload_image_data( cube, 0, 0, kSize, kSize, 1, (byte *)faceData,
			kSize * kSize * 8, ( face != 0 ) ? qtrue : qfalse, face );
	}

	R_Free( faceData );
	CL_RefPrintf( PRINT_DEVELOPER, "SKY-09: built %dx%d HDR %s sky cubemap '%s'\n",
		kSize, kSize, bakeOrbital ? "orbital+gradient" : "gradient", name );
	return cube;
}

/*
================
R_BuildBackdropCubemap

The same six faces gathered the same way, for a shader that is not the sky.

It is a second entry point rather than a second builder: a backdrop and a sky
box are the same question - what colour is this direction - and having two
answers to it is how the cube and the box came to disagree at the edges in the
first place.
================
*/
image_t *R_BuildBackdropCubemap( const char *baseName )
{
	if ( baseName == nullptr || baseName[0] == '\0' ) {
		return nullptr;
	}

	return R_BuildSkyCubemap( baseName );
}

// R_BackdropPipeline
static uint32_t	backdrop_pipeline[3];
static qboolean	backdrop_pipeline_built[3];

static uint32_t R_BackdropPipeline( cullType_t cull )
{
	Vk_Pipeline_Def	def;
	int				slot;

	switch ( cull ) {
	case CT_FRONT_SIDED:	slot = 0; break;
	case CT_BACK_SIDED:		slot = 1; break;
	default:				slot = 2; break;
	}

	Com_Memset( &def, 0, sizeof( def ) );
	def.shader_type = TYPE_SKYCUBE;
	def.face_culling = cull;

	if ( backdrop_pipeline_built[slot] ) {
		Vk_Pipeline_Def current;

		vk_get_pipeline_def( backdrop_pipeline[slot], &current );

		if ( memcmp( &current, &def, sizeof( def ) ) == 0 ) {
			return backdrop_pipeline[slot];
		}
	}

	backdrop_pipeline[slot] = vk_find_pipeline_ext( 0, &def, qtrue );
	backdrop_pipeline_built[slot] = qtrue;

	return backdrop_pipeline[slot];
}

// RB_StageIteratorBackdrop
void RB_StageIteratorBackdrop( void )
{
	int i;

	if ( tess.shader->backdropCube == nullptr || !tess.numIndexes ) {
		return;
	}

	// Not in the depth pre-pass, for the reason the sky is not: this pipeline
	// has state_bits of zero and writes no depth, so a pre-pass that reached it
	// would spend fill on a buffer it cannot change. Said out loud rather than
	// left to the shader's classification, because an iterator is a second
	// entry point into drawing and the classification check does not reach it.
	if ( backEnd.depthPrepass ) {
		return;
	}

	// AND IT CANNOT BE COMING OUT OF THE WORLD VBO, because the directions
	// below are written per frame and a static buffer has no per-frame
	// attributes. isStaticShader refuses a backdrop for exactly this reason;
	// this is the assertion that the two agree, and it is cheap.
	if ( tess.vbo_dfw_world != nullptr || tess.numVertexes == 0 ) {
		return;
	}

	// SAID ONCE PER SHADER PER MAP, and it is not decoration.
	if ( !tess.shader->backdropReported ) {
		tess.shader->backdropReported = qtrue;
		CL_RefPrintf( PRINT_ALL, "backdrop %s: %i vertex(es) through the cube\n",
			tess.shader->name, tess.numVertexes );
	}

	for ( i = 0; i < tess.numVertexes; i++ ) {
		VectorSubtract( tess.xyz[i], backEnd.viewParms.ori.origin,
			tess.normal[i] );
		tess.normal[i][3] = 0.0f;
	}

	vk_select_texture( 0 );
	vk_bind( tess.shader->backdropCube );

	vk_bind_index();
	vk_bind_geometry( TESS_XYZ | TESS_NNN );

	{
		DrawItem item = {};
		item.pipeline = R_BackdropPipeline( tess.shader->cullType );
		item.pipeline_layout = vk.pipeline_layout;
		item.depthRange = DEPTH_RANGE_NORMAL;
		item.polygonOffset = qfalse;
		item.identifier = 7;

		// Asked for explicitly, for the reason written out at length in
		// DrawSkySideCube: an item whose textures happen to match the previous
		// item's marks nothing, records an empty descriptor range, and binds
		// nothing at all - which survives only because whatever was bound
		// before is still bound.
		item.reset_uniform = qtrue;

		// Space/starbox backdrops use skycube.frag without atmospheric clouds/sun.
		{
			vkUniformGlobal_t backdropGlobal;
			Com_Memset( &backdropGlobal, 0, sizeof( backdropGlobal ) );
			vk_push_uniform_global( &backdropGlobal );
		}

		RB_AddDrawItemIndexBinding( item );
		RB_AddDrawItemVertexBinding( item );
		RB_AddDrawItemUniformBinding( item, backEnd.currentEntity );

		RB_AddDrawItem( backEndData->currentPass, item );
	}

	tess.numVertexes = 0;
	tess.numIndexes = 0;
}

/*
================
RB_StageIteratorSky

All of the visible sky triangles are in tess

Other things could be stuck in here, like birds in the sky, etc
================
*/
void RB_StageIteratorSky( void )
{
	// The sky is not in the depth pre-pass, and this is the guard that says so:
	// the sky iterator is a second entry point into drawing, so the check that
	if ( backEnd.depthPrepass ) {
		return;
	}

	// r_fastsky means "do not draw the sky, leave whatever cleared the
	// attachment showing". Both spellings of that had one body between them:
	//
	//     #ifndef USE_BUFFER_CLEAR
	//         if ( r_fastsky->integer && vk.clearAttachment )
	//     #else
	//         if ( r_fastsky->integer )
	//             return;
	//     #endif
	//         if ( backEnd.isGlowPass )
	//             return;
	//
	// With USE_BUFFER_CLEAR defined - which it is - that reads correctly by
	// accident. With it undefined the first condition has no statement of its
	// own and swallows the next one, so r_fastsky stops meaning "skip the sky"
	// and starts meaning "skip the sky only during a glow pass", and the glow
	// pass check disappears the rest of the time. A macro nobody turns off is
	// not a reason to leave a dangling if in the file.
	if ( r_fastsky->integer ) {
#ifndef USE_BUFFER_CLEAR
		if ( vk.clearAttachment )
#endif
			return;
	}

	if ( skyboxportal && !( backEnd.refdef.rdflags & RDF_SKYBOXPORTAL ) )
		return;

#ifdef USE_VBO
	VBO_UnBind();
#endif

	// SKY-01: fullscreen single-triangle sky pass (no RB_ClipSkyPolygons, no
	// SKY_SUBDIVISIONS). Prefer FMT-03 DFW sky cubemap (SKY-09) when present.
	if ( r_showsky->integer ) {
		vk_set_depthrange( DEPTH_RANGE_ZERO );
	}
	else {
		vk_set_depthrange( DEPTH_RANGE_ONE );
	}

	{
		df3::sky_orbital::OrbitalParams orbParams;
		image_t *skyCube = R_DfwHasExplicitSkyCube( tr.world ) ? R_DfwGetSkyCube( tr.world ) : nullptr;
		if ( skyCube == nullptr && tess.shader->sky != nullptr ) {
			skyCube = tess.shader->sky->cube;
		}
		if ( skyCube == nullptr ) {
			skyCube = R_DfwGetSkyCube( tr.world );
		}
		const bool hasOrb = ResolveActiveOrbitalParams( orbParams );
		const bool wantGroundOverlay = hasOrb && ( skyCube != nullptr ) && (
			( r_skyPlanet && r_skyPlanet->integer == 2 ) ||
			( ( !r_skyPlanet || r_skyPlanet->integer == 0 ) && orbParams.starDensity <= 0.001f ) );
		if ( !backEnd.skyRenderedThisView && hasOrb && !wantGroundOverlay ) {
			DrawSkyOrbital( orbParams );
			DrawSkyHorizonRings();
		} else if ( skyCube != nullptr && !backEnd.skyRenderedThisView ) {
			DrawSkyFullscreen( skyCube );
			DrawSkyHorizonRings();
		}
	}

	// generate the vertexes for all the clouds, which will be drawn
	// by the generic shader routine
	R_BuildCloudData( &tess );

	// draw the inner skybox / clouds
	if ( tess.numVertexes ) {
		RB_StageIteratorGeneric();
	}

	// back to normal depth range
	vk_set_depthrange( DEPTH_RANGE_NORMAL );

	// note that sky was drawn so we will draw a sun later
	backEnd.skyRenderedThisView = qtrue;
}