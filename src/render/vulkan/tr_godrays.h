/*
===========================================================================
Copyright (C) 2026 DF3 contributors

This file is part of DF3.

DF3 is free software; you can redistribute it and/or modify it under the
terms of the GNU General Public License version 2 as published by the
Free Software Foundation.
===========================================================================
*/

// VOL-27 / P4-3 (ENG-36): Unified half-res screen-space volumetric atmosphere
// (Exponential Height Fog + Sun Godrays + Local Shadow/Cookie Light Shafts).
// Pure C++20 header with zero Vulkan dependencies (unit-tested in tests/godrays_test.cpp).

#ifndef DF3_TR_GODRAYS_H
#define DF3_TR_GODRAYS_H

#include "tr_motion_blur.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace df3::godrays {

inline constexpr int kBlueNoiseSize = 64;

// Exact 128-byte fragment push-constant block (fits 128B Vulkan floor).
struct PushData {
	float invViewProj[16];     // 64B: clip (Vulkan NDC, Reversed-Z) -> world
	float camOrgIntensity[4];  // 16B: xyz=camera world origin, w=sunShaftIntensity (0 when no sun)
	float sunDirScatter[4];    // 16B: xyz=unit dir towards sun, w=HG g anisotropy
	float sunColorMaxDist[4];  // 16B: rgb=linear HDR sun scatter color, w=maxMarchDist
	float depthStepParams[4];  // 16B: x=projB, y=projC, z=stepCount, w=ambientFloor
};

static_assert( sizeof( PushData ) == 128, "Godrays PushData must be 128 bytes" );

// Exponential height-fog parameters authored per-map on worldspawn or live via cvars/console.
struct HeightFogParams {
	bool  enabled      = false;
	float colorSrgb[3] = { 0.14f, 0.20f, 0.24f }; // sRGB input converted to linear HDR on upload
	float density      = 0.0018f;                 // base extinction per world unit at z <= planeZ
	float falloff      = 0.006f;                  // exponential vertical falloff per unit above planeZ
	float planeZ       = 0.0f;                    // world Z base elevation of the fog sheet
	float startDist    = 128.0f;                  // near fog-free zone around camera (world units)
	float maxOpacity   = 0.85f;                   // opacity ceiling [0..0.98] (minT = 1 - maxOpacity)
};

// Exact IEC 61966-2-1 sRGB -> linear conversion matching gamma.frag / tonemap.frag.
inline float SrgbToLinear( float c ) noexcept {
	if ( c <= 0.0f ) {
		return 0.0f;
	}
	if ( c <= 0.04045f ) {
		return c / 12.92f;
	}
	return std::pow( ( c + 0.055f ) / 1.055f, 2.4f );
}

// Parse an "r g b" string into clamped [0..1] sRGB floats.
inline bool ParseColorSrgb( const char *str, float outRgb[3] ) noexcept {
	if ( !str || !str[0] || !outRgb ) {
		return false;
	}
	float r = 0.0f, g = 0.0f, b = 0.0f;
	if ( std::sscanf( str, "%f %f %f", &r, &g, &b ) != 3 ) {
		return false;
	}
	outRgb[0] = std::clamp( r, 0.0f, 1.0f );
	outRgb[1] = std::clamp( g, 0.0f, 1.0f );
	outRgb[2] = std::clamp( b, 0.0f, 1.0f );
	return true;
}

