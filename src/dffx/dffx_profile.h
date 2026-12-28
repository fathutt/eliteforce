/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// FX-19: Game-generation profiles for the shared dffx library (DF1/DF2/DF3/DF4).
// Keeps every game on its own visual tier when sharing .dfscript effects:
//   DF1 (1995 / 2.5D): crisp <=4x4 flipbooks, no HDR bloom, no soft depth, no distortion/blackbody/debris.
//   DF2 (1997 / early 3D): <=4x4 flipbooks, mild emissive (<=1.4), soft depth + erosion, no distortion/debris.
//   DF3 (2002-03 remaster / ME1 LE / OT): <=8x8 flipbooks, moderate HDR (<=3.5), soft depth, light distortion,
//                                         blackbody fireball cooling, subtle smoke inner glow, Jolt debris.
//   DF4 (2016+ next-gen): <=16x16 flipbooks, full HDR (<=12.0), full shading/refraction/TetFracture headroom.

#ifndef DFFX_PROFILE_H
#define DFFX_PROFILE_H

#include "dffx/dffx_registry.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <string>
#include <string_view>

namespace dffx {

struct ProfileCaps {
	uint16_t maxFlipbookDim = 8;
	float maxEmissive = 3.5f;
	float countScale = 1.0f;
	bool allowSoftParticles = true;
	bool allowErosion = true;
	bool allowDistortion = true;
	bool allowBlackbody = true;
	bool allowInnerGlow = true;
	bool allowDebris = true;
	// ENG-56: Retro texel quantization ladder across DF1 -> DF2 -> DF3 -> DF4.
	//   retroPixelTier: 3 = chunky 2.5D (DF1), 2 = medium early-3D (DF2),
	//                   1 = crisp OT remaster texels (DF3), 0 = smooth next-gen (DF4).
	uint8_t retroPixelTier = 1;
	uint16_t fxPixelGrid = 64;
	uint16_t saberAxialCells = 48;
	uint8_t saberRadialSteps = 6;
	// ENG-59..61: Boomer-shooter craft ladder across DF1 -> DF2 -> DF3 -> DF4.
	//   ditherMode: 3 = Bayer 6-bit (DF1), 2 = Bayer 7-bit (DF2), 1 = anti-banding (DF3), 0 = off (DF4).
	//   hitstopMs: client-side visual micro-freeze on heavy melee/crit impacts (ms).
	//   impactDebrisScale: 0 = off (DF1), 1 = light (DF2), 2 = full (DF3), 3 = heavy (DF4).
	uint8_t ditherMode = 1;
	uint16_t hitstopMs = 32;
	uint8_t impactDebrisScale = 2;
};

inline constexpr ProfileCaps GetProfileCaps( Profile profile ) noexcept {
	switch ( profile ) {
	case Profile::DF1:
		return ProfileCaps{
			4u,    // maxFlipbookDim
			1.0f,  // maxEmissive
			0.5f,  // countScale
			false, // allowSoftParticles
			false, // allowErosion
			false, // allowDistortion
			false, // allowBlackbody
			false, // allowInnerGlow
			false, // allowDebris
			3u,    // retroPixelTier (chunky 2.5D)
			24u,   // fxPixelGrid
			20u,   // saberAxialCells
			3u,    // saberRadialSteps
			3u,    // ditherMode (Bayer 4x4 6-bit)
			0u,    // hitstopMs
			0u     // impactDebrisScale
		};
	case Profile::DF2:
		return ProfileCaps{
			4u,    // maxFlipbookDim
			1.4f,  // maxEmissive
			0.75f, // countScale
			true,  // allowSoftParticles
			true,  // allowErosion
			false, // allowDistortion
			false, // allowBlackbody
			false, // allowInnerGlow
			false, // allowDebris
			2u,    // retroPixelTier (early 3D)
			36u,   // fxPixelGrid
			32u,   // saberAxialCells
			4u,    // saberRadialSteps
			2u,    // ditherMode (Bayer 4x4 7-bit)
			24u,   // hitstopMs
			1u     // impactDebrisScale
		};
	case Profile::DF4:
		return ProfileCaps{
			16u,   // maxFlipbookDim
			12.0f, // maxEmissive
			1.25f, // countScale
			true,  // allowSoftParticles
			true,  // allowErosion
			true,  // allowDistortion
			true,  // allowBlackbody
			true,  // allowInnerGlow
			true,  // allowDebris
			0u,    // retroPixelTier (smooth next-gen)
			0u,    // fxPixelGrid
			0u,    // saberAxialCells
			0u,    // saberRadialSteps
			0u,    // ditherMode (10-bit HDR off)
			40u,   // hitstopMs
			3u     // impactDebrisScale
		};
	case Profile::DF3:
	case Profile::Unspecified:
	default:
		return ProfileCaps{
			8u,    // maxFlipbookDim
			3.5f,  // maxEmissive
			1.0f,  // countScale
			true,  // allowSoftParticles
			true,  // allowErosion
			true,  // allowDistortion
			true,  // allowBlackbody
			true,  // allowInnerGlow
			true,  // allowDebris
			1u,    // retroPixelTier (OT remaster crisp retro texels)
			64u,   // fxPixelGrid
			48u,   // saberAxialCells
			6u,    // saberRadialSteps
			1u,    // ditherMode (subtle anti-banding)
			32u,   // hitstopMs
			2u     // impactDebrisScale
		};
	}
}

// Resolve ProfileCaps from a manual retro tier override (0=DF4 smooth .. 3=DF1 chunky).
inline constexpr ProfileCaps GetProfileCapsForRetroTier( int tier ) noexcept {
	if ( tier <= 0 ) {
		return GetProfileCaps( Profile::DF4 );
	}
	if ( tier == 1 ) {
		return GetProfileCaps( Profile::DF3 );
	}
	if ( tier == 2 ) {
		return GetProfileCaps( Profile::DF2 );
	}
	return GetProfileCaps( Profile::DF1 );
}

inline Profile ParseProfile( std::string_view raw ) noexcept {
	if ( raw.size() != 3 ) {
		return Profile::Unspecified;
	}
	const char c0 = static_cast<char>( std::tolower( static_cast<unsigned char>( raw[0] ) ) );
	const char c1 = static_cast<char>( std::tolower( static_cast<unsigned char>( raw[1] ) ) );
	const char c2 = raw[2];
	if ( c0 != 'd' || c1 != 'f' ) {
		return Profile::Unspecified;
	}
	switch ( c2 ) {
	case '1': return Profile::DF1;
	case '2': return Profile::DF2;
	case '3': return Profile::DF3;
	case '4': return Profile::DF4;
	default:  return Profile::Unspecified;
	}
}

inline constexpr const char *ProfileName( Profile profile ) noexcept {
	switch ( profile ) {
	case Profile::DF1: return "df1";
	case Profile::DF2: return "df2";
	case Profile::DF3: return "df3";
	case Profile::DF4: return "df4";
	default:           return "unspecified";
	}
}

inline bool PrimitiveMatchesProfile( const PrimitiveDesc &prim, Profile target ) noexcept {
	if ( target == Profile::Unspecified ) {
		return true;
	}
	const uint8_t t = static_cast<uint8_t>( target );
	if ( prim.minProfile != Profile::Unspecified && t < static_cast<uint8_t>( prim.minProfile ) ) {
		return false;
	}
	if ( prim.maxProfile != Profile::Unspecified && t > static_cast<uint8_t>( prim.maxProfile ) ) {
		return false;
	}
	return true;
}

// Adapts an EffectDesc in-place to the requested game profile:
//  - Drops primitives outside [minProfile, maxProfile] or disallowed types (e.g. Debris on DF1/DF2).
//  - Clamps flipbook resolution, HDR emissive, distortion, blackbody, inner glow, soft depth, and density.
inline void ApplyProfileToEffect( EffectDesc &effect, Profile target ) {
	if ( target == Profile::Unspecified ) {
		return;
	}
	const ProfileCaps caps = GetProfileCaps( target );
	effect.appliedProfile = target;

	auto &prims = effect.primitives;
	prims.erase(
		std::remove_if( prims.begin(), prims.end(), [&]( const PrimitiveDesc &p ) {
			if ( !PrimitiveMatchesProfile( p, target ) ) {
				return true;
			}
			if ( p.type == PrimType::Debris && !caps.allowDebris ) {
				return true;
			}
			return false;
		} ),
		prims.end() );

	for ( PrimitiveDesc &p : prims ) {
		if ( p.flipbookCols > caps.maxFlipbookDim ) {
			p.flipbookCols = caps.maxFlipbookDim;
		}
		if ( p.flipbookRows > caps.maxFlipbookDim ) {
			p.flipbookRows = caps.maxFlipbookDim;
		}
		if ( p.emissive > caps.maxEmissive ) {
			p.emissive = caps.maxEmissive;
		}
		if ( !caps.allowSoftParticles ) {
			p.softDistance = -1.0f;
		}
		if ( !caps.allowErosion ) {
			p.erosionStart = 0.0f;
			p.erosionEnd = 0.0f;
		}
		if ( !caps.allowDistortion ) {
			p.distortion = 0.0f;
		}
		if ( !caps.allowBlackbody ) {
			p.blackbody = 0.0f;
		}
		if ( !caps.allowInnerGlow ) {
			p.innerGlowStart = 0.0f;
			p.innerGlowEnd = 0.0f;
		}
		if ( caps.countScale != 1.0f &&
		     ( p.type == PrimType::Particle || p.type == PrimType::OrientedParticle || p.type == PrimType::Tail ) ) {
			auto scaleCount = [&]( int32_t v ) -> int32_t {
				if ( v <= 0 ) {
					return v;
				}
				const int32_t scaled = static_cast<int32_t>( std::lround( static_cast<double>( v ) * caps.countScale ) );
				return std::max<int32_t>( 1, scaled );
			};
			p.spawnCount.Set( scaleCount( p.spawnCount.minVal ), scaleCount( p.spawnCount.maxVal ) );
		}
	}
}

} // namespace dffx

#endif // DFFX_PROFILE_H
