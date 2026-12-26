/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/model.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace df3migrate
{

namespace
{

// A bounded reader: every read says whether it fitted.
struct Bytes
{
    const uint8_t* p;
    size_t size;

    bool Has(size_t at, size_t n) const
    {
        return at <= size && n <= size - at;
    }
    int32_t I32(size_t at) const
    {
        int32_t v;
        memcpy(&v, p + at, 4);
        return v;
    }
    uint32_t U32(size_t at) const
    {
        uint32_t v;
        memcpy(&v, p + at, 4);
        return v;
    }
    float F32(size_t at) const
    {
        float v;
        memcpy(&v, p + at, 4);
        return v;
    }
    int16_t I16(size_t at) const
    {
        int16_t v;
        memcpy(&v, p + at, 2);
        return v;
    }
    std::string Str(size_t at, size_t n) const
    {
        size_t len = 0;
        while (len < n && p[at + len])
            len++;
        return std::string((const char*)p + at, len);
    }
};

bool Off(const Bytes& b, int64_t at, int64_t n)
{
    return at >= 0 && n >= 0 && b.Has((size_t)at, (size_t)n);
}

void Read34(const Bytes& b, size_t at, Mat34 m)
{
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            m[r][c] = b.F32(at + (size_t)(r * 4 + c) * 4);
}

const uint32_t kGlmIdent = ('M' << 24) + ('G' << 16) + ('L' << 8) + '2';
const uint32_t kGlaIdent = ('A' << 24) + ('G' << 16) + ('L' << 8) + '2';
const uint32_t kMd3Ident = ('3' << 24) + ('P' << 16) + ('D' << 8) + 'I';

} // namespace

// ---------------------------------------------------------------------------

bool ReadGlm(const uint8_t* pData, size_t size, Glm& out, std::string& err)
{
    const Bytes b{pData, size};
    out = Glm();
    const size_t kHeader = 164;
    if (!b.Has(0, kHeader) || b.U32(0) != kGlmIdent)
    {
        err = "not a .glm";
        return false;
    }
    if (b.I32(4) != 6)
    {
        err = ".glm version " + std::to_string(b.I32(4)) + " (6 is read)";
        return false;
    }
    out.name = b.Str(8, 64);
    out.animName = b.Str(72, 64);
    out.numBones = b.I32(140);
    const int numLods = b.I32(144);
    const int ofsLods = b.I32(148);
    const int numSurfaces = b.I32(152);
    if (numLods < 1 || numLods > 16 || numSurfaces < 0 || numSurfaces > 4096 || out.numBones < 0)
    {
        err = ".glm: counts out of range";
        return false;
    }

    // The hierarchy: an offset table right after the header, each offset from
    // the table's start.
    if (!Off(b, kHeader, (int64_t)numSurfaces * 4))
    {
        err = ".glm: the surface table runs past the file";
        return false;
    }
    for (int s = 0; s < numSurfaces; s++)
    {
        const int64_t at = (int64_t)kHeader + b.I32(kHeader + (size_t)s * 4);
        if (!Off(b, at, 64 + 4 + 64 + 4 + 4 + 4))
        {
            err = ".glm: surface " + std::to_string(s) + " is outside the file";
            return false;
        }
        GlmSurfaceInfo info;
        info.name = b.Str((size_t)at, 64);
        info.flags = b.U32((size_t)at + 64);
        info.shader = b.Str((size_t)at + 68, 64);
        info.parent = b.I32((size_t)at + 136);
        const int numChildren = b.I32((size_t)at + 140);
        if (numChildren < 0 || numChildren > numSurfaces || !Off(b, at + 144, (int64_t)numChildren * 4))
        {
            err = ".glm: surface " + info.name + " has a bad child list";
            return false;
        }
        for (int c = 0; c < numChildren; c++)
            info.children.push_back(b.I32((size_t)at + 144 + (size_t)c * 4));
        if (info.parent < -1 || info.parent >= numSurfaces)
        {
            err = ".glm: surface " + info.name + " has a parent out of range";
            return false;
        }
        out.surfaces.push_back(info);
    }

    // LODs: a header holding the offset to the next, then a table of surface
    // offsets relative to the table.
    int64_t lod = ofsLods;
    for (int l = 0; l < numLods; l++)
    {
        if (!Off(b, lod, 4 + (int64_t)numSurfaces * 4))
        {
            err = ".glm: LOD " + std::to_string(l) + " is outside the file";
            return false;
        }
        const int64_t table = lod + 4;
        std::vector<GlmSurface> surfs((size_t)numSurfaces);
        for (int s = 0; s < numSurfaces; s++)
        {
            const int64_t at = table + b.I32((size_t)table + (size_t)s * 4);
            if (!Off(b, at, 40))
            {
                err = ".glm: LOD " + std::to_string(l) + " surface " + std::to_string(s) + " is outside the file";
                return false;
            }
            const int numVerts = b.I32((size_t)at + 12);
            const int ofsVerts = b.I32((size_t)at + 16);
            const int numTris = b.I32((size_t)at + 20);
            const int ofsTris = b.I32((size_t)at + 24);
            const int numRefs = b.I32((size_t)at + 28);
            const int ofsRefs = b.I32((size_t)at + 32);
            if (numVerts < 0 || numTris < 0 || numRefs < 0 || numRefs > 32 || !Off(b, at + ofsVerts, (int64_t)numVerts * 40) ||
                !Off(b, at + ofsTris, (int64_t)numTris * 12) || !Off(b, at + ofsRefs, (int64_t)numRefs * 4))
            {
                err = ".glm: LOD " + std::to_string(l) + " surface " + out.surfaces[(size_t)s].name +
                      " has counts or offsets outside the file";
                return false;
            }
            GlmSurface& gs = surfs[(size_t)s];
            for (int r = 0; r < numRefs; r++)
            {
                const int ref = b.I32((size_t)(at + ofsRefs) + (size_t)r * 4);
                if (ref < 0 || (out.numBones > 0 && ref >= out.numBones))
                {
                    err = ".glm: surface " + out.surfaces[(size_t)s].name + " names bone " + std::to_string(ref) +
                          " of " + std::to_string(out.numBones);
                    return false;
                }
                gs.boneRefs.push_back(ref);
            }
            const size_t vAt = (size_t)(at + ofsVerts);
            const size_t tAt = vAt + (size_t)numVerts * 32; // texture coordinates follow the vertices
            for (int v = 0; v < numVerts; v++)
            {
                const size_t p = vAt + (size_t)v * 32;
                GlmVertex gv;
                for (int k = 0; k < 3; k++)
                {
                    gv.normal[k] = b.F32(p + (size_t)k * 4);
                    gv.pos[k] = b.F32(p + 12 + (size_t)k * 4);
                }
                const uint32_t packed = b.U32(p + 24);
                gv.numWeights = (int)(packed >> 30) + 1;
                float total = 0;
                for (int w = 0; w < gv.numWeights; w++)
                {
                    gv.bone[w] = (uint8_t)((packed >> (5 * w)) & 31);
                    if ((int)gv.bone[w] >= numRefs)
                    {
                        err = ".glm: surface " + out.surfaces[(size_t)s].name + " vertex " + std::to_string(v) +
                              " names a bone reference it does not have";
                        return false;
                    }
                    if (w == gv.numWeights - 1)
                        gv.weight[w] = 1.0f - total;
                    else
                    {
                        const int t = pData[p + 28 + (size_t)w] | ((packed >> (12 + w * 2)) & 0x300);
                        gv.weight[w] = t * (1.0f / 1023.0f);
                        total += gv.weight[w];
                    }
                }
                for (int w = gv.numWeights; w < 4; w++)
                {
                    gv.bone[w] = 0;
                    gv.weight[w] = 0;
                }
                gv.uv[0] = b.F32(tAt + (size_t)v * 8);
                gv.uv[1] = b.F32(tAt + (size_t)v * 8 + 4);
                gs.verts.push_back(gv);
            }
            for (int t = 0; t < numTris * 3; t++)
            {
                const int32_t i = b.I32((size_t)(at + ofsTris) + (size_t)t * 4);
                if (i < 0 || i >= numVerts)
                {
                    err = ".glm: surface " + out.surfaces[(size_t)s].name + " has a triangle index out of range";
                    return false;
                }
                gs.tris.push_back((uint32_t)i);
            }
        }
        out.lods.push_back(std::move(surfs));
        const int next = b.I32((size_t)lod);
        if (next <= 0)
        {
            if (l + 1 < numLods)
            {
                err = ".glm: LOD " + std::to_string(l) + " does not say where the next one is";
                return false;
            }
            break;
        }
        lod += next;
    }
    return true;
}

// ---------------------------------------------------------------------------

void UnCompressQuat(const uint8_t comp[14], Mat34 mat)
{
    uint16_t in[7];
    memcpy(in, comp, 14);
    const float w = in[0] / 16383.0f - 2.0f;
    const float x = in[1] / 16383.0f - 2.0f;
    const float y = in[2] / 16383.0f - 2.0f;
    const float z = in[3] / 16383.0f - 2.0f;
    const float fTx = 2.0f * x, fTy = 2.0f * y, fTz = 2.0f * z;
    const float fTwx = fTx * w, fTwy = fTy * w, fTwz = fTz * w;
    const float fTxx = fTx * x, fTxy = fTy * x, fTxz = fTz * x;
    const float fTyy = fTy * y, fTyz = fTz * y, fTzz = fTz * z;
    mat[0][0] = 1.0f - (fTyy + fTzz);
    mat[0][1] = fTxy - fTwz;
    mat[0][2] = fTxz + fTwy;
    mat[1][0] = fTxy + fTwz;
    mat[1][1] = 1.0f - (fTxx + fTzz);
    mat[1][2] = fTyz - fTwx;
    mat[2][0] = fTxz - fTwy;
    mat[2][1] = fTyz + fTwx;
    mat[2][2] = 1.0f - (fTxx + fTyy);
    mat[0][3] = in[4] / 64.0f - 512.0f;
    mat[1][3] = in[5] / 64.0f - 512.0f;
    mat[2][3] = in[6] / 64.0f - 512.0f;
}

void Mul34(const Mat34 a, const Mat34 b, Mat34 out)
{
    Mat34 r;
    for (int i = 0; i < 3; i++)
    {
        for (int j = 0; j < 4; j++)
        {
            r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j] + (j == 3 ? a[i][3] : 0.0f);
        }
    }
    memcpy(out, r, sizeof(Mat34));
}

