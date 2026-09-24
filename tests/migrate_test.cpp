/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

// df3migrate's deciding half (tools/migrate/migrate.cpp), on fixtures this test
// writes itself: two small "games", each a base/ directory with pk3s it
// builds, loose files beside them and the things that are not assets. No
// retail data is read here. AMG-01.

#include "tools/migrate/migrate.h"

#include <stdio.h>
#include <string.h>

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include <zlib.h>

using namespace df3migrate;

namespace
{

int g_failures = 0;
int g_checks = 0;

#define CHECK(cond)                                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        g_checks++;                                                                                                    \
        if (!(cond))                                                                                                   \
        {                                                                                                              \
            g_failures++;                                                                                              \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);                                   \
        }                                                                                                              \
    } while (0)

std::vector<uint8_t> Bytes(const char* p)
{
    return std::vector<uint8_t>(p, p + strlen(p));
}

std::string Norm(const char* p)
{
    return NormaliseText((const uint8_t*)p, strlen(p));
}

// ---------------------------------------------------------------------------
// A ZIP writer, just enough for fixtures: stored or raw-deflated members.

struct Member
{
    std::string name;
    std::vector<uint8_t> data;
    bool bDeflate;
};

void Put16(std::vector<uint8_t>& b, uint32_t v)
{
    b.push_back((uint8_t)v);
    b.push_back((uint8_t)(v >> 8));
}

void Put32(std::vector<uint8_t>& b, uint32_t v)
{
    Put16(b, v & 0xffff);
    Put16(b, v >> 16);
}

