// SKY-15: Pure C++20 math and preset resolver for procedural orbital planet sky
// (analytical sphere, Fresnel/Rayleigh atmosphere rim, day/night terminator,
// planetary rings with planet shadow, and starfield; zero Vulkan/engine deps).

#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace df3::sky_orbital {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr float kDegToRad = kPi / 180.0f;

// Generic astronomical styles (kept game-agnostic per PLATFORM-01).
enum class PlanetStyle : uint32_t {
	GasGiant    = 0, // Zonal storm bands & eddies
	Terrestrial = 1, // Continents, specular ocean & drifting cloud layer
	AridRocky   = 2, // Ridged/cratered rocky surface
};

struct OrbitalParams {
	float dir[3]           = { 0.70f, -0.35f, -0.25f };
	float angularRadiusDeg = 28.0f; // Half-angle subtended by planet sphere [2..80]
	float atmoRatio        = 1.06f; // Outer atmosphere radius / planet radius [1.01..1.25]
	float atmoColor[3]     = { 0.95f, 0.48f, 0.20f };
	float atmoThickness    = 1.0f;  // [0..2] (0 = airless body)
	float surfaceColorA[3] = { 0.82f, 0.42f, 0.16f };
	float surfaceColorB[3] = { 0.48f, 0.18f, 0.08f };
	float nightColor[3]    = { 0.0f, 0.0f, 0.0f }; // Night-side emissive city/lava glow
	float sunDir[3]        = { -0.55f, 0.65f, 0.52f };
	float sunColor[3]      = { 2.8f, 2.5f, 2.1f };
	float cloudCoverage    = 0.35f; // [0..1]
	float spinSpeed        = 0.015f; // rad/s
	float starDensity      = 1.0f;  // [0..2]
	float terminatorSoft   = 0.14f; // Twilight softness
	float ringNormal[3]    = { 0.0f, 0.0f, 0.0f }; // Length < 0.5 disables rings
	float ringInner        = 1.35f; // In planet radii
	float ringOuter        = 0.0f;  // <= ringInner disables rings
	uint32_t style         = static_cast<uint32_t>( PlanetStyle::GasGiant );
	bool hasPlanet         = true;  // false for pure deep_space / borg_nebula / warp_cruise
	float nebulaTint[3]    = { 0.011f, 0.016f, 0.032f };
	float warpSpeed        = 0.0f;  // [0..1] GPU warp starfield streak speed
	float warpDir[3]       = { 1.0f, 0.0f, 0.0f };
};

inline void NormalizeOrDefault( const float in[3], float out[3], float dx, float dy, float dz ) {
	const float lenSq = in[0] * in[0] + in[1] * in[1] + in[2] * in[2];
	if ( lenSq > 1e-8f ) {
		const float inv = 1.0f / std::sqrt( lenSq );
		out[0] = in[0] * inv;
		out[1] = in[1] * inv;
		out[2] = in[2] * inv;
	} else {
		out[0] = dx;
		out[1] = dy;
		out[2] = dz;
	}
}

inline bool StrEqualsIgnoreCase( const char *a, const char *b ) {
	if ( !a || !b ) return false;
	while ( *a && *b ) {
		if ( std::tolower( static_cast<unsigned char>( *a ) ) !=
		     std::tolower( static_cast<unsigned char>( *b ) ) ) {
			return false;
		}
		++a;
		++b;
	}
	return *a == '\0' && *b == '\0';
}

