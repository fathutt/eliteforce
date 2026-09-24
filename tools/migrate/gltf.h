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
//     The owner accepted the number on 24 September; it is this one constant;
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
//
// THE TWO RETAIL MODEL SPACES. An .md3 is in Quake 3's: x forward, y left,
// z up. A .glm and its .gla are in Ghoul2's: the model faces -y, x is its
// left, z up -- the humanoid's face and toes point -y, its left arm is at
// +x, and cg_players.cpp (CG_G2PlayerEyes) reads the head's axes the same
// way; no frame of any skeleton turns the root off it (mig/facing.py).
// Both go to glTF's +Y up, front +Z, left +X:
//   Q3: glTF (X, Y, Z) = (y, z, x)      G2: glTF (X, Y, Z) = (x, z, -y)
// (Slices 2 and 3 wrote the .glm through the Q3 basis, facing glTF -X; the
// G2 basis came in with slice 4 and those files were written again.)
enum class ModelSpace
{
    Q3,
    G2,
};
void PointToGltf(const double q[3], double out[3], ModelSpace s = ModelSpace::Q3);
void DirToGltf(const double q[3], double out[3], ModelSpace s = ModelSpace::Q3);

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
    double worstDecompose = 0; // the worst |M - T R S| of a joint matrix written as TRS
    int keys = 0;              // animation keys written (a joint a frame)
    int variants = 0;          // skins written as material variants
    int variantMisses = 0;     // skin lines naming a surface the model does not have
};

// A .skin (AMG-01, slice 5): for surfaces of a .glm, the shader to draw each
// with, or "*off" to hide it. Written as a KHR_materials_variants variant
// named `name`: a surface's primitive maps the variant to that material (a
// surface a skin does not name keeps its own). glTF cannot hide a primitive
// by variant, so a surface a skin switches off keeps its material and its
// node says so in extras, df3_off_variants - the plan keeps a submesh's
// switching in extras until the format is decided (plan section 5). The
// first line naming a surface counts, as Ghoul2 finds it.
struct SkinVariant
{
    std::string name;
    std::vector<std::pair<std::string, std::string>> surfaces; // surface (lower case), shader or "*off"
};

// "surface,shader" lines, "//" comments, blank lines; quotes around either
// are dropped, the surface lower-cased. A line without a comma is refused.
bool ParseSkin(const std::string& text, const std::string& name, SkinVariant& out, std::string& err);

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

// One LOD of a .glm whose skeleton is *default; fails on any other. With
// pSkins, the skins beside the model as material variants (above).
bool GlmDefaultToGlb(const Glm& glm, size_t lod, const std::string& name, const ResolveMaterial& resolve,
                     std::vector<uint8_t>& glb, ModelReport& rep, std::string& err,
                     const std::vector<SkinVariant>* pSkins = nullptr);

// Whether a .glm is one this slice writes (its skeleton is *default).
bool IsDefaultSkeleton(const Glm& glm);

// ---------------------------------------------------------------------------
// A model on its own skeleton (AMG-01, slice 3): a .glm and its .gla.
//
//   * THE BONES ARE JOINTS, named as the .gla names them, in the pose the
//     vertices are stored in: every frame matrix the identity, so a joint's
//     place in the model is its BasePose and its node holds
//     BasePose(parent)^-1 * BasePose(bone) (GlaLocal with Anim = I). The
//     inverse bind matrix is BasePoseInv, as the .gla stores it.
//   * a vertex keeps its one to four weights; the joint is the surface's bone
//     reference, which is the bone's index, which is the joint's index.
//   * a CLIP is a range of the .gla's frames (animation.cfg names them): a key
//     a frame at 1/|fps| s, each joint's GlaLocal of that frame as
//     translation, rotation and -- only where it is not 1 -- scale; taken
//     against the parent as the file rebuilds it (TRS, float), so that the
//     part of a Final TRS cannot hold (16-bit quaternions) is not carried on
//     down the chain - each joint misses by its own only. A negative
//     rate plays the range backwards, as the game does, and is written so. A
//     skeleton without animation.cfg has one clip, all its frames, at
//     kG2DefaultFps, and says the rate is assumed.
//   * the model's .glb holds the rest pose and no clip; the skeleton's clips go
//     in one .glb of their own, `<gla>.anim.glb`, which carries the mesh of one
//     model on that skeleton so that it opens in Blender as an armature with
//     actions (DF2 did the same, a clip a file).

