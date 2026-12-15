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
// tr_map.c

#include "tr_local.h"
#include "tr_dfl_decode.h"
#include "tr_dfw.h"
#include "tr_cache.h"

#define JSON_IMPLEMENTATION
#include "json.h"
#undef JSON_IMPLEMENTATION

static const imgFlags_t lightmapFlags = IMGFLAG_NOLIGHTSCALE | IMGFLAG_NO_COMPRESSION | IMGFLAG_LIGHTMAP | IMGFLAG_NOSCALE | IMGFLAG_CLAMPTOEDGE;

/*

Loads and prepares a map file for scene rendering.

A single entry point:

void RE_LoadWorldMap( const char *name );

*/

static	world_t		s_worldData;
static	byte		*fileBase;

static int			c_gridVerts;

#ifdef USE_VBO_SS
static inline void vk_init_surf_sprites( msurface_t *surf )
{
	surf->surface_sprites.num_stages = 0;
	surf->surface_sprites.stage = nullptr;
}
#endif
//===============================================================================

static void HSVtoRGB( float h, float s, float v, float rgb[3] )
{
	int i;
	float f;
	float p, q, t;

	h *= 5;

	i = floor( h );
	f = h - i;

	p = v * ( 1 - s );
	q = v * ( 1 - s * f );
	t = v * ( 1 - s * ( 1 - f ) );

	switch ( i )
	{
	case 0:
		rgb[0] = v;
		rgb[1] = t;
		rgb[2] = p;
		break;
	case 1:
		rgb[0] = q;
		rgb[1] = v;
		rgb[2] = p;
		break;
	case 2:
		rgb[0] = p;
		rgb[1] = v;
		rgb[2] = t;
		break;
	case 3:
		rgb[0] = p;
		rgb[1] = q;
		rgb[2] = v;
		break;
	case 4:
		rgb[0] = t;
		rgb[1] = p;
		rgb[2] = v;
		break;
	case 5:
		rgb[0] = v;
		rgb[1] = p;
		rgb[2] = q;
		break;
	}
}

/*
===============
R_ClampDenorm

Clamp fp values that may result in denormalization after further multiplication
===============
*/
float R_ClampDenorm( float v ) {
	if ( fabsf( v ) > 0.0f && fabsf( v ) < 1e-9f ) {
		return 0.0f;
	} else {
		return v;
	}
}

/*
===============
R_ColorShiftLightingBytes

===============
*/
// HOW MUCH THIS PATH THREW AWAY, counted so that a silent loss becomes a
// printed one. Only this path fills them; the float path above has no ceiling
// to lose anything to.
static int	lm_byte_texels;
static int	lm_byte_over;

void R_ColorShiftLightingBytes( const byte in[4], byte out[4], qboolean hasAlpha ) {
	int r, g, b;

	// THE EXPONENT GOES BOTH WAYS, and this function used to take only one of
	// them. It read
	//
	//     shift = Q_max( 0, r_mapOverBrightBits->integer - tr.overbrightBits );
	//
	// so a NEGATIVE exponent - the map asking for less overbright than the
	// hardware ramp is already applying - became no shift at all, and the
	// lightmap stayed twice or four times brighter than it was asked to be.
	//
	// The argument for the clamp cannot be "bytes cannot go down", because the
	// float path fourteen lines below has always done the whole thing:
	//
	//     scale *= pow( 2.0f, r_mapOverBrightBits->integer - tr.overbrightBits );
	//
	// Two functions converting the same lightmap to two formats, agreeing for
	// every non-negative exponent and disagreeing for every negative one. The
	// negative case is reachable from the console - r_overBrightBits 2 with a
	// map that sets r_mapOverBrightBits 1 - and whoever reached it saw one
	// brightness with r_hdr 0 and another with the default. Quake3e shifts
	// right here and is the precedent. PBR-04.
	const int exponent = r_mapOverBrightBits->integer - tr.overbrightBits;

	if ( exponent >= 0 ) {
		r = in[0] << exponent;
		g = in[1] << exponent;
		b = in[2] << exponent;
	} else {
		// A right shift by 31 or more is undefined, and the exponent is built
		// from two cvars. Neither reaches it today; the bound costs nothing.
		const int down = Q_min( -exponent, 8 );

		r = in[0] >> down;
		g = in[1] >> down;
		b = in[2] >> down;
	}

	// NORMALISE BY COLOUR INSTEAD OF SATURATING TO WHITE - and what that costs,
	// measured, because the number is much larger than the words suggest.
	//
	// The shift above multiplies by four with this tree's defaults
	// (r_mapOverBrightBits 2, r_overBrightBits 0), and it does it in the BYTE
	// domain. So every texel at 64 or more in any channel is over the ceiling
	// before this line, and this line divides all three channels by the largest
	// of them - which keeps the hue exactly and throws the brightness away.
	//
	// Counted over the lightmaps of all 106 retail BSPs, 30 August:
	//
	//              JKA      JK2
	//   >= 64    53.55%   24.15%   the multiply cannot fit these
	//   >= 128   25.38%    9.07%   over the ceiling by 2x or more
	//   >= 192   14.17%    3.73%   by 3x or more
	//
	// and of the ones that do not fit, the average would have been 565 of a
	// possible 1020 - so it is divided by 2.22 to get back under. More than half
	// of the world's baked light, halved, before a single pixel is drawn.
	//
	// THIS PATH IS NOT THE DEFAULT ONE and that is the only reason the number is
	// a note rather than an emergency: hdr_capable is r_hdr, r_hdr defaults to
	// 2, and the float path above converts the same bytes, applies the same
	// shift in floating point and writes R16G16B16A16_SFLOAT, where four times a
	// byte has nowhere to clip. This runs only when somebody sets r_hdr 0.
	//
	// It is left as it is rather than "fixed" because both of the obvious fixes
	// are worse. Clamping instead of normalising keeps the brightness of the
	// channels that fit and moves the hue, which is the failure the original
	// comment was avoiding. Not shifting at all leaves the map four times too
	// dark, which is what this tree looked like before r_mapOverBrightBits was
	// set to 2. The real answer is to multiply where there is range to multiply
	// into - in the shader, or in a float texture - and that is what the default
	// path already does. See PBR-35 for doing it for r_hdr 0 as well.
	lm_byte_texels++;

	if ( (r|g|b) > 255 ) {
		int		max;

		lm_byte_over++;

		max = r > g ? r : g;
		max = max > b ? max : b;
		r = r * 255 / max;
		g = g * 255 / max;
		b = b * 255 / max;
	}

	if ( r_mapGreyScale->integer ) {
		const byte luma = LUMA( r, g, b );
		out[0] = luma;
		out[1] = luma;
		out[2] = luma;
	}
	else if ( r_mapGreyScale->value ) {
		const float scale = fabs( r_mapGreyScale->value );
		const float luma = LUMA( r, g, b );
		out[0] = LERP( r, luma, scale );
		out[1] = LERP( g, luma, scale );
		out[2] = LERP( b, luma, scale );
	}
	else {
		out[0] = r;
		out[1] = g;
		out[2] = b;
	}

	if ( hasAlpha ) {
		out[3] = in[3];
	}
}

/*
===============
R_ColorShiftLightingFloats

===============
*/
#ifdef HDR_DELUXE_LIGHTMAP
#ifndef CLAMP
#define CLAMP(a,b,c) MIN(MAX((a),(b)),(c))
#endif

unsigned short FloatToHalf(float in)
{
	unsigned short out;

	union
	{
		float f;
		unsigned int i;
	} f32;

	int sign, inExponent, inFraction;
	int outExponent, outFraction;

	f32.f = in;

	sign = (f32.i & 0x80000000) >> 31;
	inExponent = (f32.i & 0x7F800000) >> 23;
	inFraction = f32.i & 0x007FFFFF;

	outExponent = CLAMP(inExponent - 127, -15, 16) + 15;

	outFraction = 0;
	if (outExponent == 0x1F)
	{
		if (inExponent == 0xFF && inFraction != 0)
			outFraction = 0x3FF;
	}
	else if (outExponent == 0x00)
	{
		if (inExponent == 0x00 && inFraction != 0)
			outFraction = 0x3FF;
	}
	else
		outFraction = inFraction >> 13;

	out = (sign << 15) | (outExponent << 10) | outFraction;

	return out;
}

// WHAT THIS FUNCTION TOOK AWAY, counted, because it is the largest single thing
// done to the light in this engine and nothing said so out loud.
//
// The normalisation below is a tone mapper standing in the wrong place: it runs
// at LOAD, on data that is about to be multiplied by an albedo and a BRDF, and
// it throws away everything above one before any of that happens. Inside an
// R16G16B16A16_SFLOAT texture, which has no ceiling and needs none.
//
// Measured over all 61 retail Academy maps, 32,161,792 lightmap texels: 53.6 per
// cent clipped, 18.9 per cent forced grey, mean 1.10 -> 0.55. On the academy
// maps - where the player spends most of the game - nine texels in ten come out
// of this loader sitting exactly on the ceiling, which is a level's static
// lighting turned into an almost uniform white mask. That is "flat", "no
// depth" and "weak shadows", in one place, with a number.
//
// The bench cannot see it: the fixture's lightmap sits at 32/255, times four is
// 0.502, and never reaches the ceiling at all. So the count is printed from the
// data every run instead - see the line after R_LoadLightmaps.
static int	lm_texels;
static int	lm_clipped;
static double	lm_before;
static double	lm_after;

// WHAT THE COMPILER THREW AWAY, which is a different question from what the
// loader threw away and had never been asked.
//
// lm_clipped counts texels above one AFTER the overbright shift - light this
// pipeline has and an eight-bit one could not hold. These two count texels
// sitting on 255 in the FILE, before anything here multiplies them, which is
// the only visible trace of what q3map2 clamped while baking. The float
// radiosity it computed is gone; a texel at 255 is where it ran out of room to
// write the answer down.
//
// IT IS A LOWER BOUND IN BOTH DIRECTIONS, and neither can be measured away:
//
//   * a bake can clamp a texel to a value below 255 - q3map2 divides by its
//     own brightest value before writing, so a whole map can be scaled down
//     and nothing lands on the ceiling at all. Those losses are invisible here.
//   * a texel can be 255 honestly, because that part of the map really is as
//     bright as the format goes. A white light on a white wall is not a defect.
//
// So a small number says little and a large one says a lot: it is worth
// measuring because it can only under-report. all-three is the stronger of the
// two - a texel saturated in every channel has lost its colour as well as its
// level, and is what a clamp looks like rather than what a bright surface does.
static int	lm_bake_ceiling;
static int	lm_bake_ceiling_all;

static void R_ColorShiftLightingFloats(float in[4], float out[4], float scale, bool overbrightBits = true)
{
	float r, g, b;

	if (overbrightBits)
		scale *= pow(2.0f, r_mapOverBrightBits->integer - tr.overbrightBits);

	r = in[0] * scale;
	g = in[1] * scale;
	b = in[2] * scale;

	lm_texels++;
	lm_before += ( r + g + b ) * ( 1.0 / 3.0 );

	// THE NORMALISATION IS GONE, and this is the whole point of the change.
	//
	// It used to divide anything over one back down by its own maximum. That
	// is a tone mapper, and it was standing at the INPUT - on data about to be
	// multiplied by an albedo and a BRDF - inside an R16G16B16A16_SFLOAT
	// texture, which has no ceiling and needs none. Nine texels in ten on the
	// academy maps came out of it sitting exactly on the ceiling: a level's
	// static lighting turned into an almost uniform white mask.
	//
	// The real tone mapper is at the other end of the frame, where it belongs,
	// and it is on by default now - see r_toneMap. The two changes are one
	// change: the clamp could not be removed while nothing downstream could
	// receive the range, and the curve could not be judged while the range had
	// already been destroyed.
	//
	// The counter stays. It should read zero from here on, and a build where
	// it does not has put a ceiling back somewhere.
	if ( r > 1.0f || g > 1.0f || b > 1.0f )
		lm_clipped++;

	lm_after += ( r + g + b ) * ( 1.0 / 3.0 );

	out[0] = r;
	out[1] = g;
	out[2] = b;
	out[3] = in[3];
}

void ColorToRGBA16F(const vec3_t color, unsigned short rgba16f[4])
{
	rgba16f[0] = FloatToHalf(color[0]);
	rgba16f[1] = FloatToHalf(color[1]);
	rgba16f[2] = FloatToHalf(color[2]);
	rgba16f[3] = FloatToHalf(1.0f);
}
#endif // HDR_DELUXE_LIGHTMAP
/*
===============
R_LoadLightmaps

===============
*/
#define	DEFAULT_LIGHTMAP_SIZE	128
#define MAX_LIGHTMAP_PAGES 2

