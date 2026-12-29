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

#include "src/asset/dfo.h"
#include "src/asset/dfo_df3.h"
#include "src/core/game_desc.h"
#include "src/core/text_def.h"
#include "tools/migrate/bsp_level.h"
#include "tools/migrate/ef2_model.h"
#include "tools/migrate/game_def.h"
#include "tools/migrate/gltf.h"
#include "tools/migrate/ibi.h"
#include "tools/migrate/image.h"
#include "tools/migrate/material.h"
#include "tools/migrate/migrate.h"
#include "tools/migrate/model.h"
#include "tools/migrate/text_def.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>

#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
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
    CHECK(!strcmp(Rule("shaders/a.shader", Verdict::Different).pAction, "PER-MATERIAL"));
    CHECK(!strcmp(Rule("ext_data/a.dat", Verdict::Different).pAction, "OPEN"));

    CHECK(NotAnAsset("saves/auto.sav") != nullptr);
    CHECK(NotAnAsset("jk2config.cfg") != nullptr);
    CHECK(NotAnAsset("ext_data/a.cfg") == nullptr);
    CHECK(NotAnAsset("jagamex86.dll") != nullptr);
    CHECK(NotAnAsset("maps/mp/ffa1.bsp") != nullptr);
    CHECK(NotAnAsset("maps/ffa_bespin.bsp") != nullptr);
    CHECK(NotAnAsset("models/flags/r_flag.md3") != nullptr);
    CHECK(NotAnAsset("models/players/flag/x.md3") == nullptr);
    CHECK(NotAnAsset("gfx/hud/mpi_rflag_x.tga") != nullptr);
    CHECK(NotAnAsset("ui/assets/statusbar/flag_capture.jpg") != nullptr);
    CHECK(NotAnAsset("gfx/hud/mpi_jlight.jpg") != nullptr);
    CHECK(NotAnAsset("gfx/hud/health.tga") == nullptr);
    CHECK(NotAnAsset("maps/kejim_post.bsp") == nullptr);
    CHECK(NotAnAsset("levelshots/ffa_bespin.jpg") != nullptr);
    // Multiplayer's models and skins, thrown out by the owner on 25.09.
    CHECK(NotAnAsset("models/map_objects/mp/force_boon.md3") != nullptr);
    CHECK(NotAnAsset("models/map_objects/mp/force_push.jpg") == nullptr); // Outcast's holocron draws it
    CHECK(NotAnAsset("models/map_objects/mp/force_boon.jpg") != nullptr); // only the thrown-out model
    CHECK(NotAnAsset("models/map_objects/mp/mp.gla") != nullptr);
    CHECK(NotAnAsset("models/map_objects/korriban/statue_guard.md3") != nullptr);
    CHECK(NotAnAsset("models/map_objects/korriban/statue_guard_1.md3") != nullptr);
    CHECK(NotAnAsset("models/map_objects/korriban/statue_guard_broken.md3") != nullptr);
    CHECK(NotAnAsset("models/map_objects/korriban/statue_guard.jpg") == nullptr);
    CHECK(NotAnAsset("models/map_objects/korriban/statue_guard_head.md3") == nullptr);
    CHECK(NotAnAsset("models/players/kyle/model_red.skin") != nullptr);
    CHECK(NotAnAsset("models/players/jan/model_siege.skin") != nullptr);
    CHECK(NotAnAsset("models/players/morgan/model_default_mp.skin") != nullptr);
    CHECK(NotAnAsset("models/players/cultist/model_red.skin") == nullptr);
    CHECK(NotAnAsset("models/players/swoop/model_blue.skin") == nullptr);
    CHECK(NotAnAsset("models/players/kyle/model_default.skin") == nullptr);
    // The retail fonts, and what only multiplayer names (the owner, 25.09).
    CHECK(NotAnAsset("fonts/ergoec.png") != nullptr);
    CHECK(NotAnAsset("levelshots/mp/ffa1.jpg") != nullptr);
    CHECK(NotAnAsset("levelshots/kejim_post.jpg") != nullptr);
    CHECK(NotAnAsset("textures/bounty/wall1.jpg") != nullptr);
    CHECK(NotAnAsset("textures/bounty/wall1.tga") != nullptr);
    CHECK(NotAnAsset("gfx/menus/menu_blendbox_extended") != nullptr);
    CHECK(NotAnAsset("textures/bounty/wall1") == nullptr); // the name alone is a material's
    CHECK(NotAnAsset("models/players/kyle/icon_default.jpg") != nullptr);
    CHECK(NotAnAsset("models/players/jedi_hm/icon_head_a1.jpg") == nullptr);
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
    r.action = "PER-MATERIAL";
    CHECK(Place("a", true, true, &r, out, err) && out.size() == 2);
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

// ---------------------------------------------------------------------------
// Pictures (slice 1).

std::vector<uint8_t> TgaHeader(int type, int bpp, int w, int h, bool bTop, int idLen)
{
    std::vector<uint8_t> b(18, 0);
    b[0] = (uint8_t)idLen;
    b[2] = (uint8_t)type;
    b[12] = (uint8_t)w;
    b[14] = (uint8_t)h;
    b[16] = (uint8_t)bpp;
    b[17] = (uint8_t)((bpp == 32 ? 8 : 0) | (bTop ? 0x20 : 0));
    for (int i = 0; i < idLen; i++)
        b.push_back('i');
    return b;
}

// The pixels of an encoded PNG, read back through zlib: filter byte 0 on
// every row, which is what EncodePng writes.
bool PngPixels(const std::vector<uint8_t>& png, uint32_t w, uint32_t h, int channels, std::vector<uint8_t>& out)
{
    size_t at = 8;
    std::vector<uint8_t> idat;
    while (at + 12 <= png.size())
    {
        const uint32_t len = (uint32_t)png[at] << 24 | (uint32_t)png[at + 1] << 16 | (uint32_t)png[at + 2] << 8 |
                             (uint32_t)png[at + 3];
        if (!memcmp(&png[at + 4], "IDAT", 4))
            idat.insert(idat.end(), png.begin() + (ptrdiff_t)(at + 8), png.begin() + (ptrdiff_t)(at + 8 + len));
        at += 12 + len;
    }
    const size_t stride = (size_t)w * (size_t)channels;
    std::vector<uint8_t> raw((stride + 1) * h);
    uLongf rawLen = (uLongf)raw.size();
    if (uncompress(raw.data(), &rawLen, idat.data(), (uLong)idat.size()) != Z_OK || rawLen != raw.size())
        return false;
    out.clear();
    for (uint32_t y = 0; y < h; y++)
    {
        if (raw[y * (stride + 1)] != 0)
            return false;
        out.insert(out.end(), raw.begin() + (ptrdiff_t)(y * (stride + 1) + 1),
                   raw.begin() + (ptrdiff_t)((y + 1) * (stride + 1)));
    }
    return true;
}

void TestImages()
{
    std::string err;
    Image img;

    // 24 bit, uncompressed, bottom-up: the first row in the file is the
    // bottom row of the picture, and BGR becomes RGB.
    std::vector<uint8_t> t = TgaHeader(2, 24, 2, 2, false, 3);
    const uint8_t rows24[] = {1, 2, 3, 4, 5, 6, /* bottom */ 7, 8, 9, 10, 11, 12 /* top */};
    t.insert(t.end(), rows24, rows24 + sizeof(rows24));
    CHECK(DecodeTga(t.data(), t.size(), img, err));
    CHECK(img.width == 2 && img.height == 2 && img.channels == 3);
    const uint8_t want24[] = {9, 8, 7, 12, 11, 10, 3, 2, 1, 6, 5, 4};
    CHECK(img.pixels == std::vector<uint8_t>(want24, want24 + sizeof(want24)));

    // 32 bit, run-length, top-down: a run of three and a raw packet of one.
    t = TgaHeader(10, 32, 2, 2, true, 0);
    const uint8_t rle[] = {0x82, 10, 20, 30, 40, 0x00, 50, 60, 70, 80};
    t.insert(t.end(), rle, rle + sizeof(rle));
    CHECK(DecodeTga(t.data(), t.size(), img, err));
    const uint8_t want32[] = {30, 20, 10, 40, 30, 20, 10, 40, 30, 20, 10, 40, 70, 60, 50, 80};
    CHECK(img.channels == 4 && img.pixels == std::vector<uint8_t>(want32, want32 + sizeof(want32)));
    CHECK(!DropOpaqueAlpha(img) && img.channels == 4);
    const Image rgba = img; // the refusals below reset img

    // Refused: a run past the picture, a file that ends early, the kinds no
    // retail TGA is.
    t = TgaHeader(10, 32, 2, 2, true, 0);
    const uint8_t over[] = {0x84, 1, 2, 3, 4};
    t.insert(t.end(), over, over + sizeof(over));
    CHECK(!DecodeTga(t.data(), t.size(), img, err) && err.find("past") != std::string::npos);
    t = TgaHeader(2, 24, 4, 4, false, 0);
    CHECK(!DecodeTga(t.data(), t.size(), img, err));
    t = TgaHeader(1, 8, 2, 2, false, 0);
    t[1] = 1;
    CHECK(!DecodeTga(t.data(), t.size(), img, err));
    t = TgaHeader(2, 16, 2, 2, false, 0);
    t.resize(t.size() + 8);
    CHECK(!DecodeTga(t.data(), t.size(), img, err));
    t = TgaHeader(3, 8, 2, 2, false, 0);
    t.resize(t.size() + 4);
    CHECK(!DecodeTga(t.data(), t.size(), img, err));
    CHECK(!DecodeTga(t.data(), 10, img, err));

    // Opaque alpha goes, and the colour stays.
    Image op;
    op.width = 2;
    op.height = 1;
    op.channels = 4;
    op.pixels = {1, 2, 3, 255, 4, 5, 6, 255};
    CHECK(DropOpaqueAlpha(op) && op.channels == 3 && op.pixels == std::vector<uint8_t>({1, 2, 3, 4, 5, 6}));

    // A PNG that reads back to the same pixels, RGB and RGBA.
    uint32_t w = 0, h = 0;
    std::vector<uint8_t> png = EncodePng(op), back;
    CHECK(LooksLikePng(png.data(), png.size(), &w, &h) && w == 2 && h == 1);
    CHECK(PngPixels(png, 2, 1, 3, back) && back == op.pixels);
    png = EncodePng(rgba);
    CHECK(png[8 + 4 + 4 + 9] == 6); // colour type RGBA
    CHECK(PngPixels(png, 2, 2, 4, back) && back == rgba.pixels);
    CHECK(!LooksLikePng(t.data(), t.size(), nullptr, nullptr));
    const uint8_t jpg[] = {0xff, 0xd8, 0xff, 0xe0, 0, 16};
    CHECK(LooksLikeJpeg(jpg, sizeof(jpg)));
    CHECK(!LooksLikeJpeg(png.data(), png.size()));
}

// ---------------------------------------------------------------------------
// Sounds (owner's rule, 24.09).

