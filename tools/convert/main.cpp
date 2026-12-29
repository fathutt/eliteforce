/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// df3convert: permanent source -> runtime asset compiler for DF3.
// Zero retail BSP/model code: compiles level sources -> .dfw and model/clip/ROFF
// .glb sources -> .dfo 2.0 ("DF3"\x01).
//
// Usage:
//   df3convert level --in <level/src/map> --out <map.dfw>
//                    [--lods 1..4] [--weld-angle <deg>] [--lm-density <units_per_texel>] [--no-auto-uv1]
//   df3convert model --in <model.glb> --out <model.dfo>
//                    [--lod1 <p>] [--lod2 <p>] [--lod3 <p>] [--no-auto-lods] [--clip-out-dir <dir>]
//   df3convert clip  --in <file.anim.glb> --out <clip.dfo | out_dir>
//   df3convert models   --in <data_dir> [--out <out_dir>] [--force] [--quiet]
//   df3convert texture  --in <file.png> --out <file.ktx2> [--format auto|bc7-srgb|bc7-unorm|bc5|bc4|rgba8-srgb|rgba8-unorm]
//                       [--quality fast|default|high] [--no-mipmaps] [--zstd]
//   df3convert textures --in <data_dir> [--out <out_dir>] [--force] [--quiet]
//                       [--format auto|...] [--quality fast|default|high] [--no-mipmaps] [--jobs N] [--zstd]
//   df3convert dfo-inspect <file.dfo> [--profile DF3|DF2|DF1|any]

#include "src/asset/dfo.h"
#include "src/asset/dfo_df3.h"
#include "src/asset/dfnav.h"
#include "src/asset/dfmap.h"
#include "tools/convert/floorplan_build.h"
#include "tools/convert/level_compile.h"
#include "tools/convert/model_compile.h"
#include "tools/convert/nav_build.h"
#include "tools/convert/texture_compile.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace
{

bool ReadFileBytes(const fs::path& path, std::vector<uint8_t>& out, std::string& err)
{
	std::ifstream f(path, std::ios::binary | std::ios::ate);
	if (!f)
		return err = "cannot open " + path.string(), false;
	const std::streamoff sz = f.tellg();
	if (sz < 0)
		return err = "cannot stat " + path.string(), false;
	out.resize((size_t)sz);
	f.seekg(0, std::ios::beg);
	if (sz > 0 && !f.read((char*)out.data(), sz))
		return err = "read error on " + path.string(), false;
	return true;
}

bool WriteFileBytes(const fs::path& path, const std::vector<uint8_t>& bytes, std::string& err)
{
	std::error_code ec;
	if (path.has_parent_path())
		fs::create_directories(path.parent_path(), ec);
	std::ofstream f(path, std::ios::binary | std::ios::trunc);
	if (!f)
		return err = "cannot create " + path.string(), false;
	if (!bytes.empty() && !f.write((const char*)bytes.data(), (std::streamsize)bytes.size()))
		return err = "write error on " + path.string(), false;
	return true;
}

bool IsUpToDateDfo(const fs::path& path, uint32_t expectedCompilerVer, uint64_t expectedHash)
{
	std::vector<uint8_t> bytes;
	std::string err;
	if (!ReadFileBytes(path, bytes, err))
		return false;
	uint32_t ver = 0;
	uint64_t hash = 0;
	if (!dfo_df3::ReadInfo(bytes.data(), bytes.size(), ver, hash))
		return false;
	return ver == expectedCompilerVer && hash == expectedHash;
}

bool EndsWith(const std::string& s, const std::string& suffix)
{
	return s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool IsLodFilename(const std::string& filename)
{
	for (int k = 1; k <= 9; ++k)
	{
		if (EndsWith(filename, ".lod" + std::to_string(k) + ".glb"))
			return true;
	}
	return false;
}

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

	std::vector<uint8_t> bytes;
	std::string err;
	if (!ReadFileBytes(path, bytes, err) || bytes.empty())
	{
		std::fprintf(stderr, "df3convert: %s\n", err.empty() ? "empty file" : err.c_str());
		return 1;
	}

	DfoAsset dfo;
	dfo_df3::Extension ext;
	std::vector<std::string> warnings;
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
				"tris=%zu points=%zu tracks=%zu markers=%zu skin=%d tang=%d subt=%zu skel='%s' vars=%zu notes=%zu "
				"unknown=%zu\n",
				path.c_str(), (unsigned)DF2DFO_MAJOR, (unsigned)dfo.minor, dfo.profile.c_str(),
				(unsigned)dfo.profileRev, dfo.bClip ? "clip" : "model", (double)dfo.metresPerUnit, dfo.nodes.size(),
				dfo.materials.size(), dfo.geosets.size(), totalMeshes, totalVerts, totalTris, dfo.points.size(),
				dfo.clip.tracks.size(), dfo.clip.markers.size(), ext.skin.Empty() ? 0 : 1,
				ext.tangents.Empty() ? 0 : 1, ext.subtree.nodes.size(), ext.skeleton.name.c_str(),
				ext.variants.variants.size(), ext.clipMeta.notes.size(), dfo.unknown.size());
	for (const std::string& w : warnings)
		std::fprintf(stderr, "warning: %s\n", w.c_str());
	return 0;
}