// Analytical optical depth of rho(z) = density * exp(-falloff * max(0, z - planeZ))
// over a straight ray segment from zA to zB of Euclidean length segLen.
// Mirrors evalSegmentOpticalDepth() in assets/shaders/glsl/godrays_march.frag.
inline float EvalSegmentOpticalDepth(
	float zA, float zB, float segLen, float density, float falloff, float planeZ ) noexcept
{
	if ( segLen <= 0.0f || density <= 0.0f ) {
		return 0.0f;
	}
	if ( falloff <= 1e-6f ) {
		return density * segLen;
	}
	if ( zA <= planeZ && zB <= planeZ ) {
		return density * segLen;
	}
	if ( zA >= planeZ && zB >= planeZ ) {
		const float hA = zA - planeZ;
		const float hB = zB - planeZ;
		const float fDz = falloff * ( hB - hA );
		if ( std::fabs( fDz ) < 1e-4f ) {
			return density * std::exp( -falloff * 0.5f * ( hA + hB ) ) * segLen;
		}
		return density * segLen * ( std::exp( -falloff * hA ) - std::exp( -falloff * hB ) ) / fDz;
	}

	const float dz = zB - zA;
	const float fCross = std::clamp( ( planeZ - zA ) / dz, 0.0f, 1.0f );
	const float belowFrac = ( zA < planeZ ) ? fCross : ( 1.0f - fCross );
	const float aboveFrac = 1.0f - belowFrac;
	const float hMax = std::max( zA, zB ) - planeZ;
	const float fh = falloff * hMax;
	const float aboveAvg = ( fh < 1e-4f ) ? std::exp( -0.5f * fh ) : ( ( 1.0f - std::exp( -fh ) ) / fh );
	return density * segLen * ( belowFrac + aboveFrac * aboveAvg );
}

// Analytic ray-sphere intersection clamped to [0, tMax] for local light shaft culling.
inline bool IntersectRaySphere(
	const float rayOrg[3],
	const float rayDir[3],
	const float center[3],
	float radius,
	float tMax,
	float &outT0,
	float &outT1 ) noexcept
{
	if ( radius <= 0.0f || tMax <= 0.0f ) {
		return false;
	}
	const float ocx = rayOrg[0] - center[0];
	const float ocy = rayOrg[1] - center[1];
	const float ocz = rayOrg[2] - center[2];
	const float b = ocx * rayDir[0] + ocy * rayDir[1] + ocz * rayDir[2];
	const float c = ocx * ocx + ocy * ocy + ocz * ocz - radius * radius;
	const float disc = b * b - c;
	if ( disc <= 0.0f ) {
		return false;
	}
	const float sqrtD = std::sqrt( disc );
	const float t0 = std::max( -b - sqrtD, 0.0f );
	const float t1 = std::min( -b + sqrtD, tMax );
	if ( t1 <= t0 ) {
		return false;
	}
	outT0 = t0;
	outT1 = t1;
	return true;
}

