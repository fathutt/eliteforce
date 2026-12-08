/*
===========================================================================
Copyright (C) 2026 DF2 Engine contributors
Copyright (C) 2026 DF3 Engine contributors

Ported from DF2 Engine commit b5c7cb5a (src/asset/dfo.cpp, .dfo 2.0, MDL-13).
DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
See CREDITS.md for the provenance and the licences it carries.
===========================================================================
*/

#include "dfo.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <stdint.h>
#include <string>
#include <utility>
#include <vector>

namespace
{

const uint32_t kInfo = DF2DFO_ID('I', 'N', 'F', 'O');
const uint32_t kMats = DF2DFO_ID('M', 'A', 'T', 'S');
const uint32_t kNode = DF2DFO_ID('N', 'O', 'D', 'E');
const uint32_t kGeos = DF2DFO_ID('G', 'E', 'O', 'S');
const uint32_t kPnts = DF2DFO_ID('P', 'N', 'T', 'S');
const uint32_t kClip = DF2DFO_ID('C', 'L', 'I', 'P');
const uint32_t kFram = DF2DFO_ID('F', 'R', 'A', 'M');

// ---------------------------------------------------------------------------
// Writing.

struct Out
{
    std::vector<uint8_t> b;

    void U8(uint8_t v)
    {
        b.push_back(v);
    }
    void U16(uint16_t v)
    {
        U8((uint8_t)v);
        U8((uint8_t)(v >> 8));
    }
    void U32(uint32_t v)
    {
        U16((uint16_t)v);
        U16((uint16_t)(v >> 16));
    }
    void U64(uint64_t v)
    {
        U32((uint32_t)v);
        U32((uint32_t)(v >> 32));
    }
    void I32(int32_t v)
    {
        U32((uint32_t)v);
    }
    void F32(float f)
    {
        uint32_t v;
        std::memcpy(&v, &f, 4);
        U32(v);
    }
    void Pad()
    {
        while (b.size() & 3)
            U8(0);
    }
    void Str(const std::string& s)
    {
        U16((uint16_t)s.size());
        b.insert(b.end(), s.begin(), s.end());
        Pad();
    }
};

bool Finite(const float* p, size_t n)
{
    for (size_t i = 0; i < n; i++)
    {
        if (!std::isfinite(p[i]))
            return false;
    }
    return true;
}

bool ValidProfile(const std::string& profile, uint8_t rev)
{
    if (profile.size() != 3 || rev == 0)
        return false;
    for (char c : profile)
    {
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_'))
            return false;
    }
    return true;
}

// A point of node `node`'s frame in the model's, through the rest transforms.
void ToModel(const Df2Dfo& d, int32_t node, const float* p, double out[3])
{
    double v[3] = {p[0], p[1], p[2]};
    for (int32_t i = node, steps = 0; i >= 0 && steps <= (int32_t)d.nodes.size(); steps++)
    {
        const Df2DfoNode& n = d.nodes[(size_t)i];
        const double x = n.q[0], y = n.q[1], z = n.q[2], w = n.q[3];
        const double tx = 2 * (y * v[2] - z * v[1]), ty = 2 * (z * v[0] - x * v[2]), tz = 2 * (x * v[1] - y * v[0]);
        v[0] += w * tx + (y * tz - z * ty) + n.t[0];
        v[1] += w * ty + (z * tx - x * tz) + n.t[1];
        v[2] += w * tz + (x * ty - y * tx) + n.t[2];
        i = n.parent;
    }
    for (int k = 0; k < 3; k++)
        out[k] = v[k];
}

// Everything a reader checks, checked on the whole structure: the writer calls
// it so that nothing is written that would be refused, the reader after
// parsing.
bool Validate(const Df2Dfo& d, std::string& err)
{
    if (!ValidProfile(d.profile, d.profileRev))
        return err = "a .dfo without a valid 3-character profile and non-zero revision", false;
    if (d.nodes.size() > DF2DFO_MAX_NODES)
        return err = "more nodes than a model may have", false;
    if (d.geosets.size() > DF2DFO_MAX_GEOSETS)
        return err = "more geosets than a model may have", false;
    if (d.materials.size() > DF2DFO_MAX_MATERIALS)
        return err = "more materials than a model may have", false;
    if (d.points.size() > DF2DFO_MAX_POINTS)
        return err = "more attachment points than a model may have", false;
    if (!std::isfinite(d.metresPerUnit) || d.metresPerUnit <= 0 || !std::isfinite(d.radius) ||
        !Finite(d.insertOffset, 3))
        return err = "a unit, radius or insert offset that is not a number", false;
    for (const std::string& m : d.materials)
    {
        if (m.size() > 0xFFFF)
            return err = "a material name too long to write", false;
    }
    const int32_t numNodes = (int32_t)d.nodes.size();
    // Every parent is in range before any walk to the root: the walk from
    // node i goes through LATER nodes too, whose parents the loop below had
    // not reached yet.
    for (size_t i = 0; i < d.nodes.size(); i++)
    {
        const Df2DfoNode& n = d.nodes[i];
        if (n.parent < -1 || n.parent >= numNodes || n.parent == (int32_t)i)
            return err = "node " + std::to_string(i) + " has no such parent", false;
    }
    for (size_t i = 0; i < d.nodes.size(); i++)
    {
        const Df2DfoNode& n = d.nodes[i];
        if (!Finite(n.t, 3) || !Finite(n.q, 4))
            return err = "node " + std::to_string(i) + " has a transform that is not a number", false;
        // No cycle: the walk to the root takes at most as many steps as there
        // are nodes.
        int32_t p = n.parent;
        for (int32_t steps = 0; p >= 0; steps++)
        {
            if (steps > numNodes)
                return err = "node " + std::to_string(i) + " is its own ancestor", false;
            p = d.nodes[(size_t)p].parent;
        }
        if (n.name.size() > 0xFFFF)
            return err = "a node name too long to write", false;
        if (n.bFrame && (!Finite(n.ft, 3) || !Finite(n.fq, 4) || !Finite(n.pivot, 3)))
            return err = "node " + std::to_string(i) + " has a game frame that is not a number", false;
    }
    for (size_t g = 0; g < d.geosets.size(); g++)
    {
        if (d.geosets[g].size() > DF2DFO_MAX_MESHES)
            return err = "more meshes in a geoset than a model may have", false;
        for (size_t m = 0; m < d.geosets[g].size(); m++)
        {
            const Df2DfoMesh& me = d.geosets[g][m];
            const std::string where = "geoset " + std::to_string(g) + " mesh " + std::to_string(m);
            const size_t nv = me.VertexCount();
            if (me.name.size() > 0xFFFF)
                return err = where + ": mesh name too long to write", false;
            if (me.positions.size() != nv * 3 || me.normals.size() != nv * 3 || me.uvs.size() != nv * 2 ||
                me.intensity.size() != (me.bIntensity ? nv : 0))
                return err = where + ": vertex arrays of different lengths", false;
            if (nv > DF2DFO_MAX_VERTICES)
                return err = where + ": " + std::to_string(nv) + " vertices, over the " +
                             std::to_string(DF2DFO_MAX_VERTICES) + " ceiling",
                       false;
            if (me.node < -1 || me.node >= numNodes)
                return err = where + ": no such node", false;
            if (!std::isfinite(me.radius) || !Finite(me.positions.data(), me.positions.size()) ||
                !Finite(me.normals.data(), me.normals.size()) || !Finite(me.uvs.data(), me.uvs.size()) ||
                !Finite(me.intensity.data(), me.intensity.size()))
                return err = where + ": a value that is not a number", false;
            size_t meshTris = 0;
            for (const Df2DfoSurface& s : me.surfaces)
            {
                if (s.material < -1 || s.material >= (int32_t)d.materials.size())
                    return err = where + ": a surface with no such material", false;
                if (s.indices.size() % 3)
                    return err = where + ": a surface whose indices are not triangles", false;
                const size_t tris = s.indices.size() / 3;
                if (tris > DF2DFO_MAX_TRIANGLES - meshTris)
                    return err = where + ": more triangles than a mesh may have (" +
                                 std::to_string(DF2DFO_MAX_TRIANGLES) + ")",
                           false;
                meshTris += tris;
                if (!std::isfinite(s.extraLight))
                    return err = where + ": an extra light that is not a number", false;
                for (uint32_t i : s.indices)
                {
                    if (i >= nv)
                        return err = where + ": an index past the vertices", false;
                }
            }
        }
    }
    for (const Df2DfoPoint& p : d.points)
    {
        if (p.name.size() > 0xFFFF || p.node < -1 || p.node >= numNodes || !Finite(p.t, 3) || !Finite(p.q, 4))
            return err = "attachment point " + p.name + " has no such node or no transform", false;
    }
    if (d.bClip)
    {
        const Df2DfoClip& c = d.clip;
        if (!d.geosets.empty())
            return err = "a clip's file with geometry in it", false;
        if (c.name.size() > 0xFFFF)
            return err = "a clip name too long to write", false;
        if (!std::isfinite(c.fps) || c.fps <= 0)
            return err = "a clip with no frame rate", false;
        if (c.markers.size() > DF2DFO_MAX_MARKERS)
            return err = "more markers than a clip may have", false;
        for (const Df2DfoMarker& m : c.markers)
        {
            if (!std::isfinite(m.time) || m.time < 0)
                return err = "a marker at a time that is not one", false;
            if (!df2Dfo_IsEventName(m.name))
                return err = "a marker whose event name is not one: `" + m.name.substr(0, 40) + "`", false;
        }
        std::vector<bool> seen(d.nodes.size(), false);
        for (const Df2DfoTrack& tr : c.tracks)
        {
            const size_t n = tr.KeyCount();
            if (tr.node < 0 || tr.node >= numNodes || seen[(size_t)tr.node])
                return err = "a track on no node, or two on one", false;
            seen[(size_t)tr.node] = true;
            if (n == 0 || n > DF2DFO_MAX_KEYS || (tr.t.size() != n * 3 && !tr.t.empty()) || tr.q.size() != n * 4 ||
                (tr.scales.size() != n && !tr.scales.empty()))
                return err = "a track whose key arrays disagree", false;
            if (!Finite(tr.times.data(), n) || !Finite(tr.t.data(), tr.t.size()) || !Finite(tr.q.data(), tr.q.size()))
                return err = "a key that is not a number", false;
            // A scale of zero or below is not a size: it would flatten or turn
            // the node inside out, which no source means.
            for (float s : tr.scales)
            {
                if (!std::isfinite(s) || s <= 0)
                    return err = "a track whose scale is not a finite number above zero", false;
            }
            for (size_t k = 0; k < n; k++)
            {
                if (tr.times[k] < 0 || (k && tr.times[k] <= tr.times[k - 1]))
                    return err = "a track whose times do not rise", false;
            }
        }
    }
    else if (!d.clip.tracks.empty() || !d.clip.markers.empty())
        return err = "a model's file with a clip in it", false;
    return true;
}

// ---------------------------------------------------------------------------
// Reading.

struct In
{
    const uint8_t* p;
    size_t size;
    size_t at = 0;
    bool bBad = false;

