/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/material.h"
#include "tools/migrate/migrate.h"

#include <algorithm>
#include <ctype.h>
#include <string.h>

namespace df3migrate
{

namespace
{

std::string Lower(const std::string& s)
{
    std::string r(s);
    for (char& c : r)
        c = (char)tolower((unsigned char)c);
    return r;
}

bool StartsWith(const std::string& s, const char* p)
{
    return s.compare(0, strlen(p), p) == 0;
}

// A picture named by its stem: lower case, forward slashes, the extension
// the engine would try alternatives for taken off.
std::string Stem(const std::string& path)
{
    std::string s = Lower(path);
    for (char& c : s)
    {
        if (c == '\\')
            c = '/';
    }
    const size_t slash = s.rfind('/');
    const size_t dot = s.rfind('.');
    if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
    {
        const std::string ext = s.substr(dot);
        if (ext == ".tga" || ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".roq" || ext == ".dds")
            s.resize(dot);
    }
    return s;
}

std::string Join(const std::vector<std::string>& t, size_t from, bool bLower)
{
    std::string r;
    for (size_t i = from; i < t.size(); i++)
    {
        if (!r.empty())
            r += ' ';
        r += bLower ? Lower(t[i]) : t[i];
    }
    return r;
}

std::string Blend(const std::vector<std::string>& t)
{
    if (t.size() == 2)
    {
        const std::string m = Lower(t[1]);
        if (m == "add")
            return "one one";
        if (m == "filter")
            return "dst_color zero";
        if (m == "blend")
            return "src_alpha one_minus_src_alpha";
        return m;
    }
    std::string r;
    for (size_t i = 1; i < t.size(); i++)
    {
        std::string f = Lower(t[i]);
        if (StartsWith(f, "gl_"))
            f = f.substr(3);
        if (!r.empty())
            r += ' ';
        r += f;
    }
    return r;
}

const char* const kBodyKnown[] = {"surfaceparm", "cull",     "sort",  "deformvertexes", "nopicmip",
                                  "nomipmaps",   "polygonoffset", "skyparms", "fogparms", "portal",
                                  "sun",         "lightcolor", "notc"};
const char* const kStageKnown[] = {"map",       "clampmap", "animmap", "oneshotanimmap", "clampanimmap", "videomap",
                                   "blendfunc", "rgbgen",   "alphagen", "tcgen",         "tcmod",        "alphafunc",
                                   "depthwrite", "depthfunc", "detail", "glow",          "surfacesprites"};

bool Known(const std::string& kw, const char* const* list, size_t n)
{
    for (size_t i = 0; i < n; i++)
    {
        if (kw == list[i])
            return true;
    }
    return false;
}

struct KvList
{
    std::vector<std::string> order;
    std::vector<std::vector<std::string>> values;