// Resolves a named generic astronomical preset into OrbitalParams.
// Returns true if recognized; false leaves out untouched.
inline bool ResolvePreset( const char *name, OrbitalParams &out ) {
	if ( !name || !name[0] ) {
		return false;
	}
	OrbitalParams p{};
	if ( StrEqualsIgnoreCase( name, "gas_amber" ) ) {
		p.dir[0] = 0.72f; p.dir[1] = -0.32f; p.dir[2] = -0.22f;
		p.angularRadiusDeg = 32.0f;
		p.atmoRatio = 1.07f;
		p.atmoColor[0] = 1.00f; p.atmoColor[1] = 0.50f; p.atmoColor[2] = 0.22f;
		p.atmoThickness = 1.15f;
		p.surfaceColorA[0] = 0.85f; p.surfaceColorA[1] = 0.44f; p.surfaceColorA[2] = 0.18f;
		p.surfaceColorB[0] = 0.45f; p.surfaceColorB[1] = 0.16f; p.surfaceColorB[2] = 0.08f;
		p.cloudCoverage = 0.40f;
		p.spinSpeed = 0.014f;
		p.style = static_cast<uint32_t>( PlanetStyle::GasGiant );
	} else if ( StrEqualsIgnoreCase( name, "ecumenopolis" ) ) {
		p.dir[0] = 0.65f; p.dir[1] = -0.40f; p.dir[2] = -0.35f;
		p.angularRadiusDeg = 28.0f;
		p.atmoRatio = 1.06f;
		p.atmoColor[0] = 0.45f; p.atmoColor[1] = 0.68f; p.atmoColor[2] = 1.00f;
		p.atmoThickness = 1.05f;
		p.surfaceColorA[0] = 0.34f; p.surfaceColorA[1] = 0.37f; p.surfaceColorA[2] = 0.42f;
		p.surfaceColorB[0] = 0.20f; p.surfaceColorB[1] = 0.22f; p.surfaceColorB[2] = 0.26f;
		p.nightColor[0] = 1.60f; p.nightColor[1] = 1.12f; p.nightColor[2] = 0.55f;
		p.cloudCoverage = 0.25f;
		p.spinSpeed = 0.010f;
		p.style = static_cast<uint32_t>( PlanetStyle::AridRocky );
	} else if ( StrEqualsIgnoreCase( name, "gas_teal" ) ) {
		p.dir[0] = 0.68f; p.dir[1] = 0.38f; p.dir[2] = -0.25f;
		p.angularRadiusDeg = 24.0f;
		p.atmoRatio = 1.08f;
		p.atmoColor[0] = 0.32f; p.atmoColor[1] = 0.82f; p.atmoColor[2] = 0.92f;
		p.atmoThickness = 1.10f;
		p.surfaceColorA[0] = 0.24f; p.surfaceColorA[1] = 0.62f; p.surfaceColorA[2] = 0.70f;
		p.surfaceColorB[0] = 0.14f; p.surfaceColorB[1] = 0.32f; p.surfaceColorB[2] = 0.44f;
		p.cloudCoverage = 0.45f;
		p.spinSpeed = 0.018f;
		p.ringNormal[0] = -0.18f; p.ringNormal[1] = 0.36f; p.ringNormal[2] = 0.915f;
		p.ringInner = 1.38f;
		p.ringOuter = 2.35f;
		p.style = static_cast<uint32_t>( PlanetStyle::GasGiant );
	} else if ( StrEqualsIgnoreCase( name, "arid_red" ) ) {
		p.dir[0] = 0.70f; p.dir[1] = -0.25f; p.dir[2] = -0.32f;
		p.angularRadiusDeg = 26.0f;
		p.atmoRatio = 1.045f;
		p.atmoColor[0] = 0.88f; p.atmoColor[1] = 0.38f; p.atmoColor[2] = 0.22f;
		p.atmoThickness = 0.65f;
		p.surfaceColorA[0] = 0.56f; p.surfaceColorA[1] = 0.24f; p.surfaceColorA[2] = 0.14f;
		p.surfaceColorB[0] = 0.26f; p.surfaceColorB[1] = 0.12f; p.surfaceColorB[2] = 0.09f;
		p.cloudCoverage = 0.08f;
		p.spinSpeed = 0.010f;
		p.style = static_cast<uint32_t>( PlanetStyle::AridRocky );
	} else if ( StrEqualsIgnoreCase( name, "gas_crimson" ) ) {
		// Rich crimson-terracotta gas giant with swirling amber-white cloud deck & glowing limb halo.
		p.dir[0] = 0.56f; p.dir[1] = -0.30f; p.dir[2] = 0.58f;
		p.angularRadiusDeg = 22.0f;
		p.atmoRatio = 1.11f;
		p.atmoColor[0] = 1.00f; p.atmoColor[1] = 0.44f; p.atmoColor[2] = 0.24f;
		p.atmoThickness = 1.35f;
		p.surfaceColorA[0] = 0.78f; p.surfaceColorA[1] = 0.24f; p.surfaceColorA[2] = 0.16f;
		p.surfaceColorB[0] = 0.36f; p.surfaceColorB[1] = 0.10f; p.surfaceColorB[2] = 0.09f;
		p.cloudCoverage = 0.52f;
		p.spinSpeed = 0.014f;
		p.style = static_cast<uint32_t>( PlanetStyle::GasGiant );
	} else if ( StrEqualsIgnoreCase( name, "ice_moon" ) ) {
		// Ringed icy moon with crisp cyan-blue limb atmosphere and drifting frost clouds.
		p.dir[0] = 0.48f; p.dir[1] = 0.36f; p.dir[2] = 0.56f;
		p.angularRadiusDeg = 14.0f;
		p.atmoRatio = 1.10f;
		p.atmoColor[0] = 0.48f; p.atmoColor[1] = 0.78f; p.atmoColor[2] = 1.00f;
		p.atmoThickness = 1.15f;
		p.surfaceColorA[0] = 0.68f; p.surfaceColorA[1] = 0.78f; p.surfaceColorA[2] = 0.88f;
		p.surfaceColorB[0] = 0.34f; p.surfaceColorB[1] = 0.46f; p.surfaceColorB[2] = 0.62f;
		p.cloudCoverage = 0.38f;
		p.spinSpeed = 0.012f;
		p.ringNormal[0] = -0.22f; p.ringNormal[1] = 0.34f; p.ringNormal[2] = 0.914f;
		p.ringInner = 1.38f;
		p.ringOuter = 2.15f;
		p.style = static_cast<uint32_t>( PlanetStyle::AridRocky );
	} else if ( StrEqualsIgnoreCase( name, "terrestrial" ) ) {
		p.dir[0] = 0.72f; p.dir[1] = -0.30f; p.dir[2] = -0.28f;
		p.angularRadiusDeg = 27.0f;
		p.atmoRatio = 1.06f;
		p.atmoColor[0] = 0.30f; p.atmoColor[1] = 0.62f; p.atmoColor[2] = 1.00f;
		p.atmoThickness = 1.10f;
		p.surfaceColorA[0] = 0.06f; p.surfaceColorA[1] = 0.22f; p.surfaceColorA[2] = 0.48f; // ocean
		p.surfaceColorB[0] = 0.22f; p.surfaceColorB[1] = 0.42f; p.surfaceColorB[2] = 0.18f; // land
		p.cloudCoverage = 0.48f;
		p.spinSpeed = 0.012f;
		p.style = static_cast<uint32_t>( PlanetStyle::Terrestrial );
	} else if ( StrEqualsIgnoreCase( name, "deep_space" ) ) {
		p.hasPlanet = false;
		p.angularRadiusDeg = 0.0f;
		p.starDensity = 1.35f;
		p.nebulaTint[0] = 0.010f; p.nebulaTint[1] = 0.016f; p.nebulaTint[2] = 0.036f;
	} else if ( StrEqualsIgnoreCase( name, "borg_nebula" ) ) {
		p.hasPlanet = false;
		p.angularRadiusDeg = 0.0f;
		p.starDensity = 1.25f;
		p.nebulaTint[0] = 0.008f; p.nebulaTint[1] = 0.044f; p.nebulaTint[2] = 0.018f;
	} else if ( StrEqualsIgnoreCase( name, "romulan_space" ) ) {
		p.hasPlanet = false;
		p.angularRadiusDeg = 0.0f;
		p.starDensity = 1.30f;
		p.nebulaTint[0] = 0.007f; p.nebulaTint[1] = 0.032f; p.nebulaTint[2] = 0.038f;
	} else if ( StrEqualsIgnoreCase( name, "delta_quadrant" ) ) {
		p.hasPlanet = true;
		p.dir[0] = 0.52f; p.dir[1] = 0.44f; p.dir[2] = 0.30f;
		p.angularRadiusDeg = 13.5f;
		p.atmoRatio = 1.10f;
		p.atmoColor[0] = 0.42f; p.atmoColor[1] = 0.72f; p.atmoColor[2] = 1.00f;
		p.atmoThickness = 1.20f;
		p.surfaceColorA[0] = 0.46f; p.surfaceColorA[1] = 0.62f; p.surfaceColorA[2] = 0.78f;
		p.surfaceColorB[0] = 0.24f; p.surfaceColorB[1] = 0.30f; p.surfaceColorB[2] = 0.52f;
		p.cloudCoverage = 0.42f;
		p.spinSpeed = 0.011f;
		p.starDensity = 1.40f;
		p.nebulaTint[0] = 0.022f; p.nebulaTint[1] = 0.014f; p.nebulaTint[2] = 0.046f;
		p.ringNormal[0] = -0.22f; p.ringNormal[1] = 0.34f; p.ringNormal[2] = 0.914f;
		p.ringInner = 1.38f;
		p.ringOuter = 2.15f;
		p.style = static_cast<uint32_t>( PlanetStyle::AridRocky );
	} else if ( StrEqualsIgnoreCase( name, "warp_cruise" ) ) {
		p.hasPlanet = false;
		p.angularRadiusDeg = 0.0f;
		p.starDensity = 1.35f;
		p.nebulaTint[0] = 0.008f; p.nebulaTint[1] = 0.016f; p.nebulaTint[2] = 0.040f;
		p.warpSpeed = 0.62f;
		p.warpDir[0] = 1.0f; p.warpDir[1] = 0.0f; p.warpDir[2] = 0.0f;
	} else {
		return false;
	}
	NormalizeOrDefault( p.dir, p.dir, 1.0f, 0.0f, 0.0f );
	NormalizeOrDefault( p.sunDir, p.sunDir, -0.55f, 0.65f, 0.52f );
	NormalizeOrDefault( p.warpDir, p.warpDir, 1.0f, 0.0f, 0.0f );
	out = p;
	return true;
}

