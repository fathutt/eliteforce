/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/bake/df3_adapter.h"
#include "src/asset/dfm.h"
#include "src/asset/dfo.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <unordered_map>

#include "src/core/surfaceflags.h"

// Standalone PNG/TGA albedo reader (MIT/PD stb_image, zero engine deps).
#define STBI_NO_STDIO
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#define STB_IMAGE_IMPLEMENTATION
#include "src/render/vulkan/utils/stb_image.h"

namespace df3::bake {

namespace {

constexpr uint32_t kSurfSky = SURF_SKY;
constexpr uint32_t kSurfNodraw = SURF_NODRAW;
constexpr float kPi = 3.14159265358979323846f;

std::string ToLower( std::string s )
{
	for ( char &c : s )
		c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
	return s;
}

float SrgbToLinear( float c )
{
	c = std::clamp( c, 0.0f, 1.0f );
	return ( c <= 0.04045f ) ? ( c / 12.92f ) : std::pow( ( c + 0.055f ) / 1.055f, 2.4f );
}

bool ReadTextFile( const std::filesystem::path &p, std::string &out )
{
	std::ifstream f( p, std::ios::binary );
	if ( !f )
		return false;
	std::ostringstream ss;
	ss << f.rdbuf();
	out = ss.str();
	return true;
}

bool ReadBinaryFile( const std::filesystem::path &p, std::vector<uint8_t> &out )
{
	std::ifstream f( p, std::ios::binary | std::ios::ate );
	if ( !f )
		return false;
	const auto sz = f.tellg();
	if ( sz <= 0 || sz > 64 * 1024 * 1024 )
		return false;
	f.seekg( 0 );
	out.resize( static_cast<size_t>( sz ) );
	return static_cast<bool>( f.read( reinterpret_cast<char *>( out.data() ), sz ) );
}

bool ComputeImageMeanLinearRgb( const std::filesystem::path &path, float outRgb[3] )
{
	std::vector<uint8_t> bytes;
	if ( !ReadBinaryFile( path, bytes ) )
		return false;
	int w = 0, h = 0, ch = 0;
	unsigned char *px = stbi_load_from_memory( bytes.data(), static_cast<int>( bytes.size() ), &w, &h, &ch, 3 );
	if ( !px || w <= 0 || h <= 0 )
	{
		if ( px )
			stbi_image_free( px );
		return false;
	}

	double sr = 0.0, sg = 0.0, sb = 0.0;
	const size_t total = static_cast<size_t>( w ) * static_cast<size_t>( h );
	const size_t step = ( total > 16384u ) ? ( total / 16384u ) : 1u;
	size_t count = 0;
	for ( size_t i = 0; i < total; i += step )
	{
		sr += SrgbToLinear( static_cast<float>( px[i * 3u + 0u] ) * ( 1.0f / 255.0f ) );
		sg += SrgbToLinear( static_cast<float>( px[i * 3u + 1u] ) * ( 1.0f / 255.0f ) );
		sb += SrgbToLinear( static_cast<float>( px[i * 3u + 2u] ) * ( 1.0f / 255.0f ) );
		++count;
	}
	stbi_image_free( px );
	if ( count == 0 )
		return false;
	outRgb[0] = static_cast<float>( sr / static_cast<double>( count ) );
	outRgb[1] = static_cast<float>( sg / static_cast<double>( count ) );
	outRgb[2] = static_cast<float>( sb / static_cast<double>( count ) );
	return true;
}

struct CachedAlphaMask {
	uint32_t w = 0;
	uint32_t h = 0;
	std::vector<uint8_t> alpha;
	bool valid = false;
};

bool LoadImageAlphaMask( const std::filesystem::path &path, CachedAlphaMask &out )
{
	std::vector<uint8_t> bytes;
	if ( !ReadBinaryFile( path, bytes ) )
		return false;
	int w = 0, h = 0, ch = 0;
	unsigned char *px = stbi_load_from_memory( bytes.data(), static_cast<int>( bytes.size() ), &w, &h, &ch, 4 );
	if ( !px || w <= 0 || h <= 0 )
	{
		if ( px )
			stbi_image_free( px );
		return false;
	}
	const size_t total = static_cast<size_t>( w ) * static_cast<size_t>( h );
	out.w = static_cast<uint32_t>( w );
	out.h = static_cast<uint32_t>( h );
	out.alpha.resize( total );
	bool hasTransparency = false;
	for ( size_t i = 0; i < total; ++i )
	{
		const uint8_t a = px[i * 4u + 3u];
		out.alpha[i] = a;
		if ( a < 250u )
			hasTransparency = true;
	}
	stbi_image_free( px );
	if ( !hasTransparency )
	{
		out.alpha.clear();
		out.w = out.h = 0;
		out.valid = false;
		return false;
	}
	out.valid = true;
	return true;
}

struct BakeMat3x4 {
	float m[12] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0 };
};

BakeMat3x4 Mul3x4( const BakeMat3x4 &a, const BakeMat3x4 &b )
{
	BakeMat3x4 r{};
	for ( int row = 0; row < 3; ++row )
	{
		const float a0 = a.m[row * 4 + 0];
		const float a1 = a.m[row * 4 + 1];
		const float a2 = a.m[row * 4 + 2];
		const float a3 = a.m[row * 4 + 3];
		r.m[row * 4 + 0] = a0 * b.m[0] + a1 * b.m[4] + a2 * b.m[8];
		r.m[row * 4 + 1] = a0 * b.m[1] + a1 * b.m[5] + a2 * b.m[9];
		r.m[row * 4 + 2] = a0 * b.m[2] + a1 * b.m[6] + a2 * b.m[10];
		r.m[row * 4 + 3] = a0 * b.m[3] + a1 * b.m[7] + a2 * b.m[11] + a3;
	}
	return r;
}

BakeMat3x4 FromQuatTrans( const float q[4], const float t[3] )
{
	const float x = q[0], y = q[1], z = q[2], w = q[3];
	const float xx = x * x, yy = y * y, zz = z * z;
	const float xy = x * y, xz = x * z, yz = y * z;
	const float wx = w * x, wy = w * y, wz = w * z;
	BakeMat3x4 r{};
	r.m[0] = 1.0f - 2.0f * ( yy + zz );
	r.m[1] = 2.0f * ( xy - wz );
	r.m[2] = 2.0f * ( xz + wy );
	r.m[3] = t[0];
	r.m[4] = 2.0f * ( xy + wz );
	r.m[5] = 1.0f - 2.0f * ( xx + zz );
	r.m[6] = 2.0f * ( yz - wx );
	r.m[7] = t[1];
	r.m[8] = 2.0f * ( xz - wy );
	r.m[9] = 2.0f * ( yz + wx );
	r.m[10] = 1.0f - 2.0f * ( xx + yy );
	r.m[11] = t[2];
	return r;
}

// Matches Quake3 / OpenJK AnglesToAxis + ScaleModelAxis (cg_main.cpp CG_DrawMiscEnts).
BakeMat3x4 EntityWorldMat3x4( const float anglesDeg[3], const float origin[3], const float scale[3] )
{
	const float deg2rad = kPi / 180.0f;
	const float p = anglesDeg[0] * deg2rad;
	const float y = anglesDeg[1] * deg2rad;
	const float r = anglesDeg[2] * deg2rad;
	const float sp = std::sin( p ), cp = std::cos( p );
	const float sy = std::sin( y ), cy = std::cos( y );
	const float sr = std::sin( r ), cr = std::cos( r );

	const float fwd[3] = { cp * cy, cp * sy, -sp };
	const float left[3] = { sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, sr * cp };
	const float up[3] = { cr * sp * cy + sr * sy, cr * sp * sy - sr * cy, cr * cp };

	BakeMat3x4 m{};
	m.m[0] = fwd[0] * scale[0];  m.m[1] = left[0] * scale[1];  m.m[2] = up[0] * scale[2];  m.m[3] = origin[0];
	m.m[4] = fwd[1] * scale[0];  m.m[5] = left[1] * scale[1];  m.m[6] = up[1] * scale[2];  m.m[7] = origin[1];
	m.m[8] = fwd[2] * scale[0];  m.m[9] = left[2] * scale[1];  m.m[10] = up[2] * scale[2]; m.m[11] = origin[2];
	return m;
}

void XformPoint( const BakeMat3x4 &m, const float in[3], float out[3] )
{
	out[0] = m.m[0] * in[0] + m.m[1] * in[1] + m.m[2] * in[2] + m.m[3];
	out[1] = m.m[4] * in[0] + m.m[5] * in[1] + m.m[6] * in[2] + m.m[7];
	out[2] = m.m[8] * in[0] + m.m[9] * in[1] + m.m[10] * in[2] + m.m[11];
}

void XformNormal( const BakeMat3x4 &m, const float in[3], float out[3] )
{
	const float x = m.m[0] * in[0] + m.m[1] * in[1] + m.m[2] * in[2];
	const float y = m.m[4] * in[0] + m.m[5] * in[1] + m.m[6] * in[2];
	const float z = m.m[8] * in[0] + m.m[9] * in[1] + m.m[10] * in[2];
	const float len = std::sqrt( x * x + y * y + z * z );
	if ( len > 1e-6f )
	{
		out[0] = x / len;
		out[1] = y / len;
		out[2] = z / len;
	}
	else
	{
		out[0] = 0.0f;
		out[1] = 0.0f;
		out[2] = 1.0f;
	}
}

std::filesystem::path ResolveDataAsset( const Df3AdapterOptions &opts, const std::string &relPath )
{
	if ( opts.dataDir.empty() || relPath.empty() )
		return {};
	const std::filesystem::path root( opts.dataDir );
	if ( !opts.gameId.empty() )
	{
		const auto p = root / opts.gameId / relPath;
		if ( std::filesystem::exists( p ) )
			return p;
	}
	const auto shared = root / "shared" / relPath;
	if ( std::filesystem::exists( shared ) )
		return shared;
	const auto direct = root / relPath;
	if ( std::filesystem::exists( direct ) )
		return direct;
	return {};
}

// Parse Quake3 entity lump into key->value maps.
struct EntityDict {
	std::unordered_map<std::string, std::string> kv;
	std::string Get( const std::string &k, const std::string &def = "" ) const
	{
		auto it = kv.find( k );
		return ( it != kv.end() ) ? it->second : def;
	}
	bool Has( const std::string &k ) const { return kv.find( k ) != kv.end(); }
};

std::vector<EntityDict> ParseEntities( const std::string &text )
{
	std::vector<EntityDict> out;
	size_t i = 0;
	const size_t n = text.size();

	auto skipWsAndComments = [&]() {
		while ( i < n )
		{
			while ( i < n && std::isspace( static_cast<unsigned char>( text[i] ) ) )
				++i;
			if ( i + 1 < n && text[i] == '/' && text[i + 1] == '/' )
			{
				while ( i < n && text[i] != '\n' )
					++i;
				continue;
			}
			break;
		}
	};

	auto readQuoted = [&]( std::string &dst ) -> bool {
		skipWsAndComments();
		if ( i >= n || text[i] != '"' )
			return false;
		++i;
		dst.clear();
		while ( i < n && text[i] != '"' )
			dst.push_back( text[i++] );
		if ( i < n && text[i] == '"' )
			++i;
		return true;
	};

	while ( i < n )
	{
		skipWsAndComments();
		if ( i >= n )
			break;
		if ( text[i] != '{' )
		{
			++i;
			continue;
		}
		++i;
		EntityDict ent;
		while ( i < n )
		{
			skipWsAndComments();
			if ( i >= n || text[i] == '}' )
			{
				if ( i < n )
					++i;
				break;
			}
			std::string key, val;
			if ( !readQuoted( key ) )
			{
				++i;
				continue;
			}
			if ( !readQuoted( val ) )
				break;
			ent.kv[ToLower( key )] = val;
		}
		if ( !ent.kv.empty() )
			out.push_back( std::move( ent ) );
	}
	return out;
}

bool ParseVec3( const std::string &s, float out[3] )
{
	std::istringstream ss( s );
	return static_cast<bool>( ss >> out[0] >> out[1] >> out[2] );
}

float ParseFloat( const std::string &s, float def )
{
	try
	{
		return std::stof( s );
	}
	catch ( ... )
	{
		return def;
	}
}

int ParseInt( const std::string &s, int def )
{
	try
	{
		return std::stoi( s );
	}
	catch ( ... )
	{
		return def;
	}
}

void SunAnglesToDir( float degrees, float elevation, float outDir[3] )
{
	const float yaw = degrees * ( kPi / 180.0f );
	const float pitch = elevation * ( kPi / 180.0f );
	const float cp = std::cos( pitch );
	outDir[0] = std::cos( yaw ) * cp;
	outDir[1] = std::sin( yaw ) * cp;
	outDir[2] = std::sin( pitch );
}

} // namespace

