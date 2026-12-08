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
//   df3convert level --in <src_dir> --out <out.dfw> [--lods 1..4]
//                    [--weld-angle <deg>] [--lm-density <units_per_texel>] [--no-auto-uv1]
//   df3convert dfo-inspect <file.dfo> [--profile DF3|DF2|DF1|any]

#include "src/asset/dfo.h"
#include "src/asset/dfo_df3.h"
#include "tools/convert/level_compile.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace
{

int RunDfoInspect(int argc, char** argv)
{
	std::string path;
	std::string expectedProfile = "any";
	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--profile") == 0 && i + 1 < argc)
			expectedProfile = argv[++i];
		else if (argv[i][0] != '-' && path.empty())
			path = argv[i];
		else
		{
			std::fprintf(stderr, "usage: df3convert dfo-inspect <file.dfo> [--profile DF3|DF2|DF1|any]\n");
			return 2;
		}
	}
	if (path.empty())
	{
		std::fprintf(stderr, "usage: df3convert dfo-inspect <file.dfo> [--profile DF3|DF2|DF1|any]\n");
		return 2;
	}

	std::ifstream f(path, std::ios::binary | std::ios::ate);
	if (!f)
	{
		std::fprintf(stderr, "df3convert: cannot open %s\n", path.c_str());
		return 1;
	}
	const std::streamoff sz = f.tellg();
	if (sz <= 0)
	{
		std::fprintf(stderr, "df3convert: empty file %s\n", path.c_str());
		return 1;
	}
	std::vector<uint8_t> bytes((size_t)sz);
	f.seekg(0, std::ios::beg);
	if (!f.read((char*)bytes.data(), sz))
	{
		std::fprintf(stderr, "df3convert: read error on %s\n", path.c_str());
		return 1;
	}

	Df2Dfo dfo;
	dfo_df3::Extension ext;
	std::vector<std::string> warnings;
	std::string err;
	bool ok = false;
	if (expectedProfile == "DF3")
	{
		ok = dfo_df3::Read(bytes.data(), bytes.size(), dfo, ext, warnings, err, path.c_str());
	}
	else
	{
		const char* prof = (expectedProfile == "any") ? nullptr : expectedProfile.c_str();
		ok = df2Dfo_Read(bytes.data(), bytes.size(), dfo, err, prof, prof ? DF2DFO_PROFILE_REV : 0);
		if (ok && dfo.profile == dfo_df3::kProfile)
		{
			ok = dfo_df3::Read(bytes.data(), bytes.size(), dfo, ext, warnings, err, path.c_str());
		}
	}
	if (!ok)
	{
		std::fprintf(stderr, "df3convert: invalid .dfo %s: %s\n", path.c_str(), err.c_str());
		return 1;
	}

	size_t totalMeshes = 0, totalVerts = 0, totalTris = 0;
	for (const auto& gs : dfo.geosets)
	{
		totalMeshes += gs.size();
		for (const auto& me : gs)
		{
			totalVerts += me.VertexCount();
			for (const auto& s : me.surfaces)
				totalTris += s.indices.size() / 3;
		}
	}
	std::printf("dfo %s: v%u.%u profile=%s/%u kind=%s mpu=%.4f nodes=%zu mats=%zu geosets=%zu meshes=%zu verts=%zu "
				"tris=%zu points=%zu tracks=%zu markers=%zu skin=%d tang=%d subt=%zu skel='%s' notes=%zu unknown=%zu\n",
				path.c_str(), (unsigned)DF2DFO_MAJOR, (unsigned)dfo.minor, dfo.profile.c_str(),
				(unsigned)dfo.profileRev, dfo.bClip ? "clip" : "model", (double)dfo.metresPerUnit, dfo.nodes.size(),
				dfo.materials.size(), dfo.geosets.size(), totalMeshes, totalVerts, totalTris, dfo.points.size(),
				dfo.clip.tracks.size(), dfo.clip.markers.size(), ext.skin.Empty() ? 0 : 1,
				ext.tangents.Empty() ? 0 : 1, ext.subtree.nodes.size(), ext.skeleton.name.c_str(),
				ext.clipMeta.notes.size(), dfo.unknown.size());
	for (const std::string& w : warnings)
		std::fprintf(stderr, "warning: %s\n", w.c_str());
	return 0;
}

} // namespace

int main(int argc, char** argv)
{
	if (argc >= 2 && std::strcmp(argv[1], "dfo-inspect") == 0)
		return RunDfoInspect(argc, argv);

	if (argc < 2 || std::strcmp(argv[1], "level") != 0)
	{
		std::fprintf(stderr,
					 "usage: df3convert level --in <level/src/map> --out <map.dfw> "
					 "[--lods 1..4] [--weld-angle <deg>] [--lm-density <units_per_texel>] [--no-auto-uv1]\n"
					 "       df3convert dfo-inspect <file.dfo> [--profile DF3|DF2|DF1|any]\n");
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
			opt.lodLevels = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
			if (opt.lodLevels == 0)
				opt.lodLevels = 1;
		}
		else if (std::strcmp(argv[i], "--lm-density") == 0 && i + 1 < argc)
		{
			char* end = nullptr;
			const float d = std::strtof(argv[++i], &end);
			if (!end || *end != '\0' || d <= 0.0f)
			{
				std::fprintf(stderr, "df3convert: --lm-density must be > 0\n");
				return 2;
			}
			opt.lightmapUnitsPerTexel = d;
		}
		else if (std::strcmp(argv[i], "--no-auto-uv1") == 0)
		{
			opt.autoPackLightmapUv1 = false;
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

	std::printf("df3convert: wrote %s (clusters=%u verts=%u tris=%u brushes=%u colMeshes=%u welded=%u lmPages=%u lights=%u hash=%016llx)\n",
				outPath.c_str(), stats.outputClusters, stats.outputVertices, stats.outputTriangles,
				stats.outputColBrushes, stats.outputColMeshes, stats.weldedNormals,
				stats.autoPackedPages, stats.lightsCount,
				(unsigned long long)world.info.geometryHash);
	return 0;
}