// Places a unit-radius planet sphere along unitDir so it subtends angularRadiusDeg.
// Center distance d = 1 / sin(rad); ray origin is at (0, 0, 0).
// Returns (0,0,0) when angularRadiusDeg <= 0.01 (pure deep_space / warp_cruise mode).
inline void ComputePlanetCenter( const float unitDir[3], float angularRadiusDeg, float outCenter[3] ) {
	if ( angularRadiusDeg <= 0.01f ) {
		outCenter[0] = 0.0f;
		outCenter[1] = 0.0f;
		outCenter[2] = 0.0f;
		return;
	}
	float d[3];
	NormalizeOrDefault( unitDir, d, 1.0f, 0.0f, 0.0f );
	const float deg = std::clamp( angularRadiusDeg, 2.0f, 80.0f );
	const float dist = 1.0f / std::sin( deg * kDegToRad );
	outCenter[0] = d[0] * dist;
	outCenter[1] = d[1] * dist;
	outCenter[2] = d[2] * dist;
}

// Analytical ray-sphere intersection: ray P(t) = origin + t * dir (dir unit).
inline bool SolveRaySphere( const float origin[3],
                            const float dir[3],
                            const float center[3],
                            float radius,
                            float &tNear,
                            float &tFar ) {
	const float oc[3] = {
		origin[0] - center[0],
		origin[1] - center[1],
		origin[2] - center[2]
	};
	const float b = oc[0] * dir[0] + oc[1] * dir[1] + oc[2] * dir[2];
	const float c = oc[0] * oc[0] + oc[1] * oc[1] + oc[2] * oc[2] - radius * radius;
	const float disc = b * b - c;
	if ( disc < 0.0f ) {
		return false;
	}
	const float sq = std::sqrt( disc );
	tNear = -b - sq;
	tFar = -b + sq;
	return tFar > 0.0f;
}

