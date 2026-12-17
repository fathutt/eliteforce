/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// VOL-07 / VOL-08 unit tests:
//  1) 0 particles under roof across 4,096 rain particles (VOL-08 criterion)
//  2) Open-sky half receives dense instanced velocity streaks + above-roof drops allowed
//  3) Local wind zones deflect particles inside AABB without altering outside
//  4) DFW ROOF chunk baker + WriteBytes/ReadBytes round-trip + sky-less fallback

#include "render/vulkan/tr_weather_roof.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

static int g_failures = 0;

#define CHECK( cond ) do { \
	if ( !( cond ) ) { \
		std::fprintf( stderr, "FAIL line %d: %s\n", __LINE__, #cond ); \
		++g_failures; \
	} \
} while ( 0 )

static dfw::Cluster MakeHorizontalQuadCluster(
	uint32_t materialIdx,
	uint32_t surfaceFlags,
	float x0, float y0, float x1, float y1, float z )
{
	dfw::Cluster cl{};
	cl.modelIdx = 0;
	cl.materialIdx = materialIdx;
	cl.surfaceFlags = surfaceFlags;
	cl.mins[0] = x0; cl.mins[1] = y0; cl.mins[2] = z;
	cl.maxs[0] = x1; cl.maxs[1] = y1; cl.maxs[2] = z;
	cl.positions = {
		x0, y0, z,
		x1, y0, z,
		x1, y1, z,
		x0, y1, z
	};
	cl.normals = {
		0.0f, 0.0f, 1.0f,
		0.0f, 0.0f, 1.0f,
		0.0f, 0.0f, 1.0f,
		0.0f, 0.0f, 1.0f
	};
	cl.uv0 = { 0.0f, 0.0f, 1.0f, 0.0f, 1.0f, 1.0f, 0.0f, 1.0f };
	dfw::Lod lod0{};
	lod0.indices = { 0, 1, 2, 0, 2, 3 };
	cl.lods.push_back( std::move( lod0 ) );
	return cl;
}