// An .mp3 of `frames` MPEG-1 layer III frames at 44.1 kHz and 128 kbps, the
// frame bodies filled with `fill`, with an ID3v2 tag in front when `tag` is
// not empty.
std::vector<uint8_t> Mp3(int frames, uint8_t fill, const std::string& tag)
{
    std::vector<uint8_t> b;
    if (!tag.empty())
    {
        const uint8_t head[10] = {'I', 'D', '3', 3, 0, 0, 0, 0, 0, (uint8_t)tag.size()};
        b.insert(b.end(), head, head + 10);
        b.insert(b.end(), tag.begin(), tag.end());
    }
    const size_t len = 144 * 128000 / 44100; // 417
    for (int f = 0; f < frames; f++)
    {
        const uint8_t hdr[4] = {0xff, 0xfb, 0x90, 0x00};
        b.insert(b.end(), hdr, hdr + 4);
        b.insert(b.end(), len - 4, fill);
    }
    return b;
}

void TestSounds()
{
    std::string detail;
    // The tags differ, the audio is the same.
    CHECK(CompareSound("a.mp3", Mp3(10, 1, "old"), Mp3(10, 1, "a newer tag"), &detail) == SoundMatch::TagsOnly);
    // Same length, other bytes; and another length.
    CHECK(CompareSound("a.mp3", Mp3(10, 1, ""), Mp3(10, 2, ""), &detail) == SoundMatch::SameLength);
    CHECK(CompareSound("a.mp3", Mp3(10, 1, ""), Mp3(30, 1, ""), &detail) == SoundMatch::OtherLength);
    CHECK(detail.find("JO 0.261") != std::string::npos);
    CHECK(CompareSound("a.mp3", Bytes("not audio"), Mp3(3, 1, ""), &detail) == SoundMatch::Unread);

    Diff d = Describe("sound/a.mp3", Mp3(10, 1, "x"), Mp3(10, 1, "yy"));
    CHECK(d.category == "sound: tags only");
    CHECK(!strcmp(Rule("sound/a.mp3", Verdict::Different, d.category).pAction, "MERGE"));
    CHECK(!strcmp(Rule("sound/a.mp3", Verdict::Different, "sound: same length").pAction, "MERGE-PICK(ja)"));
    CHECK(!strcmp(Rule("sound/a.mp3", Verdict::Different, "sound: other length").pAction, "KEEP-BOTH"));
    CHECK(!strcmp(Rule("sound/a.mp3", Verdict::Different, "sound: unread").pAction, "OPEN"));

    // Only English speech is taken (DF-Shared-Formats section 2), and audio/video/desktop.ini
    // are not migrated into data/ (owner 26.10-28.10 / MIG-17).
    CHECK(NotAnAsset("sound/chr_d/kyle/a.mp3") != nullptr);
    CHECK(NotAnAsset("sound/chr_f/kyle/a.mp3") != nullptr);
    CHECK(NotAnAsset("sound/chars/kyle/a.mp3") != nullptr);
    CHECK(NotAnAsset("sound/effects/beep.wav") != nullptr);
    CHECK(NotAnAsset("video/ja01.roq") != nullptr);
    CHECK(NotAnAsset("video/new/ja01.mov") != nullptr);
    CHECK(NotAnAsset("video/new/foo/desktop.ini") != nullptr);
}

// ---------------------------------------------------------------------------
// Materials (slice 1): .shader -> .dfm.

void TestMaterials()
{
    const char* pShader =
        "// a comment\n"
        "textures/Kejim/Floor1\n"
        "{\n"
        "\tqer_editorimage textures/kejim/floor1.tga\n"
        "\tsurfaceparm metalsteps\n"
        "\tq3map_surfacelight 2000 /* inline */\n"
        "\tcull twosided\n"
        "\tnomipmaps\n"
        "\t{\n"
        "\t\tmap $lightmap\n"
        "\t}\n"
        "\t{ map \"textures/kejim/Floor1.TGA\"\n"
        "\t\tblendFunc GL_DST_COLOR GL_ZERO\n"
        "\t\trgbGen wave sin 0.5 0.5 0 1\n"
        "\t\ttcMod scroll 0 1\n"
        "\t}\n"
        "\t{\n"
        "\t\tanimMap 8 textures/a/f1.jpg textures/a/f2.jpg\n"
        "\t\tblendFunc add\n"
        "\t\tfrobnicate 3\n"
        "\t}\n"
        "\tsort additive\n"
        "}\n"
        "gfx/sky\n"
        "{\n"
        "\tskyparms textures/skies/bespin 512 -\n"
        "}\n";
    std::vector<ShaderDef> defs;
    std::string err;
    CHECK(ParseShaderFile(pShader, defs, err));
    CHECK(defs.size() == 2 && defs[0].name == "textures/kejim/floor1" && defs[1].name == "gfx/sky");
    CHECK(defs.size() == 2 && defs[0].stageStarts.size() == 3);

    DfmStats stats;
    const std::string dfm = defs.empty() ? std::string() : ToDfm(defs[0], stats);
    CHECK(dfm == "@version 2\n"
                 "@kind dfm\n"
                 "material {\n"
                 "  surface: metalsteps\n"
                 "  bake: surfacelight 2000\n"
                 "  cull: none\n"
                 "  nomip: yes\n"
                 "  sort: additive\n"
                 "  stage0 {\n"
                 "    map: $lightmap\n"
                 "  }\n"
                 "  stage1 {\n"
                 "    map: textures/kejim/floor1\n"
                 "    blend: dst_color zero\n"
                 "    rgb: wave sin 0.5 0.5 0 1\n"
                 "    tcmod: scroll 0 1\n"
                 "  }\n"
                 "  stage2 {\n"
                 "    animmap: 8 textures/a/f1 textures/a/f2\n"
                 "    blend: one one\n"
                 "    frobnicate: 3\n"
                 "  }\n"
                 "}\n");
    CHECK(stats.dropped["qer_editorimage"] == 1 && stats.kept["stage frobnicate"] == 1);
    CHECK(defs.size() == 2 && ToDfm(defs[1], stats) == "@version 2\n@kind dfm\nmaterial {\n  sky: textures/skies/bespin 512 -\n}\n");

    // Refused: a brace with no name, a stage in a stage, a file that ends
    // inside a material, a closing brace with nothing open.
    CHECK(!ParseShaderFile("{ }", defs, err));
    CHECK(!ParseShaderFile("a { { { } } }", defs, err) && err.find("stage inside") != std::string::npos);
    CHECK(!ParseShaderFile("a {\n map x\n", defs, err));
    CHECK(!ParseShaderFile("a { } }", defs, err));
    // An empty stage is a stage, and a # line at the top is skipped.
    CHECK(ParseShaderFile("#define x\na\n{\n{\n}\n}\n", defs, err) && defs.size() == 1);
    CHECK(defs.size() == 1 && ToDfm(defs[0], stats) == "@version 2\n@kind dfm\nmaterial {\n  stage0 {\n  }\n}\n");

    CHECK(DfmPath("Textures/Kejim/Floor1") == "texture/kejim/floor1.dfm");
    CHECK(DfmPath("models/x/skin.tga") == "model/x/skin.dfm");
    CHECK(SingularDataPath("textures/a/b.png") == "texture/a/b.png");
    CHECK(SingularDataPath("models/players/kyle/model.glb") == "model/players/kyle/model.glb");
    CHECK(SingularDataPath("effects/bolt.efx") == "effect/bolt.efx");
    CHECK(SingularDataPath("scripts/foo.anim.glb") == "script/foo.anim.glb");
    CHECK(SingularDataPath("maps/kejim_post.bsp") == "level/kejim_post.bsp");
    CHECK(SingularLayerPath("shared/textures/a.png") == "shared/texture/a.png");
    CHECK(SingularLayerPath("ja/levelshots/yavin1.jpg") == "ja/levelshots/yavin1.jpg");
    CHECK(DfmPath("../evil").empty());
    CHECK(DfmPath("a b").empty());
}

// ---------------------------------------------------------------------------
// Models (slice 2): the readers. The census over both games' retail files is
// `df3migrate models`; here, the arithmetic and the refusals.

void Put32(std::vector<uint8_t>& b, size_t at, uint32_t v)
{
    if (b.size() < at + 4)
        b.resize(at + 4);
    memcpy(&b[at], &v, 4);
}

void PutF(std::vector<uint8_t>& b, size_t at, float v)
{
    uint32_t u;
    memcpy(&u, &v, 4);
    Put32(b, at, u);
}

