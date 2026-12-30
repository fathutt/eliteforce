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

#include "tr_local.h"

#include <vector>

// Persistent GPU VBO/IBO table for compiled 2D UI meshes (REF-03).
namespace {

struct Compiled2DGeom {
	VkBuffer		buffer = VK_NULL_HANDLE;
	VmaAllocation	allocation = VK_NULL_HANDLE;
	IBO_t			ibo{};
	VkDeviceSize	xyzOffset = 0;
	VkDeviceSize	colOffset = 0;
	VkDeviceSize	stOffset = 0;
	uint32_t		idxOffset = 0;
	uint32_t		numIndexes = 0;
	qboolean		active = qfalse;
};

struct Retired2DGeom {
	VkBuffer		buffer = VK_NULL_HANDLE;
	VmaAllocation	allocation = VK_NULL_HANDLE;
	int				retireAfterFrame = 0;
};

std::vector<Compiled2DGeom>	s_compiled2d;
std::vector<int>			s_compiled2dFree;
std::vector<Retired2DGeom>	s_retired2d;

} // namespace

void vk_flush_retired_2d_geometries( void )
{
	if ( s_retired2d.empty() ) {
		return;
	}
	size_t write = 0;
	for ( size_t i = 0; i < s_retired2d.size(); ++i ) {
		if ( vk_frameCounted >= s_retired2d[i].retireAfterFrame ) {
			if ( s_retired2d[i].buffer != VK_NULL_HANDLE ) {
				vk_destroy_buffer_memory( &s_retired2d[i].buffer, &s_retired2d[i].allocation );
			}
		} else {
			if ( write != i ) {
				s_retired2d[write] = s_retired2d[i];
			}
			++write;
		}
	}
	s_retired2d.resize( write );
}

void vk_release_compiled_2d_geometries( void )
{
	for ( auto &g : s_compiled2d ) {
		if ( g.active && g.buffer != VK_NULL_HANDLE ) {
			vk_destroy_buffer_memory( &g.buffer, &g.allocation );
		}
		g.active = qfalse;
		g.buffer = VK_NULL_HANDLE;
		g.allocation = VK_NULL_HANDLE;
	}
	s_compiled2d.clear();
	s_compiled2dFree.clear();

	for ( auto &r : s_retired2d ) {
		if ( r.buffer != VK_NULL_HANDLE ) {
			vk_destroy_buffer_memory( &r.buffer, &r.allocation );
		}
	}
	s_retired2d.clear();
}

qhandle_t RE_Compile2DGeometry( const r2dVertex_t *verts, int numVerts,
	const unsigned short *indexes, int numIndexes )
{
	if ( !tr.registered || !verts || !indexes || numVerts <= 0 || numIndexes <= 0 ) {
		return 0;
	}

	Compiled2DGeom g{};
	g.numIndexes = (uint32_t)numIndexes;
	g.active = qtrue;

	if ( vk.active && vk.device != VK_NULL_HANDLE ) {
		const VkDeviceSize xyzBytes = PAD( (VkDeviceSize)numVerts * sizeof( vec4_t ), 32 );
		const VkDeviceSize colBytes = PAD( (VkDeviceSize)numVerts * sizeof( color4ub_t ), 32 );
		const VkDeviceSize stBytes  = PAD( (VkDeviceSize)numVerts * sizeof( vec2_t ), 32 );
		const VkDeviceSize idxBytes = PAD( (VkDeviceSize)numIndexes * sizeof( uint32_t ), 32 );
		const VkDeviceSize totalBytes = xyzBytes + colBytes + stBytes + idxBytes;

		g.xyzOffset = 0;
		g.colOffset = xyzBytes;
		g.stOffset  = xyzBytes + colBytes;
		g.idxOffset = (uint32_t)( xyzBytes + colBytes + stBytes );

		VkBufferCreateInfo desc{};
		desc.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
		desc.size = totalBytes;
		desc.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT;
		desc.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

		void *mapped = nullptr;
		if ( !vk_create_buffer_memory( &desc, VK_BUFFER_MEMORY_HOST_WRITE, &g.buffer,
				&g.allocation, &mapped, "compiled 2D UI VBO/IBO" ) || !mapped ) {
			return 0;
		}

		byte *base = static_cast<byte *>( mapped );
		vec4_t *dstXyz = reinterpret_cast<vec4_t *>( base + g.xyzOffset );
		color4ub_t *dstCol = reinterpret_cast<color4ub_t *>( base + g.colOffset );
		vec2_t *dstSt = reinterpret_cast<vec2_t *>( base + g.stOffset );
		uint32_t *dstIdx = reinterpret_cast<uint32_t *>( base + g.idxOffset );

		for ( int i = 0; i < numVerts; ++i ) {
			dstXyz[i][0] = verts[i].x;
			dstXyz[i][1] = verts[i].y;
			dstXyz[i][2] = 0.0f;
			dstXyz[i][3] = 1.0f;
			dstCol[i][0] = verts[i].colour[0];
			dstCol[i][1] = verts[i].colour[1];
			dstCol[i][2] = verts[i].colour[2];
			dstCol[i][3] = verts[i].colour[3];
			dstSt[i][0]  = verts[i].s;
			dstSt[i][1]  = verts[i].t;
		}
		for ( int i = 0; i < numIndexes; ++i ) {
			dstIdx[i] = (uint32_t)indexes[i];
		}

		g.ibo.buffer = g.buffer;
		g.ibo.size = (int)totalBytes;
	}

	int slotIdx = 0;
	if ( !s_compiled2dFree.empty() ) {
		slotIdx = s_compiled2dFree.back();
		s_compiled2dFree.pop_back();
		s_compiled2d[(size_t)slotIdx] = g;
	} else {
		slotIdx = (int)s_compiled2d.size();
		s_compiled2d.push_back( g );
	}
	return (qhandle_t)( slotIdx + 1 );
}

