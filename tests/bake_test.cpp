/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// PBR-45 / PBR-57 / PBR-48 unit tests for df3bake:
//   1. SAH-BVH exactness vs brute-force oracle + pruning ratio + sky-shadow rule
//   2. Direct point light + hard shadow + deluxe direction + HDR > 1.0
//   3. Multi-bounce GI energy & sky counted once (bounce == 0 only, no double-count)
//   4. 4-style HDR lightgrid baking + runtime trilinear sampling
//   5. Edge-chart dilation + A-Trous denoise under ASan (DF2 FND-174 guard)
//   6. DF3 adapter: worldspawn _minlight ignored by default, spot lights, .bake.cfg

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "src/asset/dfl.h"
#include "src/asset/dfw.h"
#include "src/render/vulkan/tr_dfl_decode.h"
#include "tools/bake/bake_bvh.h"
#include "tools/bake/bake_core.h"
#include "tools/bake/df3_adapter.h"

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

float ReadHalfLe( const uint8_t *p )
{
	const uint16_t h = static_cast<uint16_t>( p[0] ) | ( static_cast<uint16_t>( p[1] ) << 8 );
	return dfl::HalfToFloat( h );
}

void AddQuad( df3::bake::BakeScene &scene, const float p0[3], const float p1[3], const float p2[3], const float p3[3],
			  const float n[3], const float uvMin[2], const float uvMax[2], int32_t lmPage, uint32_t matIdx,
			  uint32_t chartId )
{
	auto makeTri = [&]( const float a[3], const float b[3], const float c[3],
						const float ua[2], const float ub[2], const float uc[2] ) {
		df3::bake::BakeTriangle t{};
		std::memcpy( t.p[0], a, 12 );
		std::memcpy( t.p[1], b, 12 );
		std::memcpy( t.p[2], c, 12 );
		for ( int i = 0; i < 3; ++i )
			std::memcpy( t.n[i], n, 12 );
		std::memcpy( t.uv1[0], ua, 8 );
		std::memcpy( t.uv1[1], ub, 8 );
		std::memcpy( t.uv1[2], uc, 8 );
		t.lmPage = lmPage;
		t.materialIdx = matIdx;
		t.chartId = chartId;
		scene.triangles.push_back( t );
	};

	const float uv00[2] = { uvMin[0], uvMin[1] };
	const float uv10[2] = { uvMax[0], uvMin[1] };
	const float uv11[2] = { uvMax[0], uvMax[1] };
	const float uv01[2] = { uvMin[0], uvMax[1] };
	makeTri( p0, p1, p2, uv00, uv10, uv11 );
	makeTri( p0, p2, p3, uv00, uv11, uv01 );
}

bool BruteForceTrace( const df3::bake::BakeScene &scene, const float orig[3], const float dir[3], float tMax,
					  float &outT, uint32_t &outTri )
{
	bool hit = false;
	float bestT = tMax;
	for ( size_t i = 0; i < scene.triangles.size(); ++i )
	{
		const auto &tr = scene.triangles[i];
		const float e1[3] = { tr.p[1][0] - tr.p[0][0], tr.p[1][1] - tr.p[0][1], tr.p[1][2] - tr.p[0][2] };
		const float e2[3] = { tr.p[2][0] - tr.p[0][0], tr.p[2][1] - tr.p[0][1], tr.p[2][2] - tr.p[0][2] };
		const float px = dir[1] * e2[2] - dir[2] * e2[1];
		const float py = dir[2] * e2[0] - dir[0] * e2[2];
		const float pz = dir[0] * e2[1] - dir[1] * e2[0];
		const float det = e1[0] * px + e1[1] * py + e1[2] * pz;
		if ( std::fabs( det ) < 1e-8f )
			continue;
		const float invDet = 1.0f / det;
		const float tx = orig[0] - tr.p[0][0];
		const float ty = orig[1] - tr.p[0][1];
		const float tz = orig[2] - tr.p[0][2];
		const float u = ( tx * px + ty * py + tz * pz ) * invDet;
		if ( u < 0.0f || u > 1.0f )
			continue;
		const float qx = ty * e1[2] - tz * e1[1];
		const float qy = tz * e1[0] - tx * e1[2];
		const float qz = tx * e1[1] - ty * e1[0];
		const float v = ( dir[0] * qx + dir[1] * qy + dir[2] * qz ) * invDet;
		if ( v < 0.0f || u + v > 1.0f )
			continue;
		const float t = ( e2[0] * qx + e2[1] * qy + e2[2] * qz ) * invDet;
		if ( t > 0.0f && t < bestT )
		{
			bestT = t;
			outT = t;
			outTri = static_cast<uint32_t>( i );
			hit = true;
		}
	}
	return hit;
}

void TestBvhAgainstOracle()
{
	df3::bake::BakeScene scene{};
	df3::bake::BakeMaterial solid{};
	solid.name = "solid";
	df3::bake::BakeMaterial sky{};
	sky.name = "sky";
	sky.isSky = true;
	sky.castsShadow = false;
	scene.materials = { solid, sky };

	// Create 200 small quads distributed in a 10x10x2 grid + 1 sky ceiling.
	uint32_t seed = 1234567u;
	auto rnd = [&]() -> float {
		seed = seed * 1664525u + 1013904223u;
		return static_cast<float>( seed & 0xFFFFu ) / 65535.0f;
	};
	const float uv0[2] = { 0.0f, 0.0f }, uv1[2] = { 1.0f, 1.0f };
	const float up[3] = { 0.0f, 0.0f, 1.0f };
	for ( int gx = 0; gx < 10; ++gx )
	{
		for ( int gy = 0; gy < 10; ++gy )
		{
			const float cx = static_cast<float>( gx ) * 40.0f - 180.0f;
			const float cy = static_cast<float>( gy ) * 40.0f - 180.0f;
			const float cz = ( ( gx + gy ) & 1 ) ? 20.0f : -20.0f;
			const float p0[3] = { cx - 8, cy - 8, cz };
			const float p1[3] = { cx + 8, cy - 8, cz };
			const float p2[3] = { cx + 8, cy + 8, cz };
			const float p3[3] = { cx - 8, cy + 8, cz };
			AddQuad( scene, p0, p1, p2, p3, up, uv0, uv1, -1, 0, 0 );
		}
	}
	// Sky lid at z = 200.
	{
		const float p0[3] = { -500, -500, 200 }, p1[3] = { 500, -500, 200 };
		const float p2[3] = { 500, 500, 200 }, p3[3] = { -500, 500, 200 };
		const float dn[3] = { 0, 0, -1 };
		AddQuad( scene, p0, p1, p2, p3, dn, uv0, uv1, -1, 1, 1 );
	}

	df3::bake::BakeBvh bvh;
	bvh.Build( scene );
	Check( bvh.TriCount() == scene.triangles.size(), "BVH indexed all 202 triangles" );

	uint64_t totalTests = 0;
	bool allExact = true;
	for ( int r = 0; r < 500; ++r )
	{
		const float orig[3] = { ( rnd() - 0.5f ) * 300.0f, ( rnd() - 0.5f ) * 300.0f, -100.0f };
		float dx = rnd() - 0.5f, dy = rnd() - 0.5f, dz = 0.2f + rnd();
		const float inv = 1.0f / std::sqrt( dx * dx + dy * dy + dz * dz );
		const float dir[3] = { dx * inv, dy * inv, dz * inv };

		uint32_t tests = 0;
		const auto h = bvh.Trace( orig, dir, 0.0f, 1000.0f, -1, &tests );
		totalTests += tests;

		float bfT = 0.0f;
		uint32_t bfTri = 0;
		const bool bfHit = BruteForceTrace( scene, orig, dir, 1000.0f, bfT, bfTri );
		if ( h.hit != bfHit || ( bfHit && ( std::fabs( h.t - bfT ) > 1e-3f || h.triIdx != bfTri ) ) )
			allExact = false;
	}
	Check( allExact, "SAH-BVH Trace matches brute-force oracle on 500 rays" );
	const double avgTests = static_cast<double>( totalTests ) / 500.0;
	Check( avgTests < static_cast<double>( scene.triangles.size() ) * 0.20,
		   "SAH-BVH prunes > 80% of triangle tests" );

	// Sky lid must be hit by Trace() with isSky=true, but IGNORED by Shadow().
	const float upOrig[3] = { 0.0f, 0.0f, 100.0f };
	const float upDir[3] = { 0.0f, 0.0f, 1.0f };
	const auto skyHit = bvh.Trace( upOrig, upDir, 0.0f, 500.0f );
	Check( skyHit.hit && skyHit.isSky, "BVH Trace detects sky hit" );
	Check( !bvh.Shadow( upOrig, upDir, 0.0f, 500.0f ), "BVH Shadow ignores sky surfaces" );
}