// Parse optional volumetric height fog settings from the worldspawn entity in .dfw.
// Supports either compact single-key:
//   "heightfog" "<r> <g> <b> <density> <falloff> <planeZ> [startDist] [maxOpacity]"
// or individual keys: "height_fog", "height_fog_color", "height_fog_density",
// "height_fog_falloff", "height_fog_plane_z", "height_fog_start_dist", "height_fog_max_opacity".
inline bool ParseWorldHeightFog( const char *entityString, HeightFogParams &out ) {
	out = HeightFogParams{};
	if ( !entityString || !entityString[0] ) {
		return false;
	}

	auto ieq = []( const char *a, const char *b ) -> bool {
		while ( *a && *b ) {
			if ( std::tolower( static_cast<unsigned char>( *a ) ) !=
			     std::tolower( static_cast<unsigned char>( *b ) ) ) {
				return false;
			}
			++a;
			++b;
		}
		return *a == '\0' && *b == '\0';
	};

	auto nextToken = []( const char *&p, std::string &tok ) -> bool {
		tok.clear();
		while ( *p ) {
			while ( *p && static_cast<unsigned char>( *p ) <= ' ' ) {
				++p;
			}
			if ( p[0] == '/' && p[1] == '/' ) {
				while ( *p && *p != '\n' ) {
					++p;
				}
				continue;
			}
			break;
		}
		if ( !*p ) {
			return false;
		}
		if ( *p == '{' || *p == '}' ) {
			tok.push_back( *p++ );
			return true;
		}
		if ( *p == '"' ) {
			++p;
			while ( *p && *p != '"' ) {
				tok.push_back( *p++ );
			}
			if ( *p == '"' ) {
				++p;
			}
			return true;
		}
		while ( *p && static_cast<unsigned char>( *p ) > ' ' && *p != '{' && *p != '}' ) {
			tok.push_back( *p++ );
		}
		return !tok.empty();
	};

	const char *p = entityString;
	std::string tok, val;
	while ( nextToken( p, tok ) ) {
		if ( tok != "{" ) {
			continue;
		}
		bool isWorldspawn = false;
		bool anyHeightFogKey = false;
		bool explicitEnable = false;
		HeightFogParams parsed{};

		while ( nextToken( p, tok ) ) {
			if ( tok == "}" ) {
				break;
			}
			if ( !nextToken( p, val ) || val == "}" ) {
				break;
			}
			if ( ieq( tok.c_str(), "classname" ) ) {
				isWorldspawn = ieq( val.c_str(), "worldspawn" );
			} else if ( ieq( tok.c_str(), "heightfog" ) ) {
				float r = 0.0f, g = 0.0f, b = 0.0f, dens = 0.0f, fall = 0.0f, pz = 0.0f;
				float startD = parsed.startDist, maxOp = parsed.maxOpacity;
				const int n = std::sscanf( val.c_str(), "%f %f %f %f %f %f %f %f",
					&r, &g, &b, &dens, &fall, &pz, &startD, &maxOp );
				if ( n >= 6 ) {
					parsed.colorSrgb[0] = std::clamp( r, 0.0f, 1.0f );
					parsed.colorSrgb[1] = std::clamp( g, 0.0f, 1.0f );
					parsed.colorSrgb[2] = std::clamp( b, 0.0f, 1.0f );
					parsed.density = std::clamp( dens, 0.0f, 0.1f );
					parsed.falloff = std::clamp( fall, 0.0f, 0.2f );
					parsed.planeZ = pz;
					if ( n >= 7 ) {
						parsed.startDist = std::clamp( startD, 0.0f, 4096.0f );
					}
					if ( n >= 8 ) {
						parsed.maxOpacity = std::clamp( maxOp, 0.0f, 0.98f );
					}
					anyHeightFogKey = true;
					explicitEnable = ( parsed.density > 1e-6f );
				}
			} else if ( ieq( tok.c_str(), "height_fog" ) ) {
				anyHeightFogKey = true;
				explicitEnable = ( std::atoi( val.c_str() ) != 0 );
			} else if ( ieq( tok.c_str(), "height_fog_color" ) ) {
				ParseColorSrgb( val.c_str(), parsed.colorSrgb );
			} else if ( ieq( tok.c_str(), "height_fog_density" ) ) {
				parsed.density = std::clamp( std::strtof( val.c_str(), nullptr ), 0.0f, 0.1f );
				anyHeightFogKey = true;
			} else if ( ieq( tok.c_str(), "height_fog_falloff" ) ) {
				parsed.falloff = std::clamp( std::strtof( val.c_str(), nullptr ), 0.0f, 0.2f );
			} else if ( ieq( tok.c_str(), "height_fog_plane_z" ) || ieq( tok.c_str(), "height_fog_planez" ) ) {
				parsed.planeZ = std::strtof( val.c_str(), nullptr );
			} else if ( ieq( tok.c_str(), "height_fog_start_dist" ) || ieq( tok.c_str(), "height_fog_start" ) ) {
				parsed.startDist = std::clamp( std::strtof( val.c_str(), nullptr ), 0.0f, 4096.0f );
			} else if ( ieq( tok.c_str(), "height_fog_max_opacity" ) ) {
				parsed.maxOpacity = std::clamp( std::strtof( val.c_str(), nullptr ), 0.0f, 0.98f );
			}
		}

		if ( isWorldspawn ) {
			if ( anyHeightFogKey && explicitEnable && parsed.density > 1e-6f ) {
				parsed.enabled = true;
				out = parsed;
				return true;
			}
			return false;
		}
	}
	return false;
}

// Henyey-Greenstein Mie forward-scattering phase with a smooth directional cone
// so sunbeams read cleanly toward the sun and through sunlit openings while
// looking away from the sun into shadowed geometry never washes shadows white.
inline float EvalPhase( float cosTheta, float g, float ambientFloor ) noexcept {
	const float t = std::clamp( ( cosTheta - ( -0.10f ) ) / ( 0.65f - ( -0.10f ) ), 0.0f, 1.0f );
	const float cone = t * t * ( 3.0f - 2.0f * t );
	const float g2 = g * g;
	const float denom = std::max( 1.0f + g2 - 2.0f * g * cosTheta, 0.05f );
	const float hg = ( 1.0f - g2 ) / ( 4.0f * 3.14159265f * denom * std::sqrt( denom ) );
	return std::clamp( ( ambientFloor + hg * 1.05f ) * cone, 0.0f, 2.2f );
}

