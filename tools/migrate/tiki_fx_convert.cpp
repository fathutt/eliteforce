/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/tiki_fx_convert.h"
#include "tools/migrate/efx_convert.h"
#include "core/dfscript.h"
#include "dffx/dffx_parser.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace df3migrate {

namespace {

std::string LowerAscii( std::string_view s ) {
	std::string out;
	out.reserve( s.size() );
	for ( unsigned char c : s ) {
		if ( c == '\\' ) {
			out.push_back( '/' );
		} else if ( c >= 0x80 ) {
			out.push_back( '_' );
		} else {
			out.push_back( static_cast<char>( std::tolower( c ) ) );
		}
	}
	return out;
}

std::string SanitizeAsciiToken( std::string_view s ) {
	std::string out;
	out.reserve( s.size() );
	for ( unsigned char c : s ) {
		if ( c < 0x20 || c >= 0x7F ) {
			out.push_back( '_' );
		} else if ( c == '{' || c == '}' || c == '(' || c == ')' || c == ';' || c == ',' || c == '#' ) {
			out.push_back( '_' );
		} else if ( c == '\\' ) {
			out.push_back( '/' );
		} else {
			out.push_back( static_cast<char>( c ) );
		}
	}
	while ( !out.empty() && out.front() == ' ' ) out.erase( out.begin() );
	while ( !out.empty() && out.back() == ' ' ) out.pop_back();
	return out;
}

std::string SanitizeIdent( std::string_view s ) {
	std::string out;
	out.reserve( s.size() );
	for ( unsigned char c : s ) {
		if ( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) ||
			 ( c >= '0' && c <= '9' ) || c == '_' || c == '-' || c == '.' ) {
			out.push_back( static_cast<char>( std::tolower( c ) ) );
		} else {
			out.push_back( '_' );
		}
	}
	if ( out.empty() ) {
		out = "unnamed";
	}
	return out;
}

std::string UnescapeDfscriptArg( const std::string &s ) {
	std::string out;
	out.reserve( s.size() );
	for ( size_t i = 0; i < s.size(); ++i ) {
		if ( s[i] == '%' && i + 2 < s.size() ) {
			auto hex = []( char ch ) -> int {
				if ( ch >= '0' && ch <= '9' ) return ch - '0';
				if ( ch >= 'a' && ch <= 'f' ) return 10 + ( ch - 'a' );
				if ( ch >= 'A' && ch <= 'F' ) return 10 + ( ch - 'A' );
				return -1;
			};
			const int hi = hex( s[i + 1] );
			const int lo = hex( s[i + 2] );
			if ( hi >= 0 && lo >= 0 ) {
				const unsigned char decoded = static_cast<unsigned char>( ( hi << 4 ) | lo );
				out.push_back( ( decoded >= 0x20 && decoded < 0x7F ) ? static_cast<char>( decoded ) : '_' );
				i += 2;
				continue;
			}
		}
		const unsigned char uc = static_cast<unsigned char>( s[i] );
		out.push_back( ( uc >= 0x20 && uc < 0x7F ) ? s[i] : '_' );
	}
	return out;
}

std::string FmtFloat( float v ) {
	if ( !std::isfinite( v ) ) {
		v = 0.0f;
	}
	if ( std::fabs( v ) < 1e-6f ) {
		v = 0.0f;
	}
	char buf[48];
	std::snprintf( buf, sizeof( buf ), "%.6g", static_cast<double>( v ) );
	return buf;
}

bool IsParenTok( const std::string &s ) {
	return s == "(" || s == ")" || s == "%28" || s == "%29";
}

bool TryParseFloat( const std::string &s, float &out ) {
	if ( s.empty() ) return false;
	char *end = nullptr;
	const float v = std::strtof( s.c_str(), &end );
	if ( end == s.c_str() || *end != '\0' || !std::isfinite( v ) ) {
		return false;
	}
	out = v;
	return true;
}

void ParseScalarOrRange( const std::vector<std::string> &args, size_t &idx, float defVal,
                         float &outMin, float &outMax ) {
	if ( idx >= args.size() || IsParenTok( args[idx] ) ) {
		outMin = outMax = defVal;
		return;
	}
	const std::string low = LowerAscii( args[idx] );
	if ( low == "random" && idx + 1 < args.size() ) {
		++idx;
		float r = defVal;
		TryParseFloat( args[idx++], r );
		outMin = std::min( 0.0f, r );
		outMax = std::max( 0.0f, r );
		return;
	}
	if ( low == "crandom" && idx + 1 < args.size() ) {
		++idx;
		float r = 0.0f;
		TryParseFloat( args[idx++], r );
		r = std::fabs( r );
		outMin = -r;
		outMax = r;
		return;
	}
	if ( ( low == "range" || low == "randomrange" ) && idx + 2 < args.size() ) {
		++idx;
		float a = defVal, b = defVal;
		TryParseFloat( args[idx++], a );
		TryParseFloat( args[idx++], b );
		outMin = std::min( a, b );
		outMax = std::max( a, b );
		return;
	}
	if ( low == "crandomrange" && idx + 2 < args.size() ) {
		++idx;
		float a = 0.0f, b = 0.0f;
		TryParseFloat( args[idx++], a );
		TryParseFloat( args[idx++], b );
		const float r = std::max( std::fabs( a ), std::fabs( b ) );
		outMin = -r;
		outMax = r;
		return;
	}
	if ( low == "grandom" && idx + 2 < args.size() ) {
		++idx;
		float mean = 0.0f, spread = 0.0f;
		TryParseFloat( args[idx++], mean );
		TryParseFloat( args[idx++], spread );
		const float r = std::fabs( spread ) * 2.0f;
		outMin = mean - r;
		outMax = mean + r;
		return;
	}
	float v = defVal;
	if ( !TryParseFloat( args[idx], v ) ) {
		// Variable token (e.g. $MERCSHOTGUN-SPREAD$) or unexpected keyword; consume if non-alpha.
		if ( !std::isalpha( static_cast<unsigned char>( args[idx][0] ) ) ) {
			++idx;
		}
		outMin = outMax = defVal;
		return;
	}
	++idx;
	outMin = outMax = v;
}

float ParseSingleFloat( const std::vector<std::string> &args, size_t &idx, float defVal ) {
	float lo = defVal, hi = defVal;
	ParseScalarOrRange( args, idx, defVal, lo, hi );
	return 0.5f * ( lo + hi );
}

struct TikiFxParams {
	std::vector<std::string> assets;
	bool isModelAsset = false;
	bool isDecal = false;
	std::string decalShader;
	float decalRadius = 12.0f;

	float scaleMin = 1.0f;
	float scaleMax = 1.0f;
	float scaleRate = 0.0f;
	float lifeMin = 0.25f;
	float lifeMax = 0.25f;
	float spawnRate = 20.0f;
	bool hasSpawnRate = false;
	float beamLength = 1500.0f;
	float spread[2] = { 0.0f, 0.0f };
	int countMin = 1;
	int countMax = 1;
	float alpha = 1.0f;

	float colorMin[3] = { 1.0f, 1.0f, 1.0f };
	float colorMax[3] = { 1.0f, 1.0f, 1.0f };
	bool hasColor = false;

	float speedMin = 0.0f;
	float speedMax = 0.0f;
	float offsetMin[3] = { 0.0f, 0.0f, 0.0f };
	float offsetMax[3] = { 0.0f, 0.0f, 0.0f };
	float randVelMin[3] = { 0.0f, 0.0f, 0.0f };
	float randVelMax[3] = { 0.0f, 0.0f, 0.0f };
	bool hasRandVel = false;
	bool velIsAbsolute = false;
	float accel[3] = { 0.0f, 0.0f, 0.0f };
	float angleMin[3] = { 0.0f, 0.0f, 0.0f };
	float angleMax[3] = { 0.0f, 0.0f, 0.0f };
	float avelMin[3] = { 0.0f, 0.0f, 0.0f };
	float avelMax[3] = { 0.0f, 0.0f, 0.0f };
	float gravity = 0.0f;
	float bounceFactor = 0.0f;
	bool collision = false;
	float randomChance = 1.0f;
	float inwardSphere = 0.0f;
	float drag = 0.0f;
	int numSegments = 1;
	float minOffset = 0.0f;
	float maxOffset = 0.0f;

	bool startOff = false;
	bool fade = false;
	bool align = false;
	bool hardlink = false;
	bool scaleUpDown = false;

	bool hasDlight = false;
	float dlightColor[3] = { 1.0f, 1.0f, 1.0f };
	float dlightRadius = 128.0f;
};

bool LooksLikeAssetToken( const std::string &tok ) {
	const std::string low = LowerAscii( tok );
	return low.find( ".spr" ) != std::string::npos ||
		   low.find( ".tik" ) != std::string::npos ||
		   low.find( ".dfo" ) != std::string::npos ||
		   low.find( ".tga" ) != std::string::npos ||
		   low.find( ".png" ) != std::string::npos ||
		   low.find( ".dds" ) != std::string::npos ||
		   low.find( '/' ) != std::string::npos;
}

