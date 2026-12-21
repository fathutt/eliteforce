/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-15 unit tests: .efx -> .dfscript converter + dffx::ParseEffectDfscript
// round-trip across primitive types, ranges, curves, flags, lifeNamed, VOL-12
// HDR fire keys, and loud refusal on malformed .dfscript.

#include "dffx/dffx_parser.h"
#include "tools/migrate/efx_convert.h"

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

int main() {
	// 1. Round-trip realistic retail .efx -> .dfscript -> dffx::EffectDesc.
	{
		const char *sampleEfx = R"(
// Blaster flesh impact sample
repeatDelay 250

Particle
{
	count	8	12
	life	800	1200
	origin	2 -3 -3		2 3 3
	vel		40 -48 -48	100 48 48
	gravity	-100	-300
	bounce	0.3 0.5
	flags	useAlpha applyPhysics killOnImpact
	spawnFlags	orgOnSphere cheapOrgCalc

	size
	{
		start	0.3	1.0
		end		0.0
		parm	80	90
		flags	nonlinear
	}

	rgb
	{
		start	1.0 0.4 0.0	1.0 1.0 0.2
		end		1.0 0.4 0.0
		flags	linear
	}

	shader
	[
		gfx/effects/whiteGlow
		gfx/misc/spark
	]
}

Line
{
	alpha
	{
		start	0.8 1.0
		end		0.0
		flags	linear
	}
	size
	{
		start	1.2 2.0
	}
	shaders
	[
		gfx/misc/spark
	]
}

Sound
{
	sound
	[
		sound/weapons/blaster/hit.wav
	]
}
)";
		std::string dfscriptText, err;
		CHECK( df3migrate::ConvertEfxToDfscript( sampleEfx, "blaster/flesh_impact.efx", dfscriptText, err ) );
		if ( !err.empty() ) {
			std::fprintf( stderr, "ConvertEfxToDfscript error: %s\n", err.c_str() );
		}

		std::vector<std::string> registeredMats;
		std::vector<std::string> registeredSnds;
		dffx::ParseCallbacks cb;
		cb.registerMaterial = [&]( std::string_view n ) {
			registeredMats.emplace_back( n );
			return static_cast<dffx::MaterialHandle>( registeredMats.size() );
		};
		cb.registerSound = [&]( std::string_view n ) {
			registeredSnds.emplace_back( n );
			return static_cast<dffx::SoundHandle>( registeredSnds.size() );
		};

		dffx::EffectDesc fx;
		CHECK( dffx::ParseEffectDfscript( dfscriptText, "blaster/flesh_impact.dfscript", cb, fx, err ) );
		if ( !err.empty() ) {
			std::fprintf( stderr, "ParseEffectDfscript error: %s\n", err.c_str() );
		}

		CHECK( fx.repeatDelayUs == 250000 );
		CHECK( fx.primitives.size() == 3 );

		if ( fx.primitives.size() == 3 ) {
			const dffx::PrimitiveDesc &p0 = fx.primitives[0];
			CHECK( p0.type == dffx::PrimType::Particle );
			CHECK( p0.lifeNamed == true );
			CHECK( p0.spawnCount.minVal == 8 && p0.spawnCount.maxVal == 12 );
			CHECK( p0.lifeUs.minVal == 800000 && p0.lifeUs.maxVal == 1200000 );
			CHECK( ( p0.flags & dffx::prim_flags::kUseAlpha ) != 0 );
			CHECK( ( p0.flags & dffx::prim_flags::kApplyPhysics ) != 0 );
			CHECK( ( p0.flags & dffx::prim_flags::kKillOnImpact ) != 0 );
			CHECK( ( p0.spawnFlags & dffx::spawn_flags::kOrgOnSphere ) != 0 );
			CHECK( ( p0.spawnFlags & dffx::spawn_flags::kCheapOrgCalc ) != 0 );
			CHECK( std::fabs( p0.sizeStart.minVal - 0.3f ) < 1e-4f );
			CHECK( std::fabs( p0.sizeStart.maxVal - 1.0f ) < 1e-4f );
			CHECK( ( p0.sizeFlags & dffx::curve_flags::kNonlinear ) != 0 );
			CHECK( ( p0.rgbFlags & dffx::curve_flags::kLinear ) != 0 );
			CHECK( p0.materials.Size() == 2 );

			const dffx::PrimitiveDesc &p1 = fx.primitives[1];
			CHECK( p1.type == dffx::PrimType::Line );
			CHECK( p1.lifeNamed == false ); // preserves RG-26 OneFrame contract!

			const dffx::PrimitiveDesc &p2 = fx.primitives[2];
			CHECK( p2.type == dffx::PrimType::Sound );
			CHECK( p2.sounds.Size() == 1 );
		}
		CHECK( registeredMats.size() == 3 );
		CHECK( registeredSnds.size() == 1 );
	}

	// 2. Native .dfscript with VOL-12 sprite HDR fire keys.
	{
		const char *fireScript = R"(@version 1
@kind data

effect {
	repeat_delay: 120
	flame_core {
		type: particle
		count: 2, 4
		life: 600, 900
		flipbook: (4, 4, 24)
		erosion: 0.1, 0.95
		distortion: 0.08
		emissive: 4.5
		soft_distance: 28.0
		materials: textures/fx/fire_sheet
	}
}
)";
		dffx::EffectDesc fx;
		std::string err;
		CHECK( dffx::ParseEffectDfscript( fireScript, "fx/torch.dfscript", {}, fx, err ) );
		CHECK( fx.primitives.size() == 1 );
		if ( fx.primitives.size() == 1 ) {
			const auto &p = fx.primitives[0];
			CHECK( p.flipbookCols == 4 && p.flipbookRows == 4 );
			CHECK( std::fabs( p.flipbookFps - 24.0f ) < 1e-4f );
			CHECK( std::fabs( p.erosionStart - 0.1f ) < 1e-4f );
			CHECK( std::fabs( p.erosionEnd - 0.95f ) < 1e-4f );
			CHECK( std::fabs( p.distortion - 0.08f ) < 1e-4f );
			CHECK( std::fabs( p.emissive - 4.5f ) < 1e-4f );
			CHECK( std::fabs( p.softDistance - 28.0f ) < 1e-4f );
		}
	}

	// 3. Retail Line primitive with width { ... } block must preserve width->size,
	//    alpha, rgb, and shader (and unknown nested { ... } blocks must not close prim).
	{
		const char *blasterShotEfx = R"(
Line
{
	origin	8 0 0
	origin2	-80 0 0
	flags	useAlpha

	width
	{
		start	1.4	1.6
	}

	alpha
	{
		start	0.6	0.7
	}

	shader
	[
		gfx/effects/blaster_blob
	]
}

Line
{
	origin	16 0 0
	origin2	-90 0 0

	width
	{
		start	4.0	5.0
	}

	alpha
	{
		start	0.8	1.0
	}

	rgb
	{
		start	0.7 0.0 0.0	0.8 0.2 0.2
	}

	shader
	[
		gfx/effects/whiteGlow
	]
}
)";
		std::string dfscriptText, err;
		CHECK( df3migrate::ConvertEfxToDfscript( blasterShotEfx, "blaster/shot.efx", dfscriptText, err ) );

		std::vector<std::string> mats;
		dffx::ParseCallbacks cb;
		cb.registerMaterial = [&]( std::string_view n ) {
			mats.emplace_back( n );
			return static_cast<dffx::MaterialHandle>( mats.size() );
		};

		dffx::EffectDesc fx;
		CHECK( dffx::ParseEffectDfscript( dfscriptText, "blaster/shot.dfscript", cb, fx, err ) );
		CHECK( fx.primitives.size() == 2 );
		if ( fx.primitives.size() == 2 ) {
			CHECK( fx.primitives[0].type == dffx::PrimType::Line );
			CHECK( std::fabs( fx.primitives[0].sizeStart.minVal - 1.4f ) < 1e-4f );
			CHECK( std::fabs( fx.primitives[0].sizeStart.maxVal - 1.6f ) < 1e-4f );
			CHECK( std::fabs( fx.primitives[0].alphaStart.minVal - 0.6f ) < 1e-4f );
			CHECK( fx.primitives[0].materials.Size() == 1 );

			CHECK( fx.primitives[1].type == dffx::PrimType::Line );
			CHECK( std::fabs( fx.primitives[1].sizeStart.minVal - 4.0f ) < 1e-4f );
			CHECK( std::fabs( fx.primitives[1].sizeStart.maxVal - 5.0f ) < 1e-4f );
			CHECK( std::fabs( fx.primitives[1].rgbStart.minVal.x - 0.7f ) < 1e-4f );
			CHECK( fx.primitives[1].materials.Size() == 1 );
		}
		CHECK( mats.size() == 2 );
		if ( mats.size() == 2 ) {
			CHECK( mats[0] == "gfx/effects/blaster_blob" );
			CHECK( mats[1] == "gfx/effects/whiteGlow" );
		}
	}

	// 4. Full retail .efx parity: acceleration, height, parms, min/max, useModel,
	//    impactKills, rgbComponentInterpolation, absoluteVel/Accel, lessAttenuation,
	//    CameraShake radius/intensity ranges, and Academy 50ms default life.
	{
		const char *parityEfx = R"(
Particle
{
	flags		useModel impactKills ghoul2Collision
	spawnFlags	rgbComponentInterpolation absoluteVel absoluteAccel
	radius		12 24
	height		8 16
	min			-4 -4 -4
	max			4 4 4
	acceleration	10 -20 30	40 50 60
	bounce		0.25 0.65
	size
	{
		start	2.0
		end		0.5
		parms	40 60
		flags	clamp
	}
	models
	[
		models/chunks/rock/rock1_1.dfo
	]
}

CameraShake
{
	life		300
	radius		512 768
	intensity	3.0 5.0
}

Sound
{
	spawnFlags	lessAttenuation
	sounds
	[
		sound/weapons/blaster/hit_wall.wav
	]
}

Decal
{
	flags		ghoul2Decals
	size
	{
		start	6.0
	}
	shaders
	[
		gfx/damage/burnmark4
	]
}
)";
		std::string dfscriptText, err;
		CHECK( df3migrate::ConvertEfxToDfscript( parityEfx, "test/parity.efx", dfscriptText, err ) );

		dffx::EffectDesc fx;
		CHECK( dffx::ParseEffectDfscript( dfscriptText, "test/parity.dfscript", {}, fx, err ) );
		CHECK( fx.primitives.size() == 4 );
		if ( fx.primitives.size() == 4 ) {
			const auto &p0 = fx.primitives[0];
			CHECK( p0.lifeUs.minVal == 50000 && p0.lifeUs.maxVal == 50000 );
			CHECK( ( p0.flags & dffx::prim_flags::kUseModel ) != 0 );
			CHECK( ( p0.flags & dffx::prim_flags::kKillOnImpact ) != 0 );
			CHECK( ( p0.flags & dffx::prim_flags::kG2Collide ) != 0 );
			CHECK( ( p0.flags & dffx::prim_flags::kUseBBox ) != 0 );
			CHECK( ( p0.flags & dffx::prim_flags::kApplyPhysics ) != 0 );
			CHECK( ( p0.spawnFlags & dffx::spawn_flags::kRgbComponentInterp ) != 0 );
			CHECK( ( p0.spawnFlags & dffx::spawn_flags::kVelIsAbsolute ) != 0 );
			CHECK( ( p0.spawnFlags & dffx::spawn_flags::kAccelIsAbsolute ) != 0 );
			CHECK( std::fabs( p0.accel.minVal.x - 10.0f ) < 1e-4f );
			CHECK( std::fabs( p0.accel.maxVal.z - 60.0f ) < 1e-4f );
			CHECK( std::fabs( p0.radius.minVal - 12.0f ) < 1e-4f && std::fabs( p0.radius.maxVal - 24.0f ) < 1e-4f );
			CHECK( std::fabs( p0.height.minVal - 8.0f ) < 1e-4f && std::fabs( p0.height.maxVal - 16.0f ) < 1e-4f );
			CHECK( std::fabs( p0.bounce.minVal - 0.25f ) < 1e-4f && std::fabs( p0.bounce.maxVal - 0.65f ) < 1e-4f );
			CHECK( std::fabs( p0.bboxMin.x + 4.0f ) < 1e-4f && std::fabs( p0.bboxMax.z - 4.0f ) < 1e-4f );
			CHECK( std::fabs( p0.sizeParm.minVal - 40.0f ) < 1e-4f && std::fabs( p0.sizeParm.maxVal - 60.0f ) < 1e-4f );

			const auto &p1 = fx.primitives[1];
			CHECK( p1.type == dffx::PrimType::CameraShake );
			CHECK( std::fabs( p1.radius.minVal - 512.0f ) < 1e-4f && std::fabs( p1.radius.maxVal - 768.0f ) < 1e-4f );
			CHECK( std::fabs( p1.bounce.minVal - 3.0f ) < 1e-4f && std::fabs( p1.bounce.maxVal - 5.0f ) < 1e-4f );

			const auto &p2 = fx.primitives[2];
			CHECK( ( p2.spawnFlags & dffx::spawn_flags::kSndLessAttenuation ) != 0 );

			const auto &p3 = fx.primitives[3];
			CHECK( ( p3.flags & dffx::prim_flags::kG2Decals ) != 0 );
		}

		// Soft-particle depth fade must never erase lines/tails/oriented flashes/tiny sparks.
		CHECK( dffx::ComputeSoftParticleDist( 2, 0.3f, 0.0f ) < 0.0f );
		CHECK( dffx::ComputeSoftParticleDist( 1, 6.0f, 0.0f ) < 0.0f );
		CHECK( dffx::ComputeSoftParticleDist( 0, 1.5f, 0.0f ) < 0.0f );
		CHECK( std::fabs( dffx::ComputeSoftParticleDist( 0, 10.0f, 0.0f ) - 15.0f ) < 1e-4f );
		CHECK( std::fabs( dffx::ComputeSoftParticleDist( 0, 30.0f, 0.0f ) - 32.0f ) < 1e-4f );
		CHECK( std::fabs( dffx::ComputeSoftParticleDist( 0, 1.0f, 24.0f ) - 24.0f ) < 1e-4f );
		CHECK( dffx::ComputeSoftParticleDist( 0, 20.0f, -1.0f ) < 0.0f );
	}

	// 5. Loud refusal on bad header, missing effect block, or unknown key.
	{
		dffx::EffectDesc fx;
		std::string err;
		CHECK( !dffx::ParseEffectDfscript( "@version 1\n@kind data\nother { }\n", "bad.dfscript", {}, fx, err ) );
		CHECK( !err.empty() );

		err.clear();
		CHECK( !dffx::ParseEffectDfscript( "@version 1\n@kind data\neffect { p0 { type: bogus } }\n", "bad2.dfscript", {}, fx, err ) );
		CHECK( !err.empty() );

		err.clear();
		CHECK( !dffx::ParseEffectDfscript( "@version 1\n@kind data\neffect { p0 { type: particle; mystery_key: 1 } }\n", "bad3.dfscript", {}, fx, err ) );
		CHECK( !err.empty() );
	}

	if ( g_failures > 0 ) {
		std::fprintf( stderr, "dffx_parser_test: %d failure(s)\n", g_failures );
		return 1;
	}
	return 0;
}
