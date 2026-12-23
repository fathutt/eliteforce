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

	// 4. ENG-31: Rain near-camera fade eliminates thick white lens streaks.
	{
		CHECK( EvalRainNearFade( 0.0f ) == 0.0f );
		CHECK( EvalRainNearFade( 20.0f ) == 0.0f );
		const float mid = EvalRainNearFade( 55.0f );
		CHECK( mid > 0.2f && mid < 0.85f );
		CHECK( EvalRainNearFade( 110.0f ) >= 0.999f );
	}

	// 5. ENG-31: Raindrop vs ignited lightsaber blade segment hit test.
	{
		RainSaberSegment blade{};
		blade.origin[0] = 0.0f; blade.origin[1] = 60.0f; blade.origin[2] = 40.0f;
		blade.dir[0]    = 0.0f; blade.dir[1]    =  0.0f; blade.dir[2]    =  1.0f;
		blade.length    = 40.0f;
		blade.radius    = 1.0f;

		const float hitP0[3] = { 1.5f, 60.0f, 70.0f };
		const float hitP1[3] = { 1.5f, 60.0f, 52.0f };
		float hitPos[3] = {};
		CHECK( TestRainSaberHit( hitP0, hitP1, blade, hitPos ) );
		CHECK( hitPos[2] >= 52.0f && hitPos[2] <= 70.0f );

		const float missP0[3] = { 40.0f, 60.0f, 70.0f };
		const float missP1[3] = { 40.0f, 60.0f, 52.0f };
		CHECK( !TestRainSaberHit( missP0, missP1, blade, hitPos ) );
	}

	// 6. ENG-31: Rain reacts with ground (splashes), water (ripples + splashes),
	//    and ignited lightsaber (steam + sizzle sparks), and catches nearby dlight tint.
	{
		RainSurfaceGrid grid;
		grid.Reset( 0.0f, 0.0f );
		for ( int iy = 0; iy < RainSurfaceGrid::kDim; ++iy ) {
			for ( int ix = 0; ix < RainSurfaceGrid::kDim; ++ix ) {
				// Left half: solid ground at z=0; right half: water at z=0.
				grid.SetCell( ix, iy, 0.0f, ( ix < RainSurfaceGrid::kDim / 2 ) ? SurfaceKind::Solid : SurfaceKind::Water );
			}
		}

		RainSaberSegment blade{};
		blade.origin[0] = 0.0f; blade.origin[1] = 90.0f; blade.origin[2] = 20.0f;
		blade.dir[0]    = 1.0f; blade.dir[1]    =  0.0f; blade.dir[2]    =  0.0f;
		blade.length    = 60.0f;
		blade.radius    = 2.0f;
		blade.color[0]  = 1.0f; blade.color[1] = 0.88f; blade.color[2] = 0.08f;

		RainLight saberLight{};
		saberLight.pos[0] = 30.0f; saberLight.pos[1] = 90.0f; saberLight.pos[2] = 20.0f;
		saberLight.radius = 240.0f;
		saberLight.color[0] = 1.0f; saberLight.color[1] = 0.88f; saberLight.color[2] = 0.10f;

		WeatherCloudConfig cfg{};
		cfg.count = 4096;
		cfg.boxHalf[0] = 300.0f; cfg.boxHalf[1] = 300.0f; cfg.boxHalf[2] = 220.0f;
		cfg.gravity = 2200.0f;
		cfg.width = 0.42f;
		cfg.height = 36.0f;
		cfg.color[0] = 0.68f; cfg.color[1] = 0.76f; cfg.color[2] = 0.86f; cfg.color[3] = 0.36f;
		cfg.orientWithVelocity = true;
		cfg.additive = false;
		cfg.isRain = true;

		WeatherCloudSim sim;
		sim.Init( cfg, 0xCAFEBABEu );

		const float camPos[3] = { 0.0f, 0.0f, 60.0f };
		const float camFwd[3] = { 0.0f, 1.0f, 0.0f };
		const float zeroWind[3] = { 0.0f, 0.0f, 0.0f };
		RoofDepthSampler emptyRoof;

		std::vector<df3::fx::GpuFxInstance> drops;
		std::vector<df3::fx::GpuFxInstance> alphaReact;
		std::vector<df3::fx::GpuFxInstance> addReact;
		std::vector<std::array<float, 3>> ripples;

		RainEnvInput env{};
		env.surfaces = &grid;
		env.sabers = &blade;
		env.saberCount = 1;
		env.lights = &saberLight;
		env.lightCount = 1;
		env.outAlphaReactions = &alphaReact;
		env.outAddReactions = &addReact;
		env.outWaterRipples = &ripples;

		size_t totalAlphaReact = 0;
		size_t totalAddReact = 0;
		size_t totalRipples = 0;
		bool sawWarmTintedDrop = false;
		bool sawCloseDrop = false;

		for ( int frame = 0; frame < 35; ++frame ) {
			env.timeSec = frame * 0.016f;
			alphaReact.clear();
			addReact.clear();
			ripples.clear();
			sim.StepAndBuildInstances( 0.016f, camPos, camFwd, zeroWind, nullptr, 0, emptyRoof, 0.0f, false, drops, &env );
			totalAlphaReact += alphaReact.size();
			totalAddReact += addReact.size();
			totalRipples += ripples.size();
			for ( const auto &d : drops ) {
				const float dx = d.posRadius[0] - camPos[0];
				const float dy = d.posRadius[1] - camPos[1];
				const float dz = d.posRadius[2] - camPos[2];
				if ( std::sqrt( dx * dx + dy * dy + dz * dz ) < 24.0f ) {
					sawCloseDrop = true;
				}
				// Yellow saber light should push R > B on drops close to the blade.
				if ( d.color[0] > d.color[2] * 1.15f ) {
					sawWarmTintedDrop = true;
				}
			}
		}

		CHECK( !sawCloseDrop );
		CHECK( sawWarmTintedDrop );
		CHECK( totalAlphaReact > 20 );
		CHECK( totalAddReact > 0 );
		CHECK( totalRipples > 0 );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "weather_roof_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
