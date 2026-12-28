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

// tr_surf.c

#include "tr_local.h"
#include "tr_dfo.h"
#include "tr_dfw.h"
#include "tr_thruster_mesh.h"

/*

  THIS ENTIRE FILE IS BACK END

backEnd.currentEntity will be valid.

Tess_Begin has already been called for the surface's shader.

The modelview matrix will be set.

It is safe to actually issue drawing commands here if you don't want to
use the shader system.
*/

//============================================================================

/*
==============
RB_CheckOverflow
==============
*/
void RB_CheckOverflow( int verts, int indexes ) {
	if (tess.numVertexes + verts < SHADER_MAX_VERTEXES
		&& tess.numIndexes + indexes < SHADER_MAX_INDEXES) {
		return;
	}

	RB_EndSurface();

	if ( verts >= SHADER_MAX_VERTEXES ) {
		Com_Error(ERR_DROP, "RB_CheckOverflow: verts > MAX (%d > %d)", verts, SHADER_MAX_VERTEXES );
	}
	if ( indexes >= SHADER_MAX_INDEXES ) {
		Com_Error(ERR_DROP, "RB_CheckOverflow: indices > MAX (%d > %d)", indexes, SHADER_MAX_INDEXES );
	}

	RB_BeginSurface(tess.shader, tess.fogNum, tess.cubemapIndex );
}

/*
==============
RB_AddQuadStamp2
==============
*/
void RB_AddQuadStamp2( float x, float y, float w, float h, float s1, float t1, float s2, float t2, color4ub_t color ) {
	int			numIndexes;
	int			numVerts;

#ifdef USE_VBO
	VBO_Flush();
#endif

	RB_CHECKOVERFLOW( 4, 6 );

#ifdef USE_VBO
	tess.surfType = SF_POLY;
#endif

	numIndexes = tess.numIndexes;
	numVerts = tess.numVertexes;

	tess.numVertexes += 4;
	tess.numIndexes += 6;

	tess.indexes[numIndexes + 0] = numVerts + 3;
	tess.indexes[numIndexes + 1] = numVerts + 0;
	tess.indexes[numIndexes + 2] = numVerts + 2;
	tess.indexes[numIndexes + 3] = numVerts + 2;
	tess.indexes[numIndexes + 4] = numVerts + 0;
	tess.indexes[numIndexes + 5] = numVerts + 1;

	tess.xyz[numVerts + 0][0] = x;
	tess.xyz[numVerts + 0][1] = y;
	tess.xyz[numVerts + 0][2] = 0;

	tess.xyz[numVerts + 1][0] = x + w;
	tess.xyz[numVerts + 1][1] = y;
	tess.xyz[numVerts + 1][2] = 0;

	tess.xyz[numVerts + 2][0] = x + w;
	tess.xyz[numVerts + 2][1] = y + h;
	tess.xyz[numVerts + 2][2] = 0;

	tess.xyz[numVerts + 3][0] = x;
	tess.xyz[numVerts + 3][1] = y + h;
	tess.xyz[numVerts + 3][2] = 0;

	tess.texCoords[0][numVerts + 0][0] = s1;
	tess.texCoords[0][numVerts + 0][1] = t1;
	tess.texCoords[0][numVerts + 1][0] = s2;
	tess.texCoords[0][numVerts + 1][1] = t1;
	tess.texCoords[0][numVerts + 2][0] = s2;
	tess.texCoords[0][numVerts + 2][1] = t2;
	tess.texCoords[0][numVerts + 3][0] = s1;
	tess.texCoords[0][numVerts + 3][1] = t2;

	byteAlias_t *baDest = nullptr, *baSource = (byteAlias_t *)color;
	baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 0]; baDest->ui = baSource->ui;
	baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 1]; baDest->ui = baSource->ui;
	baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 2]; baDest->ui = baSource->ui;
	baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 3]; baDest->ui = baSource->ui;

}

/*
==============
RB_AddQuadStampExt
==============
*/
void RB_AddQuadStampExt( const vec3_t origin, const vec3_t left, const vec3_t up, color4ub_t color, float s1, float t1, float s2, float t2 ) {
	vec3_t		normal;
	int			numIndexes;
	int			numVerts;

#ifdef USE_VBO
	VBO_Flush();
#endif

	RB_CHECKOVERFLOW( 4, 6 );

#ifdef USE_VBO
	tess.surfType = SF_POLY;
#endif

	numIndexes = tess.numIndexes;
	numVerts = tess.numVertexes;

	tess.numVertexes += 4;
	tess.numIndexes += 6;

	// triangle indexes for a simple quad
	tess.indexes[numIndexes + 0] = numVerts + 0;
	tess.indexes[numIndexes + 1] = numVerts + 1;
	tess.indexes[numIndexes + 2] = numVerts + 3;
	tess.indexes[numIndexes + 3] = numVerts + 3;
	tess.indexes[numIndexes + 4] = numVerts + 1;
	tess.indexes[numIndexes + 5] = numVerts + 2;

	tess.xyz[numVerts + 0][0] = origin[0] + left[0] + up[0];
	tess.xyz[numVerts + 0][1] = origin[1] + left[1] + up[1];
	tess.xyz[numVerts + 0][2] = origin[2] + left[2] + up[2];

	tess.xyz[numVerts + 1][0] = origin[0] - left[0] + up[0];
	tess.xyz[numVerts + 1][1] = origin[1] - left[1] + up[1];
	tess.xyz[numVerts + 1][2] = origin[2] - left[2] + up[2];

	tess.xyz[numVerts + 2][0] = origin[0] - left[0] - up[0];
	tess.xyz[numVerts + 2][1] = origin[1] - left[1] - up[1];
	tess.xyz[numVerts + 2][2] = origin[2] - left[2] - up[2];

	tess.xyz[numVerts + 3][0] = origin[0] + left[0] - up[0];
	tess.xyz[numVerts + 3][1] = origin[1] + left[1] - up[1];
	tess.xyz[numVerts + 3][2] = origin[2] + left[2] - up[2];

	// constant normal all the way around
	VectorSubtract( vec3_origin, backEnd.viewParms.ori.axis[0], normal );

	tess.normal[numVerts][0] = tess.normal[numVerts + 1][0] = tess.normal[numVerts + 2][0] = tess.normal[numVerts + 3][0] = normal[0];
	tess.normal[numVerts][1] = tess.normal[numVerts + 1][1] = tess.normal[numVerts + 2][1] = tess.normal[numVerts + 3][1] = normal[1];
	tess.normal[numVerts][2] = tess.normal[numVerts + 1][2] = tess.normal[numVerts + 2][2] = tess.normal[numVerts + 3][2] = normal[2];

	// standard square texture coordinates
	tess.texCoords[0][numVerts + 0][0] = tess.texCoords[1][numVerts + 0][0] = s1;
	tess.texCoords[0][numVerts + 0][1] = tess.texCoords[1][numVerts + 0][1] = t1;
	tess.texCoords[0][numVerts + 1][0] = tess.texCoords[1][numVerts + 1][0] = s2;
	tess.texCoords[0][numVerts + 1][1] = tess.texCoords[1][numVerts + 1][1] = t1;
	tess.texCoords[0][numVerts + 2][0] = tess.texCoords[1][numVerts + 2][0] = s2;
	tess.texCoords[0][numVerts + 2][1] = tess.texCoords[1][numVerts + 2][1] = t2;
	tess.texCoords[0][numVerts + 3][0] = tess.texCoords[1][numVerts + 3][0] = s1;
	tess.texCoords[0][numVerts + 3][1] = tess.texCoords[1][numVerts + 3][1] = t2;

	// should this be identity and let the shader specify from entity?
	byteAlias_t *baDest = nullptr, *baSource = (byteAlias_t *)color;
	baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 0]; baDest->ui = baSource->ui;
	baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 1]; baDest->ui = baSource->ui;
	baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 2]; baDest->ui = baSource->ui;
	baDest = (byteAlias_t *)&tess.vertexColors[numVerts + 3]; baDest->ui = baSource->ui;
}

