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
// model's glTF source into and what the engine loads.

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
