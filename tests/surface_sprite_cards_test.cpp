#include "render/vulkan/tr_surface_sprite_cards.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace df3::surface_sprites;

static int g_failures = 0;

#define EXPECT_TRUE( cond ) \
	do { \
		if ( !( cond ) ) { \
			std::fprintf( stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond ); \
			++g_failures; \
		} \
	} while ( 0 )

static void TestIndexTableDisjointSlots( void ) {
	const CardIndexRange r1 = GetCardIndexRange( 1u );
	const CardIndexRange r2 = GetCardIndexRange( 2u );
	const CardIndexRange r3 = GetCardIndexRange( 3u );

	EXPECT_TRUE( r1.firstIndex == 0u && r1.indexCount == 6u );
	EXPECT_TRUE( r2.firstIndex == 6u && r2.indexCount == 12u );
	EXPECT_TRUE( r3.firstIndex == 18u && r3.indexCount == 18u );
	EXPECT_TRUE( r3.firstIndex + r3.indexCount == 36u );

	// Slot 0 for 1-card
	for ( uint32_t i = 0; i < r1.indexCount; ++i ) {
		const uint16_t v = kCardIndices[r1.firstIndex + i];
		EXPECT_TRUE( ( v >> 2 ) == 0u );
	}
	// Slots 1..2 for cross2
	for ( uint32_t i = 0; i < r2.indexCount; ++i ) {
		const uint16_t v = kCardIndices[r2.firstIndex + i];
		const uint32_t slot = v >> 2;
		EXPECT_TRUE( slot == 1u || slot == 2u );
	}
	// Slots 3..5 for star3
	for ( uint32_t i = 0; i < r3.indexCount; ++i ) {
		const uint16_t v = kCardIndices[r3.firstIndex + i];
		const uint32_t slot = v >> 2;
		EXPECT_TRUE( slot >= 3u && slot <= 5u );
	}
}

static void TestResolveCardCountRules( void ) {
	constexpr int kVertical = 1;
	constexpr int kOriented = 2;
	constexpr int kEffect   = 3;
	constexpr int kWeather  = 4;
	constexpr int kFlat     = 5;
	constexpr int kFacingDefault = 0;
	constexpr int kFacingUp      = 1;
	constexpr int kFacingNormal  = 2;

	// Plain vertical uses cvar default when material override is 0.
	EXPECT_TRUE( ResolveCardCount( kVertical, kFacingDefault, 0, 2, kVertical, kFacingDefault ) == 2u );
	EXPECT_TRUE( ResolveCardCount( kVertical, kFacingDefault, 0, 3, kVertical, kFacingDefault ) == 3u );
	EXPECT_TRUE( ResolveCardCount( kVertical, kFacingDefault, 0, 1, kVertical, kFacingDefault ) == 1u );

	// Material sscards override wins over cvar default (clamped 1..3).
	EXPECT_TRUE( ResolveCardCount( kVertical, kFacingDefault, 3, 1, kVertical, kFacingDefault ) == 3u );
	EXPECT_TRUE( ResolveCardCount( kVertical, kFacingDefault, 1, 3, kVertical, kFacingDefault ) == 1u );
	EXPECT_TRUE( ResolveCardCount( kVertical, kFacingDefault, 9, 2, kVertical, kFacingDefault ) == 3u );

	// Non-vertical or face-up/face-normal sprites MUST stay strictly 1-card.
	EXPECT_TRUE( ResolveCardCount( kOriented, kFacingDefault, 3, 3, kVertical, kFacingDefault ) == 1u );
	EXPECT_TRUE( ResolveCardCount( kEffect,   kFacingDefault, 3, 3, kVertical, kFacingDefault ) == 1u );
	EXPECT_TRUE( ResolveCardCount( kWeather,  kFacingDefault, 3, 3, kVertical, kFacingDefault ) == 1u );
	EXPECT_TRUE( ResolveCardCount( kFlat,     kFacingDefault, 3, 3, kVertical, kFacingDefault ) == 1u );
	EXPECT_TRUE( ResolveCardCount( kVertical, kFacingUp,      3, 3, kVertical, kFacingDefault ) == 1u );
	EXPECT_TRUE( ResolveCardCount( kVertical, kFacingNormal,  3, 3, kVertical, kFacingDefault ) == 1u );
}

