/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".

The glTF builder (Num, Str, the Gltf struct) is DF2's, df2engine
tools/migrate/model.cpp (MIG-04), adapted by the owner's decision of
24 September 2026 (AMG-01). Same licence.
===========================================================================
*/

#include "tools/migrate/gltf.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <array>
#include <map>
#include <set>

namespace df3migrate
{

namespace
{

// B, the change of basis to glTF's (see gltf.h). Quake 3's space (x forward,
// y left, z up): glTF (X, Y, Z) = (y, z, x). Ghoul2's (the model faces -y, x
// is its left, z up): glTF (X, Y, Z) = (x, z, -y). Both are rotations.
// Each is a signed permutation: glTF axis i reads game axis kAxis[i] times
// kSign[i]. Applied as such -- no products with zeros -- so that a value
// is copied bit for bit (the Q3 files stay byte for byte what they were).
const int kAxisQ3[3] = {1, 2, 0};
const double kSignQ3[3] = {1, 1, 1};
const int kAxisG2[3] = {0, 2, 1};
const double kSignG2[3] = {1, 1, -1};

void Basis(const double q[3], double out[3], ModelSpace s)
{
    const int* a = s == ModelSpace::G2 ? kAxisG2 : kAxisQ3;
    const double* g = s == ModelSpace::G2 ? kSignG2 : kSignQ3;
    for (int i = 0; i < 3; i++)
        out[i] = g[i] < 0 ? -q[a[i]] : q[a[i]];
}

// B R B^T: a rotation of the game's space as the same rotation of glTF's.
void RotationToGltf(const double r[3][3], double out[3][3], ModelSpace s = ModelSpace::Q3)
{
    const int* a = s == ModelSpace::G2 ? kAxisG2 : kAxisQ3;
    const double* g = s == ModelSpace::G2 ? kSignG2 : kSignQ3;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            out[i][j] = (g[i] * g[j] < 0) ? -r[a[i]][a[j]] : r[a[i]][a[j]];
}

// A rotation matrix as a unit quaternion (x, y, z, w).
void Quaternion(const double m[3][3], double q[4])
{
    const double tr = m[0][0] + m[1][1] + m[2][2];
    if (tr > 0)
    {
        const double s = sqrt(tr + 1.0) * 2;
        q[3] = 0.25 * s;
        q[0] = (m[2][1] - m[1][2]) / s;
        q[1] = (m[0][2] - m[2][0]) / s;
        q[2] = (m[1][0] - m[0][1]) / s;
    }
    else if (m[0][0] > m[1][1] && m[0][0] > m[2][2])
    {
        const double s = sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2;
        q[3] = (m[2][1] - m[1][2]) / s;
        q[0] = 0.25 * s;
        q[1] = (m[0][1] + m[1][0]) / s;
        q[2] = (m[0][2] + m[2][0]) / s;
    }
    else if (m[1][1] > m[2][2])
    {
        const double s = sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2;
        q[3] = (m[0][2] - m[2][0]) / s;
        q[0] = (m[0][1] + m[1][0]) / s;
        q[1] = 0.25 * s;
        q[2] = (m[1][2] + m[2][1]) / s;
    }
    else
    {
        const double s = sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2;
        q[3] = (m[1][0] - m[0][1]) / s;
        q[0] = (m[0][2] + m[2][0]) / s;
        q[1] = (m[1][2] + m[2][1]) / s;
        q[2] = 0.25 * s;
    }
    const double len = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int i = 0; i < 4; i++)
        q[i] /= len;
    // One sign for one rotation, so that the same pose writes the same bytes.
    if (q[3] < 0)
    {
        for (int i = 0; i < 4; i++)
            q[i] = -q[i];
    }
}

// The rotation matrix of a unit quaternion (w, x, y, z).
void FromQuaternion(const double w, const double x, const double y, const double z, double r[3][3])
{
    r[0][0] = 1 - 2 * (y * y + z * z);
    r[0][1] = 2 * (x * y - w * z);
    r[0][2] = 2 * (x * z + w * y);
    r[1][0] = 2 * (x * y + w * z);
    r[1][1] = 1 - 2 * (x * x + z * z);
    r[1][2] = 2 * (y * z - w * x);
    r[2][0] = 2 * (x * z - w * y);
    r[2][1] = 2 * (y * z + w * x);
    r[2][2] = 1 - 2 * (x * x + y * y);
}

// The eigenvector of the largest eigenvalue of a symmetric 4x4 (Jacobi).
void LargestEigenvector(double a[4][4], double v[4])
{
    double V[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
    for (int sweep = 0; sweep < 64; sweep++)
    {
        double off = 0;
        for (int p = 0; p < 4; p++)
            for (int q = p + 1; q < 4; q++)
                off += a[p][q] * a[p][q];
        if (off < 1e-30)
            break;
        for (int p = 0; p < 4; p++)
        {
            for (int q = p + 1; q < 4; q++)
            {
                if (fabs(a[p][q]) < 1e-300)
                    continue;
                const double theta = (a[q][q] - a[p][p]) / (2 * a[p][q]);
                const double t = (theta >= 0 ? 1.0 : -1.0) / (fabs(theta) + sqrt(theta * theta + 1));
                const double c = 1 / sqrt(t * t + 1);
                const double s = t * c;
                for (int k = 0; k < 4; k++)
                {
                    const double akp = a[k][p], akq = a[k][q];
                    a[k][p] = c * akp - s * akq;
                    a[k][q] = s * akp + c * akq;
                }
                for (int k = 0; k < 4; k++)
                {
                    const double apk = a[p][k], aqk = a[q][k];
                    a[p][k] = c * apk - s * aqk;
                    a[q][k] = s * apk + c * aqk;
                }
                for (int k = 0; k < 4; k++)
                {
                    const double vkp = V[k][p], vkq = V[k][q];
                    V[k][p] = c * vkp - s * vkq;
                    V[k][q] = s * vkp + c * vkq;
                }
            }
        }
    }
    int best = 0;
    for (int i = 1; i < 4; i++)
    {
        if (a[i][i] > a[best][best])
            best = i;
    }
    for (int i = 0; i < 4; i++)
        v[i] = V[i][best];
}

// ---------------------------------------------------------------------------
// Writing glTF: a JSON text and a binary buffer (DF2's).

std::string Num(double d)
{
    if (fabs(d) < 1e-12)
        d = 0.0;
    char a[40];
    snprintf(a, sizeof(a), "%.9g", d);
    return a;
}

std::string Str(const std::string& s)
{
    std::string o = "\"";
    for (unsigned char c : s)
    {
        if (c == '"' || c == '\\')
        {
            o += '\\';
            o += (char)c;
        }
        else if (c < 0x20 || c == 0x7f)
        {
            char a[8];
            snprintf(a, sizeof(a), "\\u%04x", c);
            o += a;
        }
        else
            o += (char)c;
    }
    return o + "\"";
}

std::string Arr(const double* p, int n)
{
    std::string o = "[";
    for (int i = 0; i < n; i++)
        o += (i ? "," : "") + Num(p[i]);
    return o + "]";
}

struct Gltf
{
    std::vector<uint8_t> bin;
    std::vector<std::string> bufferViews, accessors, meshes, materials, nodes, textures, images, skins, animations;
    std::vector<std::string> variants; // KHR_materials_variants: {"name":..} each
    std::map<std::string, int> materialIndex, imageTexture;

    void Align()
    {
        while (bin.size() % 4)
            bin.push_back(0);
    }

    int View(const void* p, size_t bytes, int target)
    {
        Align();
        const size_t offset = bin.size();
        const uint8_t* b = static_cast<const uint8_t*>(p);
        bin.insert(bin.end(), b, b + bytes);
        std::string v =
            "{\"buffer\":0,\"byteOffset\":" + std::to_string(offset) + ",\"byteLength\":" + std::to_string(bytes);
        if (target)
            v += ",\"target\":" + std::to_string(target);
        bufferViews.push_back(v + "}");
        return (int)bufferViews.size() - 1;
    }

    // Floats with `comps` components each; min/max written when asked
    // (POSITION and animation input need them), exactly, because a reader
    // checks the bounds against the floats themselves.
    int Floats(const std::vector<float>& f, int comps, const char* pType, bool bMinMax, int target)
    {
        if (f.empty() || comps <= 0 || f.size() < (size_t)comps)
            return -1;
        const int view = View(f.data(), f.size() * sizeof(float), target);
        const size_t count = f.size() / (size_t)comps;
        std::string a = "{\"bufferView\":" + std::to_string(view) +
                        ",\"componentType\":5126,\"count\":" + std::to_string(count) + ",\"type\":\"" + pType + "\"";
        if (bMinMax && count)
        {
            float mn[16], mx[16];
            for (int c = 0; c < comps; c++)
                mn[c] = mx[c] = f[(size_t)c];
            for (size_t i = 0; i < count; i++)
            {
                for (int c = 0; c < comps; c++)
                {
                    mn[c] = std::min(mn[c], f[i * comps + c]);
                    mx[c] = std::max(mx[c], f[i * comps + c]);
                }
            }
            auto exact = [](const float* p, int n) {
                std::string o = "[";
                for (int i = 0; i < n; i++)
                {
                    char b[40];
                    snprintf(b, sizeof(b), "%.9g", (double)p[i]);
                    o += (i ? "," : "") + std::string(b);
                }
                return o + "]";
            };
            a += ",\"min\":" + exact(mn, comps) + ",\"max\":" + exact(mx, comps);
        }
        accessors.push_back(a + "}");
        return (int)accessors.size() - 1;
    }

    int Indices(const std::vector<uint32_t>& idx, uint32_t numVerts)
    {
        int view;
        int type;
        if (numVerts <= 65535)
        {
            std::vector<uint16_t> s(idx.begin(), idx.end());
            view = View(s.data(), s.size() * 2, 34963);
            type = 5123;
        }
        else
        {
            view = View(idx.data(), idx.size() * 4, 34963);
            type = 5125;
        }
        accessors.push_back("{\"bufferView\":" + std::to_string(view) + ",\"componentType\":" + std::to_string(type) +
                            ",\"count\":" + std::to_string(idx.size()) + ",\"type\":\"SCALAR\"}");
        return (int)accessors.size() - 1;
    }

    int Joints(const std::vector<uint16_t>& j)
    {
        const int view = View(j.data(), j.size() * 2, 34962);
        accessors.push_back("{\"bufferView\":" + std::to_string(view) + ",\"componentType\":5123,\"count\":" +
                            std::to_string(j.size() / 4) + ",\"type\":\"VEC4\"}");
        return (int)accessors.size() - 1;
    }

    // A material by the game's name, once per model.
    int Material(const ModelMaterial& m)
    {
        const auto it = materialIndex.find(m.name);
        if (it != materialIndex.end())
            return it->second;
        std::string j = "{\"name\":" + Str(m.name) + ",\"pbrMetallicRoughness\":{";
        if (!m.uri.empty())
        {
            auto t = imageTexture.find(m.uri);
            if (t == imageTexture.end())
            {
                images.push_back("{\"uri\":" + Str(m.uri) + "}");
                textures.push_back("{\"source\":" + std::to_string(images.size() - 1) + "}");
                t = imageTexture.emplace(m.uri, (int)textures.size() - 1).first;
            }
            j += "\"baseColorTexture\":{\"index\":" + std::to_string(t->second) + "},";
        }
        j += "\"metallicFactor\":0,\"roughnessFactor\":1},\"extras\":{\"df3_material\":" + Str(m.name) + "}}";
        materials.push_back(j);
        return materialIndex[m.name] = (int)materials.size() - 1;
    }

    int Node(const std::string& json)
    {
        nodes.push_back(json);
        return (int)nodes.size() - 1;
    }

    static std::string List(const char* pKey, const std::vector<std::string>& items)
    {
        if (items.empty())
            return "";
        std::string o = std::string(",\"") + pKey + "\":[";
        for (size_t i = 0; i < items.size(); i++)
            o += (i ? "," : "") + items[i];
        return o + "]";
    }

    void Glb(const std::string& scene, std::vector<uint8_t>& out)
    {
        Align();
        std::string json = "{\"asset\":{\"version\":\"2.0\",\"generator\":\"df3migrate (AMG-01)\"}";
        if (!variants.empty())
        {
            json += ",\"extensionsUsed\":[\"KHR_materials_variants\"],\"extensions\":{\"KHR_materials_variants\":{";
            json += List("variants", variants).substr(1) + "}}";
        }
        json += ",\"scene\":0,\"scenes\":[" + scene + "]";
        json += List("nodes", nodes) + List("meshes", meshes) + List("materials", materials);
        json += List("textures", textures) + List("images", images) + List("skins", skins);
        json += List("animations", animations) + List("accessors", accessors) + List("bufferViews", bufferViews);
        if (!bin.empty())
            json += ",\"buffers\":[{\"byteLength\":" + std::to_string(bin.size()) + "}]";
        json += "}";
        while (json.size() % 4)
            json += ' ';

        out.clear();
        auto u32 = [&out](uint32_t x) {
            for (int i = 0; i < 4; i++)
                out.push_back((uint8_t)(x >> (8 * i)));
        };
        const uint32_t total = 12 + 8 + (uint32_t)json.size() + (bin.empty() ? 0 : 8 + (uint32_t)bin.size());
        out.insert(out.end(), {'g', 'l', 'T', 'F'});
        u32(2);
        u32(total);
        u32((uint32_t)json.size());
        out.insert(out.end(), {'J', 'S', 'O', 'N'});
        out.insert(out.end(), json.begin(), json.end());
        if (!bin.empty())
        {
            u32((uint32_t)bin.size());
            out.insert(out.end(), {'B', 'I', 'N', 0});
            out.insert(out.end(), bin.begin(), bin.end());
        }
    }
};

// A node's JSON. Empty optional parts are left out.
struct NodeSpec
{
    std::string name;
    bool bT = false, bR = false, bS = false;
    double t[3] = {0, 0, 0}, r[4] = {0, 0, 0, 1}, s = 1;
    std::vector<int> children;
    int mesh = -1, skin = -1;
    std::string extras; // the inside of {}
};

std::string NodeJson(const NodeSpec& n)
{
    std::string j = "{\"name\":" + Str(n.name);
    if (n.bT)
        j += ",\"translation\":" + Arr(n.t, 3);
    if (n.bR)
        j += ",\"rotation\":" + Arr(n.r, 4);
    if (n.bS)
    {
        const double s3[3] = {n.s, n.s, n.s};
        j += ",\"scale\":" + Arr(s3, 3);
    }
    if (!n.children.empty())
    {
        j += ",\"children\":[";
        for (size_t i = 0; i < n.children.size(); i++)
            j += (i ? "," : "") + std::to_string(n.children[i]);
        j += "]";
    }
    if (n.mesh >= 0)
        j += ",\"mesh\":" + std::to_string(n.mesh);
    if (n.skin >= 0)
        j += ",\"skin\":" + std::to_string(n.skin);
    if (!n.extras.empty())
        j += ",\"extras\":{" + n.extras + "}";
    return j + "}";
}

// A primitive being built, in glTF space already.
struct Prim
{
    std::vector<float> pos, nrm, uv, weights;
    std::vector<uint16_t> joints;
    std::vector<uint32_t> idx;
    int material = -1;
    std::string variants; // KHR_materials_variants mappings, {"material":..,"variants":[..]} each, comma-joined
};

// Adds a vertex from the game's point, normal and texture coordinate.
void AddVertex(Prim& p, const float* xyz, const float* n, const float* st, int joint, ModelSpace space)
{
    double q[3] = {xyz[0], xyz[1], xyz[2]}, gp[3];
    PointToGltf(q, gp, space);
    double qn[3] = {n[0], n[1], n[2]}, gn[3];
    DirToGltf(qn, gn, space);
    const double len = sqrt(gn[0] * gn[0] + gn[1] * gn[1] + gn[2] * gn[2]);
    if (len < 1e-6)
    {
        gn[0] = gn[2] = 0;
        gn[1] = 1; // glTF wants a unit normal; a zero one lights nothing either way
    }
    else
    {
        for (int i = 0; i < 3; i++)
            gn[i] /= len;
    }
    for (int i = 0; i < 3; i++)
    {
        p.pos.push_back((float)gp[i]);
        p.nrm.push_back((float)gn[i]);
    }
    p.uv.push_back(st[0]);
    p.uv.push_back(st[1]);
    if (joint >= 0)
    {
        p.joints.insert(p.joints.end(), {(uint16_t)joint, 0, 0, 0});
        p.weights.insert(p.weights.end(), {1.0f, 0.0f, 0.0f, 0.0f});
    }
}

// The game's triangles, reversed (see gltf.h), and counted against the normals.
bool AddTriangles(Prim& p, const std::vector<uint32_t>& tris, uint32_t numVerts, ModelReport& rep, std::string& err)
{
    for (size_t i = 0; i + 2 < tris.size(); i += 3)
    {
        const uint32_t a = tris[i], b = tris[i + 2], c = tris[i + 1];
        if (a >= numVerts || b >= numVerts || c >= numVerts)
        {
            err = "a triangle names vertex " + std::to_string(std::max(a, std::max(b, c))) + " of " +
                  std::to_string(numVerts);
            return false;
        }
        p.idx.insert(p.idx.end(), {a, b, c});
        const float* A = &p.pos[a * 3];
        const float* B = &p.pos[b * 3];
        const float* C = &p.pos[c * 3];
        const double e1[3] = {B[0] - A[0], B[1] - A[1], B[2] - A[2]};
        const double e2[3] = {C[0] - A[0], C[1] - A[1], C[2] - A[2]};
        const double fn[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2],
                              e1[0] * e2[1] - e1[1] * e2[0]};
        double d = 0;
        for (int k = 0; k < 3; k++)
            d += fn[k] * (p.nrm[a * 3 + k] + p.nrm[b * 3 + k] + p.nrm[c * 3 + k]);
        rep.triangles++;
        if (d < 0)
            rep.againstNormals++;
    }
    return true;
}

// A mesh of one primitive; -1 when it has no triangle.
int AddMesh(Gltf& g, const std::string& name, const Prim& p)
{
    if (p.idx.empty())
        return -1;
    std::string attrs = "\"POSITION\":" + std::to_string(g.Floats(p.pos, 3, "VEC3", true, 34962)) +
                        ",\"NORMAL\":" + std::to_string(g.Floats(p.nrm, 3, "VEC3", false, 34962)) +
                        ",\"TEXCOORD_0\":" + std::to_string(g.Floats(p.uv, 2, "VEC2", false, 34962));
    if (!p.joints.empty())
        attrs += ",\"JOINTS_0\":" + std::to_string(g.Joints(p.joints)) +
                 ",\"WEIGHTS_0\":" + std::to_string(g.Floats(p.weights, 4, "VEC4", false, 34962));
    std::string prim = "{\"attributes\":{" + attrs + "},\"indices\":" +
                       std::to_string(g.Indices(p.idx, (uint32_t)(p.pos.size() / 3)));
    if (p.material >= 0)
        prim += ",\"material\":" + std::to_string(p.material);
    if (!p.variants.empty())
        prim += ",\"extensions\":{\"KHR_materials_variants\":{\"mappings\":[" + p.variants + "]}}";
    g.meshes.push_back("{\"name\":" + Str(name) + ",\"primitives\":[" + prim + "}]}");
    return (int)g.meshes.size() - 1;
}

int MaterialOf(Gltf& g, const ResolveMaterial& resolve, const std::string& shader)
{
    if (shader.empty() || shader[0] == '[') // "[nomaterial]" and the like: nothing to name
        return -1;
    ModelMaterial m = resolve ? resolve(shader) : ModelMaterial();
    if (m.name.empty())
        m.name = MaterialName(shader);
    return g.Material(m);
}

std::string LowerCase(std::string s)
{
    for (char& c : s)
        c = (char)tolower((unsigned char)c);
    return s;
}

// The skins' say on one surface (gltf.h, SkinVariant): the primitive's
// variant mappings - each material other than its own, with the variants
// that draw it - and, in `off`, the variants that hide it (quoted names,
// comma-joined). Called once per model with the variants' names first.
void ApplySkins(Gltf& g, const ResolveMaterial& resolve, const std::vector<SkinVariant>& skins,
                const std::string& surface, Prim& p, std::string& off)
{
    const std::string s = LowerCase(surface);
    std::map<int, std::string> byMaterial; // material -> the variants' indices, comma-joined
    for (size_t v = 0; v < skins.size(); v++)
    {
        for (const auto& line : skins[v].surfaces)
        {
            if (line.first != s)
                continue;
            if (LowerCase(line.second) == "*off")
                off += std::string(off.empty() ? "" : ",") + Str(skins[v].name);
            else
            {
                const int m = MaterialOf(g, resolve, line.second);
                if (m >= 0 && m != p.material)
                {
                    std::string& list = byMaterial[m];
                    list += (list.empty() ? "" : ",") + std::to_string(v);
                }
            }
            break; // the first line naming the surface counts
        }
    }
    for (const auto& kv : byMaterial)
        p.variants += std::string(p.variants.empty() ? "" : ",") + "{\"material\":" + std::to_string(kv.first) +
                      ",\"variants\":[" + kv.second + "]}";
}

// The variants' names into the file, and the skin lines naming a surface
// the model does not have, counted.
void BeginSkins(Gltf& g, const std::vector<SkinVariant>& skins, const std::vector<GlmSurfaceInfo>& surfaces,
                ModelReport& rep)
{
    std::set<std::string> names;
    for (const GlmSurfaceInfo& s : surfaces)
        names.insert(LowerCase(s.name));
    for (const SkinVariant& v : skins)
    {
        g.variants.push_back("{\"name\":" + Str(v.name) + "}");
        for (const auto& line : v.surfaces)
            rep.variantMisses += names.count(line.first) ? 0 : 1;
    }
    rep.variants = (int)skins.size();
}

// Columns of the rotation from rows the way a tag stores its axes, made
// orthonormal (Gram-Schmidt) so that it is a rotation glTF can hold.
void TagRotation(const float axis[3][3], double r[3][3])
{
    double c[3][3];
    for (int k = 0; k < 3; k++)
        for (int i = 0; i < 3; i++)
            c[k][i] = axis[k][i];
    auto norm = [](double* v) {
        const double l = sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (l > 1e-12)
            for (int i = 0; i < 3; i++)
                v[i] /= l;
    };
    norm(c[0]);
    double d = c[1][0] * c[0][0] + c[1][1] * c[0][1] + c[1][2] * c[0][2];
    for (int i = 0; i < 3; i++)
        c[1][i] -= d * c[0][i];
    norm(c[1]);
    c[2][0] = c[0][1] * c[1][2] - c[0][2] * c[1][1];
    c[2][1] = c[0][2] * c[1][0] - c[0][0] * c[1][2];
    c[2][2] = c[0][0] * c[1][1] - c[0][1] * c[1][0];
    for (int i = 0; i < 3; i++)
        for (int k = 0; k < 3; k++)
            r[i][k] = c[k][i];
}

void TagTrs(const Md3Tag& tag, double t[3], double q[4])
{
    const double o[3] = {tag.origin[0], tag.origin[1], tag.origin[2]};
    PointToGltf(o, t);
    double r[3][3], gr[3][3];
    TagRotation(tag.axis, r);
    RotationToGltf(r, gr);
    Quaternion(gr, q);
}

// Keeps a key's quaternion on the side of the one before, so that the
// interpolation between them takes the short way.
void Continue(const std::vector<float>& prev, double q[4])
{
    if (prev.size() < 4)
        return;
    const float* p = &prev[prev.size() - 4];
    if (p[0] * q[0] + p[1] * q[1] + p[2] * q[2] + p[3] * q[3] < 0)
        for (int i = 0; i < 4; i++)
            q[i] = -q[i];
}

void PushN(std::vector<float>& v, const double* p, int n)
{
    for (int i = 0; i < n; i++)
        v.push_back((float)p[i]);
}

} // namespace