inline float Smoothstep( float edge0, float edge1, float x ) {
	const float denom = edge1 - edge0;
	if ( std::fabs( denom ) < 1e-6f ) {
		return x < edge0 ? 0.0f : 1.0f;
	}
	const float t = std::clamp( ( x - edge0 ) / denom, 0.0f, 1.0f );
	return t * t * ( 3.0f - 2.0f * t );
}

// ENV-01: Pure CPU twin of skyorbital.frag cylindrical warp basis & pole attenuation.
inline void BuildWarpBasis( const float warpDirIn[3], float outFwd[3], float outRight[3], float outUp[3] ) {
	NormalizeOrDefault( warpDirIn, outFwd, 1.0f, 0.0f, 0.0f );
	const float refUp[3] = { 0.0f, ( std::fabs( outFwd[2] ) < 0.92f ) ? 0.0f : 1.0f,
	                         ( std::fabs( outFwd[2] ) < 0.92f ) ? 1.0f : 0.0f };
	const float rawR[3] = {
		outFwd[1] * refUp[2] - outFwd[2] * refUp[1],
		outFwd[2] * refUp[0] - outFwd[0] * refUp[2],
		outFwd[0] * refUp[1] - outFwd[1] * refUp[0]
	};
	NormalizeOrDefault( rawR, outRight, 0.0f, 1.0f, 0.0f );
	outUp[0] = outRight[1] * outFwd[2] - outRight[2] * outFwd[1];
	outUp[1] = outRight[2] * outFwd[0] - outRight[0] * outFwd[2];
	outUp[2] = outRight[0] * outFwd[1] - outRight[1] * outFwd[0];
}

// Evaluates finite, pole-safe warp streak envelope factor in [0, 1] for unit rayDir.
inline float EvalWarpPoleAttenuation( const float rayDir[3], const float warpDir[3], float warpSpeed ) {
	if ( !std::isfinite( warpSpeed ) || warpSpeed <= 0.001f ) {
		return 0.0f;
	}
	float r[3], w[3];
	NormalizeOrDefault( rayDir, r, 1.0f, 0.0f, 0.0f );
	NormalizeOrDefault( warpDir, w, 1.0f, 0.0f, 0.0f );
	const float cosT = std::clamp( r[0] * w[0] + r[1] * w[1] + r[2] * w[2], -1.0f, 1.0f );
	const float sinT = std::sqrt( std::max( 1.0f - cosT * cosT, 1e-5f ) );
	const float poleMask = Smoothstep( 0.035f, 0.24f, sinT );
	return poleMask * std::clamp( warpSpeed, 0.0f, 1.0f );
}

// Day/night terminator lighting factor in [0, 1] matching skyorbital.frag.
inline float EvalTerminator( const float normal[3], const float sunDir[3], float softness ) {
	const float s = std::clamp( softness, 0.02f, 0.5f );
	const float ndl = normal[0] * sunDir[0] + normal[1] * sunDir[1] + normal[2] * sunDir[2];
	return Smoothstep( -s, s + 0.15f, ndl );
}

// Surface Fresnel atmosphere scatter strength matching skyorbital.frag.
inline float EvalAtmosphereFresnel( const float viewDir[3],
                                    const float normal[3],
                                    const float sunDir[3],
                                    float thickness ) {
	if ( thickness <= 0.0f ) {
		return 0.0f;
	}
	const float ndv = std::max( -( normal[0] * viewDir[0] + normal[1] * viewDir[1] + normal[2] * viewDir[2] ), 0.0f );
	const float fresnel = std::pow( 1.0f - ndv, 3.5f );
	const float ndl = normal[0] * sunDir[0] + normal[1] * sunDir[1] + normal[2] * sunDir[2];
	const float sunWrap = Smoothstep( -0.35f, 0.45f, ndl );
	return fresnel * sunWrap * std::clamp( thickness, 0.0f, 2.0f );
}