bool ApplyBakeConfigText( const std::string &text, BakeScene &ioScene, BakeOptions &ioBakeOpts,
						  std::vector<std::string> &warnings, std::string &outError )
{
	outError.clear();
	std::istringstream ss( text );
	std::string line;
	int lineNo = 0;
	while ( std::getline( ss, line ) )
	{
		++lineNo;
		// Strip comments (# or //).
		const size_t hashPos = line.find( '#' );
		const size_t slashPos = line.find( "//" );
		const size_t cut = std::min( hashPos, slashPos );
		if ( cut != std::string::npos )
			line.resize( cut );

		std::istringstream ls( line );
		std::string cmd;
		if ( !( ls >> cmd ) )
			continue;
		cmd = ToLower( cmd );

		if ( cmd == "sun" )
		{
			float dx = 0, dy = 0, dz = 1, r = 1, g = 1, b = 1, inten = 2.0f, angDeg = 1.4f;
			if ( !( ls >> dx >> dy >> dz >> r >> g >> b >> inten ) )
			{
				outError = "bake.cfg:" + std::to_string( lineNo ) + ": sun expects dx dy dz r g b intensity [ang_deg]";
				return false;
			}
			ls >> angDeg;
			const float len = std::sqrt( dx * dx + dy * dy + dz * dz );
			if ( len < 1e-6f )
			{
				outError = "bake.cfg:" + std::to_string( lineNo ) + ": sun direction cannot be zero";
				return false;
			}
			ioScene.sun.enabled = ( inten > 0.0f );
			ioScene.sun.dirToSun[0] = dx / len;
			ioScene.sun.dirToSun[1] = dy / len;
			ioScene.sun.dirToSun[2] = dz / len;
			ioScene.sun.colorLinear[0] = std::max( 0.0f, r );
			ioScene.sun.colorLinear[1] = std::max( 0.0f, g );
			ioScene.sun.colorLinear[2] = std::max( 0.0f, b );
			ioScene.sun.intensity = std::max( 0.0f, inten );
			ioScene.sun.angularRadiusRad = std::clamp( angDeg, 0.0f, 15.0f ) * ( kPi / 180.0f );
		}
		else if ( cmd == "sun_angles" )
		{
			float deg = 45.0f, elev = 45.0f, r = 1, g = 0.95f, b = 0.85f, inten = 2.5f, angDeg = 1.4f;
			if ( !( ls >> deg >> elev >> r >> g >> b >> inten ) )
			{
				outError = "bake.cfg:" + std::to_string( lineNo ) +
						   ": sun_angles expects degrees elevation r g b intensity [ang_deg]";
				return false;
			}
			ls >> angDeg;
			ioScene.sun.enabled = ( inten > 0.0f );
			SunAnglesToDir( deg, elev, ioScene.sun.dirToSun );
			ioScene.sun.colorLinear[0] = std::max( 0.0f, r );
			ioScene.sun.colorLinear[1] = std::max( 0.0f, g );
			ioScene.sun.colorLinear[2] = std::max( 0.0f, b );
			ioScene.sun.intensity = std::max( 0.0f, inten );
			ioScene.sun.angularRadiusRad = std::clamp( angDeg, 0.0f, 15.0f ) * ( kPi / 180.0f );
		}
		else if ( cmd == "sky" )
		{
			float zr = 0.25f, zg = 0.40f, zb = 0.65f, hr = 0.55f, hg = 0.60f, hb = 0.68f, inten = 0.6f;
			if ( !( ls >> zr >> zg >> zb >> hr >> hg >> hb ) )
			{
				outError = "bake.cfg:" + std::to_string( lineNo ) + ": sky expects zr zg zb hr hg hb [intensity]";
				return false;
			}
			ls >> inten;
			ioScene.sky.enabled = ( inten > 0.0f );
			ioScene.sky.zenithLinear[0] = std::max( 0.0f, zr );
			ioScene.sky.zenithLinear[1] = std::max( 0.0f, zg );
			ioScene.sky.zenithLinear[2] = std::max( 0.0f, zb );
			ioScene.sky.horizonLinear[0] = std::max( 0.0f, hr );
			ioScene.sky.horizonLinear[1] = std::max( 0.0f, hg );
			ioScene.sky.horizonLinear[2] = std::max( 0.0f, hb );
			ioScene.sky.intensity = std::max( 0.0f, inten );
		}
		else if ( cmd == "ambient" )
		{
			float r = 0, g = 0, b = 0;
			if ( !( ls >> r >> g >> b ) )
			{
				outError = "bake.cfg:" + std::to_string( lineNo ) + ": ambient expects r g b";
				return false;
			}
			ioScene.ambientLinear[0] = std::max( 0.0f, r );
			ioScene.ambientLinear[1] = std::max( 0.0f, g );
			ioScene.ambientLinear[2] = std::max( 0.0f, b );
		}
		else if ( cmd == "point" )
		{
			BakePointLight L{};
			int style = 0;
			if ( !( ls >> L.pos[0] >> L.pos[1] >> L.pos[2] >> L.colorLinear[0] >> L.colorLinear[1] >> L.colorLinear[2] >>
					L.intensity ) )
			{
				outError = "bake.cfg:" + std::to_string( lineNo ) + ": point expects x y z r g b intensity [style]";
				return false;
			}
			ls >> style;
			L.style = static_cast<uint8_t>( std::clamp( style, 0, 3 ) );
			ioScene.pointLights.push_back( L );
		}
		else if ( cmd == "spot" )
		{
			BakePointLight L{};
			L.isSpot = true;
			float innerDeg = 25.0f, outerDeg = 40.0f;
			int style = 0;
			if ( !( ls >> L.pos[0] >> L.pos[1] >> L.pos[2] >> L.spotDir[0] >> L.spotDir[1] >> L.spotDir[2] >>
					L.colorLinear[0] >> L.colorLinear[1] >> L.colorLinear[2] >> L.intensity >> innerDeg >> outerDeg ) )
			{
				outError = "bake.cfg:" + std::to_string( lineNo ) +
						   ": spot expects x y z dx dy dz r g b intensity inner_deg outer_deg [style]";
				return false;
			}
			ls >> style;
			const float len = std::sqrt( L.spotDir[0] * L.spotDir[0] + L.spotDir[1] * L.spotDir[1] +
										 L.spotDir[2] * L.spotDir[2] );
			if ( len > 1e-6f )
			{
				L.spotDir[0] /= len;
				L.spotDir[1] /= len;
				L.spotDir[2] /= len;
			}
			L.cosInner = std::cos( std::clamp( innerDeg, 1.0f, 89.0f ) * ( kPi / 180.0f ) );
			L.cosOuter = std::cos( std::clamp( std::max( outerDeg, innerDeg + 1.0f ), 2.0f, 90.0f ) * ( kPi / 180.0f ) );
			L.style = static_cast<uint8_t>( std::clamp( style, 0, 3 ) );
			ioScene.pointLights.push_back( L );
		}
		else if ( cmd == "clear_lights" )
		{
			ioScene.pointLights.clear();
		}
		else if ( cmd == "surfacelight_scale" )
		{
			float v = 1.0f;
			if ( ls >> v )
				ioBakeOpts.surfacelightScale = std::max( 0.0f, v );
		}
		else if ( cmd == "light_scale" )
		{
			float v = 1.0f;
			if ( ls >> v )
				ioBakeOpts.lightScale = std::max( 0.0f, v );
		}
		else if ( cmd == "bounces" )
		{
			int v = 2;
			if ( ls >> v )
				ioBakeOpts.bounces = std::clamp( v, 0, 8 );
		}
		else if ( cmd == "samples" )
		{
			int v = 32;
			if ( ls >> v )
				ioBakeOpts.giSamples = std::clamp( v, 1, 512 );
		}
		else if ( cmd == "scale" )
		{
			int v = 1;
			if ( ls >> v )
				ioBakeOpts.pageScale = std::clamp( v, 1, 8 );
		}
		else
		{
			warnings.push_back( "bake.cfg:" + std::to_string( lineNo ) + ": unknown directive '" + cmd + "'" );
		}
	}
	return true;
}