// Deterministic 64x64 high-frequency tiled dithering noise (R2-scrambled
// interleaved gradient / rank-1 lattice) in linear RGBA8 (R used by shader).
inline void BuildBlueNoise64Rgba8( uint8_t outRgba[kBlueNoiseSize * kBlueNoiseSize * 4] ) noexcept {
	float base[kBlueNoiseSize * kBlueNoiseSize];
	constexpr double kPhi2 = 1.32471795724474602596;
	constexpr double kA1 = 1.0 / kPhi2;
	constexpr double kA2 = 1.0 / ( kPhi2 * kPhi2 );

	for ( int y = 0; y < kBlueNoiseSize; ++y ) {
		for ( int x = 0; x < kBlueNoiseSize; ++x ) {
			const double v = std::fmod(
				0.5 + kA1 * static_cast<double>( x ) * 17.0 + kA2 * static_cast<double>( y ) * 31.0
				+ 0.25 * std::sin( static_cast<double>( x * 7 + y * 13 ) * ( 6.28318530718 / 64.0 ) ),
				1.0 );
			base[y * kBlueNoiseSize + x] = static_cast<float>( v < 0.0 ? v + 1.0 : v );
		}
	}

	int order[kBlueNoiseSize * kBlueNoiseSize];
	for ( int i = 0; i < kBlueNoiseSize * kBlueNoiseSize; ++i ) {
		order[i] = i;
	}
	std::sort( order, order + ( kBlueNoiseSize * kBlueNoiseSize ), [&]( int a, int b ) {
		return base[a] < base[b];
	} );

	constexpr float kInvMaxRank = 1.0f / static_cast<float>( kBlueNoiseSize * kBlueNoiseSize - 1 );
	for ( int rank = 0; rank < kBlueNoiseSize * kBlueNoiseSize; ++rank ) {
		const int idx = order[rank];
		const uint8_t u8 = static_cast<uint8_t>( std::clamp( static_cast<float>( rank ) * kInvMaxRank * 255.0f + 0.5f, 0.0f, 255.0f ) );
		outRgba[idx * 4 + 0] = u8;
		outRgba[idx * 4 + 1] = u8;
		outRgba[idx * 4 + 2] = u8;
		outRgba[idx * 4 + 3] = 255;
	}
}

// Unified atmosphere push-constant builder (P4-3): activates whenever sun shafts,
// exponential height fog, OR local volumetric light shafts are enabled (works on
// enclosed interiors with zero sun).
inline bool BuildAtmospherePushData(
	const float currViewProj[16],
	const float projMatrix[16],
	const float camOrigin[3],
	const float sunDirIn[3],
	const float sunLight255[3],
	float sunIntensity,
	float maxDist,
	bool heightFogActive,
	bool localShaftsActive,
	PushData &out ) noexcept
{
	if ( !currViewProj || !projMatrix || !camOrigin ) {
		return false;
	}

	const float sLen = sunDirIn
		? std::sqrt( sunDirIn[0] * sunDirIn[0] + sunDirIn[1] * sunDirIn[1] + sunDirIn[2] * sunDirIn[2] )
		: 0.0f;
	const float sunLum = sunLight255 ? ( sunLight255[0] + sunLight255[1] + sunLight255[2] ) : 0.0f;
	const bool sunValid = ( sunIntensity > 0.001f ) && ( sLen >= 1e-4f ) && ( sunLum > 0.01f );

	if ( !sunValid && !heightFogActive && !localShaftsActive ) {
		return false;
	}

	if ( std::fabs( projMatrix[11] ) < 1e-6f ) {
		return false;
	}

	float invVP[16];
	if ( !df3::motion_blur::InvertMat4( currViewProj, invVP ) ) {
		return false;
	}

	std::memcpy( out.invViewProj, invVP, sizeof( out.invViewProj ) );

	out.camOrgIntensity[0] = camOrigin[0];
	out.camOrgIntensity[1] = camOrigin[1];
	out.camOrgIntensity[2] = camOrigin[2];
	out.camOrgIntensity[3] = sunValid ? std::clamp( sunIntensity, 0.0f, 4.0f ) : 0.0f;

	if ( sunValid ) {
		out.sunDirScatter[0] = sunDirIn[0] / sLen;
		out.sunDirScatter[1] = sunDirIn[1] / sLen;
		out.sunDirScatter[2] = sunDirIn[2] / sLen;
		const float scale = 1.0f / 255.0f;
		out.sunColorMaxDist[0] = std::max( sunLight255[0] * scale, 0.0f );
		out.sunColorMaxDist[1] = std::max( sunLight255[1] * scale, 0.0f );
		out.sunColorMaxDist[2] = std::max( sunLight255[2] * scale, 0.0f );
	} else {
		out.sunDirScatter[0] = 0.0f;
		out.sunDirScatter[1] = 0.0f;
		out.sunDirScatter[2] = 1.0f;
		out.sunColorMaxDist[0] = 0.0f;
		out.sunColorMaxDist[1] = 0.0f;
		out.sunColorMaxDist[2] = 0.0f;
	}
	out.sunDirScatter[3] = 0.78f; // Henyey-Greenstein forward anisotropy
	out.sunColorMaxDist[3] = std::clamp( maxDist, 256.0f, 16384.0f );

	out.depthStepParams[0] = -projMatrix[10] / projMatrix[11];
	out.depthStepParams[1] = -projMatrix[14] / projMatrix[11];
	out.depthStepParams[2] = 24.0f; // sun raymarch step count
	out.depthStepParams[3] = 0.02f; // low isotropic trace (cone zeroes back-scatter)
	return true;
}

