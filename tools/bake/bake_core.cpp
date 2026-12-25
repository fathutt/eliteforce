/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/bake/bake_core.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>

namespace df3::bake {

namespace {

[[maybe_unused]] constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;

void WriteHalfLe( uint8_t *dst, float v )
{
	const uint16_t h = dfl::FloatToHalf( v );
	dst[0] = static_cast<uint8_t>( h & 0xFFu );
	dst[1] = static_cast<uint8_t>( ( h >> 8 ) & 0xFFu );
}

} // namespace

void EncodeLatLong( const float dir[3], uint8_t outLatLong[2] )
{
	const float len = std::sqrt( dir[0] * dir[0] + dir[1] * dir[1] + dir[2] * dir[2] );
	if ( len < 1e-6f )
	{
		outLatLong[0] = 0; // lng = 0 => +Z up
		outLatLong[1] = 0;
		return;
	}
	const float x = dir[0] / len;
	const float y = dir[1] / len;
	const float z = std::clamp( dir[2] / len, -1.0f, 1.0f );

	// Matches tr_light.cpp:
	//   normal[0] = cos(lat) * sin(lng)
	//   normal[1] = sin(lat) * sin(lng)
	//   normal[2] = cos(lng)
	//   latLong[0] = lng, latLong[1] = lat
	const float lngRad = std::acos( z ); // [0, pi]
	float latRad = std::atan2( y, x );   // [-pi, pi]
	if ( latRad < 0.0f )
		latRad += kTwoPi;

	const int lngByte = static_cast<int>( std::lround( lngRad * ( 256.0f / kTwoPi ) ) ) & 255;
	const int latByte = static_cast<int>( std::lround( latRad * ( 256.0f / kTwoPi ) ) ) & 255;
	outLatLong[0] = static_cast<uint8_t>( lngByte );
	outLatLong[1] = static_cast<uint8_t>( latByte );
}

void DecodeLatLong( const uint8_t latLong[2], float outDir[3] )
{
	const float lng = static_cast<float>( latLong[0] ) * ( kTwoPi / 256.0f );
	const float lat = static_cast<float>( latLong[1] ) * ( kTwoPi / 256.0f );
	const float sinLng = std::sin( lng );
	outDir[0] = std::cos( lat ) * sinLng;
	outDir[1] = std::sin( lat ) * sinLng;
	outDir[2] = std::cos( lng );
}

void PatternLightmapRgb( uint32_t pageIdx, uint32_t x, uint32_t y, uint32_t width, uint32_t height, float outRgb[3] )
{
	const float u = ( width > 0 ) ? ( static_cast<float>( x ) + 0.5f ) / static_cast<float>( width ) : 0.5f;
	const float v = ( height > 0 ) ? ( static_cast<float>( y ) + 0.5f ) / static_cast<float>( height ) : 0.5f;
	const float pagePhase = static_cast<float>( pageIdx % 7u ) * 0.17f;

	// Deterministic HDR checkerboard + smooth ramp deliberately exceeding 1.0 (up to ~4.0)
	// so any 8-bit quantization or [0..1] clamp in the engine receiver fails data verification.
	const bool checker = ( ( ( x / 8u ) + ( y / 8u ) + pageIdx ) & 1u ) != 0u;
	const float hdrBoost = checker ? 2.75f : 0.45f;

	outRgb[0] = 0.125f + u * hdrBoost + pagePhase * 0.5f;
	outRgb[1] = 0.250f + v * hdrBoost;
	outRgb[2] = 0.0625f + ( 1.0f - 0.5f * ( u + v ) ) * hdrBoost + ( checker ? 0.5f : 0.0f );
}

void PatternDeluxeDir( uint32_t pageIdx, uint32_t x, uint32_t y, uint32_t width, uint32_t height, float outDir[3] )
{
	const float u = ( width > 0 ) ? ( static_cast<float>( x ) + 0.5f ) / static_cast<float>( width ) : 0.5f;
	const float v = ( height > 0 ) ? ( static_cast<float>( y ) + 0.5f ) / static_cast<float>( height ) : 0.5f;
	const float dx = ( u - 0.5f ) * 1.2f + ( ( pageIdx & 1u ) ? 0.15f : -0.15f );
	const float dy = ( v - 0.5f ) * 1.2f;
	const float dz = 1.0f;
	const float inv = 1.0f / std::sqrt( dx * dx + dy * dy + dz * dz );
	outDir[0] = dx * inv;
	outDir[1] = dy * inv;
	outDir[2] = dz * inv;
}

void PatternGridCell( uint32_t gx, uint32_t gy, uint32_t gz, const uint32_t bounds[3], dfl::LightGridCell &outCell )
{
	const float fx = ( bounds[0] > 1 ) ? static_cast<float>( gx ) / static_cast<float>( bounds[0] - 1 ) : 0.5f;
	const float fy = ( bounds[1] > 1 ) ? static_cast<float>( gy ) / static_cast<float>( bounds[1] - 1 ) : 0.5f;
	const float fz = ( bounds[2] > 1 ) ? static_cast<float>( gz ) / static_cast<float>( bounds[2] - 1 ) : 0.5f;

	// Populate all 4 styles (0..3) with distinct HDR linear values (> 1.0) so
	// both multi-style accumulation and unclipped HDR lightgrid sampling are exercised.
	for ( int s = 0; s < 4; ++s )
	{
		outCell.styles[s] = static_cast<uint8_t>( s );
		const float styleScale = ( s == 0 ) ? 1.0f : ( 0.25f * static_cast<float>( s ) );
		outCell.ambient[s][0] = ( 0.40f + 1.80f * fx ) * styleScale;
		outCell.ambient[s][1] = ( 0.30f + 1.50f * fy ) * styleScale;
		outCell.ambient[s][2] = ( 0.20f + 1.20f * fz ) * styleScale;

		outCell.direct[s][0] = ( 0.80f + 3.60f * fx ) * styleScale;
		outCell.direct[s][1] = ( 0.60f + 2.80f * fy ) * styleScale;
		outCell.direct[s][2] = ( 0.50f + 2.20f * fz ) * styleScale;
	}

	const float dir[3] = { ( fx - 0.5f ) * 1.4f, ( fy - 0.5f ) * 1.4f, 0.85f + 0.3f * fz };
	EncodeLatLong( dir, outCell.latLong );
}

bool BakePattern( const BakeScene &scene, const BakeOptions &opts, dfl::LightFile &outLight, BakeStats &outStats,
				  std::string &outError )
{
	const auto t0 = std::chrono::steady_clock::now();
	outStats = BakeStats{};
	outError.clear();

	const int scale = std::clamp( opts.pageScale, 1, 8 );
	if ( scene.pages.empty() && !opts.bakeGrid )
	{
		outError = "BakePattern: scene has no lightmap pages and lightgrid is disabled";
		return false;
	}

	outLight = dfl::LightFile{};
	outLight.bakerVersion = 1;
	outLight.geometryHash = scene.geometryHash;
	outLight.lightmapFormat = dfl::LightmapFormat::Rgba16fLinear;
	outLight.hasDeluxe = opts.bakeDeluxe;
	outLight.pages.resize( scene.pages.size() );

	outStats.triangles = static_cast<uint32_t>( scene.triangles.size() );
	outStats.pages = static_cast<uint32_t>( scene.pages.size() );

	for ( size_t p = 0; p < scene.pages.size(); ++p )
	{
		const uint32_t w = std::max<uint32_t>( 1u, scene.pages[p].width * static_cast<uint32_t>( scale ) );
		const uint32_t h = std::max<uint32_t>( 1u, scene.pages[p].height * static_cast<uint32_t>( scale ) );
		if ( w > 8192u || h > 8192u )
		{
			outError = "BakePattern: scaled lightmap page exceeds 8192";
			return false;
		}

		auto &dst = outLight.pages[p];
		dst.width = w;
		dst.height = h;
		const size_t texels = static_cast<size_t>( w ) * h;
		dst.pixels.resize( texels * 8u );
		if ( opts.bakeDeluxe )
			dst.deluxe.resize( texels * 8u );

		for ( uint32_t y = 0; y < h; ++y )
		{
			for ( uint32_t x = 0; x < w; ++x )
			{
				const size_t idx = ( static_cast<size_t>( y ) * w + x ) * 8u;
				float rgb[3];
				PatternLightmapRgb( static_cast<uint32_t>( p ), x, y, w, h, rgb );
				WriteHalfLe( &dst.pixels[idx + 0], rgb[0] );
				WriteHalfLe( &dst.pixels[idx + 2], rgb[1] );
				WriteHalfLe( &dst.pixels[idx + 4], rgb[2] );
				WriteHalfLe( &dst.pixels[idx + 6], 1.0f );

				outStats.peakLightmap = std::max( outStats.peakLightmap, std::max( rgb[0], std::max( rgb[1], rgb[2] ) ) );

				if ( opts.bakeDeluxe )
				{
					float dir[3];
					PatternDeluxeDir( static_cast<uint32_t>( p ), x, y, w, h, dir );
					WriteHalfLe( &dst.deluxe[idx + 0], dir[0] * 0.5f + 0.5f );
					WriteHalfLe( &dst.deluxe[idx + 2], dir[1] * 0.5f + 0.5f );
					WriteHalfLe( &dst.deluxe[idx + 4], dir[2] * 0.5f + 0.5f );
					WriteHalfLe( &dst.deluxe[idx + 6], 1.0f );
				}
			}
		}
		outStats.interiorTexels += texels;
	}

	if ( opts.bakeGrid && scene.grid.enabled &&
		 scene.grid.bounds[0] > 0 && scene.grid.bounds[1] > 0 && scene.grid.bounds[2] > 0 )
	{
		const uint64_t totalCells =
			static_cast<uint64_t>( scene.grid.bounds[0] ) * scene.grid.bounds[1] * scene.grid.bounds[2];
		if ( totalCells > 16777216ull )
		{
			outError = "BakePattern: lightgrid exceeds 16M cells";
			return false;
		}

		outLight.hasGrid = true;
		outLight.grid.format = dfl::LightGridFormat::F16Hdr;
		std::memcpy( outLight.grid.origin, scene.grid.origin, sizeof( scene.grid.origin ) );
		std::memcpy( outLight.grid.cellSize, scene.grid.cellSize, sizeof( scene.grid.cellSize ) );
		std::memcpy( outLight.grid.bounds, scene.grid.bounds, sizeof( scene.grid.bounds ) );

		// Pattern mode uses a compact deterministic palette (up to 4096 distinct cells or exact grid if smaller)
		// so huge maps still run in milliseconds while every corner carries exact analytical HDR values.
		outLight.grid.palette.clear();
		outLight.grid.indices.resize( static_cast<size_t>( totalCells ) );
		const bool exactPalette = ( totalCells <= 262144ull );
		if ( exactPalette )
		{
			outLight.grid.palette.resize( static_cast<size_t>( totalCells ) );
			size_t n = 0;
			for ( uint32_t gz = 0; gz < scene.grid.bounds[2]; ++gz )
			{
				for ( uint32_t gy = 0; gy < scene.grid.bounds[1]; ++gy )
				{
					for ( uint32_t gx = 0; gx < scene.grid.bounds[0]; ++gx, ++n )
					{
						dfl::LightGridCell cell{};
						PatternGridCell( gx, gy, gz, scene.grid.bounds, cell );
						outLight.grid.palette[n] = cell;
						outLight.grid.indices[n] = static_cast<uint32_t>( n );
						for ( int c = 0; c < 3; ++c )
						{
							outStats.peakGrid = std::max( outStats.peakGrid, cell.ambient[0][c] );
							outStats.peakGrid = std::max( outStats.peakGrid, cell.direct[0][c] );
						}
					}
				}
			}
		}
		else
		{
			// Quantized 16x16x16 palette (4096 entries) for giant maps in fast pattern mode.
			constexpr uint32_t kQ = 16u;
			const uint32_t qBounds[3] = { kQ, kQ, kQ };
			outLight.grid.palette.resize( kQ * kQ * kQ );
			for ( uint32_t qz = 0; qz < kQ; ++qz )
				for ( uint32_t qy = 0; qy < kQ; ++qy )
					for ( uint32_t qx = 0; qx < kQ; ++qx )
					{
						const size_t pid = ( static_cast<size_t>( qz ) * kQ + qy ) * kQ + qx;
						PatternGridCell( qx, qy, qz, qBounds, outLight.grid.palette[pid] );
						for ( int c = 0; c < 3; ++c )
						{
							outStats.peakGrid = std::max( outStats.peakGrid, outLight.grid.palette[pid].ambient[0][c] );
							outStats.peakGrid = std::max( outStats.peakGrid, outLight.grid.palette[pid].direct[0][c] );
						}
					}
			size_t n = 0;
			for ( uint32_t gz = 0; gz < scene.grid.bounds[2]; ++gz )
			{
				const uint32_t qz = std::min<uint32_t>( kQ - 1u, ( gz * kQ ) / scene.grid.bounds[2] );
				for ( uint32_t gy = 0; gy < scene.grid.bounds[1]; ++gy )
				{
					const uint32_t qy = std::min<uint32_t>( kQ - 1u, ( gy * kQ ) / scene.grid.bounds[1] );
					for ( uint32_t gx = 0; gx < scene.grid.bounds[0]; ++gx, ++n )
					{
						const uint32_t qx = std::min<uint32_t>( kQ - 1u, ( gx * kQ ) / scene.grid.bounds[0] );
						outLight.grid.indices[n] = ( qz * kQ + qy ) * kQ + qx;
					}
				}
			}
		}

		outStats.gridCells = static_cast<uint32_t>( totalCells );
		outStats.gridPalette = static_cast<uint32_t>( outLight.grid.palette.size() );
	}

	const auto t1 = std::chrono::steady_clock::now();
	outStats.elapsedMs = std::chrono::duration<double, std::milli>( t1 - t0 ).count();
	return true;
}

} // namespace df3::bake
