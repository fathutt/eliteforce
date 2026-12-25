/*
===========================================================================
Copyright (C) 2026 DF3 Engine contributors

DF3 Engine is free software; you can redistribute it and/or modify it under
the terms of the GNU General Public License version 2 as published by the
Free Software Foundation -- version 2 only, not "or any later version".
===========================================================================
*/

#ifndef DF3_TOOLS_MIGRATE_IMAGE_H
#define DF3_TOOLS_MIGRATE_IMAGE_H

// Pictures for df3migrate (AMG-01, slice 1): the retail TGA read, and PNG
// written. Pure functions over bytes, under tests/migrate_test.cpp.

#include <stddef.h>
#include <stdint.h>

#include <string>
#include <vector>

namespace df3migrate
{

struct Image
{
    uint32_t width = 0;
    uint32_t height = 0;
    int channels = 0;            // 3 (RGB) or 4 (RGBA)
    std::vector<uint8_t> pixels; // top row first, channels bytes a pixel
};

// A retail TGA: type 2 or 10, 24 or 32 bits, no colour map, either origin,
// any image ID length. Refuses a run that would write past the picture and a
// file that ends before the picture does.
bool DecodeTga(const uint8_t* pData, size_t size, Image& out, std::string& err);

// Drops an alpha channel that is 255 everywhere: RGBA becomes RGB. Lossless,
// and the engine blends by the shader's words, not by whether the file has
// alpha. Returns whether it dropped one.
bool DropOpaqueAlpha(Image& img);

// The PNG of an image: 8 bits a channel, RGB or RGBA, no interlace.
std::vector<uint8_t> EncodePng(const Image& img);

// Is this a PNG whose header chunk is where a PNG's is. The retail PNGs are
// copied as they are; this is the check that they are what they say.
bool LooksLikePng(const uint8_t* pData, size_t size, uint32_t* pWidth, uint32_t* pHeight);

// Is this a JPEG: the start-of-image marker and a marker after it.
bool LooksLikeJpeg(const uint8_t* pData, size_t size);

// Decodes a retail JPEG into an 8-bit RGB image for lossless PNG output in data/.
bool DecodeJpeg(const uint8_t* pData, size_t size, Image& out, std::string& err);

// Decodes a retail DDS (DXT1, DXT3, DXT5, or uncompressed 24/32-bit) into RGB/RGBA.
bool DecodeDds(const uint8_t* pData, size_t size, Image& out, std::string& err);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_IMAGE_H
