/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".

The inventory and plan commands follow DF2 Engine's tools/migrate/main.cpp,
by the owner's decision of 24 September 2026 (AMG-01). Same licence.
===========================================================================
*/

// df3migrate: see tools/migrate/migrate.h.

#include "src/asset/dfnav.h"
#include "src/core/dfm_load.h"
#include "src/core/text_def.h"
#include "tools/convert/level_compile.h"
#include "tools/convert/nav_build.h"
#include "tools/migrate/bsp_level.h"
#include "tools/migrate/ef1_entity_map.h"
#include "tools/migrate/ef1_icarus.h"
#include "tools/migrate/ef1_model.h"
#include "tools/migrate/ef_stitch.h"
#include "tools/migrate/ef2_model.h"
#include "tools/migrate/efx_convert.h"
#include "tools/migrate/game_def.h"
#include "tools/migrate/gltf.h"
#include "tools/migrate/ibi.h"
#include "tools/migrate/image.h"
#include "tools/migrate/material.h"
#include "tools/migrate/migrate.h"
#include "tools/migrate/model.h"
#include "tools/migrate/text_def.h"
#include "tools/migrate/tiki_fx_convert.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <array>

#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <vector>

using namespace df3migrate;

namespace
{

struct Args
{
    std::string jo, ja, report, manifest, out, to, only;
    bool bForce = false;
};

bool ParseArgs(int argc, char** argv, Args& a)
{
    for (int i = 2; i < argc; i++)
    {
        const char* p = argv[i];
        std::string* pDst = nullptr;
        if (!strcmp(p, "--force"))
        {
            a.bForce = true;
            continue;
        }
        if (!strcmp(p, "--jo"))
            pDst = &a.jo;
        else if (!strcmp(p, "--ja"))
            pDst = &a.ja;
        else if (!strcmp(p, "--report"))
            pDst = &a.report;
        else if (!strcmp(p, "--manifest"))
            pDst = &a.manifest;
        else if (!strcmp(p, "--out"))
            pDst = &a.out;
        else if (!strcmp(p, "--to"))
            pDst = &a.to;
        else if (!strcmp(p, "--only"))
            pDst = &a.only;
        if (!pDst || i + 1 >= argc)
        {
            fprintf(stderr, "df3migrate: unknown or incomplete argument '%s'\n", p);
            return false;
        }
        *pDst = argv[++i];
    }
    if (a.jo.empty() || a.ja.empty())
    {
        fprintf(stderr, "df3migrate: both games are needed, --jo and --ja\n");
        return false;
    }
    return true;
}

bool OpenBoth(const Args& a, Game& jo, Game& ja)
{
    std::string err;
    if (!OpenGame(a.jo, jo, err))
    {
        fprintf(stderr, "df3migrate: Outcast: %s\n", err.c_str());
        return false;
    }
    if (!OpenGame(a.ja, ja, err))
    {
        fprintf(stderr, "df3migrate: Academy: %s\n", err.c_str());
        CloseGame(jo);
        return false;
    }
    return true;
}

void Count(std::map<std::string, int>& m, const std::string& k)
{
    m[k]++;
}

void PrintCounts(const char* pTitle, const std::map<std::string, int>& m)
{
    printf("%s\n", pTitle);
    for (const auto& kv : m)
        printf("  %6d  %s\n", kv.second, kv.first.c_str());
}

std::string ContainerOf(const Game& g, const Entry& e)
{
    std::string s = e.container < 0 ? std::string("(loose)") : g.containers[(size_t)e.container];
    if (!e.shadowed.empty())
        s += " over " + e.shadowed;
    return s;
}

std::string Clean(const std::string& s)
{
    std::string r;
    for (char c : s)
        r += (c == '\t' || c == '\n' || c == '\r') ? ' ' : c;
    return r;
}

bool WriteFile(const std::string& path, const std::string& text)
{
    FILE* f = fopen(path.c_str(), "wb");
    if (!f)
        return false;
    const bool bOk = fwrite(text.data(), 1, text.size(), f) == text.size();
    return fclose(f) == 0 && bOk;
}

bool ReadFile(const std::string& path, std::string& out)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f)
        return false;
    char aBuf[65536];
    size_t n;
    out.clear();
    while ((n = fread(aBuf, 1, sizeof(aBuf), f)) > 0)
        out.append(aBuf, n);
    fclose(f);
    return true;
}

std::set<std::string> Union(const Game& jo, const Game& ja)
{
    std::set<std::string> all;
    for (const auto& kv : jo.entries)
        all.insert(kv.first);
    for (const auto& kv : ja.entries)
        all.insert(kv.first);
    return all;
}

// ---------------------------------------------------------------------------

int Inventory(const Args& a)
{
    Game jo, ja;
    if (!OpenBoth(a, jo, ja))
        return 1;

    std::map<std::string, int> skipped, verdicts, actions, categories, openByExt, onlyJo, onlyJa;
    std::string report = "path\tjo\tja\tverdict\taction\n";
    std::string manifest = std::string("# df3migrate inventory: the consolidation manifest (AMG-01)\n") +
                           "# one row per path both games ship; `plan` and `run` act on the action column\n" +
                           kManifestHeader + "\n";
    int errors = 0;

    for (const auto& kv : jo.skipped)
        Count(skipped, std::string("jo: ") + kv.second);
    for (const auto& kv : ja.skipped)
        Count(skipped, std::string("ja: ") + kv.second);

    for (const std::string& path : Union(jo, ja))
    {
        const auto io = jo.entries.find(path);
        const auto ia = ja.entries.find(path);
        const bool bJo = io != jo.entries.end();
        const bool bJa = ia != ja.entries.end();
        const std::string cJo = bJo ? ContainerOf(jo, io->second) : "";
        const std::string cJa = bJa ? ContainerOf(ja, ia->second) : "";
        if (!(bJo && bJa))
        {
            Count(bJo ? onlyJo : onlyJa, Ext(path).empty() ? "(none)" : Ext(path));
            report += path + "\t" + cJo + "\t" + cJa + "\t\t\n";
            continue;
        }

        std::vector<uint8_t> bytesJo, bytesJa;
        std::string err;
        if (!ReadEntry(jo, io->second, bytesJo, err) || !ReadEntry(ja, ia->second, bytesJa, err))
        {
            fprintf(stderr, "df3migrate: %s\n", err.c_str());
            errors++;
            continue;
        }
        const Verdict v = Compare(path, bytesJo, bytesJa);
        Diff d;
        if (v == Verdict::Different)
        {
            d = Describe(path, bytesJo, bytesJa);
            Count(categories, d.category);
        }
        const Action act = Rule(path, v, d.category);
        Count(verdicts, VerdictName(v));
        Count(actions, act.pAction);
        if (!strcmp(act.pAction, "OPEN"))
            Count(openByExt, Ext(path).empty() ? "(none)" : Ext(path));

        report += path + "\t" + cJo + "\t" + cJa + "\t" + VerdictName(v) + "\t" + act.pAction + "\n";
        manifest += path + "\t" + act.pAction + "\t" + VerdictName(v) + "\t" + d.category + "\t" + act.pReason + "\t" +
                    Clean(d.detail) + "\t" + cJo + "\t" + cJa + "\t" + Sha1Hex(bytesJo.data(), bytesJo.size()) +
                    "\t" + Sha1Hex(bytesJa.data(), bytesJa.size()) + "\n";
    }

    printf("Outcast: %zu files in %zu pk3 and the loose directory, %zu not assets\n", jo.entries.size(),
           jo.containers.size(), jo.skipped.size());
    printf("Academy: %zu files in %zu pk3 and the loose directory, %zu not assets\n", ja.entries.size(),
           ja.containers.size(), ja.skipped.size());
    int shared = 0;
    for (const auto& kv : verdicts)
        shared += kv.second;
    printf("shared paths: %d\n", shared);
    PrintCounts("not assets:", skipped);
    PrintCounts("verdicts:", verdicts);
    PrintCounts("actions:", actions);
    PrintCounts("differences:", categories);
    PrintCounts("OPEN by extension:", openByExt);
    PrintCounts("only Outcast, by extension:", onlyJo);
    PrintCounts("only Academy, by extension:", onlyJa);

    if (!a.report.empty() && !WriteFile(a.report, report))
    {
        fprintf(stderr, "df3migrate: cannot write %s\n", a.report.c_str());
        errors++;
    }
    if (!a.manifest.empty() && !WriteFile(a.manifest, manifest))
    {
        fprintf(stderr, "df3migrate: cannot write %s\n", a.manifest.c_str());
        errors++;
    }
    CloseGame(jo);
    CloseGame(ja);
    return errors ? 1 : 0;
}

int Plan(const Args& a)
{
    if (a.manifest.empty())
    {
        fprintf(stderr, "df3migrate plan: --manifest is required\n");
        return 1;
    }
    std::string text, err;
    std::map<std::string, ManifestRow> rows;
    if (!ReadFile(a.manifest, text) || !ParseManifest(text, rows, err))
    {
        fprintf(stderr, "df3migrate plan: %s: %s\n", a.manifest.c_str(), err.empty() ? "cannot read" : err.c_str());
        return 1;
    }

    Game jo, ja;
    if (!OpenBoth(a, jo, ja))
        return 1;

    std::map<std::string, int> tops;
    std::vector<std::string> errors;
    std::string out = "dest\tfrom\tpath\n";
    const std::set<std::string> all = Union(jo, ja);

    for (const auto& kv : rows)
    {
        if (!all.count(kv.first))
            errors.push_back(kv.first + ": in the manifest, shipped by neither game");
    }

    for (const std::string& path : all)
    {
        const auto io = jo.entries.find(path);
        const auto ia = ja.entries.find(path);
        const bool bJo = io != jo.entries.end();
        const bool bJa = ia != ja.entries.end();
        const auto r = rows.find(path);
        const ManifestRow* pRow = r == rows.end() ? nullptr : &r->second;

        if (bJo && bJa && pRow)
        {
            std::vector<uint8_t> bytesJo, bytesJa;
            if (!ReadEntry(jo, io->second, bytesJo, err) || !ReadEntry(ja, ia->second, bytesJa, err))
            {
                errors.push_back(err);
                continue;
            }
            if (!RowMatches(*pRow, Sha1Hex(bytesJo.data(), bytesJo.size()), Sha1Hex(bytesJa.data(), bytesJa.size()),
                            err))
            {
                errors.push_back(err);
                continue;
            }
        }

        std::vector<Placement> placed;
        if (!Place(path, bJo, bJa, pRow, placed, err))
        {
            errors.push_back(err);
            continue;
        }
        for (const Placement& p : placed)
        {
            Count(tops, p.dest.substr(0, p.dest.find('/')));
            out += p.dest + "\t" + (p.from == Side::Jo ? "jo" : "ja") + "\t" + path + "\n";
        }
    }

    PrintCounts("files by destination:", tops);
    printf("refused: %zu\n", errors.size());
    for (size_t i = 0; i < errors.size() && i < 20; i++)
        printf("  %s\n", errors[i].c_str());
    if (errors.size() > 20)
        printf("  ... and %zu more\n", errors.size() - 20);

    int rc = errors.empty() ? 0 : 1;
    if (!a.out.empty() && !WriteFile(a.out, out))
    {
        fprintf(stderr, "df3migrate: cannot write %s\n", a.out.c_str());
        rc = 1;
    }
    CloseGame(jo);
    CloseGame(ja);
    return rc;
}

// run: the plan, written out -- for the kinds of file --only names, so that the
// migration goes kind by kind and a kind still waiting on the owner (an OPEN
// row) does not hold up the others.

std::set<std::string> SplitList(const std::string& s)
{
    std::set<std::string> out;
    size_t start = 0;
    while (start <= s.size())
    {
        size_t end = s.find(',', start);
        if (end == std::string::npos)
            end = s.size();
        if (end > start)
            out.insert(s.substr(start, end - start));
        start = end + 1;
    }
    return out;
}

// Where a file of this kind lands, and whether this slice converts it. `all`
// is every path of both games, to tell an .md3 LOD (name_1.md3 beside
// name.md3, as tr_model.cpp looks for them) from a model that only ends so.
bool DestFor(const std::string& placed, const std::set<std::string>& all, std::string& dest, std::string& err)
{
    const std::string ext = Ext(placed);
    if (ext == ".gla" || ext == ".rof")
    {
        // A skeleton's clips, beside the models (gltf.h); ".anim" keeps it off
        // a model of the same name (models/items/psgun.glm and psgun.gla). A
        // .rof is a clip too, of one node (gltf.h), beside its scripts.
        dest = SingularLayerPath(placed.substr(0, placed.size() - ext.size()) + ".anim.glb");
        return true;
    }
    if (ext == ".md3" || ext == ".glm")
    {
        const std::string stem = placed.substr(0, placed.size() - ext.size());
        const std::string game = placed.substr(placed.find('/') + 1);
        if (ext == ".md3" && stem.size() > 2 && stem[stem.size() - 2] == '_' &&
            (stem.back() == '1' || stem.back() == '2') &&
            all.count(game.substr(0, game.size() - 6) + ".md3"))
        {
            dest = SingularLayerPath(stem.substr(0, stem.size() - 2) + ".lod" + stem.back() + ".glb");
            return true;
        }
        // A .glm with an .md3 of the same name (datapad, welder, noweap,
        // saber_w: the game asks for either, by extension) cannot share its
        // .glb; the .md3 keeps the plain name, the .glm says what it was.
        if (ext == ".glm" && all.count(game.substr(0, game.size() - 4) + ".md3"))
        {
            dest = SingularLayerPath(stem + "_glm.glb");
            return true;
        }
        dest = SingularLayerPath(stem + ".glb");
        return true;
    }
    if (ext == ".tga" || ext == ".jpg" || ext == ".jpeg")
    {
        dest = SingularLayerPath(placed.substr(0, placed.size() - ext.size()) + ".png");
        return true;
    }
    if (ext == ".png")
    {
        dest = SingularLayerPath(placed);
        return true;
    }
    if (ext == ".dat")
    {
        const size_t slash = placed.find('/');
        const std::string layer = placed.substr(0, slash);
        const std::string rel = placed.substr(slash + 1);
        if (rel == "ext_data/weapons.dat")
        {
            dest = layer + "/weapons.dfscript";
            return true;
        }
        if (rel == "ext_data/items.dat")
        {
            dest = layer + "/items.dfscript";
            return true;
        }
    }
    if (ext == ".sab" || ext == ".veh" || ext == ".vwp" || ext == ".npc" || ext == ".ibi")
    {
        const std::string stem = placed.substr(0, placed.size() - ext.size());
        dest = SingularLayerPath(stem + ".dfscript");
        return true;
    }
    if (ext == ".sp")
    {
        const size_t slash = placed.find('/');
        const std::string layer = placed.substr(0, slash);
        const size_t baseSlash = placed.rfind('/');
        const std::string file = (baseSlash == std::string::npos) ? placed : placed.substr(baseSlash + 1);
        std::string stem = file.substr(0, file.size() - ext.size());
        for (char& c : stem)
            c = (char)tolower((unsigned char)c);
        dest = layer + "/text/en/" + stem + ".def";
        return true;
    }
    if (ext == ".str")
    {
        const size_t slash = placed.find('/');
        const std::string layer = placed.substr(0, slash);
        const std::string rel = placed.substr(slash + 1);
        std::string lang = "english";
        if (rel.rfind("strings/", 0) == 0)
        {
            const size_t l0 = 8;
            const size_t l1 = rel.find('/', l0);
            if (l1 != std::string::npos)
                lang = rel.substr(l0, l1 - l0);
        }
        const size_t baseSlash = placed.rfind('/');
        const std::string file = (baseSlash == std::string::npos) ? placed : placed.substr(baseSlash + 1);
        std::string stem = file.substr(0, file.size() - ext.size());
        for (char& c : stem)
            c = (char)tolower((unsigned char)c);
        dest = layer + "/text/" + df3text::LangCodeFor(lang) + "/" + stem + ".def";
        return true;
    }
    err = placed + ": no conversion for " + (ext.empty() ? std::string("(no extension)") : ext) + " yet";
    return false;
}