    In(const uint8_t* pData, size_t n) : p(pData), size(n) {}

    bool Has(size_t n)
    {
        if (bBad || n > size - at)
        {
            bBad = true;
            return false;
        }
        return true;
    }
    uint8_t U8()
    {
        if (!Has(1))
            return 0;
        return p[at++];
    }
    uint16_t U16()
    {
        if (!Has(2))
            return 0;
        const uint16_t v = (uint16_t)(p[at] | (p[at + 1] << 8));
        at += 2;
        return v;
    }
    uint32_t U32()
    {
        const uint32_t lo = U16();
        return lo | ((uint32_t)U16() << 16);
    }
    uint64_t U64()
    {
        const uint64_t lo = U32();
        return lo | ((uint64_t)U32() << 32);
    }
    int32_t I32()
    {
        return (int32_t)U32();
    }
    float F32()
    {
        const uint32_t v = U32();
        float f;
        std::memcpy(&f, &v, 4);
        return f;
    }
    void Pad()
    {
        while ((at & 3) && !bBad)
            U8();
    }
    std::string Str()
    {
        const uint16_t n = U16();
        if (!Has(n))
            return std::string();
        std::string s((const char*)p + at, n);
        at += n;
        Pad();
        return s;
    }
    // A count that cannot be larger than what is left: each element takes at
    // least `each` bytes. Stops a count of four billion from reserving memory.
    uint32_t Count(size_t each, uint32_t limit)
    {
        const uint32_t n = U32();
        if (bBad || n > limit || (size_t)n > (size - at) / (each ? each : 1))
        {
            bBad = true;
            return 0;
        }
        return n;
    }
};

void ReadFloats(In& in, std::vector<float>& v, size_t n)
{
    v.resize(n);
    for (size_t i = 0; i < n && !in.bBad; i++)
        v[i] = in.F32();
}

bool ReadInfoChunk(In& in, Df2Dfo& d)
{
    d.metresPerUnit = in.F32();
    d.upAxis = in.U8();
    d.forwardAxis = in.U8();
    d.rightAxis = in.U8();
    in.U8();
    d.compilerVersion = in.U32();
    d.sourceHash = in.U64();
    d.radius = in.F32();
    for (float& f : d.insertOffset)
        f = in.F32();
    for (float& f : d.boundsMin)
        f = in.F32();
    for (float& f : d.boundsMax)
        f = in.F32();
    return !in.bBad;
}

bool ReadGeos(In& in, Df2Dfo& d)
{
    const uint32_t numGeos = in.Count(4, DF2DFO_MAX_GEOSETS);
    d.geosets.resize(numGeos);
    for (uint32_t g = 0; g < numGeos && !in.bBad; g++)
    {
        const uint32_t numMeshes = in.Count(36, DF2DFO_MAX_MESHES);
        d.geosets[g].resize(numMeshes);
        for (uint32_t m = 0; m < numMeshes && !in.bBad; m++)
        {
            Df2DfoMesh& me = d.geosets[g][m];
            me.name = in.Str();
            me.node = in.I32();
            me.geometryMode = in.I32();
            me.lightingMode = in.I32();
            me.textureMode = in.I32();
            me.radius = in.F32();
            const uint32_t nv = in.Count(32, DF2DFO_MAX_VERTICES);
            const uint32_t ns = in.Count(28, DF2DFO_MAX_TRIANGLES);
            const uint32_t attrs = in.U32();
            me.bIntensity = (attrs & DF2DFO_ATTR_INTENSITY) != 0;
            ReadFloats(in, me.positions, (size_t)nv * 3);
            ReadFloats(in, me.normals, (size_t)nv * 3);
            ReadFloats(in, me.uvs, (size_t)nv * 2);
            if (me.bIntensity)
                ReadFloats(in, me.intensity, nv);
            me.surfaces.resize(ns);
            uint32_t meshTris = 0;
            for (uint32_t s = 0; s < ns && !in.bBad; s++)
            {
                Df2DfoSurface& su = me.surfaces[s];
                su.material = in.I32();
                su.faceFlags = in.U32();
                su.geometryMode = in.I32();
                su.lightingMode = in.I32();
                su.textureMode = in.I32();
                su.extraLight = in.F32();
                const uint32_t nt = in.Count(12, DF2DFO_MAX_TRIANGLES - meshTris);
                meshTris += nt;
                su.indices.resize((size_t)nt * 3);
                for (uint32_t& i : su.indices)
                    i = in.U32();
            }
        }
    }
    return !in.bBad;
}

} // namespace