void TestDirectShadowDeluxeAndGrid()
{
	df3::bake::BakeScene scene{};
	scene.geometryHash = 0xAABBCCDDEEFF0011ull;
	df3::bake::BakeMaterial floorMat{};
	floorMat.name = "floor";
	floorMat.albedoLinear[0] = floorMat.albedoLinear[1] = floorMat.albedoLinear[2] = 0.6f;
	scene.materials = { floorMat };
	scene.pages = { { 32, 32 } };

	// Floor at z = 0 spanning [-128..128]^2 mapped to full UV [0..1] (touches page border -> ASan dilation check).
	const float f0[3] = { -128, -128, 0 }, f1[3] = { 128, -128, 0 };
	const float f2[3] = { 128, 128, 0 }, f3[3] = { -128, 128, 0 };
	const float up[3] = { 0, 0, 1 };
	const float uv0[2] = { 0.0f, 0.0f }, uv1[2] = { 1.0f, 1.0f };
	AddQuad( scene, f0, f1, f2, f3, up, uv0, uv1, 0, 0, 1 );

	// Blocker slab at z = 32 covering +X half [16..128, -128..128] so ray (96,0,0)->(-64,0,110) hits at x=+49.5.
	const float b0[3] = { 16, -128, 32 }, b1[3] = { 128, -128, 32 };
	const float b2[3] = { 128, 128, 32 }, b3[3] = { 16, 128, 32 };
	const float dn[3] = { 0, 0, -1 };
	AddQuad( scene, b0, b1, b2, b3, dn, uv0, uv1, -1, 0, 2 );

	// Bright HDR point light above the left half (-64, 0, 110), style 0.
	df3::bake::BakePointLight L0{};
	L0.pos[0] = -64.0f;
	L0.pos[1] = 0.0f;
	L0.pos[2] = 110.0f;
	L0.colorLinear[0] = 1.0f;
	L0.colorLinear[1] = 0.9f;
	L0.colorLinear[2] = 0.8f;
	L0.intensity = 600.0f;
	L0.style = 0;
	scene.pointLights.push_back( L0 );

	// Second point light on style 1 to verify 4-style HDR lightgrid.
	df3::bake::BakePointLight L1 = L0;
	L1.pos[0] = -32.0f;
	L1.colorLinear[0] = 0.2f;
	L1.colorLinear[1] = 0.4f;
	L1.colorLinear[2] = 1.0f;
	L1.intensity = 400.0f;
	L1.style = 1;
	scene.pointLights.push_back( L1 );

	scene.grid.enabled = true;
	scene.grid.origin[0] = -64.0f;
	scene.grid.origin[1] = -64.0f;
	scene.grid.origin[2] = 32.0f;
	scene.grid.cellSize[0] = 64.0f;
	scene.grid.cellSize[1] = 64.0f;
	scene.grid.cellSize[2] = 64.0f;
	scene.grid.bounds[0] = 3;
	scene.grid.bounds[1] = 3;
	scene.grid.bounds[2] = 2;

	df3::bake::BakeOptions opts{};
	opts.mode = df3::bake::BakeMode::Full;
	opts.bounces = 0;
	opts.giSamples = 8;
	opts.gridSamples = 16;
	opts.threads = 4;
	opts.denoise = true;
	opts.bakeDeluxe = true;
	opts.bakeGrid = true;

	dfl::LightFile lf{};
	df3::bake::BakeStats stats{};
	std::string err;
	Check( df3::bake::BakeFull( scene, opts, lf, stats, err ), "BakeFull direct+shadow+grid succeeded" );
	Check( lf.pages.size() == 1 && lf.pages[0].width == 32 && lf.pages[0].height == 32,
		   "BakeFull produced 32x32 lightmap page" );

	// Sample lit left texel (x=8, y=16 -> world x=-64, y=0) vs shadowed right texel (x=28, y=16 -> world x=+96, y=0).
	const auto &pix = lf.pages[0].pixels;
	const auto &del = lf.pages[0].deluxe;
	const size_t litOff = ( 16u * 32u + 8u ) * 8u;
	const size_t shdOff = ( 16u * 32u + 28u ) * 8u;
	const float litR = ReadHalfLe( &pix[litOff + 0] );
	const float shdR = ReadHalfLe( &pix[shdOff + 0] );
	Check( litR > 1.5f, "Lit floor under bright lamp preserves HDR radiance > 1.5" );
	Check( shdR < 0.05f, "Floor under occluder slab is in shadow (< 0.05 with 0 bounces)" );

	// Deluxe at (-64, 0, 0) should point almost straight up (+Z) toward (-64, 0, 110).
	const float delZ = ReadHalfLe( &del[litOff + 4] ) * 2.0f - 1.0f;
	Check( delZ > 0.9f, "Linear deluxe direction points toward overhead light (+Z > 0.9)" );

	// Verify HDR lightgrid carries both style 0 and style 1 with HDR > 255 in runtime sampling.
	Check( lf.hasGrid && lf.grid.format == dfl::LightGridFormat::F16Hdr, "BakeFull emitted F16Hdr lightgrid" );
	std::vector<df3::dfl_runtime::HdrGridCell> pal;
	std::vector<uint32_t> idx32;
	df3::dfl_runtime::BuildHdrLightGrid( lf.grid, pal, idx32 );

	uint8_t styleColors[64][4];
	std::memset( styleColors, 0, sizeof( styleColors ) );
	styleColors[0][0] = styleColors[0][1] = styleColors[0][2] = styleColors[0][3] = 255;
	styleColors[1][0] = styleColors[1][1] = styleColors[1][2] = styleColors[1][3] = 255;

	const float invSize[3] = { 1.0f / 64.0f, 1.0f / 64.0f, 1.0f / 64.0f };
	const int bounds[3] = { 3, 3, 2 };
	const float pt[3] = { -64.0f, 0.0f, 96.0f }; // directly below L0 at (-64, 0, 110)
	float amb255[3] = {}, dir255[3] = {}, ldir[3] = {};
	df3::dfl_runtime::SampleHdrLightGrid( lf.grid.origin, invSize, bounds, pal.data(),
										  static_cast<uint32_t>( pal.size() ), idx32.data(),
										  static_cast<uint32_t>( idx32.size() ), pt, styleColors, 1.0f, 1.0f,
										  amb255, dir255, ldir );
	Check( dir255[0] > 300.0f && dir255[2] > 300.0f, "Baked HDR lightgrid exceeds legacy 255 clamp under bright lamp" );

	// Turning off style 1 must noticeably drop blue channel.
	styleColors[1][0] = styleColors[1][1] = styleColors[1][2] = 0;
	float ambS0[3] = {}, dirS0[3] = {}, ldirS0[3] = {};
	df3::dfl_runtime::SampleHdrLightGrid( lf.grid.origin, invSize, bounds, pal.data(),
										  static_cast<uint32_t>( pal.size() ), idx32.data(),
										  static_cast<uint32_t>( idx32.size() ), pt, styleColors, 1.0f, 1.0f,
										  ambS0, dirS0, ldirS0 );
	Check( dir255[2] > dirS0[2] + 50.0f, "Style 1 light contributes independently in 4-style HDR lightgrid" );
}