void Inverse34(const Mat34 a, Mat34 out)
{
    // The general 3x3 inverse, then the translation: base poses are rotations
    // with a scale, and a transposition would be wrong for the scale.
    const double m00 = a[0][0], m01 = a[0][1], m02 = a[0][2];
    const double m10 = a[1][0], m11 = a[1][1], m12 = a[1][2];
    const double m20 = a[2][0], m21 = a[2][1], m22 = a[2][2];
    const double det = m00 * (m11 * m22 - m12 * m21) - m01 * (m10 * m22 - m12 * m20) + m02 * (m10 * m21 - m11 * m20);
    const double id = det != 0.0 ? 1.0 / det : 0.0;
    double r[3][3] = {{(m11 * m22 - m12 * m21) * id, (m02 * m21 - m01 * m22) * id, (m01 * m12 - m02 * m11) * id},
                      {(m12 * m20 - m10 * m22) * id, (m00 * m22 - m02 * m20) * id, (m02 * m10 - m00 * m12) * id},
                      {(m10 * m21 - m11 * m20) * id, (m01 * m20 - m00 * m21) * id, (m00 * m11 - m01 * m10) * id}};
    for (int i = 0; i < 3; i++)
    {
        out[i][0] = (float)r[i][0];
        out[i][1] = (float)r[i][1];
        out[i][2] = (float)r[i][2];
        out[i][3] = (float)-(r[i][0] * a[0][3] + r[i][1] * a[1][3] + r[i][2] * a[2][3]);
    }
}

