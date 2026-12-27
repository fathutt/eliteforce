#include "render/vulkan/tr_material_overlay.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace df3::material_overlay;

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

static void TestInactiveZeroUniforms( void ) {
	float params[4] = { 1, 1, 1, 1 };
	float color[4]  = { 1, 1, 1, 1 };
	const uint8_t rgba[4] = { 255, 255, 255, 255 };

	BuildOverlayUniforms( 0, 255, rgba, 10.0f, 0.5f, params, color );
	for ( int i = 0; i < 4; ++i ) {
		EXPECT_NEAR( params[i], 0.0f, 1e-6f );
		EXPECT_NEAR( color[i], 0.0f, 1e-6f );
	}

	// Zero intensity must also disable overlay cleanly.
	params[0] = 9.0f;
	BuildOverlayUniforms( 1, 0, rgba, 10.0f, 0.5f, params, color );
	EXPECT_NEAR( params[0], 0.0f, 1e-6f );
	EXPECT_NEAR( params[1], 0.0f, 1e-6f );

	// Out-of-range mode must safely disable overlay.
	BuildOverlayUniforms( 99, 255, rgba, 10.0f, 0.5f, params, color );
	EXPECT_NEAR( params[0], 0.0f, 1e-6f );
}

static void TestAllModesHaveDistinctHdrPalettes( void ) {
	const uint8_t noTint[4] = { 0, 0, 0, 0 };
	for ( uint8_t m = 1; m <= 6; ++m ) {
		float params[4], color[4];
		BuildOverlayUniforms( m, 255, noTint, 4.2f, 1.0f, params, color );
		EXPECT_NEAR( params[0], static_cast<float>( m ), 1e-5f );
		EXPECT_NEAR( params[1], 1.0f, 1e-5f );
		EXPECT_NEAR( params[2], 4.2f, 1e-5f );
		EXPECT_NEAR( params[3], 1.0f, 1e-5f );
		const float maxC = std::max( color[0], std::max( color[1], color[2] ) );
		EXPECT_TRUE( maxC > 1.2f ); // HDR emissive ready for bloom & halation
		EXPECT_TRUE( color[3] >= 1.5f && color[3] <= 3.5f ); // valid Fresnel exponent
	}
}

static void TestCustomTintConversion( void ) {
	const uint8_t cyan[4] = { 0, 255, 255, 255 };
	float params[4], color[4];
	BuildOverlayUniforms( static_cast<uint8_t>( OverlayMode::Absorb ), 200, cyan, 1.0f, 0.0f, params, color );
	EXPECT_NEAR( color[0], 0.0f, 1e-5f );
	EXPECT_TRUE( color[1] > 1.5f );
	EXPECT_NEAR( color[1], color[2], 1e-4f );
}

static void TestCharacterOverlayPriority( void ) {
	// Empty state -> None.
	{
		CharacterStatusInput st;
		const OverlayRequest req = SelectCharacterOverlay( st );
		EXPECT_TRUE( req.mode == OverlayMode::None );
		EXPECT_TRUE( req.intensity == 0 );
	}

	// Shock overrides Force Protect.
	{
		CharacterStatusInput st;
		st.shocked = true;
		st.shockFade = 0.8f;
		st.forceProtect = true;
		const OverlayRequest req = SelectCharacterOverlay( st );
		EXPECT_TRUE( req.mode == OverlayMode::Shock );
		EXPECT_TRUE( req.intensity >= 200 );
	}

	// Protect + Absorb produces cyan custom tint.
	{
		CharacterStatusInput st;
		st.forceProtect = true;
		st.forceAbsorb = true;
		st.highForceLevel = true;
		const OverlayRequest req = SelectCharacterOverlay( st );
		EXPECT_TRUE( req.mode == OverlayMode::Absorb );
		EXPECT_TRUE( req.rgba[1] > 200 && req.rgba[2] > 200 );
	}

	// Scorch activates when no Force/shock effect overrides it.
	{
		CharacterStatusInput st;
		st.scorchFade = 0.65f;
		const OverlayRequest req = SelectCharacterOverlay( st );
		EXPECT_TRUE( req.mode == OverlayMode::Scorch );
		EXPECT_TRUE( req.intensity >= 160 );
	}
}

int main( void ) {
	TestInactiveZeroUniforms();
	TestAllModesHaveDistinctHdrPalettes();
	TestCustomTintConversion();
	TestCharacterOverlayPriority();

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "tr_material_overlay_test: %d failure(s)\n", g_failures );
		return EXIT_FAILURE;
	}
	std::printf( "tr_material_overlay_test: PASS\n" );
	return EXIT_SUCCESS;
}