constexpr double kG2DefaultFps = 20.0;

struct GlaClip
{
    std::string name;
    int first = 0;
    int count = 0;
    float fps = 0; // negative: backwards
    int loop = -1; // animation.cfg's loop frames, kept in extras
    bool bAssumedFps = false;
};

// Clips from animation.cfg's entries, or one clip of all frames when there are
// none. A clip past the frames, empty, or with rate 0 is refused by name.
bool ClipsOf(const Gla& gla, const std::vector<AnimCfgEntry>& cfg, const std::string& name, std::vector<GlaClip>& out,
             std::string& err);

// Clips of a retail skeleton to be played on another skeleton - the humanoid
// (see below): `gla` the retail skeleton and its frames, `clips` its ranges,
// `prefix` put before each clip's name, `glaPath` said in the clip's extras.
struct ForeignClips
{
    const Gla* gla = nullptr;
    std::vector<GlaClip> clips;
    std::string prefix;
    std::string glaPath;
    std::string game; // "jo" or "ja", said in the clip's extras (df3_game) when set
    // The rest the clips move from, joint for joint the target's (the humanoid
    // before its T-pose). Ghoul2 moves a vertex by its bone's Final alone, so a
    // clip is a move from the rest the meshes were made in: the joint goes to
    // Final * (its base pose here), not Final * (the retail skeleton's own) -
    // a level's skeleton places some bones a little apart from the main one
    // and its clips still play on the main models. Required.
    const Gla* bind = nullptr;
};

// pGlm may be null: a skeleton no model of its game uses is written bare.
// glmPath and glaPath, the game paths, go into the root's extras (df3_glm,
// df3_gla), so that a reader can find the sources again. With pForeign, the
// clips are not `gla`'s own but retail skeletons' carried onto `gla` - each
// joint a retail bone drives moved from its rest in `bind` by that bone's
// Final (the humanoid's clips, below) - and `clips` is ignored. With pSkins
// (and a model), the skins beside it as material variants (above).
bool GlmSkinnedToGlb(const Glm* pGlm, size_t lod, const Gla& gla, const std::string& name,
                     const ResolveMaterial& resolve, const std::vector<GlaClip>& clips, const std::string& glmPath,
                     const std::string& glaPath, std::vector<uint8_t>& glb, ModelReport& rep, std::string& err,
                     const std::vector<ForeignClips>* pForeign = nullptr,
                     const std::vector<SkinVariant>* pSkins = nullptr);

// ---------------------------------------------------------------------------
// The humanoid (AMG-01, slice 4; plan section 8, mig/skel4.txt).
//
// ONE SKELETON OF 75 BONES FOR BOTH GAMES: the union of Academy's _humanoid
// (53 bones) and Outcast's (72) - the 50 they share sit in the same base
// pose in both, to 0.00 units. Names are Mixamo's where Mixamo has the bone
// (Hips, Spine..Spine2, Neck, Head, Left/RightShoulder, ..Arm, ..ForeArm,
// ..Hand, ..HandThumb/Index/Middle/Ring/Pinky1..3, ..UpLeg, ..Leg, ..Foot,
// ..ToeBase, ..Eye), Jaw as DF2 has it, and the retail name for the rest
// (the twist bones, the lips and brow, the metacarpals, the coat tails, the
// hang tags, model_root, Motion, face). The retail fingers by place: d1 the
// thumb, d2 index, d3 middle, d4 ring, d5 little.
//
// THE HIERARCHY IS MIXAMO'S, not either game's: Outcast hangs every limb
// bone flat off pelvis or thoracic, Academy chains them but hangs the
// fingers off the forearm. Here fingers hang off the hand, phalanges chain,
// a twist bone is its bone's child, the tails hang off the thigh and the
// hang tags off the hand, the face bones off `face` under Head. A clip of
// either game is carried into it through the frame's world poses, so the
// retail hierarchy does not matter.
//
// This step writes the models in the retail rest pose (arms down about 40
// degrees); the T-pose is the next step.

constexpr int kHumanoidBones = 75;

// The unified name of a retail humanoid bone, or "" when it is none of the 75.
std::string HumanoidName(const std::string& retail);

// The 75 bones as one Gla (no frames): names and parents as above, base poses
// taken from whichever of `sources` has the bone. A bone none of them has, or
// two of them placing a bone differently, is refused.
bool BuildHumanoid(const std::vector<const Gla*>& sources, Gla& out, std::string& err);