void TestModels()
{
    std::string err;

    // The identity quaternion with no translation, as MC_UnCompressQuat reads
    // it: w = 1 is (1 + 2) * 16383, a zero component 2 * 16383, a zero
    // translation 512 * 64.
    const uint16_t ident[7] = {49149, 32766, 32766, 32766, 32768, 32768, 32768};
    Mat34 m;
    UnCompressQuat((const uint8_t*)ident, m);
    CHECK(fabs(m[0][0] - 1) < 1e-4 && fabs(m[1][1] - 1) < 1e-4 && fabs(m[2][2] - 1) < 1e-4);
    CHECK(fabs(m[0][1]) < 1e-4 && fabs(m[0][3]) < 1e-6 && fabs(m[2][3]) < 1e-6);
    const uint16_t moved[7] = {49149, 32766, 32766, 32766, 32768 + 64, 32768 - 128, 32768 + 32};
    UnCompressQuat((const uint8_t*)moved, m);
    CHECK(fabs(m[0][3] - 1) < 1e-6 && fabs(m[1][3] + 2) < 1e-6 && fabs(m[2][3] - 0.5) < 1e-6);

    // A scaled rotation and its inverse compose to the identity.
    const Mat34 a = {{0, -2, 0, 5}, {2, 0, 0, -3}, {0, 0, 2, 7}};
    Mat34 ia, id;
    Inverse34(a, ia);
    Mul34(a, ia, id);
    double worst = 0;
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            worst = std::max(worst, fabs((double)id[r][c] - (r == c ? 1.0 : 0.0)));
    CHECK(worst < 1e-5);

    // animation.cfg: comments, blank lines, a negative rate; and a bad line.
    std::vector<AnimCfgEntry> clips;
    CHECK(ParseAnimationCfg("// header\nBOTH_DEATH1 0 38 -1 20\n\nboth_walk1 38 16 0 -15 // back\n", clips, err));
    CHECK(clips.size() == 2 && clips[1].name == "BOTH_WALK1" && clips[1].first == 38 && clips[1].fps == -15.0f);
    CHECK(!ParseAnimationCfg("BOTH_DEATH1 0 38 -1\n", clips, err) && err.find("line 1") != std::string::npos);
    CHECK(!ParseAnimationCfg("BOTH_DEATH1 0 x -1 20\n", clips, err));

    // A one-frame .md3 with one tag and one triangle, built here.
    std::vector<uint8_t> md3(108 + 112 + 168, 0);
    Put32(md3, 0, ('3' << 24) + ('P' << 16) + ('D' << 8) + 'I');
    Put32(md3, 4, 15);
    Put32(md3, 76, 1); // frames
    Put32(md3, 80, 1); // tags
    Put32(md3, 84, 1); // surfaces
    Put32(md3, 96, 108);
    Put32(md3, 100, 108 + 112);
    memcpy(&md3[108], "tag_weapon", 10);
    PutF(md3, 108 + 64, 4.0f);
    const size_t s = 108 + 112;
    Put32(md3, s + 72, 1);   // frames
    Put32(md3, s + 76, 0);   // shaders
    Put32(md3, s + 80, 3);   // verts
    Put32(md3, s + 84, 1);   // triangles
    Put32(md3, s + 88, 108); // triangles at
    Put32(md3, s + 92, 108); // shaders at
    Put32(md3, s + 96, 120); // st at
    Put32(md3, s + 100, 144); // xyz at
    Put32(md3, s + 104, 168); // end
    Put32(md3, s + 108, 0);
    Put32(md3, s + 112, 1);
    Put32(md3, s + 116, 2);
    // Axial packed normals use /256.0 (matching tr_surface.cpp), not /255.0 (MIG-17):
    // vert 0: lat=0, lng=64 -> (+1, 0, 0)
    // vert 1: lat=64, lng=64 -> (0, +1, 0)
    // vert 2: lat=0, lng=128 -> (0, 0, -1)
    const int16_t xyz[12] = {64, 0, 0, (int16_t)((0 << 8) | 64),
                             0, 128, 0, (int16_t)((64 << 8) | 64),
                             0, 0, -64, (int16_t)((0 << 8) | 128)};
    memcpy(&md3[s + 144], xyz, sizeof(xyz));
    Md3 out;
    CHECK(ReadMd3(md3.data(), md3.size(), out, err));
    CHECK(out.tags.size() == 1 && out.tags[0][0].name == "tag_weapon" && out.tags[0][0].origin[0] == 4.0f);
    CHECK(out.surfaces.size() == 1 && out.surfaces[0].tris.size() == 3 && out.surfaces[0].xyz[0] == 1.0f &&
          out.surfaces[0].xyz[4] == 2.0f && out.surfaces[0].xyz[8] == -1.0f);
    CHECK(fabs(out.surfaces[0].normal[0] - 1.0f) < 1e-5f && fabs(out.surfaces[0].normal[1]) < 1e-5f &&
          fabs(out.surfaces[0].normal[2]) < 1e-5f);
    CHECK(fabs(out.surfaces[0].normal[3]) < 1e-5f && fabs(out.surfaces[0].normal[4] - 1.0f) < 1e-5f &&
          fabs(out.surfaces[0].normal[5]) < 1e-5f);
    CHECK(fabs(out.surfaces[0].normal[6]) < 1e-5f && fabs(out.surfaces[0].normal[7]) < 1e-5f &&
          fabs(out.surfaces[0].normal[8] + 1.0f) < 1e-5f);
    // The same with a triangle index past the vertices.
    Put32(md3, s + 116, 3);
    CHECK(!ReadMd3(md3.data(), md3.size(), out, err) && err.find("triangle") != std::string::npos);

    // Not the file each reader reads.
    Glm glm;
    Gla gla;
    CHECK(!ReadGlm(md3.data(), md3.size(), glm, err));
    CHECK(!ReadGla(md3.data(), md3.size(), gla, err));
    CHECK(!ReadMd3(md3.data(), 20, out, err));
}

// The JSON chunk of a .glb, when the frame around it is what glTF 2.0 says:
// the magic, version 2, the whole length, a JSON chunk padded to four.
std::string GlbJson(const std::vector<uint8_t>& glb)
{
    if (glb.size() < 20 || memcmp(glb.data(), "glTF", 4))
        return "";
    uint32_t ver, total, jl, jt;
    memcpy(&ver, &glb[4], 4);
    memcpy(&total, &glb[8], 4);
    memcpy(&jl, &glb[12], 4);
    memcpy(&jt, &glb[16], 4);
    if (ver != 2 || total != glb.size() || jt != 0x4E4F534A || jl % 4 || 20 + (size_t)jl > glb.size())
        return "";
    return std::string((const char*)&glb[20], jl);
}

bool Has(const std::string& s, const char* p)
{
    return s.find(p) != std::string::npos;
}

// One triangle, clockwise about its normal as the retail meshes are, and a tag.
Md3 TriangleMd3(int frames)
{
    Md3 m;
    m.name = "tri";
    m.numFrames = frames;
    Md3Surface s;
    s.name = "body";
    s.shaders = {"Models/Test/Body.TGA"};
    s.numVerts = 3;
    s.tris = {0, 1, 2};
    s.st = {0, 0, 1, 0, 0, 1};
    for (int f = 0; f < frames; f++)
    {
        const float xyz[9] = {0, 0, 0, 10, 0, 0, 0, 10, 0};
        s.xyz.insert(s.xyz.end(), xyz, xyz + 9);
        for (int v = 0; v < 3; v++)
            s.normal.insert(s.normal.end(), {0.0f, 0.0f, -1.0f});
        Md3Tag t;
        t.name = "tag_barrel";
        t.origin[0] = 4;
        t.origin[1] = t.origin[2] = 0;
        for (int i = 0; i < 3; i++)
            for (int k = 0; k < 3; k++)
                t.axis[i][k] = i == k ? 1.0f : 0.0f;
        m.tags.push_back({t});
    }
    m.surfaces.push_back(s);
    return m;
}

void TestGltf()
{
    // Axes and units: the game's (x forward, y left, z up) is glTF's (Z, X, Y).
    const double p[3] = {1, 2, 3};
    double g[3];
    PointToGltf(p, g);
    CHECK(fabs(g[0] - 2 * kMetresPerUnit) < 1e-12 && fabs(g[1] - 3 * kMetresPerUnit) < 1e-12 &&
          fabs(g[2] - 1 * kMetresPerUnit) < 1e-12);
    DirToGltf(p, g);
    CHECK(g[0] == 2 && g[1] == 3 && g[2] == 1);
    // Ghoul2 faces -y with x on its left: glTF (x, z, -y).
    DirToGltf(p, g, ModelSpace::G2);
    CHECK(g[0] == 1 && g[1] == 3 && g[2] == -2);
    CHECK(MaterialName("Models\\Weapons2\\Blaster.TGA") == "models/weapons2/blaster");
    CHECK(MaterialName("textures/a.b/c") == "textures/a.b/c");

    // The fit finds a known move: 30 degrees about z, scale 1.5, (1, 2, 3).
    const float a[15] = {0, 0, 0, 4, 0, 0, 0, 3, 0, 0, 0, 2, 1, 1, 1};
    float b[15];
    const double c = sqrt(3.0) / 2, s = 0.5;
    for (int i = 0; i < 5; i++)
    {
        const float* q = &a[i * 3];
        b[i * 3 + 0] = (float)(1.5 * (c * q[0] - s * q[1]) + 1);
        b[i * 3 + 1] = (float)(1.5 * (s * q[0] + c * q[1]) + 2);
        b[i * 3 + 2] = (float)(1.5 * q[2] + 3);
    }
    double R[3][3], scale, t[3];
    CHECK(FitSimilarity(a, b, 5, R, scale, t) < 1e-5);
    CHECK(fabs(scale - 1.5) < 1e-6 && fabs(R[0][0] - c) < 1e-6 && fabs(R[1][0] - s) < 1e-6 && fabs(R[2][2] - 1) < 1e-6);
    CHECK(fabs(t[0] - 1) < 1e-5 && fabs(t[1] - 2) < 1e-5 && fabs(t[2] - 3) < 1e-5);
    // A bent copy does not fit.
    b[3] += 2;
    CHECK(FitSimilarity(a, b, 5, R, scale, t) > 0.5);

    const ResolveMaterial resolve = [](const std::string& shader) {
        ModelMaterial m;
        m.name = MaterialName(shader);
        m.uri = "body.png";
        return m;
    };
    std::vector<uint8_t> glb;
    ModelReport rep;
    std::string err;

    // One frame: a still model, the triangle reversed to counter-clockwise.
    CHECK(Md3ToGlb(TriangleMd3(1), "tri", resolve, glb, rep, err));
    CHECK(rep.kind == "md3 still" && rep.triangles == 1 && rep.againstNormals == 0);
    std::string json = GlbJson(glb);
    CHECK(Has(json, "\"name\":\"tag_barrel\"") && Has(json, "\"df3_material\":\"models/test/body\"") &&
          Has(json, "\"uri\":\"body.png\"") && Has(json, "\"version\":\"2.0\""));
    CHECK(!Has(json, "\"animations\"") && !Has(json, "\"skins\""));

    // The surface moves as a whole: a joint and a clip.
    Md3 moved = TriangleMd3(2);
    for (int v = 0; v < 3; v++)
        moved.surfaces[0].xyz[9 + v * 3 + 2] += 8;
    CHECK(Md3ToGlb(moved, "tri", resolve, glb, rep, err));
    CHECK(rep.kind == "md3 rigid parts" && rep.worstFit < 1e-4);
    json = GlbJson(glb);
    CHECK(Has(json, "\"skins\"") && Has(json, "\"animations\"") && Has(json, "\"JOINTS_0\"") &&
          Has(json, "\"df3_seconds_per_frame\":0.1"));

    // Only the tag moves: a clip, no skeleton.
    Md3 tagged = TriangleMd3(2);
    tagged.tags[1][0].origin[2] = 5;
    CHECK(Md3ToGlb(tagged, "tri", resolve, glb, rep, err));
    CHECK(rep.kind == "md3 tags only");
    json = GlbJson(glb);
    CHECK(Has(json, "\"animations\"") && !Has(json, "\"skins\""));

    // One vertex moves alone: the surface deforms, and waits.
    Md3 bent = TriangleMd3(2);
    bent.surfaces[0].xyz[9 + 2] += 3;
    CHECK(!Md3ToGlb(bent, "tri", resolve, glb, rep, err) && rep.kind == "md3 deforming" && Has(err, "body"));

    // .glm: only *default, a file an LOD, the hierarchy kept, a loop refused.
    Glm glm;
    glm.animName = "models/players/_humanoid/_humanoid";
    CHECK(!IsDefaultSkeleton(glm) && !GlmDefaultToGlb(glm, 0, "hilt", resolve, glb, rep, err));
    glm.animName = "*default";
    glm.numBones = 1;
    GlmSurfaceInfo top, blade;
    top.name = "hilt";
    top.shader = "models/weapons2/saber/saber_w";
    top.children = {1};
    blade.name = "*blade1";
    blade.flags = 1;
    blade.parent = 0;
    glm.surfaces = {top, blade};
    GlmSurface mesh;
    for (int v = 0; v < 3; v++)
    {
        GlmVertex gv = {};
        gv.pos[0] = (float)(v == 1) * 10;
        gv.pos[1] = (float)(v == 2) * 10;
        gv.normal[2] = -1;
        gv.numWeights = 1;
        gv.weight[0] = 1;
        mesh.verts.push_back(gv);
    }
    mesh.tris = {0, 1, 2};
    glm.lods = {{mesh, mesh}};
    CHECK(GlmDefaultToGlb(glm, 0, "hilt", resolve, glb, rep, err));
    CHECK(rep.kind == "glm *default" && rep.triangles == 2 && rep.againstNormals == 0);
    json = GlbJson(glb);
    CHECK(Has(json, "\"df3_lod\":0") && Has(json, "\"df3_bolt\":true") && Has(json, "\"children\":[2]"));
    CHECK(!GlmDefaultToGlb(glm, 1, "hilt", resolve, glb, rep, err));
    glm.surfaces[1].children = {0};
    CHECK(!GlmDefaultToGlb(glm, 0, "hilt", resolve, glb, rep, err));
}

