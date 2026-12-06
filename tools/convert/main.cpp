/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// df3convert: permanent source -> runtime asset compiler for DF3.
// Zero retail BSP code: reads data/<id>/level/src/<map>/ and writes <map>.dfw.
//
// Usage:
//   df3convert level --in <src_dir> --out <out.dfw> [--patch-mode compat|adaptive]
//                    [--col-patch-mode compat|adaptive] [--lods 1..4] [--weld-angle <deg>]

#include "tools/convert/level_compile.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

int main(int argc, char** argv)
{
	if (argc < 2 || std::strcmp(argv[1], "level") != 0)
	{
		std::fprintf(stderr,
					 "usage: df3convert level --in <level/src/map> --out <map.dfw> "
					 "[--patch-mode compat|adaptive] [--col-patch-mode compat|adaptive] "
					 "[--lods 1..4] [--weld-angle <deg>]\n");
		return 2;
	}

	std::string inDir, outPath;
	df3convert::CompileOptions opt;
	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--in") == 0 && i + 1 < argc)
			inDir = argv[++i];
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			outPath = argv[++i];
		else if (std::strcmp(argv[i], "--patch-mode") == 0 && i + 1 < argc)
		{
			const char* m = argv[++i];
			if (std::strcmp(m, "compat") == 0)
				opt.tess.mode = df3convert::PatchMode::Compat;
			else if (std::strcmp(m, "adaptive") == 0)
				opt.tess.mode = df3convert::PatchMode::Adaptive;
			else
			{
				std::fprintf(stderr, "df3convert: unknown --patch-mode '%s'\n", m);
				return 2;
			}
		}
		else if (std::strcmp(argv[i], "--col-patch-mode") == 0 && i + 1 < argc)
		{
			const char* m = argv[++i];
			if (std::strcmp(m, "compat") == 0)
				opt.colPatchMode = df3convert::PatchMode::Compat;
			else if (std::strcmp(m, "adaptive") == 0)
				opt.colPatchMode = df3convert::PatchMode::Adaptive;
			else
			{
				std::fprintf(stderr, "df3convert: unknown --col-patch-mode '%s'\n", m);
				return 2;
			}
		}
		else if (std::strcmp(argv[i], "--weld-angle") == 0 && i + 1 < argc)
		{
			char* end = nullptr;
			const float deg = std::strtof(argv[++i], &end);
			if (!end || *end != '\0' || deg < 0.0f || deg >= 180.0f)
			{
				std::fprintf(stderr, "df3convert: --weld-angle must be 0 (off) or in (0, 180)\n");
				return 2;
			}
			opt.normalWeldAngle = deg;
		}
		else if (std::strcmp(argv[i], "--lods") == 0 && i + 1 < argc)
		{
			opt.tess.lodLevels = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
			if (opt.tess.lodLevels == 0)
				opt.tess.lodLevels = 1;
		}
		else
		{
			std::fprintf(stderr, "df3convert: unknown argument '%s'\n", argv[i]);
			return 2;
		}
	}

	if (inDir.empty() || outPath.empty())
	{
		std::fprintf(stderr, "df3convert: --in and --out are required\n");
		return 2;
	}

	df3convert::LevelSource src;
	uint64_t sourceHash = 0;
	std::string err;
	if (!df3convert::ReadLevelSourceDir(inDir, src, err, &sourceHash))
	{
		std::fprintf(stderr, "df3convert: read failed: %s\n", err.c_str());
		return 1;
	}

	dfw::World world;
	df3convert::CompileStats stats;
	if (!df3convert::CompileLevel(src, sourceHash, opt, world, &stats, err))
	{
		std::fprintf(stderr, "df3convert: compile failed: %s\n", err.c_str());
		return 1;
	}

	if (!dfw::WriteFile(outPath, world, err))
	{
		std::fprintf(stderr, "df3convert: write failed: %s\n", err.c_str());
		return 1;
	}

	std::printf("df3convert: wrote %s (clusters=%u verts=%u tris=%u patches=%u brushes=%u colMeshes=%u welded=%u hash=%016llx)\n",
				outPath.c_str(), stats.outputClusters, stats.outputVertices, stats.outputTriangles,
				stats.inputPatches, stats.outputColBrushes, stats.outputColMeshes, stats.weldedNormals,
				(unsigned long long)world.info.geometryHash);
	return 0;
}
