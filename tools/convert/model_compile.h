/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_CONVERT_MODEL_COMPILE_H
#define DF3_TOOLS_CONVERT_MODEL_COMPILE_H

// Permanent glTF 2.0 (.glb) -> DF3 .dfo 2.0 ("DF3"\x01) compiler (MDL-04).

#include "src/asset/dfo.h"
#include "src/asset/dfo_df3.h"

#include <cstdint>
#include <string>
#include <vector>

namespace df3convert
{

constexpr uint32_t kModelCompilerVersion = 1;
constexpr uint32_t kClipCompilerVersion = 1;

struct CompiledClip
{
	std::string name;
	std::string fileStem; // lowercase ASCII safe filename stem (no extension)
	DfoAsset dfo;
	dfo_df3::Extension ext;
};

struct ModelCompileOptions
{
	bool computeTangents = true;
	bool optimizeMeshes = true;
};

// Sanitize a clip name into a safe lowercase filename stem (a-z, 0-9, '_', '-').
// Strips a single leading "<level>/" prefix if present (e.g. "yavin1b/FACE_ALERT" -> "face_alert")
// unless `keepPrefix` is true, in which case '/' becomes "__".
std::string SanitizeClipFileStem(const std::string& clipName, bool keepPrefix = false);

// Normalize a retail or migrated skeleton/material path to a canonical lowercase stem.
std::string NormalizeSkeletonName(const std::string& raw);
std::string NormalizeMaterialName(const std::string& raw);

// Compile 1..4 LOD .glb buffers into a single DF3 .dfo 2.0 model.
// If LOD 0 also embeds glTF animations (e.g. animated MD3), they are emitted in
// `outEmbeddedClips` sharing the compiled node hierarchy.
bool CompileModelGlbs(const std::vector<std::vector<uint8_t>>& lodGlbs,
					  DfoAsset& outDfo,
					  dfo_df3::Extension& outExt,
					  std::vector<CompiledClip>& outEmbeddedClips,
					  std::vector<std::string>& notes,
					  std::string& err,
					  const ModelCompileOptions& opt = ModelCompileOptions{});

// Compile a clip library (.anim.glb) or ROFF (.anim.glb with df3_from="rof")
// into 1..N standalone DF3 .dfo 2.0 clips.
bool CompileClipGlb(const std::vector<uint8_t>& glb,
					std::vector<CompiledClip>& outClips,
					std::vector<std::string>& notes,
					std::string& err);

// Detect whether a GLB is a ROFF path (nodes[0].extras.df3_from == "rof").
bool IsRoffGlb(const std::vector<uint8_t>& glb);

} // namespace df3convert

#endif // DF3_TOOLS_CONVERT_MODEL_COMPILE_H
