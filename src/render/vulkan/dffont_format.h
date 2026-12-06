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

#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

// Shared MSDF font format (.dffont, FMT-05).
//
// Byte-identical across DF1, DF2, and DF3 (magic "DFXF", version 1, 28-byte
// header + 32-byte glyphs sorted ascending by Unicode codePoint). No per-engine
// profile byte is carried because all three engines consume the same MSDF atlas
// layout. Unknown versions are refused loudly naming both found and expected.
constexpr char kDf3DffontMagic[4] = { 'D', 'F', 'X', 'F' };
constexpr uint32_t kDf3DffontVersion = 1u;
constexpr float kDf3DffontMsdfRange = 4.0f;

#pragma pack(push, 1)

typedef struct {
	char			magic[4];
	uint32_t		version;
	uint16_t		atlasWidth;
	uint16_t		atlasHeight;
	int16_t			pointSize;
	int16_t			lineHeight;
	int16_t			ascender;
	int16_t			descender;
	float			range;
	uint32_t		glyphCount;
} df3FontHeader_t;

typedef struct {
	uint32_t		codePoint;
	uint16_t		x, y, w, h;			// where in the atlas
	float			xoff, baseline;		// where against the pen
	float			gw, gh;				// and how big it is drawn
	float			advance;
} df3FontGlyph_t;

#pragma pack(pop)

static_assert( sizeof( df3FontHeader_t ) == 28, "df3FontHeader_t must be 28 bytes" );
static_assert( sizeof( df3FontGlyph_t ) == 32, "df3FontGlyph_t must be 32 bytes" );

inline bool DF3_ValidateDffont( const void *data, size_t size,
	df3FontHeader_t *outHeader,
	const df3FontGlyph_t **outGlyphs,
	char *errBuf, size_t errBufSize )
{
	if ( errBuf && errBufSize > 0 ) {
		errBuf[0] = '\0';
	}
	if ( !data || size < sizeof( df3FontHeader_t ) ) {
		if ( errBuf && errBufSize > 0 ) {
			std::snprintf( errBuf, errBufSize,
				"truncated .dffont (%zu bytes, header requires %zu)",
				size, sizeof( df3FontHeader_t ) );
		}
		return false;
	}

	df3FontHeader_t header;
	std::memcpy( &header, data, sizeof( header ) );

	if ( std::memcmp( header.magic, kDf3DffontMagic, 4 ) != 0 ) {
		if ( errBuf && errBufSize > 0 ) {
			auto printable = []( char c ) -> char {
				return ( c >= 32 && c < 127 ) ? c : '?';
			};
			std::snprintf( errBuf, errBufSize,
				"invalid magic '%c%c%c%c' (expected 'DFXF')",
				printable( header.magic[0] ), printable( header.magic[1] ),
				printable( header.magic[2] ), printable( header.magic[3] ) );
		}
		return false;
	}

	if ( header.version != kDf3DffontVersion ) {
		if ( errBuf && errBufSize > 0 ) {
			std::snprintf( errBuf, errBufSize,
				".dffont version %u does not match expected version %u",
				header.version, kDf3DffontVersion );
		}
		return false;
	}

	if ( header.glyphCount == 0 ) {
		if ( errBuf && errBufSize > 0 ) {
			std::snprintf( errBuf, errBufSize, ".dffont declares 0 glyphs" );
		}
		return false;
	}

	const size_t maxGlyphs = ( size - sizeof( df3FontHeader_t ) ) / sizeof( df3FontGlyph_t );
	const size_t expected = sizeof( df3FontHeader_t )
		+ static_cast<size_t>( header.glyphCount ) * sizeof( df3FontGlyph_t );
	if ( static_cast<size_t>( header.glyphCount ) > maxGlyphs || size != expected ) {
		if ( errBuf && errBufSize > 0 ) {
			std::snprintf( errBuf, errBufSize,
				"%zu bytes for %u glyphs, expected %zu",
				size, header.glyphCount, expected );
		}
		return false;
	}

	if ( header.atlasWidth == 0 || header.atlasHeight == 0 || header.pointSize <= 0 ) {
		if ( errBuf && errBufSize > 0 ) {
			std::snprintf( errBuf, errBufSize,
				"invalid metrics (atlas=%ux%u, pointSize=%d)",
				static_cast<unsigned>( header.atlasWidth ),
				static_cast<unsigned>( header.atlasHeight ),
				static_cast<int>( header.pointSize ) );
		}
		return false;
	}

	if ( std::isnan( header.range ) || std::fabs( header.range - kDf3DffontMsdfRange ) > 0.01f ) {
		if ( errBuf && errBufSize > 0 ) {
			std::snprintf( errBuf, errBufSize,
				"built with range %g, shader expects %g (regenerate with --range %g)",
				header.range, kDf3DffontMsdfRange, kDf3DffontMsdfRange );
		}
		return false;
	}

	const auto *bytes = static_cast<const uint8_t *>( data ) + sizeof( df3FontHeader_t );
	uint32_t prevCp = 0;
	for ( uint32_t i = 0; i < header.glyphCount; ++i ) {
		df3FontGlyph_t g;
		std::memcpy( &g, bytes + static_cast<size_t>( i ) * sizeof( df3FontGlyph_t ), sizeof( g ) );
		if ( i > 0 && g.codePoint <= prevCp ) {
			if ( errBuf && errBufSize > 0 ) {
				std::snprintf( errBuf, errBufSize,
					"glyph table not strictly sorted at index %u (U+%04X <= U+%04X)",
					i, g.codePoint, prevCp );
			}
			return false;
		}
		prevCp = g.codePoint;
	}

	if ( outHeader ) {
		*outHeader = header;
	}
	if ( outGlyphs ) {
		*outGlyphs = reinterpret_cast<const df3FontGlyph_t *>( bytes );
	}
	return true;
}
