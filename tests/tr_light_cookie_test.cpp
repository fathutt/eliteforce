#include "render/vulkan/tr_light_cookie.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

using namespace df3::light_cookie;

static int g_failures = 0;

#define EXPECT_TRUE( cond ) \
	do { \
		if ( !( cond ) ) { \
			std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
			++g_failures; \
		} \
	} while ( 0 )

#define EXPECT_NEAR( a, b, eps ) \
	do { \
		const float _a = ( a ); \
		const float _b = ( b ); \
		if ( std::fabs( _a - _b ) > ( eps ) ) { \
			std::fprintf( stderr, "FAIL %s:%d: |%g - %g| > %g\n", __FILE__, __LINE__, _a, _b, ( eps ) ); \
			++g_failures; \
		} \
	} while ( 0 )

static void TestParseNames( void ) {
	EXPECT_TRUE( ParseCookieName( nullptr ) == CookieType::None );
	EXPECT_TRUE( ParseCookieName( "" ) == CookieType::None );
	EXPECT_TRUE( ParseCookieName( "unknown" ) == CookieType::None );
	EXPECT_TRUE( ParseCookieName( "grate" ) == CookieType::Grate );
	EXPECT_TRUE( ParseCookieName( "GRATE" ) == CookieType::Grate );
	EXPECT_TRUE( ParseCookieName( "blinds" ) == CookieType::Blinds );
	EXPECT_TRUE( ParseCookieName( "fan" ) == CookieType::Fan );
	EXPECT_TRUE( ParseCookieName( "caustics" ) == CookieType::Caustics );
	EXPECT_TRUE( ParseCookieName( "imperial" ) == CookieType::Imperial );
	EXPECT_TRUE( ParseCookieName( "spot" ) == CookieType::Spot );
	EXPECT_TRUE( ParseCookieName( "3" ) == CookieType::Fan );
}

static void TestBasisOrthonormal( void ) {
	const float cases[][3] = {
		{ 0.0f, 0.0f, -1.0f },
		{ 0.0f, 0.0f,  1.0f },
		{ 1.0f, 0.0f,  0.0f },
		{ 0.3f, -0.7f, 0.5f },
		{ 0.0f, 0.0f,  0.0f }, // degenerate fallback
	};
	for ( const auto &c : cases ) {
		float dir[3], right[3];
		BuildCookieBasis( c, dir, right );
		const float lenD = std::sqrt( dir[0]*dir[0] + dir[1]*dir[1] + dir[2]*dir[2] );
		const float lenR = std::sqrt( right[0]*right[0] + right[1]*right[1] + right[2]*right[2] );
		const float dotDR = dir[0]*right[0] + dir[1]*right[1] + dir[2]*right[2];
		EXPECT_NEAR( lenD, 1.0f, 1e-4f );
		EXPECT_NEAR( lenR, 1.0f, 1e-4f );
		EXPECT_NEAR( dotDR, 0.0f, 1e-4f );
	}
}

static void TestNoneIsIdentity( void ) {
	CookieDesc desc;
	desc.type = CookieType::None;
	float cDir[4], cRight[4], cParams[4];
	PackCookieUniforms( desc, 2.5f, cDir, cRight, cParams );
	const float ray[3] = { 0.0f, 0.0f, -1.0f };
	EXPECT_NEAR( EvalCookieCpu( ray, cDir, cRight, cParams ), 1.0f, 1e-6f );
}

static void TestSpotConeCutoff( void ) {
	CookieDesc desc;
	desc.type = CookieType::Spot;
	desc.dir[0] = 0.0f; desc.dir[1] = 0.0f; desc.dir[2] = -1.0f;
	desc.coneDeg = 60.0f;
	desc.softness = 0.2f;
	desc.contrast = 1.0f;
	desc.scale = 1.0f;

	float cDir[4], cRight[4], cParams[4];
	PackCookieUniforms( desc, 0.0f, cDir, cRight, cParams );

	const float centerRay[3] = { 0.0f, 0.0f, -1.0f };
	const float outsideRay[3] = { 0.866f, 0.0f, -0.5f }; // 60 deg from center (> 30 deg half angle)
	const float behindRay[3] = { 0.0f, 0.0f, 1.0f };

	EXPECT_TRUE( EvalCookieCpu( centerRay, cDir, cRight, cParams ) > 0.90f );
	EXPECT_NEAR( EvalCookieCpu( outsideRay, cDir, cRight, cParams ), 0.0f, 1e-4f );
	EXPECT_NEAR( EvalCookieCpu( behindRay, cDir, cRight, cParams ), 0.0f, 1e-4f );
}

