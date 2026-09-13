/*
===========================================================================
Copyright (C) 1999 - 2005, Id Software, Inc.
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

#include "tr_local.h"

// THE GAMMA TABLE IS GONE, AND WITH IT THE LAST OF THE HARDWARE-RAMP RENDERER.
//
// s_gammatable held pow( i/255, 1/r_gamma ) shifted left by the overbright
// bits, and it was applied to TEXELS at upload. That is what a renderer does
// when the display's gamma ramp is the only tool it has: bake the correction
// into the art, or set the ramp and let the desktop do it.
//
// This one has neither problem. r_gamma is a specialization constant in
// gamma.frag, applied to the finished frame on the way to the swapchain, and
// the overbright multiply is folded into the tone curve's exposure. Every one
// of the three places that read s_gammatable was already unreachable:
//
//   R_LightScaleTexture       guarded by !deviceSupportsGamma && !vk.fboActive
//   vk_set_light_params       the same guard
//   R_GammaCorrect            returns early when there is a capture image
//
// vk.fboActive is set to qtrue at startup and never set to anything else, so
// the first two were dead the day this renderer was transplanted. The third
// became dead when the capture image stopped being conditional on
// r_ext_supersample - see vk_attachments.cpp - because a screenshot now comes
// out of a pass that has already done the encode.
//
// What is left is the overbright arithmetic and setting the hardware ramp to
// identity, which is the correct thing to do when the correction is in the
// shader: it stops a ramp somebody else left behind from applying twice.
//
// The intensity table went with r_intensity - see MAT-01 and the note where
// R_LightScaleTexture used to stand.
void R_SetColorMappings( void)
{
    if ( !tr.inited ) {
        // it may be called from window handling functions where gamma flags is now yet known/set
        return;
    }

    // setup the overbright lighting
    // negative value will force gamma in windowed mode
    tr.overbrightBits = abs(r_overBrightBits->integer);

    // allow 2 overbright bits in 24 bit, but only 1 in 16 bit
    if (glConfig.colorBits > 16) {
        if (tr.overbrightBits > 2)
            tr.overbrightBits = 2;
    }
    else {
        if (tr.overbrightBits > 1)
            tr.overbrightBits = 1;
    }
    if (tr.overbrightBits < 0)
        tr.overbrightBits = 0;

    tr.identityLight = 1.0f / (1 << tr.overbrightBits);
    tr.identityLightByte = 255 * tr.identityLight;

    if (r_gamma->value < 0.5f) {
        Cvar_Set("r_gamma", "0.5");
    }
    else if (r_gamma->value > 3.0f) {
        Cvar_Set("r_gamma", "3.0");
    }

    // An IDENTITY ramp, and it is not a leftover. The gamma correction is in
    // gamma.frag now, so a hardware ramp of any other shape would apply a
    // second one on top of it - including one this process did not set, left
    // by whatever ran before.
    if (glConfig.deviceSupportsGamma)
        WIN_SetGamma(&glConfig, s_gammatable_linear, s_gammatable_linear, s_gammatable_linear);
}

// R_LightScaleTexture AND THE INTENSITY TABLE STOOD HERE, AND r_intensity WITH
// THEM. MAT-01, decided by the owner as "do what is best and right".
//
// The pass multiplied every texel of every texture by r_intensity as it was
// uploaded, clamping to 255. Four things were wrong with it and only the first
// was ever noticed:
//
//   * IT WAS LOSSY AT THE SOURCE. The multiply was baked into the pixels and
//     nothing kept the original bytes, so anything it clipped was gone until
//     the file was read again - which is why r_intensity had to force a full
//     image reload to change at all.
//   * IT COULD ONLY BRIGHTEN. The value was clamped to one from below, so it
//     was not an exposure control; it was a one-way brightener.
//   * IT IS THE WRONG PLACE. Exposure belongs after lighting, in the HDR path
//     that already exists, where there is no clip and no reload.
//   * AND IT BREAKS PBR OUTRIGHT, which is the decisive one here. Albedo above
//     one is not physical. Scaling albedo at upload does not make a scene
//     brighter in a physically based renderer, it makes the material wrong -
//     against PBR-52, where the data decides.
//
// What it cost while doing nothing was already measured under JOB-04: on a
// t1_sour load, 97 ms of a 198 ms image prepare, 116.8 million texels read and
// written back unchanged, six per cent of a 1630 ms load. That measurement is
// why the pass was skipped when the table was the identity; this commit
// removes the reason it existed rather than the symptom.


/*
==================
R_BlendOverTexture

Apply a color blend over a set of pixels
==================
*/
void R_BlendOverTexture( unsigned char *data, const uint32_t pixelCount, uint32_t l )
{
    uint32_t i;

    static const unsigned char mipBlendColors[16][4] =
    {
        {0,0,0,0},
        {255,0,0,128},
        {0,255,0,128},
        {0,0,255,128},
        {255,0,0,128},
        {0,255,0,128},
        {0,0,255,128},
        {255,0,0,128},
        {0,255,0,128},
        {0,0,255,128},
        {255,0,0,128},
        {0,255,0,128},
        {0,0,255,128},
        {255,0,0,128},
        {0,255,0,128},
        {0,0,255,128},
    };

    const unsigned int alpha = mipBlendColors[l][3];
    const unsigned int inverseAlpha = 255 - alpha;

    const unsigned int bR = mipBlendColors[l][0] * alpha;
    const unsigned int bG = mipBlendColors[l][1] * alpha;
    const unsigned int bB = mipBlendColors[l][2] * alpha;

    for (i = 0; i < pixelCount; i++, data += 4)
    {
        data[0] = (data[0] * inverseAlpha + bR) >> 9;
        data[1] = (data[1] * inverseAlpha + bG) >> 9;
        data[2] = (data[2] * inverseAlpha + bB) >> 9;
    }
}

