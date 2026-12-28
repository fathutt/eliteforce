/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// P5-10 (ENG-64): Portable camera-centered 3D atmospheric air particles
// ("Mass Effect LE" style drifting dust motes, mist, jungle spores, embers,
// and micro-snow), lit honestly by 3D lightgrid + nearby dynamic lights.
// Zero Vulkan or Q3 engine dependencies so DF1/DF2/DF3/DF4 can share it.

#ifndef DF3_RENDER_VULKAN_TR_AIR_PARTICLES_H
#define DF3_RENDER_VULKAN_TR_AIR_PARTICLES_H

#include "tr_fx_batch.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace df3::air_particles {

// Packed into fxParams.x = fxMode | (kAirMoteFlag << 3) = 0 | 64 = 64.
// Read by assets/shaders/glsl/fx_particle.frag (useProceduralAirMote).
constexpr float kAirMoteFxMode = 64.0f;

constexpr int kMaxAirParticlesPerPass = 384;
constexpr float kNearClearStart = 34.0f;  // Strict crosshair/aim safe zone (alpha == 0)
constexpr float kNearClearEnd   = 82.0f;  // Full alpha reached past 82 units from camera

enum class Preset : uint8_t {
	None = 0,
	DustMotes,
	MistMotes,
	JungleSpores,
	AshEmbers,
	SnowDrift
};

struct PresetSpec {
	Preset preset = Preset::None;
	int baseCount = 0;            // Particle count at density 1.0
	float halfExtentXY = 360.0f;  // Camera-centered wrap-box half-size X/Y (world units)
	float halfExtentZ  = 210.0f;  // Camera-centered wrap-box half-size Z (world units)
	float minSize = 0.7f;         // Billboard world radius min
	float maxSize = 1.6f;         // Billboard world radius max
	float driftVel[3] = { 0.0f, 0.0f, 0.0f }; // Steady drift (world units / sec)
	float swirlAmp = 8.0f;        // Sinusoidal 3D organic meander amplitude
	float swirlFreq = 0.45f;      // Sinusoidal meander base frequency (rad/sec)
	float baseAlpha = 0.34f;      // Base opacity before light/fade modulation
	float baseColor[3] = { 1.0f, 1.0f, 1.0f };
	float litGain = 1.35f;        // Lightgrid radiance multiplier
	float dlightGain = 1.65f;     // Nearby dynamic light scatter multiplier
	float accentFraction = 0.0f;  // Fraction of particles using emissive accent (e.g. fireflies/embers)
	float accentColor[3] = { 1.0f, 0.65f, 0.25f };
	float accentEmissive = 0.0f;  // Self-illumination HDR intensity for accent particles (0 = honestly lit)
	float accentUpDrift = 0.0f;   // Extra vertical drift for accent particles (e.g. rising embers)
	float softnessParam = 0.15f;  // Packed into fireParams.z (<0.5 soft mote, >=0.5 glowing accent)
	float softDepthDist = 18.0f;  // Soft particle depth-fade distance against solid walls
};

struct PointLight {
	float pos[3] = { 0.0f, 0.0f, 0.0f };
	float radius = 0.0f;
	float color[3] = { 1.0f, 1.0f, 1.0f };
};

struct EvalParams {
	float camPos[3] = { 0.0f, 0.0f, 0.0f };
	float camForward[3] = { 1.0f, 0.0f, 0.0f };
	float timeSec = 0.0f;
	float density = 1.0f;         // Effective density multiplier (0..2)
	float presetWeight = 1.0f;    // Crossfade weight (0..1)
	bool hasTintOverride = false;
	float tintOverride[3] = { 1.0f, 1.0f, 1.0f };
	float tintWeight = 0.0f;      // 0..1 blend toward tintOverride
	float windVel[3] = { 0.0f, 0.0f, 0.0f }; // Optional gentle world wind contribution
	const PointLight *lights = nullptr;
	int lightCount = 0;
	uint32_t seedSalt = 0u;       // Distinct salt when blending A + B simultaneously
};

