/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-01 unit tests: TIKI/DFM FX -> .dffx serialization, dffx::ParseEffectDfscript
// roundtrip, EffectLibrary loading, and ParticlePool emission/stepping without leaks.

#include "dffx/dffx_bolt_cache.h"
#include "dffx/dffx_parser.h"
#include "dffx/dffx_pool.h"
#include "dffx/dffx_registry.h"
#include "render/vulkan/tr_fx_batch.h"
#include "src/game/cgame/cg_fx_policy.h"
#include "tools/migrate/tiki_fx_convert.h"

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

namespace {

class TestMockHost final : public dffx::IHost {
public:
	int billboards = 0;
	int lights = 0;
	int lines = 0;
	int velocityStreaks = 0;
	dffx::BillboardDraw lastBillboard{};
	dffx::LineDraw lastLine{};
	std::vector<std::string> materials;
	std::vector<std::string> models;
	std::vector<std::string> sounds;

	dffx::MaterialHandle RegisterMaterial( std::string_view n ) override {
		materials.emplace_back( n );
		return static_cast<dffx::MaterialHandle>( materials.size() );
	}
	dffx::ModelHandle RegisterModel( std::string_view n ) override {
		models.emplace_back( n );
		return static_cast<dffx::ModelHandle>( models.size() );
	}
	dffx::SoundHandle RegisterSound( std::string_view n ) override {
		sounds.emplace_back( n );
		return static_cast<dffx::SoundHandle>( sounds.size() );
	}
	bool ReadTextFile( std::string_view, std::string & ) override { return false; }
	bool ResolveSocket( int32_t, int32_t, int32_t, dffx::Vec3 &o, dffx::Mat3 &a ) override {
		o = {};
		a = dffx::Mat3{};
		return true;
	}
	bool GetEntityOrigin( int32_t, dffx::Vec3 &o ) override { o = {}; return true; }
	dffx::ViewState GetViewState() override { return {}; }
	void TraceWorld( const dffx::Vec3 &, const dffx::Vec3 &, const dffx::Vec3 &,
		const dffx::Vec3 &end, int32_t, bool, dffx::TraceResult &out ) override {
		out = {};
		out.endPos = end;
	}
	uint32_t PointContents( const dffx::Vec3 & ) override { return 0; }
	void GetWindVector( const dffx::Vec3 &, dffx::Vec3 &w ) override { w = {}; }

	void SubmitBillboard( const dffx::BillboardDraw &d ) override {
		++billboards;
		lastBillboard = d;
	}
	void SubmitOrientedQuad( const dffx::OrientedQuadDraw & ) override {}
	void SubmitLine( const dffx::LineDraw &d ) override {
		++lines;
		if ( d.velocityStreak ) ++velocityStreaks;
		lastLine = d;
	}
	void SubmitCylinder( const dffx::CylinderDraw & ) override {}
	void SubmitElectricity( const dffx::ElectricityDraw & ) override {}
	void SubmitRibbonQuad( const dffx::RibbonQuadDraw & ) override {}
	void SubmitModel( const dffx::ModelDraw & ) override {}
	void SubmitLight( const dffx::LightDraw & ) override { ++lights; }
	void SubmitDecal( const dffx::DecalDraw & ) override {}
	void PlaySound( const dffx::Vec3 &, int32_t, int32_t, dffx::SoundHandle, bool ) override {}
	void PlayLocalSound( dffx::SoundHandle, int32_t ) override {}
	void CameraShake( const dffx::Vec3 &, float, int32_t, int64_t ) override {}
};

bool IsStrictAscii( const std::string &s ) {
	for ( unsigned char c : s ) {
		if ( c >= 0x80 ) return false;
	}
	return true;
}

} // namespace

