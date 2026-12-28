/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ENG-58 & ENG-59: Pure C++20 volumetric 3D tapered cone mesh builder, ion
// thruster palette/flicker evaluator, and .dfw entity string parser for
// misc_thruster (ion exhaust plumes) and misc_light_cone (volumetric lamp
// shafts). Zero Vulkan or engine dependencies for fast unit tests and clean
// portability across DF1 -> DF2 -> DF3 -> DF4.

#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace df3::volumetric {

inline constexpr float kPi = 3.14159265358979323846f;
inline constexpr int kConeSlices = 16;
inline constexpr int kConeRings = 9;
inline constexpr int kMaxConeVerts = ( kConeSlices + 1 ) * kConeRings;
inline constexpr int kMaxConeIndices = kConeSlices * ( kConeRings - 1 ) * 6;

enum class ThrusterStyle : int {
	IonBlue           = 0,
	IonCyan           = 1,
	AfterburnerOrange = 2,
	HeavyAmber        = 3,
	CrimsonPlasma     = 4,
};

struct ThrusterPalette {
	float plumeRgb[3];
	float dlightRgb[3];
};

inline ThrusterPalette GetThrusterPalette( int style ) noexcept {
	switch ( style ) {
	case static_cast<int>( ThrusterStyle::IonCyan ):
		return ThrusterPalette{ { 0.24f, 0.90f, 1.00f }, { 0.28f, 0.85f, 1.00f } };
	case static_cast<int>( ThrusterStyle::AfterburnerOrange ):
		return ThrusterPalette{ { 1.00f, 0.42f, 0.14f }, { 1.00f, 0.46f, 0.16f } };
	case static_cast<int>( ThrusterStyle::HeavyAmber ):
		return ThrusterPalette{ { 1.00f, 0.68f, 0.20f }, { 1.00f, 0.65f, 0.22f } };
	case static_cast<int>( ThrusterStyle::CrimsonPlasma ):
		return ThrusterPalette{ { 1.00f, 0.18f, 0.22f }, { 1.00f, 0.20f, 0.24f } };
	case static_cast<int>( ThrusterStyle::IonBlue ):
	default:
		return ThrusterPalette{ { 0.36f, 0.74f, 1.00f }, { 0.38f, 0.72f, 1.00f } };
	}
}

inline int ParseThrusterStyleName( std::string_view name ) noexcept {
	std::string low;
	low.reserve( name.size() );
	for ( char ch : name ) {
		low.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( ch ) ) ) );
	}
	if ( low == "ion_cyan" || low == "cyan" || low == "1" ) return static_cast<int>( ThrusterStyle::IonCyan );
	if ( low == "afterburner_orange" || low == "orange" || low == "warm_orange" || low == "2" ) return static_cast<int>( ThrusterStyle::AfterburnerOrange );
	if ( low == "heavy_amber" || low == "amber" || low == "3" ) return static_cast<int>( ThrusterStyle::HeavyAmber );
	if ( low == "crimson_plasma" || low == "crimson" || low == "red" || low == "4" ) return static_cast<int>( ThrusterStyle::CrimsonPlasma );
	return static_cast<int>( ThrusterStyle::IonBlue );
}

// High-frequency deterministic turbine/ion pulse flicker around 1.0.
inline float EvalThrusterFlicker( float timeSec, float seed ) noexcept {
	const float t = timeSec + seed * 1.37f;
	const float pulse = 0.06f * std::sin( t * 47.0f ) + 0.035f * std::sin( t * 113.0f + 1.2f );
	return std::clamp( 1.0f + pulse, 0.85f, 1.15f );
}

struct TaperedConeMesh {
	float pos[kMaxConeVerts][3];
	float normal[kMaxConeVerts][3];
	float axialT[kMaxConeVerts];
	uint16_t indices[kMaxConeIndices];
	int numVerts = 0;
	int numIndices = 0;
};