static void TestPatternsModulateAndAnimate( void ) {
	// Grate must produce both bright openings and dark bars.
	{
		CookieDesc desc;
		desc.type = CookieType::Grate;
		desc.scale = 2.0f;
		desc.contrast = 1.0f;
		float cDir[4], cRight[4], cParams[4];
		PackCookieUniforms( desc, 0.0f, cDir, cRight, cParams );

		float minV = 10.0f, maxV = -10.0f;
		for ( int i = 0; i < 40; ++i ) {
			const float a = -0.5f + 1.0f * ( static_cast<float>( i ) / 39.0f );
			float ray[3] = { a, 0.1f, -1.0f };
			const float len = std::sqrt( ray[0]*ray[0] + ray[1]*ray[1] + ray[2]*ray[2] );
			ray[0] /= len; ray[1] /= len; ray[2] /= len;
			const float v = EvalCookieCpu( ray, cDir, cRight, cParams );
			minV = std::min( minV, v );
			maxV = std::max( maxV, v );
		}
		EXPECT_TRUE( minV < 0.15f );
		EXPECT_TRUE( maxV > 0.85f );
	}

	// Fan blades must rotate over time at an off-axis ray (4 blades => period pi/2).
	{
		CookieDesc desc;
		desc.type = CookieType::Fan;
		desc.scale = 2.0f;
		desc.speed = 2.0f;
		desc.contrast = 1.0f;
		float cDir0[4], cRight0[4], cParams0[4];
		float cDir1[4], cRight1[4], cParams1[4];
		// phase = pi/8 -> sin(4*pi/8) = +1 (open gap); phase = 3*pi/8 -> sin(3*pi/2) = -1 (solid blade)
		PackCookieUniforms( desc, 0.19635f, cDir0, cRight0, cParams0 );
		PackCookieUniforms( desc, 0.58905f, cDir1, cRight1, cParams1 );

		float ray[3] = { 0.45f, 0.0f, -0.893f };
		const float v0 = EvalCookieCpu( ray, cDir0, cRight0, cParams0 );
		const float v1 = EvalCookieCpu( ray, cDir1, cRight1, cParams1 );
		EXPECT_TRUE( v0 > 0.85f );
		EXPECT_TRUE( v1 < 0.15f );
	}

	// Caustics must stay positive and produce bright filaments above 1.0.
	{
		CookieDesc desc;
		desc.type = CookieType::Caustics;
		desc.scale = 3.0f;
		desc.contrast = 0.85f;
		float cDir[4], cRight[4], cParams[4];
		PackCookieUniforms( desc, 1.2f, cDir, cRight, cParams );

		float minV = 10.0f, maxV = -10.0f;
		for ( int iy = 0; iy < 16; ++iy ) {
			for ( int ix = 0; ix < 16; ++ix ) {
				float ray[3] = { -0.5f + ix * 0.066f, -0.5f + iy * 0.066f, -1.0f };
				const float len = std::sqrt( ray[0]*ray[0] + ray[1]*ray[1] + ray[2]*ray[2] );
				ray[0] /= len; ray[1] /= len; ray[2] /= len;
				const float v = EvalCookieCpu( ray, cDir, cRight, cParams );
				minV = std::min( minV, v );
				maxV = std::max( maxV, v );
			}
		}
		EXPECT_TRUE( minV >= 0.35f );
		EXPECT_TRUE( maxV >= 1.15f );
	}
}

static void TestParseMapCookieLights( void ) {
	const char *ents = R"(
{
"classname" "worldspawn"
"message" "Test"
}
{
"classname" "light"
"origin" "10 20 30"
"light" "250"
}
{
"classname" "light"
"origin" "100 200 300"
"_color" "0.9 0.7 0.4"
"light" "420"
"cookie" "fan"
"cookie_scale" "2.5"
"cookie_speed" "1.8"
"cookie_angle" "90"
"cookie_dir" "0 0 -1"
}
{
"classname" "misc_gobo_light"
"origin" "-50 0 120"
"gobo" "caustics"
"angles" "90 0 0"
}
{
"classname" "light"
"origin" "300 -100 180"
"_color" "1.0 0.85 0.65"
"light" "500"
"volumetric" "1.75"
}
)";
	std::vector<MapCookieLight> lights;
	ParseMapCookieLights( ents, lights );
	EXPECT_TRUE( lights.size() == 3 );
	if ( lights.size() == 3 ) {
		EXPECT_TRUE( lights[0].cookie.type == CookieType::Fan );
		EXPECT_NEAR( lights[0].origin[0], 100.0f, 1e-4f );
		EXPECT_NEAR( lights[0].radius, 420.0f, 1e-4f );
		EXPECT_NEAR( lights[0].color[0], 0.9f, 1e-4f );
		EXPECT_NEAR( lights[0].cookie.scale, 2.5f, 1e-4f );
		EXPECT_NEAR( lights[0].cookie.coneDeg, 90.0f, 1e-4f );
		EXPECT_NEAR( lights[0].volumetric, 1.0f, 1e-4f ); // cookie lights default to volumetric=1.0

		EXPECT_TRUE( lights[1].cookie.type == CookieType::Caustics );
		EXPECT_NEAR( lights[1].cookie.dir[2], -1.0f, 1e-4f ); // pitch +90 => straight down

		EXPECT_TRUE( lights[2].cookie.type == CookieType::None );
		EXPECT_NEAR( lights[2].radius, 500.0f, 1e-4f );
		EXPECT_NEAR( lights[2].volumetric, 1.75f, 1e-4f );
	}
}

int main( void ) {
	TestParseNames();
	TestBasisOrthonormal();
	TestNoneIsIdentity();
	TestSpotConeCutoff();
	TestPatternsModulateAndAnimate();
	TestParseMapCookieLights();

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "tr_light_cookie_test: %d failure(s)\n", g_failures );
		return EXIT_FAILURE;
	}
	std::printf( "tr_light_cookie_test: PASS\n" );
	return EXIT_SUCCESS;
}