bool Convert(const std::string& path,
             const std::vector<uint8_t>& in,
             std::vector<uint8_t>& out,
             std::string& err,
             std::string* outDestOverride = nullptr)
{
    const std::string ext = Ext(path);
    if (ext == ".dat" || ext == ".sab" || ext == ".veh" || ext == ".vwp" || ext == ".npc")
    {
        const std::string src(in.begin(), in.end());
        std::string text;
        bool ok = false;
        if (path == "ext_data/weapons.dat")
            ok = ConvertWeaponsDatToDfscript(src, text, err);
        else if (path == "ext_data/items.dat")
            ok = ConvertItemsDatToDfscript(src, text, err);
        else if (ext == ".sab")
            ok = ConvertSabersToDfscript(src, text, err);
        else if (ext == ".veh")
            ok = ConvertVehiclesToDfscript(src, text, err);
        else if (ext == ".vwp")
            ok = ConvertVehicleWeaponsToDfscript(src, text, err);
        else if (ext == ".npc")
            ok = ConvertActorsToDfscript(src, text, err);
        if (!ok)
        {
            err = path + ": " + err;
            return false;
        }
        out.assign(text.begin(), text.end());
        return true;
    }
    if (ext == ".ibi")
    {
        std::string text;
        if (!ConvertIbiToDfscript(in.data(), in.size(), path, text, err))
        {
            err = path + ": " + err;
            return false;
        }
        out.assign(text.begin(), text.end());
        return true;
    }
    if (ext == ".sp")
    {
        const std::string src(in.begin(), in.end());
        std::string packName, text;
        if (!ConvertSpToDef(src, 1, packName, text, err))
        {
            err = path + ": " + err;
            return false;
        }
        if (outDestOverride && !packName.empty())
        {
            std::string low = packName;
            for (char& c : low)
                c = (char)tolower((unsigned char)c);
            *outDestOverride = low + ".def";
        }
        out.assign(text.begin(), text.end());
        return true;
    }
    if (ext == ".str")
    {
        const std::string src(in.begin(), in.end());
        std::string lang = "english";
        if (path.rfind("strings/", 0) == 0)
        {
            const size_t l0 = 8;
            const size_t l1 = path.find('/', l0);
            if (l1 != std::string::npos)
                lang = path.substr(l0, l1 - l0);
        }
        std::string text;
        if (!ConvertStrToDef(src, lang, text, err))
        {
            err = path + ": " + err;
            return false;
        }
        out.assign(text.begin(), text.end());
        return true;
    }
    if (ext == ".tga")
    {
        Image img;
        if (!DecodeTga(in.data(), in.size(), img, err))
        {
            err = path + ": " + err;
            return false;
        }
        DropOpaqueAlpha(img);
        out = EncodePng(img);
        return true;
    }
    if (ext == ".png")
    {
        if (!LooksLikePng(in.data(), in.size(), nullptr, nullptr))
        {
            err = path + ": not a PNG";
            return false;
        }
        out = in;
        return true;
    }
    if (ext == ".jpg" || ext == ".jpeg")
    {
        Image img;
        if (!DecodeJpeg(in.data(), in.size(), img, err))
        {
            err = path + ": " + err;
            return false;
        }
        out = EncodePng(img);
        return true;
    }
    err = path + ": no conversion for this kind";
    return false;
}

// Materials: every .shader file of a game, in the engine's order, the later
// definition of a name winning (see tools/migrate/material.h); each winner
// becomes <layer>/<name>.dfm in the layer its FILE lands in. A file both games
// ship with different content (PER-MATERIAL, owner 24.09) is decided per
// material: the same .dfm in both goes to shared, one game's only to its
// layer, a different one to each game's own. A shader file the owner has not
// decided (OPEN) is left out whole, and said so.
struct Out
{
    std::string dest;
    std::vector<uint8_t> bytes;
};

void CollectMaterials(const Game& jo, const Game& ja, const std::map<std::string, ManifestRow>& rows,
                      std::vector<Out>& outs, std::map<std::string, std::string>& claimed,
                      std::vector<std::string>& errors, std::map<std::string, int>& skippedOpen, DfmStats& stats)
{
    std::map<std::string, std::string> text; // dest -> the .dfm, to tell a true duplicate from a clash
    // For PER-MATERIAL files: each game's .dfm of every material, by path and
    // name, so that one game can ask what the other says.
    std::map<std::string, std::map<std::string, std::string>> perGame[2];
    for (const auto& kv : rows)
    {
        if (kv.second.action != "PER-MATERIAL")
            continue;
        for (int side = 0; side < 2; side++)
        {
            const Game& g = side ? ja : jo;
            const auto e = g.entries.find(kv.first);
            std::vector<uint8_t> bytes;
            std::vector<ShaderDef> defs;
            std::string err;
            DfmStats scratch;
            if (e == g.entries.end() || !ReadEntry(g, e->second, bytes, err) ||
                !ParseShaderFile(std::string(bytes.begin(), bytes.end()), defs, err))
                continue; // the main loop reports it
            for (const ShaderDef& d : defs)
                perGame[side][kv.first][d.name] = ToDfm(d, scratch);
        }
    }
    for (int side = 0; side < 2; side++)
    {
        const Game& g = side ? ja : jo;
        const Side me = side ? Side::Ja : Side::Jo;
        std::map<std::string, std::pair<std::string, std::string>> winners; // name -> (dest, dfm)
        for (const auto& kv : g.entries) // std::map: sorted, as FS_ListFiles sorts
        {
            const std::string& path = kv.first;
            if (Ext(path) != ".shader")
                continue;
            const bool bJo = jo.entries.count(path) != 0;
            const bool bJa = ja.entries.count(path) != 0;
            const auto r = rows.find(path);
            const ManifestRow* pRow = r == rows.end() ? nullptr : &r->second;
            if (pRow && pRow->action == "OPEN")
            {
                skippedOpen[path]++;
                continue;
            }
            std::vector<Placement> placed;
            std::string err;
            if (!Place(path, bJo, bJa, pRow, placed, err))
            {
                errors.push_back(err);
                continue;
            }
            std::string layer;
            for (const Placement& p : placed)
            {
                const std::string top = p.dest.substr(0, p.dest.find('/'));
                if (top == "shared" || p.from == me)
                    layer = top;
            }
            const bool bPerMaterial = pRow && pRow->action == "PER-MATERIAL";
            std::vector<uint8_t> bytes;
            std::vector<ShaderDef> defs;
            if (!ReadEntry(g, kv.second, bytes, err) ||
                !ParseShaderFile(std::string(bytes.begin(), bytes.end()), defs, err))
            {
                errors.push_back(path + ": " + err);
                continue;
            }
            for (const ShaderDef& d : defs)
            {
                // A material named like something that is not an asset (a
                // multiplayer HUD icon) goes with it.
                if (NotAnAsset(MaterialName(d.name)))
                    continue;
                const std::string file = DfmPath(d.name);
                if (file.empty())
                {
                    errors.push_back(path + ": material \"" + d.name + "\" is not a name a file can have");
                    continue;
                }
                const std::string dfm = ToDfm(d, stats);
                std::string where = layer;
                if (bPerMaterial)
                {
                    const auto& other = perGame[side ? 0 : 1][path];
                    const auto o = other.find(d.name);
                    if (o != other.end() && o->second == dfm)
                        where = "shared";
                }
                winners[d.name] = {where + "/" + file, dfm};
            }
        }
        for (const auto& w : winners)
        {
            const std::string& dest = w.second.first;
            const auto t = text.find(dest);
            if (t != text.end())
            {
                if (t->second != w.second.second)
                    errors.push_back(dest + ": the two games define material \"" + w.first + "\" differently");
                continue;
            }
            if (!claimed.emplace(dest, w.first).second)
            {
                errors.push_back(dest + ": a picture or another material lands here too");
                continue;
            }
            text[dest] = w.second.second;
            outs.push_back({dest, std::vector<uint8_t>(w.second.second.begin(), w.second.second.end())});
        }
    }
}

