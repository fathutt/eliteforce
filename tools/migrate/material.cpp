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
        if (ext == ".tga" || ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".roq")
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

std::string BodyLine(const std::vector<std::string>& t, DfmStats& stats)
{
    const std::string kw = Lower(t[0]);
    if (StartsWith(kw, "qer_"))
    {
        stats.dropped[kw]++;
        return std::string();
    }
    if (StartsWith(kw, "q3map_"))
        return "bake " + kw.substr(6) + (t.size() > 1 ? " " + Join(t, 1, true) : std::string());
    if (kw == "surfaceparm")
        return "surface " + Join(t, 1, true);
    if (kw == "cull")
    {
        const std::string a = t.size() > 1 ? Lower(t[1]) : std::string();
        if (a == "disable" || a == "none" || a == "twosided")
            return "cull none";
        if (a == "back" || a == "backside" || a == "backsided")
            return "cull back";
        if (a == "front")
            return "cull front";
        stats.kept["cull " + a]++;
        return Join(t, 0, true);
    }
    if (kw == "nomipmaps")
        return "nomip";
    if (kw == "deformvertexes")
        return "deform " + Join(t, 1, true);
    if (kw == "skyparms")
    {
        std::string r = "sky";
        for (size_t i = 1; i < t.size(); i++)
            r += " " + ((i == 1 || i == 3) && t[i] != "-" ? Stem(t[i]) : Lower(t[i]));
        return r;
    }
    if (!Known(kw, kBodyKnown, sizeof(kBodyKnown) / sizeof(kBodyKnown[0])))
        stats.kept[kw]++;
    return Join(t, 0, true);
}

std::string StageLine(const std::vector<std::string>& t, DfmStats& stats)
{
    const std::string kw = Lower(t[0]);
    if (kw == "map" || kw == "clampmap")
    {
        if (t.size() < 2)
            return kw;
        return kw + " " + (t[1][0] == '$' ? Lower(t[1]) : Stem(t[1]));
    }
    if (kw == "animmap" || kw == "oneshotanimmap" || kw == "clampanimmap")
    {
        std::string r = kw;
        for (size_t i = 1; i < t.size(); i++)
            r += " " + (i == 1 ? t[i] : Stem(t[i]));
        return r;
    }
    if (kw == "videomap")
        return t.size() > 1 ? "videomap " + Stem(t[1]) : kw;
    if (kw == "blendfunc")
        return "blend " + Blend(t);
    if (kw == "rgbgen")
        return "rgb " + Join(t, 1, true);
    if (kw == "alphagen")
        return "alpha " + Join(t, 1, true);
    if (kw == "alphafunc")
        return "alphatest " + Join(t, 1, true);
    if (!Known(kw, kStageKnown, sizeof(kStageKnown) / sizeof(kStageKnown[0])) && !StartsWith(kw, "ss"))
        stats.kept["stage " + kw]++;
    return Join(t, 0, true);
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
    std::string out = "@version 1\n@kind dfm\n";
    size_t nextStage = 0;
    bool bInStage = false;
    for (size_t i = 0; i < def.lines.size(); i++)
    {
        const ShaderLine& l = def.lines[i];
        while (nextStage < def.stageStarts.size() && def.stageStarts[nextStage] == i)
        {
            if (bInStage)
                out += "end\n";
            out += "stage\n";
            bInStage = true;
            nextStage++;
        }
        if (l.depth == 1 && bInStage)
        {
            out += "end\n";
            bInStage = false;
        }
        const std::string s = (l.depth == 1) ? BodyLine(l.tokens, stats) : StageLine(l.tokens, stats);
        if (s.empty())
            continue;
        if (l.depth == 2)
            out += "  ";
        out += s + "\n";
    }
    // Stages with nothing in them are stages still: the engine counts them.
    while (nextStage < def.stageStarts.size())
    {
        if (bInStage)
            out += "end\n";
        out += "stage\n";
        bInStage = true;
        nextStage++;
    }
    if (bInStage)
        out += "end\n";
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