int RunModel(int argc, char** argv)
{
	std::string inPath, outPath, clipOutDir;
	std::string lodPaths[3];
	bool autoLods = true;

	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--in") == 0 && i + 1 < argc)
			inPath = argv[++i];
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			outPath = argv[++i];
		else if (std::strcmp(argv[i], "--lod1") == 0 && i + 1 < argc)
			lodPaths[0] = argv[++i];
		else if (std::strcmp(argv[i], "--lod2") == 0 && i + 1 < argc)
			lodPaths[1] = argv[++i];
		else if (std::strcmp(argv[i], "--lod3") == 0 && i + 1 < argc)
			lodPaths[2] = argv[++i];
		else if (std::strcmp(argv[i], "--clip-out-dir") == 0 && i + 1 < argc)
			clipOutDir = argv[++i];
		else if (std::strcmp(argv[i], "--no-auto-lods") == 0)
			autoLods = false;
		else
		{
			std::fprintf(stderr, "df3convert model: unknown argument '%s'\n", argv[i]);
			return 2;
		}
	}
	if (inPath.empty() || outPath.empty())
	{
		std::fprintf(stderr,
					 "usage: df3convert model --in <model.glb> --out <model.dfo> [--lod1..3 <p>] [--no-auto-lods] "
					 "[--clip-out-dir <dir>]\n");
		return 2;
	}

	std::vector<fs::path> inputs;
	inputs.push_back(inPath);
	const fs::path inP(inPath);
	const std::string stem = inP.stem().string();
	const fs::path dir = inP.parent_path();
	for (int k = 1; k <= 3; ++k)
	{
		if (!lodPaths[k - 1].empty())
		{
			inputs.push_back(lodPaths[k - 1]);
		}
		else if (autoLods)
		{
			const fs::path cand = dir / (stem + ".lod" + std::to_string(k) + ".glb");
			if (fs::exists(cand))
				inputs.push_back(cand);
		}
	}

	std::vector<std::vector<uint8_t>> glbs(inputs.size());
	std::string err;
	for (size_t i = 0; i < inputs.size(); ++i)
	{
		if (!ReadFileBytes(inputs[i], glbs[i], err))
		{
			std::fprintf(stderr, "df3convert model: %s\n", err.c_str());
			return 1;
		}
	}

	DfoAsset dfo;
	dfo_df3::Extension ext;
	std::vector<df3convert::CompiledClip> embeddedClips;
	std::vector<std::string> notes;
	if (!df3convert::CompileModelGlbs(glbs, dfo, ext, embeddedClips, notes, err))
	{
		std::fprintf(stderr, "df3convert model: compile failed on %s: %s\n", inPath.c_str(), err.c_str());
		return 1;
	}

	std::vector<uint8_t> outBytes;
	if (!dfo_df3::Write(dfo, ext, outBytes, err) || !WriteFileBytes(outPath, outBytes, err))
	{
		std::fprintf(stderr, "df3convert model: write failed: %s\n", err.c_str());
		return 1;
	}

	// Write any embedded clips (e.g. animated MD3).
	const fs::path outP(outPath);
	const fs::path clipDir = clipOutDir.empty() ? outP.parent_path() : fs::path(clipOutDir);
	const std::string outStem = outP.stem().string();
	for (size_t ci = 0; ci < embeddedClips.size(); ++ci)
	{
		const auto& cc = embeddedClips[ci];
		const fs::path cp = (embeddedClips.size() == 1)
								? (clipDir / (outStem + ".clip.dfo"))
								: (clipDir / (outStem + "__" + cc.fileStem + ".dfo"));
		std::vector<uint8_t> cb;
		if (!dfo_df3::Write(cc.dfo, cc.ext, cb, err) || !WriteFileBytes(cp, cb, err))
		{
			std::fprintf(stderr, "df3convert model: embedded clip write failed: %s\n", err.c_str());
			return 1;
		}
	}

	std::printf("df3convert model: wrote %s (lods=%zu nodes=%zu mats=%zu points=%zu subt=%zu vars=%zu clips=%zu)\n",
				outPath.c_str(), dfo.geosets.size(), dfo.nodes.size(), dfo.materials.size(), dfo.points.size(),
				ext.subtree.nodes.size(), ext.variants.variants.size(), embeddedClips.size());
	for (const std::string& n : notes)
		std::fprintf(stderr, "note: %s\n", n.c_str());
	return 0;
}