/*
================
MIP maps

In computer graphics, mipmaps (also MIP maps) or pyramids are pre-calculated,
optimized sequences of images, each of which is a progressively lower resolution
representation of the same image. The height and width of each image, or level, 
in the mipmap is a power of two smaller than the previous level. 
Mipmaps do not have to be square. They are intended to increase rendering speed
and reduce aliasing artifacts.
A high-resolution mipmap image is used for high-density samples, such as for 
objects close to the camera. Lower-resolution images are used as the object
appears farther away.
This is a more efficient way of downfiltering (minifying) a texture than
sampling all texels in the original texture that would contribute to a 
screen pixel; it is faster to take a constant number of samples from the
appropriately downfiltered textures. Mipmaps are widely used in 3D computer games. 

The letters "MIP" in the name are an acronym of the Latin phrase multum in parvo, 
meaning "much in little".Since mipmaps, by definition, are pre-allocated, 
additional storage space is required to take advantage of them. 
Mipmap textures are used in 3D scenes to decrease the time required to 
render a scene. They also improve the scene's realism.
================
*/
void R_MipMap( byte *out, byte *in, int width, int height ) {
    int		i, j;
    int		row;

    if (in == NULL)
        return;

    if (!r_simpleMipMaps->integer) {
        R_MipMap2((unsigned*)out, (unsigned*)in, width, height);
        return;
    }

    if (width == 1 && height == 1) {
        return;
    }

    row = width * 4;
    width >>= 1;
    height >>= 1;

    if (width == 0 || height == 0) {
        width += height;	// get largest
        for (i = 0; i < width; i++, out += 4, in += 8) {
            out[0] = (in[0] + in[4]) >> 1;
            out[1] = (in[1] + in[5]) >> 1;
            out[2] = (in[2] + in[6]) >> 1;
            out[3] = (in[3] + in[7]) >> 1;
        }
        return;
    }

    for (i = 0; i < height; i++, in += row) {
        for (j = 0; j < width; j++, out += 4, in += 8) {
            out[0] = (in[0] + in[4] + in[row + 0] + in[row + 4]) >> 2;
            out[1] = (in[1] + in[5] + in[row + 1] + in[row + 5]) >> 2;
            out[2] = (in[2] + in[6] + in[row + 2] + in[row + 6]) >> 2;
            out[3] = (in[3] + in[7] + in[row + 3] + in[row + 7]) >> 2;
        }
    }
}

