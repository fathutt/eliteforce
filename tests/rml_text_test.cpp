/*
===========================================================================
Copyright (C) 2026 the DF3 contributors

This file is part of the DF3 source code.

DF3 is free software; you can redistribute it and/or modify it under the terms
of the GNU General Public License version 2 as published by the Free Software
Foundation.
===========================================================================
*/

#include "../src/ui/rml/rml_text.h"
#include "../src/ui/rml/rml_geom_guard.h"

#ifdef DF3_RMLUI
#include <RmlUi/Core.h>
#endif

#include <cstdio>
#include <cstring>
#include <string>

static int failures = 0;

static void check( const char *name, bool cond )
{
	if ( !cond ) {
		std::printf( "FAIL: %s\n", name );
		failures++;
	}
}

int main()
{
	std::printf( "rml_text_test\n" );

	// Escape tests.
	check( "escape_null", df3::rml_escape( nullptr ).empty() );
	check( "escape_plain", df3::rml_escape( "Yavin Temple 2" ) == "Yavin Temple 2" );
	check( "escape_markup",
		df3::rml_escape( "<script>a & \"b\" 'c'</script>" ) ==
			"&lt;script&gt;a &amp; &quot;b&quot; &#39;c&#39;&lt;/script&gt;" );
	check( "escape_key_lt_gt",
		df3::rml_escape( "< / >" ) == "&lt; / &gt;" );

	std::string acc = "pre:";
	df3::rml_escape_append( "1<2&3>0", acc );
	check( "escape_append", acc == "pre:1&lt;2&amp;3&gt;0" );

	// Extension stripping bounds tests (MAX_QPATH == 64).
	char base[64];
	std::memset( base, 'Z', sizeof( base ) );
	check( "strip_normal", df3::rml_strip_ext_fits( "quick.sav", 4, base, sizeof( base ) ) );
	check( "strip_normal_val", std::strcmp( base, "quick" ) == 0 );

	// Exact fit: 63-char stem + ".sav" (67 chars total) fits in char[64].
	std::string exact63( 63, 'x' );
	exact63 += ".sav";
	check( "strip_exact_63_ok", df3::rml_strip_ext_fits( exact63.c_str(), 4, base, sizeof( base ) ) );
	check( "strip_exact_63_len", std::strlen( base ) == 63 );

	// Off-by-one overflow: 64-char stem + ".sav" (68 chars total) must be rejected without OOB.
	std::string over64( 64, 'a' );
	over64 += ".sav";
	check( "strip_over_64_rejected", !df3::rml_strip_ext_fits( over64.c_str(), 4, base, sizeof( base ) ) );
	check( "strip_over_64_cleared", base[0] == '\0' );

	// 70-char stem + ".sav" (exact FND-25 reproducer).
	std::string over70( 70, 'a' );
	over70 += ".sav";
	check( "strip_over_70_rejected", !df3::rml_strip_ext_fits( over70.c_str(), 4, base, sizeof( base ) ) );
	check( "strip_over_70_cleared", base[0] == '\0' );

	// Short/degenerate names.
	check( "strip_too_short_4", !df3::rml_strip_ext_fits( ".sav", 4, base, sizeof( base ) ) );
	check( "strip_too_short_2", !df3::rml_strip_ext_fits( "ab", 4, base, sizeof( base ) ) );
	check( "strip_null_name", !df3::rml_strip_ext_fits( nullptr, 4, base, sizeof( base ) ) );

	// FND-94: 16-bit vertex/index bounds guard in CompileGeometry.
	const int validIdx[3] = { 0, 1, 2 };
	check( "geom_valid_tri", df3::rml_validate_geometry( 3, validIdx, 3 ) );
	check( "geom_empty", df3::rml_validate_geometry( 0, nullptr, 0 ) );
	check( "geom_max_16bit_ok", df3::rml_validate_geometry( 0xFFFFu, validIdx, 3 ) );
	check( "geom_over_16bit_rejected", !df3::rml_validate_geometry( 0x10000u, validIdx, 3 ) );
	const int negIdx[3] = { 0, -1, 2 };
	check( "geom_negative_idx_rejected", !df3::rml_validate_geometry( 3, negIdx, 3 ) );
	const int oobIdx[3] = { 0, 1, 3 };
	check( "geom_oob_idx_rejected", !df3::rml_validate_geometry( 3, oobIdx, 3 ) );
	check( "geom_null_idx_nonzero_rejected", !df3::rml_validate_geometry( 3, nullptr, 3 ) );

#ifdef DF3_RMLUI
	// BEN-35: RemoveContext before Rml::Shutdown must leave zero leaked objects under ASan/LSan.
	{
		class NullSys : public Rml::SystemInterface {
		public:
			double GetElapsedTime() override { return 0.0; }
		};
		class NullRender : public Rml::RenderInterface {
		public:
			Rml::CompiledGeometryHandle CompileGeometry( Rml::Span<const Rml::Vertex>, Rml::Span<const int> ) override { return 0; }
			void RenderGeometry( Rml::CompiledGeometryHandle, Rml::Vector2f, Rml::TextureHandle ) override {}
			void ReleaseGeometry( Rml::CompiledGeometryHandle ) override {}
			Rml::TextureHandle LoadTexture( Rml::Vector2i &, const Rml::String & ) override { return 0; }
			Rml::TextureHandle GenerateTexture( Rml::Span<const Rml::byte>, Rml::Vector2i ) override { return 0; }
			void ReleaseTexture( Rml::TextureHandle ) override {}
			void EnableScissorRegion( bool ) override {}
			void SetScissorRegion( Rml::Rectanglei ) override {}
		};
		class NullFont : public Rml::FontEngineInterface {
		public:
			Rml::FontMetrics metrics{};
			Rml::FontFaceHandle GetFontFaceHandle( const Rml::String &, Rml::Style::FontStyle, Rml::Style::FontWeight, int ) override { return 1; }
			const Rml::FontMetrics &GetFontMetrics( Rml::FontFaceHandle ) override { return metrics; }
			int GetStringWidth( Rml::FontFaceHandle, Rml::StringView, const Rml::TextShapingContext &, Rml::Character ) override { return 0; }
			int GenerateString( Rml::RenderManager &, Rml::FontFaceHandle, Rml::FontEffectsHandle, Rml::StringView, Rml::Vector2f, Rml::ColourbPremultiplied, float, const Rml::TextShapingContext &, Rml::TexturedMeshList & ) override { return 0; }
		};
		static NullSys sys;
		static NullRender ren;
		static NullFont font;
		Rml::SetSystemInterface( &sys );
		Rml::SetRenderInterface( &ren );
		Rml::SetFontEngineInterface( &font );
		const bool inited = Rml::Initialise();
		check( "rml_init_ok", inited );
		if ( inited ) {
			Rml::Context *ctx = Rml::CreateContext( "df3_test_ctx", Rml::Vector2i( 640, 480 ) );
			check( "rml_ctx_created", ctx != nullptr );
			if ( ctx ) {
				check( "rml_ctx_removed", Rml::RemoveContext( ctx->GetName() ) );
			}
			Rml::Shutdown();
		}
	}
#endif

	if ( failures != 0 ) {
		std::printf( "FAILED: %d check(s)\n", failures );
		return 1;
	}
	std::printf( "PASS\n" );
	return 0;
}