// Builds a world-space 3D tapered frustum/cone along unit axis `dir` from `origin`
// (axialT = 0, radius = startRadius) to `origin + dir * length` (axialT = 1,
// radius = endRadius), with exact slope-adjusted outward normals for Fresnel shading.
inline bool BuildTaperedConeMesh( const float origin[3],
                                  const float dirIn[3],
                                  float length,
                                  float startRadius,
                                  float endRadius,
                                  TaperedConeMesh &out ) noexcept {
	out.numVerts = 0;
	out.numIndices = 0;
	if ( length < 0.25f || ( startRadius <= 0.01f && endRadius <= 0.01f ) ) {
		return false;
	}
	const float lenSq = dirIn[0] * dirIn[0] + dirIn[1] * dirIn[1] + dirIn[2] * dirIn[2];
	if ( lenSq < 1e-8f ) {
		return false;
	}
	const float invLen = 1.0f / std::sqrt( lenSq );
	const float dir[3] = { dirIn[0] * invLen, dirIn[1] * invLen, dirIn[2] * invLen };

	// Construct orthonormal tangent frame (right, up) perpendicular to dir.
	const bool useZ = ( std::fabs( dir[2] ) < 0.9f );
	const float ref[3] = { useZ ? 0.0f : 1.0f, 0.0f, useZ ? 1.0f : 0.0f };
	float right[3] = {
		ref[1] * dir[2] - ref[2] * dir[1],
		ref[2] * dir[0] - ref[0] * dir[2],
		ref[0] * dir[1] - ref[1] * dir[0]
	};
	const float rLen = std::sqrt( right[0] * right[0] + right[1] * right[1] + right[2] * right[2] );
	if ( rLen < 1e-6f ) {
		return false;
	}
	right[0] /= rLen; right[1] /= rLen; right[2] /= rLen;
	const float up[3] = {
		dir[1] * right[2] - dir[2] * right[1],
		dir[2] * right[0] - dir[0] * right[2],
		dir[0] * right[1] - dir[1] * right[0]
	};

	const float r0 = std::max( startRadius, 0.01f );
	const float r1 = std::max( endRadius, 0.01f );
	const float slope = ( r0 - r1 ) / length;
	const float invN = 1.0f / std::sqrt( 1.0f + slope * slope );
	const float axialN = slope * invN;

	int v = 0;
	for ( int ring = 0; ring < kConeRings; ++ring ) {
		const float t = static_cast<float>( ring ) / static_cast<float>( kConeRings - 1 );
		const float rad = r0 + ( r1 - r0 ) * t;
		const float cx = origin[0] + dir[0] * ( length * t );
		const float cy = origin[1] + dir[1] * ( length * t );
		const float cz = origin[2] + dir[2] * ( length * t );
		for ( int s = 0; s <= kConeSlices; ++s ) {
			const float ang = ( 2.0f * kPi * static_cast<float>( s ) ) / static_cast<float>( kConeSlices );
			const float ca = std::cos( ang );
			const float sa = std::sin( ang );
			const float rx = right[0] * ca + up[0] * sa;
			const float ry = right[1] * ca + up[1] * sa;
			const float rz = right[2] * ca + up[2] * sa;

			out.pos[v][0] = cx + rx * rad;
			out.pos[v][1] = cy + ry * rad;
			out.pos[v][2] = cz + rz * rad;

			out.normal[v][0] = rx * invN + dir[0] * axialN;
			out.normal[v][1] = ry * invN + dir[1] * axialN;
			out.normal[v][2] = rz * invN + dir[2] * axialN;

			out.axialT[v] = t;
			++v;
		}
	}
	out.numVerts = v;

	int idx = 0;
	const int stride = kConeSlices + 1;
	for ( int ring = 0; ring < kConeRings - 1; ++ring ) {
		for ( int s = 0; s < kConeSlices; ++s ) {
			const uint16_t a = static_cast<uint16_t>( ring * stride + s );
			const uint16_t b = static_cast<uint16_t>( a + 1 );
			const uint16_t c = static_cast<uint16_t>( ( ring + 1 ) * stride + s );
			const uint16_t d = static_cast<uint16_t>( c + 1 );
			out.indices[idx++] = a;
			out.indices[idx++] = b;
			out.indices[idx++] = c;
			out.indices[idx++] = b;
			out.indices[idx++] = d;
			out.indices[idx++] = c;
		}
	}
	out.numIndices = idx;
	return true;
}