void R_MipMap2( unsigned * const out, unsigned * const in, int inWidth, int inHeight ) {
    int			i, j, k;
    byte        *outpix;
    int			inWidthMask, inHeightMask;
    int			total;
    int			outWidth, outHeight;
    unsigned    *temp;

    outWidth = inWidth >> 1;
    outHeight = inHeight >> 1;

    if (out == in)
        temp = (unsigned int*)R_Hunk_AllocateTempMemory(outWidth * outHeight * 4);
    else
        temp = out;

    inWidthMask = inWidth - 1;
    inHeightMask = inHeight - 1;

    for (i = 0; i < outHeight; i++) {
        for (j = 0; j < outWidth; j++) {
            outpix = (byte*)(temp + i * outWidth + j);
            for (k = 0; k < 4; k++) {
                total =
                    1 * ((byte*)&in[((i * 2 - 1) & inHeightMask) * inWidth + ((j * 2 - 1) & inWidthMask)])[k] +
                    2 * ((byte*)&in[((i * 2 - 1) & inHeightMask) * inWidth + ((j * 2) & inWidthMask)])[k] +
                    2 * ((byte*)&in[((i * 2 - 1) & inHeightMask) * inWidth + ((j * 2 + 1) & inWidthMask)])[k] +
                    1 * ((byte*)&in[((i * 2 - 1) & inHeightMask) * inWidth + ((j * 2 + 2) & inWidthMask)])[k] +

                    2 * ((byte*)&in[((i * 2) & inHeightMask) * inWidth + ((j * 2 - 1) & inWidthMask)])[k] +
                    4 * ((byte*)&in[((i * 2) & inHeightMask) * inWidth + ((j * 2) & inWidthMask)])[k] +
                    4 * ((byte*)&in[((i * 2) & inHeightMask) * inWidth + ((j * 2 + 1) & inWidthMask)])[k] +
                    2 * ((byte*)&in[((i * 2) & inHeightMask) * inWidth + ((j * 2 + 2) & inWidthMask)])[k] +

                    2 * ((byte*)&in[((i * 2 + 1) & inHeightMask) * inWidth + ((j * 2 - 1) & inWidthMask)])[k] +
                    4 * ((byte*)&in[((i * 2 + 1) & inHeightMask) * inWidth + ((j * 2) & inWidthMask)])[k] +
                    4 * ((byte*)&in[((i * 2 + 1) & inHeightMask) * inWidth + ((j * 2 + 1) & inWidthMask)])[k] +
                    2 * ((byte*)&in[((i * 2 + 1) & inHeightMask) * inWidth + ((j * 2 + 2) & inWidthMask)])[k] +

                    1 * ((byte*)&in[((i * 2 + 2) & inHeightMask) * inWidth + ((j * 2 - 1) & inWidthMask)])[k] +
                    2 * ((byte*)&in[((i * 2 + 2) & inHeightMask) * inWidth + ((j * 2) & inWidthMask)])[k] +
                    2 * ((byte*)&in[((i * 2 + 2) & inHeightMask) * inWidth + ((j * 2 + 1) & inWidthMask)])[k] +
                    1 * ((byte*)&in[((i * 2 + 2) & inHeightMask) * inWidth + ((j * 2 + 2) & inWidthMask)])[k];
                outpix[k] = total / 36;
            }
        }
    }

    if (out == in) {
        Com_Memcpy(out, temp, outWidth * outHeight * 4);
        R_Hunk_FreeTempMemory(temp);
    }
}

/*
================

Used to resample images in a more general than quartering fashion.

This will only be filtered properly if the resampled size
is greater than half the original size.

If a larger shrinking is needed, use the mipmap function before or after.
================
*/
void ResampleTexture( unsigned *in, int inwidth, int inheight, unsigned *out,
    int outwidth, int outheight ) {
    int		i, j;
    unsigned* inrow, * inrow2;
    unsigned	frac, fracstep;
    unsigned	*p1, *p2;
    byte* pix1, * pix2, * pix3, * pix4;

    // These two were fixed arrays of 2048 on the stack, and that number was the
    // real reason the renderer refused to keep a texture wider than 2048 texels:
    // MAX_TEXTURE_SIZE existed to stop this function from being called with
    // anything it could not index. Sixteen kilobytes of stack is also not
    // nothing on a thread that is several frames deep in the loader.
    //
    // The ceiling that is left is arithmetic rather than storage. fracstep is
    // inwidth in 16.16 fixed point, so inwidth has to stay under 32768 for
    // inwidth * 0x10000 to fit in the integer it is computed in - which is where
    // MAX_TEXTURE_SIZE now sits, one power of two below.
    if ( outwidth > MAX_TEXTURE_SIZE || inwidth > MAX_TEXTURE_SIZE )
        Com_Error( ERR_DROP, "ResampleTexture: %dx%d is past MAX_TEXTURE_SIZE %d",
            inwidth, inheight, MAX_TEXTURE_SIZE );

    p1 = (unsigned *)R_ResampleRowScratch( (size_t)outwidth * 2 * sizeof( unsigned ) );
    p2 = p1 + outwidth;

    fracstep = inwidth * 0x10000 / outwidth;

    frac = fracstep >> 2;
    for (i = 0; i < outwidth; i++) {
        p1[i] = 4 * (frac >> 16);
        frac += fracstep;
    }
    frac = 3 * (fracstep >> 2);
    for (i = 0; i < outwidth; i++) {
        p2[i] = 4 * (frac >> 16);
        frac += fracstep;
    }

    for (i = 0; i < outheight; i++, out += outwidth) {
        inrow = in + inwidth * (int)((i + 0.25) * inheight / outheight);
        inrow2 = in + inwidth * (int)((i + 0.75) * inheight / outheight);
        for (j = 0; j < outwidth; j++) {
            pix1 = (byte*)inrow + p1[j];
            pix2 = (byte*)inrow + p2[j];
            pix3 = (byte*)inrow2 + p1[j];
            pix4 = (byte*)inrow2 + p2[j];
            ((byte*)(out + j))[0] = (pix1[0] + pix2[0] + pix3[0] + pix4[0]) >> 2;
            ((byte*)(out + j))[1] = (pix1[1] + pix2[1] + pix3[1] + pix4[1]) >> 2;
            ((byte*)(out + j))[2] = (pix1[2] + pix2[2] + pix3[2] + pix4[2]) >> 2;
            ((byte*)(out + j))[3] = (pix1[3] + pix2[3] + pix3[3] + pix4[3]) >> 2;
        }
    }
}