void PointToGltf(const double q[3], double out[3], ModelSpace s)
{
    Basis(q, out, s);
    for (int i = 0; i < 3; i++)
        out[i] *= kMetresPerUnit;
}

void DirToGltf(const double q[3], double out[3], ModelSpace s)
{
    Basis(q, out, s);
}

std::string MaterialName(const std::string& shader)
{
    std::string s = shader;
    for (char& c : s)
        c = c == '\\' ? '/' : (char)tolower((unsigned char)c);
    const size_t slash = s.rfind('/');
    const size_t dot = s.rfind('.');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
        s.resize(dot);
    return s;
}

bool IsDefaultSkeleton(const Glm& glm)
{
    std::string a = glm.animName;
    for (char& c : a)
        c = (char)tolower((unsigned char)c);
    return a == "*default";
}

double FitSimilarity(const float* a, const float* b, size_t n, double R[3][3], double& s, double t[3])
{
    double ma[3] = {0, 0, 0}, mb[3] = {0, 0, 0};
    for (size_t i = 0; i < n; i++)
        for (int k = 0; k < 3; k++)
        {
            ma[k] += a[i * 3 + k];
            mb[k] += b[i * 3 + k];
        }
    for (int k = 0; k < 3; k++)
    {
        ma[k] /= n ? (double)n : 1.0;
        mb[k] /= n ? (double)n : 1.0;
    }
    double S[3][3] = {{0, 0, 0}, {0, 0, 0}, {0, 0, 0}}; // S[i][j] = sum A_i B_j
    double varA = 0;
    for (size_t i = 0; i < n; i++)
    {
        double A[3], B[3];
        for (int k = 0; k < 3; k++)
        {
            A[k] = a[i * 3 + k] - ma[k];
            B[k] = b[i * 3 + k] - mb[k];
            varA += A[k] * A[k];
        }
        for (int r = 0; r < 3; r++)
            for (int c = 0; c < 3; c++)
                S[r][c] += A[r] * B[c];
    }
    // Horn (1987): the rotation is the eigenvector of the largest eigenvalue.
    const double xx = S[0][0], xy = S[0][1], xz = S[0][2], yx = S[1][0], yy = S[1][1], yz = S[1][2], zx = S[2][0],
                 zy = S[2][1], zz = S[2][2];
    double N[4][4] = {{xx + yy + zz, yz - zy, zx - xz, xy - yx},
                      {yz - zy, xx - yy - zz, xy + yx, zx + xz},
                      {zx - xz, xy + yx, -xx + yy - zz, yz + zy},
                      {xy - yx, zx + xz, yz + zy, -xx - yy + zz}};
    double q[4];
    LargestEigenvector(N, q);
    FromQuaternion(q[0], q[1], q[2], q[3], R);
    // The best scale for that rotation: sum B . R A / sum |A|^2.
    double num = 0;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 3; c++)
            num += R[r][c] * S[c][r];
    s = varA > 1e-18 ? num / varA : 1.0;
    for (int k = 0; k < 3; k++)
        t[k] = mb[k] - s * (R[k][0] * ma[0] + R[k][1] * ma[1] + R[k][2] * ma[2]);
    double worst = 0;
    for (size_t i = 0; i < n; i++)
    {
        double d2 = 0;
        for (int k = 0; k < 3; k++)
        {
            const double p = s * (R[k][0] * a[i * 3] + R[k][1] * a[i * 3 + 1] + R[k][2] * a[i * 3 + 2]) + t[k];
            d2 += (p - b[i * 3 + k]) * (p - b[i * 3 + k]);
        }
        worst = std::max(worst, sqrt(d2));
    }
    return worst;
}