// A 14-byte compressed bone as MC_UnCompressQuat reads it: w x y z, then the
// translation.
void PutCompBone(std::vector<uint8_t>& pool, const float q[4], const float t[3])
{
    uint16_t v[7];
    for (int i = 0; i < 4; i++)
        v[i] = (uint16_t)lrintf((q[i] + 2.0f) * 16383.0f);
    for (int i = 0; i < 3; i++)
        v[4 + i] = (uint16_t)lrintf((t[i] + 512.0f) * 64.0f);
    const uint8_t* p = (const uint8_t*)v;
    pool.insert(pool.end(), p, p + 14);
}

void Translate34(Mat34 m, float x, float y, float z)
{
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            m[r][c] = r == c ? 1.0f : 0.0f;
    m[0][3] = x;
    m[1][3] = y;
    m[2][3] = z;
}

void TestGltfSkinned()
{
    // Two bones, the second the first's child; two frames: the rest, then
    // the root one unit up.
    Gla gla;
    gla.name = "x";
    gla.scale = 1;
    gla.numFrames = 2;
    GlaBone root, arm;
    root.name = "root";
    Translate34(root.basePose, 0, 0, 10);
    Translate34(root.basePoseInv, 0, 0, -10);
    arm.name = "arm";
    arm.parent = 0;
    Translate34(arm.basePose, 5, 0, 10);
    Translate34(arm.basePoseInv, -5, 0, -10);
    gla.bones = {root, arm};
    const float qi[4] = {1, 0, 0, 0}, t0[3] = {0, 0, 0}, t1[3] = {0, 0, 1};
    PutCompBone(gla.pool, qi, t0);
    PutCompBone(gla.pool, qi, t1);
    gla.index = {0, 0, 1, 0};

    std::vector<GlaClip> clips;
    std::string err;
    CHECK(ClipsOf(gla, {}, "x", clips, err) && clips.size() == 1 && clips[0].count == 2 && clips[0].bAssumedFps);
    std::vector<AnimCfgEntry> cfg(2);
    cfg[0].name = "BACKWARDS";
    cfg[0].count = 2;
    cfg[0].fps = -10;
    cfg[1].name = "NOTHING"; // no frames: left out
    CHECK(ClipsOf(gla, cfg, "x", clips, err) && clips.size() == 1 && clips[0].fps == -10);
    cfg[1].first = 1;
    cfg[1].count = 5;
    CHECK(!ClipsOf(gla, cfg, "x", clips, err) && Has(err, "NOTHING"));
    cfg.pop_back();
    CHECK(ClipsOf(gla, cfg, "x", clips, err));

    Glm glm;
    glm.animName = "models/x/x";
    glm.numBones = 2;
    GlmSurfaceInfo body;
    body.name = "body";
    body.shader = "models/x/body";
    glm.surfaces = {body};
    GlmSurface mesh;
    mesh.boneRefs = {0, 1};
    for (int v = 0; v < 3; v++)
    {
        GlmVertex gv = {};
        gv.pos[0] = (float)(v == 1) * 10;
        gv.pos[1] = (float)(v == 2) * 10;
        gv.normal[2] = -1;
        gv.numWeights = v == 2 ? 2 : 1;
        gv.bone[0] = (uint8_t)(v == 1);
        gv.bone[1] = 1;
        gv.weight[0] = v == 2 ? 0.5f : 1.0f;
        gv.weight[1] = v == 2 ? 0.5f : 0.0f;
        mesh.verts.push_back(gv);
    }
    mesh.tris = {0, 1, 2};
    glm.lods = {{mesh}};
    const ResolveMaterial resolve = [](const std::string& shader) {
        ModelMaterial m;
        m.name = MaterialName(shader);
        return m;
    };
    std::vector<uint8_t> glb;
    ModelReport rep;

    // The model: rest pose, weights, no clip.
    CHECK(GlmSkinnedToGlb(&glm, 0, gla, "x", resolve, {}, "models/x/x.glm", "models/x/x.gla", glb, rep, err));
    CHECK(rep.kind == "glm own skeleton" && rep.worstDecompose < 1e-6 && rep.keys == 0 && rep.againstNormals == 0);
    std::string json = GlbJson(glb);
    CHECK(Has(json, "\"inverseBindMatrices\"") && Has(json, "\"WEIGHTS_0\"") && Has(json, "\"name\":\"arm\"") &&
          Has(json, "\"df3_gla\":\"models/x/x.gla\"") && !Has(json, "\"animations\""));

    // The clips' file: the same, and a key a bone a frame.
    CHECK(GlmSkinnedToGlb(&glm, 0, gla, "x", resolve, clips, "models/x/x.glm", "models/x/x.gla", glb, rep, err));
    CHECK(rep.keys == 4);
    json = GlbJson(glb);
    CHECK(Has(json, "\"name\":\"BACKWARDS\"") && Has(json, "\"df3_fps\":-10") && Has(json, "\"animations\""));

    // No model on it: the skeleton alone.
    CHECK(GlmSkinnedToGlb(nullptr, 0, gla, "x", resolve, clips, "", "models/x/x.gla", glb, rep, err));
    CHECK(rep.kind == "gla, no model" && !Has(GlbJson(glb), "\"meshes\""));

    // Refused: a model that counts other bones, a skeleton with a loop.
    glm.numBones = 3;
    CHECK(!GlmSkinnedToGlb(&glm, 0, gla, "x", resolve, {}, "", "", glb, rep, err));
    glm.numBones = 2;
    gla.bones[0].parent = 1;
    CHECK(!GlmSkinnedToGlb(&glm, 0, gla, "x", resolve, {}, "", "", glb, rep, err) && Has(err, "loop"));
}

void TestHumanoid()
{
    // Mixamo's names where Mixamo has the bone; the retail name otherwise.
    CHECK(HumanoidName("pelvis") == "Hips" && HumanoidName("thoracic") == "Spine2");
    CHECK(HumanoidName("cranium") == "Head" && HumanoidName("jaw") == "Jaw");
    CHECK(HumanoidName("l_d3_j2") == "LeftHandMiddle2" && HumanoidName("r_d5_j3") == "RightHandPinky3");
    CHECK(HumanoidName("l_d1_j1") == "LeftHandThumb1" && HumanoidName("rtarsal") == "RightToeBase");
    CHECK(HumanoidName("lfemurYZ") == "LeftUpLeg" && HumanoidName("RFEMURYZ") == "RightUpLeg");
    CHECK(HumanoidName("lhumerusX") == "lhumerusX" && HumanoidName("mc7") == "mc7");
    CHECK(HumanoidName("nosuch").empty());

    // Every bone of the 75 must come from a retail skeleton.
    Gla part;
    GlaBone pelvis;
    pelvis.name = "pelvis";
    Translate34(pelvis.basePose, 0, 0, 36);
    Translate34(pelvis.basePoseInv, 0, 0, -36);
    part.bones = {pelvis};
    Gla out;
    std::string err;
    CHECK(!BuildHumanoid({&part}, out, err) && Has(err, "model_root"));

    // Two skeletons placing a shared bone differently are refused.
    Gla root1, root2;
    GlaBone r;
    r.name = "model_root";
    Translate34(r.basePose, 0, 0, 0);
    Translate34(r.basePoseInv, 0, 0, 0);
    root1.bones = {r};
    r.basePose[2][3] = 1;
    root2.bones = {r};
    CHECK(!BuildHumanoid({&root1, &root2}, out, err) && Has(err, "differently"));

    // A model's bone references are renamed to the humanoid's indices; a bone
    // that is none of the 75 is refused.
    Gla own;
    GlaBone b0, b1;
    b0.name = "pelvis";
    b1.name = "l_d3_j2";
    own.bones = {b0, b1};
    Gla hum;
    GlaBone h;
    for (const char* n : {"model_root", "Hips", "LeftHandMiddle2"})
    {
        h.name = n;
        hum.bones.push_back(h);
    }
    Glm glm;
    glm.numBones = 2;
    GlmSurface s;
    s.boneRefs = {1, 0};
    glm.lods = {{s}};
    Glm mapped;
    CHECK(RemapToHumanoid(glm, own, hum, mapped, err) && mapped.numBones == 3 &&
          mapped.lods[0][0].boneRefs == std::vector<int>({2, 1}));
    own.bones[1].name = "tail_of_something";
    CHECK(!RemapToHumanoid(glm, own, hum, mapped, err) && Has(err, "tail_of_something"));
}

void TestTPose()
{
    // Arms hanging 45 degrees down from shoulders at z 54; the spine stays.
    Gla h;
    auto bone = [&](const char* name, int parent, float x, float y, float z) {
        GlaBone b;
        b.name = name;
        b.parent = parent;
        Translate34(b.basePose, x, y, z);
        Translate34(b.basePoseInv, -x, -y, -z);
        h.bones.push_back(b);
    };
    bone("model_root", -1, 0, 0, 0);
    bone("Spine2", 0, 0, 0, 50);
    bone("LeftArm", 1, 5, 0, 54);
    bone("LeftHand", 2, 15, 0, 44);
    bone("RightArm", 1, -5, 0, 54);
    bone("RightHand", 4, -15, 0, 44);
    Gla t;
    double degrees = 0;
    std::string err;
    CHECK(TPoseHumanoid(h, t, degrees, err) && fabs(degrees - 45) < 1e-4);
    const float d = 10 * sqrtf(2);
    CHECK(fabs(t.bones[3].basePose[0][3] - (5 + d)) < 1e-4 && fabs(t.bones[3].basePose[2][3] - 54) < 1e-4);
    CHECK(fabs(t.bones[5].basePose[0][3] + (5 + d)) < 1e-4 && fabs(t.bones[5].basePose[2][3] - 54) < 1e-4);
    CHECK(t.bones[1].basePose[2][3] == 50 && t.bones[2].basePose[0][3] == 5); // spine and shoulder joint stay
    // The inverse follows the pose.
    Mat34 id;
    Mul34(t.bones[3].basePose, t.bones[3].basePoseInv, id);
    CHECK(fabs(id[0][0] - 1) < 1e-5 && fabs(id[0][3]) < 1e-4 && fabs(id[2][3]) < 1e-4);

    // A vertex on the hand goes with it; one half on the hand, half on the
    // spine, halfway.
    Glm glm;
    glm.numBones = 6;
    GlmSurface s;
    s.boneRefs = {3, 1};
    GlmVertex v = {};
    v.pos[0] = 15;
    v.pos[2] = 44;
    v.normal[2] = 1;
    v.numWeights = 1;
    v.bone[0] = 0;
    v.weight[0] = 1;
    s.verts.push_back(v);
    v.numWeights = 2;
    v.bone[1] = 1;
    v.weight[0] = v.weight[1] = 0.5f;
    s.verts.push_back(v);
    glm.lods = {{s}};
    ReposeGlm(glm, h, t);
    const GlmVertex& a = glm.lods[0][0].verts[0];
    const GlmVertex& b = glm.lods[0][0].verts[1];
    CHECK(fabs(a.pos[0] - (5 + d)) < 1e-4 && fabs(a.pos[2] - 54) < 1e-4);
    CHECK(fabs(b.pos[0] - (15 + 5 + d) / 2) < 1e-4 && fabs(b.pos[2] - (44 + 54) / 2.0f) < 1e-4);
    CHECK(fabs(a.normal[0] * a.normal[0] + a.normal[1] * a.normal[1] + a.normal[2] * a.normal[2] - 1) < 1e-5);
}

