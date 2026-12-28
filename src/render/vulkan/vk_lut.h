/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// ENG-55: Portable Adobe .cube 3D LUT parser, trilinear CPU sampler, and
// zonal post_process_volume morphing (zero Vulkan or Q3 engine dependencies;
// shared across DF1 -> DF2 -> DF3 -> DF4).

#ifndef DF3_RENDER_VULKAN_VK_LUT_H
#define DF3_RENDER_VULKAN_VK_LUT_H

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace df3::lut {

constexpr int kMinLutSize = 2;
constexpr int kMaxLutSize = 65;

struct Lut3DData {
	int size = 0;
	// Layout: index = ((b * size + g) * size + r) * 4 (R fastest, then G, then B).
	std::vector<uint8_t> rgba8;
};

struct PostProcessSettings {
	std::string lutName;
	float lutStrength = 0.0f;   // 0..1 (0 when lutName empty)
	float exposureBias = 0.0f;  // EV stops (-2..+2)
	float bloomScale = 1.0f;    // multiplier on bloom intensity (0.2..2.5)
	std::string airParticlesPreset;
	float airParticlesDensity = 1.0f; // 0..2
	bool hasAirParticlesColor = false;
	float airParticlesColor[3] = { 1.0f, 1.0f, 1.0f };
};

struct PostProcessVolume {
	bool isBox = false;
	float mins[3] = { 0.0f, 0.0f, 0.0f };
	float maxs[3] = { 0.0f, 0.0f, 0.0f };
	float origin[3] = { 0.0f, 0.0f, 0.0f };
	float radius = 0.0f;
	float blendDist = 64.0f;
	float transitionSec = 1.2f;
	int priority = 0;

	bool hasLut = false;
	std::string lutName;
	bool hasLutStrength = false;
	float lutStrength = 1.0f;

	bool hasExposureBias = false;
	float exposureBias = 0.0f;

	bool hasHeightFogScale = false;
	float heightFogScale = 1.0f;

	bool hasHeightFogColor = false;
	float heightFogColor[3] = { 0.0f, 0.0f, 0.0f };

	bool hasBloomScale = false;
	float bloomScale = 1.0f;

	bool hasAirParticles = false;
	std::string airParticlesPreset;
	bool hasAirParticlesDensity = false;
	float airParticlesDensity = 1.0f;
	bool hasAirParticlesColor = false;
	float airParticlesColor[3] = { 1.0f, 1.0f, 1.0f };
};

struct PostProcessLevelConfig {
	PostProcessSettings worldDefault;
	std::vector<PostProcessVolume> volumes;
};

struct PostProcessRuntimeState {
	bool initialized = false;
	std::string lutA;
	std::string lutB;
	float lutBlend = 0.0f;        // 0..1 morph from lutA to lutB
	float lutStrength = 0.0f;     // 0..1
	float exposureBias = 0.0f;    // EV stops
	float heightFogScale = 1.0f;  // 0..4 multiplier on active height fog density
	float heightFogColor[3] = { 0.0f, 0.0f, 0.0f };
	float heightFogColorWeight = 0.0f; // 0..1 blend weight toward heightFogColor
	float bloomScale = 1.0f;
	float transitionSec = 1.2f;

	// P5-10 (ENG-64): zonal atmospheric air particles crossfade state.
	std::string airParticlesA;
	std::string airParticlesB;
	float airParticlesBlend = 0.0f;       // 0..1 morph from airParticlesA to airParticlesB
	float airParticlesDensity = 1.0f;     // 0..2
	float airParticlesColor[3] = { 1.0f, 1.0f, 1.0f };
	float airParticlesColorWeight = 0.0f; // 0..1 blend weight toward airParticlesColor
};

inline uint8_t Float01ToByte( float v ) noexcept {
	const float c = std::clamp( v, 0.0f, 1.0f );
	return static_cast<uint8_t>( c * 255.0f + 0.5f );
}

inline Lut3DData BuildIdentityLut( int size = 16 ) {
	Lut3DData out{};
	size = std::clamp( size, kMinLutSize, kMaxLutSize );
	out.size = size;
	out.rgba8.resize( static_cast<size_t>( size ) * size * size * 4u );
	const float inv = 1.0f / static_cast<float>( size - 1 );
	size_t idx = 0;
	for ( int b = 0; b < size; ++b ) {
		const uint8_t bb = Float01ToByte( static_cast<float>( b ) * inv );
		for ( int g = 0; g < size; ++g ) {
			const uint8_t gg = Float01ToByte( static_cast<float>( g ) * inv );
			for ( int r = 0; r < size; ++r ) {
				out.rgba8[idx++] = Float01ToByte( static_cast<float>( r ) * inv );
				out.rgba8[idx++] = gg;
				out.rgba8[idx++] = bb;
				out.rgba8[idx++] = 255u;
			}
		}
	}
	return out;
}

inline bool ParseFloatToken( const char *&p, float &out ) noexcept {
	while ( *p == ' ' || *p == '\t' || *p == '\r' ) {
		++p;
	}
	if ( !*p || *p == '\n' ) {
		return false;
	}
	char *end = nullptr;
	const float val = std::strtof( p, &end );
	if ( end == p || !std::isfinite( val ) ) {
		return false;
	}
	p = end;
	out = val;
	return true;
}

inline bool ParseCubeLut( std::string_view text, Lut3DData &out, std::string &err ) {
	out = Lut3DData{};
	err.clear();

	int size = 0;
	float domMin[3] = { 0.0f, 0.0f, 0.0f };
	float domMax[3] = { 1.0f, 1.0f, 1.0f };
	std::vector<uint8_t> rgba;

	size_t pos = 0;
	while ( pos < text.size() ) {
		size_t eol = text.find( '\n', pos );
		if ( eol == std::string_view::npos ) {
			eol = text.size();
		}
		std::string line( text.substr( pos, eol - pos ) );
		pos = ( eol < text.size() ) ? ( eol + 1 ) : text.size();

		// Strip trailing CR and leading whitespace.
		while ( !line.empty() && ( line.back() == '\r' || line.back() == ' ' || line.back() == '\t' ) ) {
			line.pop_back();
		}
		size_t first = 0;
		while ( first < line.size() && ( line[first] == ' ' || line[first] == '\t' ) ) {
			++first;
		}
		if ( first >= line.size() || line[first] == '#' ) {
			continue;
		}
		const char *s = line.c_str() + first;

		if ( std::strncmp( s, "TITLE", 5 ) == 0 && ( s[5] == ' ' || s[5] == '\t' || s[5] == '\0' ) ) {
			continue;
		}
		if ( std::strncmp( s, "LUT_3D_SIZE", 11 ) == 0 && ( s[11] == ' ' || s[11] == '\t' ) ) {
			const char *p = s + 11;
			float fSize = 0.0f;
			if ( !ParseFloatToken( p, fSize ) ) {
				err = "invalid LUT_3D_SIZE value";
				return false;
			}
			size = static_cast<int>( std::lround( fSize ) );
			if ( size < kMinLutSize || size > kMaxLutSize ) {
				err = "LUT_3D_SIZE out of supported range [2..65]";
				return false;
			}
			rgba.reserve( static_cast<size_t>( size ) * size * size * 4u );
			continue;
		}
		if ( std::strncmp( s, "DOMAIN_MIN", 10 ) == 0 && ( s[10] == ' ' || s[10] == '\t' ) ) {
			const char *p = s + 10;
			if ( !ParseFloatToken( p, domMin[0] ) || !ParseFloatToken( p, domMin[1] ) || !ParseFloatToken( p, domMin[2] ) ) {
				err = "invalid DOMAIN_MIN";
				return false;
			}
			continue;
		}
		if ( std::strncmp( s, "DOMAIN_MAX", 10 ) == 0 && ( s[10] == ' ' || s[10] == '\t' ) ) {
			const char *p = s + 10;
			if ( !ParseFloatToken( p, domMax[0] ) || !ParseFloatToken( p, domMax[1] ) || !ParseFloatToken( p, domMax[2] ) ) {
				err = "invalid DOMAIN_MAX";
				return false;
			}
			continue;
		}
		if ( std::strncmp( s, "LUT_1D_SIZE", 11 ) == 0 ) {
			err = "1D .cube LUTs are not supported; expected LUT_3D_SIZE";
			return false;
		}

		// Data triple: R G B
		if ( size <= 0 ) {
			err = "LUT data encountered before LUT_3D_SIZE header";
			return false;
		}
		const char *p = s;
		float r = 0.0f, g = 0.0f, b = 0.0f;
		if ( !ParseFloatToken( p, r ) || !ParseFloatToken( p, g ) || !ParseFloatToken( p, b ) ) {
			err = "malformed RGB triple in .cube LUT";
			return false;
		}
		auto norm = []( float v, float lo, float hi ) noexcept -> float {
			const float span = hi - lo;
			return ( std::fabs( span ) > 1e-6f ) ? ( ( v - lo ) / span ) : v;
		};
		rgba.push_back( Float01ToByte( norm( r, domMin[0], domMax[0] ) ) );
		rgba.push_back( Float01ToByte( norm( g, domMin[1], domMax[1] ) ) );
		rgba.push_back( Float01ToByte( norm( b, domMin[2], domMax[2] ) ) );
		rgba.push_back( 255u );
	}

	if ( size <= 0 ) {
		err = "missing LUT_3D_SIZE header";
		return false;
	}
	const size_t expectedBytes = static_cast<size_t>( size ) * size * size * 4u;
	if ( rgba.size() != expectedBytes ) {
		err = "LUT_3D_SIZE entry count mismatch";
		return false;
	}

	out.size = size;
	out.rgba8 = std::move( rgba );
	return true;
}

inline void SampleLutTrilinear( const Lut3DData &lut, float rIn, float gIn, float bIn, float outRgb[3] ) noexcept {
	if ( lut.size < kMinLutSize || lut.rgba8.size() < static_cast<size_t>( lut.size ) * lut.size * lut.size * 4u ) {
		outRgb[0] = rIn;
		outRgb[1] = gIn;
		outRgb[2] = bIn;
		return;
	}
	const int n = lut.size;
	const float maxIdx = static_cast<float>( n - 1 );
	const float fx = std::clamp( rIn, 0.0f, 1.0f ) * maxIdx;
	const float fy = std::clamp( gIn, 0.0f, 1.0f ) * maxIdx;
	const float fz = std::clamp( bIn, 0.0f, 1.0f ) * maxIdx;

	const int x0 = std::min( static_cast<int>( fx ), n - 1 );
	const int y0 = std::min( static_cast<int>( fy ), n - 1 );
	const int z0 = std::min( static_cast<int>( fz ), n - 1 );
	const int x1 = std::min( x0 + 1, n - 1 );
	const int y1 = std::min( y0 + 1, n - 1 );
	const int z1 = std::min( z0 + 1, n - 1 );

	const float tx = fx - static_cast<float>( x0 );
	const float ty = fy - static_cast<float>( y0 );
	const float tz = fz - static_cast<float>( z0 );

	auto fetch = [&]( int x, int y, int z, int c ) noexcept -> float {
		const size_t off = ( ( static_cast<size_t>( z ) * n + y ) * n + x ) * 4u + static_cast<size_t>( c );
		return static_cast<float>( lut.rgba8[off] ) * ( 1.0f / 255.0f );
	};

	for ( int c = 0; c < 3; ++c ) {
		const float c000 = fetch( x0, y0, z0, c );
		const float c100 = fetch( x1, y0, z0, c );
		const float c010 = fetch( x0, y1, z0, c );
		const float c110 = fetch( x1, y1, z0, c );
		const float c001 = fetch( x0, y0, z1, c );
		const float c101 = fetch( x1, y0, z1, c );
		const float c011 = fetch( x0, y1, z1, c );
		const float c111 = fetch( x1, y1, z1, c );

		const float c00 = c000 + ( c100 - c000 ) * tx;
		const float c10 = c010 + ( c110 - c010 ) * tx;
		const float c01 = c001 + ( c101 - c001 ) * tx;
		const float c11 = c011 + ( c111 - c011 ) * tx;

		const float c0 = c00 + ( c10 - c00 ) * ty;
		const float c1 = c01 + ( c11 - c01 ) * ty;
		outRgb[c] = c0 + ( c1 - c0 ) * tz;
	}
}

inline std::string NormalizeLutName( std::string_view raw ) {
	std::string s;
	s.reserve( raw.size() );
	for ( char ch : raw ) {
		if ( ch == '\\' ) {
			s.push_back( '/' );
		} else if ( !std::isspace( static_cast<unsigned char>( ch ) ) ) {
			s.push_back( static_cast<char>( std::tolower( static_cast<unsigned char>( ch ) ) ) );
		}
	}
	if ( s == "none" || s == "off" || s == "0" ) {
		return {};
	}
	return s;
}

inline bool ParseVec3String( const std::string &s, float out[3] ) noexcept {
	const char *p = s.c_str();
	return ParseFloatToken( p, out[0] ) && ParseFloatToken( p, out[1] ) && ParseFloatToken( p, out[2] );
}

inline bool ParseSingleFloatString( const std::string &s, float &out ) noexcept {
	const char *p = s.c_str();
	return ParseFloatToken( p, out );
}

inline PostProcessLevelConfig ParsePostProcessEntityString( const char *entityString ) {
	PostProcessLevelConfig cfg{};
	if ( !entityString || !*entityString ) {
		return cfg;
	}

	const char *p = entityString;
	auto skipWs = [&]() {
		while ( *p ) {
			if ( *p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' ) {
				++p;
			} else if ( p[0] == '/' && p[1] == '/' ) {
				while ( *p && *p != '\n' ) {
					++p;
				}
			} else {
				break;
			}
		}
	};
	auto readToken = [&]( std::string &tok ) -> bool {
		skipWs();
		if ( !*p ) {
			return false;
		}
		tok.clear();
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
		if ( *p == '{' || *p == '}' ) {
			tok.push_back( *p++ );
			return true;
		}
		while ( *p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && *p != '{' && *p != '}' ) {
			tok.push_back( *p++ );
		}
		return true;
	};

	std::string tok;
	while ( readToken( tok ) ) {
		if ( tok != "{" ) {
			continue;
		}
		std::vector<std::pair<std::string, std::string>> kvs;
		std::string key, val;
		while ( readToken( key ) ) {
			if ( key == "}" ) {
				break;
			}
			if ( !readToken( val ) || val == "}" ) {
				break;
			}
			kvs.emplace_back( std::move( key ), std::move( val ) );
		}

		std::string classname;
		for ( const auto &kv : kvs ) {
			if ( kv.first == "classname" ) {
				classname = kv.second;
				break;
			}
		}

		if ( classname == "worldspawn" ) {
			bool hasExplicitStrength = false;
			for ( const auto &kv : kvs ) {
				float f = 0.0f;
				float v3[3] = {};
				if ( kv.first == "lut" || kv.first == "color_lut" ) {
					cfg.worldDefault.lutName = NormalizeLutName( kv.second );
				} else if ( kv.first == "lut_strength" && ParseSingleFloatString( kv.second, f ) ) {
					cfg.worldDefault.lutStrength = std::clamp( f, 0.0f, 1.0f );
					hasExplicitStrength = true;
				} else if ( ( kv.first == "pp_exposure_bias" || kv.first == "exposure_bias" ) && ParseSingleFloatString( kv.second, f ) ) {
					cfg.worldDefault.exposureBias = std::clamp( f, -2.0f, 2.0f );
				} else if ( ( kv.first == "pp_bloom_scale" || kv.first == "bloom_scale" ) && ParseSingleFloatString( kv.second, f ) ) {
					cfg.worldDefault.bloomScale = std::clamp( f, 0.2f, 2.5f );
				} else if ( kv.first == "air_particles" ) {
					cfg.worldDefault.airParticlesPreset = NormalizeLutName( kv.second );
				} else if ( kv.first == "air_particles_density" && ParseSingleFloatString( kv.second, f ) ) {
					cfg.worldDefault.airParticlesDensity = std::clamp( f, 0.0f, 2.0f );
				} else if ( kv.first == "air_particles_color" && ParseVec3String( kv.second, v3 ) ) {
					cfg.worldDefault.airParticlesColor[0] = std::clamp( v3[0], 0.0f, 1.0f );
					cfg.worldDefault.airParticlesColor[1] = std::clamp( v3[1], 0.0f, 1.0f );
					cfg.worldDefault.airParticlesColor[2] = std::clamp( v3[2], 0.0f, 1.0f );
					cfg.worldDefault.hasAirParticlesColor = true;
				}
			}
			if ( !cfg.worldDefault.lutName.empty() && !hasExplicitStrength ) {
				cfg.worldDefault.lutStrength = 1.0f;
			}
		} else if ( classname == "post_process_volume" ) {
			PostProcessVolume vol{};
			bool hasMins = false, hasMaxs = false, hasRadius = false;
			for ( const auto &kv : kvs ) {
				float f = 0.0f;
				float v3[3] = {};
				if ( kv.first == "origin" && ParseVec3String( kv.second, v3 ) ) {
					std::memcpy( vol.origin, v3, 12 );
				} else if ( kv.first == "mins" && ParseVec3String( kv.second, v3 ) ) {
					std::memcpy( vol.mins, v3, 12 );
					hasMins = true;
				} else if ( kv.first == "maxs" && ParseVec3String( kv.second, v3 ) ) {
					std::memcpy( vol.maxs, v3, 12 );
					hasMaxs = true;
				} else if ( kv.first == "radius" && ParseSingleFloatString( kv.second, f ) ) {
					vol.radius = std::max( 0.0f, f );
					hasRadius = true;
				} else if ( kv.first == "blend_dist" && ParseSingleFloatString( kv.second, f ) ) {
					vol.blendDist = std::max( 0.0f, f );
				} else if ( kv.first == "transition_sec" && ParseSingleFloatString( kv.second, f ) ) {
					vol.transitionSec = std::clamp( f, 0.05f, 10.0f );
				} else if ( kv.first == "priority" && ParseSingleFloatString( kv.second, f ) ) {
					vol.priority = static_cast<int>( std::lround( f ) );
				} else if ( kv.first == "lut" || kv.first == "color_lut" ) {
					vol.lutName = NormalizeLutName( kv.second );
					vol.hasLut = true;
				} else if ( kv.first == "lut_strength" && ParseSingleFloatString( kv.second, f ) ) {
					vol.lutStrength = std::clamp( f, 0.0f, 1.0f );
					vol.hasLutStrength = true;
				} else if ( kv.first == "exposure_bias" && ParseSingleFloatString( kv.second, f ) ) {
					vol.exposureBias = std::clamp( f, -2.0f, 2.0f );
					vol.hasExposureBias = true;
				} else if ( kv.first == "height_fog_scale" && ParseSingleFloatString( kv.second, f ) ) {
					vol.heightFogScale = std::clamp( f, 0.0f, 4.0f );
					vol.hasHeightFogScale = true;
				} else if ( kv.first == "height_fog_color" && ParseVec3String( kv.second, v3 ) ) {
					vol.heightFogColor[0] = std::clamp( v3[0], 0.0f, 1.0f );
					vol.heightFogColor[1] = std::clamp( v3[1], 0.0f, 1.0f );
					vol.heightFogColor[2] = std::clamp( v3[2], 0.0f, 1.0f );
					vol.hasHeightFogColor = true;
				} else if ( kv.first == "bloom_scale" && ParseSingleFloatString( kv.second, f ) ) {
					vol.bloomScale = std::clamp( f, 0.2f, 2.5f );
					vol.hasBloomScale = true;
				} else if ( kv.first == "air_particles" ) {
					vol.airParticlesPreset = NormalizeLutName( kv.second );
					vol.hasAirParticles = true;
				} else if ( kv.first == "air_particles_density" && ParseSingleFloatString( kv.second, f ) ) {
					vol.airParticlesDensity = std::clamp( f, 0.0f, 2.0f );
					vol.hasAirParticlesDensity = true;
				} else if ( kv.first == "air_particles_color" && ParseVec3String( kv.second, v3 ) ) {
					vol.airParticlesColor[0] = std::clamp( v3[0], 0.0f, 1.0f );
					vol.airParticlesColor[1] = std::clamp( v3[1], 0.0f, 1.0f );
					vol.airParticlesColor[2] = std::clamp( v3[2], 0.0f, 1.0f );
					vol.hasAirParticlesColor = true;
				}
			}
			if ( hasMins && hasMaxs ) {
				vol.isBox = true;
				// Allow world-space mins/maxs directly, or relative bounds around origin.
				if ( vol.mins[0] < 0.0f && vol.maxs[0] > 0.0f &&
				     ( std::fabs( vol.origin[0] ) + std::fabs( vol.origin[1] ) + std::fabs( vol.origin[2] ) > 1e-3f ) ) {
					for ( int a = 0; a < 3; ++a ) {
						vol.mins[a] += vol.origin[a];
						vol.maxs[a] += vol.origin[a];
					}
				}
				cfg.volumes.push_back( std::move( vol ) );
			} else if ( hasRadius && vol.radius > 1e-3f ) {
				vol.isBox = false;
				cfg.volumes.push_back( std::move( vol ) );
			}
		}
	}

	// Deterministic priority sort (lower priority first, highest wins).
	std::stable_sort( cfg.volumes.begin(), cfg.volumes.end(),
		[]( const PostProcessVolume &a, const PostProcessVolume &b ) {
			return a.priority < b.priority;
		} );
	return cfg;
}

inline float ComputeVolumeWeight( const PostProcessVolume &vol, const float camPos[3] ) noexcept {
	float distOutside = 0.0f;
	if ( vol.isBox ) {
		float d2 = 0.0f;
		for ( int a = 0; a < 3; ++a ) {
			if ( camPos[a] < vol.mins[a] ) {
				const float d = vol.mins[a] - camPos[a];
				d2 += d * d;
			} else if ( camPos[a] > vol.maxs[a] ) {
				const float d = camPos[a] - vol.maxs[a];
				d2 += d * d;
			}
		}
		distOutside = std::sqrt( d2 );
	} else {
		const float dx = camPos[0] - vol.origin[0];
		const float dy = camPos[1] - vol.origin[1];
		const float dz = camPos[2] - vol.origin[2];
		const float d = std::sqrt( dx * dx + dy * dy + dz * dz );
		distOutside = std::max( 0.0f, d - vol.radius );
	}

	if ( distOutside <= 0.0f ) {
		return 1.0f;
	}
	if ( vol.blendDist <= 1e-4f || distOutside >= vol.blendDist ) {
		return 0.0f;
	}
	const float t = 1.0f - ( distOutside / vol.blendDist );
	return t * t * ( 3.0f - 2.0f * t );
}

inline void EvaluatePostProcessState(
	const PostProcessLevelConfig &cfg,
	const float camPos[3],
	float dtSec,
	bool snap,
	PostProcessRuntimeState &rt )
{
	std::string targetLut = cfg.worldDefault.lutName;
	float targetLutStrength = targetLut.empty() ? 0.0f : cfg.worldDefault.lutStrength;
	float targetExposure = cfg.worldDefault.exposureBias;
	float targetBloom = cfg.worldDefault.bloomScale;
	float targetFogScale = 1.0f;
	float targetFogColor[3] = { 0.0f, 0.0f, 0.0f };
	float targetFogColorW = 0.0f;
	float targetTransSec = 1.2f;
	std::string targetAirPreset = cfg.worldDefault.airParticlesPreset;
	float targetAirDensity = cfg.worldDefault.airParticlesDensity;
	float targetAirColor[3] = {
		cfg.worldDefault.airParticlesColor[0],
		cfg.worldDefault.airParticlesColor[1],
		cfg.worldDefault.airParticlesColor[2]
	};
	float targetAirColorW = cfg.worldDefault.hasAirParticlesColor ? 1.0f : 0.0f;

	for ( const PostProcessVolume &vol : cfg.volumes ) {
		const float w = ComputeVolumeWeight( vol, camPos );
		if ( w <= 1e-4f ) {
			continue;
		}
		if ( vol.hasLut && w >= 0.5f ) {
			targetLut = vol.lutName;
			targetTransSec = vol.transitionSec;
		}
		if ( vol.hasLutStrength ) {
			targetLutStrength = targetLutStrength + ( vol.lutStrength - targetLutStrength ) * w;
		} else if ( vol.hasLut && !vol.lutName.empty() ) {
			targetLutStrength = targetLutStrength + ( 1.0f - targetLutStrength ) * w;
		}
		if ( vol.hasExposureBias ) {
			targetExposure = targetExposure + ( vol.exposureBias - targetExposure ) * w;
		}
		if ( vol.hasHeightFogScale ) {
			targetFogScale = targetFogScale + ( vol.heightFogScale - targetFogScale ) * w;
		}
		if ( vol.hasHeightFogColor ) {
			targetFogColor[0] = targetFogColor[0] + ( vol.heightFogColor[0] - targetFogColor[0] ) * w;
			targetFogColor[1] = targetFogColor[1] + ( vol.heightFogColor[1] - targetFogColor[1] ) * w;
			targetFogColor[2] = targetFogColor[2] + ( vol.heightFogColor[2] - targetFogColor[2] ) * w;
			targetFogColorW = std::max( targetFogColorW, w );
		}
		if ( vol.hasBloomScale ) {
			targetBloom = targetBloom + ( vol.bloomScale - targetBloom ) * w;
		}
		if ( vol.hasAirParticles && w >= 0.5f ) {
			targetAirPreset = vol.airParticlesPreset;
			targetTransSec = vol.transitionSec;
		}
		if ( vol.hasAirParticlesDensity ) {
			targetAirDensity = targetAirDensity + ( vol.airParticlesDensity - targetAirDensity ) * w;
		}
		if ( vol.hasAirParticlesColor ) {
			targetAirColor[0] = targetAirColor[0] + ( vol.airParticlesColor[0] - targetAirColor[0] ) * w;
			targetAirColor[1] = targetAirColor[1] + ( vol.airParticlesColor[1] - targetAirColor[1] ) * w;
			targetAirColor[2] = targetAirColor[2] + ( vol.airParticlesColor[2] - targetAirColor[2] ) * w;
			targetAirColorW = std::max( targetAirColorW, w );
		}
	}

	if ( snap || !rt.initialized ) {
		rt.initialized = true;
		rt.lutA = targetLut;
		rt.lutB.clear();
		rt.lutBlend = 0.0f;
		rt.lutStrength = targetLutStrength;
		rt.exposureBias = targetExposure;
		rt.heightFogScale = targetFogScale;
		rt.heightFogColor[0] = targetFogColor[0];
		rt.heightFogColor[1] = targetFogColor[1];
		rt.heightFogColor[2] = targetFogColor[2];
		rt.heightFogColorWeight = targetFogColorW;
		rt.bloomScale = targetBloom;
		rt.transitionSec = targetTransSec;
		rt.airParticlesA = targetAirPreset;
		rt.airParticlesB.clear();
		rt.airParticlesBlend = 0.0f;
		rt.airParticlesDensity = targetAirDensity;
		rt.airParticlesColor[0] = targetAirColor[0];
		rt.airParticlesColor[1] = targetAirColor[1];
		rt.airParticlesColor[2] = targetAirColor[2];
		rt.airParticlesColorWeight = targetAirColorW;
		return;
	}

	const float dt = std::clamp( dtSec, 0.0f, 0.5f );
	const float trans = std::max( 0.05f, targetTransSec );
	const float alpha = 1.0f - std::exp( -dt / ( trans * 0.35f ) );

	// Handle 3D LUT A->B smooth crossfade.
	if ( targetLut != rt.lutA ) {
		if ( targetLut != rt.lutB ) {
			// Start new transition from current dominant LUT.
			if ( rt.lutBlend >= 0.5f && !rt.lutB.empty() ) {
				rt.lutA = rt.lutB;
			}
			rt.lutB = targetLut;
			rt.lutBlend = 0.0f;
		}
		rt.lutBlend = std::min( 1.0f, rt.lutBlend + dt / trans );
		if ( rt.lutBlend >= 0.999f ) {
			rt.lutA = rt.lutB;
			rt.lutB.clear();
			rt.lutBlend = 0.0f;
		}
	} else if ( !rt.lutB.empty() && rt.lutBlend > 0.0f ) {
		rt.lutBlend = std::max( 0.0f, rt.lutBlend - dt / trans );
		if ( rt.lutBlend <= 0.001f ) {
			rt.lutB.clear();
			rt.lutBlend = 0.0f;
		}
	}

	// Handle atmospheric air_particles preset A->B smooth crossfade.
	if ( targetAirPreset != rt.airParticlesA ) {
		if ( targetAirPreset != rt.airParticlesB ) {
			if ( rt.airParticlesBlend >= 0.5f ) {
				rt.airParticlesA = rt.airParticlesB;
			}
			rt.airParticlesB = targetAirPreset;
			rt.airParticlesBlend = 0.0f;
		}
		rt.airParticlesBlend = std::min( 1.0f, rt.airParticlesBlend + dt / trans );
		if ( rt.airParticlesBlend >= 0.999f ) {
			rt.airParticlesA = rt.airParticlesB;
			rt.airParticlesB.clear();
			rt.airParticlesBlend = 0.0f;
		}
	} else if ( rt.airParticlesBlend > 0.0f ) {
		rt.airParticlesBlend = std::max( 0.0f, rt.airParticlesBlend - dt / trans );
		if ( rt.airParticlesBlend <= 0.001f ) {
			rt.airParticlesB.clear();
			rt.airParticlesBlend = 0.0f;
		}
	}

	rt.lutStrength += ( targetLutStrength - rt.lutStrength ) * alpha;
	rt.exposureBias += ( targetExposure - rt.exposureBias ) * alpha;
	rt.heightFogScale += ( targetFogScale - rt.heightFogScale ) * alpha;
	for ( int c = 0; c < 3; ++c ) {
		rt.heightFogColor[c] += ( targetFogColor[c] - rt.heightFogColor[c] ) * alpha;
		rt.airParticlesColor[c] += ( targetAirColor[c] - rt.airParticlesColor[c] ) * alpha;
	}
	rt.heightFogColorWeight += ( targetFogColorW - rt.heightFogColorWeight ) * alpha;
	rt.bloomScale += ( targetBloom - rt.bloomScale ) * alpha;
	rt.airParticlesDensity += ( targetAirDensity - rt.airParticlesDensity ) * alpha;
	rt.airParticlesColorWeight += ( targetAirColorW - rt.airParticlesColorWeight ) * alpha;
	rt.transitionSec = targetTransSec;
}

} // namespace df3::lut

#endif // DF3_RENDER_VULKAN_VK_LUT_H
