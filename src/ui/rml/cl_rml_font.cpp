/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

// RmlUi's font engine, on top of this engine's distance-field fonts.
//
// The point of this file is that RmlUi does NOT get its own font machinery.
// The library's default engine is FreeType with a raster atlas per point size;
// ours is one distance-field atlas that serves every size, it is already built
// and already drawn by the rest of the interface, and having two would mean two
// answers to "how wide is this string" - which is the one question a layout
// engine cannot afford two answers to.
//
// That is also why RMLUI_FONT_ENGINE is none in the build: with this here,
// FreeType has nothing left to do and is not linked at all.

#ifdef DF3_RMLUI
#include <RmlUi/Core.h>
#include <RmlUi/Core/FontEffect.h>
#include <RmlUi/Core/FontEngineInterface.h>
#endif

#include "client/client.h"
#include "cl_rml.h"

#ifdef DF3_RMLUI

// A face is a font handle and a size, and the handle RmlUi carries is both of
// them packed into one word. RmlUi never looks inside it.
static Rml::FontFaceHandle Df3PackFace( int font, int size )
{
	return (Rml::FontFaceHandle)( ( (uintptr_t)( font & 0xFFFF ) << 16 ) | (uintptr_t)( size & 0xFFFF ) );
}

static int Df3FaceFont( Rml::FontFaceHandle handle ) { return (int)( ( (uintptr_t)handle >> 16 ) & 0xFFFF ); }
static int Df3FaceSize( Rml::FontFaceHandle handle ) { return (int)( (uintptr_t)handle & 0xFFFF ); }

// The scale a size in points asks for, given the size the atlas reports.
//
// A distance field has no native size, but the metrics that came with it were
// written at one, and every number this file hands back has to be in the units
// RmlUi asked for rather than in the ones the file happens to store.
static float Df3FaceScale( int font, int size )
{
	const int native = re.Font_HeightPixels( font, 1.0f );

	if ( native <= 0 ) {
		return 1.0f;
	}
	return (float)size / (float)native;
}

class Df3RmlFontEngine : public Rml::FontEngineInterface
{
public:
	bool LoadFontFace( const Rml::String &file_name, int /*face_index*/, bool fallback,
		Rml::Style::FontWeight weight ) override
	{
		return Register( FamilyOf( file_name ), file_name, fallback, weight );
	}

	bool LoadFontFace( Rml::Span<const Rml::byte>, int, const Rml::String &family,
		Rml::Style::FontStyle, Rml::Style::FontWeight weight, bool fallback ) override
	{
		// From memory, which is how the debugger plugin loads its own face.
		// There is nothing here that can rasterise a font file, so the family
		// name is treated as the name of one of ours and the bytes ignored -
		// and if there is no such font of ours, this fails honestly rather than
		// registering a face that draws nothing.
		return Register( family, family, fallback, weight );
	}

	Rml::FontFaceHandle GetFontFaceHandle( const Rml::String &family, Rml::Style::FontStyle,
		Rml::Style::FontWeight weight, int size ) override
	{
		const int font = Find( family, weight );

		if ( !font ) {
			return 0;
		}
		return Df3PackFace( font, size );
	}

	Rml::FontEffectsHandle PrepareFontEffects( Rml::FontFaceHandle,
		const Rml::FontEffectList &font_effects ) override
	{
		if ( font_effects.empty() ) {
			return 0;
		}
		EffectSet set;
		Rml::FontGlyph dummy;
		dummy.color_format = Rml::ColorFormat::A8;
		for ( const Rml::SharedPtr<const Rml::FontEffect> &effect : font_effects ) {
			if ( !effect || effect->HasUniqueTexture() ) {
				continue;
			}
			Rml::Vector2i origin( 0, 0 );
			Rml::Vector2i dims( 0, 0 );
			if ( !effect->GetGlyphMetrics( origin, dims, dummy ) ) {
				continue;
			}
			EffectLayer layer;
			layer.offset = Rml::Vector2f( (float)origin.x, (float)origin.y );
			layer.colour = effect->GetColour();
			layer.layer = effect->GetLayer();
			set.layers.push_back( layer );
		}
		if ( set.layers.empty() ) {
			return 0;
		}
		for ( size_t i = 0; i < effectSets.size(); ++i ) {
			if ( effectSets[i] == set ) {
				return (Rml::FontEffectsHandle)( i + 1 );
			}
		}
		effectSets.push_back( std::move( set ) );
		return (Rml::FontEffectsHandle)effectSets.size();
	}

