/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// PBR-57 & PBR-48 data-verification test:
// Exercises the full pipeline from solver-less deterministic pattern bake ->
// .dfl v1.0 write/read + geometryHash check -> runtime HDR lightmap, linear
// deluxe, and 4-style HDR lightgrid (> 1.0 radiance, > 65535 palette indices)
// decoding and trilinear sampling.

#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "src/asset/dfl.h"
#include "src/render/vulkan/tr_dfl_decode.h"
#include "tools/bake/bake_core.h"

namespace {

int gChecks = 0;
int gFails = 0;

void Check( bool cond, const char *msg )
{
	++gChecks;
	if ( !cond )
	{
		++gFails;
		std::printf( "FAIL: %s\n", msg );
	}
}

bool Near( float a, float b, float eps )
{
	return std::fabs( a - b ) <= eps;
}

float ReadHalfLe( const uint8_t *p )
{
	const uint16_t h = static_cast<uint16_t>( p[0] ) | ( static_cast<uint16_t>( p[1] ) << 8 );
	return dfl::HalfToFloat( h );
}

} // namespace

int main()
{
	// 1. Build a small BakeScene and run PBR-57 solver-less pattern bake.
	df3::bake::BakeScene scene{};
	scene.geometryHash = 0x1122334455667788ull;
	scene.pages = { { 16, 16 }, { 16, 16 } };
	scene.grid.enabled = true;
	scene.grid.origin[0] = 0.0f;
	scene.grid.origin[1] = 0.0f;
	scene.grid.origin[2] = 0.0f;
	scene.grid.cellSize[0] = 64.0f;
	scene.grid.cellSize[1] = 64.0f;
	scene.grid.cellSize[2] = 128.0f;
	scene.grid.bounds[0] = 4;
	scene.grid.bounds[1] = 4;
	scene.grid.bounds[2] = 2;

	df3::bake::BakeOptions opts{};
	opts.mode = df3::bake::BakeMode::Pattern;
	opts.pageScale = 2; // 16x16 -> 32x32 without touching geometryHash
	opts.bakeDeluxe = true;
	opts.bakeGrid = true;

	dfl::LightFile written{};
	df3::bake::BakeStats stats{};
	std::string err;
	Check( df3::bake::BakePattern( scene, opts, written, stats, err ), "BakePattern succeeded" );
	Check( stats.peakLightmap > 2.0f, "Pattern lightmap has HDR radiance > 2.0" );
	Check( stats.peakGrid > 3.0f, "Pattern lightgrid has HDR radiance > 3.0" );
	Check( written.pages.size() == 2 && written.pages[0].width == 32 && written.pages[0].height == 32,
		   "Pattern scaled pages to 32x32" );

	// 2. Serialize to .dfl bytes and verify round-trip + loud refusal on geometryHash mismatch.
	std::vector<uint8_t> dflBytes;
	Check( dfl::WriteBytes( written, dflBytes, err ), "dfl::WriteBytes succeeded" );

	dfl::LightFile badRead{};
	std::string badErr;
	Check( !dfl::ReadBytes( dflBytes.data(), dflBytes.size(), scene.geometryHash ^ 1ull, badRead, badErr ),
		   "dfl::ReadBytes refuses mismatched geometryHash" );

	dfl::LightFile loaded{};
	Check( dfl::ReadBytes( dflBytes.data(), dflBytes.size(), scene.geometryHash, loaded, err ),
		   "dfl::ReadBytes succeeded with matching geometryHash" );
	Check( loaded.bakerVersion == 1, "Loaded bakerVersion == 1" );
	Check( loaded.lightmapFormat == dfl::LightmapFormat::Rgba16fLinear, "Loaded Rgba16fLinear format" );
	Check( loaded.hasDeluxe, "Loaded deluxe flag" );
	Check( loaded.hasGrid && loaded.grid.format == dfl::LightGridFormat::F16Hdr, "Loaded F16Hdr grid" );

	// 3. Verify HDR LMAP runtime decode preserves > 1.0 radiance in 8 B/pixel RGBA16F.
	for ( uint32_t p = 0; p < 2; ++p )
	{
		std::vector<uint8_t> lmBytes;
		int bpp = 0;
		df3::dfl_runtime::DecodeLightmapPage( loaded, loaded.pages[p], true, 1.0f, lmBytes, bpp );
		Check( bpp == 8, "HDR lightmap decodes to 8 B/pixel (VK_FORMAT_R16G16B16A16_SFLOAT)" );
		Check( lmBytes.size() == 32u * 32u * 8u, "HDR lightmap byte size matches 32x32x8" );

		if ( bpp == 8 && lmBytes.size() == 32u * 32u * 8u )
		{
			bool allMatch = true;
			bool sawHdr = false;
			for ( uint32_t y = 0; y < 32; ++y )
			{
				for ( uint32_t x = 0; x < 32; ++x )
				{
					float expected[3];
					df3::bake::PatternLightmapRgb( p, x, y, 32, 32, expected );
					const size_t off = ( static_cast<size_t>( y ) * 32u + x ) * 8u;
					const float r = ReadHalfLe( &lmBytes[off + 0] );
					const float g = ReadHalfLe( &lmBytes[off + 2] );
					const float b = ReadHalfLe( &lmBytes[off + 4] );
					const float a = ReadHalfLe( &lmBytes[off + 6] );
					if ( r > 1.5f || g > 1.5f || b > 1.5f )
						sawHdr = true;
					if ( !Near( r, expected[0], 0.01f ) || !Near( g, expected[1], 0.01f ) ||
						 !Near( b, expected[2], 0.01f ) || !Near( a, 1.0f, 0.01f ) )
					{
						allMatch = false;
					}
				}
			}
			Check( sawHdr, "Decoded lightmap page actually contains HDR values > 1.5" );
			Check( allMatch, "Decoded HDR lightmap texels match analytical PatternLightmapRgb" );
		}

		// 4. Verify linear deluxe decode keeps exact unit direction (0.5 neutral, no sRGB warp).
		std::vector<uint8_t> delBytes;
		int delBpp = 0;
		df3::dfl_runtime::DecodeDeluxemapPage( loaded, loaded.pages[p], true, delBytes, delBpp );
		Check( delBpp == 8, "HDR deluxe decodes to 8 B/pixel linear RGBA16F" );
		if ( delBpp == 8 && delBytes.size() == 32u * 32u * 8u )
		{
			bool delMatch = true;
			for ( uint32_t y = 0; y < 32; ++y )
			{
				for ( uint32_t x = 0; x < 32; ++x )
				{
					float expectedDir[3];
					df3::bake::PatternDeluxeDir( p, x, y, 32, 32, expectedDir );
					const size_t off = ( static_cast<size_t>( y ) * 32u + x ) * 8u;
					const float dx = ReadHalfLe( &delBytes[off + 0] ) * 2.0f - 1.0f;
					const float dy = ReadHalfLe( &delBytes[off + 2] ) * 2.0f - 1.0f;
					const float dz = ReadHalfLe( &delBytes[off + 4] ) * 2.0f - 1.0f;
					if ( !Near( dx, expectedDir[0], 0.01f ) || !Near( dy, expectedDir[1], 0.01f ) ||
						 !Near( dz, expectedDir[2], 0.01f ) )
					{
						delMatch = false;
					}
				}
			}
			Check( delMatch, "Decoded linear deluxe texels match analytical PatternDeluxeDir" );
		}
	}

	// 5. Verify HDR LightGrid (PBR-48): unclipped > 1.0 radiance, 4 styles, exact corner sampling.
	std::vector<df3::dfl_runtime::HdrGridCell> pal;
	std::vector<uint32_t> idx32;
	df3::dfl_runtime::BuildHdrLightGrid( loaded.grid, pal, idx32 );
	Check( pal.size() == loaded.grid.palette.size(), "HDR grid palette size preserved" );
	Check( idx32.size() == loaded.grid.indices.size(), "HDR grid index count preserved" );

	uint8_t styleColors[64][4];
	std::memset( styleColors, 0, sizeof( styleColors ) );
	// Style 0 = white (255), style 1 = red (255,0,0), style 2 = off (0), style 3 = half blue (0,0,128)
	styleColors[0][0] = styleColors[0][1] = styleColors[0][2] = styleColors[0][3] = 255;
	styleColors[1][0] = 255;
	styleColors[1][3] = 255;
	styleColors[3][2] = 128;
	styleColors[3][3] = 255;

	const float invSize[3] = { 1.0f / 64.0f, 1.0f / 64.0f, 1.0f / 128.0f };
	const int bounds[3] = { 4, 4, 2 };
	// Sample exact corner (3, 3, 1) where pattern HDR values are maximum (> 2.0 ambient, > 4.0 direct).
	const float samplePt[3] = { 3.0f * 64.0f, 3.0f * 64.0f, 1.0f * 128.0f };
	float amb255[3] = {};
	float dir255[3] = {};
	float lightDir[3] = {};
	df3::dfl_runtime::SampleHdrLightGrid( loaded.grid.origin, invSize, bounds, pal.data(),
										  static_cast<uint32_t>( pal.size() ), idx32.data(),
										  static_cast<uint32_t>( idx32.size() ), samplePt, styleColors, 1.0f, 1.0f,
										  amb255, dir255, lightDir );

	dfl::LightGridCell expectedCorner{};
	df3::bake::PatternGridCell( 3, 3, 1, loaded.grid.bounds, expectedCorner );
	const float expAmbR = ( expectedCorner.ambient[0][0] + expectedCorner.ambient[1][0] ) * 255.0f;
	const float expAmbG = expectedCorner.ambient[0][1] * 255.0f;
	const float expAmbB = ( expectedCorner.ambient[0][2] + expectedCorner.ambient[3][2] * ( 128.0f / 255.0f ) ) * 255.0f;
	const float expDirR = ( expectedCorner.direct[0][0] + expectedCorner.direct[1][0] ) * 255.0f;

	Check( amb255[0] > 400.0f, "HDR grid ambient R exceeds legacy 255 clamp (unclipped HDR)" );
	Check( dir255[0] > 1000.0f, "HDR grid direct R exceeds legacy 255 clamp (unclipped HDR)" );
	Check( Near( amb255[0], expAmbR, 3.0f ) && Near( amb255[1], expAmbG, 3.0f ) && Near( amb255[2], expAmbB, 3.0f ),
		   "4-style HDR grid ambient matches analytical PatternGridCell" );
	Check( Near( dir255[0], expDirR, 5.0f ), "4-style HDR grid direct matches analytical PatternGridCell" );

	float expDirVec[3];
	df3::bake::DecodeLatLong( expectedCorner.latLong, expDirVec );
	Check( Near( lightDir[0], expDirVec[0], 0.03f ) && Near( lightDir[1], expDirVec[1], 0.03f ) &&
			   Near( lightDir[2], expDirVec[2], 0.03f ),
		   "HDR grid latLong direction matches analytical PatternGridCell" );

	// 6. Verify uint32 palette index beyond legacy 16-bit 65535 cap (NO-95).
	dfl::LightGrid bigGrid{};
	bigGrid.format = dfl::LightGridFormat::F16Hdr;
	bigGrid.bounds[0] = 1;
	bigGrid.bounds[1] = 1;
	bigGrid.bounds[2] = 1;
	bigGrid.palette.resize( 70000u );
	bigGrid.palette[69999u].styles[0] = 0;
	bigGrid.palette[69999u].ambient[0][0] = 3.25f;
	bigGrid.palette[69999u].direct[0][0] = 5.50f;
	bigGrid.indices = { 69999u };

	std::vector<df3::dfl_runtime::HdrGridCell> bigPal;
	std::vector<uint32_t> bigIdx;
	df3::dfl_runtime::BuildHdrLightGrid( bigGrid, bigPal, bigIdx );
	Check( bigPal.size() == 70000u && bigIdx[0] == 69999u && Near( bigPal[69999u].directLight[0][0], 5.50f, 0.01f ),
		   "HDR grid preserves uint32 palette index > 65535 without truncation" );

	// 7. Buried origin (all 8 trilinear corners LS_NONE) rescues from valid air cell above.
	{
		dfl::LightGrid solidGrid{};
		solidGrid.format = dfl::LightGridFormat::F16Hdr;
		solidGrid.origin[0] = 0.0f;
		solidGrid.origin[1] = 0.0f;
		solidGrid.origin[2] = 0.0f;
		solidGrid.bounds[0] = 2;
		solidGrid.bounds[1] = 2;
		solidGrid.bounds[2] = 3; // z=0,1 solid (LS_NONE), z=2 valid air
		solidGrid.palette.resize( 2 );
		solidGrid.palette[0].styles[0] = 255; // LS_NONE
		solidGrid.palette[1].styles[0] = 0;
		solidGrid.palette[1].ambient[0][0] = 0.40f;
		solidGrid.palette[1].ambient[0][1] = 0.40f;
		solidGrid.palette[1].ambient[0][2] = 0.40f;
		solidGrid.palette[1].direct[0][0] = 0.80f;
		solidGrid.palette[1].direct[0][1] = 0.80f;
		solidGrid.palette[1].direct[0][2] = 0.80f;
		solidGrid.indices.assign( 2 * 2 * 3, 0u );
		for ( int y = 0; y < 2; ++y )
			for ( int x = 0; x < 2; ++x )
				solidGrid.indices[2 * 4 + y * 2 + x] = 1u;

		std::vector<df3::dfl_runtime::HdrGridCell> sPal;
		std::vector<uint32_t> sIdx;
		df3::dfl_runtime::BuildHdrLightGrid( solidGrid, sPal, sIdx );
		const int sBounds[3] = { 2, 2, 3 };
		const float sInv[3] = { 1.0f / 64.0f, 1.0f / 64.0f, 1.0f / 64.0f };
		const float buriedPt[3] = { 32.0f, 32.0f, 16.0f }; // all 8 corners in z=0,1 are LS_NONE
		float sAmb[3] = {}, sDir[3] = {}, sLdir[3] = {};
		df3::dfl_runtime::SampleHdrLightGrid( solidGrid.origin, sInv, sBounds, sPal.data(),
											  static_cast<uint32_t>( sPal.size() ), sIdx.data(),
											  static_cast<uint32_t>( sIdx.size() ), buriedPt, styleColors, 1.0f, 1.0f,
											  sAmb, sDir, sLdir );
		Check( sAmb[0] > 90.0f && sDir[0] > 180.0f,
			   "Buried prop origin surrounded by LS_NONE cells rescues light from air cell above" );
	}

	// 8. DecodeDeluxemapPage preserves deluxe.a directFrac in both FP16 and UNORM8 paths.
	{
		dfl::LightFile dlf{};
		dlf.lightmapFormat = dfl::LightmapFormat::Rgba16fLinear;
		dfl::LightmapPage pg{};
		pg.width = 1;
		pg.height = 1;
		pg.deluxe.resize( 8u );
		auto putH = [&]( size_t off, float v ) {
			const uint16_t h = dfl::FloatToHalf( v );
			pg.deluxe[off + 0u] = static_cast<uint8_t>( h & 0xFFu );
			pg.deluxe[off + 1u] = static_cast<uint8_t>( ( h >> 8 ) & 0xFFu );
		};
		putH( 0u, 0.5f );
		putH( 2u, 0.5f );
		putH( 4u, 1.0f );
		putH( 6u, 0.35f );

		std::vector<uint8_t> fp16Bytes, u8Bytes;
		int bpp16 = 0, bpp8 = 0;
		df3::dfl_runtime::DecodeDeluxemapPage( dlf, pg, true, fp16Bytes, bpp16 );
		df3::dfl_runtime::DecodeDeluxemapPage( dlf, pg, false, u8Bytes, bpp8 );
		const uint16_t outH = static_cast<uint16_t>( fp16Bytes[6] ) | ( static_cast<uint16_t>( fp16Bytes[7] ) << 8 );
		Check( bpp16 == 8 && Near( dfl::HalfToFloat( outH ), 0.35f, 0.01f ),
			   "DecodeDeluxemapPage FP16 preserves directFrac in alpha channel" );
		Check( bpp8 == 4 && u8Bytes[3] >= 87u && u8Bytes[3] <= 91u,
			   "DecodeDeluxemapPage UNORM8 preserves directFrac in alpha channel" );
	}

	// 9. CompressHdrEntityLight (FIX-01): preserves normal light 1:1 and soft-knees
	//    extreme overhead emitter peaks so skin/uniforms do not bloom solid white.
	{
		float normAmb[3] = { 70.0f, 65.0f, 55.0f };
		float normDir[3] = { 110.0f, 100.0f, 90.0f };
		df3::dfl_runtime::CompressHdrEntityLight( normAmb, normDir );
		Check( Near( normAmb[0], 70.0f, 1e-3f ) && Near( normDir[0], 110.0f, 1e-3f ),
			   "CompressHdrEntityLight leaves normal room lightgrid samples untouched" );

		float hotAmb[3] = { 320.0f, 280.0f, 240.0f };
		float hotDir[3] = { 480.0f, 420.0f, 360.0f };
		df3::dfl_runtime::CompressHdrEntityLight( hotAmb, hotDir );
		const float hotSumR = hotAmb[0] + hotDir[0];
		const float hotSumB = hotAmb[2] + hotDir[2];
		Check( hotSumR > 225.0f && hotSumR < 325.0f,
			   "CompressHdrEntityLight soft-knees extreme ceiling peaks below whiteout threshold" );
		Check( Near( hotSumB / hotSumR, 600.0f / 800.0f, 0.01f ),
			   "CompressHdrEntityLight preserves chromaticity ratio when compressing" );
		Check( Near( hotAmb[0] / hotSumR, 320.0f / 800.0f, 0.01f ),
			   "CompressHdrEntityLight preserves ambient/directed balance when compressing" );
	}

	// 10. ENG-45 (BUG-13): Large prop bounds multi-probe rescues buried interior LS_NONE
	//    without collapsing to a single dark cell directly above the crown.
	{
		dfl::LightGrid rockGrid{};
		rockGrid.format = dfl::LightGridFormat::F16Hdr;
		rockGrid.origin[0] = 0.0f;
		rockGrid.origin[1] = 0.0f;
		rockGrid.origin[2] = 0.0f;
		rockGrid.bounds[0] = 5;
		rockGrid.bounds[1] = 5;
		rockGrid.bounds[2] = 4;
		rockGrid.palette.resize( 3 );
		rockGrid.palette[0].styles[0] = 255; // LS_NONE (inside boulder)
		rockGrid.palette[1].styles[0] = 0;   // dark leaf shadow directly above crown
		rockGrid.palette[1].ambient[0][0] = rockGrid.palette[1].ambient[0][1] = rockGrid.palette[1].ambient[0][2] = 0.10f;
		rockGrid.palette[1].direct[0][0]  = rockGrid.palette[1].direct[0][1]  = rockGrid.palette[1].direct[0][2]  = 0.05f;
		rockGrid.palette[2].styles[0] = 0;   // bright sunlit sides around boulder
		rockGrid.palette[2].ambient[0][0] = rockGrid.palette[2].ambient[0][1] = rockGrid.palette[2].ambient[0][2] = 0.60f;
		rockGrid.palette[2].direct[0][0]  = rockGrid.palette[2].direct[0][1]  = rockGrid.palette[2].direct[0][2]  = 1.20f;

		// Default every cell to sunlit (palette 2), bury center (2,2,1) in LS_NONE (0),
		// and put dark leaf shadow (1) directly above at (2,2,2) and (2,2,3).
		rockGrid.indices.assign( 5 * 5 * 4, 2u );
		auto idxAt = []( int x, int y, int z ) -> size_t {
			return static_cast<size_t>( z * 25 + y * 5 + x );
		};
		rockGrid.indices[idxAt( 2, 2, 1 )] = 0u;
		rockGrid.indices[idxAt( 2, 2, 2 )] = 1u;
		rockGrid.indices[idxAt( 2, 2, 3 )] = 1u;

		std::vector<df3::dfl_runtime::HdrGridCell> rPal;
		std::vector<uint32_t> rIdx;
		df3::dfl_runtime::BuildHdrLightGrid( rockGrid, rPal, rIdx );
		const int rBounds[3] = { 5, 5, 4 };
		const float rInv[3] = { 1.0f / 64.0f, 1.0f / 64.0f, 1.0f / 64.0f };

		// 128x128x100 boulder centered at (128, 128, 64)
		const float wMin[3] = { 64.0f, 64.0f, 14.0f };
		const float wMax[3] = { 192.0f, 192.0f, 114.0f };
		float bAmb[3] = {}, bDir[3] = {}, bVec[3] = {};
		df3::dfl_runtime::SampleHdrLightGridBounds( rockGrid.origin, rInv, rBounds, rPal.data(),
													static_cast<uint32_t>( rPal.size() ), rIdx.data(),
													static_cast<uint32_t>( rIdx.size() ), wMin, wMax,
													styleColors, 1.0f, 1.0f, bAmb, bDir, bVec );
		// Multi-probe averages top dark crown with 4 bright exposed faces -> balanced intermediate light!
		Check( bAmb[0] > 90.0f && bDir[0] > 150.0f,
			   "ENG-45 SampleHdrLightGridBounds averages exposed boulder faces instead of collapsing to overhead twig shadow" );

		// Small bounds (<= 0.75 * cellSize) keep exact single-point sampling at center.
		const float smMin[3] = { 116.0f, 116.0f, 120.0f };
		const float smMax[3] = { 140.0f, 140.0f, 136.0f }; // centered at (128,128,128) = dark cell (2,2,2)
		float smAmb[3] = {}, smDir[3] = {}, smVec[3] = {};
		df3::dfl_runtime::SampleHdrLightGridBounds( rockGrid.origin, rInv, rBounds, rPal.data(),
													static_cast<uint32_t>( rPal.size() ), rIdx.data(),
													static_cast<uint32_t>( rIdx.size() ), smMin, smMax,
													styleColors, 1.0f, 1.0f, smAmb, smDir, smVec );
		Check( smAmb[0] < 40.0f && smDir[0] < 25.0f,
			   "ENG-45 SampleHdrLightGridBounds keeps single-point responsiveness for small props/characters" );
	}

	std::printf( "dfl_runtime_test: %d check(s), %d failure(s)\n", gChecks, gFails );
	return gFails ? 1 : 0;
}