static	void R_LoadLightmaps( world_t &worldData, lump_t *l, lump_t *surfs ) {
	byte		*buf, *buf_p;
	dsurface_t  *surf;
	int			len;
	byte		*image;
	int			imageSize;
	int			i, j, numLightmaps = 0;
	float maxIntensity = 0;
	int numColorComponents = 3;
	int textureInternalFormat = 0;

	const int lightmapSize = DEFAULT_LIGHTMAP_SIZE;
	tr.hdrLighting = qfalse;
	tr.worldInternalLightmapping = qfalse;

	// THE COUNTERS ARE CLEARED HERE, AT THE TOP, AND NOWHERE ELSE - because the
	// only other place they could be cleared is after the report, and that is
	// not the end of the run. It is the middle of it.
	//
	// R_ColorShiftLightingBytes has four callers and this function is one of
	// them. The other three run AFTER the report below has already been
	// printed: the vertex colours of every surface in R_LoadSurfaces, the two
	// patch loaders, and every cell of the light grid in R_LoadLightGrid. So
	// each of those bumped lm_byte_texels for a map whose lightmap line had
	// already gone out, and the numbers sat in the file-scope counters until
	// the NEXT map printed them - as its own lightmap.
	//
	// With r_hdr at its default of 2 the internal lightmap takes the float path
	// and never touches these at all, which means the line was not merely
	// inflated. On the second and every later map it was made ENTIRELY of the
	// previous map's vertex colours and grid cells, under a heading that says
	// "lightmap".
	//
	// The float counters go with them for the smaller version of the same
	// thing: this function returns early when a map has no lightmaps, above the
	// reset that used to be at the bottom, so a map without them carried the
	// last map's texels into the one after.
	lm_byte_texels = 0;
	lm_byte_over = 0;
#ifdef HDR_DELUXE_LIGHTMAP
	lm_texels = 0;
	lm_clipped = 0;
	lm_before = 0.0;
	lm_after = 0.0;
	lm_bake_ceiling = 0;
	lm_bake_ceiling_all = 0;
#endif

	len = l->filelen;
	// test for external lightmaps
	if ( !len ) {
		for ( i = 0, surf = (dsurface_t *)(fileBase + surfs->fileofs );
			i < surfs->filelen / sizeof(dsurface_t);
			i++, surf++) {
			for ( int j = 0; j < MAXLIGHTMAPS; j++ )
			{
				numLightmaps = MAX( numLightmaps, LittleLong(surf->lightmapNum[j]) + 1 );
			}
		}
		buf = NULL;
	}
	else
	{
		numLightmaps = len / (lightmapSize * lightmapSize * 3);
		buf = fileBase + l->fileofs;
		tr.worldInternalLightmapping = qtrue;
	}

	if ( numLightmaps == 0 )
		return;

	// test for hdr lighting
#ifdef HDR_DELUXE_LIGHTMAP
	bool hdr_capable = r_hdr->integer;

	if (hdr_capable && tr.worldInternalLightmapping)
	{
		char filename[MAX_QPATH];
		byte *externalLightmap = NULL;
		int lightmapWidth = lightmapSize;
		int lightmapHeight = lightmapSize;
		Com_sprintf(filename, sizeof(filename), "maps/%s/lm_%04d.hdr", worldData.baseName, 0);
		R_LoadHDRImage(filename, &externalLightmap, &lightmapWidth, &lightmapHeight);
		if (externalLightmap != NULL)
		{
			tr.worldInternalLightmapping = qfalse;
			R_ImageFreePixels(externalLightmap);
		}
	}
#endif // HDR_DELUXE_LIGHTMAP

	// we are about to upload textures
	//R_IssuePendingRenderCommands();
	
	// check for deluxe mapping
	if ( numLightmaps <= 1 )
	{
		tr.worldDeluxeMapping = qfalse;
	}
	else
	{
		tr.worldDeluxeMapping = qtrue;
		tr.worldInternalDeluxeMapping = qtrue;
		// Check that none of the deluxe maps are referenced by any of the map surfaces.
		for ( i = 0, surf = (dsurface_t *)(fileBase + surfs->fileofs);
			tr.worldDeluxeMapping && i < surfs->filelen / sizeof(dsurface_t);
			i++, surf++ ) 
		{
			for ( int j = 0; j < MAXLIGHTMAPS; j++ )
			{
				int lightmapNum = LittleLong(surf->lightmapNum[j]);

				if ( lightmapNum >= 0 && (lightmapNum & 1) != 0 ) {
					tr.worldDeluxeMapping = qfalse;
					tr.worldInternalDeluxeMapping = qfalse;
					break;
				}
			}
		}
		if ( tr.worldDeluxeMapping == qtrue && ( !len ) )
			numLightmaps++;
	}

	imageSize = lightmapSize * lightmapSize * 4 * 2;
	image = (byte *)R_Z_Malloc( imageSize, TAG_BSP, qfalse );

	if ( tr.worldDeluxeMapping )
		numLightmaps >>= 1;

	if ( tr.worldInternalLightmapping )
	{
		const int targetLightmapsPerX = (int)ceilf(sqrtf( numLightmaps ));

		int lightmapsPerX = 1;
		while ( lightmapsPerX < targetLightmapsPerX )
			lightmapsPerX *= 2;

		tr.lightmapsPerAtlasSide[0] = lightmapsPerX;
		tr.lightmapsPerAtlasSide[1] = (int)ceilf((float)numLightmaps / lightmapsPerX);

		tr.lightmapAtlasSize[0] = tr.lightmapsPerAtlasSide[0] * LIGHTMAP_WIDTH;
		tr.lightmapAtlasSize[1] = tr.lightmapsPerAtlasSide[1] * LIGHTMAP_HEIGHT;

		// FIXME: What happens if we need more?
		tr.numLightmaps = 1;
	}
	else
	{
		tr.numLightmaps = numLightmaps;
	}

	tr.lightmaps = (image_t **)R_Hunk_Alloc( tr.numLightmaps * sizeof(image_t *), h_low );

#ifdef HDR_DELUXE_LIGHTMAP
	if (tr.worldDeluxeMapping)
	{
		tr.deluxemaps = (image_t**)R_Hunk_Alloc(tr.numLightmaps * sizeof(image_t*), h_low);
	}

	if ( hdr_capable ) {
		textureInternalFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
	}
	else
#endif // HDR_DELUXE_LIGHTMAP
		textureInternalFormat = 0;	// VK_FORMAT_R8G8B8A8_UNORM;

	if ( tr.worldInternalLightmapping )
	{
		for ( i = 0; i < tr.numLightmaps; i++ )
		{
			tr.lightmaps[i] = R_CreateImage(
				va("_lightmapatlas%d", i),
				NULL,
				tr.lightmapAtlasSize[0],
				tr.lightmapAtlasSize[1],
				lightmapFlags | IMGFLAG_CLAMPTOEDGE,
				textureInternalFormat, 0 );

			if ( tr.worldDeluxeMapping )
			{
				tr.deluxemaps[i] = R_CreateImage(
					va("_fatdeluxemap%d", i),
					NULL,
					tr.lightmapAtlasSize[0],
					tr.lightmapAtlasSize[1],
					//IMGTYPE_DELUXE,
					lightmapFlags,
					0, 0 );
			}
		}
	}

	for ( i = 0; i < numLightmaps; i++ )
	{
		int xoff = 0, yoff = 0;
		int lightmapnum = i;
		// expand the 24 bit on-disk to 32 bit

		if ( tr.worldInternalLightmapping )
		{
			xoff = (i % tr.lightmapsPerAtlasSide[0]) * lightmapSize;
			yoff = (i / tr.lightmapsPerAtlasSide[0]) * lightmapSize;
			lightmapnum = 0;
		}

		// if (tr.worldLightmapping)
		{
			char filename[MAX_QPATH];
			byte *externalLightmap = NULL;
			float *hdrL = NULL;
			int lightmapWidth = lightmapSize;
			int lightmapHeight = lightmapSize;
			int bppc;
			bool foundLightmap = true;

			
			if (!tr.worldInternalLightmapping)
			{
				#ifdef HDR_DELUXE_LIGHTMAP
					if (hdr_capable)
						Com_sprintf(filename, sizeof(filename), "maps/%s/lm_%04d.hdr", worldData.baseName, i * (tr.worldDeluxeMapping ? 2 : 1));
					else
						Com_sprintf(filename, sizeof(filename), "maps/%s/lm_%04d.tga", worldData.baseName, i * (tr.worldDeluxeMapping ? 2 : 1));

					bppc = 16;
					R_LoadHDRImage(filename, &externalLightmap, &lightmapWidth, &lightmapHeight);
					if (!externalLightmap)
					{
						bppc = 8;
						R_LoadImage(filename, &externalLightmap, &lightmapWidth, &lightmapHeight);
					}
				#else // HDR_DELUXE_LIGHTMAP
					Com_sprintf(filename, sizeof(filename), "maps/%s/lm_%04d.tga", worldData.baseName, i * (tr.worldDeluxeMapping ? 2 : 1));

					bppc = 8;
					R_LoadImage(filename, &externalLightmap, &lightmapWidth, &lightmapHeight);
				#endif
			}
			
			if ( externalLightmap )
			{
				int newImageSize = lightmapWidth * lightmapHeight * 4 * 2;
				if ( tr.worldInternalLightmapping && (lightmapWidth != lightmapSize || lightmapHeight != lightmapSize) )
				{
					CL_RefPrintf( PRINT_ALL, "Error loading %s: non %dx%d lightmaps\n", filename, lightmapSize, lightmapSize );
					R_ImageFreePixels( externalLightmap );
					externalLightmap = NULL;
					continue;
				}
				else if ( newImageSize > imageSize )
				{
					R_Z_Free( image );
					imageSize = newImageSize;
					image = (byte *)R_Z_Malloc( imageSize, TAG_BSP, qfalse );
				}
				numColorComponents = 4;
			}
			if ( !externalLightmap )
			{
				lightmapWidth = lightmapSize;
				lightmapHeight = lightmapSize;
				numColorComponents = 3;
			}

			foundLightmap = true;
			if ( externalLightmap )
			{
				if ( bppc > 8 )
				{
					hdrL = (float *)externalLightmap;
					tr.hdrLighting = qtrue;
				}
				else
				{
					buf_p = externalLightmap;
				}
			}
			else if ( buf )
			{
				if ( tr.worldDeluxeMapping )
					buf_p = buf + (i * 2) * lightmapSize * lightmapSize * 3;
				else
					buf_p = buf + i * lightmapSize * lightmapSize * 3;
			}
			else
			{
				buf_p = NULL;
				foundLightmap = false;
			}

			if ( foundLightmap )
			{
				for ( j = 0; j < lightmapWidth * lightmapHeight; j++ )
				{
#ifdef HDR_DELUXE_LIGHTMAP
					if (hdrL && hdr_capable)
					{
						vec4_t color;
						int column = (j % lightmapWidth);
						int rowIndex = (int)floor(j / lightmapHeight) * lightmapHeight;

						int index = column + rowIndex;

						memcpy(color, &hdrL[index * 3], 12);

						color[3] = 1.0f;

						R_ColorShiftLightingFloats(color, color, 1.0f / M_PI, false);

						ColorToRGBA16F(color, (uint16_t *)(&image[j * 8]));
					}
					else if (buf_p && hdr_capable)
					{
						vec4_t color;
						
						// THE FLOOR AND THE GREYING ARE GONE TOO, and they were
						// the other half of the same mistake.
						//
						// The floor raised every channel to 0.499 out of 255,
						// so a completely dark place did not exist in the game.
						// The greying then took any texel whose channels summed
						// to less than 12 of a possible 765 and made it neutral,
						// "to prevent weird splotches in dimly lit areas". That
						// is exactly the range shadow detail lives in: it was
						// raised, desaturated, multiplied by four and pushed
						// into the ceiling. Nineteen per cent of every texel in
						// the game went through the greying.
						//
						// Both are eight-bit workarounds. The destination here
						// is a float texture: it has no banding to hide and no
						// ceiling to protect. If the splotches turn out to be
						// real they come back with a measurement attached.
						color[0] = buf_p[j*numColorComponents + 0];
						color[1] = buf_p[j*numColorComponents + 1];
						color[2] = buf_p[j*numColorComponents + 2];
						color[3] = 1.0f;

						// Counted HERE and not inside the shift, because here
						// is the only place the units are known to be the
						// file's own bytes: the same function is called on the
						// HDR path with floats already divided by pi, where
						// "255" would mean nothing at all.
						if ( color[0] >= 255.0f || color[1] >= 255.0f || color[2] >= 255.0f ) {
							lm_bake_ceiling++;
							if ( color[0] >= 255.0f && color[1] >= 255.0f && color[2] >= 255.0f )
								lm_bake_ceiling_all++;
						}

						R_ColorShiftLightingFloats(color, color, 1.0f / 255.0f);

						ColorToRGBA16F(color, (unsigned short *)(&image[j * 8]));
					}
					else if (buf_p)
#else // HDR_DELUXE_LIGHTMAP
					if ( buf_p )
#endif
					{
						if ( r_lightmap->integer == 2 )
						{	// color code by intensity as development tool	(FIXME: check range)
							float r = buf_p[j*numColorComponents + 0];
							float g = buf_p[j*numColorComponents + 1];
							float b = buf_p[j*numColorComponents + 2];
							float intensity;
							float out[3] = { 0.0, 0.0, 0.0 };

							intensity = 0.33f * r + 0.685f * g + 0.063f * b;

							if ( intensity > 255 )
								intensity = 1.0f;
							else
								intensity /= 255.0f;

							if ( intensity > maxIntensity )
								maxIntensity = intensity;

							HSVtoRGB( intensity, 1.00, 0.50, out );

							image[j * 4 + 0] = out[0] * 255;
							image[j * 4 + 1] = out[1] * 255;
							image[j * 4 + 2] = out[2] * 255;
							image[j * 4 + 3] = 255;
						}
						else
						{
							R_ColorShiftLightingBytes( &buf_p[j * numColorComponents], &image[j * 4], qfalse );
							image[j * 4 + 3] = 255;
						}
					}
				}

				if ( tr.worldInternalLightmapping ) {
					vk_upload_image_data( 
						tr.lightmaps[lightmapnum],
						xoff,
						yoff,
						lightmapWidth,
						lightmapHeight,
						1,
						image,
						lightmapWidth * lightmapHeight * 4, qtrue );
				}
				else
					tr.lightmaps[i] = R_CreateImage(
						va("*lightmap%d", i),
						image,
						lightmapWidth,
						lightmapHeight,
						lightmapFlags,
						textureInternalFormat, 0 );
			}

			if ( externalLightmap )
				R_ImageFreePixels( externalLightmap );
		}

		if ( tr.worldDeluxeMapping && buf )
		{
			buf_p = buf + (i * 2 + 1) * lightmapSize * lightmapSize * 3;

			for ( j = 0; j < lightmapSize * lightmapSize; j++ ) {
				image[j * 4 + 0] = buf_p[j * 3 + 0];
				image[j * 4 + 1] = buf_p[j * 3 + 1];
				image[j * 4 + 2] = buf_p[j * 3 + 2];

				// make 0,0,0 into 127,127,127
				if ( (image[j * 4 + 0] == 0) && (image[j * 4 + 1] == 0) && (image[j * 4 + 2] == 0) )
				{
					image[j*4+0] =
					image[j*4+1] =
					image[j*4+2] = 127;
				}

				image[j * 4 + 3] = 255;
			}

			if ( tr.worldInternalLightmapping )
			{
				vk_upload_image_data( 
					tr.deluxemaps[lightmapnum],
					xoff,
					yoff,
					lightmapSize,
					lightmapSize,
					1,
					image,
					lightmapSize * lightmapSize * 4, qtrue );

			}
			else
			{
				tr.deluxemaps[i] = R_CreateImage(
					va("*deluxemap%d", i),
					image,
					lightmapSize,
					lightmapSize,
					lightmapFlags,
					0, 0 );
			}
		}
		#ifdef HDR_DELUXE_LIGHTMAP
		else if (r_deluxeMapping->integer)
		{
			char filename[MAX_QPATH];
			byte *externalLightmap = NULL;
			int lightmapWidth = lightmapSize;
			int lightmapHeight = lightmapSize;

			// try loading additional deluxemaps
			if (tr.worldDeluxeMapping)
				Com_sprintf(filename, sizeof(filename), "maps/%s/lm_%04d.tga", worldData.baseName, i * 2 + 1);
			else
				Com_sprintf(filename, sizeof(filename), "maps/%s/dm_%04d.tga", worldData.baseName, i);

			R_LoadImage(filename, &externalLightmap, &lightmapWidth, &lightmapHeight);
			if (!externalLightmap)
				continue;

			if (tr.worldInternalLightmapping && (lightmapWidth != lightmapSize || lightmapHeight != lightmapSize))
			{
				CL_RefPrintf(PRINT_ALL, "Error loading %s: non %dx%d deluxemaps\n", filename, lightmapSize, lightmapSize);
				R_ImageFreePixels(externalLightmap);
				externalLightmap = NULL;
				continue;
			}

			int newImageSize = lightmapWidth * lightmapHeight * 4 * 2;
			if (newImageSize > imageSize)
			{
				R_Z_Free(image);
				imageSize = newImageSize;
				image = (byte *)R_Z_Malloc(imageSize, TAG_BSP, qfalse);
			}

			buf_p = externalLightmap;

			for (j = 0; j < lightmapWidth * lightmapHeight; j++) {
				image[j * 4 + 0] = buf_p[j * 4 + 0];
				image[j * 4 + 1] = buf_p[j * 4 + 1];
				image[j * 4 + 2] = buf_p[j * 4 + 2];

				// make 0,0,0 into 127,127,127
				if ((image[j * 4 + 0] == 0) && (image[j * 4 + 1] == 0) && (image[j * 4 + 2] == 0))
				{
					image[j * 4 + 0] =
					image[j * 4 + 1] =
					image[j * 4 + 2] = 127;
				}

				image[j * 4 + 3] = 255;
			}

			if (!tr.deluxemaps)
			{
				tr.deluxemaps = (image_t **)R_Hunk_Alloc(tr.numLightmaps * sizeof(image_t *), h_low);
				if (tr.worldInternalLightmapping)
				{
					tr.deluxemaps[lightmapnum] = R_CreateImage(
						va("_fatdeluxemap%d", i),
						NULL,
						tr.lightmapAtlasSize[0],
						tr.lightmapAtlasSize[1],
						lightmapFlags | IMGFLAG_CLAMPTOEDGE,
						0, 0);
				}
			}

			if (tr.worldInternalLightmapping)
			{
				vk_upload_image_data(
					tr.deluxemaps[lightmapnum],
					xoff,
					yoff,
					lightmapWidth,
					lightmapHeight,
					1,
					image,
					lightmapWidth * lightmapHeight * 4, qtrue);
			}
			else
			{
				tr.deluxemaps[i] = R_CreateImage(
					va("*deluxemap%d", i),
					image,
					lightmapWidth,
					lightmapHeight,
					lightmapFlags | IMGFLAG_CLAMPTOEDGE,
					0, 0);
			}

			R_ImageFreePixels(externalLightmap);
			externalLightmap = NULL;
		}
		#endif // HDR_DELUXE_LIGHTMAP
	}

	if ( r_lightmap->integer == 2 )	{
		CL_RefPrintf( PRINT_ALL, "Brightest lightmap value: %d\n", ( int ) ( maxIntensity * 255 ) );
	}

#ifdef HDR_DELUXE_LIGHTMAP
	// SAID EVERY RUN, and phrased as what was lost rather than what was done.
	//
	// Two numbers and not one: how many texels hit the ceiling, and what the
	// mean level was before and after. The first says how much of the map's
	// lighting is gone; the second says the direction - a mean that FALLS is a
	// map being flattened, and it is the shape of every complaint about this
	// renderer's light.
	if ( lm_texels > 0 ) {
		// "ABOVE ONE" AND NOT "CLIPPED", now that nothing clips them.
		//
		// The number is the same one and it still matters: it says how much of
		// this map's light lives outside the range an eight-bit pipeline could
		// hold, which is how much was being thrown away before and how much the
		// tone curve now has to earn. The two means are the invariant: they are
		// equal, and a build where they are not has put a ceiling back.
		CL_RefPrintf( PRINT_ALL, "lightmap: %i texel(s), %.1f%% above one, "
			"mean %.3f -> %.3f\n",
			lm_texels, 100.0 * lm_clipped / lm_texels,
			lm_before / lm_texels, lm_after / lm_texels );

		// And the other end of the same pipeline: what never reached the file.
		// See the note over lm_bake_ceiling - a lower bound, and the reason
		// PBR-45 is worth doing or is not.
		CL_RefPrintf( PRINT_ALL, "lightmap bake: %.1f%% of texels on 255 in the "
			"file, %.1f%% on 255 in every channel\n",
			100.0 * lm_bake_ceiling / lm_texels,
			100.0 * lm_bake_ceiling_all / lm_texels );
	}
#endif

	// AND THE OTHER PATH, out loud, because it loses light without saying so.
	//
	// This is only reached with r_hdr 0. The shift is applied to bytes there, so
	// everything at 64 or above in any channel is over the ceiling and gets
	// divided back down by its own maximum - hue kept, brightness gone. On the
	// retail maps that is 53.55% of every texel in Academy and 24.15% in
	// Outcast, and the ones that do not fit are divided by 2.22 on average.
	// Printed rather than fixed here: see the long note over the normalisation.
	if ( lm_byte_texels > 0 ) {
		CL_RefPrintf( PRINT_ALL, "lightmap: eight-bit path, %.1f%% of texels "
			"did not fit the overbright shift and were scaled down\n",
			100.0 * lm_byte_over / lm_byte_texels );
	}

	R_Z_Free( image );

	if ( tr.deluxemaps )
		tr.worldDeluxeMapping = qtrue;
}

static float FatPackU( float input, int lightmapnum )
{
	if ( lightmapnum < 0 )
		return input;

	if ( tr.worldInternalDeluxeMapping )
		lightmapnum >>= 1;

	if ( tr.lightmapAtlasSize[0] > 0 )
	{
		const int lightmapXOffset = lightmapnum % tr.lightmapsPerAtlasSide[0];
		const float invLightmapSide = 1.0f / tr.lightmapsPerAtlasSide[0];

		return ( lightmapXOffset * invLightmapSide ) + ( input * invLightmapSide );
	}

	return input;
}

static float FatPackV( float input, int lightmapnum )
{
	if ( lightmapnum < 0 )
		return input;

	if ( tr.worldInternalDeluxeMapping )
		lightmapnum >>= 1;

	if ( tr.lightmapAtlasSize[1] > 0 )
	{
		const int lightmapYOffset = lightmapnum / tr.lightmapsPerAtlasSide[0];
		const float invLightmapSide = 1.0f / tr.lightmapsPerAtlasSide[1];

		return ( lightmapYOffset * invLightmapSide ) + ( input * invLightmapSide );
	}

	return input;
}


static int FatLightmap(int lightmapnum)
{
	if (lightmapnum < 0)
		return lightmapnum;

	if (tr.worldInternalDeluxeMapping)
		lightmapnum >>= 1;

	if (tr.lightmapAtlasSize[0] > 0)
		return 0;
	
	return lightmapnum;
}

/*
=================
RE_SetWorldVisData

This is called by the clipmodel subsystem so we can share the 1.8 megs of
space in big maps...
=================
*/
void		RE_SetWorldVisData( const byte *vis ) {
	tr.externalVisData = vis;
}

/*
=================
R_LoadVisibility
=================
*/
static	void R_LoadVisibility( const lump_t *l, world_t &worldData ) {
	int		len;
	byte	*buf;

	// novis is a PVS row: one BIT per cluster, indexed as mask[c >> 3]. The
	// rounding to 64 is in bits, so the byte count is that divided by eight -
	// without the shift this allocates and fills eight times what any consumer
	// reads. Not a leak, just waste on every map. Same fix as Quake3e 53e8f6d5.
	len = ( ( worldData.numClusters + 63 ) & ~63 ) >> 3;
	worldData.novis = (unsigned char *)R_Hunk_Alloc( len, h_low );
	memset( worldData.novis, 0xff, len );

    len = l->filelen;
	if ( !len ) {
		return;
	}

	// The two ints below are read out of the lump before anything establishes
	// that the lump is long enough to hold them, and the rows they describe are
	// then indexed as vis + cluster * clusterBytes. Three numbers, none checked.
	if ( len < VIS_HEADER ) {
		Com_Error( ERR_DROP, "R_LoadVisibility: visibility lump is %i bytes in %s", len, worldData.name );
	}

	buf = fileBase + l->fileofs;

	{
		const int numClusters = LittleLong( ((int *)buf)[0] );
		const int clusterBytes = LittleLong( ((int *)buf)[1] );

		if ( numClusters < 0 || clusterBytes < 0 ||
			(int64_t)numClusters * clusterBytes > len - VIS_HEADER ) {
			Com_Error( ERR_DROP, "R_LoadVisibility: %i clusters of %i bytes do not fit in %i in %s",
				numClusters, clusterBytes, len - VIS_HEADER, worldData.name );
		}

		// The leaves have already been read, and each of them grew numClusters
		// to cover its own cluster number. A vis table that describes fewer
		// clusters than the leaves refer to is the same out-of-range read,
		// arrived at from the other side.
		if ( numClusters < worldData.numClusters ) {
			Com_Error( ERR_DROP, "R_LoadVisibility: %i clusters in the table, %i referred to by leaves in %s",
				numClusters, worldData.numClusters, worldData.name );
		}

		if ( clusterBytes < ( numClusters + 7 ) >> 3 ) {
			Com_Error( ERR_DROP, "R_LoadVisibility: %i bytes per row is short for %i clusters in %s",
				clusterBytes, numClusters, worldData.name );
		}

		worldData.numClusters = numClusters;
		worldData.clusterBytes = clusterBytes;
	}

	// CM_Load should have given us the vis data to share, so
	// we don't need to allocate another copy
	if ( tr.externalVisData ) {
		worldData.vis = tr.externalVisData;
	} else {
		byte	*dest;

		dest = (unsigned char *)R_Hunk_Alloc( len - 8, h_low );
		memcpy( dest, buf + 8, len - 8 );
		worldData.vis = dest;
	}
}

//===============================================================================

/*
WHERE THE 801 MS OF "load world map" GO - LOAD-05.

On a clean bench a retail load is 3720 ms and this one trap is 801 of them, in a
SINGLE call - the second largest item after the pictures, and the largest that
has never been looked at. Subtract the loading screen's software rasteriser and
it is a quarter of what a player actually waits for.

WHY A SPLIT COMES FIRST, AND NOT A DESIGN. Twice on 2 September a number here was
designed against and turned out to be something else: the retail assets were on
the far side of a 9p bridge, which inflated everything that touched a file by a
factor of two and a third, and the loading screen's 603 ms turned out to be 596
of software rasterising and 5 of our own drawing. Both were found by splitting a
number in two, which costs two calls to a clock, and both would otherwise have
been a day of work against the wrong thing.

There are a dozen things in this function and no reason to believe any
particular one. R_LoadShaders registers shaders and therefore loads pictures;
R_LoadLightmaps loads more; R_LoadSurfaces tessellates every curve;
R_BuildWorldVBO walks every surface twice and computes tangents. Any of those
could be the whole number and the rest noise.

Named by hand rather than by macro cleverness, so that what is timed is visible
where it is timed. Phases accumulate rather than replace, because the same phase
runs once per sub-BSP on a map with more than one.

A NAME BEGINNING "of which" IS INSIDE ANOTHER PHASE and is left out of the sum.
The first split said "surfaces 739 ms" and the second has to say what those are
made of; a nested timer added to the total would make the remainder negative and
the whole table a lie. The convention is one string comparison and it is stated
here rather than inferred from which names happen to look nested.
*/
// Thirty-two, and it was twenty-four. The second level of the split filled the
// table and the twenty-fifth phase was refused - which the report said out loud,
// "1 phase(s) did not fit in the table", because a limit that drops something
// silently is how a piece of the load becomes invisible and is read as free.
// That line is the whole reason the counter exists.
#define	DF3_BSP_PHASES	32

static const char	*tr_bspPhaseName[DF3_BSP_PHASES];
static int64_t		tr_bspPhaseNs[DF3_BSP_PHASES];
static int			tr_bspPhaseCount;
static int			tr_bspPhaseLost;
static int64_t		tr_bspWholeNs;

static void R_BspPhase( const char *name, int64_t ns )
{
	int	i;

	for ( i = 0; i < tr_bspPhaseCount; i++ ) {
		if ( !strcmp( tr_bspPhaseName[i], name ) ) {
			tr_bspPhaseNs[i] += ns;
			return;
		}
	}

	// A limit that is handled and counted rather than silent. A phase that did
	// not fit would otherwise vanish from the breakdown and be read as "that
	// part is free".
	if ( tr_bspPhaseCount >= DF3_BSP_PHASES ) {
		tr_bspPhaseLost++;
		return;
	}

	tr_bspPhaseName[tr_bspPhaseCount] = name;
	tr_bspPhaseNs[tr_bspPhaseCount] = ns;
	tr_bspPhaseCount++;
}

// The call, timed, in one place so that adding a phase is one line and cannot
// be half done - a timer started and not stopped would charge the rest of the
// function to it.
#define	DF3_BSP_TIME( name, call ) \
	do { \
		const int64_t df3T = Sys_Nanoseconds(); \
		call; \
		R_BspPhase( name, Sys_Nanoseconds() - df3T ); \
	} while ( 0 )

extern int	tr_bspFaceVerts;
extern int	tr_bspFaceStyleSlots;
extern int	tr_bspFaceStylesLive;
extern int	tr_bspFaceVertexStylesLive;

void R_WorldLoadReport( void )
{
	int		i;
	int64_t	named = 0;

	if ( tr_bspPhaseCount == 0 ) {
		return;
	}

	for ( i = 0; i < tr_bspPhaseCount; i++ ) {
		if ( !strncmp( tr_bspPhaseName[i], "of which", 8 ) ) {
			continue;	// inside another phase - see the note above
		}
		named += tr_bspPhaseNs[i];
	}

	CL_RefPrintf( PRINT_ALL, "world map: %i ms in %i phase(s)\n",
		(int)( tr_bspWholeNs / 1000000 ), tr_bspPhaseCount );

	for ( i = 0; i < tr_bspPhaseCount; i++ ) {
		if ( tr_bspPhaseNs[i] / 1000000 > 0 ) {
			CL_RefPrintf( PRINT_ALL, "  %-22s %5i ms\n",
				tr_bspPhaseName[i], (int)( tr_bspPhaseNs[i] / 1000000 ) );
		}
	}

	// What the phases do NOT account for, said out loud. A breakdown whose
	// parts do not add up to the whole is a breakdown with something hiding in
	// it, and the only way to see that is to print the difference.
	CL_RefPrintf( PRINT_ALL, "  %-22s %5i ms\n", "(everything else)",
		(int)( ( tr_bspWholeNs - named ) / 1000000 ) );

	if ( tr_bspPhaseLost > 0 ) {
		CL_RefPrintf( PRINT_ALL, "  %i phase(s) did not fit in the table\n",
			tr_bspPhaseLost );
	}

	// See the note above ParseFace. A slot is one lightmap style of one vertex;
	// "live" is the ones whose style is not LS_NONE. The gap between the two is
	// arithmetic written into memory nothing ever reads.
	if ( tr_bspFaceVerts > 0 ) {
		CL_RefPrintf( PRINT_ALL, "  %-22s %i vertex(es), %i slot(s); %i lightmap (%i%%), %i vertex colour (%i%%)\n",
			"flat face styles", tr_bspFaceVerts, tr_bspFaceStyleSlots,
			tr_bspFaceStylesLive,
			tr_bspFaceStyleSlots ? ( tr_bspFaceStylesLive * 100 ) / tr_bspFaceStyleSlots : 0,
			tr_bspFaceVertexStylesLive,
			tr_bspFaceStyleSlots ? ( tr_bspFaceVertexStylesLive * 100 ) / tr_bspFaceStyleSlots : 0 );

		tr_bspFaceVerts = 0;
		tr_bspFaceStyleSlots = 0;
		tr_bspFaceStylesLive = 0;
		tr_bspFaceVertexStylesLive = 0;
	}

	Com_Memset( tr_bspPhaseNs, 0, sizeof( tr_bspPhaseNs ) );
	tr_bspPhaseCount = 0;
	tr_bspPhaseLost = 0;
	tr_bspWholeNs = 0;
}

/*
===============
ShaderForShaderNum
===============
*/
static shader_t *ShaderForShaderNumInner( int shaderNum, const int *lightmapNum, const byte *lightmapStyles, const byte *vertexStyles, world_t &worldData );

/*
The shader a surface names, and the pictures that come with it - LOAD-05.

Timed because it is the one thing in a parser that is not geometry: R_FindShader
parses the material's text and loads every picture its stages name, so a large
part of "surfaces" could be the same decode already counted in image decode
rather than anything to do with the map at all. Two numbers that overlap are
worth having when one of them is inside the other and the split decides what to
do next.
*/
static shader_t *ShaderForShaderNum( int shaderNum, const int *lightmapNum, const byte *lightmapStyles, const byte *vertexStyles, world_t &worldData )
{
	const int64_t	df3ShaderT = Sys_Nanoseconds();
	const int64_t	df3PicsT = tr_imageLoadNs;
	shader_t		*df3Result = ShaderForShaderNumInner( shaderNum, lightmapNum, lightmapStyles, vertexStyles, worldData );

	R_BspPhase( "of which shaders", Sys_Nanoseconds() - df3ShaderT );

	// And how much of THAT was decoding pictures rather than reading and
	// parsing the material - the two have nothing in common except that one
	// calls the other. R_LoadImage keeps a nanosecond total for exactly this;
	// the difference between two readings is what happened in between.
	R_BspPhase( "of which pictures", tr_imageLoadNs - df3PicsT );

	return df3Result;
}

