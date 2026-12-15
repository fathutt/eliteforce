/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// Arbitrary two-dimensional geometry, and textures made out of raw pixels.
//
// The renderer's 2D path draws quads: a rectangle, one shader, one colour. That
// is enough for a picture and it is not enough for a document. A gradient, a
// rounded corner and a line of antialiased text all put a different colour on
// each corner, and a layout engine hands over triangles rather than rectangles
// because that is the only shape that covers everything it can draw.
//
// So this is the second half of the 2D path, and it exists for RmlUi. Nothing
// here is RmlUi-specific: what goes in is a vertex array, an index array, a
// shader and a translation.

#include "tr_local.h"

/*
=================
RE_CreateRawImage

A texture out of raw RGBA, and a shader wrapped around it so the rest of the
interface has something it can take.

Kept until the renderer goes away, which is the honest description of image
lifetime in this renderer: images live in tr.images and are dropped by
R_DeleteTextures at shutdown and at a map change. A caller that generates a
texture per frame would grow that list without bound - see UI-16 - and the one
caller today generates one per document.
=================
*/
qhandle_t RE_CreateRawImage( const char *name, const byte *rgba, int width, int height )
{
	if ( !name || !rgba || width <= 0 || height <= 0 ) {
		return 0;
	}

	// Clamped, and no mip chain. A texture the interface generated is sampled
	// at the size it was made for; a mip chain would be memory spent on levels
	// nothing selects, and wrapping would bleed the far edge of an atlas into
	// the near one.
	image_t *image = R_CreateImage( name, (byte *)rgba, width, height,
		IMGFLAG_CLAMPTOEDGE | IMGFLAG_NOLIGHTSCALE, 0, 0 );

	if ( !image ) {
		return 0;
	}

	textureBundle_t bundle;
	Com_Memset( &bundle, 0, sizeof( bundle ) );
	bundle.image[0] = image;
	bundle.numImageAnimations = 1;
	bundle.rgbGen = CGEN_VERTEX;
	bundle.alphaGen = AGEN_VERTEX;
	bundle.isLightmap = qfalse;

	// Straight alpha blending, and the colour from the vertices. Both halves
	// matter: an interface draws overlapping translucent boxes, and it decides
	// their colour per corner rather than per draw.
	shader_t *shader = R_CreateShaderFromTextureBundle( name, &bundle,
		GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA );

	if ( !shader ) {
		return 0;
	}

	return shader->index;
}

/*
=================
RE_UpdateRawImage

New pixels into a texture that already exists.

WHY THIS IS NOT RE_CreateRawImage CALLED AGAIN. Images live in tr.images until
the renderer drops them, so creating one per update grows that list for as long
as the screen is open - and a list of saved games is one update per arrow key.
The note above RE_CreateRawImage says so and names UI-16; this is the answer for
the callers that have a picture which CHANGES.

Same size only. A texture is created with its dimensions baked into the device
object; a different size is a different texture and the caller has to say so by
making one. Refusing is better than silently drawing the old picture.
=================
*/
qboolean RE_UpdateRawImage( qhandle_t hShader, const byte *rgba, int width, int height )
{
	if ( !rgba || hShader <= 0 || hShader >= tr.numShaders ) {
		return qfalse;
	}

	shader_t *shader = tr.shaders[hShader];

	if ( !shader || !shader->stages[0] ) {
		return qfalse;
	}

	image_t *image = shader->stages[0]->bundle[0].image[0];

	if ( !image || image->width != width || image->height != height ) {
		return qfalse;
	}

	vk_upload_image( image, (byte *)rgba );

	return qtrue;
}

/*
=================
RE_Draw2DGeometry

Queue a mesh. The arrays are copied into the command buffer behind the command,
because the caller is free the moment this returns and the back end reads them a
frame later.
=================
*/
void RE_Draw2DGeometry( const r2dVertex_t *verts, int numVerts,
	const unsigned short *indexes, int numIndexes,
	qhandle_t hShader, float offsetX, float offsetY )
{
	if ( !tr.registered || !verts || !indexes || numVerts <= 0 || numIndexes <= 0 ) {
		return;
	}

	// One batch has to fit in one surface. SHADER_MAX_VERTEXES is what the back
	// end's tess can hold, and a caller that hands over more would have the
	// tail silently dropped - which draws most of a menu and looks like a
	// clipping defect.
	if ( numVerts > SHADER_MAX_VERTEXES || numIndexes > SHADER_MAX_INDEXES ) {
		CL_RefPrintf( PRINT_WARNING, "RE_Draw2DGeometry: %i vertices and %i indexes "
			"do not fit in one batch (%i, %i)\n",
			numVerts, numIndexes, SHADER_MAX_VERTEXES, SHADER_MAX_INDEXES );
		return;
	}

	const int vertBytes = PAD( numVerts * (int)sizeof( r2dVertex_t ), (int)sizeof( void * ) );
	const int idxBytes = PAD( numIndexes * (int)sizeof( unsigned short ), (int)sizeof( void * ) );

	mesh2DCommand_t *cmd = (mesh2DCommand_t *)R_GetCommandBuffer(
		(int)sizeof( *cmd ) + vertBytes + idxBytes );

	if ( !cmd ) {
		return;
	}

	cmd->commandId = RC_MESH_2D;
	cmd->shader = R_GetShaderByHandle( hShader );
	cmd->offsetX = offsetX;
	cmd->offsetY = offsetY;
	cmd->numVerts = numVerts;
	cmd->numIndexes = numIndexes;

	byte *after = (byte *)( cmd + 1 );
	Com_Memcpy( after, verts, numVerts * sizeof( r2dVertex_t ) );
	Com_Memcpy( after + vertBytes, indexes, numIndexes * sizeof( unsigned short ) );
}