void TestForeignClips()
{
    // A retail skeleton of two bones (model_root, pelvis) with two frames, its
    // clip carried onto a three-joint humanoid-like skeleton: model_root and
    // Hips are driven, LeftHand is led by its neighbours (no channel).
    Gla from;
    from.numFrames = 2;
    GlaBone r, p;
    r.name = "model_root";
    Translate34(r.basePose, 0, 0, 0);
    Translate34(r.basePoseInv, 0, 0, 0);
    p.name = "pelvis";
    p.parent = 0;
    Translate34(p.basePose, 0, 0, 40); // a level's skeleton: placed apart, not used
    Translate34(p.basePoseInv, 0, 0, -40);
    from.bones = {r, p};
    const float qi[4] = {1, 0, 0, 0}, t0[3] = {0, 0, 0}, t1[3] = {0, 0, 2};
    PutCompBone(from.pool, qi, t0);
    PutCompBone(from.pool, qi, t1);
    from.index = {0, 0, 0, 1};

    Gla to;
    GlaBone a, b, c;
    a.name = "model_root";
    Translate34(a.basePose, 0, 0, 0);
    Translate34(a.basePoseInv, 0, 0, 0);
    b.name = "Hips";
    b.parent = 0;
    Translate34(b.basePose, 0, 0, 36);
    Translate34(b.basePoseInv, 0, 0, -36);
    c.name = "LeftHand";
    c.parent = 1;
    Translate34(c.basePose, 20, 0, 54);
    Translate34(c.basePoseInv, -20, 0, -54);
    to.bones = {a, b, c};

    ForeignClips fc;
    fc.gla = &from;
    fc.prefix = "lvl/";
    fc.glaPath = "models/players/_humanoid_lvl/_humanoid_lvl.gla";
    fc.game = "ja";
    fc.bind = &to;
    GlaClip clip;
    clip.name = "WALK";
    clip.count = 2;
    clip.fps = 20;
    fc.clips = {clip};
    const std::vector<ForeignClips> sources = {fc};
    const ResolveMaterial resolve = [](const std::string& shader) {
        ModelMaterial m;
        m.name = MaterialName(shader);
        return m;
    };
    std::vector<uint8_t> glb;
    ModelReport rep;
    std::string err;
    CHECK(GlmSkinnedToGlb(nullptr, 0, to, "h", resolve, {}, "", fc.glaPath, glb, rep, err, &sources));
    CHECK(rep.keys == 4 && rep.worstDecompose < 1e-5);
    const std::string json = GlbJson(glb);
    CHECK(Has(json, "\"name\":\"lvl/WALK\"") && Has(json, "\"df3_game\":\"ja\""));
    size_t n = 0;
    for (size_t at = json.find("\"path\":\"translation\""); at != std::string::npos;
         at = json.find("\"path\":\"translation\"", at + 1))
        n++;
    CHECK(n == 2); // model_root and Hips; LeftHand is led by its neighbours

    // A clip past the frames is refused, with the skeleton's name.
    std::vector<ForeignClips> bad = sources;
    bad[0].clips[0].count = 5;
    CHECK(!GlmSkinnedToGlb(nullptr, 0, to, "h", resolve, {}, "", fc.glaPath, glb, rep, err, &bad) &&
          Has(err, "_humanoid_lvl"));

    // No rest to move from is refused too.
    bad = sources;
    bad[0].bind = nullptr;
    CHECK(!GlmSkinnedToGlb(nullptr, 0, to, "h", resolve, {}, "", fc.glaPath, glb, rep, err, &bad) &&
          Has(err, "no rest"));

    // Foreign clip whose bones do not match any bone in target must not emit
    // invalid empty channels/samplers or zero-length bufferViews (MIG-17).
    Gla foreignNone = from;
    for (GlaBone& b : foreignNone.bones)
        b.name = "unmatched_" + b.name;
    std::vector<ForeignClips> unmatched = sources;
    unmatched[0].gla = &foreignNone;
    CHECK(GlmSkinnedToGlb(nullptr, 0, to, "h", resolve, {}, "", fc.glaPath, glb, rep, err, &unmatched));
    const std::string emptyJson = GlbJson(glb);
    CHECK(!Has(emptyJson, "\"channels\":[]") && !Has(emptyJson, "\"samplers\":[]"));
    CHECK(!Has(emptyJson, "\"byteLength\":0") && !Has(emptyJson, "\"count\":0"));

    // Valid UTF-8 in names must survive Str() verbatim rather than \u00XX mojibake (MIG-17).
    Md3 utf8Md3 = TriangleMd3(1);
    std::vector<uint8_t> utf8Glb;
    CHECK(Md3ToGlb(utf8Md3, "\xd0\xbc\xd0\xb5\xd1\x87", resolve, utf8Glb, rep, err));
    const std::string utf8Json = GlbJson(utf8Glb);
    CHECK(Has(utf8Json, "\"name\":\"\xd0\xbc\xd0\xb5\xd1\x87\"") && !Has(utf8Json, "\\u00d0"));
}

void TestOwnClipsOrder()
{
    // A skeleton's own clips, keyed frame by frame parents first: a file that
    // names the child before its parent is keyed all the same, a key a bone a
    // frame, every bone with its channels.
    Gla gla;
    gla.name = "y";
    gla.scale = 1;
    gla.numFrames = 2;
    GlaBone arm, root;
    arm.name = "arm";
    arm.parent = 1;
    Translate34(arm.basePose, 5, 0, 10);
    Translate34(arm.basePoseInv, -5, 0, -10);
    root.name = "root";
    Translate34(root.basePose, 0, 0, 10);
    Translate34(root.basePoseInv, 0, 0, -10);
    gla.bones = {arm, root};
    const float qi[4] = {1, 0, 0, 0}, t0[3] = {0, 0, 0}, t1[3] = {0, 0, 1};
    PutCompBone(gla.pool, qi, t0);
    PutCompBone(gla.pool, qi, t1);
    gla.index = {0, 0, 0, 1}; // frame 1: the root one unit up
    std::vector<GlaClip> clips;
    std::string err;
    CHECK(ClipsOf(gla, {}, "y", clips, err) && clips.size() == 1);
    const ResolveMaterial resolve = [](const std::string& shader) {
        ModelMaterial m;
        m.name = MaterialName(shader);
        return m;
    };
    std::vector<uint8_t> glb;
    ModelReport rep;
    CHECK(GlmSkinnedToGlb(nullptr, 0, gla, "y", resolve, clips, "", "models/y/y.gla", glb, rep, err));
    CHECK(rep.keys == 4 && rep.worstDecompose < 1e-5);
    const std::string json = GlbJson(glb);
    size_t n = 0;
    for (size_t at = json.find("\"path\":\"rotation\""); at != std::string::npos;
         at = json.find("\"path\":\"rotation\"", at + 1))
        n++;
    CHECK(n == 2);
}

void TestSkins()
{
    // A .skin: "surface,shader" lines, comments, quotes and CR dropped, the
    // surface lower-cased; a line without a comma is refused by line.
    SkinVariant v;
    std::string err;
    CHECK(ParseSkin("// blue\r\nTorso,\"models/players/x/torso_blue\"\r\n\r\nhead_b1,*off\n", "blue", v, err));
    CHECK(v.name == "blue" && v.surfaces.size() == 2 && v.surfaces[0].first == "torso" &&
          v.surfaces[0].second == "models/players/x/torso_blue" && v.surfaces[1].second == "*off");
    CHECK(!ParseSkin("torso models/x\n", "bad", v, err) && Has(err, "line 1"));

    // Two surfaces on *default, two skins: "blue" draws the torso another way
    // and hides the head; "red" names the torso's own shader (no mapping)
    // and a surface the model has not.
    Glm glm;
    glm.animName = "*default";
    glm.numBones = 1;
    GlmSurfaceInfo torso, head;
    torso.name = "torso";
    torso.shader = "models/players/x/torso";
    head.name = "head_b1";
    head.shader = "models/players/x/head";
    glm.surfaces = {torso, head};
    GlmSurface s;
    s.boneRefs = {0};
    for (int k = 0; k < 3; k++)
    {
        GlmVertex gv = {};
        gv.pos[0] = (float)(k == 1) * 10;
        gv.pos[1] = (float)(k == 2) * 10;
        gv.normal[2] = -1;
        gv.numWeights = 1;
        gv.weight[0] = 1;
        s.verts.push_back(gv);
    }
    s.tris = {0, 1, 2};
    glm.lods = {{s, s}};
    std::vector<SkinVariant> skins(2);
    CHECK(ParseSkin("torso,models/players/x/torso_blue\nhead_b1,*off\n", "blue", skins[0], err));
    CHECK(ParseSkin("torso,models/players/x/torso\nnosuch,models/players/x/torso_red\n", "red", skins[1], err));
    const ResolveMaterial resolve = [](const std::string& shader) {
        ModelMaterial m;
        m.name = MaterialName(shader);
        return m;
    };
    std::vector<uint8_t> glb;
    ModelReport rep;
    CHECK(GlmDefaultToGlb(glm, 0, "x", resolve, glb, rep, err, &skins));
    CHECK(rep.variants == 2 && rep.variantMisses == 1);
    const std::string json = GlbJson(glb);
    CHECK(Has(json, "\"extensionsUsed\":[\"KHR_materials_variants\"]") &&
          Has(json, "\"variants\":[{\"name\":\"blue\"},{\"name\":\"red\"}]"));
    // Materials in the order met: torso 0, torso_blue 1 (for "blue"), head 2.
    CHECK(Has(json, "\"mappings\":[{\"material\":1,\"variants\":[0]}]"));
    CHECK(Has(json, "\"df3_off_variants\":[\"blue\"]"));
    CHECK(Has(json, "\"df3_material\":\"models/players/x/torso_blue\""));

    // Without skins, nothing of the extension.
    CHECK(GlmDefaultToGlb(glm, 0, "x", resolve, glb, rep, err));
    CHECK(!Has(GlbJson(glb), "KHR_materials_variants") && rep.variants == 0);
}