static shader_t *ShaderForShaderNumInner( int shaderNum, const int *lightmapNum, const byte *lightmapStyles, const byte *vertexStyles, world_t &worldData )
{
	shader_t	*shader;
	dshader_t	*dsh;
	const byte	*styles;

	styles = lightmapStyles;

	LL( shaderNum );
	if ( shaderNum < 0 || shaderNum >= worldData.numShaders ) {
		Com_Error( ERR_DROP, "ShaderForShaderNum: bad num %i", shaderNum );
	}
	dsh = &worldData.shaders[ shaderNum ];

	if (lightmapNum[0] == LIGHTMAP_BY_VERTEX)
	{
		styles = vertexStyles;
	}

	if ( r_vertexLight->integer )
	{
		lightmapNum = lightmapsVertex;
		styles = vertexStyles;
	}

	shader = R_FindShader( dsh->shader, lightmapNum, styles, qtrue );

	// The map's own answer to "is this a liquid", which is a different field
	// from the material's and often the only one that is filled in.
	//
	// Measured on retail: the river on yavin1b draws through the ordinary path
	// because textures/yavin/water carries no surfaceparm water - the contents
	// live here, on the BSP shader entry, put there by the compiler from the
	// brush. The renderer was reading only the material's own flags, on the
	// reasoning that a map may set either without the other. True, and it turns
	// out the one retail sets is this one.
	//
	// So the BSP may promote a material to a liquid, never demote it. The cost
	// of doing it here is that shader_t is cached by name, so a material used
	// for water on one brush and for something else on another would shade both
	// as liquid - within one map, and only for a material the compiler already
	// called water. Cheap to undo with r_liquids 0 if a map is ever found where
	// it matters.
	//
	// Never against a material that said so itself. df3Liquid is how a map turns
	// this path ON for a surface retail marked with nothing - a waterfall - and
	// equally how it turns it OFF for one whose contents say water and which
	// should not be shaded as any; a promotion here would overrule the second of
	// those and leave the word looking broken.
	if ( r_liquids->integer && !shader->liquidOverridden
		&& shader->liquidType == LIQUID_NONE ) {
		if ( dsh->contentFlags & CONTENTS_LAVA )
			shader->liquidType = LIQUID_LAVA;
		else if ( dsh->contentFlags & CONTENTS_SLIME )
			shader->liquidType = LIQUID_SLIME;
		else if ( dsh->contentFlags & CONTENTS_WATER )
			shader->liquidType = LIQUID_WATER;

		if ( shader->liquidType != LIQUID_NONE && ( !shader->hasLiquidParams || !shader->liquidParams.hasOverrides ) ) {
			shader->liquidParams = df3::dfm::DefaultLiquidParams( R_ToDfmLiquidKind( shader->liquidType ) );
			shader->hasLiquidParams = qtrue;
		}
	}

	// if the shader had errors, just use default shader
	if ( shader->defaultShader ) {
		return tr.defaultShader;
	}

	return shader;
}

#ifdef USE_VK_PBR

static void GenerateFaceLightDirs( srfSurfaceFace_t *face, world_t &worldData ) {
	face->lightdir = (float*)R_Hunk_Alloc( face->numPoints * sizeof(tess.lightdir[0]), h_low );

	for ( int i = 0; i < face->numPoints; i++ )
		R_LightDirForPoint( face->points[i], face->lightdir + i * 4, face->points[i] + 3, worldData );
}

static void GenerateTriLightDirs( srfTriangles_t *tri, world_t &worldData ) {
	for ( int i = 0; i < tri->numVerts; i++ )
		R_LightDirForPoint( tri->verts[i].xyz, tri->verts[i].lightdir, tri->verts[i].normal, worldData );
}

static void GenerateGridLightDirs( srfGridMesh_t *grid, world_t &worldData ) {
	int	width, height, numPoints;

	width = LittleLong( grid->width );
	height = LittleLong( grid->height );
	numPoints = width * height;

	for ( int i = 0; i < numPoints; i++ )
		R_LightDirForPoint( grid->verts[i].xyz, grid->verts[i].lightdir, grid->verts[i].normal, worldData );
							
}

static void vk_generate_light_directions( world_t &worldData )
{
	srfSurfaceFace_t *face;
	srfTriangles_t *tris;
	srfGridMesh_t *grid;
	msurface_t *sf;
	uint32_t i;

	for ( i = 0, sf = &worldData.surfaces[0]; i < worldData.numsurfaces; i++, sf++ ) {
		face = (srfSurfaceFace_t *)sf->data;
		if ( face->surfaceType == SF_FACE ) {
			GenerateFaceLightDirs( face, worldData );
			continue;
		}
		
		tris = (srfTriangles_t *)sf->data;
		if ( tris->surfaceType == SF_TRIANGLES) {
			GenerateTriLightDirs( tris, worldData ); 
			continue;
		}
		
		grid = (srfGridMesh_t *)sf->data;
		if ( grid->surfaceType == SF_GRID ) {
			GenerateGridLightDirs( grid, worldData ); 
			continue;
		}
	}
}
#endif

static void GenerateNormals( srfSurfaceFace_t *face )
{
	vec3_t ba, ca, cross;
	float* v1, * v2, * v3, * n1, * n2, * n3;
	int i, * indices, i0, i1, i2;

	indices = ((int*)((byte*)face + face->ofsIndices));

	// store as vec4_t so we can simply use memcpy() during tesselation
	face->normals = (float*)R_Hunk_Alloc(face->numPoints * sizeof(tess.normal[0]), h_low);

	for (i = 0; i < face->numIndices; i += 3) {
		i0 = indices[i + 0];
		i1 = indices[i + 1];
		i2 = indices[i + 2];
		if (i0 >= face->numPoints || i1 >= face->numPoints || i2 >= face->numPoints)
			continue;
		v1 = face->points[i0];
		v2 = face->points[i1];
		v3 = face->points[i2];
		VectorSubtract(v3, v1, ca);
		VectorSubtract(v2, v1, ba);
		CrossProduct(ca, ba, cross);
		n1 = face->normals + indices[i + 0] * 4;
		n2 = face->normals + indices[i + 1] * 4;
		n3 = face->normals + indices[i + 2] * 4;
		VectorAdd(n1, cross, n1);
		VectorAdd(n2, cross, n2);
		VectorAdd(n3, cross, n3);
	}

	for (i = 0; i < face->numPoints; i++) {
		n1 = face->normals + i * 4;
		VectorNormalize2(n1, n1);
		for ( i0 = 0; i0 < 3; i0++ ) {
			n1[i0] = R_ClampDenorm( n1[i0] );
		}
	}
}

/*
===============
ParseFace
===============
*/
/*
HOW MUCH OF THE PER-VERTEX WORK IS FOR A LIGHTMAP NOBODY HAS.

"of which flat faces" is 89 ms of a 162 ms world load, and it is the largest
single article left in the load that the asset cache does not obviously remove.
Inside it, the loop over points does this FOUR TIMES per vertex, once per
lightmap style: two LittleFloat, two FatPack, and R_ColorShiftLightingBytes -
which reads a cvar through a pointer, shifts three channels and normalises them
by the largest.

Retail surfaces mostly carry ONE style. The other three are LS_NONE, the
surface never samples them, and the values written for them are never read. If
that is what the data says, three quarters of the inner loop is arithmetic
thrown into memory nobody looks at.

Counted rather than assumed, because the last four times a number here was
designed against before it was split, the design was wrong. Nothing is skipped
yet; this only says whether there is anything to skip.
*/
int	tr_bspFaceVerts;
int	tr_bspFaceStyleSlots;
int	tr_bspFaceStylesLive;
int	tr_bspFaceVertexStylesLive;

static void ParseFace( const dsurface_t *ds, const drawVert_t *verts, int numVerts, msurface_t *surf, const int *indexes, int numIndexes, world_t &worldData, int index ) {
	int					i, j;
	srfSurfaceFace_t	*cv;
	int					numPoints;
	int					lightmapNum[MAXLIGHTMAPS];
	int					sfaceSize, ofsIndexes;

	for(i = 0; i < MAXLIGHTMAPS; i++)
	{
		lightmapNum[i] = FatLightmap( LittleLong( ds->lightmapNum[i] ) );
	}

#ifdef USE_VBO_SS
	vk_init_surf_sprites( surf );
#endif

	// get shader value
	surf->shader = ShaderForShaderNum( ds->shaderNum, lightmapNum, ds->lightmapStyles, ds->vertexStyles, worldData );
	if ( r_singleShader->integer && !surf->shader->sky ) {
		surf->shader = tr.defaultShader;
	}

	// Both counts were read from the surface record here and used unchecked.
	// They now arrive from R_LoadSurfaces, which is the only place that can
	// compare them against the size of the lumps they index into.
	// MAX_FACE_POINTS IS GONE, AND IT WAS WORSE THAN A LIMIT.
	//
	// It used to clamp numPoints to sixty-four here and swap in the default
	// shader. It guarded nothing: sfaceSize below is computed FROM numPoints,
	// so the array is exactly as large as the face needs and always was. What
	// the clamp actually did was shrink the array while leaving the face's
	// index list untouched - so a legal sixty-five corner face came out with
	// indices naming a point past the end of its own allocation. Before the
	// range check below existed, that was a read past the end of a hunk block.
	// With it, the map is dropped, blaming indices that were correct.
	//
	// Nothing else in this tree ever named the constant: one use, this one.
	// The batcher guards its own overflow dynamically (RB_CHECKOVERFLOW in
	// RB_SurfaceFace, against SHADER_MAX_VERTEXES) and the decal path walks
	// faces a triangle at a time and never copies the point list anywhere.
	//
	// MEASURED, because a compiler and an engine keeping the same bargain is
	// not a reason to keep enforcing it twice: across the 167 shipped maps of
	// both games, ninety-two have a face at EXACTLY sixty-four corners and not
	// one goes over. q3map2 subdivides there. Nothing retail can reach this
	// code path - only a tool that writes surfaces without a compiler, which
	// is a road this project intends to take.
	numPoints = numVerts;

	// create the srfSurfaceFace_t
	sfaceSize = ( size_t ) &((srfSurfaceFace_t *)0)->points[numPoints];
	ofsIndexes = sfaceSize;
	sfaceSize += sizeof( int ) * numIndexes;

	cv = (srfSurfaceFace_t *)R_Hunk_Alloc( sfaceSize, h_low );
	cv->surfaceType = SF_FACE;
	cv->numPoints = numPoints;
	cv->numIndices = numIndexes;
	cv->ofsIndices = ofsIndexes;

	
	surf->cullinfo.type = CULLINFO_PLANE | CULLINFO_BOX;
	ClearBounds( surf->cullinfo.bounds[0], surf->cullinfo.bounds[1] );

	for ( i = 0 ; i < numPoints ; i++ ) {
		for ( j = 0 ; j < 3 ; j++ ) {
			cv->points[i][j] = LittleFloat( verts[i].xyz[j] );
#ifdef USE_VK_PBR
			cv->points[i][3+j] = R_ClampDenorm( LittleFloat( verts[i].normal[j] ) );
#endif
		}

		AddPointToBounds( cv->points[i], surf->cullinfo.bounds[0], surf->cullinfo.bounds[1] );

		for ( j = 0 ; j < 2 ; j++ ) {
#ifdef USE_VK_PBR
			cv->points[i][6+j] = LittleFloat( verts[i].st[j] );
#else
			cv->points[i][3+j] = LittleFloat( verts[i].st[j] );
#endif
		}

		tr_bspFaceVerts++;

		for ( j = 0; j < MAXLIGHTMAPS; j++ )
		{
			// EACH WRITE ASKS ITS OWN QUESTION, and they are two different
			// questions. The lightmap coordinates belong to lightmapStyles;
			// the vertex colour belongs to vertexStyles, and a surface can be
			// vertex-lit for a style that has no lightmap. Gating both on the
			// same array would have been the obvious mistake and would have
			// taken the colour off vertex-lit faces.
			//
			// Skipping is safe because R_Hunk_Alloc zeroes - CL_Malloc with
			// bZeroit - so a slot nobody fills reads as nought rather than as
			// whatever was there.
			tr_bspFaceStyleSlots++;

			if ( ds->lightmapStyles[j] != LS_NONE ) {
				tr_bspFaceStylesLive++;

				cv->points[i][VERTEX_LM+0+(j*2)] = FatPackU( 
					LittleFloat( verts[i].lightmap[j][0] ), ds->lightmapNum[j] );

				cv->points[i][VERTEX_LM+1+(j*2)] = FatPackV( 
					LittleFloat( verts[i].lightmap[j][1] ), ds->lightmapNum[j] );
			}

			if ( ds->vertexStyles[j] != LS_NONE ) {
				tr_bspFaceVertexStylesLive++;

				R_ColorShiftLightingBytes( verts[i].color[j], (byte *)&cv->points[i][VERTEX_COLOR+j], qtrue );
			}
		}
	}


	// An index is an offset into this face's own points, so anything at or past
	// numPoints reads past the end of the array that was just allocated for it.
	// Nothing checked this before.
	for ( i = 0 ; i < numIndexes ; i++ ) {
		const unsigned int idx = (unsigned int)LittleLong( indexes[ i ] );

		if ( idx >= (unsigned int)numPoints ) {
			Com_Error( ERR_DROP, "ParseFace: index %u out of range (%i points) in %s",
				idx, numPoints, worldData.name );
		}
		((int *)((byte *)cv + cv->ofsIndices ))[i] = (int)idx;
	}

	// take the plane information from the lightmap vector
	for ( i = 0 ; i < 3 ; i++ ) {
		cv->plane.normal[i] = LittleFloat( ds->lightmapVecs[2][i] );
	}

#ifdef USE_PMLIGHT
	if (surf->shader->numUnfoggedPasses && surf->shader->lightingStage >= 0) {
		if (fabsf(cv->plane.normal[0]) < 0.01f && fabsf(cv->plane.normal[1]) < 0.01f && fabsf(cv->plane.normal[2]) < 0.01f) {
			// Zero-normals case:
			// might happen if surface contains multiple non-coplanar faces for terrain simulation
			// like in 'Pyramid of the Magician', 'tvy-bench' or 'terrast' maps
			// which results in non-working new per-pixel dynamic lighting.
			// So we will try to regenerate normals and apply smooth shading
			// for normals that is shared between multiple faces.
			// It is not a big problem for incorrectly (negative) generated normals
			// because it is unlikely for shared ones and will result in the same non-working lighting.
			// Also we will NOT update existing face->plane.normal to avoid potential surface culling issues
			GenerateNormals(cv);
		}
	}
#endif

	for ( i = 0; i < 3; i++ ) {
		cv->plane.normal[i] = R_ClampDenorm( cv->plane.normal[i] );
	}

	cv->plane.dist = DotProduct( cv->points[0], cv->plane.normal );
	SetPlaneSignbits( &cv->plane );
	cv->plane.type = PlaneTypeForNormal( cv->plane.normal );
	surf->cullinfo.plane = cv->plane;

#ifdef USE_VK_PBR
	vk_mikkt_bsp_face_generate( cv );
#endif
	surf->data = (surfaceType_t *)cv;
}

/*
===============
ParseMesh
===============
*/
static void ParseMesh ( const dsurface_t *ds, const drawVert_t *verts, int numVerts, msurface_t *surf, world_t &worldData, int index ) {
	srfGridMesh_t			*grid;
	int						i, j;
	int						width, height, numPoints;
	srfVert_t				points[MAX_PATCH_SIZE*MAX_PATCH_SIZE];
	int						lightmapNum[MAXLIGHTMAPS];
	vec3_t					bounds[2];
	vec3_t					tmpVec;
	static surfaceType_t	skipData = SF_SKIP;

	for(i=0;i<MAXLIGHTMAPS;i++)
	{
		lightmapNum[i] = FatLightmap( LittleLong( ds->lightmapNum[i] ) );
	}

#ifdef USE_VBO_SS
	vk_init_surf_sprites( surf );
#endif

	// get shader value
	surf->shader = ShaderForShaderNum( ds->shaderNum, lightmapNum, ds->lightmapStyles, ds->vertexStyles, worldData );
	if ( r_singleShader->integer && !surf->shader->sky ) {
		surf->shader = tr.defaultShader;
	}

	// we may have a nodraw surface, because they might still need to
	// be around for movement clipping
	if ( worldData.shaders[ LittleLong( ds->shaderNum ) ].surfaceFlags & SURF_NODRAW ) {
		surf->data = &skipData;
		return;
	}

	width = LittleLong( ds->patchWidth );
	height = LittleLong( ds->patchHeight );

	// SECURITY: patchWidth/patchHeight come straight from the .bsp and used to be
	// trusted. points[] is a MAX_PATCH_SIZE^2 stack buffer, so a crafted map could
	// write past it and take control of the process. ioquake3 has always checked
	// this; the JKA branch never did. Anything read off disk is hostile until a
	// bound has been checked.
	if ( width <= 0 || width > MAX_PATCH_SIZE || height <= 0 || height > MAX_PATCH_SIZE ) {
		Com_Error( ERR_DROP, "ParseMesh: bad patch size %dx%d in %s (max %d)",
			width, height, worldData.name, MAX_PATCH_SIZE );
		return;
	}

	numPoints = width * height;

	// The patch size is its own field, independent of numVerts, so the two can
	// disagree - and it is the patch size that decides how many verts get read.
	if ( numPoints > numVerts ) {
		Com_Error( ERR_DROP, "ParseMesh: patch %dx%d wants %d verts, %d available in %s",
			width, height, numPoints, numVerts, worldData.name );
		return;
	}

	for ( i = 0 ; i < numPoints ; i++ ) {
		for ( j = 0 ; j < 3 ; j++ ) {
			points[i].xyz[j] = LittleFloat( verts[i].xyz[j] );
			points[i].normal[j] = R_ClampDenorm( LittleFloat( verts[i].normal[j] ) );
		}
		for ( j = 0 ; j < 2 ; j++ ) {
			points[i].st[j] = LittleFloat( verts[i].st[j] );
		}
		for ( j = 0; j < MAXLIGHTMAPS; j++ )
		{
			points[i].lightmap[j][0] = FatPackU( 
				LittleFloat( verts[i].lightmap[j][0] ), ds->lightmapNum[j] );

			points[i].lightmap[j][1] = FatPackV( 
				LittleFloat( verts[i].lightmap[j][1] ), ds->lightmapNum[j] );

			R_ColorShiftLightingBytes( verts[i].color[j], points[i].color[j], qtrue );
		}
	}

	// KEPT, before they are turned into a grid and lost.
	//
	// R_SubdividePatchToGrid reads these nine or forty-five points and produces
	// the geometry everything downstream uses; the points themselves were on
	// the stack and about to go. Keeping them is what lets r_subdivisions be
	// answered without loading the map again - see R_ReTessellateWorld and the
	// note beside world_t::patches.
	if ( worldData.patches ) {
		world_t::patchControl_s *saved = &worldData.patches[worldData.numPatches++];

		saved->surface = (int)( surf - worldData.surfaces );
		saved->width = width;
		saved->height = height;
		saved->points = (srfVert_t *)R_Hunk_Alloc( numPoints * sizeof( srfVert_t ), h_low );
		Com_Memcpy( saved->points, points, numPoints * sizeof( srfVert_t ) );
	}

	// pre-tesseleate
	grid = R_SubdividePatchToGrid( width, height, points );
	surf->data = (surfaceType_t *)grid;

	// copy the level of detail origin, which is the center
	// of the group of all curves that must subdivide the same
	// to avoid cracking
	for ( i = 0 ; i < 3 ; i++ ) {
		bounds[0][i] = LittleFloat( ds->lightmapVecs[0][i] );
		bounds[1][i] = LittleFloat( ds->lightmapVecs[1][i] );
	}
	VectorAdd( bounds[0], bounds[1], bounds[1] );
	VectorScale( bounds[1], 0.5f, grid->lodOrigin );
	VectorSubtract( bounds[0], grid->lodOrigin, tmpVec );
	grid->lodRadius = VectorLength( tmpVec );
}

/*
===============
ParseTriSurf
===============
*/
static void ParseTriSurf( const dsurface_t *ds, const drawVert_t *verts, int numVerts, msurface_t *surf, const int *indexes, int numIndexes, world_t &worldData, int index ) {
	srfTriangles_t	*tri;
	int				i, j;

	int lightmapNum[MAXLIGHTMAPS];

	for ( j = 0; j < MAXLIGHTMAPS; j++ )
		lightmapNum[j] = FatLightmap(LittleLong (ds->lightmapNum[j]));

#ifdef USE_VBO_SS
	vk_init_surf_sprites( surf );
#endif

	// get shader
	surf->shader = ShaderForShaderNum( ds->shaderNum, lightmapNum, ds->lightmapStyles, ds->vertexStyles, worldData );
	if ( r_singleShader->integer && !surf->shader->sky ) {
		surf->shader = tr.defaultShader;
	}

	if ( numVerts >= SHADER_MAX_VERTEXES ) {
		Com_Error(ERR_DROP, "ParseTriSurf: verts > MAX (%d > %d) on misc_model %s", numVerts, SHADER_MAX_VERTEXES, surf->shader->name );
	}
	if ( numIndexes >= SHADER_MAX_INDEXES ) {
		Com_Error(ERR_DROP, "ParseTriSurf: indices > MAX (%d > %d) on misc_model %s", numIndexes, SHADER_MAX_INDEXES, surf->shader->name );
	}

	tri = (srfTriangles_t *)R_Hunk_Alloc( sizeof( *tri ) + numVerts * sizeof( tri->verts[0] )
		+ numIndexes * sizeof( tri->indexes[0] ), h_low );
	tri->surfaceType = SF_TRIANGLES;
	tri->numVerts = numVerts;
	tri->numIndexes = numIndexes;
	tri->verts = (srfVert_t *)(tri + 1);
	tri->indexes = (int *)(tri->verts + tri->numVerts );

	surf->data = (surfaceType_t *)tri;

	// copy vertexes
	surf->cullinfo.type = CULLINFO_BOX;
	ClearBounds( surf->cullinfo.bounds[0], surf->cullinfo.bounds[1] );

	ClearBounds( tri->bounds[0], tri->bounds[1] );
	for ( i = 0 ; i < numVerts ; i++ ) {
		for ( j = 0 ; j < 3 ; j++ ) {
			tri->verts[i].xyz[j] = LittleFloat( verts[i].xyz[j] );
			tri->verts[i].normal[j] = R_ClampDenorm( LittleFloat( verts[i].normal[j] ) );
		}
		AddPointToBounds( tri->verts[i].xyz, tri->bounds[0], tri->bounds[1] );
		
		AddPointToBounds( tri->verts[i].xyz, surf->cullinfo.bounds[0], surf->cullinfo.bounds[1] );
		
		for ( j = 0 ; j < 2 ; j++ ) {
			tri->verts[i].st[j] = LittleFloat( verts[i].st[j] );
			/*for(k=0;k<MAXLIGHTMAPS;k++)
			{
				tri->verts[i].lightmap[k][j] = LittleFloat( verts[i].lightmap[k][j] );
			}*/
		}

		for ( j = 0; j < MAXLIGHTMAPS; j++ )
		{
			tri->verts[i].lightmap[j][0] = FatPackU( 
				LittleFloat( verts[i].lightmap[j][0] ), ds->lightmapNum[j] );

			tri->verts[i].lightmap[j][1] = FatPackV( 
				LittleFloat( verts[i].lightmap[j][1] ), ds->lightmapNum[j] );

			R_ColorShiftLightingBytes( verts[i].color[j], tri->verts[i].color[j], qtrue );
		}
	}

	// copy indexes
	for ( i = 0 ; i < numIndexes ; i++ ) {
		tri->indexes[i] = LittleLong( indexes[i] );
		if ( tri->indexes[i] < 0 || tri->indexes[i] >= numVerts ) {
			Com_Error( ERR_DROP, "Bad index in triangle surface" );
		}
	}

#ifdef USE_VK_PBR
	vk_mikkt_bsp_tri_generate( tri );
#endif
}