/*
==============
RB_AddQuadStamp
==============
*/
void RB_AddQuadStamp( const vec3_t origin, const vec3_t left, const vec3_t up, color4ub_t color ) {
	RB_AddQuadStampExt( origin, left, up, color, 0, 0, 1, 1 );
}

/*
==============
RB_SurfaceSprite
==============
*/
static void RB_SurfaceSprite( void ) {
	vec3_t		left, up;
	float		radius;

	// calculate the xyz locations for the four corners
	radius = backEnd.currentEntity->e.radius;
	if ( backEnd.currentEntity->e.rotation == 0 ) {
		VectorScale( backEnd.viewParms.ori.axis[1], radius, left );
		VectorScale( backEnd.viewParms.ori.axis[2], radius, up );
	} else {
		float	s, c;
		float	ang;

		ang = M_PI * backEnd.currentEntity->e.rotation / 180;
		s = sin( ang );
		c = cos( ang );

		VectorScale( backEnd.viewParms.ori.axis[1], c * radius, left );
		VectorMA( left, -s * radius, backEnd.viewParms.ori.axis[2], left );

		VectorScale( backEnd.viewParms.ori.axis[2], c * radius, up );
		VectorMA( up, s * radius, backEnd.viewParms.ori.axis[1], up );
	}
	if ( backEnd.viewParms.portalView == PV_MIRROR) {
		VectorSubtract( vec3_origin, left, left );
	}

	RB_AddQuadStamp( backEnd.currentEntity->e.origin, left, up, backEnd.currentEntity->e.shaderRGBA );
}

/*
=======================
RB_SurfaceOrientedQuad
=======================
*/
static void RB_SurfaceOrientedQuad( void )
{
	vec3_t	left, up;
	float	radius;

	// calculate the xyz locations for the four corners
	radius = backEnd.currentEntity->e.radius;
//	MakeNormalVectors( backEnd.currentEntity->e.axis[0], left, up );
	VectorCopy( backEnd.currentEntity->e.axis[1], left );
	VectorCopy( backEnd.currentEntity->e.axis[2], up );

	if ( backEnd.currentEntity->e.rotation == 0 )
	{
		VectorScale( left, radius, left );
		VectorScale( up, radius, up );
	}
	else
	{
		vec3_t	tempLeft, tempUp;
		float	s, c;
		float	ang;

		ang = M_PI * backEnd.currentEntity->e.rotation / 180;
		s = sin( ang );
		c = cos( ang );

		// Use a temp so we don't trash the values we'll need later
		VectorScale( left, c * radius, tempLeft );
		VectorMA( tempLeft, -s * radius, up, tempLeft );

		VectorScale( up, c * radius, tempUp );
		VectorMA( tempUp, s * radius, left, up ); // no need to use the temp anymore, so copy into the dest vector ( up )

		// This was copied for safekeeping, we're done, so we can move it back to left
		VectorCopy( tempLeft, left );
	}

	if ( backEnd.viewParms.portalView == PV_MIRROR)
	{
		VectorSubtract( vec3_origin, left, left );
	}

	RB_AddQuadStamp( backEnd.currentEntity->e.origin, left, up, backEnd.currentEntity->e.shaderRGBA );
}

/*
=============
RB_SurfacePolychain
=============
*/
void RB_SurfacePolychain( const srfPoly_t *p ) {
	int		i;
	int		numv;

#ifdef USE_VBO
	VBO_Flush();
#endif

	RB_CHECKOVERFLOW( p->numVerts, 3*(p->numVerts - 2) );

#ifdef USE_VBO
	tess.surfType = SF_POLY;
#endif

	// fan triangles into the tess array
	numv = tess.numVertexes;
	for ( i = 0; i < p->numVerts; i++ ) {
		VectorCopy( p->verts[i].xyz, tess.xyz[numv] );
		tess.texCoords[0][numv][0] = p->verts[i].st[0];
		tess.texCoords[0][numv][1] = p->verts[i].st[1];
		byteAlias_t *baDest = (byteAlias_t *)&tess.vertexColors[numv++],
					*baSource = (byteAlias_t *)&p->verts[ i ].modulate;
		baDest->i = baSource->i;
	}

	// generate fan indexes into the tess array
	for ( i = 0; i < p->numVerts-2; i++ ) {
		tess.indexes[tess.numIndexes + 0] = tess.numVertexes;
		tess.indexes[tess.numIndexes + 1] = tess.numVertexes + i + 1;
		tess.indexes[tess.numIndexes + 2] = tess.numVertexes + i + 2;
		tess.numIndexes += 3;
	}

	tess.numVertexes = numv;
}


/*
==============
RB_SurfaceBeam
==============
*/
static void RB_SurfaceBeam(void)
{
#define NUM_BEAM_SEGS 6
	const refEntity_t* e;
	int i;
	vec3_t perpvec, direction, normalized_direction;
	vec3_t oldorigin, origin;
	vec3_t points[NUM_BEAM_SEGS + 1][2];

	e = &backEnd.currentEntity->e;

	oldorigin[0] = e->oldorigin[0];
	oldorigin[1] = e->oldorigin[1];
	oldorigin[2] = e->oldorigin[2];

	origin[0] = e->origin[0];
	origin[1] = e->origin[1];
	origin[2] = e->origin[2];

	normalized_direction[0] = direction[0] = oldorigin[0] - origin[0];
	normalized_direction[1] = direction[1] = oldorigin[1] - origin[1];
	normalized_direction[2] = direction[2] = oldorigin[2] - origin[2];

	if (VectorNormalize(normalized_direction) == 0)
		return;

	PerpendicularVector(perpvec, normalized_direction);

	VectorScale(perpvec, 4, perpvec);

	for (i = 0; i <= NUM_BEAM_SEGS; i++)
	{
		RotatePointAroundVector(points[i][0], normalized_direction, perpvec, (360.0 / NUM_BEAM_SEGS) * i);
		VectorAdd(points[i][0], direction, points[i][1]);
	}

	tess.numIndexes = 0;
	tess.numVertexes = 0;

	vk_bind(tr.whiteImage);

	for (i = 0; i < (NUM_BEAM_SEGS + 1) * 2; i++) {
		tess.svars.colors[0][i][0] = 255;
		tess.svars.colors[0][i][1] = 0;
		tess.svars.colors[0][i][2] = 0;
		tess.svars.colors[0][i][3] = 255;
	}

	for (i = 0; i <= NUM_BEAM_SEGS; i++) {
		VectorCopy(points[i][0], tess.xyz[i * 2 + 0]);
		VectorCopy(points[i][1], tess.xyz[i * 2 + 1]);
	}
	tess.numVertexes = (NUM_BEAM_SEGS + 1) * 2;
	
	vk_bind_pipeline(vk.std_pipeline.surface_beam_pipeline);
	vk_bind_geometry(TESS_XYZ | TESS_RGBA0);
	vk_bind_geometry_buffer();
	vk_draw_geometry(DEPTH_RANGE_NORMAL, qfalse);

	tess.numIndexes = 0;
	tess.numVertexes = 0;
}

