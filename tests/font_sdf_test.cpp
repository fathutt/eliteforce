/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of DF3 Engine.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation -- version 2 only, not
"or any later version".

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// FMT-05: unit tests for .dffont (DFXF v1) header validation, loud version
// refusal, and verification of shipped assets/fonts/*.dffont files.

#include "../src/render/vulkan/dffont_format.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

int g_failures = 0;

#define CHECK(cond, msg) do { \
	if (!(cond)) { \
		std::fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
		++g_failures; \
	} \
} while (0)

std::vector<uint8_t> MakeValidFont( const std::vector<uint32_t> &cps ) {
	df3FontHeader_t hdr{};
	std::memcpy( hdr.magic, kDf3DffontMagic, 4 );
	hdr.version = kDf3DffontVersion;
	hdr.atlasWidth = 1024;
	hdr.atlasHeight = 512;
	hdr.pointSize = 16;
	hdr.lineHeight = 20;
	hdr.ascender = 14;
	hdr.descender = -4;
	hdr.range = kDf3DffontMsdfRange;
	hdr.glyphCount = static_cast<uint32_t>( cps.size() );

	std::vector<uint8_t> out( sizeof( hdr ) + cps.size() * sizeof( df3FontGlyph_t ) );
	std::memcpy( out.data(), &hdr, sizeof( hdr ) );
	for ( size_t i = 0; i < cps.size(); ++i ) {
		df3FontGlyph_t g{};
		g.codePoint = cps[i];
		g.w = 16;
		g.h = 16;
		g.gw = 8.0f;
		g.gh = 12.0f;
		g.advance = 9.0f;
		std::memcpy( out.data() + sizeof( hdr ) + i * sizeof( g ), &g, sizeof( g ) );
	}
	return out;
}

void TestSyntheticValidation() {
	const std::vector<uint8_t> good = MakeValidFont( { 32, 46, 65, 66 } );
	df3FontHeader_t hdr{};
	const df3FontGlyph_t *glyphs = nullptr;
	char err[192] = {};

	CHECK( DF3_ValidateDffont( good.data(), good.size(), &hdr, &glyphs, err, sizeof( err ) ),
		"valid synthetic .dffont must pass" );
	CHECK( hdr.glyphCount == 4 && glyphs != nullptr, "outputs populated" );

	// Truncated header
	CHECK( !DF3_ValidateDffont( good.data(), 10, nullptr, nullptr, err, sizeof( err ) ),
		"truncated header refused" );

	// Bad magic (legacy JKX0)
	{
		auto bad = good;
		std::memcpy( bad.data(), "JKX0", 4 );
		CHECK( !DF3_ValidateDffont( bad.data(), bad.size(), nullptr, nullptr, err, sizeof( err ) ),
			"legacy magic refused" );
		CHECK( std::strstr( err, "DFXF" ) != nullptr, "bad magic error names DFXF" );
	}

	// Unknown version (must name BOTH found and expected)
	{
		auto bad = good;
		const uint32_t v = 7u;
		std::memcpy( bad.data() + 4, &v, 4 );
		CHECK( !DF3_ValidateDffont( bad.data(), bad.size(), nullptr, nullptr, err, sizeof( err ) ),
			"unknown version refused" );
		CHECK( std::strstr( err, "version 7" ) != nullptr && std::strstr( err, "version 1" ) != nullptr,
			"bad version error names found version 7 and expected version 1" );
	}

	// Zero glyphs
	{
		auto bad = MakeValidFont( {} );
		CHECK( !DF3_ValidateDffont( bad.data(), bad.size(), nullptr, nullptr, err, sizeof( err ) ),
			"zero glyphs refused" );
	}

	// Size mismatch (truncated glyph payload)
	CHECK( !DF3_ValidateDffont( good.data(), good.size() - 4, nullptr, nullptr, err, sizeof( err ) ),
		"truncated glyph table refused" );

	// Wrong MSDF range
	{
		auto bad = good;
		const float badRange = 8.0f;
		std::memcpy( bad.data() + offsetof( df3FontHeader_t, range ), &badRange, sizeof( badRange ) );
		CHECK( !DF3_ValidateDffont( bad.data(), bad.size(), nullptr, nullptr, err, sizeof( err ) ),
			"wrong MSDF range refused" );
		CHECK( std::strstr( err, "8" ) != nullptr && std::strstr( err, "4" ) != nullptr,
			"range error names found and expected range" );
	}

	// Unsorted glyph code points
	{
		auto bad = MakeValidFont( { 32, 66, 65 } );
		CHECK( !DF3_ValidateDffont( bad.data(), bad.size(), nullptr, nullptr, err, sizeof( err ) ),
			"unsorted glyphs refused" );
	}
}

void TestShippedFonts( const char *fontsDir ) {
	const char *names[] = {
		"franklin_regular.dffont",
		"franklin_medium.dffont",
		"franklin_semibold.dffont",
		"franklin_bold.dffont",
	};
	for ( const char *name : names ) {
		const std::string path = std::string( fontsDir ) + "/" + name;
		std::FILE *fp = std::fopen( path.c_str(), "rb" );
		CHECK( fp != nullptr, ( "missing shipped font: " + path ).c_str() );
		if ( !fp ) continue;
		std::fseek( fp, 0, SEEK_END );
		const long sz = std::ftell( fp );
		std::fseek( fp, 0, SEEK_SET );
		std::vector<uint8_t> buf( sz > 0 ? static_cast<size_t>( sz ) : 0 );
		const size_t got = buf.empty() ? 0 : std::fread( buf.data(), 1, buf.size(), fp );
		std::fclose( fp );
		CHECK( got == buf.size() && !buf.empty(), "read shipped .dffont completely" );

		df3FontHeader_t hdr{};
		char err[192] = {};
		const bool ok = DF3_ValidateDffont( buf.data(), buf.size(), &hdr, nullptr, err, sizeof( err ) );
		if ( !ok ) {
			std::fprintf( stderr, "  %s error: %s\n", name, err );
		}
		CHECK( ok, "shipped .dffont validates cleanly" );
	}
}

} // namespace

int main( int argc, char **argv ) {
	TestSyntheticValidation();
	if ( argc > 1 ) {
		TestShippedFonts( argv[1] );
	}
	if ( g_failures > 0 ) {
		std::fprintf( stderr, "font_sdf_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "font_sdf_test: ok\n" );
	return 0;
}