void RE_Release2DGeometry( qhandle_t geom )
{
	const int slotIdx = geom - 1;
	if ( slotIdx < 0 || slotIdx >= (int)s_compiled2d.size() ) {
		return;
	}
	Compiled2DGeom &g = s_compiled2d[(size_t)slotIdx];
	if ( !g.active ) {
		return;
	}
	if ( g.buffer != VK_NULL_HANDLE ) {
		Retired2DGeom r{};
		r.buffer = g.buffer;
		r.allocation = g.allocation;
		r.retireAfterFrame = vk_frameCounted + NUM_COMMAND_BUFFERS;
		s_retired2d.push_back( r );
	}
	g = Compiled2DGeom{};
	s_compiled2dFree.push_back( slotIdx );
}

void RE_DrawCompiled2DGeometry( qhandle_t geom, qhandle_t hShader,
	float offsetX, float offsetY, const float *transform4x4 )
{
	if ( !tr.registered || geom <= 0 ) {
		return;
	}
	compiledMesh2DCommand_t *cmd = (compiledMesh2DCommand_t *)R_GetCommandBuffer( (int)sizeof( *cmd ) );
	if ( !cmd ) {
		return;
	}
	cmd->commandId = RC_COMPILED_MESH_2D;
	cmd->geom = geom;
	cmd->shader = R_GetShaderByHandle( hShader );
	cmd->offsetX = offsetX;
	cmd->offsetY = offsetY;
	cmd->hasTransform = transform4x4 ? qtrue : qfalse;
	if ( transform4x4 ) {
		Com_Memcpy( cmd->transform, transform4x4, sizeof( cmd->transform ) );
	}
}

const void *RB_CompiledMesh2D( const void *data )
{
	const compiledMesh2DCommand_t *cmd = (const compiledMesh2DCommand_t *)data;
	const void *next = (const void *)( cmd + 1 );

	const int slotIdx = cmd->geom - 1;
	if ( !cmd->shader || slotIdx < 0 || slotIdx >= (int)s_compiled2d.size() ) {
		return next;
	}
	Compiled2DGeom &g = s_compiled2d[(size_t)slotIdx];
	if ( !g.active || !vk.active || g.buffer == VK_NULL_HANDLE || g.numIndexes == 0 ) {
		return next;
	}

	if ( tess.numVertexes > 0 ) {
		RB_EndSurface();
	}
	backEnd.currentEntity = &backEnd.entity2D;
	vk_set_2d();
	vk_run_post_process( qtrue );
	vk_shadowmap_debug();

	vk_draw_compiled_2d( cmd->shader, &g.ibo, g.buffer,
		g.xyzOffset, g.colOffset, g.stOffset, g.idxOffset, g.numIndexes,
		cmd->offsetX, cmd->offsetY, cmd->hasTransform ? cmd->transform : nullptr );

	return next;
}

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
	const bool isDiegetic = ( Q_strncmp( name, "*df3_", 5 ) == 0 );
	const uint32_t stateBits = GLS_SRCBLEND_SRC_ALPHA | GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA
		| ( isDiegetic ? GLS_DEPTHTEST_DISABLE : 0 );
	shader_t *shader = R_CreateShaderFromTextureBundle( name, &bundle, stateBits );

	if ( !shader ) {
		return 0;
	}

	if ( isDiegetic ) {
		shader->cullType = CT_TWO_SIDED;
		shader->sort = SS_BLEND1;
	}

	return shader->index;
}

// RE_UpdateRawImage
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

	vk_replace_image_prepared( image, (byte *)rgba );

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
	vk_run_post_process( qtrue );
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
	vk_run_post_process( qtrue );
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
	tess.surfType = SF_POLY;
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