int RunClip(int argc, char** argv)
{
	std::string inPath, outPath;
	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--in") == 0 && i + 1 < argc)
			inPath = argv[++i];
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			outPath = argv[++i];
		else
		{
			std::fprintf(stderr, "df3convert clip: unknown argument '%s'\n", argv[i]);
			return 2;
		}
	}
	if (inPath.empty() || outPath.empty())
	{
		std::fprintf(stderr, "usage: df3convert clip --in <file.anim.glb> --out <clip.dfo | out_dir>\n");
		return 2;
	}

	std::vector<uint8_t> glb;
	std::string err;
	if (!ReadFileBytes(inPath, glb, err))
	{
		std::fprintf(stderr, "df3convert clip: %s\n", err.c_str());
		return 1;
	}

	std::vector<df3convert::CompiledClip> clips;
	std::vector<std::string> notes;
	if (!df3convert::CompileClipGlb(glb, clips, notes, err))
	{
		std::fprintf(stderr, "df3convert clip: compile failed on %s: %s\n", inPath.c_str(), err.c_str());
		return 1;
	}

	const bool singleFileOut = EndsWith(outPath, ".dfo");
	if (singleFileOut && clips.size() > 1)
	{
		std::fprintf(stderr, "df3convert clip: %s contains %zu clips; --out must be a directory\n", inPath.c_str(),
					 clips.size());
		return 1;
	}

	for (const auto& cc : clips)
	{
		const fs::path dst = singleFileOut ? fs::path(outPath) : (fs::path(outPath) / (cc.fileStem + ".dfo"));
		std::vector<uint8_t> bytes;
		if (!dfo_df3::Write(cc.dfo, cc.ext, bytes, err) || !WriteFileBytes(dst, bytes, err))
		{
			std::fprintf(stderr, "df3convert clip: write failed on %s: %s\n", dst.string().c_str(), err.c_str());
			return 1;
		}
	}

	std::printf("df3convert clip: wrote %zu clip(s) from %s -> %s\n", clips.size(), inPath.c_str(), outPath.c_str());
	for (const std::string& n : notes)
		std::fprintf(stderr, "note: %s\n", n.c_str());
	return 0;
}