TikiFxParams ParseTikiFxParams( const std::vector<std::string> &args, size_t startIdx ) {
	TikiFxParams p;
	size_t i = startIdx;
	while ( i < args.size() ) {
		if ( IsParenTok( args[i] ) ) {
			++i;
			continue;
		}
		const std::string key = LowerAscii( args[i++] );
		if ( key == "beamshader" || key == "model" || key == "shader" || key == "sprite" ) {
			if ( i < args.size() && !IsParenTok( args[i] ) ) {
				const std::string first = SanitizeAsciiToken( args[i++] );
				if ( !first.empty() ) {
					p.assets.push_back( first );
					const std::string low = LowerAscii( first );
					if ( low.size() > 4 && ( low.compare( low.size() - 4, 4, ".tik" ) == 0 ||
											 low.compare( low.size() - 4, 4, ".dfo" ) == 0 ) ) {
						p.isModelAsset = true;
					}
				}
				while ( ( key == "model" || key == "shader" ) && i < args.size() && !IsParenTok( args[i] ) ) {
					if ( LooksLikeAssetToken( args[i] ) ) {
						const std::string extra = SanitizeAsciiToken( args[i++] );
						if ( !extra.empty() ) {
							p.assets.push_back( extra );
						}
					} else {
						break;
					}
				}
			}
		} else if ( key == "decalshader" || key == "blastmark" ) {
			if ( i < args.size() && !IsParenTok( args[i] ) ) {
				p.decalShader = SanitizeAsciiToken( args[i++] );
				p.isDecal = !p.decalShader.empty();
			}
		} else if ( key == "decalradius" ) {
			p.decalRadius = std::max( 1.0f, ParseSingleFloat( args, i, 12.0f ) );
		} else if ( key == "scale" || key == "size" ) {
			float lo = 1.0f, hi = 1.0f;
			ParseScalarOrRange( args, i, 1.0f, lo, hi );
			p.scaleMin = std::max( 0.01f, lo );
			p.scaleMax = std::max( p.scaleMin, hi );
		} else if ( key == "scalerate" ) {
			p.scaleRate = ParseSingleFloat( args, i, 0.0f );
		} else if ( key == "scaleupdown" ) {
			p.scaleUpDown = true;
		} else if ( key == "life" ) {
			float lo = 0.25f, hi = 0.25f;
			ParseScalarOrRange( args, i, 0.25f, lo, hi );
			p.lifeMin = std::clamp( lo, 0.02f, 12.0f );
			p.lifeMax = std::clamp( hi, p.lifeMin, 12.0f );
		} else if ( key == "spawnrate" ) {
			p.spawnRate = std::clamp( ParseSingleFloat( args, i, 20.0f ), 0.5f, 120.0f );
			p.hasSpawnRate = true;
		} else if ( key == "tbc_spawnrate" ) {
			const float rate = ParseSingleFloat( args, i, 20.0f );
			ParseSingleFloat( args, i, 0.0f );
			ParseSingleFloat( args, i, 0.0f );
			ParseSingleFloat( args, i, 0.0f );
			if ( !p.hasSpawnRate || rate > p.spawnRate ) {
				p.spawnRate = std::clamp( rate, 0.5f, 120.0f );
				p.hasSpawnRate = true;
			}
		} else if ( key == "beamlength" || key == "tracelength" ) {
			p.beamLength = std::clamp( ParseSingleFloat( args, i, 1500.0f ), 16.0f, 8000.0f );
		} else if ( key == "spread" ) {
			p.spread[0] = ParseSingleFloat( args, i, 0.0f );
			p.spread[1] = ParseSingleFloat( args, i, 0.0f );
		} else if ( key == "count" ) {
			float lo = 1.0f, hi = 1.0f;
			ParseScalarOrRange( args, i, 1.0f, lo, hi );
			p.countMin = std::clamp( static_cast<int>( std::lround( lo ) ), 1, 64 );
			p.countMax = std::clamp( static_cast<int>( std::lround( hi ) ), p.countMin, 64 );
		} else if ( key == "alpha" ) {
			p.alpha = std::clamp( ParseSingleFloat( args, i, 1.0f ), 0.0f, 1.0f );
		} else if ( key == "color" ) {
			for ( int c = 0; c < 3; ++c ) {
				p.colorMin[c] = p.colorMax[c] = std::clamp( ParseSingleFloat( args, i, 1.0f ), 0.0f, 1.0f );
			}
			p.hasColor = true;
		} else if ( key == "colorrange" ) {
			for ( int c = 0; c < 3; ++c ) {
				p.colorMin[c] = std::clamp( ParseSingleFloat( args, i, 1.0f ), 0.0f, 1.0f );
			}
			for ( int c = 0; c < 3; ++c ) {
				p.colorMax[c] = std::clamp( ParseSingleFloat( args, i, p.colorMin[c] ), 0.0f, 1.0f );
			}
			p.hasColor = true;
		} else if ( key == "velocity" ) {
			ParseScalarOrRange( args, i, 0.0f, p.speedMin, p.speedMax );
		} else if ( key == "offset" || key == "offsetalongaxis" ) {
			for ( int a = 0; a < 3; ++a ) {
				ParseScalarOrRange( args, i, 0.0f, p.offsetMin[a], p.offsetMax[a] );
			}
		} else if ( key == "randvel" || key == "randvelaxis" ) {
			p.hasRandVel = true;
			p.velIsAbsolute = ( key == "randvel" );
			for ( int a = 0; a < 3; ++a ) {
				ParseScalarOrRange( args, i, 0.0f, p.randVelMin[a], p.randVelMax[a] );
			}
		} else if ( key == "accel" || key == "gravity" ) {
			if ( key == "gravity" ) {
				p.gravity = ParseSingleFloat( args, i, 0.0f );
			} else {
				for ( int a = 0; a < 3; ++a ) {
					p.accel[a] = ParseSingleFloat( args, i, 0.0f );
				}
			}
		} else if ( key == "avelocity" || key == "setspinrate" ) {
			for ( int a = 0; a < 3; ++a ) {
				ParseScalarOrRange( args, i, 0.0f, p.avelMin[a], p.avelMax[a] );
			}
		} else if ( key == "particlespin" || key == "spin" ) {
			ParseScalarOrRange( args, i, 0.0f, p.avelMin[2], p.avelMax[2] );
		} else if ( key == "angles" || key == "direction" ) {
			for ( int a = 0; a < 3; ++a ) {
				ParseScalarOrRange( args, i, 0.0f, p.angleMin[a], p.angleMax[a] );
			}
		} else if ( key == "dofade" ) {
			p.fade = true;
			ParseSingleFloat( args, i, 0.0f );
			ParseSingleFloat( args, i, 0.0f );
			ParseSingleFloat( args, i, 0.0f );
		} else if ( key == "fade" || key == "fadein" || key == "fadeout" || key == "fadedelay" ) {
			p.fade = true;
			if ( key != "fade" && i < args.size() && !IsParenTok( args[i] ) ) {
				float dummy = 0.0f;
				if ( TryParseFloat( args[i], dummy ) ) {
					++i;
				}
			}
		} else if ( key == "startoff" ) {
			p.startOff = true;
		} else if ( key == "align" ) {
			p.align = true;
		} else if ( key == "hardlink" || key == "parentlink" ) {
			p.hardlink = true;
		} else if ( key == "randomchance" ) {
			p.randomChance = std::clamp( ParseSingleFloat( args, i, 1.0f ), 0.0f, 1.0f );
		} else if ( key == "bouncefactor" || key == "bounce" ) {
			p.bounceFactor = std::clamp( ParseSingleFloat( args, i, 0.0f ), 0.0f, 1.0f );
			p.collision = true;
		} else if ( key == "collision" ) {
			p.collision = true;
		} else if ( key == "numsegments" ) {
			p.numSegments = std::clamp( static_cast<int>( ParseSingleFloat( args, i, 1.0f ) ), 1, 24 );
		} else if ( key == "minoffset" ) {
			p.minOffset = std::fabs( ParseSingleFloat( args, i, 0.0f ) );
		} else if ( key == "maxoffset" ) {
			p.maxOffset = std::fabs( ParseSingleFloat( args, i, 0.0f ) );
		} else if ( key == "dlight" ) {
			p.dlightColor[0] = std::clamp( ParseSingleFloat( args, i, 1.0f ), 0.0f, 1.0f );
			p.dlightColor[1] = std::clamp( ParseSingleFloat( args, i, 1.0f ), 0.0f, 1.0f );
			p.dlightColor[2] = std::clamp( ParseSingleFloat( args, i, 1.0f ), 0.0f, 1.0f );
			p.dlightRadius = std::clamp( ParseSingleFloat( args, i, 128.0f ), 16.0f, 768.0f );
			p.hasDlight = true;
		} else if ( key == "inwardsphere" ) {
			p.inwardSphere = std::fabs( ParseSingleFloat( args, i, 32.0f ) );
		} else if ( key == "drag" ) {
			p.drag = std::clamp( ParseSingleFloat( args, i, 0.0f ), 0.0f, 20.0f );
		} else if ( key == "wavy" ) {
			const float amp = std::fabs( ParseSingleFloat( args, i, 2.0f ) );
			if ( p.numSegments < 4 ) p.numSegments = 6;
			p.maxOffset = std::max( p.maxOffset, amp * 3.0f );
		} else if ( key == "tbc_direction" ) {
			float lo = 0.0f, hi = 0.0f;
			for ( int a = 0; a < 3; ++a ) ParseScalarOrRange( args, i, 0.0f, lo, hi );
			ParseSingleFloat( args, i, 0.0f );
			ParseSingleFloat( args, i, 0.0f );
		} else if ( key == "scaledelay" || key == "scalemax" || key == "scalemin" ||
					key == "beamdelay" || key == "physicsrate" || key == "chancetoemitatcamera" ||
					key == "hitentities" || key == "hitworld" ) {
			ParseSingleFloat( args, i, 0.0f );
		} else if ( key == "anim" || key == "bouncesound" || key == "bouncedecal" || key == "detail" ||
					key == "orientation" ) {
			if ( i < args.size() && !IsParenTok( args[i] ) ) ++i;
		}
	}
	return p;
}