/*
=================
RB_Mesh2D

Draw one, through the same tess every other 2D draw goes through.

The translation is added here rather than baked into the vertices by the caller
because the caller keeps one mesh and draws it at several places - that is what
a compiled geometry handle IS - and rewriting the vertices for each would undo
the point of compiling it.
=================
*/
const void *RB_Mesh2D( const void *data )
{
	const mesh2DCommand_t *cmd = (const mesh2DCommand_t *)data;

	const int vertBytes = PAD( cmd->numVerts * (int)sizeof( r2dVertex_t ), (int)sizeof( void * ) );
	const int idxBytes = PAD( cmd->numIndexes * (int)sizeof( unsigned short ), (int)sizeof( void * ) );

	const byte *after = (const byte *)( cmd + 1 );
	const r2dVertex_t *verts = (const r2dVertex_t *)after;
	const unsigned short *indexes = (const unsigned short *)( after + vertBytes );

	shader_t *shader = cmd->shader;

	if ( !shader ) {
		return (const void *)( after + vertBytes + idxBytes );
	}

	if ( shader != tess.shader ) {
		RB_EndSurface();
		backEnd.currentEntity = &backEnd.entity2D;
		vk_set_2d();

	// Finish 3D post-processing (DoF, bloom, HDR exposure, tonemap) before the
	// first 2D RmlUi mesh draws, matching RB_StretchPic on the 3D->2D boundary
	// so HUD/menu elements are never blurred by DoF or shifted by tonemap.
	vk_dof();
	if ( vk.bloomActive ) {
		vk_bloom();
	}
	vk_hdr_stats_sample();
	vk_tonemap();
	vk_shadowmap_debug();
		RB_BeginSurface( shader, 0, 0 );
	}

#ifdef USE_VBO
	VBO_UnBind();
	VBO_Flush();
#endif

	vk_set_2d();

	// Finish 3D post-processing (DoF, bloom, HDR exposure, tonemap) before the
	// first 2D RmlUi mesh draws, matching RB_StretchPic on the 3D->2D boundary
	// so HUD/menu elements are never blurred by DoF or shifted by tonemap.
	vk_dof();
	if ( vk.bloomActive ) {
		vk_bloom();
	}
	vk_hdr_stats_sample();
	vk_tonemap();
	vk_shadowmap_debug();

	// A batch that will not fit on top of what is already there gets what is
	// already there drawn first. RB_CHECKOVERFLOW does this per quad in the
	// stamp path; here the whole mesh arrives at once and has to be checked
	// against the whole of it.
	if ( tess.numVertexes + cmd->numVerts > SHADER_MAX_VERTEXES
		|| tess.numIndexes + cmd->numIndexes > SHADER_MAX_INDEXES ) {
		RB_EndSurface();
		RB_BeginSurface( shader, 0, 0 );
	}

#ifdef USE_VBO
	tess.surfType = SF_TRIANGLES;
#endif

	const int firstVert = tess.numVertexes;
	const int firstIndex = tess.numIndexes;
	int i;

	for ( i = 0; i < cmd->numIndexes; i++ ) {
		tess.indexes[firstIndex + i] = (glIndex_t)( firstVert + indexes[i] );
	}

	for ( i = 0; i < cmd->numVerts; i++ ) {
		const r2dVertex_t *v = &verts[i];
		const int n = firstVert + i;

		tess.xyz[n][0] = v->x + cmd->offsetX;
		tess.xyz[n][1] = v->y + cmd->offsetY;
		tess.xyz[n][2] = 0.0f;

		tess.texCoords[0][n][0] = v->s;
		tess.texCoords[0][n][1] = v->t;

		tess.vertexColors[n][0] = v->colour[0];
		tess.vertexColors[n][1] = v->colour[1];
		tess.vertexColors[n][2] = v->colour[2];
		tess.vertexColors[n][3] = v->colour[3];
	}

	tess.numVertexes += cmd->numVerts;
	tess.numIndexes += cmd->numIndexes;

	return (const void *)( after + vertBytes + idxBytes );
}
