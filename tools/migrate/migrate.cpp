/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".

SHA-1, the number normaliser, the manifest reader, Place and the ZIP member
reader are taken from DF2 Engine's tools/migrate/migrate.cpp and adapted, by
the owner's decision of 24 September 2026 (AMG-01). Same licence.
===========================================================================
*/

#include "tools/migrate/migrate.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <filesystem>
#include <iterator>
#include <system_error>

#include <zlib.h>

namespace df3migrate
{

namespace
{
#include "tools/migrate/mp_only.inc"
} // namespace

// ---------------------------------------------------------------------------
// SHA-1, from FIPS 180-4 section 6.1.

namespace
{

uint32_t Rol(uint32_t x, int n)
{
    return (x << n) | (x >> (32 - n));
}

void Sha1Block(uint32_t h[5], const uint8_t* p)
{
    uint32_t w[80];
    for (int t = 0; t < 16; t++)
        w[t] = (uint32_t)p[t * 4] << 24 | (uint32_t)p[t * 4 + 1] << 16 | (uint32_t)p[t * 4 + 2] << 8 |
               (uint32_t)p[t * 4 + 3];
    for (int t = 16; t < 80; t++)
        w[t] = Rol(w[t - 3] ^ w[t - 8] ^ w[t - 14] ^ w[t - 16], 1);

    uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
    for (int t = 0; t < 80; t++)
    {
        uint32_t f, k;
        if (t < 20)
        {
            f = (b & c) | (~b & d);
            k = 0x5A827999u;
        }
        else if (t < 40)
        {
            f = b ^ c ^ d;
            k = 0x6ED9EBA1u;
        }
        else if (t < 60)
        {
            f = (b & c) | (b & d) | (c & d);
            k = 0x8F1BBCDCu;
        }
        else
        {
            f = b ^ c ^ d;
            k = 0xCA62C1D6u;
        }
        uint32_t tmp = Rol(a, 5) + f + e + k + w[t];
        e = d;
        d = c;
        c = Rol(b, 30);
        b = a;
        a = tmp;
    }
    h[0] += a;
    h[1] += b;
    h[2] += c;
    h[3] += d;
    h[4] += e;
}

} // namespace

std::string Sha1Hex(const void* pData, size_t size)
{
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    const uint8_t* p = static_cast<const uint8_t*>(pData);
    const size_t full = size / 64;
    const size_t rest = size - full * 64;
    const uint64_t bits = (uint64_t)size * 8u;
    uint8_t tail[128];

    for (size_t i = 0; i < full; i++)
        Sha1Block(h, p + i * 64);

    // One bit, zeros to 56 mod 64, the length in bits big-endian.
    memset(tail, 0, sizeof(tail));
    if (rest)
        memcpy(tail, p + full * 64, rest);
    tail[rest] = 0x80;
    const size_t tailLen = (rest < 56) ? 64 : 128;
    for (size_t i = 0; i < 8; i++)
        tail[tailLen - 1 - i] = (uint8_t)(bits >> (8 * i));
    Sha1Block(h, tail);
    if (tailLen == 128)
        Sha1Block(h, tail + 64);

    char aHex[41];
    for (int i = 0; i < 5; i++)
        snprintf(aHex + i * 8, 9, "%08x", h[i]);
    return std::string(aHex, 40);
}

// ---------------------------------------------------------------------------
// Paths and text.

std::string NormalisePath(const std::string& name)
{
    std::string s;
    s.reserve(name.size());
    for (char c : name)
        s += (c == '\\') ? '/' : (char)tolower((unsigned char)c);
    while (s.compare(0, 2, "./") == 0)
        s.erase(0, 2);
    while (!s.empty() && s[0] == '/')
        s.erase(0, 1);
    return s;
}

std::string SingularDataPath(const std::string& relPath)
{
    const size_t slash = relPath.find('/');
    if (slash == std::string::npos)
        return relPath;
    const std::string top = relPath.substr(0, slash);
    const std::string rest = relPath.substr(slash);
    static const struct
    {
        const char* pPlural;
        const char* pSingular;
    } kMap[] = {
        {"models", "model"},
        {"textures", "texture"},
        {"effects", "effect"},
        {"scripts", "script"},
        {"powerups", "powerup"},
        {"sprites", "sprite"},
        {"maps", "level"},
        {"shaders", "material"},
        {"strings", "text"},
        {"strip", "text"},
        {"ext_data", "template"},
        {"sounds", "sound"},
        {"fonts", "font"},
        {"icons", "icon"},
    };
    for (const auto& entry : kMap)
    {
        if (top == entry.pPlural)
            return std::string(entry.pSingular) + rest;
    }
    return relPath;
}

std::string SingularLayerPath(const std::string& layeredPath)
{
    const size_t slash = layeredPath.find('/');
    if (slash == std::string::npos)
        return layeredPath;
    return layeredPath.substr(0, slash + 1) + SingularDataPath(layeredPath.substr(slash + 1));
}

std::string Ext(const std::string& path)
{
    const size_t slash = path.rfind('/');
    const size_t dot = path.rfind('.');
    if (dot == std::string::npos || (slash != std::string::npos && dot < slash))
        return std::string();
    return path.substr(dot);
}

bool IsTextExt(const std::string& ext)
{
    // Measured on the retail pk3s of both games (24.09): the extensions whose
    // files are text a parser of the engine reads. Unknown extensions are
    // compared byte for byte, which can only call two files different that
    // are not, never the other way round.
    static const char* const kText[] = {".shader", ".skin",  ".efx", ".cfg",     ".menu", ".txt",  ".npc",
                                        ".veh",    ".sab",   ".dat", ".str",     ".scl",  ".arena", ".vwp",
                                        ".team",   ".siege", ".sp",  ".weather", ".h"};
    for (const char* p : kText)
    {
        if (ext == p)
            return true;
    }
    return false;
}

namespace
{

bool IsSpaceByte(unsigned char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\v' || c == '\f' || c == '\r';
}

// A byte that makes a digit next to it part of a word rather than a number.
bool IsWordByte(unsigned char c)
{
    return isalnum(c) || c == '_' || c >= 0x80;
}

bool IsDigit(unsigned char c)
{
    return c >= '0' && c <= '9';
}

// Where the number that starts at `i` ends, or npos when none does: a sign,
// digits with an optional fraction or a bare fraction, an optional exponent,
// and nothing word-like or a dot right after. From DF2's normaliser; the hex
// form is dropped, no DF3 text format writes one.
size_t MatchNumber(const std::string& s, size_t i)
{
    const size_t n = s.size();
    size_t j = i;

    if (j < n && (s[j] == '+' || s[j] == '-'))
        j++;
    if (j < n && IsDigit((unsigned char)s[j]))
    {
        while (j < n && IsDigit((unsigned char)s[j]))
            j++;
        if (j < n && s[j] == '.')
        {
            j++;
            while (j < n && IsDigit((unsigned char)s[j]))
                j++;
        }
    }
    else if (j + 1 < n && s[j] == '.' && IsDigit((unsigned char)s[j + 1]))
    {
        j++;
        while (j < n && IsDigit((unsigned char)s[j]))
            j++;
    }
    else
    {
        return std::string::npos;
    }

    if (j < n && (s[j] == 'e' || s[j] == 'E'))
    {
        size_t k = j + 1;
        if (k < n && (s[k] == '+' || s[k] == '-'))
            k++;
        if (k < n && IsDigit((unsigned char)s[k]))
        {
            while (k < n && IsDigit((unsigned char)s[k]))
                k++;
            j = k;
        }
    }
    if (j < n && (IsWordByte((unsigned char)s[j]) || s[j] == '.'))
        return std::string::npos;
    return j;
}

// One spelling per value: the double printed round-trip, negative zero folded
// into positive.
std::string CanonNumber(const std::string& tok)
{
    char aBuf[64];
    double v = strtod(tok.c_str(), nullptr);
    if (v == 0.0)
        v = 0.0;
    snprintf(aBuf, sizeof(aBuf), "%.15g", v);
    if (strtod(aBuf, nullptr) != v)
        snprintf(aBuf, sizeof(aBuf), "%.17g", v);
    return aBuf;
}

// White space collapsed and numbers canonical, outside quotes. Inside a
// quoted string every byte is what it is: "0.5" as a name is not a number.
void NormaliseLine(const std::string& line, std::string& out)
{
    std::string s;
    bool bSpace = false;
    bool bQuote = false;
    for (unsigned char c : line)
    {
        if (!bQuote && IsSpaceByte(c))
        {
            bSpace = true;
            continue;
        }
        if (bSpace && !s.empty())
            s += ' ';
        bSpace = false;
        if (c == '"')
            bQuote = !bQuote;
        s += (char)c;
    }
    if (s.empty())
        return;

    std::string r;
    size_t i = 0;
    bQuote = false;
    while (i < s.size())
    {
        if (s[i] == '"')
        {
            bQuote = !bQuote;
            r += s[i++];
            continue;
        }
        const unsigned char prev = i ? (unsigned char)s[i - 1] : ' ';
        if (!bQuote && !IsWordByte(prev) && prev != '.')
        {
            const size_t end = MatchNumber(s, i);
            if (end != std::string::npos)
            {
                r += CanonNumber(s.substr(i, end - i));
                i = end;
                continue;
            }
        }
        r += s[i++];
    }
    if (!out.empty())
        out += '\n';
    out += r;
}

} // namespace

std::string NormaliseText(const uint8_t* pData, size_t size)
{
    // Comments first, across the whole text, because /* */ spans lines. A //
    // or /* inside a quoted string is not a comment: shader and skin files
    // quote paths, and a path may hold two slashes.
    std::string body;
    body.reserve(size);
    bool bQuote = false;
    for (size_t i = 0; i < size; i++)
    {
        const char c = (char)pData[i];
        if (c == '\r')
            continue;
        if (c == '\n')
            bQuote = false; // an unterminated quote ends with its line, as the engine's parser has it
        if (!bQuote && c == '/' && i + 1 < size && pData[i + 1] == '/')
        {
            while (i < size && pData[i] != '\n')
                i++;
            if (i < size)
                body += '\n';
            continue;
        }
        if (!bQuote && c == '/' && i + 1 < size && pData[i + 1] == '*')
        {
            i += 2;
            while (i + 1 < size && !(pData[i] == '*' && pData[i + 1] == '/'))
            {
                if (pData[i] == '\n')
                    body += '\n';
                i++;
            }
            i++; // onto the '/', which the loop steps over
            body += ' ';
            continue;
        }
        if (c == '"')
            bQuote = !bQuote;
        body += c;
    }

    std::string out;
    size_t start = 0;
    while (start <= body.size())
    {
        size_t end = body.find('\n', start);
        if (end == std::string::npos)
            end = body.size();
        NormaliseLine(body.substr(start, end - start), out);
        start = end + 1;
    }
    return out;
}

Verdict Compare(const std::string& path, const std::vector<uint8_t>& jo, const std::vector<uint8_t>& ja)
{
    if (jo == ja)
        return Verdict::Same;
    if (IsTextExt(Ext(path)) && NormaliseText(jo.data(), jo.size()) == NormaliseText(ja.data(), ja.size()))
        return Verdict::Spelling;
    return Verdict::Different;
}

const char* VerdictName(Verdict v)
{
    switch (v)
    {
        case Verdict::Same:
            return "same";
        case Verdict::Spelling:
            return "spelling";
        case Verdict::Different:
            return "different";
    }
    return "?";
}

namespace
{

std::vector<std::string> SplitOn(const std::string& s, char sep)
{
    std::vector<std::string> v;
    size_t start = 0;
    for (;;)
    {
        const size_t at = s.find(sep, start);
        v.push_back(s.substr(start, at == std::string::npos ? std::string::npos : at - start));
        if (at == std::string::npos)
            return v;
        start = at + 1;
    }
}

bool IsNumberToken(std::string t)
{
    while (!t.empty() && (t.back() == ',' || t.back() == ':'))
        t.pop_back();
    if (t.empty() || !(IsDigit((unsigned char)t[0]) || t[0] == '-' || t[0] == '+' || t[0] == '.'))
        return false;
    char* pEnd = nullptr;
    strtod(t.c_str(), &pEnd);
    return pEnd && *pEnd == '\0';
}

std::string Printable(const std::string& s)
{
    std::string r;
    for (unsigned char c : s)
        r += (c >= 0x20 && c < 0x7f && c != '\t') ? (char)c : '?';
    if (r.size() > 40)
        r = r.substr(0, 37) + "...";
    return r;
}

} // namespace

// ---------------------------------------------------------------------------
// Sounds. The owner's rule of 24.09, after the measurement in
// temp/df3/red/mig/snd.txt: of the shared .mp3 that differ in bytes, 60 differ
// only in their ID3 tags, 124 are the same length in another encoding, and
// the rest -- nearly all of them NPC lines -- are a different recording.
//   tags only                 MERGE: the sound is the same;
//   same length (+-30 ms)     MERGE-PICK(ja), to be checked by ear;
//   another length            KEEP-BOTH: each game keeps its own line.
// There is no decoder here, and none is needed for the rule: it reads MPEG
// frame headers (and a WAV's chunks) for length, and compares the audio with
// the tags taken off.

namespace
{

uint32_t Le32(const uint8_t* p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// The MPEG audio of an .mp3: ID3v2 at the front (and its footer) and ID3v1 at
// the end cut away.
void Mp3Audio(const std::vector<uint8_t>& b, size_t& start, size_t& end)
{
    start = 0;
    end = b.size();
    if (b.size() > 10 && b[0] == 'I' && b[1] == 'D' && b[2] == '3')
    {
        const size_t tag = ((size_t)(b[6] & 0x7f) << 21) | ((size_t)(b[7] & 0x7f) << 14) |
                           ((size_t)(b[8] & 0x7f) << 7) | (size_t)(b[9] & 0x7f);
        start = std::min(b.size(), 10 + tag + ((b[5] & 0x10) ? 10 : 0));
    }
    if (end - start >= 128 && b[end - 128] == 'T' && b[end - 127] == 'A' && b[end - 126] == 'G')
        end -= 128;
}

// Seconds of MPEG layer III audio, by walking the frame headers; -1 when no
// frame is found.
double Mp3Seconds(const std::vector<uint8_t>& b, size_t start, size_t end)
{
    static const int kRate1[15] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    static const int kRate2[15] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
    static const int kHz[4][3] = {{11025, 12000, 8000}, {0, 0, 0}, {22050, 24000, 16000}, {44100, 48000, 32000}};
    double seconds = 0;
    int frames = 0;
    size_t i = start;
    while (i + 4 <= end)
    {
        const uint32_t h = (uint32_t)b[i] << 24 | (uint32_t)b[i + 1] << 16 | (uint32_t)b[i + 2] << 8 | b[i + 3];
        const uint32_t ver = (h >> 19) & 3, layer = (h >> 17) & 3, bri = (h >> 12) & 15, sri = (h >> 10) & 3;
        if (((h >> 21) & 0x7ff) != 0x7ff || ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3)
        {
            i++;
            continue;
        }
        const int hz = kHz[ver][sri];
        const int kbps = (ver == 3) ? kRate1[bri] : kRate2[bri];
        const int samples = (ver == 3) ? 1152 : 576;
        const size_t len = (size_t)(samples / 8) * (size_t)kbps * 1000 / (size_t)hz + ((h >> 9) & 1);
        if (len <= 4)
        {
            i++;
            continue;
        }
        seconds += (double)samples / hz;
        frames++;
        i += len;
    }
    return frames ? seconds : -1.0;
}

// A WAV's data chunk and its length in seconds; false when it is not one.
bool WavData(const std::vector<uint8_t>& b, size_t& at, size_t& len, double& seconds)
{
    if (b.size() < 12 || memcmp(b.data(), "RIFF", 4) || memcmp(b.data() + 8, "WAVE", 4))
        return false;
    uint32_t bytesPerSecond = 0;
    bool bData = false;
    size_t i = 12;
    while (i + 8 <= b.size())
    {
        const size_t n = Le32(&b[i + 4]);
        if (!memcmp(&b[i], "fmt ", 4) && n >= 16 && i + 8 + 16 <= b.size())
            bytesPerSecond = Le32(&b[i + 16]);
        else if (!memcmp(&b[i], "data", 4))
        {
            at = i + 8;
            len = std::min(n, b.size() - at);
            bData = true;
        }
        i += 8 + n + (n & 1);
    }
    if (!bData || !bytesPerSecond)
        return false;
    seconds = (double)len / bytesPerSecond;
    return true;
}

} // namespace

SoundMatch CompareSound(const std::string& path, const std::vector<uint8_t>& jo, const std::vector<uint8_t>& ja,
                        std::string* pDetail)
{
    const std::string ext = Ext(path);
    size_t sa = 0, ea = 0, sb = 0, eb = 0;
    double ta = -1, tb = -1;
    if (ext == ".mp3")
    {
        Mp3Audio(jo, sa, ea);
        Mp3Audio(ja, sb, eb);
        if (ea - sa == eb - sb && !memcmp(jo.data() + sa, ja.data() + sb, ea - sa))
            return SoundMatch::TagsOnly;
        ta = Mp3Seconds(jo, sa, ea);
        tb = Mp3Seconds(ja, sb, eb);
    }
    else if (ext == ".wav")
    {
        size_t la = 0, lb = 0;
        if (!WavData(jo, sa, la, ta) || !WavData(ja, sb, lb, tb))
            return SoundMatch::Unread;
        if (la == lb && !memcmp(jo.data() + sa, ja.data() + sb, la))
            return SoundMatch::TagsOnly;
    }
    else
    {
        return SoundMatch::Unread;
    }
    if (ta < 0 || tb < 0)
        return SoundMatch::Unread;
    if (pDetail)
    {
        char aBuf[96];
        snprintf(aBuf, sizeof(aBuf), "JO %.3f s, JA %.3f s", ta, tb);
        *pDetail = aBuf;
    }
    return (ta - tb <= 0.03 && tb - ta <= 0.03) ? SoundMatch::SameLength : SoundMatch::OtherLength;
}

Diff Describe(const std::string& path, const std::vector<uint8_t>& jo, const std::vector<uint8_t>& ja)
{
    Diff d;
    char aBuf[256];

    if (Ext(path) == ".mp3" || Ext(path) == ".wav")
    {
        switch (CompareSound(path, jo, ja, &d.detail))
        {
            case SoundMatch::TagsOnly:
                d.category = "sound: tags only";
                break;
            case SoundMatch::SameLength:
                d.category = "sound: same length";
                break;
            case SoundMatch::OtherLength:
                d.category = "sound: other length";
                break;
            case SoundMatch::Unread:
                d.category = "sound: unread";
                break;
        }
        return d;
    }

    if (!IsTextExt(Ext(path)))
    {
        d.category = (jo.size() == ja.size()) ? "binary: same size" : "binary: size differs";
        snprintf(aBuf, sizeof(aBuf), "JO %zu bytes, JA %zu (%+lld)", jo.size(), ja.size(),
                 (long long)ja.size() - (long long)jo.size());
        d.detail = aBuf;
        return d;
    }

    const std::vector<std::string> lo = SplitOn(NormaliseText(jo.data(), jo.size()), '\n');
    const std::vector<std::string> la = SplitOn(NormaliseText(ja.data(), ja.size()), '\n');
    if (lo.size() != la.size())
    {
        d.category = "structure";
        snprintf(aBuf, sizeof(aBuf), "JO %zu lines, JA %zu", lo.size(), la.size());
        d.detail = aBuf;
        return d;
    }

    bool bNumber = false;
    bool bName = false;
    for (size_t i = 0; i < lo.size(); i++)
    {
        if (lo[i] == la[i])
            continue;
        const std::vector<std::string> to = SplitOn(lo[i], ' ');
        const std::vector<std::string> ta = SplitOn(la[i], ' ');
        if (to.size() != ta.size())
        {
            d.category = "structure";
            snprintf(aBuf, sizeof(aBuf), "line %zu: JO %zu fields, JA %zu", i + 1, to.size(), ta.size());
            d.detail = aBuf;
            return d;
        }
        for (size_t k = 0; k < to.size(); k++)
        {
            if (to[k] == ta[k])
                continue;
            if (IsNumberToken(to[k]) && IsNumberToken(ta[k]))
                bNumber = true;
            else
                bName = true;
            if (d.detail.empty())
            {
                snprintf(aBuf, sizeof(aBuf), "first at normalised line %zu: %s -> %s", i + 1, Printable(to[k]).c_str(),
                         Printable(ta[k]).c_str());
                d.detail = aBuf;
            }
        }
    }
    if (bNumber && bName)
        d.category = "parameters: name and number";
    else if (bName)
        d.category = "parameters: name";
    else
        d.category = "parameters: number";
    return d;
}

// ---------------------------------------------------------------------------
// The consolidation rules. Each says whose decision it is. Two are the
// defaults of the plan (docs/DF3/Asset-Migration-Plan.md section 5, question
// 2), put to the owner on 24.09 and not yet answered; they only ever keep or
// merge, they drop nothing, and a changed answer is a changed line here and a
// fresh manifest. Everything no rule covers is OPEN.

Action Rule(const std::string& path, Verdict v, const std::string& category)
{
    if (v == Verdict::Same)
        return {"MERGE", "identical bytes"};
    if (v == Verdict::Spelling)
        return {"MERGE", "same content, written differently; Academy's bytes (plan 5.2, default)"};

    // Sounds: the owner's rule of 24.09, see CompareSound. An unread one
    // stays OPEN.
    if (category == "sound: tags only")
        return {"MERGE", "owner 2026-09-24: only the tags differ, the sound is the same"};
    if (category == "sound: same length")
        return {"MERGE-PICK(ja)", "owner 2026-09-24: the same length in another encoding; Academy's, checked by ear"};
    if (category == "sound: other length")
        return {"KEEP-BOTH", "owner 2026-09-24: a different recording; each game keeps its own"};

    const std::string ext = Ext(path);
    // A .shader file is a collection of materials, and two games' copies of
    // one differ in some materials and not others. Owner, 24.09 ("take the
    // rule"): decided per material -- the same in both goes to shared, one
    // game's only to its layer, different to each game's own.
    if (ext == ".shader")
        return {"PER-MATERIAL", "owner 2026-09-24: decided material by material"};
    // Pictures, models, animation and video that differ: a person looks at
    // both, as DF2's owner decided for DF2's binary art. Until then each game
    // keeps its own, so nothing is lost.
    static const char* const kArt[] = {".jpg", ".tga", ".png", ".md3", ".glm", ".gla"};
    for (const char* p : kArt)
    {
        if (ext == p)
            return {"ART-PASS", "binary art, decided by eye; each keeps its own until then (plan 5.2, default)"};
    }
    return {"OPEN", "no rule covers it: the owner decides"};
}

const char* NotAnAsset(const std::string& path)
{
    if (path.compare(0, 6, "saves/") == 0)
        return "a player's saved games";
    if (path.compare(0, 11, "levelshots/") == 0)
        return "retail level screenshots are not used in DF3 (owner 06.12)";
    // sound/chars/ is the English speech; chr_d, chr_e and chr_f are German,
    // Spanish and French.
    if (path.compare(0, 10, "sound/chr_") == 0)
        return "speech in another language; only English is taken (DF-Shared-Formats section 2, owner 05.09)";
    if (path.find('/') == std::string::npos)
    {
        const std::string ext = Ext(path);
        if (ext == ".cfg" || ext == ".bak" || ext == ".vdf")
            return "configuration a player's install writes";
    }
    const std::string ext = Ext(path);
    if (ext == ".dll" || ext == ".qvm" || ext == ".so")
        return "a module of the retail executables, not an asset";
    // Audio and video stay in retail / outside data/ (owner 26.10-28.10 / MIG-17).
    if (ext == ".mp3" || ext == ".wav" || ext == ".roq" || ext == ".mov")
        return "audio and video are not migrated into data/ (owner 26.10-28.10)";
    {
        const size_t slash = path.rfind('/');
        const std::string base = path.substr(slash == std::string::npos ? 0 : slash + 1);
        if (base == "desktop.ini")
            return "Windows Explorer metadata, not an asset";
    }
    // Multiplayer maps: multiplayer is removed from DF3. Academy keeps them
    // under maps/mp/; Outcast puts them beside the campaign's, named by mode.
    if (ext == ".bsp" || ext == ".aas")
    {
        if (path.compare(0, 8, "maps/mp/") == 0)
            return "a multiplayer map; no multiplayer in DF3 (plan 2)";
        const size_t slash = path.rfind('/');
        const std::string base = path.substr(slash == std::string::npos ? 0 : slash + 1);
        static const char* const kModes[] = {"ffa_", "ctf_", "duel_", "siege_", "mp_", "pit"};
        for (const char* p : kModes)
        {
            if (base.compare(0, strlen(p), p) == 0)
                return "a multiplayer map; no multiplayer in DF3 (plan 2)";
        }
    }
    // The capture-the-flag flags (b_flag, r_flag and their _ysal): no code of
    // either campaign names models/flags/ (grep 24.09), and the owner threw
    // them out on 24.09.
    if (path.compare(0, 13, "models/flags/") == 0)
        return "a multiplayer flag; thrown out by the owner (24.09)";
    // Their icons -- the status bar's flag states -- and every multiplayer HUD
    // icon, gfx/hud/mpi_*: the flags' and the power-ups' (dark and light
    // side, force boon, ysalamiri). No code of ours names any of them (grep
    // 24.09); the owner threw them out on 24.09.
    if (path.compare(0, 12, "gfx/hud/mpi_") == 0 || path.compare(0, 25, "ui/assets/statusbar/flag_") == 0)
        return "a multiplayer HUD icon; thrown out by the owner (24.09)";
    // Multiplayer's own models and skins, thrown out by the owner on 25.09
    // (plan section 11, mig/mponly.txt): nothing single player reads - its
    // maps, scripts, NPCs, vehicles, weapons, sabers, effects, menus or our
    // code - names any of them.
    //   The models of models/map_objects/mp/: the force holocrons, the
    //   power-ups and items of multiplayer, the flag base, siege's crystals
    //   and sceptre. The models only: single player's own models draw
    //   pictures from there (Outcast's force_holocrons, Academy's
    //   desert/emitter, items/sphere). With them mp.gla, the multiplayer
    //   turret chair's skeleton.
    if (path.compare(0, 22, "models/map_objects/mp/") == 0 && (ext == ".md3" || ext == ".glm" || ext == ".gla"))
        return "a multiplayer model; thrown out by the owner (25.09, plan 11)";
    //   The models only siege maps place (maps/mp/siege_*.bsp), with their
    //   LODs; their pictures stay, single player's models may share them.
    static const char* const kSiege[] = {"models/map_objects/desert/dome",
                                         "models/map_objects/hoth/med_console",
                                         "models/map_objects/korriban/pillar_base",
                                         "models/map_objects/korriban/statue_guard",
                                         "models/map_objects/korriban/statue_guard_broken",
                                         "models/map_objects/korriban/statue_sith_dog",
                                         "models/map_objects/korriban/statue_sith_dog_broken",
                                         "models/map_objects/korriban/statue_sith_lord",
                                         "models/map_objects/vjun/control_station"};
    if (ext == ".md3")
    {
        const std::string stem = path.substr(0, path.size() - 4);
        for (const char* p : kSiege)
        {
            const size_t n = strlen(p);
            if (stem.compare(0, n, p) != 0)
                continue;
            const bool bLod = stem.size() == n + 2 && stem[n] == '_' && (stem[n + 1] == '1' || stem[n + 1] == '2');
            if (stem.size() == n || bLod)
                return "a model only siege maps place; thrown out by the owner (25.09, plan 11)";
        }
    }
    //   The team skins (red and blue) no single player NPC or vehicle names
    //   - Academy's cultist and reborn_new NPCs and its swoop's colours do,
    //   and keep theirs - siege's skins, and Outcast's Morgan "default_mp".
    if (ext == ".skin" && path.compare(0, 15, "models/players/") == 0)
    {
        const size_t slash = path.rfind('/');
        const std::string dir = path.substr(15, slash - 15);
        const std::string base = path.substr(slash + 1);
        if ((base == "model_red.skin" || base == "model_blue.skin") && dir != "cultist" && dir != "reborn_new" &&
            dir != "swoop")
            return "a multiplayer team skin; thrown out by the owner (25.09, plan 11)";
        if (base == "model_siege.skin" || path == "models/players/morgan/model_default_mp.skin")
            return "a multiplayer skin; thrown out by the owner (25.09, plan 11)";
    }
    // The retail fonts: DF3 has a font of its own ("why keep the old retail
    // ones?" - the owner, 25.09, plan 12).
    if (path.compare(0, 6, "fonts/") == 0)
        return "a retail font; DF3 has its own (the owner, 25.09, plan 12)";
    // The pictures and materials only multiplayer names (the owner, 25.09,
    // plan 12; the lists and how they were made: mp_only.inc). A picture
    // by its name without the extension; a material by its name, which has
    // none.
    {
        const bool bPicture = ext == ".tga" || ext == ".jpg" || ext == ".jpeg" || ext == ".png";
        const std::string stem = bPicture ? path.substr(0, path.size() - ext.size()) : path;
        auto listed = [&stem](const char* const* first, const char* const* last) {
            return std::binary_search(first, last, stem.c_str(),
                                      [](const char* a, const char* b) { return strcmp(a, b) < 0; });
        };
        if (bPicture && listed(std::begin(kMpOnlyPictures), std::end(kMpOnlyPictures)))
            return "a picture only multiplayer names; thrown out by the owner (25.09, plan 12)";
        if (ext.empty() && listed(std::begin(kMpOnlyMaterials), std::end(kMpOnlyMaterials)))
            return "a material only multiplayer names; thrown out by the owner (25.09, plan 12)";
    }
    return nullptr;
}

// ---------------------------------------------------------------------------
// The manifest.

const char kManifestHeader[] =
    "path\taction\tverdict\tcategory\treason\tdetail\tjo_container\tja_container\tjo_sha1\tja_sha1";

namespace
{

const size_t kManifestColumns = 10;

// Tab-separated fields, empty ones kept.
std::vector<std::string> SplitTabs(const std::string& line)
{
    return SplitOn(line, '\t');
}

} // namespace

bool ParseManifest(const std::string& text, std::map<std::string, ManifestRow>& out, std::string& err)
{
    bool bHeader = false;
    size_t lineNo = 0;
    size_t start = 0;
    char aBuf[64];

    out.clear();
    while (start < text.size())
    {
        size_t end = text.find('\n', start);
        if (end == std::string::npos)
            end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        lineNo++;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (line.empty() || line[0] == '#')
            continue;

        snprintf(aBuf, sizeof(aBuf), "manifest line %zu: ", lineNo);
        if (!bHeader)
        {
            if (line != kManifestHeader)
            {
                err = std::string(aBuf) + "not the header this reader knows";
                return false;
            }
            bHeader = true;
            continue;
        }
        const std::vector<std::string> f = SplitTabs(line);
        if (f.size() != kManifestColumns)
        {
            err = std::string(aBuf) + "wrong number of columns";
            return false;
        }
        ManifestRow r;
        r.path = f[0];
        r.action = f[1];
        r.joSha1 = f[8];
        r.jaSha1 = f[9];
        if (!out.emplace(r.path, r).second)
        {
            err = std::string(aBuf) + "path given twice: " + r.path;
            return false;
        }
    }
    if (!bHeader)
    {
        err = "manifest: no header row";
        return false;
    }
    return true;
}

bool RowMatches(const ManifestRow& row, const std::string& joSha1, const std::string& jaSha1, std::string& err)
{
    if (row.joSha1 != joSha1)
    {
        err = row.path + ": the Outcast bytes are not the ones the manifest decided about";
        return false;
    }
    if (row.jaSha1 != jaSha1)
    {
        err = row.path + ": the Academy bytes are not the ones the manifest decided about";
        return false;
    }
    return true;
}

bool Place(const std::string& path, bool bJo, bool bJa, const ManifestRow* pRow, std::vector<Placement>& out,
           std::string& err)
{
    out.clear();
    if (!bJo && !bJa)
    {
        err = path + ": shipped by neither game";
        return false;
    }
    if (!(bJo && bJa))
    {
        if (pRow)
        {
            err = path + ": the manifest has a row for it, but only one game ships it";
            return false;
        }
        out.push_back({(bJo ? "jo/" : "ja/") + path, bJo ? Side::Jo : Side::Ja});
        return true;
    }
    if (!pRow)
    {
        err = path + ": both games ship it and the manifest has no row";
        return false;
    }

    const std::string& a = pRow->action;
    if (a == "MERGE" || a == "MERGE-PICK(ja)")
        out.push_back({"shared/" + path, Side::Ja});
    else if (a == "MERGE-PICK(jo)")
        out.push_back({"shared/" + path, Side::Jo});
    else if (a == "KEEP-BOTH" || a == "ART-PASS" || a == "PER-MATERIAL")
    {
        out.push_back({"jo/" + path, Side::Jo});
        out.push_back({"ja/" + path, Side::Ja});
    }
    else
    {
        err = path + ": action " + (a.empty() ? std::string("(empty)") : a) +
              " -- the owner has not decided it, and the migration does not decide for him";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// ZIP.

namespace
{

uint32_t U16(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8);
}

uint32_t U32(const uint8_t* p)
{
    return U16(p) | (U16(p + 2) << 16);
}

bool ReadAt(FILE* f, long at, void* p, size_t n)
{
    return fseek(f, at, SEEK_SET) == 0 && fread(p, 1, n, f) == n;
}

} // namespace

bool ZipList(FILE* f, std::vector<ZipEntry>& out, std::string& err)
{
    out.clear();
    if (fseek(f, 0, SEEK_END) != 0)
    {
        err = "cannot seek";
        return false;
    }
    const long fileSize = ftell(f);
    if (fileSize < 22)
    {
        err = "not a ZIP archive: too short";
        return false;
    }

    // The end-of-central-directory record: 22 bytes plus a comment of at most
    // 65535, so it is found by scanning back from the end, never further.
    const long tailLen = std::min<long>(fileSize, 22 + 65535);
    std::vector<uint8_t> tail((size_t)tailLen);
    if (!ReadAt(f, fileSize - tailLen, tail.data(), tail.size()))
    {
        err = "cannot read the end of the archive";
        return false;
    }
    long eocd = -1;
    for (long at = tailLen - 22; at >= 0; at--)
    {
        if (U32(&tail[(size_t)at]) == 0x06054b50u)
        {
            eocd = at;
            break;
        }
    }
    if (eocd < 0)
    {
        err = "not a ZIP archive: no end-of-central-directory record";
        return false;
    }
    const uint8_t* e = &tail[(size_t)eocd];
    const uint32_t count = U16(e + 10);
    const uint32_t dirSize = U32(e + 12);
    const uint32_t dirAt = U32(e + 16);
    if (count == 0xffffu || dirAt == 0xffffffffu)
    {
        err = "a ZIP64 archive, which this reader refuses rather than reads wrongly";
        return false;
    }
    if ((long)dirAt + (long)dirSize > fileSize)
    {
        err = "the central directory runs past the end of the archive";
        return false;
    }
    std::vector<uint8_t> dir(dirSize);
    if (dirSize && !ReadAt(f, (long)dirAt, dir.data(), dir.size()))
    {
        err = "cannot read the central directory";
        return false;
    }

    size_t at = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        if (at + 46 > dir.size() || U32(&dir[at]) != 0x02014b50u)
        {
            err = "the central directory is damaged";
            return false;
        }
        const uint8_t* p = &dir[at];
        ZipEntry z;
        z.method = U16(p + 10);
        z.crc = U32(p + 16);
        z.packed = U32(p + 20);
        z.size = U32(p + 24);
        const uint32_t nameLen = U16(p + 28);
        const uint32_t skip = U16(p + 30) + U16(p + 32);
        z.localOffset = U32(p + 42);
        if (at + 46 + nameLen > dir.size())
        {
            err = "the central directory is damaged";
            return false;
        }
        z.name.assign((const char*)p + 46, nameLen);
        at += 46 + nameLen + skip;
        // Directories are entries too, with a trailing slash and no bytes.
        if (!z.name.empty() && z.name.back() != '/')
            out.push_back(z);
    }
    return true;
}

bool ZipRead(FILE* f, const ZipEntry& z, std::vector<uint8_t>& out, std::string& err)
{
    out.clear();
    uint8_t local[30];
    if (!ReadAt(f, (long)z.localOffset, local, sizeof(local)) || U32(local) != 0x04034b50u)
    {
        err = z.name + ": its local header is not where the directory says";
        return false;
    }
    const long data = (long)z.localOffset + 30 + (long)U16(local + 26) + (long)U16(local + 28);
    std::vector<uint8_t> packed(z.packed);
    if (z.packed && !ReadAt(f, data, packed.data(), packed.size()))
    {
        err = z.name + ": the archive ends inside it";
        return false;
    }
    out.resize(z.size);
    if (z.method == 0)
    {
        if (z.packed != z.size)
        {
            err = z.name + ": stored, but its two sizes differ";
            return false;
        }
        if (z.size)
            memcpy(out.data(), packed.data(), z.size);
    }
    else if (z.method == 8)
    {
        // Raw deflate: a ZIP member carries no zlib header, which is what the
        // negative window size tells inflate.
        z_stream s;
        memset(&s, 0, sizeof(s));
        if (inflateInit2(&s, -MAX_WBITS) != Z_OK)
        {
            err = "inflateInit2 failed";
            return false;
        }
        s.next_in = packed.data();
        s.avail_in = (uInt)packed.size();
        s.next_out = out.data();
        s.avail_out = (uInt)out.size();
        const int rc = inflate(&s, Z_FINISH);
        const uLong produced = s.total_out;
        inflateEnd(&s);
        if (rc != Z_STREAM_END || produced != z.size)
        {
            err = z.name + ": the deflate stream does not inflate to the size the directory gives";
            return false;
        }
    }
    else
    {
        err = z.name + ": compression method " + std::to_string(z.method) + " is not read (stored and deflate are)";
        return false;
    }
    if ((uint32_t)crc32(0L, out.empty() ? Z_NULL : out.data(), (uInt)out.size()) != z.crc)
    {
        err = z.name + ": CRC-32 does not match the directory";
        out.clear();
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// A game's base/ directory.

namespace
{

// FS_PathCmp: case-insensitive, and a backslash is a slash.
bool PathLess(const std::string& a, const std::string& b)
{
    return NormalisePath(a) < NormalisePath(b);
}

void Shadow(Entry& winner, const std::string& name, bool bDiffers)
{
    if (!winner.shadowed.empty())
        winner.shadowed += ' ';
    winner.shadowed += name;
    if (bDiffers)
        winner.shadowed += '!';
}

} // namespace

bool OpenGame(const std::string& baseDir, Game& game, std::string& err)
{
    namespace fs = std::filesystem;
    std::error_code ec;

    game = Game();
    game.dir = baseDir;

    std::vector<std::string> pk3s;
    for (fs::directory_iterator it(baseDir, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file(ec))
            continue;
        const std::string name = it->path().filename().string();
        if (Ext(NormalisePath(name)) == ".pk3")
            pk3s.push_back(name);
    }
    if (ec)
    {
        err = "cannot list " + baseDir + ": " + ec.message();
        return false;
    }
    if (pk3s.empty())
    {
        err = baseDir + ": no pk3 -- not a game's base directory";
        return false;
    }
    std::sort(pk3s.begin(), pk3s.end(), PathLess);

    for (const std::string& name : pk3s)
    {
        const std::string full = baseDir + "/" + name;
        FILE* f = fopen(full.c_str(), "rb");
        std::vector<ZipEntry> list;
        std::string why;
        if (!f || !ZipList(f, list, why))
        {
            if (f)
                fclose(f);
            err = "cannot open container " + full + (why.empty() ? "" : ": " + why);
            CloseGame(game);
            return false;
        }
        game.containers.push_back(name);
        game.files.push_back(f);
        game.zips.push_back(std::move(list));
    }

    // The last pk3 is searched first, so walk them backwards: the first to
    // claim a path is the copy the engine reads.
    for (int k = (int)game.containers.size() - 1; k >= 0; k--)
    {
        const std::vector<ZipEntry>& list = game.zips[(size_t)k];
        for (size_t i = 0; i < list.size(); i++)
        {
            const std::string key = NormalisePath(list[i].name);
            if (const char* pWhy = NotAnAsset(key))
            {
                game.skipped.emplace(key, pWhy);
                continue;
            }
            auto it = game.entries.find(key);
            if (it != game.entries.end())
            {
                const bool bDiffers = it->second.size != list[i].size || it->second.crc != list[i].crc;
                Shadow(it->second, game.containers[(size_t)k], bDiffers);
                continue;
            }
            Entry e;
            e.container = k;
            e.zipIndex = i;
            e.size = list[i].size;
            e.crc = list[i].crc;
            game.entries.emplace(key, e);
        }
    }

    // Then the loose directory, searched after every pk3.
    for (fs::recursive_directory_iterator it(baseDir, ec), end; !ec && it != end; it.increment(ec))
    {
        if (!it->is_regular_file(ec))
            continue;
        const std::string rel = NormalisePath(fs::relative(it->path(), baseDir, ec).generic_string());
        if (ec || Ext(rel) == ".pk3")
            continue;
        if (const char* pWhy = NotAnAsset(rel))
        {
            game.skipped.emplace(rel, pWhy);
            continue;
        }
        auto found = game.entries.find(rel);
        if (found != game.entries.end())
        {
            Shadow(found->second, "(loose)", true);
            continue;
        }
        Entry e;
        e.loosePath = it->path().string();
        e.size = (uint32_t)it->file_size(ec);
        game.entries.emplace(rel, e);
    }
    if (ec)
    {
        err = "cannot walk " + baseDir + ": " + ec.message();
        CloseGame(game);
        return false;
    }
    return true;
}

void CloseGame(Game& game)
{
    for (FILE* f : game.files)
    {
        if (f)
            fclose(f);
    }
    game.files.clear();
    game.zips.clear();
    game.containers.clear();
    game.entries.clear();
    game.skipped.clear();
}

bool ReadEntry(const Game& game, const Entry& e, std::vector<uint8_t>& out, std::string& err)
{
    if (e.container < 0)
    {
        FILE* f = fopen(e.loosePath.c_str(), "rb");
        if (!f)
        {
            err = e.loosePath + ": cannot open";
            return false;
        }
        out.resize(e.size);
        const bool bOk = !e.size || fread(out.data(), 1, out.size(), f) == out.size();
        fclose(f);
        if (!bOk)
            err = e.loosePath + ": short read";
        return bOk;
    }
    const size_t k = (size_t)e.container;
    return ZipRead(game.files[k], game.zips[k][e.zipIndex], out, err);
}

} // namespace df3migrate