void TestSkyNotDoubleCountedAndBouncesAddEnergy()
{
	// Open floor under uniform sky (intensity=1.0, white):
	// Expected radiance on open flat floor with 0 occluders is ~1.0 regardless of bounce count!
	df3::bake::BakeScene openScene{};
	df3::bake::BakeMaterial mat{};
	mat.name = "ground";
	mat.albedoLinear[0] = mat.albedoLinear[1] = mat.albedoLinear[2] = 0.5f;
	openScene.materials = { mat };
	openScene.pages = { { 16, 16 } };
	openScene.sky.enabled = true;
	openScene.sky.zenithLinear[0] = openScene.sky.zenithLinear[1] = openScene.sky.zenithLinear[2] = 1.0f;
	openScene.sky.horizonLinear[0] = openScene.sky.horizonLinear[1] = openScene.sky.horizonLinear[2] = 1.0f;
	openScene.sky.intensity = 1.0f;
	openScene.grid.enabled = false;

	const float p0[3] = { -64, -64, 0 }, p1[3] = { 64, -64, 0 }, p2[3] = { 64, 64, 0 }, p3[3] = { -64, 64, 0 };
	const float up[3] = { 0, 0, 1 };
	const float uv0[2] = { 0.1f, 0.1f }, uv1[2] = { 0.9f, 0.9f };
	AddQuad( openScene, p0, p1, p2, p3, up, uv0, uv1, 0, 0, 1 );

	df3::bake::BakeOptions opts{};
	opts.bounces = 3;
	opts.giSamples = 32;
	opts.threads = 2;
	opts.denoise = false;
	opts.bakeGrid = false;

	dfl::LightFile lf{};
	df3::bake::BakeStats stats{};
	std::string err;
	Check( df3::bake::BakeFull( openScene, opts, lf, stats, err ), "Open sky multi-bounce bake succeeded" );
	const float centerR = ReadHalfLe( &lf.pages[0].pixels[( 8u * 16u + 8u ) * 8u] );
	Check( centerR > 0.85f && centerR < 1.15f, "Sky emission is counted on bounce 0 only (not 3x double-counted)" );

	// Now add a wall facing the lit floor + bright point light: bounce > 0 must lift indirect bounce on opposite face.
	df3::bake::BakeScene roomScene = openScene;
	roomScene.sky.enabled = false;
	// Ceiling at z=128 facing down; point light at z=32 illuminating floor, ceiling sees bounced floor light.
	const float c0[3] = { -64, -64, 128 }, c1[3] = { 64, -64, 128 }, c2[3] = { 64, 64, 128 }, c3[3] = { -64, 64, 128 };
	const float dn[3] = { 0, 0, -1 };
	const float uvC0[2] = { 0.05f, 0.05f }, uvC1[2] = { 0.45f, 0.45f };
	const float uvF0[2] = { 0.55f, 0.55f }, uvF1[2] = { 0.95f, 0.95f };
	roomScene.triangles.clear();
	AddQuad( roomScene, p0, p1, p2, p3, up, uvF0, uvF1, 0, 0, 1 );
	AddQuad( roomScene, c0, c1, c2, c3, dn, uvC0, uvC1, 0, 0, 2 );
	// Downward spotlight so ceiling gets ZERO direct light and ONLY bounce light from floor!
	df3::bake::BakePointLight spot{};
	spot.pos[0] = 0.0f;
	spot.pos[1] = 0.0f;
	spot.pos[2] = 96.0f;
	spot.isSpot = true;
	spot.spotDir[0] = 0.0f;
	spot.spotDir[1] = 0.0f;
	spot.spotDir[2] = -1.0f;
	spot.cosInner = 0.7f;
	spot.cosOuter = 0.5f;
	spot.intensity = 800.0f;
	roomScene.pointLights.push_back( spot );

	opts.bounces = 0;
	dfl::LightFile lf0{};
	Check( df3::bake::BakeFull( roomScene, opts, lf0, stats, err ), "Room bounce=0 bake succeeded" );
	const float ceilB0 = ReadHalfLe( &lf0.pages[0].pixels[( 4u * 16u + 4u ) * 8u] );

	opts.bounces = 2;
	dfl::LightFile lf2{};
	Check( df3::bake::BakeFull( roomScene, opts, lf2, stats, err ), "Room bounce=2 bake succeeded" );
	const float ceilB2 = ReadHalfLe( &lf2.pages[0].pixels[( 4u * 16u + 4u ) * 8u] );

	Check( ceilB0 < 0.01f, "Ceiling receives zero direct light from downward spotlight" );
	Check( ceilB2 > 0.15f && ceilB2 < 5.0f, "Multi-bounce GI bounces floor light onto ceiling without runaway" );
}

