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
		L.intensity = std::max( 0.0f, baseLight * scaleVal );
		if ( L.intensity <= 0.0f )
			continue;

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

	// 2. Load materials + .dfm bake directives (surfacelight, sun, sky, albedo).
	outScene.materials.resize( world.materials.size() );
	std::unordered_map<std::string, std::array<float, 3>> albedoCache;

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

	for ( size_t mi = 0; mi < world.materials.size(); ++mi )
	{
		const auto &wm = world.materials[mi];
		BakeMaterial &bm = outScene.materials[mi];
		bm.name = wm.name;
		bm.isSky = ( ( wm.surfaceFlags & kSurfSky ) != 0u );
		if ( ( wm.surfaceFlags & kSurfNodraw ) != 0u )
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

		std::string diffuseStem = wm.name;
		std::string lightImageStem;

		const std::string dfmRel = df3::dfm::MaterialPath( wm.name );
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
								bm.isOpaque = false;
								bm.castsShadow = false;
								bm.receivesLight = false;
							}
							else if ( flag == "trans" || flag == "nonsolid" )
							{
								bm.castsShadow = false;
							}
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
							bm.surfacelight = std::max( 0.0f, ParseFloat( dir.tokens[valIdx], 0.0f ) );
						}
						else if ( k == "bake" && dir.tokens.size() >= 3 && ToLower( dir.tokens[1] ) == "lightimage" )
						{
							lightImageStem = dir.tokens[2];
						}
						else if ( ( k == "sun" && dir.tokens.size() >= 7 ) ||
								  ( k == "bake" && dir.tokens.size() >= 8 &&
									( ToLower( dir.tokens[1] ) == "sun" || ToLower( dir.tokens[1] ) == "sunext" ) ) )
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
								// Calibrate q3map_sun intensity (typically 60..200) into scene-linear HDR (~1.5..4.5).
								outScene.sun.intensity = std::clamp( inten * 0.025f, 0.25f, 8.0f );
								SunAnglesToDir( deg, elev, outScene.sun.dirToSun );
								outReport.sunFromDfm = true;
							}
						}
						else if ( k == "bake" && dir.tokens.size() >= 3 && ToLower( dir.tokens[1] ) == "skylight" )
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

					// First non-lightmap stage map supplies diffuse albedo stem.
					for ( const auto &st : doc.stages )
					{
						for ( const auto &dir : st.directives )
						{
							if ( dir.tokens.size() >= 2 &&
								 ( ToLower( dir.tokens[0] ) == "map" || ToLower( dir.tokens[0] ) == "clampmap" ) )
							{
								const std::string t = dir.tokens[1];
								if ( !t.empty() && t[0] != '$' && t[0] != '*' )
								{
									diffuseStem = t;
									break;
								}
							}
						}
					}
				}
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
			outScene.sky.intensity = 0.5f;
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

	return true;
}

} // namespace df3::bake