/*
==============
RB_SurfaceVolumetricCone

ENG-58 (RT_THRUSTER) & ENG-59 (RT_LIGHT_CONE): Renders 3D tapered volumetric
ion thruster plumes (Mach shock diamonds + outer bloom halo) and lamp/projector
light cones using the shared saber_pipeline additive shader.
==============
*/
static void RB_SurfaceVolumetricCone( qboolean isLightCone )
{
	if ( backEnd.depthPrepass || backEnd.refractionFill || vk.renderPassIndex == RENDER_PASS_SHADOW ) {
		return;
	}

	const refEntity_t *e = &backEnd.currentEntity->e;
	if ( vk.std_pipeline.volumetric_cone_pipeline == 0 || e->saberLength < 0.25f || e->radius <= 0.05f ) {
		return;
	}

	vec3_t dirN;
	VectorCopy( e->axis[0], dirN );
	if ( VectorNormalize( dirN ) <= 1e-4f ) {
		return;
	}

	const int retroTier = Com_Clampi( 0, 3, R_GetActiveRetroEffectsTier() );
	const byte retroAlpha = static_cast<byte>( ( retroTier * 255 + 1 ) / 3 );

	byte rgba[4];
	float scalar = 1.0f;
	if ( isLightCone ) {
		rgba[0] = ( e->shaderRGBA[0] || e->shaderRGBA[1] || e->shaderRGBA[2] ) ? e->shaderRGBA[0] : 210;
		rgba[1] = ( e->shaderRGBA[0] || e->shaderRGBA[1] || e->shaderRGBA[2] ) ? e->shaderRGBA[1] : 230;
		rgba[2] = ( e->shaderRGBA[0] || e->shaderRGBA[1] || e->shaderRGBA[2] ) ? e->shaderRGBA[2] : 255;
		rgba[3] = (byte)Com_Clamp( 0.0f, 255.0f, e->shaderTexCoord[1] * 255.0f ); // dust amount
		scalar = Com_Clamp( 0.02f, 2.5f, ( e->shaderTexCoord[0] > 0.0f ) ? e->shaderTexCoord[0] : 0.35f );
	} else {
		const float throttle = Com_Clamp( 0.05f, 1.5f, ( e->shaderTexCoord[0] > 0.0f ) ? e->shaderTexCoord[0] : 0.85f );
		const float flicker = df3::volumetric::EvalThrusterFlicker( backEnd.refdef.floatTime, e->shaderTime );
		scalar = flicker * ( 0.45f + 0.85f * throttle );
		if ( e->shaderRGBA[0] || e->shaderRGBA[1] || e->shaderRGBA[2] ) {
			rgba[0] = e->shaderRGBA[0];
			rgba[1] = e->shaderRGBA[1];
			rgba[2] = e->shaderRGBA[2];
		} else {
			const df3::volumetric::ThrusterPalette pal = df3::volumetric::GetThrusterPalette( e->skinNum );
			rgba[0] = (byte)Com_Clamp( 0.0f, 255.0f, pal.plumeRgb[0] * 255.0f );
			rgba[1] = (byte)Com_Clamp( 0.0f, 255.0f, pal.plumeRgb[1] * 255.0f );
			rgba[2] = (byte)Com_Clamp( 0.0f, 255.0f, pal.plumeRgb[2] * 255.0f );
		}
		rgba[3] = retroAlpha;
	}

	auto appendCone = [&]( const df3::volumetric::TaperedConeMesh &mesh, float shellLayer ) {
		const int vBase = tess.numVertexes;
		const int iBase = tess.numIndexes;
		for ( int i = 0; i < mesh.numVerts; ++i ) {
			const int vi = vBase + i;
			tess.xyz[vi][0] = mesh.pos[i][0];
			tess.xyz[vi][1] = mesh.pos[i][1];
			tess.xyz[vi][2] = mesh.pos[i][2];
			tess.xyz[vi][3] = 1.0f;

			tess.svars.colors[0][vi][0] = rgba[0];
			tess.svars.colors[0][vi][1] = rgba[1];
			tess.svars.colors[0][vi][2] = rgba[2];
			tess.svars.colors[0][vi][3] = rgba[3];

			tess.svars.texcoords[0][vi][0] = mesh.axialT[i];
			tess.svars.texcoords[0][vi][1] = shellLayer;

			tess.normal[vi][0] = mesh.normal[i][0];
			tess.normal[vi][1] = mesh.normal[i][1];
			tess.normal[vi][2] = mesh.normal[i][2];
			tess.normal[vi][3] = scalar;
		}
		for ( int i = 0; i < mesh.numIndices; ++i ) {
			tess.indexes[iBase + i] = static_cast<glIndex_t>( vBase + static_cast<int>( mesh.indices[i] ) );
		}
		tess.numVertexes += mesh.numVerts;
		tess.numIndexes  += mesh.numIndices;
	};

	tess.numVertexes = 0;
	tess.numIndexes  = 0;

	if ( isLightCone ) {
		const float endR = ( e->oldorigin[0] > 0.5f ) ? e->oldorigin[0] : ( e->radius * 6.0f );
		df3::volumetric::TaperedConeMesh cone{};
		if ( df3::volumetric::BuildTaperedConeMesh( e->origin, dirN, e->saberLength, e->radius, endR, cone ) ) {
			appendCone( cone, 5.0f );
		}
	} else {
		const float throttle = Com_Clamp( 0.05f, 1.5f, ( e->shaderTexCoord[0] > 0.0f ) ? e->shaderTexCoord[0] : 0.85f );
		const float dynLen = e->saberLength * ( 0.42f + 0.58f * throttle );
		const bool hasShape = ( e->oldorigin[0] > 0.5f && e->oldorigin[1] > 0.5f );
		const float halfW = hasShape ? e->oldorigin[0] : e->radius;
		const float halfH = hasShape ? e->oldorigin[1] : e->radius;
		const float rectness = hasShape ? Com_Clamp( 0.0f, 1.0f, e->oldorigin[2] ) : 0.0f;
		const float minR = std::min( halfW, halfH );
		const float *rightHint = ( hasShape && VectorLengthSquared( e->axis[1] ) > 1e-4f ) ? e->axis[1] : nullptr;
		const float *upHint    = ( hasShape && VectorLengthSquared( e->axis[2] ) > 1e-4f ) ? e->axis[2] : nullptr;

		vec3_t coreOrigin, haloOrigin;
		VectorMA( e->origin, -minR * 0.20f, dirN, coreOrigin );
		VectorMA( e->origin, -minR * 0.34f, dirN, haloOrigin );
		df3::volumetric::TaperedConeMesh coreCone{};
		df3::volumetric::TaperedConeMesh haloCone{};
		if ( df3::volumetric::BuildPlumeMeshShaped(
				coreOrigin, dirN, rightHint, upHint, dynLen * 1.04f,
				halfW * 0.94f, halfH * 0.94f, minR * 0.24f, rectness, coreCone ) ) {
			appendCone( coreCone, 3.0f );
		}
		if ( df3::volumetric::BuildPlumeMeshShaped(
				haloOrigin, dirN, rightHint, upHint, dynLen * 1.32f,
				halfW * 1.18f + minR * 0.85f, halfH * 1.18f + minR * 0.85f,
				minR * 0.68f, rectness * 0.85f, haloCone ) ) {
			appendCone( haloCone, 4.0f );
		}
	}

	if ( tess.numIndexes > 0 ) {
		tess.svars.texcoordPtr[0] = tess.svars.texcoords[0];
#ifdef USE_VBO
		tess.vbo_dfw_world = nullptr;
		tess.vbo_model = nullptr;
		tess.ibo_model = nullptr;
#endif
		// Push fresh viewDepth + floatTime into u_global so soft depth fade and
		// Mach diamond / dust animation never read stale uniforms from earlier draws.
		{
			vkUniformGlobal_t coneGlobal;
			Com_Memset( &coneGlobal, 0, sizeof( coneGlobal ) );
			coneGlobal.deform.time = backEnd.refdef.floatTime;
			const float *p = backEnd.viewParms.projectionMatrix;
			if ( p[11] != 0.0f ) {
				coneGlobal.viewDepth[0] = -p[10] / p[11];
				coneGlobal.viewDepth[1] = -p[14] / p[11];
			}
			coneGlobal.viewDepth[2] = backEnd.softParticlesReady ? 1.0f : 0.0f;
			vk_push_uniform_global( &coneGlobal );
		}
		vk_bind_geometry( TESS_XYZ | TESS_RGBA0 | TESS_ST0 | TESS_NNN );

		DrawItem item = {};
		item.pipeline        = vk.std_pipeline.volumetric_cone_pipeline;
		item.pipeline_layout = vk.pipeline_layout;
		item.depthRange      = DEPTH_RANGE_NORMAL;
		item.polygonOffset   = qfalse;
		item.identifier      = isLightCone ? 29 : 28;
		item.reset_uniform   = qtrue;

		RB_AddDrawItemIndexBinding( item );
		RB_AddDrawItemVertexBinding( item );
		item.shade_offset[3] = 0;
		item.shade_offset[4] = 0;
		{
			float proj[16];
			Com_Memcpy( proj, backEnd.viewParms.projectionMatrix, sizeof( proj ) );
			proj[5] = -proj[5];
			myGlMultMatrix( backEnd.viewParms.world.modelViewMatrix, proj, item.mvp );
		}
		RB_AddDrawItemUniformBinding( item, backEnd.currentEntity );

		if ( item.draw.params.indexed.num_indexes > 0 ) {
			RB_AddDrawItem( backEndData->currentPass, item );
		}
	}

	tess.numVertexes = 0;
	tess.numIndexes  = 0;
}