void TestDf3AdapterPolicyAndConfig()
{
	dfw::World world{};
	world.info.geometryHash = 0xCAFEBABE12345678ull;
	world.info.boundsMin[0] = world.info.boundsMin[1] = world.info.boundsMin[2] = -256.0f;
	world.info.boundsMax[0] = world.info.boundsMax[1] = world.info.boundsMax[2] = 256.0f;
	world.entities =
		"{\n\"classname\" \"worldspawn\"\n\"_minlight\" \"75\"\n\"gridsize\" \"64 64 128\"\n}\n"
		"{\n\"classname\" \"info_null\"\n\"targetname\" \"spot_t\"\n\"origin\" \"0 0 0\"\n}\n"
		"{\n\"classname\" \"light\"\n\"origin\" \"0 0 128\"\n\"target\" \"spot_t\"\n\"light\" \"400\"\n\"_color\" \"1 0.8 0.5\"\n}\n"
		"{\n\"classname\" \"light\"\n\"origin\" \"0 0 1400\"\n\"light\" \"600\"\n\"scale\" \"30\"\n}\n";

	dfw::Material m{};
	m.name = "textures/test/stone";
	m.surfaceFlags = 0x5u; // JKA MATERIAL_SHORTGRASS (must NOT match SURF_SKY = 0x2000!)
	world.materials.push_back( m );

	dfw::Material mSky{};
	mSky.name = "textures/skies/yavin";
	mSky.surfaceFlags = 0x2000u; // JKA SURF_SKY
	world.materials.push_back( mSky );

	dfw::Material mNoDraw{};
	mNoDraw.name = "textures/system/caulk";
	mNoDraw.surfaceFlags = 0x200000u; // JKA SURF_NODRAW
	world.materials.push_back( mNoDraw );

	dfw::Light gltfSun{};
	gltfSun.name = "BlenderSun";
	gltfSun.type = dfw::LightType::Directional;
	gltfSun.direction[0] = -0.35f;
	gltfSun.direction[1] = -0.25f;
	gltfSun.direction[2] = -0.90f;
	gltfSun.color[0] = 1.0f;
	gltfSun.color[1] = 0.92f;
	gltfSun.color[2] = 0.78f;
	gltfSun.intensity = 2.8f;
	world.lights.push_back( gltfSun );

	// FMT-19: typed Spot light in DFW LITS chunk (replaces textual Q3 "light" parsing in df3bake).
	dfw::Light litsSpot{};
	litsSpot.name = "DeskSpot";
	litsSpot.type = dfw::LightType::Spot;
	litsSpot.position[0] = 0.0f;
	litsSpot.position[1] = 0.0f;
	litsSpot.position[2] = 128.0f;
	litsSpot.direction[0] = 0.0f;
	litsSpot.direction[1] = 0.0f;
	litsSpot.direction[2] = -1.0f;
	litsSpot.color[0] = 1.0f;
	litsSpot.color[1] = 0.6f;
	litsSpot.color[2] = 0.2f;
	litsSpot.intensity = 112.0f;
	litsSpot.innerConeCos = 0.92f;
	litsSpot.outerConeCos = 0.85f;
	world.lights.push_back( litsSpot );

	dfw::Cluster cl{};
	cl.modelIdx = 0;
	cl.materialIdx = 0;
	cl.attrBits = dfw::kAttrUv1;
	cl.lightmapNum = 0;
	cl.positions = { -64, -64, 0, 64, -64, 0, 64, 64, 0 };
	cl.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
	cl.uv0 = { 0, 0, 1, 0, 1, 1 };
	cl.uv1 = { 0.1f, 0.1f, 0.9f, 0.1f, 0.9f, 0.9f };
	cl.lods.push_back( { 0.0f, { 0, 1, 2 } } );
	world.clusters.push_back( cl );

	df3::bake::Df3AdapterOptions aopts{};
	df3::bake::BakeOptions bopts{};
	df3::bake::BakeScene scene{};
	df3::bake::Df3AdapterReport rep{};
	std::string err;
	Check( df3::bake::BuildSceneFromDfw( world, aopts, scene, bopts, rep, err ), "BuildSceneFromDfw succeeded" );
	Check( rep.ignoredWorldspawnMinlight, "DF3 adapter ignores retail _minlight by default (C-LOOK)" );
	Check( scene.ambientLinear[0] == 0.0f, "Ambient stays zero when _minlight is ignored" );
	Check( !scene.materials[0].isSky && scene.materials[0].castsShadow && scene.materials[0].receivesLight,
		   "JKA MATERIAL_SHORTGRASS (0x5) is NOT misclassified as SURF_SKY" );
	Check( scene.materials[1].isSky && !scene.materials[1].castsShadow,
		   "JKA SURF_SKY (0x2000) classified as sky" );
	Check( !scene.materials[2].isOpaque && !scene.materials[2].castsShadow && !scene.materials[2].receivesLight,
		   "JKA SURF_NODRAW (0x200000) classified as nodraw" );
	Check( scene.sun.enabled && std::fabs( scene.sun.intensity - 2.8f ) < 1e-4f && scene.sun.dirToSun[2] > 0.85f,
		   "DF3 adapter imports Directional light from DFW LITS chunk (KHR_lights_punctual)" );
	Check( rep.entityLights == 1 && rep.entitySpotLights == 1 && scene.pointLights.size() == 1 && scene.pointLights[0].isSpot,
		   "FMT-19: DF3 adapter reads typed LITS Spot light and ignores legacy Q3 entity lights in ENTS" );
	Check( std::fabs( scene.pointLights[0].intensity - 112.0f ) < 1e-3f,
		   "FMT-19: LITS light intensity is used directly without Q3 heuristic scaling" );

	// Apply .bake.cfg override.
	std::vector<std::string> warnings;
	const std::string cfg =
		"# pilot lighting override\n"
		"sun_angles 120 42 1.0 0.95 0.85 3.2 1.5\n"
		"sky 0.2 0.35 0.6 0.5 0.55 0.65 0.55\n"
		"point 10 20 30 1.0 0.5 0.2 250 1\n"
		"scale 2\n";
	Check( df3::bake::ApplyBakeConfigText( cfg, scene, bopts, warnings, err ), "ApplyBakeConfigText succeeded" );
	Check( scene.sun.enabled && scene.sky.enabled && scene.pointLights.size() == 2 && bopts.pageScale == 2,
		   "bake.cfg overrides applied to BakeScene and BakeOptions" );
}