std::vector<uint8_t> Deflate(const std::vector<uint8_t>& in)
{
    z_stream s;
    memset(&s, 0, sizeof(s));
    deflateInit2(&s, 9, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
    std::vector<uint8_t> out(deflateBound(&s, (uLong)in.size()) + 16);
    s.next_in = const_cast<Bytef*>(in.data());
    s.avail_in = (uInt)in.size();
    s.next_out = out.data();
    s.avail_out = (uInt)out.size();
    deflate(&s, Z_FINISH);
    out.resize(s.total_out);
    deflateEnd(&s);
    return out;
}

std::vector<uint8_t> Zip(const std::vector<Member>& members)
{
    std::vector<uint8_t> zip, dir;
    for (const Member& m : members)
    {
        const std::vector<uint8_t> packed = m.bDeflate ? Deflate(m.data) : m.data;
        const uint32_t crc = (uint32_t)crc32(0L, m.data.empty() ? Z_NULL : m.data.data(), (uInt)m.data.size());
        const uint32_t at = (uint32_t)zip.size();
        Put32(zip, 0x04034b50u);
        Put16(zip, 20);
        Put16(zip, 0);
        Put16(zip, m.bDeflate ? 8 : 0);
        Put32(zip, 0);
        Put32(zip, crc);
        Put32(zip, (uint32_t)packed.size());
        Put32(zip, (uint32_t)m.data.size());
        Put16(zip, (uint32_t)m.name.size());
        Put16(zip, 0);
        zip.insert(zip.end(), m.name.begin(), m.name.end());
        zip.insert(zip.end(), packed.begin(), packed.end());

        Put32(dir, 0x02014b50u);
        Put16(dir, 20);
        Put16(dir, 20);
        Put16(dir, 0);
        Put16(dir, m.bDeflate ? 8 : 0);
        Put32(dir, 0);
        Put32(dir, crc);
        Put32(dir, (uint32_t)packed.size());
        Put32(dir, (uint32_t)m.data.size());
        Put16(dir, (uint32_t)m.name.size());
        Put16(dir, 0);
        Put16(dir, 0);
        Put16(dir, 0);
        Put16(dir, 0);
        Put32(dir, 0);
        Put32(dir, at);
        dir.insert(dir.end(), m.name.begin(), m.name.end());
    }
    const uint32_t dirAt = (uint32_t)zip.size();
    zip.insert(zip.end(), dir.begin(), dir.end());
    Put32(zip, 0x06054b50u);
    Put16(zip, 0);
    Put16(zip, 0);
    Put16(zip, (uint32_t)members.size());
    Put16(zip, (uint32_t)members.size());
    Put32(zip, (uint32_t)dir.size());
    Put32(zip, dirAt);
    Put16(zip, 0);
    return zip;
}

void WriteBytes(const std::filesystem::path& p, const std::vector<uint8_t>& b)
{
    std::error_code ec;
    std::filesystem::create_directories(p.parent_path(), ec);
    FILE* f = fopen(p.string().c_str(), "wb");
    if (f)
    {
        if (!b.empty())
            fwrite(b.data(), 1, b.size(), f);
        fclose(f);
    }
}

// ---------------------------------------------------------------------------

void TestText()
{
    CHECK(NormalisePath("Maps\\Kejim_Post.BSP") == "maps/kejim_post.bsp");
    CHECK(NormalisePath("./textures/a.jpg") == "textures/a.jpg");
    CHECK(Ext("shaders/a.shader") == ".shader");
    CHECK(Ext("dir.x/noext") == "");

    CHECK(Sha1Hex("abc", 3) == "a9993e364706816aba3e25717850c26c9cd0d89d");
    CHECK(Sha1Hex("", 0) == "da39a3ee5e6b4b0d3255bfef95601890afd80709");

    // Comments, white space and the spelling of numbers go; what a parser
    // reads stays.
    CHECK(Norm("a  0.50\r\n// gone\n\n b .5 /* also\ngone */ c\n") == "a 0.5\nb 0.5\nc");
    CHECK(Norm("x -0 1e2") == "x 0 100");
    // A number inside a word or a quoted string is not a number, and // inside
    // quotes is not a comment.
    CHECK(Norm("map a1.50 \"0.50\"") == "map a1.50 \"0.50\"");
    CHECK(Norm("path \"textures//x\" // c") == "path \"textures//x\"");
    CHECK(Norm("q \"a  b\"") == "q \"a  b\"");
}

void TestCompareAndRules()
{
    CHECK(Compare("a.shader", Bytes("x 1"), Bytes("x 1")) == Verdict::Same);
    CHECK(Compare("a.shader", Bytes("x 1.0 // c"), Bytes("x   1")) == Verdict::Spelling);
    CHECK(Compare("a.shader", Bytes("x 1"), Bytes("x 2")) == Verdict::Different);
    // A binary format is compared by its bytes only.
    CHECK(Compare("a.jpg", Bytes("x 1.0"), Bytes("x 1")) == Verdict::Different);

    Diff d = Describe("a.shader", Bytes("x 1\ny 2"), Bytes("x 1\ny 3"));
    CHECK(d.category == "parameters: number");
    d = Describe("a.shader", Bytes("x 1"), Bytes("x 1\ny 2"));
    CHECK(d.category == "structure");
    d = Describe("a.jpg", Bytes("ab"), Bytes("abc"));
    CHECK(d.category == "binary: size differs");

    CHECK(!strcmp(Rule("a.shader", Verdict::Same).pAction, "MERGE"));
    CHECK(!strcmp(Rule("a.shader", Verdict::Spelling).pAction, "MERGE"));
    CHECK(!strcmp(Rule("textures/a.jpg", Verdict::Different).pAction, "ART-PASS"));
    CHECK(!strcmp(Rule("models/a.glm", Verdict::Different).pAction, "ART-PASS"));
    CHECK(!strcmp(Rule("shaders/a.shader", Verdict::Different).pAction, "OPEN"));

    CHECK(NotAnAsset("saves/auto.sav") != nullptr);
    CHECK(NotAnAsset("jk2config.cfg") != nullptr);
    CHECK(NotAnAsset("ext_data/a.cfg") == nullptr);
    CHECK(NotAnAsset("jagamex86.dll") != nullptr);
    CHECK(NotAnAsset("maps/mp/ffa1.bsp") != nullptr);
    CHECK(NotAnAsset("maps/ffa_bespin.bsp") != nullptr);
    CHECK(NotAnAsset("maps/kejim_post.bsp") == nullptr);
    CHECK(NotAnAsset("levelshots/ffa_bespin.jpg") == nullptr);
}

void TestManifestAndPlace()
{
    std::map<std::string, ManifestRow> rows;
    std::string err;
    const std::string head = std::string("# c\n") + kManifestHeader + "\n";
    CHECK(ParseManifest(head + "a.txt\tMERGE\tsame\t\tr\t\tp\tp\tS1\tS2\n", rows, err));
    CHECK(rows.size() == 1 && rows["a.txt"].joSha1 == "S1" && rows["a.txt"].jaSha1 == "S2");
    CHECK(!ParseManifest("path\taction\n", rows, err));
    CHECK(!ParseManifest(head + "a.txt\tMERGE\n", rows, err));
    CHECK(!ParseManifest(head + "a\tMERGE\t\t\t\t\t\t\tx\ty\na\tMERGE\t\t\t\t\t\t\tx\ty\n", rows, err));
    CHECK(!ParseManifest("", rows, err));

    ManifestRow r;
    r.path = "a";
    r.joSha1 = "x";
    r.jaSha1 = "y";
    CHECK(RowMatches(r, "x", "y", err));
    CHECK(!RowMatches(r, "x", "z", err));

    std::vector<Placement> out;
    CHECK(Place("a", true, false, nullptr, out, err) && out.size() == 1 && out[0].dest == "jo/a");
    CHECK(Place("a", false, true, nullptr, out, err) && out[0].dest == "ja/a" && out[0].from == Side::Ja);
    CHECK(!Place("a", true, false, &r, out, err));
    CHECK(!Place("a", true, true, nullptr, out, err));
    CHECK(!Place("a", false, false, nullptr, out, err));
    r.action = "MERGE";
    CHECK(Place("a", true, true, &r, out, err) && out.size() == 1 && out[0].dest == "shared/a" &&
          out[0].from == Side::Ja);
    r.action = "MERGE-PICK(jo)";
    CHECK(Place("a", true, true, &r, out, err) && out[0].from == Side::Jo);
    r.action = "ART-PASS";
    CHECK(Place("a", true, true, &r, out, err) && out.size() == 2 && out[0].dest == "jo/a" && out[1].dest == "ja/a");
    r.action = "OPEN";
    CHECK(!Place("a", true, true, &r, out, err));
    r.action = "";
    CHECK(!Place("a", true, true, &r, out, err));
}

void TestContainers(const std::filesystem::path& root)
{
    namespace fs = std::filesystem;
    const fs::path base = root / "jo" / "base";

    // Two pk3s that both carry a.txt: the one sorted LAST is searched first.
    WriteBytes(base / "assets0.pk3", Zip({{"a.txt", Bytes("old"), false},
                                          {"Maps/Kejim_Post.bsp", Bytes("bsp"), true},
                                          {"maps/ffa_bespin.bsp", Bytes("mp"), false},
                                          {"textures/", {}, false}}));
    WriteBytes(base / "assets1.pk3", Zip({{"A.TXT", Bytes("new, and long enough to deflate new new new"), true},
                                          {"shaders/x.shader", Bytes("x { }"), false}}));
    // Loose: one only here, one a pk3 already has, and three that are not
    // assets.
    WriteBytes(base / "textures" / "tests" / "loose.jpg", Bytes("jpg"));
    WriteBytes(base / "shaders" / "x.shader", Bytes("loose copy"));
    WriteBytes(base / "saves" / "auto.sav", Bytes("sav"));
    WriteBytes(base / "jk2config.cfg", Bytes("cfg"));
    WriteBytes(base / "maps" / "mp" / "duel.bsp", Bytes("mp"));

    Game g;
    std::string err;
    CHECK(OpenGame(base.string(), g, err));
    CHECK(g.containers.size() == 2 && g.containers[0] == "assets0.pk3");
    CHECK(g.entries.size() == 4);
    CHECK(g.skipped.size() == 4);

    const auto a = g.entries.find("a.txt");
    CHECK(a != g.entries.end() && a->second.container == 1 && a->second.shadowed == "assets0.pk3!");
    std::vector<uint8_t> bytes;
    CHECK(a != g.entries.end() && ReadEntry(g, a->second, bytes, err) &&
          bytes == Bytes("new, and long enough to deflate new new new"));

    const auto m = g.entries.find("maps/kejim_post.bsp");
    CHECK(m != g.entries.end() && ReadEntry(g, m->second, bytes, err) && bytes == Bytes("bsp"));

    const auto l = g.entries.find("textures/tests/loose.jpg");
    CHECK(l != g.entries.end() && l->second.container < 0 && ReadEntry(g, l->second, bytes, err) &&
          bytes == Bytes("jpg"));

    const auto s = g.entries.find("shaders/x.shader");
    CHECK(s != g.entries.end() && s->second.container == 1 && s->second.shadowed == "(loose)!");
    CloseGame(g);

    // A member whose bytes do not match the directory's CRC is refused, and
    // so is a method the reader does not know.
    std::vector<uint8_t> bad = Zip({{"a.txt", Bytes("abcdef"), false}});
    bad[30 + 5 + 2] ^= 0xff; // a byte of the member's data
    WriteBytes(root / "bad.pk3", bad);
    FILE* f = fopen((root / "bad.pk3").string().c_str(), "rb");
    std::vector<ZipEntry> list;
    CHECK(f && ZipList(f, list, err) && list.size() == 1);
    CHECK(f && !list.empty() && !ZipRead(f, list[0], bytes, err) && err.find("CRC") != std::string::npos);
    if (!list.empty())
    {
        ZipEntry odd = list[0];
        odd.method = 14;
        CHECK(!ZipRead(f, odd, bytes, err) && err.find("method") != std::string::npos);
    }
    if (f)
        fclose(f);

    WriteBytes(root / "notzip.pk3", Bytes("this is not an archive, just some bytes long enough"));
    f = fopen((root / "notzip.pk3").string().c_str(), "rb");
    CHECK(f && !ZipList(f, list, err));
    if (f)
        fclose(f);

    // A directory with no pk3 is not a game.
    CHECK(!OpenGame((root / "jo").string(), g, err));
}

} // namespace

int main(int argc, char** argv)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = (argc > 1) ? fs::path(argv[1]) : fs::temp_directory_path(ec) / "df3_migrate_test";
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    TestText();
    TestCompareAndRules();
    TestManifestAndPlace();
    TestContainers(root);

    fs::remove_all(root, ec);
    if (g_failures)
    {
        fprintf(stderr, "migrate_test: %d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("migrate_test: %d checks passed\n", g_checks);
    return 0;
}