// Exterior glowing atmosphere halo intensity for rays passing outside the solid sphere
// (r = 1.0) through the outer shell (r = atmoRadius > 1.0).
inline float EvalExteriorAtmosphere( const float rayDir[3],
                                     const float planetCenter[3],
                                     float atmoRadius,
                                     const float sunDir[3],
                                     float thickness ) {
	if ( thickness <= 0.0f || atmoRadius <= 1.001f ) {
		return 0.0f;
	}
	const float origin[3] = { 0.0f, 0.0f, 0.0f };
	float tA0 = 0.0f, tA1 = 0.0f;
	if ( !SolveRaySphere( origin, rayDir, planetCenter, atmoRadius, tA0, tA1 ) ) {
		return 0.0f;
	}
	const float tMid = std::max( 0.5f * ( std::max( tA0, 0.0f ) + tA1 ), 0.0f );
	const float p[3] = {
		rayDir[0] * tMid - planetCenter[0],
		rayDir[1] * tMid - planetCenter[1],
		rayDir[2] * tMid - planetCenter[2]
	};
	const float dPerp = std::sqrt( p[0] * p[0] + p[1] * p[1] + p[2] * p[2] );
	const float h = std::clamp( ( dPerp - 1.0f ) / ( atmoRadius - 1.0f ), 0.0f, 1.0f );
	// ENG-57: Dual-exponential limb profile matching sky_planet_common.h.
	const float innerBand = std::exp( -6.8f * h ) * ( 1.0f - h );
	const float outerHalo = std::exp( -2.4f * h ) * ( 1.0f - h * h ) * 0.42f;
	const float density = innerBand + outerHalo;

	float limbN[3];
	NormalizeOrDefault( p, limbN, 0.0f, 0.0f, 1.0f );
	const float ndl = limbN[0] * sunDir[0] + limbN[1] * sunDir[1] + limbN[2] * sunDir[2];
	const float sunWrap = Smoothstep( -0.42f, 0.42f, ndl );
	return density * sunWrap * std::clamp( thickness, 0.0f, 2.0f );
}

// ENG-57: Pure CPU model of detached cloud shell shadow & daytime aerial perspective
// blend matching sky_planet_common.h (unit-tested in sky_orbital_test.cpp).
inline float EvalDetachedCloudShadow( float cloudDensity, float ndl ) noexcept {
	const float d = std::clamp( cloudDensity, 0.0f, 1.0f );
	return 1.0f - d * 0.58f * Smoothstep( -0.05f, 0.20f, ndl );
}

inline void EvalGroundOverlayAerialBlend( const float hostSkyRgb[3],
                                          const float planetRgb[3],
                                          float hostDayFactor,
                                          float outRgb[3] ) noexcept {
	const float dayFade = std::clamp( hostDayFactor * 0.88f, 0.0f, 0.88f );
	const float planetScale = 1.0f - dayFade * 0.18f;
	for ( int c = 0; c < 3; ++c ) {
		outRgb[c] = std::max( hostSkyRgb[c], 0.0f ) * dayFade
		          + std::max( planetRgb[c], 0.0f ) * planetScale;
	}
}

// Analytical intersection of ray from origin with planetary ring plane + planet shadow test.
inline bool SolveRayRing( const float rayDir[3],
                          const float planetCenter[3],
                          const float ringNormal[3],
                          float innerR,
                          float outerR,
                          const float sunDir[3],
                          float &outT,
                          float &outRadialT,
                          bool &outInShadow ) {
	outT = 0.0f;
	outRadialT = 0.0f;
	outInShadow = false;
	if ( outerR <= innerR + 1e-4f ) {
		return false;
	}
	const float rnLenSq = ringNormal[0] * ringNormal[0] + ringNormal[1] * ringNormal[1] + ringNormal[2] * ringNormal[2];
	if ( rnLenSq < 0.25f ) {
		return false;
	}
	float n[3];
	NormalizeOrDefault( ringNormal, n, 0.0f, 0.0f, 1.0f );

	const float denom = rayDir[0] * n[0] + rayDir[1] * n[1] + rayDir[2] * n[2];
	if ( std::fabs( denom ) < 1e-5f ) {
		return false;
	}
	const float numer = planetCenter[0] * n[0] + planetCenter[1] * n[1] + planetCenter[2] * n[2];
	const float t = numer / denom;
	if ( t <= 0.0f ) {
		return false;
	}

	const float hit[3] = {
		rayDir[0] * t - planetCenter[0],
		rayDir[1] * t - planetCenter[1],
		rayDir[2] * t - planetCenter[2]
	};
	const float r = std::sqrt( hit[0] * hit[0] + hit[1] * hit[1] + hit[2] * hit[2] );
	if ( r < innerR || r > outerR ) {
		return false;
	}

	outT = t;
	outRadialT = ( r - innerR ) / ( outerR - innerR );

	// Test shadow cast by unit planet sphere along sunDir from ring hit point.
	const float hitWorld[3] = { rayDir[0] * t, rayDir[1] * t, rayDir[2] * t };
	float s0 = 0.0f, s1 = 0.0f;
	outInShadow = SolveRaySphere( hitWorld, sunDir, planetCenter, 1.0f, s0, s1 ) && ( s1 > 0.0f && s0 > -0.001f );
	return true;
}

// P5-8: Bit-exact 3D integer value noise & FBM mirroring skyorbital.frag for
// CPU cubemap baking (skyCubeImage -> water reflections + vk_convolve_sky_ibl).
inline uint32_t SkyOrbitalMix( uint32_t qx, uint32_t qy, uint32_t qz ) noexcept {
	qx *= 1597334673u;
	qy *= 3812015801u;
	qz *= 2798796415u;
	uint32_t h = ( qx ^ qy ^ qz ) * 1597334673u;
	h ^= h >> 15u;
	h *= 2246822519u;
	h ^= h >> 13u;
	return h;
}