bool BuildSceneFromDfw( const dfw::World &world, const Df3AdapterOptions &opts, BakeScene &outScene,
						BakeOptions &ioBakeOpts, Df3AdapterReport &outReport, std::string &outError )
{
	outScene = BakeScene{};
	outReport = Df3AdapterReport{};
	outError.clear();

	outScene.geometryHash = world.info.geometryHash;
	outScene.metresPerUnit = ( world.info.metresPerUnit > 0.0f ) ? world.info.metresPerUnit : 0.0254f;
	std::memcpy( outScene.worldMins, world.info.boundsMin, sizeof( outScene.worldMins ) );
	std::memcpy( outScene.worldMaxs, world.info.boundsMax, sizeof( outScene.worldMaxs ) );

	// 1. Parse entities (worldspawn, info_null/target_position, light).
	const auto entities = ParseEntities( world.entities );
	std::unordered_map<std::string, std::array<float, 3>> targetOrigins;
	bool noShaderSun = false;
	float gridSize[3] = {
		world.info.gridSize[0] > 0.0f ? world.info.gridSize[0] : 64.0f,
		world.info.gridSize[1] > 0.0f ? world.info.gridSize[1] : 64.0f,
		world.info.gridSize[2] > 0.0f ? world.info.gridSize[2] : 128.0f,
	};

	for ( const auto &e : entities )
	{
		const std::string cls = ToLower( e.Get( "classname" ) );
		const std::string tn = ToLower( e.Get( "targetname" ) );
		if ( !tn.empty() && e.Has( "origin" ) )
		{
			std::array<float, 3> p{};
			if ( ParseVec3( e.Get( "origin" ), p.data() ) )
				targetOrigins[tn] = p;
		}
		if ( cls == "worldspawn" )
		{
			if ( e.Has( "gridsize" ) )
			{
				float gs[3];
				if ( ParseVec3( e.Get( "gridsize" ), gs ) && gs[0] > 0.0f && gs[1] > 0.0f && gs[2] > 0.0f )
					std::memcpy( gridSize, gs, sizeof( gridSize ) );
			}
			if ( ParseInt( e.Get( "_noshadersun", "0" ), 0 ) != 0 )
				noShaderSun = true;
			if ( e.Has( "_minlight" ) )
			{
				const float ml = ParseFloat( e.Get( "_minlight" ), 0.0f );
				if ( ml > 0.0f )
				{
					if ( opts.respectMinlight )
					{
						float col[3] = { 1.0f, 1.0f, 1.0f };
						ParseVec3( e.Get( "_color" ), col );
						const float lin = SrgbToLinear( std::clamp( ml / 255.0f, 0.0f, 1.0f ) );
						outScene.ambientLinear[0] = std::max( outScene.ambientLinear[0], col[0] * lin );
						outScene.ambientLinear[1] = std::max( outScene.ambientLinear[1], col[1] * lin );
						outScene.ambientLinear[2] = std::max( outScene.ambientLinear[2], col[2] * lin );
					}
					else
					{
						outReport.ignoredWorldspawnMinlight = true;
					}
				}
			}
		}
	}

	std::vector<size_t> legacySkyFillLightIndices;
	for ( const auto &e : entities )
	{
		if ( ToLower( e.Get( "classname" ) ) != "light" )
			continue;
		BakePointLight L{};
		if ( !ParseVec3( e.Get( "origin" ), L.pos ) )
			continue;

		float rawColor[3] = { 1.0f, 1.0f, 1.0f };
		if ( e.Has( "_color" ) )
			ParseVec3( e.Get( "_color" ), rawColor );
		else if ( e.Has( "color" ) )
			ParseVec3( e.Get( "color" ), rawColor );

		// Normalize color if authored in 0..255 or keep 0..1; convert sRGB -> linear.
		const float maxC = std::max( rawColor[0], std::max( rawColor[1], rawColor[2] ) );
		const float normC = ( maxC > 1.5f ) ? ( 1.0f / 255.0f ) : 1.0f;
		L.colorLinear[0] = SrgbToLinear( rawColor[0] * normC );
		L.colorLinear[1] = SrgbToLinear( rawColor[1] * normC );
		L.colorLinear[2] = SrgbToLinear( rawColor[2] * normC );

		const float baseLight = ParseFloat( e.Get( "light", "300" ), 300.0f );
		const float scaleVal = ParseFloat( e.Get( "scale", "1" ), 1.0f );
		const float rawEff = std::max( 0.0f, baseLight * scaleVal );
		// Q3/JK2 q3map light entities were authored for 0..255 sRGB with 1/(d^2/7500)
		// (light=300 at 128u -> 0.54 sRGB = ~0.26 linear HDR). EvalPointLight uses
		// 75/(d^2+256) (~1.35 at 128u), so scale imported Q3 entities by 0.22x to
		// land in calibrated linear HDR without affecting bake.cfg or Blender lights.
		static constexpr float kQ3EntityLightToHdr = 0.28f;
		L.intensity = rawEff * kQ3EntityLightToHdr;
		if ( L.intensity <= 0.0f )
			continue;
		const bool isLegacySkyFill = ( scaleVal >= 10.0f && rawEff >= 5000.0f );

		const int spawnflags = ParseInt( e.Get( "spawnflags", "0" ), 0 );
		L.linearAtten = ( ( spawnflags & 1 ) != 0 );
		const int style = ParseInt( e.Get( "style", "0" ), 0 );
		L.style = static_cast<uint8_t>( std::clamp( style, 0, 3 ) );

		const std::string target = ToLower( e.Get( "target" ) );
		if ( !target.empty() )
		{
			auto it = targetOrigins.find( target );
			if ( it != targetOrigins.end() )
			{
				const float dx = it->second[0] - L.pos[0];
				const float dy = it->second[1] - L.pos[1];
				const float dz = it->second[2] - L.pos[2];
				const float dist = std::sqrt( dx * dx + dy * dy + dz * dz );
				if ( dist > 1e-3f )
				{
					L.isSpot = true;
					L.spotDir[0] = dx / dist;
					L.spotDir[1] = dy / dist;
					L.spotDir[2] = dz / dist;
					const float rad = std::max( 8.0f, ParseFloat( e.Get( "radius", "64" ), 64.0f ) );
					const float outerAngle = std::atan2( rad, dist );
					L.cosOuter = std::cos( std::min( outerAngle, kPi * 0.48f ) );
					L.cosInner = std::cos( std::min( outerAngle * 0.7f, kPi * 0.45f ) );
					outReport.entitySpotLights++;
				}
			}
		}

		if ( isLegacySkyFill )
			legacySkyFillLightIndices.push_back( outScene.pointLights.size() );
		outScene.pointLights.push_back( L );
		outReport.entityLights++;
	}

	// 1b. Import scene lights authored in Blender / glTF KHR_lights_punctual (DFW LITS chunk).
	for ( const auto &lt : world.lights )
	{
		if ( lt.type == dfw::LightType::Directional )
		{
			if ( !noShaderSun )
			{
				outScene.sun.enabled = true;
				outScene.sun.dirToSun[0] = -lt.direction[0];
				outScene.sun.dirToSun[1] = -lt.direction[1];
				outScene.sun.dirToSun[2] = -lt.direction[2];
				outScene.sun.colorLinear[0] = lt.color[0];
				outScene.sun.colorLinear[1] = lt.color[1];
				outScene.sun.colorLinear[2] = lt.color[2];
				outScene.sun.intensity = std::max( 0.0f, lt.intensity );
			}
		}
		else
		{
			BakePointLight L{};
			std::memcpy( L.pos, lt.position, sizeof( L.pos ) );
			std::memcpy( L.colorLinear, lt.color, sizeof( L.colorLinear ) );
			L.intensity = std::max( 0.0f, lt.intensity );
			L.radius = std::max( 0.0f, lt.range );
			L.style = 0;
			if ( lt.type == dfw::LightType::Spot )
			{
				L.isSpot = true;
				std::memcpy( L.spotDir, lt.direction, sizeof( L.spotDir ) );
				L.cosInner = lt.innerConeCos;
				L.cosOuter = lt.outerConeCos;
				outReport.entitySpotLights++;
			}
			if ( L.intensity > 0.0f )
			{
				outScene.pointLights.push_back( L );
				outReport.entityLights++;
			}
		}
	}

	// 2. Load materials + .dfm bake directives (surfacelight, sun, sky, albedo, alpha-test).
	outScene.materials.resize( world.materials.size() );
	std::unordered_map<std::string, std::array<float, 3>> albedoCache;
	std::unordered_map<std::string, CachedAlphaMask> alphaMaskCache;

	auto lookupAlbedo = [&]( const std::string &texStem, float outRgb[3] ) -> bool {
		const std::string norm = df3::dfm::SingularDataPath( df3::dfm::NormalizeStem( texStem ) );
		if ( norm.empty() )
			return false;
		auto it = albedoCache.find( norm );
		if ( it != albedoCache.end() )
		{
			outRgb[0] = it->second[0];
			outRgb[1] = it->second[1];
			outRgb[2] = it->second[2];
			return true;
		}
		for ( const char *ext : { ".png", ".tga", ".jpg" } )
		{
			const auto p = ResolveDataAsset( opts, norm + ext );
			if ( !p.empty() && ComputeImageMeanLinearRgb( p, outRgb ) )
			{
				albedoCache[norm] = { outRgb[0], outRgb[1], outRgb[2] };
				return true;
			}
		}
		return false;
	};

	auto lookupAlphaMask = [&]( const std::string &texStem ) -> const CachedAlphaMask * {
		const std::string norm = df3::dfm::SingularDataPath( df3::dfm::NormalizeStem( texStem ) );
		if ( norm.empty() )
			return nullptr;
		auto it = alphaMaskCache.find( norm );
		if ( it != alphaMaskCache.end() )
			return it->second.valid ? &it->second : nullptr;
		CachedAlphaMask mask{};
		for ( const char *ext : { ".png", ".tga" } )
		{
			const auto p = ResolveDataAsset( opts, norm + ext );
			if ( !p.empty() && LoadImageAlphaMask( p, mask ) )
				break;
		}
		auto [ins, _] = alphaMaskCache.emplace( norm, std::move( mask ) );
		return ins->second.valid ? &ins->second : nullptr;
	};

	auto populateMaterial = [&]( BakeMaterial &bm, const std::string &matName, uint32_t surfaceFlags,
								 bool allowSunSky ) {
		bm.name = matName;
		bm.isSky = ( ( surfaceFlags & kSurfSky ) != 0u );
		if ( ( surfaceFlags & kSurfNodraw ) != 0u )
		{
			bm.isOpaque = false;
			bm.castsShadow = false;
			bm.receivesLight = false;
		}
		if ( bm.isSky )
		{
			bm.castsShadow = false;
			bm.receivesLight = false;
		}

		std::string diffuseStem = matName;
		std::string lightImageStem;
		bool hasAlphaTest = false;
		bool hasAlphaShadow = false;
		bool isNodraw = ( ( surfaceFlags & kSurfNodraw ) != 0u );

		const std::string dfmRel = df3::dfm::MaterialPath( matName );
		const auto dfmPath = ResolveDataAsset( opts, dfmRel );
		if ( !dfmPath.empty() )
		{
			std::string dfmText;
			if ( ReadTextFile( dfmPath, dfmText ) )
			{
				df3::dfm::Document doc;
				std::string perr;
				if ( df3::dfm::Parse( dfmText, doc, perr ) )
				{
					outReport.materialsLoadedDfm++;
					for ( const auto &dir : doc.body )
					{
						if ( dir.tokens.empty() )
							continue;
						const std::string k = ToLower( dir.tokens[0] );
						if ( k == "surface" && dir.tokens.size() >= 2 )
						{
							const std::string flag = ToLower( dir.tokens[1] );
							if ( flag == "sky" )
							{
								bm.isSky = true;
								bm.castsShadow = false;
								bm.receivesLight = false;
							}
							else if ( flag == "nodraw" )
							{
								isNodraw = true;
								bm.isOpaque = false;
								bm.castsShadow = false;
								bm.receivesLight = false;
							}
							else if ( flag == "trans" || flag == "nonsolid" )
							{
								bm.castsShadow = false;
							}
						}
						else if ( k == "cull" && dir.tokens.size() >= 2 )
						{
							const std::string mode = ToLower( dir.tokens[1] );
							if ( mode == "none" || mode == "twosided" || mode == "disable" )
								bm.isTwoSided = true;
						}
						else if ( k == "alphatest" )
						{
							hasAlphaTest = true;
							bm.isTwoSided = true;
						}
						else if ( k == "bake" && dir.tokens.size() >= 2 && ToLower( dir.tokens[1] ) == "alphashadow" )
						{
							hasAlphaShadow = true;
							bm.isTwoSided = true;
						}
						else if ( k == "sky" )
						{
							bm.isSky = true;
							bm.castsShadow = false;
							bm.receivesLight = false;
						}
						else if ( ( k == "surfacelight" && dir.tokens.size() >= 2 ) ||
								  ( k == "bake" && dir.tokens.size() >= 3 && ToLower( dir.tokens[1] ) == "surfacelight" ) )
						{
							const size_t valIdx = ( k == "bake" ) ? 2u : 1u;
							// Q3/JK2 q3map_surfacelight (e.g. 2000..3000 on imperial light panels)
							// is authored in sRGB 0..255 photon units; scale to linear HDR (~0.16x)
							// so interior corridors stay balanced instead of blowing out to 4.0+ HDR.
							static constexpr float kQ3SurfaceLightToHdr = 0.20f;
							bm.surfacelight = std::max( 0.0f, ParseFloat( dir.tokens[valIdx], 0.0f ) ) * kQ3SurfaceLightToHdr;
						}
						else if ( k == "bake" && dir.tokens.size() >= 3 && ToLower( dir.tokens[1] ) == "lightimage" )
						{
							lightImageStem = dir.tokens[2];
						}
						else if ( allowSunSky &&
								  ( ( k == "sun" && dir.tokens.size() >= 7 ) ||
									( k == "bake" && dir.tokens.size() >= 8 &&
									  ( ToLower( dir.tokens[1] ) == "sun" || ToLower( dir.tokens[1] ) == "sunext" ) ) ) )
						{
							const size_t base = ( k == "bake" ) ? 2u : 1u;
							if ( opts.respectNoShaderSun && noShaderSun )
							{
								outReport.sunBlockedByNoShaderSun = true;
							}
							else if ( !outScene.sun.enabled )
							{
								const float r = ParseFloat( dir.tokens[base + 0], 1.0f );
								const float g = ParseFloat( dir.tokens[base + 1], 1.0f );
								const float b = ParseFloat( dir.tokens[base + 2], 1.0f );
								const float inten = ParseFloat( dir.tokens[base + 3], 100.0f );
								const float deg = ParseFloat( dir.tokens[base + 4], 45.0f );
								const float elev = ParseFloat( dir.tokens[base + 5], 45.0f );
								outScene.sun.enabled = ( inten > 0.0f );
								outScene.sun.colorLinear[0] = SrgbToLinear( r );
								outScene.sun.colorLinear[1] = SrgbToLinear( g );
								outScene.sun.colorLinear[2] = SrgbToLinear( b );
								outScene.sun.intensity = std::clamp( inten * 0.025f, 0.25f, 8.0f );
								SunAnglesToDir( deg, elev, outScene.sun.dirToSun );
								outReport.sunFromDfm = true;
							}
						}
						else if ( allowSunSky && k == "bake" && dir.tokens.size() >= 3 && ToLower( dir.tokens[1] ) == "skylight" )
						{
							const float amt = ParseFloat( dir.tokens[2], 60.0f );
							if ( amt > 0.0f )
							{
								outScene.sky.enabled = true;
								outScene.sky.intensity = std::clamp( amt * 0.006f, 0.15f, 1.5f );
							}
						}
						else if ( ( k == "albedo" || k == "map" ) && dir.tokens.size() >= 2 )
						{
							const std::string t = dir.tokens[1];
							if ( !t.empty() && t[0] != '$' && t[0] != '*' )
								diffuseStem = t;
						}
					}

					// First non-lightmap stage map supplies diffuse albedo stem + alpha-test detection.
					bool foundDiffuseStage = false;
					for ( const auto &st : doc.stages )
					{
						for ( const auto &dir : st.directives )
						{
							if ( dir.tokens.empty() )
								continue;
							const std::string sk = ToLower( dir.tokens[0] );
							if ( !foundDiffuseStage && dir.tokens.size() >= 2 &&
								 ( sk == "map" || sk == "clampmap" ) )
							{
								const std::string t = dir.tokens[1];
								if ( !t.empty() && t[0] != '$' && t[0] != '*' )
								{
									diffuseStem = t;
									foundDiffuseStage = true;
								}
							}
							else if ( sk == "alphatest" )
							{
								hasAlphaTest = true;
								bm.isTwoSided = true;
							}
						}
					}
				}
			}
		}

		if ( ( hasAlphaTest || hasAlphaShadow ) && !isNodraw && !bm.isSky )
		{
			if ( const CachedAlphaMask *mask = lookupAlphaMask( diffuseStem ) )
			{
				bm.alphaWidth = mask->w;
				bm.alphaHeight = mask->h;
				bm.alphaMask = mask->alpha;
				bm.isOpaque = true;
				bm.castsShadow = true;
				bm.isTwoSided = true;
			}
		}

		float alb[3] = { 0.45f, 0.45f, 0.45f };
		if ( lookupAlbedo( diffuseStem, alb ) )
		{
			// Clamp bounce albedo strictly <= 0.85 to preserve physical energy conservation.
			bm.albedoLinear[0] = std::clamp( alb[0], 0.02f, 0.85f );
			bm.albedoLinear[1] = std::clamp( alb[1], 0.02f, 0.85f );
			bm.albedoLinear[2] = std::clamp( alb[2], 0.02f, 0.85f );
			outReport.materialsLoadedAlbedo++;
		}
		else
		{
			bm.albedoLinear[0] = bm.albedoLinear[1] = bm.albedoLinear[2] = 0.45f;
		}

		if ( bm.surfacelight > 0.0f )
		{
			float em[3] = { 1.0f, 1.0f, 1.0f };
			if ( !lightImageStem.empty() && lookupAlbedo( lightImageStem, em ) )
			{
				bm.emissiveLinear[0] = em[0];
				bm.emissiveLinear[1] = em[1];
				bm.emissiveLinear[2] = em[2];
			}
			else
			{
				// Boost chroma of diffuse albedo so colored light fixtures emit saturated light.
				const float mx = std::max( bm.albedoLinear[0], std::max( bm.albedoLinear[1], bm.albedoLinear[2] ) );
				const float inv = ( mx > 0.05f ) ? ( 1.0f / mx ) : 1.0f;
				bm.emissiveLinear[0] = std::clamp( bm.albedoLinear[0] * inv, 0.0f, 1.0f );
				bm.emissiveLinear[1] = std::clamp( bm.albedoLinear[1] * inv, 0.0f, 1.0f );
				bm.emissiveLinear[2] = std::clamp( bm.albedoLinear[2] * inv, 0.0f, 1.0f );
			}
			outReport.surfaceLightMaterials++;
		}
	};

	for ( size_t mi = 0; mi < world.materials.size(); ++mi )
	{
		populateMaterial( outScene.materials[mi], world.materials[mi].name, world.materials[mi].surfaceFlags, true );
	}

	// Fallback sun/sky from DFW SKY_ chunk if present and not already set.
	if ( world.hasSky )
	{
		const float sLen = std::sqrt( world.sky.sunDir[0] * world.sky.sunDir[0] +
									  world.sky.sunDir[1] * world.sky.sunDir[1] +
									  world.sky.sunDir[2] * world.sky.sunDir[2] );
		const float sCol = world.sky.sunColor[0] + world.sky.sunColor[1] + world.sky.sunColor[2];
		if ( !outScene.sun.enabled && sLen > 1e-4f && sCol > 1e-4f )
		{
			outScene.sun.enabled = true;
			outScene.sun.dirToSun[0] = world.sky.sunDir[0] / sLen;
			outScene.sun.dirToSun[1] = world.sky.sunDir[1] / sLen;
			outScene.sun.dirToSun[2] = world.sky.sunDir[2] / sLen;
			std::memcpy( outScene.sun.colorLinear, world.sky.sunColor, sizeof( outScene.sun.colorLinear ) );
			outScene.sun.intensity = 2.0f;
			outReport.sunFromDfw = true;
		}
		// If map actually has sky surfaces and no sky light was configured, enable soft natural sky dome.
		const float zCol = world.sky.zenithColor[0] + world.sky.zenithColor[1] + world.sky.zenithColor[2];
		if ( zCol > 1e-4f && !outScene.sky.enabled )
		{
			outScene.sky.enabled = true;
			std::memcpy( outScene.sky.zenithLinear, world.sky.zenithColor, sizeof( outScene.sky.zenithLinear ) );
			std::memcpy( outScene.sky.horizonLinear, world.sky.horizonColor, sizeof( outScene.sky.horizonLinear ) );
			// Calibrate outdoor sky hemisphere relative to sun so shadowed forest/canyon
			// interiors retain legible ~6:1 sun-to-shade contrast instead of crushing to 30:1.
			const float skyLuma =
				0.5f * ( 0.2126f * ( world.sky.zenithColor[0] + world.sky.horizonColor[0] ) +
						 0.7152f * ( world.sky.zenithColor[1] + world.sky.horizonColor[1] ) +
						 0.0722f * ( world.sky.zenithColor[2] + world.sky.horizonColor[2] ) );
			const float targetSky = outScene.sun.enabled ? std::clamp( outScene.sun.intensity * 0.22f, 0.30f, 0.65f ) : 0.45f;
			outScene.sky.intensity = std::clamp( targetSky / std::max( skyLuma, 0.10f ), 0.8f, 2.2f );
		}
	}

	// 3. Extract geometry and discover lightmap page count.
	// World static clusters (modelIdx == 0) both occlude and receive light.
	// Inline bmodels (modelIdx > 0: doors, elevators) do NOT enter the BVH
	// (material copy with isOpaque=false, castsShadow=false) so closed doors
	// never bake permanent shadows, yet their own lightmap pages are still baked.
	const size_t baseMatCount = outScene.materials.size();
	std::unordered_map<uint32_t, uint32_t> bmodelMatCopy;
	auto getBmodelMatIdx = [&]( uint32_t origIdx ) -> uint32_t {
		auto it = bmodelMatCopy.find( origIdx );
		if ( it != bmodelMatCopy.end() )
			return it->second;
		BakeMaterial copy = ( origIdx < baseMatCount ) ? outScene.materials[origIdx] : BakeMaterial{};
		copy.isOpaque = false;
		copy.castsShadow = false;
		copy.surfacelight = 0.0f;
		const uint32_t newIdx = static_cast<uint32_t>( outScene.materials.size() );
		outScene.materials.push_back( copy );
		bmodelMatCopy[origIdx] = newIdx;
		return newIdx;
	};

	int32_t maxLmPage = -1;
	bool hasAnySkyTri = false;
	for ( size_t ci = 0; ci < world.clusters.size(); ++ci )
	{
		const auto &cl = world.clusters[ci];
		if ( cl.lods.empty() || cl.lods[0].indices.size() < 3u || cl.VertexCount() == 0u )
			continue;
		const bool isBmodel = ( cl.modelIdx != 0u );
		if ( isBmodel )
			outReport.skippedBmodelClusters++;
		else
			outReport.worldClusters++;

		const bool hasUv0 = cl.uv0.size() >= cl.VertexCount() * 2u;
		const bool hasUv1 = ( ( cl.attrBits & dfw::kAttrUv1 ) != 0u ) && cl.uv1.size() >= cl.VertexCount() * 2u;
		const int32_t lmPage = ( hasUv1 && cl.lightmapNum >= 0 ) ? cl.lightmapNum : -1;
		if ( isBmodel && lmPage < 0 )
			continue; // unlightmapped bmodels neither occlude nor receive lightmaps
		if ( lmPage > maxLmPage )
			maxLmPage = lmPage;

		const uint32_t matIdx = isBmodel ? getBmodelMatIdx( cl.materialIdx ) : cl.materialIdx;
		if ( !isBmodel && cl.materialIdx < baseMatCount && outScene.materials[cl.materialIdx].isSky )
			hasAnySkyTri = true;

		const auto &idx = cl.lods[0].indices;
		for ( size_t k = 0; k + 2u < idx.size(); k += 3u )
		{
			const uint32_t i0 = idx[k + 0u];
			const uint32_t i1 = idx[k + 1u];
			const uint32_t i2 = idx[k + 2u];
			if ( i0 >= cl.VertexCount() || i1 >= cl.VertexCount() || i2 >= cl.VertexCount() )
				continue;

			BakeTriangle tri{};
			const uint32_t vi[3] = { i0, i1, i2 };
			for ( int v = 0; v < 3; ++v )
			{
				const uint32_t idxV = vi[v];
				tri.p[v][0] = cl.positions[idxV * 3u + 0u];
				tri.p[v][1] = cl.positions[idxV * 3u + 1u];
				tri.p[v][2] = cl.positions[idxV * 3u + 2u];
				tri.n[v][0] = cl.normals[idxV * 3u + 0u];
				tri.n[v][1] = cl.normals[idxV * 3u + 1u];
				tri.n[v][2] = cl.normals[idxV * 3u + 2u];
				if ( hasUv0 )
				{
					tri.uv0[v][0] = cl.uv0[idxV * 2u + 0u];
					tri.uv0[v][1] = cl.uv0[idxV * 2u + 1u];
				}
				if ( hasUv1 )
				{
					tri.uv1[v][0] = cl.uv1[idxV * 2u + 0u];
					tri.uv1[v][1] = cl.uv1[idxV * 2u + 1u];
				}
			}
			tri.lmPage = lmPage;
			tri.materialIdx = matIdx;
			tri.chartId = static_cast<uint32_t>( ci );
			tri.styles[0] = ( lmPage >= 0 ) ? 0u : 255u;
			tri.styles[1] = tri.styles[2] = tri.styles[3] = 255u;
			outScene.triangles.push_back( tri );
		}
	}

	// 3b. Add misc_model_static .dfo props (trees, boulders, riverbanks) as shadow-casting
	// occluders (lmPage = -1) so both lightmaps and the lightgrid receive real prop shadows.
	if ( !opts.dataDir.empty() )
	{
		struct CachedDfo {
			Df2Dfo dfo;
			std::vector<BakeMat3x4> nodeWorld;
			bool valid = false;
		};
		std::unordered_map<std::string, CachedDfo> dfoCache;
		std::unordered_map<std::string, uint32_t> propMatCache;
		for ( size_t mi = 0; mi < outScene.materials.size(); ++mi )
			propMatCache.emplace( ToLower( outScene.materials[mi].name ), static_cast<uint32_t>( mi ) );

		auto getPropMat = [&]( const std::string &matName ) -> uint32_t {
			const std::string key = ToLower( matName );
			auto it = propMatCache.find( key );
			if ( it != propMatCache.end() )
				return it->second;
			const uint32_t newIdx = static_cast<uint32_t>( outScene.materials.size() );
			outScene.materials.emplace_back();
			populateMaterial( outScene.materials.back(), matName, 0u, false );
			outScene.materials.back().receivesLight = false;
			propMatCache.emplace( key, newIdx );
			return newIdx;
		};

		auto loadDfo = [&]( const std::string &rawModel ) -> const CachedDfo * {
			std::string clean = rawModel;
			for ( char &c : clean )
				if ( c == '\\' ) c = '/';
			const size_t slash = clean.find_last_of( '/' );
			const size_t dot = clean.find_last_of( '.' );
			if ( dot != std::string::npos && ( slash == std::string::npos || dot > slash ) )
				clean.erase( dot );
			std::string stem = df3::dfm::SingularDataPath( df3::dfm::NormalizeStem( clean ) );
			if ( stem.empty() )
				return nullptr;
			auto it = dfoCache.find( stem );
			if ( it != dfoCache.end() )
				return it->second.valid ? &it->second : nullptr;

			CachedDfo entry{};
			const auto p = ResolveDataAsset( opts, stem + ".dfo" );
			std::vector<uint8_t> bytes;
			std::string err;
			if ( !p.empty() && ReadBinaryFile( p, bytes ) &&
				 df2Dfo_Read( bytes.data(), bytes.size(), entry.dfo, err, DF2DFO_PROFILE_DF3 ) &&
				 !entry.dfo.bClip && !entry.dfo.geosets.empty() )
			{
				const size_t nn = entry.dfo.nodes.size();
				entry.nodeWorld.resize( nn );
				std::vector<uint8_t> done( nn, 0u );
				auto resolveNode = [&]( auto &self, size_t idx ) -> BakeMat3x4 {
					if ( done[idx] )
						return entry.nodeWorld[idx];
					const auto &nd = entry.dfo.nodes[idx];
					BakeMat3x4 loc = FromQuatTrans( nd.q, nd.t );
					if ( nd.parent >= 0 && static_cast<size_t>( nd.parent ) < nn &&
						 static_cast<size_t>( nd.parent ) != idx )
					{
						entry.nodeWorld[idx] = Mul3x4( self( self, static_cast<size_t>( nd.parent ) ), loc );
					}
					else
					{
						entry.nodeWorld[idx] = loc;
					}
					done[idx] = 1u;
					return entry.nodeWorld[idx];
				};
				for ( size_t ni = 0; ni < nn; ++ni )
					resolveNode( resolveNode, ni );
				entry.valid = true;
			}
			auto [ins, _] = dfoCache.emplace( stem, std::move( entry ) );
			return ins->second.valid ? &ins->second : nullptr;
		};

		for ( const auto &e : entities )
		{
			if ( ToLower( e.Get( "classname" ) ) != "misc_model_static" )
				continue;
			const std::string modelPath = e.Get( "model" );
			if ( modelPath.empty() )
				continue;
			const CachedDfo *cd = loadDfo( modelPath );
			if ( !cd )
				continue;

			float origin[3] = { 0.0f, 0.0f, 0.0f };
			ParseVec3( e.Get( "origin" ), origin );
			float angles[3] = { 0.0f, 0.0f, 0.0f };
			if ( e.Has( "angles" ) )
				ParseVec3( e.Get( "angles" ), angles );
			else if ( e.Has( "angle" ) )
				angles[1] = ParseFloat( e.Get( "angle" ), 0.0f );

			float scale[3] = { 1.0f, 1.0f, 1.0f };
			if ( e.Has( "modelscale_vec" ) )
			{
				ParseVec3( e.Get( "modelscale_vec" ), scale );
			}
			else if ( e.Has( "modelscale" ) )
			{
				const float s = ParseFloat( e.Get( "modelscale" ), 1.0f );
				scale[0] = scale[1] = scale[2] = ( s != 0.0f ) ? s : 1.0f;
			}
			for ( int a = 0; a < 3; ++a )
			{
				if ( scale[a] == 0.0f )
					scale[a] = 1.0f;
			}

			const BakeMat3x4 entMat = EntityWorldMat3x4( angles, origin, scale );
			outReport.staticPropModels++;

			for ( const auto &mesh : cd->dfo.geosets[0] )
			{
				const size_t nv = mesh.VertexCount();
				if ( nv == 0u )
					continue;
				BakeMat3x4 xf = entMat;
				if ( mesh.node >= 0 && static_cast<size_t>( mesh.node ) < cd->nodeWorld.size() )
					xf = Mul3x4( entMat, cd->nodeWorld[static_cast<size_t>( mesh.node )] );

				const bool hasNorms = mesh.normals.size() >= nv * 3u;
				const bool hasUvs = mesh.uvs.size() >= nv * 2u;

				for ( const auto &surf : mesh.surfaces )
				{
					uint32_t matIdx = 0u;
					if ( surf.material >= 0 && static_cast<size_t>( surf.material ) < cd->dfo.materials.size() )
						matIdx = getPropMat( cd->dfo.materials[static_cast<size_t>( surf.material )] );
					else if ( outScene.materials.empty() )
						matIdx = getPropMat( "default" );

					for ( size_t k = 0; k + 2u < surf.indices.size(); k += 3u )
					{
						const uint32_t i0 = surf.indices[k + 0u];
						const uint32_t i1 = surf.indices[k + 1u];
						const uint32_t i2 = surf.indices[k + 2u];
						if ( i0 >= nv || i1 >= nv || i2 >= nv )
							continue;

						BakeTriangle tri{};
						const uint32_t vi[3] = { i0, i1, i2 };
						for ( int v = 0; v < 3; ++v )
						{
							const uint32_t iv = vi[v];
							XformPoint( xf, &mesh.positions[iv * 3u], tri.p[v] );
							if ( hasNorms )
								XformNormal( xf, &mesh.normals[iv * 3u], tri.n[v] );
							else
							{
								tri.n[v][0] = 0.0f;
								tri.n[v][1] = 0.0f;
								tri.n[v][2] = 1.0f;
							}
							if ( hasUvs )
							{
								tri.uv0[v][0] = mesh.uvs[iv * 2u + 0u];
								tri.uv0[v][1] = mesh.uvs[iv * 2u + 1u];
							}
						}
						tri.lmPage = -1;
						tri.materialIdx = matIdx;
						tri.chartId = 0xFFFFFFFFu;
						tri.styles[0] = tri.styles[1] = tri.styles[2] = tri.styles[3] = 255u;
						outScene.triangles.push_back( tri );
						outReport.staticPropTriangles++;
					}
				}
			}
		}
	}

	if ( hasAnySkyTri && !outScene.sky.enabled )
	{
		// Natural outdoor sky fill when sky geometry is present (no flat _minlight needed).
		outScene.sky.enabled = true;
		outScene.sky.intensity = 0.45f;
	}

	if ( maxLmPage >= 0 )
	{
		outScene.pages.resize( static_cast<size_t>( maxLmPage + 1 ) );
		for ( auto &ps : outScene.pages )
		{
			ps.width = 128u;
			ps.height = 128u;
		}
	}

	// 4. Compute lightgrid bounds from world model 0 bounds (q3map2 convention).
	float mins[3] = { world.info.boundsMin[0], world.info.boundsMin[1], world.info.boundsMin[2] };
	float maxs[3] = { world.info.boundsMax[0], world.info.boundsMax[1], world.info.boundsMax[2] };
	if ( !world.models.empty() )
	{
		std::memcpy( mins, world.models[0].mins, sizeof( mins ) );
		std::memcpy( maxs, world.models[0].maxs, sizeof( maxs ) );
	}
	bool validBounds = ( maxs[0] > mins[0] && maxs[1] > mins[1] && maxs[2] > mins[2] );
	if ( validBounds )
	{
		outScene.grid.enabled = true;
		for ( int a = 0; a < 3; ++a )
		{
			const float gMin = gridSize[a] * std::ceil( mins[a] / gridSize[a] );
			const float gMax = gridSize[a] * std::floor( maxs[a] / gridSize[a] );
			int cnt = static_cast<int>( ( gMax - gMin ) / gridSize[a] ) + 1;
			if ( cnt < 1 )
				cnt = 1;
			outScene.grid.origin[a] = gMin;
			outScene.grid.cellSize[a] = gridSize[a];
			outScene.grid.bounds[a] = static_cast<uint32_t>( cnt );
		}
		// Keep grid cell count bounded for huge outdoor skyboxes by coarsening cellSize if > 1.5M cells.
		while ( static_cast<uint64_t>( outScene.grid.bounds[0] ) * outScene.grid.bounds[1] * outScene.grid.bounds[2] >
				1500000ull )
		{
			for ( int a = 0; a < 3; ++a )
			{
				outScene.grid.cellSize[a] *= 1.25f;
				const float gMin = outScene.grid.cellSize[a] * std::ceil( mins[a] / outScene.grid.cellSize[a] );
				const float gMax = outScene.grid.cellSize[a] * std::floor( maxs[a] / outScene.grid.cellSize[a] );
				outScene.grid.origin[a] = gMin;
				outScene.grid.bounds[a] =
					static_cast<uint32_t>( std::max( 1, static_cast<int>( ( gMax - gMin ) / outScene.grid.cellSize[a] ) + 1 ) );
			}
		}
	}
	else
	{
		outScene.grid.enabled = false;
	}

	// 5. Optional .bake.cfg override.
	if ( !opts.configPath.empty() )
	{
		std::string cfgText;
		if ( !ReadTextFile( opts.configPath, cfgText ) )
		{
			outError = "Cannot read bake config: " + opts.configPath;
			return false;
		}
		if ( !ApplyBakeConfigText( cfgText, outScene, ioBakeOpts, outReport.warnings, outError ) )
			return false;
		outReport.configApplied = true;
	}

	// Drop legacy q3map giant fake-sky point lights (scale >= 10, eff >= 5000) when
	// real directional sun or sky fill is active so outdoor shadows are not washed out.
	if ( !legacySkyFillLightIndices.empty() && ( outScene.sun.enabled || outScene.sky.enabled ) )
	{
		for ( size_t idx : legacySkyFillLightIndices )
		{
			if ( idx < outScene.pointLights.size() )
				outScene.pointLights[idx].intensity = 0.0f;
		}
	}

	return true;
}

} // namespace df3::bake