inline Preset ParsePresetName( std::string_view raw ) noexcept {
	std::string s;
	s.reserve( raw.size() );
	for ( char ch : raw ) {
		if ( !std::isspace( static_cast<unsigned char>( ch ) ) ) {
			s.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( ch ) ) ) );
		}
	}
	if ( s.empty() || s == "none" || s == "off" || s == "0" ) {
		return Preset::None;
	}
	if ( s == "dust_motes" || s == "dust" ) {
		return Preset::DustMotes;
	}
	if ( s == "mist_motes" || s == "mist" ) {
		return Preset::MistMotes;
	}
	if ( s == "jungle_spores" || s == "spores" || s == "jungle" ) {
		return Preset::JungleSpores;
	}
	if ( s == "ash_embers" || s == "embers" || s == "ash" ) {
		return Preset::AshEmbers;
	}
	if ( s == "snow_drift" || s == "snow" ) {
		return Preset::SnowDrift;
	}
	return Preset::None;
}

inline const char *PresetToString( Preset p ) noexcept {
	switch ( p ) {
		case Preset::DustMotes:    return "dust_motes";
		case Preset::MistMotes:    return "mist_motes";
		case Preset::JungleSpores: return "jungle_spores";
		case Preset::AshEmbers:    return "ash_embers";
		case Preset::SnowDrift:    return "snow_drift";
		case Preset::None:
		default:                   return "none";
	}
}

