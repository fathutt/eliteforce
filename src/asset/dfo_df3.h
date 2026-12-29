/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_ASSET_DFO_DF3_H
#define DF3_ASSET_DFO_DF3_H

// DF3 profile ("DF3"\x01) extensions to the shared .dfo 2.0 container
// (MDL-13 / FMT-MIDDLE, docs/SHARED/DF-Shared-DFO-Format.md).
//
// Zero engine dependencies: shared by df3 runtime, df3convert, and unit tests.
// Every DF3-specific chunk is stored as a standard chunk inside the shared
// .dfo 2.0 container (carried verbatim in DfoAsset::unknown by DF1/DF2 tools):
//
//   SKIN  v1: vertex skinning (per-mesh weight mode 0/1/2/4 influences per
//             vertex, u16 joint indices + f32 weights) and optional per-node
//             column-major 4x4 inverse bind matrices (16 f32 per NODE).
//   TANG  v1: precomputed MikkTSpace vertex tangents (f32[4] xyz + +/-1 sign)
//             per mesh.
//   SUBT  v1: submesh hierarchy & visibility/dismemberment tree (name, parent,
//             flags: default-off / no-descendants, dominant skeleton node).
//   SKEL  v1: external named skeleton reference, uniform scale, and optional
//             per-node rest uniform scales (separates shared skeletons like the
//             75-bone humanoid from mesh files and preserves non-unit bone rest
//             scales such as model_root=0.64).
//   DF3C  v1/v2: DF3 clip metadata (loopFrame, clip flags, timed text notes;
//                v2 adds clip totalDelta and per-frame bounds/radius/delta).
//   VARS  v1: skin/material & visibility variants (from KHR_materials_variants
//             and df3_off_variants: per-variant material overrides and hidden
//             SUBT submeshes).
//   MRPH  v1: GPU morph targets / blendshapes (per-mesh named sparse vertex
//             position+normal deltas applied before GPU skinning in
//             gen_vert.tmpl, MDL-17).
//
// All chunk payloads are little-endian and begin with u32 version (1).
// Unknown versions, unknown flag bits, duplicate DF3 chunks, or cross-chunk
// count/index mismatches against GEOS/NODE are refused loudly.