/*
==============
RB_SurfaceLine
==============
*/
// Values for a proper line render primitive...

static void DoLine( const vec3_t start, const vec3_t end, const vec3_t up, float spanWidth )
{
	float		spanWidth2;
	int			vbase;

	RB_CHECKOVERFLOW( 4, 6 );

	vbase = tess.numVertexes;

	spanWidth2 = -spanWidth;

	VectorMA( start, spanWidth, up, tess.xyz[tess.numVertexes] );
	tess.texCoords[0][tess.numVertexes][0] = 0;
	tess.texCoords[0][tess.numVertexes][1] = 0;
	tess.vertexColors[tess.numVertexes][0] = backEnd.currentEntity->e.shaderRGBA[0];// * 0.25;//wtf??not sure why the code would be doing this
	tess.vertexColors[tess.numVertexes][1] = backEnd.currentEntity->e.shaderRGBA[1];// * 0.25;
	tess.vertexColors[tess.numVertexes][2] = backEnd.currentEntity->e.shaderRGBA[2];// * 0.25;
	tess.vertexColors[tess.numVertexes][3] = backEnd.currentEntity->e.shaderRGBA[3];// * 0.25;
	tess.numVertexes++;

	VectorMA( start, spanWidth2, up, tess.xyz[tess.numVertexes] );
	tess.texCoords[0][tess.numVertexes][0] = 1;//backEnd.currentEntity->e.shaderTexCoord[0];
	tess.texCoords[0][tess.numVertexes][1] = 0;
	tess.vertexColors[tess.numVertexes][0] = backEnd.currentEntity->e.shaderRGBA[0];
	tess.vertexColors[tess.numVertexes][1] = backEnd.currentEntity->e.shaderRGBA[1];
	tess.vertexColors[tess.numVertexes][2] = backEnd.currentEntity->e.shaderRGBA[2];
	tess.vertexColors[tess.numVertexes][3] = backEnd.currentEntity->e.shaderRGBA[3];
	tess.numVertexes++;

	VectorMA( end, spanWidth, up, tess.xyz[tess.numVertexes] );

	tess.texCoords[0][tess.numVertexes][0] = 0;
	tess.texCoords[0][tess.numVertexes][1] = 1;//backEnd.currentEntity->e.shaderTexCoord[1];
	tess.vertexColors[tess.numVertexes][0] = backEnd.currentEntity->e.shaderRGBA[0];
	tess.vertexColors[tess.numVertexes][1] = backEnd.currentEntity->e.shaderRGBA[1];
	tess.vertexColors[tess.numVertexes][2] = backEnd.currentEntity->e.shaderRGBA[2];
	tess.vertexColors[tess.numVertexes][3] = backEnd.currentEntity->e.shaderRGBA[3];
	tess.numVertexes++;

	VectorMA( end, spanWidth2, up, tess.xyz[tess.numVertexes] );
	tess.texCoords[0][tess.numVertexes][0] = 1;//backEnd.currentEntity->e.shaderTexCoord[0];
	tess.texCoords[0][tess.numVertexes][1] = 1;//backEnd.currentEntity->e.shaderTexCoord[1];
	tess.vertexColors[tess.numVertexes][0] = backEnd.currentEntity->e.shaderRGBA[0];
	tess.vertexColors[tess.numVertexes][1] = backEnd.currentEntity->e.shaderRGBA[1];
	tess.vertexColors[tess.numVertexes][2] = backEnd.currentEntity->e.shaderRGBA[2];
	tess.vertexColors[tess.numVertexes][3] = backEnd.currentEntity->e.shaderRGBA[3];
	tess.numVertexes++;

	tess.indexes[tess.numIndexes++] = vbase;
	tess.indexes[tess.numIndexes++] = vbase + 1;
	tess.indexes[tess.numIndexes++] = vbase + 2;

	tess.indexes[tess.numIndexes++] = vbase + 2;
	tess.indexes[tess.numIndexes++] = vbase + 1;
	tess.indexes[tess.numIndexes++] = vbase + 3;
}

