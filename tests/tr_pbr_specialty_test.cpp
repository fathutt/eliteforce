#include "render/vulkan/tr_pbr_specialty.h"

#include <cmath>
#include <cstdio>
#include <vector>

namespace {

int g_failures = 0;

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++g_failures;
	}
}

bool Near( float a, float b, float eps = 1e-3f ) {
	return std::fabs( a - b ) <= eps;
}

void TestParallaxIbl() {
	using namespace df3::pbr_specialty;
	const float probe[3] = { 0.0f, 0.0f, 0.0f };
	const float refl[3]  = { 1.0f, 0.0f, 0.0f };
	float out[3] = {};

	// At probe center, reflection direction is unchanged.
	const float atCenter[3] = { 0.0f, 0.0f, 0.0f };
	ParallaxCorrectReflectionDir( atCenter, refl, probe, 256.0f, out );
	Check( Near( out[0], 1.0f ) && Near( out[1], 0.0f ) && Near( out[2], 0.0f ),
		"parallax at probe center preserves direction" );

	// Off-center along +Y looking along +X must bend reflection ray toward +Y wall intersection.
	const float offCenter[3] = { 0.0f, 128.0f, 0.0f };
	ParallaxCorrectReflectionDir( offCenter, refl, probe, 256.0f, out );
	Check( out[0] > 0.7f && out[1] > 0.45f && Near( out[2], 0.0f ),
		"off-center parallax tilts ray toward bounding sphere hit point" );
	const float len = std::sqrt( out[0] * out[0] + out[1] * out[1] + out[2] * out[2] );
	Check( Near( len, 1.0f, 1e-4f ), "parallax output is unit length" );

	// Zero radius (global sky IBL) is exact identity.
	ParallaxCorrectReflectionDir( offCenter, refl, probe, 0.0f, out );
	Check( Near( out[0], 1.0f ) && Near( out[1], 0.0f ), "zero radius disables parallax" );

	// Outside probe sphere gracefully falls back to input reflection without NaN.
	const float outside[3] = { 400.0f, 400.0f, 0.0f };
	ParallaxCorrectReflectionDir( outside, refl, probe, 256.0f, out );
	Check( std::isfinite( out[0] ) && Near( out[0], 1.0f ) && Near( out[1], 0.0f ),
		"outside sphere falls back cleanly" );
}

void TestDeckAlertModes() {
	using namespace df3::pbr_specialty;

	// Normal mode is exact zero-cost identity.
	const DeckAlertEval norm = EvaluateDeckAlert( DeckAlertMode::Normal, 1.0f, 3.5f );
	Check( Near( norm.washRgb[0], 0.0f ) && Near( norm.ambientDim, 0.0f ) && Near( norm.pulseLightRadius, 0.0f ),
		"normal mode produces zero wash and zero dim" );

	// Red Alert produces crimson wash, slight ambient dim, and pulsing beacon light.
	float maxRedWash = 0.0f, minRedWash = 10.0f;
	float maxBeacon = 0.0f;
	for ( int i = 0; i < 40; ++i ) {
		const DeckAlertEval red = EvaluateDeckAlert( DeckAlertMode::Red, 1.0f, i * 0.05f );
		Check( red.washRgb[0] >= red.washRgb[1] && red.washRgb[0] >= red.washRgb[2],
			"red alert wash is crimson-dominant" );
		Check( red.ambientDim > 0.02f && red.ambientDim < 0.35f,
			"red alert mildly dims deck ambient" );
		maxRedWash = ( red.washRgb[0] > maxRedWash ) ? red.washRgb[0] : maxRedWash;
		minRedWash = ( red.washRgb[0] < minRedWash ) ? red.washRgb[0] : minRedWash;
		maxBeacon  = ( red.pulseLightRgb[0] > maxBeacon ) ? red.pulseLightRgb[0] : maxBeacon;
	}
	Check( maxRedWash > minRedWash + 0.05f, "red alert wash pulses over time" );
	Check( maxBeacon > 0.25f, "red alert drives pulsing beacon light" );

	// Caution / Yellow Alert is amber-dominant.
	const DeckAlertEval yel = EvaluateDeckAlert( DeckAlertMode::Caution, 1.0f, 0.4f );
	Check( yel.washRgb[0] > yel.washRgb[2] && yel.washRgb[1] > yel.washRgb[2],
		"yellow alert wash is amber" );

	// Blackout / Emergency strongly dims deck ambient and reduces terminal bounce scale.
	const DeckAlertEval blk = EvaluateDeckAlert( DeckAlertMode::Blackout, 1.0f, 1.0f );
	Check( blk.ambientDim > 0.45f && blk.ambientDim <= 0.72f, "blackout dims ambient strongly" );
	Check( blk.screenLightScale < 0.65f && blk.screenLightScale > 0.15f, "blackout dims screen bounce lights" );
}