int main() {
	// 1. Convert TIKI weapon .dfscript (init_client emitters + fire client spawns/beams/dlight/sound).
	{
		const char *sampleModel = R"(@version 1
@kind data

model {
	mesh: model/actorweapons/fed-phaser
	init_client {
		c0: cache, phaserbeam01.spr
		c1: tagbeamemitter, tag_barrel, phaserbeam, %28, startoff, beamshader, phaserbeam01.spr, scale, 3.0, life, 0.1, beamlength, 750, fade, %29
		c2: tagemitter, tag_barrel, chargeup, %28, startoff, model, compressionspike2.spr, spawnrate, 30, colorrange, 0.8, 0.2, 0.1, 1.0, 0.4, 0.2, life, 0.4, scale, 0.25, scalerate, 1.5, inwardsphere, 48, velocity, 120, dofade, 0.2, 0, 0, %29
	}
	animations {
		a0 {
			alias: fire
			client {
				c0: entry, sound, sound/weapons/phaser/phaser_kill.wav, 1, 0.7
				c1: entry, emitteron, phaserbeam
				c2: every, tagspawn, tag_barrel, %28, model, phaserspark.spr, count, 4, life, 0.5, scale, 0.2, scalerate, -0.1, randvelaxis, randomrange, 20, 50, crandom, 40, randomrange, -10, -40, accel, 0, 0, -300, bouncefactor, 0.45, collision, color, 1.0, 0.8, 0.4, alpha, 0.9, fade, %29
				c3: every, tagtraceimpactspawn, tag_barrel, %28, tracelength, 750, spread, 4, 4, model, phaserimpact01.spr, count, 1, life, 1.2, scale, 0.5, dlight, 1.0, 0.7, 0.3, 192, fade, %29
				c4: 0, tagbeamspawn, tag_barrel, %28, beamshader, imodbeam1.spr, beamlength, 1500, scale, 2.0, life, 0.25, numsegments, 8, wavy, 3.5, fade, %29
				c5: exit, emitteroff, phaserbeam
			}
		}
	}
}
)";
		std::vector<df3migrate::TikiFxFileOutput> outputs;
		std::string err;
		CHECK( df3migrate::ConvertModelDfscriptToDffx( sampleModel, "model/actorweapons/fed-phaser.dfscript", outputs, err ) );
		if ( !err.empty() ) {
			std::fprintf( stderr, "ConvertModelDfscriptToDffx error: %s\n", err.c_str() );
		}
		CHECK( outputs.size() == 2 );
		if ( outputs.size() == 2 ) {
			CHECK( outputs[0].relPath == "model/actorweapons/fed-phaser/init.dffx" );
			CHECK( outputs[1].relPath == "model/actorweapons/fed-phaser/fire.dffx" );
			CHECK( IsStrictAscii( outputs[0].dffxText ) );
			CHECK( IsStrictAscii( outputs[1].dffxText ) );

			TestMockHost host;
			dffx::ParseCallbacks cb;
			cb.registerMaterial = [&]( std::string_view n ) { return host.RegisterMaterial( n ); };
			cb.registerModel = [&]( std::string_view n ) { return host.RegisterModel( n ); };
			cb.registerSound = [&]( std::string_view n ) { return host.RegisterSound( n ); };

			dffx::EffectLibrary lib;
			dffx::EffectDesc *initDesc = nullptr;
			const dffx::EffectId initId = lib.Allocate( "model/actorweapons/fed-phaser/init", &initDesc );
			CHECK( initId > 0 && initDesc != nullptr );
			CHECK( dffx::ParseEffectDfscript( outputs[0].dffxText, outputs[0].relPath, cb, *initDesc, err ) );
			CHECK( initDesc->primitives.size() == 2 );
			if ( initDesc->primitives.size() == 2 ) {
				CHECK( initDesc->primitives[0].type == dffx::PrimType::Line );
				CHECK( initDesc->primitives[0].name.find( "startoff" ) != std::string::npos );
				CHECK( std::fabs( initDesc->primitives[0].lengthStart.minVal - 750.0f ) < 1e-3f );
				CHECK( initDesc->primitives[1].type == dffx::PrimType::Emitter );
				CHECK( std::fabs( initDesc->primitives[1].density.minVal - 30.0f ) < 1e-3f );
				CHECK( ( initDesc->primitives[1].spawnFlags & dffx::spawn_flags::kOrgOnSphere ) != 0 );
			}

			dffx::EffectDesc *fireDesc = nullptr;
			const dffx::EffectId fireId = lib.Allocate( "model/actorweapons/fed-phaser/fire", &fireDesc );
			CHECK( fireId > 0 && fireDesc != nullptr );
			CHECK( dffx::ParseEffectDfscript( outputs[1].dffxText, outputs[1].relPath, cb, *fireDesc, err ) );
			// FX-02: c0 sound + c1 emitteron + c2 tail sparks + c3 impact flash + c3 tail spark burst + c3 companion dlight + c4 electricity + c5 emitteroff = 8
			CHECK( fireDesc->primitives.size() == 8 );
			if ( fireDesc->primitives.size() == 8 ) {
				CHECK( fireDesc->primitives[0].type == dffx::PrimType::Sound );
				CHECK( fireDesc->primitives[2].type == dffx::PrimType::Tail );
				CHECK( ( fireDesc->primitives[2].flags & dffx::prim_flags::kApplyPhysics ) != 0 );
				CHECK( std::fabs( fireDesc->primitives[2].bounce.minVal - 0.45f ) < 1e-4f );
				CHECK( fireDesc->primitives[2].emissive > 1.5f );
				CHECK( fireDesc->primitives[2].softDistance < 0.0f );
				CHECK( fireDesc->primitives[3].type == dffx::PrimType::Particle );
				CHECK( ( fireDesc->primitives[3].spawnFlags & dffx::spawn_flags::kOrg2FromTrace ) != 0 );
				CHECK( fireDesc->primitives[4].type == dffx::PrimType::Tail );
				CHECK( ( fireDesc->primitives[4].spawnFlags & dffx::spawn_flags::kOrg2FromTrace ) != 0 );
				CHECK( ( fireDesc->primitives[4].spawnFlags & dffx::spawn_flags::kTraceImpactFx ) != 0 );
				CHECK( fireDesc->primitives[5].type == dffx::PrimType::Light );
				CHECK( fireDesc->primitives[6].type == dffx::PrimType::Electricity );
				CHECK( fireDesc->primitives[6].chaos > 5.0f );
			}

			// 2. Spawn parsed primitives into dffx::ParticlePool and step until expiration (no leaks).
			dffx::ParticlePool pool( 256, 512 );
			dffx::BoltCache boltCache;
			dffx::Rng rng( 1337 );
			const dffx::EffectDesc *loadedFire = lib.Get( fireId );
			CHECK( loadedFire != nullptr );
			for ( const dffx::PrimitiveDesc &p : loadedFire->primitives ) {
				if ( p.type == dffx::PrimType::Particle || p.type == dffx::PrimType::Tail || p.type == dffx::PrimType::Light ) {
					dffx::ParticleSpawn sp{};
					sp.type = p.type;
					sp.flags = p.flags;
					sp.fxId = fireId;
					sp.material = p.materials.Empty() ? 1 : p.materials.Pick( rng );
					sp.startTimeUs = 1000000;
					sp.lifeUs = p.lifeUs.minVal;
					sp.velocity = { 120.0f, 0.0f, 40.0f };
					sp.sizeStart = p.sizeStart.minVal;
					sp.sizeEnd = p.sizeEnd.minVal;
					sp.lengthStart = p.lengthStart.minVal;
					sp.lengthEnd = p.lengthEnd.minVal;
					sp.alphaStart = p.alphaStart.minVal;
					sp.alphaEnd = p.alphaEnd.minVal;
					sp.rgbStart = p.rgbStart.minVal;
					sp.rgbEnd = p.rgbEnd.minVal;
					sp.emissive = p.emissive;
					sp.blackbody = p.blackbody;
					sp.innerGlowStart = p.innerGlowStart;
					sp.innerGlowEnd = p.innerGlowEnd;
					pool.Spawn( sp );
				}
			}
			CHECK( pool.Count() == 4 );

			boltCache.BeginFrame( 1 );
			const uint32_t submitted = pool.StepAndEmit( 1100000, 16000, false, host, boltCache, rng );
			CHECK( submitted == 4 );
			CHECK( host.billboards == 1 );
			CHECK( host.lines == 2 );
			CHECK( host.velocityStreaks == 2 );
			CHECK( host.lastLine.velocityStreak );
			CHECK( host.lastLine.widthEnd < host.lastLine.widthStart );
			CHECK( host.lights == 1 );

			// Advance past max lifeUs (1.2s) -> all particles expire cleanly.
			boltCache.BeginFrame( 2 );
			const uint32_t afterExpire = pool.StepAndEmit( 3000000, 16000, false, host, boltCache, rng );
			CHECK( afterExpire == 0 );
			CHECK( pool.Count() == 0 );
		}
	}

	// 3. Standalone FX model alias + multi-layer explosion & EF1 .dfm FX conversion.
	{
		const char *fxModel = R"(@version 1
@kind data

model {
	mesh: model/fx/fx-test-burst
	animations {
		a0 {
			alias: idle
			client {
				c0: entry, originspawn, %28, count, 6, model, firepart-01.spr, life, 0.5, scale, 0.4, fade, %29
			}
		}
	}
}
)";
		std::vector<df3migrate::TikiFxFileOutput> outputs;
		std::string err;
		CHECK( df3migrate::ConvertModelDfscriptToDffx( fxModel, "model/fx/fx-test-burst.dfscript", outputs, err ) );
		CHECK( outputs.size() == 2 );
		if ( outputs.size() == 2 ) {
			CHECK( outputs[0].relPath == "model/fx/fx-test-burst/idle.dffx" );
			CHECK( outputs[1].relPath == "fx-test-burst.dffx" );
			dffx::EffectDesc burstFx;
			CHECK( dffx::ParseEffectDfscript( outputs[0].dffxText, outputs[0].relPath, {}, burstFx, err ) );
			CHECK( burstFx.primitives.size() == 6 );
			bool hasBb = false, hasIg = false, hasShock = false, hasTail = false, hasLight = false;
			for ( const auto &pr : burstFx.primitives ) {
				if ( pr.blackbody > 0.5f ) hasBb = true;
				if ( pr.innerGlowStart > 0.5f ) hasIg = true;
				if ( pr.type == dffx::PrimType::OrientedParticle ) hasShock = true;
				if ( pr.type == dffx::PrimType::Tail ) hasTail = true;
				if ( pr.type == dffx::PrimType::Light ) hasLight = true;
			}
			CHECK( hasBb && hasIg && hasShock && hasTail && hasLight );
		}

		const char *ef1Dfm = R"(@version 2