inline float Hash31( int ix, int iy, int iz ) noexcept {
	const uint32_t h = SkyOrbitalMix(
		static_cast<uint32_t>( ix ),
		static_cast<uint32_t>( iy ),
		static_cast<uint32_t>( iz ) );
	return static_cast<float>( h >> 8u ) * ( 1.0f / 16777216.0f );
}

inline float Noise3D( float px, float py, float pz ) noexcept {
	const float flx = std::floor( px );
	const float fly = std::floor( py );
	const float flz = std::floor( pz );
	const int ix = static_cast<int>( flx );
	const int iy = static_cast<int>( fly );
	const int iz = static_cast<int>( flz );
	const float fx = px - flx;
	const float fy = py - fly;
	const float fz = pz - flz;
	const float ux = fx * fx * ( 3.0f - 2.0f * fx );
	const float uy = fy * fy * ( 3.0f - 2.0f * fy );
	const float uz = fz * fz * ( 3.0f - 2.0f * fz );

	const float n000 = Hash31( ix,     iy,     iz );
	const float n100 = Hash31( ix + 1, iy,     iz );
	const float n010 = Hash31( ix,     iy + 1, iz );
	const float n110 = Hash31( ix + 1, iy + 1, iz );
	const float n001 = Hash31( ix,     iy,     iz + 1 );
	const float n101 = Hash31( ix + 1, iy,     iz + 1 );
	const float n011 = Hash31( ix,     iy + 1, iz + 1 );
	const float n111 = Hash31( ix + 1, iy + 1, iz + 1 );

	const float nx00 = n000 + ( n100 - n000 ) * ux;
	const float nx10 = n010 + ( n110 - n010 ) * ux;
	const float nx01 = n001 + ( n101 - n001 ) * ux;
	const float nx11 = n011 + ( n111 - n011 ) * ux;
	const float nxy0 = nx00 + ( nx10 - nx00 ) * uy;
	const float nxy1 = nx01 + ( nx11 - nx01 ) * uy;
	return nxy0 + ( nxy1 - nxy0 ) * uz;
}

inline float Fbm3D( float px, float py, float pz, int octaves = 3 ) noexcept {
	float v = 0.0f;
	float amp = 0.5f;
	for ( int i = 0; i < octaves; ++i ) {
		v += amp * Noise3D( px, py, pz );
		px = px * 2.04f + 13.7f;
		py = py * 2.04f + 7.1f;
		pz = pz * 2.04f + 19.3f;
		amp *= 0.5f;
	}
	return v;
}

