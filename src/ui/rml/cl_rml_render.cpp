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

		// Handle zero is "no texture", and the renderer's white image is what
		// an untextured quad is drawn with everywhere else in this engine.
		const qhandle_t shader = texture ? (qhandle_t)( texture - 1 ) : cls.whiteShader;

		re.Draw2DGeometry( geom->verts.data(), (int)geom->verts.size(),
			geom->indexes.data(), (int)geom->indexes.size(),
			shader, translation.x, translation.y );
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
		// RmlUi turns "the icon is the 32 by 32 square at 64,0" into texture
		// coordinates by dividing by this, and a zero here does not draw small,
		// it draws nothing at all.
		//
		// A shader with no image - the white one, a sky, anything generated -
		// reports nothing, and that is the honest answer rather than a guess:
		// a document that sizes its own boxes in CSS never asks.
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
		// A name, because the renderer keys images by one and two textures with
		// the same name are one texture. The counter is what keeps them apart;
		// it is not a leak counter, but it would make a good one - see UI-16.
		static int serial = 0;
		const char *name = va( "*rml%i", serial++ );

		const qhandle_t shader = re.CreateRawImage( name, source.data(),
			dimensions.x, dimensions.y );

		return shader ? (Rml::TextureHandle)( shader + 1 ) : 0;
	}

	void ReleaseTexture( Rml::TextureHandle ) override
	{
		// Nothing, and the reason is worth writing down rather than leaving as
		// an empty body: images in this renderer live in tr.images until a map
		// change or shutdown drops the lot. There is no single-image free, and
		// inventing one that unhooks an image the shader still points at is a
		// dangling texture rather than a saving. UI-16.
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
		if ( !scissorEnabled ) {
			return;
		}

		re.Scissor( (float)region.Left(), (float)region.Top(),
			(float)region.Width(), (float)region.Height() );
	}

private:
	bool scissorEnabled = false;
};

static Df3RmlRenderInterface rml_render;

Rml::RenderInterface *CL_RmlRenderInterface( void )
{
	return &rml_render;
}

#endif // DF3_RMLUI
