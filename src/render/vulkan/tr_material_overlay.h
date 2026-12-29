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

#ifndef DF3_TR_MATERIAL_OVERLAY_H
#define DF3_TR_MATERIAL_OVERLAY_H

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace df3::material_overlay {

// Dynamic single-pass PBR material overlay modes rendered in
// assets/shaders/glsl/gen_frag.tmpl (ENG-34). Written from scratch under GPLv2.
// Numeric values MUST match DF3_OVERLAY_* constants in src/core/render_types.h.
enum class OverlayMode : uint8_t {
	None      = 0,
	Shock     = 1, // Force Lightning / electroshock crackling surface filaments
	Protect   = 2, // Force Protect translucent emerald Fresnel shell + wave
	Absorb    = 3, // Force Absorb cobalt-cyan inward Fresnel barrier + crest
	RageDrain = 4, // Force Rage / Dark Side Drain pulsing crimson-amber veins
	Scorch    = 5, // Plasma / saber scorch: charred crust + glowing ember rim
	Tech      = 6, // Diegetic tech/shield hex-grid scan overlay + Fresnel rim
	ShieldHit = 7, // Localized ellipsoidal starship shield impact flare + ripple (CIN-03)
	Cloak     = 8, // Optical cloaking phase shimmer / Fresnel distortion (CLOAK-01)
	HoloGrid  = 9  // Holodeck emitter malfunction yellow-black wireframe grid (HOLO-01)
};

struct OverlayRequest {
	OverlayMode mode      = OverlayMode::None;
	uint8_t     intensity = 0;
	uint8_t     rgba[4]   = { 0, 0, 0, 0 }; // optional custom sRGB tint (0,0,0 -> mode default)
};

inline float SrgbByteToLinear( uint8_t v ) {
	const float s = static_cast<float>( v ) * ( 1.0f / 255.0f );
	return ( s <= 0.04045f ) ? ( s / 12.92f ) : std::pow( ( s + 0.055f ) / 1.055f, 2.4f );
}

// Pack entity overlay fields into vkUniformGlobal_t::overlayParams and overlayColor.
// Guarantees exact zero output when inactive (zero GPU cost and zero image drift).
inline void BuildOverlayUniforms(
	uint8_t modeByte,
	uint8_t intensityByte,
	const uint8_t rgba[4],
	float timeSec,
	float phaseOffset,
	float outParams[4],
	float outColor[4] )
{
	if ( modeByte == 0 || modeByte > static_cast<uint8_t>( OverlayMode::HoloGrid ) || intensityByte == 0 ) {
		outParams[0] = outParams[1] = outParams[2] = outParams[3] = 0.0f;
		outColor[0]  = outColor[1]  = outColor[2]  = outColor[3]  = 0.0f;
		return;
	}

	const OverlayMode mode = static_cast<OverlayMode>( modeByte );
	const float intensity = std::clamp( static_cast<float>( intensityByte ) * ( 1.0f / 255.0f ), 0.0f, 1.0f );

	// Default calibrated linear HDR tint + Fresnel rim exponent per mode.
	float r = 0.40f, g = 0.78f, b = 1.00f;
	float rimPow = 2.4f;
	float hdrBoost = 1.8f;

	switch ( mode ) {
		case OverlayMode::Shock:
			r = 0.36f; g = 0.74f; b = 1.00f;
			rimPow = 2.6f;
			hdrBoost = 1.95f;
			break;
		case OverlayMode::Protect:
			r = 0.14f; g = 0.92f; b = 0.42f;
			rimPow = 2.6f;
			hdrBoost = 1.65f;
			break;
		case OverlayMode::Absorb:
			r = 0.16f; g = 0.56f; b = 1.00f;
			rimPow = 2.5f;
			hdrBoost = 1.85f;
			break;
		case OverlayMode::RageDrain:
			r = 1.00f; g = 0.14f; b = 0.06f;
			rimPow = 2.5f;
			hdrBoost = 1.85f;
			break;
		case OverlayMode::Scorch:
			r = 1.00f; g = 0.24f; b = 0.03f;
			rimPow = 2.4f;
			hdrBoost = 1.80f;
			break;
		case OverlayMode::Tech:
			r = 0.18f; g = 0.84f; b = 1.00f;
			rimPow = 2.8f;
			hdrBoost = 1.6f;
			break;
		case OverlayMode::ShieldHit:
			r = 0.22f; g = 0.72f; b = 1.00f;
			rimPow = 2.2f;
			hdrBoost = 2.2f;
			break;
		case OverlayMode::Cloak:
			r = 0.24f; g = 0.72f; b = 1.00f;
			rimPow = 2.6f;
			hdrBoost = 1.65f;
			break;
		case OverlayMode::HoloGrid:
			r = 1.00f; g = 0.78f; b = 0.08f;
			rimPow = 2.4f;
			hdrBoost = 2.25f;
			break;
		case OverlayMode::None:
		default:
			break;
	}

	// Custom sRGB tint overrides default color if any RGB channel is non-zero.
	if ( rgba && ( rgba[0] != 0 || rgba[1] != 0 || rgba[2] != 0 ) ) {
		r = SrgbByteToLinear( rgba[0] );
		g = SrgbByteToLinear( rgba[1] );
		b = SrgbByteToLinear( rgba[2] );
	}

	outParams[0] = static_cast<float>( modeByte );
	outParams[1] = intensity;
	outParams[2] = timeSec;
	outParams[3] = phaseOffset;

	outColor[0] = r * hdrBoost;
	outColor[1] = g * hdrBoost;
	outColor[2] = b * hdrBoost;
	outColor[3] = rimPow;
}

// Deterministic priority selection for character/NPC dynamic PBR overlays.
// Priority: Shock > Rage/Drain > Protect+Absorb > Protect > Absorb > Scorch.
struct CharacterStatusInput {
	bool  shocked        = false;
	float shockFade      = 0.0f; // 0..1
	bool  forceRage      = false;
	bool  forceDrain     = false;
	bool  forceProtect   = false;
	bool  forceAbsorb    = false;
	bool  highForceLevel = false;
	float scorchFade     = 0.0f; // 0..1 cooling ember intensity after recent hit
};

inline OverlayRequest SelectCharacterOverlay( const CharacterStatusInput &st ) {
	OverlayRequest req;

	if ( st.shocked && st.shockFade > 0.01f ) {
		req.mode = OverlayMode::Shock;
		req.intensity = static_cast<uint8_t>( std::clamp( st.shockFade, 0.0f, 1.0f ) * 255.0f + 0.5f );
		return req;
	}
	if ( st.forceRage || st.forceDrain ) {
		req.mode = OverlayMode::RageDrain;
		req.intensity = st.forceRage ? 235 : 210;
		return req;
	}
	if ( st.forceProtect && st.forceAbsorb ) {
		req.mode = OverlayMode::Absorb;
		req.intensity = st.highForceLevel ? 240 : 185;
		// Aquamarine cyan blend when both Force Protect and Force Absorb are active.
		req.rgba[0] = 64;
		req.rgba[1] = 240;
		req.rgba[2] = 235;
		req.rgba[3] = 255;
		return req;
	}
	if ( st.forceProtect ) {
		req.mode = OverlayMode::Protect;
		req.intensity = st.highForceLevel ? 235 : 175;
		return req;
	}
	if ( st.forceAbsorb ) {
		req.mode = OverlayMode::Absorb;
		req.intensity = st.highForceLevel ? 235 : 175;
		return req;
	}
	if ( st.scorchFade > 0.02f ) {
		req.mode = OverlayMode::Scorch;
		req.intensity = static_cast<uint8_t>( std::clamp( st.scorchFade, 0.0f, 1.0f ) * 255.0f + 0.5f );
		return req;
	}
	return req;
}

} // namespace df3::material_overlay

#endif // DF3_TR_MATERIAL_OVERLAY_H