void TestCwWindingAlphaShadowAndDeluxeDirectness()
{
	using namespace df3::bake;
	// 1. CW-wound quad (like Quake 3 .dfw geometry: cross(e1,e2) points -Z while
	// vertex normal points +Z). Verify frontFace=true from +Z air and false from -Z solid,
	// and verify CW surfacelight emits toward +Z into the room (not into the wall).
	BakeScene scene{};
	scene.geometryHash = 0xCAFEBABE12345678ull;

	BakeMaterial floorMat{};
	floorMat.name = "floor";
	floorMat.albedoLinear[0] = floorMat.albedoLinear[1] = floorMat.albedoLinear[2] = 0.5f;

	BakeMaterial emitMat{};
	emitMat.name = "ceiling_light";
	emitMat.surfacelight = 400.0f;
	emitMat.emissiveLinear[0] = emitMat.emissiveLinear[1] = emitMat.emissiveLinear[2] = 1.0f;

	BakeMaterial leafMat{};
	leafMat.name = "leaf";
	leafMat.isTwoSided = true;
	leafMat.alphaWidth = 2;
	leafMat.alphaHeight = 2;
	// Left half (u < 0.5) opaque, right half (u >= 0.5) transparent.
	leafMat.alphaMask = { 255u, 0u, 255u, 0u };

	scene.materials = { floorMat, emitMat, leafMat };

	// CW floor at z=0 with normal +Z (v0, v2, v1 relative to CCW).
	auto addCwQuadZ = [&]( float x0, float y0, float x1, float y1, float z, float nz, int32_t lmPage,
						   uint32_t matIdx ) {
		auto pushTri = [&]( float ax, float ay, float au, float av, float bx, float by, float bu, float bv,
							float cx, float cy, float cu, float cv ) {
			BakeTriangle t{};
			t.p[0][0] = ax; t.p[0][1] = ay; t.p[0][2] = z;
			t.p[1][0] = bx; t.p[1][1] = by; t.p[1][2] = z;
			t.p[2][0] = cx; t.p[2][1] = cy; t.p[2][2] = z;
			for ( int v = 0; v < 3; ++v )
			{
				t.n[v][0] = 0.0f;
				t.n[v][1] = 0.0f;
				t.n[v][2] = nz;
			}
			t.uv0[0][0] = au; t.uv0[0][1] = av;
			t.uv0[1][0] = bu; t.uv0[1][1] = bv;
			t.uv0[2][0] = cu; t.uv0[2][1] = cv;
			t.uv1[0][0] = au; t.uv1[0][1] = av;
			t.uv1[1][0] = bu; t.uv1[1][1] = bv;
			t.uv1[2][0] = cu; t.uv1[2][1] = cv;
			t.lmPage = lmPage;
			t.materialIdx = matIdx;
			scene.triangles.push_back( t );
		};
		if ( nz > 0.0f )
		{
			// CW from +Z -> cross(e1, e2) points -Z (opposite vertex normal +Z).
			pushTri( x0, y0, 0.0f, 0.0f, x0, y1, 0.0f, 1.0f, x1, y1, 1.0f, 1.0f );
			pushTri( x0, y0, 0.0f, 0.0f, x1, y1, 1.0f, 1.0f, x1, y0, 1.0f, 0.0f );
		}
		else
		{
			// CW from -Z -> cross(e1, e2) points +Z (opposite vertex normal -Z).
			pushTri( x0, y0, 0.0f, 0.0f, x1, y0, 1.0f, 0.0f, x1, y1, 1.0f, 1.0f );
			pushTri( x0, y0, 0.0f, 0.0f, x1, y1, 1.0f, 1.0f, x0, y1, 0.0f, 1.0f );
		}
	};

	addCwQuadZ( 0.0f, 0.0f, 128.0f, 128.0f, 0.0f, 1.0f, 0, 0 );     // floor receiving light
	addCwQuadZ( 32.0f, 32.0f, 96.0f, 96.0f, 96.0f, -1.0f, -1, 1 );  // CW ceiling surfacelight facing -Z
	addCwQuadZ( 0.0f, 0.0f, 128.0f, 128.0f, 48.0f, 1.0f, -1, 2 );   // alpha-test leaf plane at z=48

	BakeBvh bvh;
	bvh.Build( scene );

	// Ray from +Z downward hits CW floor's front face (not back face!).
	const float airOrig[3] = { 96.0f, 64.0f, 20.0f };
	const float downDir[3] = { 0.0f, 0.0f, -1.0f };
	const RayHit airHit = bvh.Trace( airOrig, downDir, 0.0f, 100.0f, -1 );
	Check( airHit.hit && airHit.frontFace, "CW floor hit from open air (+Z) reports frontFace=true" );

	// Ray from -Z underground upward hits CW floor's back face.
	const float solidOrig[3] = { 96.0f, 64.0f, -20.0f };
	const float upDir[3] = { 0.0f, 0.0f, 1.0f };
	const RayHit solidHit = bvh.Trace( solidOrig, upDir, 0.0f, 100.0f, -1 );
	Check( solidHit.hit && !solidHit.frontFace, "CW floor hit from underground (-Z) reports frontFace=false" );

	// Alpha-test shadow test: left half (x=32, u=0.25) blocks ray; right half (x=96, u=0.75) passes through.
	const float leftOrig[3] = { 32.0f, 64.0f, 10.0f };
	const float rightOrig[3] = { 96.0f, 64.0f, 10.0f };
	Check( bvh.Shadow( leftOrig, upDir, 0.0f, 60.0f, -1 ), "Alpha-test opaque half casts shadow" );
	Check( !bvh.Shadow( rightOrig, upDir, 0.0f, 60.0f, -1 ), "Alpha-test transparent half lets shadow ray pass" );

	// BakeFull: CW ceiling surfacelight illuminates right half (unoccluded) and writes deluxe.a > 0.3,
	// while left half under opaque leaf is occluded.
	scene.pages.push_back( { 16, 16 } );
	scene.grid.enabled = false;
	BakeOptions bopts{};
	bopts.bounces = 0;
	bopts.giSamples = 8;
	bopts.sunSamples = 1;
	bopts.bakeDeluxe = true;
	bopts.bakeGrid = false;
	bopts.denoise = false;
	bopts.threads = 1;

	dfl::LightFile lf{};
	BakeStats stats{};
	std::string err;
	Check( BakeFull( scene, bopts, lf, stats, err ), "BakeFull succeeded on CW surfacelight + alpha-test scene" );
	if ( !lf.pages.empty() )
	{
		const auto &pg = lf.pages[0];
		auto readHalf = []( const uint8_t *p ) -> float {
			const uint16_t h = static_cast<uint16_t>( p[0] ) | ( static_cast<uint16_t>( p[1] ) << 8 );
			return dfl::HalfToFloat( h );
		};
		const size_t litIdx = ( 8u * 16u + 12u ) * 8u;   // u=0.75 (transparent leaf half, directly lit by CW emitter)
		const size_t shadIdx = ( 8u * 16u + 4u ) * 8u;   // u=0.25 (opaque leaf half, shadowed)
		const float litR = readHalf( &pg.pixels[litIdx] );
		const float shadR = readHalf( &pg.pixels[shadIdx] );
		const float litDirectFrac = readHalf( &pg.deluxe[litIdx + 6u] );
		const float shadDirectFrac = readHalf( &pg.deluxe[shadIdx + 6u] );
		Check( litR > 0.05f && litR > shadR * 4.0f,
			   "CW surfacelight illuminates unoccluded side and alpha-test leaf casts shadow" );
		Check( litDirectFrac > 0.30f && shadDirectFrac < 0.25f,
			   "deluxe.a encodes high directFrac under direct light and low directFrac in shadow" );
	}
}