bool Md3ToGlb(const Md3& md3, const std::string& name, const ResolveMaterial& resolve, std::vector<uint8_t>& glb,
              ModelReport& rep, std::string& err)
{
    rep = ModelReport();
    const int nf = md3.numFrames;
    if (nf < 1 || (md3.surfaces.empty() && (md3.tags.empty() || md3.tags[0].empty())))
    {
        err = "nothing to write: no frame, or no surface and no tag";
        return false;
    }

    // Which surfaces move, and how: per frame, b = s R a + t.
    struct Key
    {
        double R[3][3];
        double s;
        double t[3];
    };
    const size_t ns = md3.surfaces.size();
    std::vector<std::vector<Key>> moves(ns);
    bool bAnyMoves = false;
    for (size_t si = 0; si < ns; si++)
    {
        const Md3Surface& sf = md3.surfaces[si];
        const size_t n = (size_t)sf.numVerts;
        bool bMoves = false;
        for (int f = 1; f < nf && !bMoves; f++)
            for (size_t k = 0; k < n * 3; k++)
                if (fabs(sf.xyz[(size_t)f * n * 3 + k] - sf.xyz[k]) > 1e-6f)
                {
                    bMoves = true;
                    break;
                }
        if (!bMoves)
            continue;
        bAnyMoves = true;
        moves[si].resize((size_t)nf);
        for (int f = 0; f < nf; f++)
        {
            Key& k = moves[si][(size_t)f];
            const double residual = FitSimilarity(&sf.xyz[0], &sf.xyz[(size_t)f * n * 3], n, k.R, k.s, k.t);
            if (residual > kRigidTolerance)
            {
                rep.kind = "md3 deforming";
                char a[160];
                snprintf(a, sizeof(a), "surface %s deforms: frame %d is %.3g units from any move of frame 0",
                         sf.name.c_str(), f, residual);
                err = a;
                return false;
            }
            rep.worstFit = std::max(rep.worstFit, residual);
        }
    }
    bool bTagsMove = false;
    const size_t nt = md3.tags.empty() ? 0 : md3.tags[0].size();
    for (int f = 1; f < nf && !bTagsMove; f++)
        for (size_t ti = 0; ti < nt && !bTagsMove; ti++)
        {
            const Md3Tag& a = md3.tags[0][ti];
            const Md3Tag& b = md3.tags[(size_t)f][ti];
            for (int k = 0; k < 3; k++)
            {
                bTagsMove |= fabs(a.origin[k] - b.origin[k]) > 1e-6f;
                for (int j = 0; j < 3; j++)
                    bTagsMove |= fabs(a.axis[k][j] - b.axis[k][j]) > 1e-6f;
            }
        }
    rep.kind = bAnyMoves ? "md3 rigid parts" : (bTagsMove ? "md3 tags only" : "md3 still");

    Gltf g;
    std::vector<NodeSpec> nodes(1);
    nodes[0].name = name;
    nodes[0].extras = "\"df3_from\":\"md3\",\"df3_frames\":" + std::to_string(nf);
    std::vector<int> sceneRoots = {0};

    // The skeleton: the root joint, then one joint a moving surface, resting
    // at the surface's first-frame centre so that it turns about itself.
    std::vector<int> joints = {0};
    std::vector<int> jointOf(ns, 0);
    std::vector<int> jointNode(ns, -1);
    std::vector<std::array<double, 3>> centre(ns);
    std::vector<float> ibm;
    const double identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (bAnyMoves)
    {
        PushN(ibm, identity, 16);
        for (size_t si = 0; si < ns; si++)
        {
            if (moves[si].empty())
                continue;
            const Md3Surface& sf = md3.surfaces[si];
            double c[3] = {0, 0, 0};
            for (int v = 0; v < sf.numVerts; v++)
                for (int k = 0; k < 3; k++)
                    c[k] += sf.xyz[(size_t)v * 3 + k] / sf.numVerts;
            PointToGltf(c, centre[si].data());
            NodeSpec j;
            j.name = sf.name;
            j.bT = true;
            memcpy(j.t, centre[si].data(), sizeof(j.t));
            jointNode[si] = (int)nodes.size();
            nodes[0].children.push_back(jointNode[si]);
            nodes.push_back(j);
            jointOf[si] = (int)joints.size();
            joints.push_back(jointNode[si]);
            double m[16];
            memcpy(m, identity, sizeof(m));
            for (int k = 0; k < 3; k++)
                m[12 + k] = -centre[si][(size_t)k];
            PushN(ibm, m, 16);
        }
    }

    // The meshes, in the first frame (the bind pose).
    for (size_t si = 0; si < ns; si++)
    {
        const Md3Surface& sf = md3.surfaces[si];
        Prim p;
        p.material = MaterialOf(g, resolve, sf.shaders.empty() ? std::string() : sf.shaders[0]);
        for (int v = 0; v < sf.numVerts; v++)
            AddVertex(p, &sf.xyz[(size_t)v * 3], &sf.normal[(size_t)v * 3], &sf.st[(size_t)v * 2],
                      bAnyMoves ? jointOf[si] : -1, ModelSpace::Q3);
        if (!AddTriangles(p, sf.tris, (uint32_t)sf.numVerts, rep, err))
        {
            err = "surface " + sf.name + ": " + err;
            return false;
        }
        NodeSpec m;
        m.name = sf.name;
        m.mesh = AddMesh(g, sf.name, p);
        if (m.mesh >= 0 && bAnyMoves)
            m.skin = 0;
        if (sf.shaders.size() > 1)
        {
            m.extras = "\"df3_shaders\":[";
            for (size_t k = 0; k < sf.shaders.size(); k++)
                m.extras += (k ? "," : "") + Str(MaterialName(sf.shaders[k]));
            m.extras += "]";
        }
        const int at = (int)nodes.size();
        nodes.push_back(m);
        // A skinned mesh node's own place is ignored (glTF); it sits at the
        // scene's root, beside the skeleton.
        if (m.skin >= 0)
            sceneRoots.push_back(at);
        else
            nodes[0].children.push_back(at);
    }

    // The tags, in the first frame.
    std::vector<int> tagNode(nt, -1);
    for (size_t ti = 0; ti < nt; ti++)
    {
        NodeSpec n;
        n.name = md3.tags[0][ti].name;
        n.bT = n.bR = true;
        TagTrs(md3.tags[0][ti], n.t, n.r);
        n.extras = "\"df3_tag\":true";
        tagNode[ti] = (int)nodes.size();
        nodes[0].children.push_back(tagNode[ti]);
        nodes.push_back(n);
    }

    if (bAnyMoves)
    {
        std::string s = "{\"name\":" + Str(name) + ",\"inverseBindMatrices\":" +
                        std::to_string(g.Floats(ibm, 16, "MAT4", false, 0)) + ",\"joints\":[";
        for (size_t i = 0; i < joints.size(); i++)
            s += (i ? "," : "") + std::to_string(joints[i]);
        g.skins.push_back(s + "],\"skeleton\":0}");
    }

    // The clip: a key a frame.
    if (nf > 1 && (bAnyMoves || bTagsMove))
    {
        std::vector<float> times;
        for (int f = 0; f < nf; f++)
            times.push_back((float)(f * kSecondsPerFrame));
        const int input = g.Floats(times, 1, "SCALAR", true, 0);
        std::string channels, samplers;
        int numSamplers = 0;
        auto channel = [&](int node, const char* pPath, const std::vector<float>& out, const char* pType) {
            const int acc = g.Floats(out, pType[3] == '4' ? 4 : 3, pType, false, 0);
            samplers += std::string(numSamplers ? "," : "") + "{\"input\":" + std::to_string(input) +
                        ",\"interpolation\":\"LINEAR\",\"output\":" + std::to_string(acc) + "}";
            channels += std::string(numSamplers ? "," : "") + "{\"sampler\":" + std::to_string(numSamplers) +
                        ",\"target\":{\"node\":" + std::to_string(node) + ",\"path\":\"" + pPath + "\"}}";
            numSamplers++;
        };
        for (size_t si = 0; si < ns; si++)
        {
            if (moves[si].empty())
                continue;
            std::vector<float> tr, rot, sc;
            bool bScale = false;
            for (int f = 0; f < nf; f++)
            {
                const Key& k = moves[si][(size_t)f];
                double gr[3][3], q[4], gt[3], c[3];
                RotationToGltf(k.R, gr);
                Quaternion(gr, q);
                Continue(rot, q);
                PointToGltf(k.t, gt);
                memcpy(c, centre[si].data(), sizeof(c));
                double at[3];
                for (int r = 0; r < 3; r++)
                    at[r] = k.s * (gr[r][0] * c[0] + gr[r][1] * c[1] + gr[r][2] * c[2]) + gt[r];
                PushN(tr, at, 3);
                PushN(rot, q, 4);
                const double s3[3] = {k.s, k.s, k.s};
                PushN(sc, s3, 3);
                bScale |= fabs(k.s - 1.0) > 1e-6;
            }
            channel(jointNode[si], "translation", tr, "VEC3");
            channel(jointNode[si], "rotation", rot, "VEC4");
            if (bScale)
                channel(jointNode[si], "scale", sc, "VEC3");
        }
        if (bTagsMove)
        {
            for (size_t ti = 0; ti < nt; ti++)
            {
                std::vector<float> tr, rot;
                for (int f = 0; f < nf; f++)
                {
                    double t[3], q[4];
                    TagTrs(md3.tags[(size_t)f][ti], t, q);
                    Continue(rot, q);
                    PushN(tr, t, 3);
                    PushN(rot, q, 4);
                }
                channel(tagNode[ti], "translation", tr, "VEC3");
                channel(tagNode[ti], "rotation", rot, "VEC4");
            }
        }
        g.animations.push_back("{\"name\":" + Str(name) + ",\"channels\":[" + channels + "],\"samplers\":[" +
                               samplers + "],\"extras\":{\"df3_frames\":" + std::to_string(nf) +
                               ",\"df3_seconds_per_frame\":" + Num(kSecondsPerFrame) + "}}");
    }

    for (const NodeSpec& n : nodes)
        g.Node(NodeJson(n));
    std::string scene = "{\"name\":" + Str(name) + ",\"nodes\":[";
    for (size_t i = 0; i < sceneRoots.size(); i++)
        scene += (i ? "," : "") + std::to_string(sceneRoots[i]);
    g.Glb(scene + "]}", glb);
    return true;
}

