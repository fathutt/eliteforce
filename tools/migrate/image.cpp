/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#include "tools/migrate/image.h"

#include <setjmp.h>
#include <stdio.h>
#include <string.h>

#include <jpeglib.h>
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

namespace
{

struct JpegErrMgr
{
    jpeg_error_mgr pub;
    jmp_buf env;
    char msg[JMSG_LENGTH_MAX];
};

void JpegErrorExit(j_common_ptr cinfo)
{
    JpegErrMgr* err = reinterpret_cast<JpegErrMgr*>(cinfo->err);
    (*cinfo->err->format_message)(cinfo, err->msg);
    longjmp(err->env, 1);
}

void JpegOutputMessage(j_common_ptr)
{
    // Suppress stderr chatter on corrupt inputs; errors go through err.
}

} // namespace

bool DecodeJpeg(const uint8_t* p, size_t size, Image& out, std::string& err)
{
    out = Image();
    if (!LooksLikeJpeg(p, size))
    {
        err = "JPEG: missing SOI marker";
        return false;
    }

    jpeg_decompress_struct cinfo;
    JpegErrMgr jerr;
    cinfo.err = jpeg_std_error(&jerr.pub);
    jerr.pub.error_exit = JpegErrorExit;
    jerr.pub.output_message = JpegOutputMessage;
    jerr.msg[0] = '\0';

    if (setjmp(jerr.env))
    {
        jpeg_destroy_decompress(&cinfo);
        err = std::string("JPEG: ") + (jerr.msg[0] ? jerr.msg : "decode failed");
        return false;
    }

    jpeg_create_decompress(&cinfo);
    jpeg_mem_src(&cinfo, p, static_cast<unsigned long>(size));
    jpeg_read_header(&cinfo, TRUE);
    cinfo.out_color_space = JCS_RGB;
    jpeg_start_decompress(&cinfo);

    const uint32_t w = static_cast<uint32_t>(cinfo.output_width);
    const uint32_t h = static_cast<uint32_t>(cinfo.output_height);
    const int comps = cinfo.output_components;
    if (w == 0 || h == 0 || comps != 3)
    {
        jpeg_destroy_decompress(&cinfo);
        err = "JPEG: unsupported dimensions or channel count";
        return false;
    }

    out.width = w;
    out.height = h;
    out.channels = 3;
    out.pixels.resize(static_cast<size_t>(w) * h * 3u);

    const size_t stride = static_cast<size_t>(w) * 3u;
    while (cinfo.output_scanline < cinfo.output_height)
    {
        JSAMPROW row = out.pixels.data() + static_cast<size_t>(cinfo.output_scanline) * stride;
        jpeg_read_scanlines(&cinfo, &row, 1);
    }

    jpeg_finish_decompress(&cinfo);
    jpeg_destroy_decompress(&cinfo);
    return true;
}

