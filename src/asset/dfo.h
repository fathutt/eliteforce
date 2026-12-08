/*
===========================================================================
Copyright (C) 2026 DF2 Engine contributors
Copyright (C) 2026 DF3 Engine contributors

Ported from DF2 Engine commit b5c7cb5a (src/asset/dfo.h, .dfo 2.0, MDL-13).
DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
See CREDITS.md for the provenance and the licences it carries.
===========================================================================
*/

#ifndef _DF2DFO_H
#define _DF2DFO_H

// The shared .dfo 2.0 container (MIG-07 / MDL-13): what df*convert compiles a
// model's glTF source into and what the engine loads. The shared rules are in
// SHARED/DF-Shared-DFO-Format.md; this is the shared writer and reader ported
// from DF2 commit b5c7cb5a (30.11.2026).
//
// Both halves live here, in one file with no engine dependency, so the compiler
// (which links nothing) and the engine read the same bytes the same way, and
// a test can write a file and read it back without either of them.
//
// LAYOUT, all little-endian:
//
//   header   "DFO\0", u16 major, u16 minor, u32 chunk count,
//            char profile[3] + u8 profileRev (bytes 12..15, BIBLE-30)
//   table    per chunk: u32 id, u32 offset, u32 size
//   chunks   each at a 4-byte boundary
//
// The third axis of the header (FMT-PROFILE, BIBLE-30) is the profile tag
// ("DF1", "DF2", "DF3") and its 1-based revision in bytes 12..15. A profile
// may restrict chunks or ceilings, never redefine them; a game loader checks
// the profile first and refuses any other line loudly.
//
// A chunk this reader does not know is kept as bytes in `unknown` and written
// back as it was: DF1, DF2 and DF3 add profile-specific chunks, and a file that
// passes through another project's tools must not lose them; the game loaders
// warn with the filename and chunk id before skipping it. A MAJOR version this
// reader does not know is refused; a newer MINOR is read. A minor version adds
// chunks, or bits in a chunk that has bits; a bit this reader does not know it
// refuses, by name.
//
// Chunks of version 2.0 (ASSET-65 / BIBLE-30 / BIBLE-31, NO-95):
//
//   INFO  units and the source: f32 metres per unit, u8 up axis, u8 forward
//         axis, u8 right axis (0 x, 1 y, 2 z), u8 zero, u32 compiler version,
//         u64 source hash, f32 radius, f32 insert offset[3], f32 box min[3],
//         max[3] (FMT-92)
//   MATS  u32 count, then per material a string
//   NODE  u32 count, then per node: string name, i32 parent, u32 type,
//         u32 flags, f32 translation[3], f32 rotation[4] (x y z w)
//   GEOS  u32 geoset count, then per geoset u32 mesh count and the meshes:
//         string name, i32 node, i32 geometry mode, i32 lighting mode,
//         i32 texture mode, f32 radius, u32 vertex count, u32 surface count,
//         u32 attribute bits (1 = intensity); positions f32[3], normals f32[3],
//         texture coordinates f32[2] (fractions of the texture), intensities
//         f32 when the bit is set; then per surface: i32 material, u32 face
//         flags, i32 geometry mode, i32 lighting mode, i32 texture mode,
//         f32 extra light, u32 triangle count, u32 indices[3 * count]
//   PNTS  u32 count, then per point: string name, i32 node, f32
//         translation[3], f32 rotation[4]
//   FRAM  (1.0, MIG-08 slice 3) u32 node count, then per node u32 1 or 0
//         and, for 1, f32 translation[3], f32 rotation[4], f32 pivot[3]: the
//         node's game frame (Df2DfoNode::bFrame). Written only when a node
//         has one.
//   CLIP  (a clip's file, MIG-08 slice 2) string name, u32 flags, u32 node
//         type mask, f32 frames a second, u32 frame count, u32 joint count,
//         u32 marker count and per marker f32 time (s) and string event name
//         (FMT-88), u32 track count and per track: i32 node, u32 bits (1 = the
//         track carries translations, 2 = scales), u32 key count, f32 times[n]
//         (s), f32 translations[3n] when bit 1, f32 rotations[4n] (x y z w),
//         f32 scales[n] when bit 2. A track without translations holds its
//         node's rest translation (NODE) -- the owner's rule of 22.09:
//         translations equal to the rest are dropped, losslessly. A track
//         without scales is at scale 1, by the same rule: the writer sets
//         bit 2 only when some key's scale is not 1.
//
// Version 2.0 (ASSET-65, BIBLE-30, BIBLE-31, NO-95): bytes 12..15 of the
// header carry the 3-char profile tag + u8 profile revision (previously zero),
// and GEOS surface indices widen from u16 to u32 so a mesh is no longer capped
// at 65 535 vertices (or legacy 1997 caps). Any 1.x file is refused and
// recompiled.
//
// A model's file carries INFO, NODE and GEOS; a clip's carries INFO, NODE --
// the skeleton the clip was cut on, which is what names its tracks' bones --
// and CLIP, and no GEOS. A key's time is in seconds, not frames: the rate is
// the clip's default and playback may change it (DFO document, section 4).
//
// A string is a u16 byte count and the bytes, padded to 4.