void EmitVec3Range( std::ostringstream &out, const char *key,
                    const float minV[3], const float maxV[3] ) {
	const bool same = std::fabs( minV[0] - maxV[0] ) < 1e-5f &&
					  std::fabs( minV[1] - maxV[1] ) < 1e-5f &&
					  std::fabs( minV[2] - maxV[2] ) < 1e-5f;
	out << "\t\t" << key << ": (" << FmtFloat( minV[0] ) << ", " << FmtFloat( minV[1] ) << ", " << FmtFloat( minV[2] ) << ")";
	if ( !same ) {
		out << ", (" << FmtFloat( maxV[0] ) << ", " << FmtFloat( maxV[1] ) << ", " << FmtFloat( maxV[2] ) << ")";
	}
	out << "\n";
}

bool IsZeroVec3( const float a[3], const float b[3] ) {
	for ( int i = 0; i < 3; ++i ) {
		if ( std::fabs( a[i] ) > 1e-5f || std::fabs( b[i] ) > 1e-5f ) {
			return false;
		}
	}
	return true;
}

enum class FxCategory {
	Generic = 0,
	Spark,
	Explosion,
	WeaponImpact,
	Smoke
};

bool ContainsToken( std::string_view hay, std::initializer_list<const char *> tokens ) {
	for ( const char *tok : tokens ) {
		if ( hay.find( tok ) != std::string_view::npos ) {
			return true;
		}
	}
	return false;
}

std::string BuildPrimLookupKey(
	std::string_view contextHint,
	std::string_view metaName,
	const TikiFxParams &p )
{
	std::string s = LowerAscii( contextHint );
	s.push_back( ' ' );
	s += LowerAscii( metaName );
	for ( const std::string &a : p.assets ) {
		s.push_back( ' ' );
		s += LowerAscii( a );
	}
	return s;
}

FxCategory ClassifyTikiFx(
	std::string_view contextHint,
	std::string_view metaName,
	const TikiFxParams &p,
	bool isTraceImpact )
{
	std::string assetsLow;
	for ( const std::string &a : p.assets ) {
		assetsLow.push_back( ' ' );
		assetsLow += LowerAscii( a );
	}
	const std::string key = BuildPrimLookupKey( contextHint, metaName, p );

	if ( ContainsToken( assetsLow, { "smoke", "dust", "puff", "blastcloud" } ) &&
		 !ContainsToken( assetsLow, { "steam", "vapor", "cryo", "airleak", "fire", "explo" } ) ) {
		return FxCategory::Smoke;
	}
	if ( ContainsToken( assetsLow, { "spark", "yellowsparkle", "elec", "arc" } ) ||
		 ContainsToken( key, { "fx-spark", "sparks" } ) ) {
		return FxCategory::Spark;
	}
	if ( !isTraceImpact &&
		 ( ContainsToken( assetsLow, { "explo", "detonat", "blast", "firepart", "fireexplosion", "flame" } ) ||
		   ContainsToken( key, { "explo", "detonat", "blast", "quantumexplosion", "scavexplosion", "imodexplosion", "surfaceexplosion" } ) ) &&
		 !ContainsToken( key, { "shield", "teleport", "blood", "debris" } ) ) {
		return FxCategory::Explosion;
	}
	if ( isTraceImpact ||
		 ContainsToken( key, { "impact", "flash", "phaser", "prifle", "compression", "imod", "tetryon", "photonburst", "radgun", "disruptor", "arc_welder", "hit" } ) ) {
		return FxCategory::WeaponImpact;
	}
	return FxCategory::Generic;
}

bool IsBurstPhase( std::string_view metaName ) {
	const std::string low = LowerAscii( metaName );
	return low.rfind( "entry|", 0 ) == 0 || low.rfind( "0|", 0 ) == 0;
}

void EmitSparkBurstLayer(
	std::ostringstream &out,
	int &primIdx,
	const std::string &metaName,
	int minCount,
	int maxCount,
	const std::string &mat,
	bool isTraceImpact,
	const float rgb[3] )
{
	out << "\tprim_" << primIdx++ << " {\n";
	out << "\t\ttype: tail\n";
	out << "\t\tname: " << SanitizeAsciiToken( metaName ) << "\n";
	out << "\t\tcount: " << minCount << ", " << maxCount << "\n";
	out << "\t\tlife: 360, 620\n";
	out << "\t\tvelocity: (-150, -150, 30), (150, 150, 220)\n";
	out << "\t\taccel: (0, 0, -520)\n";
	out << "\t\tbounce: 0.45\n";
	out << "\t\tsize {\n\t\t\tstart: 2.2\n\t\t\tend: 0.45\n\t\t\tflags: linear\n\t\t}\n";
	out << "\t\tlength {\n\t\t\tstart: 14\n\t\t\tend: 4\n\t\t\tflags: linear\n\t\t}\n";
	out << "\t\talpha {\n\t\t\tstart: 1\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
	out << "\t\trgb {\n";
	EmitVec3Range( out, "\tstart", rgb, rgb );
	EmitVec3Range( out, "\tend", rgb, rgb );
	out << "\t\t}\n";
	out << "\t\temissive: 2.4\n";
	out << "\t\tsoft_distance: -1\n";
	out << "\t\tflags: use_alpha, apply_physics\n";
	if ( isTraceImpact ) {
		out << "\t\tspawn_flags: org2_from_trace, trace_impact_fx\n";
	}
	if ( !mat.empty() ) {
		out << "\t\tmaterials: " << mat << "\n";
	}
	out << "\t}\n";
}

void EmitCompanionLightLayer(
	std::ostringstream &out,
	int &primIdx,
	const std::string &lightName,
	int lifeMs,
	float radius,
	const float rgb[3] )
{
	out << "\tprim_" << primIdx++ << " {\n";
	out << "\t\ttype: light\n";
	out << "\t\tname: " << SanitizeAsciiToken( lightName ) << "\n";
	out << "\t\tlife: " << lifeMs << "\n";
	out << "\t\tsize {\n\t\t\tstart: " << FmtFloat( radius ) << "\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
	out << "\t\trgb {\n";
	EmitVec3Range( out, "\tstart", rgb, rgb );
	EmitVec3Range( out, "\tend", rgb, rgb );
	out << "\t\t}\n";
	out << "\t}\n";
}

