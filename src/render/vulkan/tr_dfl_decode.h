/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "../../asset/dfl.h"

namespace df3::dfl_runtime {

// Runtime HDR lightgrid cell (PBR-48): stores unclipped scene-linear HDR
// radiance per style (1.0 == legacy byte 255).
struct HdrGridCell {
	float ambientLight[4][3] = {};
	float directLight[4][3] = {};
	uint8_t styles[4] = { 255, 255, 255, 255 };
	uint8_t latLong[2] = { 0, 0 };
};

namespace detail {

constexpr float kTwoPi = 6.28318530717958647692f;
constexpr uint16_t kHalfZero = 0x0000u;
constexpr uint16_t kHalfHalf = 0x3800u; // 0.5f
constexpr uint16_t kHalfOne = 0x3C00u;  // 1.0f

inline uint16_t ReadU16Le( const uint8_t *p )
{
	return static_cast<uint16_t>( p[0] ) | ( static_cast<uint16_t>( p[1] ) << 8 );
}

inline void WriteU16Le( uint8_t *p, uint16_t v )
{
	p[0] = static_cast<uint8_t>( v & 0xFFu );
	p[1] = static_cast<uint8_t>( ( v >> 8 ) & 0xFFu );
}

inline float SanitizeNonNegative( float v )
{
	return ( std::isfinite( v ) && v > 0.0f ) ? v : 0.0f;
}

} // namespace detail

// Decode a .dfl lightmap page into GPU upload bytes:
//   - useHdrFloat16 == true  -> 8 B/pixel (VK_FORMAT_R16G16B16A16_SFLOAT), unclipped HDR
//   - useHdrFloat16 == false -> 4 B/pixel (VK_FORMAT_R8G8B8A8_UNORM), LDR fallback
inline void DecodeLightmapPage( const dfl::LightFile &lf, const dfl::LightmapPage &page, bool useHdrFloat16,
								float retailShiftScale, std::vector<uint8_t> &outBytes, int &outBytesPerPixel )
{
	const size_t texels = static_cast<size_t>( page.width ) * page.height;
	const float shiftScale = ( std::isfinite( retailShiftScale ) && retailShiftScale > 0.0f ) ? retailShiftScale : 1.0f;

	if ( useHdrFloat16 )
	{
		outBytesPerPixel = 8;
		outBytes.resize( texels * 8u );
		if ( lf.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear )
		{
			for ( size_t t = 0; t < texels; ++t )
			{
				const size_t base = t * 8u;
				for ( int c = 0; c < 3; ++c )
				{
					const float f = detail::SanitizeNonNegative(
						dfl::HalfToFloat( detail::ReadU16Le( &page.pixels[base + static_cast<size_t>( c ) * 2u] ) ) );
					detail::WriteU16Le( &outBytes[base + static_cast<size_t>( c ) * 2u], dfl::FloatToHalf( f ) );
				}
				float a = 1.0f;
				if ( lf.hasDeluxe && page.deluxe.size() >= base + 8u )
				{
					const float af = dfl::HalfToFloat( detail::ReadU16Le( &page.deluxe[base + 6u] ) );
					if ( std::isfinite( af ) && af >= 0.0f && af <= 1.0f )
						a = af;
				}
				detail::WriteU16Le( &outBytes[base + 6u], dfl::FloatToHalf( a ) );
			}
		}
		else
		{
			// Retail transitional Rgba8Srgb: promote to linear float16 with overbright shift
			// (matching tr_bsp.cpp ColorToRGBA16F so overbright texels >= 64 do not clip).
			const float inv255 = shiftScale / 255.0f;
			for ( size_t t = 0; t < texels; ++t )
			{
				const size_t src = t * 4u;
				const size_t dst = t * 8u;
				for ( int c = 0; c < 3; ++c )
				{
					const float f = static_cast<float>( page.pixels[src + static_cast<size_t>( c )] ) * inv255;
					detail::WriteU16Le( &outBytes[dst + static_cast<size_t>( c ) * 2u], dfl::FloatToHalf( f ) );
				}
				detail::WriteU16Le( &outBytes[dst + 6u], detail::kHalfOne );
			}
		}
		return;
	}

	// LDR 8-bit fallback (r_hdr == 0).
	outBytesPerPixel = 4;
	outBytes.resize( texels * 4u );
	if ( lf.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear )
	{
		for ( size_t t = 0; t < texels; ++t )
		{
			const size_t src = t * 8u;
			const size_t dst = t * 4u;
			for ( int c = 0; c < 3; ++c )
			{
				const float f = detail::SanitizeNonNegative(
					dfl::HalfToFloat( detail::ReadU16Le( &page.pixels[src + static_cast<size_t>( c ) * 2u] ) ) );
				outBytes[dst + static_cast<size_t>( c )] =
					static_cast<uint8_t>( std::clamp( f, 0.0f, 1.0f ) * 255.0f + 0.5f );
			}
			outBytes[dst + 3u] = 255u;
		}
	}
	else
	{
		for ( size_t t = 0; t < texels; ++t )
		{
			const size_t off = t * 4u;
			float r = static_cast<float>( page.pixels[off + 0u] ) * shiftScale;
			float g = static_cast<float>( page.pixels[off + 1u] ) * shiftScale;
			float b = static_cast<float>( page.pixels[off + 2u] ) * shiftScale;
			const float mx = std::max( r, std::max( g, b ) );
			if ( mx > 255.0f )
			{
				const float norm = 255.0f / mx;
				r *= norm;
				g *= norm;
				b *= norm;
			}
			outBytes[off + 0u] = static_cast<uint8_t>( std::clamp( r, 0.0f, 255.0f ) );
			outBytes[off + 1u] = static_cast<uint8_t>( std::clamp( g, 0.0f, 255.0f ) );
			outBytes[off + 2u] = static_cast<uint8_t>( std::clamp( b, 0.0f, 255.0f ) );
			outBytes[off + 3u] = 255u;
		}
	}
}

// Decode a .dfl deluxemap page into LINEAR GPU upload bytes (never sRGB!):
//   - Rgba16fLinear && useHdrFloat16 -> 8 B/pixel (VK_FORMAT_R16G16B16A16_SFLOAT)
//   - otherwise                       -> 4 B/pixel (VK_FORMAT_R8G8B8A8_UNORM)
inline void DecodeDeluxemapPage( const dfl::LightFile &lf, const dfl::LightmapPage &page, bool useHdrFloat16,
								 std::vector<uint8_t> &outBytes, int &outBytesPerPixel )
{
	const size_t texels = static_cast<size_t>( page.width ) * page.height;
	if ( lf.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear && useHdrFloat16 )
	{
		outBytesPerPixel = 8;
		outBytes.resize( texels * 8u );
		for ( size_t t = 0; t < texels; ++t )
		{
			const size_t base = t * 8u;
			float v[3];
			for ( int c = 0; c < 3; ++c )
			{
				const float f = dfl::HalfToFloat( detail::ReadU16Le( &page.deluxe[base + static_cast<size_t>( c ) * 2u] ) );
				v[c] = std::isfinite( f ) ? std::clamp( f, 0.0f, 1.0f ) : 0.5f;
			}
			if ( v[0] == 0.0f && v[1] == 0.0f && v[2] == 0.0f )
			{
				detail::WriteU16Le( &outBytes[base + 0u], detail::kHalfHalf );
				detail::WriteU16Le( &outBytes[base + 2u], detail::kHalfHalf );
				detail::WriteU16Le( &outBytes[base + 4u], detail::kHalfHalf );
			}
			else
			{
				detail::WriteU16Le( &outBytes[base + 0u], dfl::FloatToHalf( v[0] ) );
				detail::WriteU16Le( &outBytes[base + 2u], dfl::FloatToHalf( v[1] ) );
				detail::WriteU16Le( &outBytes[base + 4u], dfl::FloatToHalf( v[2] ) );
			}
			float a = 1.0f;
			{
				const float af = dfl::HalfToFloat( detail::ReadU16Le( &page.deluxe[base + 6u] ) );
				if ( std::isfinite( af ) && af >= 0.0f && af <= 1.0f )
					a = af;
			}
			detail::WriteU16Le( &outBytes[base + 6u], dfl::FloatToHalf( a ) );
		}
		return;
	}

	outBytesPerPixel = 4;
	outBytes.resize( texels * 4u );
	for ( size_t t = 0; t < texels; ++t )
	{
		const size_t dst = t * 4u;
		if ( lf.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear )
		{
			const size_t src = t * 8u;
			for ( int c = 0; c < 3; ++c )
			{
				const float f = dfl::HalfToFloat( detail::ReadU16Le( &page.deluxe[src + static_cast<size_t>( c ) * 2u] ) );
				outBytes[dst + static_cast<size_t>( c )] =
					static_cast<uint8_t>( std::clamp( std::isfinite( f ) ? f : 0.5f, 0.0f, 1.0f ) * 255.0f + 0.5f );
			}
			float af = 1.0f;
			{
				const float rawA = dfl::HalfToFloat( detail::ReadU16Le( &page.deluxe[src + 6u] ) );
				if ( std::isfinite( rawA ) && rawA >= 0.0f && rawA <= 1.0f )
					af = rawA;
			}
			outBytes[dst + 3u] = static_cast<uint8_t>( af * 255.0f + 0.5f );
		}
		else
		{
			outBytes[dst + 0u] = page.deluxe[dst + 0u];
			outBytes[dst + 1u] = page.deluxe[dst + 1u];
			outBytes[dst + 2u] = page.deluxe[dst + 2u];
			outBytes[dst + 3u] = page.deluxe[dst + 3u];
		}
		if ( outBytes[dst + 0u] == 0u && outBytes[dst + 1u] == 0u && outBytes[dst + 2u] == 0u )
		{
			outBytes[dst + 0u] = outBytes[dst + 1u] = outBytes[dst + 2u] = 127u;
		}
	}
}

// Promote a .dfl F16Hdr LightGrid into runtime HDR cells + uint32 indices (NO-95).
inline void BuildHdrLightGrid( const dfl::LightGrid &src, std::vector<HdrGridCell> &outPalette,
							   std::vector<uint32_t> &outIndices )
{
	const size_t numPal = src.palette.size();
	outPalette.resize( numPal );
	for ( size_t i = 0; i < numPal; ++i )
	{
		const auto &s = src.palette[i];
		auto &d = outPalette[i];
		std::memcpy( d.styles, s.styles, 4 );
		std::memcpy( d.latLong, s.latLong, 2 );
		for ( int st = 0; st < 4; ++st )
		{
			for ( int c = 0; c < 3; ++c )
			{
				d.ambientLight[st][c] = detail::SanitizeNonNegative( s.ambient[st][c] );
				d.directLight[st][c] = detail::SanitizeNonNegative( s.direct[st][c] );
			}
		}
	}

	outIndices.resize( src.indices.size() );
	for ( size_t i = 0; i < src.indices.size(); ++i )
	{
		outIndices[i] = ( src.indices[i] < numPal ) ? src.indices[i] : 0u;
	}
}

// 4-style trilinear HDR lightgrid sampling (PBR-48).
// Outputs ambient/directed in renderer 0..255+ scale (255.0 == 1.0 linear HDR)
// with NO upper clamp, so vk_update_entity_light_constants (/ 255.0f) delivers
// exact unclipped linear HDR radiance to the shader.
inline void SampleHdrLightGrid( const float origin[3], const float invSize[3], const int bounds[3],
								const HdrGridCell *palette, uint32_t paletteCount, const uint32_t *indices,
								uint32_t indexCount, const float point[3], const uint8_t lightStyleColors[64][4],
								float ambientScale, float directedScale, float outAmbient255[3],
								float outDirected255[3], float outDir[3] )
{
	outAmbient255[0] = outAmbient255[1] = outAmbient255[2] = 0.0f;
	outDirected255[0] = outDirected255[1] = outDirected255[2] = 0.0f;
	outDir[0] = 0.0f;
	outDir[1] = 0.0f;
	outDir[2] = 1.0f;

	if ( !palette || paletteCount == 0u || !indices || indexCount == 0u ||
		 bounds[0] <= 0 || bounds[1] <= 0 || bounds[2] <= 0 )
	{
		return;
	}

	const uint64_t step0 = 1ull;
	const uint64_t step1 = static_cast<uint64_t>( bounds[0] );
	const uint64_t step2 = static_cast<uint64_t>( bounds[0] ) * static_cast<uint64_t>( bounds[1] );

	auto trySampleAt = [&]( const float samplePt[3] ) -> bool
	{
		int pos[3];
		float frac[3];
		for ( int a = 0; a < 3; ++a )
		{
			const float v = ( samplePt[a] - origin[a] ) * invSize[a];
			int p = static_cast<int>( std::floor( v ) );
			float f = v - static_cast<float>( p );
			if ( p < 0 )
			{
				p = 0;
				f = 0.0f;
			}
			else if ( p >= bounds[a] - 1 )
			{
				p = bounds[a] - 1;
				f = 0.0f;
			}
			pos[a] = p;
			frac[a] = f;
		}

		const uint64_t baseIdx = static_cast<uint64_t>( pos[0] ) * step0 +
								 static_cast<uint64_t>( pos[1] ) * step1 +
								 static_cast<uint64_t>( pos[2] ) * step2;

		float amb[3] = { 0.0f, 0.0f, 0.0f };
		float dir[3] = { 0.0f, 0.0f, 0.0f };
		float direction[3] = { 0.0f, 0.0f, 0.0f };
		float totalFactor = 0.0f;

		for ( int i = 0; i < 8; ++i )
		{
			float factor = 1.0f;
			uint64_t gridIdx = baseIdx;
			bool oob = false;
			for ( int j = 0; j < 3; ++j )
			{
				if ( i & ( 1 << j ) )
				{
					factor *= frac[j];
					if ( pos[j] + 1 >= bounds[j] )
					{
						oob = true;
						break;
					}
					gridIdx += ( j == 0 ) ? step0 : ( ( j == 1 ) ? step1 : step2 );
				}
				else
				{
					factor *= ( 1.0f - frac[j] );
				}
			}
			if ( oob || factor <= 0.0f || gridIdx >= indexCount )
				continue;

			const uint32_t palIdx = indices[gridIdx];
			if ( palIdx >= paletteCount )
				continue;

			const HdrGridCell &cell = palette[palIdx];
			if ( cell.styles[0] == 255u )
				continue; // LS_NONE: sample inside solid wall

			totalFactor += factor;

			for ( int s = 0; s < 4; ++s )
			{
				const uint8_t style = cell.styles[s];
				if ( style == 255u )
					break;
				if ( style >= 64u )
					continue;

				// cell.* is linear HDR (1.0 == 255), styleColors[style][c] is 0..255 ->
				// product is directly in renderer 0..255+ scale without intermediate clamp.
				for ( int c = 0; c < 3; ++c )
				{
					const float styleScale = static_cast<float>( lightStyleColors[style][c] );
					amb[c] += factor * cell.ambientLight[s][c] * styleScale;
					dir[c] += factor * cell.directLight[s][c] * styleScale;
				}
			}

			const float lng = static_cast<float>( cell.latLong[0] ) * ( detail::kTwoPi / 256.0f );
			const float lat = static_cast<float>( cell.latLong[1] ) * ( detail::kTwoPi / 256.0f );
			const float sinLng = std::sin( lng );
			direction[0] += factor * ( std::cos( lat ) * sinLng );
			direction[1] += factor * ( std::sin( lat ) * sinLng );
			direction[2] += factor * std::cos( lng );
		}

		if ( totalFactor <= 0.0f )
			return false;

		if ( totalFactor < 0.99f )
		{
			const float inv = 1.0f / totalFactor;
			for ( int c = 0; c < 3; ++c )
			{
				amb[c] *= inv;
				dir[c] *= inv;
			}
		}

		for ( int c = 0; c < 3; ++c )
		{
			outAmbient255[c] = amb[c] * ambientScale;
			outDirected255[c] = dir[c] * directedScale;
		}

		const float dirLen = std::sqrt( direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2] );
		if ( dirLen > 1e-6f )
		{
			outDir[0] = direction[0] / dirLen;
			outDir[1] = direction[1] / dirLen;
			outDir[2] = direction[2] / dirLen;
		}
		return true;
	};