int Run(const Args& a)
{
    namespace fs = std::filesystem;
    if (a.manifest.empty() || a.to.empty() || a.only.empty())
    {
        fprintf(stderr, "df3migrate run: --manifest, --to and --only are required\n");
        return 1;
    }
    const std::set<std::string> only = SplitList(a.only);
    std::string text, err;
    std::map<std::string, ManifestRow> rows;
    if (!ReadFile(a.manifest, text) || !ParseManifest(text, rows, err))
    {
        fprintf(stderr, "df3migrate run: %s: %s\n", a.manifest.c_str(), err.empty() ? "cannot read" : err.c_str());
        return 1;
    }
    Game jo, ja;
    if (!OpenBoth(a, jo, ja))
        return 1;

    // Pass 1: every destination, before a byte is written, so that a
    // collision or a refused row stops the run with the tree untouched.
    struct Job
    {
        std::string path, dest;
        Side from;
    };
    std::vector<Job> jobs;
    std::map<std::string, std::string> claimed;
    std::vector<std::string> errors;
    const std::set<std::string> all = Union(jo, ja);
    for (const std::string& path : all)
    {
        if (!only.count(Ext(path)) || Ext(path) == ".shader")
            continue;
        const auto io = jo.entries.find(path);
        const auto ia = ja.entries.find(path);
        const bool bJo = io != jo.entries.end();
        const bool bJa = ia != ja.entries.end();
        const auto r = rows.find(path);
        const ManifestRow* pRow = r == rows.end() ? nullptr : &r->second;
        if (bJo && bJa && pRow)
        {
            std::vector<uint8_t> bytesJo, bytesJa;
            if (!ReadEntry(jo, io->second, bytesJo, err) || !ReadEntry(ja, ia->second, bytesJa, err) ||
                !RowMatches(*pRow, Sha1Hex(bytesJo.data(), bytesJo.size()), Sha1Hex(bytesJa.data(), bytesJa.size()),
                            err))
            {
                errors.push_back(err);
                continue;
            }
        }
        std::vector<Placement> placed;
        if (!Place(path, bJo, bJa, pRow, placed, err))
        {
            errors.push_back(err);
            continue;
        }
        for (const Placement& p : placed)
        {
            std::string dest;
            if (!DestFor(p.dest, all, dest, err))
            {
                errors.push_back(err);
                continue;
            }
            auto c = claimed.emplace(dest, path);
            if (!c.second)
            {
                errors.push_back(dest + ": both " + c.first->second + " and " + path + " land here");
                continue;
            }
            jobs.push_back({path, dest, p.from});
        }
    }

    std::vector<Out> materials;
    std::map<std::string, int> skippedOpen;
    DfmStats stats;
    if (only.count(".shader"))
        CollectMaterials(jo, ja, rows, materials, claimed, errors, skippedOpen, stats);

    if (!errors.empty())
    {
        printf("refused before writing anything: %zu\n", errors.size());
        for (size_t i = 0; i < errors.size() && i < 30; i++)
            printf("  %s\n", errors[i].c_str());
        CloseGame(jo);
        CloseGame(ja);
        return 1;
    }

    // Pass 2: convert and write.
    std::map<std::string, int> written, same, kept;
    std::vector<std::string> keptPaths;
    int failed = 0;
    auto put = [&](const std::string& dest, const std::vector<uint8_t>& out) {
        const fs::path full = fs::path(a.to) / dest;
        const std::string top = dest.substr(0, dest.find('/'));
        std::string have;
        if (ReadFile(full.string(), have))
        {
            if (have.size() == out.size() && !memcmp(have.data(), out.data(), out.size()))
            {
                same[top]++;
                return;
            }
            if (!a.bForce)
            {
                kept[top]++;
                keptPaths.push_back(dest);
                return;
            }
        }
        std::error_code ec;
        fs::create_directories(full.parent_path(), ec);
        if (ec || !WriteFile(full.string(), std::string(out.begin(), out.end())))
        {
            fprintf(stderr, "df3migrate run: cannot write %s\n", full.string().c_str());
            failed++;
            return;
        }
        written[top]++;
    };
    // Models: a material's picture is looked for as the game would find it
    // from where the model lands -- its own layer, then shared (a shared
    // model: shared, then ja, then jo) -- and named relative to the .glb, so
    // that the file opens with its pictures in Blender.
    std::map<std::string, int> modelKinds, waiting;
    std::vector<std::string> waitingWhy;
    std::set<std::string> noPicture;
    int triangles = 0, againstNormals = 0;
    double worstFit = 0;
    auto resolverFor = [&](const std::string& dest) -> ResolveMaterial {
        const std::string layer = dest.substr(0, dest.find('/'));
        const fs::path dir = fs::path(dest).parent_path();
        std::vector<std::string> order = {layer};
        if (layer == "shared")
            order.insert(order.end(), {"ja", "jo"});
        else
            order.push_back("shared");
        return [&a, &noPicture, dir, order](const std::string& shader) {
            ModelMaterial m;
            m.name = MaterialName(shader);
            for (const std::string& l : order)
                for (const char* pExt : {".png", ".jpg"})
                {
                    const fs::path rel = fs::path(l) / (m.name + pExt);
                    std::error_code ec;
                    if (fs::is_regular_file(fs::path(a.to) / rel, ec))
                    {
                        m.uri = rel.lexically_relative(dir).generic_string();
                        return m;
                    }
                }
            noPicture.insert(m.name);
            return m;
        };
    };
    // Skeletons, read once a game, and the first model of each (for the clips'
    // file to show a mesh on).
    std::map<std::string, Gla> glas[2];
    std::map<std::string, std::string> firstModel[2];
    bool bIndexed[2] = {false, false};
    int numClips = 0, assumedFps = 0;
    long keys = 0;
    int skinnedModels = 0, numVariants = 0, variantMisses = 0; // .skin as material variants (LOD 0 counted)
    long rofFrames = 0;
    int rofNotes = 0;
    double worstDecompose = 0;
    auto glaOf = [&](int side, const std::string& path, std::string& e) -> const Gla* {
        auto it = glas[side].find(path);
        if (it != glas[side].end())
            return &it->second;
        const Game& g = side ? ja : jo;
        const auto en = g.entries.find(path);
        if (en == g.entries.end())
        {
            e = path + " is not in this game";
            return nullptr;
        }
        std::vector<uint8_t> bytes;
        Gla gla;
        if (!ReadEntry(g, en->second, bytes, e) || !ReadGla(bytes.data(), bytes.size(), gla, e))
            return nullptr;
        return &(glas[side][path] = std::move(gla));
    };
    // The one humanoid of both games, from both games' _humanoid.gla, once:
    // in the retail rest pose, and in the T-pose the models are written in.
    Gla humanoid, humanoidT;
    double tposeDegrees = 0;
    bool bHumanoidBuilt = false;
    std::string humanoidErr;
    auto humanoidOf = [&](std::string& e) -> const Gla* {
        if (!bHumanoidBuilt)
        {
            bHumanoidBuilt = true;
            std::vector<const Gla*> sources;
            for (int side = 0; side < 2; side++)
            {
                const Gla* p = glaOf(side, "models/players/_humanoid/_humanoid.gla", humanoidErr);
                if (!p)
                    return (e = humanoidErr), nullptr;
                sources.push_back(p);
            }
            if (!BuildHumanoid(sources, humanoid, humanoidErr) ||
                !TPoseHumanoid(humanoid, humanoidT, tposeDegrees, humanoidErr))
                humanoidT.bones.clear();
        }
        if (humanoidT.bones.empty())
        {
            e = humanoidErr;
            return nullptr;
        }
        return &humanoidT;
    };
    auto firstModelOf = [&](int side, const std::string& stem) -> std::string {
        if (!bIndexed[side])
        {
            bIndexed[side] = true;
            const Game& g = side ? ja : jo;
            for (const auto& kv : g.entries) // sorted: the first by path
            {
                if (Ext(kv.first) != ".glm")
                    continue;
                std::vector<uint8_t> bytes;
                Glm glm;
                std::string e;
                if (!ReadEntry(g, kv.second, bytes, e) || !ReadGlm(bytes.data(), bytes.size(), glm, e))
                    continue; // its own job reports it
                std::string anim = glm.animName;
                for (char& ch : anim)
                    ch = ch == '\\' ? '/' : (char)tolower((unsigned char)ch);
                firstModel[side].emplace(anim, kv.first);
            }
        }
        const auto it = firstModel[side].find(stem);
        return it == firstModel[side].end() ? std::string() : it->second;
    };
    auto model = [&](const Job& j, const std::vector<uint8_t>& in) {
        const int side = j.from == Side::Jo ? 0 : 1;
        const Game& gm = side ? ja : jo;
        const std::string ext = Ext(j.path);
        const size_t slash = j.path.rfind('/');
        const std::string name = j.path.substr(slash == std::string::npos ? 0 : slash + 1,
                                               j.path.size() - ext.size() - (slash == std::string::npos ? 0 : slash + 1));
        const ResolveMaterial resolve = resolverFor(j.dest);
        const std::string game = (j.from == Side::Jo) ? "jo " : "ja ";
        ModelReport rep;
        std::vector<std::pair<std::string, std::vector<uint8_t>>> outs;
        if (ext == ".md3")
        {
            Md3 md3;
            std::vector<uint8_t> glb;
            if (!ReadMd3(in.data(), in.size(), md3, err))
            {
                fprintf(stderr, "df3migrate run: %s: %s\n", j.path.c_str(), err.c_str());
                failed++;
                return;
            }
            if (!Md3ToGlb(md3, name, resolve, glb, rep, err))
            {
                if (rep.kind == "md3 deforming")
                {
                    waiting[game + "md3 deforming (vertex animation; cloth is PHY-10)"]++;
                    waitingWhy.push_back(game + j.path + ": " + err);
                    return;
                }
                fprintf(stderr, "df3migrate run: %s: %s\n", j.path.c_str(), err.c_str());
                failed++;
                return;
            }
            outs.push_back({j.dest, std::move(glb)});
        }
        else if (ext == ".rof")
        {
            // A script's move of one thing (gltf.h): a clip of one node.
            Rof rof;
            std::vector<uint8_t> glb;
            if (!ReadRof(in.data(), in.size(), rof, err) || !RofToGlb(rof, name, j.path, glb, rep, err))
            {
                fprintf(stderr, "df3migrate run: %s: %s\n", j.path.c_str(), err.c_str());
                failed++;
                return;
            }
            rofFrames += (long)rof.frames.size();
            rofNotes += (int)rof.notes.size();
            rep.keys = 0; // node keys, not joint keys: reported on their own line
            outs.push_back({j.dest, std::move(glb)});
        }
        else if (ext == ".gla")
        {
            if (j.path.find("_humanoid") != std::string::npos)
            {
                // The humanoid's clips (gltf.h): one library shared by both
                // games - Academy's main clips, and Outcast's where Academy
                // has no clip of that name (the owner, 24.09) - and a file of
                // clips a level, named "<level>/<clip>".
                const std::string mainPath = "models/players/_humanoid/_humanoid.gla";
                const bool bMain = j.path == mainPath;
                if (bMain && side == 0)
                {
                    modelKinds[game + "gla humanoid: its clips go into the shared library"]++;
                    return;
                }
                const Gla* pHum = humanoidOf(err);
                std::vector<ForeignClips> sources;
                auto addSource = [&](int s, const std::string& path, const std::string& prefix,
                                     const std::set<std::string>* pSkip) -> bool {
                    const Gla* pSrc = glaOf(s, path, err);
                    if (!pSrc)
                        return false;
                    const Game& sg = s ? ja : jo;
                    std::vector<AnimCfgEntry> cfg;
                    const auto ce = sg.entries.find(path.substr(0, path.rfind('/') + 1) + "animation.cfg");
                    if (ce != sg.entries.end())
                    {
                        std::vector<uint8_t> text;
                        if (!ReadEntry(sg, ce->second, text, err) ||
                            !ParseAnimationCfg(std::string(text.begin(), text.end()), cfg, err))
                            return false;
                    }
                    std::vector<GlaClip> all;
                    if (!ClipsOf(*pSrc, cfg, name, all, err))
                        return false;
                    ForeignClips fc;
                    fc.gla = pSrc;
                    fc.prefix = prefix;
                    fc.glaPath = path;
                    fc.game = s ? "ja" : "jo";
                    fc.bind = &humanoid; // the retail rest, joint for joint the T-posed one
                    for (const GlaClip& c : all)
                        if (!pSkip || !pSkip->count(c.name))
                            fc.clips.push_back(c);
                    sources.push_back(fc);
                    return true;
                };
                std::string dest = j.dest;
                bool ok = pHum != nullptr;
                if (ok && bMain)
                {
                    ok = addSource(1, mainPath, "", nullptr);
                    std::set<std::string> academy;
                    if (ok)
                        for (const GlaClip& c : sources[0].clips)
                            academy.insert(c.name);
                    ok = ok && addSource(0, mainPath, "", &academy);
                    dest = "shared/models/players/_humanoid/_humanoid.anim.glb";
                    auto c = claimed.emplace(dest, j.path);
                    if (!c.second && c.first->second != j.path)
                    {
                        err = dest + ": both " + c.first->second + " and " + j.path + " land here";
                        ok = false;
                    }
                }
                else if (ok)
                {
                    const std::string dir = j.path.substr(0, j.path.rfind('/'));
                    std::string level = dir.substr(dir.rfind('/') + 1);
                    if (level.compare(0, 10, "_humanoid_") == 0)
                        level = level.substr(10);
                    ok = addSource(side, j.path, level + "/", nullptr);
                }
                // The mesh to show: the first Academy model on the humanoid,
                // in the T-pose like every humanoid model.
                const std::string glmPath = firstModelOf(1, "models/players/_humanoid/_humanoid");
                Glm shown, remapped;
                const Glm* pGlm = nullptr;
                if (ok && !glmPath.empty())
                {
                    std::vector<uint8_t> bytes;
                    const Gla* pOwn = glaOf(1, mainPath, err);
                    ok = pOwn && ReadEntry(ja, ja.entries.at(glmPath), bytes, err) &&
                         ReadGlm(bytes.data(), bytes.size(), shown, err) &&
                         RemapToHumanoid(shown, *pOwn, *pHum, remapped, err);
                    if (ok)
                    {
                        ReposeGlm(remapped, humanoid, *pHum);
                        pGlm = &remapped;
                    }
                }
                std::vector<uint8_t> glb;
                if (!ok || !GlmSkinnedToGlb(pGlm, 0, *pHum, name, resolverFor(dest), {}, glmPath, j.path, glb, rep,
                                            err, &sources))
                {
                    fprintf(stderr, "df3migrate run: %s: %s\n", j.path.c_str(), err.c_str());
                    failed++;
                    return;
                }
                rep.kind = bMain ? "gla humanoid: the shared library" : "gla humanoid: a level's clips";
                for (const ForeignClips& s : sources)
                {
                    numClips += (int)s.clips.size();
                    for (const GlaClip& cl : s.clips)
                        assumedFps += cl.bAssumedFps ? 1 : 0;
                }
                outs.push_back({dest, std::move(glb)});
                modelKinds[game + rep.kind]++;
                worstDecompose = std::max(worstDecompose, rep.worstDecompose);
                keys += rep.keys;
                for (const auto& o : outs)
                    put(o.first, o.second);
                return;
            }
            const Gla* pGla = glaOf(side, j.path, err);
            if (!pGla)
            {
                fprintf(stderr, "df3migrate run: %s: %s\n", j.path.c_str(), err.c_str());
                failed++;
                return;
            }
            // Its clips: animation.cfg beside it, or all its frames as one.
            std::vector<AnimCfgEntry> cfg;
            const auto c = gm.entries.find(j.path.substr(0, j.path.rfind('/') + 1) + "animation.cfg");
            if (c != gm.entries.end())
            {
                std::vector<uint8_t> text;
                if (!ReadEntry(gm, c->second, text, err) ||
                    !ParseAnimationCfg(std::string(text.begin(), text.end()), cfg, err))
                {
                    fprintf(stderr, "df3migrate run: %s: animation.cfg: %s\n", j.path.c_str(), err.c_str());
                    failed++;
                    return;
                }
            }
            std::vector<GlaClip> clips;
            if (!ClipsOf(*pGla, cfg, name, clips, err))
            {
                fprintf(stderr, "df3migrate run: %s: %s\n", j.path.c_str(), err.c_str());
                failed++;
                return;
            }
            // The mesh to show: the first model of this game on this skeleton.
            const std::string stem = j.path.substr(0, j.path.size() - 4);
            const std::string glmPath = firstModelOf(side, stem);
            Glm glm;
            const Glm* pGlm = nullptr;
            if (!glmPath.empty())
            {
                std::vector<uint8_t> bytes;
                if (!ReadEntry(gm, gm.entries.at(glmPath), bytes, err) || !ReadGlm(bytes.data(), bytes.size(), glm, err))
                {
                    fprintf(stderr, "df3migrate run: %s: its model %s: %s\n", j.path.c_str(), glmPath.c_str(),
                            err.c_str());
                    failed++;
                    return;
                }
                pGlm = &glm;
            }
            std::vector<uint8_t> glb;
            if (!GlmSkinnedToGlb(pGlm, 0, *pGla, name, resolve, clips, glmPath, j.path, glb, rep, err))
            {
                fprintf(stderr, "df3migrate run: %s: %s\n", j.path.c_str(), err.c_str());
                failed++;
                return;
            }
            rep.kind = pGlm ? "gla clips" : "gla clips, no model to show";
            numClips += (int)clips.size();
            for (const GlaClip& cl : clips)
                assumedFps += cl.bAssumedFps ? 1 : 0;
            outs.push_back({j.dest, std::move(glb)});
        }
        else
        {
            Glm glm;
            if (!ReadGlm(in.data(), in.size(), glm, err))
            {
                fprintf(stderr, "df3migrate run: %s: %s\n", j.path.c_str(), err.c_str());
                failed++;
                return;
            }
            const Gla* pGla = nullptr;
            std::string anim = glm.animName;
            for (char& ch : anim)
                ch = ch == '\\' ? '/' : (char)tolower((unsigned char)ch);
            bool bHumanoid = false;
            if (!IsDefaultSkeleton(glm))
            {
                pGla = glaOf(side, anim + ".gla", err);
                if (!pGla)
                {
                    fprintf(stderr, "df3migrate run: %s: its skeleton: %s\n", j.path.c_str(), err.c_str());
                    failed++;
                    return;
                }
                // On the humanoid: the one 75-bone skeleton of both games
                // (gltf.h), its bone references renamed to it.
                if (anim.find("_humanoid") != std::string::npos)
                {
                    const Gla* pHumanoid = humanoidOf(err);
                    Glm remapped;
                    if (!pHumanoid || !RemapToHumanoid(glm, *pGla, *pHumanoid, remapped, err))
                    {
                        fprintf(stderr, "df3migrate run: %s: the humanoid: %s\n", j.path.c_str(), err.c_str());
                        failed++;
                        return;
                    }
                    // Into the T-pose (gltf.h): the arms raised, the mesh
                    // skinned along.
                    ReposeGlm(remapped, humanoid, *pHumanoid);
                    glm = std::move(remapped);
                    pGla = pHumanoid;
                    bHumanoid = true;
                }
            }
            // The skins beside a model.glm (gltf.h, SkinVariant), its own
            // game's, each a material variant named for its file
            // (model_blue.skin -> "blue", head_a1.skin -> "head_a1").
            std::vector<SkinVariant> skins;
            const size_t slashAt = j.path.rfind('/');
            const std::string dir = j.path.substr(0, slashAt + 1);
            if (j.path.compare(dir.size(), std::string::npos, "model.glm") == 0)
            {
                std::set<std::string> taken;
                for (auto it = gm.entries.lower_bound(dir);
                     it != gm.entries.end() && it->first.compare(0, dir.size(), dir) == 0; ++it)
                {
                    const std::string& sp = it->first;
                    if (Ext(sp) != ".skin" || sp.find('/', dir.size()) != std::string::npos)
                        continue;
                    const std::string stem = sp.substr(dir.size(), sp.size() - dir.size() - 5);
                    std::string vname = stem.compare(0, 6, "model_") == 0 ? stem.substr(6) : stem;
                    if (!taken.insert(vname).second)
                        vname = stem;
                    std::vector<uint8_t> text;
                    SkinVariant v;
                    if (!ReadEntry(gm, it->second, text, err) ||
                        !ParseSkin(std::string(text.begin(), text.end()), vname, v, err))
                    {
                        fprintf(stderr, "df3migrate run: %s: %s\n", sp.c_str(), err.c_str());
                        failed++;
                        return;
                    }
                    skins.push_back(std::move(v));
                }
            }
            const std::vector<SkinVariant>* pSkins = skins.empty() ? nullptr : &skins;
            for (size_t lod = 0; lod < glm.lods.size(); lod++)
            {
                std::vector<uint8_t> glb;
                ModelReport r;
                const bool ok = pGla ? GlmSkinnedToGlb(&glm, lod, *pGla, name, resolve, {}, j.path, anim + ".gla",
                                                       glb, r, err, nullptr, pSkins)
                                     : GlmDefaultToGlb(glm, lod, name, resolve, glb, r, err, pSkins);
                if (ok && lod == 0 && pSkins)
                {
                    skinnedModels++;
                    numVariants += r.variants;
                    variantMisses += r.variantMisses;
                }
                rep.worstDecompose = std::max(rep.worstDecompose, r.worstDecompose);
                if (!ok)
                {
                    fprintf(stderr, "df3migrate run: %s LOD %zu: %s\n", j.path.c_str(), lod, err.c_str());
                    failed++;
                    return;
                }
                rep.kind = r.kind;
                rep.triangles += r.triangles;
                rep.againstNormals += r.againstNormals;
                std::string dest = j.dest;
                if (lod)
                {
                    dest = dest.substr(0, dest.size() - 4) + ".lod" + std::to_string(lod) + ".glb";
                    auto c = claimed.emplace(dest, j.path);
                    if (!c.second && c.first->second != j.path)
                    {
                        fprintf(stderr, "df3migrate run: %s: both %s and %s land here\n", dest.c_str(),
                                c.first->second.c_str(), j.path.c_str());
                        failed++;
                        return;
                    }
                }
                outs.push_back({dest, std::move(glb)});
            }
            if (bHumanoid)
                rep.kind = "glm humanoid";
        }
        modelKinds[game + rep.kind]++;
        triangles += rep.triangles;
        againstNormals += rep.againstNormals;
        worstFit = std::max(worstFit, rep.worstFit);
        worstDecompose = std::max(worstDecompose, rep.worstDecompose);
        keys += rep.keys;
        for (const auto& o : outs)
            put(o.first, o.second);
    };

    for (const Job& j : jobs)
    {
        const Game& g = (j.from == Side::Jo) ? jo : ja;
        const Entry& e = g.entries.at(j.path);
        std::vector<uint8_t> in, out;
        if (Ext(j.path) == ".md3" || Ext(j.path) == ".glm" || Ext(j.path) == ".gla" || Ext(j.path) == ".rof")
        {
            if (!ReadEntry(g, e, in, err))
            {
                fprintf(stderr, "df3migrate run: %s\n", err.c_str());
                failed++;
                continue;
            }
            model(j, in);
            continue;
        }
        std::string destOverride;
        if (!ReadEntry(g, e, in, err) || !Convert(j.path, in, out, err, &destOverride))
        {
            fprintf(stderr, "df3migrate run: %s\n", err.c_str());
            failed++;
            continue;
        }
        std::string finalDest = j.dest;
        if (!destOverride.empty())
        {
            const size_t slash = finalDest.rfind('/');
            if (slash != std::string::npos)
                finalDest = finalDest.substr(0, slash + 1) + destOverride;
        }
        put(finalDest, out);
    }
    for (const Out& m : materials)
        put(m.dest, m.bytes);

    PrintCounts("written:", written);
    PrintCounts("already there, the same bytes:", same);
    PrintCounts("already there, DIFFERENT -- kept, not overwritten (--force to overwrite):", kept);
    for (size_t i = 0; i < keptPaths.size() && i < 30; i++)
        printf("  %s\n", keptPaths[i].c_str());
    if (only.count(".shader"))
    {
        printf("materials: %zu\n", materials.size());
        PrintCounts("shader files left out, waiting on the owner (OPEN):", skippedOpen);
        PrintCounts("editor words dropped:", stats.dropped);
        PrintCounts("words the profile has no name for, kept as written:", stats.kept);
    }
    if (only.count(".rof"))
        printf("rof clips: %ld frames, %d notes\n", rofFrames, rofNotes);
    if (only.count(".md3") || only.count(".glm") || only.count(".gla") || only.count(".rof"))
    {
        printf("clips: %d (%d at an assumed rate), %ld joint keys; worst joint matrix written as TRS: %.3g\n",
               numClips, assumedFps, keys, worstDecompose);
        if (!humanoidT.bones.empty())
            printf("humanoid T-pose: the arms turned by up to %.2f degrees\n", tposeDegrees);
        PrintCounts("models written as glTF, by kind:", modelKinds);
        PrintCounts("models waiting for a later slice:", waiting);
        for (size_t i = 0; i < waitingWhy.size() && i < 30; i++)
            printf("  %s\n", waitingWhy[i].c_str());
        printf("triangles: %d, clockwise about their normals after reversing: %d\n", triangles, againstNormals);
        printf("rigid fit of the animated surfaces: worst %.3g units (tolerance %.3g)\n", worstFit, kRigidTolerance);
        printf("materials with no picture of their name (the .glb names them without one): %zu\n", noPicture.size());
        printf("skins as material variants: %d on %d models; lines naming a surface the model lacks: %d\n",
               numVariants, skinnedModels, variantMisses);
    }
    printf("failed: %d\n", failed);
    CloseGame(jo);
    CloseGame(ja);
    return failed ? 1 : 0;
}