void PutI32(std::vector<uint8_t>& b, int32_t v)
{
    for (int i = 0; i < 4; i++)
        b.push_back((uint8_t)((uint32_t)v >> (8 * i)));
}

void PutF32(std::vector<uint8_t>& b, float f)
{
    int32_t v;
    memcpy(&v, &f, 4);
    PutI32(b, v);
}

void TestRof()
{
    // Version 2: two frames at 50 ms - ten units forward while turning 90
    // degrees of yaw (with a note), then five up - and the note's text.
    std::vector<uint8_t> b = {'R', 'O', 'F', 'F'};
    PutI32(b, 2);
    PutI32(b, 2);  // frames
    PutI32(b, 50); // milliseconds a frame
    PutI32(b, 1);  // notes
    const float f0[6] = {10, 0, 0, 0, 90, 0}, f1[6] = {0, 0, 5, 0, 0, 0};
    for (float x : f0)
        PutF32(b, x);
    PutI32(b, 0);
    PutI32(b, 1);
    for (float x : f1)
        PutF32(b, x);
    PutI32(b, -1);
    PutI32(b, 0);
    for (char c : std::string("sound sound/x.wav"))
        b.push_back((uint8_t)c);
    b.push_back(0);

    Rof rof;
    std::string err;
    CHECK(ReadRof(b.data(), b.size(), rof, err));
    CHECK(rof.version == 2 && rof.frameMs == 50 && rof.frames.size() == 2 && rof.notes.size() == 1 &&
          rof.notes[0] == "sound sound/x.wav" && rof.frames[0].turn[1] == 90 && rof.frames[1].startNote == -1);

    std::vector<uint8_t> glb;
    ModelReport rep;
    CHECK(RofToGlb(rof, "lift", "scripts/x/lift.rof", glb, rep, err));
    CHECK(rep.kind == "rof clip" && rep.keys == 3); // N frames, N + 1 keys
    const std::string json = GlbJson(glb);
    CHECK(Has(json, "\"name\":\"roff\"") && Has(json, "\"name\":\"lift\"") && Has(json, "\"df3_frame_ms\":50") &&
          Has(json, "\"df3_frames\":2") && Has(json, "\"df3_euler_deg\":"));
    CHECK(Has(json, "\"df3_notes\":[{\"frame\":0,\"text\":\"sound sound/x.wav\"}]"));
    CHECK(Has(json, "\"max\":[0.100000001]")); // the last key at two frames of 50 ms

    // Refused: another magic, a frame count past the file, a note past it,
    // a frame naming a note the file has not.
    std::vector<uint8_t> bad = b;
    bad[0] = 'X';
    CHECK(!ReadRof(bad.data(), bad.size(), rof, err) && Has(err, "ROFF"));
    bad = b;
    bad[8] = 9;
    CHECK(!ReadRof(bad.data(), bad.size(), rof, err) && Has(err, "do not fit"));
    bad = b;
    bad.pop_back();
    CHECK(!ReadRof(bad.data(), bad.size(), rof, err) && Has(err, "runs past"));
    bad = b;
    bad[20 + 28] = 2; // frame 0: two notes of one
    CHECK(!ReadRof(bad.data(), bad.size(), rof, err) && Has(err, "names notes"));

    // Version 1: a float count and 100 ms a frame, no notes.
    std::vector<uint8_t> v1 = {'R', 'O', 'F', 'F'};
    PutI32(v1, 1);
    PutF32(v1, 1.0f);
    for (float x : f1)
        PutF32(v1, x);
    CHECK(ReadRof(v1.data(), v1.size(), rof, err) && rof.frameMs == 100 && rof.frames.size() == 1);
}