inline PresetSpec GetPresetSpec( Preset preset ) noexcept {
	PresetSpec spec{};
	spec.preset = preset;
	switch ( preset ) {
		case Preset::DustMotes:
			spec.baseCount      = 240;
			spec.halfExtentXY   = 340.0f;
			spec.halfExtentZ    = 190.0f;
			spec.minSize        = 0.70f;
			spec.maxSize        = 1.55f;
			spec.driftVel[0]    = 1.4f;
			spec.driftVel[1]    = -0.9f;
			spec.driftVel[2]    = 0.7f;
			spec.swirlAmp       = 9.0f;
			spec.swirlFreq      = 0.42f;
			spec.baseAlpha      = 0.36f;
			spec.baseColor[0]   = 0.96f;
			spec.baseColor[1]   = 0.91f;
			spec.baseColor[2]   = 0.80f;
			spec.litGain        = 1.45f;
			spec.dlightGain     = 1.85f;
			spec.accentFraction = 0.0f;
			spec.accentEmissive = 0.0f;
			spec.softnessParam  = 0.14f;
			spec.softDepthDist  = 18.0f;
			break;

		case Preset::MistMotes:
			spec.baseCount      = 220;
			spec.halfExtentXY   = 380.0f;
			spec.halfExtentZ    = 210.0f;
			spec.minSize        = 1.05f;
			spec.maxSize        = 2.15f;
			spec.driftVel[0]    = 8.5f;
			spec.driftVel[1]    = 3.2f;
			spec.driftVel[2]    = -1.2f;
			spec.swirlAmp       = 12.0f;
			spec.swirlFreq      = 0.36f;
			spec.baseAlpha      = 0.28f;
			spec.baseColor[0]   = 0.82f;
			spec.baseColor[1]   = 0.89f;
			spec.baseColor[2]   = 0.96f;
			spec.litGain        = 1.35f;
			spec.dlightGain     = 1.65f;
			spec.accentFraction = 0.0f;
			spec.accentEmissive = 0.0f;
			spec.softnessParam  = 0.34f; // Extra-soft airy mist bokeh
			spec.softDepthDist  = 24.0f;
			break;

		case Preset::JungleSpores:
			spec.baseCount      = 260;
			spec.halfExtentXY   = 370.0f;
			spec.halfExtentZ    = 210.0f;
			spec.minSize        = 0.80f;
			spec.maxSize        = 1.75f;
			spec.driftVel[0]    = 2.2f;
			spec.driftVel[1]    = -1.6f;
			spec.driftVel[2]    = 1.8f;
			spec.swirlAmp       = 14.0f;
			spec.swirlFreq      = 0.52f;
			spec.baseAlpha      = 0.34f;
			spec.baseColor[0]   = 0.82f;
			spec.baseColor[1]   = 0.93f;
			spec.baseColor[2]   = 0.72f;
			spec.litGain        = 1.40f;
			spec.dlightGain     = 2.00f;
			spec.accentFraction = 0.16f; // Rare subtle night fireflies
			spec.accentColor[0] = 0.86f;
			spec.accentColor[1] = 1.00f;
			spec.accentColor[2] = 0.48f;
			spec.accentEmissive = 1.25f;
			spec.accentUpDrift  = 2.5f;
			spec.softnessParam  = 0.18f;
			spec.softDepthDist  = 18.0f;
			break;

		case Preset::AshEmbers:
			spec.baseCount      = 250;
			spec.halfExtentXY   = 360.0f;
			spec.halfExtentZ    = 220.0f;
			spec.minSize        = 0.75f;
			spec.maxSize        = 1.70f;
			spec.driftVel[0]    = 5.5f;
			spec.driftVel[1]    = 2.0f;
			spec.driftVel[2]    = 6.5f;
			spec.swirlAmp       = 15.0f;
			spec.swirlFreq      = 0.65f;
			spec.baseAlpha      = 0.36f;
			spec.baseColor[0]   = 0.60f;
			spec.baseColor[1]   = 0.56f;
			spec.baseColor[2]   = 0.54f;
			spec.litGain        = 1.25f;
			spec.dlightGain     = 1.75f;
			spec.accentFraction = 0.34f; // Rising warm glowing embers
			spec.accentColor[0] = 1.35f;
			spec.accentColor[1] = 0.44f;
			spec.accentColor[2] = 0.10f;
			spec.accentEmissive = 1.55f;
			spec.accentUpDrift  = 14.0f;
			spec.softnessParam  = 0.16f;
			spec.softDepthDist  = 16.0f;
			break;

		case Preset::SnowDrift:
			spec.baseCount      = 280;
			spec.halfExtentXY   = 380.0f;
			spec.halfExtentZ    = 220.0f;
			spec.minSize        = 0.85f;
			spec.maxSize        = 1.85f;
			spec.driftVel[0]    = 14.0f;
			spec.driftVel[1]    = 4.5f;
			spec.driftVel[2]    = -12.0f;
			spec.swirlAmp       = 13.0f;
			spec.swirlFreq      = 0.58f;
			spec.baseAlpha      = 0.40f;
			spec.baseColor[0]   = 0.90f;
			spec.baseColor[1]   = 0.94f;
			spec.baseColor[2]   = 1.00f;
			spec.litGain        = 1.35f;
			spec.dlightGain     = 1.55f;
			spec.accentFraction = 0.0f;
			spec.accentEmissive = 0.0f;
			spec.softnessParam  = 0.08f; // Crisp soft snow flake
			spec.softDepthDist  = 14.0f;
			break;

		case Preset::None:
		default:
			spec.baseCount = 0;
			break;
	}
	return spec;
}

inline uint32_t HashU32( uint32_t x ) noexcept {
	x ^= x >> 16;
	x *= 0x7feb352du;
	x ^= x >> 15;
	x *= 0x846ca68bu;
	x ^= x >> 16;
	return x;
}

inline float Hash01( uint32_t seed ) noexcept {
	return static_cast<float>( HashU32( seed ) & 0x00ffffffu ) * ( 1.0f / 16777216.0f );
}

