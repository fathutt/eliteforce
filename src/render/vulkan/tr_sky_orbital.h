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
	} else {
		return false;
	}
	NormalizeOrDefault( p.dir, p.dir, 1.0f, 0.0f, 0.0f );
	NormalizeOrDefault( p.sunDir, p.sunDir, -0.55f, 0.65f, 0.52f );
	out = p;
	return true;
}

// Places a unit-radius planet sphere along unitDir so it subtends angularRadiusDeg.
// Center distance d = 1 / sin(rad); ray origin is at (0, 0, 0).
inline void ComputePlanetCenter( const float unitDir[3], float angularRadiusDeg, float outCenter[3] ) {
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
	const float density = std::exp( -4.5f * h ) * ( 1.0f - h );

	float limbN[3];
	NormalizeOrDefault( p, limbN, 0.0f, 0.0f, 1.0f );
	const float ndl = limbN[0] * sunDir[0] + limbN[1] * sunDir[1] + limbN[2] * sunDir[2];
	const float sunWrap = Smoothstep( -0.38f, 0.42f, ndl );
	return density * sunWrap * std::clamp( thickness, 0.0f, 2.0f );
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

} // namespace df3::sky_orbital