bool ReadGla(const uint8_t* pData, size_t size, Gla& out, std::string& err)
{
    const Bytes b{pData, size};
    out = Gla();
    const size_t kHeader = 100;
    if (!b.Has(0, kHeader) || b.U32(0) != kGlaIdent)
    {
        err = "not a .gla";
        return false;
    }
    if (b.I32(4) != 6)
    {
        err = ".gla version " + std::to_string(b.I32(4)) + " (6 is read)";
        return false;
    }
    out.name = b.Str(8, 64);
    out.scale = b.F32(72);
    out.numFrames = b.I32(76);
    const int ofsFrames = b.I32(80);
    const int numBones = b.I32(84);
    const int ofsPool = b.I32(88);
    const int ofsEnd = b.I32(96);
    if (numBones < 1 || numBones > 256 || out.numFrames < 1 || !Off(b, kHeader, (int64_t)numBones * 4))
    {
        err = ".gla: counts out of range";
        return false;
    }
    for (int i = 0; i < numBones; i++)
    {
        const int64_t at = (int64_t)kHeader + b.I32(kHeader + (size_t)i * 4);
        if (!Off(b, at, 64 + 8 + 96 + 4))
        {
            err = ".gla: bone " + std::to_string(i) + " is outside the file";
            return false;
        }
        GlaBone bone;
        bone.name = b.Str((size_t)at, 64);
        bone.flags = b.U32((size_t)at + 64);
        bone.parent = b.I32((size_t)at + 68);
        Read34(b, (size_t)at + 72, bone.basePose);
        Read34(b, (size_t)at + 120, bone.basePoseInv);
        if (bone.parent < -1 || bone.parent >= numBones || bone.parent == i)
        {
            // Not "before it": Academy's face (52) is the parent of the brow
            // (16). GlaLocal needs only the parent's base pose.
            err = ".gla: bone " + bone.name + " has a parent out of range";
            return false;
        }
        out.bones.push_back(bone);
    }
    const int64_t indexBytes = (int64_t)out.numFrames * numBones * 3;
    if (!Off(b, ofsFrames, indexBytes) || ofsPool < 0 || ofsEnd > (int64_t)size || ofsPool > ofsEnd)
    {
        err = ".gla: the frame index or the pool is outside the file";
        return false;
    }
    const size_t poolCount = (size_t)(ofsEnd - ofsPool) / 14;
    out.index.resize((size_t)out.numFrames * (size_t)numBones);
    for (size_t i = 0; i < out.index.size(); i++)
    {
        const uint8_t* p = pData + ofsFrames + i * 3;
        out.index[i] = (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16;
        if (out.index[i] >= poolCount)
        {
            err = ".gla: a frame names a compressed bone past the pool";
            return false;
        }
    }
    out.pool.assign(pData + ofsPool, pData + ofsPool + poolCount * 14);
    return true;
}

void GlaAnim(const Gla& gla, int frame, int bone, Mat34 out)
{
    const uint32_t i = gla.index[(size_t)frame * gla.bones.size() + (size_t)bone];
    UnCompressQuat(&gla.pool[(size_t)i * 14], out);
}

void GlaLocal(const Gla& gla, int frame, int bone, Mat34 out)
{
    Mat34 anim, m;
    GlaAnim(gla, frame, bone, anim);
    Mul34(anim, gla.bones[(size_t)bone].basePose, m);
    const int parent = gla.bones[(size_t)bone].parent;
    if (parent < 0)
    {
        memcpy(out, m, sizeof(Mat34));
        return;
    }
    Mul34(gla.bones[(size_t)parent].basePoseInv, m, out);
}

// ---------------------------------------------------------------------------

bool ReadMd3(const uint8_t* pData, size_t size, Md3& out, std::string& err)
{
    const Bytes b{pData, size};
    out = Md3();
    if (!b.Has(0, 108) || b.U32(0) != kMd3Ident)
    {
        err = "not an .md3";
        return false;
    }
    if (b.I32(4) != 15)
    {
        err = ".md3 version " + std::to_string(b.I32(4)) + " (15 is read)";
        return false;
    }
    out.name = b.Str(8, 64);
    out.numFrames = b.I32(76);
    const int numTags = b.I32(80);
    const int numSurfaces = b.I32(84);
    const int ofsTags = b.I32(96);
    const int ofsSurfaces = b.I32(100);
    if (out.numFrames < 1 || out.numFrames > 4096 || numTags < 0 || numTags > 256 || numSurfaces < 0 ||
        numSurfaces > 256 || !Off(b, ofsTags, (int64_t)out.numFrames * numTags * 112))
    {
        err = ".md3: counts or the tags out of range";
        return false;
    }
    for (int f = 0; f < out.numFrames; f++)
    {
        std::vector<Md3Tag> tags;
        for (int t = 0; t < numTags; t++)
        {
            const size_t at = (size_t)ofsTags + ((size_t)f * numTags + (size_t)t) * 112;
            Md3Tag tag;
            tag.name = b.Str(at, 64);
            for (int k = 0; k < 3; k++)
                tag.origin[k] = b.F32(at + 64 + (size_t)k * 4);
            for (int r = 0; r < 3; r++)
                for (int c = 0; c < 3; c++)
                    tag.axis[r][c] = b.F32(at + 76 + (size_t)(r * 3 + c) * 4);
            tags.push_back(tag);
        }
        out.tags.push_back(tags);
    }
    int64_t at = ofsSurfaces;
    for (int s = 0; s < numSurfaces; s++)
    {
        if (!Off(b, at, 108))
        {
            err = ".md3: surface " + std::to_string(s) + " is outside the file";
            return false;
        }
        Md3Surface ms;
        ms.name = b.Str((size_t)at + 4, 64);
        const int frames = b.I32((size_t)at + 72);
        const int numShaders = b.I32((size_t)at + 76);
        ms.numVerts = b.I32((size_t)at + 80);
        const int numTris = b.I32((size_t)at + 84);
        const int ofsTris = b.I32((size_t)at + 88);
        const int ofsShaders = b.I32((size_t)at + 92);
        const int ofsSt = b.I32((size_t)at + 96);
        const int ofsXyz = b.I32((size_t)at + 100);
        const int ofsEnd = b.I32((size_t)at + 104);
        if (ms.numVerts == 0 && numTris == 0)
        {
            if (ofsEnd <= 0)
                break;
            at += ofsEnd;
            continue;
        }
        if (frames != out.numFrames || ms.numVerts < 0 || numTris < 0 || numShaders < 0 ||
            !Off(b, at + ofsShaders, (int64_t)numShaders * 68) || !Off(b, at + ofsTris, (int64_t)numTris * 12) ||
            !Off(b, at + ofsSt, (int64_t)ms.numVerts * 8) || !Off(b, at + ofsXyz, (int64_t)frames * ms.numVerts * 8) ||
            ofsEnd <= 0)
        {
            err = ".md3: surface " + ms.name + " has counts or offsets outside the file";
            return false;
        }
        for (int i = 0; i < numShaders; i++)
            ms.shaders.push_back(b.Str((size_t)(at + ofsShaders) + (size_t)i * 68, 64));
        for (int i = 0; i < numTris * 3; i++)
        {
            const int32_t v = b.I32((size_t)(at + ofsTris) + (size_t)i * 4);
            if (v < 0 || v >= ms.numVerts)
            {
                err = ".md3: surface " + ms.name + " has a triangle index out of range";
                return false;
            }
            ms.tris.push_back((uint32_t)v);
        }
        for (int i = 0; i < ms.numVerts * 2; i++)
            ms.st.push_back(b.F32((size_t)(at + ofsSt) + (size_t)i * 4));
        const double kToRad = 2.0 * M_PI / 256.0;
        for (int i = 0; i < frames * ms.numVerts; i++)
        {
            const size_t p = (size_t)(at + ofsXyz) + (size_t)i * 8;
            for (int k = 0; k < 3; k++)
                ms.xyz.push_back(b.I16(p + (size_t)k * 2) / 64.0f);
            // The normal is two angles in one short: latitude high, longitude low.
            const uint16_t n = (uint16_t)b.I16(p + 6);
            const double lat = ((n >> 8) & 0xff) * kToRad;
            const double lng = (n & 0xff) * kToRad;
            ms.normal.push_back((float)(cos(lat) * sin(lng)));
            ms.normal.push_back((float)(sin(lat) * sin(lng)));
            ms.normal.push_back((float)cos(lng));
        }
        out.surfaces.push_back(std::move(ms));
        at += ofsEnd;
    }
    return true;
}

// ---------------------------------------------------------------------------

bool ParseAnimationCfg(const std::string& text, std::vector<AnimCfgEntry>& out, std::string& err)
{
    out.clear();
    size_t start = 0;
    int lineNo = 0;
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        lineNo++;
        const size_t cut = line.find("//");
        if (cut != std::string::npos)
            line.resize(cut);
        std::vector<std::string> f;
        size_t i = 0;
        while (i < line.size())
        {
            while (i < line.size() && isspace((unsigned char)line[i]))
                i++;
            size_t j = i;
            while (j < line.size() && !isspace((unsigned char)line[j]))
                j++;
            if (j > i)
                f.push_back(line.substr(i, j - i));
            i = j;
        }
        if (f.empty())
            continue;
        char* pEnd = nullptr;
        AnimCfgEntry e;
        bool bOk = f.size() == 5;
        if (bOk)
        {
            e.name = f[0];
            for (char& c : e.name)
                c = (char)toupper((unsigned char)c);
            e.first = (int)strtol(f[1].c_str(), &pEnd, 10);
            bOk = bOk && *pEnd == '\0';
            e.count = (int)strtol(f[2].c_str(), &pEnd, 10);
            bOk = bOk && *pEnd == '\0';
            e.loop = (int)strtol(f[3].c_str(), &pEnd, 10);
            bOk = bOk && *pEnd == '\0';
            e.fps = strtof(f[4].c_str(), &pEnd);
            bOk = bOk && *pEnd == '\0';
        }
        if (!bOk)
        {
            err = "animation.cfg line " + std::to_string(lineNo) + ": not `name first count loop fps`";
            return false;
        }
        out.push_back(e);
    }
    return true;
}

} // namespace df3migrate