void TestDualLobeSssAndCornea() {
	using namespace df3::pbr_specialty;
	const float diff[3] = { 0.8f, 0.6f, 0.5f };
	const float tint[3] = { 0.88f, 0.30f, 0.16f };
	float sssTerm[3] = {}, sssFront[3] = {}, sssOff[3] = {};

	ComputeDualLobeSubsurface( diff, tint, 0.0f, 0.0f, 0.0f, sssOff );
	Check( Near( sssOff[0], 0.0f ) && Near( sssOff[1], 0.0f ) && Near( sssOff[2], 0.0f ),
		"sss strength 0 produces zero scatter" );

	ComputeDualLobeSubsurface( diff, tint, 0.55f, 0.0f, 0.0f, sssTerm );
	ComputeDualLobeSubsurface( diff, tint, 0.55f, 0.95f, 0.0f, sssFront );
	Check( sssTerm[0] > sssTerm[2] * 2.0f && sssTerm[0] > 0.02f,
		"shadow terminator receives warm dermal scatter" );
	Check( sssTerm[0] > sssFront[0] * 2.0f,
		"scatter peaks across shadow terminator rather than washing out direct front light" );

	// Cornea mask: dedicated eye shader = 1, merged face atlas eye (r=0.07) ~= 1, skin (r=0.55) == 0.
	Check( Near( ComputeCorneaMask( 1.0f, 0.55f ), 1.0f ), "explicit eye shader gets full cornea mask" );
	Check( ComputeCorneaMask( 0.5f, 0.07f ) > 0.95f, "merged face atlas glossy eye gets cornea mask" );
	Check( Near( ComputeCorneaMask( 0.5f, 0.55f ), 0.0f ), "skin roughness on face atlas gets zero cornea mask" );
	Check( Near( ComputeCorneaMask( 0.0f, 0.07f ), 0.0f ), "non-character glossy metal gets zero cornea mask" );
}

void TestTacticalScanAndClassifier() {
	using namespace df3::pbr_specialty;
	float r0 = 0.0f, e0 = 0.0f, rMid = 0.0f, eMid = 0.0f, rEnd = 0.0f, eEnd = 0.0f;
	EvaluateTacticalScanWave( 0.0f, 0.0f, r0, e0 );
	Check( Near( r0, 0.0f ) && Near( e0, 0.0f ), "inactive scan wave outputs zero" );

	EvaluateTacticalScanWave( 1.3f, 1.0f, rMid, eMid );
	EvaluateTacticalScanWave( 2.55f, 1.0f, rEnd, eEnd );
	Check( rMid > 200.0f && rMid < 500.0f && eMid > 0.85f, "mid-cycle scan wave expands with high intensity" );
	Check( rEnd > rMid && eEnd < eMid, "end-of-cycle scan wave fades out smoothly before wrapping" );

	bool isSkin = false, isEye = false;
	ClassifySurfaceSpecialty( "models/char/hazardteam/munro/head", isSkin, isEye );
	Check( isSkin && !isEye, "character head classified as skin" );

	ClassifySurfaceSpecialty( "evo-franklin-eyes", isSkin, isEye );
	Check( !isSkin && isEye, "character eyes classified as eye" );

	ClassifySurfaceSpecialty( "shared/texture/hair/eyelash_dark", isSkin, isEye );
	Check( !isSkin && !isEye, "eyelash excluded from eye/skin" );

	ClassifySurfaceSpecialty( "efx/target/bullseye-base", isSkin, isEye );
	Check( !isSkin && !isEye, "bullseye excluded from eye/skin" );

	ClassifySurfaceSpecialty( "waterfallhead", isSkin, isEye );
	Check( !isSkin && !isEye, "waterfallhead excluded from skin" );

	// Spatial merging deduplicates clusters on the same console.
	std::vector<ScreenLightCandidate> in;
	in.push_back( { { 100.0f, 200.0f, 40.0f }, { 0.4f, 0.7f, 1.0f }, 112.0f } );
	in.push_back( { { 116.0f, 208.0f, 44.0f }, { 0.6f, 0.7f, 0.8f }, 112.0f } );
	in.push_back( { { 400.0f, 200.0f, 40.0f }, { 1.0f, 0.6f, 0.2f }, 112.0f } );
	std::vector<ScreenLightCandidate> merged;
	MergeScreenLightCandidates( in, 72.0f, merged );
	Check( merged.size() == 2, "nearby console clusters merge while distant consoles stay separate" );
	if ( merged.size() == 2 ) {
		Check( Near( merged[0].origin[0], 108.0f ) && Near( merged[0].origin[1], 204.0f ),
			"merged cluster averages origin" );
	}
}

void TestSpaceThreePointLight() {
	using namespace df3::pbr_specialty;
	SpaceLightRigInput rig{};
	rig.isSkyPortal = true;
	rig.explicitEnable = false;

	// Pitch-black skyportal lightgrid triggers 3-point space rig automatically.
	float amb[3] = { 0.0f, 0.0f, 0.0f };
	float dir[3] = { 0.0f, 0.0f, 0.0f };
	float ldir[3] = { 0.0f, 0.0f, 1.0f };
	Check( ApplySpaceThreePointLight( rig, amb, dir, ldir ), "dark skyportal receives 3-point space rig" );
	Check( dir[0] > 180.0f && amb[2] > amb[0], "space rig provides warm key starlight and cool nebula fill" );

	// Already-lit skyportal lightgrid is left untouched when explicitEnable == false.
	float litAmb[3] = { 60.0f, 60.0f, 60.0f };
	float litDir[3] = { 90.0f, 90.0f, 90.0f };
	Check( !ApplySpaceThreePointLight( rig, litAmb, litDir, ldir ), "lit skyportal preserves baked lightgrid" );

	// Explicit per-shot space light rig overrides regardless of prior grid values.
	rig.explicitEnable = true;
	rig.keyColor[0] = 2.0f; rig.keyColor[1] = 1.0f; rig.keyColor[2] = 0.5f;
	Check( ApplySpaceThreePointLight( rig, litAmb, litDir, ldir ), "explicit shot space rig overrides light" );
	Check( litDir[0] > litDir[2] * 3.0f, "explicit shot key color propagates accurately" );
}

} // namespace

int main() {
	TestParallaxIbl();
	TestDeckAlertModes();
	TestDualLobeSssAndCornea();
	TestTacticalScanAndClassifier();
	TestSpaceThreePointLight();

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "tr_pbr_specialty_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "tr_pbr_specialty_test: PASS\n" );
	return 0;
}