// ---------------------------------------------------------------------------
// models: every .glm, .gla, .md3 and animation.cfg of both games through the
// readers, the way check_retail reads the retail data -- a count of what was
// read and every refusal by name. It writes nothing. Three things are checked
// beyond "it parsed":
//   a .glm's skeleton exists in its game and has the bones the .glm says;
//   GlaLocal agrees with the engine: composing the locals from the root gives
//     Final(c) * BasePose(c) as G2_TransformBone builds Final, on a sample of
//     frames of every .gla;
//   an animation.cfg's clips lie inside the frames of the .gla beside it.

int Models(const Args& a)
{
    Game jo, ja;
    if (!OpenBoth(a, jo, ja))
        return 1;
    std::map<std::string, int> read, refused;
    std::vector<std::string> why;
    double worstLocal = 0;
    std::string worstLocalWhere;

    for (int side = 0; side < 2; side++)
    {
        const Game& g = side ? ja : jo;
        const char* pGame = side ? "ja" : "jo";
        std::map<std::string, Gla> glas;
        std::string err;
        auto refuse = [&](const std::string& kind, const std::string& path, const std::string& e) {
            refused[std::string(pGame) + " " + kind]++;
            why.push_back(std::string(pGame) + " " + path + ": " + e);
        };
        for (const auto& kv : g.entries)
        {
            if (Ext(kv.first) != ".gla")
                continue;
            std::vector<uint8_t> bytes;
            Gla gla;
            if (!ReadEntry(g, kv.second, bytes, err) || !ReadGla(bytes.data(), bytes.size(), gla, err))
            {
                refuse(".gla", kv.first, err);
                continue;
            }
            // Locals against the engine's composition, on up to 64 frames.
            const size_t nb = gla.bones.size();
            const int step = gla.numFrames > 64 ? gla.numFrames / 64 : 1;
            for (int f = 0; f < gla.numFrames; f += step)
            {
                std::vector<std::array<float, 12>> fin(nb), viaLocal(nb);
                std::vector<int> order;
                std::vector<bool> done(nb, false);
                while (order.size() < nb)
                {
                    size_t before = order.size();
                    for (size_t i = 0; i < nb; i++)
                    {
                        const int p = gla.bones[i].parent;
                        if (!done[i] && (p < 0 || done[(size_t)p]))
                        {
                            done[i] = true;
                            order.push_back((int)i);
                        }
                    }
                    if (order.size() == before)
                        break; // a cycle; the reader would have caught a bad index, not a loop
                }
                for (int i : order)
                {
                    Mat34 anim, finalM, model, local, composed;
                    GlaAnim(gla, f, i, anim);
                    const int p = gla.bones[(size_t)i].parent;
                    if (p < 0)
                        memcpy(finalM, anim, sizeof(Mat34));
                    else
                        Mul34(*(const Mat34*)fin[(size_t)p].data(), anim, finalM);
                    memcpy(fin[(size_t)i].data(), finalM, sizeof(Mat34));
                    Mul34(finalM, gla.bones[(size_t)i].basePose, model);
                    GlaLocal(gla, f, i, local);
                    if (p < 0)
                        memcpy(composed, local, sizeof(Mat34));
                    else
                        Mul34(*(const Mat34*)viaLocal[(size_t)p].data(), local, composed);
                    memcpy(viaLocal[(size_t)i].data(), composed, sizeof(Mat34));
                    for (int r = 0; r < 3; r++)
                        for (int c = 0; c < 4; c++)
                        {
                            const double d = fabs((double)composed[r][c] - model[r][c]);
                            if (d > worstLocal)
                            {
                                worstLocal = d;
                                worstLocalWhere = std::string(pGame) + " " + kv.first + " frame " +
                                                  std::to_string(f) + " bone " + gla.bones[(size_t)i].name;
                            }
                        }
                }
            }
            read[std::string(pGame) + " .gla"]++;
            glas[kv.first.substr(0, kv.first.size() - 4)] = std::move(gla);
        }
        for (const auto& kv : g.entries)
        {
            const std::string ext = Ext(kv.first);
            std::vector<uint8_t> bytes;
            if (ext == ".glm")
            {
                Glm glm;
                if (!ReadEntry(g, kv.second, bytes, err) || !ReadGlm(bytes.data(), bytes.size(), glm, err))
                {
                    refuse(".glm", kv.first, err);
                    continue;
                }
                std::string anim = glm.animName;
                for (char& c : anim)
                    c = (char)tolower((unsigned char)c);
                if (anim != "*default")
                {
                    const auto s = glas.find(anim);
                    if (s == glas.end())
                    {
                        refuse(".glm", kv.first, "its skeleton " + anim + " is not in this game");
                        continue;
                    }
                    if ((int)s->second.bones.size() != glm.numBones)
                    {
                        refuse(".glm", kv.first, "says " + std::to_string(glm.numBones) + " bones, " + anim +
                                                     " has " + std::to_string(s->second.bones.size()));
                        continue;
                    }
                }
                read[std::string(pGame) + " .glm"]++;
            }
            else if (ext == ".md3")
            {
                Md3 md3;
                if (!ReadEntry(g, kv.second, bytes, err) || !ReadMd3(bytes.data(), bytes.size(), md3, err))
                {
                    refuse(".md3", kv.first, err);
                    continue;
                }
                read[std::string(pGame) + " .md3"]++;
            }
            else if (kv.first.size() >= 13 && kv.first.compare(kv.first.size() - 13, 13, "animation.cfg") == 0)
            {
                std::vector<AnimCfgEntry> clips;
                if (!ReadEntry(g, kv.second, bytes, err) ||
                    !ParseAnimationCfg(std::string(bytes.begin(), bytes.end()), clips, err))
                {
                    refuse("animation.cfg", kv.first, err);
                    continue;
                }
                const size_t lastSlash = kv.first.rfind('/');
                std::string gla;
                if (lastSlash != std::string::npos)
                {
                    const std::string dir = kv.first.substr(0, lastSlash);
                    const size_t prevSlash = dir.rfind('/');
                    if (prevSlash != std::string::npos)
                        gla = dir + dir.substr(prevSlash);
                    else if (!dir.empty())
                        gla = dir + "/" + dir;
                }
                const auto s = gla.empty() ? glas.end() : glas.find(gla);
                int outside = 0;
                if (s != glas.end())
                {
                    for (const AnimCfgEntry& c : clips)
                    {
                        if (c.first < 0 || c.count < 0 || c.first + c.count > s->second.numFrames)
                            outside++;
                    }
                }
                if (outside)
                {
                    refuse("animation.cfg", kv.first, std::to_string(outside) + " clip(s) outside the frames of " + gla);
                    continue;
                }
                read[std::string(pGame) + " animation.cfg" + (s == glas.end() ? " (no .gla beside it)" : "")]++;
            }
        }
    }
    PrintCounts("read:", read);
    PrintCounts("refused:", refused);
    for (size_t i = 0; i < why.size() && i < 60; i++)
        printf("  %s\n", why[i].c_str());
    printf("GlaLocal against the engine's composition: worst difference %.3g (%s)\n", worstLocal,
           worstLocalWhere.c_str());
    CloseGame(jo);
    CloseGame(ja);
    return why.empty() ? 0 : 1;
}