namespace
{

uint32_t RdLe32(const uint8_t* p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint16_t RdLe16(const uint8_t* p)
{
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

void UnpackRgb565(uint16_t c, uint8_t out[3])
{
    uint32_t r = (c >> 11) & 31u;
    uint32_t g = (c >> 5) & 63u;
    uint32_t b = c & 31u;
    out[0] = (uint8_t)((r << 3) | (r >> 2));
    out[1] = (uint8_t)((g << 2) | (g >> 4));
    out[2] = (uint8_t)((b << 3) | (b >> 2));
}

void DecodeBc1ColorBlock(const uint8_t* blk, bool fourColorAlways, uint8_t colors[4][4], uint32_t& indices)
{
    const uint16_t c0 = RdLe16(blk + 0);
    const uint16_t c1 = RdLe16(blk + 2);
    UnpackRgb565(c0, colors[0]);
    colors[0][3] = 255;
    UnpackRgb565(c1, colors[1]);
    colors[1][3] = 255;
    if (fourColorAlways || c0 > c1)
    {
        for (int ch = 0; ch < 3; ++ch)
        {
            colors[2][ch] = (uint8_t)((2u * colors[0][ch] + colors[1][ch] + 1u) / 3u);
            colors[3][ch] = (uint8_t)((colors[0][ch] + 2u * colors[1][ch] + 1u) / 3u);
        }
        colors[2][3] = 255;
        colors[3][3] = 255;
    }
    else
    {
        for (int ch = 0; ch < 3; ++ch)
        {
            colors[2][ch] = (uint8_t)((colors[0][ch] + colors[1][ch]) / 2u);
            colors[3][ch] = 0;
        }
        colors[2][3] = 255;
        colors[3][3] = 0;
    }
    indices = RdLe32(blk + 4);
}

} // namespace

bool DecodeDds(const uint8_t* p, size_t size, Image& out, std::string& err)
{
    out = Image();
    if (!p || size < 128 || memcmp(p, "DDS ", 4) != 0)
    {
        err = "DDS: missing magic header";
        return false;
    }
    const uint32_t hdrSize = RdLe32(p + 4);
    const uint32_t h = RdLe32(p + 12);
    const uint32_t w = RdLe32(p + 16);
    if (hdrSize != 124 || w == 0 || h == 0 || w > 16384 || h > 16384)
    {
        err = "DDS: invalid dimensions or header size";
        return false;
    }

    const uint32_t pfFlags = RdLe32(p + 80);
    const uint32_t fourCC = RdLe32(p + 84);
    const uint32_t rgbBits = RdLe32(p + 88);

    const bool isFourCC = (pfFlags & 0x4u) != 0;
    const uint32_t kDxt1 = 0x31545844u; // "DXT1"
    const uint32_t kDxt3 = 0x33545844u; // "DXT3"
    const uint32_t kDxt5 = 0x35545844u; // "DXT5"

    out.width = w;
    out.height = h;
    out.channels = 4;
    out.pixels.resize((size_t)w * (size_t)h * 4u, 255u);

    if (isFourCC && (fourCC == kDxt1 || fourCC == kDxt3 || fourCC == kDxt5))
    {
        const uint32_t bw = (w + 3u) / 4u;
        const uint32_t bh = (h + 3u) / 4u;
        const size_t blkBytes = (fourCC == kDxt1) ? 8u : 16u;
        if (128u + (size_t)bw * (size_t)bh * blkBytes > size)
        {
            err = "DDS: truncated compressed surface";
            return false;
        }
        const uint8_t* src = p + 128;
        for (uint32_t by = 0; by < bh; ++by)
        {
            for (uint32_t bx = 0; bx < bw; ++bx)
            {
                const uint8_t* blk = src + ((size_t)by * bw + bx) * blkBytes;
                uint8_t colors[4][4];
                uint32_t cidx = 0;
                uint8_t alphaLut[8] = {};
                uint64_t aBits = 0;

                if (fourCC == kDxt1)
                {
                    DecodeBc1ColorBlock(blk, false, colors, cidx);
                }
                else if (fourCC == kDxt3)
                {
                    for (int k = 0; k < 8; ++k)
                        aBits |= ((uint64_t)blk[k]) << (k * 8);
                    DecodeBc1ColorBlock(blk + 8, true, colors, cidx);
                }
                else // DXT5
                {
                    const uint8_t a0 = blk[0];
                    const uint8_t a1 = blk[1];
                    alphaLut[0] = a0;
                    alphaLut[1] = a1;
                    if (a0 > a1)
                    {
                        for (int k = 1; k <= 6; ++k)
                            alphaLut[k + 1] = (uint8_t)(((7 - k) * a0 + k * a1 + 3) / 7);
                    }
                    else
                    {
                        for (int k = 1; k <= 4; ++k)
                            alphaLut[k + 1] = (uint8_t)(((5 - k) * a0 + k * a1 + 2) / 5);
                        alphaLut[6] = 0;
                        alphaLut[7] = 255;
                    }
                    for (int k = 0; k < 6; ++k)
                        aBits |= ((uint64_t)blk[2 + k]) << (k * 8);
                    DecodeBc1ColorBlock(blk + 8, true, colors, cidx);
                }

                for (uint32_t py = 0; py < 4; ++py)
                {
                    const uint32_t y = by * 4u + py;
                    if (y >= h)
                        continue;
                    for (uint32_t px = 0; px < 4; ++px)
                    {
                        const uint32_t x = bx * 4u + px;
                        if (x >= w)
                            continue;
                        const uint32_t pi = py * 4u + px;
                        const uint32_t ci = (cidx >> (pi * 2u)) & 3u;
                        uint8_t* dst = &out.pixels[((size_t)y * w + x) * 4u];
                        dst[0] = colors[ci][0];
                        dst[1] = colors[ci][1];
                        dst[2] = colors[ci][2];
                        if (fourCC == kDxt1)
                            dst[3] = colors[ci][3];
                        else if (fourCC == kDxt3)
                            dst[3] = (uint8_t)(((aBits >> (pi * 4u)) & 0xFu) * 17u);
                        else
                            dst[3] = alphaLut[(aBits >> (pi * 3u)) & 7u];
                    }
                }
            }
        }
        return true;
    }

    if (!isFourCC && (rgbBits == 24 || rgbBits == 32))
    {
        const size_t bpp = rgbBits / 8u;
        const size_t need = 128u + (size_t)w * (size_t)h * bpp;
        if (need > size)
        {
            err = "DDS: truncated uncompressed surface";
            return false;
        }
        const uint8_t* src = p + 128;
        const uint32_t rMask = RdLe32(p + 92);
        const bool isBgr = (rMask == 0x00FF0000u);
        for (size_t i = 0; i < (size_t)w * (size_t)h; ++i)
        {
            const uint8_t* s = src + i * bpp;
            uint8_t* d = &out.pixels[i * 4u];
            d[0] = isBgr ? s[2] : s[0];
            d[1] = s[1];
            d[2] = isBgr ? s[0] : s[2];
            d[3] = (bpp == 4) ? s[3] : 255u;
        }
        return true;
    }

    err = "DDS: unsupported pixel format";
    return false;
}

} // namespace df3migrate