int RunModelsBatch(int argc, char** argv)
{
	std::string inRoot, outRoot;
	bool force = false;
	bool quiet = false;

	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--in") == 0 && i + 1 < argc)
			inRoot = argv[++i];
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			outRoot = argv[++i];
		else if (std::strcmp(argv[i], "--force") == 0)
			force = true;
		else if (std::strcmp(argv[i], "--quiet") == 0)
			quiet = true;
		else
		{
			std::fprintf(stderr, "df3convert models: unknown argument '%s'\n", argv[i]);
			return 2;
		}
	}
	if (inRoot.empty())
	{
		std::fprintf(stderr, "usage: df3convert models --in <data_dir> [--out <out_dir>] [--force] [--quiet]\n");
		return 2;
	}
	if (outRoot.empty())
		outRoot = inRoot;

	const auto t0 = std::chrono::steady_clock::now();
	const fs::path inBase(inRoot);
	const fs::path outBase(outRoot);

	std::vector<fs::path> modelGlbs;
	std::vector<fs::path> animGlbs;

	std::error_code ec;
	for (auto it = fs::recursive_directory_iterator(inBase, ec); !ec && it != fs::recursive_directory_iterator();
		 it.increment(ec))
	{
		if (!it->is_regular_file())
			continue;
		const fs::path p = it->path();
		if (p.extension() != ".glb")
			continue;
		// Skip level geometry sources (level/src/<map>/*.glb).
		const fs::path rel = fs::relative(p, inBase, ec);
		bool isLevel = false;
		for (const auto& part : rel)
		{
			if (part == "level")
			{
				isLevel = true;
				break;
			}
		}
		if (isLevel)
			continue;

		const std::string fname = p.filename().string();
		if (EndsWith(fname, ".anim.glb"))
			animGlbs.push_back(p);
		else if (!IsLodFilename(fname))
			modelGlbs.push_back(p);
	}
	std::sort(modelGlbs.begin(), modelGlbs.end());
	std::sort(animGlbs.begin(), animGlbs.end());

	size_t modelsOk = 0, modelsSkipped = 0, embeddedClipCount = 0;
	size_t clipsOk = 0, clipsSkipped = 0, roffsOk = 0, roffsSkipped = 0;
	size_t failed = 0;
	size_t totalNotes = 0;

	// 1. Compile all models (+ auto-discovered .lod1..3.glb).
	for (const fs::path& src : modelGlbs)
	{
		const fs::path rel = fs::relative(src, inBase);
		fs::path dst = outBase / rel;
		dst.replace_extension(".dfo");

		std::vector<fs::path> inputs;
		inputs.push_back(src);
		const std::string stem = src.stem().string();
		for (int k = 1; k <= 3; ++k)
		{
			const fs::path lod = src.parent_path() / (stem + ".lod" + std::to_string(k) + ".glb");
			if (fs::exists(lod))
				inputs.push_back(lod);
		}

		std::vector<std::vector<uint8_t>> glbs(inputs.size());
		std::string err;
		uint64_t hash = df2Dfo_HashStart();
		bool readOk = true;
		for (size_t i = 0; i < inputs.size(); ++i)
		{
			if (!ReadFileBytes(inputs[i], glbs[i], err))
			{
				readOk = false;
				break;
			}
			hash = df2Dfo_Hash(hash, glbs[i].data(), glbs[i].size());
		}
		if (!readOk)
		{
			std::fprintf(stderr, "FAIL model %s: %s\n", rel.string().c_str(), err.c_str());
			++failed;
			continue;
		}

		if (!force && IsUpToDateDfo(dst, df3convert::kModelCompilerVersion, hash))
		{
			++modelsSkipped;
			continue;
		}

		DfoAsset dfo;
		dfo_df3::Extension ext;
		std::vector<df3convert::CompiledClip> embedded;
		std::vector<std::string> notes;
		if (!df3convert::CompileModelGlbs(glbs, dfo, ext, embedded, notes, err))
		{
			std::fprintf(stderr, "FAIL model %s: %s\n", rel.string().c_str(), err.c_str());
			++failed;
			continue;
		}
		totalNotes += notes.size();

		std::vector<uint8_t> bytes;
		if (!dfo_df3::Write(dfo, ext, bytes, err) || !WriteFileBytes(dst, bytes, err))
		{
			std::fprintf(stderr, "FAIL write %s: %s\n", dst.string().c_str(), err.c_str());
			++failed;
			continue;
		}

		bool embOk = true;
		for (const auto& cc : embedded)
		{
			const fs::path cp = (embedded.size() == 1)
									? (dst.parent_path() / (stem + ".clip.dfo"))
									: (dst.parent_path() / (stem + "__" + cc.fileStem + ".dfo"));
			std::vector<uint8_t> cb;
			if (!dfo_df3::Write(cc.dfo, cc.ext, cb, err) || !WriteFileBytes(cp, cb, err))
			{
				std::fprintf(stderr, "FAIL write embedded clip %s: %s\n", cp.string().c_str(), err.c_str());
				embOk = false;
				break;
			}
			++embeddedClipCount;
		}
		if (!embOk)
		{
			++failed;
			continue;
		}
		++modelsOk;
	}

	// 2. Compile all clip libraries (.anim.glb in model/) and ROFFs (.anim.glb in script/).
	for (const fs::path& src : animGlbs)
	{
		const fs::path rel = fs::relative(src, inBase);
		std::vector<uint8_t> glb;
		std::string err;
		if (!ReadFileBytes(src, glb, err))
		{
			std::fprintf(stderr, "FAIL clip %s: %s\n", rel.string().c_str(), err.c_str());
			++failed;
			continue;
		}

		const uint64_t hash = df2Dfo_Hash(df2Dfo_HashStart(), glb.data(), glb.size());
		const bool isRoff = df3convert::IsRoffGlb(glb);
		const std::string fname = src.filename().string();
		const std::string baseStem = fname.substr(0, fname.size() - std::strlen(".anim.glb"));

		if (isRoff)
		{
			const fs::path dst = (outBase / rel).parent_path() / (baseStem + ".dfo");
			if (!force && IsUpToDateDfo(dst, df3convert::kClipCompilerVersion, hash))
			{
				++roffsSkipped;
				continue;
			}
			std::vector<df3convert::CompiledClip> clips;
			std::vector<std::string> notes;
			if (!df3convert::CompileClipGlb(glb, clips, notes, err) || clips.size() != 1)
			{
				std::fprintf(stderr, "FAIL roff %s: %s\n", rel.string().c_str(), err.c_str());
				++failed;
				continue;
			}
			totalNotes += notes.size();
			std::vector<uint8_t> bytes;
			if (!dfo_df3::Write(clips[0].dfo, clips[0].ext, bytes, err) || !WriteFileBytes(dst, bytes, err))
			{
				std::fprintf(stderr, "FAIL write roff %s: %s\n", dst.string().c_str(), err.c_str());
				++failed;
				continue;
			}
			++roffsOk;
			continue;
		}

		// Skeleton clip library -> <parent>/<baseStem>.clips/<clip_stem>.dfo
		const fs::path clipDir = (outBase / rel).parent_path() / (baseStem + ".clips");
		// Fast incremental check: if clips/ exists and its first .dfo matches compilerVersion + sourceHash, skip.
		if (!force && fs::is_directory(clipDir))
		{
			bool foundMatch = false;
			for (const auto& entry : fs::directory_iterator(clipDir))
			{
				if (entry.is_regular_file() && entry.path().extension() == ".dfo")
				{
					foundMatch = IsUpToDateDfo(entry.path(), df3convert::kClipCompilerVersion, hash);
					break;
				}
			}
			if (foundMatch)
			{
				++clipsSkipped;
				continue;
			}
		}

		std::vector<df3convert::CompiledClip> clips;
		std::vector<std::string> notes;
		if (!df3convert::CompileClipGlb(glb, clips, notes, err))
		{
			std::fprintf(stderr, "FAIL anim %s: %s\n", rel.string().c_str(), err.c_str());
			++failed;
			continue;
		}
		totalNotes += notes.size();

		bool allWrote = true;
		for (const auto& cc : clips)
		{
			const fs::path dst = clipDir / (cc.fileStem + ".dfo");
			std::vector<uint8_t> bytes;
			if (!dfo_df3::Write(cc.dfo, cc.ext, bytes, err) || !WriteFileBytes(dst, bytes, err))
			{
				std::fprintf(stderr, "FAIL write clip %s: %s\n", dst.string().c_str(), err.c_str());
				allWrote = false;
				break;
			}
			++clipsOk;
		}
		if (!allWrote)
			++failed;
	}

	const double elapsed =
		std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	if (!quiet || failed > 0)
	{
		std::printf("df3convert models: models=%zu (skip=%zu, embClips=%zu) clips=%zu (libSkip=%zu) roffs=%zu "
					"(skip=%zu) notes=%zu failed=%zu time=%.2fs\n",
					modelsOk, modelsSkipped, embeddedClipCount, clipsOk, clipsSkipped, roffsOk, roffsSkipped,
					totalNotes, failed, elapsed);
	}
	return failed == 0 ? 0 : 1;
}