	if ( trySampleAt( point ) )
		return;

	// Props planted into terrain or walls (tree trunks, boulders) can have all 8
	// surrounding cells marked LS_NONE. Average valid 1-ring axial neighbors first
	// to avoid arbitrary axis bias, falling back to +2*cellZ if still buried.
	const float cellX = ( invSize[0] > 1e-6f ) ? ( 1.0f / invSize[0] ) : 64.0f;
	const float cellY = ( invSize[1] > 1e-6f ) ? ( 1.0f / invSize[1] ) : 64.0f;
	const float cellZ = ( invSize[2] > 1e-6f ) ? ( 1.0f / invSize[2] ) : 128.0f;
	const float ring1[][3] = {
		{ 0.0f, 0.0f, cellZ },
		{ cellX, 0.0f, 0.0f },
		{ -cellX, 0.0f, 0.0f },
		{ 0.0f, cellY, 0.0f },
		{ 0.0f, -cellY, 0.0f },
		{ 0.0f, 0.0f, -cellZ },
	};

	float sumAmb[3] = { 0.0f, 0.0f, 0.0f };
	float sumDir[3] = { 0.0f, 0.0f, 0.0f };
	float sumVec[3] = { 0.0f, 0.0f, 0.0f };
	int validCount = 0;
	for ( const auto &off : ring1 )
	{
		const float cand[3] = { point[0] + off[0], point[1] + off[1], point[2] + off[2] };
		if ( trySampleAt( cand ) )
		{
			const float lum = std::max( outDirected255[0] * 0.2126f + outDirected255[1] * 0.7152f + outDirected255[2] * 0.0722f, 1.0f );
			for ( int c = 0; c < 3; ++c )
			{
				sumAmb[c] += outAmbient255[c];
				sumDir[c] += outDirected255[c];
				sumVec[c] += outDir[c] * lum;
			}
			++validCount;
		}
	}
	if ( validCount > 0 )
	{
		const float inv = 1.0f / static_cast<float>( validCount );
		for ( int c = 0; c < 3; ++c )
		{
			outAmbient255[c] = sumAmb[c] * inv;
			outDirected255[c] = sumDir[c] * inv;
		}
		const float vLen = std::sqrt( sumVec[0] * sumVec[0] + sumVec[1] * sumVec[1] + sumVec[2] * sumVec[2] );
		if ( vLen > 1e-6f )
		{
			outDir[0] = sumVec[0] / vLen;
			outDir[1] = sumVec[1] / vLen;
			outDir[2] = sumVec[2] / vLen;
		}
		return;
	}