static void DoLine2( const vec3_t start, const vec3_t end, const vec3_t up, float spanWidth, float spanWidth2 )
{
	int			vbase;

	RB_CHECKOVERFLOW( 4, 6 );

	vbase = tess.numVertexes;

	VectorMA( start, spanWidth, up, tess.xyz[tess.numVertexes] );
	tess.texCoords[0][tess.numVertexes][0] = 0;
	tess.texCoords[0][tess.numVertexes][1] = 0;
	tess.vertexColors[tess.numVertexes][0] = backEnd.currentEntity->e.shaderRGBA[0];// * 0.25;//wtf??not sure why the code would be doing this
	tess.vertexColors[tess.numVertexes][1] = backEnd.currentEntity->e.shaderRGBA[1];// * 0.25;
	tess.vertexColors[tess.numVertexes][2] = backEnd.currentEntity->e.shaderRGBA[2];// * 0.25;
	tess.vertexColors[tess.numVertexes][3] = backEnd.currentEntity->e.shaderRGBA[3];// * 0.25;
	tess.numVertexes++;

	VectorMA( start, -spanWidth, up, tess.xyz[tess.numVertexes] );
	tess.texCoords[0][tess.numVertexes][0] = 1;//backEnd.currentEntity->e.shaderTexCoord[0];
	tess.texCoords[0][tess.numVertexes][1] = 0;
	tess.vertexColors[tess.numVertexes][0] = backEnd.currentEntity->e.shaderRGBA[0];
	tess.vertexColors[tess.numVertexes][1] = backEnd.currentEntity->e.shaderRGBA[1];
	tess.vertexColors[tess.numVertexes][2] = backEnd.currentEntity->e.shaderRGBA[2];
	tess.vertexColors[tess.numVertexes][3] = backEnd.currentEntity->e.shaderRGBA[3];
	tess.numVertexes++;

	VectorMA( end, spanWidth2, up, tess.xyz[tess.numVertexes] );

	tess.texCoords[0][tess.numVertexes][0] = 0;
	tess.texCoords[0][tess.numVertexes][1] = 1;//backEnd.currentEntity->e.shaderTexCoord[1];
	tess.vertexColors[tess.numVertexes][0] = backEnd.currentEntity->e.shaderRGBA[0];
	tess.vertexColors[tess.numVertexes][1] = backEnd.currentEntity->e.shaderRGBA[1];
	tess.vertexColors[tess.numVertexes][2] = backEnd.currentEntity->e.shaderRGBA[2];
	tess.vertexColors[tess.numVertexes][3] = backEnd.currentEntity->e.shaderRGBA[3];
	tess.numVertexes++;

	VectorMA( end, -spanWidth2, up, tess.xyz[tess.numVertexes] );
	tess.texCoords[0][tess.numVertexes][0] = 1;//backEnd.currentEntity->e.shaderTexCoord[0];
	tess.texCoords[0][tess.numVertexes][1] = 1;//backEnd.currentEntity->e.shaderTexCoord[1];
	tess.vertexColors[tess.numVertexes][0] = backEnd.currentEntity->e.shaderRGBA[0];
	tess.vertexColors[tess.numVertexes][1] = backEnd.currentEntity->e.shaderRGBA[1];
	tess.vertexColors[tess.numVertexes][2] = backEnd.currentEntity->e.shaderRGBA[2];
	tess.vertexColors[tess.numVertexes][3] = backEnd.currentEntity->e.shaderRGBA[3];
	tess.numVertexes++;

	tess.indexes[tess.numIndexes++] = vbase;
	tess.indexes[tess.numIndexes++] = vbase + 1;
	tess.indexes[tess.numIndexes++] = vbase + 2;

	tess.indexes[tess.numIndexes++] = vbase + 2;
	tess.indexes[tess.numIndexes++] = vbase + 1;
	tess.indexes[tess.numIndexes++] = vbase + 3;
}

// Only the oriented-line surface uses this, and that entity type is multiplayer
// only - it is the one that reads refEntity_t::data, a union single-player does
// not have. Guarded with its caller rather than adapted: there is no
// single-player caller to adapt for.

static void RB_SurfaceLine( void )
{
	refEntity_t *e;
	vec3_t		right;
	vec3_t		start, end;
	vec3_t		v1, v2;

	e = &backEnd.currentEntity->e;

	VectorCopy( e->oldorigin, end );
	VectorCopy( e->origin, start );

	// compute side vector
	VectorSubtract( start, backEnd.viewParms.ori.origin, v1 );
	VectorSubtract( end, backEnd.viewParms.ori.origin, v2 );
	CrossProduct( v1, v2, right );
	VectorNormalize( right );

	DoLine( start, end, right, e->radius);
}



/*
==============
RB_SurfaceCylinder
==============
*/

#define NUM_CYLINDER_SEGMENTS 32

// FIXME: use quad stamp?
static void DoCylinderPart( polyVert_t *verts )
{
	int			vbase;
	int			i;

	RB_CHECKOVERFLOW( 4, 6 );

	vbase = tess.numVertexes;

	for (i=0; i<4; i++)
	{
		VectorCopy( verts->xyz, tess.xyz[tess.numVertexes] );
		tess.texCoords[0][tess.numVertexes][0] = verts->st[0];
		tess.texCoords[0][tess.numVertexes][1] = verts->st[1];
		tess.vertexColors[tess.numVertexes][0] = verts->modulate[0];
		tess.vertexColors[tess.numVertexes][1] = verts->modulate[1];
		tess.vertexColors[tess.numVertexes][2] = verts->modulate[2];
		tess.vertexColors[tess.numVertexes][3] = verts->modulate[3];
		tess.numVertexes++;
		verts++;
	}

	tess.indexes[tess.numIndexes++] = vbase;
	tess.indexes[tess.numIndexes++] = vbase + 1;
	tess.indexes[tess.numIndexes++] = vbase + 2;

	tess.indexes[tess.numIndexes++] = vbase + 2;
	tess.indexes[tess.numIndexes++] = vbase + 3;
	tess.indexes[tess.numIndexes++] = vbase;
}

// e->origin holds the bottom point
// e->oldorigin holds the top point
// e->radius holds the radius

static void RB_SurfaceCylinder( void )
{
	static polyVert_t	lower_points[NUM_CYLINDER_SEGMENTS], upper_points[NUM_CYLINDER_SEGMENTS], verts[4];
	vec3_t		vr, vu, midpoint, v1;
	float		detail, length;
	int			i;
	int			segments;
	refEntity_t *e;
	int			nextSegment;

	e = &backEnd.currentEntity->e;

	//Work out the detail level of this cylinder
	VectorAdd( e->origin, e->oldorigin, midpoint );
	VectorScale(midpoint, 0.5f, midpoint);		// Average start and end

	VectorSubtract( midpoint, backEnd.viewParms.ori.origin, midpoint );
	length = VectorNormalize( midpoint );

	// this doesn't need to be perfect....just a rough compensation for zoom level is enough
	length *= (backEnd.viewParms.fovX / 90.0f);

	detail = 1 - ((float) length / 1024 );
	segments = NUM_CYLINDER_SEGMENTS * detail;

	// 3 is the absolute minimum, but the pop between 3-8 is too noticeable
	if ( segments < 8 )
	{
		segments = 8;
	}

	if ( segments > NUM_CYLINDER_SEGMENTS )
	{
		segments = NUM_CYLINDER_SEGMENTS;
	}

	//Get the direction vector
	MakeNormalVectors( e->axis[0], vr, vu );

	VectorScale( vu, e->radius, v1 );	// size1
	VectorScale( vu, e->rotation, vu );	// size2

	// Calculate the step around the cylinder
	detail = 360.0f / (float)segments;

	for ( i = 0; i < segments; i++ )
	{
		//Upper ring
		RotatePointAroundVector( upper_points[i].xyz, e->axis[0], vu, detail * i );
		VectorAdd( upper_points[i].xyz, e->origin, upper_points[i].xyz );

		//Lower ring
		RotatePointAroundVector( lower_points[i].xyz, e->axis[0], v1, detail * i );
		VectorAdd( lower_points[i].xyz, e->oldorigin, lower_points[i].xyz );
	}

	// Calculate the texture coords so the texture can wrap around the whole cylinder
	detail = 1.0f / (float)segments;

	for ( i = 0; i < segments; i++ )
	{
		if ( i + 1 < segments )
			nextSegment = i + 1;
		else
			nextSegment = 0;

 		VectorCopy( upper_points[i].xyz, verts[0].xyz );
		verts[0].st[1] = 1.0f;
		verts[0].st[0] = detail * i;
		verts[0].modulate[0] = (byte)(e->shaderRGBA[0]);
		verts[0].modulate[1] = (byte)(e->shaderRGBA[1]);
		verts[0].modulate[2] = (byte)(e->shaderRGBA[2]);
		verts[0].modulate[3] = (byte)(e->shaderRGBA[3]);

		VectorCopy( lower_points[i].xyz, verts[1].xyz );
		verts[1].st[1] = 0.0f;
		verts[1].st[0] = detail * i;
		verts[1].modulate[0] = (byte)(e->shaderRGBA[0]);
		verts[1].modulate[1] = (byte)(e->shaderRGBA[1]);
		verts[1].modulate[2] = (byte)(e->shaderRGBA[2]);
		verts[1].modulate[3] = (byte)(e->shaderRGBA[3]);

		VectorCopy( lower_points[nextSegment].xyz, verts[2].xyz );
		verts[2].st[1] = 0.0f;
		verts[2].st[0] = detail * ( i + 1 );
		verts[2].modulate[0] = (byte)(e->shaderRGBA[0]);
		verts[2].modulate[1] = (byte)(e->shaderRGBA[1]);
		verts[2].modulate[2] = (byte)(e->shaderRGBA[2]);
		verts[2].modulate[3] = (byte)(e->shaderRGBA[3]);

		VectorCopy( upper_points[nextSegment].xyz, verts[3].xyz );
		verts[3].st[1] = 1.0f;
		verts[3].st[0] = detail * ( i + 1 );
		verts[3].modulate[0] = (byte)(e->shaderRGBA[0]);
		verts[3].modulate[1] = (byte)(e->shaderRGBA[1]);
		verts[3].modulate[2] = (byte)(e->shaderRGBA[2]);
		verts[3].modulate[3] = (byte)(e->shaderRGBA[3]);

		DoCylinderPart(verts);
	}
}

