/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

This file is part of the DF3 Engine source code.

DF3 Engine is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#ifndef DF3_TR_SURFACE_SPRITE_CARDS_H
#define DF3_TR_SURFACE_SPRITE_CARDS_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3::surface_sprites {

// P4-4 (ENG-35): Multi-card crossed grass sprites (1 = legacy billboard,
// 2 = cross2 0/90 deg, 3 = star3 0/60/120 deg).
//
// All three layouts live inside one 72-byte static index buffer using disjoint
// vertex-index bands (gl_VertexIndex >> 2):
//   cardSlot 0     : single-card legacy billboard (6 indices, firstIndex 0)
//   cardSlot 1..2  : cross2 0/90 deg              (12 indices, firstIndex 6)
//   cardSlot 3..5  : star3  0/60/120 deg          (18 indices, firstIndex 18)
//
// This enables instant live r_surfaceSpritesCards 1|2|3 switching and per-.dfm
// sscards overrides with zero pipeline variants, zero VBO changes, and zero
// extra push constants.
inline constexpr uint16_t kCardIndices[36] = {
	// 1-card (slot 0: verts 0..3)
	0, 1, 2, 2, 3, 0,
	// cross2 (slots 1..2: verts 4..11)
	4, 5, 6, 6, 7, 4,
	8, 9, 10, 10, 11, 8,
	// star3 (slots 3..5: verts 12..23)
	12, 13, 14, 14, 15, 12,
	16, 17, 18, 18, 19, 16,
	20, 21, 22, 22, 23, 20
};

struct CardIndexRange {
	uint32_t firstIndex;
	uint32_t indexCount;
};

inline constexpr CardIndexRange GetCardIndexRange( uint32_t cardCount ) noexcept {
	if ( cardCount == 2u ) {
		return { 6u, 12u };
	}
	if ( cardCount >= 3u ) {
		return { 18u, 18u };
	}
	return { 0u, 6u };
}

// Resolve effective card count for a surface sprite stage.
// Only plain vertical sprites (type == SURFSPRITE_VERTICAL and facing neither
// FACE_UP nor FACE_NORMAL) use multi-card geometry; all oriented, face-up,
// flattened, effect, and weather sprites stay strictly on 1 card.
inline uint32_t ResolveCardCount(
	int spriteType,
	int spriteFacing,
	int materialCardsOverride,
	int cvarCardsDefault,
	int verticalTypeId,
	int normalFacingId ) noexcept
{
	if ( spriteType != verticalTypeId || spriteFacing != normalFacingId ) {
		return 1u;
	}
	const int requested = ( materialCardsOverride > 0 ) ? materialCardsOverride : cvarCardsDefault;
	return static_cast<uint32_t>( std::clamp( requested, 1, 3 ) );
}

// ENG-46 (BUG-14): Normalize byte stage constantColor (0..255) into [0..1]
// before sRGB-to-linear conversion so tinted rgb:const grass materials do not
// clamp to pure white (1, 1, 1).
inline void ResolveConstSpriteColor( const uint8_t constantColor[4], float outRgb[3] ) noexcept {
	constexpr float kInv255 = 1.0f / 255.0f;
	outRgb[0] = std::clamp( static_cast<float>( constantColor[0] ) * kInv255, 0.0f, 1.0f );
	outRgb[1] = std::clamp( static_cast<float>( constantColor[1] ) * kInv255, 0.0f, 1.0f );
	outRgb[2] = std::clamp( static_cast<float>( constantColor[2] ) * kInv255, 0.0f, 1.0f );
}

// Map linear sky sun/moon radiance into a directional modulation weight for
// multi-card grass tufts (0 = indoor/no sky light, ~0.65 = night moon, ~0.85 = daylight).
inline float ComputeSunDirectionalStrength( const float sunColorLinear[3] ) noexcept {
	const float maxC = std::max( sunColorLinear[0], std::max( sunColorLinear[1], sunColorLinear[2] ) );
	if ( maxC <= 1e-4f ) {
		return 0.0f;
	}
	const float t = std::clamp( std::sqrt( maxC / 0.85f ), 0.0f, 1.0f );
	return 0.55f + 0.30f * t;
}

// Exact CPU reference matching surface_sprite_vert.tmpl multi-card wrap-diffuse
// and backlit blade-tip translucency.
inline float EvalMultiCardDirectionalFactor(
	const float cardDirXY[2],
	const float viewDirXYZ[3],
	const float lightDirXYZ[3],
	float dirStrength,
	float isLowerVertex ) noexcept
{
	const float eff = std::clamp( dirStrength, 0.0f, 1.0f );
	if ( eff <= 1e-4f ) {
		return 1.0f;
	}

	float nx = -cardDirXY[1];
	float ny =  cardDirXY[0];
	if ( nx * viewDirXYZ[0] + ny * viewDirXYZ[1] < 0.0f ) {
		nx = -nx;
		ny = -ny;
	}
	const float nz = 0.35f;
	const float nLen = std::sqrt( nx * nx + ny * ny + nz * nz );
	const float invN = ( nLen > 1e-6f ) ? ( 1.0f / nLen ) : 1.0f;
	const float cardN[3] = { nx * invN, ny * invN, nz * invN };

	const float lLen = std::sqrt( lightDirXYZ[0] * lightDirXYZ[0] + lightDirXYZ[1] * lightDirXYZ[1] + lightDirXYZ[2] * lightDirXYZ[2] );
	const float invL = ( lLen > 1e-6f ) ? ( 1.0f / lLen ) : 1.0f;
	const float sunL[3] = { lightDirXYZ[0] * invL, lightDirXYZ[1] * invL, lightDirXYZ[2] * invL };

	const float ndotl = cardN[0] * sunL[0] + cardN[1] * sunL[1] + cardN[2] * sunL[2];
	const float wrapNdotL = std::clamp( ( ndotl + 0.35f ) / 1.35f, 0.0f, 1.0f );
	const float dirShade = 0.48f + ( 1.12f - 0.48f ) * wrapNdotL;

	const float vLen = std::sqrt( viewDirXYZ[0] * viewDirXYZ[0] + viewDirXYZ[1] * viewDirXYZ[1] + viewDirXYZ[2] * viewDirXYZ[2] );
	float backLit = 0.0f;
	if ( vLen > 1e-4f ) {
		const float invV = 1.0f / vLen;
		const float tx = -sunL[0];
		const float ty = -sunL[1];
		const float tz = std::max( 0.15f, sunL[2] * 0.35f );
		const float tLen = std::sqrt( tx * tx + ty * ty + tz * tz );
		const float invT = ( tLen > 1e-6f ) ? ( 1.0f / tLen ) : 1.0f;
		const float backDot = std::clamp(
			viewDirXYZ[0] * invV * ( tx * invT ) +
			viewDirXYZ[1] * invV * ( ty * invT ) +
			viewDirXYZ[2] * invV * ( tz * invT ),
			0.0f, 1.0f );
		backLit = backDot * backDot * ( 1.0f - isLowerVertex ) * 0.36f;
	}

	return 1.0f + ( ( dirShade + backLit ) - 1.0f ) * eff;
}

} // namespace df3::surface_sprites

#endif // DF3_TR_SURFACE_SPRITE_CARDS_H