int RunNav(int argc, char** argv)
{
	std::string inPath, outPath;
	df3convert::NavBuildOptions opt;
	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--in") == 0 && i + 1 < argc)
			inPath = argv[++i];
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			outPath = argv[++i];
		else
		{
			std::fprintf(stderr, "df3convert nav: unknown argument '%s'\n", argv[i]);
			return 2;
		}
	}
	if (inPath.empty() || outPath.empty())
	{
		std::fprintf(stderr, "usage: df3convert nav --in <map.dfw> --out <map.dfnav>\n");
		return 2;
	}

	const auto t0 = std::chrono::steady_clock::now();
	dfw::World world;
	std::vector<std::string> warnings;
	std::string err;
	if (!dfw::ReadFile(inPath, world, err, &warnings))
	{
		std::fprintf(stderr, "df3convert nav: read %s failed: %s\n", inPath.c_str(), err.c_str());
		return 1;
	}

	dtNavMesh mesh;
	df3convert::NavBuildStats stats;
	if (!df3convert::BuildNavMeshFromWorld(world, opt, mesh, &stats, err))
	{
		std::fprintf(stderr, "df3convert nav: build failed: %s\n", err.c_str());
		return 1;
	}

	std::vector<uint8_t> bytes;
	if (!dfnav::Write(mesh, bytes, err) || !WriteFileBytes(outPath, bytes, err))
	{
		std::fprintf(stderr, "df3convert nav: write failed: %s\n", err.c_str());
		return 1;
	}

	const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	std::printf("df3convert nav: wrote %s (brushes=%u colMeshes=%u tris=%u grid=%ux%u tiles=%u polys=%u verts=%u "
				"bytes=%zu time=%.2fs)\n",
				outPath.c_str(), stats.inputBrushes, stats.inputColMeshes, stats.inputTriangles, stats.tileGridX,
				stats.tileGridY, stats.builtTiles, stats.totalPolys, stats.totalVerts, bytes.size(), elapsed);
	return 0;
}

