/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "src/asset/dfl.h"
#include "src/asset/dfw.h"
#include "tools/bake/bake_core.h"
#include "tools/bake/df3_adapter.h"

namespace {

void PrintUsage()
{
	std::printf(
		"Usage: df3bake <input.dfw> -o <output.dfl> [options]\n"
		"Options:\n"
		"  --mode pattern|full      Bake mode (default: full; pattern = PBR-57 solver-less HDR check)\n"
		"  --preset draft|final     Quality preset (draft: fast preview; final: 2x high-sample)\n"
		"  --data-dir <path>        Path to data/ directory for .dfm and albedo textures\n"
		"  --game <id>              Game subdir inside data/ (e.g. ja, jo)\n"
		"  --config <path>          Optional .bake.cfg lighting override file\n"
		"  --scale <1|2|4>          Lightmap page resolution multiplier (default: 1)\n"
		"  --bounces <n>            GI bounce count (default: 2)\n"
		"  --samples <n>            GI hemisphere samples per bounce (default: 32)\n"
		"  --sun-samples <n>        Soft sun disk samples (default: 8)\n"
		"  --grid-samples <n>       Lightgrid sphere samples per cell (default: 32)\n"
		"  --threads <n>            Worker threads (default: 0 = auto)\n"
		"  --no-deluxe              Disable directional deluxe lightmap output\n"
		"  --no-grid                Disable 4-style HDR lightgrid output\n"
		"  --no-denoise             Disable edge-stopping A-Trous denoiser\n"
		"  --no-ibl                 Skip offline IBL-02 probe .ktx2 baking\n"
		"  --ibl-only               Re-bake only IBL-02 probe .ktx2 using existing -o <output.dfl>\n"
		"  --respect-minlight       Honor worldspawn _minlight (off by default per C-LOOK)\n"
		"  --ignore-noshadersun     Ignore worldspawn _noshadersun 1\n" );
}

std::string InferGameIdFromPath( const std::string &p )
{
	std::string s = p;
	for ( char &c : s )
		if ( c == '\\' )
			c = '/';
	if ( s.find( "/ja/" ) != std::string::npos )
		return "ja";
	if ( s.find( "/jo/" ) != std::string::npos )
		return "jo";
	return {};
}

} // namespace