@kind dfm
material {
	cull: none
	sort: additive
	stage0 {
		animmap: 4 gfx/misc/ypuff1 gfx/misc/ypuff2
		blend: one one
	}
}
)";
		std::string dffxOut;
		CHECK( df3migrate::ConvertDfmFxToDffx( ef1Dfm, "quantumexplosion.dfm", dffxOut, err ) );
		CHECK( IsStrictAscii( dffxOut ) );

		dffx::EffectDesc fx;
		CHECK( dffx::ParseEffectDfscript( dffxOut, "quantumexplosion.dffx", {}, fx, err ) );
		CHECK( fx.primitives.size() == 6 );
		if ( fx.primitives.size() == 6 ) {
			CHECK( fx.primitives[0].type == dffx::PrimType::Particle );
			CHECK( fx.primitives[0].emissive >= 2.5f );
			CHECK( fx.primitives[1].blackbody > 0.5f );
			CHECK( fx.primitives[2].type == dffx::PrimType::OrientedParticle );
			CHECK( fx.primitives[3].type == dffx::PrimType::Tail );
			CHECK( fx.primitives[4].innerGlowStart > 0.5f );
			CHECK( fx.primitives[5].type == dffx::PrimType::Light );
		}

		std::string hitOut;
		CHECK( df3migrate::ConvertDfmFxToDffx( ef1Dfm, "quantumhit.dfm", hitOut, err ) );
		dffx::EffectDesc hitFx;
		CHECK( dffx::ParseEffectDfscript( hitOut, "quantumhit.dffx", {}, hitFx, err ) );
		CHECK( hitFx.primitives.size() == 4 );
		if ( hitFx.primitives.size() == 4 ) {
			CHECK( hitFx.primitives[1].type == dffx::PrimType::Tail );
			CHECK( hitFx.primitives[3].type == dffx::PrimType::Light );
		}
	}

	// 4. FX-02 runtime plumbing: blackbody/innerGlow pool interpolation + tr_fx_batch flag parity.
	{
		dffx::ParticlePool pool( 64, 128 );
		dffx::ParticleSpawn bb{};
		bb.type = dffx::PrimType::Particle;
		bb.flags = dffx::prim_flags::kUseAlpha;
		bb.material = 1;
		bb.startTimeUs = 1000000;
		bb.lifeUs = 1000000;
		bb.blackbody = 0.85f;
		bb.erosionStart = 0.1f;
		bb.erosionEnd = 0.9f;
		pool.Spawn( bb );

		TestMockHost host;
		dffx::BoltCache bc;
		dffx::Rng rng( 7 );
		bc.BeginFrame( 1 );
		CHECK( pool.StepAndEmit( 1500000, 16000, false, host, bc, rng ) == 1 );
		CHECK( std::fabs( host.lastBillboard.blackbody - 0.85f ) < 1e-4f );
		CHECK( std::fabs( host.lastBillboard.erosion - 0.5f ) < 1e-4f );

		const auto bmBb = df3::cgame::BuildBillboardShaderMode(
			host.lastBillboard.blackbody, 0.0f, 0.0f, 0, false );
		CHECK( bmBb.modeAndFlags == df3::fx::kFxFlagBlackbody );
		CHECK( std::fabs( bmBb.fireParamZ - 0.85f ) < 1e-4f );
		df3::fx::FxMode unpackedMode = df3::fx::FxMode::OrientedQuad;
		uint32_t unpackedFlags = 0u;
		df3::fx::UnpackFxModeAndFlags( static_cast<float>( bmBb.modeAndFlags ), unpackedMode, unpackedFlags );
		CHECK( unpackedMode == df3::fx::FxMode::Billboard );
		CHECK( unpackedFlags == df3::fx::kFxFlagBlackbody );

		pool.Clear();
		dffx::ParticleSpawn ig{};
		ig.type = dffx::PrimType::Particle;
		ig.flags = dffx::prim_flags::kUseAlpha;
		ig.material = 1;
		ig.startTimeUs = 1000000;
		ig.lifeUs = 1000000;
		ig.innerGlowStart = 1.2f;
		ig.innerGlowEnd = 0.0f;
		pool.Spawn( ig );

		bc.BeginFrame( 2 );
		CHECK( pool.StepAndEmit( 1500000, 16000, false, host, bc, rng ) == 1 );
		CHECK( std::fabs( host.lastBillboard.innerGlow - 0.6f ) < 1e-4f );
		const auto bmIg = df3::cgame::BuildBillboardShaderMode(
			0.0f, host.lastBillboard.innerGlow, 0.0f, 0, false );
		CHECK( bmIg.modeAndFlags == df3::fx::kFxFlagInnerGlow );
		CHECK( std::fabs( bmIg.fireParamZ - 0.6f ) < 1e-4f );

		const auto lmStreak = df3::cgame::BuildLineShaderMode( true, 2.0f, 0.0f, 0, false );
		CHECK( lmStreak.modeAndFlags == static_cast<uint32_t>( df3::fx::FxMode::VelocityStreak ) );
		CHECK( lmStreak.widthEnd < lmStreak.widthStart );
		CHECK( !lmStreak.emitSlideLight );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "dffx_tiki_migrate_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
