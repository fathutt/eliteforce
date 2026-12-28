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
}

// R_LightScaleTexture AND THE INTENSITY TABLE STOOD HERE, AND r_intensity WITH
// THEM. MAT-01, decided by the owner as "do what is best and right".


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

// NPOT-safe mipmap downsampler (REF-03: handles arbitrary widths/heights cleanly).
void R_MipMap( byte *out, byte *in, int width, int height ) {
    if ( in == nullptr || ( width <= 1 && height <= 1 ) )
        return;

    const qboolean isPot = ( ( width & ( width - 1 ) ) == 0 && ( height & ( height - 1 ) ) == 0 ) ? qtrue : qfalse;
    if ( !r_simpleMipMaps->integer && isPot && width >= 2 && height >= 2 ) {
        R_MipMap2( (unsigned *)out, (unsigned *)in, width, height );
        return;
    }

    const int outW = ( width > 1 ) ? ( width >> 1 ) : 1;
    const int outH = ( height > 1 ) ? ( height >> 1 ) : 1;
    const int stride = width * 4;

    for ( int y = 0; y < outH; ++y ) {
        const int y0 = ( height > 1 ) ? ( y * 2 ) : 0;
        const int y1 = ( y0 + 1 < height ) ? ( y0 + 1 ) : y0;
        const byte *row0 = in + y0 * stride;
        const byte *row1 = in + y1 * stride;
        byte *dst = out + y * outW * 4;

        for ( int x = 0; x < outW; ++x ) {
            const int x0 = ( width > 1 ) ? ( x * 2 ) : 0;
            const int x1 = ( x0 + 1 < width ) ? ( x0 + 1 ) : x0;
            const byte *p00 = row0 + x0 * 4;
            const byte *p10 = row0 + x1 * 4;
            const byte *p01 = row1 + x0 * 4;
            const byte *p11 = row1 + x1 * 4;
            dst[0] = (byte)( ( p00[0] + p10[0] + p01[0] + p11[0] ) >> 2 );
            dst[1] = (byte)( ( p00[1] + p10[1] + p01[1] + p11[1] ) >> 2 );
            dst[2] = (byte)( ( p00[2] + p10[2] + p01[2] + p11[2] ) >> 2 );
            dst[3] = (byte)( ( p00[3] + p10[3] + p01[3] + p11[3] ) >> 2 );
            dst += 4;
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