bool GlmDefaultToGlb(const Glm& glm, size_t lod, const std::string& name, const ResolveMaterial& resolve,
                     std::vector<uint8_t>& glb, ModelReport& rep, std::string& err,
                     const std::vector<SkinVariant>* pSkins)
{
    rep = ModelReport();
    rep.kind = "glm *default";
    if (!IsDefaultSkeleton(glm))
    {
        err = "its skeleton is " + glm.animName + ", not *default";
        return false;
    }
    if (lod >= glm.lods.size())
    {
        err = "no LOD " + std::to_string(lod);
        return false;
    }
    const std::vector<GlmSurface>& surfs = glm.lods[lod];
    const size_t ns = glm.surfaces.size();
    if (surfs.size() != ns)
    {
        err = "LOD " + std::to_string(lod) + " has " + std::to_string(surfs.size()) + " surfaces, the hierarchy " +
              std::to_string(ns);
        return false;
    }
    Gltf g;
    if (pSkins)
        BeginSkins(g, *pSkins, glm.surfaces, rep);
    std::vector<NodeSpec> nodes(1 + ns);
    nodes[0].name = name;
    nodes[0].extras = "\"df3_from\":\"glm\",\"df3_lod\":" + std::to_string(lod) +
                      ",\"df3_lods\":" + std::to_string(glm.lods.size());
    std::vector<int> parentOf(ns, -2);
    for (size_t si = 0; si < ns; si++)
    {
        const GlmSurfaceInfo& info = glm.surfaces[si];
        for (int c : info.children)
        {
            if (c < 0 || (size_t)c >= ns || c == (int)si || parentOf[(size_t)c] != -2)
            {
                err = "surface " + info.name + ": child " + std::to_string(c) + " is out of range or has a parent";
                return false;
            }
            parentOf[(size_t)c] = (int)si;
            nodes[1 + si].children.push_back(1 + c);
        }
    }
    for (size_t si = 0; si < ns; si++)
    {
        if (parentOf[si] == -2)
            nodes[0].children.push_back((int)(1 + si));
    }
    // Every surface reachable from the root: a loop in the hierarchy would
    // leave its surfaces out and make the glTF invalid.
    {
        std::vector<int> stack = {0};
        size_t seen = 0;
        while (!stack.empty())
        {
            const int n = stack.back();
            stack.pop_back();
            seen++;
            for (int c : nodes[(size_t)n].children)
                stack.push_back(c);
            if (seen > ns + 1)
                break;
        }
        if (seen != ns + 1)
        {
            err = "the surface hierarchy has a loop";
            return false;
        }
    }
    for (size_t si = 0; si < ns; si++)
    {
        const GlmSurfaceInfo& info = glm.surfaces[si];
        const GlmSurface& sf = surfs[si];
        Prim p;
        p.material = MaterialOf(g, resolve, info.shader);
        for (const GlmVertex& v : sf.verts)
            AddVertex(p, v.pos, v.normal, v.uv, -1, ModelSpace::G2);
        if (!AddTriangles(p, sf.tris, (uint32_t)sf.verts.size(), rep, err))
        {
            err = "surface " + info.name + ": " + err;
            return false;
        }
        std::string off;
        if (pSkins)
            ApplySkins(g, resolve, *pSkins, info.name, p, off);
        NodeSpec& n = nodes[1 + si];
        n.name = info.name;
        n.mesh = AddMesh(g, info.name, p);
        std::string ex;
        if (info.flags & 2)
            ex += "\"df3_off\":true";
        if (info.flags & 1)
            ex += std::string(ex.empty() ? "" : ",") + "\"df3_bolt\":true";
        if (!info.shader.empty())
            ex += std::string(ex.empty() ? "" : ",") + "\"df3_shader\":" + Str(MaterialName(info.shader));
        if (!off.empty())
            ex += std::string(ex.empty() ? "" : ",") + "\"df3_off_variants\":[" + off + "]";
        n.extras = ex;
    }
    for (const NodeSpec& n : nodes)
        g.Node(NodeJson(n));
    g.Glb("{\"name\":" + Str(name) + ",\"nodes\":[0]}", glb);
    return true;
}

bool ParseSkin(const std::string& text, const std::string& name, SkinVariant& out, std::string& err)
{
    out = SkinVariant();
    out.name = name;
    auto trim = [](std::string s) {
        const char* ws = " \t\r\n\"";
        const size_t a = s.find_first_not_of(ws);
        if (a == std::string::npos)
            return std::string();
        return s.substr(a, s.find_last_not_of(ws) - a + 1);
    };
    size_t at = 0;
    int lineNo = 0;
    while (at <= text.size())
    {
        size_t end = text.find('\n', at);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(at, end - at);
        at = end + 1;
        lineNo++;
        const size_t comment = line.find("//");
        if (comment != std::string::npos)
            line.resize(comment);
        line = trim(line);
        if (line.empty())
            continue;
        const size_t comma = line.find(',');
        if (comma == std::string::npos)
        {
            err = name + ": line " + std::to_string(lineNo) + " has no comma";
            return false;
        }
        const std::string surface = LowerCase(trim(line.substr(0, comma)));
        const std::string shader = trim(line.substr(comma + 1));
        if (surface.empty())
        {
            err = name + ": line " + std::to_string(lineNo) + " names no surface";
            return false;
        }
        out.surfaces.push_back({surface, shader});
    }
    return true;
}

// ---------------------------------------------------------------------------
// A model on its own skeleton (see gltf.h).

