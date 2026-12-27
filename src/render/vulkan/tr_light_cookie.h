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

#ifndef DF3_TR_LIGHT_COOKIE_H
#define DF3_TR_LIGHT_COOKIE_H

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace df3::light_cookie {

// Procedural projection masks (Light Cookies / Gobos) evaluated per-light in
// assets/shaders/glsl/common/pbr.glsl (ENG-34). Written from scratch under GPLv2.
enum class CookieType : uint32_t {
	None     = 0,
	Grate    = 1, // Industrial crossed ventilation / floor grating
	Blinds   = 2, // Venetian blinds / Imperial horizontal louvers
	Fan      = 3, // Rotating exhaust fan / turbine blades + duct ring
	Caustics = 4, // Animated water caustic interference filaments
	Imperial = 5, // Classic OT slotted wall light panel
	Spot     = 6  // Soft theatrical spotlight / flashlight beam
};

struct CookieDesc {
	CookieType type       = CookieType::None;
	float      dir[3]     = { 0.0f, 0.0f, -1.0f }; // projection forward axis
	float      scale      = 3.0f;                  // pattern spatial frequency
	float      coneDeg    = 0.0f;                  // full cone angle in degrees (<= 0 or >= 180 => omni)
	float      softness   = 0.25f;                 // cone edge softness fraction [0.02..0.95]
	float      speed      = 0.0f;                  // animation speed (rad/s or cycles/s)
	float      phase      = 0.0f;                  // initial phase offset
	float      contrast   = 0.85f;                 // shadow contrast [0..1]
};

struct MapCookieLight {
	float      origin[3]  = { 0.0f, 0.0f, 0.0f };
	float      color[3]   = { 1.0f, 1.0f, 1.0f };
	float      radius     = 300.0f;
	float      volumetric = 0.0f; // P4-3: local volumetric shaft intensity (0 = off)
	CookieDesc cookie     = {};
};

inline bool StrEqualsIgnoreCase( const char *a, const char *b ) {
	if ( !a || !b ) {
		return false;
	}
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

inline CookieType ParseCookieName( const char *name ) {
	if ( !name || !name[0] ) {
		return CookieType::None;
	}
	if ( StrEqualsIgnoreCase( name, "grate" ) || StrEqualsIgnoreCase( name, "grid" ) || std::strcmp( name, "1" ) == 0 ) {
		return CookieType::Grate;
	}
	if ( StrEqualsIgnoreCase( name, "blinds" ) || StrEqualsIgnoreCase( name, "louvers" ) || std::strcmp( name, "2" ) == 0 ) {
		return CookieType::Blinds;
	}
	if ( StrEqualsIgnoreCase( name, "fan" ) || StrEqualsIgnoreCase( name, "turbine" ) || std::strcmp( name, "3" ) == 0 ) {
		return CookieType::Fan;
	}
	if ( StrEqualsIgnoreCase( name, "caustics" ) || StrEqualsIgnoreCase( name, "water" ) || std::strcmp( name, "4" ) == 0 ) {
		return CookieType::Caustics;
	}
	if ( StrEqualsIgnoreCase( name, "imperial" ) || StrEqualsIgnoreCase( name, "slits" ) || std::strcmp( name, "5" ) == 0 ) {
		return CookieType::Imperial;
	}
	if ( StrEqualsIgnoreCase( name, "spot" ) || StrEqualsIgnoreCase( name, "flashlight" ) || std::strcmp( name, "6" ) == 0 ) {
		return CookieType::Spot;
	}
	return CookieType::None;
}

inline const char *CookieTypeName( CookieType type ) {
	switch ( type ) {
		case CookieType::Grate:    return "grate";
		case CookieType::Blinds:   return "blinds";
		case CookieType::Fan:      return "fan";
		case CookieType::Caustics: return "caustics";
		case CookieType::Imperial: return "imperial";
		case CookieType::Spot:     return "spot";
		case CookieType::None:
		default:                   return "none";
	}
}

// Construct a guaranteed orthonormal (dir, right) pair for gobo projection.
// Falls back cleanly when dirIn is near-zero or collinear with world Z.
inline void BuildCookieBasis( const float dirIn[3], float outDir[3], float outRight[3] ) {
	float dx = dirIn ? dirIn[0] : 0.0f;
	float dy = dirIn ? dirIn[1] : 0.0f;
	float dz = dirIn ? dirIn[2] : -1.0f;

	const float len = std::sqrt( dx * dx + dy * dy + dz * dz );
	if ( len < 1e-5f ) {
		dx = 0.0f;
		dy = 0.0f;
		dz = -1.0f;
	} else {
		const float inv = 1.0f / len;
		dx *= inv;
		dy *= inv;
		dz *= inv;
	}
	outDir[0] = dx;
	outDir[1] = dy;
	outDir[2] = dz;

	// Choose a reference up vector that is not collinear with outDir.
	const bool nearZ = ( std::fabs( dz ) > 0.92f );
	const float refUp[3] = { 0.0f, nearZ ? 1.0f : 0.0f, nearZ ? 0.0f : 1.0f };

	// right = normalize( cross( dir, refUp ) )
	float rx = dy * refUp[2] - dz * refUp[1];
	float ry = dz * refUp[0] - dx * refUp[2];
	float rz = dx * refUp[1] - dy * refUp[0];
	const float rlen = std::sqrt( rx * rx + ry * ry + rz * rz );
	if ( rlen < 1e-5f ) {
		outRight[0] = 1.0f;
		outRight[1] = 0.0f;
		outRight[2] = 0.0f;
	} else {
		const float rinv = 1.0f / rlen;
		outRight[0] = rx * rinv;
		outRight[1] = ry * rinv;
		outRight[2] = rz * rinv;
	}
}

// Pack CookieDesc into the three vec4 fields of vkUniformLightEntry_t.
inline void PackCookieUniforms(
	const CookieDesc &desc,
	float timeSec,
	float outCookieDir[4],
	float outCookieRight[4],
	float outCookieParams[4] )
{
	if ( desc.type == CookieType::None ) {
		outCookieDir[0] = outCookieDir[1] = outCookieDir[2] = outCookieDir[3] = 0.0f;
		outCookieRight[0] = outCookieRight[1] = outCookieRight[2] = outCookieRight[3] = 0.0f;
		outCookieParams[0] = outCookieParams[1] = outCookieParams[2] = outCookieParams[3] = 0.0f;
		return;
	}

	float dir[3], right[3];
	BuildCookieBasis( desc.dir, dir, right );

	const float scale = std::clamp( desc.scale > 0.0f ? desc.scale : 3.0f, 0.25f, 32.0f );
	const float contrast = std::clamp( desc.contrast, 0.0f, 1.0f );

	float outerCos = -2.0f;
	float innerCos = -2.0f;
	if ( desc.coneDeg > 1.0f && desc.coneDeg < 179.0f ) {
		constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
		const float halfOuterRad = desc.coneDeg * 0.5f * kDegToRad;
		const float soft = std::clamp( desc.softness, 0.02f, 0.95f );
		const float halfInnerRad = halfOuterRad * ( 1.0f - soft );
		outerCos = std::cos( halfOuterRad );
		innerCos = std::max( std::cos( halfInnerRad ), outerCos + 1e-4f );
	}

	// Default gentle motion for fan and caustics if caller left speed == 0.
	float speed = desc.speed;
	if ( speed == 0.0f ) {
		if ( desc.type == CookieType::Fan ) {
			speed = 1.6f;
		} else if ( desc.type == CookieType::Caustics ) {
			speed = 1.1f;
		}
	}

	outCookieDir[0] = dir[0];
	outCookieDir[1] = dir[1];
	outCookieDir[2] = dir[2];
	outCookieDir[3] = static_cast<float>( static_cast<uint32_t>( desc.type ) );

	outCookieRight[0] = right[0];
	outCookieRight[1] = right[1];
	outCookieRight[2] = right[2];
	outCookieRight[3] = scale;

	outCookieParams[0] = outerCos;
	outCookieParams[1] = innerCos;
	outCookieParams[2] = timeSec * speed + desc.phase;
	outCookieParams[3] = contrast;
}

inline float SmoothStep( float edge0, float edge1, float x ) {
	if ( edge1 <= edge0 ) {
		return x >= edge1 ? 1.0f : 0.0f;
	}
	const float t = std::clamp( ( x - edge0 ) / ( edge1 - edge0 ), 0.0f, 1.0f );
	return t * t * ( 3.0f - 2.0f * t );
}

inline float Fract( float x ) {
	return x - std::floor( x );
}

// CPU mirror of CalcLightCookieFactor() in assets/shaders/glsl/common/pbr.glsl
// for deterministic unit verification.
inline float EvalCookieCpu(
	const float fromLightDir[3],
	const float cookieDir[4],
	const float cookieRight[4],
	const float cookieParams[4] )
{
	const int cType = static_cast<int>( cookieDir[3] + 0.5f );
	if ( cType <= 0 ) {
		return 1.0f;
	}

	const float dx = cookieDir[0], dy = cookieDir[1], dz = cookieDir[2];
	const float rx = cookieRight[0], ry = cookieRight[1], rz = cookieRight[2];
	// up = cross( dir, right )
	const float ux = dy * rz - dz * ry;
	const float uy = dz * rx - dx * rz;
	const float uz = dx * ry - dy * rx;

	const float cosAngle = fromLightDir[0] * dx + fromLightDir[1] * dy + fromLightDir[2] * dz;
	const float outerCos = cookieParams[0];
	const float innerCos = cookieParams[1];
	const float phase    = cookieParams[2];
	const float contrast = std::clamp( cookieParams[3], 0.0f, 1.0f );
	const float scale    = cookieRight[3];

	float cone = 1.0f;
	float denom = std::max( std::fabs( cosAngle ) + 0.25f, 0.25f );
	if ( outerCos > -1.5f ) {
		cone = SmoothStep( outerCos, innerCos, cosAngle );
		if ( cone <= 0.0005f ) {
			return 0.0f;
		}
		denom = std::max( cosAngle, 0.15f );
	}

	const float px = ( fromLightDir[0] * rx + fromLightDir[1] * ry + fromLightDir[2] * rz ) / denom;
	const float py = ( fromLightDir[0] * ux + fromLightDir[1] * uy + fromLightDir[2] * uz ) / denom;
	const float u = px * scale;
	const float v = py * scale;

	float pattern = 1.0f;
	if ( cType == 1 ) {
		// Grate: crossed ventilation bars with crisp openings.
		const float gx = std::fabs( Fract( u ) - 0.5f );
		const float gy = std::fabs( Fract( v ) - 0.5f );
		const float barX = SmoothStep( 0.34f, 0.42f, gx );
		const float barY = SmoothStep( 0.34f, 0.42f, gy );
		const float open = ( 1.0f - barX ) * ( 1.0f - barY );
		pattern = open;
	} else if ( cType == 2 ) {
		// Blinds: horizontal architectural louvers.
		const float gy = std::fabs( Fract( v + phase * 0.05f ) - 0.5f );
		pattern = 1.0f - SmoothStep( 0.26f, 0.36f, gy );
	} else if ( cType == 3 ) {
		// Fan: 4-blade rotating exhaust turbine + hub + outer duct ring.
		const float rad = std::sqrt( px * px + py * py ) * ( scale * 0.45f );
		const float ang = std::atan2( py, px ) + phase;
		const float bladeWave = std::sin( ang * 4.0f );
		const float blades = SmoothStep( -0.15f, 0.20f, bladeWave );
		const float hub = SmoothStep( 0.16f, 0.24f, rad );
		const float duct = 1.0f - SmoothStep( 0.88f, 1.02f, rad );
		pattern = blades * hub * duct;
	} else if ( cType == 4 ) {
		// Caustics: dual-layer interfering bright water filaments.
		const float w1 = std::sin( u * 2.1f + phase + std::cos( v * 1.9f - phase * 0.7f ) );
		const float w2 = std::sin( v * 2.4f - phase * 0.85f + std::cos( ( u - v ) * 1.7f + phase * 0.55f ) );
		const float ridge = 1.0f - std::fabs( 0.5f * ( w1 + w2 ) );
		const float caustic = std::pow( std::clamp( ridge, 0.0f, 1.0f ), 3.0f );
		return cone * ( ( 1.0f - contrast ) + contrast * ( 0.40f + 1.15f * caustic ) );
	} else if ( cType == 5 ) {
		// Imperial: vertical pill slits separated by horizontal ribs.
		const float cx = std::fabs( Fract( u * 1.35f ) - 0.5f );
		const float cy = std::fabs( Fract( v * 0.55f ) - 0.5f );
		const float slitX = 1.0f - SmoothStep( 0.18f, 0.28f, cx );
		const float slitY = 1.0f - SmoothStep( 0.34f, 0.43f, cy );
		pattern = slitX * slitY;
	} else if ( cType == 6 ) {
		// Spot: soft theatrical beam with subtle lens falloff.
		const float r2 = px * px + py * py;
		const float beam = 1.0f - SmoothStep( 0.10f, 0.85f, r2 * ( scale * 0.35f ) );
		const float ring = 0.90f + 0.10f * std::cos( std::sqrt( r2 ) * scale * 3.0f );
		pattern = beam * ring;
	}

	return cone * ( ( 1.0f - contrast ) + contrast * pattern );
}

// Parse optional map cookie lights from a .dfw/.bsp entity string.
// Any "light" or "misc_gobo_light" entity carrying a "cookie" or "gobo" key
// is extracted without modifying the map binary format or savegame layout.
inline void ParseMapCookieLights( const char *entityString, std::vector<MapCookieLight> &out ) {
	out.clear();
	if ( !entityString || !entityString[0] ) {
		return;
	}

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

		std::string classname;
		std::string cookieName;
		MapCookieLight item = {};
		bool hasOrigin = false;
		bool hasDir = false;
		bool hasAngles = false;
		bool hasVolumetric = false;
		float angles[3] = { 0.0f, 0.0f, 0.0f };

		while ( nextToken( p, tok ) ) {
			if ( tok == "}" ) {
				break;
			}
			if ( !nextToken( p, val ) || val == "}" ) {
				break;
			}
			if ( StrEqualsIgnoreCase( tok.c_str(), "classname" ) ) {
				classname = val;
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "cookie" ) || StrEqualsIgnoreCase( tok.c_str(), "gobo" ) ) {
				cookieName = val;
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "origin" ) ) {
				float x = 0.0f, y = 0.0f, z = 0.0f;
				if ( std::sscanf( val.c_str(), "%f %f %f", &x, &y, &z ) == 3 ) {
					item.origin[0] = x;
					item.origin[1] = y;
					item.origin[2] = z;
					hasOrigin = true;
				}
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "_color" ) || StrEqualsIgnoreCase( tok.c_str(), "color" ) ) {
				float r = 1.0f, g = 1.0f, b = 1.0f;
				if ( std::sscanf( val.c_str(), "%f %f %f", &r, &g, &b ) == 3 ) {
					item.color[0] = std::max( r, 0.0f );
					item.color[1] = std::max( g, 0.0f );
					item.color[2] = std::max( b, 0.0f );
				}
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "light" ) || StrEqualsIgnoreCase( tok.c_str(), "radius" ) ) {
				const float rad = std::strtof( val.c_str(), nullptr );
				if ( rad > 1.0f ) {
					item.radius = rad;
				}
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "cookie_scale" ) ) {
				const float sc = std::strtof( val.c_str(), nullptr );
				if ( sc > 0.0f ) {
					item.cookie.scale = sc;
				}
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "cookie_speed" ) ) {
				item.cookie.speed = std::strtof( val.c_str(), nullptr );
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "cookie_contrast" ) ) {
				item.cookie.contrast = std::strtof( val.c_str(), nullptr );
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "cookie_angle" ) ) {
				item.cookie.coneDeg = std::strtof( val.c_str(), nullptr );
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "cookie_softness" ) ) {
				item.cookie.softness = std::strtof( val.c_str(), nullptr );
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "cookie_dir" ) ) {
				float dx = 0.0f, dy = 0.0f, dz = -1.0f;
				if ( std::sscanf( val.c_str(), "%f %f %f", &dx, &dy, &dz ) == 3 ) {
					item.cookie.dir[0] = dx;
					item.cookie.dir[1] = dy;
					item.cookie.dir[2] = dz;
					hasDir = true;
				}
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "volumetric" ) || StrEqualsIgnoreCase( tok.c_str(), "shaft_intensity" ) ) {
				item.volumetric = std::clamp( std::strtof( val.c_str(), nullptr ), 0.0f, 4.0f );
				hasVolumetric = true;
			} else if ( StrEqualsIgnoreCase( tok.c_str(), "angles" ) ) {
				float pitch = 0.0f, yaw = 0.0f, roll = 0.0f;
				if ( std::sscanf( val.c_str(), "%f %f %f", &pitch, &yaw, &roll ) >= 2 ) {
					angles[0] = pitch;
					angles[1] = yaw;
					angles[2] = roll;
					hasAngles = true;
				}
			}
		}

		const bool isLightEnt = StrEqualsIgnoreCase( classname.c_str(), "light" ) ||
		                        StrEqualsIgnoreCase( classname.c_str(), "misc_gobo_light" );
		const CookieType ctype = ParseCookieName( cookieName.c_str() );
		if ( !isLightEnt || !hasOrigin ) {
			continue;
		}
		if ( ctype == CookieType::None && ( !hasVolumetric || item.volumetric <= 0.0f ) ) {
			continue;
		}
		item.cookie.type = ctype;
		if ( !hasVolumetric ) {
			// Cookie/gobo projectors default to volumetric=1.0 unless overridden with "volumetric" "0".
			item.volumetric = ( ctype != CookieType::None ) ? 1.0f : 0.0f;
		}
		if ( !hasDir && hasAngles ) {
			constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;
			const float sp = std::sin( angles[0] * kDegToRad );
			const float cp = std::cos( angles[0] * kDegToRad );
			const float sy = std::sin( angles[1] * kDegToRad );
			const float cy = std::cos( angles[1] * kDegToRad );
			item.cookie.dir[0] = cp * cy;
			item.cookie.dir[1] = cp * sy;
			item.cookie.dir[2] = -sp;
		}
		out.push_back( item );
	}
}

} // namespace df3::light_cookie

#endif // DF3_TR_LIGHT_COOKIE_H