inline float Smoothstep( float edge0, float edge1, float x ) noexcept {
	const float span = edge1 - edge0;
	if ( span <= 1e-6f ) {
		return ( x >= edge1 ) ? 1.0f : 0.0f;
	}
	const float t = std::clamp( ( x - edge0 ) / span, 0.0f, 1.0f );
	return t * t * ( 3.0f - 2.0f * t );
}

// Wraps signed coordinate delta seamlessly into [-halfExtent, +halfExtent).
inline float WrapSigned( float delta, float halfExtent ) noexcept {
	const float span = halfExtent * 2.0f;
	if ( span <= 1e-4f ) {
		return 0.0f;
	}
	float r = std::fmod( delta + halfExtent, span );
	if ( r < 0.0f ) {
		r += span;
	}
	return r - halfExtent;
}

// Evaluates camera-centered atmospheric particles for one preset and appends
// GPU instances into outAlpha (honestly lit particles) and outAdditive
// (emissive fireflies / embers).
//
// LightGridFn signature: void( const float pos[3], float outLinearRgb[3] )
//   Returns linear HDR light radiance at world position `pos` (0 = pitch black).
template <typename LightGridFn>
inline void EmitAirParticles(
	Preset preset,
	const EvalParams &params,
	LightGridFn &&sampleLightGrid,
	std::vector<df3::fx::GpuFxInstance> &outAlpha,
	std::vector<df3::fx::GpuFxInstance> &outAdditive )
{
	if ( preset == Preset::None || params.density <= 0.001f || params.presetWeight <= 0.001f ) {
		return;
	}

	const PresetSpec spec = GetPresetSpec( preset );
	if ( spec.baseCount <= 0 ) {
		return;
	}

	const float clampedDensity = std::clamp( params.density, 0.0f, 2.0f );
	const int count = std::clamp(
		static_cast<int>( std::lround( static_cast<float>( spec.baseCount ) * clampedDensity ) ),
		0, kMaxAirParticlesPerPass );
	if ( count <= 0 ) {
		return;
	}

	float fwd[3] = { params.camForward[0], params.camForward[1], params.camForward[2] };
	const float fwdLen = std::sqrt( fwd[0] * fwd[0] + fwd[1] * fwd[1] + fwd[2] * fwd[2] );
	if ( fwdLen > 1e-4f ) {
		fwd[0] /= fwdLen;
		fwd[1] /= fwdLen;
		fwd[2] /= fwdLen;
	} else {
		fwd[0] = 1.0f;
		fwd[1] = 0.0f;
		fwd[2] = 0.0f;
	}

	const float tintW = params.hasTintOverride ? std::clamp( params.tintWeight, 0.0f, 1.0f ) : 0.0f;
	float baseTint[3] = {
		spec.baseColor[0] + ( params.tintOverride[0] - spec.baseColor[0] ) * tintW,
		spec.baseColor[1] + ( params.tintOverride[1] - spec.baseColor[1] ) * tintW,
		spec.baseColor[2] + ( params.tintOverride[2] - spec.baseColor[2] ) * tintW
	};

	// Gentle capped wind influence so heavy storms nudge mist/snow without streaking it.
	const float windCap = 24.0f;
	const float windX = std::clamp( params.windVel[0] * 0.04f, -windCap, windCap );
	const float windY = std::clamp( params.windVel[1] * 0.04f, -windCap, windCap );
	const float windZ = std::clamp( params.windVel[2] * 0.02f, -windCap * 0.5f, windCap * 0.5f );

	const float halfX = spec.halfExtentXY;
	const float halfY = spec.halfExtentXY;
	const float halfZ = spec.halfExtentZ;
	const float spanX = halfX * 2.0f;
	const float spanY = halfY * 2.0f;
	const float spanZ = halfZ * 2.0f;
	const float t = params.timeSec;
	const float weight = std::clamp( params.presetWeight, 0.0f, 1.0f );

	const uint32_t presetSalt = ( static_cast<uint32_t>( preset ) * 0x9e3779b9u ) ^ params.seedSalt;

	for ( int i = 0; i < count; ++i ) {
		const uint32_t s = presetSalt + static_cast<uint32_t>( i ) * 1664525u + 1013904223u;
		const float rx = Hash01( s + 1u );
		const float ry = Hash01( s + 2u );
		const float rz = Hash01( s + 3u );
		const float rSize = Hash01( s + 4u );
		const float rPhase = Hash01( s + 5u ) * 6.2831853f;
		const float rFreq = 0.72f + 0.56f * Hash01( s + 6u );
		const float rVelJitter = 0.65f + 0.70f * Hash01( s + 7u );
		const float rAccent = Hash01( s + 8u );
		const bool isAccent = ( spec.accentFraction > 0.0f && rAccent < spec.accentFraction );

		// Continuous world-space trajectory wrapped seamlessly into camera wrap-box.
		const float vx = ( spec.driftVel[0] + windX ) * rVelJitter;
		const float vy = ( spec.driftVel[1] + windY ) * rVelJitter;
		const float vz = ( spec.driftVel[2] + windZ + ( isAccent ? spec.accentUpDrift : 0.0f ) ) * rVelJitter;

		const float freq = spec.swirlFreq * rFreq;
		const float swX = std::sin( t * freq + rPhase ) * spec.swirlAmp;
		const float swY = std::cos( t * freq * 0.87f + rPhase * 1.31f ) * spec.swirlAmp;
		const float swZ = std::sin( t * freq * 0.63f + rPhase * 0.77f ) * ( spec.swirlAmp * 0.65f );

		const float baseX = rx * spanX + vx * t + swX;
		const float baseY = ry * spanY + vy * t + swY;
		const float baseZ = rz * spanZ + vz * t + swZ;

		const float relX = WrapSigned( baseX - params.camPos[0], halfX );
		const float relY = WrapSigned( baseY - params.camPos[1], halfY );
		const float relZ = WrapSigned( baseZ - params.camPos[2], halfZ );

		// Fast behind-camera cull (camera forward dot > 12u).
		const float forwardDot = relX * fwd[0] + relY * fwd[1] + relZ * fwd[2];
		if ( forwardDot <= 12.0f ) {
			continue;
		}

		const float dist = std::sqrt( relX * relX + relY * relY + relZ * relZ );
		if ( dist <= kNearClearStart ) {
			continue;
		}

		const float nearFade = Smoothstep( kNearClearStart, kNearClearEnd, dist );
		const float edgeX = 1.0f - Smoothstep( halfX * 0.76f, halfX, std::fabs( relX ) );
		const float edgeY = 1.0f - Smoothstep( halfY * 0.76f, halfY, std::fabs( relY ) );
		const float edgeZ = 1.0f - Smoothstep( halfZ * 0.76f, halfZ, std::fabs( relZ ) );
		const float boxFade = edgeX * edgeY * edgeZ;
		const float spatialFade = nearFade * boxFade * weight;
		if ( spatialFade <= 0.005f ) {
			continue;
		}

		const float worldPos[3] = {
			params.camPos[0] + relX,
			params.camPos[1] + relY,
			params.camPos[2] + relZ
		};

		// Gentle organic brightness shimmer (never strobing).
		const float twinkle = isAccent
			? ( 0.45f + 0.55f * ( 0.5f + 0.5f * std::sin( t * ( 1.4f * rFreq ) + rPhase * 2.1f ) ) )
			: ( 0.80f + 0.20f * std::sin( t * ( 0.9f * rFreq ) + rPhase ) );

		// Honest scene illumination: 3D lightgrid + nearby dynamic lights.
		float litRgb[3] = { 0.0f, 0.0f, 0.0f };
		sampleLightGrid( worldPos, litRgb );
		litRgb[0] = std::max( 0.0f, litRgb[0] ) * spec.litGain;
		litRgb[1] = std::max( 0.0f, litRgb[1] ) * spec.litGain;
		litRgb[2] = std::max( 0.0f, litRgb[2] ) * spec.litGain;

		if ( params.lights && params.lightCount > 0 ) {
			for ( int li = 0; li < params.lightCount; ++li ) {
				const PointLight &dl = params.lights[li];
				if ( dl.radius <= 1.0f ) {
					continue;
				}
				const float range = dl.radius * 1.25f;
				const float dx = worldPos[0] - dl.pos[0];
				const float dy = worldPos[1] - dl.pos[1];
				const float dz = worldPos[2] - dl.pos[2];
				const float d2 = dx * dx + dy * dy + dz * dz;
				if ( d2 >= range * range ) {
					continue;
				}
				const float d = std::sqrt( d2 );
				const float u = 1.0f - ( d / range );
				const float atten = u * u * spec.dlightGain;
				litRgb[0] += dl.color[0] * atten;
				litRgb[1] += dl.color[1] * atten;
				litRgb[2] += dl.color[2] * atten;
			}
		}

		// Clamp combined scene illumination to sane HDR range so a bright light never blows out.
		litRgb[0] = std::min( litRgb[0], 3.2f );
		litRgb[1] = std::min( litRgb[1], 3.2f );
		litRgb[2] = std::min( litRgb[2], 3.2f );

		const float radius = spec.minSize + ( spec.maxSize - spec.minSize ) * rSize;

		df3::fx::GpuFxInstance inst{};
		inst.posRadius[0] = worldPos[0];
		inst.posRadius[1] = worldPos[1];
		inst.posRadius[2] = worldPos[2];
		inst.posRadius[3] = isAccent ? ( radius * 1.22f ) : radius;

		inst.axisOrEnd[0] = 0.0f;
		inst.axisOrEnd[1] = 0.0f;
		inst.axisOrEnd[2] = 0.0f;
		inst.axisOrEnd[3] = 0.0f;

		inst.fxParams[0] = kAirMoteFxMode;
		inst.fxParams[1] = spec.softDepthDist;
		inst.fxParams[2] = 1.0f;
		inst.fxParams[3] = rPhase;

		inst.fireParams[0] = 0.0f;
		inst.fireParams[1] = 0.0f;
		inst.fireParams[2] = isAccent ? 0.85f : spec.softnessParam;
		inst.fireParams[3] = 0.0f;

		if ( isAccent && spec.accentEmissive > 0.001f ) {
			const float gain = spec.accentEmissive * twinkle * spatialFade;
			inst.color[0] = spec.accentColor[0] * gain;
			inst.color[1] = spec.accentColor[1] * gain;
			inst.color[2] = spec.accentColor[2] * gain;
			inst.color[3] = std::clamp( spatialFade * twinkle * 0.90f, 0.0f, 1.0f );
			outAdditive.push_back( inst );
		} else {
			const float maxLit = std::max( litRgb[0], std::max( litRgb[1], litRgb[2] ) );
			if ( maxLit <= 0.004f ) {
				// Pitch-black room: honestly invisible dust/mist (zero fake glow).
				continue;
			}
			// Alpha scales softly with light level in dark corners so dust emerges
			// naturally in shafts/lamps/weapon glow and fades out cleanly in shadow.
			const float lightVis = Smoothstep( 0.01f, 0.28f, maxLit );
			const float alpha = std::clamp( spec.baseAlpha * spatialFade * twinkle * ( 0.25f + 0.75f * lightVis ), 0.0f, 0.72f );
			if ( alpha <= 0.005f ) {
				continue;
			}
			inst.color[0] = baseTint[0] * litRgb[0];
			inst.color[1] = baseTint[1] * litRgb[1];
			inst.color[2] = baseTint[2] * litRgb[2];
			inst.color[3] = alpha;
			outAlpha.push_back( inst );
		}
	}
}

} // namespace df3::air_particles

#endif // DF3_RENDER_VULKAN_TR_AIR_PARTICLES_H