void EmitTikiPrimitive(
	std::ostringstream &out,
	int &primIdx,
	const std::string &metaName,
	const std::string &primType,
	const TikiFxParams &p,
	bool isEmitter,
	bool isBeam,
	bool isTraceImpact,
	std::string_view contextHint = {} )
{
	const FxCategory cat = ( primType == "particle" && !p.isModelAsset && !p.isDecal && !isEmitter && !isBeam )
		? ClassifyTikiFx( contextHint, metaName, p, isTraceImpact )
		: FxCategory::Generic;
	const bool isMovingSpark = ( cat == FxCategory::Spark ) &&
		( p.hasRandVel || std::fabs( p.speedMin ) > 1e-4f || std::fabs( p.speedMax ) > 1e-4f || p.collision || p.bounceFactor > 1e-4f );
	const std::string emitType = isMovingSpark ? "tail" : primType;
	const bool burstPhase = IsBurstPhase( metaName );

	out << "\tprim_" << primIdx++ << " {\n";
	out << "\t\ttype: " << emitType << "\n";
	out << "\t\tname: " << SanitizeAsciiToken( metaName ) << "\n";

	int outCountMin = p.countMin;
	int outCountMax = p.countMax;
	if ( isMovingSpark ) {
		outCountMin = std::max( outCountMin, burstPhase ? 8 : 4 );
		outCountMax = std::max( outCountMax, burstPhase ? 16 : 8 );
	}
	if ( isEmitter && p.hasSpawnRate ) {
		out << "\t\tdensity: " << FmtFloat( p.spawnRate ) << "\n";
	} else if ( !isBeam ) {
		out << "\t\tcount: " << outCountMin;
		if ( outCountMax != outCountMin ) out << ", " << outCountMax;
		out << "\n";
	}

	const int lifeMinMs = std::max( 20, static_cast<int>( std::lround( p.lifeMin * 1000.0f ) ) );
	const int lifeMaxMs = std::max( lifeMinMs, static_cast<int>( std::lround( p.lifeMax * 1000.0f ) ) );
	out << "\t\tlife: " << lifeMinMs;
	if ( lifeMaxMs != lifeMinMs ) out << ", " << lifeMaxMs;
	out << "\n";

	if ( !IsZeroVec3( p.offsetMin, p.offsetMax ) ) {
		EmitVec3Range( out, "origin", p.offsetMin, p.offsetMax );
	}

	if ( p.hasRandVel || std::fabs( p.speedMin ) > 1e-4f || std::fabs( p.speedMax ) > 1e-4f ) {
		float vMin[3] = { p.speedMin + p.randVelMin[0], p.randVelMin[1], p.randVelMin[2] };
		float vMax[3] = { p.speedMax + p.randVelMax[0], p.randVelMax[1], p.randVelMax[2] };
		EmitVec3Range( out, "velocity", vMin, vMax );
	}

	if ( std::fabs( p.accel[0] ) > 1e-4f || std::fabs( p.accel[1] ) > 1e-4f || std::fabs( p.accel[2] ) > 1e-4f ) {
		EmitVec3Range( out, "accel", p.accel, p.accel );
	}
	if ( std::fabs( p.gravity ) > 1e-4f ) {
		out << "\t\tgravity: " << FmtFloat( p.gravity ) << "\n";
	}
	if ( p.collision || p.bounceFactor > 1e-4f ) {
		out << "\t\tbounce: " << FmtFloat( p.bounceFactor ) << "\n";
	}
	if ( !IsZeroVec3( p.angleMin, p.angleMax ) ) {
		EmitVec3Range( out, "angle", p.angleMin, p.angleMax );
	}
	if ( !IsZeroVec3( p.avelMin, p.avelMax ) ) {
		EmitVec3Range( out, "angle_delta", p.avelMin, p.avelMax );
		out << "\t\trotation_delta: " << FmtFloat( p.avelMin[2] );
		if ( std::fabs( p.avelMax[2] - p.avelMin[2] ) > 1e-4f ) {
			out << ", " << FmtFloat( p.avelMax[2] );
		}
		out << "\n";
	}

	if ( p.inwardSphere > 0.05f ) {
		out << "\t\tradius: " << FmtFloat( p.inwardSphere ) << "\n";
	}
	if ( p.drag > 1e-4f ) {
		// Store drag in st_scale for particles (beams use st_scale = 1).
		out << "\t\tst_scale: " << FmtFloat( p.drag ) << "\n";
	}
	if ( emitType == "electricity" ) {
		out << "\t\tchaos: " << FmtFloat( p.maxOffset ) << "\n";
	} else {
		out << "\t\tchaos: " << FmtFloat( p.randomChance ) << "\n";
	}
	if ( isBeam ) {
		if ( p.minOffset > 1e-4f ) {
			out << "\t\tdensity: " << FmtFloat( p.minOffset ) << "\n";
		}
		if ( p.numSegments > 1 ) {
			out << "\t\tvariance: " << p.numSegments << "\n";
		}
	} else if ( isTraceImpact && ( p.spread[0] > 1e-4f || p.spread[1] > 1e-4f ) ) {
		out << "\t\tvariance: " << FmtFloat( p.spread[0] ) << ", " << FmtFloat( p.spread[1] ) << "\n";
	}

	// Curves: size (world units for sprites/lights, model scale for use_model, half-width for beams),
	// length (beamLength or tail streak length), alpha, rgb
	const float avgLife = 0.5f * ( p.lifeMin + p.lifeMax );
	float sizeMul = 1.0f;
	if ( isBeam ) {
		sizeMul = 0.5f;
	} else if ( isMovingSpark ) {
		sizeMul = 8.0f;
	} else if ( !p.isModelAsset && !p.isDecal && emitType != "light" ) {
		sizeMul = 24.0f;
	}
	const float sMin = ( emitType == "decal" ) ? p.decalRadius
		: std::max( isBeam ? 0.5f : ( ( !p.isModelAsset && emitType != "light" ) ? 1.5f : 0.05f ), p.scaleMin * sizeMul );
	const float sMax = ( emitType == "decal" ) ? p.decalRadius : std::max( sMin, p.scaleMax * sizeMul );
	const float sRate = ( emitType == "decal" ) ? 0.0f : ( p.scaleRate * sizeMul );
	const float endScaleMin = ( emitType == "decal" ) ? p.decalRadius
		: std::max( ( !p.isModelAsset && !isBeam && emitType != "light" ) ? 0.5f : 0.01f, sMin + sRate * avgLife );
	const float endScaleMax = ( emitType == "decal" ) ? p.decalRadius : std::max( endScaleMin, sMax + sRate * avgLife );
	out << "\t\tsize {\n";
	out << "\t\t\tstart: " << FmtFloat( sMin );
	if ( std::fabs( sMax - sMin ) > 1e-4f ) out << ", " << FmtFloat( sMax );
	out << "\n";
	if ( emitType != "decal" && std::fabs( p.scaleRate ) > 1e-4f ) {
		out << "\t\t\tend: " << FmtFloat( endScaleMin );
		if ( std::fabs( endScaleMax - endScaleMin ) > 1e-4f ) out << ", " << FmtFloat( endScaleMax );
		out << "\n\t\t\tflags: linear\n";
	} else {
		out << "\t\t\tend: " << FmtFloat( sMin );
		if ( std::fabs( sMax - sMin ) > 1e-4f ) out << ", " << FmtFloat( sMax );
		out << "\n";
	}
	out << "\t\t}\n";

	if ( isBeam || isTraceImpact ) {
		out << "\t\tlength {\n";
		out << "\t\t\tstart: " << FmtFloat( p.beamLength ) << "\n";
		out << "\t\t\tend: " << FmtFloat( p.beamLength ) << "\n";
		out << "\t\t}\n";
	} else if ( emitType == "tail" ) {
		out << "\t\tlength {\n";
		out << "\t\t\tstart: 12\n";
		out << "\t\t\tend: 3\n";
		out << "\t\t\tflags: linear\n";
		out << "\t\t}\n";
	}

	const bool doFade = p.fade || ( !isBeam && p.alpha < 0.999f );
	out << "\t\talpha {\n";
	out << "\t\t\tstart: " << FmtFloat( p.alpha ) << "\n";
	out << "\t\t\tend: " << ( p.fade ? "0" : FmtFloat( p.alpha ) ) << "\n";
	if ( doFade ) {
		out << "\t\t\tflags: linear\n";
	}
	out << "\t\t}\n";

	if ( p.hasColor ) {
		out << "\t\trgb {\n";
		EmitVec3Range( out, "\tstart", p.colorMin, p.colorMax );
		EmitVec3Range( out, "\tend", p.colorMin, p.colorMax );
		out << "\t\t}\n";
	}

	if ( cat == FxCategory::Explosion ) {
		out << "\t\terosion: 0.05, 0.9\n";
		out << "\t\tdistortion: 0.03\n";
		out << "\t\temissive: 2.5\n";
		out << "\t\tblackbody: 0.9\n";
		out << "\t\tsoft_distance: 24\n";
	} else if ( cat == FxCategory::Smoke ) {
		out << "\t\tinner_glow: 0.65, 0\n";
		out << "\t\tsoft_distance: 28\n";
	} else if ( isMovingSpark || cat == FxCategory::WeaponImpact ) {
		out << "\t\temissive: 2.4\n";
		out << "\t\tsoft_distance: -1\n";
	} else if ( isBeam ) {
		out << "\t\temissive: 2.2\n";
	}

	std::vector<std::string> flags;
	flags.push_back( "use_alpha" );
	if ( p.isModelAsset ) flags.push_back( "use_model" );
	if ( p.collision || p.bounceFactor > 1e-4f ) flags.push_back( "apply_physics" );
	if ( p.hardlink && IsZeroVec3( p.randVelMin, p.randVelMax ) &&
		 std::fabs( p.speedMin ) < 1e-4f && std::fabs( p.speedMax ) < 1e-4f ) {
		flags.push_back( "relative" );
	}
	if ( !flags.empty() ) {
		out << "\t\tflags: ";
		for ( size_t f = 0; f < flags.size(); ++f ) {
			if ( f > 0 ) out << ", ";
			out << flags[f];
		}
		out << "\n";
	}

	std::vector<std::string> spawnFlags;
	if ( p.inwardSphere > 0.05f ) spawnFlags.push_back( "org_on_sphere" );
	if ( isTraceImpact ) {
		spawnFlags.push_back( "org2_from_trace" );
		spawnFlags.push_back( "trace_impact_fx" );
	}
	if ( p.velIsAbsolute ) spawnFlags.push_back( "vel_absolute" );
	if ( !spawnFlags.empty() ) {
		out << "\t\tspawn_flags: ";
		for ( size_t f = 0; f < spawnFlags.size(); ++f ) {
			if ( f > 0 ) out << ", ";
			out << spawnFlags[f];
		}
		out << "\n";
	}

	std::string primaryMat;
	if ( !p.assets.empty() ) {
		std::vector<std::string> models;
		std::vector<std::string> mats;
		for ( const std::string &a : p.assets ) {
			const std::string low = LowerAscii( a );
			if ( low.size() > 4 && ( low.compare( low.size() - 4, 4, ".tik" ) == 0 ||
									 low.compare( low.size() - 4, 4, ".dfo" ) == 0 ) ) {
				models.push_back( a );
			} else {
				mats.push_back( a );
			}
		}
		if ( !models.empty() ) {
			out << "\t\tmodels: ";
			for ( size_t k = 0; k < models.size(); ++k ) {
				if ( k > 0 ) out << ", ";
				out << models[k];
			}
			out << "\n";
		}
		if ( !mats.empty() ) {
			primaryMat = mats[0];
			out << "\t\tmaterials: ";
			for ( size_t k = 0; k < mats.size(); ++k ) {
				if ( k > 0 ) out << ", ";
				out << mats[k];
			}
			out << "\n";
		} else if ( emitType == "decal" && !p.decalShader.empty() ) {
			primaryMat = p.decalShader;
			out << "\t\tmaterials: " << p.decalShader << "\n";
		}
	} else if ( emitType == "decal" && !p.decalShader.empty() ) {
		primaryMat = p.decalShader;
		out << "\t\tmaterials: " << p.decalShader << "\n";
	} else if ( isBeam ) {
		primaryMat = "phaserbeam01.spr";
		out << "\t\tmaterials: phaserbeam01.spr\n";
	}

	out << "\t}\n";

	// FX-02 multi-layer GPU-instanced companions for bursts, explosions, and weapon impacts.
	const float sparkRgb[3] = {
		p.hasColor ? p.colorMin[0] : 1.0f,
		p.hasColor ? p.colorMin[1] : 0.78f,
		p.hasColor ? p.colorMin[2] : 0.35f
	};
	if ( cat == FxCategory::Explosion && burstPhase && !primaryMat.empty() ) {
		// Core HDR flash
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: particle\n";
		out << "\t\tname: " << SanitizeAsciiToken( metaName ) << "\n";
		out << "\t\tcount: 1\n";
		out << "\t\tlife: 140\n";
		out << "\t\tsize {\n\t\t\tstart: " << FmtFloat( std::max( 10.0f, sMin * 0.9f ) ) << "\n\t\t\tend: " << FmtFloat( std::max( 24.0f, sMax * 1.6f ) ) << "\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\talpha {\n\t\t\tstart: 1\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\temissive: 3.2\n";
		out << "\t\tsoft_distance: -1\n";
		out << "\t\tflags: use_alpha\n";
		out << "\t\tmaterials: " << primaryMat << "\n";
		out << "\t}\n";

		// Shockwave ring
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: oriented_particle\n";
		out << "\t\tname: " << SanitizeAsciiToken( metaName ) << "\n";
		out << "\t\tcount: 1\n";
		out << "\t\tlife: 260\n";
		out << "\t\tangle: (0, 0, 0)\n";
		out << "\t\tsize {\n\t\t\tstart: " << FmtFloat( std::max( 8.0f, sMin * 0.5f ) ) << "\n\t\t\tend: " << FmtFloat( std::max( 48.0f, sMax * 2.5f ) ) << "\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\talpha {\n\t\t\tstart: 0.75\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\temissive: 2\n";
		out << "\t\tflags: use_alpha\n";
		out << "\t\tmaterials: " << primaryMat << "\n";
		out << "\t}\n";

		// Flying ember velocity streaks
		EmitSparkBurstLayer( out, primIdx, metaName, 8, 12, primaryMat, false, sparkRgb );

		// Inner-glow smoke plume
		const float smokeRgb[3] = { 0.45f, 0.45f, 0.45f };
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: particle\n";
		out << "\t\tname: " << SanitizeAsciiToken( metaName ) << "\n";
		out << "\t\tcount: 4, 6\n";
		out << "\t\tlife: 900, 1400\n";
		out << "\t\tvelocity: (-24, -24, 18), (24, 24, 58)\n";
		out << "\t\tsize {\n\t\t\tstart: " << FmtFloat( std::max( 14.0f, sMin ) ) << "\n\t\t\tend: " << FmtFloat( std::max( 38.0f, sMax * 2.2f ) ) << "\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\talpha {\n\t\t\tstart: 0.65\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\trgb {\n";
		EmitVec3Range( out, "\tstart", smokeRgb, smokeRgb );
		EmitVec3Range( out, "\tend", smokeRgb, smokeRgb );
		out << "\t\t}\n";
		out << "\t\tinner_glow: 1, 0\n";
		out << "\t\tsoft_distance: 28\n";
		out << "\t\tflags: use_alpha\n";
		out << "\t\tmaterials: " << primaryMat << "\n";
		out << "\t}\n";

		if ( !p.hasDlight ) {
			EmitCompanionLightLayer( out, primIdx, "companion_dlight|" + metaName, 220, 192.0f, sparkRgb );
		}
	} else if ( isMovingSpark && burstPhase && !primaryMat.empty() ) {
		// Core HDR flash + point light for spark bursts
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: particle\n";
		out << "\t\tname: " << SanitizeAsciiToken( metaName ) << "\n";
		out << "\t\tcount: 1\n";
		out << "\t\tlife: 110\n";
		out << "\t\tsize {\n\t\t\tstart: " << FmtFloat( std::max( 6.0f, sMin * 1.4f ) ) << "\n\t\t\tend: 2\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\talpha {\n\t\t\tstart: 1\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\temissive: 2.8\n";
		out << "\t\tsoft_distance: -1\n";
		out << "\t\tflags: use_alpha\n";
		out << "\t\tmaterials: " << primaryMat << "\n";
		out << "\t}\n";
		if ( !p.hasDlight ) {
			EmitCompanionLightLayer( out, primIdx, "companion_dlight|" + metaName, 140, 96.0f, sparkRgb );
		}
	} else if ( isTraceImpact && !isMovingSpark && !primaryMat.empty() ) {
		// Weapon trace impact spark streaks alongside impact flash
		EmitSparkBurstLayer( out, primIdx, metaName, 6, 10, primaryMat, true, sparkRgb );
	}

	if ( p.hasDlight ) {
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: light\n";
		out << "\t\tname: companion_dlight|" << SanitizeAsciiToken( metaName ) << "\n";
		out << "\t\tlife: " << lifeMinMs << "\n";
		out << "\t\tsize {\n\t\t\tstart: " << FmtFloat( p.dlightRadius ) << "\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\trgb {\n";
		EmitVec3Range( out, "\tstart", p.dlightColor, p.dlightColor );
		EmitVec3Range( out, "\tend", p.dlightColor, p.dlightColor );
		out << "\t\t}\n";
		out << "\t}\n";
	}

	if ( p.isDecal && emitType != "decal" && !p.decalShader.empty() ) {
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: decal\n";
		out << "\t\tname: companion_decal|" << SanitizeAsciiToken( metaName ) << "\n";
		out << "\t\tcount: 1\n";
		out << "\t\tlife: 10000\n";
		out << "\t\tsize {\n\t\t\tstart: " << FmtFloat( p.decalRadius ) << "\n\t\t\tend: " << FmtFloat( p.decalRadius ) << "\n\t\t}\n";
		out << "\t\tmaterials: " << p.decalShader << "\n";
		out << "\t}\n";
	}
}