    void Add(const std::string& key, const std::string& val, bool multi)
    {
        for (size_t i = 0; i < order.size(); i++)
        {
            if (order[i] == key)
            {
                if (multi)
                    values[i].push_back(val);
                else
                    values[i] = {val};
                return;
            }
        }
        order.push_back(key);
        values.push_back({val});
    }
};

std::string FormatVec3(const std::vector<std::string>& t, size_t start)
{
    // Accepts either `( r g b )` or `r g b`.
    std::vector<std::string> nums;
    for (size_t i = start; i < t.size() && nums.size() < 3; i++)
    {
        std::string s = t[i];
        if (s == "(" || s == ")")
            continue;
        while (!s.empty() && (s.front() == '(' || s.front() == ','))
            s.erase(s.begin());
        while (!s.empty() && (s.back() == ')' || s.back() == ','))
            s.pop_back();
        if (!s.empty())
            nums.push_back(s);
    }
    if (nums.size() == 3)
        return "(" + nums[0] + ", " + nums[1] + ", " + nums[2] + ")";
    return Join(t, start, true);
}

void EmitBodyKv(const std::vector<std::string>& t, DfmStats& stats, KvList& kv)
{
    const std::string kw = Lower(t[0]);
    if (StartsWith(kw, "qer_") || kw == "qereditorimage" || kw == "maxpicmip" || kw == "nmaxpicmip" ||
        kw == "force32bit" || kw == "textureonlyifnodetail" || kw == "detailshader" || kw == "forcedalphashader" ||
        kw == "fogonly" || kw == "spritescale")
    {
        stats.dropped[kw]++;
        return;
    }
    if (kw == "nofog")
    {
        kv.Add("noglfog", "yes", false);
        return;
    }
    if (kw == "portalsky")
    {
        kv.Add("portal", "yes", false);
        return;
    }
    if (kw == "surfacecolor")
    {
        kv.Add("lightcolor", FormatVec3(t, 1), false);
        return;
    }
    if (kw == "spritegen")
    {
        if (t.size() > 1 && Lower(t[1]) == "parallel")
            kv.Add("deform", "autosprite", true);
        else
            stats.dropped[kw]++;
        return;
    }
    if (StartsWith(kw, "q3map_"))
    {
        std::string val = kw.substr(6);
        for (size_t i = 1; i < t.size(); i++)
        {
            std::string s = Lower(t[i]);
            while (!s.empty() && s.front() == '(')
                s.erase(s.begin());
            while (!s.empty() && s.back() == ')')
                s.pop_back();
            if (!s.empty())
            {
                val += ' ';
                val += s;
            }
        }
        kv.Add("bake", val, true);
        return;
    }
    if (kw == "surfaceparm")
    {
        if (t.size() > 1)
            kv.Add("surface", Join(t, 1, true), true);
        return;
    }
    if (kw == "cull")
    {
        const std::string a = t.size() > 1 ? Lower(t[1]) : std::string();
        if (a == "disable" || a == "none" || a == "twosided")
            kv.Add("cull", "none", false);
        else if (a == "back" || a == "backside" || a == "backsided")
            kv.Add("cull", "back", false);
        else if (a == "front")
            kv.Add("cull", "front", false);
        else
        {
            stats.kept["cull " + a]++;
            kv.Add("cull", a.empty() ? "front" : a, false);
        }
        return;
    }
    if (kw == "nomipmaps" || kw == "nomip")
    {
        kv.Add("nomip", "yes", false);
        return;
    }
    if (kw == "nopicmip" || kw == "polygonoffset" || kw == "portal" || kw == "notc" ||
        kw == "entitymergable" || kw == "noglfog")
    {
        kv.Add(kw, "yes", false);
        return;
    }
    if (kw == "deformvertexes" || kw == "deform")
    {
        if (t.size() > 1)
            kv.Add("deform", Join(t, 1, true), true);
        return;
    }
    if (kw == "skyparms" || kw == "sky")
    {
        std::string r;
        for (size_t i = 1; i < t.size(); i++)
        {
            if (!r.empty())
                r += ' ';
            r += ((i == 1 || i == 3) && t[i] != "-" ? Stem(t[i]) : Lower(t[i]));
        }
        kv.Add("sky", r, false);
        return;
    }
    if (kw == "lightcolor")
    {
        kv.Add("lightcolor", FormatVec3(t, 1), false);
        return;
    }
    if (kw == "fogparms")
    {
        std::vector<std::string> nums;
        for (size_t i = 1; i < t.size(); i++)
        {
            std::string s = t[i];
            if (s == "(" || s == ")")
                continue;
            while (!s.empty() && s.front() == '(')
                s.erase(s.begin());
            while (!s.empty() && s.back() == ')')
                s.pop_back();
            if (!s.empty())
                nums.push_back(s);
        }
        if (nums.size() >= 4)
            kv.Add("fogparms", "(" + nums[0] + ", " + nums[1] + ", " + nums[2] + "), " + nums[3], false);
        else
            kv.Add("fogparms", Join(t, 1, true), false);
        return;
    }
    if (!Known(kw, kBodyKnown, sizeof(kBodyKnown) / sizeof(kBodyKnown[0])))
        stats.kept[kw]++;
    kv.Add(kw, t.size() > 1 ? Join(t, 1, true) : "yes", false);
}

void EmitStageKv(const std::vector<std::string>& t, DfmStats& stats, KvList& kv)
{
    const std::string kw = Lower(t[0]);
    if (kw == "map" || kw == "clampmap")
    {
        if (t.size() >= 2)
            kv.Add(kw, t[1][0] == '$' ? Lower(t[1]) : Stem(t[1]), false);
        return;
    }
    if (kw == "animmap" || kw == "oneshotanimmap" || kw == "clampanimmap")
    {
        std::string r;
        for (size_t i = 1; i < t.size(); i++)
        {
            if (!r.empty())
                r += ' ';
            r += (i == 1 ? t[i] : Stem(t[i]));
        }
        kv.Add(kw, r, false);
        return;
    }
    if (kw == "videomap")
    {
        if (t.size() > 1)
            kv.Add("videomap", Stem(t[1]), false);
        return;
    }
    if (kw == "blendfunc" || kw == "blend")
    {
        kv.Add("blend", Blend(t), false);
        return;
    }
    if (kw == "rgbgen" || kw == "rgb")
    {
        if (t.size() < 2)
            return;
        const std::string mode = Lower(t[1]);
        if (mode == "default" || mode == "add")
            return; // DF3 RgbGen::Auto
        if (mode == "const" || mode == "constant")
            kv.Add("rgb", "const, " + FormatVec3(t, 2), false);
        else if (mode == "global" || mode == "fromentity" || mode == "fromclient")
            kv.Add("rgb", "entity", false);
        else if (mode == "colorwave")
        {
            // Ritual: rgbGen colorwave r g b func base amp phase freq
            if (t.size() >= 10)
                kv.Add("rgb", "wave " + Join(t, 5, true), false);
            else if (t.size() >= 5)
                kv.Add("rgb", "const, " + FormatVec3(t, 2), false);
        }
        else if (mode == "wave")
        {
            if (t.size() >= 7)
            {
                // Strip stray backtick typos in retail EF2 shaders (e.g. `0.9\``).
                std::string cleaned = Join(t, 1, true);
                cleaned.erase(std::remove(cleaned.begin(), cleaned.end(), '`'), cleaned.end());
                kv.Add("rgb", cleaned, false);
            }
        }
        else
            kv.Add("rgb", Join(t, 1, true), false);
        return;
    }
    if (kw == "alphagen" || kw == "alpha")
    {
        if (t.size() < 2)
            return;
        const std::string mode = Lower(t[1]);
        if (mode == "constant")
            kv.Add("alpha", "const " + Join(t, 2, true), false);
        else if (mode == "global" || mode == "fromentity" || mode == "fromclient" || mode == "forcedalpha")
            kv.Add("alpha", "entity", false);
        else if (mode == "viewdot")
            kv.Add("alpha", "dot", false);
        else if (mode == "oneminusviewdot")
            kv.Add("alpha", "oneminusdot", false);
        else
            kv.Add("alpha", Join(t, 1, true), false);
        return;
    }
    if (kw == "alphafunc" || kw == "alphatest")
    {
        if (t.size() >= 2 && Lower(t[1]) == "gt128")
            kv.Add("alphatest", "ge128", false);
        else
            kv.Add("alphatest", Join(t, 1, true), false);
        return;
    }
    if (kw == "tcgen" || kw == "texgen")
    {
        if (t.size() >= 2 && Lower(t[1]) == "angle_based_environment")
            kv.Add("tcgen", "environment", false);
        else if (t.size() >= 2 && Lower(t[1]) == "vector")
        {
            // Collect 6 numeric components (with or without parentheses) into `vector, (s0, s1, s2), (t0, t1, t2)`.
            std::vector<std::string> nums;
            for (size_t i = 2; i < t.size() && nums.size() < 6; ++i)
            {
                std::string s = t[i];
                if (s == "(" || s == ")")
                    continue;
                while (!s.empty() && (s.front() == '(' || s.front() == ','))
                    s.erase(s.begin());
                while (!s.empty() && (s.back() == ')' || s.back() == ','))
                    s.pop_back();
                if (!s.empty())
                    nums.push_back(s);
            }
            if (nums.size() == 6)
                kv.Add("tcgen",
                       "vector, (" + nums[0] + ", " + nums[1] + ", " + nums[2] + "), (" + nums[3] + ", " + nums[4] +
                           ", " + nums[5] + ")",
                       false);
            else
                kv.Add("tcgen", Join(t, 1, true), false);
        }
        else
            kv.Add("tcgen", Join(t, 1, true), false);
        return;
    }
    if (kw == "nodepthtest")
    {
        kv.Add("depthfunc", "disable", false);
        return;
    }
    if (kw == "tcmod")
    {
        if (t.size() > 1)
            kv.Add("tcmod", Join(t, 1, true), true);
        return;
    }
    if (kw == "depthwrite" || kw == "detail" || kw == "glow")
    {
        kv.Add(kw, "yes", false);
        return;
    }
    if (!Known(kw, kStageKnown, sizeof(kStageKnown) / sizeof(kStageKnown[0])) && !StartsWith(kw, "ss"))
        stats.kept["stage " + kw]++;
    kv.Add(kw, t.size() > 1 ? Join(t, 1, true) : "yes", false);
}

void WriteKvList(const KvList& kv, const char* indent, std::string& out)
{
    for (size_t i = 0; i < kv.order.size(); i++)
    {
        out += indent;
        out += kv.order[i];
        out += ": ";
        for (size_t j = 0; j < kv.values[i].size(); j++)
        {
            if (j > 0)
                out += ", ";
            out += kv.values[i][j];
        }
        out += "\n";
    }
}

} // namespace

bool ParseShaderFile(const std::string& text, std::vector<ShaderDef>& out, std::string& err)
{
    out.clear();
    int depth = 0;
    int lineNo = 1;
    bool bNewLine = true;       // the next token starts a line of its own
    bool bSkipLine = false;     // a # line at the top level
    std::string pending;        // a name waiting for its brace
    ShaderDef cur;
    const size_t n = text.size();

    auto fail = [&](const char* pWhy) {
        err = "line " + std::to_string(lineNo) + ": " + pWhy;
        return false;
    };

    size_t i = 0;
    while (i < n)
    {
        const char c = text[i];
        if (c == '\n')
        {
            lineNo++;
            bNewLine = true;
            bSkipLine = false;
            i++;
            continue;
        }
        if (bSkipLine || c == ' ' || c == '\t' || c == '\r')
        {
            i++;
            continue;
        }
        if (c == '/' && i + 1 < n && text[i + 1] == '/')
        {
            while (i < n && text[i] != '\n')
                i++;
            continue;
        }
        if (c == '/' && i + 1 < n && text[i + 1] == '*')
        {
            i += 2;
            while (i + 1 < n && !(text[i] == '*' && text[i + 1] == '/'))
            {
                if (text[i] == '\n')
                {
                    lineNo++;
                    bNewLine = true;
                }
                i++;
            }
            i += 2;
            continue;
        }
        if (c == '{')
        {
            i++;
            bNewLine = true;
            if (depth == 0)
            {
                if (pending.empty())
                    return fail("a brace with no material name before it");
                cur = ShaderDef();
                cur.name = Lower(pending);
                pending.clear();
                depth = 1;
            }
            else if (depth == 1)
            {
                cur.stageStarts.push_back(cur.lines.size());
                depth = 2;
            }
            else
            {
                return fail("a stage inside a stage");
            }
            continue;
        }
        if (c == '}')
        {
            i++;
            bNewLine = true;
            if (depth == 0)
                return fail("a closing brace with nothing open");
            if (depth == 1)
                out.push_back(cur);
            depth--;
            continue;
        }

        // A token: quoted, or up to white space or a brace.
        std::string tok;
        if (c == '"')
        {
            i++;
            while (i < n && text[i] != '"' && text[i] != '\n')
                tok += text[i++];
            if (i < n && text[i] == '"')
                i++;
        }
        else
        {
            while (i < n && !isspace((unsigned char)text[i]) && text[i] != '{' && text[i] != '}')
            {
                if (text[i] == '/' && i + 1 < n && (text[i + 1] == '/' || text[i + 1] == '*'))
                    break;
                tok += text[i++];
            }
        }

        if (depth == 0)
        {
            if (bNewLine && tok[0] == '#')
            {
                bSkipLine = true;
                continue;
            }
            pending = tok;
            bNewLine = false;
            continue;
        }
        if (bNewLine || cur.lines.empty())
        {
            ShaderLine l;
            l.depth = depth;
            cur.lines.push_back(l);
            bNewLine = false;
        }
        cur.lines.back().tokens.push_back(tok);
    }
    if (depth != 0)
        return fail("the file ends inside a material");
    return true;
}

std::string ToDfm(const ShaderDef& def, DfmStats& stats)
{
    KvList bodyKv;
    std::vector<KvList> stages;
    std::vector<bool> stageSkipBundle;
    size_t nextStage = 0;

    // Evaluate Ritual EF2 conditional shader blocks (`if novertexlight`, `if vertexlight`,
    // `if mtex`, `if nomtex`, `if detail`, `if nodetail`, `endif`) targeting DF3's modern
    // lightmapped + multitextured + detail renderer.
    std::vector<bool> condStack;
    auto isActive = [&]() {
        for (bool b : condStack)
            if (!b)
                return false;
        return true;
    };
    bool curStageActive = true;

    for (size_t i = 0; i < def.lines.size(); i++)
    {
        const ShaderLine& l = def.lines[i];
        while (nextStage < def.stageStarts.size() && def.stageStarts[nextStage] == i)
        {
            curStageActive = isActive();
            if (curStageActive)
            {
                stages.emplace_back();
                stageSkipBundle.push_back(false);
            }
            nextStage++;
        }
        if (l.tokens.empty())
            continue;
        const std::string kw0 = Lower(l.tokens[0]);
        if (l.depth == 1 && kw0 == "if")
        {
            bool val = true;
            if (l.tokens.size() >= 2)
            {
                const std::string c = Lower(l.tokens[1]);
                if (c == "vertexlight" || c == "nodetail" || c == "no_mtex" || c == "nomtex")
                    val = false;
                else
                    val = true; // novertexlight, mtex, detail
            }
            condStack.push_back(val);
            continue;
        }
        if (l.depth == 1 && kw0 == "endif")
        {
            if (!condStack.empty())
                condStack.pop_back();
            continue;
        }
        if (l.depth == 1)
        {
            if (isActive())
                EmitBodyKv(l.tokens, stats, bodyKv);
        }
        else if (curStageActive && !stages.empty())
        {
            if (kw0 == "nextbundle")
            {
                // Preserve primary bundle map/blend; drop secondary Ritual TMU bundle so it
                // does not overwrite the stage's primary `map:`.
                stageSkipBundle.back() = true;
                stats.dropped["stage nextbundle"]++;
                continue;
            }
            if (!stageSkipBundle.back())
                EmitStageKv(l.tokens, stats, stages.back());
        }
    }
    // Stages with nothing in them are stages still: the engine counts them.
    while (nextStage < def.stageStarts.size())
    {
        if (isActive())
            stages.emplace_back();
        nextStage++;
    }

    std::string out = "@version 2\n@kind dfm\nmaterial {\n";
    WriteKvList(bodyKv, "  ", out);
    for (size_t si = 0; si < stages.size(); si++)
    {
        out += "  stage" + std::to_string(si) + " {\n";
        WriteKvList(stages[si], "    ", out);
        out += "  }\n";
    }
    out += "}\n";
    return out;
}

std::string DfmPath(const std::string& materialName)
{
    std::string s = Stem(materialName);
    if (s.empty() || s[0] == '/' || s.find("..") != std::string::npos)
        return std::string();
    for (char c : s)
    {
        if (!(isalnum((unsigned char)c) || c == '_' || c == '-' || c == '/' || c == '.' || c == '+'))
            return std::string();
    }
    return SingularDataPath(s + ".dfm");
}

} // namespace df3migrate
