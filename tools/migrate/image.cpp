/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/image.h"

#include <string.h>

#include <zlib.h>

namespace df3migrate
{

bool DecodeTga(const uint8_t* p, size_t size, Image& out, std::string& err)
{
    out = Image();
    if (size < 18)
    {
        err = "TGA: shorter than its header";
        return false;
    }
    const uint32_t idLen = p[0];
    const uint32_t cmapType = p[1];
    const uint32_t type = p[2];
    const uint32_t w = (uint32_t)p[12] | ((uint32_t)p[13] << 8);
    const uint32_t h = (uint32_t)p[14] | ((uint32_t)p[15] << 8);
    const uint32_t bpp = p[16];
    const bool bTop = (p[17] & 0x20) != 0;

    if (cmapType != 0)
    {
        err = "TGA: a colour-mapped file, which no retail TGA is";
        return false;
    }
    if (type != 2 && type != 10)
    {
        err = "TGA: image type " + std::to_string(type) + " (only 2 and 10 are read)";
        return false;
    }
    if (bpp != 24 && bpp != 32)
    {
        err = "TGA: " + std::to_string(bpp) + " bits a pixel (only 24 and 32 are read)";
        return false;
    }
    if (w == 0 || h == 0)
    {
        err = "TGA: an empty picture";
        return false;
    }

    const size_t bytes = bpp / 8;
    const size_t count = (size_t)w * h;
    std::vector<uint8_t> file(count * bytes); // pixels in file order: BGR(A), first row first
    size_t at = 18 + idLen;

    if (type == 2)
    {
        if (at + file.size() > size)
        {
            err = "TGA: the file ends inside the picture";
            return false;
        }
        memcpy(file.data(), p + at, file.size());
    }
    else
    {
        size_t done = 0;
        while (done < count)
        {
            if (at >= size)
            {
                err = "TGA: the file ends inside the picture";
                return false;
            }
            const uint32_t head = p[at++];
            const size_t n = (head & 0x7f) + 1;
            if (done + n > count)
            {
                err = "TGA: a run goes past the end of the picture";
                return false;
            }
            if (head & 0x80)
            {
                if (at + bytes > size)
                {
                    err = "TGA: the file ends inside a run";
                    return false;
                }
                for (size_t i = 0; i < n; i++)
                    memcpy(&file[(done + i) * bytes], p + at, bytes);
                at += bytes;
            }
            else
            {
                if (at + n * bytes > size)
                {
                    err = "TGA: the file ends inside a run";
                    return false;
                }
                memcpy(&file[done * bytes], p + at, n * bytes);
                at += n * bytes;
            }
            done += n;
        }
    }

    out.width = w;
    out.height = h;
    out.channels = (bpp == 32) ? 4 : 3;
    out.pixels.resize(count * (size_t)out.channels);
    for (uint32_t y = 0; y < h; y++)
    {
        // Bottom-up unless the descriptor says top-down; the output is top-down.
        const uint32_t srcRow = bTop ? y : h - 1 - y;
        for (uint32_t x = 0; x < w; x++)
        {
            const uint8_t* s = &file[((size_t)srcRow * w + x) * bytes];
            uint8_t* d = &out.pixels[((size_t)y * w + x) * (size_t)out.channels];
            d[0] = s[2];
            d[1] = s[1];
            d[2] = s[0];
            if (out.channels == 4)
                d[3] = s[3];
        }
    }
    return true;
}

bool DropOpaqueAlpha(Image& img)
{
    if (img.channels != 4)
        return false;
    const size_t count = (size_t)img.width * img.height;
    for (size_t i = 0; i < count; i++)
    {
        if (img.pixels[i * 4 + 3] != 255)
            return false;
    }
    std::vector<uint8_t> rgb(count * 3);
    for (size_t i = 0; i < count; i++)
        memcpy(&rgb[i * 3], &img.pixels[i * 4], 3);
    img.pixels.swap(rgb);
    img.channels = 3;
    return true;
}

namespace
{

void PutBe32(std::vector<uint8_t>& b, uint32_t v)
{
    b.push_back((uint8_t)(v >> 24));
    b.push_back((uint8_t)(v >> 16));
    b.push_back((uint8_t)(v >> 8));
    b.push_back((uint8_t)v);
}

void Chunk(std::vector<uint8_t>& png, const char* pType, const std::vector<uint8_t>& data)
{
    PutBe32(png, (uint32_t)data.size());
    const size_t typeAt = png.size();
    png.insert(png.end(), pType, pType + 4);
    png.insert(png.end(), data.begin(), data.end());
    const uint32_t crc = (uint32_t)crc32(0L, &png[typeAt], (uInt)(png.size() - typeAt));
    PutBe32(png, crc);
}

uint32_t Be32(const uint8_t* p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3];
}

const uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};

} // namespace

std::vector<uint8_t> EncodePng(const Image& img)
{
    const size_t stride = (size_t)img.width * (size_t)img.channels;
    std::vector<uint8_t> raw;
    raw.reserve((stride + 1) * img.height);
    for (uint32_t y = 0; y < img.height; y++)
    {
        raw.push_back(0); // filter: none
        raw.insert(raw.end(), img.pixels.begin() + (ptrdiff_t)(y * stride),
                   img.pixels.begin() + (ptrdiff_t)((y + 1) * stride));
    }
    uLongf packedLen = compressBound((uLong)raw.size());
    std::vector<uint8_t> packed(packedLen);
    compress2(packed.data(), &packedLen, raw.data(), (uLong)raw.size(), 9);
    packed.resize(packedLen);

    std::vector<uint8_t> ihdr;
    PutBe32(ihdr, img.width);
    PutBe32(ihdr, img.height);
    ihdr.push_back(8);                            // bit depth
    ihdr.push_back(img.channels == 4 ? 6 : 2);    // colour type: RGBA or RGB
    ihdr.push_back(0);                            // deflate
    ihdr.push_back(0);                            // adaptive filtering
    ihdr.push_back(0);                            // no interlace

    std::vector<uint8_t> png(kSignature, kSignature + 8);
    Chunk(png, "IHDR", ihdr);
    Chunk(png, "IDAT", packed);
    Chunk(png, "IEND", std::vector<uint8_t>());
    return png;
}

bool LooksLikePng(const uint8_t* p, size_t size, uint32_t* pWidth, uint32_t* pHeight)
{
    if (size < 8 + 25 || memcmp(p, kSignature, 8) != 0 || Be32(p + 8) != 13 || memcmp(p + 12, "IHDR", 4) != 0)
        return false;
    if (pWidth)
        *pWidth = Be32(p + 16);
    if (pHeight)
        *pHeight = Be32(p + 20);
    return true;
}

bool LooksLikeJpeg(const uint8_t* p, size_t size)
{
    return size >= 4 && p[0] == 0xff && p[1] == 0xd8 && p[2] == 0xff;
}

} // namespace df3migrate