std::string CleanFxSoundPath( const std::vector<std::string> &args, size_t startIdx ) {
	size_t idx = startIdx;
	if ( idx + 1 < args.size() && LowerAscii( args[idx] ) == "sound" ) {
		++idx;
	}
	if ( idx >= args.size() ) {
		return {};
	}
	std::string tok = SanitizeAsciiToken( args[idx] );
	const std::string low = LowerAscii( tok );
	if ( low.rfind( "loopsound", 0 ) == 0 && tok.size() > 9 &&
		 ( tok.find( '/' ) != std::string::npos || tok.find( '\\' ) != std::string::npos ) ) {
		tok.erase( 0, 9 );
		while ( !tok.empty() && ( tok.front() == '/' || tok.front() == '\\' ) ) {
			tok.erase( tok.begin() );
		}
		if ( LowerAscii( tok ).rfind( "sound/", 0 ) != 0 && LowerAscii( tok ).rfind( "sound\\", 0 ) != 0 ) {
			tok = "sound/" + tok;
		}
	}
	return tok;
}

std::vector<std::string> ExtractCmdArgs( const dfscript::Node &cmdNode ) {
	std::vector<std::string> args;
	args.reserve( cmdNode.items.size() );
	for ( const dfscript::Item &it : cmdNode.items ) {
		args.push_back( UnescapeDfscriptArg( it.text ) );
	}
	return args;
}

bool ValidateDffxText( const std::string &text, const std::string &path, std::string &err ) {
	dffx::EffectDesc fx;
	return dffx::ParseEffectDfscript( text, path, dffx::ParseCallbacks{}, fx, err );
}

bool IsStandAloneFxModel( std::string_view relPath ) {
	const std::string low = LowerAscii( relPath );
	return low.find( "/fx/" ) != std::string::npos ||
		   low.rfind( "fx/", 0 ) == 0 ||
		   low.find( "/fx_" ) != std::string::npos ||
		   low.rfind( "fx_", 0 ) == 0 ||
		   low.find( "/efx/" ) != std::string::npos;
}

} // namespace