void TestShadowAntiAliasingAndShadedGrid()
{
	using namespace df3::bake;
	BakeScene scene{};
	scene.worldMins[0] = 0.0f; scene.worldMins[1] = 0.0f; scene.worldMins[2] = -16.0f;
	scene.worldMaxs[0] = 128.0f; scene.worldMaxs[1] = 128.0f; scene.worldMaxs[2] = 128.0f;

	BakeMaterial mat{};
	mat.name = "textures/test/mat";
	mat.albedoLinear[0] = mat.albedoLinear[1] = mat.albedoLinear[2] = 0.5f;
	mat.castsShadow = true;
	mat.receivesLight = true;
	scene.materials.push_back( mat );

	const float upN[3] = { 0.0f, 0.0f, 1.0f };
	const float uv0[2] = { 0.0f, 0.0f };
	const float uv1[2] = { 1.0f, 1.0f };
	const float fp0[3] = { 0.0f, 0.0f, 0.0f };
	const float fp1[3] = { 128.0f, 0.0f, 0.0f };
	const float fp2[3] = { 128.0f, 128.0f, 0.0f };
	const float fp3[3] = { 0.0f, 128.0f, 0.0f };
	AddQuad( scene, fp0, fp1, fp2, fp3, upN, uv0, uv1, 0, 0, 1 );

	// Diagonal occluder triangle covering x + y <= 128 at z = 48.
	BakeTriangle occ{};
	occ.p[0][0] = 0.0f;   occ.p[0][1] = 0.0f;   occ.p[0][2] = 48.0f;
	occ.p[1][0] = 128.0f; occ.p[1][1] = 0.0f;   occ.p[1][2] = 48.0f;
	occ.p[2][0] = 0.0f;   occ.p[2][1] = 128.0f; occ.p[2][2] = 48.0f;
	for ( int i = 0; i < 3; ++i )
		std::memcpy( occ.n[i], upN, 12 );
	occ.lmPage = -1;
	occ.materialIdx = 0;
	scene.triangles.push_back( occ );

	scene.sun.enabled = true;
	scene.sun.dirToSun[0] = 0.0f; scene.sun.dirToSun[1] = 0.0f; scene.sun.dirToSun[2] = 1.0f;
	scene.sun.colorLinear[0] = scene.sun.colorLinear[1] = scene.sun.colorLinear[2] = 1.0f;
	scene.sun.intensity = 2.0f;
	scene.sun.angularRadiusRad = 0.0f; // pinpoint sun: only 2x2 sub-texel AA can produce intermediate values
	scene.sky.enabled = true;
	scene.sky.intensity = 0.5f;

	scene.pages.push_back( { 16, 16 } );
	scene.grid.enabled = true;
	scene.grid.origin[0] = 0.0f; scene.grid.origin[1] = 0.0f; scene.grid.origin[2] = 0.0f;
	scene.grid.cellSize[0] = 64.0f; scene.grid.cellSize[1] = 64.0f; scene.grid.cellSize[2] = 64.0f;
	scene.grid.bounds[0] = 2; scene.grid.bounds[1] = 2; scene.grid.bounds[2] = 2;

	BakeOptions opts{};
	opts.bounces = 0;
	opts.giSamples = 0;
	opts.sunSamples = 4;
	opts.gridSamples = 16;
	opts.bakeDeluxe = true;
	opts.bakeGrid = true;
	opts.denoise = false;
	opts.threads = 1;

	dfl::LightFile lf{};
	BakeStats stats{};
	std::string err;
	Check( BakeFull( scene, opts, lf, stats, err ), "BakeFull succeeded on diagonal shadow AA scene" );
	if ( !lf.pages.empty() )
	{
		const auto &pg = lf.pages[0];
		int partialEdgeTexels = 0;
		for ( uint32_t y = 1; y < 15; ++y )
		{
			for ( uint32_t x = 1; x < 15; ++x )
			{
				const float v = ReadHalfLe( &pg.pixels[( static_cast<size_t>( y ) * 16u + x ) * 8u] );
				if ( v > 0.1f && v < 1.9f )
					++partialEdgeTexels;
			}
		}
		Check( partialEdgeTexels >= 4, "2x2 sub-texel AA produces smooth intermediate values along diagonal shadow edge" );
	}
	if ( lf.hasGrid && !lf.grid.indices.empty() )
	{
		// Cell (0,0,0) is at (0,0,0) -> under occluder -> shaded cell should still retain directional sky vector.
		const auto &shadCell = lf.grid.palette[lf.grid.indices[0]];
		Check( shadCell.direct[0][0] > 0.05f && shadCell.ambient[0][0] > 0.05f,
			   "Shaded lightgrid cell keeps both ambient and directional sky fill for shaded normal maps" );
	}
}

void TestPointLightSoftPenumbra()
{
	using namespace df3::bake;
	BakeScene scene{};
	BakeMaterial mat{};
	mat.name = "floor";
	mat.albedoLinear[0] = mat.albedoLinear[1] = mat.albedoLinear[2] = 0.5f;
	scene.materials = { mat };
	scene.pages = { { 64, 64 } };
	scene.grid.enabled = false;

	// Floor [-128..128]^2 at z=0 (1 texel = 4 units).
	const float f0[3] = { -128, -128, 0 }, f1[3] = { 128, -128, 0 };
	const float f2[3] = { 128, 128, 0 }, f3[3] = { -128, 128, 0 };
	const float up[3] = { 0, 0, 1 };
	const float uv0[2] = { 0.0f, 0.0f }, uv1[2] = { 1.0f, 1.0f };
	AddQuad( scene, f0, f1, f2, f3, up, uv0, uv1, 0, 0, 1 );

	// Blocker slab at z=40 covering x >= 0.
	const float b0[3] = { 0, -128, 40 }, b1[3] = { 128, -128, 40 };
	const float b2[3] = { 128, 128, 40 }, b3[3] = { 0, 128, 40 };
	const float dn[3] = { 0, 0, -1 };
	AddQuad( scene, b0, b1, b2, b3, dn, uv0, uv1, -1, 0, 2 );

	// Indoor point light with finite physical radius (default soft penumbra).
	BakePointLight L{};
	L.pos[0] = -64.0f;
	L.pos[1] = 0.0f;
	L.pos[2] = 100.0f;
	L.colorLinear[0] = L.colorLinear[1] = L.colorLinear[2] = 1.0f;
	L.intensity = 600.0f;
	scene.pointLights.push_back( L );

	BakeOptions opts{};
	opts.bounces = 0;
	opts.giSamples = 0;
	opts.denoise = false;
	opts.bakeGrid = false;
	opts.threads = 2;

	// Reference bake without blocker so visibility vis = blocked / unoccluded is isolated from distance falloff.
	BakeScene refScene = scene;
	refScene.triangles.resize( 2 ); // floor only
	dfl::LightFile lfRef{};
	BakeStats statsRef{};
	std::string err;
	Check( BakeFull( refScene, opts, lfRef, statsRef, err ), "BakeFull reference (no blocker) succeeded" );

	dfl::LightFile lf{};
	BakeStats stats{};
	Check( BakeFull( scene, opts, lf, stats, err ), "BakeFull succeeded on point-light soft penumbra scene" );

	// Along row y=32, measure how many texels have partial visibility (0.05 < vis < 0.95).
	const auto &pix = lf.pages[0].pixels;
	const auto &refPix = lfRef.pages[0].pixels;
	int penumbraTexels = 0;
	for ( uint32_t x = 32; x < 60; ++x )
	{
		const float refV = ReadHalfLe( &refPix[( 32u * 64u + x ) * 8u] );
		const float shdV = ReadHalfLe( &pix[( 32u * 64u + x ) * 8u] );
		if ( refV > 0.1f )
		{
			const float vis = shdV / refV;
			if ( vis > 0.05f && vis < 0.95f )
				++penumbraTexels;
		}
	}
	Check( penumbraTexels >= 3, "Finite-radius point light produces a multi-texel soft penumbra (>= 3 texels)" );
}

