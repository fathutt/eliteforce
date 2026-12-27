/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RmlUi's render interface, on top of the renderer's 2D path.
//
// Eight methods, and seven of them are a line or two. The one that is not is
// RenderGeometry, and only because the renderer wants unsigned shorts where
// RmlUi has ints and wants its colour straight where RmlUi has it premultiplied
// - see the note there, because getting that wrong looks like a blending
// preference rather than a defect.

#ifdef DF3_RMLUI
#include <RmlUi/Core.h>
#endif

#include "client/client.h"
#include "cl_rml.h"
#include "rml_geom_guard.h"

#ifdef DF3_RMLUI

// A compiled mesh, kept on this side.
//
// RmlUi compiles geometry once and draws it at several places, which is the
// whole reason RenderGeometry takes a translation separately. So the arrays
// live here for as long as the handle does, and each draw copies them into the
// command buffer with the offset applied there.
struct Df3RmlGeometry {
	Rml::Vector<r2dVertex_t>		verts;
	Rml::Vector<unsigned short>		indexes;
};

class Df3RmlRenderInterface : public Rml::RenderInterface
{
public:
	Rml::CompiledGeometryHandle CompileGeometry( Rml::Span<const Rml::Vertex> vertices,
		Rml::Span<const int> indices ) override
	{
		// Sixteen bits, because that is what the renderer's index buffer holds
		// and a document that needed more than sixty-five thousand vertices in
		// ONE mesh would have to be split by RmlUi anyway. Reject out-of-range
		// meshes loudly instead of silently wrapping indices to 16 bits.
		if ( !df3::rml_validate_geometry( vertices.size(), indices.data(), indices.size() ) ) {
			Com_Printf( S_COLOR_YELLOW "RmlUi: CompileGeometry rejected mesh (verts=%zu, indices=%zu, maxVerts=%zu)\n",
				vertices.size(), indices.size(), df3::kRmlMaxVertices16 );
			return 0;
		}

		Df3RmlGeometry *geom = new Df3RmlGeometry;

		geom->verts.resize( vertices.size() );
		for ( size_t i = 0; i < vertices.size(); i++ ) {
			const Rml::Vertex &v = vertices[i];
			r2dVertex_t &out = geom->verts[i];

			out.x = v.position.x;
			out.y = v.position.y;
			out.s = v.tex_coord.x;
			out.t = v.tex_coord.y;

			// PREMULTIPLIED, and left that way on purpose. RmlUi's vertex
			// colour has alpha already multiplied into rgb, so the blend has to
			// be ONE against ONE_MINUS_SRC_ALPHA rather than the usual
			// SRC_ALPHA pair - which is set on the shaders this path uses.
			// Dividing it out here to "fix" it would round every faded colour
			// twice and lose the whole point of premultiplication, which is
			// that a transparent black edge stays black.
			out.colour[0] = v.colour.red;
			out.colour[1] = v.colour.green;
			out.colour[2] = v.colour.blue;
			out.colour[3] = v.colour.alpha;
		}

		geom->indexes.resize( indices.size() );
		for ( size_t i = 0; i < indices.size(); i++ ) {
			geom->indexes[i] = (unsigned short)indices[i];
		}

		return (Rml::CompiledGeometryHandle)geom;
	}

	void ReleaseGeometry( Rml::CompiledGeometryHandle handle ) override
	{
		delete (Df3RmlGeometry *)handle;
	}

	void RenderGeometry( Rml::CompiledGeometryHandle handle, Rml::Vector2f translation,
		Rml::TextureHandle texture ) override
	{
		const Df3RmlGeometry *geom = (const Df3RmlGeometry *)handle;

		if ( !geom || geom->indexes.empty() ) {
			return;
		}

		// Handle zero is "no texture": use engine premultiplied <rml_white> so
		// RmlUi vector boxes/borders honor vertex colors without retail shaders.
		if ( !texture && !rmlWhiteShader ) {
			rmlWhiteShader = re.RegisterShader( "<rml_white>" );
		}
		const qhandle_t shader = texture ? (qhandle_t)( texture - 1 )
			: ( rmlWhiteShader ? rmlWhiteShader : cls.whiteShader );

		if ( !transformEnabled ) {
			re.Draw2DGeometry( geom->verts.data(), (int)geom->verts.size(),
				geom->indexes.data(), (int)geom->indexes.size(),
				shader, translation.x, translation.y );
			return;
		}

		// UI-84: project vertices through the active CSS 2D/3D transform matrix
		// (scale, translate, perspective + rotateX) matching RmlUi's GL convention:
		// p_out = transform * (v.xy + translation.xy, 0, 1).
		const size_t count = geom->verts.size();
		transformedVerts.resize( count );
		for ( size_t i = 0; i < count; ++i ) {
			r2dVertex_t v = geom->verts[i];
			const Rml::Vector4f inPos( v.x + translation.x, v.y + translation.y, 0.0f, 1.0f );
			const Rml::Vector4f outPos = transformMatrix * inPos;
			const float invW = ( outPos.w > 1e-4f ) ? ( 1.0f / outPos.w ) : ( 1.0f / 1e-4f );
			v.x = outPos.x * invW;
			v.y = outPos.y * invW;
			transformedVerts[i] = v;
		}

		re.Draw2DGeometry( transformedVerts.data(), (int)transformedVerts.size(),
			geom->indexes.data(), (int)geom->indexes.size(),
			shader, 0.0f, 0.0f );
	}

