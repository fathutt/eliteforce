/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_GLTF_H
#define DF3_TOOLS_MIGRATE_GLTF_H

// Models into glTF 2.0 for df3migrate (AMG-01, slice 2), after DF2's writer
// (df2engine tools/migrate/model.cpp, MIG-04). Pure functions over the
// readers' structs (model.h), under tests/migrate_test.cpp.
//
// THE SOURCE FORM (docs/DF3/Asset-Migration-Plan.md, section 8):
//   * glTF 2.0, one .glb a file, pictures referenced, never embedded;
//   * METRES AND Y UP, as glTF says. One game unit is kMetresPerUnit metres
//     (an inch: the median humanoid, 64.5 units, is 1.64 m -- mig/height.txt).
//     The owner may still change the number; it is this one constant;
//   * the game's x forward / y left / z up becomes glTF's (y, z, x): +Y up,
//     the model facing +Z, glTF's +X on its left. A cyclic permutation -- a
//     rotation, no mirror;
//   * TRIANGLES ARE REVERSED. glTF's front face is counter-clockwise; the
//     retail meshes are clockwise about their own vertex normals in 99.7 % of
//     triangles (mig/winding.txt: 223156 of 223911 md3 triangles), which is
//     what the renderer's VK_FRONT_FACE_CLOCKWISE says too;
//   * a picture is not flipped: the game's t runs down the picture, as glTF's
//     v does.
//
// WHAT A MODEL BECOMES.
//   * .md3, one frame: a root node named after the file, a node a surface
//     (the surface's name, its mesh), and a node a tag -- the tags keep the
//     game's names, so that whatever is bolted on finds them.
//   * .md3, several frames: every surface is fitted, frame by frame, with a
//     move of the first frame (rotation, one scale, translation). A surface
//     that fits within kRigidTolerance units becomes a JOINT -- the model is
//     then a skeleton with a root joint, one joint an animated surface, each
//     mesh skinned to its joint with weight 1 -- and the frames become one
//     clip, a key a frame. A surface that does not fit deforms (a flag, a fish
//     tank): it is refused by name, and waits (cloth is PHY-10). A model whose
//     surfaces all stand still but whose tags move has no skeleton: the tags
//     carry the clip.
//   * the frame rate is not in the file. Frames are keyed kSecondsPerFrame
//     apart (the game's FRAMETIME, 100 ms, the step at which g_main.cpp's
//     animate advances s.frame); the clip's extras say so, and some models use
//     frames as states (a turret's glow), which the extras also let a reader
//     see: frame k is the key at k * df3_seconds_per_frame, exactly.
//   * .glm on *default (one bone, no .gla): a root node, a node a surface in
//     the file's surface hierarchy, a file an LOD (lod 0 is name.glb, lod k is
//     name.lod<k>.glb, as DF2 names them). A surface's flags ride in the
//     node's extras (df3_off, df3_bolt); a bolt surface keeps its triangle,
//     because that triangle IS the bolt's frame.
//   * a material is named by the game's shader name (lower case, no
//     extension) and says so again in extras.df3_material; its picture, when
//     the caller finds one, is the baseColorTexture. Metallic 0, roughness 1:
//     the look is the .dfm's, the glTF material only names it.

#include <stddef.h>
#include <stdint.h>

#include <functional>
#include <string>
#include <vector>

#include "tools/migrate/model.h"

namespace df3migrate
{

constexpr double kMetresPerUnit = 0.0254;
constexpr double kSecondsPerFrame = 0.1;
constexpr double kRigidTolerance = 0.05; // units; a vertex is stored in 1/64

// The game's point (units) in glTF (metres), and a direction (no scale).
void PointToGltf(const double q[3], double out[3]);
void DirToGltf(const double q[3], double out[3]);

// The material a surface's shader name resolves to. `uri` is relative to the
// .glb, empty when there is no picture.
struct ModelMaterial
{
    std::string name;
    std::string uri;
};
typedef std::function<ModelMaterial(const std::string& shader)> ResolveMaterial;

// The lower-case shader name without extension and with forward slashes -- the
// name a material has in data/.
std::string MaterialName(const std::string& shader);

// What a conversion found, for the run's report.
struct ModelReport
{
    std::string kind; // "md3 still", "md3 tags only", "md3 rigid parts", "glm *default"
    int triangles = 0;
    int againstNormals = 0; // triangles whose written order is clockwise about their normals
    double worstFit = 0;    // units, the worst rigid fit of an animated surface
};

// The move of frame 0 onto another frame: b = s * R * a + t, least squares
// (Horn's quaternion for R, then the best s for it). Returns the largest
// distance left, in the points' units.
double FitSimilarity(const float* a, const float* b, size_t n, double R[3][3], double& s, double t[3]);

// `name` names the root node (the file's name without directory or
// extension). A deforming surface fails with its name in err and rep.kind
// "md3 deforming" (it waits; not an error of the file); a model with nothing
// to write fails too.
bool Md3ToGlb(const Md3& md3, const std::string& name, const ResolveMaterial& resolve, std::vector<uint8_t>& glb,
              ModelReport& rep, std::string& err);

// One LOD of a .glm whose skeleton is *default; fails on any other.
bool GlmDefaultToGlb(const Glm& glm, size_t lod, const std::string& name, const ResolveMaterial& resolve,
                     std::vector<uint8_t>& glb, ModelReport& rep, std::string& err);

// Whether a .glm is one this slice writes (its skeleton is *default).
bool IsDefaultSkeleton(const Glm& glm);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_GLTF_H
