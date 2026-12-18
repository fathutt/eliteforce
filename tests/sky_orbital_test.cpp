// SKY-15: Unit tests for procedural orbital planet sky math & presets
// (ray-sphere intersection, terminator, Fresnel atmosphere, exterior limb halo,
// planetary rings + planet shadow, and generic preset resolution).

#include "render/vulkan/tr_sky_orbital.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace df3::sky_orbital;

#define CHECK(cond)                                                             \
	do {                                                                        \
		if (!(cond)) {                                                          \
			std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			std::exit(1);                                                       \
		}                                                                       \
	} while (0)

static void TestPlanetCenterAndRaySphere() {
	const float dir[3] = { 1.0f, 0.0f, 0.0f };
	float center[3];
	ComputePlanetCenter( dir, 30.0f, center );
	// sin(30 deg) == 0.5 -> distance == 2.0 planet radii.
	CHECK( std::fabs( center[0] - 2.0f ) < 1e-4f );
	CHECK( std::fabs( center[1] ) < 1e-6f && std::fabs( center[2] ) < 1e-6f );

	const float org[3] = { 0.0f, 0.0f, 0.0f };
	float t0 = 0.0f, t1 = 0.0f;
	// Direct center hit: tNear = 1.0, tFar = 3.0.
	CHECK( SolveRaySphere( org, dir, center, 1.0f, t0, t1 ) );
	CHECK( std::fabs( t0 - 1.0f ) < 1e-4f && std::fabs( t1 - 3.0f ) < 1e-4f );

	// Ray just inside 30 deg (28 deg) hits; ray outside (32 deg) misses.
	const float rIn = 28.0f * kDegToRad;
	const float rayIn[3] = { std::cos( rIn ), std::sin( rIn ), 0.0f };
	CHECK( SolveRaySphere( org, rayIn, center, 1.0f, t0, t1 ) );

	const float rOut = 32.0f * kDegToRad;
	const float rayOut[3] = { std::cos( rOut ), std::sin( rOut ), 0.0f };
	CHECK( !SolveRaySphere( org, rayOut, center, 1.0f, t0, t1 ) );
}

static void TestTerminatorAndAtmosphere() {
	const float sun[3] = { 1.0f, 0.0f, 0.0f };
	const float nDay[3] = { 1.0f, 0.0f, 0.0f };
	const float nTwil[3] = { 0.0f, 1.0f, 0.0f };
	const float nNight[3] = { -1.0f, 0.0f, 0.0f };

	const float lDay = EvalTerminator( nDay, sun, 0.14f );
	const float lTwil = EvalTerminator( nTwil, sun, 0.14f );
	const float lNight = EvalTerminator( nNight, sun, 0.14f );
	CHECK( lDay > 0.99f );
	CHECK( lTwil > 0.1f && lTwil < 0.9f );
	CHECK( lNight < 0.01f );

	// Fresnel atmosphere rim peaks at grazing limb vs sub-observer center, and sunlit > night.
	const float viewDir[3] = { 1.0f, 0.0f, 0.0f }; // looking along +X
	const float nCenter[3] = { -1.0f, 0.0f, 0.0f };
	const float nLimbDay[3] = { -0.15f, 0.9887f, 0.0f };
	const float nLimbNight[3] = { -0.15f, -0.9887f, 0.0f };
	const float sunSide[3] = { 0.0f, 1.0f, 0.0f };

	const float fCenter = EvalAtmosphereFresnel( viewDir, nCenter, sunSide, 1.0f );
	const float fLimbDay = EvalAtmosphereFresnel( viewDir, nLimbDay, sunSide, 1.0f );
	const float fLimbNight = EvalAtmosphereFresnel( viewDir, nLimbNight, sunSide, 1.0f );
	CHECK( fLimbDay > fCenter * 5.0f );
	CHECK( fLimbDay > fLimbNight * 10.0f );

	// Exterior atmosphere halo: non-zero just outside 30 deg limb, zero well outside shell.
	float center[3];
	const float pDir[3] = { 1.0f, 0.0f, 0.0f };
	ComputePlanetCenter( pDir, 30.0f, center );
	const float rHalo = 30.8f * kDegToRad;
	const float rayHalo[3] = { std::cos( rHalo ), std::sin( rHalo ), 0.0f };
	const float rFar = 40.0f * kDegToRad;
	const float rayFar[3] = { std::cos( rFar ), std::sin( rFar ), 0.0f };
	const float haloNear = EvalExteriorAtmosphere( rayHalo, center, 1.07f, sunSide, 1.0f );
	const float haloFar = EvalExteriorAtmosphere( rayFar, center, 1.07f, sunSide, 1.0f );
	CHECK( haloNear > 0.05f );
	CHECK( haloFar == 0.0f );
}

static void TestRingsAndShadow() {
	// Planet centered at (3, 0, -1), horizontal ring plane normal = (0, 0, 1).
	const float centerZ[3] = { 3.0f, 0.0f, -1.0f };
	const float ringN[3] = { 0.0f, 0.0f, 1.0f };
	const float sunFront[3] = { -1.0f, 0.0f, 0.0f };
	const float sunBehind[3] = { 1.0f, 0.0f, 0.0f };

	// Tilted ray hitting ring at (3, 1.8, -1) -> radius = 1.8 in [1.35, 2.35].
	float rayLit[3] = { 3.0f, 1.8f, -1.0f };
	NormalizeOrDefault( rayLit, rayLit, 1.0f, 0.0f, 0.0f );

	float t = 0.0f, radial = 0.0f;
	bool inShadow = false;
	CHECK( SolveRayRing( rayLit, centerZ, ringN, 1.35f, 2.35f, sunFront, t, radial, inShadow ) );
	CHECK( t > 0.0f && radial > 0.4f && radial < 0.5f && !inShadow );

	// Ray hitting ring behind planet at (4.8, 0, -1) with sun from -X -> occluded by planet!
	float rayShadow[3] = { 4.8f, 0.0f, -1.0f };
	NormalizeOrDefault( rayShadow, rayShadow, 1.0f, 0.0f, 0.0f );
	CHECK( SolveRayRing( rayShadow, centerZ, ringN, 1.35f, 2.35f, sunFront, t, radial, inShadow ) );
	CHECK( inShadow );

	// Same ring point with sun from +X -> sunlit!
	CHECK( SolveRayRing( rayShadow, centerZ, ringN, 1.35f, 2.35f, sunBehind, t, radial, inShadow ) );
	CHECK( !inShadow );
}

static void TestPresets() {
	const char *names[] = { "gas_amber", "ecumenopolis", "gas_teal", "arid_red", "terrestrial" };
	for ( const char *name : names ) {
		OrbitalParams p{};
		CHECK( ResolvePreset( name, p ) );
		const float dLen = std::sqrt( p.dir[0] * p.dir[0] + p.dir[1] * p.dir[1] + p.dir[2] * p.dir[2] );
		CHECK( std::fabs( dLen - 1.0f ) < 1e-4f );
		CHECK( p.angularRadiusDeg >= 10.0f && p.angularRadiusDeg <= 60.0f );
		CHECK( p.atmoThickness > 0.0f );
	}
	OrbitalParams dummy{};
	CHECK( !ResolvePreset( "nonexistent_preset", dummy ) );
}

int main() {
	TestPlanetCenterAndRaySphere();
	TestTerminatorAndAtmosphere();
	TestRingsAndShadow();
	TestPresets();
	std::printf( "sky_orbital_test: PASS\n" );
	return 0;
}
