// ENG-58 & ENG-59: Unit tests for 3D tapered cone mesh builder, ion thruster
// palettes/flicker, and .dfw misc_thruster / misc_light_cone entity parser.

#include "render/vulkan/tr_thruster_mesh.h"

#include <cmath>
#include <cstdio>

namespace {

int g_failures = 0;

void Check( bool cond, const char *msg ) {
	if ( !cond ) {
		std::fprintf( stderr, "FAIL: %s\n", msg );
		++g_failures;
	}
}

void TestTaperedConeMesh() {
	using namespace df3::volumetric;
	const float origin[3] = { 10.0f, 20.0f, 30.0f };
	const float dir[3] = { 0.0f, 0.0f, -1.0f };
	TaperedConeMesh mesh{};
	Check( BuildTaperedConeMesh( origin, dir, 100.0f, 20.0f, 5.0f, mesh ), "valid tapered cone builds" );
	Check( mesh.numVerts == kMaxConeVerts && mesh.numIndices == kMaxConeIndices, "expected vertex/index counts" );

	// Every normal must be unit length and axialT in [0, 1].
	for ( int i = 0; i < mesh.numVerts; ++i ) {
		const float nx = mesh.normal[i][0];
		const float ny = mesh.normal[i][1];
		const float nz = mesh.normal[i][2];
		const float len = std::sqrt( nx * nx + ny * ny + nz * nz );
		Check( std::fabs( len - 1.0f ) < 1e-4f, "cone normal is unit length" );
		Check( mesh.axialT[i] >= 0.0f && mesh.axialT[i] <= 1.0f, "axialT in [0,1]" );
	}
	// First ring lies at origin z=30, last ring at z=-70.
	Check( std::fabs( mesh.pos[0][2] - 30.0f ) < 1e-3f, "ring 0 at nozzle origin" );
	Check( std::fabs( mesh.pos[mesh.numVerts - 1][2] - ( -70.0f ) ) < 1e-3f, "last ring at origin + dir * length" );

	// Degenerate zero-length cone fails cleanly.
	TaperedConeMesh bad{};
	Check( !BuildTaperedConeMesh( origin, dir, 0.0f, 10.0f, 2.0f, bad ), "zero length rejected" );
}

void TestPlumeMesh() {
	using namespace df3::volumetric;
	const float origin[3] = { 0.0f, 0.0f, 0.0f };
	const float dir[3] = { 1.0f, 0.0f, 0.0f };
	TaperedConeMesh mesh{};
	Check( BuildPlumeMesh( origin, dir, 120.0f, 16.0f, 2.5f, mesh ), "valid curved plume builds" );
	Check( mesh.numVerts == kMaxConeVerts && mesh.numIndices == kMaxConeIndices, "plume vertex/index counts" );
	for ( int i = 0; i < mesh.numVerts; ++i ) {
		const float len = std::sqrt( mesh.normal[i][0] * mesh.normal[i][0]
		                           + mesh.normal[i][1] * mesh.normal[i][1]
		                           + mesh.normal[i][2] * mesh.normal[i][2] );
		Check( std::fabs( len - 1.0f ) < 1e-4f, "plume normal is unit length" );
	}
	// Smooth petal profile swells subtly near throat and tapers monotonically toward tail.
	const float r0 = EvalPlumeRadius( 0.0f, 16.0f, 2.5f );
	const float rThroat = EvalPlumeRadius( 0.10f, 16.0f, 2.5f );
	const float rMid = EvalPlumeRadius( 0.55f, 16.0f, 2.5f );
	const float rTail = EvalPlumeRadius( 1.0f, 16.0f, 2.5f );
	Check( rThroat >= r0 * 0.95f && rMid < rThroat && rTail < rMid, "plume petal profile tapers smoothly" );
	TaperedConeMesh bad{};
	Check( !BuildPlumeMesh( origin, dir, 0.0f, 16.0f, 2.5f, bad ), "zero-length plume rejected" );

	// ENG-66: Shaped rectangular superellipse plume (e.g. Lambda shuttle slot grille).
	const float rightAxis[3] = { 0.0f, 1.0f, 0.0f };
	const float upAxis[3]    = { 0.0f, 0.0f, 1.0f };
	TaperedConeMesh rectMesh{};
	Check( BuildPlumeMeshShaped( origin, dir, rightAxis, upAxis, 120.0f, 60.0f, 14.0f, 4.0f, 0.9f, rectMesh ),
		"rectangular shaped plume builds" );
	float maxY0 = 0.0f, maxZ0 = 0.0f;
	for ( int s = 0; s <= kConeSlices; ++s ) {
		maxY0 = std::max( maxY0, std::fabs( rectMesh.pos[s][1] ) );
		maxZ0 = std::max( maxZ0, std::fabs( rectMesh.pos[s][2] ) );
		const float nLen = std::sqrt( rectMesh.normal[s][0] * rectMesh.normal[s][0]
		                            + rectMesh.normal[s][1] * rectMesh.normal[s][1]
		                            + rectMesh.normal[s][2] * rectMesh.normal[s][2] );
		Check( std::fabs( nLen - 1.0f ) < 1e-4f, "shaped plume normal is unit length" );
	}
	Check( maxY0 > 55.0f && maxZ0 < 16.0f, "rectangular plume matches wide slot aspect ratio" );
}

void TestNozzleShapeAndColorExtraction() {
	using namespace df3::volumetric;

	// 1. Circle nozzle cluster -> rectness near 0.
	float circPos[16 * 3];
	uint32_t circIdx[16];
	for ( int i = 0; i < 16; ++i ) {
		const float a = ( 2.0f * kPi * static_cast<float>( i ) ) / 16.0f;
		circPos[i * 3 + 0] = 0.0f;
		circPos[i * 3 + 1] = 10.0f * std::cos( a );
		circPos[i * 3 + 2] = 10.0f * std::sin( a );
		circIdx[i] = static_cast<uint32_t>( i );
	}
	float hw = 0.0f, hh = 0.0f, rect = 1.0f;
	ClassifyNozzleShape( circPos, circIdx, 16, hw, hh, rect );
	Check( std::fabs( hw - 10.0f ) < 0.2f && std::fabs( hh - 10.0f ) < 0.2f, "circle nozzle half-axes" );
	Check( rect < 0.05f, "circle nozzle classified as round" );

	// 2. Wide rectangular slot nozzle -> high rectness & accurate aspect.
	const float rectPos[4 * 3] = {
		0.0f, -60.0f, -12.0f,
		0.0f,  60.0f, -12.0f,
		0.0f,  60.0f,  12.0f,
		0.0f, -60.0f,  12.0f
	};
	const uint32_t rectIdx[4] = { 0, 1, 2, 3 };
	ClassifyNozzleShape( rectPos, rectIdx, 4, hw, hh, rect );
	Check( std::fabs( hw - 60.0f ) < 0.1f && std::fabs( hh - 12.0f ) < 0.1f, "rectangular nozzle half-axes" );
	Check( rect > 0.85f, "rectangular slot nozzle classified as rectangular" );

	// 3. Auto-color extraction: cyan glow wins over black bezel; gray metal falls back.
	uint8_t cyanTex[16 * 4] = {};
	for ( int i = 0; i < 16; ++i ) {
		cyanTex[i * 4 + 3] = 255;
		if ( i < 8 ) { // dark bezel
			cyanTex[i * 4 + 0] = 18; cyanTex[i * 4 + 1] = 20; cyanTex[i * 4 + 2] = 22;
		} else { // cyan ion glow
			cyanTex[i * 4 + 0] = 70; cyanTex[i * 4 + 1] = 200; cyanTex[i * 4 + 2] = 255;
		}
	}
	float rgb[3] = {};
	Check( ExtractNozzleColorFromRgba8( cyanTex, 4, 4, nullptr, rgb ), "cyan nozzle color extracted" );
	Check( rgb[2] > rgb[0] * 2.0f && rgb[1] > rgb[0], "extracted cyan hue is blue-cyan dominant" );

	uint8_t grayTex[16 * 4] = {};
	for ( int i = 0; i < 16; ++i ) {
		grayTex[i * 4 + 0] = 130; grayTex[i * 4 + 1] = 132; grayTex[i * 4 + 2] = 128; grayTex[i * 4 + 3] = 255;
	}
	Check( !ExtractNozzleColorFromRgba8( grayTex, 4, 4, nullptr, rgb ), "neutral gray texture falls back to palette" );
	const float warmEmissive[3] = { 1.0f, 0.45f, 0.12f };
	Check( ExtractNozzleColorFromRgba8( grayTex, 4, 4, warmEmissive, rgb ), "colored .dfm emissive_scale overrides gray texture" );
	Check( rgb[0] > rgb[2] * 3.0f, "extracted emissive_scale hue is warm orange" );
}

void TestThrusterPalettesAndFlicker() {
	using namespace df3::volumetric;
	Check( ParseThrusterStyleName( "ion_blue" ) == static_cast<int>( ThrusterStyle::IonBlue ), "ion_blue parses" );
	Check( ParseThrusterStyleName( "afterburner_orange" ) == static_cast<int>( ThrusterStyle::AfterburnerOrange ), "orange parses" );
	Check( ParseThrusterStyleName( "crimson_plasma" ) == static_cast<int>( ThrusterStyle::CrimsonPlasma ), "crimson parses" );

	const ThrusterPalette blue = GetThrusterPalette( static_cast<int>( ThrusterStyle::IonBlue ) );
	const ThrusterPalette orange = GetThrusterPalette( static_cast<int>( ThrusterStyle::AfterburnerOrange ) );
	Check( blue.plumeRgb[2] > blue.plumeRgb[0], "ion_blue is blue-dominant" );
	Check( orange.plumeRgb[0] > orange.plumeRgb[2] * 3.0f, "orange is red-orange dominant" );

	for ( int i = 0; i < 64; ++i ) {
		const float f = EvalThrusterFlicker( static_cast<float>( i ) * 0.017f, 2.5f );
		Check( f >= 0.85f && f <= 1.15f, "flicker stays bounded in [0.85, 1.15]" );
	}
}

void TestWorldVolumetricParser() {
	using namespace df3::volumetric;
	const char *ents = R"(
{
"classname" "worldspawn"
"message" "hangar"
}
{
"classname" "misc_thruster"
"origin" "100 -50 64"
"dir" "0 -1 0"
"radius" "22"
"length" "140"
"throttle" "1.1"
"style" "afterburner_orange"
"dlight" "1"
}
{
"classname" "misc_light_cone"
"origin" "0 0 256"
"angles" "90 0 0"
"radius" "14"
"end_radius" "110"
"length" "240"
"color" "0.7 0.85 1.0"
"intensity" "0.45"
"dust" "0.6"
}
)";
	const WorldVolumetricConfig cfg = ParseWorldVolumetricEntities( ents );
	Check( cfg.thrusters.size() == 1, "parsed 1 misc_thruster" );
	Check( cfg.lightCones.size() == 1, "parsed 1 misc_light_cone" );
	if ( cfg.thrusters.size() == 1 ) {
		const auto &t = cfg.thrusters[0];
		Check( std::fabs( t.origin[0] - 100.0f ) < 1e-3f && std::fabs( t.dir[1] + 1.0f ) < 1e-3f, "thruster origin & dir" );
		Check( std::fabs( t.radius - 22.0f ) < 1e-3f && std::fabs( t.length - 140.0f ) < 1e-3f, "thruster dimensions" );
		Check( t.style == static_cast<int>( ThrusterStyle::AfterburnerOrange ), "thruster style" );
		Check( t.emitDlight, "thruster dlight enabled" );
	}
	if ( cfg.lightCones.size() == 1 ) {
		const auto &c = cfg.lightCones[0];
		Check( std::fabs( c.dir[2] + 1.0f ) < 1e-3f, "pitch 90 points straight down (-Z)" );
		Check( std::fabs( c.startRadius - 14.0f ) < 1e-3f && std::fabs( c.endRadius - 110.0f ) < 1e-3f, "light cone radii" );
		Check( std::fabs( c.dustAmount - 0.6f ) < 1e-3f, "light cone dust amount" );
	}
}

} // namespace

int main() {
	TestTaperedConeMesh();
	TestPlumeMesh();
	TestNozzleShapeAndColorExtraction();
	TestThrusterPalettesAndFlicker();
	TestWorldVolumetricParser();
	if ( g_failures > 0 ) {
		std::fprintf( stderr, "tr_thruster_mesh_test: %d failure(s)\n", g_failures );
		return 1;
	}
	std::printf( "tr_thruster_mesh_test: PASS\n" );
	return 0;
}
