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
//
// WHY A READER OF ITS OWN AND NOT THE ENGINE'S. The tool links nothing of the
// engine (tools/migrate/migrate.h), and the TGA the two games ship is a narrow
// thing. Measured on 24.09 over all 972 of them (temp/df3/red/mig/tgatypes.txt):
// image type 2 (uncompressed) or 10 (run-length), 24 or 32 bits, no colour
// map, either origin. 32 of the 32-bit files declare zero attribute bits and
// still carry a fourth byte; the engine's loader reads it as alpha whatever the
// descriptor says, and so does this one. Anything else is refused by name.
//
// PNG IS WRITTEN WITH zlib ALONE. A PNG is a signature and three chunks, and
// the only hard part, deflate, is zlib's; libpng would add a dependency for
// what is fifty lines here. Every row is filtered "none": the tool runs once,
// and a smaller file is the next tool's business (df3convert writes what the
// engine reads).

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

// Is this a JPEG: the start-of-image marker and a marker after it. JPEG stays
// JPEG in data/ (owner, 24.09: "leave it as it is for now") -- it is already
// compressed with loss, and as PNG it would only freeze that at x3.55 the size.
bool LooksLikeJpeg(const uint8_t* pData, size_t size);

} // namespace df3migrate

#endif // DF3_TOOLS_MIGRATE_IMAGE_H