uint64_t df2Dfo_HashStart()
{
    return 14695981039346656037ULL;
}

uint64_t df2Dfo_Hash(uint64_t h, const void* pData, size_t size)
{
    const uint8_t* p = (const uint8_t*)pData;
    for (size_t i = 0; i < size; i++)
    {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

bool df2Dfo_Write(const Df2Dfo& d, std::vector<uint8_t>& out, std::string& err)
{
    if (!Validate(d, err))
        return false;

    std::vector<std::pair<uint32_t, std::vector<uint8_t>>> chunks;
    {
        Out o;
        o.F32(d.metresPerUnit);
        o.U8(d.upAxis);
        o.U8(d.forwardAxis);
        o.U8(d.rightAxis);
        o.U8(0);
        o.U32(d.compilerVersion);
        o.U64(d.sourceHash);
        o.F32(d.radius);
        for (float f : d.insertOffset)
            o.F32(f);
        float lo[3], hi[3];
        df2Dfo_Bounds(d, lo, hi);
        for (float f : lo)
            o.F32(f);
        for (float f : hi)
            o.F32(f);
        chunks.emplace_back(kInfo, o.b);
    }
    {
        Out o;
        o.U32((uint32_t)d.materials.size());
        for (const std::string& s : d.materials)
            o.Str(s);
        chunks.emplace_back(kMats, o.b);
    }
    {
        Out o;
        o.U32((uint32_t)d.nodes.size());
        for (const Df2DfoNode& n : d.nodes)
        {
            o.Str(n.name);
            o.I32(n.parent);
            o.U32(n.type);
            o.U32(n.flags);
            for (float f : n.t)
                o.F32(f);
            for (float f : n.q)
                o.F32(f);
        }
        chunks.emplace_back(kNode, o.b);
    }
    if (!d.bClip)
    {
        Out o;
        o.U32((uint32_t)d.geosets.size());
        for (const std::vector<Df2DfoMesh>& gs : d.geosets)
        {
            o.U32((uint32_t)gs.size());
            for (const Df2DfoMesh& me : gs)
            {
                o.Str(me.name);
                o.I32(me.node);
                o.I32(me.geometryMode);
                o.I32(me.lightingMode);
                o.I32(me.textureMode);
                o.F32(me.radius);
                o.U32((uint32_t)me.VertexCount());
                o.U32((uint32_t)me.surfaces.size());
                o.U32(me.bIntensity ? DF2DFO_ATTR_INTENSITY : 0);
                for (float f : me.positions)
                    o.F32(f);
                for (float f : me.normals)
                    o.F32(f);
                for (float f : me.uvs)
                    o.F32(f);
                for (float f : me.intensity)
                    o.F32(f);
                for (const Df2DfoSurface& s : me.surfaces)
                {
                    o.I32(s.material);
                    o.U32(s.faceFlags);
                    o.I32(s.geometryMode);
                    o.I32(s.lightingMode);
                    o.I32(s.textureMode);
                    o.F32(s.extraLight);
                    o.U32((uint32_t)(s.indices.size() / 3));
                    for (uint32_t i : s.indices)
                        o.U32(i);
                }
            }
        }
        chunks.emplace_back(kGeos, o.b);
    }
    bool bFrames = false;
    for (const Df2DfoNode& n : d.nodes)
        bFrames |= n.bFrame;
    if (bFrames)
    {
        Out o;
        o.U32((uint32_t)d.nodes.size());
        for (const Df2DfoNode& n : d.nodes)
        {
            o.U32(n.bFrame ? 1 : 0);
            if (!n.bFrame)
                continue;
            for (float f : n.ft)
                o.F32(f);
            for (float f : n.fq)
                o.F32(f);
            for (float f : n.pivot)
                o.F32(f);
        }
        chunks.emplace_back(kFram, o.b);
    }
    if (!d.points.empty())
    {
        Out o;
        o.U32((uint32_t)d.points.size());
        for (const Df2DfoPoint& p : d.points)
        {
            o.Str(p.name);
            o.I32(p.node);
            for (float f : p.t)
                o.F32(f);
            for (float f : p.q)
                o.F32(f);
        }
        chunks.emplace_back(kPnts, o.b);
    }
    if (d.bClip)
    {
        Out o;
        const Df2DfoClip& c = d.clip;
        o.Str(c.name);
        o.U32(c.flags);
        o.U32(c.typeMask);
        o.F32(c.fps);
        o.U32(c.frames);
        o.U32(c.joints);
        o.U32((uint32_t)c.markers.size());
        for (const Df2DfoMarker& m : c.markers)
        {
            o.F32(m.time);
            o.Str(m.name);
        }
        o.U32((uint32_t)c.tracks.size());
        for (const Df2DfoTrack& tr : c.tracks)
        {
            // Scales that are all 1 are the rest, and dropped as translations
            // equal to the rest are (22.09): the bit only when a key differs.
            bool bScales = false;
            for (float s : tr.scales)
                bScales = bScales || s != 1.0F;
            o.I32(tr.node);
            o.U32((tr.t.empty() ? 0U : (uint32_t)DF2DFO_TRACK_TRANSLATIONS) |
                  (bScales ? (uint32_t)DF2DFO_TRACK_SCALES : 0U));
            o.U32((uint32_t)tr.KeyCount());
            for (float f : tr.times)
                o.F32(f);
            for (float f : tr.t)
                o.F32(f);
            for (float f : tr.q)
                o.F32(f);
            if (bScales)
            {
                for (float f : tr.scales)
                    o.F32(f);
            }
        }
        chunks.emplace_back(kClip, o.b);
    }
    for (const auto& u : d.unknown)
        chunks.push_back(u);

    Out o;
    o.U8('D');
    o.U8('F');
    o.U8('O');
    o.U8(0);
    o.U16(DF2DFO_MAJOR);
    o.U16(d.minor);
    o.U32((uint32_t)chunks.size());
    o.U8((uint8_t)d.profile[0]);
    o.U8((uint8_t)d.profile[1]);
    o.U8((uint8_t)d.profile[2]);
    o.U8(d.profileRev);
    uint32_t at = (uint32_t)(16 + 12 * chunks.size());
    for (const auto& c : chunks)
    {
        o.U32(c.first);
        o.U32(at);
        o.U32((uint32_t)c.second.size());
        at += (uint32_t)((c.second.size() + 3) & ~(size_t)3);
    }
    for (const auto& c : chunks)
    {
        o.b.insert(o.b.end(), c.second.begin(), c.second.end());
        o.Pad();
    }
    out.swap(o.b);
    return true;
}

namespace
{

// The chunk table: id, offset, size, each checked to lie inside the file.
bool ReadTable(In& in, std::vector<uint32_t>& ids, std::vector<size_t>& offsets, std::vector<size_t>& sizes,
               uint16_t& minor, std::string& profile, uint8_t& profileRev, const char* pExpectedProfile,
               uint8_t expectedMaxRev, std::string& err)
{
    if (!in.Has(16) || std::memcmp(in.p, "DFO\0", 4) != 0)
        return err = "not a .dfo", false;
    in.at = 4;
    const uint16_t major = in.U16();
    minor = in.U16();
    if (major < DF2DFO_MAJOR)
        return err = "a .dfo " + std::to_string(major) + "." + std::to_string(minor) + ", older than the " +
                     std::to_string(DF2DFO_MAJOR) + "." + std::to_string(DF2DFO_MINOR) + " this reads: recompile it",
               false;
    if (major != DF2DFO_MAJOR)
        return err =
                   "a .dfo of major version " + std::to_string(major) + ", this reads " + std::to_string(DF2DFO_MAJOR),
               false;
    const uint32_t n = in.Count(12, 1024);
    const char aProf[4] = {(char)in.U8(), (char)in.U8(), (char)in.U8(), 0};
    profileRev = in.U8();
    if (in.bBad)
        return err = "a chunk table that does not fit the file", false;
    profile.assign(aProf, 3);
    if (!ValidProfile(profile, profileRev))
        return err = "a .dfo without a valid profile and revision in its header", false;
    if (pExpectedProfile && profile != pExpectedProfile)
        return err = "a .dfo for profile `" + profile + "` rev " + std::to_string(profileRev) +
                     ", this reader expects `" + pExpectedProfile + "`",
               false;
    if (pExpectedProfile && expectedMaxRev > 0 && profileRev > expectedMaxRev)
        return err = "a .dfo for profile `" + profile + "` rev " + std::to_string(profileRev) +
                     ", newer than supported rev " + std::to_string(expectedMaxRev),
               false;
    for (uint32_t i = 0; i < n; i++)
    {
        const uint32_t id = in.U32();
        const uint32_t off = in.U32();
        const uint32_t sz = in.U32();
        if (in.bBad || off > in.size || sz > in.size - off)
            return err = "a chunk that does not fit the file", false;
        ids.push_back(id);
        offsets.push_back(off);
        sizes.push_back(sz);
    }
    return true;
}

} // namespace

void df2Dfo_ChunkName(uint32_t id, char out[5])
{
    for (int i = 0; i < 4; i++)
    {
        const uint8_t ch = (uint8_t)((id >> (i * 8)) & 0xFFU);
        out[i] = (ch >= 0x20 && ch <= 0x7E) ? (char)ch : '?';
    }
    out[4] = 0;
}

bool df2Dfo_ReadInfo(const uint8_t* pData, size_t size, uint32_t& compilerVersion, uint64_t& sourceHash,
                     const char* pExpectedProfile, uint8_t expectedMaxRev)
{
    In in(pData, size);
    std::vector<uint32_t> ids;
    std::vector<size_t> offsets, sizes;
    uint16_t minor;
    std::string profile;
    uint8_t profileRev = 0;
    std::string err;
    if (!ReadTable(in, ids, offsets, sizes, minor, profile, profileRev, pExpectedProfile, expectedMaxRev, err))
        return false;
    for (size_t i = 0; i < ids.size(); i++)
    {
        if (ids[i] != kInfo)
            continue;
        In c(pData + offsets[i], sizes[i]);
        Df2Dfo d;
        if (!ReadInfoChunk(c, d))
            return false;
        compilerVersion = d.compilerVersion;
        sourceHash = d.sourceHash;
        return true;
    }
    return false;
}

bool df2Dfo_Read(const uint8_t* pData, size_t size, Df2Dfo& d, std::string& err, const char* pExpectedProfile,
                 uint8_t expectedMaxRev)
{
    d = Df2Dfo();
    In in(pData, size);
    std::vector<uint32_t> ids;
    std::vector<size_t> offsets, sizes;
    if (!ReadTable(in, ids, offsets, sizes, d.minor, d.profile, d.profileRev, pExpectedProfile, expectedMaxRev, err))
        return false;

    bool bInfo = false, bNode = false, bGeos = false;
    for (size_t i = 0; i < ids.size(); i++)
    {
        In c(pData + offsets[i], sizes[i]);
        const uint32_t id = ids[i];
        if (id == kInfo)
        {
            bInfo = ReadInfoChunk(c, d);
            if (!bInfo)
                return err = "an INFO chunk that ends early", false;
        }
        else if (id == kMats)
        {
            const uint32_t n = c.Count(4, DF2DFO_MAX_MATERIALS);
            for (uint32_t k = 0; k < n && !c.bBad; k++)
                d.materials.push_back(c.Str());
        }
        else if (id == kNode)
        {
            const uint32_t n = c.Count(44, DF2DFO_MAX_NODES);
            d.nodes.resize(n);
            for (uint32_t k = 0; k < n && !c.bBad; k++)
            {
                Df2DfoNode& nd = d.nodes[k];
                nd.name = c.Str();
                nd.parent = c.I32();
                nd.type = c.U32();
                nd.flags = c.U32();
                for (float& f : nd.t)
                    f = c.F32();
                for (float& f : nd.q)
                    f = c.F32();
            }
            bNode = !c.bBad;
        }
        else if (id == kGeos)
            bGeos = ReadGeos(c, d);
        else if (id == kFram)
        {
            // After NODE in every file this writes; a FRAM that comes first
            // or counts other nodes is refused rather than guessed at.
            const uint32_t n = c.U32();
            if (!bNode || n != d.nodes.size())
                return err = "a FRAM chunk that does not follow its NODE chunk node for node", false;
            for (uint32_t k = 0; k < n && !c.bBad; k++)
            {
                Df2DfoNode& nd = d.nodes[k];
                nd.bFrame = c.U32() != 0;
                if (!nd.bFrame)
                    continue;
                for (float& f : nd.ft)
                    f = c.F32();
                for (float& f : nd.fq)
                    f = c.F32();
                for (float& f : nd.pivot)
                    f = c.F32();
            }
        }
        else if (id == kClip)
        {
            Df2DfoClip& cl = d.clip;
            d.bClip = true;
            cl.name = c.Str();
            cl.flags = c.U32();
            cl.typeMask = c.U32();
            cl.fps = c.F32();
            cl.frames = c.U32();
            cl.joints = c.U32();
            const uint32_t nm = c.Count(8, DF2DFO_MAX_MARKERS);
            cl.markers.resize(nm);
            for (uint32_t k = 0; k < nm && !c.bBad; k++)
            {
                cl.markers[k].time = c.F32();
                cl.markers[k].name = c.Str();
            }
            const uint32_t nt = c.Count(12, DF2DFO_MAX_NODES);
            cl.tracks.resize(nt);
            for (uint32_t k = 0; k < nt && !c.bBad; k++)
            {
                Df2DfoTrack& tr = cl.tracks[k];
                tr.node = c.I32();
                const uint32_t bits = c.U32();
                // A bit this reader does not know is a field it cannot step
                // over: refused, by name, rather than read as the next track.
                const uint32_t unknownBits =
                    bits & ~((uint32_t)DF2DFO_TRACK_TRANSLATIONS | (uint32_t)DF2DFO_TRACK_SCALES);
                if (!c.bBad && unknownBits)
                {
                    char aMsg[96];
                    std::snprintf(aMsg, sizeof(aMsg),
                                  "a CLIP track with bit 0x%X, which this reader (%d.%d) does not know",
                                  unknownBits, (int)DF2DFO_MAJOR, (int)DF2DFO_MINOR);
                    return err = aMsg, false;
                }
                const uint32_t nk = c.Count(20, DF2DFO_MAX_KEYS);
                ReadFloats(c, tr.times, nk);
                if (bits & DF2DFO_TRACK_TRANSLATIONS)
                    ReadFloats(c, tr.t, (size_t)nk * 3);
                ReadFloats(c, tr.q, (size_t)nk * 4);
                if (bits & DF2DFO_TRACK_SCALES)
                    ReadFloats(c, tr.scales, nk);
            }
        }
        else if (id == kPnts)
        {
            const uint32_t n = c.Count(36, DF2DFO_MAX_POINTS);
            d.points.resize(n);
            for (uint32_t k = 0; k < n && !c.bBad; k++)
            {
                Df2DfoPoint& p = d.points[k];
                p.name = c.Str();
                p.node = c.I32();
                for (float& f : p.t)
                    f = c.F32();
                for (float& f : p.q)
                    f = c.F32();
            }
        }
        else
            d.unknown.emplace_back(id, std::vector<uint8_t>(pData + offsets[i], pData + offsets[i] + sizes[i]));
        if (c.bBad)
        {
            char a[5];
            df2Dfo_ChunkName(id, a);
            return err = std::string("a ") + a + " chunk that ends early or counts past its end", false;
        }
    }
    if (!bInfo || !bNode || bGeos == d.bClip)
        return err = "a .dfo without its INFO and NODE, and GEOS for a model or "
                     "CLIP for a clip",
               false;
    if (!Validate(d, err))
        return false;
    // FMT-92: the box is the one the vertices make, to a rounding.
    float lo[3], hi[3];
    df2Dfo_Bounds(d, lo, hi);
    for (int k = 0; k < 3; k++)
    {
        const float a[2] = {d.boundsMin[k], d.boundsMax[k]}, b[2] = {lo[k], hi[k]};
        for (int e = 0; e < 2; e++)
        {
            if (!std::isfinite(a[e]) || std::fabs(a[e] - b[e]) > 1e-5F * (1.0F + std::fabs(b[e])))
            {
                char aMsg[160];
                std::snprintf(aMsg, sizeof(aMsg), "an INFO box whose %s %c is %g, and the vertices make it %g",
                              e ? "max" : "min", "xyz"[k], (double)a[e], (double)b[e]);
                return err = aMsg, false;
            }
        }
    }
    return true;
}

void df2Dfo_Bounds(const Df2Dfo& d, float min[3], float max[3])
{
    double lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};
    bool bAny = false;
    for (const std::vector<Df2DfoMesh>& gs : d.geosets)
    {
        for (const Df2DfoMesh& me : gs)
        {
            for (size_t v = 0; v + 3 <= me.positions.size(); v += 3)
            {
                double p[3];
                ToModel(d, me.node < (int32_t)d.nodes.size() ? me.node : -1, &me.positions[v], p);
                for (int k = 0; k < 3; k++)
                {
                    lo[k] = bAny && lo[k] < p[k] ? lo[k] : p[k];
                    hi[k] = bAny && hi[k] > p[k] ? hi[k] : p[k];
                }
                bAny = true;
            }
        }
    }
    for (int k = 0; k < 3; k++)
    {
        min[k] = (float)lo[k];
        max[k] = (float)hi[k];
    }
}

bool df2Dfo_IsEventName(const std::string& s)
{
    if (s.empty() || s.size() > 31)
        return false;
    for (char c : s)
    {
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
            return false;
    }
    return true;
}
