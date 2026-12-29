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

static void TestEvalOrbitalSkySample() {
	OrbitalParams p{};
	p.dir[0] = 0.0f; p.dir[1] = 1.0f; p.dir[2] = 0.0f; // planet centered along +Y
	p.angularRadiusDeg = 20.0f;
	p.atmoRatio = 1.08f;
	p.atmoColor[0] = 1.00f; p.atmoColor[1] = 0.46f; p.atmoColor[2] = 0.16f;
	p.atmoThickness = 1.20f;
	p.surfaceColorA[0] = 0.90f; p.surfaceColorA[1] = 0.42f; p.surfaceColorA[2] = 0.15f;
	p.surfaceColorB[0] = 0.44f; p.surfaceColorB[1] = 0.13f; p.surfaceColorB[2] = 0.05f;
	// Sun directly from +X (exact half-lit quarter phase): +X limb is bright day, -X limb is deep night.
	p.sunDir[0] = 1.0f; p.sunDir[1] = 0.0f; p.sunDir[2] = 0.0f;
	p.sunColor[0] = 1.2f; p.sunColor[1] = 0.9f; p.sunColor[2] = 0.6f;
	p.style = static_cast<uint32_t>( PlanetStyle::GasGiant );

	const float baseSky[3] = { 0.01f, 0.016f, 0.036f };

	// 1. Ray hitting sunlit (+X) hemisphere of planet must emit warm orange radiance >> baseSky.
	const float angDay = 15.0f * kDegToRad;
	const float rayDay[3] = { std::sin( angDay ), std::cos( angDay ), 0.0f };
	float rgbDay[3] = {};
	EvalOrbitalSkySample( rayDay, p, baseSky, rgbDay );
	CHECK( rgbDay[0] > 0.25f && rgbDay[0] > rgbDay[2] * 3.0f );

	// 2. Ray hitting dark (-X) hemisphere behind terminator must be much dimmer than day side.
	const float rayNight[3] = { -std::sin( angDay ), std::cos( angDay ), 0.0f };
	float rgbNight[3] = {};
	EvalOrbitalSkySample( rayNight, p, baseSky, rgbNight );
	CHECK( rgbDay[0] > rgbNight[0] * 4.0f );

	// 3. Ray just outside the sunlit limb (20.5 deg) picks up exterior atmosphere halo above baseSky.
	const float angHalo = 20.5f * kDegToRad;
	const float rayHalo[3] = { std::sin( angHalo ), std::cos( angHalo ), 0.0f };
	float rgbHalo[3] = {};
	EvalOrbitalSkySample( rayHalo, p, baseSky, rgbHalo );
	CHECK( rgbHalo[0] > baseSky[0] + 0.08f );

	// 4. Ray far away from planet (-Y) preserves the night sky gradient untouched.
	const float rayAway[3] = { 0.0f, -1.0f, 0.0f };
	float rgbAway[3] = {};
	EvalOrbitalSkySample( rayAway, p, baseSky, rgbAway );
	CHECK( std::fabs( rgbAway[0] - baseSky[0] ) < 1e-4f &&
	       std::fabs( rgbAway[1] - baseSky[1] ) < 1e-4f &&
	       std::fabs( rgbAway[2] - baseSky[2] ) < 1e-4f );
	// 5. ENG-57: detached cloud shadow & daytime aerial perspective overlay invariants.
	{
		OrbitalParams crimson{};
		CHECK( ResolvePreset( "gas_crimson", crimson ) );
		CHECK( crimson.cloudCoverage > 0.4f && crimson.atmoRatio > 1.08f );
		OrbitalParams ice{};
		CHECK( ResolvePreset( "ice_moon", ice ) && ice.ringOuter > ice.ringInner );

		const float shClear = EvalDetachedCloudShadow( 0.0f, 0.8f );
		const float shDense = EvalDetachedCloudShadow( 1.0f, 0.8f );
		CHECK( std::fabs( shClear - 1.0f ) < 1e-5f );
		CHECK( shDense < 0.55f && shDense > 0.35f );

		const float hostDaySky[3] = { 0.25f, 0.45f, 0.85f };
		const float darkSide[3]   = { 0.01f, 0.01f, 0.01f };
		float outDay[3] = {}, outNight[3] = {};
		EvalGroundOverlayAerialBlend( hostDaySky, darkSide, 1.0f, outDay );
		EvalGroundOverlayAerialBlend( hostDaySky, darkSide, 0.0f, outNight );
		// Daytime blends dark side into blue sky; night preserves dark silhouette.
		CHECK( outDay[2] > 0.65f && outNight[2] < 0.02f );
	}
}