	const float up2[3] = { point[0], point[1], point[2] + cellZ * 2.0f };
	trySampleAt( up2 );
}

// ENG-45 (BUG-13): Exterior multi-probe HDR lightgrid sampler for large static
// models (boulders, cliffs) and tall SSBO vegetation instances.
// When world bounds exceed 0.75 * cellSize, probes 6 exterior points (top crown,
// 4 upper side faces, plus center if open) and blends all valid air samples so
// a closed prop mesh never self-occludes its own center into LS_NONE or collapses
// into a single overhead leaf shadow.
inline void SampleHdrLightGridBounds(
	const float gridOrigin[3],
	const float invSize[3],
	const int bounds[3],
	const HdrGridCell *palette,
	uint32_t paletteCount,
	const uint32_t *indices,
	uint32_t indexCount,
	const float worldMins[3],
	const float worldMaxs[3],
	const uint8_t lightStyleColors[64][4],
	float ambientScale,
	float directedScale,
	float outAmbient255[3],
	float outDirected255[3],
	float outDir[3] )
{
	const float cx = 0.5f * ( worldMins[0] + worldMaxs[0] );
	const float cy = 0.5f * ( worldMins[1] + worldMaxs[1] );
	const float cz = 0.5f * ( worldMins[2] + worldMaxs[2] );
	const float center[3] = { cx, cy, cz };

	const float cellX = ( invSize[0] > 1e-6f ) ? ( 1.0f / invSize[0] ) : 64.0f;
	const float cellY = ( invSize[1] > 1e-6f ) ? ( 1.0f / invSize[1] ) : 64.0f;
	const float cellZ = ( invSize[2] > 1e-6f ) ? ( 1.0f / invSize[2] ) : 128.0f;
	const float extX = std::max( 0.0f, worldMaxs[0] - worldMins[0] );
	const float extY = std::max( 0.0f, worldMaxs[1] - worldMins[1] );
	const float extZ = std::max( 0.0f, worldMaxs[2] - worldMins[2] );
	const float minCellXY = std::min( cellX, cellY );

	// Small props and humanoid characters keep exact single-point responsiveness.
	if ( std::max( extX, extY ) <= 0.75f * minCellXY && extZ <= 0.75f * cellZ )
	{
		SampleHdrLightGrid( gridOrigin, invSize, bounds, palette, paletteCount, indices, indexCount,
							center, lightStyleColors, ambientScale, directedScale,
							outAmbient255, outDirected255, outDir );
		return;
	}

	outAmbient255[0] = outAmbient255[1] = outAmbient255[2] = 0.0f;
	outDirected255[0] = outDirected255[1] = outDirected255[2] = 0.0f;
	outDir[0] = 0.0f; outDir[1] = 0.0f; outDir[2] = 1.0f;

	if ( !palette || paletteCount == 0 || !indices || indexCount == 0 ||
		 bounds[0] <= 0 || bounds[1] <= 0 || bounds[2] <= 0 )
		return;

	const uint32_t strideY = static_cast<uint32_t>( bounds[0] );
	const uint32_t strideZ = static_cast<uint32_t>( bounds[0] ) * static_cast<uint32_t>( bounds[1] );

	auto trySampleStrict = [&]( const float pt[3], float ambOut[3], float dirOut[3], float vecOut[3] ) -> bool {
		int pos[3];
		float frac[3];
		for ( int i = 0; i < 3; ++i )
		{
			const float v = ( pt[i] - gridOrigin[i] ) * invSize[i];
			pos[i] = static_cast<int>( std::floor( v ) );
			frac[i] = v - static_cast<float>( pos[i] );
			if ( pos[i] < 0 )
			{
				pos[i] = 0;
				frac[i] = 0.0f;
			}
			else if ( pos[i] >= bounds[i] - 1 )
			{
				pos[i] = std::max( 0, bounds[i] - 1 );
				frac[i] = 0.0f;
			}
		}

		const uint32_t baseOffset = static_cast<uint32_t>( pos[0] ) +
									static_cast<uint32_t>( pos[1] ) * strideY +
									static_cast<uint32_t>( pos[2] ) * strideZ;

		float totalFactor = 0.0f;
		float amb[3] = { 0.0f, 0.0f, 0.0f };
		float dir[3] = { 0.0f, 0.0f, 0.0f };
		float direction[3] = { 0.0f, 0.0f, 0.0f };

		for ( int corner = 0; corner < 8; ++corner )
		{
			float factor = 1.0f;
			uint32_t offset = baseOffset;
			if ( corner & 1 )
			{
				if ( pos[0] + 1 >= bounds[0] ) continue;
				factor *= frac[0];
				offset += 1u;
			}
			else
			{
				factor *= ( 1.0f - frac[0] );
			}
			if ( corner & 2 )
			{
				if ( pos[1] + 1 >= bounds[1] ) continue;
				factor *= frac[1];
				offset += strideY;
			}
			else
			{
				factor *= ( 1.0f - frac[1] );
			}
			if ( corner & 4 )
			{
				if ( pos[2] + 1 >= bounds[2] ) continue;
				factor *= frac[2];
				offset += strideZ;
			}
			else
			{
				factor *= ( 1.0f - frac[2] );
			}

			if ( factor <= 0.0f || offset >= indexCount )
				continue;

			const uint32_t palIdx = indices[offset];
			if ( palIdx >= paletteCount )
				continue;
			const HdrGridCell &cell = palette[palIdx];
			if ( cell.styles[0] == 255u )
				continue;

			totalFactor += factor;
			for ( int s = 0; s < 4; ++s )
			{
				const uint8_t style = cell.styles[s];
				if ( style == 255u ) break;
				if ( style >= 64u ) continue;
				for ( int c = 0; c < 3; ++c )
				{
					const float styleScale = static_cast<float>( lightStyleColors[style][c] );
					amb[c] += factor * cell.ambientLight[s][c] * styleScale;
					dir[c] += factor * cell.directLight[s][c] * styleScale;
				}
			}

			const float lng = static_cast<float>( cell.latLong[0] ) * ( detail::kTwoPi / 256.0f );
			const float lat = static_cast<float>( cell.latLong[1] ) * ( detail::kTwoPi / 256.0f );
			const float sinLng = std::sin( lng );
			direction[0] += factor * ( std::cos( lat ) * sinLng );
			direction[1] += factor * ( std::sin( lat ) * sinLng );
			direction[2] += factor * std::cos( lng );
		}

		if ( totalFactor <= 0.0f )
			return false;

		const float inv = ( totalFactor < 0.99f ) ? ( 1.0f / totalFactor ) : 1.0f;
		for ( int c = 0; c < 3; ++c )
		{
			ambOut[c] = amb[c] * inv * ambientScale;
			dirOut[c] = dir[c] * inv * directedScale;
		}
		const float dLen = std::sqrt( direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2] );
		if ( dLen > 1e-6f )
		{
			vecOut[0] = direction[0] / dLen;
			vecOut[1] = direction[1] / dLen;
			vecOut[2] = direction[2] / dLen;
		}
		else
		{
			vecOut[0] = 0.0f; vecOut[1] = 0.0f; vecOut[2] = 1.0f;
		}
		return true;
	};

	const float pad = 12.0f;
	const float zUpper = worldMins[2] + 0.72f * extZ;
	struct Probe { float pt[3]; float weight; };
	const Probe probes[6] = {
		{ { cx, cy, worldMaxs[2] + pad }, 1.5f },
		{ { worldMaxs[0] + pad, cy, zUpper }, 1.0f },
		{ { worldMins[0] - pad, cy, zUpper }, 1.0f },
		{ { cx, worldMaxs[1] + pad, zUpper }, 1.0f },
		{ { cx, worldMins[1] - pad, zUpper }, 1.0f },
		{ { cx, cy, cz }, 1.0f },
	};

	float wSum = 0.0f;
	float ambAcc[3] = { 0.0f, 0.0f, 0.0f };
	float dirAcc[3] = { 0.0f, 0.0f, 0.0f };
	float vecAcc[3] = { 0.0f, 0.0f, 0.0f };

	for ( const auto &pr : probes )
	{
		float pAmb[3], pDir[3], pVec[3];
		if ( !trySampleStrict( pr.pt, pAmb, pDir, pVec ) )
			continue;
		const float lum = std::max( pDir[0] * 0.2126f + pDir[1] * 0.7152f + pDir[2] * 0.0722f, 1.0f );
		for ( int c = 0; c < 3; ++c )
		{
			ambAcc[c] += pAmb[c] * pr.weight;
			dirAcc[c] += pDir[c] * pr.weight;
			vecAcc[c] += pVec[c] * ( pr.weight * lum );
		}
		wSum += pr.weight;
	}

	if ( wSum > 0.0f )
	{
		const float invW = 1.0f / wSum;
		for ( int c = 0; c < 3; ++c )
		{
			outAmbient255[c] = ambAcc[c] * invW;
			outDirected255[c] = dirAcc[c] * invW;
		}
		const float vLen = std::sqrt( vecAcc[0] * vecAcc[0] + vecAcc[1] * vecAcc[1] + vecAcc[2] * vecAcc[2] );
		if ( vLen > 1e-6f )
		{
			outDir[0] = vecAcc[0] / vLen;
			outDir[1] = vecAcc[1] / vLen;
			outDir[2] = vecAcc[2] / vLen;
		}
		return;
	}

	SampleHdrLightGrid( gridOrigin, invSize, bounds, palette, paletteCount, indices, indexCount,
						probes[0].pt, lightStyleColors, ambientScale, directedScale,
						outAmbient255, outDirected255, outDir );
}

// Soft-knee HDR entity lightgrid compression (FIX-01): keeps normal interior
// lighting untouched while preventing actors directly under ceiling emitters
// from blowing out into solid white bloom halos.
inline void CompressHdrEntityLight( float ambient255[3], float directed255[3] )
{
	constexpr float kKnee = 225.0f;
	constexpr float kCeil = 320.0f;
	constexpr float kHeadroom = kCeil - kKnee;
	float peak = 0.0f;
	for ( int c = 0; c < 3; ++c )
	{
		const float sum = std::max( 0.0f, ambient255[c] ) + std::max( 0.0f, directed255[c] );
		if ( sum > peak )
			peak = sum;
	}
	if ( peak <= kKnee )
		return;
	const float excess = peak - kKnee;
	const float compressed = kKnee + kHeadroom * ( excess / ( excess + kHeadroom ) );
	const float scale = compressed / peak;
	for ( int c = 0; c < 3; ++c )
	{
		ambient255[c] *= scale;
		directed255[c] *= scale;
	}
}

} // namespace df3::dfl_runtime