bool ConvertModelDfscriptToDffx(
	std::string_view dfscriptText,
	std::string_view modelRelPath,
	std::vector<TikiFxFileOutput> &outFiles,
	std::string &outError )
{
	outFiles.clear();
	outError.clear();

	dfscript::File doc;
	if ( !dfscript::Parse( dfscriptText.data(), dfscriptText.size(), std::string( modelRelPath ), doc, outError ) ) {
		return false;
	}

	const dfscript::Node *modelSec = nullptr;
	for ( const dfscript::Node &sec : doc.sections ) {
		if ( LowerAscii( sec.name ) == "model" ) {
			modelSec = &sec;
			break;
		}
	}
	if ( !modelSec ) {
		return true;
	}

	std::string modelStem = LowerAscii( modelRelPath );
	if ( modelStem.size() > 9 && modelStem.compare( modelStem.size() - 9, 9, ".dfscript" ) == 0 ) {
		modelStem.resize( modelStem.size() - 9 );
	}
	if ( modelStem.rfind( "model/", 0 ) != 0 ) {
		modelStem = "model/" + modelStem;
	}

	// 1. init_client -> <modelStem>/init.dffx
	if ( const dfscript::Node *initClient = modelSec->Kid( "init_client" ) ) {
		std::ostringstream out;
		out << "@version 1\n@kind data\n\neffect {\n";
		int primIdx = 0;

		for ( const dfscript::Node &cmd : initClient->kids ) {
			if ( cmd.bBlock ) continue;
			const std::vector<std::string> args = ExtractCmdArgs( cmd );
			if ( args.empty() ) continue;
			const std::string verb = LowerAscii( args[0] );

			if ( verb == "tagbeamemitter" && args.size() >= 3 ) {
				std::string endTag;
				size_t blockStart = 3;
				if ( args.size() >= 4 && LowerAscii( args[3] ).rfind( "tag_", 0 ) == 0 ) {
					endTag = args[3];
					blockStart = 4;
				}
				const TikiFxParams p = ParseTikiFxParams( args, blockStart );
				std::string meta = "init|" + verb + "|" + args[1] + "|" + args[2] + "|" + endTag;
				if ( p.startOff ) meta += "|startoff";
				const std::string type = ( p.numSegments > 1 || p.maxOffset > 1e-4f ) ? "electricity" : "line";
				EmitTikiPrimitive( out, primIdx, meta, type, p, true, true, false );
			} else if ( verb == "originbeamemitter" && args.size() >= 2 ) {
				const TikiFxParams p = ParseTikiFxParams( args, 2 );
				std::string meta = "init|" + verb + "||" + args[1] + "|";
				if ( p.startOff ) meta += "|startoff";
				const std::string type = ( p.numSegments > 1 || p.maxOffset > 1e-4f ) ? "electricity" : "line";
				EmitTikiPrimitive( out, primIdx, meta, type, p, true, true, false );
			} else if ( verb == "tagemitter" && args.size() >= 3 ) {
				const TikiFxParams p = ParseTikiFxParams( args, 3 );
				std::string meta = "init|" + verb + "|" + args[1] + "|" + args[2] + "|";
				if ( p.startOff ) meta += "|startoff";
				EmitTikiPrimitive( out, primIdx, meta, "emitter", p, true, false, false );
			} else if ( verb == "originemitter" && args.size() >= 2 ) {
				const TikiFxParams p = ParseTikiFxParams( args, 2 );
				std::string meta = "init|" + verb + "||" + args[1] + "|";
				if ( p.startOff ) meta += "|startoff";
				EmitTikiPrimitive( out, primIdx, meta, "emitter", p, true, false, false );
			} else if ( verb == "loopsound" && args.size() >= 2 ) {
				const std::string snd = CleanFxSoundPath( args, 1 );
				if ( !snd.empty() ) {
					out << "\tprim_" << primIdx++ << " {\n";
					out << "\t\ttype: sound\n";
					out << "\t\tname: init|loopsound|" << snd << "\n";
					out << "\t\tsounds: " << snd << "\n";
					out << "\t}\n";
				}
			} else if ( verb == "sound" && args.size() >= 2 ) {
				const std::string snd = CleanFxSoundPath( args, 1 );
				if ( !snd.empty() ) {
					out << "\tprim_" << primIdx++ << " {\n";
					out << "\t\ttype: sound\n";
					out << "\t\tname: init|sound|" << snd << "\n";
					out << "\t\tsounds: " << snd << "\n";
					out << "\t}\n";
				}
			}
		}

		out << "}\n";
		if ( primIdx > 0 ) {
			const std::string rel = modelStem + "/init.dffx";
			std::string text = out.str();
			if ( !ValidateDffxText( text, rel, outError ) ) {
				return false;
			}
			outFiles.push_back( TikiFxFileOutput{ rel, std::move( text ) } );
		}
	}

	// 2. animations -> <modelStem>/<anim_alias>.dffx
	if ( const dfscript::Node *anims = modelSec->Kid( "animations" ) ) {
		std::unordered_set<std::string> usedNames;
		for ( const dfscript::Node &animNode : anims->kids ) {
			if ( !animNode.bBlock ) continue;
			const dfscript::Node *clientNode = animNode.Kid( "client" );
			if ( !clientNode || clientNode->kids.empty() ) continue;

			std::string animAlias = animNode.name;
			if ( const dfscript::Node *al = animNode.Kid( "alias" ) ) {
				if ( !al->items.empty() && !al->items[0].text.empty() ) {
					animAlias = al->items[0].text;
				}
			}
			animAlias = SanitizeIdent( animAlias );
			if ( !usedNames.insert( animAlias ).second ) {
				animAlias += "_" + SanitizeIdent( animNode.name );
			}

			std::ostringstream out;
			out << "@version 1\n@kind data\n\neffect {\n";
			int primIdx = 0;

			for ( const dfscript::Node &cmd : clientNode->kids ) {
				if ( cmd.bBlock ) continue;
				const std::vector<std::string> args = ExtractCmdArgs( cmd );
				if ( args.size() < 2 ) continue;

				const std::string frameSpec = SanitizeAsciiToken( LowerAscii( args[0] ) );
				const std::string verb = LowerAscii( args[1] );

				if ( ( verb == "tagspawn" || verb == "sfx" ) && args.size() >= 3 ) {
					const TikiFxParams p = ParseTikiFxParams( args, 3 );
					const std::string meta = frameSpec + "|tagspawn|" + args[2];
					const std::string pType = ( p.isDecal && p.assets.empty() ) ? "decal" : ( p.align ? "oriented_particle" : "particle" );
					EmitTikiPrimitive( out, primIdx, meta, pType, p, false, false, false, modelStem );
				} else if ( verb == "originspawn" || verb == "spawn" ) {
					const TikiFxParams p = ParseTikiFxParams( args, 2 );
					const std::string meta = frameSpec + "|originspawn|";
					const std::string pType = ( p.isDecal && p.assets.empty() ) ? "decal" : ( p.align ? "oriented_particle" : "particle" );
					EmitTikiPrimitive( out, primIdx, meta, pType, p, false, false, false, modelStem );
				} else if ( verb == "tagbeamspawn" && args.size() >= 3 ) {
					const TikiFxParams p = ParseTikiFxParams( args, 3 );
					const std::string meta = frameSpec + "|tagbeamspawn|" + args[2];
					const std::string pType = ( p.numSegments > 1 || p.maxOffset > 1e-4f ) ? "electricity" : "line";
					EmitTikiPrimitive( out, primIdx, meta, pType, p, false, true, false, modelStem );
				} else if ( verb == "originbeamspawn" ) {
					const TikiFxParams p = ParseTikiFxParams( args, 2 );
					const std::string meta = frameSpec + "|originbeamspawn|";
					const std::string pType = ( p.numSegments > 1 || p.maxOffset > 1e-4f ) ? "electricity" : "line";
					EmitTikiPrimitive( out, primIdx, meta, pType, p, false, true, false, modelStem );
				} else if ( verb == "tagtraceimpactspawn" && args.size() >= 3 ) {
					const TikiFxParams p = ParseTikiFxParams( args, 3 );
					const std::string meta = frameSpec + "|tagtraceimpactspawn|" + args[2];
					const std::string pType = p.align ? "oriented_particle" : "particle";
					EmitTikiPrimitive( out, primIdx, meta, pType, p, false, false, true, modelStem );
				} else if ( verb == "tagdlight" && args.size() >= 7 ) {
					TikiFxParams p;
					TryParseFloat( args[3], p.colorMin[0] );
					TryParseFloat( args[4], p.colorMin[1] );
					TryParseFloat( args[5], p.colorMin[2] );
					for ( int c = 0; c < 3; ++c ) p.colorMax[c] = p.colorMin[c] = std::clamp( p.colorMin[c], 0.0f, 1.0f );
					p.hasColor = true;
					float rad = 128.0f;
					TryParseFloat( args[6], rad );
					p.scaleMin = p.scaleMax = std::clamp( rad, 16.0f, 768.0f );
					float lifeSec = 0.08f;
					if ( args.size() >= 8 ) TryParseFloat( args[7], lifeSec );
					p.lifeMin = p.lifeMax = std::clamp( lifeSec, 0.04f, 2.0f );
					const std::string meta = frameSpec + "|tagdlight|" + args[2];
					EmitTikiPrimitive( out, primIdx, meta, "light", p, false, false, false );
				} else if ( verb == "dlight" && args.size() >= 6 ) {
					TikiFxParams p;
					TryParseFloat( args[2], p.colorMin[0] );
					TryParseFloat( args[3], p.colorMin[1] );
					TryParseFloat( args[4], p.colorMin[2] );
					for ( int c = 0; c < 3; ++c ) p.colorMax[c] = p.colorMin[c] = std::clamp( p.colorMin[c], 0.0f, 1.0f );
					p.hasColor = true;
					float rad = 128.0f;
					TryParseFloat( args[5], rad );
					p.scaleMin = p.scaleMax = std::clamp( rad, 16.0f, 768.0f );
					float lifeSec = 0.08f;
					if ( args.size() >= 7 ) TryParseFloat( args[6], lifeSec );
					p.lifeMin = p.lifeMax = std::clamp( lifeSec, 0.04f, 2.0f );
					const std::string meta = frameSpec + "|dlight|";
					EmitTikiPrimitive( out, primIdx, meta, "light", p, false, false, false );
				} else if ( verb == "sound" && args.size() >= 3 ) {
					const std::string snd = CleanFxSoundPath( args, 2 );
					if ( !snd.empty() ) {
						out << "\tprim_" << primIdx++ << " {\n";
						out << "\t\ttype: sound\n";
						out << "\t\tname: " << frameSpec << "|sound|" << snd << "\n";
						out << "\t\tsounds: " << snd << "\n";
						out << "\t}\n";
					}
				} else if ( verb == "loopsound" && args.size() >= 3 ) {
					const std::string snd = CleanFxSoundPath( args, 2 );
					if ( !snd.empty() ) {
						out << "\tprim_" << primIdx++ << " {\n";
						out << "\t\ttype: sound\n";
						out << "\t\tname: " << frameSpec << "|loopsound|" << snd << "\n";
						out << "\t\tsounds: " << snd << "\n";
						out << "\t}\n";
					}
				} else if ( verb == "stoploopsound" ) {
					out << "\tprim_" << primIdx++ << " {\n";
					out << "\t\ttype: emitter\n";
					out << "\t\tname: " << frameSpec << "|stoploopsound|\n";
					out << "\t}\n";
				} else if ( ( verb == "emitteron" || verb == "emitteroff" ) && args.size() >= 3 ) {
					out << "\tprim_" << primIdx++ << " {\n";
					out << "\t\ttype: emitter\n";
					out << "\t\tname: " << frameSpec << "|" << verb << "|" << SanitizeAsciiToken( args[2] ) << "\n";
					out << "\t}\n";
				} else if ( verb == "footstepsound" || verb == "footstep" ) {
					out << "\tprim_" << primIdx++ << " {\n";
					out << "\t\ttype: sound\n";
					out << "\t\tname: " << frameSpec << "|footstepsound|snd_step_metal\n";
					out << "\t\tsounds: snd_step_metal\n";
					out << "\t}\n";
				} else if ( verb.find( '/' ) != std::string::npos || verb.rfind( "snd_", 0 ) == 0 ) {
					// Direct sound path or alias without explicit "sound" verb (e.g. alien-type1a-lurker).
					const std::string snd = CleanFxSoundPath( args, 1 );
					if ( !snd.empty() ) {
						out << "\tprim_" << primIdx++ << " {\n";
						out << "\t\ttype: sound\n";
						out << "\t\tname: " << frameSpec << "|sound|" << snd << "\n";
						out << "\t\tsounds: " << snd << "\n";
						out << "\t}\n";
					}
				}
			}

			out << "}\n";
			if ( primIdx > 0 ) {
				const std::string rel = modelStem + "/" + animAlias + ".dffx";
				std::string text = out.str();
				if ( !ValidateDffxText( text, rel, outError ) ) {
					return false;
				}
				outFiles.push_back( TikiFxFileOutput{ rel, text } );

				// Also provide a top-level fx alias for standalone FX models (e.g. effect/fx-explosion.dffx).
				if ( IsStandAloneFxModel( modelRelPath ) && ( animAlias == "idle" || usedNames.size() == 1 ) ) {
					const std::string baseName = std::filesystem::path( modelStem ).filename().string();
					const std::string aliasRel = baseName + ".dffx";
					outFiles.push_back( TikiFxFileOutput{ aliasRel, std::move( text ) } );
				}
			}
		}
	}

	return true;
}