#include <stdint.h>

#include <string>
#include <utility>
#include <vector>

// FourCC as the bytes read in a file: 'INFO' is "INFO".
#define DF2DFO_ID(a, b, c, d)                                                                                          \
    ((uint32_t)(uint8_t)(a) | ((uint32_t)(uint8_t)(b) << 8) | ((uint32_t)(uint8_t)(c) << 16) |                         \
     ((uint32_t)(uint8_t)(d) << 24))

#define DF2DFO_PROFILE_DF1 "DF1"
#define DF2DFO_PROFILE_DF2 "DF2"
#define DF2DFO_PROFILE_DF3 "DF3"

enum
{
    DF2DFO_MAJOR = 2,
    DF2DFO_MINOR = 0,
    DF2DFO_PROFILE_REV = 1,
    // Modern ceilings shared by the container, converter and engine (NO-95,
    // ASSET-65, BIBLE-31). u32 indices lift the old 65 535 and 2 048 limits
    // while keeping malformed inputs bounded against OOM.
    DF2DFO_MAX_NODES = 512,
    DF2DFO_MAX_GEOSETS = 4,
    DF2DFO_MAX_MESHES = 256,
    DF2DFO_MAX_MATERIALS = 256,
    DF2DFO_MAX_VERTICES = 262144,
    DF2DFO_MAX_TRIANGLES = 524288,
    DF2DFO_MAX_POINTS = 256,
    DF2DFO_MAX_MARKERS = 256,
    DF2DFO_MAX_KEYS = 65536,
    DF2DFO_ATTR_INTENSITY = 1,
    DF2DFO_TRACK_TRANSLATIONS = 1,
    DF2DFO_TRACK_SCALES = 2,
};

struct Df2DfoNode
{
    std::string name;
    int32_t parent = -1;
    uint32_t type = 0;
    uint32_t flags = 0;
    float t[3] = {0, 0, 0};
    float q[4] = {0, 0, 0, 1};
    // FRAM (MIG-08 slice 3): optional game frame in node space.
    bool bFrame = false;
    float ft[3] = {0, 0, 0};
    float fq[4] = {0, 0, 0, 1};
    float pivot[3] = {0, 0, 0};
};

struct Df2DfoSurface
{
    int32_t material = -1;
    uint32_t faceFlags = 0;
    int32_t geometryMode = 0;
    int32_t lightingMode = 0;
    int32_t textureMode = 0;
    float extraLight = 0;
    std::vector<uint32_t> indices;
};

struct Df2DfoMesh
{
    std::string name;
    int32_t node = -1;
    int32_t geometryMode = 0;
    int32_t lightingMode = 0;
    int32_t textureMode = 0;
    float radius = 0;
    bool bIntensity = false;
    std::vector<float> positions; // 3 a vertex
    std::vector<float> normals;   // 3 a vertex
    std::vector<float> uvs;       // 2 a vertex
    std::vector<float> intensity; // 1 a vertex, when bIntensity
    std::vector<Df2DfoSurface> surfaces;

    size_t VertexCount() const
    {
        return positions.size() / 3;
    }
};