	Rml::TextureHandle LoadTexture( Rml::Vector2i &dimensions, const Rml::String &source ) override
	{
		// A font atlas comes back this way rather than through a second kind of
		// texture handle: the font engine has a shader already and hands it
		// over as a name. One place makes a texture handle.
		if ( !Q_strncmp( source.c_str(), DF3_RML_FONT_PREFIX, (int)strlen( DF3_RML_FONT_PREFIX ) ) ) {
			const qhandle_t atlas = (qhandle_t)atoi( source.c_str() + strlen( DF3_RML_FONT_PREFIX ) );

			dimensions.x = 0;
			dimensions.y = 0;

			return atlas ? (Rml::TextureHandle)( atlas + 1 ) : 0;
		}

		const qhandle_t shader = re.RegisterShaderNoMip( source.c_str() );

		if ( !shader ) {
			return 0;
		}

		// The size matters for one thing and it is not layout: a sprite sheet.
		int width = 0, height = 0;

		if ( !re.GetShaderImageSize( shader, &width, &height ) ) {
			width = height = 0;
		}

		dimensions.x = width;
		dimensions.y = height;

		return (Rml::TextureHandle)( shader + 1 );
	}

	Rml::TextureHandle GenerateTexture( Rml::Span<const Rml::byte> source,
		Rml::Vector2i dimensions ) override
	{
		// Reuse a released slot of matching dimensions in-place via UpdateRawImage
		// so repeated GenerateTexture/ReleaseTexture cycles do not leak image handles.
		for ( size_t i = 0; i < genTextures.size(); ++i ) {
			GenTexSlot &slot = genTextures[i];
			if ( slot.free && slot.width == dimensions.x && slot.height == dimensions.y ) {
				if ( re.UpdateRawImage( slot.shader, source.data(), dimensions.x, dimensions.y ) ) {
					slot.free = false;
					return (Rml::TextureHandle)( slot.shader + 1 );
				}
			}
		}

		const char *name = va( "*rml%i", genSerial++ );
		const qhandle_t shader = re.CreateRawImage( name, source.data(),
			dimensions.x, dimensions.y );
		if ( !shader ) {
			return 0;
		}
		genTextures.push_back( GenTexSlot{ shader, dimensions.x, dimensions.y, false } );
		return (Rml::TextureHandle)( shader + 1 );
	}

	void ReleaseTexture( Rml::TextureHandle texture ) override
	{
		if ( !texture ) {
			return;
		}
		const qhandle_t shader = (qhandle_t)( texture - 1 );
		for ( size_t i = 0; i < genTextures.size(); ++i ) {
			if ( genTextures[i].shader == shader ) {
				genTextures[i].free = true;
				return;
			}
		}
	}

	void ResetGeneratedTextures( void )
	{
		genTextures.clear();
		genSerial = 0;
		rmlWhiteShader = 0;
	}

	void EnableScissorRegion( bool enable ) override
	{
		// A NEGATIVE x is how this renderer is told "no clipping". Four zeroes
		// is a rectangle of no width at the origin, which is a different
		// instruction entirely - everything after it would be clipped away -
		// and it was what this said until a list was asked to scroll.
		if ( !enable ) {
			re.Scissor( -1.0f, 0.0f, 0.0f, 0.0f );
		}
		scissorEnabled = enable;
	}

	void SetScissorRegion( Rml::Rectanglei region ) override
	{
		lastScissorRegion = region;
		if ( !scissorEnabled ) {
			return;
		}

		re.Scissor( (float)region.Left(), (float)region.Top(),
			(float)region.Width(), (float)region.Height() );
	}

	void BeginElementScissor( float x, float y, float w, float h )
	{
		savedScissorEnabled = scissorEnabled;
		savedScissorRegion = lastScissorRegion;
		re.Scissor( x, y, w, h );
	}

	void EndElementScissor( void )
	{
		if ( savedScissorEnabled ) {
			re.Scissor( (float)savedScissorRegion.Left(), (float)savedScissorRegion.Top(),
				(float)savedScissorRegion.Width(), (float)savedScissorRegion.Height() );
		} else {
			re.Scissor( -1.0f, 0.0f, 0.0f, 0.0f );
		}
		scissorEnabled = savedScissorEnabled;
		lastScissorRegion = savedScissorRegion;
	}

	void SetTransform( const Rml::Matrix4f *transform ) override
	{
		if ( transform ) {
			transformMatrix = *transform;
			transformEnabled = true;
		} else {
			transformEnabled = false;
		}
	}

private:
	struct GenTexSlot {
		qhandle_t	shader;
		int			width;
		int			height;
		bool		free;
	};
	bool						scissorEnabled = false;
	Rml::Rectanglei				lastScissorRegion;
	bool						savedScissorEnabled = false;
	Rml::Rectanglei				savedScissorRegion;
	bool						transformEnabled = false;
	Rml::Matrix4f				transformMatrix = Rml::Matrix4f::Identity();
	Rml::Vector<r2dVertex_t>	transformedVerts;
	Rml::Vector<GenTexSlot>		genTextures;
	int							genSerial = 0;
	qhandle_t					rmlWhiteShader = 0;
};

static Df3RmlRenderInterface rml_render;

Rml::RenderInterface *CL_RmlRenderInterface( void )
{
	return &rml_render;
}

void CL_RmlRenderReset( void )
{
	rml_render.ResetGeneratedTextures();
}

void CL_RmlMapBeginScissor( float x, float y, float w, float h )
{
	rml_render.BeginElementScissor( x, y, w, h );
}

void CL_RmlMapEndScissor( void )
{
	rml_render.EndElementScissor();
}

#endif // DF3_RMLUI