/*
==============
RB_SurfaceLathe

Revolves a 2D cubic Bezier profile (radius, z) around the Z axis centered at
e->origin. Used by Galak Mech's shield bubble (PW_GALAK_SHIELD in cg_players.cpp):
  e->axis[0][0..1]   = P0 (start r, z)
  e->axis[1][0..1]   = P1 (control 1 r, z)
  e->axis[2][0..1]   = P2 (control 2 r, z)
  e->oldorigin[0..1] = P3 (end r, z)
  e->endTime         = build-up completion timestamp in ms (1000ms sweep)
  e->lightingOrigin / e->frame = optional impact ripple position & timestamp (ms)
==============
*/
static void RB_SurfaceLathe( void )
{
	const refEntity_t *e = &backEnd.currentEntity->e;

	float maxT = 1.0f;
	if ( e->endTime > 0 ) {
		maxT = 1.0f - ( (float)( e->endTime - backEnd.refdef.time ) / 1000.0f );
		if ( maxT <= 0.001f ) {
			return;
		}
		if ( maxT > 1.0f ) {
			maxT = 1.0f;
		}
	}

	constexpr int kLatheSteps = 12;
	constexpr int kLatheSegs  = 20;

	const float p0r = e->axis[0][0],   p0z = e->axis[0][1];
	const float p1r = e->axis[1][0],   p1z = e->axis[1][1];
	const float p2r = e->axis[2][0],   p2z = e->axis[2][1];
	const float p3r = e->oldorigin[0], p3z = e->oldorigin[1];

	byte baseColor[4] = {
		e->shaderRGBA[0], e->shaderRGBA[1], e->shaderRGBA[2], e->shaderRGBA[3]
	};
	if ( ( baseColor[0] | baseColor[1] | baseColor[2] | baseColor[3] ) == 0 ) {
		baseColor[0] = 255;
		baseColor[1] = 255;
		baseColor[2] = 255;
		baseColor[3] = 255;
	}

	float hitFade = 0.0f;
	if ( e->frame > 0 ) {
		const int dt = backEnd.refdef.time - e->frame;
		if ( dt >= 0 && dt < 1000 ) {
			hitFade = 1.0f - (float)dt / 1000.0f;
		}
	}

	float cosA[kLatheSegs + 1];
	float sinA[kLatheSegs + 1];
	for ( int j = 0; j <= kLatheSegs; ++j ) {
		const float ang = ( (float)j / (float)kLatheSegs ) * ( 2.0f * (float)M_PI );
		cosA[j] = cosf( ang );
		sinA[j] = sinf( ang );
	}

	float ringR[kLatheSteps + 1];
	float ringZ[kLatheSteps + 1];
	for ( int i = 0; i <= kLatheSteps; ++i ) {
		const float t = ( (float)i / (float)kLatheSteps ) * maxT;
		const float u = 1.0f - t;
		const float b0 = u * u * u;
		const float b1 = 3.0f * u * u * t;
		const float b2 = 3.0f * u * t * t;
		const float b3 = t * t * t;
		ringR[i] = b0 * p0r + b1 * p1r + b2 * p2r + b3 * p3r;
		ringZ[i] = b0 * p0z + b1 * p1z + b2 * p2z + b3 * p3z;
	}

	auto fillVert = [&]( polyVert_t &v, int ring, int seg ) {
		const float r = ringR[ring];
		const float z = ringZ[ring];
		v.xyz[0] = e->origin[0] + r * cosA[seg];
		v.xyz[1] = e->origin[1] + r * sinA[seg];
		v.xyz[2] = e->origin[2] + z;
		v.st[0] = (float)seg / (float)kLatheSegs;
		v.st[1] = (float)ring / (float)kLatheSteps;
		v.modulate[0] = baseColor[0];
		v.modulate[1] = baseColor[1];
		v.modulate[2] = baseColor[2];
		v.modulate[3] = baseColor[3];
		if ( hitFade > 0.0f ) {
			vec3_t delta;
			VectorSubtract( v.xyz, e->lightingOrigin, delta );
			const float dist = VectorLength( delta );
			if ( dist < 64.0f ) {
				const float boost = hitFade * ( 1.0f - dist / 64.0f );
				v.modulate[0] = (byte)MIN( 255, (int)v.modulate[0] + (int)( 120.0f * boost ) );
				v.modulate[1] = (byte)MIN( 255, (int)v.modulate[1] + (int)( 200.0f * boost ) );
				v.modulate[2] = 255;
			}
		}
	};

	polyVert_t verts[4];
	for ( int i = 0; i < kLatheSteps; ++i ) {
		for ( int j = 0; j < kLatheSegs; ++j ) {
			fillVert( verts[0], i,     j );
			fillVert( verts[1], i + 1, j );
			fillVert( verts[2], i + 1, j + 1 );
			fillVert( verts[3], i,     j + 1 );
			DoCylinderPart( verts );
		}
	}
}

static vec3_t sh1, sh2;
static float f_count;

#define LIGHTNING_RECURSION_LEVEL 1 // was 2

// these functions are pretty crappy in terms of returning a nice range of rnd numbers, but it's probably good enough?
/*static int Q_rand( int *seed ) {
	*seed = (69069 * *seed + 1);
	return *seed;
}

static float Q_random( int *seed ) {
	return ( Q_rand( seed ) & 0xffff ) / (float)0x10000;
}

static float Q_crandom( int *seed ) {
	return 2.0F * ( Q_random( seed ) - 0.5f );
}
*/
// Up front, we create a random "shape", then apply that to each line segment...and then again to each of those segments...kind of like a fractal
//----------------------------------------------------------------------------
static void CreateShape()
//----------------------------------------------------------------------------
{
	VectorSet( sh1, 0.66f + Q_flrand(-1.0f, 1.0f) * 0.1f,	// fwd
				0.07f + Q_flrand(-1.0f, 1.0f) * 0.025f,
				0.07f + Q_flrand(-1.0f, 1.0f) * 0.025f );

	// it seems to look best to have a point on one side of the ideal line, then the other point on the other side.
	VectorSet( sh2, 0.33f + Q_flrand(-1.0f, 1.0f) * 0.1f,	// fwd
					-sh1[1] + Q_flrand(-1.0f, 1.0f) * 0.02f,	// forcing point to be on the opposite side of the line -- right
					-sh1[2] + Q_flrand(-1.0f, 1.0f) * 0.02f );// up
}