bool ConvertDfmFxToDffx(
	std::string_view dfmText,
	std::string_view dfmName,
	std::string &outDffxText,
	std::string &outError )
{
	outDffxText.clear();
	outError.clear();

	dfscript::File doc;
	if ( !dfscript::Parse( dfmText.data(), dfmText.size(), std::string( dfmName ), doc, outError ) ) {
		return false;
	}
	if ( doc.kind != dfscript::Kind::Dfm ) {
		outError = std::string( dfmName ) + ": expected @kind dfm";
		return false;
	}

	std::string cleanName = SanitizeAsciiToken( dfmName );
	if ( cleanName.size() > 4 && LowerAscii( cleanName ).compare( cleanName.size() - 4, 4, ".dfm" ) == 0 ) {
		cleanName.resize( cleanName.size() - 4 );
	}
	const std::string lowName = LowerAscii( cleanName );

	const bool isAdditive = ( dfmText.find( "sort: additive" ) != std::string_view::npos ) ||
							( dfmText.find( "blend: one one" ) != std::string_view::npos );
	const bool isBeam = lowName.find( "beam" ) != std::string::npos;
	const bool isHitOrSpark = ContainsToken( lowName, { "spark", "hit", "flash", "arc", "short" } ) && !isBeam;
	const bool isSmoke = ContainsToken( lowName, { "smokepuff", "smoke", "puff" } ) &&
						 !ContainsToken( lowName, { "explo", "detonat", "blast" } );
	const bool isExplosion = !isHitOrSpark && !isBeam &&
							 ContainsToken( lowName, { "explosion", "detonat", "blast", "quantum", "photon", "scav", "imod", "surface", "electrical" } );

	std::ostringstream out;
	out << "@version 1\n@kind data\n\n";
	out << "# FX-02: upgraded DFM effect\n";
	out << "effect {\n";
	int primIdx = 0;

	if ( isExplosion ) {
		const bool isElectric = ContainsToken( lowName, { "electrical", "quantum", "imod" } );
		const float coreRgb[3] = { isElectric ? 0.55f : 1.0f, isElectric ? 0.85f : 0.72f, isElectric ? 1.0f : 0.30f };
		const float smokeRgb[3] = { 0.45f, 0.45f, 0.45f };

		// 1. Core HDR flash
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: particle\n";
		out << "\t\tname: " << cleanName << "_core\n";
		out << "\t\tcount: 1\n";
		out << "\t\tlife: 160\n";
		out << "\t\tsize {\n\t\t\tstart: 16\n\t\t\tend: 36\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\talpha {\n\t\t\tstart: 1\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\temissive: 3.2\n";
		out << "\t\tsoft_distance: -1\n";
		out << "\t\tflags: use_alpha\n";
		out << "\t\tmaterials: " << cleanName << "\n";
		out << "\t}\n";

		// 2. Blackbody fireball cloud
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: particle\n";
		out << "\t\tname: " << cleanName << "_fireball\n";
		out << "\t\tcount: 4, 6\n";
		out << "\t\tlife: 480\n";
		out << "\t\tvelocity: (-45, -45, 10), (45, 45, 75)\n";
		out << "\t\tsize {\n\t\t\tstart: 20\n\t\t\tend: 52\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\talpha {\n\t\t\tstart: 1\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\terosion: 0.05, 0.9\n";
		out << "\t\tdistortion: 0.03\n";
		out << "\t\temissive: 2.5\n";
		out << "\t\tblackbody: 0.9\n";
		out << "\t\tsoft_distance: 24\n";
		out << "\t\tflags: use_alpha\n";
		out << "\t\tmaterials: " << cleanName << "\n";
		out << "\t}\n";

		// 3. Expanding shockwave ring
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: oriented_particle\n";
		out << "\t\tname: " << cleanName << "_shockwave\n";
		out << "\t\tcount: 1\n";
		out << "\t\tlife: 280\n";
		out << "\t\tangle: (0, 0, 0)\n";
		out << "\t\tsize {\n\t\t\tstart: 10\n\t\t\tend: 72\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\talpha {\n\t\t\tstart: 0.8\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\temissive: 2\n";
		out << "\t\tflags: use_alpha\n";
		out << "\t\tmaterials: " << cleanName << "\n";
		out << "\t}\n";

		// 4. Flying physics-bouncing velocity-streak sparks
		EmitSparkBurstLayer( out, primIdx, cleanName + "_sparks", 10, 16, cleanName, false, coreRgb );

		// 5. Inner-glow smoke plume
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: particle\n";
		out << "\t\tname: " << cleanName << "_smoke\n";
		out << "\t\tcount: 4, 6\n";
		out << "\t\tlife: 950, 1400\n";
		out << "\t\tvelocity: (-25, -25, 24), (25, 25, 65)\n";
		out << "\t\tsize {\n\t\t\tstart: 22\n\t\t\tend: 58\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\talpha {\n\t\t\tstart: 0.65\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\trgb {\n";
		EmitVec3Range( out, "\tstart", smokeRgb, smokeRgb );
		EmitVec3Range( out, "\tend", smokeRgb, smokeRgb );
		out << "\t\t}\n";
		out << "\t\tinner_glow: 1, 0\n";
		out << "\t\tsoft_distance: 28\n";
		out << "\t\tflags: use_alpha\n";
		out << "\t\tmaterials: " << cleanName << "\n";
		out << "\t}\n";

		// 6. Dynamic point light flash
		EmitCompanionLightLayer( out, primIdx, cleanName + "_light", 240, 220.0f, coreRgb );
	} else if ( isHitOrSpark ) {
		const bool isCool = ContainsToken( lowName, { "quantum", "elec", "arc", "blue" } );
		const float coreRgb[3] = { isCool ? 0.55f : 1.0f, isCool ? 0.85f : 0.82f, isCool ? 1.0f : 0.45f };

		// 1. Core HDR flash
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: particle\n";
		out << "\t\tname: " << cleanName << "_core\n";
		out << "\t\tcount: 1\n";
		out << "\t\tlife: 140\n";
		out << "\t\tsize {\n\t\t\tstart: 12\n\t\t\tend: 24\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\talpha {\n\t\t\tstart: 1\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\temissive: 2.8\n";
		out << "\t\tsoft_distance: -1\n";
		out << "\t\tflags: use_alpha\n";
		out << "\t\tmaterials: " << cleanName << "\n";
		out << "\t}\n";

		// 2. Velocity-streak sparks
		EmitSparkBurstLayer( out, primIdx, cleanName + "_sparks", 8, 14, cleanName, false, coreRgb );

		// 3. Faint inner-glow smoke wisp
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: particle\n";
		out << "\t\tname: " << cleanName << "_wisp\n";
		out << "\t\tcount: 2\n";
		out << "\t\tlife: 600\n";
		out << "\t\tvelocity: (-12, -12, 15), (12, 12, 40)\n";
		out << "\t\tsize {\n\t\t\tstart: 10\n\t\t\tend: 26\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\talpha {\n\t\t\tstart: 0.35\n\t\t\tend: 0\n\t\t\tflags: linear\n\t\t}\n";
		out << "\t\tinner_glow: 0.45, 0\n";
		out << "\t\tsoft_distance: 20\n";
		out << "\t\tflags: use_alpha\n";
		out << "\t\tmaterials: " << cleanName << "\n";
		out << "\t}\n";

		// 4. Short-lived dynamic light
		EmitCompanionLightLayer( out, primIdx, cleanName + "_light", 150, 128.0f, coreRgb );
	} else {
		out << "\tprim_" << primIdx++ << " {\n";
		out << "\t\ttype: " << ( isBeam ? "line" : "particle" ) << "\n";
		out << "\t\tname: " << cleanName << "\n";
		out << "\t\tcount: " << ( isSmoke ? "3, 5" : "1" ) << "\n";
		out << "\t\tlife: " << ( isSmoke ? 750 : 600 ) << "\n";
		out << "\t\tsize {\n";
		out << "\t\t\tstart: " << FmtFloat( isSmoke ? 12.0f : 10.0f ) << "\n";
		out << "\t\t\tend: " << FmtFloat( isSmoke ? 28.0f : 18.0f ) << "\n";
		out << "\t\t\tflags: linear\n";
		out << "\t\t}\n";
		out << "\t\talpha {\n";
		out << "\t\t\tstart: " << ( isSmoke ? "0.6" : "1" ) << "\n";
		out << "\t\t\tend: 0\n";
		out << "\t\t\tflags: linear\n";
		out << "\t\t}\n";
		if ( isSmoke ) {
			out << "\t\tinner_glow: 0.35, 0\n";
			out << "\t\tsoft_distance: 24\n";
		} else if ( isBeam ) {
			out << "\t\temissive: 2.2\n";
		}
		if ( !isAdditive || isSmoke ) {
			out << "\t\tflags: use_alpha\n";
		}
		out << "\t\tmaterials: " << cleanName << "\n";
		out << "\t}\n";
	}
	out << "}\n";

	outDffxText = out.str();
	return ValidateDffxText( outDffxText, cleanName + ".dffx", outError );
}