namespace
{

// A Ghoul2 matrix in glTF: B M B^T for the 3x3, B t in metres.
void MatToGltf(const Mat34 m, double r[3][3], double t[3])
{
    double gr[3][3], q[3];
    for (int i = 0; i < 3; i++)
    {
        for (int j = 0; j < 3; j++)
            gr[i][j] = m[i][j];
        q[i] = m[i][3];
    }
    RotationToGltf(gr, r, ModelSpace::G2);
    PointToGltf(q, t, ModelSpace::G2);
}

// A 3x3 as rotation and one scale; returns the worst entry of |M - s R|.
double Decompose(const double m[3][3], double q[4], double& s)
{
    const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                       m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                       m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    s = cbrt(det);
    if (fabs(s) < 1e-12)
        s = 1;
    double r[3][3], back[3][3];
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            r[i][j] = m[i][j] / s;
    Quaternion(r, q);
    FromQuaternion(q[3], q[0], q[1], q[2], back);
    double worst = 0;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
            worst = std::max(worst, fabs(back[i][j] * s - m[i][j]));
    return worst;
}

// Each surface's parent in the file's hierarchy (-1 for a top one); fails on
// a child named twice, out of range, or a loop.
bool SurfaceParents(const Glm& glm, std::vector<int>& parentOf, std::string& err)
{
    const size_t ns = glm.surfaces.size();
    parentOf.assign(ns, -1);
    std::vector<bool> named(ns, false);
    for (size_t si = 0; si < ns; si++)
    {
        for (int c : glm.surfaces[si].children)
        {
            if (c < 0 || (size_t)c >= ns || c == (int)si || named[(size_t)c])
            {
                err = "surface " + glm.surfaces[si].name + ": child " + std::to_string(c) +
                      " is out of range or has a parent";
                return false;
            }
            named[(size_t)c] = true;
            parentOf[(size_t)c] = (int)si;
        }
    }
    for (size_t si = 0; si < ns; si++)
    {
        size_t steps = 0;
        for (int p = parentOf[si]; p >= 0; p = parentOf[(size_t)p])
        {
            if (++steps > ns)
            {
                err = "the surface hierarchy has a loop";
                return false;
            }
        }
    }
    return true;
}

typedef std::array<float, 12> M34;

inline Mat34& AsMat(M34& m)
{
    return *reinterpret_cast<Mat34*>(m.data());
}

[[maybe_unused]] inline const Mat34& AsMat(const M34& m)
{
    return *reinterpret_cast<const Mat34*>(m.data());
}

// An affine transform of glTF's space (metres), in double.
struct Aff
{
    double r[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    double t[3] = {0, 0, 0};
};

Aff AffMul(const Aff& a, const Aff& b)
{
    Aff o;
    for (int i = 0; i < 3; i++)
    {
        for (int j = 0; j < 3; j++)
            o.r[i][j] = a.r[i][0] * b.r[0][j] + a.r[i][1] * b.r[1][j] + a.r[i][2] * b.r[2][j];
        o.t[i] = a.r[i][0] * b.t[0] + a.r[i][1] * b.t[1] + a.r[i][2] * b.t[2] + a.t[i];
    }
    return o;
}

Aff AffInverse(const Aff& a)
{
    const double(&m)[3][3] = a.r;
    const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                       m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                       m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    const double k = fabs(det) < 1e-30 ? 0 : 1 / det;
    Aff o;
    o.r[0][0] = (m[1][1] * m[2][2] - m[1][2] * m[2][1]) * k;
    o.r[0][1] = (m[0][2] * m[2][1] - m[0][1] * m[2][2]) * k;
    o.r[0][2] = (m[0][1] * m[1][2] - m[0][2] * m[1][1]) * k;
    o.r[1][0] = (m[1][2] * m[2][0] - m[1][0] * m[2][2]) * k;
    o.r[1][1] = (m[0][0] * m[2][2] - m[0][2] * m[2][0]) * k;
    o.r[1][2] = (m[0][2] * m[1][0] - m[0][0] * m[1][2]) * k;
    o.r[2][0] = (m[1][0] * m[2][1] - m[1][1] * m[2][0]) * k;
    o.r[2][1] = (m[0][1] * m[2][0] - m[0][0] * m[2][1]) * k;
    o.r[2][2] = (m[0][0] * m[1][1] - m[0][1] * m[1][0]) * k;
    for (int i = 0; i < 3; i++)
        o.t[i] = -(o.r[i][0] * a.t[0] + o.r[i][1] * a.t[1] + o.r[i][2] * a.t[2]);
    return o;
}

// t, rotation (x, y, z, w), one scale - as a glTF reader builds a node.
template <typename T> Aff AffTrs(const T* t, const T* q, double s)
{
    Aff o;
    FromQuaternion(q[3], q[0], q[1], q[2], o.r);
    for (int i = 0; i < 3; i++)
    {
        for (int j = 0; j < 3; j++)
            o.r[i][j] *= s;
        o.t[i] = t[i];
    }
    return o;
}

// Retail clips carried onto `to` through world poses (gltf.h, the humanoid's
// clips). Nodes 1..nb of the file are `to`'s joints.
bool ForeignClipsToAnimations(Gltf& g, const Gla& to, const std::vector<ForeignClips>& sources,
                              const std::vector<NodeSpec>& nodes, ModelReport& rep, std::string& err)
{
    const size_t nb = to.bones.size();
    std::vector<M34> restLocal(nb);
    for (size_t b = 0; b < nb; b++)
    {
        const int p = to.bones[b].parent;
        if (p >= (int)b)
        {
            err = "the skeleton names a parent after its child";
            return false;
        }
        if (p < 0)
            memcpy(restLocal[b].data(), to.bones[b].basePose, sizeof(Mat34));
        else
            Mul34(to.bones[(size_t)p].basePoseInv, to.bones[b].basePose, AsMat(restLocal[b]));
    }
    if (nodes.size() < 1 + nb)
    {
        err = "the joints' nodes are missing";
        return false;
    }
    std::vector<Aff> restNode(nb), got(nb);
    for (size_t b = 0; b < nb; b++)
        restNode[b] = AffTrs(nodes[1 + b].t, nodes[1 + b].r, nodes[1 + b].s);
    for (const ForeignClips& s : sources)
    {
        const Gla& from = *s.gla;
        const size_t nr = from.bones.size();
        if (!s.bind || s.bind->bones.size() != nb)
        {
            err = s.glaPath + ": no rest of the target's joints to move the clips from";
            return false;
        }
        const Gla& bind = *s.bind;
        for (size_t b = 0; b < nb; b++)
            if (bind.bones[b].name != to.bones[b].name)
            {
                err = s.glaPath + ": the rest's joint " + bind.bones[b].name + " is not the target's " +
                      to.bones[b].name;
                return false;
            }
        std::vector<int> drv(nb, -1);
        for (size_t i = 0; i < nr; i++)
        {
            const std::string n = HumanoidName(from.bones[i].name);
            for (size_t k = 0; k < nb && !n.empty(); k++)
                if (to.bones[k].name == n)
                    drv[k] = (int)i;
        }
        // The retail bones parents first (a retail file may name a parent
        // after its child: Academy's face).
        std::vector<int> order;
        std::vector<bool> done(nr, false);
        while (order.size() < nr)
        {
            const size_t before = order.size();
            for (size_t i = 0; i < nr; i++)
            {
                const int p = from.bones[i].parent;
                if (!done[i] && (p < 0 || done[(size_t)p]))
                {
                    done[i] = true;
                    order.push_back((int)i);
                }
            }
            if (order.size() == before)
            {
                err = s.glaPath + ": the skeleton's hierarchy has a loop";
                return false;
            }
        }
        bool bAnyDriven = false;
        for (size_t b = 0; b < nb; b++)
        {
            if (drv[b] >= 0)
            {
                bAnyDriven = true;
                break;
            }
        }
        if (!bAnyDriven)
            continue;
        std::vector<M34> fin(nr), W(nb);
        for (const GlaClip& c : s.clips)
        {
            if (c.count <= 0 || c.first < 0 || c.first + c.count > from.numFrames || c.fps == 0)
            {
                err = s.glaPath + ": clip " + c.name + " is empty, has no rate, or lies outside the frames";
                return false;
            }
            const double fps = fabs((double)c.fps);
            std::vector<float> times;
            for (int k = 0; k < c.count; k++)
                times.push_back((float)(k / fps));
            const int input = g.Floats(times, 1, "SCALAR", true, 0);
            std::vector<std::vector<float>> tr(nb), rot(nb), sc(nb);
            std::vector<bool> bScale(nb, false);
            for (int k = 0; k < c.count; k++)
            {
                const int frame = c.fps < 0 ? c.first + c.count - 1 - k : c.first + k;
                for (int i : order)
                {
                    Mat34 a;
                    GlaAnim(from, frame, i, a);
                    const int p = from.bones[(size_t)i].parent;
                    if (p < 0)
                        memcpy(fin[(size_t)i].data(), a, sizeof(Mat34));
                    else
                        Mul34(AsMat(fin[(size_t)p]), a, AsMat(fin[(size_t)i]));
                }
                for (size_t b = 0; b < nb; b++)
                {
                    const int p = to.bones[b].parent;
                    if (drv[b] >= 0) // moved from the meshes' rest by the retail Final
                        Mul34(AsMat(fin[(size_t)drv[b]]), bind.bones[b].basePose, AsMat(W[b]));
                    else if (p < 0)
                        memcpy(W[b].data(), to.bones[b].basePose, sizeof(Mat34));
                    else
                        Mul34(AsMat(W[(size_t)p]), AsMat(restLocal[b]), AsMat(W[b])); // led by its neighbours
                }
                // Each key is taken against its parent as the file will
                // rebuild it (TRS, rounded to float), not as the retail frame
                // has it: a retail Final is not quite a rotation (its
                // quaternion is 16-bit), a joint's TRS cannot hold the rest,
                // and keyed against the exact parent a child would carry
                // every parent's miss on down the chain (up to a third of a
                // unit at a vertex; this way each joint misses by its own
                // only).
                for (size_t b = 0; b < nb; b++)
                {
                    const int p = to.bones[b].parent;
                    const Aff parent = p < 0 ? Aff() : got[(size_t)p];
                    if (drv[b] < 0)
                    {
                        got[b] = AffMul(parent, restNode[b]);
                        continue;
                    }
                    Aff want;
                    MatToGltf(AsMat(W[b]), want.r, want.t);
                    const Aff local = AffMul(AffInverse(parent), want);
                    double q[4], s3;
                    rep.worstDecompose = std::max(rep.worstDecompose, Decompose(local.r, q, s3));
                    const double qn = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
                    for (double& x : q)
                        x /= qn;
                    Continue(rot[b], q);
                    PushN(tr[b], local.t, 3);
                    PushN(rot[b], q, 4);
                    const double ss[3] = {s3, s3, s3};
                    PushN(sc[b], ss, 3);
                    bScale[b] = bScale[b] || fabs(s3 - 1) > 1e-5;
                    rep.keys++;
                    got[b] = AffMul(parent, AffTrs(&tr[b][tr[b].size() - 3], &rot[b][rot[b].size() - 4],
                                                   (double)sc[b].back()));
                }
            }
            std::string channels, samplers;
            int numSamplers = 0;
            auto channel = [&](int node, const char* pPath, const std::vector<float>& out, int comps, const char* pType) {
                const int acc = g.Floats(out, comps, pType, false, 0);
                samplers += std::string(numSamplers ? "," : "") + "{\"input\":" + std::to_string(input) +
                            ",\"interpolation\":\"LINEAR\",\"output\":" + std::to_string(acc) + "}";
                channels += std::string(numSamplers ? "," : "") + "{\"sampler\":" + std::to_string(numSamplers) +
                            ",\"target\":{\"node\":" + std::to_string(node) + ",\"path\":\"" + pPath + "\"}}";
                numSamplers++;
            };
            for (size_t b = 0; b < nb; b++)
            {
                if (drv[b] < 0)
                    continue;
                channel((int)(1 + b), "translation", tr[b], 3, "VEC3");
                channel((int)(1 + b), "rotation", rot[b], 4, "VEC4");
                if (bScale[b] || nodes[1 + b].bS)
                    channel((int)(1 + b), "scale", sc[b], 3, "VEC3");
            }
            if (numSamplers == 0)
                continue;
            g.animations.push_back("{\"name\":" + Str(s.prefix + c.name) + ",\"channels\":[" + channels +
                                   "],\"samplers\":[" + samplers + "],\"extras\":{\"df3_first\":" +
                                   std::to_string(c.first) + ",\"df3_count\":" + std::to_string(c.count) +
                                   ",\"df3_fps\":" + Num(c.fps) + ",\"df3_loop\":" + std::to_string(c.loop) +
                                   (c.bAssumedFps ? ",\"df3_fps_assumed\":true" : "") +
                                   ",\"df3_gla\":" + Str(s.glaPath) +
                                   (s.game.empty() ? std::string() : ",\"df3_game\":" + Str(s.game)) + "}}");
        }
    }
    return true;
}

} // namespace

bool ClipsOf(const Gla& gla, const std::vector<AnimCfgEntry>& cfg, const std::string& name, std::vector<GlaClip>& out,
             std::string& err)
{
    out.clear();
    if (cfg.empty())
    {
        GlaClip c;
        c.name = name;
        c.count = gla.numFrames;
        c.fps = (float)kG2DefaultFps;
        c.bAssumedFps = true;
        out.push_back(c);
        return true;
    }
    for (const AnimCfgEntry& e : cfg)
    {
        if (e.count == 0)
            continue; // a name the tables keep with no frames: nothing to write
        if (e.first < 0 || e.count < 0 || e.first + e.count > gla.numFrames)
        {
            err = "clip " + e.name + " lies outside the " + std::to_string(gla.numFrames) + " frames";
            return false;
        }
        GlaClip c;
        c.name = e.name;
        c.first = e.first;
        c.count = e.count;
        c.fps = e.fps;
        c.loop = e.loop;
        if (e.fps == 0)
        {
            c.fps = (float)kG2DefaultFps;
            c.bAssumedFps = true;
        }
        out.push_back(c);
    }
    return true;
}

bool GlmSkinnedToGlb(const Glm* pGlm, size_t lod, const Gla& gla, const std::string& name,
                     const ResolveMaterial& resolve, const std::vector<GlaClip>& ownClips, const std::string& glmPath,
                     const std::string& glaPath, std::vector<uint8_t>& glb, ModelReport& rep, std::string& err,
                     const std::vector<ForeignClips>* pForeign, const std::vector<SkinVariant>* pSkins)
{
    static const std::vector<GlaClip> kNoClips;
    const std::vector<GlaClip>& clips = pForeign ? kNoClips : ownClips;
    rep = ModelReport();
    rep.kind = pGlm ? "glm own skeleton" : "gla, no model";
    const size_t nb = gla.bones.size();
    if (pGlm && (size_t)pGlm->numBones != nb)
    {
        err = "the model says " + std::to_string(pGlm->numBones) + " bones, the skeleton has " + std::to_string(nb);
        return false;
    }
    if (pGlm && lod >= pGlm->lods.size())
    {
        err = "no LOD " + std::to_string(lod);
        return false;
    }
    // The bones' hierarchy has no loop (the reader checks only the range).
    for (size_t b = 0; b < nb; b++)
    {
        size_t steps = 0;
        for (int p = gla.bones[b].parent; p >= 0; p = gla.bones[(size_t)p].parent)
        {
            if (++steps > nb)
            {
                err = "the skeleton's hierarchy has a loop";
                return false;
            }
        }
    }

    Gltf g;
    std::vector<NodeSpec> nodes(1 + nb);
    nodes[0].name = name;
    nodes[0].extras = std::string("\"df3_from\":") + (pGlm ? "\"glm\"" : "\"gla\"") + ",\"df3_gla\":" + Str(glaPath) +
                      ",\"df3_gla_scale\":" + Num(gla.scale);
    if (pGlm)
        nodes[0].extras += ",\"df3_glm\":" + Str(glmPath) + ",\"df3_lod\":" + std::to_string(lod) +
                           ",\"df3_lods\":" + std::to_string(pGlm->lods.size());

    // The joints in the rest pose, and their inverse bind matrices.
    std::vector<float> ibm;
    for (size_t b = 0; b < nb; b++)
    {
        const GlaBone& bone = gla.bones[b];
        NodeSpec& n = nodes[1 + b];
        n.name = bone.name;
        n.extras = "\"df3_bone_flags\":" + std::to_string(bone.flags);
        Mat34 local;
        if (bone.parent < 0)
            memcpy(local, bone.basePose, sizeof(Mat34));
        else
            Mul34(gla.bones[(size_t)bone.parent].basePoseInv, bone.basePose, local);
        double r[3][3], s;
        MatToGltf(local, r, n.t);
        rep.worstDecompose = std::max(rep.worstDecompose, Decompose(r, n.r, s));
        n.bT = n.bR = true;
        if (fabs(s - 1) > 1e-6)
        {
            n.bS = true;
            n.s = s;
        }
        if (bone.parent < 0)
            nodes[0].children.push_back((int)(1 + b));
        else
            nodes[1 + (size_t)bone.parent].children.push_back((int)(1 + b));
        double ir[3][3], it[3], m[16] = {0};
        MatToGltf(bone.basePoseInv, ir, it);
        for (int row = 0; row < 3; row++)
        {
            for (int col = 0; col < 3; col++)
                m[col * 4 + row] = ir[row][col];
            m[12 + row] = it[row];
        }
        m[15] = 1;
        PushN(ibm, m, 16);
    }
    std::vector<int> sceneRoots = {0};

    // The meshes, each vertex with its weights.
    if (pGlm)
    {
        std::vector<int> parentOf;
        if (!SurfaceParents(*pGlm, parentOf, err))
            return false;
        const size_t first = nodes.size();
        if (pSkins)
            BeginSkins(g, *pSkins, pGlm->surfaces, rep);
        const std::vector<GlmSurface>& surfs = pGlm->lods[lod];
        if (surfs.size() != pGlm->surfaces.size())
        {
            err = "LOD " + std::to_string(lod) + " has " + std::to_string(surfs.size()) + " surfaces, the hierarchy " +
                  std::to_string(pGlm->surfaces.size());
            return false;
        }
        for (size_t si = 0; si < surfs.size(); si++)
        {
            const GlmSurfaceInfo& info = pGlm->surfaces[si];
            const GlmSurface& sf = surfs[si];
            Prim p;
            p.material = MaterialOf(g, resolve, info.shader);
            for (const GlmVertex& v : sf.verts)
            {
                AddVertex(p, v.pos, v.normal, v.uv, -1, ModelSpace::G2);
                float w[4] = {0, 0, 0, 0}, sum = 0;
                uint16_t j[4] = {0, 0, 0, 0};
                for (int k = 0; k < v.numWeights && k < 4; k++)
                {
                    j[k] = (uint16_t)sf.boneRefs[v.bone[k]];
                    w[k] = std::max(0.0f, v.weight[k]);
                    sum += w[k];
                }
                if (sum <= 0)
                {
                    w[0] = 1;
                    sum = 1;
                }
                for (int k = 0; k < 4; k++)
                {
                    p.joints.push_back(j[k]);
                    p.weights.push_back(w[k] / sum);
                }
            }
            if (!AddTriangles(p, sf.tris, (uint32_t)sf.verts.size(), rep, err))
            {
                err = "surface " + info.name + ": " + err;
                return false;
            }
            std::string off;
            if (pSkins)
                ApplySkins(g, resolve, *pSkins, info.name, p, off);
            NodeSpec n;
            n.name = info.name;
            n.mesh = AddMesh(g, info.name, p);
            if (n.mesh >= 0)
                n.skin = 0;
            std::string ex;
            if (info.flags & 2)
                ex += "\"df3_off\":true";
            if (info.flags & 1)
                ex += std::string(ex.empty() ? "" : ",") + "\"df3_bolt\":true";
            if (!info.shader.empty())
                ex += std::string(ex.empty() ? "" : ",") + "\"df3_shader\":" + Str(MaterialName(info.shader));
            if (!off.empty())
                ex += std::string(ex.empty() ? "" : ",") + "\"df3_off_variants\":[" + off + "]";
            n.extras = ex;
            nodes.push_back(n);
        }
        // The surface hierarchy among the mesh nodes; a skinned node's own
        // place is ignored (glTF), so nesting them changes nothing drawn.
        for (size_t si = 0; si < surfs.size(); si++)
        {
            if (parentOf[si] < 0)
                sceneRoots.push_back((int)(first + si));
            else
                nodes[first + (size_t)parentOf[si]].children.push_back((int)(first + si));
        }
    }

    {
        std::string s = "{\"name\":" + Str(name) + ",\"inverseBindMatrices\":" +
                        std::to_string(g.Floats(ibm, 16, "MAT4", false, 0)) + ",\"joints\":[";
        for (size_t b = 0; b < nb; b++)
            s += (b ? "," : "") + std::to_string(1 + b);
        g.skins.push_back(s + "],\"skeleton\":0}");
    }

    // The clips: another skeleton's, carried over, or this one's own.
    if (pForeign && !ForeignClipsToAnimations(g, gla, *pForeign, nodes, rep, err))
        return false;
    // The bones parents first (a file may name a parent after its child; the
    // hierarchy has no loop, checked above).
    std::vector<int> order;
    if (!clips.empty())
    {
        std::vector<bool> done(nb, false);
        while (order.size() < nb)
            for (size_t b = 0; b < nb; b++)
            {
                const int p = gla.bones[b].parent;
                if (!done[b] && (p < 0 || done[(size_t)p]))
                {
                    done[b] = true;
                    order.push_back((int)b);
                }
            }
    }
    std::vector<M34> fin(nb);
    std::vector<Aff> got(nb);
    for (const GlaClip& c : clips)
    {
        if (c.count <= 0 || c.first < 0 || c.first + c.count > gla.numFrames || c.fps == 0)
        {
            err = "clip " + c.name + " is empty, has no rate, or lies outside the frames";
            return false;
        }
        const double fps = fabs((double)c.fps);
        std::vector<float> times;
        for (int k = 0; k < c.count; k++)
            times.push_back((float)(k / fps));
        const int input = g.Floats(times, 1, "SCALAR", true, 0);
        std::string channels, samplers;
        int numSamplers = 0;
        auto channel = [&](int node, const char* pPath, const std::vector<float>& out, int comps, const char* pType) {
            const int acc = g.Floats(out, comps, pType, false, 0);
            samplers += std::string(numSamplers ? "," : "") + "{\"input\":" + std::to_string(input) +
                        ",\"interpolation\":\"LINEAR\",\"output\":" + std::to_string(acc) + "}";
            channels += std::string(numSamplers ? "," : "") + "{\"sampler\":" + std::to_string(numSamplers) +
                        ",\"target\":{\"node\":" + std::to_string(node) + ",\"path\":\"" + pPath + "\"}}";
            numSamplers++;
        };
        // Frame by frame, parents first: a bone's world pose is Final *
        // BasePose, and its key is taken against its parent as the file will
        // rebuild it (TRS, rounded to float), not against the exact retail
        // parent - a retail Final is not quite a rotation (16-bit
        // quaternions), TRS cannot hold the rest, and keyed against the exact
        // parent a child would carry every parent's miss on down the chain
        // (as ForeignClipsToAnimations).
        std::vector<std::vector<float>> tr(nb), rot(nb), sc(nb);
        std::vector<bool> bScale(nb, false);
        for (int k = 0; k < c.count; k++)
        {
            const int frame = c.fps < 0 ? c.first + c.count - 1 - k : c.first + k;
            for (int b : order)
            {
                Mat34 a;
                GlaAnim(gla, frame, b, a);
                const int p = gla.bones[(size_t)b].parent;
                if (p < 0)
                    memcpy(fin[(size_t)b].data(), a, sizeof(Mat34));
                else
                    Mul34(AsMat(fin[(size_t)p]), a, AsMat(fin[(size_t)b]));
                M34 w;
                Mul34(AsMat(fin[(size_t)b]), gla.bones[(size_t)b].basePose, AsMat(w));
                Aff want;
                MatToGltf(AsMat(w), want.r, want.t);
                const Aff parent = p < 0 ? Aff() : got[(size_t)p];
                const Aff local = AffMul(AffInverse(parent), want);
                double q[4], s;
                rep.worstDecompose = std::max(rep.worstDecompose, Decompose(local.r, q, s));
                const double qn = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
                for (double& x : q)
                    x /= qn;
                std::vector<float>& R = rot[(size_t)b];
                std::vector<float>& T = tr[(size_t)b];
                Continue(R, q);
                PushN(T, local.t, 3);
                PushN(R, q, 4);
                const double s3[3] = {s, s, s};
                PushN(sc[(size_t)b], s3, 3);
                bScale[(size_t)b] = bScale[(size_t)b] || fabs(s - 1) > 1e-5;
                rep.keys++;
                const double sk = sc[(size_t)b].back();
                got[(size_t)b] = AffMul(parent, AffTrs(&T[T.size() - 3], &R[R.size() - 4], sk));
            }
        }
        for (size_t b = 0; b < nb; b++)
        {
            channel((int)(1 + b), "translation", tr[b], 3, "VEC3");
            channel((int)(1 + b), "rotation", rot[b], 4, "VEC4");
            // A scale key where the clip scales, or where the rest pose does
            // (a clip without the channel would keep the rest's scale).
            if (bScale[b] || nodes[1 + b].bS)
                channel((int)(1 + b), "scale", sc[b], 3, "VEC3");
        }
        g.animations.push_back("{\"name\":" + Str(c.name) + ",\"channels\":[" + channels + "],\"samplers\":[" +
                               samplers + "],\"extras\":{\"df3_first\":" + std::to_string(c.first) +
                               ",\"df3_count\":" + std::to_string(c.count) + ",\"df3_fps\":" + Num(c.fps) +
                               ",\"df3_loop\":" + std::to_string(c.loop) +
                               (c.bAssumedFps ? ",\"df3_fps_assumed\":true" : "") + "}}");
    }

    for (const NodeSpec& n : nodes)
        g.Node(NodeJson(n));
    std::string scene = "{\"name\":" + Str(name) + ",\"nodes\":[";
    for (size_t i = 0; i < sceneRoots.size(); i++)
        scene += (i ? "," : "") + std::to_string(sceneRoots[i]);
    g.Glb(scene + "]}", glb);
    return true;
}

// ---------------------------------------------------------------------------
// The humanoid (see gltf.h).

namespace
{

struct HumanoidBone
{
    std::string name, retail, parent; // parent: a unified name, "" for the root
};

// The 75, parents before children.
const std::vector<HumanoidBone>& HumanoidTable()
{
    static const std::vector<HumanoidBone> table = [] {
        std::vector<HumanoidBone> t = {
            {"model_root", "model_root", ""},
            {"Hips", "pelvis", "model_root"},
            {"Motion", "Motion", "Hips"},
            {"Spine", "lower_lumbar", "Hips"},
            {"Spine1", "upper_lumbar", "Spine"},
            {"Spine2", "thoracic", "Spine1"},
            {"Neck", "cervical", "Spine2"},
            {"Head", "cranium", "Neck"},
            {"face", "face", "Head"},
            {"Jaw", "jaw", "face"},
            {"LeftEye", "leye", "face"},
            {"RightEye", "reye", "face"},
            {"ceyebrow", "ceyebrow", "face"},
            {"lblip2", "lblip2", "face"},
            {"rblip2", "rblip2", "face"},
            {"ltlip2", "ltlip2", "face"},
            {"rtlip2", "rtlip2", "face"},
        };
        static const char* const kFinger[5] = {"Thumb", "Index", "Middle", "Ring", "Pinky"};
        for (int side = 0; side < 2; side++)
        {
            const std::string S = side ? "Right" : "Left";
            const std::string s = side ? "r" : "l";
            t.push_back({S + "Shoulder", s + "clavical", "Spine2"});
            t.push_back({S + "Arm", s + "humerus", S + "Shoulder"});
            t.push_back({s + "humerusX", s + "humerusX", S + "Arm"});
            t.push_back({S + "ForeArm", s + "radius", S + "Arm"});
            t.push_back({s + "radiusX", s + "radiusX", S + "ForeArm"});
            t.push_back({S + "Hand", s + "hand", S + "ForeArm"});
            for (int d = 0; d < 5; d++)
                for (int j = 1; j <= 3; j++)
                {
                    const std::string me = S + "Hand" + kFinger[d] + std::to_string(j);
                    const std::string up = j == 1 ? S + "Hand" : S + "Hand" + kFinger[d] + std::to_string(j - 1);
                    t.push_back({me, s + "_d" + std::to_string(d + 1) + "_j" + std::to_string(j), up});
                }
            t.push_back({side ? "mc7" : "mc5", side ? "mc7" : "mc5", S + "Hand"});
            t.push_back({s + "hang_tag_bone", s + "hang_tag_bone", S + "Hand"});
            t.push_back({S + "UpLeg", s + "femurYZ", "Hips"});
            t.push_back({s + "femurX", s + "femurX", S + "UpLeg"});
            t.push_back({S + "Leg", s + "tibia", S + "UpLeg"});
            t.push_back({S + "Foot", s + "talus", S + "Leg"});
            t.push_back({S + "ToeBase", s + "tarsal", S + "Foot"});
            t.push_back({s + "tail", s + "tail", S + "UpLeg"});
        }
        return t;
    }();
    return table;
}

std::string Lower(std::string s)
{
    for (char& c : s)
        c = (char)tolower((unsigned char)c);
    return s;
}

} // namespace

std::string HumanoidName(const std::string& retail)
{
    const std::string r = Lower(retail);
    for (const HumanoidBone& b : HumanoidTable())
        if (Lower(b.retail) == r)
            return b.name;
    return "";
}

bool BuildHumanoid(const std::vector<const Gla*>& sources, Gla& out, std::string& err)
{
    const std::vector<HumanoidBone>& table = HumanoidTable();
    if ((int)table.size() != kHumanoidBones)
    {
        err = "the humanoid table has " + std::to_string(table.size()) + " bones";
        return false;
    }
    out = Gla();
    out.name = "humanoid";
    out.scale = 1;
    out.numFrames = 0;
    std::map<std::string, int> index;
    for (const HumanoidBone& hb : table)
    {
        GlaBone bone;
        bone.name = hb.name;
        bone.parent = -1;
        if (!hb.parent.empty())
        {
            const auto p = index.find(hb.parent);
            if (p == index.end())
            {
                err = "humanoid table: " + hb.name + " before its parent " + hb.parent;
                return false;
            }
            bone.parent = p->second;
        }
        bool bFound = false;
        for (const Gla* pGla : sources)
        {
            for (const GlaBone& b : pGla->bones)
            {
                if (Lower(b.name) != Lower(hb.retail))
                    continue;
                if (!bFound)
                {
                    memcpy(bone.basePose, b.basePose, sizeof(Mat34));
                    memcpy(bone.basePoseInv, b.basePoseInv, sizeof(Mat34));
                    bone.flags = b.flags;
                    bFound = true;
                    break;
                }
                for (int r = 0; r < 3; r++)
                    for (int c = 0; c < 4; c++)
                        if (fabs(bone.basePose[r][c] - b.basePose[r][c]) > 1e-3f)
                        {
                            err = "the retail skeletons place " + hb.retail + " differently (" + pGla->name + ")";
                            return false;
                        }
                break;
            }
        }
        if (!bFound)
        {
            err = "no retail skeleton has " + hb.retail;
            return false;
        }
        index[hb.name] = (int)out.bones.size();
        out.bones.push_back(bone);
    }
    return true;
}

bool RemapToHumanoid(const Glm& glm, const Gla& own, const Gla& humanoid, Glm& out, std::string& err)
{
    if ((size_t)glm.numBones != own.bones.size())
    {
        err = "the model says " + std::to_string(glm.numBones) + " bones, its skeleton has " +
              std::to_string(own.bones.size());
        return false;
    }
    std::vector<int> to(own.bones.size(), -1);
    for (size_t i = 0; i < own.bones.size(); i++)
    {
        const std::string name = HumanoidName(own.bones[i].name);
        for (size_t k = 0; k < humanoid.bones.size() && !name.empty(); k++)
            if (humanoid.bones[k].name == name)
                to[i] = (int)k;
    }
    out = glm;
    out.numBones = (int)humanoid.bones.size();
    for (auto& lod : out.lods)
        for (GlmSurface& s : lod)
            for (int& ref : s.boneRefs)
            {
                if (ref < 0 || (size_t)ref >= to.size() || to[(size_t)ref] < 0)
                {
                    err = "bone " + (ref >= 0 && (size_t)ref < own.bones.size() ? own.bones[(size_t)ref].name
                                                                                 : std::to_string(ref)) +
                          " is not one of the humanoid's";
                    return false;
                }
                ref = to[(size_t)ref];
            }
    return true;
}

bool TPoseHumanoid(const Gla& humanoid, Gla& out, double& worstDegrees, std::string& err)
{
    out = humanoid;
    worstDegrees = 0;
    auto find = [&](const char* name) -> int {
        for (size_t i = 0; i < humanoid.bones.size(); i++)
            if (humanoid.bones[i].name == name)
                return (int)i;
        return -1;
    };
    for (int side = 0; side < 2; side++)
    {
        const int arm = find(side ? "RightArm" : "LeftArm");
        const int hand = find(side ? "RightHand" : "LeftHand");
        if (arm < 0 || hand < 0)
        {
            err = "the humanoid has no arm or hand";
            return false;
        }
        const GlaBone& a = humanoid.bones[(size_t)arm];
        const GlaBone& h = humanoid.bones[(size_t)hand];
        const double p[3] = {a.basePose[0][3], a.basePose[1][3], a.basePose[2][3]};
        double d[3] = {h.basePose[0][3] - p[0], h.basePose[1][3] - p[1], h.basePose[2][3] - p[2]};
        const double len = sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        if (len < 1e-6)
        {
            err = "the hand sits on the shoulder";
            return false;
        }
        for (double& x : d)
            x /= len;
        const double t[3] = {side ? -1.0 : 1.0, 0, 0}; // Ghoul2: +x is the model's left
        // The smallest rotation taking d onto t (Rodrigues).
        double k[3] = {d[1] * t[2] - d[2] * t[1], d[2] * t[0] - d[0] * t[2], d[0] * t[1] - d[1] * t[0]};
        const double s = sqrt(k[0] * k[0] + k[1] * k[1] + k[2] * k[2]);
        const double c = d[0] * t[0] + d[1] * t[1] + d[2] * t[2];
        double R[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        if (s > 1e-9)
        {
            for (double& x : k)
                x /= s;
            const double K[3][3] = {{0, -k[2], k[1]}, {k[2], 0, -k[0]}, {-k[1], k[0], 0}};
            double K2[3][3];
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                    K2[i][j] = K[i][0] * K[0][j] + K[i][1] * K[1][j] + K[i][2] * K[2][j];
            for (int i = 0; i < 3; i++)
                for (int j = 0; j < 3; j++)
                    R[i][j] += s * K[i][j] + (1 - c) * K2[i][j];
        }
        worstDegrees = std::max(worstDegrees, atan2(s, c) * 180.0 / 3.14159265358979323846);
        // Every bone under the arm, the arm included: W' = T(p) R T(-p) W.
        for (size_t b = 0; b < out.bones.size(); b++)
        {
            bool under = false;
            for (int q = (int)b; q >= 0; q = humanoid.bones[(size_t)q].parent)
                if (q == arm)
                {
                    under = true;
                    break;
                }
            if (!under)
                continue;
            Mat34& w = out.bones[b].basePose;
            Mat34 nw;
            for (int i = 0; i < 3; i++)
            {
                for (int j = 0; j < 3; j++)
                    nw[i][j] = (float)(R[i][0] * w[0][j] + R[i][1] * w[1][j] + R[i][2] * w[2][j]);
                double v = p[i];
                for (int m = 0; m < 3; m++)
                    v += R[i][m] * (w[m][3] - p[m]);
                nw[i][3] = (float)v;
            }
            memcpy(w, nw, sizeof(Mat34));
            Inverse34(out.bones[b].basePose, out.bones[b].basePoseInv);
        }
    }
    return true;
}

void ReposeGlm(Glm& glm, const Gla& from, const Gla& to)
{
    const size_t nb = std::min(from.bones.size(), to.bones.size());
    std::vector<std::array<float, 12>> m(nb);
    for (size_t b = 0; b < nb; b++)
        Mul34(to.bones[b].basePose, from.bones[b].basePoseInv, *(Mat34*)m[b].data());
    for (auto& lod : glm.lods)
        for (GlmSurface& s : lod)
            for (GlmVertex& v : s.verts)
            {
                double p[3] = {0, 0, 0}, n[3] = {0, 0, 0};
                for (int k = 0; k < v.numWeights && k < 4; k++)
                {
                    const size_t ref = (size_t)s.boneRefs[v.bone[k]];
                    if (ref >= nb)
                        continue;
                    const float(*M)[4] = (const float(*)[4])m[ref].data();
                    for (int i = 0; i < 3; i++)
                    {
                        p[i] += v.weight[k] * (M[i][0] * v.pos[0] + M[i][1] * v.pos[1] + M[i][2] * v.pos[2] + M[i][3]);
                        n[i] += v.weight[k] * (M[i][0] * v.normal[0] + M[i][1] * v.normal[1] + M[i][2] * v.normal[2]);
                    }
                }
                const double len = sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
                for (int i = 0; i < 3; i++)
                {
                    v.pos[i] = (float)p[i];
                    if (len > 1e-12)
                        v.normal[i] = (float)(n[i] / len);
                }
            }
}

// ---------------------------------------------------------------------------
// A .rof (see gltf.h).

namespace
{

int32_t LittleInt(const uint8_t* p)
{
    return (int32_t)((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24);
}

float LittleFloat(const uint8_t* p)
{
    const int32_t i = LittleInt(p);
    float f;
    memcpy(&f, &i, 4);
    return f;
}

} // namespace

bool ReadRof(const uint8_t* pData, size_t size, Rof& out, std::string& err)
{
    out = Rof();
    if (size < 12 || memcmp(pData, "ROFF", 4) != 0)
    {
        err = "not a ROFF";
        return false;
    }
    out.version = LittleInt(pData + 4);
    size_t header, record;
    long long count;
    int numNotes = 0;
    if (out.version == 1)
    {
        const float c = LittleFloat(pData + 8);
        if (!(c >= 0 && c < 1e7f))
        {
            err = "the frame count is out of range";
            return false;
        }
        count = (long long)c;
        out.frameMs = 100;
        header = 12;
        record = 24;
    }
    else if (out.version == 2)
    {
        if (size < 20)
        {
            err = "the version 2 header is cut short";
            return false;
        }
        count = LittleInt(pData + 8);
        out.frameMs = LittleInt(pData + 12);
        numNotes = LittleInt(pData + 16);
        header = 20;
        record = 32;
        if (count < 0 || numNotes < 0 || out.frameMs <= 0)
        {
            err = "a negative count, or a frame time of 0 or less";
            return false;
        }
    }
    else
    {
        err = "version " + std::to_string(out.version);
        return false;
    }
    if ((unsigned long long)count > (size - header) / record)
    {
        err = std::to_string(count) + " frames do not fit in " + std::to_string(size) + " bytes";
        return false;
    }
    const uint8_t* p = pData + header;
    for (long long i = 0; i < count; i++, p += record)
    {
        RofFrame f;
        for (int k = 0; k < 3; k++)
        {
            f.move[k] = LittleFloat(p + 4 * k);
            f.turn[k] = LittleFloat(p + 12 + 4 * k);
        }
        if (out.version == 2)
        {
            f.startNote = LittleInt(p + 24);
            f.numNotes = LittleInt(p + 28);
            if (f.startNote != -1 && f.numNotes &&
                (f.startNote < 0 || f.numNotes < 0 || (long long)f.startNote + f.numNotes > numNotes))
            {
                err = "frame " + std::to_string(i) + " names notes past the file's " + std::to_string(numNotes);
                return false;
            }
        }
        for (int k = 0; k < 3; k++)
            if (!isfinite(f.move[k]) || !isfinite(f.turn[k]))
            {
                err = "frame " + std::to_string(i) + " is not a finite number";
                return false;
            }
        out.frames.push_back(f);
    }
    const uint8_t* end = pData + size;
    for (int n = 0; n < numNotes; n++)
    {
        const uint8_t* z = (const uint8_t*)memchr(p, 0, (size_t)(end - p));
        if (!z)
        {
            err = "note " + std::to_string(n) + " of " + std::to_string(numNotes) + " runs past the file";
            return false;
        }
        out.notes.emplace_back((const char*)p, (size_t)(z - p));
        p = z + 1;
    }
    return true;
}

bool RofToGlb(const Rof& rof, const std::string& name, const std::string& rofPath, std::vector<uint8_t>& glb,
              ModelReport& rep, std::string& err)
{
    rep = ModelReport();
    rep.kind = "rof clip";
    if (rof.frameMs <= 0)
    {
        err = "no frame time";
        return false;
    }
    const size_t n = rof.frames.size();
    std::vector<float> times, tr, rot, euler;
    double move[3] = {0, 0, 0}, turn[3] = {0, 0, 0};
    for (size_t k = 0; k <= n; k++)
    {
        if (k)
            for (int i = 0; i < 3; i++)
            {
                move[i] += rof.frames[k - 1].move[i];
                turn[i] += rof.frames[k - 1].turn[i];
            }
        times.push_back((float)(k * (double)rof.frameMs / 1000.0));
        double t[3];
        PointToGltf(move, t, ModelSpace::Q3);
        PushN(tr, t, 3);
        // AnglesToAxis: Rz(yaw) Ry(pitch) Rx(roll), columns forward, left, up.
        const double d = 3.14159265358979323846 / 180.0;
        const double sp = sin(turn[0] * d), cp = cos(turn[0] * d), sy = sin(turn[1] * d), cy = cos(turn[1] * d),
                     sr = sin(turn[2] * d), cr = cos(turn[2] * d);
        const double r[3][3] = {{cy * cp, cy * sp * sr - sy * cr, cy * sp * cr + sy * sr},
                                {sy * cp, sy * sp * sr + cy * cr, sy * sp * cr - cy * sr},
                                {-sp, cp * sr, cp * cr}};
        double g[3][3], q[4];
        RotationToGltf(r, g, ModelSpace::Q3);
        Quaternion(g, q);
        const double qn = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
        for (double& x : q)
            x /= qn;
        Continue(rot, q);
        PushN(rot, q, 4);
        PushN(euler, turn, 3);
        rep.keys++;
    }
    Gltf g;
    const int input = g.Floats(times, 1, "SCALAR", true, 0);
    const int accT = g.Floats(tr, 3, "VEC3", false, 0);
    const int accR = g.Floats(rot, 4, "VEC4", false, 0);
    const int accE = g.Floats(euler, 3, "VEC3", false, 0);
    std::string notes;
    for (size_t k = 0; k < n; k++)
    {
        const RofFrame& f = rof.frames[k];
        if (f.startNote == -1)
            continue;
        for (int i = 0; i < f.numNotes; i++)
            notes += std::string(notes.empty() ? "" : ",") + "{\"frame\":" + std::to_string(k) +
                     ",\"text\":" + Str(rof.notes[(size_t)(f.startNote + i)]) + "}";
    }
    g.animations.push_back(
        "{\"name\":" + Str(name) +
        ",\"channels\":[{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}},"
        "{\"sampler\":1,\"target\":{\"node\":0,\"path\":\"rotation\"}}],\"samplers\":[{\"input\":" +
        std::to_string(input) + ",\"interpolation\":\"LINEAR\",\"output\":" + std::to_string(accT) +
        "},{\"input\":" + std::to_string(input) + ",\"interpolation\":\"LINEAR\",\"output\":" +
        std::to_string(accR) + "}],\"extras\":{\"df3_frame_ms\":" + std::to_string(rof.frameMs) +
        ",\"df3_frames\":" + std::to_string(n) + ",\"df3_version\":" + std::to_string(rof.version) +
        ",\"df3_rof\":" + Str(rofPath) + ",\"df3_euler_deg\":" + std::to_string(accE) + ",\"df3_notes\":[" + notes +
        "]}}");
    NodeSpec node;
    node.name = "roff";
    node.extras = "\"df3_from\":\"rof\",\"df3_rof\":" + Str(rofPath);
    g.Node(NodeJson(node));
    g.Glb("{\"name\":" + Str(name) + ",\"nodes\":[0]}", glb);
    return true;
}

} // namespace df3migrate