void TestBakeIblProbeKtx2()
{
	using namespace df3::bake;
	// Red-walled room open to blue sky on +Z: verify offline IBL captures warm red wall
	// and cool blue sky in distinct cubemap faces and survives KTX2 round-trip.
	BakeScene scene{};
	BakeMaterial matRed{};
	matRed.name = "red_wall";
	matRed.albedoLinear[0] = 0.8f; matRed.albedoLinear[1] = 0.1f; matRed.albedoLinear[2] = 0.1f;
	matRed.emissiveLinear[0] = 1.6f; matRed.emissiveLinear[1] = 0.2f; matRed.emissiveLinear[2] = 0.2f;
	scene.materials.push_back( matRed );

	scene.sky.enabled = true;
	scene.sky.zenithLinear[0] = 0.2f; scene.sky.zenithLinear[1] = 0.5f; scene.sky.zenithLinear[2] = 1.4f;
	scene.sky.horizonLinear[0] = 0.4f; scene.sky.horizonLinear[1] = 0.6f; scene.sky.horizonLinear[2] = 1.1f;
	scene.sky.intensity = 1.0f;

	// Large emissive red wall at +X = 128 facing -X
	const float p0[3] = { 128, -256, -256 }, p1[3] = { 128, -256, 256 };
	const float p2[3] = { 128,  256,  256 }, p3[3] = { 128,  256, -256 };
	const float nNegX[3] = { -1, 0, 0 };
	const float uv0[2] = { 0, 0 }, uv1[2] = { 1, 1 };
	AddQuad( scene, p0, p1, p2, p3, nNegX, uv0, uv1, /*lmPage=*/-1, /*matIdx=*/0, /*chartId=*/1 );

	dfl::LightFile lf{};
	const float origin[3] = { 0.0f, 0.0f, 0.0f };
	IblBakeOptions iblOpts{};
	iblOpts.prefilterSize = 16;
	iblOpts.irradianceSize = 8;
	iblOpts.specularSamples = 16;
	iblOpts.irradianceSamples = 32;
	iblOpts.threads = 2;

	df3::ktx2::Image pref{}, irr{};
	std::string err;
	Check( BakeIblProbe( scene, lf, origin, iblOpts, pref, irr, err ), "IBL-02 BakeIblProbe succeeded" );
	Check( pref.IsCubemap() && pref.width == 16 && pref.levels.size() == 5, "IBL-02 prefilter 16x16x6 5 mips" );
	Check( irr.IsCubemap() && irr.width == 8 && irr.levels.size() == 1, "IBL-02 irradiance 8x8x6 1 mip" );

	// Face 0 (+X) center must be strongly red (wall), face 4 (+Z) center must be strongly blue (sky)
	const uint8_t *pxCenter = pref.levels[0].FaceData( 0, 0, 6 ) + ( 8u * 16u + 8u ) * 8u;
	const uint8_t *pzCenter = pref.levels[0].FaceData( 4, 0, 6 ) + ( 4u * 16u + 8u ) * 8u;
	const float pxR = ReadHalfLe( pxCenter + 0 ), pxB = ReadHalfLe( pxCenter + 4 );
	const float pzR = ReadHalfLe( pzCenter + 0 ), pzB = ReadHalfLe( pzCenter + 4 );
	Check( pxR > 1.0f && pxR > pxB * 3.0f, "IBL-02 +X face sees emissive red wall" );
	Check( pzB > 0.8f && pzB > pzR * 2.0f, "IBL-02 +Z face sees cool blue sky" );

	// KTX2 round-trip check
	std::vector<uint8_t> ktxBytes;
	df3::ktx2::Image parsed{};
	Check( df3::ktx2::Write( pref, ktxBytes, err, false ) &&
			   df3::ktx2::Parse( ktxBytes.data(), ktxBytes.size(), parsed, err ) &&
			   parsed.levels.size() == pref.levels.size(),
		   "IBL-02 prefilter survives KTX2 Write/Parse round-trip" );
}

void TestSpaceAndPortalSkyDoesNotFloodBlue()
{
	using namespace df3::bake;
	auto runSkyCase = []( const char *skyMat ) -> std::pair<bool, bool> {
		dfw::World w{};
		w.materials.push_back( { "texture/enterprise/wall", 0u, dfw::kContentSolid } );
		w.materials.push_back( { skyMat, dfw::kSurfSky, 0u } );
		w.hasSky = true;
		w.sky.skyMaterial = skyMat;
		// Default dfw::Sky carries daytime Earth blue zenith/horizon and overhead sun if never cleared.
		dfw::Cluster cl{};
		cl.modelIdx = 0;
		cl.materialIdx = 0;
		cl.lightmapNum = 0;
		cl.attrBits = dfw::kAttrUv1;
		cl.positions = { 0, 0, 0, 64, 0, 0, 64, 64, 0 };
		cl.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
		cl.uv0 = { 0, 0, 1, 0, 1, 1 };
		cl.uv1 = { 0.1f, 0.1f, 0.9f, 0.1f, 0.9f, 0.9f };
		dfw::Lod lod{};
		lod.indices = { 0, 1, 2 };
		cl.lods.push_back( lod );
		w.clusters.push_back( cl );

		BakeScene scene{};
		BakeOptions bopt{};
		Df3AdapterOptions opt{};
		Df3AdapterReport rep{};
		std::string err;
		Check( BuildSceneFromDfw( w, opt, scene, bopt, rep, err ), "BuildSceneFromDfw succeeds" );
		return { scene.sky.enabled, scene.sun.enabled };
	};

	const auto sp = runSkyCase( "texture/common/skyportal" );
	Check( !sp.first && !sp.second, "FIX-06: skyportal must NOT enable daytime blue sky dome or default sun" );
	const auto jk = runSkyCase( "texture/common/junk_sky" );
	Check( !jk.first && !jk.second, "FIX-06: junk_sky must NOT enable daytime blue sky dome or default sun" );
	const auto ns = runSkyCase( "texture/skies/nightsky" );
	Check( !ns.first && !ns.second, "FIX-06: nightsky must NOT enable daytime blue sky dome or default sun" );
	const auto yd = runSkyCase( "texture/skies/yavin_day" );
	Check( yd.first && yd.second, "FIX-06: genuine outdoor day sky still enables sky dome and sun" );
}