// P5-8: Evaluates linear HDR orbital planet sky radiance for cubemap baking
// (skyCubeImage -> water reflections + vk_convolve_sky_ibl), mirroring skyorbital.frag.
inline void EvalOrbitalSkySample( const float rayDirIn[3],
                                  const OrbitalParams &p,
                                  const float baseSkyRgb[3],
                                  float outRgb[3] ) {
	float dir[3];
	NormalizeOrDefault( rayDirIn, dir, 0.0f, 0.0f, 1.0f );

	float sunDir[3];
	NormalizeOrDefault( p.sunDir, sunDir, -0.55f, 0.65f, 0.52f );
	const float sunCol[3] = {
		std::max( p.sunColor[0], 0.0f ),
		std::max( p.sunColor[1], 0.0f ),
		std::max( p.sunColor[2], 0.0f )
	};
	const float atmoCol[3] = {
		std::max( p.atmoColor[0], 0.0f ),
		std::max( p.atmoColor[1], 0.0f ),
		std::max( p.atmoColor[2], 0.0f )
	};
	const float surfA[3] = {
		std::max( p.surfaceColorA[0], 0.0f ),
		std::max( p.surfaceColorA[1], 0.0f ),
		std::max( p.surfaceColorA[2], 0.0f )
	};
	const float surfB[3] = {
		std::max( p.surfaceColorB[0], 0.0f ),
		std::max( p.surfaceColorB[1], 0.0f ),
		std::max( p.surfaceColorB[2], 0.0f )
	};
	const float nightGlow[3] = {
		std::max( p.nightColor[0], 0.0f ),
		std::max( p.nightColor[1], 0.0f ),
		std::max( p.nightColor[2], 0.0f )
	};

	const float atmoRadius = std::clamp( p.atmoRatio, 1.01f, 1.25f );
	const float atmoThick = std::clamp( p.atmoThickness, 0.0f, 2.0f );
	const float cloudCov = std::clamp( p.cloudCoverage, 0.0f, 1.0f );
	const float termSoft = std::clamp( p.terminatorSoft, 0.02f, 0.5f );

	float planetCenter[3];
	ComputePlanetCenter( p.dir, p.angularRadiusDeg, planetCenter );

	const float origin[3] = { 0.0f, 0.0f, 0.0f };
	float tP0 = 0.0f, tP1 = 0.0f;
	const bool hitPlanet = SolveRaySphere( origin, dir, planetCenter, 1.0f, tP0, tP1 ) && ( tP0 > 0.0f );

	float col[3] = {
		std::max( baseSkyRgb[0], 0.0f ),
		std::max( baseSkyRgb[1], 0.0f ),
		std::max( baseSkyRgb[2], 0.0f )
	};

	// Distant solar disc + corona only when not occluded by planet and above horizon.
	if ( !hitPlanet && dir[2] > -0.05f && sunDir[2] > -0.05f ) {
		const float cosAng = std::clamp( dir[0] * sunDir[0] + dir[1] * sunDir[1] + dir[2] * sunDir[2], -1.0f, 1.0f );
		const float ang = std::acos( cosAng );
		const float disc = Smoothstep( 0.015f * 1.15f, 0.015f * 0.75f, ang );
		const float corona = std::exp( -ang * 14.0f ) * 0.55f + std::exp( -ang * 4.5f ) * 0.08f;
		const float w = disc * 2.4f + corona;
		for ( int c = 0; c < 3; ++c )
			col[c] += sunCol[c] * w;
	}

	// Planetary ring sample (split far behind planet vs near in front).
	float tRing = 1.0e9f;
	float ringRadial = 0.0f;
	bool ringShadow = false;
	const bool hitRing = SolveRayRing( dir, planetCenter, p.ringNormal, p.ringInner, p.ringOuter,
		sunDir, tRing, ringRadial, ringShadow );
	float ringRgb[3] = { 0.0f, 0.0f, 0.0f };
	float ringAlpha = 0.0f;
	if ( hitRing ) {
		const float edgeFade = Smoothstep( 0.0f, 0.08f, ringRadial ) * Smoothstep( 1.0f, 0.88f, ringRadial );
		const float bands = 0.55f + 0.45f * std::sin( ringRadial * 52.0f ) * std::cos( ringRadial * 19.0f + 0.7f );
		const float gap = Smoothstep( 0.025f, 0.06f, std::fabs( ringRadial - 0.62f ) );
		ringAlpha = std::clamp( edgeFade * ( 0.22f + 0.52f * bands ) * gap, 0.0f, 0.85f );
		const float sh = ringShadow ? 0.06f : 1.0f;
		const float baseTint[3] = { 0.68f, 0.62f, 0.56f };
		for ( int c = 0; c < 3; ++c ) {
			const float albedo = baseTint[c] + ( atmoCol[c] - baseTint[c] ) * 0.25f;
			ringRgb[c] = albedo * sunCol[c] * ( 0.45f * sh + 0.02f );
		}
	}

	if ( hitRing && ringAlpha > 0.001f && ( !hitPlanet || tRing > tP0 ) ) {
		for ( int c = 0; c < 3; ++c )
			col[c] = col[c] + ( ringRgb[c] - col[c] ) * ringAlpha;
	}

	if ( hitPlanet ) {
		const float rawN[3] = {
			dir[0] * tP0 - planetCenter[0],
			dir[1] * tP0 - planetCenter[1],
			dir[2] * tP0 - planetCenter[2]
		};
		float N[3];
		NormalizeOrDefault( rawN, N, 0.0f, 0.0f, 1.0f );

		float albedo[3] = { surfA[0], surfA[1], surfA[2] };
		float oceanSpec = 0.0f;
		float clouds = 0.0f;

		if ( p.style == 0u ) {
			// Style 0: Gas giant zonal storm bands & eddies.
			const float warp = Fbm3D( N[0] * 3.2f, N[1] * 3.2f, N[2] * 3.2f, 3 ) * 0.42f;
			const float lat = N[2] * 6.5f + warp * 3.8f;
			const float band = 0.5f + 0.5f * std::sin( lat * kPi );
			const float storm = Smoothstep( 0.58f, 0.85f,
				Fbm3D( N[0] * 4.0f + warp * 2.0f, N[1] * 4.0f + warp * 2.0f, N[2] * 9.0f + warp * 2.0f, 2 ) );
			for ( int c = 0; c < 3; ++c ) {
				const float base = surfB[c] + ( surfA[c] - surfB[c] ) * band;
				const float stCol = surfA[c] * 1.25f + 0.06f;
				albedo[c] = base + ( stCol - base ) * ( storm * cloudCov );
			}
		} else if ( p.style == 1u ) {
			// Style 1: Terrestrial continents, ocean glint & clouds.
			const float cont = Fbm3D( N[0] * 3.4f, N[1] * 3.4f, N[2] * 3.4f, 3 );
			const float landMask = Smoothstep( 0.48f, 0.56f, cont );
			const float polarIce = Smoothstep( 0.78f, 0.92f, std::fabs( N[2] ) + ( cont - 0.5f ) * 0.25f );
			const float landHi = Smoothstep( 0.55f, 0.82f, cont );
			const float landAdd[3] = { 0.10f, 0.07f, 0.04f };
			const float iceCol[3] = { 0.82f, 0.86f, 0.90f };
			for ( int c = 0; c < 3; ++c ) {
				const float landCol = surfB[c] + ( surfB[c] * 0.35f + landAdd[c] ) * landHi;
				float a = surfA[c] + ( landCol - surfA[c] ) * landMask;
				albedo[c] = a + ( iceCol[c] - a ) * polarIce;
			}
			float H[3] = { sunDir[0] - dir[0], sunDir[1] - dir[1], sunDir[2] - dir[2] };
			NormalizeOrDefault( H, H, 0.0f, 0.0f, 1.0f );
			const float ndh = std::max( N[0] * H[0] + N[1] * H[1] + N[2] * H[2], 0.0f );
			oceanSpec = ( 1.0f - landMask ) * ( 1.0f - polarIce ) * std::pow( ndh, 48.0f ) * 0.65f;

			const float cn = Fbm3D( N[0] * 5.2f + 5.0f, N[1] * 5.2f + 5.0f, N[2] * 5.2f + 5.0f, 2 );
			clouds = Smoothstep( 1.0f - cloudCov * 0.85f, 1.0f - cloudCov * 0.25f, cn );
			const float cCol[3] = { 0.90f, 0.92f, 0.95f };
			for ( int c = 0; c < 3; ++c )
				albedo[c] = albedo[c] + ( cCol[c] - albedo[c] ) * ( clouds * 0.88f );
			oceanSpec *= ( 1.0f - clouds * 0.85f );
		} else {
			// Style 2: Arid / rocky / ecumenopolis.
			const float n1 = Fbm3D( N[0] * 4.5f, N[1] * 4.5f, N[2] * 4.5f, 3 );
			const float ridge = 1.0f - std::fabs( n1 * 2.0f - 1.0f );
			const float mixT = std::clamp( ridge * 0.85f, 0.0f, 1.0f );
			for ( int c = 0; c < 3; ++c )
				albedo[c] = surfB[c] + ( surfA[c] - surfB[c] ) * mixT;
			if ( cloudCov > 0.01f ) {
				const float cn = Fbm3D( N[0] * 5.8f + 1.7f, N[1] * 5.8f + 1.7f, N[2] * 5.8f + 1.7f, 2 );
				clouds = Smoothstep( 1.0f - cloudCov * 0.75f, 1.0f, cn );
				const float cCol[3] = { 0.80f, 0.82f, 0.85f };
				for ( int c = 0; c < 3; ++c )
					albedo[c] = albedo[c] + ( cCol[c] - albedo[c] ) * ( clouds * 0.55f );
			}
		}

		const float ndl = N[0] * sunDir[0] + N[1] * sunDir[1] + N[2] * sunDir[2];
		const float dayMask = Smoothstep( -termSoft, termSoft + 0.15f, ndl );
		const float diffuse = std::max( ndl, 0.0f );
		const float twilight = std::exp( -( ndl * 6.0f ) * ( ndl * 6.0f ) ) * std::clamp( atmoThick, 0.0f, 1.0f );
		const float sunsetTint[3] = { twilight * 0.28f, twilight * 0.28f * 0.36f, twilight * 0.28f * 0.10f };

		const float nightDot = nightGlow[0] * nightGlow[0] + nightGlow[1] * nightGlow[1] + nightGlow[2] * nightGlow[2];
		float nightFactor = 0.0f;
		if ( nightDot > 1e-5f ) {
			const float nightMask = Smoothstep( 0.05f, -0.25f, ndl );
			const float cityMacro = Smoothstep( 0.42f, 0.72f, Fbm3D( N[0] * 6.5f, N[1] * 6.5f, N[2] * 6.5f, 2 ) );
			nightFactor = nightMask * cityMacro * 0.65f * ( 1.0f - clouds * 0.6f );
		}

		const float ndv = std::max( -( N[0] * dir[0] + N[1] * dir[1] + N[2] * dir[2] ), 0.0f );
		const float fresnel = std::pow( 1.0f - ndv, 3.5f );
		const float sunWrap = Smoothstep( -0.35f, 0.45f, ndl );
		const float cosSun = std::max( dir[0] * sunDir[0] + dir[1] * sunDir[1] + dir[2] * sunDir[2], 0.0f );
		const float mieBoost = 1.0f + std::pow( cosSun, 6.0f ) * 0.85f;
		const float rimScale = fresnel * sunWrap * atmoThick * mieBoost * 1.45f;

		for ( int c = 0; c < 3; ++c ) {
			float sLit = albedo[c] * ( sunCol[c] * ( diffuse * 0.85f + dayMask * 0.08f ) + sunsetTint[c] + 0.008f );
			sLit += sunCol[c] * ( oceanSpec * dayMask );
			sLit += nightGlow[c] * nightFactor;
			col[c] = sLit + atmoCol[c] * rimScale;
		}
	} else if ( atmoThick > 0.001f ) {
		const float ext = EvalExteriorAtmosphere( dir, planetCenter, atmoRadius, sunDir, atmoThick );
		if ( ext > 0.0f ) {
			const float cosSun = std::max( dir[0] * sunDir[0] + dir[1] * sunDir[1] + dir[2] * sunDir[2], 0.0f );
			const float mie = 1.0f + std::pow( cosSun, 5.0f ) * 1.1f;
			const float scale = ext * mie * 1.85f;
			for ( int c = 0; c < 3; ++c )
				col[c] += atmoCol[c] * scale;
		}
	}

	if ( hitRing && ringAlpha > 0.001f && hitPlanet && tRing <= tP0 ) {
		for ( int c = 0; c < 3; ++c )
			col[c] = col[c] + ( ringRgb[c] - col[c] ) * ringAlpha;
	}

	outRgb[0] = std::max( col[0], 0.0f );
	outRgb[1] = std::max( col[1], 0.0f );
	outRgb[2] = std::max( col[2], 0.0f );
}

} // namespace df3::sky_orbital