// A .glm on a retail humanoid skeleton `own`, its bone references renamed to
// the humanoid's indices, so that GlmSkinnedToGlb can write it on `humanoid`.
bool RemapToHumanoid(const Glm& glm, const Gla& own, const Gla& humanoid, Glm& out, std::string& err);

// THE T-POSE (plan section 8, point 3; DF2's rule). The retail rest pose
// hangs the arms about 48 degrees below the horizontal (mig/tpose.txt). The
// T-pose turns each arm - LeftArm or RightArm and everything under it - about
// the shoulder joint (the Arm's origin) by the smallest rotation that lays the
// line from that joint to the hand's origin along the model's left (+x) or
// right (-x): arms level, elbows as they were (the retail elbow is within a
// degree of straight), palms, which hang facing the body, face down. The
// spine, the head and the legs do not move. The base poses of `humanoid` in
// that pose, BasePoseInv their inverses; `worst` the angle turned, degrees.
bool TPoseHumanoid(const Gla& humanoid, Gla& out, double& worstDegrees, std::string& err);

// THE HUMANOID'S CLIPS (plan section 8, point 4). A retail clip is carried
// onto the humanoid through world poses: for a frame, a humanoid joint driven
// by a retail bone is posed at Final * BasePose - Final that bone's, composed
// down the retail hierarchy as G2_TransformBone does, BasePose the joint's in
// the retail rest (ForeignClips::bind; not the clip's own skeleton's: a
// level's places some bones apart, and Ghoul2 moves the mesh by Final alone)
// - and its node's key is its parent's world pose inverted times its own -
// so the retail hierarchy, flat or chained, does not matter. A joint this
// skeleton has no bone for (Outcast's fingers and feet in an Academy clip,
// Academy's tails in an Outcast one) is LED BY ITS NEIGHBOURS: it keeps its
// rest pose relative to its parent, and gets no channel. Keys come only for
// joints some retail bone drives.

// Moves a model's vertices from the pose of `from` to the pose of `to` (the
// same bones): v' = sum w * To(k) * FromInv(k) * v, the normals by the same
// blend, made unit again - linear blend skinning, as the engine would draw
// the model posed so.
void ReposeGlm(Glm& glm, const Gla& from, const Gla& to);

// ---------------------------------------------------------------------------
// A .rof (AMG-01, slice 6; plan section 10): the ROFF a script plays on an
// entity or on the camera. Per frame a move and a turn that the engine ADDS
// to what the thing already has (g_roff.cpp: origin += move, angles += turn,
// the turn as Euler degrees - pitch, yaw, roll), one frame every frame_ms
// (version 1: 100; version 2: the header's "frame rate", which the engine
// takes as milliseconds), and on version 2 notes fired as a frame is played.

struct RofFrame
{
    float move[3] = {0, 0, 0};
    float turn[3] = {0, 0, 0};
    int startNote = -1, numNotes = 0;
};

struct Rof
{
    int version = 0;
    int frameMs = 0;
    std::vector<RofFrame> frames;
    std::vector<std::string> notes;
};

// Every number of the header against the file's length; a frame naming notes
// past the file's is refused, as is a frame time of 0 or less.
bool ReadRof(const uint8_t* pData, size_t size, Rof& out, std::string& err);

// The .rof as a clip of one node, "roff", from zero: N frames, N + 1 keys,
// key k at k * frame_ms - the pose once the first k frames are played. The
// translation is the sum of their moves (Quake's axes to glTF's, metres);
// the rotation the sum of their turns as Quake's AnglesToAxis builds it
// (yaw about z, then pitch about y, then roll about x), in glTF's basis.
// The engine adds the turns as Euler degrees to the thing's own angles,
// which one rotation cannot carry for a thing already turned, and the
// camera plays roll negated, so the summed angles in the game's degrees go
// into the animation's extras as well - df3_euler_deg, an accessor of N + 1
// VEC3 - with df3_frame_ms, df3_frames, df3_version, df3_rof (the game path)
// and df3_notes, [{"frame":k,"text":..}], k the frame whose playing fires it
// (at k * frame_ms).
bool RofToGlb(const Rof& rof, const std::string& name, const std::string& rofPath, std::vector<uint8_t>& glb,
              ModelReport& rep, std::string& err);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_GLTF_H