bool ParseTextureQualityArg(const char* arg, df3convert::TextureQuality& outQuality)
{
	if (std::strcmp(arg, "fast") == 0)
	{
		outQuality = df3convert::TextureQuality::Fast;
		return true;
	}
	if (std::strcmp(arg, "default") == 0)
	{
		outQuality = df3convert::TextureQuality::Default;
		return true;
	}
	if (std::strcmp(arg, "high") == 0)
	{
		outQuality = df3convert::TextureQuality::High;
		return true;
	}
	return false;
}

int RunTexture(int argc, char** argv)
{
	std::string inPath, outPath;
	df3convert::TextureCompileOptions opt;
	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--in") == 0 && i + 1 < argc)
			inPath = argv[++i];
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			outPath = argv[++i];
		else if (std::strcmp(argv[i], "--format") == 0 && i + 1 < argc)
		{
			if (!df3convert::ParseVkFormatName(argv[++i], opt.forcedVkFormat))
			{
				std::fprintf(stderr, "df3convert texture: unknown --format '%s'\n", argv[i]);
				return 2;
			}
		}
		else if (std::strcmp(argv[i], "--quality") == 0 && i + 1 < argc)
		{
			if (!ParseTextureQualityArg(argv[++i], opt.quality))
			{
				std::fprintf(stderr, "df3convert texture: --quality must be fast|default|high\n");
				return 2;
			}
		}
		else if (std::strcmp(argv[i], "--no-mipmaps") == 0)
			opt.generateMipmaps = false;
		else if (std::strcmp(argv[i], "--zstd") == 0)
			opt.useZstd = true;
		else if (std::strcmp(argv[i], "--quiet") == 0)
			opt.quiet = true;
		else
		{
			std::fprintf(stderr, "df3convert texture: unknown argument '%s'\n", argv[i]);
			return 2;
		}
	}

	if (inPath.empty() || outPath.empty())
	{
		std::fprintf(stderr,
					 "usage: df3convert texture --in <file.png> --out <file.ktx2>\n"
					 "                          [--format auto|bc7-srgb|bc7-unorm|bc5|bc4|rgba8-srgb|rgba8-unorm]\n"
					 "                          [--quality fast|default|high] [--no-mipmaps] [--zstd] [--quiet]\n");
		return 2;
	}

	const auto t0 = std::chrono::steady_clock::now();
	df3convert::TextureCompileStats stats{};
	std::string err;
	if (!df3convert::CompilePngFileToKtx2(inPath, outPath, inPath, opt, &stats, err))
	{
		std::fprintf(stderr, "df3convert texture: %s\n", err.c_str());
		return 1;
	}

	const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	if (!opt.quiet)
	{
		std::printf("df3convert texture: wrote %s (%ux%u role=%s fmt=%s mips=%u bytes=%zu time=%.2fs)\n",
					outPath.c_str(), stats.width, stats.height, df3convert::TextureRoleName(stats.role),
					df3convert::VkFormatShortName(stats.vkFormat), stats.mipLevels, stats.outputBytes, elapsed);
	}
	return 0;
}