#include "dfo.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace dfo_df3
{

constexpr char kProfile[4] = "DF3";
constexpr uint8_t kProfileRev = 1;
constexpr float kMetresPerUnit = 0.0254f;
constexpr uint8_t kUpAxis = 2;      // Z up
constexpr uint8_t kForwardAxis = 0; // X forward
constexpr uint8_t kRightAxis = 1;   // Y left/right

constexpr uint32_t kChunkSkin = DF2DFO_ID('S', 'K', 'I', 'N');
constexpr uint32_t kChunkTang = DF2DFO_ID('T', 'A', 'N', 'G');
constexpr uint32_t kChunkSubt = DF2DFO_ID('S', 'U', 'B', 'T');
constexpr uint32_t kChunkSkel = DF2DFO_ID('S', 'K', 'E', 'L');
constexpr uint32_t kChunkClip = DF2DFO_ID('D', 'F', '3', 'C');
constexpr uint32_t kChunkVars = DF2DFO_ID('V', 'A', 'R', 'S');
constexpr uint32_t kChunkMrph = DF2DFO_ID('M', 'R', 'P', 'H');

constexpr uint32_t kSkinVersion = 1;
constexpr uint32_t kTangVersion = 1;
constexpr uint32_t kSubtVersion = 1;
constexpr uint32_t kSkelVersion = 1;
constexpr uint32_t kClipVersion = 1;
constexpr uint32_t kClipVersionFrameMeta = 2;
constexpr uint32_t kVarsVersion = 1;
constexpr uint32_t kMrphVersion = 1;

// Modern ceilings (NO-95) bounding malformed inputs against OOM.
constexpr uint32_t kMaxSubtreeNodes = 512;
constexpr uint32_t kMaxClipNotes = 1024;
constexpr uint32_t kMaxClipFrames = 65536;
constexpr uint32_t kMaxVariants = 256;
constexpr uint32_t kMaxVariantOverrides = 4096;
constexpr uint32_t kMaxMorphTargetsPerMesh = 128;
constexpr uint32_t kMaxStringBytes = 4096;

// SUBT flags (surface visibility / dismemberment).
constexpr uint32_t kSubtDefaultOff = 1u << 0;
constexpr uint32_t kSubtNoDescendants = 1u << 1;
constexpr uint32_t kSubtKnownFlags = kSubtDefaultOff | kSubtNoDescendants;

// DF3C clip flags.
constexpr uint32_t kClipLoop = 1u << 0;
constexpr uint32_t kClipBackwards = 1u << 1;
constexpr uint32_t kClipRoff = 1u << 2;
constexpr uint32_t kClipKnownFlags = kClipLoop | kClipBackwards | kClipRoff;

// SKEL flags (MDL-15).
// kSkelCanonicalAxes marks native DF3 skeletons authored in canonical axes
// (+X forward, +Y left, +Z up) so bone bolts do not apply the legacy Ghoul2
// +90 deg Z axis adjustment in tr_dfo.cpp::EvaluateBoltLocal.
constexpr uint32_t kSkelCanonicalAxes = 1u << 0;
constexpr uint32_t kSkelKnownFlags = kSkelCanonicalAxes;

// Per-mesh skinning data aligned 1:1 with DfoAsset::geosets[g][m].
// weightCount is 0 (unskinned / rigid to mesh.node), 1, 2, or 4.
struct MeshSkin
{
	uint8_t weightCount = 0;
	std::vector<uint16_t> joints; // weightCount * nv indices into DfoAsset::nodes
	std::vector<float> weights;   // weightCount * nv weights summing to 1.0 per vertex
};

struct SkinData
{
	// Either empty or 16 * DfoAsset::nodes.size() floats (column-major 4x4 IBMs).
	std::vector<float> inverseBindMatrices;
	std::vector<std::vector<MeshSkin>> geosets;

	bool Empty() const { return inverseBindMatrices.empty() && geosets.empty(); }
};

// Per-mesh MikkTSpace tangents aligned 1:1 with DfoAsset::geosets[g][m].
// Empty vector means this mesh has no tangents; otherwise 4 * nv floats (xyz, +/-1).
struct TangentData
{
	std::vector<std::vector<std::vector<float>>> geosets;

	bool Empty() const { return geosets.empty(); }
};

// Submesh hierarchy node for visibility toggling and dismemberment.
struct SubtreeNode
{
	std::string name;
	int32_t parent = -1;
	uint32_t flags = 0;
	int32_t dominantNode = -1; // -1 or index into DfoAsset::nodes
};

struct SubtreeData
{
	std::vector<SubtreeNode> nodes;

	bool Empty() const { return nodes.empty(); }
};

// External named skeleton reference (separates shared skeletons from meshes)
// and optional per-node rest uniform scales (empty => all 1.0f, or nodes.size()).
struct SkeletonRef
{
	std::string name;
	float scale = 1.0f;
	uint32_t flags = 0;
	std::vector<float> nodeScales;

	bool Empty() const { return name.empty() && scale == 1.0f && flags == 0 && nodeScales.empty(); }
};

// Material & visibility variant (from KHR_materials_variants + df3_off_variants).
struct VariantMaterialOverride
{
	uint32_t mesh = 0;     // mesh slot index in geoset[g]
	uint32_t surface = 0;  // surface index in geoset[g][mesh]
	int32_t material = -1; // index into DfoAsset::materials (-1 = none)
};

struct VariantDef
{
	std::string name;
	std::vector<VariantMaterialOverride> materials;
	std::vector<uint32_t> hiddenSubtrees; // indices into SubtreeData::nodes
};

struct VariantData
{
	std::vector<VariantDef> variants;

	bool Empty() const { return variants.empty(); }
};

// Timed text note in a DF3 clip (ROFF v2 sound/effect/USE notes, etc.).
struct ClipNote
{
	float time = 0.0f;
	std::string text;
};

// Per-frame clip bounds and root motion delta (DF3C v2, MDL-03).
struct ClipFrameMeta
{
	float boundsMin[3] = { 0.0f, 0.0f, 0.0f };
	float boundsMax[3] = { 0.0f, 0.0f, 0.0f };
	float radius = 0.0f;
	float delta[3] = { 0.0f, 0.0f, 0.0f };
};

struct ClipMeta
{
	int32_t loopFrame = -1;
	uint32_t flags = 0;
	std::vector<ClipNote> notes;
	float totalDelta[3] = { 0.0f, 0.0f, 0.0f };
	bool hasTotalDelta = false;
	std::vector<ClipFrameMeta> frameMeta;

	bool Empty() const
	{
		return loopFrame == -1 && flags == 0 && notes.empty() && !hasTotalDelta && frameMeta.empty();
	}
};

// Sparse vertex morph target delta (MDL-17 MRPH v1).
struct MorphDelta
{
	uint32_t vertex = 0;                // index into DfoMesh vertex array [0, nv)
	float dp[3] = { 0.0f, 0.0f, 0.0f }; // position delta in DF3 units
	float dn[3] = { 0.0f, 0.0f, 0.0f }; // normal delta
};

struct MorphTarget
{
	std::string name;
	float defaultWeight = 0.0f;
	std::vector<MorphDelta> deltas; // sparse non-zero deltas sorted strictly by vertex
};

struct MeshMorphs
{
	std::vector<MorphTarget> targets;

	bool Empty() const { return targets.empty(); }
};

struct MorphData
{
	// Aligned 1:1 with DfoAsset::geosets[g][m].
	std::vector<std::vector<MeshMorphs>> geosets;

	bool Empty() const { return geosets.empty(); }
};

struct Extension
{
	SkinData skin;
	TangentData tangents;
	SubtreeData subtree;
	SkeletonRef skeleton;
	ClipMeta clipMeta;
	VariantData variants;
	MorphData morphs;
};

// Initialise DF3 profile ("DF3"\x01) and coordinate frame defaults on a DfoAsset.
void InitModelDefaults(DfoAsset& dfo);
void InitClipDefaults(DfoAsset& dfo);

// True if `id` is one of the DF3 extension FourCCs above.
bool IsDf3Chunk(uint32_t id);

// Validate DF3 extension data against the base DfoAsset structure.
bool ValidateExtension(const DfoAsset& dfo, const Extension& ext, std::string& err);

// Write a DF3-profile .dfo 2.0 file with all non-empty DF3 extension chunks.
// Preserves any non-DF3 unknown chunks already in `dfo.unknown`.
bool Write(const DfoAsset& dfo, const Extension& ext, std::vector<uint8_t>& out, std::string& err);

// Read a DF3-profile .dfo 2.0 file, decode & validate all DF3 extension chunks,
// and emit warnings (including `sourceName` if non-null) for any remaining
// unknown chunks (BIBLE-30 / FMT-MIDDLE).
bool Read(const uint8_t* pData, size_t size, DfoAsset& dfo, Extension& ext, std::vector<std::string>& warnings,
		  std::string& err, const char* sourceName = nullptr);

// Fast INFO-only read requiring profile "DF3" rev <= kProfileRev.
bool ReadInfo(const uint8_t* pData, size_t size, uint32_t& compilerVersion, uint64_t& sourceHash);

} // namespace dfo_df3

#endif // DF3_ASSET_DFO_DF3_H