//----------------------------------------------------------------------------
static void ApplyShape( vec3_t start, vec3_t end, vec3_t right, float sradius, float eradius, int count )
//----------------------------------------------------------------------------
{
	vec3_t	point1, point2, fwd;
	vec3_t	rt, up;
	float	perc, dis;

    if ( count < 1 )
	{
		// done recursing
		DoLine2( start, end, right, sradius, eradius );
		return;
	}

    CreateShape();

	VectorSubtract( end, start, fwd );
	dis = VectorNormalize( fwd ) * 0.7f;
	MakeNormalVectors( fwd, rt, up );

	perc = sh1[0];

	VectorScale( start, perc, point1 );
	VectorMA( point1, 1.0f - perc, end, point1 );
	VectorMA( point1, dis * sh1[1], rt, point1 );
	VectorMA( point1, dis * sh1[2], up, point1 );

	// do a quick and dirty interpolation of the radius at that point
	float rads1, rads2;

	rads1 = sradius * 0.666f + eradius * 0.333f;
	rads2 = sradius * 0.333f + eradius * 0.666f;

	// recursion
    ApplyShape( start, point1, right, sradius, rads1, count - 1 );

	perc = sh2[0];

	VectorScale( start, perc, point2 );
	VectorMA( point2, 1.0f - perc, end, point2 );
	VectorMA( point2, dis * sh2[1], rt, point2 );
	VectorMA( point2, dis * sh2[2], up, point2 );

	// recursion
    ApplyShape( point2, point1, right, rads1, rads2, count - 1 );
	ApplyShape( point2, end, right, rads2, eradius, count - 1 );
}

//----------------------------------------------------------------------------
static void DoBoltSeg( vec3_t start, vec3_t end, vec3_t right, float radius )
//----------------------------------------------------------------------------
{
	refEntity_t *e;
	vec3_t fwd, old;
	vec3_t cur, off={10,10,10};
	vec3_t rt, up;
	vec3_t temp;
	int		i;
    float dis, oldPerc = 0.0f, perc, oldRadius, newRadius;

	e = &backEnd.currentEntity->e;

	VectorSubtract( end, start, fwd );
	dis = VectorNormalize( fwd );

	MakeNormalVectors( fwd, rt, up );

	VectorCopy( start, old );

	oldRadius = newRadius = radius;

    for ( i = 20; i <= dis; i+= 20 )
	{
		// because of our large step size, we may not actually draw to the end.  In this case, fudge our percent so that we are basically complete
		if ( i + 20 > dis )
		{
			perc = 1.0f;
		}
		else
		{
			// percentage of the amount of line completed
			perc = (float)i / dis;
		}

		// create our level of deviation for this point
		VectorScale( fwd, Q_crandom(&e->frame) * 3.0f, temp );				// move less in fwd direction, chaos also does not affect this
		VectorMA( temp, Q_crandom(&e->frame) * 7.0f * e->axis[0][0], rt, temp );	// move more in direction perpendicular to line, angles is really the chaos
		VectorMA( temp, Q_crandom(&e->frame) * 7.0f * e->axis[0][0], up, temp );	// move more in direction perpendicular to line

		// track our total level of offset from the ideal line
		VectorAdd( off, temp, off );

        // Move from start to end, always adding our current level of offset from the ideal line
		//	Even though we are adding a random offset.....by nature, we always move from exactly start....to end
		VectorAdd( start, off, cur );
		VectorScale( cur, 1.0f - perc, cur );
		VectorMA( cur, perc, end, cur );

		if ( e->renderfx & RF_TAPERED )
		{
			// This does pretty close to perfect tapering since apply shape interpolates the old and new as it goes along.
			//	by using one minus the square, the radius stays fairly constant, then drops off quickly at the very point of the bolt
			oldRadius = radius * (1.0f-oldPerc*oldPerc);
			newRadius = radius * (1.0f-perc*perc);
		}

		// Apply the random shape to our line seg to give it some micro-detail-jaggy-coolness.
        ApplyShape( cur, old, right, newRadius, oldRadius, LIGHTNING_RECURSION_LEVEL );

		// randomly split off to create little tendrils, but don't do it too close to the end and especially if we are not even of the forked variety
        if ( ( e->renderfx & RF_FORKED ) && f_count > 0 && Q_random(&e->frame) > 0.94f && radius * (1.0f - perc) > 0.2f )
		{
			vec3_t newDest;

			f_count--;

			// Pick a point somewhere between the current point and the final endpoint
			VectorAdd( cur, e->oldorigin, newDest );
			VectorScale( newDest, 0.5f, newDest );

			// And then add some crazy offset
			for ( int t = 0; t < 3; t++ )
			{
				newDest[t] += Q_crandom(&e->frame) * 80;
			}

			// we could branch off using OLD and NEWDEST, but that would allow multiple forks...whereas, we just want simpler brancing
            DoBoltSeg( cur, newDest, right, newRadius );
		}

		// Current point along the line becomes our new old attach point
		VectorCopy( cur, old );
		oldPerc = perc;
	}
}

//------------------------------------------
static void RB_SurfaceElectricity()
//------------------------------------------
{
	refEntity_t *e;
	vec3_t		right, fwd;
	vec3_t		start, end;
	vec3_t		v1, v2;
	float		radius, perc = 1.0f, dis;

	e = &backEnd.currentEntity->e;
	radius = e->radius;

	VectorCopy( e->origin, start );

	VectorSubtract( e->oldorigin, start, fwd );
	dis = VectorNormalize( fwd );

	// see if we should grow from start to end
	if ( e->renderfx & RF_GROW )
	{
		perc = 1.0f - ( e->axis[0][2]/*endTime*/ - tr.refdef.time ) / e->axis[0][1]/*duration*/;

		if ( perc > 1.0f )
		{
			perc = 1.0f;
		}
		else if ( perc < 0.0f )
		{
			perc = 0.0f;
		}
	}

	VectorMA( start, perc * dis, fwd, e->oldorigin );
	VectorCopy( e->oldorigin, end );

	// compute side vector
	VectorSubtract( start, backEnd.viewParms.ori.origin, v1 );
	VectorSubtract( end, backEnd.viewParms.ori.origin, v2 );
	CrossProduct( v1, v2, right );
	VectorNormalize( right );

    DoBoltSeg( start, end, right, radius );
}

//================================================================================

/*
** VectorArrayNormalize
*
/*
===========================================================================

NULL MODEL

===========================================================================
*/

/*
===================
RB_SurfaceAxis

Draws x/y/z lines from the origin for orientation debugging
===================
*/
/*
===================
RE_EntityTypeName

For a message that names the thing rather than a number. A reType in a log is
worth nothing to the person reading it - and the person reading it is usually
somebody reporting that a map looks wrong, not somebody with the header open.
===================
*/
const char *RE_EntityTypeName( int type )
{
	switch ( type ) {
		case RT_MODEL:			return "RT_MODEL";
		case RT_POLY:			return "RT_POLY";
		case RT_SPRITE:			return "RT_SPRITE";
		case RT_ORIENTED_QUAD:	return "RT_ORIENTED_QUAD";
		case RT_LINE:			return "RT_LINE";
		case RT_ELECTRICITY:	return "RT_ELECTRICITY";
		case RT_CYLINDER:		return "RT_CYLINDER";
		case RT_LATHE:			return "RT_LATHE";
		case RT_BEAM:			return "RT_BEAM";
		case RT_THRUSTER:		return "RT_THRUSTER";
		case RT_LIGHT_CONE:		return "RT_LIGHT_CONE";
		case RT_PORTALSURFACE:	return "RT_PORTALSURFACE";
		case RT_CLOUDS:			return "RT_CLOUDS";
		default:				return "unknown";
	}
}