int BspCmd(int argc, char** argv)
{
    std::string bspFile, retailDir, mapName, outSrcDir, outDfw, outDfl;
    df3convert::CompileOptions copt;
    bool discardRetailLight = true;
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--bsp") && i + 1 < argc)
            bspFile = argv[++i];
        else if (!strcmp(argv[i], "--retail") && i + 1 < argc)
            retailDir = argv[++i];
        else if (!strcmp(argv[i], "--map") && i + 1 < argc)
            mapName = argv[++i];
        else if (!strcmp(argv[i], "--out-src") && i + 1 < argc)
            outSrcDir = argv[++i];
        else if (!strcmp(argv[i], "--out-dfw") && i + 1 < argc)
            outDfw = argv[++i];
        else if (!strcmp(argv[i], "--out-dfl") && i + 1 < argc)
            outDfl = argv[++i];
        else if (!strcmp(argv[i], "--lods") && i + 1 < argc)
        {
            copt.lodLevels = (uint32_t)strtoul(argv[++i], nullptr, 10);
            if (copt.lodLevels == 0)
                copt.lodLevels = 1;
        }
        else if (!strcmp(argv[i], "--keep-retail-light"))
        {
            discardRetailLight = false;
        }
        else
        {
            fprintf(stderr, "df3migrate bsp: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }

    if ((bspFile.empty() && (retailDir.empty() || mapName.empty())) || (outSrcDir.empty() && outDfw.empty()))
    {
        fprintf(stderr,
                "usage: df3migrate bsp (--bsp FILE | --retail BASE_DIR --map NAME) "
                "[--out-src DIR] [--out-dfw FILE] [--out-dfl FILE] [--lods N] [--keep-retail-light]\n");
        return 2;
    }

    std::vector<uint8_t> bspBytes;
    std::string retailShaderCorpus;
    std::string err;
    if (!bspFile.empty())
    {
        std::string raw;
        if (!ReadFile(bspFile, raw))
        {
            fprintf(stderr, "df3migrate bsp: cannot read '%s'\n", bspFile.c_str());
            return 1;
        }
        bspBytes.assign(raw.begin(), raw.end());
    }
    else
    {
        Game g;
        if (!OpenGame(retailDir, g, err))
        {
            fprintf(stderr, "df3migrate bsp: %s\n", err.c_str());
            return 1;
        }
        std::string key = "maps/" + mapName;
        if (key.size() < 4 || key.compare(key.size() - 4, 4, ".bsp") != 0)
            key += ".bsp";
        for (char& c : key)
            c = (char)tolower((unsigned char)c);
        auto it = g.entries.find(key);
        if (it == g.entries.end())
        {
            fprintf(stderr, "df3migrate bsp: '%s' not found in %s\n", key.c_str(), retailDir.c_str());
            CloseGame(g);
            return 1;
        }
        if (!ReadEntry(g, it->second, bspBytes, err))
        {
            fprintf(stderr, "df3migrate bsp: %s\n", err.c_str());
            CloseGame(g);
            return 1;
        }
        // SKY-09: collect retail shaders/*.shader so skyParms / q3map_sun populate SKY_ chunk.
        for (const auto& kv : g.entries)
        {
            if (kv.first.rfind("shaders/", 0) == 0 && kv.first.size() > 7 &&
                kv.first.compare(kv.first.size() - 7, 7, ".shader") == 0)
            {
                std::vector<uint8_t> sbytes;
                std::string serr;
                if (ReadEntry(g, kv.second, sbytes, serr) && !sbytes.empty())
                {
                    retailShaderCorpus.append(reinterpret_cast<const char*>(sbytes.data()), sbytes.size());
                    retailShaderCorpus.push_back('\n');
                }
            }
        }
        CloseGame(g);
    }

    df3convert::LevelSource src;
    dfl::LightFile light;
    BspExtractStats estats;
    if (!ExtractBspToLevelSource(bspBytes.data(), bspBytes.size(), src, &light, &estats, err, discardRetailLight))
    {
        fprintf(stderr, "df3migrate bsp: extract failed: %s\n", err.c_str());
        return 1;
    }
    // FMT-19: migrate Q3 lights & q3map_sun once into typed LevelSource::lights (LITS).
    std::vector<dfw::Light> sunLights;
    const bool noShaderSun = (src.entities.find("\"_noshadersun\"") != std::string::npos &&
                              src.entities.find("\"_noshadersun\" \"0\"") == std::string::npos);
    if (src.hasSky && !retailShaderCorpus.empty())
    {
        PopulateSkyFromShaderText(retailShaderCorpus, src.sky, &sunLights, noShaderSun);
    }
    for (auto& sl : sunLights)
        src.lights.push_back(std::move(sl));
    ExtractQ3LightsToLits(src.entities, src.hasSky, src.lights);

    uint64_t srcHash = 0;
    if (!outSrcDir.empty())
    {
        if (!df3convert::WriteLevelSourceDir(outSrcDir, src, err))
        {
            fprintf(stderr, "df3migrate bsp: write source failed: %s\n", err.c_str());
            return 1;
        }
        // Reload to compute exact canonical sourceHash from written files.
        df3convert::LevelSource reloaded;
        if (!df3convert::ReadLevelSourceDir(outSrcDir, reloaded, err, &srcHash))
        {
            fprintf(stderr, "df3migrate bsp: verify source failed: %s\n", err.c_str());
            return 1;
        }
        src = std::move(reloaded);
    }

    dfw::World world;
    df3convert::CompileStats cstats;
    if (!outDfw.empty() || !outDfl.empty())
    {
        if (!df3convert::CompileLevel(src, srcHash, copt, world, &cstats, err))
        {
            fprintf(stderr, "df3migrate bsp: compile failed: %s\n", err.c_str());
            return 1;
        }
        if (!outDfw.empty() && !dfw::WriteFile(outDfw, world, err))
        {
            fprintf(stderr, "df3migrate bsp: write .dfw failed: %s\n", err.c_str());
            return 1;
        }
        if (!outDfl.empty())
        {
            light.geometryHash = world.info.geometryHash;
            if (!dfl::WriteFile(outDfl, light, err))
            {
                fprintf(stderr, "df3migrate bsp: write .dfl failed: %s\n", err.c_str());
                return 1;
            }
        }
    }

    printf("df3migrate bsp: mats=%u models=%u meshes=%u patchesBaked=%u skippedNotex=%u brushes=%u fogs=%u lmaps=%u grid=%u\n",
           estats.materials, estats.models, estats.planarMeshes, estats.patches, estats.skippedNotex, estats.brushes,
           estats.fogs, estats.lightmapPages, estats.lightGridCells);
    if (!outDfw.empty())
    {
        printf("  compiled %s: clusters=%u verts=%u tris=%u colMeshes=%u hash=%016llx\n", outDfw.c_str(),
               cstats.outputClusters, cstats.outputVertices, cstats.outputTriangles, cstats.outputColMeshes,
               (unsigned long long)world.info.geometryHash);
    }
    return 0;
}

int EfxCmd(int argc, char** argv)
{
    std::string inPath, outPath;
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--in") && i + 1 < argc)
            inPath = argv[++i];
        else if (!strcmp(argv[i], "--out") && i + 1 < argc)
            outPath = argv[++i];
        else
        {
            fprintf(stderr, "df3migrate efx: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (inPath.empty() || outPath.empty())
    {
        fprintf(stderr, "usage: df3migrate efx --in <file_or_dir> --out <file_or_dir>\n");
        return 2;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    auto convertOne = [&](const fs::path& src, const fs::path& dst) -> bool {
        FILE* f = fopen(src.string().c_str(), "rb");
        if (!f)
        {
            fprintf(stderr, "df3migrate efx: cannot open %s\n", src.string().c_str());
            return false;
        }
        fseek(f, 0, SEEK_END);
        const long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        std::string srcText;
        if (sz > 0)
        {
            srcText.resize(static_cast<size_t>(sz));
            if (fread(srcText.data(), 1, static_cast<size_t>(sz), f) != static_cast<size_t>(sz))
            {
                fclose(f);
                return false;
            }
        }
        fclose(f);

        std::string dfText, err;
        if (!ConvertEfxToDfscript(srcText, src.filename().string(), dfText, err))
        {
            fprintf(stderr, "df3migrate efx: %s: %s\n", src.string().c_str(), err.c_str());
            return false;
        }
        if (dst.has_parent_path())
            fs::create_directories(dst.parent_path(), ec);
        if (!WriteFile(dst.string(), dfText))
        {
            fprintf(stderr, "df3migrate efx: write failed %s\n", dst.string().c_str());
            return false;
        }
        return true;
    };

    const fs::path inFs(inPath);
    const fs::path outFs(outPath);
    if (fs::is_regular_file(inFs, ec))
    {
        return convertOne(inFs, outFs) ? 0 : 1;
    }
    if (!fs::is_directory(inFs, ec))
    {
        fprintf(stderr, "df3migrate efx: input not found: %s\n", inPath.c_str());
        return 1;
    }

    int converted = 0, failed = 0;
    for (const auto& entry : fs::recursive_directory_iterator(inFs, ec))
    {
        if (!entry.is_regular_file())
            continue;
        std::string ext = entry.path().extension().string();
        for (char& ch : ext)
            ch = static_cast<char>(tolower(static_cast<unsigned char>(ch)));
        if (ext != ".efx")
            continue;
        fs::path rel = fs::relative(entry.path(), inFs, ec);
        fs::path dst = outFs / rel;
        dst.replace_extension(".dfscript");
        if (convertOne(entry.path(), dst))
            ++converted;
        else
            ++failed;
    }
    printf("df3migrate efx: converted=%d failed=%d\n", converted, failed);
    return failed ? 1 : 0;
}

int TikiFxCmd(int argc, char** argv)
{
    std::string inDir, outDir;
    bool dryRun = false;
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--in") && i + 1 < argc)
            inDir = argv[++i];
        else if (!strcmp(argv[i], "--out") && i + 1 < argc)
            outDir = argv[++i];
        else if (!strcmp(argv[i], "--dry-run"))
            dryRun = true;
        else
        {
            fprintf(stderr, "df3migrate tiki-fx: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (inDir.empty())
    {
        fprintf(stderr, "usage: df3migrate tiki-fx --in <data_game_dir> [--out <effect_dir>] [--dry-run]\n");
        return 2;
    }

    TikiFxConvertStats stats;
    std::string err;
    const bool ok = ConvertDataDirectoryToDffx(inDir, outDir, dryRun, stats, err);
    printf("df3migrate tiki-fx done: models=%u(fx=%u) dfm=%u dffx=%u(aliases=%u) prims=%u fail=%u\n",
           stats.modelFilesScanned, stats.modelFilesWithFx, stats.dfmFilesScanned,
           stats.dffxWritten, stats.dffxAliasesWritten, stats.primitivesEmitted, stats.validateFailed);
    if (!ok)
    {
        fprintf(stderr, "df3migrate tiki-fx: %s\n", err.c_str());
        return 1;
    }
    return 0;
}

int Ef2MapCmd(int argc, char** argv)
{
    std::string retailDir, mapName, outData, outSrcDir, demoModel;
    df3convert::CompileOptions copt;
    copt.lodLevels = 1;
    bool keepRetailLight = true;

    const bool isEf1Mode = (argc > 1 && !strcmp(argv[1], "ef1-map"));
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--retail") && i + 1 < argc)
            retailDir = argv[++i];
        else if (!strcmp(argv[i], "--map") && i + 1 < argc)
            mapName = argv[++i];
        else if (!strcmp(argv[i], "--out-data") && i + 1 < argc)
            outData = argv[++i];
        else if (!strcmp(argv[i], "--out-src") && i + 1 < argc)
            outSrcDir = argv[++i];
        else if (!strcmp(argv[i], "--demo-model") && i + 1 < argc)
            demoModel = argv[++i];
        else if (!strcmp(argv[i], "--discard-retail-light"))
            keepRetailLight = false;
        else
        {
            fprintf(stderr, "df3migrate %s: unknown argument '%s'\n", argv[1], argv[i]);
            return 2;
        }
    }

    if (retailDir.empty() || mapName.empty() || outData.empty())
    {
        fprintf(stderr,
                "usage: df3migrate ef2-map --retail EF2_BASE_DIR --map NAME --out-data DATA_EF2_DIR [--out-src DIR]\n");
        return 2;
    }

    Game g;
    std::string err;
    if (!OpenGame(retailDir, g, err))
    {
        fprintf(stderr, "df3migrate ef2-map: %s\n", err.c_str());
        return 1;
    }

    std::string bspKey = "maps/" + mapName;
    if (bspKey.size() < 4 || bspKey.compare(bspKey.size() - 4, 4, ".bsp") != 0)
        bspKey += ".bsp";
    for (char& c : bspKey)
        c = (char)tolower((unsigned char)c);

    auto bspIt = g.entries.find(bspKey);
    if (bspIt == g.entries.end())
    {
        fprintf(stderr, "df3migrate ef2-map: '%s' not found in %s\n", bspKey.c_str(), retailDir.c_str());
        CloseGame(g);
        return 1;
    }

    std::vector<uint8_t> bspBytes;
    if (!ReadEntry(g, bspIt->second, bspBytes, err))
    {
        fprintf(stderr, "df3migrate ef2-map: %s\n", err.c_str());
        CloseGame(g);
        return 1;
    }

    // Load and parse all EF2 shaders/*.shader files.
    std::string retailShaderCorpus;
    std::map<std::string, ShaderDef> shaderByName;
    int shaderFilesParsed = 0;
    int shaderFilesFailed = 0;
    for (const auto& kv : g.entries)
    {
        const bool inShaderDir =
            (kv.first.rfind("shaders/", 0) == 0 || kv.first.rfind("scripts/", 0) == 0);
        if (inShaderDir && kv.first.size() > 7 &&
            kv.first.compare(kv.first.size() - 7, 7, ".shader") == 0)
        {
            std::vector<uint8_t> sbytes;
            std::string serr;
            if (ReadEntry(g, kv.second, sbytes, serr) && !sbytes.empty())
            {
                std::string text(reinterpret_cast<const char*>(sbytes.data()), sbytes.size());
                retailShaderCorpus.append(text);
                retailShaderCorpus.push_back('\n');
                std::vector<ShaderDef> defs;
                if (ParseShaderFile(text, defs, serr))
                {
                    ++shaderFilesParsed;
                    for (auto& d : defs)
                    {
                        std::string canon = dfw::CanonicalizePath(d.name);
                        shaderByName[d.name] = d;
                        shaderByName[canon] = std::move(d);
                    }
                }
                else
                {
                    ++shaderFilesFailed;
                }
            }
        }
    }

    df3convert::LevelSource src;
    dfl::LightFile light;
    BspExtractStats estats;
    if (!ExtractBspToLevelSource(bspBytes.data(), bspBytes.size(), src, &light, &estats, err, !keepRetailLight))
    {
        fprintf(stderr, "df3migrate %s: extract failed: %s\n", argv[1], err.c_str());
        CloseGame(g);
        return 1;
    }

    // Extract Q3/EF1 lights BEFORE EF1 entity stripping removes compile-time lights.
    std::vector<dfw::Light> sunLights;
    if (src.hasSky && !retailShaderCorpus.empty())
        PopulateSkyFromShaderText(retailShaderCorpus, src.sky, &sunLights, false);
    for (auto& sl : sunLights)
        src.lights.push_back(std::move(sl));
    ExtractQ3LightsToLits(src.entities, src.hasSky, src.lights);

    Ef1EntityMapResult ef1MapRes;
    if (isEf1Mode)
    {
        ef1MapRes = MapEf1EntitiesToEf2(src.entities, mapName);
        src.entities = ef1MapRes.mappedEntities;
    }

    if (!demoModel.empty())
    {
        src.entities += "\n{\n\"classname\" \"misc_model_ghoul\"\n\"model\" \"" + demoModel +
                        "\"\n\"origin\" \"104 -455 376\"\n\"angles\" \"0 90 0\"\n}\n";
        src.entities += "\n{\n\"classname\" \"misc_model_ghoul\"\n\"model\" \"model/char/hazardteam_munro-voyager.dfo\""
                        "\n\"origin\" \"152 -455 376\"\n\"angles\" \"0 90 0\"\n}\n";
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    auto writeBytesTo = [&](const fs::path& dst, const void* data, size_t n) -> bool {
        if (dst.has_parent_path())
            fs::create_directories(dst.parent_path(), ec);
        FILE* f = fopen(dst.string().c_str(), "wb");
        if (!f)
            return false;
        const bool ok = (n == 0) || (fwrite(data, 1, n, f) == n);
        return fclose(f) == 0 && ok;
    };

    auto stripImageExt = [](std::string s) {
        for (char& c : s)
            c = (c == '\\') ? '/' : (char)tolower((unsigned char)c);
        while (s.size() >= 2 && s[0] == '.' && s[1] == '/')
            s.erase(0, 2);
        while (!s.empty() && s[0] == '/')
            s.erase(0, 1);
        const size_t slash = s.rfind('/');
        const size_t dot = s.rfind('.');
        if (dot != std::string::npos && (slash == std::string::npos || dot > slash))
        {
            const std::string ext = s.substr(dot);
            if (ext == ".dds" || ext == ".tga" || ext == ".jpg" || ext == ".jpeg" || ext == ".png")
                s.resize(dot);
        }
        return s;
    };

    // Export .dfm materials and gather all referenced texture stems.
    std::set<std::string> wantedTextures;
    std::set<std::string> writtenDfm;
    DfmStats dfmStats;
    int dfmCount = 0;

    auto processMaterial = [&](const std::string& rawName) {
        if (rawName.empty())
            return;
        const std::string matCanon = dfw::CanonicalizePath(stripImageExt(rawName));
        wantedTextures.insert(matCanon);
        auto it = shaderByName.find(matCanon);
        if (it == shaderByName.end())
        {
            std::string plural = matCanon;
            if (plural.rfind("texture/", 0) == 0)
                plural = "textures/" + plural.substr(8);
            it = shaderByName.find(plural);
        }
        if (it != shaderByName.end())
        {
            const ShaderDef& def = it->second;
            const std::string dfmRel = SingularDataPath(DfmPath(def.name));
            if (!dfmRel.empty() && writtenDfm.insert(dfmRel).second)
            {
                const std::string dfmText = ToDfm(def, dfmStats);
                if (writeBytesTo(fs::path(outData) / dfmRel, dfmText.data(), dfmText.size()))
                    ++dfmCount;
            }
            for (const auto& line : def.lines)
            {
                if (line.depth != 2 || line.tokens.size() < 2)
                    continue;
                std::string kw = line.tokens[0];
                for (char& c : kw)
                    c = (char)tolower((unsigned char)c);
                if ((kw == "map" || kw == "clampmap") && !line.tokens[1].empty() && line.tokens[1][0] != '$')
                {
                    wantedTextures.insert(dfw::CanonicalizePath(stripImageExt(line.tokens[1])));
                }
                else if (kw == "animmap" || kw == "oneshotanimmap" || kw == "clampanimmap")
                {
                    for (size_t ti = 2; ti < line.tokens.size(); ++ti)
                    {
                        if (!line.tokens[ti].empty() && line.tokens[ti][0] != '$')
                            wantedTextures.insert(dfw::CanonicalizePath(stripImageExt(line.tokens[ti])));
                    }
                }
            }
        }
    };

    for (const auto& m : src.materials)
        processMaterial(m.name);
    for (const auto& f : src.fogs)
        processMaterial(f.material);
    if (src.hasSky)
        processMaterial(src.sky.skyMaterial);

    // Decode referenced textures (.dds / .tga / .jpg / .png) -> .png under outData.
    int texWritten = 0;
    int texMissing = 0;
    int texFailed = 0;
    const char* const kImgExts[] = { ".dds", ".tga", ".jpg", ".jpeg", ".png" };

    for (const auto& stem : wantedTextures)
    {
        if (stem.empty() || stem[0] == '$' || stem.rfind("texture/common/", 0) == 0)
            continue;
        std::vector<std::string> candidates;
        candidates.push_back(stem);
        if (stem.rfind("texture/", 0) == 0)
            candidates.push_back("textures/" + stem.substr(8));
        else if (stem.rfind("model/", 0) == 0)
            candidates.push_back("models/" + stem.substr(6));
        else if (stem.rfind("sprite/", 0) == 0)
            candidates.push_back("sprites/" + stem.substr(7));

        const Entry* foundEntry = nullptr;
        std::string foundExt;
        for (const auto& cand : candidates)
        {
            for (const char* ext : kImgExts)
            {
                auto it = g.entries.find(cand + ext);
                if (it != g.entries.end())
                {
                    foundEntry = &it->second;
                    foundExt = ext;
                    break;
                }
            }
            if (foundEntry)
                break;
        }
        if (!foundEntry)
        {
            ++texMissing;
            continue;
        }

        std::vector<uint8_t> raw;
        std::string rerr;
        if (!ReadEntry(g, *foundEntry, raw, rerr))
        {
            ++texFailed;
            continue;
        }

        std::vector<uint8_t> pngOut;
        if (foundExt == ".png")
        {
            pngOut = std::move(raw);
        }
        else
        {
            Image img;
            bool ok = false;
            if (foundExt == ".dds")
                ok = DecodeDds(raw.data(), raw.size(), img, rerr);
            else if (foundExt == ".tga")
                ok = DecodeTga(raw.data(), raw.size(), img, rerr);
            else
                ok = DecodeJpeg(raw.data(), raw.size(), img, rerr);
            if (!ok)
            {
                fprintf(stderr, "  warn: decode %s%s failed: %s\n", stem.c_str(), foundExt.c_str(), rerr.c_str());
                ++texFailed;
                continue;
            }
            DropOpaqueAlpha(img);
            pngOut = EncodePng(img);
        }

        const fs::path dstPath = fs::path(outData) / (SingularDataPath(stem) + ".png");
        if (writeBytesTo(dstPath, pngOut.data(), pngOut.size()))
            ++texWritten;
        else
            ++texFailed;
    }

    CloseGame(g);

    uint64_t srcHash = 0;
    if (!outSrcDir.empty())
    {
        if (!df3convert::WriteLevelSourceDir(outSrcDir, src, err))
        {
            fprintf(stderr, "df3migrate ef2-map: write source failed: %s\n", err.c_str());
            return 1;
        }
        df3convert::LevelSource reloaded;
        if (!df3convert::ReadLevelSourceDir(outSrcDir, reloaded, err, &srcHash))
        {
            fprintf(stderr, "df3migrate ef2-map: reload source failed: %s\n", err.c_str());
            return 1;
        }
        src = std::move(reloaded);
    }

    dfw::World world;
    df3convert::CompileStats cstats;
    if (!df3convert::CompileLevel(src, srcHash, copt, world, &cstats, err))
    {
        fprintf(stderr, "df3migrate ef2-map: compile failed: %s\n", err.c_str());
        return 1;
    }

    if (isEf1Mode)
    {
        // Emit per-map Morpheus wrapper script maps/<mapName>.scr referencing transpiled EF1 threads.
        std::string scr = "// Auto-generated EF1 Morpheus entry script for " + mapName + "\n";
        std::set<std::string> includedThreads;
        std::vector<std::string> includeLines;
        for (const auto& s : ef1MapRes.referencedScripts)
        {
            std::string rel = s;
            for (char& c : rel) c = (c == '\\') ? '/' : (char)tolower((unsigned char)c);
            if (rel.rfind("real_scripts/", 0) == 0) rel.erase(0, 13);
            if (rel.size() > 4 && rel.compare(rel.size() - 4, 4, ".ibi") == 0) rel.resize(rel.size() - 4);
            const fs::path targetScr = fs::path(outData) / "maps" / "ef1_scripts" / (rel + ".scr");
            const std::string fn = Ef1ScriptThreadName(rel);
            if (fs::is_regular_file(targetScr, ec) && includedThreads.insert(fn).second)
                includeLines.push_back("maps/ef1_scripts/" + rel + ".scr");
        }
        scr += "void main();\n";
        for (const auto& fn : includedThreads)
            scr += "void " + fn + "();\n";
        for (const auto& inc : includeLines)
            scr += "#include \"" + inc + "\"\n";
        scr += "\nvoid main()\n{\n";
        scr += "\twaitForPlayer();\n";
        if (!ef1MapRes.worldSpawnScript.empty())
        {
            const std::string fn = Ef1ScriptThreadName(ef1MapRes.worldSpawnScript);
            if (includedThreads.count(fn))
                scr += "\tthread " + fn + "();\n";
        }
        scr += "}\n";
        writeBytesTo(fs::path(outData) / "maps" / (mapName + ".scr"), scr.data(), scr.size());

        // Emit music/<ef1_map>.mus soundtrack wrapper when worldspawn specifies music.
        if (!ef1MapRes.worldMusic.empty())
        {
            std::string mclean = mapName;
            for (char& c : mclean)
                c = (isalnum((unsigned char)c) || c == '_') ? (char)tolower((unsigned char)c) : '_';
            std::string mtrack = ef1MapRes.worldMusic;
            for (char& c : mtrack) c = (c == '\\') ? '/' : (char)tolower((unsigned char)c);
            std::string dirPart, filePart = mtrack;
            if (const size_t sl = mtrack.rfind('/'); sl != std::string::npos)
            {
                dirPart = mtrack.substr(0, sl);
                filePart = mtrack.substr(sl + 1);
            }
            std::string mus = "path " + dirPart + "\nnormal " + filePart + "\naction " + filePart +
                              "\nsuspense " + filePart + "\n!normal loop\n!normal volume .7\n";
            writeBytesTo(fs::path(outData) / "music" / ("ef1_" + mclean + ".mus"), mus.data(), mus.size());
        }
    }

    const fs::path dfwPath = fs::path(outData) / "level" / (mapName + ".dfw");
    fs::create_directories(dfwPath.parent_path(), ec);
    if (!dfw::WriteFile(dfwPath.string(), world, err))
    {
        fprintf(stderr, "df3migrate ef2-map: write .dfw failed: %s\n", err.c_str());
        return 1;
    }

    if (keepRetailLight && !light.pages.empty())
    {
        const fs::path dflPath = fs::path(outData) / "light" / (mapName + ".dfl");
        fs::create_directories(dflPath.parent_path(), ec);
        light.geometryHash = world.info.geometryHash;
        if (!dfl::WriteFile(dflPath.string(), light, err))
        {
            fprintf(stderr, "df3migrate ef2-map: write .dfl failed: %s\n", err.c_str());
            return 1;
        }
    }

    // Build Recast/Detour navmesh (.dfnav) directly from compiled .dfw collision geometry.
    df3convert::NavBuildStats navStats;
    {
        dtNavMesh navMesh;
        df3convert::NavBuildOptions nopt;
        std::string navErr;
        if (df3convert::BuildNavMeshFromWorld(world, nopt, navMesh, &navStats, navErr))
        {
            const fs::path dfnavPath = fs::path(outData) / "level" / (mapName + ".dfnav");
            fs::create_directories(dfnavPath.parent_path(), ec);
            if (!dfnav::WriteFile(dfnavPath.string(), navMesh, navErr))
                fprintf(stderr, "df3migrate ef2-map: warn: write .dfnav failed: %s\n", navErr.c_str());
        }
        else
        {
            fprintf(stderr, "df3migrate ef2-map: warn: navmesh build skipped: %s\n", navErr.c_str());
        }
    }

    // Write minimal game.dfscript only when absent so batch runs never overwrite default_map.
    const fs::path manifestPath = fs::path(outData) / "game.dfscript";
    if (!fs::exists(manifestPath, ec))
    {
        const std::string gameManifest =
            "@version 1\n"
            "@kind data\n\n"
            "game {\n" +
            std::string(isEf1Mode ? "\tid: 0\n\tdir: ef1\n\ttitle: Season 1: USS Voyager\n"
                                  : "\tid: 1\n\tdir: ef2\n\ttitle: Season 2: USS Enterprise-E\n") +
            "\tdifficulty: easy, normal, hard\n"
            "\tdefault_map: " +
            std::string(isEf1Mode ? "borg1" : "m1l1a-borg_sphere") +
            "\n\tdefault_name: Munro\n"
            "\tcustom_character: no\n"
            "}\n";
        writeBytesTo(manifestPath, gameManifest.data(), gameManifest.size());
    }

    printf("df3migrate ef2-map '%s' done:\n"
           "  bsp: mats=%u models=%u meshes=%u patches=%u brushes=%u lmaps=%u\n"
           "  dfw: clusters=%u verts=%u tris=%u colMeshes=%u hash=%016llx\n"
           "  dfnav: tiles=%u polys=%u verts=%u\n"
           "  assets: shaderFiles=%d(fail=%d) dfm=%d textures=%d(missing=%d,fail=%d)\n",
           mapName.c_str(), estats.materials, estats.models, estats.planarMeshes, estats.patches, estats.brushes,
           estats.lightmapPages, cstats.outputClusters, cstats.outputVertices, cstats.outputTriangles,
           cstats.outputColMeshes, (unsigned long long)world.info.geometryHash, navStats.builtTiles, navStats.totalPolys,
           navStats.totalVerts, shaderFilesParsed, shaderFilesFailed, dfmCount, texWritten, texMissing, texFailed);
    return 0;
}

int Ef2ModelCmd(int argc, char** argv)
{
    std::string retailDir, tikPath, outData;
    Ef2ModelConvertOptions opt;
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--retail") && i + 1 < argc)
            retailDir = argv[++i];
        else if (!strcmp(argv[i], "--tik") && i + 1 < argc)
            tikPath = argv[++i];
        else if (!strcmp(argv[i], "--out-data") && i + 1 < argc)
            outData = argv[++i];
        else if (!strcmp(argv[i], "--clips") && i + 1 < argc)
            opt.maxClips = (int)strtol(argv[++i], nullptr, 10);
        else
        {
            fprintf(stderr, "df3migrate ef2-model: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (retailDir.empty() || tikPath.empty() || outData.empty())
    {
        fprintf(stderr, "usage: df3migrate ef2-model --retail EF2_BASE_DIR --tik MODEL.TIK --out-data DATA_EF2_DIR [--clips N]\n");
        return 2;
    }
    Game g;
    std::string err;
    if (!OpenGame(retailDir, g, err))
    {
        fprintf(stderr, "df3migrate ef2-model: %s\n", err.c_str());
        return 1;
    }
    Ef2ModelConvertStats st;
    const bool ok = ConvertEf2TikModel(g, tikPath, outData, opt, st, err);
    CloseGame(g);
    if (!ok)
    {
        fprintf(stderr, "df3migrate ef2-model: %s\n", err.c_str());
        return 1;
    }
    printf("df3migrate ef2-model '%s' done:\n"
           "  dfo: %s (script: %s)\n"
           "  kind: %s bones=%u tags=%u surfs=%u(replaced=%u,hidden=%u) verts=%u tris=%u morphs=%u exprs=%u maxBindDiff=%.3f\n"
           "  assets: clips=%u dfm=%u textures=%u(missing=%u)\n",
           tikPath.c_str(), st.outModelPath.c_str(), st.outScriptPath.c_str(), st.isTan ? "TAN" : "SKB", st.bones,
           st.tags, st.surfaces, st.replacedSurfaces, st.hiddenSurfaces, st.vertices, st.triangles, st.morphTargets,
           st.expressions, st.maxBindDiscrepancy, st.clipsWritten, st.dfmWritten, st.texturesWritten,
           st.texturesMissing);
    return 0;
}

int Ef2ModelsCmd(int argc, char** argv)
{
    std::string retailDir, outData;
    Ef2BatchModelsOptions opt;
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--retail") && i + 1 < argc)
            retailDir = argv[++i];
        else if (!strcmp(argv[i], "--out-data") && i + 1 < argc)
            outData = argv[++i];
        else if (!strcmp(argv[i], "--max") && i + 1 < argc)
            opt.maxModels = (int)strtol(argv[++i], nullptr, 10);
        else if (!strcmp(argv[i], "--clips") && i + 1 < argc)
            opt.maxClips = (int)strtol(argv[++i], nullptr, 10);
        else if (!strcmp(argv[i], "--prefix") && i + 1 < argc)
            opt.prefix = argv[++i];
        else if (!strcmp(argv[i], "--skip-textures"))
            opt.skipTextures = true;
        else if (!strcmp(argv[i], "--no-validate"))
            opt.validate = false;
        else if (!strcmp(argv[i], "--no-standalone-tan"))
            opt.convertStandaloneTan = false;
        else
        {
            fprintf(stderr, "df3migrate ef2-models: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (retailDir.empty() || outData.empty())
    {
        fprintf(stderr, "usage: df3migrate ef2-models --retail EF2_BASE_DIR --out-data DATA_EF2_DIR [--max N] [--clips N] [--prefix STR] [--skip-textures] [--no-validate]\n");
        return 2;
    }
    Game g;
    std::string err;
    if (!OpenGame(retailDir, g, err))
    {
        fprintf(stderr, "df3migrate ef2-models: %s\n", err.c_str());
        return 1;
    }
    Ef2BatchModelsStats st;
    ConvertEf2AllModels(g, outData, opt, st, err);
    CloseGame(g);

    printf("df3migrate ef2-models done:\n"
           "  tik: total=%u skbOk=%u tanOk=%u skippedInclude=%u skippedNull=%u missingSource=%u failed=%u\n"
           "  standalone_tan: total=%u ok=%u failed=%u\n"
           "  clips: written=%u validated=%u failed=%u\n"
           "  validate: dfoOk=%u dfoFail=%u dfscriptFail=%u\n"
           "  assets: dfm=%u textures=%u(missing=%u) morphs=%u exprs=%u\n"
           "  worstBindDiff=%.3f (%s)\n",
           st.tikTotal, st.tikSkbOk, st.tikTanOk, st.tikSkippedInclude, st.tikSkippedNull, st.tikMissingSource,
           st.tikFailed, st.standaloneTanTotal, st.standaloneTanOk, st.standaloneTanFailed,
           st.clipsWritten, st.clipsValidated, st.clipsFailed,
           st.dfoValidated, st.dfoValidateFailed, st.dfscriptValidateFailed,
           st.dfmWritten, st.texturesWritten, st.texturesMissing,
           st.totalMorphTargets, st.totalExpressions,
           st.maxBindDiscrepancy, st.worstBindModel.c_str());
    if (!st.failureReasons.empty())
    {
        printf("  failure reasons:\n");
        for (const auto& kv : st.failureReasons)
            printf("    %4u  %s\n", kv.second, kv.first.c_str());
    }
    if (!st.sampleFailures.empty())
    {
        printf("  sample missing/failures (up to %zu):\n", st.sampleFailures.size());
        for (const auto& s : st.sampleFailures)
            printf("    %s\n", s.c_str());
    }
    if (!st.sampleMissingClips.empty())
    {
        printf("  sample failed clips (up to %zu):\n", st.sampleMissingClips.size());
        for (const auto& s : st.sampleMissingClips)
            printf("    %s\n", s.c_str());
    }
    return 0;
}

int Ef2ShadersCmd(int argc, char** argv)
{
    std::string retailDir, outData;
    bool writeFiles = true;
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--retail") && i + 1 < argc)
            retailDir = argv[++i];
        else if (!strcmp(argv[i], "--out-data") && i + 1 < argc)
            outData = argv[++i];
        else if (!strcmp(argv[i], "--dry-run"))
            writeFiles = false;
        else
        {
            fprintf(stderr, "df3migrate ef2-shaders: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (retailDir.empty() || (writeFiles && outData.empty()))
    {
        fprintf(stderr, "usage: df3migrate ef2-shaders --retail EF2_BASE_DIR [--out-data DATA_EF2_DIR] [--dry-run]\n");
        return 2;
    }
    Game g;
    std::string err;
    if (!OpenGame(retailDir, g, err))
    {
        fprintf(stderr, "df3migrate ef2-shaders: %s\n", err.c_str());
        return 1;
    }

    int shaderFiles = 0, shaderFilesFail = 0;
    int defsTotal = 0, dfmWritten = 0, dfmLoadFail = 0, dfmWarnTotal = 0;
    DfmStats dfmStats;
    std::map<std::string, int> warnKinds;
    std::vector<std::string> sampleFails;
    std::vector<std::string> sampleWarns;
    namespace fs = std::filesystem;

    for (const auto& kv : g.entries)
    {
        const bool inShaderDir =
            (kv.first.rfind("shaders/", 0) == 0 || kv.first.rfind("scripts/", 0) == 0);
        if (!inShaderDir || kv.first.size() <= 7 ||
            kv.first.compare(kv.first.size() - 7, 7, ".shader") != 0)
            continue;
        ++shaderFiles;
        std::vector<uint8_t> raw;
        std::string serr;
        if (!ReadEntry(g, kv.second, raw, serr))
        {
            ++shaderFilesFail;
            continue;
        }
        std::vector<ShaderDef> defs;
        std::string text(reinterpret_cast<const char*>(raw.data()), raw.size());
        if (!ParseShaderFile(text, defs, serr))
        {
            ++shaderFilesFail;
            if (sampleFails.size() < 20)
                sampleFails.push_back(kv.first + ": " + serr);
            continue;
        }
        for (const auto& d : defs)
        {
            ++defsTotal;
            const std::string dfmRel = SingularDataPath(DfmPath(d.name));
            if (dfmRel.empty())
                continue;
            const std::string dfmText = ToDfm(d, dfmStats);
            df3::dfm::MaterialDef mat;
            std::vector<std::string> warnings;
            std::string lerr;
            if (!df3::dfm::Load(dfmText, dfmRel, dfscript::ReadFn{}, mat, warnings, lerr))
            {
                ++dfmLoadFail;
                if (sampleFails.size() < 20)
                    sampleFails.push_back(dfmRel + ": " + lerr);
                continue;
            }
            for (const auto& w : warnings)
            {
                ++dfmWarnTotal;
                // Extract the message after ": "
                size_t p = w.find("', ");
                if (p == std::string::npos)
                    p = w.find(": ");
                std::string key = w;
                const size_t q1 = w.find('\'');
                const size_t q2 = (q1 != std::string::npos) ? w.find('\'', q1 + 1) : std::string::npos;
                if (q1 != std::string::npos && q2 != std::string::npos)
                    key = w.substr(q1, q2 - q1 + 1);
                warnKinds[key]++;
                if (sampleWarns.size() < 20)
                    sampleWarns.push_back(w);
            }
            if (writeFiles)
            {
                std::error_code ec;
                fs::path dst = fs::path(outData) / dfmRel;
                fs::create_directories(dst.parent_path(), ec);
                if (WriteFile(dst.string(), dfmText))
                    ++dfmWritten;
            }
        }
    }
    CloseGame(g);

    printf("df3migrate ef2-shaders done:\n"
           "  shaderFiles=%d(fail=%d) defs=%d written=%d loadFail=%d warnings=%d\n",
           shaderFiles, shaderFilesFail, defsTotal, dfmWritten, dfmLoadFail, dfmWarnTotal);
    if (!warnKinds.empty())
    {
        printf("  engine dfm::Load warning kinds (%zu unique):\n", warnKinds.size());
        std::vector<std::pair<int, std::string>> sorted;
        for (const auto& kv : warnKinds)
            sorted.push_back({ kv.second, kv.first });
        std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (size_t i = 0; i < sorted.size() && i < 30; ++i)
            printf("    %5d  %s\n", sorted[i].first, sorted[i].second.c_str());
    }
    if (!sampleFails.empty())
    {
        printf("  sample failures:\n");
        for (const auto& s : sampleFails)
            printf("    %s\n", s.c_str());
    }
    return 0;
}

int Ef2LipsyncCmd(int argc, char** argv)
{
    std::string retailDir, outData;
    int maxFiles = 0;
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--retail") && i + 1 < argc)
            retailDir = argv[++i];
        else if (!strcmp(argv[i], "--out-data") && i + 1 < argc)
            outData = argv[++i];
        else if (!strcmp(argv[i], "--max") && i + 1 < argc)
            maxFiles = (int)strtol(argv[++i], nullptr, 10);
        else
        {
            fprintf(stderr, "df3migrate ef2-lipsync: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (retailDir.empty() || outData.empty())
    {
        fprintf(stderr, "usage: df3migrate ef2-lipsync --retail EF2_BASE_DIR --out-data DATA_EF2_DIR [--max N]\n");
        return 2;
    }
    Game g;
    std::string err;
    if (!OpenGame(retailDir, g, err))
    {
        fprintf(stderr, "df3migrate ef2-lipsync: %s\n", err.c_str());
        return 1;
    }
    Ef2LipsyncConvertStats st;
    const bool ok = ConvertEf2Lipsync(g, outData, maxFiles, st, err);
    CloseGame(g);
    if (!ok)
    {
        fprintf(stderr, "df3migrate ef2-lipsync: %s\n", err.c_str());
        return 1;
    }
    printf("df3migrate ef2-lipsync done: lip=%u vlp=%u failed=%u\n", st.lipConverted, st.vlpConverted, st.failed);
    return 0;
}

int Ef2RuntimeCmd(int argc, char** argv)
{
    std::string retailDir, outData;
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--retail") && i + 1 < argc)
            retailDir = argv[++i];
        else if (!strcmp(argv[i], "--out-data") && i + 1 < argc)
            outData = argv[++i];
        else
        {
            fprintf(stderr, "df3migrate ef2-runtime: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (retailDir.empty() || outData.empty())
    {
        fprintf(stderr, "usage: df3migrate ef2-runtime --retail EF2_BASE_DIR --out-data DATA_EF2_DIR\n");
        return 2;
    }

    Game g;
    std::string err;
    if (!OpenGame(retailDir, g, err))
    {
        fprintf(stderr, "df3migrate ef2-runtime: %s\n", err.c_str());
        return 1;
    }

    auto hasExt = [](const std::string& p, const char* ext) {
        const size_t n = strlen(ext);
        return p.size() > n && p.compare(p.size() - n, n, ext) == 0;
    };
    auto wantFile = [&](const std::string& p) -> bool {
        if (p.rfind("global/", 0) == 0)
            return hasExt(p, ".txt") || hasExt(p, ".gdb") || hasExt(p, ".gpf") || hasExt(p, ".st") ||
                   hasExt(p, ".scr") || hasExt(p, ".cfg");
        if (p.rfind("ai/", 0) == 0)
            return hasExt(p, ".st") || hasExt(p, ".ai");
        if (p.rfind("maps/", 0) == 0)
            return hasExt(p, ".scr") || hasExt(p, ".snd");
        if (p.rfind("loc/eng/dialog/", 0) == 0)
            return hasExt(p, ".dlg") || hasExt(p, ".blg");
        if (p.rfind("loc/eng/stringresource/", 0) == 0)
            return hasExt(p, ".loc");
        if (p.rfind("loc/eng/sound/", 0) == 0 || p.rfind("sound/", 0) == 0)
            return hasExt(p, ".wav") || hasExt(p, ".mp3") || hasExt(p, ".ogg");
        if (p.rfind("loc/eng/ui/", 0) == 0 || p.rfind("ui/", 0) == 0)
            return hasExt(p, ".urc") || hasExt(p, ".scr");
        if (p.rfind("precache/", 0) == 0)
            return hasExt(p, ".txt");
        if (p.rfind("music/", 0) == 0)
            return hasExt(p, ".mus") || hasExt(p, ".mp3") || hasExt(p, ".wav") || hasExt(p, ".ogg");
        if (p.rfind("cams/", 0) == 0)
            return true;
        if (p.rfind("cins/", 0) == 0)
            return hasExt(p, ".cin");
        return false;
    };

    namespace fs = std::filesystem;
    std::error_code ec;
    uint32_t written = 0, failed = 0;
    for (const auto& kv : g.entries)
    {
        if (!wantFile(kv.first))
            continue;
        std::vector<uint8_t> bytes;
        if (!ReadEntry(g, kv.second, bytes, err))
        {
            ++failed;
            continue;
        }
        const fs::path dst = fs::path(outData) / kv.first;
        if (dst.has_parent_path())
            fs::create_directories(dst.parent_path(), ec);
        FILE* f = fopen(dst.string().c_str(), "wb");
        if (!f || (!bytes.empty() && fwrite(bytes.data(), 1, bytes.size(), f) != bytes.size()))
        {
            if (f)
                fclose(f);
            ++failed;
            continue;
        }
        if (fclose(f) != 0)
        {
            ++failed;
            continue;
        }
        ++written;
    }

    // Extract clean English loc/eng/{dialog,stringresource} from stock pak/locpak archives
    // so third-party custom-codepage patches (e.g. rusef.pk3) cannot corrupt UTF-8 subtitles.
    for (int k = 0; k < (int)g.containers.size(); ++k)
    {
        std::string cname = fs::path(g.containers[(size_t)k]).filename().string();
        for (char& c : cname)
            c = (char)tolower((unsigned char)c);
        if (cname.rfind("locpak", 0) != 0 && cname.rfind("pak", 0) != 0)
            continue;
        const auto& list = g.zips[(size_t)k];
        for (size_t zi = 0; zi < list.size(); ++zi)
        {
            const std::string key = NormalisePath(list[zi].name);
            const bool isLocText =
                (key.rfind("loc/eng/dialog/", 0) == 0 && (hasExt(key, ".dlg") || hasExt(key, ".blg"))) ||
                (key.rfind("loc/eng/stringresource/", 0) == 0 && hasExt(key, ".loc"));
            if (!isLocText)
                continue;
            Entry e;
            e.container = k;
            e.zipIndex = zi;
            e.size = list[zi].size;
            e.crc = list[zi].crc;
            std::vector<uint8_t> bytes;
            if (!ReadEntry(g, e, bytes, err))
                continue;
            const fs::path dst = fs::path(outData) / key;
            if (dst.has_parent_path())
                fs::create_directories(dst.parent_path(), ec);
            if (FILE* f = fopen(dst.string().c_str(), "wb"))
            {
                if (!bytes.empty())
                    fwrite(bytes.data(), 1, bytes.size(), f);
                fclose(f);
            }
        }
    }

    // Also extract EF2 audio (.wav / .mp3 / .ogg) directly from pk3s since OpenGame's
    // legacy NotAnAsset filter excludes audio for JO/JA migration tests.
    std::set<std::string> seenAudio;
    uint32_t audioWritten = 0;
    for (int k = (int)g.containers.size() - 1; k >= 0; --k)
    {
        const auto& list = g.zips[(size_t)k];
        for (size_t zi = 0; zi < list.size(); ++zi)
        {
            const std::string key = NormalisePath(list[zi].name);
            if (!(key.rfind("sound/", 0) == 0 || key.rfind("loc/eng/sound/", 0) == 0 || key.rfind("music/", 0) == 0))
                continue;
            if (!(hasExt(key, ".wav") || hasExt(key, ".mp3") || hasExt(key, ".ogg")))
                continue;
            if (!seenAudio.insert(key).second)
                continue;
            Entry e;
            e.container = k;
            e.zipIndex = zi;
            e.size = list[zi].size;
            e.crc = list[zi].crc;
            std::vector<uint8_t> bytes;
            if (!ReadEntry(g, e, bytes, err))
            {
                ++failed;
                continue;
            }
            const fs::path dst = fs::path(outData) / key;
            if (dst.has_parent_path())
                fs::create_directories(dst.parent_path(), ec);
            FILE* f = fopen(dst.string().c_str(), "wb");
            if (!f || (!bytes.empty() && fwrite(bytes.data(), 1, bytes.size(), f) != bytes.size()))
            {
                if (f) fclose(f);
                ++failed;
                continue;
            }
            if (fclose(f) != 0)
            {
                ++failed;
                continue;
            }
            ++audioWritten;
        }
    }
    CloseGame(g);
    printf("df3migrate ef2-runtime done: written=%u audio=%u failed=%u\n", written, audioWritten, failed);
    return failed ? 1 : 0;
}

int Ef1RuntimeCmd(int argc, char** argv)
{
    std::string retailDir, outData;
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--retail") && i + 1 < argc)
            retailDir = argv[++i];
        else if (!strcmp(argv[i], "--out-data") && i + 1 < argc)
            outData = argv[++i];
        else
        {
            fprintf(stderr, "df3migrate ef1-runtime: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (retailDir.empty() || outData.empty())
    {
        fprintf(stderr, "usage: df3migrate ef1-runtime --retail EF1_BASE_DIR --out-data DATA_EF1_DIR\n");
        return 2;
    }

    Game g;
    std::string err;
    if (!OpenGame(retailDir, g, err))
    {
        fprintf(stderr, "df3migrate ef1-runtime: %s\n", err.c_str());
        return 1;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    auto hasExt = [](const std::string& p, const char* ext) {
        const size_t n = strlen(ext);
        return p.size() > n && p.compare(p.size() - n, n, ext) == 0;
    };
    auto writeFile = [&](const fs::path& dst, const void* ptr, size_t n) -> bool {
        if (dst.has_parent_path())
            fs::create_directories(dst.parent_path(), ec);
        FILE* f = fopen(dst.string().c_str(), "wb");
        if (!f) return false;
        const bool ok = (n == 0) || (fwrite(ptr, 1, n, f) == n);
        return fclose(f) == 0 && ok;
    };

    // 1. Transpile all EF1 ICARUS .ibi scripts -> maps/ef1_scripts/<rel>.scr
    uint32_t ibiOk = 0, ibiFail = 0;
    std::set<std::string> seenIbi;
    for (int k = (int)g.containers.size() - 1; k >= 0; --k)
    {
        const auto& list = g.zips[(size_t)k];
        for (size_t zi = 0; zi < list.size(); ++zi)
        {
            const std::string key = NormalisePath(list[zi].name);
            if (!hasExt(key, ".ibi")) continue;
            if (!seenIbi.insert(key).second) continue;
            Entry e;
            e.container = k;
            e.zipIndex = zi;
            e.size = list[zi].size;
            e.crc = list[zi].crc;
            std::vector<uint8_t> bytes;
            if (!ReadEntry(g, e, bytes, err)) { ++ibiFail; continue; }
            IcarusScript sc;
            std::string perr;
            if (!DecodeEf1Ibi(bytes.data(), bytes.size(), sc, perr)) { ++ibiFail; continue; }
            std::string rel = key;
            if (rel.rfind("real_scripts/", 0) == 0) rel.erase(0, 13);
            else if (rel.rfind("scripts/", 0) == 0) rel.erase(0, 8);
            rel.resize(rel.size() - 4);
            const std::string morpheus = TranspileIcarusToMorpheus(rel, sc);
            if (writeFile(fs::path(outData) / "maps" / "ef1_scripts" / (rel + ".dfscript"),
                          morpheus.data(), morpheus.size()))
                ++ibiOk;
            else
                ++ibiFail;
        }
    }

    // 2. Extract all EF1 audio (.mp3 / .wav) directly from pk3s.
    uint32_t audioOk = 0, audioFail = 0;
    std::set<std::string> seenAudio;
    for (int k = (int)g.containers.size() - 1; k >= 0; --k)
    {
        const auto& list = g.zips[(size_t)k];
        for (size_t zi = 0; zi < list.size(); ++zi)
        {
            const std::string key = NormalisePath(list[zi].name);
            if (!(hasExt(key, ".mp3") || hasExt(key, ".wav"))) continue;
            if (!seenAudio.insert(key).second) continue;
            Entry e;
            e.container = k;
            e.zipIndex = zi;
            e.size = list[zi].size;
            e.crc = list[zi].crc;
            std::vector<uint8_t> bytes;
            if (!ReadEntry(g, e, bytes, err)) { ++audioFail; continue; }
            if (writeFile(fs::path(outData) / key, bytes.data(), bytes.size()))
                ++audioOk;
            else
                ++audioFail;
        }
    }

    // 3. Generate EF1 unique enemy & boss .dfscript AI state machines (EF1-02, FMT-01).
    static const struct { const char* file; const char* body; } kEf1AiStates[] = {
        { "ai/ef1_species8472.dfscript",
          "@version 1\n@kind script\n\n"
          "state START { entrycommands { settendency \"aggressive\" 1.0 } states { COMBAT : HAVE_ENEMY IDLE : default } }\n"
          "state IDLE { behavior Patrol states { COMBAT : HAVE_ENEMY } }\n"
          "state COMBAT { behavior CloseInOnEnemy ( \"run\", 96.0 ) states { IDLE : !HAVE_ENEMY } }\n" },
        { "ai/ef1_reaver.dfscript",
          "@version 1\n@kind script\n\n"
          "state START { entrycommands { settendency \"aggressive\" 1.0 } states { COMBAT : HAVE_ENEMY IDLE : default } }\n"
          "state IDLE { behavior Patrol states { COMBAT : HAVE_ENEMY } }\n"
          "state COMBAT { behavior CloseInOnEnemy ( \"run\", 64.0 ) states { IDLE : !HAVE_ENEMY } }\n" },
        { "ai/ef1_harvester.dfscript",
          "@version 1\n@kind script\n\n"
          "state START { states { COMBAT : HAVE_ENEMY IDLE : default } }\n"
          "state IDLE { behavior Patrol states { COMBAT : HAVE_ENEMY } }\n"
          "state COMBAT { behavior MoveToPlayer ( \"run\", 128.0 ) states { IDLE : !HAVE_ENEMY } }\n" },
        { "ai/ef1_boss.dfscript",
          "@version 1\n@kind script\n\n"
          "state START { entrycommands { settendency \"aggressive\" 1.0 } states { COMBAT : HAVE_ENEMY IDLE : default } }\n"
          "state IDLE { behavior WatchEnemy states { COMBAT : HAVE_ENEMY } }\n"
          "state COMBAT { behavior CloseInOnEnemy ( \"run\", 160.0 ) states { IDLE : !HAVE_ENEMY } }\n" },
    };
    for (const auto& st : kEf1AiStates)
        writeFile(fs::path(outData) / st.file, st.body, strlen(st.body));

    CloseGame(g);
    printf("df3migrate ef1-runtime done: ibi=%u(fail=%u) audio=%u(fail=%u) ai_states=4\n",
           ibiOk, ibiFail, audioOk, audioFail);
    return (ibiFail == 0 && audioFail == 0) ? 0 : 1;
}

int Ef1ModelsCmd(int argc, char** argv)
{
    std::string retailDir, outData;
    Ef1ModelConvertOptions opt;
    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--retail") && i + 1 < argc)
            retailDir = argv[++i];
        else if (!strcmp(argv[i], "--out-data") && i + 1 < argc)
            outData = argv[++i];
        else if (!strcmp(argv[i], "--skip-textures"))
            opt.skipTextures = true;
        else if (!strcmp(argv[i], "--quiet"))
            opt.quiet = true;
        else
        {
            fprintf(stderr, "df3migrate ef1-models: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (retailDir.empty() || outData.empty())
    {
        fprintf(stderr, "usage: df3migrate ef1-models --retail EF1_BASE_DIR --out-data DATA_EF1_DIR [--skip-textures]\n");
        return 2;
    }
    Game g;
    std::string err;
    if (!OpenGame(retailDir, g, err))
    {
        fprintf(stderr, "df3migrate ef1-models: %s\n", err.c_str());
        return 1;
    }
    Ef1ModelConvertStats st;
    const bool ok = ConvertEf1AllModels(g, outData, opt, st, err);
    CloseGame(g);
    if (!ok)
    {
        fprintf(stderr, "df3migrate ef1-models: %s\n", err.c_str());
        return 1;
    }
    return 0;
}

int Usage()
{
    fprintf(stderr, "usage: df3migrate inventory --jo DIR --ja DIR [--report FILE] [--manifest FILE]\n"
                    "       df3migrate plan      --jo DIR --ja DIR --manifest FILE [--out FILE]\n"
                    "       df3migrate models    --jo DIR --ja DIR\n"
                    "       df3migrate run       --jo DIR --ja DIR --manifest FILE --to DATA --only EXT[,EXT] [--force]\n"
                    "       df3migrate bsp       (--bsp FILE | --retail DIR --map NAME) [--out-src DIR] [--out-dfw FILE] [--out-dfl FILE]\n"
                    "       df3migrate ef2-map   --retail EF2_BASE_DIR --map NAME --out-data DATA_EF2_DIR [--out-src DIR]\n"
                    "       df3migrate ef2-model --retail EF2_BASE_DIR --tik MODEL.TIK --out-data DATA_EF2_DIR [--clips N]\n"
                    "       df3migrate ef2-models --retail EF2_BASE_DIR --out-data DATA_EF2_DIR [--max N] [--clips N] [--skip-textures]\n"
                    "       df3migrate ef2-shaders --retail EF2_BASE_DIR [--out-data DATA_EF2_DIR] [--dry-run]\n"
                    "       df3migrate ef2-lipsync --retail EF2_BASE_DIR --out-data DATA_EF2_DIR [--max N]\n"
                    "       df3migrate ef2-runtime --retail EF2_BASE_DIR --out-data DATA_EF2_DIR\n"
                    "       df3migrate efx       --in <file_or_dir> --out <file_or_dir>\n"
                    "       df3migrate tiki-fx   --in <data_game_dir> [--out <effect_dir>] [--dry-run]\n"
                    "EXT: .tga .png .jpg (pictures), .shader (materials), .md3 .glm (models, to glTF).\n"
                    "DIR is a game's base/ directory, the one holding its pk3 files.\n");
    return 2;
}

int EfStitchCmd(int argc, char** argv)
{
    std::string retailDir;
    std::string mapsCsv;
    std::string outName;
    std::string outData;
    std::string outSrcDir;
    bool isEf1 = false;
    bool isHub = false;
    bool skipCompile = false;
    bool hasExplicitScale = false;
    float partScale = 1.0f;
    size_t hubDecks = 0;

    for (int i = 2; i < argc; ++i)
    {
        if (!strcmp(argv[i], "--retail") && i + 1 < argc) retailDir = argv[++i];
        else if (!strcmp(argv[i], "--maps") && i + 1 < argc) mapsCsv = argv[++i];
        else if (!strcmp(argv[i], "--out-name") && i + 1 < argc) outName = argv[++i];
        else if (!strcmp(argv[i], "--out-data") && i + 1 < argc) outData = argv[++i];
        else if (!strcmp(argv[i], "--out-src") && i + 1 < argc) outSrcDir = argv[++i];
        else if (!strcmp(argv[i], "--ef1")) isEf1 = true;
        else if (!strcmp(argv[i], "--scale") && i + 1 < argc)
        {
            partScale = strtof(argv[++i], nullptr);
            hasExplicitScale = true;
        }
        else if (!strcmp(argv[i], "--hub")) isHub = true;
        else if (!strcmp(argv[i], "--hub-decks") && i + 1 < argc) hubDecks = (size_t)strtoul(argv[++i], nullptr, 10);
        else if (!strcmp(argv[i], "--skip-compile")) skipCompile = true;
        else
        {
            fprintf(stderr, "df3migrate stitch: unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }
    if (!hasExplicitScale && isEf1)
        partScale = kEf1ToEf2Scale;
    if (!std::isfinite(partScale) || partScale <= 0.0f)
    {
        fprintf(stderr, "df3migrate stitch: invalid --scale %g\n", partScale);
        return 2;
    }
    if (retailDir.empty() || mapsCsv.empty() || outName.empty() || (outData.empty() && !skipCompile))
    {
        fprintf(stderr, "usage: df3migrate stitch --retail DIR --maps m1,m2[,...] --out-name NAME [--out-data DIR] [--out-src DIR] [--ef1] [--scale S] [--hub] [--hub-decks N] [--skip-compile]\n");
        return 2;
    }

    std::vector<std::string> mapNames;
    for (size_t p = 0; p < mapsCsv.size(); )
    {
        size_t comma = mapsCsv.find(',', p);
        if (comma == std::string::npos) comma = mapsCsv.size();
        std::string item = mapsCsv.substr(p, comma - p);
        if (!item.empty()) mapNames.push_back(item);
        p = comma + 1;
    }
    if (mapNames.size() < 2)
    {
        fprintf(stderr, "df3migrate stitch: need at least 2 maps\n");
        return 2;
    }

    namespace fs = std::filesystem;
    Game g;
    std::string err;
    if (!OpenGame(retailDir, g, err))
    {
        fprintf(stderr, "df3migrate stitch: open retail failed: %s\n", err.c_str());
        return 1;
    }

    std::string retailShaderCorpus;
    for (const auto& kv : g.entries)
    {
        const bool inShaderDir =
            (kv.first.rfind("shaders/", 0) == 0 || kv.first.rfind("scripts/", 0) == 0);
        if (inShaderDir && kv.first.size() > 7 &&
            kv.first.compare(kv.first.size() - 7, 7, ".shader") == 0)
        {
            std::vector<uint8_t> sbytes;
            std::string serr;
            if (ReadEntry(g, kv.second, sbytes, serr) && !sbytes.empty())
            {
                retailShaderCorpus.append(reinterpret_cast<const char*>(sbytes.data()), sbytes.size());
                retailShaderCorpus.push_back('\n');
            }
        }
    }

    std::string startTarget;
    std::vector<StitchPart> parts;
    parts.reserve(mapNames.size());
    for (const auto& m : mapNames)
    {
        std::vector<uint8_t> bspBytes;
        std::string bspPath = "maps/" + m + ".bsp";
        for (char& ch : bspPath) ch = (ch == '\\') ? '/' : (char)std::tolower((unsigned char)ch);
        auto bspIt = g.entries.find(bspPath);
        if (bspIt == g.entries.end() || !ReadEntry(g, bspIt->second, bspBytes, err))
        {
            CloseGame(g);
            fprintf(stderr, "df3migrate stitch: failed to read %s: %s\n", bspPath.c_str(), err.c_str());
            return 1;
        }
        StitchPart part;
        part.mapName = m;
        part.scale = partScale;
        BspExtractStats est;
        if (!ExtractBspToLevelSource(bspBytes.data(), bspBytes.size(), part.src, nullptr, &est, err, true))
        {
            CloseGame(g);
            fprintf(stderr, "df3migrate stitch: extract %s failed: %s\n", m.c_str(), err.c_str());
            return 1;
        }
        // Extract Q3/EF1 lights & q3map_sun before MapEf1EntitiesToEf2 strips compile-time light entities.
        std::vector<dfw::Light> sunLights;
        const bool noShaderSun = (part.src.entities.find("\"_noshadersun\"") != std::string::npos &&
                                  part.src.entities.find("\"_noshadersun\" \"0\"") == std::string::npos);
        if (part.src.hasSky && !retailShaderCorpus.empty())
            PopulateSkyFromShaderText(retailShaderCorpus, part.src.sky, &sunLights, noShaderSun);
        for (auto& sl : sunLights)
            part.src.lights.push_back(std::move(sl));
        ExtractQ3LightsToLits(part.src.entities, part.src.hasSky, part.src.lights);
        if (isEf1)
        {
            const Ef1EntityMapResult mapped = MapEf1EntitiesToEf2(part.src.entities, m);
            part.src.entities = mapped.mappedEntities;
            if (parts.empty() && !mapped.ef1StartTarget.empty())
                startTarget = mapped.ef1StartTarget;
        }
        parts.push_back(std::move(part));
    }
    CloseGame(g);

    df3convert::LevelSource merged;
    StitchStats sstats;
    StitchOptions sopt;
    sopt.isHub = isHub;
    sopt.hubDeckCount = hubDecks;
    if (!StitchLevelSources(parts, merged, &sstats, err, sopt))
    {
        fprintf(stderr, "df3migrate stitch: merge failed: %s\n", err.c_str());
        return 1;
    }

    std::error_code ec;
    if (!outSrcDir.empty())
    {
        fs::create_directories(outSrcDir, ec);
        if (!df3convert::WriteLevelSourceDir(outSrcDir, merged, err))
        {
            fprintf(stderr, "df3migrate stitch: write src dir failed: %s\n", err.c_str());
            return 1;
        }
        // Write stitch_manifest.json alongside level/src for Blender + script/dialog merger.
        const fs::path manPath = fs::path(outSrcDir) / "stitch_manifest.json";
        if (FILE* mf = fopen(manPath.string().c_str(), "wb"))
        {
            fprintf(mf, "{\n  \"world\": \"%s\",\n  \"game\": \"%s\",\n  \"hub\": %s,\n  \"scale\": %.6g,\n  \"startTarget\": \"%s\",\n  \"parts\": [\n",
                    outName.c_str(), isEf1 ? "ef1" : "ef2", isHub ? "true" : "false", partScale, startTarget.c_str());
            for (size_t i = 0; i < sstats.placements.size(); ++i)
            {
                const auto& pl = sstats.placements[i];
                fprintf(mf,
                        "    {\"index\": %u, \"map\": \"%s\", \"id\": \"%s\", \"prefix\": \"%s\", \"scale\": %.6g, "
                        "\"offset\": [%.6g, %.6g, %.6g], "
                        "\"playableMins\": [%.6g, %.6g, %.6g], \"playableMaxs\": [%.6g, %.6g, %.6g], "
                        "\"entryOrigin\": [%.6g, %.6g, %.6g], \"entryAngle\": %.6g}%s\n",
                        pl.index, pl.mapName.c_str(), pl.cleanName.c_str(), pl.prefix.c_str(), pl.scale,
                        pl.offset[0], pl.offset[1], pl.offset[2],
                        pl.playableMins[0], pl.playableMins[1], pl.playableMins[2],
                        pl.playableMaxs[0], pl.playableMaxs[1], pl.playableMaxs[2],
                        pl.entryOrigin[0], pl.entryOrigin[1], pl.entryOrigin[2], pl.entryAngle,
                        (i + 1 < sstats.placements.size()) ? "," : "");
            }
            fprintf(mf, "  ]\n}\n");
            fclose(mf);
        }
    }

    if (skipCompile)
    {
        printf("df3migrate stitch '%s' exported src: parts=%u meshes=%u models=%u brushes=%u links=%u\n",
               outName.c_str(), sstats.partsMerged, sstats.totalMeshes, sstats.totalModels,
               sstats.totalBrushes, sstats.seamlessLinks);
        return 0;
    }

    dfw::World world;
    df3convert::CompileOptions copt;
    df3convert::CompileStats cstats;
    if (!df3convert::CompileLevel(merged, 0, copt, world, &cstats, err))
    {
        fprintf(stderr, "df3migrate stitch: compile failed: %s\n", err.c_str());
        return 1;
    }

    const fs::path dfwPath = fs::path(outData) / "level" / (outName + ".dfw");
    fs::create_directories(dfwPath.parent_path(), ec);
    if (!dfw::WriteFile(dfwPath.string(), world, err))
    {
        fprintf(stderr, "df3migrate stitch: write .dfw failed: %s\n", err.c_str());
        return 1;
    }

    df3convert::NavBuildStats nstats;
    {
        dtNavMesh nav;
        df3convert::NavBuildOptions nopt;
        std::string nerr;
        if (df3convert::BuildNavMeshFromWorld(world, nopt, nav, &nstats, nerr))
        {
            const fs::path navPath = fs::path(outData) / "level" / (outName + ".dfnav");
            dfnav::WriteFile(navPath.string(), nav, nerr);
        }
    }

    printf("df3migrate stitch '%s' done: parts=%u meshes=%u models=%u brushes=%u links=%u verts=%u tris=%u navPolys=%u\n",
           outName.c_str(), sstats.partsMerged, sstats.totalMeshes, sstats.totalModels, sstats.totalBrushes,
           sstats.seamlessLinks, cstats.outputVertices, cstats.outputTriangles, nstats.totalPolys);
    return 0;
}

} // namespace

int main(int argc, char** argv)
{
    if (argc < 2)
        return Usage();
    if (!strcmp(argv[1], "bsp"))
        return BspCmd(argc, argv);
    if (!strcmp(argv[1], "stitch"))
        return EfStitchCmd(argc, argv);
    if (!strcmp(argv[1], "ef2-map") || !strcmp(argv[1], "ef1-map"))
        return Ef2MapCmd(argc, argv);
    if (!strcmp(argv[1], "ef1-runtime"))
        return Ef1RuntimeCmd(argc, argv);
    if (!strcmp(argv[1], "ef1-models"))
        return Ef1ModelsCmd(argc, argv);
    if (!strcmp(argv[1], "ef2-model"))
        return Ef2ModelCmd(argc, argv);
    if (!strcmp(argv[1], "ef2-models"))
        return Ef2ModelsCmd(argc, argv);
    if (!strcmp(argv[1], "ef2-shaders"))
        return Ef2ShadersCmd(argc, argv);
    if (!strcmp(argv[1], "ef2-lipsync"))
        return Ef2LipsyncCmd(argc, argv);
    if (!strcmp(argv[1], "ef2-runtime"))
        return Ef2RuntimeCmd(argc, argv);
    if (!strcmp(argv[1], "efx"))
        return EfxCmd(argc, argv);
    if (!strcmp(argv[1], "tiki-fx"))
        return TikiFxCmd(argc, argv);
    Args a;
    if (!ParseArgs(argc, argv, a))
        return Usage();
    if (!strcmp(argv[1], "inventory"))
        return Inventory(a);
    if (!strcmp(argv[1], "plan"))
        return Plan(a);
    if (!strcmp(argv[1], "run"))
        return Run(a);
    if (!strcmp(argv[1], "models"))
        return Models(a);
    return Usage();
}