/*
===============
ParseFlare
===============
*/
static void ParseFlare( const dsurface_t *ds, msurface_t *surf, world_t &worldData, int index ) {
	srfFlare_t		*flare;
	int				i;
	int				lightmaps[MAXLIGHTMAPS] = { LIGHTMAP_BY_VERTEX };

#ifdef USE_VBO_SS
	vk_init_surf_sprites( surf );
#endif

	// get shader
	surf->shader = ShaderForShaderNum( ds->shaderNum, lightmaps, ds->lightmapStyles, ds->vertexStyles, worldData );
	if ( r_singleShader->integer && !surf->shader->sky ) {
		surf->shader = tr.defaultShader;
	}

	flare = (struct srfFlare_s *)R_Hunk_Alloc( sizeof( *flare ), h_low );
	flare->surfaceType = SF_FLARE;

	if ( surf->shader == tr.defaultShader )
		flare->shader = tr.flareShader;
	else
		flare->shader = surf->shader;

	surf->data = (surfaceType_t *)flare;

	for ( i = 0 ; i < 3 ; i++ ) {
		flare->origin[i] = LittleFloat( ds->lightmapOrigin[i] );
		flare->color[i] = LittleFloat( ds->lightmapVecs[0][i] );
		flare->normal[i] = R_ClampDenorm( LittleFloat( ds->lightmapVecs[2][i] ) );
	}
}

/*
=================
R_MergedWidthPoints

returns true if there are grid points merged on a width edge
=================
*/
static qboolean R_MergedWidthPoints( const srfGridMesh_t *grid, int offset ) {
	int i, j;

	for (i = 1; i < grid->width-1; i++) {
		for (j = i + 1; j < grid->width-1; j++) {
			if ( fabs(grid->verts[i + offset].xyz[0] - grid->verts[j + offset].xyz[0]) > .1) continue;
			if ( fabs(grid->verts[i + offset].xyz[1] - grid->verts[j + offset].xyz[1]) > .1) continue;
			if ( fabs(grid->verts[i + offset].xyz[2] - grid->verts[j + offset].xyz[2]) > .1) continue;
			return qtrue;
		}
	}
	return qfalse;
}

/*
=================
R_MergedHeightPoints

returns true if there are grid points merged on a height edge
=================
*/
static qboolean R_MergedHeightPoints( const srfGridMesh_t *grid, int offset ) {
	int i, j;

	for (i = 1; i < grid->height-1; i++) {
		for (j = i + 1; j < grid->height-1; j++) {
			if ( fabs(grid->verts[grid->width * i + offset].xyz[0] - grid->verts[grid->width * j + offset].xyz[0]) > .1) continue;
			if ( fabs(grid->verts[grid->width * i + offset].xyz[1] - grid->verts[grid->width * j + offset].xyz[1]) > .1) continue;
			if ( fabs(grid->verts[grid->width * i + offset].xyz[2] - grid->verts[grid->width * j + offset].xyz[2]) > .1) continue;
			return qtrue;
		}
	}
	return qfalse;
}

/*
=================
R_FixSharedVertexLodError_r

NOTE: never sync LoD through grid edges with merged points!

FIXME: write generalized version that also avoids cracks between a patch and one that meets half way?
=================
*/
static void R_FixSharedVertexLodError_r( int start, srfGridMesh_t *grid1, world_t &worldData ) {
	int j, k, l, m, n, offset1, offset2, touch;
	srfGridMesh_t *grid2;

	for ( j = start; j < worldData.numsurfaces; j++ ) {
		//
		grid2 = (srfGridMesh_t *) worldData.surfaces[j].data;
		// if this surface is not a grid
		if ( grid2->surfaceType != SF_GRID ) continue;
		// if the LOD errors are already fixed for this patch
		if ( grid2->lodFixed == 2 ) continue;
		// grids in the same LOD group should have the exact same lod radius
		if ( grid1->lodRadius != grid2->lodRadius ) continue;
		// grids in the same LOD group should have the exact same lod origin
		if ( grid1->lodOrigin[0] != grid2->lodOrigin[0] ) continue;
		if ( grid1->lodOrigin[1] != grid2->lodOrigin[1] ) continue;
		if ( grid1->lodOrigin[2] != grid2->lodOrigin[2] ) continue;
		//
		touch = qfalse;
		for (n = 0; n < 2; n++) {
			//
			if (n) offset1 = (grid1->height-1) * grid1->width;
			else offset1 = 0;
			if (R_MergedWidthPoints(grid1, offset1)) continue;
			for (k = 1; k < grid1->width-1; k++) {
				for (m = 0; m < 2; m++) {

					if (m) offset2 = (grid2->height-1) * grid2->width;
					else offset2 = 0;
					if (R_MergedWidthPoints(grid2, offset2)) continue;
					for ( l = 1; l < grid2->width-1; l++) {
					//
						if ( fabs(grid1->verts[k + offset1].xyz[0] - grid2->verts[l + offset2].xyz[0]) > .1) continue;
						if ( fabs(grid1->verts[k + offset1].xyz[1] - grid2->verts[l + offset2].xyz[1]) > .1) continue;
						if ( fabs(grid1->verts[k + offset1].xyz[2] - grid2->verts[l + offset2].xyz[2]) > .1) continue;
						// ok the points are equal and should have the same lod error
						grid2->widthLodError[l] = grid1->widthLodError[k];
						touch = qtrue;
					}
				}
				for (m = 0; m < 2; m++) {

					if (m) offset2 = grid2->width-1;
					else offset2 = 0;
					if (R_MergedHeightPoints(grid2, offset2)) continue;
					for ( l = 1; l < grid2->height-1; l++) {
					//
						if ( fabs(grid1->verts[k + offset1].xyz[0] - grid2->verts[grid2->width * l + offset2].xyz[0]) > .1) continue;
						if ( fabs(grid1->verts[k + offset1].xyz[1] - grid2->verts[grid2->width * l + offset2].xyz[1]) > .1) continue;
						if ( fabs(grid1->verts[k + offset1].xyz[2] - grid2->verts[grid2->width * l + offset2].xyz[2]) > .1) continue;
						// ok the points are equal and should have the same lod error
						grid2->heightLodError[l] = grid1->widthLodError[k];
						touch = qtrue;
					}
				}
			}
		}
		for (n = 0; n < 2; n++) {
			//
			if (n) offset1 = grid1->width-1;
			else offset1 = 0;
			if (R_MergedHeightPoints(grid1, offset1)) continue;
			for (k = 1; k < grid1->height-1; k++) {
				for (m = 0; m < 2; m++) {

					if (m) offset2 = (grid2->height-1) * grid2->width;
					else offset2 = 0;
					if (R_MergedWidthPoints(grid2, offset2)) continue;
					for ( l = 1; l < grid2->width-1; l++) {
					//
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[0] - grid2->verts[l + offset2].xyz[0]) > .1) continue;
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[1] - grid2->verts[l + offset2].xyz[1]) > .1) continue;
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[2] - grid2->verts[l + offset2].xyz[2]) > .1) continue;
						// ok the points are equal and should have the same lod error
						grid2->widthLodError[l] = grid1->heightLodError[k];
						touch = qtrue;
					}
				}
				for (m = 0; m < 2; m++) {

					if (m) offset2 = grid2->width-1;
					else offset2 = 0;
					if (R_MergedHeightPoints(grid2, offset2)) continue;
					for ( l = 1; l < grid2->height-1; l++) {
					//
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[0] - grid2->verts[grid2->width * l + offset2].xyz[0]) > .1) continue;
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[1] - grid2->verts[grid2->width * l + offset2].xyz[1]) > .1) continue;
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[2] - grid2->verts[grid2->width * l + offset2].xyz[2]) > .1) continue;
						// ok the points are equal and should have the same lod error
						grid2->heightLodError[l] = grid1->heightLodError[k];
						touch = qtrue;
					}
				}
			}
		}
		if (touch) {
			grid2->lodFixed = 2;
			R_FixSharedVertexLodError_r ( start, grid2, worldData );
			//NOTE: this would be correct but makes things really slow
			//grid2->lodFixed = 1;
		}
	}
}

/*
=================
R_FixSharedVertexLodError

This function assumes that all patches in one group are nicely stitched together for the highest LoD.
If this is not the case this function will still do its job but won't fix the highest LoD cracks.
=================
*/
static void R_FixSharedVertexLodError( world_t &worldData ) {
	int i;
	srfGridMesh_t *grid1;

	for ( i = 0; i < worldData.numsurfaces; i++ ) {
		//
		grid1 = (srfGridMesh_t *) worldData.surfaces[i].data;
		// if this surface is not a grid
		if ( grid1->surfaceType != SF_GRID )
			continue;
		//
		if ( grid1->lodFixed )
			continue;
		//
		grid1->lodFixed = 2;
		// recursively fix other patches in the same LOD group
		R_FixSharedVertexLodError_r( i + 1, grid1, worldData);
	}
}

// AND WHAT IT CANNOT CLOSE AT ALL, which is worth knowing before reading the
// count below. R_TryStitchingPatch says it in its own header - "Only single
// missing vertice cracks will be fixed" - and the code means it: it steps along
// the finer grid TWO vertices at a time and requires the coarser one to carry
// both ends of that step as ADJACENT vertices. So a seam where one patch has
// three points the other lacks between each pair is not stitched, not reported
// as unstitched, and not visible from anywhere except the picture.
//
// That is a real limitation of two neighbouring patches whose curvature differs
// by more than one subdivision step, and it is a map problem the map cannot be
// told about. Backlog LIM-09; the count below is the first thing in this engine
// that would let anybody notice.
//
// HOW OFTEN STITCHING GAVE UP, WHICH USED TO BE NOBODY'S BUSINESS - LIM-09.
//
// Eight places in R_StitchPatches stop when the grid they would have to grow
// has reached MAX_GRID_SIZE, and every one of them does it with a bare break.
// The seam is then left open, and nothing anywhere says so: the player gets a
// gap between two patches and the log gets silence.
//
// The renderer's ceiling is 65 and the collision code's is 129 (CM_MAX_GRID_SIZE
// in cm_patch.h), so a patch pair that collision serves whole is a pair the
// renderer may decline to close - a hole you can see and cannot walk through.
//
// This counts the times it happened rather than fixing it, because raising the
// renderer's number is not the one-line change it looks like: MAX_GRID_SIZE is
// the size of a stack array. Measured with -fstack-usage rather than on paper,
// R_SubdividePatchToGrid stands at 474960 bytes of stack today and at 1866592
// with the ceiling at 129 - 1.78 MiB in one frame, on a build that sets no
// stack reserve of its own. The array has to leave the stack first.
static int s_stitchAbandoned;
static int s_stitchPairs;