std::string ReadWholeFile(const std::filesystem::path& p)
{
    std::ifstream f(p, std::ios::binary);
    if (!f)
        return "";
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

void TestGameDefs(const std::filesystem::path& sharedDir)
{
    const std::string gameHeader =
        "@version 1\n"
        "@kind data\n"
        "@include payload.dfscript\n"
        "game {\n"
        "  id: 0\n"
        "  dir: test\n"
        "  title: Test\n"
        "  difficulty: easy, normal, hard\n"
        "}\n";

    auto validateSection = [&](const std::string& payload, df3GameDesc_t& desc) -> bool {
        std::map<std::string, std::string> files = {
            {"game.dfscript", gameHeader},
            {"payload.dfscript", payload},
        };
        std::string err;
        const bool ok = DF3_GameDesc_LoadFromReader(
            "game.dfscript",
            [&files](const std::string& p, std::string& out, std::string& readErr) -> bool {
                auto it = files.find(p);
                if (it == files.end())
                {
                    readErr = "not found: " + p;
                    return false;
                }
                out = it->second;
                return true;
            },
            desc, err);
        if (!ok)
            fprintf(stderr, "TestGameDefs validate err: %s\n%s\n", err.c_str(), payload.c_str());
        return ok;
    };

    std::string out, err;
    df3GameDesc_t desc;

    // 1. weapons.dat -> weapons section -> strict AST-02 validation.
    const std::string weaponsDat =
        "// sample weapons.dat\n"
        "{\n"
        "  weaponclass WP_BLASTER\n"
        "  classname weapon_blaster\n"
        "  ammoIndex AMMO_BLASTER\n"
        "  ammoLow 10\n"
        "  energyPerShot 2\n"
        "  fireTime 350\n"
        "  range 8192\n"
        "  damage 18\n"
        "  missileLight 150\n"
        "  missileLightColor 1.0 0.5 0.0\n"
        "  fireSound sound/weapons/blaster/fire.wav\n"
        "}\n";
    CHECK(ConvertWeaponsDatToDfscript(weaponsDat, out, err));
    CHECK(validateSection(out, desc) && desc.counts.weapons == 1);

    // 2. items.dat -> items section -> strict AST-02 validation.
    const std::string itemsDat =
        "{\n"
        "  itemname item_bacta\n"
        "  classname item_medpak_instant\n"
        "  type IT_HEALTH\n"
        "  tag INV_BACTA_CANISTER\n"
        "  count 25\n"
        "  min -16 -16 -2\n"
        "  max 16 16 16\n"
        "  pickupSound sound/items/bacta.wav\n"
        "}\n";
    CHECK(ConvertItemsDatToDfscript(itemsDat, out, err));
    CHECK(validateSection(out, desc) && desc.counts.items == 1);

    // 3. .sab -> sabers section -> strict AST-02 validation.
    const std::string saberSrc =
        "single_1\n"
        "{\n"
        "  name \"Kyle's Saber\"\n"
        "  saberType SABER_SINGLE\n"
        "  saberModel models/weapons2/saber/saber_w.glm\n"
        "  numBlades 1\n"
        "  saberLength 40\n"
        "  saberRadius 2.5\n"
        "  saberColor blue\n"
        "  throwable 1\n"
        "  twoHanded 0\n"
        "}\n";
    CHECK(ConvertSabersToDfscript(saberSrc, out, err));
    CHECK(validateSection(out, desc) && desc.counts.sabers == 1);

    // 4. Vehicle weapons (.vwp), vehicles (.veh), and NPCs (.npc) converters,
    // plus validation of the migrated games/shared/template/**/*.dfscript files.
    {
        const std::string vwpText =
            "atst_drivable_main {\n"
            "  name atst_drivable_main\n"
            "  projectile 1\n"
            "  shotFX \"atst/shot\"\n"
            "  speed 4000\n"
            "  damage 25\n"
            "}\n";
        CHECK(ConvertVehicleWeaponsToDfscript(vwpText, out, err));
        CHECK(validateSection(out, desc) && desc.counts.vehicleWeapons == 1);

        const std::string vehText =
            "atst_drivable {\n"
            "  name atst_drivable\n"
            "  type VH_WALKER\n"
            "  model atst\n"
            "  speedMax 200\n"
            "  armor 800\n"
            "  weap1 atst_drivable_main\n"
            "}\n";
        CHECK(ConvertVehiclesToDfscript(vehText, out, err));
        CHECK(validateSection(out, desc) && desc.counts.vehicles == 1);

        const std::string npcText =
            "atst_drivable {\n"
            "  playerModel atst\n"
            "  class CLASS_VEHICLE\n"
            "  weapon WP_ATST_MAIN\n"
            "  health 800\n"
            "}\n";
        CHECK(ConvertActorsToDfscript(npcText, out, err));
        CHECK(validateSection(out, desc) && desc.counts.templates == 1);
    }
    if (!sharedDir.empty())
    {
        const char* kSharedScripts[] = {
            "template/npcs/atst_drivable.dfscript",
            "template/vehicles/atst_drivable.dfscript",
            "template/vehicles/weapons/atst_drivable_main.dfscript",
            "template/vehicles/weapons/atst_drivable_side.dfscript",
        };
        for (const char* rel : kSharedScripts)
        {
            const std::string text = ReadWholeFile(sharedDir / rel);
            CHECK(!text.empty());
            dfscript::File parsed;
            CHECK(dfscript::Parse(text.c_str(), text.size(), rel, parsed, err));
            CHECK(parsed.kind == dfscript::Kind::Data);
        }
    }
}

void TestTextDefConverters()
{
    // Windows-1252 -> UTF-8 (0x92 right single quote U+2019, 0xE9 e-acute U+00E9).
    const std::string cp1252 = "Kyle\x92s caf\xE9";
    const std::string utf8 = RetailBytesToUtf8(cp1252);
    CHECK(df3text::IsValidUtf8(utf8));
    CHECK(utf8 == "Kyle\xE2\x80\x99s caf\xC3\xA9");

    // .sp -> UTF-8 .def -> ParseDef round-trip.
    const std::string sp =
        "VERSION 1\n"
        "ID 9\n"
        "REFERENCE DF3_TEST\n"
        "COUNT 2\n"
        "INDEX 0\n"
        "{\n"
        "REFERENCE GREET\n"
        "TEXT_LANGUAGE1 \"Kyle\x92s line\\nnext\"\n"
        "}\n"
        "INDEX 1\n"
        "{\n"
        "REFERENCE SECOND\n"
        "TEXT_LANGUAGE1 \"quoted \\\"ok\\\"\"\n"
        "}\n";
    std::string packName, defOut, err;
    CHECK(ConvertSpToDef(sp, 1, packName, defOut, err) && packName == "df3_test");
    std::vector<df3text::DefEntry> entries;
    std::vector<std::string> warnings;
    CHECK(df3text::ParseDef(packName, defOut.data(), defOut.size(), "df3_test.def", entries, warnings) == 2);
    CHECK(warnings.empty());
    CHECK(entries[0].key == "DF3_TEST_GREET" && entries[0].text == "Kyle\xE2\x80\x99s line\nnext");
    CHECK(entries[1].key == "DF3_TEST_SECOND" && entries[1].text == "quoted \"ok\"");

    // .str -> UTF-8 .def -> ParseDef round-trip (including #same skipping in non-English).
    const std::string str =
        "VERSION \"1\"\n"
        "CONFIG \"test\"\n"
        "REFERENCE ONE\n"
        "LANG_ENGLISH \"One\"\n"
        "LANG_GERMAN \"Eins\"\n"
        "REFERENCE TWO\n"
        "LANG_ENGLISH \"Two\"\n"
        "LANG_GERMAN \"#same\"\n"
        "ENDMARKER\n";
    CHECK(ConvertStrToDef(str, "german", defOut, err));
    entries.clear();
    warnings.clear();
    CHECK(df3text::ParseDef("menus", defOut.data(), defOut.size(), "menus.def", entries, warnings) == 1);
    CHECK(warnings.empty() && entries[0].key == "MENUS_ONE" && entries[0].text == "Eins");
}

void TestSkyFromShaderText()
{
    const std::string shaders =
        "// sky shader fixture for SKY-09\n"
        "textures/skies/yavin_test\n"
        "{\n"
        "    q3map_sun 1.0 0.9 0.7 200 45 30\n"
        "    skyParms textures/skies/yavin_day 512 -\n"
        "}\n"
        "textures/skies/space_legacy\n"
        "{\n"
        "    skyParms textures/skies/stars - -\n"
        "}\n";

    dfw::SkyData yavin;
    yavin.skyMaterial = "textures/skies/yavin_test";
    std::vector<dfw::Light> lits;
    CHECK(df3migrate::PopulateSkyFromShaderText(shaders, yavin, &lits, false));
    CHECK(yavin.cubemap == "textures/skies/yavin_day");
    CHECK(fabsf(yavin.cloudHeight - 512.0f) < 1e-3f);
    CHECK(yavin.sunDir[2] > 0.4f && fabsf(yavin.sunColor[0] - 2.0f) < 1e-3f &&
          yavin.sunColor[0] > yavin.sunColor[1] && yavin.sunColor[1] > yavin.sunColor[2]);
    // FMT-19: q3map_sun (intensity=200) -> calibrated Directional light (200 * 0.025 = 5.0).
    CHECK(lits.size() == 1 && lits[0].type == dfw::LightType::Directional);
    CHECK(fabsf(lits[0].intensity - 5.0f) < 1e-3f && lits[0].direction[2] < -0.4f);

    // FMT-19: Q3 entity light heuristics (_color 0..255, target spotlight, fake-sky suppression).
    const std::string q3Ents =
        "{\n\"classname\" \"worldspawn\"\n}\n"
        "{\n\"classname\" \"info_null\"\n\"targetname\" \"spot_t\"\n\"origin\" \"0 0 0\"\n}\n"
        "{\n\"classname\" \"light\"\n\"origin\" \"0 0 128\"\n\"target\" \"spot_t\"\n"
        "\"light\" \"400\"\n\"_color\" \"255 128 0\"\n}\n"
        "{\n\"classname\" \"light\"\n\"origin\" \"0 0 1400\"\n\"light\" \"600\"\n\"scale\" \"30\"\n}\n";
    df3migrate::ExtractQ3LightsToLits(q3Ents, true, lits);
    CHECK(lits.size() == 2); // giant fake-sky light dropped when sun/sky active
    CHECK(lits[1].type == dfw::LightType::Spot);
    CHECK(lits[1].intensity > 100.0f && lits[1].intensity < 120.0f); // 400 * 0.28 = 112
    CHECK(lits[1].color[0] > 0.99f && lits[1].color[1] > 0.20f && lits[1].color[1] < 0.23f &&
          lits[1].color[2] < 0.01f); // 255/128/0 sRGB -> linear
    CHECK(lits[1].direction[2] < -0.99f);

    // SKY-01/SKY-09: legacy single-face retail starfield remaps to DF3 6-face cubemap.
    dfw::SkyData space;
    space.skyMaterial = "textures/skies/space_legacy";
    CHECK(df3migrate::PopulateSkyFromShaderText(shaders, space));
    CHECK(space.cubemap == "texture/stars");

    // Unknown sky material returns false without mutating cubemap.
    dfw::SkyData missing;
    missing.skyMaterial = "textures/skies/does_not_exist";
    CHECK(!df3migrate::PopulateSkyFromShaderText(shaders, missing));
    CHECK(missing.cubemap.empty());
}

void TestIbiToDfscript()
{
    auto pushI32 = [](std::vector<uint8_t>& b, int32_t v) {
        uint32_t u = static_cast<uint32_t>(v);
        for (int i = 0; i < 4; ++i)
            b.push_back(static_cast<uint8_t>((u >> (i * 8)) & 0xFFu));
    };
    auto pushF32 = [&](std::vector<uint8_t>& b, float v) {
        int32_t raw = 0;
        memcpy(&raw, &v, sizeof(raw));
        pushI32(b, raw);
    };
    auto pushMemF = [&](std::vector<uint8_t>& b, int32_t id, float v) {
        pushI32(b, id);
        pushI32(b, 4);
        pushF32(b, v);
    };
    auto pushMemS = [&](std::vector<uint8_t>& b, int32_t id, const std::string& s) {
        pushI32(b, id);
        pushI32(b, static_cast<int32_t>(s.size() + 1));
        b.insert(b.end(), s.begin(), s.end());
        b.push_back(0);
    };
    auto pushBlock = [&](std::vector<uint8_t>& b, int32_t id, int32_t count) {
        pushI32(b, id);
        pushI32(b, count);
        b.push_back(0); // flags
    };

    // Build a realistic .ibi covering top-level SET_GRAVITY before AFFECT (ICA-07/ICA-12),
    // task with spaces in name, wait ms->s, dynamic affect(get_string), if/else, loop(-1),
    // camera_enable, and Windows-1252 print bytes (0x85, 0x92).
    std::vector<uint8_t> ibi = {'I', 'B', 'I', 0};
    pushF32(ibi, 1.57f);

    // Block 0: set("SET_GRAVITY", 800) before affect (force-weapons_y1.ibi pattern)
    pushBlock(ibi, 26 /* ID_SET */, 2);
    pushMemS(ibi, 4 /* TK_STRING */, "SET_GRAVITY");
    pushMemF(ibi, 6 /* TK_FLOAT */, 800.0f);

    // Block 1: affect(get(STRING, "SET_PARM1"), FLUSH) { task "kyle line 1" { wait(250); } do("kyle line 1"); wait("kyle line 1"); }
    pushBlock(ibi, 19 /* ID_AFFECT */, 4);
    pushMemF(ibi, 36 /* ID_GET */, 36.0f);
    pushMemF(ibi, 6 /* TK_FLOAT */, 4.0f);
    pushMemS(ibi, 4 /* TK_STRING */, "SET_PARM1");
    pushMemF(ibi, 6 /* TK_FLOAT */, 56.0f /* TYPE_FLUSH */);

    pushBlock(ibi, 41 /* ID_TASK */, 1);
    pushMemS(ibi, 4 /* TK_STRING */, "kyle line 1");
    pushBlock(ibi, 23 /* ID_WAIT */, 1);
    pushMemF(ibi, 6 /* TK_FLOAT */, 250.0f);
    pushBlock(ibi, 25 /* ID_BLOCK_END */, 0);

    pushBlock(ibi, 42 /* ID_DO */, 1);
    pushMemS(ibi, 4 /* TK_STRING */, "kyle line 1");
    pushBlock(ibi, 23 /* ID_WAIT */, 1);
    pushMemS(ibi, 4 /* TK_STRING */, "kyle line 1");

    // print with Win-1252 ellipsis (0x85) and curly apostrophe (0x92)
    pushBlock(ibi, 29 /* ID_PRINT */, 1);
    std::string w1252 = "Kyle";
    w1252.push_back(static_cast<char>(0x92));
    w1252 += "s test";
    w1252.push_back(static_cast<char>(0x85));
    pushMemS(ibi, 4 /* TK_STRING */, w1252);

    // camera(ENABLE)
    pushBlock(ibi, 35 /* ID_CAMERA */, 1);
    pushMemF(ibi, 6 /* TK_FLOAT */, 62.0f /* TYPE_ENABLE */);

    // end affect
    pushBlock(ibi, 25 /* ID_BLOCK_END */, 0);

    std::string out, err;
    CHECK(df3migrate::ConvertIbiToDfscript(ibi.data(), ibi.size(), "scripts/yavin_swamp/force-weapons_y1.ibi", out, err));
    CHECK(Has(out, "@version 1\n@kind script"));
    CHECK(Has(out, "set(\"SET_GRAVITY\", 800);"));
    CHECK(Has(out, "affect (get_string(\"SET_PARM1\")) (flush) {"));
    CHECK(Has(out, "task kyle_line_1 {"));
    CHECK(Has(out, "wait(0.25);"));
    CHECK(Has(out, "start(kyle_line_1);"));
    CHECK(Has(out, "wait_task(kyle_line_1);"));
    CHECK(Has(out, "print(\"Kyle's test...\");"));
    CHECK(Has(out, "camera_enable();"));

    // Empty 8-byte .ibi (13 retail scripts) converts cleanly.
    std::vector<uint8_t> emptyIbi = {'I', 'B', 'I', 0};
    pushF32(emptyIbi, 1.57f);
    CHECK(df3migrate::ConvertIbiToDfscript(emptyIbi.data(), emptyIbi.size(), "scripts/hoth2/empty.ibi", out, err));

    // Unbalanced ID_BLOCK_END fails loudly.
    std::vector<uint8_t> badIbi = emptyIbi;
    pushBlock(badIbi, 25 /* ID_BLOCK_END */, 0);
    CHECK(!df3migrate::ConvertIbiToDfscript(badIbi.data(), badIbi.size(), "scripts/bad.ibi", out, err));
}

std::vector<uint8_t> MakeTestSkb(const std::vector<std::string>& surfNames)
{
    auto pushU32 = [](std::vector<uint8_t>& b, uint32_t v) {
        b.push_back((uint8_t)(v & 0xFFu));
        b.push_back((uint8_t)((v >> 8) & 0xFFu));
        b.push_back((uint8_t)((v >> 16) & 0xFFu));
        b.push_back((uint8_t)((v >> 24) & 0xFFu));
    };
    auto pushF32 = [&](std::vector<uint8_t>& b, float f) {
        uint32_t u = 0;
        memcpy(&u, &f, 4);
        pushU32(b, u);
    };

    const uint32_t ofsBones = 152u;
    const uint32_t ofsSurfs = ofsBones + 72u;
    std::vector<uint8_t> buf(ofsSurfs, 0);
    auto wr32 = [&](size_t off, uint32_t v) {
        buf[off + 0] = (uint8_t)(v & 0xFFu);
        buf[off + 1] = (uint8_t)((v >> 8) & 0xFFu);
        buf[off + 2] = (uint8_t)((v >> 16) & 0xFFu);
        buf[off + 3] = (uint8_t)((v >> 24) & 0xFFu);
    };
    wr32(0, 0x204C4B53u); // "SKL "
    wr32(4, 4u);
    wr32(72, (uint32_t)surfNames.size());
    wr32(76, 1u);
    wr32(80, ofsBones);
    wr32(84, ofsSurfs);
    uint32_t oneF = 0;
    const float sc = 1.0f;
    memcpy(&oneF, &sc, 4);
    wr32(148, oneF);

    // Bone 0: parent=-1, name="Bip01"
    buf[ofsBones + 0] = 0xFFu;
    buf[ofsBones + 1] = 0xFFu;
    memcpy(&buf[ofsBones + 8], "Bip01", 5);

    for (const std::string& sn : surfNames)
    {
        const size_t sStart = buf.size();
        buf.resize(sStart + 96u, 0);
        memcpy(&buf[sStart + 4], sn.c_str(), std::min<size_t>(sn.size(), 63u));
        const uint32_t ofsTris = 96u;
        const uint32_t ofsVerts = ofsTris + 12u;
        // 1 triangle: (0, 1, 2)
        pushU32(buf, 0u);
        pushU32(buf, 1u);
        pushU32(buf, 2u);
        // 3 vertices, each with 1 weight on bone 0
        const float pts[3][3] = { {0, 0, 0}, {10, 0, 0}, {0, 10, 0} };
        for (int vi = 0; vi < 3; ++vi)
        {
            pushF32(buf, 0.0f);
            pushF32(buf, 0.0f);
            pushF32(buf, 1.0f);
            pushF32(buf, vi == 1 ? 1.0f : 0.0f);
            pushF32(buf, vi == 2 ? 1.0f : 0.0f);
            pushU32(buf, 1u); // numWeights
            pushU32(buf, 0u); // boneIndex
            pushF32(buf, 1.0f);
            pushF32(buf, pts[vi][0]);
            pushF32(buf, pts[vi][1]);
            pushF32(buf, pts[vi][2]);
        }
        const uint32_t ofsEnd = (uint32_t)(buf.size() - sStart);
        wr32(sStart + 68, 1u);
        wr32(sStart + 72, 3u);
        wr32(sStart + 80, ofsTris);
        wr32(sStart + 84, ofsVerts);
        wr32(sStart + 92, ofsEnd);
    }
    return buf;
}

void TestEf2TikPathIsolation(const std::filesystem::path& root)
{
    namespace fs = std::filesystem;
    const fs::path baseDir = root / "ef2_tik_base";
    const fs::path outDir = root / "ef2_tik_out";
    std::error_code ec;
    fs::remove_all(baseDir, ec);
    fs::remove_all(outDir, ec);
    fs::create_directories(baseDir, ec);

    auto writeLoose = [&](const std::string& rel, const std::vector<uint8_t>& data) {
        const fs::path p = baseDir / rel;
        fs::create_directories(p.parent_path(), ec);
        std::ofstream f(p, std::ios::binary);
        f.write(reinterpret_cast<const char*>(data.data()), (std::streamsize)data.size());
    };

    const std::string animTik =
        "animations models/char/base-female2\n"
        "{\n"
        "    idle idle.ska\n"
        "}\n";
    const std::string baseTik =
        "setup\n"
        "{\n"
        "    path models/char/starfleet/base-female/\n"
        "    skelmodel base.skb\n"
        "}\n"
        "$include models/sharedanim/idle-f.tik\n";
    const std::string childTik =
        "TIKI\n"
        "$include models/char/starfleet_base-female.tik\n"
        "setup\n"
        "{\n"
        "    surface material2 shader body-voyager.tga\n"
        "    surface material3 shader body.tgaa\n"
        "    texturepath models/char/other-sub\n"
        "    surface material4 shader gear.tga\n"
        "}\n";

    const std::vector<uint8_t> dummyTex = { 1, 2, 3, 4 };
    const std::vector<uint8_t> pk3 = Zip({
        { "models/sharedanim/idle-f.tik", Bytes(animTik.c_str()), false },
        { "models/char/starfleet_base-female.tik", Bytes(baseTik.c_str()), false },
        { "models/char/starfleet_crew-female-voyager.tik", Bytes(childTik.c_str()), false },
        { "models/char/starfleet/base-female/base.skb",
          MakeTestSkb({ "material2", "material3", "material4" }), false },
        { "models/char/starfleet/base-female/body-voyager.dds", dummyTex, false },
        { "models/char/starfleet/base-female/body.dds", dummyTex, false },
        { "models/char/starfleet/base-female/gear.dds", dummyTex, false },
    });
    writeLoose("pak0.pk3", pk3);

    Game g;
    std::string err;
    CHECK(OpenGame(baseDir.string(), g, err));

    Ef2ModelConvertOptions opt;
    opt.skipTextures = true;
    opt.quiet = true;
    Ef2ModelConvertStats st;
    CHECK(ConvertEf2TikModel(g, "models/char/starfleet_crew-female-voyager.tik", outDir.string(), opt, st, err));
    CloseGame(g);

    std::ifstream in(outDir / "model/char/starfleet_crew-female-voyager.dfo", std::ios::binary);
    std::vector<uint8_t> dfoBytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    DfoAsset dfo;
    dfo_df3::Extension ext;
    std::vector<std::string> warnings;
    CHECK(dfo_df3::Read(dfoBytes.data(), dfoBytes.size(), dfo, ext, warnings, err));

    auto hasMat = [&](const std::string& m) {
        return std::find(dfo.materials.begin(), dfo.materials.end(), m) != dfo.materials.end();
    };
    CHECK(hasMat("model/char/starfleet/base-female/body-voyager"));
    CHECK(hasMat("model/char/starfleet/base-female/body"));
    CHECK(hasMat("model/char/starfleet/base-female/gear"));
    CHECK(!hasMat("model/char/base-female2/body-voyager"));
}

void TestEf2LightKeysAndFalloff()
{
    const std::string ents =
        "{\n\"classname\" \"worldspawn\"\n}\n"
        "{\n\"classname\" \"info_notnull\"\n\"targetname\" \"spot_tgt\"\n\"origin\" \"0 0 0\"\n}\n"
        // 1. EF2 tiny cove/step LED (falloff_end_dist=48, brightness=0.85, spawnflags=2)
        "{\n\"classname\" \"light\"\n\"origin\" \"10 20 30\"\n\"brightness\" \"0.85\"\n"
        "\"falloff_start_dist\" \"0\"\n\"falloff_end_dist\" \"48\"\n\"spawnflags\" \"2\"\n"
        "\"_color\" \"0.77 1 1\"\n}\n"
        // 2. EF2 room overhead light (falloff_end_dist=312, brightness=0.80)
        "{\n\"classname\" \"light\"\n\"origin\" \"100 200 120\"\n\"brightness\" \"0.80\"\n"
        "\"falloff_start_dist\" \"192\"\n\"falloff_end_dist\" \"312\"\n\"spawnflags\" \"0\"\n"
        "\"_color\" \"1 1 1\"\n}\n"
        // 3. EF2 entity-only fill light (SF_LIGHT_NO_WORLD = 64) -> must NOT bake into world lightmaps
        "{\n\"classname\" \"light\"\n\"origin\" \"50 50 50\"\n\"brightness\" \"1.0\"\n"
        "\"falloff_end_dist\" \"256\"\n\"spawnflags\" \"64\"\n}\n"
        // 4. EF2 spotlight with angle_hotspot / angle_penumbra
        "{\n\"classname\" \"light\"\n\"origin\" \"0 0 200\"\n\"target\" \"spot_tgt\"\n"
        "\"brightness\" \"1.0\"\n\"falloff_end_dist\" \"256\"\n"
        "\"angle_hotspot\" \"15\"\n\"angle_penumbra\" \"45\"\n\"spawnflags\" \"0\"\n}\n"
        // 5. Legacy Q3/EF1 light (no brightness/falloff_end_dist) -> keeps Q3 formula
        "{\n\"classname\" \"light\"\n\"origin\" \"300 0 100\"\n\"light\" \"300\"\n}\n";

    std::vector<dfw::Light> lights;
    ExtractQ3LightsToLits(ents, false, lights);
    CHECK(lights.size() == 4); // NO_WORLD light skipped

    bool sawCove = false, sawRoom = false, sawSpot = false, sawQ3 = false;
    for (const auto& lt : lights)
    {
        if (fabsf(lt.position[0] - 10.0f) < 1.0f)
        {
            sawCove = true;
            CHECK(fabsf(lt.range - 48.0f) < 0.5f);
            CHECK(lt.intensity > 0.5f && lt.intensity < 12.0f);
        }
        else if (fabsf(lt.position[0] - 100.0f) < 1.0f)
        {
            sawRoom = true;
            CHECK(fabsf(lt.range - 312.0f) < 0.5f);
            CHECK(lt.intensity >= 20.0f && lt.intensity <= 85.0f);
        }
        else if (fabsf(lt.position[2] - 200.0f) < 1.0f)
        {
            sawSpot = true;
            CHECK(lt.type == dfw::LightType::Spot);
            CHECK(fabsf(lt.range - 256.0f) < 0.5f);
            CHECK(fabsf(lt.innerConeCos - cosf(15.0f * 3.14159265f / 180.0f)) < 0.02f);
            CHECK(fabsf(lt.outerConeCos - cosf(45.0f * 3.14159265f / 180.0f)) < 0.02f);
        }
        else if (fabsf(lt.position[0] - 300.0f) < 1.0f)
        {
            sawQ3 = true;
            CHECK(fabsf(lt.intensity - 84.0f) < 0.5f);
        }
    }
    CHECK(sawCove && sawRoom && sawSpot && sawQ3);
}

} // namespace

int main(int argc, char** argv)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path root = (argc > 1) ? fs::path(argv[1]) : fs::temp_directory_path(ec) / "df3_migrate_test";
    const fs::path sharedDir = (argc > 2) ? fs::path(argv[2]) : fs::path();
    fs::remove_all(root, ec);
    fs::create_directories(root, ec);

    TestText();
    TestCompareAndRules();
    TestManifestAndPlace();
    TestContainers(root);
    TestImages();
    TestSounds();
    TestMaterials();
    TestModels();
    TestGltf();
    TestGltfSkinned();
    TestHumanoid();
    TestTPose();
    TestForeignClips();
    TestOwnClipsOrder();
    TestSkins();
    TestRof();
    TestGameDefs(sharedDir);
    TestTextDefConverters();
    TestSkyFromShaderText();
    TestIbiToDfscript();
    TestEf2TikPathIsolation(root);
    TestEf2LightKeysAndFalloff();

    fs::remove_all(root, ec);
    if (g_failures)
    {
        fprintf(stderr, "migrate_test: %d of %d checks failed\n", g_failures, g_checks);
        return 1;
    }
    printf("migrate_test: %d checks passed\n", g_checks);
    return 0;
}