struct WorldThrusterDef {
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float dir[3] = { 1.0f, 0.0f, 0.0f };
	float radius = 18.0f;
	float length = 96.0f;
	float throttle = 0.85f;
	int style = static_cast<int>( ThrusterStyle::IonBlue );
	float color[3] = { 0.0f, 0.0f, 0.0f }; // all zero -> use style palette
	bool hasCustomColor = false;
	bool emitDlight = true;
	float seed = 0.0f;
};

struct WorldLightConeDef {
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float dir[3] = { 0.0f, 0.0f, -1.0f };
	float startRadius = 10.0f;
	float endRadius = 88.0f;
	float length = 220.0f;
	float color[3] = { 0.82f, 0.90f, 1.00f };
	float intensity = 0.35f;
	float dustAmount = 0.40f;
	float seed = 0.0f;
};

struct WorldVolumetricConfig {
	std::vector<WorldThrusterDef> thrusters;
	std::vector<WorldLightConeDef> lightCones;
};

inline bool ParseVec3( const std::string &s, float out[3] ) {
	float a = 0.0f, b = 0.0f, c = 0.0f;
	if ( std::sscanf( s.c_str(), "%f %f %f", &a, &b, &c ) != 3 ) {
		return false;
	}
	out[0] = a; out[1] = b; out[2] = c;
	return true;
}

inline void AnglesToForward( const float anglesDeg[3], float outDir[3] ) noexcept {
	const float pitch = anglesDeg[0] * ( kPi / 180.0f );
	const float yaw   = anglesDeg[1] * ( kPi / 180.0f );
	const float cp = std::cos( pitch );
	const float sp = std::sin( pitch );
	const float cy = std::cos( yaw );
	const float sy = std::sin( yaw );
	outDir[0] = cp * cy;
	outDir[1] = cp * sy;
	outDir[2] = -sp;
}