int main( int argc, char **argv )
{
	if ( argc < 2 )
	{
		PrintUsage();
		return 1;
	}

	std::string inputPath;
	std::string outputPath;
	df3::bake::Df3AdapterOptions adapterOpts{};
	df3::bake::BakeOptions bakeOpts{};
	bool bakeIbl = true;
	bool iblOnly = false;

	for ( int i = 1; i < argc; ++i )
	{
		const std::string arg = argv[i];
		auto needNext = [&]( const char *flag ) -> const char * {
			if ( i + 1 >= argc )
			{
				std::fprintf( stderr, "df3bake: missing argument after %s\n", flag );
				std::exit( 1 );
			}
			return argv[++i];
		};

		if ( arg == "-h" || arg == "--help" )
		{
			PrintUsage();
			return 0;
		}
		else if ( arg == "-o" || arg == "--output" )
			outputPath = needNext( arg.c_str() );
		else if ( arg == "--mode" )
		{
			const std::string m = needNext( "--mode" );
			if ( m == "pattern" )
				bakeOpts.mode = df3::bake::BakeMode::Pattern;
			else if ( m == "full" )
				bakeOpts.mode = df3::bake::BakeMode::Full;
			else
			{
				std::fprintf( stderr, "df3bake: unknown --mode '%s' (want pattern|full)\n", m.c_str() );
				return 1;
			}
		}
		else if ( arg == "--preset" )
		{
			const std::string p = needNext( "--preset" );
			if ( p == "draft" )
			{
				bakeOpts.pageScale = 1;
				bakeOpts.bounces = 1;
				bakeOpts.giSamples = 8;
				bakeOpts.sunSamples = 2;
				bakeOpts.gridSamples = 8;
			}
			else if ( p == "final" )
			{
				bakeOpts.pageScale = 2;
				bakeOpts.bounces = 2;
				bakeOpts.giSamples = 64;
				bakeOpts.sunSamples = 16;
				bakeOpts.gridSamples = 64;
			}
			else
			{
				std::fprintf( stderr, "df3bake: unknown --preset '%s' (want draft|final)\n", p.c_str() );
				return 1;
			}
		}
		else if ( arg == "--data-dir" )
			adapterOpts.dataDir = needNext( "--data-dir" );
		else if ( arg == "--game" )
			adapterOpts.gameId = needNext( "--game" );
		else if ( arg == "--config" )
			adapterOpts.configPath = needNext( "--config" );
		else if ( arg == "--scale" )
			bakeOpts.pageScale = std::atoi( needNext( "--scale" ) );
		else if ( arg == "--bounces" )
			bakeOpts.bounces = std::atoi( needNext( "--bounces" ) );
		else if ( arg == "--samples" )
			bakeOpts.giSamples = std::atoi( needNext( "--samples" ) );
		else if ( arg == "--sun-samples" )
			bakeOpts.sunSamples = std::atoi( needNext( "--sun-samples" ) );
		else if ( arg == "--grid-samples" )
			bakeOpts.gridSamples = std::atoi( needNext( "--grid-samples" ) );
		else if ( arg == "--threads" )
			bakeOpts.threads = std::atoi( needNext( "--threads" ) );
		else if ( arg == "--no-deluxe" )
			bakeOpts.bakeDeluxe = false;
		else if ( arg == "--no-grid" )
			bakeOpts.bakeGrid = false;
		else if ( arg == "--no-denoise" )
			bakeOpts.denoise = false;
		else if ( arg == "--no-ibl" )
			bakeIbl = false;
		else if ( arg == "--ibl-only" )
		{
			iblOnly = true;
			bakeIbl = true;
		}
		else if ( arg == "--respect-minlight" )
			adapterOpts.respectMinlight = true;
		else if ( arg == "--ignore-noshadersun" )
			adapterOpts.respectNoShaderSun = false;
		else if ( !arg.empty() && arg[0] != '-' && inputPath.empty() )
			inputPath = arg;
		else
		{
			std::fprintf( stderr, "df3bake: unexpected argument '%s'\n", arg.c_str() );
			return 1;
		}
	}

	if ( inputPath.empty() || outputPath.empty() )
	{
		PrintUsage();
		return 1;
	}
	if ( adapterOpts.gameId.empty() )
		adapterOpts.gameId = InferGameIdFromPath( inputPath );

	dfw::World world;
	std::string err;
	std::vector<std::string> warnings;
	if ( !dfw::ReadFile( inputPath, world, err, &warnings ) )
	{
		std::fprintf( stderr, "df3bake: failed to read %s: %s\n", inputPath.c_str(), err.c_str() );
		return 1;
	}

	df3::bake::BakeScene scene;
	df3::bake::Df3AdapterReport report;
	if ( !df3::bake::BuildSceneFromDfw( world, adapterOpts, scene, bakeOpts, report, err ) )
	{
		std::fprintf( stderr, "df3bake: failed to prepare scene: %s\n", err.c_str() );
		return 1;
	}

	for ( const auto &w : report.warnings )
		std::fprintf( stderr, "df3bake warning: %s\n", w.c_str() );

	std::printf(
		"df3bake: scene ready (%s): clusters=%u (skipped bmodels=%u) props=%u (%u tris) tris=%zu pages=%zu "
		"lights=%u (spots=%u) surfacelight_mats=%u sun=%d sky=%d dfm=%u albedo=%u\n",
		( bakeOpts.mode == df3::bake::BakeMode::Pattern ) ? "pattern" : "full",
		report.worldClusters, report.skippedBmodelClusters, report.staticPropModels, report.staticPropTriangles,
		scene.triangles.size(), scene.pages.size(),
		report.entityLights, report.entitySpotLights, report.surfaceLightMaterials,
		scene.sun.enabled ? 1 : 0, scene.sky.enabled ? 1 : 0,
		report.materialsLoadedDfm, report.materialsLoadedAlbedo );
	if ( report.ignoredWorldspawnMinlight )
		std::printf( "df3bake: ignored worldspawn _minlight (C-LOOK policy)\n" );
	if ( report.sunBlockedByNoShaderSun )
		std::printf( "df3bake: shader sun blocked by worldspawn _noshadersun 1 (override with --ignore-noshadersun or --config)\n" );

	dfl::LightFile light;
	const std::filesystem::path outP( outputPath );
	if ( iblOnly )
	{
		if ( !dfl::ReadFile( outputPath, world.info.geometryHash, light, err ) )
		{
			std::fprintf( stderr, "df3bake: --ibl-only failed to read existing %s: %s\n",
						  outputPath.c_str(), err.c_str() );
			return 1;
		}
		std::printf( "df3bake: --ibl-only loaded existing %s (%zu page(s), %zu probe(s))\n",
					 outputPath.c_str(), light.pages.size(), world.probes.size() );
	}
	else
	{
		df3::bake::BakeStats stats;
		const bool ok = ( bakeOpts.mode == df3::bake::BakeMode::Pattern )
							? df3::bake::BakePattern( scene, bakeOpts, light, stats, err )
							: df3::bake::BakeFull( scene, bakeOpts, light, stats, err );
		if ( !ok )
		{
			std::fprintf( stderr, "df3bake: bake failed: %s\n", err.c_str() );
			return 1;
		}

		if ( outP.has_parent_path() )
		{
			std::error_code ec;
			std::filesystem::create_directories( outP.parent_path(), ec );
		}
		if ( !dfl::WriteFile( outputPath, light, err ) )
		{
			std::fprintf( stderr, "df3bake: failed to write %s: %s\n", outputPath.c_str(), err.c_str() );
			return 1;
		}

		std::printf(
			"df3bake: wrote %s (baker=%u pages=%u interior=%llu grid=%u pal=%u peak_lm=%.2f peak_grid=%.2f time=%.1fms)\n",
			outputPath.c_str(), light.bakerVersion, stats.pages,
			static_cast<unsigned long long>( stats.interiorTexels ), stats.gridCells, stats.gridPalette,
			stats.peakLightmap, stats.peakGrid, stats.elapsedMs );
	}

	// IBL-02: Offline-bake local IBL probe cubemaps (.ktx2 RGBA16F) alongside <map>.dfl.
	if ( bakeIbl && bakeOpts.mode == df3::bake::BakeMode::Full && !world.probes.empty() )
	{
		std::filesystem::path stemPath = outP;
		stemPath.replace_extension( "" );
		df3::bake::IblBakeOptions iblOpts{};
		iblOpts.threads = bakeOpts.threads;
		for ( size_t pi = 0; pi < world.probes.size(); ++pi )
		{
			const auto &pr = world.probes[pi];
			df3::ktx2::Image pref{}, irr{};
			if ( !df3::bake::BakeIblProbe( scene, light, pr.origin, iblOpts, pref, irr, err ) )
			{
				std::fprintf( stderr, "df3bake: failed to bake IBL probe %zu (%s): %s\n",
							  pi, pr.name.c_str(), err.c_str() );
				return 1;
			}
			const std::string prefPath = stemPath.string() + "_ibl_" + std::to_string( pi ) + "_prefilter.ktx2";
			const std::string irrPath  = stemPath.string() + "_ibl_" + std::to_string( pi ) + "_irradiance.ktx2";
			if ( !df3::ktx2::SaveFile( prefPath, pref, err, false ) ||
				 !df3::ktx2::SaveFile( irrPath, irr, err, false ) )
			{
				std::fprintf( stderr, "df3bake: failed to write IBL KTX2 for probe %zu: %s\n", pi, err.c_str() );
				return 1;
			}
		}
		std::printf( "df3bake: baked %zu local IBL probe(s) -> %s_ibl_*_{prefilter,irradiance}.ktx2\n",
					 world.probes.size(), stemPath.string().c_str() );
	}
	return 0;
}
