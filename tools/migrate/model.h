/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_MODEL_H
#define DF3_TOOLS_MIGRATE_MODEL_H

// Models for df3migrate (AMG-01, slice 2): the retail readers. Pure functions
// over bytes, under tests/migrate_test.cpp; they decide nothing, they only say
// what a file holds, and refuse by name what they cannot read.
//
// THE LAYOUTS ARE THE ENGINE'S, READ AND NOT REMEMBERED:
//   .glm, .gla  src/render/common/mdx_format.h (version 6 in both games);
//   .md3        src/core/qfiles.h (version 15);
//   a .gla frame's bone is 14 bytes, a quaternion and a translation, and is
//   unpacked exactly as MC_UnCompressQuat does it (src/core/matcomp.cpp) --
//   the engine uses that one for both games;
//   a vertex's weights are unpacked as G2_GetVertBoneWeight does: ten bits
//   each, the last weight being whatever the others leave of 1.
//
// WHAT A .gla FRAME MEANS, read from G2_TransformBone (tr_ghoul2.cpp): the
// skinning matrix of a bone is its parent's skinning matrix times the frame's
// matrix, Final(c) = Final(p) * Anim(c), and a vertex in the bind pose is moved
// by Final. The bone's pose in model space is then Final(c) * BasePose(c), and
// its pose relative to its parent -- what a glTF node holds -- is
//   BasePose(p)^-1 * Anim(c) * BasePose(c).
// GlaLocal() computes exactly that.

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

namespace df3migrate
{

typedef float Mat34[3][4];

// ---------------------------------------------------------------------------
// .glm -- the Ghoul2 mesh

struct GlmVertex
{
    float pos[3];
    float normal[3];
    float uv[2];
    int numWeights; // 1..4
    uint8_t bone[4]; // into the surface's boneRefs
    float weight[4];
};

struct GlmSurface
{
    std::vector<GlmVertex> verts;
    std::vector<uint32_t> tris; // three a triangle
    std::vector<int> boneRefs;  // into the skeleton
};

struct GlmSurfaceInfo
{
    std::string name;
    uint32_t flags = 0; // G2SURFACEFLAG_*: 1 a bolt, 2 off
    std::string shader;
    int parent = -1;
    std::vector<int> children;
};

struct Glm
{
    std::string name;
    std::string animName; // the skeleton it asks for; "*default" for a one-bone model
    int numBones = 0;
    std::vector<GlmSurfaceInfo> surfaces;      // the hierarchy, the same for every LOD
    std::vector<std::vector<GlmSurface>> lods; // [lod][surface]
};

bool ReadGlm(const uint8_t* pData, size_t size, Glm& out, std::string& err);

// ---------------------------------------------------------------------------
// .gla -- the Ghoul2 skeleton and its frames

struct GlaBone
{
    std::string name;
    uint32_t flags = 0;
    int parent = -1;
    Mat34 basePose;
    Mat34 basePoseInv;
};

struct Gla
{
    std::string name;
    float scale = 0;
    int numFrames = 0;
    std::vector<GlaBone> bones;
    std::vector<uint32_t> index;  // [frame * numBones + bone] -> pool
    std::vector<uint8_t> pool;    // 14 bytes a compressed bone
};

bool ReadGla(const uint8_t* pData, size_t size, Gla& out, std::string& err);

// MC_UnCompressQuat, byte for byte.
void UnCompressQuat(const uint8_t comp[14], Mat34 out);

// The frame's matrix of a bone (Anim above).
void GlaAnim(const Gla& gla, int frame, int bone, Mat34 out);

// The bone's pose relative to its parent in that frame (a glTF node's
// transform); relative to the model for the root.
void GlaLocal(const Gla& gla, int frame, int bone, Mat34 out);

// a * b, as 3x4 affine matrices; and the inverse of a rigid-plus-scale one.
void Mul34(const Mat34 a, const Mat34 b, Mat34 out);
void Inverse34(const Mat34 a, Mat34 out);

// ---------------------------------------------------------------------------
// .md3 -- the Quake 3 mesh with vertex frames and tags

struct Md3Tag
{
    std::string name;
    float origin[3];
    float axis[3][3];
};

struct Md3Surface
{
    std::string name;
    std::vector<std::string> shaders;
    std::vector<uint32_t> tris;
    std::vector<float> st;    // two a vertex
    std::vector<float> xyz;   // [frame][vertex][3], units
    std::vector<float> normal; // [frame][vertex][3]
    int numVerts = 0;
};

struct Md3
{
    std::string name;
    int numFrames = 0;
    std::vector<std::vector<Md3Tag>> tags; // [frame][tag]
    std::vector<Md3Surface> surfaces;
};

bool ReadMd3(const uint8_t* pData, size_t size, Md3& out, std::string& err);

// ---------------------------------------------------------------------------
// animation.cfg -- the names of the clips inside a .gla

struct AnimCfgEntry
{
    std::string name; // upper case, as the tables name it
    int first = 0;
    int count = 0;
    int loop = -1; // frames from the end to loop back to; -1 none, 0 all
    float fps = 0; // may be negative: the clip plays backwards
};

// `name first count loop fps` a line; // comments; blank lines. Fails, naming
// the line, on one that is not five fields with numbers where numbers go.
bool ParseAnimationCfg(const std::string& text, std::vector<AnimCfgEntry>& out, std::string& err);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_MODEL_H