void TestLightGridSoftSunBundleAndAntiLeak()
{
	using namespace df3::bake;
	BakeScene scene{};
	scene.worldMins[0] = -128.0f; scene.worldMins[1] = -128.0f; scene.worldMins[2] = -64.0f;
	scene.worldMaxs[0] = 384.0f;  scene.worldMaxs[1] = 256.0f;  scene.worldMaxs[2] = 256.0f;

	BakeMaterial mat{};
	mat.name = "textures/test/mat";
	mat.albedoLinear[0] = mat.albedoLinear[1] = mat.albedoLinear[2] = 0.0f; // zero bounce so direct sun isolates cleanly
	mat.castsShadow = true;
	mat.receivesLight = false;
	mat.isTwoSided = true;
	scene.materials.push_back( mat );

	const float upN[3] = { 0.0f, 0.0f, 1.0f };
	const float uv0[2] = { 0.0f, 0.0f };
	const float uv1[2] = { 1.0f, 1.0f };

	// Small 16x16 overhead branch directly above cell (0,0,0) = (64, 64, 32):
	// blocks the exact center ray straight up, while surrounding +/-0.35*cellSize (+/-22u) is open sky.
	{
		const float p0[3] = { 56.0f, 56.0f, 120.0f };
		const float p1[3] = { 72.0f, 56.0f, 120.0f };
		const float p2[3] = { 72.0f, 72.0f, 120.0f };
		const float p3[3] = { 56.0f, 72.0f, 120.0f };
		AddQuad( scene, p0, p1, p2, p3, upN, uv0, uv1, -1, 0, 1 );
	}

	// Sealed roof + thin vertical wall around cell (2,0,0) = (192, 64, 32) with wall at x=202
	// (only 10u away, inside +/-22u spatial jitter range!) so wall-safety must prevent sunlight leaking indoors.
	{
		// Roof above x in [150..202], y in [20..108], z = 96
		const float r0[3] = { 150.0f, 20.0f, 96.0f };
		const float r1[3] = { 202.0f, 20.0f, 96.0f };
		const float r2[3] = { 202.0f, 108.0f, 96.0f };
		const float r3[3] = { 150.0f, 108.0f, 96.0f };
		AddQuad( scene, r0, r1, r2, r3, upN, uv0, uv1, -1, 0, 2 );

		// Thin wall at x = 202 separating indoor cell (192,64,32) from outdoor sun at x > 202
		const float nx[3] = { -1.0f, 0.0f, 0.0f };
		const float w0[3] = { 202.0f, 20.0f, -16.0f };
		const float w1[3] = { 202.0f, 108.0f, -16.0f };
		const float w2[3] = { 202.0f, 108.0f, 96.0f };
		const float w3[3] = { 202.0f, 20.0f, 96.0f };
		AddQuad( scene, w0, w1, w2, w3, nx, uv0, uv1, -1, 0, 3 );
	}

	scene.sun.enabled = true;
	scene.sun.dirToSun[0] = 0.0f; scene.sun.dirToSun[1] = 0.0f; scene.sun.dirToSun[2] = 1.0f;
	scene.sun.colorLinear[0] = scene.sun.colorLinear[1] = scene.sun.colorLinear[2] = 1.0f;
	scene.sun.intensity = 2.0f;
	scene.sun.angularRadiusRad = 0.05f;
	scene.sky.enabled = false; // isolate direct sun contribution strictly

	scene.grid.enabled = true;
	scene.grid.origin[0] = 64.0f; scene.grid.origin[1] = 64.0f; scene.grid.origin[2] = 32.0f;
	scene.grid.cellSize[0] = 64.0f; scene.grid.cellSize[1] = 64.0f; scene.grid.cellSize[2] = 64.0f;
	scene.grid.bounds[0] = 3; scene.grid.bounds[1] = 1; scene.grid.bounds[2] = 1;

	BakeOptions opts{};
	opts.bounces = 0;
	opts.giSamples = 0;
	opts.sunSamples = 16;
	opts.gridSamples = 8;
	opts.bakeDeluxe = false;
	opts.bakeGrid = true;
	opts.denoise = false;
	opts.threads = 1;

	dfl::LightFile lf{};
	BakeStats stats{};
	std::string err;
	Check( BakeFull( scene, opts, lf, stats, err ), "ENG-45 BakeFull succeeded on soft lightgrid sun scene" );
	Check( lf.hasGrid && lf.grid.indices.size() == 3u, "ENG-45 lightgrid has 3 cells" );
	if ( lf.hasGrid && lf.grid.indices.size() == 3u )
	{
		const auto &branchCell = lf.grid.palette[lf.grid.indices[0]]; // under small overhead twig
		const auto &openCell   = lf.grid.palette[lf.grid.indices[1]]; // fully open sky (128, 64, 32)
		const auto &indoorCell = lf.grid.palette[lf.grid.indices[2]]; // indoor 10u behind thin wall

		Check( openCell.direct[0][0] > 1.85f, "ENG-45 open cell receives full direct sun (~2.0)" );
		Check( branchCell.direct[0][0] > 0.30f && branchCell.direct[0][0] < 1.85f,
			   "ENG-45 small overhead branch yields fractional penumbra (not binary 0 or 100%)" );
		Check( indoorCell.direct[0][0] < 0.01f,
			   "ENG-45 spatial jitter does NOT leak sunlight across thin interior wall" );
	}
}

void TestRef02Ktx2AlbedoAndAlphaMask()
{
	using namespace df3::bake;
	const auto tmpDir = std::filesystem::temp_directory_path() / "df3_bake_ktx2_test";
	std::error_code ec;
	std::filesystem::remove_all( tmpDir, ec );
	std::filesystem::create_directories( tmpDir / "shared" / "texture" / "test", ec );

	// Write a 4x4 RGBA8_SRGB KTX2 texture (bright orange-red with half transparent pixels)
	// with NO .png sibling, and verify BuildSceneFromDfw reads albedo + alpha mask from .ktx2.
	df3::ktx2::Image img{};
	img.vkFormat = df3::ktx2::kVkFormatR8G8B8A8Srgb;
	img.width = 4;
	img.height = 4;
	img.faceCount = 1;
	df3::ktx2::MipLevel m0{};
	m0.width = 4;
	m0.height = 4;
	m0.faceBytes = 4 * 4 * 4;
	m0.data.resize( m0.faceBytes );
	for ( size_t i = 0; i < 16; ++i )
	{
		m0.data[i * 4 + 0] = 240;
		m0.data[i * 4 + 1] = 80;
		m0.data[i * 4 + 2] = 20;
		m0.data[i * 4 + 3] = ( i < 8 ) ? 255 : 0;
	}
	img.levels.push_back( std::move( m0 ) );
	std::string err;
	const auto ktxPath = tmpDir / "shared" / "texture" / "test" / "grate_orange.ktx2";
	Check( df3::ktx2::SaveFile( ktxPath.string(), img, err, false ), "REF-02 wrote test KTX2 texture" );

	dfw::World w{};
	w.materials.push_back( { "texture/test/grate_orange", 0u, dfw::kContentSolid } );
	dfw::Cluster cl{};
	cl.modelIdx = 0;
	cl.materialIdx = 0;
	cl.lightmapNum = 0;
	cl.attrBits = dfw::kAttrUv1;
	cl.positions = { 0, 0, 0, 64, 0, 0, 64, 64, 0 };
	cl.normals = { 0, 0, 1, 0, 0, 1, 0, 0, 1 };
	cl.uv0 = { 0, 0, 1, 0, 1, 1 };
	cl.uv1 = { 0.1f, 0.1f, 0.9f, 0.1f, 0.9f, 0.9f };
	dfw::Lod lod{};
	lod.indices = { 0, 1, 2 };
	cl.lods.push_back( lod );
	w.clusters.push_back( cl );

	BakeScene scene{};
	BakeOptions bopt{};
	Df3AdapterOptions opt{};
	opt.dataDir = tmpDir.string();
	Df3AdapterReport rep{};
	Check( BuildSceneFromDfw( w, opt, scene, bopt, rep, err ), "REF-02 BuildSceneFromDfw loads KTX2-only material" );
	Check( !scene.materials.empty(), "REF-02 material populated" );
	if ( !scene.materials.empty() )
	{
		const auto &bm = scene.materials[0];
		Check( bm.albedoLinear[0] > 0.75f && bm.albedoLinear[2] < 0.05f,
			   "REF-02 KTX2 albedo decoded accurately for radiosity bounce" );
	}
	std::filesystem::remove_all( tmpDir, ec );
}

} // namespace

int main()
{
	TestBvhAgainstOracle();
	TestDirectShadowDeluxeAndGrid();
	TestSkyNotDoubleCountedAndBouncesAddEnergy();
	TestDf3AdapterPolicyAndConfig();
	TestCwWindingAlphaShadowAndDeluxeDirectness();
	TestShadowAntiAliasingAndShadedGrid();
	TestPointLightSoftPenumbra();
	TestBakeIblProbeKtx2();
	TestSpaceAndPortalSkyDoesNotFloodBlue();
	TestLightGridSoftSunBundleAndAntiLeak();
	TestRef02Ktx2AlbedoAndAlphaMask();
	std::printf( "bake_test: %d check(s), %d failure(s)\n", gChecks, gFails );
	return gFails ? 1 : 0;
}