static void RB_SurfaceAxis( void ) {
	int i;

	RB_EndSurface();

	vk_bind(tr.whiteImage);
	Com_Memset(tess.xyz, 0, 6 * sizeof(tess.xyz[0]));
	tess.xyz[1][0] = 16.0;
	tess.xyz[3][1] = 16.0;
	tess.xyz[5][2] = 16.0;

	Com_Memset(tess.svars.colors[0], 0, 6 * sizeof(color4ub_t));
	for (i = 0; i < 6; i++)
		tess.svars.colors[0][i][3] = 255;

	tess.svars.colors[0][0][0] = 255;
	tess.svars.colors[0][1][0] = 255;
	tess.svars.colors[0][2][1] = 255;
	tess.svars.colors[0][3][1] = 255;
	tess.svars.colors[0][4][2] = 255;
	tess.svars.colors[0][5][2] = 255;

	tess.numVertexes = 6;

	vk_bind_pipeline(vk.std_pipeline.surface_axis_pipeline);
	// TODO: use common layout and avoid ST0 binding?
	vk_bind_geometry(TESS_XYZ | TESS_RGBA0 | TESS_ST0);
	vk_bind_geometry_buffer();
	vk_draw_geometry(DEPTH_RANGE_NORMAL, qfalse);

	tess.numVertexes = 0;
}

//===========================================================================

/*
====================
RB_SurfaceEntity

Entities that have a single procedurally generated surface
====================
*/
void RB_SurfaceEntity( const surfaceType_t *surfType ) {
#ifdef USE_VBO
	VBO_Flush();
#endif
	qboolean allow_merge = qtrue;

	switch( backEnd.currentEntity->e.reType ) {
	case RT_SPRITE:
		RB_SurfaceSprite();
		break;
	case RT_ORIENTED_QUAD:
		RB_SurfaceOrientedQuad();
		break;
	case RT_BEAM:
		allow_merge = qfalse;
		RB_SurfaceBeam();
		break;
	case RT_ELECTRICITY:
		RB_SurfaceElectricity();
		break;
	case RT_LINE:
		RB_SurfaceLine();
		break;
	case RT_THRUSTER:
		allow_merge = qfalse;
		RB_SurfaceVolumetricCone( qfalse );
		break;
	case RT_LIGHT_CONE:
		allow_merge = qfalse;
		RB_SurfaceVolumetricCone( qtrue );
		break;
	case RT_CYLINDER:
		RB_SurfaceCylinder();
		break;
	case RT_LATHE:
		RB_SurfaceLathe();
		break;

	// NOT the debug axis, and this is the whole point of the change.
	default:
		{
			static qboolean saidType[RT_MAX_REF_ENTITY_TYPE + 1];
			static qboolean saidModel[MAX_MOD_KNOWN];
			const refEntity_t *re = &backEnd.currentEntity->e;
			const int type = re->reType;

			allow_merge = qfalse;

			if ( type == RT_MODEL ) {
				const int h = re->hModel;
				const qboolean known = ( h >= 1 && h < tr.numModels ) ? qtrue : qfalse;
				const int slot = known ? h : 0;

				if ( !saidModel[slot] ) {
					saidModel[slot] = qtrue;
					if ( known ) {
						CL_RefPrintf( PRINT_ALL, S_COLOR_YELLOW "WARNING: refEntity type %i "
							"(%s) has no surface in this renderer and will not be drawn: "
							"model %i \"%s\" did not load%s\n",
							type, RE_EntityTypeName( type ), h, R_GetModelByHandle( h )->name,
							re->ghoul2 ? " (and its Ghoul2 instance holds no model)" : "" );
					} else {
						// No file to name, so everything else the entity carries
						// that says where it came from: yavin1's one is handle 0,
						// and "handle 0" alone points at every entity in cgame
						// that forgot to set a model.
						CL_RefPrintf( PRINT_ALL, S_COLOR_YELLOW "WARNING: refEntity type %i "
							"(%s) has no surface in this renderer and will not be drawn: "
							"model handle %i names no model (%i registered); at %.0f %.0f %.0f, "
							"renderfx 0x%x, shader \"%s\"%s\n",
							type, RE_EntityTypeName( type ), h, tr.numModels,
							re->origin[0], re->origin[1], re->origin[2], re->renderfx,
							re->customShader ? R_GetShaderByHandle( re->customShader )->name : "(none)",
							re->ghoul2 ? ", a Ghoul2 instance with no model in it" : "" );
					}
				}
			} else if ( type >= 0 && type <= RT_MAX_REF_ENTITY_TYPE && !saidType[type] ) {
				saidType[type] = qtrue;
				CL_RefPrintf( PRINT_ALL, S_COLOR_YELLOW "WARNING: refEntity type %i "
					"(%s) has no surface in this renderer and will not be drawn: "
					"shader \"%s\"\n",
					type, RE_EntityTypeName( type ),
					re->customShader ? R_GetShaderByHandle( re->customShader )->name : "(none)" );
			}

			// The aid is kept, behind the cheat cvar it belongs behind. Drawing
			// the axis is genuinely the fastest way to find out WHERE one of
			// these entities is when somebody reports a missing effect - it was
			// only ever wrong as a default.
			if ( r_debugSurface->integer ) {
				RB_SurfaceAxis();
			}
		}
		break;
	}

#ifdef USE_VBO
	tess.surfType = SF_ENTITY;
#endif

	// FIX ME: just a testing hack. Pretty sure we can merge all of these
	tess.entityMergable = (allow_merge && tess.shader != tr.defaultShader)  ? true : false;
	return;
}

void RB_SurfaceBad( const surfaceType_t *surfType ) {
	CL_RefPrintf( PRINT_ALL, "Bad surface tesselated.\n" );
}

/*
==================
RB_SurfaceFlare
==================
*/
void RB_SurfaceFlare( srfFlare_t *surf ) {
	if ( r_flares && r_flares->integer ) {
#ifdef USE_VBO
		VBO_Flush();
		tess.surfType = SF_FLARE;
#endif
		RB_AddFlare( surf, tess.fogNum, surf->origin, surf->color, surf->normal );
	}
}

void RB_SurfaceDisplayList( srfDisplayList_t *surf ) {
	// all appropriate state must be set in RB_BeginSurface
	// this isn't implemented yet...
	//qglCallList( surf->listNum );
}

void RB_SurfaceSkip( void *surf ) {
}

void (*rb_surfaceTable[SF_NUM_SURFACE_TYPES])( void *) = {
	(void(*)(void*))RB_SurfaceBad,			// SF_BAD,
	(void(*)(void*))RB_SurfaceSkip,			// SF_SKIP,
	(void(*)(void*))RB_SurfaceDfwCluster,	// SF_DFW_CLUSTER,
	(void(*)(void*))RB_SurfacePolychain,	// SF_POLY,
	(void(*)(void*))RB_SurfaceDecal,		// SF_DECAL,
	(void(*)(void*))RB_SurfaceDfo,			// SF_DFO,
	(void(*)(void*))RB_SurfaceDfoGore,		// SF_DFO_GORE,
	(void(*)(void*))RB_SurfaceDfoInstanced,	// SF_DFW_INSTANCES,
	(void(*)(void*))RB_SurfaceFlare,		// SF_FLARE,
	(void(*)(void*))RB_SurfaceEntity,		// SF_ENTITY
#ifdef USE_VBO_SS
	(void(*)(void*))RB_SurfaceSpritesVBO	// SF_SPRITES
#endif
};