inline bool BuildPushData(
	const float currViewProj[16],
	const float projMatrix[16],
	const float camOrigin[3],
	const float sunDirIn[3],
	const float sunLight255[3],
	float intensity,
	float maxDist,
	PushData &out ) noexcept
{
	return BuildAtmospherePushData(
		currViewProj, projMatrix, camOrigin, sunDirIn, sunLight255,
		intensity, maxDist, false, false, out );
}

// P5-9 (ENG-53): Reference aerial perspective sky-blend weight matching godrays_march.frag.
// Prevents sky tint from bleeding into dark enclosed rooms inside the lightgrid while
// smoothly blending distant outdoor terrain and horizons into the sky cubemap gradient.
inline float ComputeAerialSkyBlendWeight(
	float dist,
	bool inGrid,
	float gridLuma,
	float skyBlend ) noexcept
{
	const float sb = std::clamp( skyBlend, 0.0f, 1.0f );
	if ( sb <= 1e-5f ) {
		return 0.0f;
	}
	auto smoothstep = []( float e0, float e1, float x ) noexcept -> float {
		const float t = std::clamp( ( x - e0 ) / ( e1 - e0 ), 0.0f, 1.0f );
		return t * t * ( 3.0f - 2.0f * t );
	};
	const float distAerial = smoothstep( 900.0f, 4200.0f, dist );
	const float outdoorMask = inGrid ? std::clamp( gridLuma * 2.4f, 0.0f, 1.0f ) : 1.0f;
	const float w = sb * ( inGrid ? ( distAerial * outdoorMask ) : ( 0.75f + 0.25f * distAerial ) );
	return std::clamp( w, 0.0f, 0.85f );
}

// P5-9 (ENG-53): Reference volumetric scatter gain for unshadowed dynamic lights
// (blaster bolts, lightsaber glow, explosions) inside active height fog.
inline float ComputeFogDlightGain(
	float fogDensity,
	float heightAbovePlane,
	float fogFalloff,
	float dlightScatter ) noexcept
{
	if ( fogDensity <= 1e-6f || dlightScatter <= 1e-4f ) {
		return 0.0f;
	}
	const float hFactor = std::exp( -std::max( fogFalloff, 0.0f ) * std::max( 0.0f, heightAbovePlane ) );
	const float mediumDensity = hFactor * std::clamp( fogDensity * 520.0f, 0.0f, 1.6f );
	return dlightScatter * 0.42f * mediumDensity;
}

} // namespace df3::godrays

#endif // DF3_TR_GODRAYS_H