int main() {
	using namespace df3::weather;

	// 1. VOL-08 acceptance criterion: 0 particles under roof across 4,096 rain particles.
	{
		RoofDepthSampler roof;
		roof.InitBounds( -512.0f, -512.0f, 512.0f, 512.0f, 64, 64 );

		// Ground across entire arena at z = 0.
		const float g0[3] = { -512.0f, -512.0f, 0.0f };
		const float g1[3] = {  512.0f, -512.0f, 0.0f };
		const float g2[3] = {  512.0f,  512.0f, 0.0f };
		const float g3[3] = { -512.0f,  512.0f, 0.0f };
		roof.RasterizeTriangle( g0, g1, g2 );
		roof.RasterizeTriangle( g0, g2, g3 );

		// Solid roof covering x in [0, 512], y in [-512, 512] at z = 200.
		const float r0[3] = {   0.0f, -512.0f, 200.0f };
		const float r1[3] = { 512.0f, -512.0f, 200.0f };
		const float r2[3] = { 512.0f,  512.0f, 200.0f };
		const float r3[3] = {   0.0f,  512.0f, 200.0f };
		roof.RasterizeTriangle( r0, r1, r2 );
		roof.RasterizeTriangle( r0, r2, r3 );

		CHECK( roof.IsUnderRoof( 200.0f, 0.0f, 100.0f ) );
		CHECK( !roof.IsUnderRoof( 200.0f, 0.0f, 250.0f ) );
		CHECK( !roof.IsUnderRoof( -200.0f, 0.0f, 100.0f ) );

		WeatherCloudConfig cfg{};
		cfg.count = 4096;
		cfg.boxHalf[0] = 500.0f;
		cfg.boxHalf[1] = 500.0f;
		cfg.boxHalf[2] = 350.0f;
		cfg.gravity = 2000.0f;
		cfg.width = 1.2f;
		cfg.height = 60.0f;
		cfg.orientWithVelocity = true;
		cfg.additive = true;

		WeatherCloudSim sim;
		sim.Init( cfg, 0x12345678u );

		// Camera at (0, -250, 80) looking along +Y so both x < 0 (open) and x > 0 (roofed) are in front.
		const float camPos[3] = { 0.0f, -250.0f, 80.0f };
		const float camFwd[3] = { 0.0f, 1.0f, 0.0f };
		const float globalWind[3] = { 0.0f, 0.0f, 0.0f };
		std::vector<df3::fx::GpuFxInstance> instances;

		uint32_t underRoofHits = 0;
		uint32_t openHalfHits = 0;
		uint32_t aboveRoofHits = 0;

		for ( int frame = 0; frame < 10; ++frame ) {
			sim.StepAndBuildInstances( 0.016f, camPos, camFwd, globalWind, nullptr, 0, roof, 0.0f, false, instances );
			for ( const df3::fx::GpuFxInstance &inst : instances ) {
				const float px = inst.posRadius[0];
				const float pz = inst.posRadius[2];
				if ( px > 16.0f && px < 496.0f && pz < 194.0f ) {
					++underRoofHits;
				}
				if ( px < -16.0f && px > -496.0f && pz > 8.0f && pz < 194.0f ) {
					++openHalfHits;
				}
				if ( px > 16.0f && px < 496.0f && pz > 208.0f ) {
					++aboveRoofHits;
				}
			}
		}

		CHECK( underRoofHits == 0 );
		CHECK( openHalfHits > 200 );
		CHECK( aboveRoofHits > 100 );
	}

	// 2. Local wind zones apply only inside their AABB.
	{
		LocalWindZone z{};
		z.mins[0] = -100.0f; z.mins[1] = -100.0f; z.mins[2] = 0.0f;
		z.maxs[0] =  100.0f; z.maxs[1] =  100.0f; z.maxs[2] = 200.0f;
		z.velocity[0] = 1200.0f; z.velocity[1] = -300.0f; z.velocity[2] = 0.0f;

		const float globalW[3] = { 50.0f, 100.0f, 0.0f };
		const float inside[3] = { 0.0f, 0.0f, 50.0f };
		const float outside[3] = { 250.0f, 0.0f, 50.0f };
		float outIn[3] = {}, outOut[3] = {};
		EvalWindAt( inside, globalW, &z, 1, outIn );
		EvalWindAt( outside, globalW, &z, 1, outOut );

		CHECK( std::fabs( outIn[0] - 1250.0f ) < 1e-3f );
		CHECK( std::fabs( outIn[1] - ( -200.0f ) ) < 1e-3f );
		CHECK( std::fabs( outOut[0] - 50.0f ) < 1e-3f );
		CHECK( std::fabs( outOut[1] - 100.0f ) < 1e-3f );
	}

	// 3. DFW ROOF chunk baker + WriteBytes/ReadBytes round-trip + sky-less fixture fallback.
	{
		dfw::World w{};
		w.hasSky = true;
		dfw::Material matSolid{};
		matSolid.name = "textures/test/concrete";
		w.materials.push_back( matSolid );

		// Ground [-256..256] at z = 0, roof [0..256] at z = 180.
		w.clusters.push_back( MakeHorizontalQuadCluster( 0, 0, -256.0f, -256.0f, 256.0f, 256.0f, 0.0f ) );
		w.clusters.push_back( MakeHorizontalQuadCluster( 0, 0, 0.0f, -256.0f, 256.0f, 256.0f, 180.0f ) );

		dfw::Model worldMod{};
		worldMod.firstCluster = 0;
		worldMod.clusterCount = static_cast<uint32_t>( w.clusters.size() );
		w.models.push_back( worldMod );

		dfw::BuildRoofDepthMap( w, w.roof, 64, true );
		CHECK( w.roof.width >= 32 && w.roof.height >= 32 );
		CHECK( w.roof.roofZ.size() == static_cast<size_t>( w.roof.width ) * static_cast<size_t>( w.roof.height ) );

		std::vector<uint8_t> bytes;
		std::string err;
		CHECK( dfw::WriteBytes( w, bytes, err ) );

		dfw::World loaded{};
		std::vector<std::string> warnings;
		CHECK( dfw::ReadBytes( bytes.data(), bytes.size(), loaded, err, &warnings ) );
		CHECK( warnings.empty() );
		CHECK( loaded.roof.width == w.roof.width && loaded.roof.height == w.roof.height );

		RoofDepthSampler sampler;
		sampler.SetFromDfw( &loaded.roof );
		CHECK( sampler.IsValid() );
		CHECK( sampler.IsUnderRoof( 128.0f, 0.0f, 90.0f ) );
		CHECK( !sampler.IsUnderRoof( 128.0f, 0.0f, 220.0f ) );
		CHECK( !sampler.IsUnderRoof( -128.0f, 0.0f, 90.0f ) );

		// Sky-less indoor fixture (e.g. df3_room) leaves roof empty so smokeweather remains open.
		w.hasSky = false;
		dfw::RoofDepthData emptyRoof{};
		dfw::BuildRoofDepthMap( w, emptyRoof, 64, true );
		CHECK( emptyRoof.width == 0 && emptyRoof.height == 0 );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "weather_roof_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