static void TestConstColorNormalizationAndDirectionalShading( void ) {
	// 1. ENG-46 (BUG-14): byte constantColor (0..255) must normalize by 1/255.0f,
	//    never leaving values > 1.0 that clamp to white.
	const uint8_t darkGreen[4] = { 64, 128, 32, 255 };
	float rgb[3] = { 0.0f, 0.0f, 0.0f };
	ResolveConstSpriteColor( darkGreen, rgb );
	EXPECT_TRUE( std::fabs( rgb[0] - ( 64.0f / 255.0f ) ) < 1e-4f );
	EXPECT_TRUE( std::fabs( rgb[1] - ( 128.0f / 255.0f ) ) < 1e-4f );
	EXPECT_TRUE( std::fabs( rgb[2] - ( 32.0f / 255.0f ) ) < 1e-4f );

	// 2. Indoor (zero sun radiance) yields 0 directional modulation; moon & sun yield [0.55..0.85].
	const float noSun[3] = { 0.0f, 0.0f, 0.0f };
	const float moonSun[3] = { 0.045f, 0.058f, 0.088f };
	const float daySun[3] = { 1.2f, 1.1f, 0.9f };
	EXPECT_TRUE( ComputeSunDirectionalStrength( noSun ) == 0.0f );
	const float moonStr = ComputeSunDirectionalStrength( moonSun );
	const float dayStr = ComputeSunDirectionalStrength( daySun );
	EXPECT_TRUE( moonStr >= 0.55f && moonStr <= 0.80f );
	EXPECT_TRUE( dayStr > moonStr && dayStr <= 0.86f );

	// 3. Multi-card wrap diffuse: card facing sun is significantly brighter than back-facing card.
	const float cardY[2] = { 0.0f, 1.0f }; // horizontal normal along +/-X
	const float sunPosX[3] = { 0.8f, 0.0f, 0.6f };
	const float viewFromPosX[3] = { 100.0f, 0.0f, 20.0f }; // sees +X face (toward sun)
	const float viewFromNegX[3] = { -100.0f, 0.0f, 20.0f }; // sees -X face (shaded side, looking into sun)
	const float litSide = EvalMultiCardDirectionalFactor( cardY, viewFromPosX, sunPosX, 0.75f, 0.0f );
	const float backTip = EvalMultiCardDirectionalFactor( cardY, viewFromNegX, sunPosX, 0.75f, 0.0f );
	const float backRoot = EvalMultiCardDirectionalFactor( cardY, viewFromNegX, sunPosX, 0.75f, 1.0f );
	EXPECT_TRUE( litSide > backRoot + 0.25f );
	// Backlit translucency brightens upper blade tips when viewing into the sun/moon.
	EXPECT_TRUE( backTip > backRoot + 0.08f );
	// Zero directional strength stays strictly neutral 1.0.
	EXPECT_TRUE( std::fabs( EvalMultiCardDirectionalFactor( cardY, viewFromPosX, sunPosX, 0.0f, 0.0f ) - 1.0f ) < 1e-5f );
}

int main( void ) {
	TestIndexTableDisjointSlots();
	TestResolveCardCountRules();
	TestConstColorNormalizationAndDirectionalShading();

	if ( g_failures != 0 ) {
		std::fprintf( stderr, "surface_sprite_cards_test: %d failure(s)\n", g_failures );
		return EXIT_FAILURE;
	}
	std::printf( "surface_sprite_cards_test: PASS\n" );
	return EXIT_SUCCESS;
}