int RunTexturesBatch(int argc, char** argv)
{
	std::string inDir, outDir;
	df3convert::TextureCompileOptions opt;
	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--in") == 0 && i + 1 < argc)
			inDir = argv[++i];
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			outDir = argv[++i];
		else if (std::strcmp(argv[i], "--format") == 0 && i + 1 < argc)
		{
			if (!df3convert::ParseVkFormatName(argv[++i], opt.forcedVkFormat))
			{
				std::fprintf(stderr, "df3convert textures: unknown --format '%s'\n", argv[i]);
				return 2;
			}
		}
		else if (std::strcmp(argv[i], "--quality") == 0 && i + 1 < argc)
		{
			if (!ParseTextureQualityArg(argv[++i], opt.quality))
			{
				std::fprintf(stderr, "df3convert textures: --quality must be fast|default|high\n");
				return 2;
			}
		}
		else if (std::strcmp(argv[i], "--jobs") == 0 && i + 1 < argc)
		{
			opt.jobs = static_cast<uint32_t>(std::strtoul(argv[++i], nullptr, 10));
		}
		else if (std::strcmp(argv[i], "--no-mipmaps") == 0)
			opt.generateMipmaps = false;
		else if (std::strcmp(argv[i], "--zstd") == 0)
			opt.useZstd = true;
		else if (std::strcmp(argv[i], "--force") == 0)
			opt.force = true;
		else if (std::strcmp(argv[i], "--quiet") == 0)
			opt.quiet = true;
		else
		{
			std::fprintf(stderr, "df3convert textures: unknown argument '%s'\n", argv[i]);
			return 2;
		}
	}

	if (inDir.empty())
	{
		std::fprintf(stderr,
					 "usage: df3convert textures --in <data_dir> [--out <out_dir>] [--force] [--quiet]\n"
					 "                           [--format auto|...] [--quality fast|default|high]\n"
					 "                           [--no-mipmaps] [--jobs N] [--zstd]\n");
		return 2;
	}

	const auto t0 = std::chrono::steady_clock::now();
	df3convert::TextureBatchStats stats{};
	std::string err;
	const bool ok = df3convert::ConvertTexturesDirectory(inDir, outDir, opt, stats, err);
	const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
	std::printf("df3convert textures: scanned=%u converted=%u skipped=%u failed=%u bytes=%llu time=%.2fs\n",
				stats.scanned, stats.converted, stats.skipped, stats.failed,
				(unsigned long long)stats.totalOutputBytes, elapsed);
	if (!ok)
	{
		std::fprintf(stderr, "df3convert textures: %s\n", err.c_str());
		return 1;
	}
	return 0;
}

int RunFloorplan(int argc, char** argv)
{
	std::string inPath, navPath, outPath;
	df3convert::FloorplanBuildOptions opt;
	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--in") == 0 && i + 1 < argc)
			inPath = argv[++i];
		else if (std::strcmp(argv[i], "--nav") == 0 && i + 1 < argc)
			navPath = argv[++i];
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			outPath = argv[++i];
		else if (std::strcmp(argv[i], "--floor-gap") == 0 && i + 1 < argc)
			opt.floorGapZ = std::strtof(argv[++i], nullptr);
		else if (std::strcmp(argv[i], "--max-floors") == 0 && i + 1 < argc)
			opt.maxFloors = (uint32_t)std::strtoul(argv[++i], nullptr, 10);
		else if (std::strcmp(argv[i], "--mode") == 0 && i + 1 < argc)
		{
			const char* m = argv[++i];
			if (std::strcmp(m, "2d") == 0)
				opt.mode = df3convert::FloorplanMode::Mode2D;
			else if (std::strcmp(m, "3d") == 0)
				opt.mode = df3convert::FloorplanMode::Mode3D;
			else
			{
				std::fprintf(stderr, "df3convert floorplan: --mode must be 2d or 3d\n");
				return 2;
			}
		}
		else
		{
			std::fprintf(stderr, "df3convert floorplan: unknown argument '%s'\n", argv[i]);
			return 2;
		}
	}

	if (inPath.empty() || outPath.empty())
	{
		std::fprintf(stderr,
					 "usage: df3convert floorplan --in <map.dfw> [--nav <map.dfnav>] --out <map.dfmap>\n"
					 "                            [--floor-gap <units>] [--max-floors <N>] [--mode 2d|3d]\n");
		return 2;
	}

	dfw::World world;
	std::string err;
	if (!dfw::ReadFile(inPath, world, err))
	{
		std::fprintf(stderr, "df3convert floorplan: read dfw failed: %s\n", err.c_str());
		return 1;
	}

	dtNavMesh navMesh;
	const dtNavMesh* navPtr = nullptr;
	if (!navPath.empty())
	{
		if (!dfnav::ReadFile(navPath, navMesh, err))
		{
			std::fprintf(stderr, "df3convert floorplan: read dfnav failed: %s\n", err.c_str());
			return 1;
		}
		navPtr = &navMesh;
	}

	dfmap::Floorplan plan;
	df3convert::FloorplanBuildStats stats;
	if (!df3convert::BuildFloorplanFromWorld(world, navPtr, opt, plan, &stats, err))
	{
		std::fprintf(stderr, "df3convert floorplan: build failed: %s\n", err.c_str());
		return 1;
	}

	const uint32_t outVer = (opt.mode == df3convert::FloorplanMode::Mode2D) ? dfmap::kVersionV1 : dfmap::kVersion;
	if (!dfmap::WriteFile(outPath, plan, err, outVer))
	{
		std::fprintf(stderr, "df3convert floorplan: write failed: %s\n", err.c_str());
		return 1;
	}

	std::printf("df3convert floorplan: wrote %s (v%u src=%s floors=%u verts=%u tris=%u edges=%u markers=%u)\n",
				outPath.c_str(), outVer, stats.usedNavMesh ? "nav" : "colmesh",
				stats.floors, stats.verts, stats.tris, stats.edges, stats.markers);
	return 0;
}

} // namespace