	const Rml::FontMetrics &GetFontMetrics( Rml::FontFaceHandle handle ) override
	{
		const int font = Df3FaceFont( handle );
		const int size = Df3FaceSize( handle );
		const float scale = Df3FaceScale( font, size );

		fontMetrics_t m;
		re.Font_Metrics( font, scale, &m );

		metrics.size = size;
		metrics.ascent = m.ascender;
		metrics.descent = m.descender;
		metrics.line_spacing = m.lineHeight;

		// Neither an x-height nor an underline is in the atlas header, and both
		// are asked for. Half the ascender is the usual stand-in for the first
		// and RmlUi uses it only to place the "ex" unit and vertical-align
		// middle; the underline numbers are only read when a document asks for
		// one. Guessed rather than measured, and said so here rather than
		// looking like a value that came out of the font.
		metrics.x_height = m.ascender * 0.5f;
		metrics.underline_position = m.descender * 0.5f;
		metrics.underline_thickness = ( (float)size / 16.0f ) + 0.5f;

		return metrics;
	}

	int GetStringWidth( Rml::FontFaceHandle handle, Rml::StringView string,
		const Rml::TextShapingContext &, Rml::Character ) override
	{
		const int font = Df3FaceFont( handle );
		const float scale = Df3FaceScale( font, Df3FaceSize( handle ) );

		const Rml::String text( string.begin(), string.end() );

		return re.Font_StrLenPixels( text.c_str(), font, scale );
	}

	int GenerateString( Rml::RenderManager &render_manager, Rml::FontFaceHandle handle,
		Rml::FontEffectsHandle effects_handle, Rml::StringView string, Rml::Vector2f position,
		Rml::ColourbPremultiplied colour, float opacity,
		const Rml::TextShapingContext &, Rml::TexturedMeshList &mesh_list ) override
	{
		const int font = Df3FaceFont( handle );
		const float scale = Df3FaceScale( font, Df3FaceSize( handle ) );
		const Rml::String text( string.begin(), string.end() );

		qhandle_t atlas = 0;
		const int needed = re.Font_GlyphQuads( font, scale, text.c_str(), nullptr, 0, &atlas );

		if ( needed <= 0 || !atlas ) {
			return re.Font_StrLenPixels( text.c_str(), font, scale );
		}

		Rml::Vector<fontGlyphQuad_t> quads( (size_t)needed );
		re.Font_GlyphQuads( font, scale, text.c_str(), quads.data(), needed, &atlas );

		const EffectSet *effects = nullptr;
		if ( effects_handle > 0 && (size_t)effects_handle <= effectSets.size() ) {
			effects = &effectSets[(size_t)effects_handle - 1];
		}

		const size_t passes = 1 + ( effects ? effects->layers.size() : 0 );

		mesh_list.push_back( Rml::TexturedMesh() );
		Rml::TexturedMesh &out = mesh_list.back();

		// The atlas as a texture RmlUi can hold. It goes back out through our
		// own LoadTexture, which recognises the name and hands the shader
		// straight back - so the font atlas and an image in a document take the
		// same road and there is one place where a texture handle is made.
		out.texture = render_manager.LoadTexture( Rml::String( DF3_RML_FONT_PREFIX ) + Rml::ToString( (int)atlas ) );

		out.mesh.vertices.reserve( (size_t)needed * 4 * passes );
		out.mesh.indices.reserve( (size_t)needed * 6 * passes );

		auto emitPass = [&]( Rml::Vector2f offset, Rml::ColourbPremultiplied col ) {
			for ( int i = 0; i < needed; i++ ) {
				const fontGlyphQuad_t &q = quads[i];
				const int base = (int)out.mesh.vertices.size();

				const float x0 = position.x + offset.x + q.x0;
				const float y0 = position.y + offset.y + q.y0;
				const float x1 = position.x + offset.x + q.x1;
				const float y1 = position.y + offset.y + q.y1;

				Rml::Vertex v[4];
				v[0].position = Rml::Vector2f( x0, y0 ); v[0].tex_coord = Rml::Vector2f( q.s0, q.t0 );
				v[1].position = Rml::Vector2f( x1, y0 ); v[1].tex_coord = Rml::Vector2f( q.s1, q.t0 );
				v[2].position = Rml::Vector2f( x1, y1 ); v[2].tex_coord = Rml::Vector2f( q.s1, q.t1 );
				v[3].position = Rml::Vector2f( x0, y1 ); v[3].tex_coord = Rml::Vector2f( q.s0, q.t1 );

				for ( int k = 0; k < 4; k++ ) {
					v[k].colour = col;
					out.mesh.vertices.push_back( v[k] );
				}

				out.mesh.indices.push_back( base + 0 );
				out.mesh.indices.push_back( base + 1 );
				out.mesh.indices.push_back( base + 2 );
				out.mesh.indices.push_back( base + 0 );
				out.mesh.indices.push_back( base + 2 );
				out.mesh.indices.push_back( base + 3 );
			}
		};

		if ( effects ) {
			for ( const EffectLayer &el : effects->layers ) {
				if ( el.layer == Rml::FontEffect::Layer::Back ) {
					emitPass( el.offset, el.colour.ToPremultiplied( opacity ) );
				}
			}
		}

		emitPass( Rml::Vector2f( 0.0f, 0.0f ), colour );

		if ( effects ) {
			for ( const EffectLayer &el : effects->layers ) {
				if ( el.layer == Rml::FontEffect::Layer::Front ) {
					emitPass( el.offset, el.colour.ToPremultiplied( opacity ) );
				}
			}
		}

		return re.Font_StrLenPixels( text.c_str(), font, scale );
	}

