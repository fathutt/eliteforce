/*
===========================================================================
Copyright (C) 2026 Hazard Engine contributors

This file is part of the Hazard Engine source code.

Hazard Engine is free software; you can redistribute it and/or modify it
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

#ifndef HAZARD_TR_PBR_SPECIALTY_H
#define HAZARD_TR_PBR_SPECIALTY_H

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <vector>

namespace df3::pbr_specialty {

enum class DeckAlertMode : int {
	Normal    = 0,
	Caution   = 1,
	Red       = 2,
	Blackout  = 3,
	Blue      = 4,
	BlueAlert = 4
};

struct DeckAlertEval {
	float washRgb[3]       = { 0.0f, 0.0f, 0.0f };
	float ambientDim       = 0.0f;
	float crtTintRgb[3]    = { 1.0f, 1.0f, 1.0f };
	float pulseLightRgb[3] = { 0.0f, 0.0f, 0.0f };
	float pulseLightRadius = 0.0f;
	float screenLightScale = 1.0f;
};

struct ScreenLightCandidate {
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float color[3]  = { 0.45f, 0.72f, 0.95f };
	float radius    = 116.0f;
};

constexpr int kMaxWorldScreenLights = 64;

inline float SmoothStep( float e0, float e1, float x ) {
	if ( e1 <= e0 ) {
		return ( x >= e1 ) ? 1.0f : 0.0f;
	}
	const float t = std::clamp( ( x - e0 ) / ( e1 - e0 ), 0.0f, 1.0f );
	return t * t * ( 3.0f - 2.0f * t );
}

inline bool ContainsAsciiCi( const char *haystack, const char *needle ) {
	if ( !haystack || !needle || !needle[0] ) {
		return false;
	}
	for ( const char *h = haystack; *h; ++h ) {
		const char *a = h;
		const char *b = needle;
		while ( *a && *b && std::tolower( static_cast<unsigned char>( *a ) ) ==
							std::tolower( static_cast<unsigned char>( *b ) ) )
		{
			++a;
			++b;
		}
		if ( !*b ) {
			return true;
		}
	}
	return false;
}

// Local-room sphere parallax correction for IBL cubemap reflections (RND-01).
// Matches ParallaxCorrectCubemapDir() in assets/shaders/glsl/common/pbr.glsl.
inline void ParallaxCorrectReflectionDir(
	const float worldPos[3],
	const float reflDir[3],
	const float probeOrigin[3],
	float probeRadius,
	float outDir[3] )
{
	outDir[0] = reflDir[0];
	outDir[1] = reflDir[1];
	outDir[2] = reflDir[2];
	if ( probeRadius <= 0.5f ) {
		return;
	}
	const float px = worldPos[0] - probeOrigin[0];
	const float py = worldPos[1] - probeOrigin[1];
	const float pz = worldPos[2] - probeOrigin[2];
	const float b = px * reflDir[0] + py * reflDir[1] + pz * reflDir[2];
	const float c = ( px * px + py * py + pz * pz ) - probeRadius * probeRadius;
	const float disc = b * b - c;
	if ( disc < 0.0f ) {
		return;
	}
	const float t = -b + std::sqrt( disc );
	if ( t <= 0.0f ) {
		return;
	}
	const float hx = px + reflDir[0] * t;
	const float hy = py + reflDir[1] * t;
	const float hz = pz + reflDir[2] * t;
	const float len = std::sqrt( hx * hx + hy * hy + hz * hz );
	if ( len > 1e-4f ) {
		const float inv = 1.0f / len;
		outDir[0] = hx * inv;
		outDir[1] = hy * inv;
		outDir[2] = hz * inv;
	}
}

// Evaluate dynamic deck alert lighting state (Normal / Caution / Red / Blackout / BlueAlert).
inline DeckAlertEval EvaluateDeckAlert( DeckAlertMode mode, float intensity, float timeSec ) {
	DeckAlertEval out{};
	const float k = std::clamp( intensity, 0.0f, 1.0f );
	if ( mode == DeckAlertMode::Normal || k <= 0.001f ) {
		return out;
	}

	if ( mode == DeckAlertMode::Caution ) {
		const float pulse = 0.35f + 0.65f * std::pow( 0.5f + 0.5f * std::sin( timeSec * 3.45f ), 1.8f );
		out.washRgb[0] = 0.24f * pulse * k;
		out.washRgb[1] = 0.13f * pulse * k;
		out.washRgb[2] = 0.015f * pulse * k;
		out.ambientDim = 0.08f * k;
		out.crtTintRgb[0] = 1.0f + 0.18f * pulse * k;
		out.crtTintRgb[1] = 1.0f + 0.04f * pulse * k;
		out.crtTintRgb[2] = 1.0f - 0.32f * pulse * k;
		out.pulseLightRgb[0] = 0.58f * pulse * k;
		out.pulseLightRgb[1] = 0.32f * pulse * k;
		out.pulseLightRgb[2] = 0.04f * pulse * k;
		out.pulseLightRadius = 260.0f;
		out.screenLightScale = 0.92f;
	} else if ( mode == DeckAlertMode::Red ) {
		// Iconic asymmetric klaxon sweep (~0.75 Hz).
		const float pulse = 0.22f + 0.78f * std::pow( 0.5f + 0.5f * std::sin( timeSec * 4.71f ), 2.2f );
		out.washRgb[0] = 0.34f * pulse * k;
		out.washRgb[1] = 0.014f * pulse * k;
		out.washRgb[2] = 0.008f * pulse * k;
		out.ambientDim = ( 0.14f + 0.08f * ( 1.0f - pulse ) ) * k;
		out.crtTintRgb[0] = 1.0f + 0.35f * pulse * k;
		out.crtTintRgb[1] = 1.0f - 0.42f * pulse * k;
		out.crtTintRgb[2] = 1.0f - 0.48f * pulse * k;
		out.pulseLightRgb[0] = 0.85f * pulse * k;
		out.pulseLightRgb[1] = 0.04f * pulse * k;
		out.pulseLightRgb[2] = 0.02f * pulse * k;
		out.pulseLightRadius = 320.0f;
		out.screenLightScale = 0.85f;
	} else if ( mode == DeckAlertMode::Blackout ) {
		const float dip = 0.82f + 0.18f * std::sin( timeSec * 11.3f ) * std::cos( timeSec * 3.7f );
		out.washRgb[0] = 0.015f * dip * k;
		out.washRgb[1] = 0.025f * dip * k;
		out.washRgb[2] = 0.055f * dip * k;
		out.ambientDim = 0.58f * k;
		out.crtTintRgb[0] = 0.72f * dip;
		out.crtTintRgb[1] = 0.84f * dip;
		out.crtTintRgb[2] = 1.00f * dip;
		out.pulseLightRgb[0] = 0.20f * dip * k;
		out.pulseLightRgb[1] = 0.12f * dip * k;
		out.pulseLightRgb[2] = 0.05f * dip * k;
		out.pulseLightRadius = 180.0f;
		out.screenLightScale = 0.42f * dip;
	} else if ( mode == DeckAlertMode::BlueAlert ) {
		// Starfleet landing / EVA / hull-seal alert: cool sapphire-cyan pulsing beacon.
		const float pulse = 0.30f + 0.70f * std::pow( 0.5f + 0.5f * std::sin( timeSec * 3.90f ), 1.8f );
		out.washRgb[0] = 0.045f * pulse * k;
		out.washRgb[1] = 0.145f * pulse * k;
		out.washRgb[2] = 0.28f * pulse * k;
		out.ambientDim = 0.10f * k;
		out.crtTintRgb[0] = 1.0f - 0.22f * pulse * k;
		out.crtTintRgb[1] = 1.0f + 0.06f * pulse * k;
		out.crtTintRgb[2] = 1.0f + 0.28f * pulse * k;
		out.pulseLightRgb[0] = 0.18f * pulse * k;
		out.pulseLightRgb[1] = 0.58f * pulse * k;
		out.pulseLightRgb[2] = 1.00f * pulse * k;
		out.pulseLightRadius = 290.0f;
		out.screenLightScale = 0.94f;
	}

	return out;
}

inline float WrapLambertCpu( float rawNL, float wrap ) {
	const float denom = ( 1.0f + wrap ) * ( 1.0f + wrap );
	return std::max( ( rawNL + wrap ) / denom, 0.0f );
}

// Pure CPU mirror of dual-lobe warm dermal SSS in assets/shaders/glsl/common/pbr.glsl.
inline void ComputeDualLobeSubsurface(
	const float diffuse[3],
	const float sssColor[3],
	float sssStrength,
	float rawNL,
	float viewDotNegL,
	float outSss[3] )
{
	if ( sssStrength <= 0.0f ) {
		outSss[0] = outSss[1] = outSss[2] = 0.0f;
		return;
	}
	constexpr float kInvPi = 0.31830988618f;
	const float clampedNL = std::max( rawNL, 0.0f );
	const float narrowWrap = std::max( WrapLambertCpu( rawNL, 0.35f ) - clampedNL, 0.0f );
	const float wideWrap   = std::max( WrapLambertCpu( rawNL, 0.78f ) - clampedNL, 0.0f );
	const float backLight  = std::pow( std::clamp( viewDotNegL, 0.0f, 1.0f ), 3.0f ) * 0.42f * ( 1.0f - clampedNL * 0.55f );

	const float lobeMul[3] = { 1.0f, 0.62f, 0.42f };
	for ( int c = 0; c < 3; ++c ) {
		const float wideTint = sssColor[c] * ( 0.55f + 0.45f * lobeMul[c] );
		const float wrapScatter = sssColor[c] * ( narrowWrap * 0.65f ) + wideTint * ( wideWrap * 0.45f );
		outSss[c] = diffuse[c] * ( wrapScatter + sssColor[c] * backLight ) * ( sssStrength * kInvPi );
	}
}

// Cornea detection mask matching gen_frag.tmpl (explicit eye shader = 1, merged glossy eye <= 0.09 = 1, skin = 0).
inline float ComputeCorneaMask( float corneaHint, float roughness ) {
	if ( corneaHint > 0.75f ) {
		return 1.0f;
	}
	if ( corneaHint > 0.25f ) {
		return 1.0f - SmoothStep( 0.09f, 0.16f, roughness );
	}
	return 0.0f;
}

// Expanding 3D sonar pulse curve for tactical scanner mode.
inline void EvaluateTacticalScanWave(
	float timeSec,
	float intensity,
	float &outRadius,
	float &outEffectiveIntensity )
{
	const float k = std::clamp( intensity, 0.0f, 1.0f );
	if ( k <= 0.001f ) {
		outRadius = 0.0f;
		outEffectiveIntensity = 0.0f;
		return;
	}
	constexpr float kPeriodSec = 2.6f;
	constexpr float kMaxRadius = 740.0f;
	float phase = std::fmod( std::max( timeSec, 0.0f ), kPeriodSec ) / kPeriodSec;
	const float fadeIn  = SmoothStep( 0.0f, 0.08f, phase );
	const float fadeOut = 1.0f - SmoothStep( 0.78f, 1.0f, phase );
	outRadius = 18.0f + phase * kMaxRadius;
	outEffectiveIntensity = k * fadeIn * fadeOut;
}

// Precompute character skin / cornea material flags once at shader load (zero game names).
inline void ClassifySurfaceSpecialty( const char *shaderName, bool &outIsSkin, bool &outIsEye ) {
	outIsSkin = false;
	outIsEye  = false;
	if ( !shaderName || !shaderName[0] ) {
		return;
	}
	if ( ContainsAsciiCi( shaderName, "eyelash" ) || ContainsAsciiCi( shaderName, "eyebrow" ) ||
		 ContainsAsciiCi( shaderName, "eyelid" ) || ContainsAsciiCi( shaderName, "bullseye" ) ||
		 ContainsAsciiCi( shaderName, "waterfall" ) || ContainsAsciiCi( shaderName, "powerup" ) )
	{
		return;
	}
	if ( ContainsAsciiCi( shaderName, "cornea" ) || ContainsAsciiCi( shaderName, "iris" ) ||
		 ContainsAsciiCi( shaderName, "eyeball" ) || ContainsAsciiCi( shaderName, "-eyes" ) ||
		 ContainsAsciiCi( shaderName, "_eyes" ) || ContainsAsciiCi( shaderName, "/eyes" ) ||
		 ContainsAsciiCi( shaderName, "_eye" ) || ContainsAsciiCi( shaderName, "-eye" ) )
	{
		outIsEye = true;
		return;
	}
	if ( ContainsAsciiCi( shaderName, "helmet" ) || ContainsAsciiCi( shaderName, "visor" ) ||
		 ContainsAsciiCi( shaderName, "armor" ) || ContainsAsciiCi( shaderName, "metal" ) ||
		 ContainsAsciiCi( shaderName, "glass" ) || ContainsAsciiCi( shaderName, "hair" ) ||
		 ContainsAsciiCi( shaderName, "beard" ) || ContainsAsciiCi( shaderName, "console" ) ||
		 ContainsAsciiCi( shaderName, "screen" ) || ContainsAsciiCi( shaderName, "wall" ) ||
		 ContainsAsciiCi( shaderName, "door" ) || ContainsAsciiCi( shaderName, "floor" ) ||
		 ContainsAsciiCi( shaderName, "weapon" ) || ContainsAsciiCi( shaderName, "rifle" ) ||
		 ContainsAsciiCi( shaderName, "ship" ) || ContainsAsciiCi( shaderName, "hull" ) ||
		 ContainsAsciiCi( shaderName, "cyber" ) || ContainsAsciiCi( shaderName, "robot" ) ||
		 ContainsAsciiCi( shaderName, "drone" ) )
	{
		return;
	}
	if ( ContainsAsciiCi( shaderName, "head" ) || ContainsAsciiCi( shaderName, "face" ) ||
		 ContainsAsciiCi( shaderName, "skin" ) || ContainsAsciiCi( shaderName, "neck" ) ||
		 ContainsAsciiCi( shaderName, "hand" ) )
	{
		outIsSkin = true;
	}
}

// Estimate subtle linear console bounce tint from a terminal/display shader name.
inline void ClassifyScreenLightTint( const char *shaderName, float outRgb[3] ) {
	if ( ContainsAsciiCi( shaderName, "red" ) || ContainsAsciiCi( shaderName, "alert" ) ) {
		outRgb[0] = 0.42f; outRgb[1] = 0.14f; outRgb[2] = 0.10f;
	} else if ( ContainsAsciiCi( shaderName, "amber" ) || ContainsAsciiCi( shaderName, "orange" ) ||
				ContainsAsciiCi( shaderName, "gold" ) || ContainsAsciiCi( shaderName, "yellow" ) ) {
		outRgb[0] = 0.42f; outRgb[1] = 0.27f; outRgb[2] = 0.10f;
	} else if ( ContainsAsciiCi( shaderName, "green" ) || ContainsAsciiCi( shaderName, "bio" ) ||
				ContainsAsciiCi( shaderName, "med" ) ) {
		outRgb[0] = 0.14f; outRgb[1] = 0.40f; outRgb[2] = 0.24f;
	} else {
		// Calibrated neutral-cyan console glow (keeps dark corridors readable without oversaturating).
		outRgb[0] = 0.18f; outRgb[1] = 0.30f; outRgb[2] = 0.42f;
	}
}

// Spatially merge nearby terminal/console screen clusters so one console emits one soft bounce light.
inline void MergeScreenLightCandidates(
	const std::vector<ScreenLightCandidate> &input,
	float mergeDist,
	std::vector<ScreenLightCandidate> &out )
{
	out.clear();
	if ( input.empty() ) {
		return;
	}
	const float mergeDistSq = std::max( mergeDist, 1.0f ) * std::max( mergeDist, 1.0f );
	std::vector<int> counts;
	out.reserve( std::min<size_t>( input.size(), kMaxWorldScreenLights ) );
	counts.reserve( std::min<size_t>( input.size(), kMaxWorldScreenLights ) );

	for ( const ScreenLightCandidate &cand : input ) {
		int mergedIdx = -1;
		for ( size_t i = 0; i < out.size(); ++i ) {
			const float dx = cand.origin[0] - out[i].origin[0];
			const float dy = cand.origin[1] - out[i].origin[1];
			const float dz = cand.origin[2] - out[i].origin[2];
			if ( dx * dx + dy * dy + dz * dz <= mergeDistSq ) {
				mergedIdx = static_cast<int>( i );
				break;
			}
		}
		if ( mergedIdx >= 0 ) {
			const int prev = counts[static_cast<size_t>( mergedIdx )];
			const float inv = 1.0f / static_cast<float>( prev + 1 );
			ScreenLightCandidate &dst = out[static_cast<size_t>( mergedIdx )];
			for ( int k = 0; k < 3; ++k ) {
				dst.origin[k] = ( dst.origin[k] * static_cast<float>( prev ) + cand.origin[k] ) * inv;
				dst.color[k]  = ( dst.color[k]  * static_cast<float>( prev ) + cand.color[k] )  * inv;
			}
			dst.radius = std::max( dst.radius, cand.radius );
			counts[static_cast<size_t>( mergedIdx )] = prev + 1;
		} else if ( static_cast<int>( out.size() ) < kMaxWorldScreenLights ) {
			out.push_back( cand );
			counts.push_back( 1 );
		}
	}
}

// CIN-03: 3-point space lighting rig evaluator for orbital/skyportal ships and stations.
// Guarantees crisp key starlight + subtle planetary bounce fill even in unlit skyrooms.
struct SpaceLightRigInput {
	bool  explicitEnable = false;
	bool  isSkyPortal    = false;
	float keyDir[3]      = { 0.65f, -0.45f, 0.61f };
	float keyColor[3]    = { 1.35f, 1.28f, 1.16f };
	float fillColor[3]   = { 0.22f, 0.28f, 0.42f };
	float rimColor[3]    = { 0.48f, 0.64f, 0.96f };
};

inline bool ApplySpaceThreePointLight(
	const SpaceLightRigInput &rig,
	float ambientLight[3],
	float directedLight[3],
	float lightDir[3] )
{
	const float maxAmb = std::max( ambientLight[0], std::max( ambientLight[1], ambientLight[2] ) );
	const float maxDir = std::max( directedLight[0], std::max( directedLight[1], directedLight[2] ) );
	const bool darkSkyPortal = rig.isSkyPortal && ( maxAmb < 14.0f && maxDir < 14.0f );
	if ( !rig.explicitEnable && !darkSkyPortal ) {
		return false;
	}

	float kd[3] = { rig.keyDir[0], rig.keyDir[1], rig.keyDir[2] };
	const float kLen = std::sqrt( kd[0] * kd[0] + kd[1] * kd[1] + kd[2] * kd[2] );
	if ( kLen > 1e-4f ) {
		kd[0] /= kLen; kd[1] /= kLen; kd[2] /= kLen;
	} else {
		kd[0] = 0.65f; kd[1] = -0.45f; kd[2] = 0.61f;
	}

	const float kc[3] = {
		std::clamp( rig.keyColor[0], 0.0f, 3.0f ),
		std::clamp( rig.keyColor[1], 0.0f, 3.0f ),
		std::clamp( rig.keyColor[2], 0.0f, 3.0f )
	};
	const float fc[3] = {
		std::clamp( rig.fillColor[0], 0.0f, 2.0f ),
		std::clamp( rig.fillColor[1], 0.0f, 2.0f ),
		std::clamp( rig.fillColor[2], 0.0f, 2.0f )
	};

	for ( int c = 0; c < 3; ++c ) {
		ambientLight[c]  = fc[c] * 145.0f;
		directedLight[c] = kc[c] * 185.0f;
		lightDir[c]      = kd[c];
	}
	return true;
}

} // namespace df3::pbr_specialty

#endif // HAZARD_TR_PBR_SPECIALTY_H