int main(int argc, char** argv)
{
	if (argc >= 2 && std::strcmp(argv[1], "dfo-inspect") == 0)
		return RunDfoInspect(argc, argv);
	if (argc >= 2 && std::strcmp(argv[1], "model") == 0)
		return RunModel(argc, argv);
	if (argc >= 2 && std::strcmp(argv[1], "clip") == 0)
		return RunClip(argc, argv);
	if (argc >= 2 && std::strcmp(argv[1], "models") == 0)
		return RunModelsBatch(argc, argv);
	if (argc >= 2 && std::strcmp(argv[1], "nav") == 0)
		return RunNav(argc, argv);
	if (argc >= 2 && std::strcmp(argv[1], "floorplan") == 0)
		return RunFloorplan(argc, argv);
	if (argc >= 2 && std::strcmp(argv[1], "texture") == 0)
		return RunTexture(argc, argv);
	if (argc >= 2 && std::strcmp(argv[1], "textures") == 0)
		return RunTexturesBatch(argc, argv);

	if (argc < 2 || std::strcmp(argv[1], "level") != 0)
	{
		std::fprintf(stderr,
					 "usage: df3convert level    --in <level/src/map> --out <map.dfw> [--nav-out <map.dfnav>]\n"
					 "                            [--lods 1..4] [--weld-angle <deg>] [--lm-density <units_per_texel>] "
					 "[--no-auto-uv1]\n"
					 "       df3convert nav       --in <map.dfw> --out <map.dfnav>\n"
					 "       df3convert floorplan --in <map.dfw> [--nav <map.dfnav>] --out <map.dfmap> [--mode 2d|3d]\n"
					 "       df3convert model    --in <model.glb> --out <model.dfo> [--lod1..3 <p>] [--no-auto-lods] "
					 "[--clip-out-dir <dir>]\n"
					 "       df3convert clip     --in <file.anim.glb> --out <clip.dfo | out_dir>\n"
					 "       df3convert models   --in <data_dir> [--out <out_dir>] [--force] [--quiet]\n"
					 "       df3convert texture  --in <file.png> --out <file.ktx2> [--format auto|...] [--quality ...]\n"
					 "       df3convert textures --in <data_dir> [--out <out_dir>] [--force] [--quiet] [--jobs N]\n"
					 "       df3convert dfo-inspect <file.dfo> [--profile DF3|DF2|DF1|any]\n");
		return 2;
	}

	std::string inDir, outPath, navOutPath;
	df3convert::CompileOptions opt;
	for (int i = 2; i < argc; ++i)
	{
		if (std::strcmp(argv[i], "--in") == 0 && i + 1 < argc)
			inDir = argv[++i];
		else if (std::strcmp(argv[i], "--out") == 0 && i + 1 < argc)
			outPath = argv[++i];
		else if (std::strcmp(argv[i], "--nav-out") == 0 && i + 1 < argc)
			navOutPath = argv[++i];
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

	if (!navOutPath.empty())
	{
		dtNavMesh navMesh;
		df3convert::NavBuildOptions navOpt;
		df3convert::NavBuildStats navStats;
		std::vector<uint8_t> navBytes;
		if (!df3convert::BuildNavMeshFromWorld(world, navOpt, navMesh, &navStats, err) ||
			!dfnav::Write(navMesh, navBytes, err) || !WriteFileBytes(navOutPath, navBytes, err))
		{
			std::fprintf(stderr, "df3convert: nav build/write failed: %s\n", err.c_str());
			return 1;
		}
		std::printf("df3convert: wrote %s (tiles=%u polys=%u bytes=%zu)\n", navOutPath.c_str(), navStats.builtTiles,
					navStats.totalPolys, navBytes.size());
	}

	std::printf("df3convert: wrote %s (clusters=%u verts=%u tris=%u brushes=%u colMeshes=%u welded=%u lmPages=%u "
				"lights=%u hash=%016llx)\n",
				outPath.c_str(), stats.outputClusters, stats.outputVertices, stats.outputTriangles,
				stats.outputColBrushes, stats.outputColMeshes, stats.weldedNormals, stats.autoPackedPages,
				stats.lightsCount, (unsigned long long)world.info.geometryHash);
	return 0;
}