namespace {

bool ReadWholeFile( const std::filesystem::path &p, std::string &out ) {
	FILE *f = std::fopen( p.string().c_str(), "rb" );
	if ( !f ) return false;
	char buf[32768];
	size_t n = 0;
	out.clear();
	while ( ( n = std::fread( buf, 1, sizeof( buf ), f ) ) > 0 ) {
		out.append( buf, n );
	}
	std::fclose( f );
	return true;
}

bool WriteWholeFile( const std::filesystem::path &p, const std::string &text ) {
	std::error_code ec;
	if ( p.has_parent_path() ) {
		std::filesystem::create_directories( p.parent_path(), ec );
	}
	FILE *f = std::fopen( p.string().c_str(), "wb" );
	if ( !f ) return false;
	const bool ok = text.empty() || std::fwrite( text.data(), 1, text.size(), f ) == text.size();
	return std::fclose( f ) == 0 && ok;
}

bool IsEf1FxDfm( const std::string &relLow ) {
	static const char *const kFxTokens[] = {
		"explosion", "flash", "smokepuff", "teleport", "beameffect",
		"quantumhit", "waterbubble", "wake", "fixiteffect", "shieldshell", "borgshield"
	};
	for ( const char *tok : kFxTokens ) {
		if ( relLow.find( tok ) != std::string::npos ) {
			return true;
		}
	}
	return false;
}

} // namespace

bool ConvertDataDirectoryToDffx(
	std::string_view inDataDir,
	std::string_view outEffectDir,
	bool dryRun,
	TikiFxConvertStats &outStats,
	std::string &outError )
{
	namespace fs = std::filesystem;
	outStats = TikiFxConvertStats{};
	outError.clear();

	const fs::path dataRoot( inDataDir );
	const fs::path outRoot = outEffectDir.empty() ? ( dataRoot / "effect" ) : fs::path( outEffectDir );
	std::error_code ec;
	if ( !fs::is_directory( dataRoot, ec ) ) {
		outError = "input directory not found: " + dataRoot.string();
		return false;
	}

	// 1. Convert all model/**/*.dfscript files with client FX.
	const fs::path modelRoot = dataRoot / "model";
	if ( fs::is_directory( modelRoot, ec ) ) {
		std::vector<fs::path> modelFiles;
		for ( const auto &entry : fs::recursive_directory_iterator( modelRoot, ec ) ) {
			if ( !entry.is_regular_file() ) continue;
			if ( LowerAscii( entry.path().extension().string() ) == ".dfscript" ) {
				modelFiles.push_back( entry.path() );
			}
		}
		std::sort( modelFiles.begin(), modelFiles.end() );

		for ( const fs::path &src : modelFiles ) {
			++outStats.modelFilesScanned;
			std::string text;
			if ( !ReadWholeFile( src, text ) ) continue;
			const fs::path relFromData = fs::relative( src, dataRoot, ec );
			std::vector<TikiFxFileOutput> outputs;
			std::string err;
			if ( !ConvertModelDfscriptToDffx( text, relFromData.generic_string(), outputs, err ) ) {
				++outStats.validateFailed;
				if ( outError.empty() ) outError = err;
				continue;
			}
			if ( outputs.empty() ) continue;
			++outStats.modelFilesWithFx;
			for ( const auto &item : outputs ) {
				const bool isAlias = ( item.relPath.find( '/' ) == std::string::npos );
				if ( !dryRun ) {
					if ( !WriteWholeFile( outRoot / item.relPath, item.dffxText ) ) {
						outError = "failed to write " + ( outRoot / item.relPath ).string();
						return false;
					}
				}
				if ( isAlias ) {
					++outStats.dffxAliasesWritten;
				} else {
					++outStats.dffxWritten;
				}
				// Count prim_ occurrences
				size_t pos = 0;
				while ( ( pos = item.dffxText.find( "\tprim_", pos ) ) != std::string::npos ) {
					++outStats.primitivesEmitted;
					pos += 6;
				}
			}
		}
	}

	// 2. Convert standalone FX .dfm shaders (EF1 explosions/teleports/puffs/beams).
	std::vector<fs::path> dfmFiles;
	for ( const auto &entry : fs::directory_iterator( dataRoot, ec ) ) {
		if ( !entry.is_regular_file() ) continue;
		if ( LowerAscii( entry.path().extension().string() ) == ".dfm" ) {
			dfmFiles.push_back( entry.path() );
		}
	}
	const fs::path powerupDir = dataRoot / "powerup";
	if ( fs::is_directory( powerupDir, ec ) ) {
		for ( const auto &entry : fs::directory_iterator( powerupDir, ec ) ) {
			if ( entry.is_regular_file() && LowerAscii( entry.path().extension().string() ) == ".dfm" ) {
				dfmFiles.push_back( entry.path() );
			}
		}
	}
	std::sort( dfmFiles.begin(), dfmFiles.end() );

	for ( const fs::path &src : dfmFiles ) {
		const fs::path relFromData = fs::relative( src, dataRoot, ec );
		const std::string relLow = LowerAscii( relFromData.generic_string() );
		if ( !IsEf1FxDfm( relLow ) ) continue;
		++outStats.dfmFilesScanned;
		std::string text;
		if ( !ReadWholeFile( src, text ) ) continue;
		std::string dffxText, err;
		if ( !ConvertDfmFxToDffx( text, relLow, dffxText, err ) ) {
			++outStats.validateFailed;
			if ( outError.empty() ) outError = err;
			continue;
		}
		fs::path relOut = relLow;
		relOut.replace_extension( ".dffx" );
		if ( !dryRun ) {
			if ( !WriteWholeFile( outRoot / relOut, dffxText ) ) {
				outError = "failed to write " + ( outRoot / relOut ).string();
				return false;
			}
		}
		++outStats.dffxWritten;
		++outStats.primitivesEmitted;
	}

	// 3. Convert any legacy .efx under scripts/ or effects/ if present.
	for ( const char *sub : { "scripts", "effects" } ) {
		const fs::path subDir = dataRoot / sub;
		if ( !fs::is_directory( subDir, ec ) ) continue;
		for ( const auto &entry : fs::recursive_directory_iterator( subDir, ec ) ) {
			if ( !entry.is_regular_file() ) continue;
			if ( LowerAscii( entry.path().extension().string() ) != ".efx" ) continue;
			std::string text;
			if ( !ReadWholeFile( entry.path(), text ) ) continue;
			std::string dfText, err;
			if ( !ConvertEfxToDfscript( text, entry.path().filename().string(), dfText, err ) ) {
				++outStats.validateFailed;
				if ( outError.empty() ) outError = err;
				continue;
			}
			if ( !ValidateDffxText( dfText, entry.path().filename().string(), err ) ) {
				++outStats.validateFailed;
				if ( outError.empty() ) outError = err;
				continue;
			}
			fs::path relOut = fs::relative( entry.path(), subDir, ec );
			relOut.replace_extension( ".dffx" );
			if ( !dryRun ) {
				if ( !WriteWholeFile( outRoot / relOut, dfText ) ) {
					outError = "failed to write " + ( outRoot / relOut ).string();
					return false;
				}
			}
			++outStats.dffxWritten;
		}
	}

	return outStats.validateFailed == 0;
}

} // namespace df3migrate