/*
===============
R_StitchPatches
===============
*/
static int R_StitchPatches( int grid1num, int grid2num, world_t &worldData ) {
	int k, l, m, n, offset1, offset2, row, column;
	srfGridMesh_t *grid1, *grid2;
	float *v1, *v2;

	grid1 = (srfGridMesh_t *) worldData.surfaces[grid1num].data;
	grid2 = (srfGridMesh_t *) worldData.surfaces[grid2num].data;
	for (n = 0; n < 2; n++) {
		//
		if (n) offset1 = (grid1->height-1) * grid1->width;
		else offset1 = 0;
		if (R_MergedWidthPoints(grid1, offset1))
			continue;
		for (k = 0; k < grid1->width-2; k += 2) {

			for (m = 0; m < 2; m++) {

				if ( grid2->width >= MAX_GRID_SIZE ) {
					s_stitchAbandoned++;
					break;
				}
				if (m) offset2 = (grid2->height-1) * grid2->width;
				else offset2 = 0;
				//if (R_MergedWidthPoints(grid2, offset2))
				//	continue;
				for ( l = 0; l < grid2->width-1; l++) {
				//
					v1 = grid1->verts[k + offset1].xyz;
					v2 = grid2->verts[l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[k + 2 + offset1].xyz;
					v2 = grid2->verts[l + 1 + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[l + offset2].xyz;
					v2 = grid2->verts[l + 1 + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//vk_debug("found highest LoD crack between two patches\n" );
					// insert column into grid2 right after after column l
					if (m) row = grid2->height-1;
					else row = 0;
					grid2 = R_GridInsertColumn( grid2, l+1, row,
									grid1->verts[k + 1 + offset1].xyz, grid1->widthLodError[k+1]);
					grid2->lodStitched = qfalse;
					worldData.surfaces[grid2num].data = (surfaceType_t *) grid2;
					return qtrue;
				}
			}
			for (m = 0; m < 2; m++) {

				if (grid2->height >= MAX_GRID_SIZE) {
					s_stitchAbandoned++;
					break;
				}
				if (m) offset2 = grid2->width-1;
				else offset2 = 0;
				//if (R_MergedHeightPoints(grid2, offset2))
				//	continue;
				for ( l = 0; l < grid2->height-1; l++) {
					//
					v1 = grid1->verts[k + offset1].xyz;
					v2 = grid2->verts[grid2->width * l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[k + 2 + offset1].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[grid2->width * l + offset2].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//vk_debug("found highest LoD crack between two patches\n" );
					// insert row into grid2 right after after row l
					if (m) column = grid2->width-1;
					else column = 0;
					grid2 = R_GridInsertRow( grid2, l+1, column,
										grid1->verts[k + 1 + offset1].xyz, grid1->widthLodError[k+1]);
					grid2->lodStitched = qfalse;
					worldData.surfaces[grid2num].data = (surfaceType_t *) grid2;
					return qtrue;
				}
			}
		}
	}
	for (n = 0; n < 2; n++) {
		//
		if (n) offset1 = grid1->width-1;
		else offset1 = 0;
		if (R_MergedHeightPoints(grid1, offset1))
			continue;
		for (k = 0; k < grid1->height-2; k += 2) {
			for (m = 0; m < 2; m++) {

				if ( grid2->width >= MAX_GRID_SIZE ) {
					s_stitchAbandoned++;
					break;
				}
				if (m) offset2 = (grid2->height-1) * grid2->width;
				else offset2 = 0;
				//if (R_MergedWidthPoints(grid2, offset2))
				//	continue;
				for ( l = 0; l < grid2->width-1; l++) {
				//
					v1 = grid1->verts[grid1->width * k + offset1].xyz;
					v2 = grid2->verts[l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[grid1->width * (k + 2) + offset1].xyz;
					v2 = grid2->verts[l + 1 + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[l + offset2].xyz;
					v2 = grid2->verts[(l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//vk_debug("found highest LoD crack between two patches\n" );
					// insert column into grid2 right after after column l
					if (m) row = grid2->height-1;
					else row = 0;
					grid2 = R_GridInsertColumn( grid2, l+1, row,
									grid1->verts[grid1->width * (k + 1) + offset1].xyz, grid1->heightLodError[k+1]);
					grid2->lodStitched = qfalse;
					worldData.surfaces[grid2num].data = (surfaceType_t *) grid2;
					return qtrue;
				}
			}
			for (m = 0; m < 2; m++) {

				if (grid2->height >= MAX_GRID_SIZE) {
					s_stitchAbandoned++;
					break;
				}
				if (m) offset2 = grid2->width-1;
				else offset2 = 0;
				//if (R_MergedHeightPoints(grid2, offset2))
				//	continue;
				for ( l = 0; l < grid2->height-1; l++) {
				//
					v1 = grid1->verts[grid1->width * k + offset1].xyz;
					v2 = grid2->verts[grid2->width * l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[grid1->width * (k + 2) + offset1].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[grid2->width * l + offset2].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//vk_debug("found highest LoD crack between two patches\n" );
					// insert row into grid2 right after after row l
					if (m) column = grid2->width-1;
					else column = 0;
					grid2 = R_GridInsertRow( grid2, l+1, column,
									grid1->verts[grid1->width * (k + 1) + offset1].xyz, grid1->heightLodError[k+1]);
					grid2->lodStitched = qfalse;
					worldData.surfaces[grid2num].data = (surfaceType_t *) grid2;
					return qtrue;
				}
			}
		}
	}
	for (n = 0; n < 2; n++) {
		//
		if (n) offset1 = (grid1->height-1) * grid1->width;
		else offset1 = 0;
		if (R_MergedWidthPoints(grid1, offset1))
			continue;
		for (k = grid1->width-1; k > 1; k -= 2) {

			for (m = 0; m < 2; m++) {

				if ( grid2->width >= MAX_GRID_SIZE ) {
					s_stitchAbandoned++;
					break;
				}
				if (m) offset2 = (grid2->height-1) * grid2->width;
				else offset2 = 0;
				//if (R_MergedWidthPoints(grid2, offset2))
				//	continue;
				for ( l = 0; l < grid2->width-1; l++) {
				//
					v1 = grid1->verts[k + offset1].xyz;
					v2 = grid2->verts[l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[k - 2 + offset1].xyz;
					v2 = grid2->verts[l + 1 + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[l + offset2].xyz;
					v2 = grid2->verts[(l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//vk_debug("found highest LoD crack between two patches\n" );
					// insert column into grid2 right after after column l
					if (m) row = grid2->height-1;
					else row = 0;
					grid2 = R_GridInsertColumn( grid2, l+1, row,
										grid1->verts[k - 1 + offset1].xyz, grid1->widthLodError[k+1]);
					grid2->lodStitched = qfalse;
					worldData.surfaces[grid2num].data = (surfaceType_t *) grid2;
					return qtrue;
				}
			}
			for (m = 0; m < 2; m++) {

				if (grid2->height >= MAX_GRID_SIZE) {
					s_stitchAbandoned++;
					break;
				}
				if (m) offset2 = grid2->width-1;
				else offset2 = 0;
				//if (R_MergedHeightPoints(grid2, offset2))
				//	continue;
				for ( l = 0; l < grid2->height-1; l++) {
				//
					v1 = grid1->verts[k + offset1].xyz;
					v2 = grid2->verts[grid2->width * l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[k - 2 + offset1].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[grid2->width * l + offset2].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//vk_debug("found highest LoD crack between two patches\n" );
					// insert row into grid2 right after after row l
					if (m) column = grid2->width-1;
					else column = 0;
					grid2 = R_GridInsertRow( grid2, l+1, column,
										grid1->verts[k - 1 + offset1].xyz, grid1->widthLodError[k+1]);
					if (!grid2)
						break;
					grid2->lodStitched = qfalse;
					worldData.surfaces[grid2num].data = (surfaceType_t *) grid2;
					return qtrue;
				}
			}
		}
	}
	for (n = 0; n < 2; n++) {
		//
		if (n) offset1 = grid1->width-1;
		else offset1 = 0;
		if (R_MergedHeightPoints(grid1, offset1))
			continue;
		for (k = grid1->height-1; k > 1; k -= 2) {
			for (m = 0; m < 2; m++) {

				if ( grid2->width >= MAX_GRID_SIZE ) {
					s_stitchAbandoned++;
					break;
				}
				if (m) offset2 = (grid2->height-1) * grid2->width;
				else offset2 = 0;
				//if (R_MergedWidthPoints(grid2, offset2))
				//	continue;
				for ( l = 0; l < grid2->width-1; l++) {
				//
					v1 = grid1->verts[grid1->width * k + offset1].xyz;
					v2 = grid2->verts[l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[grid1->width * (k - 2) + offset1].xyz;
					v2 = grid2->verts[l + 1 + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[l + offset2].xyz;
					v2 = grid2->verts[(l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//vk_debug("found highest LoD crack between two patches\n" );
					// insert column into grid2 right after after column l
					if (m) row = grid2->height-1;
					else row = 0;
					grid2 = R_GridInsertColumn( grid2, l+1, row,
										grid1->verts[grid1->width * (k - 1) + offset1].xyz, grid1->heightLodError[k+1]);
					grid2->lodStitched = qfalse;
					worldData.surfaces[grid2num].data = (surfaceType_t *) grid2;
					return qtrue;
				}
			}
			for (m = 0; m < 2; m++) {

				if (grid2->height >= MAX_GRID_SIZE) {
					s_stitchAbandoned++;
					break;
				}
				if (m) offset2 = grid2->width-1;
				else offset2 = 0;
				//if (R_MergedHeightPoints(grid2, offset2))
				//	continue;
				for ( l = 0; l < grid2->height-1; l++) {
				//
					v1 = grid1->verts[grid1->width * k + offset1].xyz;
					v2 = grid2->verts[grid2->width * l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[grid1->width * (k - 2) + offset1].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[grid2->width * l + offset2].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//vk_debug("found highest LoD crack between two patches\n" );
					// insert row into grid2 right after after row l
					if (m) column = grid2->width-1;
					else column = 0;
					grid2 = R_GridInsertRow( grid2, l+1, column,
										grid1->verts[grid1->width * (k - 1) + offset1].xyz, grid1->heightLodError[k+1]);
					grid2->lodStitched = qfalse;
					worldData.surfaces[grid2num].data = (surfaceType_t *) grid2;
					return qtrue;
				}
			}
		}
	}
	return qfalse;
}

/*
===============
R_TryStitchPatch

This function will try to stitch patches in the same LoD group together for the highest LoD.

Only single missing vertice cracks will be fixed.

Vertices will be joined at the patch side a crack is first found, at the other side
of the patch (on the same row or column) the vertices will not be joined and cracks
might still appear at that side.
===============
*/
static int R_TryStitchingPatch( int grid1num, world_t &worldData ) {
	int j, numstitches;
	srfGridMesh_t *grid1, *grid2;

	numstitches = 0;
	grid1 = (srfGridMesh_t *) worldData.surfaces[grid1num].data;
	for ( j = 0; j < worldData.numsurfaces; j++ ) {
		//
		grid2 = (srfGridMesh_t *) worldData.surfaces[j].data;
		// if this surface is not a grid
		if ( grid2->surfaceType != SF_GRID ) continue;
		// grids in the same LOD group should have the exact same lod radius
		if ( grid1->lodRadius != grid2->lodRadius ) continue;
		// grids in the same LOD group should have the exact same lod origin
		if ( grid1->lodOrigin[0] != grid2->lodOrigin[0] ) continue;
		if ( grid1->lodOrigin[1] != grid2->lodOrigin[1] ) continue;
		if ( grid1->lodOrigin[2] != grid2->lodOrigin[2] ) continue;
		//
		// THE PAIR GOT PAST THE GROUP FILTER, and that is counted. A count of
		// nought stitches means two entirely different things depending on
		// whether any pair was ever looked at, and the message could not tell
		// them apart. Nought pairs means the fixture's group bounds are wrong;
		// pairs without stitches means the edges do not match, and the corners
		// printed by R_StitchAllPatches say why.
		s_stitchPairs++;

		while (R_StitchPatches(grid1num, j, worldData))
		{
			numstitches++;
		}
	}
	return numstitches;
}

/*
===============
R_StitchAllPatches
===============
*/
static void R_StitchAllPatches( world_t &worldData ) {
	int i, stitched, numstitches;
	srfGridMesh_t *grid1;

	numstitches = 0;
	s_stitchAbandoned = 0;
	s_stitchPairs = 0;
	do
	{
		stitched = qfalse;
		for ( i = 0; i < worldData.numsurfaces; i++ ) {
			//
			grid1 = (srfGridMesh_t *) worldData.surfaces[i].data;
			// if this surface is not a grid
			if ( grid1->surfaceType != SF_GRID )
				continue;
			//
			if ( grid1->lodStitched )
				continue;
			//
			grid1->lodStitched = qtrue;
			stitched = qtrue;
			//
			numstitches += R_TryStitchingPatch( i, worldData );
		}
	}
	while (stitched);

	// SAID OUT LOUD, on every map, and not behind a developer cvar.
	//
	// The line this replaces was commented out, which is the same as not
	// having it. Two numbers: how many cracks were closed, and how many times
	// the closing stopped at the ceiling. The second is a defect in the map or
	// in this ceiling, and it has never once been reported to anybody.
	//
	// AND THE SHAPE OF THE GRIDS, which is here because a zero on its own does
	// not say whose fault it is. Two patches that came out the same size have
	// no crack between them to close, and that is a FIXTURE that proved
	// nothing rather than an engine that failed - the first thing anyone
	// reading a zero needs to know is whether the grids differ at all.
	int grids = 0;
	int wMin = 0, wMax = 0, hMin = 0, hMax = 0;

	// How many grids a map may have before the per-grid list below is dropped
	// in favour of the range alone.
	const int DF3_STITCH_LIST_MAX = 8;

	for ( i = 0; i < worldData.numsurfaces; i++ ) {
		grid1 = (srfGridMesh_t *) worldData.surfaces[i].data;

		if ( grid1->surfaceType != SF_GRID )
			continue;

		if ( grids == 0 ) {
			wMin = wMax = grid1->width;
			hMin = hMax = grid1->height;
		} else {
			if ( grid1->width < wMin )   wMin = grid1->width;
			if ( grid1->width > wMax )   wMax = grid1->width;
			if ( grid1->height < hMin )  hMin = grid1->height;
			if ( grid1->height > hMax )  hMax = grid1->height;
		}

		grids++;
	}

	// AND EACH GRID'S SHAPE, WHEN THERE ARE FEW ENOUGH TO NAME THEM ALL.
	//
	// A RANGE DOES NOT SAY WHICH GRID IS WHICH, and gate c21 spent two runs
	// finding that out. The fixture reported "5..9 wide and 2..5 high" with
	// nought cracks closed, and from that line it is impossible to tell
	// whether the seam runs down the side that differs by ONE vertex - which
	// R_TryStitchingPatch closes, and says so in its own header - or the side
	// that differs by three, which it cannot close at all. Same line, two
	// opposite diagnoses: fix the engine, or fix the fixture.
	//
	// A retail map has hundreds of grids and naming each would be noise, so
	// the list stops at DF3_STITCH_LIST_MAX and the range above carries the
	// rest. The fixtures this exists for have two.
	if ( grids > 0 && grids <= DF3_STITCH_LIST_MAX ) {
		for ( i = 0; i < worldData.numsurfaces; i++ ) {
			grid1 = (srfGridMesh_t *) worldData.surfaces[i].data;

			if ( grid1->surfaceType != SF_GRID )
				continue;

			// AND THE LOD GROUP IT IS IN, which is the thing that decides
			// whether R_TryStitchingPatch will even LOOK at a pair.
			//
			// Gate c22 is why. The fixture came out 9x2 and 5x3 - exactly the
			// shapes the model predicted, exactly one vertex apart along the
			// seam - and nothing was stitched. Reading the code says it should
			// have been: R_StitchPatches walks grid1's height edge, finds
			// grid1's k and k+2 in grid2 as adjacent vertices, and inserts.
			// Every premise of that reading is verified except one - that the
			// two grids are in the SAME GROUP - and that one is not visible
			// anywhere in the output.
			//
			// R_TryStitchingPatch compares lodRadius and all three components
			// of lodOrigin with ==, exact float equality, and skips the whole
			// pair on any difference. Both come from ds->lightmapVecs[0..1] of
			// the surface, which for a hand-written map is whatever the tool
			// put there. A fixture that writes them to the wrong place produces
			// exactly what we see: two grids, a real crack, and a count of
			// nought - AND a mutation that gives the two patches their own
			// bounds "passes", because it changes nothing that was working.
			//
			// So the numbers go in the line. A guess about them costs another
			// forty-minute gate; printing them costs nothing.
			Com_Printf( "%s: patch grid %dx%d, lod group at %.1f %.1f %.1f "
				"radius %.1f\n",
				worldData.baseName, grid1->width, grid1->height,
				grid1->lodOrigin[0], grid1->lodOrigin[1], grid1->lodOrigin[2],
				grid1->lodRadius );

			// AND ITS FOUR CORNERS, because after the group the remaining
			// question is whether the two grids touch AT ALL where I think
			// they do. R_StitchPatches compares vertex positions with a
			// tolerance of a tenth of a unit; a seam out by more than that is
			// two patches NEAR each other rather than two sharing an edge, and
			// from the outside that looks exactly like this: right shapes,
			// right group, nought stitched.
			//
			// Four corners settle it, and they cost one line on a fixture map.
			// Behind the same eight-grid limit as the line above, so a retail
			// map prints none of this.
			{
				const srfVert_t *c0 = &grid1->verts[0];
				const srfVert_t *c1 = &grid1->verts[grid1->width - 1];
				const srfVert_t *c2 =
					&grid1->verts[grid1->width * ( grid1->height - 1 )];
				const srfVert_t *c3 =
					&grid1->verts[grid1->width * grid1->height - 1];

				Com_Printf( "%s:   corners %.1f %.1f %.1f | %.1f %.1f %.1f | "
					"%.1f %.1f %.1f | %.1f %.1f %.1f\n", worldData.baseName,
					c0->xyz[0], c0->xyz[1], c0->xyz[2],
					c1->xyz[0], c1->xyz[1], c1->xyz[2],
					c2->xyz[0], c2->xyz[1], c2->xyz[2],
					c3->xyz[0], c3->xyz[1], c3->xyz[2] );
			}
		}
	}

	if ( s_stitchAbandoned ) {
		Com_Printf( S_COLOR_YELLOW "%s: %d patch grid(s), %d..%d wide and "
			"%d..%d high, %d LoD crack(s) stitched over %d pair(s) in one "
			"group, and stitching stopped %d "
			"time(s) at MAX_GRID_SIZE %d, leaving seams open\n",
			worldData.baseName, grids, wMin, wMax, hMin, hMax, numstitches,
			s_stitchPairs, s_stitchAbandoned, MAX_GRID_SIZE );
	} else {
		Com_Printf( "%s: %d patch grid(s), %d..%d wide and %d..%d high, "
			"%d LoD crack(s) stitched over %d pair(s) in one group\n",
			worldData.baseName, grids, wMin, wMax, hMin, hMax, numstitches,
			s_stitchPairs );
	}
}

/*
===============
R_MovePatchSurfacesToHunk
===============
*/
static void R_MovePatchSurfacesToHunk( world_t &worldData ) {
	int i, j, n, k, size;
	srfGridMesh_t *grid, *hunkgrid;

	for ( i = 0; i < worldData.numsurfaces; i++ ) {
		//
		grid = (srfGridMesh_t *) worldData.surfaces[i].data;
		// if this surface is not a grid
		if ( grid->surfaceType != SF_GRID )
			continue;
		//
		n = grid->width * grid->height - 1;
		size = n * sizeof( srfVert_t ) + sizeof( *grid );

		for (j = 0; j < n; j++) {
			for (k = 0; k < 3; k++) {
				grid->verts[j].normal[k] = R_ClampDenorm( grid->verts[j].normal[k] );
			}
		}
		hunkgrid = (struct srfGridMesh_s *)R_Hunk_Alloc( size, h_low );
		memcpy(hunkgrid, grid, size);

		hunkgrid->widthLodError = (float *)R_Hunk_Alloc( grid->width * 4, h_low );
		memcpy( hunkgrid->widthLodError, grid->widthLodError, grid->width * 4 );

		hunkgrid->heightLodError = (float *)R_Hunk_Alloc( grid->height * 4, h_low );
		// hunkgrid, not grid: the line above allocates the copy's array and this
		// one has to fill it. Copying grid onto itself left the copy's height
		// error whatever the hunk happened to hold, and the grid it was read
		// from is freed two lines later - so curved surfaces subdivided by
		// whatever was in that memory, in one direction only.
		memcpy( hunkgrid->heightLodError, grid->heightLodError, grid->height * 4 );

		R_FreeSurfaceGridMesh( grid );

		worldData.surfaces[i].data = (surfaceType_t *) hunkgrid;
	}
}

/*
===============
R_LoadSurfaces
===============
*/
static	void R_LoadSurfaces( const lump_t *surfs, const lump_t *verts, const lump_t *indexLump, world_t &worldData, int index ) {
	dsurface_t	*in;
	msurface_t	*out;
	drawVert_t	*dv;
	int			*indexes;
	int			count;
	int			numFaces, numMeshes, numTriSurfs, numFlares;
	int			i;

	numFaces = 0;
	numMeshes = 0;
	numTriSurfs = 0;
	numFlares = 0;

	in = (dsurface_t *)(fileBase + surfs->fileofs);
	if (surfs->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);
	count = surfs->filelen / sizeof(*in);

	dv = (drawVert_t *)(fileBase + verts->fileofs);
	if (verts->filelen % sizeof(*dv))
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);

	indexes = (int *)(fileBase + indexLump->fileofs);
	if ( indexLump->filelen % sizeof(*indexes))
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);

	// How much there actually is to point at. Every surface record below names
	// a range inside these two lumps, and until now not one of those ranges was
	// compared against the lump it indexes into: firstVert and firstIndex went
	// straight into pointer arithmetic inside the Parse* functions.
	const int totalVerts = verts->filelen / sizeof(*dv);
	const int totalIndexes = indexLump->filelen / sizeof(*indexes);

	out = (struct msurface_s *)R_Hunk_Alloc( count * sizeof(*out), h_low );

	worldData.surfaces = out;
	worldData.numsurfaces = count;

	// Room for one entry per surface, which is more than there will be patches
	// - counting them first would mean walking the lump twice to save a few
	// kilobytes of an allocation that is already being made. What is expensive
	// is the points themselves, and those are allocated one patch at a time.
	worldData.patches = (world_t::patchControl_s *)R_Hunk_Alloc(
		count * sizeof( *worldData.patches ), h_low );
	worldData.numPatches = 0;

	for ( i = 0 ; i < count ; i++, in++, out++ ) {
		const int	surfaceType = LittleLong( in->surfaceType );
		int			firstVert = 0, numVerts = 0;
		int			firstIndex = 0, numIndexes = 0;
		unsigned	fogIndex;

		if ( surfaceType != MST_FLARE ) {
			firstVert = LittleLong( in->firstVert );

			// A patch reads as many verts as its own width x height says, not
			// numVerts, so here we only establish where its range starts and
			// how much is left; ParseMesh checks the rest against that.
			if ( surfaceType == MST_PATCH )
				numVerts = 0;
			else
				numVerts = LittleLong( in->numVerts );

			if ( firstVert < 0 || numVerts < 0 || (int64_t)firstVert + numVerts > totalVerts ) {
				Com_Error( ERR_DROP, "R_LoadSurfaces: surface %i wants verts %i..%i of %i in %s",
					i, firstVert, firstVert + numVerts, totalVerts, worldData.name );
			}

			if ( surfaceType != MST_PATCH ) {
				firstIndex = LittleLong( in->firstIndex );
				numIndexes = LittleLong( in->numIndexes );

				if ( firstIndex < 0 || numIndexes < 0 || (int64_t)firstIndex + numIndexes > totalIndexes ) {
					Com_Error( ERR_DROP, "R_LoadSurfaces: surface %i wants indexes %i..%i of %i in %s",
						i, firstIndex, firstIndex + numIndexes, totalIndexes, worldData.name );
				}

				// A partial triangle is not an error worth dropping a map over,
				// but drawing it would read one or two indexes of the next
				// surface as if they were ours.
				if ( numIndexes % 3 ) {
					CL_RefPrintf( PRINT_WARNING, "WARNING: surface %i has %i indexes, not a multiple of three\n", i, numIndexes );
					numIndexes -= numIndexes % 3;
				}
			}
		}

		// The fog index used to be written by each Parse* function straight
		// from the file, and indexes worldData.fogs everywhere downstream.
		fogIndex = (unsigned)( LittleLong( in->fogNum ) + 1 );
		if ( fogIndex >= (unsigned)worldData.numfogs ) {
			if ( surfaceType != MST_FLARE ) {
				CL_RefPrintf( PRINT_WARNING, "WARNING: surface %i has fog index %u, %i fogs in %s\n",
					i, fogIndex, worldData.numfogs, worldData.name );
			}
			fogIndex = 0;
		}
		out->fogIndex = (int)fogIndex;
		if ( index && !out->fogIndex && tr.world->globalFog != -1 ) {
			out->fogIndex = worldData.globalFog;
		}

		switch ( surfaceType ) {
		case MST_PATCH:
			DF3_BSP_TIME( "of which patches",
				ParseMesh ( in, dv + firstVert, totalVerts - firstVert, out, worldData, index ) );
			// ONLY A GRID HAS GRID BOUNDS (FND-03, AUD-06). ParseMesh points a
			// nodraw patch at a static SF_SKIP marker - one int - and this read
			// meshBounds out of it as if it were a whole srfGridMesh_t: off the
			// end of a global on six retail maps (t1_fatal, vjun1-3, yavin2,
			// ns_hideout). A skipped surface keeps the cullinfo it was born with.
			if ( *out->data == SF_GRID )
			{
				srfGridMesh_t *surface = (srfGridMesh_t *)out->data;

				out->cullinfo.type = CULLINFO_BOX | CULLINFO_SPHERE;
				VectorCopy(surface->meshBounds[0], out->cullinfo.bounds[0]);
				VectorCopy(surface->meshBounds[1], out->cullinfo.bounds[1]);
				VectorCopy(surface->localOrigin, out->cullinfo.localOrigin);
				out->cullinfo.radius = surface->meshRadius;
			}
			numMeshes++;
			break;
		case MST_TRIANGLE_SOUP:
			DF3_BSP_TIME( "of which triangle soups",
				ParseTriSurf( in, dv + firstVert, numVerts, out, indexes + firstIndex, numIndexes, worldData, index ) );
			numTriSurfs++;
			break;
		case MST_PLANAR:
			DF3_BSP_TIME( "of which flat faces",
				ParseFace( in, dv + firstVert, numVerts, out, indexes + firstIndex, numIndexes, worldData, index ) );
			numFaces++;
			break;
		case MST_FLARE:
			DF3_BSP_TIME( "of which flares", ParseFlare( in, out, worldData, index ) );
			numFlares++;
			break;
		default:
			Com_Error( ERR_DROP, "R_LoadSurfaces: surface %i has bad surfaceType %i in %s",
				i, surfaceType, worldData.name );
		}
	}

	if ( r_patchStitching->integer ) {
		DF3_BSP_TIME( "of which stitching", R_StitchAllPatches( worldData ) );
	}

	DF3_BSP_TIME( "of which lod fixup", R_FixSharedVertexLodError(worldData) );

	if ( r_patchStitching->integer ) {
		DF3_BSP_TIME( "of which patch move", R_MovePatchSurfacesToHunk( worldData ) );
	}

	vk_debug("...loaded %d faces, %i meshes, %i trisurfs, %i flares\n", numFaces, numMeshes, numTriSurfs, numFlares );
}

/*
=================
R_LoadSubmodels
=================
*/
static	void R_LoadSubmodels( const lump_t *l, world_t &worldData, int index ) {
	dmodel_t	*in;
	bmodel_t	*out;
	int			i, j, count;

	in = (dmodel_t *)(fileBase + l->fileofs);
	if (l->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);
	count = l->filelen / sizeof(*in);

	worldData.bmodels = out = (bmodel_t *)R_Hunk_Alloc( count * sizeof(*out), h_low );

	for ( i=0 ; i<count ; i++, in++, out++ ) {
		model_t *model;

		model = R_AllocModel();

		assert( model != NULL );			// this should never happen
		if ( model == NULL ) {
			Com_Error(ERR_DROP, "R_LoadSubmodels: R_AllocModel() failed");
		}

		model->type = MOD_BRUSH;
		model->data.bmodel = out;
		if (index)
		{
			Com_sprintf( model->name, sizeof( model->name ), "*%d-%d", index, i );
		}
		else
		{
			Com_sprintf( model->name, sizeof( model->name ), "*%d", i);
		}

		for (j=0 ; j<3 ; j++) {
			out->bounds[0][j] = LittleFloat (in->mins[j]);
			out->bounds[1][j] = LittleFloat (in->maxs[j]);
		}

		CModelCache->InsertModelHandle(model->name, model->index);

		{
			const int first = LittleLong( in->firstSurface );
			const int num = LittleLong( in->numSurfaces );

			if ( first < 0 || num < 0 || (int64_t)first + num > worldData.numsurfaces ) {
				Com_Error( ERR_DROP, "R_LoadSubmodels: model %i wants surfaces %i..%i of %i in %s",
					i, first, first + num, worldData.numsurfaces, worldData.name );
			}
		}
		out->firstSurface = worldData.surfaces + LittleLong( in->firstSurface );
		out->numSurfaces = LittleLong( in->numSurfaces );
	}
}

//==================================================================

/*
=================
R_SetParent
=================
*/
static	void R_SetParent ( mnode_t *node, mnode_t *parent, int depth, int maxDepth )
{
	// A child index pointing back at an ancestor makes this recurse until the
	// stack runs out - or, when a node is its own child, never return at all.
	// Nothing else notices, because a cycle is a perfectly well-formed set of
	// numbers: every index is in range, the tree just has no bottom.
	//
	// Marking visited nodes by their parent pointer does not work here, because
	// the root's parent is legitimately NULL and so an unvisited root and a
	// re-entered root look identical. A depth bound has no such blind spot: no
	// acyclic tree of N nodes is deeper than N.
	if ( depth > maxDepth ) {
		Com_Error( ERR_DROP, "R_SetParent: node tree deeper than %i nodes, it has a cycle", maxDepth );
	}

	node->parent = parent;
	if (node->contents != -1)
		return;
	R_SetParent (node->children[0], node, depth + 1, maxDepth);
	R_SetParent (node->children[1], node, depth + 1, maxDepth);
}

/*
=================
R_LoadNodesAndLeafs
=================
*/
static void R_LoadNodesAndLeafs ( const lump_t *nodeLump, const lump_t *leafLump, world_t &worldData ) {
	int				i, j, p;
	const dnode_t	*in;
	dleaf_t			*inLeaf;
	mnode_t 		*out;
	int				numNodes, numLeafs;

	in = (dnode_t *)(fileBase + nodeLump->fileofs);
	if (nodeLump->filelen % sizeof(dnode_t) ||
		leafLump->filelen % sizeof(dleaf_t) ) {
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);
	}
	numNodes = nodeLump->filelen / sizeof(dnode_t);
	numLeafs = leafLump->filelen / sizeof(dleaf_t);

	out = (struct mnode_s *)R_Hunk_Alloc( (numNodes + numLeafs) * sizeof(*out), h_low);

	worldData.nodes = out;
	worldData.numnodes = numNodes + numLeafs;
	worldData.numDecisionNodes = numNodes;

	// load nodes
	for ( i=0 ; i<numNodes; i++, in++, out++)
	{
		for (j=0 ; j<3 ; j++)
		{
			out->mins[j] = LittleLong (in->mins[j]);
			out->maxs[j] = LittleLong (in->maxs[j]);
		}

		p = LittleLong(in->planeNum);
		if ( (unsigned)p >= (unsigned)worldData.numplanes ) {
			Com_Error( ERR_DROP, "R_LoadNodesAndLeafs: node %i has plane %i of %i in %s",
				i, p, worldData.numplanes, worldData.name );
		}
		out->plane = worldData.planes + p;

		out->contents = CONTENTS_NODE;	// differentiate from leafs

		// A child is either a node index or, when negative, the ones-complement
		// of a leaf index. Both were followed without asking whether they land
		// inside the arrays that were just allocated.
		for (j=0 ; j<2 ; j++)
		{
			p = LittleLong (in->children[j]);
			if (p >= 0) {
				if ( p >= numNodes ) {
					Com_Error( ERR_DROP, "R_LoadNodesAndLeafs: node %i child %i is node %i of %i in %s",
						i, j, p, numNodes, worldData.name );
				}
				out->children[j] = worldData.nodes + p;
			} else {
				const int leaf = -1 - p;

				if ( leaf < 0 || leaf >= numLeafs ) {
					Com_Error( ERR_DROP, "R_LoadNodesAndLeafs: node %i child %i is leaf %i of %i in %s",
						i, j, leaf, numLeafs, worldData.name );
				}
				out->children[j] = worldData.nodes + numNodes + leaf;
			}
		}
	}

	// load leafs
	inLeaf = (dleaf_t *)(fileBase + leafLump->fileofs);
	for ( i=0 ; i<numLeafs ; i++, inLeaf++, out++)
	{
		for (j=0 ; j<3 ; j++)
		{
			out->mins[j] = LittleLong (inLeaf->mins[j]);
			out->maxs[j] = LittleLong (inLeaf->maxs[j]);
		}

		out->cluster = LittleLong(inLeaf->cluster);
		// numClusters is grown from this below and later multiplies clusterBytes
		// to find a PVS row, so a large value here is an offset, not just a
		// count. -1 stays legal: it means "solid leaf".
		if ( out->cluster < -1 || out->cluster > INT_MAX - 64 ) {
			Com_Error( ERR_DROP, "R_LoadNodesAndLeafs: leaf %i has cluster %i in %s",
				i, out->cluster, worldData.name );
		}

		out->area = LittleLong(inLeaf->area);
		if ( out->area < -1 || out->area >= MAX_MAP_AREAS ) {
			Com_Error( ERR_DROP, "R_LoadNodesAndLeafs: leaf %i has area %i in %s",
				i, out->area, worldData.name );
		}

		if ( out->cluster >= worldData.numClusters ) {
			worldData.numClusters = out->cluster + 1;
		}

		{
			const int first = LittleLong(inLeaf->firstLeafSurface);
			const int num = LittleLong(inLeaf->numLeafSurfaces);

			if ( first < 0 || num < 0 || (int64_t)first + num > worldData.nummarksurfaces ) {
				Com_Error( ERR_DROP, "R_LoadNodesAndLeafs: leaf %i wants marksurfaces %i..%i of %i in %s",
					i, first, first + num, worldData.nummarksurfaces, worldData.name );
			}

			out->firstmarksurface = worldData.marksurfaces + first;
			out->nummarksurfaces = num;
		}
	}

	// chain decendants
	R_SetParent (worldData.nodes, NULL, 0, numNodes);
}

//=============================================================================

/*
=================
R_LoadShaders
=================
*/
static	void R_LoadShaders( const lump_t *l, world_t &worldData ) {
	int		i, count;
	dshader_t	*in, *out;

	in = (dshader_t *)(fileBase + l->fileofs);
	if (l->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);
	count = l->filelen / sizeof(*in);
	out = (dshader_t *)R_Hunk_Alloc( count*sizeof(*out), h_low );

	worldData.shaders = out;
	worldData.numShaders = count;

	memcpy( out, in, count*sizeof(*out) );

	for ( i=0 ; i<count ; i++ ) {
		out[i].surfaceFlags = LittleLong( out[i].surfaceFlags );
		out[i].contentFlags = LittleLong( out[i].contentFlags );
	}
}

/*
=================
R_LoadMarksurfaces
=================
*/
static	void R_LoadMarksurfaces ( const lump_t *l, world_t &worldData )
{
	int		i, j, count;
	int		*in;
	msurface_t **out;

	in = (int *)(fileBase + l->fileofs);
	if (l->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);
	count = l->filelen / sizeof(*in);
	out = (struct msurface_s **)R_Hunk_Alloc( count*sizeof(*out), h_low);

	worldData.marksurfaces = out;
	worldData.nummarksurfaces = count;

	for ( i=0 ; i<count ; i++)
	{
		// Straight out of the file and straight into a pointer, with nothing in
		// between. Quake3e special-cases 0xFFFFFFFF for one broken map; the
		// range check covers that case and every other one.
		j = LittleLong(in[i]);
		if ( (unsigned)j >= (unsigned)worldData.numsurfaces ) {
			Com_Error( ERR_DROP, "R_LoadMarksurfaces: surface %i of %i out of range in %s",
				j, worldData.numsurfaces, worldData.name );
		}
		out[i] = worldData.surfaces + j;
	}
}

/*
=================
R_LoadPlanes
=================
*/
static	void R_LoadPlanes( const lump_t *l, world_t &worldData ) {
	int				i, j;
	cplane_t		*out;
	const dplane_t 	*in;
	int				count;
	int				bits;

	in = (dplane_t *)(fileBase + l->fileofs);
	if (l->filelen % sizeof(*in))
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);
	count = l->filelen / sizeof(*in);
	out = (struct cplane_s *)R_Hunk_Alloc( count*2*sizeof(*out), h_low);

	worldData.planes = out;
	worldData.numplanes = count;

	for ( i=0 ; i<count ; i++, in++, out++) {
		bits = 0;
		for (j=0 ; j<3 ; j++) {
			out->normal[j] = LittleFloat (in->normal[j]);
			if (out->normal[j] < 0) {
				bits |= 1<<j;
			}
		}

		out->dist = LittleFloat (in->dist);
		out->type = PlaneTypeForNormal( out->normal );
		out->signbits = bits;
	}
}

/*
=================
R_LoadFogs

=================
*/
static	void R_LoadFogs( const lump_t *l, const lump_t *brushesLump, lump_t *sidesLump, world_t &worldData, int index ) {
	int			i, n;
	fog_t		*out;
	const dfog_t		*fogs;
	const dbrush_t 		*brushes, *brush;
	const dbrushside_t	*sides;
	int			count, brushesCount, sidesCount;
	int			sideNum;
	int			planeNum;
	shader_t	*shader;
	float		d;
	int			firstSide=0;
	int			lightmaps[MAXLIGHTMAPS] = { LIGHTMAP_NONE } ;

	fogs = (dfog_t *)(fileBase + l->fileofs);
	if (l->filelen % sizeof(*fogs)) {
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);
	}
	count = l->filelen / sizeof(*fogs);

	// create fog strucutres for them
	//
	// One more than numfogs: the slot at [numfogs] is the nightvision slot, and
	// it is not counted because nothing may wander into it by walking the list.
	// The light amplification goggles fill it on demand, and the code just below
	// - which multiplayer inherited without the extra slot - writes a whole
	// fog_t into it every time a sub-BSP with a global fog is loaded.
	worldData.numfogs = count + 1;
	worldData.fogs = (fog_t *)R_Hunk_Alloc( (worldData.numfogs + 1)*sizeof(*out), h_low);
	worldData.globalFog = -1;
	out = worldData.fogs + 1;

	// Copy the global fog from the main world into the bsp instance
	if(index)
	{
		if(tr.world && (tr.world->globalFog != -1))
		{
			// Use the nightvision fog slot
			worldData.fogs[worldData.numfogs] = tr.world->fogs[tr.world->globalFog];
			worldData.globalFog = worldData.numfogs;
			worldData.numfogs++;
		}
	}

	if ( !count ) {
		return;
	}

	brushes = (dbrush_t *)(fileBase + brushesLump->fileofs);
	if (brushesLump->filelen % sizeof(*brushes)) {
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);
	}
	brushesCount = brushesLump->filelen / sizeof(*brushes);

	sides = (dbrushside_t *)(fileBase + sidesLump->fileofs);
	if (sidesLump->filelen % sizeof(*sides)) {
		Com_Error (ERR_DROP, "LoadMap: funny lump size in %s",worldData.name);
	}
	sidesCount = sidesLump->filelen / sizeof(*sides);

	// Below, firstSide is checked against sidesCount - 6. With fewer than six
	// sides in the file that subtraction is negative, and the unsigned compare
	// it is written as then passes for every value - the check that looks like
	// the bounds check is the reason there is none.
	if ( sidesCount < 6 ) {
		Com_Error( ERR_DROP, "R_LoadFogs: %i brush sides in %s, a fog brush needs six",
			sidesCount, worldData.name );
	}

	for ( i=0 ; i<count ; i++, fogs++) {
		out->originalBrushNumber = LittleLong( fogs->brushNum );

		if (out->originalBrushNumber == -1)
		{
			out->bounds[0][0] = out->bounds[0][1] = out->bounds[0][2] = MIN_WORLD_COORD;
			out->bounds[1][0] = out->bounds[1][1] = out->bounds[1][2] = MAX_WORLD_COORD;
			firstSide = -1;
			worldData.globalFog = i+1;
		}
		else
		{
			if ( (unsigned)out->originalBrushNumber >= (unsigned)brushesCount ) {
				Com_Error( ERR_DROP, "fog brushNumber out of range" );
			}
			brush = brushes + out->originalBrushNumber;

			firstSide = LittleLong( brush->firstSide );

				if ( (unsigned)firstSide > (unsigned)(sidesCount - 6) ) {
				Com_Error( ERR_DROP, "fog brush sideNumber out of range" );
			}

			// brushes are always sorted with the axial sides first, so the six
			// bounds come off six consecutive sides: even ones negated, odd
			// ones not. Written out six times before, and the plane index -
			// which is what actually indexes an array - was not checked in any
			// of the six.
			for ( n = 0; n < 6; n++ ) {
				sideNum = firstSide + n;
				planeNum = LittleLong( sides[ sideNum ].planeNum );

				if ( (unsigned)planeNum >= (unsigned)worldData.numplanes ) {
					Com_Error( ERR_DROP, "R_LoadFogs: fog brush side %i has plane %i of %i in %s",
						sideNum, planeNum, worldData.numplanes, worldData.name );
				}

				d = worldData.planes[ planeNum ].dist;
				out->bounds[n & 1][n >> 1] = ( n & 1 ) ? d : -d;
			}
		}

		// get information from the shader for fog parameters
		shader = R_FindShader( fogs->shader, lightmaps, stylesDefault, qtrue );



		if (r_mapGreyScale->value > 0) {
			float luminance;
			luminance = LUMA(out->parms.color[0], out->parms.color[1], out->parms.color[2]);
			out->parms.color[0] = LERP(out->parms.color[0], luminance, r_mapGreyScale->value);
			out->parms.color[1] = LERP(out->parms.color[1], luminance, r_mapGreyScale->value);
			out->parms.color[2] = LERP(out->parms.color[2], luminance, r_mapGreyScale->value);
		}

		out->parms = shader->fogParms;
		

		out->colorInt = ColorBytes4 (	out->parms.color[0] * tr.identityLight,
										out->parms.color[1] * tr.identityLight,
										out->parms.color[2] * tr.identityLight, 1.0 );

		for (n = 0; n < 4; n++)
			out->color[n] = ((out->colorInt >> (n * 8)) & 255) / 255.0f;

		d = out->parms.depthForOpaque < 1 ? 1 : out->parms.depthForOpaque;
		out->tcScale = 1.0f / ( d * 8 );

		// set the gradient vector
		sideNum = LittleLong( fogs->visibleSide );

		if ( sideNum == -1 ) {
			// GLOBAL FOG HAS NO SURFACE, and saying it has one is what made the
			// plane a zero vector that everything downstream then divided by.
			//
			// The line here used to be "out->hasSurface = qtrue" with rww's
			// comment that global fog needs it too. out->surface is left at
			// zero in this branch, so both readers of the flag were handed a
			// plane of (0,0,0,0): the shader computes
			// -(w + dot(o,-n)) / dot(V,-n), which is 0/0, and the CPU path
			// builds a depth vector out of it.
			//
			// Both of them already have the branch this wants. RB_CalcFogTexCoords
			// answers eyeT = 1 - "non-surface fog always has eye inside" - and
			// common/fog.glsl reads fog.hasPlane == 0 as "inside, always". Those
			// two branches have been unreachable since the flag was forced true.
			//
			// Measured rather than assumed, because this looks like a behaviour
			// change and is not: with the zero plane the CPU path produced
			// fogDepthVector = (0,0,0,0), so t = 0 at every vertex, eyeOutside
			// false, and the "t < 0" test picked 31/32 - fully fogged. Through
			// the honest branch the vector is (0,0,0,1), t = 1 at every vertex,
			// eyeT = 1, eyeOutside false, and the same test picks the same
			// 31/32. Same texture coordinate, by two different routes, and only
			// one of them survives somebody reading it. FOG-01.
			out->hasSurface = qfalse;
		} else {
			out->hasSurface = qtrue;
			planeNum = LittleLong( sides[ firstSide + sideNum ].planeNum );
			VectorSubtract( vec3_origin, worldData.planes[ planeNum ].normal, out->surface );
			out->surface[3] = -worldData.planes[ planeNum ].dist;
		}

		out++;
	}

}

/*
================
R_LoadLightGrid

================
*/
static void R_LoadLightGrid( const lump_t *l, world_t &worldData ) {
	int		i, j;
	vec3_t	maxs;
	world_t	*w;
	float	*wMins, *wMaxs;

	w = &worldData;

	w->lightGridInverseSize[0] = 1.0 / w->lightGridSize[0];
	w->lightGridInverseSize[1] = 1.0 / w->lightGridSize[1];
	w->lightGridInverseSize[2] = 1.0 / w->lightGridSize[2];

	wMins = w->bmodels[0].bounds[0];
	wMaxs = w->bmodels[0].bounds[1];

	for ( i = 0 ; i < 3 ; i++ ) {
		w->lightGridOrigin[i] = w->lightGridSize[i] * ceil( wMins[i] / w->lightGridSize[i] );
		maxs[i] = w->lightGridSize[i] * floor( wMaxs[i] / w->lightGridSize[i] );
		w->lightGridBounds[i] = (maxs[i] - w->lightGridOrigin[i])/w->lightGridSize[i] + 1;
	}

	int numGridDataElements = l->filelen / sizeof(*w->lightGridData);
	w->numGridDataElements = numGridDataElements;

	w->lightGridData = (mgrid_t *)R_Hunk_Alloc( l->filelen, h_low );
	memcpy( w->lightGridData, (void *)(fileBase + l->fileofs), l->filelen );

	// deal with overbright bits
	//
	// AND THE GRID IS COUNTED TOO, which had never been done. Every measurement
	// of this map's light so far has been of the LIGHTMAP - the thing that
	// lights walls. The grid is the thing that lights MODELS, it is eight bits
	// per channel like the lightmap, it goes through the same overbright shift,
	// and its byte path still normalises anything that overflows (PBR-35). If
	// the bake ran out of room here, every character in the level is lit by
	// what was left.
	//
	// Counted before the shift, on the file's own bytes, for the reason written
	// over lm_bake_ceiling: after the shift the number would be about this
	// pipeline, and the question is about q3map2.
	//
	// Ambient and directed separately because they fail differently: ambient on
	// the ceiling means a place with no shadow left in it, directed on the
	// ceiling means a direction with no strength left to vary.
	{
		int gridSamples = 0, ambCeiling = 0, dirCeiling = 0;

		for ( i = 0 ; i < numGridDataElements ; i++ )
		{
			for ( j = 0; j < MAXLIGHTMAPS; j++ )
			{
				const byte *amb = w->lightGridData[i].ambientLight[j];
				const byte *dir = w->lightGridData[i].directLight[j];

				gridSamples++;
				if ( amb[0] == 255 || amb[1] == 255 || amb[2] == 255 )
					ambCeiling++;
				if ( dir[0] == 255 || dir[1] == 255 || dir[2] == 255 )
					dirCeiling++;
			}
		}

		if ( gridSamples > 0 ) {
			CL_RefPrintf( PRINT_ALL, "lightgrid bake: %i sample(s), %.1f%% ambient "
				"on 255, %.1f%% directed on 255\n",
				gridSamples,
				100.0 * ambCeiling / gridSamples,
				100.0 * dirCeiling / gridSamples );
		}
	}

	// AND WHAT THE SHIFT ITSELF COSTS THE GRID, SAID OUT LOUD.
	//
	// The line above is about the BAKE - what q3map2 could not fit into eight
	// bits. This is about what happens to those bytes here: the same
	// overbright multiply the lightmap gets, in the byte domain, on the numbers
	// that light every character in the level. Nothing has ever reported it.
	//
	// AS A DELTA, AND THAT IS THE WHOLE OF THE ARITHMETIC WORTH READING.
	// R_ColorShiftLightingBytes counts into file-scope totals that four
	// different callers feed, and R_LoadSurfaces has already run by the time
	// this does - so the raw totals here are this map's vertex colours plus
	// this map's grid, and on the next map they would be the previous map's as
	// well. Taking the difference across these two loops is what makes the
	// number the grid's own.
	//
	// Ambient and directed apart, because they fail differently: ambient on
	// the ceiling is a place with no shadow left in it, directed on the ceiling
	// is a direction with no strength left to vary.
	{
		int	amb0 = lm_byte_texels, ambOver0 = lm_byte_over;
		int	ambCells, ambOver, dirCells, dirOver;

		for ( i = 0 ; i < numGridDataElements ; i++ )
		{
			for(j=0;j<MAXLIGHTMAPS;j++)
			{
				R_ColorShiftLightingBytes(w->lightGridData[i].ambientLight[j], w->lightGridData[i].ambientLight[j], qfalse);
			}
		}

		ambCells = lm_byte_texels - amb0;
		ambOver = lm_byte_over - ambOver0;

		for ( i = 0 ; i < numGridDataElements ; i++ )
		{
			for(j=0;j<MAXLIGHTMAPS;j++)
			{
				R_ColorShiftLightingBytes(w->lightGridData[i].directLight[j], w->lightGridData[i].directLight[j], qfalse);
			}
		}

		dirCells = lm_byte_texels - amb0 - ambCells;
		dirOver = lm_byte_over - ambOver0 - ambOver;

		if ( ambCells > 0 ) {
			CL_RefPrintf( PRINT_ALL, "lightgrid shift: %i ambient cell(s), %.1f%% did not "
				"fit the overbright shift and were scaled down\n",
				ambCells, 100.0 * ambOver / ambCells );
		}
		if ( dirCells > 0 ) {
			CL_RefPrintf( PRINT_ALL, "lightgrid shift: %i directed cell(s), %.1f%% did not "
				"fit the overbright shift and were scaled down\n",
				dirCells, 100.0 * dirOver / dirCells );
		}
	}
}

/*
================
R_CreateLightGridImage

The map's light grid, uploaded as a 3D texture so that a fragment can ask what
the light is at a world position instead of only an entity being able to.

The grid is already the right shape for this: q3map2 samples it on a regular
lattice, lightGridBounds gives the dimensions, and lightGridArray indexes it as
x + y * w + z * w * h - the same order a 3D image expects. So the whole cost is
resolving the indirection and packing bytes.

WHY A TEXTURE AND NOT A BUFFER: the fog march reads it at points that fall
between cells, and the hardware sampler interpolates in three dimensions for
nothing. A buffer would mean either eight loads and a lerp per step, or point
sampling - and a point-sampled volume looks like a stack of cards.

Ambient and direct are merged rather than kept apart, and that is somebody
else's measurement rather than our guess: SomaZ tried using the grid's
directionality with a phase function and wrote down the result - "it looked bad.
Created like visable noodles in the air." Fog is lit from every direction by
definition; the direction of the brightest source is not what a participating
medium responds to.

Light styles are baked as they stand at load. JKA drives them at runtime -
flickering lamps, consoles, a strobe in a hangar - so fog under a styled light
will not flicker with it. Making it flicker means re-uploading the volume every
time a style moves, which is a lot of bytes per frame to animate something fog
barely shows. Named here rather than hidden: if a map makes it matter, the fix
is a pass that touches only the cells whose style changed.
================
*/
static void R_BuildLightGridImageInternal( world_t &worldData, qboolean reuseExisting )
{
	world_t	*w = &worldData;
	byte	*pic;
	int		gw, gh, gd, n, j, c;
	size_t	bytes;

	if ( !reuseExisting ) {
		tr.lightGridImage = NULL;
	}
	VectorClear( tr.lightGridImageOrigin );
	VectorClear( tr.lightGridImageScale );

	const qboolean useHdrGrid = ( w->lightGridDataHdr && w->lightGridArray32 ) ? qtrue : qfalse;
	if ( ( !useHdrGrid && ( !w->lightGridData || !w->lightGridArray ) ) || !w->numGridArrayElements ) {
		return;
	}

	gw = w->lightGridBounds[0];
	gh = w->lightGridBounds[1];
	gd = w->lightGridBounds[2];

	if ( gw < 1 || gh < 1 || gd < 1 ) {
		return;
	}

	// The two ways of counting the same lattice have to agree before anything
	// indexes it. R_LoadLightGridArray already refuses a lump whose length
	// disagrees; this is the second lock on the same door, and it is here
	// because THIS function is the one that would read past the end.
	if ( (size_t)gw * gh * gd != (size_t)w->numGridArrayElements ) {
		CL_RefPrintf( PRINT_WARNING, "light grid is %ix%ix%i but the array has %i cell(s); no light volume on this map\n",
			gw, gh, gd, w->numGridArrayElements );
		return;
	}

	bytes = (size_t)gw * gh * gd * 4;
	pic = (byte *)R_Z_Malloc( (int)bytes, TAG_BSP, qfalse );

	for ( n = 0; n < w->numGridArrayElements; n++ ) {
		byte			*out = pic + (size_t)n * 4;
		float			rgb[3] = { 0.0f, 0.0f, 0.0f };

		out[3] = 255;

		if ( useHdrGrid ) {
			const uint32_t palIdx = w->lightGridArray32[n];
			if ( palIdx >= (uint32_t)w->numGridDataElements ) {
				out[0] = out[1] = out[2] = 0;
				continue;
			}
			const df3::dfl_runtime::HdrGridCell &cell = w->lightGridDataHdr[palIdx];
			if ( cell.styles[0] == LS_NONE ) {
				out[0] = out[1] = out[2] = 0;
				continue;
			}
			for ( j = 0; j < MAXLIGHTMAPS; j++ ) {
				const byte style = cell.styles[j];
				if ( style == LS_NONE ) {
					break;
				}
				for ( c = 0; c < 3; c++ ) {
					const float scale = (float)styleColors[style][c];
					rgb[c] += scale * Q_max( cell.ambientLight[j][c], cell.directLight[j][c] );
				}
			}
		} else {
			const mgrid_t	*data = w->lightGridData + w->lightGridArray[n];

			// A cell inside solid geometry. The entity path calls these "samples in
			// walls" and skips them; here they become black, which is the same
			// answer - fog inside a wall is not looked at, and a bright cell there
			// would bleed into its neighbours through the filter.
			if ( data->styles[0] == LS_NONE ) {
				out[0] = out[1] = out[2] = 0;
				continue;
			}

			for ( j = 0; j < MAXLIGHTMAPS; j++ ) {
				const byte style = data->styles[j];

				if ( style == LS_NONE ) {
					break;
				}

				for ( c = 0; c < 3; c++ ) {
					const float scale = styleColors[style][c] / 255.0f;

					// The larger of the two rather than their sum. Ambient plus
					// direct is what a SURFACE receives; a point in the air is not
					// a surface, and adding them doubles the light in every lit
					// cell of every map.
					rgb[c] += scale * (float)Q_max( data->ambientLight[j][c],
						data->directLight[j][c] );
				}
			}
		}

		for ( c = 0; c < 3; c++ ) {
			out[c] = (byte)Com_Clamp( 0.0f, 255.0f, rgb[c] );
		}
	}

	if ( reuseExisting && tr.lightGridImage != NULL ) {
		R_UpdateImage3DInPlace( tr.lightGridImage, pic, gw, gh, gd );
	} else {
		tr.lightGridImage = R_CreateImage3D( "*lightgrid", pic, gw, gh, gd );
	}

	R_Z_Free( pic );

	// Texel centres, not texel corners. The value in cell zero belongs at the
	// world position of cell zero, and a sampler addresses that half a texel
	// in - so the transform carries the half-texel offset and the shader does
	// no arithmetic of its own.
	for ( j = 0; j < 3; j++ ) {
		tr.lightGridImageOrigin[j] = w->lightGridOrigin[j] - w->lightGridSize[j] * 0.5f;
		tr.lightGridImageScale[j] = 1.0f / ( w->lightGridSize[j] * (float)w->lightGridBounds[j] );
	}

	CL_RefPrintf( PRINT_DEVELOPER, "light grid volume: %ix%ix%i cell(s), %i KiB\n",
		gw, gh, gd, (int)( bytes / 1024 ) );
}

void R_CreateLightGridImage( world_t &worldData )
{
	R_BuildLightGridImageInternal( worldData, qfalse );
}

void R_UpdateLightGridImage( world_t &worldData )
{
	R_BuildLightGridImageInternal( worldData, qtrue );
}

/*
================
R_LoadLightGridArray

================
*/
static void R_LoadLightGridArray( const lump_t *l, world_t &worldData ) {
	world_t	*w;
#ifdef Q3_BIG_ENDIAN
	int		i;
#endif

	w = &worldData;

	w->numGridArrayElements = w->lightGridBounds[0] * w->lightGridBounds[1] * w->lightGridBounds[2];

	if ( (unsigned)l->filelen != w->numGridArrayElements * sizeof(*w->lightGridArray) ) {
		// Loud, and in a release build. What this branch does is throw the map's
		// light grid away - every model in it is then lit by the fall-back in
		// R_SetupEntityLighting instead of by the map - and it used to say so
		// only through vk_debug, which is compiled out. A map whose lighting is
		// quietly not the lighting it was built with is worth a line.
		//
		// The bench ran in exactly this state for months: its generated map
		// shipped both grid lumps empty, so the size check failed every time and
		// the grid path was never executed at all.
		CL_RefPrintf( PRINT_WARNING,
			"WARNING: light grid array is %d bytes, expected %u for %d x %d x %d cells;"
			" the grid is being discarded and models will not be lit by the map\n",
			l->filelen, (unsigned)( w->numGridArrayElements * sizeof( *w->lightGridArray ) ),
			w->lightGridBounds[0], w->lightGridBounds[1], w->lightGridBounds[2] );
		w->lightGridData = NULL;
		return;
	}

	w->lightGridArray = (unsigned short *)R_Hunk_Alloc( l->filelen, h_low );
	memcpy( w->lightGridArray, (void *)(fileBase + l->fileofs), l->filelen );

	// Each entry names a cell in lightGridData, and it is read not at load time
	// but every time anything is lit - so an out-of-range entry is a read past
	// the end of the grid on every frame that touches that cell, which is the
	// hardest kind of this defect to ever catch in the act.
	{
		const int numGridDataElements = w->lightGridData ? w->numGridDataElements : 0;
		int n;

		for ( n = 0 ; n < w->numGridArrayElements ; n++ ) {
			if ( w->lightGridArray[n] >= numGridDataElements ) {
				Com_Error( ERR_DROP, "R_LoadLightGridArray: cell %i names grid entry %u of %i in %s",
					n, (unsigned)w->lightGridArray[n], numGridDataElements, worldData.name );
			}
		}
	}
#ifdef Q3_BIG_ENDIAN
	for ( i = 0 ; i < w->numGridArrayElements ; i++ ) {
		w->lightGridArray[i] = LittleShort(w->lightGridArray[i]);
	}
#endif
}

/*
================
R_LoadEntities
================
*/
static void R_LoadEntities( const lump_t *l, world_t &worldData ) {
	const char *p, *token, *s;
	char keyname[MAX_TOKEN_CHARS];
	char value[MAX_TOKEN_CHARS];
	world_t	*w;
	float ambient = 1;

	w = &worldData;
	w->lightGridSize[0] = 64;
	w->lightGridSize[1] = 64;
	w->lightGridSize[2] = 128;

	VectorSet(tr.sunAmbient, 1, 1, 1);
	tr.distanceCull = 6000;//DEFAULT_DISTANCE_CULL;

	p = (char *)(fileBase + l->fileofs);

	// store for reference by the cgame
	//
	// strcpy, from a lump, into an allocation exactly as long as that lump.
	// The entity lump is a C string only by convention: nothing in the format
	// obliges it to carry a terminator, and without one strcpy runs off the end
	// of the lump looking for a zero and writes everything it finds past the end
	// of this block. Both sides of the same missing byte. Copy the length we
	// were given and terminate it ourselves.
	w->entityString = (char *)R_Hunk_Alloc( l->filelen + 1, h_low );
	memcpy( w->entityString, p, l->filelen );
	w->entityString[l->filelen] = '\0';
	w->entityParsePoint = w->entityString;

	COM_BeginParseSession ("R_LoadEntities");

	token = COM_ParseExt( &p, qtrue );
	if (!*token || *token != '{') {
		COM_EndParseSession();
		return;
	}

	// only parse the world spawn
	while ( 1 ) {
		// parse key
		token = COM_ParseExt( &p, qtrue );

		if ( !*token || *token == '}' ) {
			break;
		}
		Q_strncpyz(keyname, token, sizeof(keyname));

		// parse value
		token = COM_ParseExt( &p, qtrue );

		if ( !*token || *token == '}' ) {
			break;
		}
		Q_strncpyz(value, token, sizeof(value));

		// check for remapping of shaders for vertex lighting
		s = "vertexremapshader";
		if (!Q_strncmp(keyname, s, strlen(s)) ) {
			char *vs = strchr(value, ';');
			if (!vs) {
				CL_RefPrintf( PRINT_WARNING, "WARNING: no semi colon in vertexshaderremap '%s'\n", value );
				break;
			}
			*vs++ = 0;
			if (r_vertexLight->integer) {
				R_RemapShader(value, s, "0");
			}
			continue;
		}
		// check for remapping of shaders
		s = "remapshader";
		if (!Q_strncmp(keyname, s, strlen(s)) ) {
			char *vs = strchr(value, ';');
			if (!vs) {
				CL_RefPrintf( PRINT_WARNING, "WARNING: no semi colon in shaderremap '%s'\n", value );
				break;
			}
			*vs++ = 0;
			R_RemapShader(value, s, "0");
			continue;
		}
 		if (!Q_stricmp(keyname, "distanceCull")) {
			sscanf(value, "%f", &tr.distanceCull );
			if (r_distanceCull && r_distanceCull->value)
				tr.distanceCull = r_distanceCull->value;
			continue;
		}
		// check for a different grid size
		if (!Q_stricmp(keyname, "gridsize")) {
			sscanf(value, "%f %f %f", &w->lightGridSize[0], &w->lightGridSize[1], &w->lightGridSize[2] );
			continue;
		}
	// find the optional world ambient for arioche
		if (!Q_stricmp(keyname, "_color")) {
			sscanf(value, "%f %f %f", &tr.sunAmbient[0], &tr.sunAmbient[1], &tr.sunAmbient[2] );
			continue;
		}
		if (!Q_stricmp(keyname, "ambient")) {
			sscanf(value, "%f", &ambient);
			continue;
		}
	}
	//both default to 1 so no harm if not present.
	VectorScale( tr.sunAmbient, ambient, tr.sunAmbient);

	// One of five slots, kept for the rest of the run, on every map load. Safe
	// to give back now that the stack has a floor to fall to.
	COM_EndParseSession();
}

/*
=================
R_GetEntityToken
=================
*/
qboolean R_GetEntityToken( char *buffer, int size ) {
	char	*s;
	world_t *worldData = &s_worldData;

	if (size == -1)
	{ //force reset
		worldData->entityParsePoint = worldData->entityString;
		return qtrue;
	}

	s = COM_Parse( (const char **)&worldData->entityParsePoint );
	Q_strncpyz( buffer, s, size );
	if ( !worldData->entityParsePoint && !s[0] ) {
		worldData->entityParsePoint = worldData->entityString;
		return qfalse;
	} else {
		return qtrue;
	}
}

#ifdef VK_CUBEMAP

#ifndef MAX_SPAWN_VARS
#define MAX_SPAWN_VARS 64
#endif

// derived from G_ParseSpawnVars() in g_spawn.c
static qboolean R_ParseSpawnVars( char *spawnVarChars, int maxSpawnVarChars, int *numSpawnVars, char *spawnVars[MAX_SPAWN_VARS][2] )
{
	char    keyname[MAX_TOKEN_CHARS];
	char	com_token[MAX_TOKEN_CHARS];
	int		numSpawnVarChars = 0;

	*numSpawnVars = 0;

	// parse the opening brace
	if ( !R_GetEntityToken( com_token, sizeof( com_token ) ) ) {
		// end of spawn string
		return qfalse;
	}
	if ( com_token[0] != '{' ) {
		CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: found %s when expecting {\n",com_token );
		return qfalse;
	}

	// go through all the key / value pairs
	while ( 1 ) {  
		int keyLength, tokenLength;

		// parse key
		if ( !R_GetEntityToken( keyname, sizeof( keyname ) ) ) {
			CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: EOF without closing brace\n" );
			return qfalse;
		}

		if ( keyname[0] == '}' ) {
			break;
		}

		// parse value  
		if ( !R_GetEntityToken( com_token, sizeof( com_token ) ) ) {
			CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: EOF without closing brace\n" );
			return qfalse;
		}

		if ( com_token[0] == '}' ) {
			CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: closing brace without data\n" );
			return qfalse;
		}

		if ( *numSpawnVars == MAX_SPAWN_VARS ) {
			CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: MAX_SPAWN_VARS\n" );
			return qfalse;
		}

		keyLength = strlen(keyname) + 1;
		tokenLength = strlen(com_token) + 1;

		if ( numSpawnVarChars + keyLength + tokenLength > maxSpawnVarChars )
		{
			CL_RefPrintf( PRINT_ALL, "R_ParseSpawnVars: MAX_SPAWN_VAR_CHARS\n" );
			return qfalse;
		}

		strcpy( spawnVarChars + numSpawnVarChars, keyname );
		spawnVars[ *numSpawnVars ][0] = spawnVarChars + numSpawnVarChars;
		numSpawnVarChars += keyLength;

		strcpy( spawnVarChars + numSpawnVarChars, com_token );
		spawnVars[ *numSpawnVars ][1] = spawnVarChars + numSpawnVarChars;
		numSpawnVarChars += tokenLength;

		(*numSpawnVars)++;
	}

	return qtrue;
}

static void R_LoadEnvironmentJson( const char *baseName )
{
	char filename[MAX_QPATH];

	union {
		char *c;
		void *v;
	} buffer;
	char *bufferEnd;

	const char *environmentArrayJson;
	int filelen, i;

	Com_sprintf( filename, sizeof(filename), "cubemaps/%s/env.json", baseName );

	filelen = FS_ReadFile( filename, &buffer.v );
	if ( !buffer.c )
		return;
	bufferEnd = buffer.c + filelen;

	CL_RefPrintf( PRINT_ALL, "Loaded Enviroment JSON: %s\n", filename );

	if ( JSON_ValueGetType( buffer.c, bufferEnd ) != JSONTYPE_OBJECT )
	{
		CL_RefPrintf( PRINT_ALL, "Bad %s: does not start with a object\n", filename );
		FS_FreeFile( buffer.v );
		return;
	}

	//-----------------------------CUBEMAPS------------------------------------
	environmentArrayJson = JSON_ObjectGetNamedValue( buffer.c, bufferEnd, "Cubemaps" );
	if ( !environmentArrayJson )
	{
		CL_RefPrintf( PRINT_ALL, "Bad %s: no Cubemaps\n", filename );
		FS_FreeFile( buffer.v );
		return;
	}

	if ( JSON_ValueGetType( environmentArrayJson, bufferEnd ) != JSONTYPE_ARRAY )
	{
		CL_RefPrintf( PRINT_ALL, "Bad %s: Cubemaps not an array\n", filename );
		FS_FreeFile( buffer.v );
		return;
	}

	tr.numCubemaps = JSON_ArrayGetIndex( environmentArrayJson, bufferEnd, NULL, 0 );

	// The sort key holds MAX_CUBEMAPS of them and no more - see the note beside
	// the definition. Refusing the extras loudly is the whole fix: silently they
	// wrapped to index 0 and lit their surfaces from another room. IBL-03.
	if ( tr.numCubemaps > MAX_CUBEMAPS )
	{
		CL_RefPrintf( PRINT_WARNING, "%s: %d cubemaps, only %d fit the sort key - the rest are ignored\n",
			filename, tr.numCubemaps, MAX_CUBEMAPS );
		tr.numCubemaps = MAX_CUBEMAPS;
	}

	tr.cubemaps = (cubemap_t *)R_Hunk_Alloc( tr.numCubemaps * sizeof(*tr.cubemaps), h_low );

	for ( i = 0; i < tr.numCubemaps; i++ )
	{
		cubemap_t *cubemap = &tr.cubemaps[i];
		const char *cubemapJson, *keyValueJson, *indexes[3];
		int j;

		cubemapJson = JSON_ArrayGetValue( environmentArrayJson, bufferEnd, i );

		keyValueJson = JSON_ObjectGetNamedValue( cubemapJson, bufferEnd, "Name" );
		if ( !JSON_ValueGetString( keyValueJson, bufferEnd, cubemap->name, MAX_QPATH ) )
			cubemap->name[0] = '\0';

		keyValueJson = JSON_ObjectGetNamedValue( cubemapJson, bufferEnd, "Position" );
		JSON_ArrayGetIndex( keyValueJson, bufferEnd, indexes, 3 );
		for ( j = 0; j < 3; j++ )
			cubemap->origin[j] = JSON_ValueGetFloat( indexes[j], bufferEnd );

		cubemap->parallaxRadius = 1000.0f;
		keyValueJson = JSON_ObjectGetNamedValue( cubemapJson, bufferEnd, "Radius" );
		if (keyValueJson)
			cubemap->parallaxRadius = JSON_ValueGetFloat( keyValueJson, bufferEnd );
	}

	FS_FreeFile(buffer.v);
}

static void R_LoadCubemapEntities( const char *cubemapEntityName )
{
	char spawnVarChars[2048];
	int numSpawnVars;
	char *spawnVars[MAX_SPAWN_VARS][2];
	int numCubemaps = 0;

	// count cubemaps
	numCubemaps = 0;
	while( R_ParseSpawnVars( spawnVarChars, sizeof(spawnVarChars), &numSpawnVars, spawnVars ) )
	{
		int i;

		for ( i = 0; i < numSpawnVars; i++ )
		{
			if (!Q_stricmp(spawnVars[i][0], "classname") && !Q_stricmp(spawnVars[i][1], cubemapEntityName))
				numCubemaps++;
		}
	}

	if ( !numCubemaps )
		return;

	// Same cap, same reason - IBL-03. The entity path is the one that can
	// actually reach it: a mapper places these by hand.
	if ( numCubemaps > MAX_CUBEMAPS )
	{
		CL_RefPrintf( PRINT_WARNING, "%s: %d cubemap entities, only %d fit the sort key - the rest are ignored\n",
			cubemapEntityName, numCubemaps, MAX_CUBEMAPS );
		numCubemaps = MAX_CUBEMAPS;
	}

	tr.numCubemaps = numCubemaps;
	tr.cubemaps = (cubemap_t *)R_Hunk_Alloc( tr.numCubemaps * sizeof(*tr.cubemaps), h_low );

	numCubemaps = 0;
	while( R_ParseSpawnVars( spawnVarChars, sizeof(spawnVarChars), &numSpawnVars, spawnVars ) )
	{
		int i;
		char name[MAX_QPATH];
		qboolean isCubemap = qfalse;
		qboolean originSet = qfalse;
		vec3_t origin;
		float parallaxRadius = 1000.0f;

		name[0] = '\0';
		for ( i = 0; i < numSpawnVars; i++ )
		{
			if ( !Q_stricmp( spawnVars[i][0], "classname" ) && !Q_stricmp( spawnVars[i][1], cubemapEntityName ) )
				isCubemap = qtrue;

			if ( !Q_stricmp( spawnVars[i][0], "name" ) )
				Q_strncpyz( name, spawnVars[i][1], MAX_QPATH );

			if ( !Q_stricmp( spawnVars[i][0], "origin" ) )
			{
				sscanf( spawnVars[i][1], "%f %f %f", &origin[0], &origin[1], &origin[2] );
				originSet = qtrue;
			}
			else if ( !Q_stricmp( spawnVars[i][0], "radius" ) )
				sscanf( spawnVars[i][1], "%f", &parallaxRadius );
		}

		if ( isCubemap && originSet )
		{
			// The count above was capped after it was taken, so the second pass
			// can still walk past the array it just allocated.
			if ( numCubemaps >= tr.numCubemaps )
				break;

			cubemap_t *cubemap = &tr.cubemaps[numCubemaps];
			Q_strncpyz( cubemap->name, name, MAX_QPATH );
			VectorCopy( origin, cubemap->origin );
			cubemap->parallaxRadius = parallaxRadius;
			numCubemaps++;
		}
	}
}

static void R_AssignCubemapsToWorldSurfaces( world_t &worldData )
{
	uint32_t i;
	msurface_t *surf;

	for ( i = 0; i < worldData.numsurfaces; i++ )
	{
		surf = &worldData.surfaces[i];

		vec3_t surfOrigin;

		if ( surf->cullinfo.type & CULLINFO_SPHERE )
		{
			VectorCopy( surf->cullinfo.localOrigin, surfOrigin );
		}
		else if ( surf->cullinfo.type & CULLINFO_BOX )
		{
			surfOrigin[0] = ( surf->cullinfo.bounds[0][0] + surf->cullinfo.bounds[1][0] ) * 0.5f;
			surfOrigin[1] = ( surf->cullinfo.bounds[0][1] + surf->cullinfo.bounds[1][1] ) * 0.5f;
			surfOrigin[2] = ( surf->cullinfo.bounds[0][2] + surf->cullinfo.bounds[1][2] ) * 0.5f;
		}
		else
		{
			//CL_RefPrintf(PRINT_ALL, "surface %d has no cubemap\n", i);
			continue;
		}

		surf->cubemapIndex = R_CubemapForPoint( surfOrigin );
		//CL_RefPrintf(PRINT_ALL, "[2] surface %d has cubemap %d\n", i, surf->cubemapIndex);
	}
}

static void R_IssuePendingRenderCommands( void ) {
	if ( !tr.registered ) {
		return;
	}
	R_IssueRenderCommands( qfalse );
}

static void R_RenderCubemapSide( int cubemapIndex, int cubemapSide, qboolean subscene, bool bounce )
{
	refdef_t refdef;
	viewParms_t	parms;

	Com_Memset( &refdef, 0, sizeof( refdef) );

	VectorCopy( tr.cubemaps[cubemapIndex].origin, refdef.vieworg );
	refdef.fov_x = 90;
	refdef.fov_y = 90;
	refdef.width = REF_CUBEMAP_SIZE;
	refdef.height = REF_CUBEMAP_SIZE;
	refdef.x = 0;
	refdef.y = 0;

	switch ( cubemapSide )
	{
		case 0:
			// +X
			VectorSet( refdef.viewaxis[0], 1, 0, 0 );
			VectorSet( refdef.viewaxis[1], 0, 0, 1 );
			VectorSet( refdef.viewaxis[2], 0, -1, 0 );
			break;
		case 1:
			// -X
			VectorSet( refdef.viewaxis[0], -1, 0, 0 );
			VectorSet( refdef.viewaxis[1], 0, 0, -1 );
			VectorSet( refdef.viewaxis[2], 0, -1, 0 );
			break;
		case 2:
			// +Y
			VectorSet( refdef.viewaxis[0], 0, -1, 0 );
			VectorSet( refdef.viewaxis[1], -1, 0, 0 );
			VectorSet( refdef.viewaxis[2], 0, 0, -1 );
			break;
		case 3:
			// -Y
			VectorSet( refdef.viewaxis[0], 0, 1, 0 );
			VectorSet( refdef.viewaxis[1], -1, 0, 0 );
			VectorSet( refdef.viewaxis[2], 0, 0, 1 );
			break;
		case 4:
			// +Z
			VectorSet( refdef.viewaxis[0], 0, 0, 1 );
			VectorSet( refdef.viewaxis[1], -1, 0, 0 );
			VectorSet( refdef.viewaxis[2], 0, -1, 0 );
			break;
		case 5:
			// -Z
			VectorSet( refdef.viewaxis[0], 0, 0, -1 );
			VectorSet( refdef.viewaxis[1], 1, 0, 0 );
			VectorSet( refdef.viewaxis[2], 0, -1, 0 );
			break;
	}

	if ( !subscene )
		RE_BeginScene( &refdef );

	Com_Memset( &parms, 0, sizeof( parms ) );
	parms.viewportX = refdef.x;
	parms.viewportY = refdef.y;
	parms.viewportWidth = REF_CUBEMAP_SIZE;
	parms.viewportHeight = REF_CUBEMAP_SIZE;
	parms.portalView = PV_NONE;
	parms.fovX = 90;
	parms.fovY = 90;

	VectorCopy( refdef.vieworg, parms.ori.origin );
	VectorCopy( refdef.viewaxis[0], parms.ori.axis[0] );
	VectorCopy( refdef.viewaxis[1], parms.ori.axis[1] );
	VectorCopy( refdef.viewaxis[2], parms.ori.axis[2] );

	VectorCopy( refdef.vieworg, parms.pvsOrigin );

	parms.targetCube = &tr.cubemaps[cubemapIndex];
	parms.targetCubeLayer = cubemapSide;

	R_RenderView( &parms );
	RE_EndScene();
}

static void R_RenderAllCubemaps( void )
{
	int frontEndMsec, backEndMsec;
	uint32_t i, j;

	// The 128 that stood here named nothing: the loader caps the count at
	// MAX_CUBEMAPS, which is what the sort key can address, so a second and
	// larger limit could only ever disagree with the first. IBL-03.
	const uint32_t maxCubemaps = (uint32_t)tr.numCubemaps;

	for ( i = 0; i < maxCubemaps; i++ ) 
	{
		// IBL-02: skip probes already populated from offline .ktx2 cubemaps.
		if ( tr.cubemaps[i].prefiltered_image != NULL && tr.cubemaps[i].irradiance_image != NULL )
			continue;

		RE_BeginFrame( STEREO_CENTER );
		for ( j = 0; j < 6; j++ )
			R_RenderCubemapSide( i, j, qfalse, qfalse );

		RE_ClearScene();
		R_AddConvolveCubemapCmd( &tr.cubemaps[i], i );
		R_IssuePendingRenderCommands();
		RE_EndFrame( &frontEndMsec, &backEndMsec );
	}
}
#endif

/*
=================
RE_LoadWorldMap

Called directly from cgame
=================
*/
void RE_LoadWorldMap_Actual( const char *name, world_t &worldData, int index )
{
	const int64_t	df3Whole = Sys_Nanoseconds();
	dheader_t	*header;
	byte		*buffer;
	byte		*startMarker;

	if ( tr.worldMapLoaded && !index ) {
		Com_Error( ERR_DROP, "ERROR: attempted to redundantly load world map\n" );
	}

	if (!index)
	{
		skyboxportal = 0;

		// set default sun direction to be used if it isn't
		// overridden by a shader
		tr.sunDirection[0] = 0.45f;
		tr.sunDirection[1] = 0.3f;
		tr.sunDirection[2] = 0.9f;

		VectorNormalize( tr.sunDirection );

		tr.worldMapLoaded = qtrue;

		// clear tr.world so if the level fails to load, the next
		// try will not look at the partially loaded version
		tr.world = NULL;
		tr.mapLoading = qtrue;
	}

	// Try DF3 native .dfw map (level/<map>.dfw + light/<map>.dfl) before legacy .bsp (FMT-03).
	if ( R_TryLoadDfwWorldMap( name, worldData, index ) )
	{
		if ( !index )
		{
#ifdef USE_VK_PBR
	#ifdef VK_CUBEMAP
			if ( r_cubeMapping->integer )
			{
				DF3_BSP_TIME( "dfw ibl probes", R_DfwLoadIblProbes( worldData ) );

				if ( !tr.numCubemaps )
					DF3_BSP_TIME( "environment json", R_LoadEnvironmentJson( worldData.baseName ) );

				const int numCubemapEntities = 5;
				const char *cubemapEntities[numCubemapEntities] =
				{
					"misc_cubemap",
					"info_player_deathmatch",
					"info_player_start",
					"info_player_duel",
					"info_player_intermission",
				};

				if ( !tr.numCubemaps ) {
					for ( int i = 0; i < numCubemapEntities; i++ )
					{
						R_LoadCubemapEntities( cubemapEntities[i] );
						if ( tr.numCubemaps )
							break;
					}
				}

				if ( tr.numCubemaps )
					DF3_BSP_TIME( "cubemaps", R_AssignCubemapsToWorldSurfaces( worldData ) );
			}
	#endif
#endif
			tr.world = &worldData;
			tr.mapLoading = qfalse;
		}
#ifdef USE_VBO
		DF3_BSP_TIME( "world VBO", R_BuildWorldVBO( s_worldData.surfaces, s_worldData.numsurfaces ) );
#endif
#ifdef USE_VBO_SS
		DF3_BSP_TIME( "surface sprite VBO", R_BuildSurfaceSpritesVBO( worldData, index ) );
#endif
		R_DfwReleaseLightmapCpuCache( worldData );
		if ( R_CachedMapImage() )
		{
			R_ReleaseCachedMapImage();
		}
		tr_bspWholeNs += Sys_Nanoseconds() - df3Whole;
		return;
	}

	// check for cached disk file from the server first...
	//
	int bufferLen;
	if (R_CachedMapImage())
	{
		buffer = (byte *)R_CachedMapImage();
		bufferLen = R_CachedMapImageSize();
	}
	else
	{
		// still needs loading...
		//
		DF3_BSP_TIME( "reading the file",
			bufferLen = FS_ReadFile( name, (void **)&buffer ) );
		if ( !buffer ) {
			Com_Error (ERR_DROP, "RE_LoadWorldMap: %s not found", name);
		}
	}

	R_FreeDfwWorldData( worldData );
	memset( &worldData, 0, sizeof( worldData ) );
	Q_strncpyz( worldData.name, name, sizeof( worldData.name ) );
	Q_strncpyz( tr.worldDir, name, sizeof( tr.worldDir ) );
	// sizeof of the field being WRITTEN. Both are MAX_QPATH, so this has
	// always been right - and right by the same coincidence as the
	// thirty-six literals in the .dat loaders: two numbers that happen to
	// agree, with nothing tying them together.
	Q_strncpyz( worldData.baseName, COM_SkipPath( worldData.name ), sizeof( worldData.baseName ) );

	COM_StripExtension( worldData.baseName, worldData.baseName, sizeof( worldData.baseName ) );
	COM_StripExtension( tr.worldDir, tr.worldDir, sizeof( tr.worldDir ) );

	startMarker = (byte *)R_Hunk_Alloc(0, h_low);
	c_gridVerts = 0;

	header = (dheader_t *)buffer;
	fileBase = (byte *)header;

	// The outermost check, and until now the missing one. Everything below
	// reads through header->lumps[N].fileofs, and nothing established that
	// those offsets land inside the file - so every bounds check further in
	// was being made against a base pointer that could already be outside the
	// allocation. Order matters here: the length has to be checked before the
	// header is dereferenced, and the lump table before it is trusted.
	if ( bufferLen < (int)sizeof( dheader_t ) ) {
		Com_Error( ERR_DROP, "RE_LoadWorldMap: %s is %i bytes, shorter than a BSP header (%i)",
			name, bufferLen, (int)sizeof( dheader_t ) );
	}

	if ( LittleLong( header->ident ) != BSP_IDENT ) {
		Com_Error( ERR_DROP, "RE_LoadWorldMap: %s is not a BSP file", name );
	}

	int i = LittleLong (header->version);
	if ( i != BSP_VERSION ) {
		Com_Error (ERR_DROP, "RE_LoadWorldMap: %s has wrong version number (%i should be %i)",
			name, i, BSP_VERSION);
	}

	// swap all the lumps
	for (size_t i=0 ; i<sizeof(dheader_t)/4 ; i++) {
		((int *)header)[i] = LittleLong ( ((int *)header)[i]);
	}

	// ...and only now is the table readable. Negative values are rejected
	// before the addition, and the addition is done in 64 bits, so a pair that
	// overflows int cannot wrap into a value that looks valid.
	for ( int lump = 0 ; lump < HEADER_LUMPS ; lump++ ) {
		const int ofs = header->lumps[lump].fileofs;
		const int len = header->lumps[lump].filelen;

		if ( ofs < 0 || len < 0 || (int64_t)ofs + len > bufferLen ) {
			Com_Error( ERR_DROP, "RE_LoadWorldMap: %s lump %i is at %i..%i, outside a file of %i bytes",
				name, lump, ofs, ofs + len, bufferLen );
		}
	}

	// load into heap
	DF3_BSP_TIME( "shaders",       R_LoadShaders( &header->lumps[LUMP_SHADERS], worldData ) );
	DF3_BSP_TIME( "lightmaps",     R_LoadLightmaps( worldData, &header->lumps[LUMP_LIGHTMAPS], &header->lumps[LUMP_SURFACES] ) );
	DF3_BSP_TIME( "planes",        R_LoadPlanes (&header->lumps[LUMP_PLANES], worldData) );
	DF3_BSP_TIME( "fogs",          R_LoadFogs( &header->lumps[LUMP_FOGS], &header->lumps[LUMP_BRUSHES], &header->lumps[LUMP_BRUSHSIDES], worldData, index ) );
	DF3_BSP_TIME( "surfaces",      R_LoadSurfaces( &header->lumps[LUMP_SURFACES], &header->lumps[LUMP_DRAWVERTS], &header->lumps[LUMP_DRAWINDEXES], worldData, index ) );
	DF3_BSP_TIME( "marksurfaces",  R_LoadMarksurfaces (&header->lumps[LUMP_LEAFSURFACES], worldData) );
	DF3_BSP_TIME( "nodes and leafs", R_LoadNodesAndLeafs (&header->lumps[LUMP_NODES], &header->lumps[LUMP_LEAFS], worldData) );
	DF3_BSP_TIME( "submodels",     R_LoadSubmodels (&header->lumps[LUMP_MODELS], worldData, index) );
	DF3_BSP_TIME( "visibility",    R_LoadVisibility( &header->lumps[LUMP_VISIBILITY], worldData ) );

	worldData.dataSize = (byte *)R_Hunk_Alloc(0, h_low) - startMarker;

	if (!index)
	{
		DF3_BSP_TIME( "entities",       R_LoadEntities( &header->lumps[LUMP_ENTITIES], worldData ) );
		DF3_BSP_TIME( "light grid",     R_LoadLightGrid( &header->lumps[LUMP_LIGHTGRID], worldData ) );
		DF3_BSP_TIME( "light grid array", R_LoadLightGridArray( &header->lumps[LUMP_LIGHTARRAY], worldData ) );
		DF3_BSP_TIME( "light grid image", R_CreateLightGridImage( worldData ) );

#ifdef USE_VK_PBR
		DF3_BSP_TIME( "light directions", vk_generate_light_directions( worldData ) );

	#ifdef VK_CUBEMAP
		// load cubemaps
		if ( r_cubeMapping->integer )
		{
			// Try loading an env.json file first
			DF3_BSP_TIME( "environment json", R_LoadEnvironmentJson( worldData.baseName ) );

			const int numCubemapEntities = 5;
			const char *cubemapEntities[numCubemapEntities] =
			{
				"misc_cubemap",
				"info_player_deathmatch",
				"info_player_start",
				"info_player_duel",
				"info_player_intermission",
			};

			if ( !tr.numCubemaps ) {
				for ( int i = 0; i < numCubemapEntities; i++ )
				{
					R_LoadCubemapEntities( cubemapEntities[i] );
					if ( tr.numCubemaps )
						break;
				}
			}

		if ( tr.numCubemaps )
			DF3_BSP_TIME( "cubemaps", R_AssignCubemapsToWorldSurfaces( worldData ) );

		}
	#endif
#endif	

		// only set tr.world now that we know the entire level has loaded properly
		tr.world = &worldData;

		tr.mapLoading = qfalse;
	}

#ifdef USE_VBO
	DF3_BSP_TIME( "world VBO", R_BuildWorldVBO(s_worldData.surfaces, s_worldData.numsurfaces) );
#endif

#ifdef USE_VBO_SS
	DF3_BSP_TIME( "surface sprite VBO", R_BuildSurfaceSpritesVBO( worldData, index ) );
#endif

	if (R_CachedMapImage())
	{
		R_ReleaseCachedMapImage();
	}
	else
	{
		FS_FreeFile( buffer );
	}

	tr_bspWholeNs += Sys_Nanoseconds() - df3Whole;
}

void R_ReportFakeLightVolumes( void );
void R_ReportMaterialMaps( void );
/*
=================
R_ReTessellateWorld

Every curved surface built again, at whatever r_subdivisions says now, without
loading the map.

WHY THIS IS A DIFFERENT KIND OF SETTING from the ones already applied live. The
ladder in RE_BeginFrame names five costs - nothing, the swapchain, the render
targets, the textures, the whole device - and r_subdivisions is on none of them.
It does not change the shape of the render target and it does not change a
texture. It changes how many triangles a curve is made of, and that work happens
once, while the BSP is being read.

So the answer is a rung of its own: rebuild the geometry. The device survives,
every texture survives, the interface and the game are not torn down and the
level is not reloaded - which is the whole difference between a slider and a
black screen with a loading bar.

The order below is the order R_LoadSurfaces uses, and it is not decoration.
Subdividing gives each patch its own grid; stitching makes neighbouring patches
agree along their shared edges; the level of detail fix makes their error tables
agree so that they subdivide together at a distance. Skipping either of the last
two produces cracks between patches - a hairline of the sky showing through a
hillside, at the seam of two surfaces, which is the kind of fault that gets
blamed on the map.

WHAT THIS COSTS AND DOES NOT RECLAIM: the grids built at load time were moved to
the hunk, and the hunk is a stack - one map's worth cannot be handed back
without discarding everything above it. So the first live change leaves those
behind, once, for as long as the map is up. Every change after that frees the
zone allocation the change before it made. Bounded, and paid once.
=================
*/
void R_ReTessellateWorld( void )
{
	world_t	*world = tr.world;
	int		i;
	int		before = 0, after = 0;

	if ( !world || world->dfw || !world->numPatches || !world->patches ) {
		return;
	}

	// Nothing is drawing while the geometry it draws from is replaced. The
	// world vertex buffer is destroyed and made again below, and a frame still
	// in flight is reading it.
	vk_wait_idle();

	for ( i = 0; i < world->numPatches; i++ ) {
		const world_t::patchControl_s	*saved = &world->patches[i];
		msurface_t						*surf = &world->surfaces[saved->surface];
		srfGridMesh_t					*old = (srfGridMesh_t *)surf->data;
		srfGridMesh_t					*grid;
		vec3_t							lodOrigin;
		float							lodRadius;
		srfVert_t						points[MAX_PATCH_SIZE * MAX_PATCH_SIZE];

		if ( !old || old->surfaceType != SF_GRID ) {
			continue;
		}

		before += old->width * old->height;

		// The level of detail origin and radius belong to the SURFACE, not to
		// the grid that happens to represent it now: they come from the bounds
		// in the file and R_SubdividePatchToGrid does not know them. Losing
		// them would leave every patch choosing its detail from the origin of
		// the world.
		VectorCopy( old->lodOrigin, lodOrigin );
		lodRadius = old->lodRadius;

		// A copy, because R_SubdividePatchToGrid rewrites what it is given.
		// Handing it the saved points directly would tessellate correctly once
		// and then have nothing to tessellate from.
		Com_Memcpy( points, saved->points,
			saved->width * saved->height * sizeof( srfVert_t ) );

		grid = R_SubdividePatchToGrid( saved->width, saved->height, points );

		if ( !grid ) {
			continue;
		}

		VectorCopy( lodOrigin, grid->lodOrigin );
		grid->lodRadius = lodRadius;

		surf->data = (surfaceType_t *)grid;
	}

	if ( r_patchStitching->integer ) {
		R_StitchAllPatches( *world );
	}

	R_FixSharedVertexLodError( *world );

	// NOT moved to the hunk this time, unlike at load. R_MovePatchSurfacesToHunk
	// copies each grid into hunk memory and frees the zone one, which is right
	// for a map that has just been read and wrong for a map that is up: the
	// hunk cannot be handed back, so every change would leak a map's worth of
	// geometry rather than one.

	for ( i = 0; i < world->numPatches; i++ ) {
		const srfGridMesh_t *grid =
			(const srfGridMesh_t *)world->surfaces[world->patches[i].surface].data;

		if ( grid && grid->surfaceType == SF_GRID ) {
			after += grid->width * grid->height;
		}
	}

	R_BuildWorldVBO( world->surfaces, world->numsurfaces );

	Com_Printf( "world patches: retessellated %i surface(s), %i vertex(es) -> %i "
		"at r_subdivisions %g\n", world->numPatches, before, after,
		r_subdivisions->value );
}

void R_ReportPatches( void );
void R_ReportLiquids( void );

/*
=================
R_SetSkyCubeForWorld

Which of this map's skies the water reflects.

Taken from the world's own surfaces rather than from tr.shaders, and that is the
whole point of the walk: materials are cached across maps in this engine, so a
sky parsed for the last level is still in tr.shaders when this one loads and a
scan of that array would happily hand the previous map's sky to this map's
river. A surface list cannot do that - it was built from this BSP a moment ago.

The first one found wins. A map with two skies is a map with two sky boxes in
two rooms, and one cubemap cannot be both; picking the first is wrong in the
second room, and it is wrong there in the same way the single constant colour
was wrong everywhere, which is the trade this is making on purpose.

Falls back to the empty cube, and says so through skyCubeIsMap, so the shader
can keep the constant instead of reflecting one black texel.
=================
*/
static void R_SetSkyCubeForWorld( const world_t &world )
{
	int i;

	tr.skyCubeImage = tr.emptyCubemap;
	tr.skyCubeIsMap = qfalse;

	// SKY-09: prefer FMT-03 DFW sky cubemap when present.
	if ( image_t *dfwCube = R_DfwGetSkyCube( &world ) ) {
		tr.skyCubeImage = dfwCube;
		tr.skyCubeIsMap = qtrue;
		CL_RefPrintf( PRINT_ALL, "sky cubemap for reflections: %s (dfw)\n", dfwCube->imgName );
	} else {
		for ( i = 0; i < world.numsurfaces; i++ ) {
			const shader_t *sh = world.surfaces[i].shader;

			if ( sh == NULL || !sh->isSky || sh->sky == NULL || sh->sky->cube == NULL ) {
				continue;
			}

			tr.skyCubeImage = sh->sky->cube;
			tr.skyCubeIsMap = qtrue;
			CL_RefPrintf( PRINT_ALL, "sky cubemap for reflections: %s\n", sh->name );
			break;
		}
	}

	// Out loud, and both halves of it, for the reason every other report in this
	// file is out loud: a river reflecting the wrong thing and a river
	// reflecting nothing look alike from a screenshot, and only one of them is
	// this map's fault. The line says which of the two states the map is in
	// before anybody looks at the water.
	if ( !tr.skyCubeIsMap ) {
		CL_RefPrintf( PRINT_ALL, "sky cubemap for reflections: none, "
			"liquids keep the constant\n" );
	}

	// Written here and not per frame: the sets are long-lived and the map load
	// is the only moment at which nothing that reads them is in flight.
	vk_update_sky_cube_descriptor();
#ifdef VK_CUBEMAP
	// SKY-12: convolve tr.skyCubeImage into global IBL fallback when present.
	vk_convolve_sky_ibl( tr.skyCubeIsMap ? tr.skyCubeImage : NULL );
#endif
}

// new wrapper used for convenience to tell z_malloc()-fail recovery code whether it's safe to dump the cached-bsp or not.
//
void RE_LoadWorldMap( const char *name )
{
	R_SetUsingCachedMap( qtrue );
	RE_LoadWorldMap_Actual( name, s_worldData, 0 );

#ifdef VK_CUBEMAP
	// Render all cubemaps
	if ( vk.cubemapActive && tr.numCubemaps )
		R_RenderAllCubemaps();
#endif

	R_SetUsingCachedMap( qfalse );

	R_ReportFakeLightVolumes();

	// Said here rather than at the end of shader parsing, because materials keep
	// arriving after the world is loaded - a character's skin is parsed when the
	// character is spawned - and one line after the world would report a number
	// that is still going up.
	R_ReportMaterialMaps();

	R_ReportPatches();

	R_ReportLiquids();

	R_SetSkyCubeForWorld( s_worldData );

	vk_set_clearcolor();
}

/*
=================
R_ReportPatches

How much geometry the curved surfaces of this map turned into.

THIS IS THE NUMBER r_subdivisions CONTROLS, and until it was printed there was
no way to see the setting do anything. A patch is stored as a control mesh -
three by three, five by nine - and R_SubdividePatchToGrid turns it into a grid
of vertices at load time, finely or coarsely depending on how much error the
setting allows. Everything downstream is that grid.

A picture cannot answer this and a picture was all there was. A finer
tessellation changes a silhouette by a few pixels, which is indistinguishable
from the camera having moved; and on a map with no curved surfaces at all - which
is what this bench had until today - it changes nothing whatever, which is
indistinguishable from the setting being ignored. The count is the thing itself.

Printed even when it is zero, and that is the useful half: a map with no patches
says so, so a lane measuring patch tessellation on a map that has none fails
loudly rather than passing on an absence.
=================
*/
void R_ReportPatches( void )
{
	int	surfaces = 0;
	int	vertexes = 0;
	int	i;

	if ( !tr.world ) {
		return;
	}

	for ( i = 0; i < tr.world->numsurfaces; i++ ) {
		const srfGridMesh_t *grid = (const srfGridMesh_t *)tr.world->surfaces[i].data;

		if ( !grid || grid->surfaceType != SF_GRID ) {
			continue;
		}

		surfaces++;
		vertexes += grid->width * grid->height;
	}

	Com_Printf( "world patches: %i surface(s), %i vertex(es) at r_subdivisions %g\n",
		surfaces, vertexes, r_subdivisions->value );
}



/*
=================
R_ReportLiquids

Which surfaces of this map the liquid path will take, and how many of them it is
going to lose.

Water is finished except for reflection, and on a retail map it looks exactly
like it did before the work. There are two ways that can be true and they need
different fixes, so guessing between them is worth nothing:

  the material was never recognised as a liquid. Retail keeps its contents on
  the BSP shader entry rather than in surfaceparm, which is already read here -
  but a map that keeps them in neither would land in the ordinary path and no
  count would be zero-but-one;

  it was recognised and then painted over. The liquid path is taken for stage
  zero only, on the reasoning that a later stage is drawing something ON the
  water. Retail water is several stages - a turbulent scroll blended over
  itself - so the second stage covers the first, and what reaches the screen is
  the old ripple over a new surface nobody can see.

The second number is what tells them apart, so it is printed beside the first:
how many of the liquid materials have more than one stage. A map that reports
liquids with one stage each and still looks unchanged is the first case. A map
that reports several stages is the second, and the second is the one this
project currently has.

Zero is printed too. A map with no water saying "no liquid surfaces" is how a
lane learns it is measuring the wrong map, rather than measuring nothing and
agreeing with itself.
=================
*/
void R_ReportLiquids( void )
{
	int	counts[LIQUID_NUM_TYPES] = { 0 };
	int	multiStage = 0;
	int	notFirst = 0;
	int	total = 0;
	int	i;

	if ( !tr.world ) {
		return;
	}

	for ( i = 0; i < tr.world->numsurfaces; i++ ) {
		const shader_t *shader = tr.world->surfaces[i].shader;

		if ( !shader || shader->liquidType == LIQUID_NONE ) {
			continue;
		}

		total++;

		if ( shader->liquidType >= 0 && shader->liquidType < LIQUID_NUM_TYPES ) {
			counts[shader->liquidType]++;
		}

		if ( shader->numUnfoggedPasses > 1 ) {
			multiStage++;
		}

		if ( shader->liquidStage != 0 ) {
			notFirst++;
		}
	}

	if ( !total ) {
		Com_Printf( "no liquid surfaces in this map\n" );
		return;
	}

	if ( counts[LIQUID_SWAMP] > 0 ) {
		Com_Printf( "liquid surfaces: %i water, %i slime, %i lava, %i falling, %i swamp; "
			"%i multi-stage, %i taking a stage other than the first\n",
			counts[LIQUID_WATER], counts[LIQUID_SLIME], counts[LIQUID_LAVA],
			counts[LIQUID_FALL], counts[LIQUID_SWAMP], multiStage, notFirst );
	} else {
		Com_Printf( "liquid surfaces: %i water, %i slime, %i lava, %i falling; "
			"%i multi-stage, %i taking a stage other than the first\n",
			counts[LIQUID_WATER], counts[LIQUID_SLIME], counts[LIQUID_LAVA],
			counts[LIQUID_FALL], multiStage, notFirst );
	}
}

/*
=================
R_ReportFakeLightVolumes

How many of this map's materials are hand-built stand-ins for light in air, and
which ones. Printed once per map rather than counted per frame, because the
question it answers is asked once: does the classifier find anything HERE.

It is said out loud even when the answer is none, and that is the point. A map
with no beams and a classifier that has stopped working produce the same
picture, the same silence and the same empty log - and the report that matters
most is the one from a machine nobody can ask a question.

Materials rather than surfaces: a beam is usually one material stretched over
several brushes, so the count of surfaces says how much geometry the mapper drew
and the count of materials says what the classifier recognised.
=================
*/
void R_ReportFakeLightVolumes( void )
{
	int		i;
	int		count = 0;

	for ( i = 0; i < tr.numShaders; i++ ) {
		if ( tr.shaders[i]->fakeLightVolume ) {
			count++;
			if ( count <= 16 ) {
				CL_RefPrintf( PRINT_DEVELOPER, "  light volume: %s\n", tr.shaders[i]->name );
			}
		}
	}

	CL_RefPrintf( PRINT_ALL, "fake light volumes: %i material(s), drawn: %s\n",
		count, r_fakeLightVolumes->integer ? "yes" : "no" );
}