struct Df2DfoPoint
{
    std::string name;
    int32_t node = -1;
    float t[3] = {0, 0, 0};
    float q[4] = {0, 0, 0, 1};
};

struct Df2DfoMarker
{
    float time = 0;
    std::string name; // the event (1.2)
};

// One node's keys. Translation and rotation are the node's local transform,
// as NODE gives the rest.
struct Df2DfoTrack
{
    int32_t node = -1;
    std::vector<float> times;  // 1 a key
    std::vector<float> t;      // 3 a key, or none: the rest translation holds
    std::vector<float> q;      // 4 a key
    std::vector<float> scales; // 1 a key, or none: scale 1 (1.1)

    size_t KeyCount() const
    {
        return times.size();
    }
};

struct Df2DfoClip
{
    std::string name;
    uint32_t flags = 0;
    uint32_t typeMask = 0;
    float fps = 15.0F;
    uint32_t frames = 0;
    uint32_t joints = 0;
    std::vector<Df2DfoMarker> markers;
    std::vector<Df2DfoTrack> tracks;
};

struct Df2Dfo
{
    uint16_t minor = DF2DFO_MINOR;
    // Third header axis (BIBLE-30, FMT-PROFILE): 3-char ASCII profile tag
    // ("DF1", "DF2", "DF3") and 1-based revision packed into bytes 12..15.
    std::string profile = DF2DFO_PROFILE_DF3;
    uint8_t profileRev = DF2DFO_PROFILE_REV;
    float metresPerUnit = 0.0254F;
    uint8_t upAxis = 2;
    uint8_t forwardAxis = 0;
    uint8_t rightAxis = 1;
    uint32_t compilerVersion = 0;
    uint64_t sourceHash = 0;
    float radius = 0;
    float insertOffset[3] = {0, 0, 0};
    // What the reader found in INFO (1.2); the writer writes df2Dfo_Bounds.
    float boundsMin[3] = {0, 0, 0};
    float boundsMax[3] = {0, 0, 0};
    std::vector<std::string> materials;
    std::vector<Df2DfoNode> nodes;
    std::vector<std::vector<Df2DfoMesh>> geosets;
    std::vector<Df2DfoPoint> points;
    // A clip's file: bClip, and no geosets.
    bool bClip = false;
    Df2DfoClip clip;
    // Chunks this reader does not know, in file order: id and bytes.
    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> unknown;
};

// The file's bytes. Refuses (false, err says why) a model the reader would
// refuse, so a compiler cannot write what the engine will not load.
bool df2Dfo_Write(const Df2Dfo& dfo, std::vector<uint8_t>& out, std::string& err);

// Reads a whole file. False with err naming the first thing wrong; `out` is
// then unspecified. When `pExpectedProfile` is non-null, refuses any other
// profile (or a revision above `expectedMaxRev` when non-zero) right after
// reading the header, before any chunk is decoded.
bool df2Dfo_Read(const uint8_t* pData, size_t size, Df2Dfo& d, std::string& err, const char* pExpectedProfile = nullptr,
                 uint8_t expectedMaxRev = 0);

// Printable 4-character name for a chunk id (non-printable bytes become '?').
void df2Dfo_ChunkName(uint32_t id, char out[5]);

// The box of every vertex of every geoset in the model's frame, the nodes at
// rest; zeros when there is none.
void df2Dfo_Bounds(const Df2Dfo& d, float min[3], float max[3]);

// Whether `s` is a marker's event name: 1 to 31 bytes of a-z, 0-9 and _.
bool df2Dfo_IsEventName(const std::string& s);

// Only the INFO chunk: what a compiler needs to decide whether a file is up to
// date, without reading the geometry.
bool df2Dfo_ReadInfo(const uint8_t* pData, size_t size, uint32_t& compilerVersion, uint64_t& sourceHash,
                     const char* pExpectedProfile = nullptr, uint8_t expectedMaxRev = 0);

// 64-bit FNV-1a, continued from `h` (start with df2Dfo_HashStart()). The cache
// key of a compiled file is this over its sources' bytes -- not a security
// hash, a change detector for files the user edits.
uint64_t df2Dfo_HashStart();
uint64_t df2Dfo_Hash(uint64_t h, const void* pData, size_t size);

#endif // _DF2DFO_H