	int GetVersion( Rml::FontFaceHandle ) override
	{
		// One atlas, generated offline, never rebuilt while the game runs. A
		// version that never changes is the honest answer and it stops RmlUi
		// regenerating every string's geometry once a frame.
		return 1;
	}

	void ReleaseFontResources() override
	{
		faces.clear();
		effectSets.clear();
		fallbackFont = 0;
	}

private:
	struct EffectLayer {
		Rml::Vector2f			offset = Rml::Vector2f( 0.0f, 0.0f );
		Rml::Colourb			colour = Rml::Colourb( 0, 0, 0, 255 );
		Rml::FontEffect::Layer	layer = Rml::FontEffect::Layer::Back;

		bool operator==( const EffectLayer &rhs ) const {
			return offset == rhs.offset && colour == rhs.colour && layer == rhs.layer;
		}
	};

	struct EffectSet {
		Rml::Vector<EffectLayer> layers;

		bool operator==( const EffectSet &rhs ) const {
			return layers == rhs.layers;
		}
	};

	struct Face {
		Rml::String				family;
		int						font = 0;
		Rml::Style::FontWeight	weight = Rml::Style::FontWeight::Normal;
	};

	static Rml::String FamilyOf( const Rml::String &file_name )
	{
		// "fonts/franklin_medium.dffont" and "franklin_medium" are the same face. RE_RegisterFont
		// takes the bare name and finds the files itself.
		size_t slash = file_name.find_last_of( "/\\" );
		size_t start = ( slash == Rml::String::npos ) ? 0 : slash + 1;
		size_t dot = file_name.find_last_of( '.' );

		if ( dot == Rml::String::npos || dot < start ) {
			dot = file_name.size();
		}
		return file_name.substr( start, dot - start );
	}

	bool Register( const Rml::String &family, const Rml::String &name, bool fallback,
		Rml::Style::FontWeight weight )
	{
		const int font = re.RegisterFont( FamilyOf( name ).c_str() );

		if ( !font ) {
			return false;
		}

		bool updated = false;
		for ( Face &existing : faces ) {
			if ( existing.family == family && existing.weight == weight ) {
				existing.font = font;
				updated = true;
				break;
			}
		}
		if ( !updated ) {
			Face face;
			face.family = family;
			face.font = font;
			face.weight = weight;
			faces.push_back( face );
		}

		if ( fallback ) {
			fallbackFont = font;
		}
		return true;
	}

	int Find( const Rml::String &family, Rml::Style::FontWeight weight ) const
	{
		int anyWeight = 0;

		for ( const Face &face : faces ) {
			if ( face.family != family ) {
				continue;
			}
			if ( face.weight == weight ) {
				return face.font;
			}
			anyWeight = face.font;
		}

		// The right family in the wrong weight beats the fallback, and the
		// fallback beats nothing. A face that returns zero here makes RmlUi
		// drop the text entirely, which reads as a styling problem.
		if ( anyWeight ) {
			return anyWeight;
		}
		return fallbackFont;
	}

	Rml::Vector<Face>		faces;
	Rml::Vector<EffectSet>	effectSets;
	int						fallbackFont = 0;
	Rml::FontMetrics		metrics = {};
};

static Df3RmlFontEngine rml_font;

Rml::FontEngineInterface *CL_RmlFontEngine( void )
{
	return &rml_font;
}

#endif // DF3_RMLUI