// Parses misc_thruster and misc_light_cone blocks from a map entity string.
inline WorldVolumetricConfig ParseWorldVolumetricEntities( const char *entityString ) {
	WorldVolumetricConfig cfg;
	if ( !entityString || !entityString[0] ) {
		return cfg;
	}

	const char *p = entityString;
	auto skipWs = [&]() {
		while ( *p ) {
			if ( *p == '/' && p[1] == '/' ) {
				while ( *p && *p != '\n' ) ++p;
			} else if ( std::isspace( static_cast<unsigned char>( *p ) ) ) {
				++p;
			} else {
				break;
			}
		}
	};
	auto nextTok = [&]( std::string &out ) -> bool {
		skipWs();
		if ( !*p ) return false;
		out.clear();
		if ( *p == '"' ) {
			++p;
			while ( *p && *p != '"' ) out.push_back( *p++ );
			if ( *p == '"' ) ++p;
			return true;
		}
		if ( *p == '{' || *p == '}' ) {
			out.push_back( *p++ );
			return true;
		}
		while ( *p && !std::isspace( static_cast<unsigned char>( *p ) ) && *p != '{' && *p != '}' ) {
			out.push_back( *p++ );
		}
		return true;
	};

	std::string tok, val;
	float seedIdx = 0.0f;
	while ( nextTok( tok ) ) {
		if ( tok != "{" ) continue;
		std::string classname;
		std::vector<std::pair<std::string, std::string>> kvs;
		while ( nextTok( tok ) && tok != "}" ) {
			if ( !nextTok( val ) ) break;
			if ( tok == "classname" ) classname = val;
			kvs.emplace_back( tok, val );
		}

		if ( classname == "misc_thruster" ) {
			WorldThrusterDef t{};
			t.seed = ( ++seedIdx ) * 1.618f;
			bool hasDir = false;
			for ( const auto &kv : kvs ) {
				if ( kv.first == "origin" ) ParseVec3( kv.second, t.origin );
				else if ( kv.first == "dir" && ParseVec3( kv.second, t.dir ) ) hasDir = true;
				else if ( kv.first == "angles" && !hasDir ) {
					float ang[3] = { 0.0f, 0.0f, 0.0f };
					if ( ParseVec3( kv.second, ang ) ) AnglesToForward( ang, t.dir );
				} else if ( kv.first == "radius" ) t.radius = std::clamp( std::strtof( kv.second.c_str(), nullptr ), 2.0f, 256.0f );
				else if ( kv.first == "length" ) t.length = std::clamp( std::strtof( kv.second.c_str(), nullptr ), 4.0f, 1024.0f );
				else if ( kv.first == "throttle" ) t.throttle = std::clamp( std::strtof( kv.second.c_str(), nullptr ), 0.0f, 1.5f );
				else if ( kv.first == "style" ) t.style = ParseThrusterStyleName( kv.second );
				else if ( kv.first == "color" && ParseVec3( kv.second, t.color ) ) t.hasCustomColor = true;
				else if ( kv.first == "dlight" ) t.emitDlight = ( std::atoi( kv.second.c_str() ) != 0 );
			}
			const float lenSq = t.dir[0] * t.dir[0] + t.dir[1] * t.dir[1] + t.dir[2] * t.dir[2];
			if ( lenSq > 1e-6f ) {
				const float inv = 1.0f / std::sqrt( lenSq );
				t.dir[0] *= inv; t.dir[1] *= inv; t.dir[2] *= inv;
			} else {
				t.dir[0] = 1.0f; t.dir[1] = 0.0f; t.dir[2] = 0.0f;
			}
			cfg.thrusters.push_back( t );
		} else if ( classname == "misc_light_cone" ) {
			WorldLightConeDef c{};
			c.seed = ( ++seedIdx ) * 2.137f;
			bool hasDir = false;
			for ( const auto &kv : kvs ) {
				if ( kv.first == "origin" ) ParseVec3( kv.second, c.origin );
				else if ( kv.first == "dir" && ParseVec3( kv.second, c.dir ) ) hasDir = true;
				else if ( kv.first == "angles" && !hasDir ) {
					float ang[3] = { 0.0f, 0.0f, 0.0f };
					if ( ParseVec3( kv.second, ang ) ) AnglesToForward( ang, c.dir );
				} else if ( kv.first == "radius" ) c.startRadius = std::clamp( std::strtof( kv.second.c_str(), nullptr ), 1.0f, 256.0f );
				else if ( kv.first == "end_radius" ) c.endRadius = std::clamp( std::strtof( kv.second.c_str(), nullptr ), 2.0f, 512.0f );
				else if ( kv.first == "length" ) c.length = std::clamp( std::strtof( kv.second.c_str(), nullptr ), 8.0f, 2048.0f );
				else if ( kv.first == "color" ) ParseVec3( kv.second, c.color );
				else if ( kv.first == "intensity" ) c.intensity = std::clamp( std::strtof( kv.second.c_str(), nullptr ), 0.02f, 2.5f );
				else if ( kv.first == "dust" ) c.dustAmount = std::clamp( std::strtof( kv.second.c_str(), nullptr ), 0.0f, 1.0f );
			}
			const float lenSq = c.dir[0] * c.dir[0] + c.dir[1] * c.dir[1] + c.dir[2] * c.dir[2];
			if ( lenSq > 1e-6f ) {
				const float inv = 1.0f / std::sqrt( lenSq );
				c.dir[0] *= inv; c.dir[1] *= inv; c.dir[2] *= inv;
			} else {
				c.dir[0] = 0.0f; c.dir[1] = 0.0f; c.dir[2] = -1.0f;
			}
			cfg.lightCones.push_back( c );
		}
	}
	return cfg;
}

} // namespace df3::volumetric