void TestDeepSpaceAndWarpStreaks() {
	OrbitalParams ds{}, bn{}, dq{}, wc{};
	CHECK( ResolvePreset( "deep_space", ds ) && !ds.hasPlanet && ds.starDensity > 1.0f );
	CHECK( ResolvePreset( "borg_nebula", bn ) && !bn.hasPlanet && bn.nebulaTint[1] > bn.nebulaTint[0] * 2.0f );
	CHECK( ResolvePreset( "delta_quadrant", dq ) && dq.hasPlanet && dq.ringOuter > dq.ringInner );
	CHECK( ResolvePreset( "warp_cruise", wc ) && !wc.hasPlanet && wc.warpSpeed > 0.5f );

	float zeroCenter[3] = { 9.0f, 9.0f, 9.0f };
	ComputePlanetCenter( ds.dir, 0.0f, zeroCenter );
	CHECK( zeroCenter[0] == 0.0f && zeroCenter[1] == 0.0f && zeroCenter[2] == 0.0f );

	// Warp basis orthonormality for axial and vertical flight axes.
	const float axes[2][3] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
	for ( const auto &ax : axes ) {
		float fwd[3], right[3], up[3];
		BuildWarpBasis( ax, fwd, right, up );
		const float lf = std::sqrt( fwd[0]*fwd[0] + fwd[1]*fwd[1] + fwd[2]*fwd[2] );
		const float lr = std::sqrt( right[0]*right[0] + right[1]*right[1] + right[2]*right[2] );
		const float lu = std::sqrt( up[0]*up[0] + up[1]*up[1] + up[2]*up[2] );
		const float dfr = fwd[0]*right[0] + fwd[1]*right[1] + fwd[2]*right[2];
		const float dfu = fwd[0]*up[0] + fwd[1]*up[1] + fwd[2]*up[2];
		CHECK( std::fabs( lf - 1.0f ) < 1e-4f && std::fabs( lr - 1.0f ) < 1e-4f && std::fabs( lu - 1.0f ) < 1e-4f );
		CHECK( std::fabs( dfr ) < 1e-4f && std::fabs( dfu ) < 1e-4f );
	}

	// Pole guard suppresses aliasing at the forward vanishing pole and peaks perpendicular to travel.
	const float warpDir[3] = { 1.0f, 0.0f, 0.0f };
	const float rayPole[3] = { 1.0f, 0.0f, 0.0f };
	const float raySide[3] = { 0.0f, 1.0f, 0.0f };
	CHECK( EvalWarpPoleAttenuation( raySide, warpDir, 0.0f ) == 0.0f );
	CHECK( EvalWarpPoleAttenuation( rayPole, warpDir, 0.8f ) < 0.01f );
	CHECK( EvalWarpPoleAttenuation( raySide, warpDir, 0.8f ) > 0.79f );
}

int main() {
	TestPlanetCenterAndRaySphere();
	TestTerminatorAndAtmosphere();
	TestRingsAndShadow();
	TestPresets();
	TestEvalOrbitalSkySample();
	TestDeepSpaceAndWarpStreaks();
	std::printf( "sky_orbital_test: PASS\n" );
	return 0;
}
